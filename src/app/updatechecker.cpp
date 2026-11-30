// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#include "updatechecker.h"

#include <QDesktopServices>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QSettings>
#include <QVersionNumber>

#ifndef INSTAPROBE_UPDATE_URL
#define INSTAPROBE_UPDATE_URL ""
#endif

static constexpr int kTimeoutMs = 15000;
static constexpr qint64 kAutoIntervalSecs = 20 * 60 * 60;  // about once a day

UpdateChecker::UpdateChecker(const QString &currentVersion, QObject *parent)
    : QObject(parent), m_current(currentVersion)
{
    const QByteArray env = qgetenv("INSTAPROBE_UPDATE_URL");
    m_url = QUrl(env.isEmpty() ? QStringLiteral(INSTAPROBE_UPDATE_URL) : QString::fromUtf8(env));

    QSettings s;
    // Off until the user agrees in the consent dialog (Telemetry::setConsent).
    m_autoCheck = s.value(QStringLiteral("updates/autoCheck"), false).toBool();
    m_lastChecked = s.value(QStringLiteral("updates/lastChecked")).toDateTime();
}

void UpdateChecker::setAutoCheck(bool on)
{
    if (on == m_autoCheck)
        return;
    m_autoCheck = on;
    QSettings().setValue(QStringLiteral("updates/autoCheck"), on);
    emit settingsChanged();
}

bool UpdateChecker::isNewer(const QString &tag, const QString &current)
{
    QString t = tag.trimmed();
    if (t.startsWith(QLatin1Char('v'), Qt::CaseInsensitive))
        t.remove(0, 1);
    qsizetype suffix = 0;
    const QVersionNumber latest = QVersionNumber::fromString(t, &suffix);
    if (latest.isNull() || suffix != t.size())  // "1.2.3-rc1" etc. are not offered
        return false;
    return QVersionNumber::compare(latest, QVersionNumber::fromString(current)) > 0;
}

void UpdateChecker::checkOnStartup()
{
    if (!m_autoCheck)
        return;
    if (m_lastChecked.isValid() && m_lastChecked.secsTo(QDateTime::currentDateTimeUtc()) < kAutoIntervalSecs)
        return;
    start(false);
}

void UpdateChecker::check()
{
    start(true);
}

void UpdateChecker::start(bool manual)
{
    if (m_reply)
        return;
    if (!m_url.isValid() || m_url.isEmpty()) {
        m_error = tr("No update URL configured in this build");
        emit stateChanged();
        emit checkFinished(false);
        return;
    }
    QNetworkRequest req(m_url);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Instaprobe/%1").arg(m_current));
    req.setRawHeader("Accept", "application/vnd.github+json");
    req.setTransferTimeout(kTimeoutMs);
    m_error.clear();
    m_reply = m_nam.get(req);
    connect(m_reply, &QNetworkReply::finished, this, [this, manual] { finished(manual); });
    emit stateChanged();
}

void UpdateChecker::finished(bool manual)
{
    QNetworkReply *reply = m_reply;
    m_reply = nullptr;
    reply->deleteLater();

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (reply->error() != QNetworkReply::NoError) {
        m_error = status == 404 ? tr("No published release yet") : reply->errorString();
        emit stateChanged();
        emit checkFinished(false);
        return;
    }

    const QJsonObject o = QJsonDocument::fromJson(reply->readAll()).object();
    const QString tag = o.value(QStringLiteral("tag_name")).toString();
    if (tag.isEmpty() || o.value(QStringLiteral("draft")).toBool() || o.value(QStringLiteral("prerelease")).toBool()) {
        m_error = tr("Unexpected reply from the update server");
        emit stateChanged();
        emit checkFinished(false);
        return;
    }

    m_lastChecked = QDateTime::currentDateTimeUtc();
    QSettings s;
    s.setValue(QStringLiteral("updates/lastChecked"), m_lastChecked);

    m_latest = tag.startsWith(QLatin1Char('v')) ? tag.mid(1) : tag;
    m_releaseUrl = QUrl(o.value(QStringLiteral("html_url")).toString());
    m_notes = o.value(QStringLiteral("body")).toString();
    m_available = isNewer(tag, m_current);
    emit stateChanged();
    emit checkFinished(true);

    const bool skipped = s.value(QStringLiteral("updates/skipVersion")).toString() == m_latest;
    if (m_available && (manual || !skipped))
        emit updateFound(m_latest, m_releaseUrl);
}

void UpdateChecker::skipLatest()
{
    if (!m_latest.isEmpty())
        QSettings().setValue(QStringLiteral("updates/skipVersion"), m_latest);
}

void UpdateChecker::openRelease() const
{
    if (m_releaseUrl.isValid())
        QDesktopServices::openUrl(m_releaseUrl);
}
