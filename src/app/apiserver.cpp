// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#include "apiserver.h"

#include <QHttpServer>
#include <QHttpServerRequest>
#include <QHttpServerResponse>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QFileInfo>
#include <QTcpServer>
#include <QUrl>

#include "appcontroller.h"
#include "protocol.h"

using namespace instaprobe;
using StatusCode = QHttpServerResponse::StatusCode;

static QHttpServerResponse error(StatusCode code, const QString &message)
{
    return QHttpServerResponse(QJsonObject{{QStringLiteral("ok"), false}, {QStringLiteral("error"), message}}, code);
}

// Browsers attach an Origin header; refusing those stops web pages from
// talking to the tester through the user's browser.
static bool fromBrowser(const QHttpServerRequest &req)
{
    return !req.value("Origin").isEmpty();
}

ApiServer::ApiServer(AppController *app, QObject *parent) : QObject(parent), m_app(app)
{
    QSettings s;
    m_enabled = s.value(QStringLiteral("api/enabled"), true).toBool();
    m_port = s.value(QStringLiteral("api/port"), kDefaultPort).toInt();
    m_token = s.value(QStringLiteral("api/token")).toString();
    if (qEnvironmentVariableIsSet("INSTAPROBE_API_TOKEN"))
        m_token = qEnvironmentVariable("INSTAPROBE_API_TOKEN");
}

void ApiServer::setToken(const QString &token)
{
    if (token == m_token)
        return;
    m_token = token;
    save();
    emit changed();
}

void ApiServer::overrideForSession(bool enabled, int port, const QString &token)
{
    m_sessionOverride = true;
    m_enabled = enabled;
    if (port >= 0)
        m_port = port;
    if (!token.isEmpty())
        m_token = token;
    restart();
}

ApiServer::~ApiServer() = default;

void ApiServer::save() const
{
    if (m_sessionOverride)
        return;  // command-line settings are not persisted
    QSettings s;
    s.setValue(QStringLiteral("api/enabled"), m_enabled);
    s.setValue(QStringLiteral("api/port"), m_port);
    s.setValue(QStringLiteral("api/token"), m_token);
}

void ApiServer::setEnabled(bool enabled)
{
    if (enabled == m_enabled)
        return;
    m_enabled = enabled;
    save();
    restart();
}

void ApiServer::setPort(int port)
{
    port = std::clamp(port, 0, 65535);
    if (port == m_port)
        return;
    m_port = port;
    save();
    restart();
}

bool ApiServer::listening() const
{
    return m_tcp && m_tcp->isListening();
}

int ApiServer::boundPort() const
{
    return listening() ? m_tcp->serverPort() : 0;
}

QString ApiServer::url() const
{
    return listening() ? QStringLiteral("http://127.0.0.1:%1/api/v1").arg(boundPort()) : QString();
}

void ApiServer::restart()
{
    m_http.reset();
    m_tcp = nullptr;
    m_error.clear();

    if (m_enabled) {
        m_http = std::make_unique<QHttpServer>();
        QHttpServer *http = m_http.get();

        auto get = [http](const QString &path, auto handler) {
            http->route(path, QHttpServerRequest::Method::Get, [handler](const QHttpServerRequest &req) {
                return fromBrowser(req) ? error(StatusCode::Forbidden, QStringLiteral("browser requests are not allowed"))
                                        : handler();
            });
        };
        auto post = [this, http](const QString &path, auto handler) {
            http->route(path, QHttpServerRequest::Method::Post, [this, handler](const QHttpServerRequest &req) {
                QJsonObject body;
                if (auto rejected = rejectPost(req, &body))
                    return std::move(*rejected);
                return handler(body);
            });
        };

        get(QStringLiteral("/api/v1/status"), [this] { return status(); });
        get(QStringLiteral("/api/v1/testpoints"), [this] { return testPoints(); });
        get(QStringLiteral("/api/v1/results"), [this] { return results(); });
        get(QStringLiteral("/api/v1/run"), [this] { return runStatus(); });

        post(QStringLiteral("/api/v1/testpoints"), [this](const QJsonObject &b) { return postTestPoints(b); });
        post(QStringLiteral("/api/v1/project"), [this](const QJsonObject &b) { return postProject(b); });
        post(QStringLiteral("/api/v1/project/save"), [this](const QJsonObject &b) {
            // {"path": "/abs/board.ipp"}; without a path the current project file is overwritten.
            const QString path = b.value(QStringLiteral("path")).toString(m_app->projectFile().toLocalFile());
            if (path.isEmpty() || !QFileInfo(path).isAbsolute())
                return error(StatusCode::BadRequest, QStringLiteral("\"path\" (absolute) is required for a new project"));
            if (!m_app->saveProject(QUrl::fromLocalFile(path)))
                return error(StatusCode::InternalServerError, QStringLiteral("could not save %1, see the log").arg(path));
            return status();
        });
        post(QStringLiteral("/api/v1/connect"), [this](const QJsonObject &b) { return postConnect(b); });
        post(QStringLiteral("/api/v1/run"), [this](const QJsonObject &b) { return postRun(b); });
        post(QStringLiteral("/api/v1/run/pause"), [this](const QJsonObject &) {
            m_app->runner()->pause();
            return runStatus();
        });
        post(QStringLiteral("/api/v1/run/resume"), [this](const QJsonObject &) {
            m_app->runner()->resume();
            return runStatus();
        });
        post(QStringLiteral("/api/v1/run/stop"), [this](const QJsonObject &) {
            m_app->runner()->stop();  // after the current step, probes up
            return runStatus();
        });
        post(QStringLiteral("/api/v1/stop"), [this](const QJsonObject &) {
            m_app->runner()->stop();
            m_app->machine()->emergencyStop();  // halt all gantries now
            m_app->logMessage(LogModel::Warning, tr("Emergency stop requested over the API"));
            return QHttpServerResponse(QJsonObject{{QStringLiteral("ok"), true}});
        });
        http->setMissingHandler(this, [](const QHttpServerRequest &, QHttpServerResponder &responder) {
            responder.sendResponse(error(StatusCode::NotFound, QStringLiteral("unknown endpoint")));
        });

        auto *tcp = new QTcpServer();
        if (!tcp->listen(QHostAddress::LocalHost, quint16(m_port)) || !http->bind(tcp)) {
            m_error = tcp->errorString();
            delete tcp;
            m_http.reset();
            m_app->logMessage(LogModel::Warning, tr("API server could not listen on port %1: %2").arg(m_port).arg(m_error));
        } else {
            m_tcp = tcp;  // now owned by the QHttpServer
            m_app->logMessage(LogModel::Info, tr("API listening on %1").arg(url()));
        }
    }
    emit changed();
}

QHttpServerResponse ApiServer::status() const
{
    return QHttpServerResponse(statusObject());
}

QJsonObject ApiServer::statusObject() const
{
    return QJsonObject{
        {QStringLiteral("ok"), true},
        {QStringLiteral("app"), QStringLiteral("instaprobe")},
        {QStringLiteral("version"), m_app->version()},
        {QStringLiteral("apiVersion"), 1},
        {QStringLiteral("project"), m_app->projectName()},
        {QStringLiteral("testPoints"), m_app->testPoints()->count()},
        {QStringLiteral("tests"), m_app->testSteps()->count()},
        {QStringLiteral("headCount"), m_app->settings()->headCount()},
        {QStringLiteral("connected"), m_app->machine()->connected()},
        {QStringLiteral("port"), m_app->machine()->connected() ? m_app->machine()->linkName() : QString()},
        {QStringLiteral("controllerSerial"), m_app->machine()->controllerSerial()},
        {QStringLiteral("running"), m_app->runner()->running()},
    };
}

QHttpServerResponse ApiServer::testPoints() const
{
    QJsonArray arr;
    for (const TestPoint &p : m_app->testPoints()->points())
        arr.append(p.toJson());
    return QHttpServerResponse(QJsonObject{{QStringLiteral("ok"), true},
                                           {QStringLiteral("project"), m_app->projectName()},
                                           {QStringLiteral("testPoints"), arr}});
}

QHttpServerResponse ApiServer::results() const
{
    const TestPointList &pts = m_app->testPoints()->points();
    auto label = [&pts](int i) { return i >= 0 && i < pts.size() ? pts[i].label : QStringLiteral("REF"); };
    QJsonArray arr;
    for (const TestStep &s : m_app->testSteps()->steps()) {
        QJsonObject o = s.toJson(true);
        o[QStringLiteral("pointA")] = label(s.pointA);
        o[QStringLiteral("pointB")] = label(s.pointB);
        arr.append(o);
    }
    const TestRunner *r = m_app->runner();
    return QHttpServerResponse(QJsonObject{{QStringLiteral("ok"), true},
                                           {QStringLiteral("verdict"), r->verdict()},
                                           {QStringLiteral("serialNumber"), r->serialNumber()},
                                           {QStringLiteral("pass"), r->passCount()},
                                           {QStringLiteral("fail"), r->failCount()},
                                           {QStringLiteral("error"), r->errorCount()},
                                           {QStringLiteral("steps"), arr}});
}

std::optional<QHttpServerResponse> ApiServer::rejectPost(const QHttpServerRequest &req, QJsonObject *body) const
{
    if (fromBrowser(req))
        return error(StatusCode::Forbidden, QStringLiteral("browser requests are not allowed"));
    if (!m_token.isEmpty() && req.value("Authorization") != QByteArray("Bearer ") + m_token.toUtf8())
        return error(StatusCode::Unauthorized, QStringLiteral("missing or wrong API token"));
    // A JSON content type cannot be sent cross-origin without a preflight,
    // which this server never answers.
    if (!req.value("Content-Type").toLower().startsWith("application/json"))
        return error(StatusCode::UnsupportedMediaType, QStringLiteral("Content-Type must be application/json"));
    if (req.body().trimmed().isEmpty())
        return std::nullopt;  // commands without parameters
    QJsonParseError perr{};
    const QJsonDocument doc = QJsonDocument::fromJson(req.body(), &perr);
    if (perr.error != QJsonParseError::NoError || !doc.isObject())
        return error(StatusCode::BadRequest, QStringLiteral("invalid JSON: %1").arg(perr.errorString()));
    *body = doc.object();
    return std::nullopt;
}

QHttpServerResponse ApiServer::postTestPoints(const QJsonObject &body)
{
    if (m_app->runner()->running())
        return error(StatusCode::Conflict, QStringLiteral("a test is running; stop it before transferring test points"));
    const QJsonArray arr = body.value(QStringLiteral("testPoints")).toArray();
    if (arr.isEmpty())
        return error(StatusCode::BadRequest, QStringLiteral("testPoints must be a non-empty array"));
    if (arr.size() > kMaxTestPoints)
        return error(StatusCode::PayloadTooLarge, QStringLiteral("at most %1 test points").arg(kMaxTestPoints));

    TestPointList points;
    points.reserve(arr.size());
    for (int i = 0; i < arr.size(); ++i) {
        const QJsonObject o = arr[i].toObject();
        if (!o.value(QStringLiteral("x")).isDouble() || !o.value(QStringLiteral("y")).isDouble() ||
            o.value(QStringLiteral("reference")).toString().isEmpty())
            return error(StatusCode::BadRequest,
                         QStringLiteral("testPoints[%1]: reference, x and y (mm) are required").arg(i));
        TestPoint p = TestPoint::fromJson(o);
        if (p.padSize <= 0)
            p.padSize = 1.0;
        points.append(p);
    }

    const QString source = body.value(QStringLiteral("source")).toString(QStringLiteral("API"));
    const QString project = body.value(QStringLiteral("project")).toString();
    const QString origin = QStringLiteral("%1 via API").arg(source);
    const int tests = m_app->loadTestPoints(points, body.value(QStringLiteral("file")).toString(source), project, origin);
    emit testPointsReceived(source, int(points.size()));

    return QHttpServerResponse(QJsonObject{{QStringLiteral("ok"), true},
                                           {QStringLiteral("testPoints"), int(points.size())},
                                           {QStringLiteral("tests"), tests},
                                           {QStringLiteral("project"), m_app->projectName()}},
                               StatusCode::Ok);
}

QHttpServerResponse ApiServer::runStatus() const
{
    return QHttpServerResponse(runStatusObject());
}

QJsonObject ApiServer::runStatusObject() const
{
    const TestRunner *r = m_app->runner();
    const int cur = r->currentStep();
    const QString step = r->running() && cur >= 0 && cur < m_app->testSteps()->count()
                             ? m_app->testSteps()->step(cur).name : QString();
    return QJsonObject{
        {QStringLiteral("ok"), true},
        {QStringLiteral("running"), r->running()},
        {QStringLiteral("paused"), r->paused()},
        {QStringLiteral("mode"), r->mode() == TestRunner::Learn ? QStringLiteral("learn") : QStringLiteral("test")},
        {QStringLiteral("serialNumber"), r->serialNumber()},
        {QStringLiteral("progress"), r->progress()},
        {QStringLiteral("currentStep"), step},
        {QStringLiteral("total"), r->totalCount()},
        {QStringLiteral("pass"), r->passCount()},
        {QStringLiteral("fail"), r->failCount()},
        {QStringLiteral("error"), r->errorCount()},
        {QStringLiteral("elapsed"), r->elapsed()},
        {QStringLiteral("verdict"), r->verdict()},
    };
}

QHttpServerResponse ApiServer::postRun(const QJsonObject &body)
{
    TestRunner *r = m_app->runner();
    if (r->running())
        return error(StatusCode::Conflict, QStringLiteral("a test is already running"));
    if (!m_app->machine()->connected())
        return error(StatusCode::Conflict, QStringLiteral("not connected to the machine"));
    if (m_app->testSteps()->count() == 0)
        return error(StatusCode::Conflict, QStringLiteral("no tests: load a project or transfer test points first"));
    const QString mode = body.value(QStringLiteral("mode")).toString(QStringLiteral("test"));
    if (mode != QLatin1String("test") && mode != QLatin1String("learn"))
        return error(StatusCode::BadRequest, QStringLiteral("mode must be \"test\" or \"learn\""));
    r->setMode(mode == QLatin1String("learn") ? TestRunner::Learn : TestRunner::Test);
    r->setSerialNumber(body.value(QStringLiteral("serialNumber")).toString());
    r->start();
    if (!r->running())
        return error(StatusCode::Conflict, QStringLiteral("the test could not be started, see the log"));
    return QHttpServerResponse(runStatusObject(), StatusCode::Accepted);
}

QHttpServerResponse ApiServer::postProject(const QJsonObject &body)
{
    if (m_app->runner()->running())
        return error(StatusCode::Conflict, QStringLiteral("a test is running"));
    const QString path = body.value(QStringLiteral("path")).toString();
    if (path.isEmpty() || !QFileInfo(path).isAbsolute() || !QFileInfo::exists(path))
        return error(StatusCode::BadRequest, QStringLiteral("\"path\" must be an existing absolute file path"));
    const QUrl url = QUrl::fromLocalFile(path);
    const bool ok = path.endsWith(QLatin1String(".ipp"), Qt::CaseInsensitive)
                        ? m_app->openProject(url)
                        : m_app->importBoard(url, body.value(QStringLiteral("referenceFilter")).toString(QStringLiteral("^TP\\d+")),
                                             false, false, true);
    if (!ok)
        return error(StatusCode::BadRequest, QStringLiteral("could not load %1, see the log").arg(path));
    return status();
}

QHttpServerResponse ApiServer::postConnect(const QJsonObject &body)
{
    if (m_app->runner()->running())
        return error(StatusCode::Conflict, QStringLiteral("a test is running"));
    const QString target = body.value(QStringLiteral("target")).toString(QStringLiteral("auto"));
    Machine *m = m_app->machine();
    if (target == QLatin1String("simulator")) {
        m->connectSimulator();
    } else if (target == QLatin1String("auto")) {
        if (!m->connected())
            m->findController();  // asynchronous; poll /status
        return QHttpServerResponse(statusObject(), StatusCode::Accepted);
    } else {
        // A controller serial (IPC00002) or a port name.
        const QString port = m->portForSerial(target);
        if (port.isEmpty() && target.startsWith(protocol::kUsbSerialPrefix, Qt::CaseInsensitive))
            return error(StatusCode::NotFound, QStringLiteral("no controller with serial %1 is connected").arg(target));
        if (m->connected())
            m->disconnectLink();
        if (!m->connectSerial(port.isEmpty() ? target : port))
            return error(StatusCode::BadRequest, QStringLiteral("cannot open %1").arg(target));
    }
    return status();
}
