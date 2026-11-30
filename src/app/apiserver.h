// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#pragma once

#include <QObject>
#include <QQmlEngine>

#include <memory>
#include <optional>

class QJsonObject;

class AppController;
class QHttpServer;
class QHttpServerRequest;
class QHttpServerResponse;
class QTcpServer;

// Local HTTP/JSON API, used by the KiCad plugin to transfer test points.
// See docs/API.md. Listens on 127.0.0.1 only.
class ApiServer : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Use App.api")
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY changed)
    Q_PROPERTY(int port READ port WRITE setPort NOTIFY changed)
    Q_PROPERTY(bool listening READ listening NOTIFY changed)
    Q_PROPERTY(QString url READ url NOTIFY changed)
    Q_PROPERTY(QString errorString READ errorString NOTIFY changed)
    // Optional access token; when set, every POST needs "Authorization: Bearer <token>".
    Q_PROPERTY(QString token READ token WRITE setToken NOTIFY changed)

   public:
    static constexpr int kDefaultPort = 8765;
    static constexpr int kMaxTestPoints = 50000;

    explicit ApiServer(AppController *app, QObject *parent = nullptr);
    ~ApiServer() override;

    bool enabled() const { return m_enabled; }
    void setEnabled(bool enabled);
    int port() const { return m_port; }
    void setPort(int port);
    bool listening() const;
    // Actual port; differs from port() when port() is 0 (tests).
    int boundPort() const;
    QString url() const;
    QString errorString() const { return m_error; }
    QString token() const { return m_token; }
    void setToken(const QString &token);
    // Headless mode: token/port from the command line, not saved.
    void overrideForSession(bool enabled, int port, const QString &token);

    // Start/stop according to enabled/port. Called at startup.
    void restart();

   signals:
    void changed();
    void testPointsReceived(const QString &source, int count);

   private:
    QHttpServerResponse status() const;
    QHttpServerResponse testPoints() const;
    QHttpServerResponse results() const;
    QHttpServerResponse postTestPoints(const QJsonObject &body);
    QJsonObject runStatusObject() const;
    QJsonObject statusObject() const;
    QHttpServerResponse runStatus() const;
    QHttpServerResponse postRun(const QJsonObject &body);
    QHttpServerResponse postProject(const QJsonObject &body);
    QHttpServerResponse postConnect(const QJsonObject &body);
    // Common checks for write requests; returns an error response or nothing.
    std::optional<QHttpServerResponse> rejectPost(const QHttpServerRequest &req, QJsonObject *body) const;
    void save() const;

    AppController *m_app;
    std::unique_ptr<QHttpServer> m_http;
    QTcpServer *m_tcp = nullptr;  // owned by m_http after bind()
    bool m_enabled = true;
    int m_port = kDefaultPort;
    QString m_error;
    QString m_token;
    bool m_sessionOverride = false;
};
