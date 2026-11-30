// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#include "telemetry.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QNetworkReply>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>
#include <QUuid>

#include "logmodel.h"
#include "machinesettings.h"
#include "updatechecker.h"

#ifndef INSTAPROBE_TELEMETRY_URL
#define INSTAPROBE_TELEMETRY_URL ""
#endif

namespace {

constexpr qint64 kUsageIntervalSecs = 24 * 3600;
constexpr int kLogTailLines = 300;
constexpr qint64 kLogRotateBytes = 2 * 1024 * 1024;
constexpr int kSchema = 1;

QString dataDir()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(dir);
    return dir;
}

QString markerPath() { return dataDir() + QStringLiteral("/session.lock"); }

}  // namespace

const QStringList Telemetry::kUsageCounters{
    QStringLiteral("sessions"),           QStringLiteral("sessionMinutes"),
    QStringLiteral("hardwareConnections"), QStringLiteral("simulatorConnections"),
    QStringLiteral("importsIpcD356"),     QStringLiteral("importsPositionFile"),
    QStringLiteral("importsKicadPlugin"), QStringLiteral("projectsOpened"),
    QStringLiteral("alignments"),         QStringLiteral("runsTest"),
    QStringLiteral("runsLearn"),          QStringLiteral("verdictPass"),
    QStringLiteral("verdictFail"),        QStringLiteral("verdictAborted"),
    QStringLiteral("stepsRun"),           QStringLiteral("headlessRuns"),
    QStringLiteral("emergencyStops"),     QStringLiteral("firmwareUpdates"),
    QStringLiteral("abnormalExits"),
};

Telemetry::Telemetry(LogModel *log, MachineSettings *settings, UpdateChecker *updates, const QString &appVersion,
                     QObject *parent)
    : QObject(parent), m_log(log), m_settings(settings), m_updates(updates), m_version(appVersion)
{
    const QByteArray env = qgetenv("INSTAPROBE_TELEMETRY_URL");
    m_base = QUrl(env.isNull() ? QStringLiteral(INSTAPROBE_TELEMETRY_URL) : QString::fromUtf8(env));

    QSettings s;
    m_consentVersion = s.value(QStringLiteral("privacy/consentVersion"), 0).toInt();
    m_consentDate = s.value(QStringLiteral("privacy/consentDate")).toDateTime();
    m_usage = s.value(QStringLiteral("privacy/usage"), false).toBool();
    m_crashOffer = s.value(QStringLiteral("privacy/crashOffer"), false).toBool();
    m_installId = s.value(QStringLiteral("usage/installId")).toString();
    m_counters = s.value(QStringLiteral("usage/counters")).toMap();
    m_periodStart = s.value(QStringLiteral("usage/periodStart")).toDateTime();
    m_lastSent = s.value(QStringLiteral("usage/lastSent")).toDateTime();
    if (!m_usage) {
        // Never keep usage data without consent (e.g. after a downgrade).
        m_installId.clear();
        m_counters.clear();
    }

    m_nam.setTransferTimeout(15000);
    if (m_log)
        connect(m_log, &LogModel::added, this, &Telemetry::appendLog);
}

Telemetry::~Telemetry() = default;

bool Telemetry::consentNeeded() const
{
    return m_consentVersion < kConsentVersion;
}

void Telemetry::setEndpoint(const QUrl &base)
{
    m_base = base;
    emit endpointChanged();
}

void Telemetry::setConsent(bool updates, bool usage, bool crashOffer)
{
    m_consentVersion = kConsentVersion;
    m_consentDate = QDateTime::currentDateTimeUtc();
    QSettings s;
    s.setValue(QStringLiteral("privacy/consentVersion"), m_consentVersion);
    s.setValue(QStringLiteral("privacy/consentDate"), m_consentDate);
    if (m_updates)
        m_updates->setAutoCheck(updates);
    setCrashOfferEnabled(crashOffer);
    setUsageEnabled(usage);
    emit consentChanged();
}

void Telemetry::setUsageEnabled(bool on)
{
    if (on == m_usage && (!on || !m_installId.isEmpty()))
        return;
    m_usage = on;
    QSettings().setValue(QStringLiteral("privacy/usage"), on);
    if (on) {
        if (m_installId.isEmpty())
            m_installId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (!m_periodStart.isValid())
            m_periodStart = QDateTime::currentDateTimeUtc();
        saveCounters();
    } else {
        clearUsageData();
    }
    emit consentChanged();
}

void Telemetry::setCrashOfferEnabled(bool on)
{
    if (on == m_crashOffer)
        return;
    m_crashOffer = on;
    QSettings().setValue(QStringLiteral("privacy/crashOffer"), on);
    emit consentChanged();
}

// ---- usage statistics ----------------------------------------------------------

void Telemetry::count(const QString &counter, qint64 n)
{
    if (!m_usage || n <= 0)
        return;
    if (!kUsageCounters.contains(counter)) {
        qWarning("Telemetry: unknown usage counter %s", qPrintable(counter));
        return;
    }
    m_counters[counter] = m_counters.value(counter).toLongLong() + n;
    saveCounters();
    emit usageChanged();
}

void Telemetry::saveCounters()
{
    QSettings s;
    s.setValue(QStringLiteral("usage/installId"), m_installId);
    s.setValue(QStringLiteral("usage/counters"), m_counters);
    s.setValue(QStringLiteral("usage/periodStart"), m_periodStart);
}

void Telemetry::clearUsageData()
{
    m_installId.clear();
    m_counters.clear();
    m_periodStart = {};
    QSettings s;
    s.remove(QStringLiteral("usage"));
    m_lastSent = {};
    if (m_usage) {  // still enabled: start over with a new id
        m_installId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        m_periodStart = QDateTime::currentDateTimeUtc();
        saveCounters();
    }
    emit usageChanged();
}

QJsonObject Telemetry::environment() const
{
    return {{QStringLiteral("appVersion"), m_version},
            {QStringLiteral("qtVersion"), QString::fromLatin1(qVersion())},
            {QStringLiteral("os"), QSysInfo::productType()},
            {QStringLiteral("osVersion"), QSysInfo::productVersion()},
            {QStringLiteral("arch"), QSysInfo::currentCpuArchitecture()},
            {QStringLiteral("language"), QLocale().name()}};
}

QJsonObject Telemetry::machineSetup() const
{
    if (!m_settings)
        return {};
    const auto &c = m_settings->config();
    QJsonArray gantries;
    for (int h = 0; h < c.headCount; ++h)
        gantries.append(c.heads[h].gantry);
    return {{QStringLiteral("headCount"), c.headCount},
            {QStringLiteral("gantries"), gantries},
            {QStringLiteral("referenceBoards"), int(c.measurementBoards.size())},
            {QStringLiteral("boardSideUp"), c.boardSideUp == instaprobe::BoardSide::Bottom ? QStringLiteral("bottom")
                                                                                           : QStringLiteral("top")},
            {QStringLiteral("referenceContact"), c.referenceContact},
            {QStringLiteral("visionCorrection"), c.visionCorrection}};
}

QJsonObject Telemetry::usagePayload() const
{
    QJsonObject counters;
    for (const QString &k : kUsageCounters)
        if (const qint64 v = m_counters.value(k).toLongLong(); v > 0)
            counters.insert(k, v);
    return {{QStringLiteral("schema"), kSchema},
            {QStringLiteral("installId"), m_installId},
            {QStringLiteral("periodStart"), m_periodStart.toUTC().toString(Qt::ISODate)},
            {QStringLiteral("periodEnd"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
            {QStringLiteral("environment"), environment()},
            {QStringLiteral("setup"), machineSetup()},
            {QStringLiteral("counters"), counters}};
}

QString Telemetry::usagePreview() const
{
    return QString::fromUtf8(QJsonDocument(usagePayload()).toJson(QJsonDocument::Indented));
}

void Telemetry::sendUsage(bool force)
{
    if (!m_usage || !configured() || m_installId.isEmpty() || m_counters.isEmpty())
        return;
    if (!force && m_periodStart.isValid() &&
        m_periodStart.secsTo(QDateTime::currentDateTimeUtc()) < kUsageIntervalSecs)
        return;
    const QJsonObject payload = usagePayload();
    const QVariantMap sent = m_counters;
    post(QStringLiteral("usage"), payload, [this, sent](bool ok, const QString &) {
        if (!ok)
            return;  // keep counting; try again on the next start
        // Subtract what was sent: counts made while the request ran stay.
        for (auto it = sent.cbegin(); it != sent.cend(); ++it) {
            const qint64 left = m_counters.value(it.key()).toLongLong() - it.value().toLongLong();
            if (left > 0)
                m_counters[it.key()] = left;
            else
                m_counters.remove(it.key());
        }
        m_periodStart = m_lastSent = QDateTime::currentDateTimeUtc();
        saveCounters();
        QSettings().setValue(QStringLiteral("usage/lastSent"), m_lastSent);
        emit usageChanged();
    });
}

// ---- problem reports -------------------------------------------------------------

QString Telemetry::redact(QString text) const
{
    // File paths under the home folder reveal the user name.
    const QString home = QDir::homePath();
    if (home.size() > 1) {
        text.replace(home, QStringLiteral("~"));
        text.replace(QDir::toNativeSeparators(home), QStringLiteral("~"));
    }
    return text;
}

QStringList Telemetry::logTail(bool previousSession) const
{
    if (previousSession)
        return m_crashLog;
    QStringList lines;
    if (m_log)
        lines = m_log->toText().split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    if (lines.size() > kLogTailLines)
        lines = lines.mid(lines.size() - kLogTailLines);
    return lines;
}

QJsonObject Telemetry::reportPayload(const QString &description, const QString &contact, bool includeLog,
                                     bool includeConfig, bool crash) const
{
    QJsonObject o{{QStringLiteral("schema"), kSchema},
                  {QStringLiteral("kind"), crash ? QStringLiteral("crash") : QStringLiteral("problem")},
                  {QStringLiteral("created"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
                  {QStringLiteral("description"), description.trimmed()},
                  {QStringLiteral("environment"), environment()}};
    if (!contact.trimmed().isEmpty())
        o.insert(QStringLiteral("contact"), contact.trimmed());
    if (includeConfig)
        o.insert(QStringLiteral("setup"), machineSetup());
    if (includeLog) {
        QJsonArray log;
        for (const QString &line : logTail(crash))
            log.append(redact(line));
        o.insert(QStringLiteral("log"), log);
    }
    return o;
}

QString Telemetry::reportPreview(const QString &description, const QString &contact, bool includeLog,
                                 bool includeConfig, bool crash) const
{
    return QString::fromUtf8(
        QJsonDocument(reportPayload(description, contact, includeLog, includeConfig, crash)).toJson(QJsonDocument::Indented));
}

void Telemetry::sendReport(const QString &description, const QString &contact, bool includeLog, bool includeConfig,
                           bool crash)
{
    if (!configured()) {
        emit reportFinished(false, tr("No report server is configured in this build; save the report to a file instead."));
        return;
    }
    post(QStringLiteral("reports"), reportPayload(description, contact, includeLog, includeConfig, crash),
         [this, crash](bool ok, const QString &error) {
             if (ok && crash)
                 dismissCrash();
             emit reportFinished(ok, ok ? tr("Thank you, the report was sent.")
                                        : tr("The report could not be sent: %1").arg(error));
         });
}

bool Telemetry::saveReport(const QUrl &file, const QString &description, const QString &contact, bool includeLog,
                           bool includeConfig, bool crash)
{
    QSaveFile f(file.isLocalFile() ? file.toLocalFile() : file.toString());
    if (!f.open(QIODevice::WriteOnly)) {
        emit reportFinished(false, tr("Cannot write %1: %2").arg(f.fileName(), f.errorString()));
        return false;
    }
    f.write(QJsonDocument(reportPayload(description, contact, includeLog, includeConfig, crash)).toJson());
    if (!f.commit()) {
        emit reportFinished(false, tr("Cannot write %1: %2").arg(f.fileName(), f.errorString()));
        return false;
    }
    if (crash)
        dismissCrash();
    emit reportFinished(true, tr("Report saved to %1").arg(QDir::toNativeSeparators(f.fileName())));
    return true;
}

void Telemetry::dismissCrash()
{
    if (!m_crashed)
        return;
    m_crashed = false;
    m_crashLog.clear();
    emit crashChanged();
}

void Telemetry::post(const QString &path, const QJsonObject &payload, std::function<void(bool, const QString &)> done)
{
    QUrl url = m_base;
    url.setPath(url.path().endsWith(QLatin1Char('/')) ? url.path() + path : url.path() + QLatin1Char('/') + path);
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Instaprobe/%1").arg(m_version));
    QNetworkReply *reply = m_nam.post(req, QJsonDocument(payload).toJson(QJsonDocument::Compact));
    ++m_pending;
    emit sendingChanged();
    connect(reply, &QNetworkReply::finished, this, [this, reply, done] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool ok = reply->error() == QNetworkReply::NoError && status >= 200 && status < 300;
        --m_pending;
        emit sendingChanged();
        done(ok, ok ? QString() : (status ? QStringLiteral("HTTP %1").arg(status) : reply->errorString()));
    });
}

// ---- session marker and log file -----------------------------------------------

QString Telemetry::logFilePath() const
{
    return dataDir() + QStringLiteral("/instaprobe.log");
}

QString Telemetry::logFileDisplay() const
{
    return QDir::toNativeSeparators(logFilePath());
}

void Telemetry::startSession()
{
    const QString log = logFilePath();
    const QString previous = dataDir() + QStringLiteral("/instaprobe.previous.log");
    if (QFile::exists(markerPath())) {
        // The last session never reached endSession(): it crashed or was killed.
        m_crashed = true;
        QFile f(log);
        if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            QStringList lines = QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            if (lines.size() > kLogTailLines)
                lines = lines.mid(lines.size() - kLogTailLines);
            m_crashLog = lines;
        }
        count(QStringLiteral("abnormalExits"));
        emit crashChanged();
    }
    // One log file per session; the previous one is kept.
    QFile::remove(previous);
    QFile::rename(log, previous);
    m_logFile.setFileName(log);
    if (!m_logFile.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate))
        qWarning("Telemetry: cannot write %s: %s", qPrintable(log), qPrintable(m_logFile.errorString()));

    QFile marker(markerPath());
    if (marker.open(QIODevice::WriteOnly | QIODevice::Truncate))
        marker.write(QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toUtf8() + ' ' + m_version.toUtf8() + '\n');
    m_session.start();
    count(QStringLiteral("sessions"));
}

void Telemetry::endSession()
{
    if (m_session.isValid())
        count(QStringLiteral("sessionMinutes"), m_session.elapsed() / 60000);
    m_session.invalidate();
    m_logFile.close();
    QFile::remove(markerPath());
}

void Telemetry::appendLog(int level, const QString &text)
{
    if (!m_logFile.isOpen())
        return;
    if (m_logFile.size() > kLogRotateBytes) {  // keep the newest part of a runaway log
        m_logFile.close();
        if (!m_logFile.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate))
            return;
    }
    static const char *const kLevels[] = {"INFO", "WARN", "ERROR"};
    const QString line = QStringLiteral("%1 %2 %3\n")
                             .arg(QDateTime::currentDateTime().toString(Qt::ISODateWithMs),
                                  QLatin1String(kLevels[std::clamp(level, 0, 2)]), text);
    m_logFile.write(line.toUtf8());
    m_logFile.flush();
}
