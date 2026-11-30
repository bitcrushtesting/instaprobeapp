// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#pragma once

#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QQmlEngine>
#include <QStringList>
#include <QUrl>
#include <QVariantMap>

class LogModel;
class MachineSettings;
class UpdateChecker;

// Consent, anonymous usage statistics and problem reports; App.telemetry in
// QML. What is sent, and when, is documented in docs/PRIVACY.md; the wire
// format for the receiving server in docs/TELEMETRY.md.
//
// Nothing leaves the PC without consent:
//  * The user is asked once (consentNeeded). Every choice defaults to off,
//    and headless runs never ask, so they never send anything.
//  * Usage statistics are a fixed set of counters (kUsageCounters) plus the
//    app/OS versions and the machine setup, sent at most once a day with a
//    random installation id. Turning them off deletes the id and the counters.
//  * Problem reports are only ever sent by the user from the report form,
//    which shows the exact payload first. After an abnormal exit the next
//    start offers one (if the user allowed that offer).
class Telemetry : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Use App.telemetry")
    Q_PROPERTY(bool consentNeeded READ consentNeeded NOTIFY consentChanged)
    Q_PROPERTY(bool usageEnabled READ usageEnabled WRITE setUsageEnabled NOTIFY consentChanged)
    Q_PROPERTY(bool crashOfferEnabled READ crashOfferEnabled WRITE setCrashOfferEnabled NOTIFY consentChanged)
    Q_PROPERTY(QDateTime consentDate READ consentDate NOTIFY consentChanged)
    // An endpoint is built in (or set via INSTAPROBE_TELEMETRY_URL).
    Q_PROPERTY(bool configured READ configured NOTIFY endpointChanged)
    Q_PROPERTY(QString endpoint READ endpointText NOTIFY endpointChanged)
    Q_PROPERTY(bool previousSessionCrashed READ previousSessionCrashed NOTIFY crashChanged)
    Q_PROPERTY(bool sending READ sending NOTIFY sendingChanged)
    Q_PROPERTY(QDateTime lastUsageSent READ lastUsageSent NOTIFY usageChanged)
    // The local session log, for display.
    Q_PROPERTY(QString logFile READ logFileDisplay CONSTANT)

   public:
    // Bump when the consent dialog asks about something new: everybody is asked again.
    static constexpr int kConsentVersion = 1;
    // The only usage counters that exist. count() ignores any other key.
    static const QStringList kUsageCounters;

    Telemetry(LogModel *log, MachineSettings *settings, UpdateChecker *updates, const QString &appVersion,
              QObject *parent = nullptr);
    ~Telemetry() override;

    bool consentNeeded() const;
    bool usageEnabled() const { return m_usage; }
    void setUsageEnabled(bool on);
    bool crashOfferEnabled() const { return m_crashOffer; }
    void setCrashOfferEnabled(bool on);
    QDateTime consentDate() const { return m_consentDate; }
    bool configured() const { return m_base.isValid() && !m_base.isEmpty(); }
    QString endpointText() const { return m_base.toString(); }
    QUrl endpoint() const { return m_base; }
    void setEndpoint(const QUrl &base);  // tests
    bool previousSessionCrashed() const { return m_crashed; }
    bool sending() const { return m_pending > 0; }
    QDateTime lastUsageSent() const { return m_lastSent; }

    // The answer to the consent dialog: updates, usage statistics, crash offer.
    Q_INVOKABLE void setConsent(bool updates, bool usage, bool crashOffer);

    // Usage counters; no-ops without consent.
    void count(const QString &counter, qint64 n = 1);
    // Sends the collected counters if consent was given, there is something
    // to send and the last batch is a day old (or `force`).
    Q_INVOKABLE void sendUsage(bool force = false);
    // The exact JSON the next usage batch would carry.
    Q_INVOKABLE QString usagePreview() const;
    // Deletes the counters and the installation id.
    Q_INVOKABLE void clearUsageData();

    // Problem reports. `crash`: about the previous, abnormally ended session.
    Q_INVOKABLE QString reportPreview(const QString &description, const QString &contact, bool includeLog,
                                      bool includeConfig, bool crash) const;
    Q_INVOKABLE void sendReport(const QString &description, const QString &contact, bool includeLog,
                                bool includeConfig, bool crash);
    Q_INVOKABLE bool saveReport(const QUrl &file, const QString &description, const QString &contact,
                                bool includeLog, bool includeConfig, bool crash);
    // The crash offer was answered (sent or declined): don't offer it again.
    Q_INVOKABLE void dismissCrash();

    // Crash detection: a marker exists while the app runs. startSession()
    // finds a stale marker from a session that never reached endSession().
    void startSession();
    void endSession();
    QString logFilePath() const;
    QString logFileDisplay() const;

    // Payloads, exposed for tests.
    QJsonObject usagePayload() const;
    QJsonObject reportPayload(const QString &description, const QString &contact, bool includeLog,
                              bool includeConfig, bool crash) const;

   signals:
    void consentChanged();
    void endpointChanged();
    void crashChanged();
    void sendingChanged();
    void usageChanged();
    void reportFinished(bool ok, const QString &message);

   private:
    QJsonObject environment() const;
    QJsonObject machineSetup() const;
    QStringList logTail(bool previousSession) const;
    QString redact(QString text) const;
    void post(const QString &path, const QJsonObject &payload, std::function<void(bool, const QString &)> done);
    void appendLog(int level, const QString &text);
    void saveCounters();

    LogModel *m_log;
    MachineSettings *m_settings;
    UpdateChecker *m_updates;
    QString m_version;
    QUrl m_base;
    QNetworkAccessManager m_nam;
    int m_pending = 0;

    int m_consentVersion = 0;
    QDateTime m_consentDate;
    bool m_usage = false;
    bool m_crashOffer = false;
    QString m_installId;
    QVariantMap m_counters;
    QDateTime m_periodStart;
    QDateTime m_lastSent;

    bool m_crashed = false;
    QStringList m_crashLog;  // tail of the crashed session's log
    QElapsedTimer m_session;
    QFile m_logFile;
};
