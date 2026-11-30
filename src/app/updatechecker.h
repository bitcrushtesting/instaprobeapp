// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#pragma once

#include <QDateTime>
#include <QNetworkAccessManager>
#include <QObject>
#include <QQmlEngine>
#include <QUrl>

// Checks the project's GitHub releases for a newer version.
//
// Only the latest *published* release is considered (GitHub's
// /releases/latest skips drafts and pre-releases). The request carries no
// user data: just "Instaprobe/<version>" as User-Agent, as GitHub requires.
class UpdateChecker : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Use App.updates")
    Q_PROPERTY(bool autoCheck READ autoCheck WRITE setAutoCheck NOTIFY settingsChanged)
    Q_PROPERTY(bool checking READ checking NOTIFY stateChanged)
    Q_PROPERTY(bool updateAvailable READ updateAvailable NOTIFY stateChanged)
    Q_PROPERTY(QString currentVersion READ currentVersion CONSTANT)
    Q_PROPERTY(QString latestVersion READ latestVersion NOTIFY stateChanged)
    Q_PROPERTY(QUrl releaseUrl READ releaseUrl NOTIFY stateChanged)
    Q_PROPERTY(QString releaseNotes READ releaseNotes NOTIFY stateChanged)
    Q_PROPERTY(QString errorString READ errorString NOTIFY stateChanged)
    Q_PROPERTY(QDateTime lastChecked READ lastChecked NOTIFY stateChanged)

   public:
    explicit UpdateChecker(const QString &currentVersion, QObject *parent = nullptr);

    bool autoCheck() const { return m_autoCheck; }
    void setAutoCheck(bool on);
    bool checking() const { return m_reply != nullptr; }
    bool updateAvailable() const { return m_available; }
    QString currentVersion() const { return m_current; }
    QString latestVersion() const { return m_latest; }
    QUrl releaseUrl() const { return m_releaseUrl; }
    QString releaseNotes() const { return m_notes; }
    QString errorString() const { return m_error; }
    QDateTime lastChecked() const { return m_lastChecked; }

    // API endpoint; defaults to the build's INSTAPROBE_UPDATE_URL, can be
    // overridden with the INSTAPROBE_UPDATE_URL environment variable.
    QUrl url() const { return m_url; }
    void setUrl(const QUrl &url) { m_url = url; }

    // Automatic check: at most once a day and only if enabled.
    Q_INVOKABLE void checkOnStartup();
    // Explicit check from the UI; also reports versions the user skipped.
    Q_INVOKABLE void check();
    // Don't announce the current latest version again.
    Q_INVOKABLE void skipLatest();
    Q_INVOKABLE void openRelease() const;

    // "v1.2.3" / "1.2.3" newer than `current`? Exposed for tests.
    static bool isNewer(const QString &tag, const QString &current);

   signals:
    void settingsChanged();
    void stateChanged();
    // A newer version that the user has not skipped (or any newer one on a manual check).
    void updateFound(const QString &version, const QUrl &url);
    void checkFinished(bool ok);

   private:
    void start(bool manual);
    void finished(bool manual);

    QNetworkAccessManager m_nam;
    QNetworkReply *m_reply = nullptr;
    QUrl m_url;
    QString m_current;
    bool m_autoCheck = false;
    bool m_available = false;
    QString m_latest;
    QUrl m_releaseUrl;
    QString m_notes;
    QString m_error;
    QDateTime m_lastChecked;
};
