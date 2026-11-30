// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
//
// End-to-end check of the application logic against the built-in simulator:
// import a real KiCad export, align the board with the head cameras, learn on
// the "golden" simulated board and run a test.
#include <QtTest>

#include <QHttpServer>
#include <QHttpServerResponse>
#include <QNetworkAccessManager>
#include <QTcpServer>
#include <QNetworkReply>

#include "appcontroller.h"
#include "logmodel.h"
#include "updatechecker.h"
#include "telemetry.h"
#include <QDir>
#include <QUuid>
#include "control.qpb.h"
#include "ip_frame.h"
#include "protocol.h"
#include "seriallink.h"

#include <QProtobufSerializer>
#include <QSocketNotifier>

#ifdef Q_OS_UNIX
#include <fcntl.h>
#include <termios.h>
#include <unistd.h>
#if defined(Q_OS_MACOS)
#include <util.h>
#else
#include <pty.h>
#endif
#endif
#include "simulatedlink.h"

using namespace instaprobe;

class TestSimulation : public QObject
{
    Q_OBJECT

   private slots:
    void initTestCase();
    void importAndPlan();
    void alignWithCameras();
    void learnThenTest();
    void detectsWrongAlignment();
    void singleHeadUsesReference();
    void apiTransfersTestPoints();
    void nonContiguousGantries();
    void poweredBoardAborts();
    void updateCheck();
    void classifiesUsbPorts();
    void findsControllerOnSerialPort();
    void choosesBetweenSeveralControllers();
    void apiControlsTestRun();
    void twoReferenceBoards();
    void firmwareDiscovery();
    void telemetryNeedsConsent();
    void probeIoAndDiagnostics();

   private:
    bool waitIdle(int timeoutMs = 20000);
    void alignBoard(int head);
    AppController *app = nullptr;
};

void TestSimulation::initTestCase()
{
    // Keep the developer's real settings untouched.
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("instaprobe-test"));
    QSettings().clear();

    app = new AppController(this);
    // The example board has most test points on the bottom: load it flipped,
    // two upper heads.
    MachineConfig mc = MachineConfig::defaults(2);
    mc.boardSideUp = BoardSide::Bottom;
    mc.settleMs = 0;
    app->settings()->setConfig(mc);
    app->machine()->connectSimulator();
    QVERIFY(app->machine()->connected());
    QVERIFY(app->machine()->simulated());

    // Like the firmware, the simulator refuses to move unreferenced axes.
    QVERIFY(!app->machine()->allHomed());
    QString err;
    bool done = false;
    app->machine()->moveHead(0, QPointF(50, 50), [&](bool ok, const QString &e) {
        done = true;
        QVERIFY(!ok);
        err = e;
    });
    QTRY_VERIFY(done);
    QVERIFY2(err.contains(QLatin1String("not homed")), qPrintable(err));

    app->machine()->homeAll();
    QTRY_VERIFY_WITH_TIMEOUT(app->machine()->allHomed(), 20000);
}

bool TestSimulation::waitIdle(int timeoutMs)
{
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < timeoutMs) {
        QTest::qWait(50);
        bool busy = false;
        for (int h = 0; h < app->settings()->headCount(); ++h)
            busy |= app->machine()->head(h)->busy();
        if (!busy)
            return true;
    }
    return false;
}

void TestSimulation::importAndPlan()
{
    QVERIFY(app->importBoard(QUrl::fromLocalFile(QStringLiteral(EXAMPLES_DIR "/golden_board.d356")),
                             QStringLiteral("^TP\\d+"), false, false, true));
    QCOMPARE(app->testPoints()->count(), 33);
    QVERIFY(app->testSteps()->count() > 10);
    QVERIFY(app->alignmentMirrored());
    // With the board flipped, upper heads cannot reach the top-side TPs:
    // exactly the steps touching one of them stay unplanned.
    const TestPointList &pts = app->testPoints()->points();
    int unplanned = 0;
    for (const TestStep &s : app->testSteps()->steps()) {
        const bool touchesTop = pts[s.pointA].side == BoardSide::Top ||
                                (!s.usesReference() && pts[s.pointB].side == BoardSide::Top);
        QCOMPARE(s.isPlanned(), !touchesTop);
        unplanned += !s.isPlanned();
    }
    QVERIFY(unplanned > 0);
}

// Two-point alignment with the camera of `head`, as an operator would do it.
void TestSimulation::alignBoard(int head)
{
    const QVariantList refs = app->suggestAlignmentPoints();
    QCOMPARE(refs.size(), 2);
    app->clearAlignment();
    for (const QVariant &r : refs) {
        const int point = r.toInt();
        app->moveCameraToPoint(head, point);
        QTest::qWait(100);
        QVERIFY(waitIdle());
        QTest::qWait(250);  // a few simulated frames
        app->camera(head)->detect();
        QVERIFY2(app->camera(head)->detectionFound(), "simulated camera shows no pad");
        QVERIFY(app->addAlignmentReference(point, head, true));
    }
    QVERIFY(app->computeAlignment());
}

void TestSimulation::alignWithCameras()
{
    alignBoard(0);
    if (QTest::currentTestFailed())
        return;
    // The simulated board is rotated by 0.35 degrees and shifted (0.6, -0.45) mm.
    if (app->alignmentRms() >= 0.05)
        qWarning().noquote() << app->log()->toText().right(3000);
    QVERIFY2(app->alignmentRms() < 0.05, qPrintable(QString::number(app->alignmentRms())));
    QVERIFY2(qAbs(app->alignmentRotation() - 0.35) < 0.05, qPrintable(QString::number(app->alignmentRotation())));
}

void TestSimulation::learnThenTest()
{
    TestRunner *r = app->runner();
    QSignalSpy finished(r, &TestRunner::finished);

    r->setMode(TestRunner::Learn);
    r->start();
    QVERIFY(r->running());
    QVERIFY(finished.wait(180000));
    QCOMPARE(finished.last().first().toString(), QStringLiteral("LEARNED"));
    if (r->errorCount() > 0)
        qWarning().noquote() << app->log()->toText().right(3000);
    QCOMPARE(r->errorCount(), 0);
    QCOMPARE(r->passCount(), r->totalCount());

    r->setMode(TestRunner::Test);
    r->setSerialNumber(QStringLiteral("SN-0001"));
    r->start();
    QVERIFY(finished.wait(180000));
    QCOMPARE(finished.last().first().toString(), QStringLiteral("PASS"));
    QCOMPARE(r->failCount(), 0);
    QCOMPARE(r->errorCount(), 0);

    // Every probe ends up raised.
    for (int h = 0; h < 2; ++h)
        QVERIFY(!app->machine()->head(h)->probeDown());

    // The report contains every step.
    QTemporaryDir dir;
    const QString report = dir.filePath(QStringLiteral("r.csv"));
    QVERIFY(app->exportReport(QUrl::fromLocalFile(report)));
    QFile f(report);
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QString text = QString::fromUtf8(f.readAll());
    QVERIFY(text.contains(QLatin1String("# serial,SN-0001")));
    QVERIFY(text.contains(QLatin1String("# verdict,PASS")));
}

void TestSimulation::detectsWrongAlignment()
{
    // Far-off alignment: the camera check must refuse to probe rather than
    // touch down next to the pad.
    app->resetNominalAlignment();
    app->clearAlignment();
    app->addAlignmentReference(0, 0, false);  // camera is not over TP0
    app->computeAlignment();

    TestRunner *r = app->runner();
    QSignalSpy finished(r, &TestRunner::finished);
    r->setMode(TestRunner::Test);
    r->start();
    QVERIFY(finished.wait(180000));
    QCOMPARE(finished.last().first().toString(), QStringLiteral("FAIL"));
    QCOMPARE(r->passCount(), 0);
    QVERIFY(r->errorCount() > 0);
}

void TestSimulation::singleHeadUsesReference()
{
    MachineConfig mc = app->settings()->config();
    mc.headCount = 1;
    app->settings()->setConfig(mc);
    app->generateTests();
    QVERIFY(app->testSteps()->count() > 0);
    for (const TestStep &s : app->testSteps()->steps()) {
        QVERIFY(s.usesReference());
        if (s.isPlanned())
            QCOMPARE(s.headA, 0);
    }
    // Re-align from nominal: the previous test left a deliberately wrong alignment.
    app->resetNominalAlignment();
    app->clearAlignment();
    for (const QVariant &v : app->suggestAlignmentPoints()) {
        app->moveCameraToPoint(0, v.toInt());
        QTest::qWait(100);
        QVERIFY(waitIdle());
        QTest::qWait(250);
        app->camera(0)->detect();
        QVERIFY(app->addAlignmentReference(v.toInt(), 0, true));
    }
    QVERIFY(app->computeAlignment());

    TestRunner *r = app->runner();
    QSignalSpy finished(r, &TestRunner::finished);
    r->setMode(TestRunner::Learn);
    r->start();
    const bool ended = finished.wait(180000);
    if (!ended)
        qWarning().noquote() << app->log()->toText().right(2500);
    QVERIFY(ended);
    if (r->errorCount() > 0)
        qWarning().noquote() << app->log()->toText().right(3000);
    QCOMPARE(r->errorCount(), 0);
    QVERIFY(r->passCount() > 0);
}

// The KiCad plugin's request, as sent by kicad_plugin/client.py.
void TestSimulation::apiTransfersTestPoints()
{
    ApiServer *api = app->api();
    api->setPort(0);  // any free port
    QVERIFY2(api->listening(), qPrintable(api->errorString()));
    const QString base = QStringLiteral("http://127.0.0.1:%1/api/v1").arg(api->boundPort());
    QNetworkAccessManager nam;

    auto send = [&](const QByteArray &body, const QByteArray &contentType, const QByteArray &origin = {}) {
        QNetworkRequest req(QUrl(base + QStringLiteral("/testpoints")));
        req.setHeader(QNetworkRequest::ContentTypeHeader, contentType);
        if (!origin.isEmpty())
            req.setRawHeader("Origin", origin);
        QNetworkReply *reply = nam.post(req, body);
        QSignalSpy done(reply, &QNetworkReply::finished);
        done.wait(5000);
        reply->deleteLater();
        return qMakePair(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),
                         QJsonDocument::fromJson(reply->readAll()).object());
    };

    const QByteArray payload = R"({"source":"KiCad","project":"plugin-board","file":"plugin-board.kicad_pcb",
        "testPoints":[{"reference":"TP1","pin":"1","net":"GND","x":10,"y":-10,"side":"top","padSize":1.0},
                      {"reference":"TP2","pin":"1","net":"VCC","x":20,"y":-10,"side":"top","padSize":1.0},
                      {"reference":"TP3","pin":"1","net":"GND","x":30,"y":-10,"side":"bottom","padSize":1.0}]})";

    QSignalSpy received(api, &ApiServer::testPointsReceived);
    auto [code, reply] = send(payload, "application/json");
    QCOMPARE(code, 200);
    QCOMPARE(reply.value("testPoints").toInt(), 3);
    QCOMPARE(received.count(), 1);
    QCOMPARE(app->testPoints()->count(), 3);
    QCOMPARE(app->projectName(), QStringLiteral("plugin-board"));
    QCOMPARE(app->testPoints()->points()[2].side, BoardSide::Bottom);
    QVERIFY(app->testSteps()->count() > 0);

    // Browser requests and non-JSON bodies are refused, nothing changes.
    QCOMPARE(send(payload, "application/json", "https://example.com").first, 403);
    QCOMPARE(send(payload, "text/plain").first, 415);
    QCOMPARE(send(R"({"testPoints":[{"x":1}]})", "application/json").first, 400);
    QCOMPARE(app->testPoints()->count(), 3);

    // While a test runs the project must not change under the runner.
    MachineConfig mc = app->settings()->config();
    mc.headCount = 2;
    mc.boardSideUp = BoardSide::Top;
    mc.visionCorrection = false;
    app->settings()->setConfig(mc);
    app->generateTests();
    app->runner()->start();
    QVERIFY(app->runner()->running());
    QCOMPARE(send(payload, "application/json").first, 409);
    QSignalSpy finished(app->runner(), &TestRunner::finished);
    app->runner()->stop();
    QVERIFY(finished.count() > 0 || finished.wait(60000));
}

// Gantry positions come from DIP switches: e.g. only 1, 2 and 4 fitted.
void TestSimulation::nonContiguousGantries()
{
    MachineConfig mc = MachineConfig::defaults(4);
    QVERIFY(mc.adoptGantries({1, 2, 4}));
    app->settings()->setConfig(mc);
    // Reconnect: the simulator reports the fitted gantries, the app keeps them.
    app->machine()->connectSimulator();
    QTest::qWait(200);
    QCOMPARE(app->settings()->headCount(), 3);
    QCOMPARE(app->settings()->config().heads[2].gantry, 4);

    // A new connection must home again; a runner start does it by itself.
    QVERIFY(!app->machine()->allHomed());
    app->machine()->homeAll();
    QTRY_VERIFY_WITH_TIMEOUT(app->machine()->allHomed(), 20000);

    // Head slot 2 is gantry 4 (BOT_2): moving it moves gantry 4.
    SimulatedLink *sim = app->machine()->simulator();
    bool done = false, okMove = false;
    app->machine()->moveHead(2, QPointF(150, 100), [&](bool ok, const QString &) { done = true; okMove = ok; });
    QTRY_VERIFY_WITH_TIMEOUT(done, 10000);
    QVERIFY(okMove);
    QVERIFY(QLineF(sim->headPosition(2), QPointF(150, 100)).length() < 0.01);
    QVERIFY(QLineF(app->machine()->head(2)->pos(), QPointF(150, 100)).length() < 0.01);
}

// The reference board refuses resistance measurements on a live circuit.
void TestSimulation::poweredBoardAborts()
{
    MachineConfig mc = MachineConfig::defaults(2);
    mc.boardSideUp = BoardSide::Bottom;
    mc.settleMs = 0;
    app->settings()->setConfig(mc);
    app->machine()->connectSimulator();
    QVERIFY(app->importBoard(QUrl::fromLocalFile(QStringLiteral(EXAMPLES_DIR "/golden_board.d356")),
                             QStringLiteral("^TP\\d+"), false, false, true));
    SimulatedLink *sim = app->machine()->simulator();
    QVERIFY(sim);


    // Powered board: the run stops after the first refused measurement.
    sim->setPowered(true);
    TestRunner *r = app->runner();
    QSignalSpy finished(r, &TestRunner::finished);
    r->setMode(TestRunner::Test);
    r->start();  // homes first
    QVERIFY(finished.wait(180000));
    QCOMPARE(finished.last().first().toString(), QStringLiteral("ABORTED"));
    QVERIFY(app->log()->toText().contains(QLatin1String("board under test is powered")));
    int refused = 0;
    for (const TestStep &s : app->testSteps()->steps())
        refused += s.message.contains(QLatin1String("circuit is powered"));
    QVERIFY(refused >= 1);
    QVERIFY(r->passCount() + r->failCount() + r->errorCount() < r->totalCount());  // stopped early
    sim->setPowered(false);
}

// Update check against a local stand-in for GitHub's /releases/latest.
void TestSimulation::updateCheck()
{
    QVERIFY(UpdateChecker::isNewer(QStringLiteral("v0.3.0"), QStringLiteral("0.2.0")));
    QVERIFY(UpdateChecker::isNewer(QStringLiteral("0.10.0"), QStringLiteral("0.9.9")));
    QVERIFY(!UpdateChecker::isNewer(QStringLiteral("v0.2.0"), QStringLiteral("0.2.0")));
    QVERIFY(!UpdateChecker::isNewer(QStringLiteral("v0.1.9"), QStringLiteral("0.2.0")));
    QVERIFY(!UpdateChecker::isNewer(QStringLiteral("v0.3.0-rc1"), QStringLiteral("0.2.0")));
    QVERIFY(!UpdateChecker::isNewer(QStringLiteral("nightly"), QStringLiteral("0.2.0")));

    QString tag = QStringLiteral("v0.3.0");
    int status = 200;
    QByteArray userAgent;
    QHttpServer server;
    server.route(QStringLiteral("/releases/latest"), [&](const QHttpServerRequest &req) {
        userAgent = req.value("User-Agent");
        if (status != 200)
            return QHttpServerResponse(QHttpServerResponse::StatusCode(status));
        return QHttpServerResponse(QJsonObject{{QStringLiteral("tag_name"), tag},
                                               {QStringLiteral("html_url"), QStringLiteral("https://example.invalid/r")},
                                               {QStringLiteral("body"), QStringLiteral("notes")},
                                               {QStringLiteral("draft"), false},
                                               {QStringLiteral("prerelease"), false}});
    });
    auto *tcp = new QTcpServer();
    QVERIFY(tcp->listen(QHostAddress::LocalHost) && server.bind(tcp));

    UpdateChecker uc(QStringLiteral("0.2.0"));
    uc.setUrl(QUrl(QStringLiteral("http://127.0.0.1:%1/releases/latest").arg(tcp->serverPort())));
    QSignalSpy found(&uc, &UpdateChecker::updateFound);
    QSignalSpy done(&uc, &UpdateChecker::checkFinished);

    uc.check();
    QVERIFY(done.wait(5000));
    QVERIFY(done.last().first().toBool());
    QVERIFY(uc.updateAvailable());
    QCOMPARE(uc.latestVersion(), QStringLiteral("0.3.0"));
    QCOMPARE(found.count(), 1);
    QCOMPARE(userAgent, QByteArray("Instaprobe/0.2.0"));  // no other identifying data

    // Startup checks are rate limited to about once a day.
    uc.setAutoCheck(true);
    const int before = int(done.count());
    uc.checkOnStartup();
    QTest::qWait(300);
    QCOMPARE(int(done.count()), before);

    // Skipped versions are not announced on the next start, but a manual
    // check still shows them.
    uc.skipLatest();
    QSettings().remove(QStringLiteral("updates/lastChecked"));
    {
        UpdateChecker next(QStringLiteral("0.2.0"));  // as after a restart
        next.setUrl(uc.url());
        QSignalSpy nextFound(&next, &UpdateChecker::updateFound);
        QSignalSpy nextDone(&next, &UpdateChecker::checkFinished);
        next.checkOnStartup();
        QVERIFY(nextDone.wait(5000));
        QVERIFY(next.updateAvailable());
        QCOMPARE(nextFound.count(), 0);
        next.check();
        QVERIFY(nextDone.wait(5000));
        QCOMPARE(nextFound.count(), 1);
    }

    // Up to date; server errors are reported, not crashed on.
    tag = QStringLiteral("v0.2.0");
    uc.check();
    QVERIFY(done.wait(5000));
    QVERIFY(!uc.updateAvailable());
    status = 404;
    uc.check();
    QVERIFY(done.wait(5000));
    QVERIFY(!done.last().first().toBool());
    QVERIFY(!uc.errorString().isEmpty());
    QSettings().remove(QStringLiteral("updates"));
}

void TestSimulation::classifiesUsbPorts()
{
    using protocol::PortMatch;
    using protocol::classifyPort;
    // Programmed FT230X: product string (macOS/Linux) or serial prefix (Windows).
    QCOMPARE(classifyPort(true, 0x0403, 0x6015, QStringLiteral("Instaprobe Controller"), QStringLiteral("Bitcrush"),
                          QStringLiteral("IPC00042")), PortMatch::Instaprobe);
    QCOMPARE(classifyPort(true, 0x0403, 0x6015, QStringLiteral("USB Serial Port"), QStringLiteral("FTDI"),
                          QStringLiteral("IPC00042")), PortMatch::Instaprobe);
    // Factory FT230X: only probed when the user asks.
    QCOMPARE(classifyPort(true, 0x0403, 0x6015, QStringLiteral("FT230X Basic UART"), QStringLiteral("FTDI"),
                          QStringLiteral("D30ABCDE")), PortMatch::GenericFt230x);
    // Anything else is never touched.
    QCOMPARE(classifyPort(true, 0x0403, 0x6001, QStringLiteral("FT232R USB UART"), QStringLiteral("FTDI"),
                          QStringLiteral("A12345")), PortMatch::None);
    QCOMPARE(classifyPort(false, 0, 0, QStringLiteral("Bluetooth-Incoming-Port"), QString(), QString()),
             PortMatch::None);
}

#ifdef Q_OS_UNIX
// A stand-in for the main controller on the master side of a pty.
class FakeController : public QObject
{
   public:
    explicit FakeController(int masterFd, bool answer) : m_fd(masterFd), m_answer(answer), m_notifier(masterFd, QSocketNotifier::Read)
    {
        ip_frame_decoder_reset(&m_dec);
        connect(&m_notifier, &QSocketNotifier::activated, this, [this] { onRead(); });
    }
    ~FakeController() override { ::close(m_fd); }
    QStringList commands;

   private:
    void onRead()
    {
        char buf[256];
        const ssize_t n = ::read(m_fd, buf, sizeof buf);
        for (ssize_t i = 0; i < n; ++i) {
            if (ip_frame_feed(&m_dec, uint8_t(buf[i])) != IP_FRAME_COMPLETE)
                continue;
            QProtobufSerializer ser;
            instaprobe::ControlRequest req;
            req.deserialize(&ser, QByteArray(reinterpret_cast<const char *>(m_dec.payload), m_dec.length));
            commands << req.command();
            if (!m_answer)
                continue;  // some other device: stays silent
            instaprobe::ControlResponse resp;
            if (req.command() == protocol::kVersion) {
                resp.setSuccess(true);
                resp.setMessage(protocol::kControllerName);
                resp.setData({{QStringLiteral("firmware"), QStringLiteral("0.9.0")}});
            } else {
                resp.setMessage(QStringLiteral("unknown command"));
            }
            const QByteArray payload = resp.serialize(&ser);
            QByteArray frame(payload.size() + qsizetype(IP_FRAME_OVERHEAD), Qt::Uninitialized);
            const size_t len = ip_frame_encode(reinterpret_cast<const uint8_t *>(payload.constData()), size_t(payload.size()),
                                               reinterpret_cast<uint8_t *>(frame.data()), size_t(frame.size()));
            QVERIFY(::write(m_fd, frame.constData(), len) == ssize_t(len));
        }
    }
    int m_fd;
    bool m_answer;
    QSocketNotifier m_notifier;
    ip_frame_decoder_t m_dec{};
};

static QString makePty(int *master)
{
    int slave = -1;
    char name[128] = {};
    if (::openpty(master, &slave, name, nullptr, nullptr) != 0)
        return {};
    termios t{};
    ::tcgetattr(*master, &t);
    ::cfmakeraw(&t);
    ::tcsetattr(*master, TCSANOW, &t);
    ::close(slave);  // QSerialPort opens it by name
    return QString::fromLocal8Bit(name);
}
#endif

// Auto-detection over a real serial device node: a silent device is skipped,
// the controller is found by its `version` reply.
void TestSimulation::findsControllerOnSerialPort()
{
#ifndef Q_OS_UNIX
    QSKIP("needs a pseudo-terminal");
#else
    Machine *m = app->machine();
    m->disconnectLink();
    int silentFd = -1, controllerFd = -1;
    const QString silent = makePty(&silentFd);
    const QString controller = makePty(&controllerFd);
    QVERIFY(!silent.isEmpty() && !controller.isEmpty());
    FakeController other(silentFd, false);
    FakeController board(controllerFd, true);
    SerialLink::setBaudOverrideForTests(115200);

    QSignalSpy finished(m, &Machine::searchFinished);
    m->probePorts({silent, controller});
    QVERIFY(m->searching());
    QVERIFY(finished.wait(5000));
    QCOMPARE(finished.last().first().toBool(), true);
    QVERIFY(m->connected());
    QVERIFY(!m->simulated());
    QCOMPARE(other.commands.value(0), protocol::kVersion);   // probed, did not answer
    QCOMPARE(board.commands.value(0), protocol::kVersion);
    QTRY_VERIFY(m->firmware().contains(QLatin1String("instaprobe_main")));  // handshake ran on the kept link
    QVERIFY(controller.endsWith(m->linkName()));
    m->disconnectLink();
    SerialLink::setBaudOverrideForTests(0);
#endif
}

// Several testers on one PC: never connect to the wrong controller.
void TestSimulation::choosesBetweenSeveralControllers()
{
    using namespace protocol;
    const QList<PortCandidate> two{{QStringLiteral("cu.A"), QStringLiteral("IPC00001"), PortMatch::Instaprobe},
                                   {QStringLiteral("cu.B"), QStringLiteral("IPC00002"), PortMatch::Instaprobe},
                                   {QStringLiteral("cu.F"), QStringLiteral("D30X"), PortMatch::GenericFt230x},
                                   {QStringLiteral("cu.M"), QStringLiteral("123"), PortMatch::None}};
    // Remembered controller: only its port, wherever it is now.
    QCOMPARE(selectPorts(two, QStringLiteral("IPC00002"), QStringLiteral("cu.A"), true).ports, QStringList{"cu.B"});
    // Two controllers, nothing remembered: ask, probe nothing.
    Selection s = selectPorts(two, QString(), QString(), true);
    QVERIFY(s.ports.isEmpty());
    QCOMPARE(s.ambiguous, QStringList({"cu.A", "cu.B"}));
    // Remembered controller unplugged, two others present: still ask.
    s = selectPorts(two, QStringLiteral("IPC00009"), QString(), false);
    QVERIFY(s.ports.isEmpty() && s.ambiguous.size() == 2);
    // The port used last time decides when no serial is remembered (e.g. older settings).
    QCOMPARE(selectPorts(two, QString(), QStringLiteral("cu.B"), false).ports.first(), QStringLiteral("cu.B"));
    // One controller: connect, even if a different one was remembered (board swapped).
    const QList<PortCandidate> one{two[0], two[2], two[3]};
    QCOMPARE(selectPorts(one, QStringLiteral("IPC00009"), QString(), false).ports, QStringList{"cu.A"});
    // Generic FT230X only on explicit request, never other devices.
    QCOMPARE(selectPorts({two[2], two[3]}, QString(), QString(), false).ports, QStringList{});
    QCOMPARE(selectPorts({two[2], two[3]}, QString(), QString(), true).ports, QStringList{"cu.F"});
}

// Headless operation: load, start, watch and stop a run over the API.
void TestSimulation::apiControlsTestRun()
{
    MachineConfig mc = MachineConfig::defaults(2);
    mc.boardSideUp = BoardSide::Bottom;
    mc.settleMs = 0;
    app->settings()->setConfig(mc);
    app->machine()->connectSimulator();

    ApiServer *api = app->api();
    api->overrideForSession(true, 0, QStringLiteral("t0ken"));
    QVERIFY(api->listening());
    const QString base = QStringLiteral("http://127.0.0.1:%1/api/v1").arg(api->boundPort());
    QNetworkAccessManager nam;
    auto call = [&](const QByteArray &verb, const QString &path, const QByteArray &body, bool withToken = true) {
        QNetworkRequest req(QUrl(base + path));
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        if (withToken)
            req.setRawHeader("Authorization", "Bearer t0ken");
        QNetworkReply *reply = verb == "GET" ? nam.get(req) : nam.post(req, body);
        QSignalSpy done(reply, &QNetworkReply::finished);
        done.wait(5000);
        reply->deleteLater();
        return qMakePair(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),
                         QJsonDocument::fromJson(reply->readAll()).object());
    };

    const QByteArray project = QJsonDocument(QJsonObject{
        {QStringLiteral("path"), QStringLiteral(EXAMPLES_DIR "/golden_board.d356")}}).toJson();
    QCOMPARE(call("POST", QStringLiteral("/project"), project, false).first, 401);  // token required
    QCOMPARE(call("GET", QStringLiteral("/run"), {}, false).first, 200);           // reads stay open
    auto [code, st] = call("POST", QStringLiteral("/project"), project);
    QCOMPARE(code, 200);
    QVERIFY(st.value(QStringLiteral("tests")).toInt() > 0);

    QCOMPARE(call("POST", QStringLiteral("/run"), R"({"mode":"burn-in"})").first, 400);
    auto [started, run] = call("POST", QStringLiteral("/run"), R"({"mode":"test","serialNumber":"API-1"})");
    QCOMPARE(started, 202);
    QCOMPARE(run.value(QStringLiteral("running")).toBool(), true);
    QCOMPARE(run.value(QStringLiteral("serialNumber")).toString(), QStringLiteral("API-1"));
    QCOMPARE(call("POST", QStringLiteral("/run"), R"({"mode":"test"})").first, 409);      // already running
    QCOMPARE(call("POST", QStringLiteral("/testpoints"), R"({"testPoints":[]})").first, 409);  // project locked

    QSignalSpy finished(app->runner(), &TestRunner::finished);
    QCOMPARE(call("POST", QStringLiteral("/run/stop"), {}).first, 200);
    QVERIFY(finished.count() > 0 || finished.wait(60000));
    auto [c2, after] = call("GET", QStringLiteral("/run"), {});
    QCOMPARE(after.value(QStringLiteral("running")).toBool(), false);
    QCOMPARE(after.value(QStringLiteral("verdict")).toString(), QStringLiteral("ABORTED"));
    for (int h = 0; h < 2; ++h)
        QVERIFY(!app->machine()->head(h)->probeDown());
    QCOMPARE(call("POST", QStringLiteral("/stop"), {}).first, 200);  // emergency stop is always accepted
}

// Full setup: four gantries, two reference boards (9: gantries 1+2, 10: 3+4).
void TestSimulation::twoReferenceBoards()
{
    MachineConfig mc = MachineConfig::defaults(4);
    mc.settleMs = 0;
    app->settings()->setConfig(mc);
    app->machine()->connectSimulator();
    QVERIFY(app->importBoard(QUrl::fromLocalFile(QStringLiteral(EXAMPLES_DIR "/golden_board.d356")),
                             QStringLiteral("^TP\\d+"), false, false, true));
    Machine *m = app->machine();
    SimulatedLink *sim = m->simulator();

    // Both boards reported by the controller and online.
    QTRY_COMPARE(m->referenceBoards().size(), 2);
    for (const QVariant &b : m->referenceBoards())
        QTRY_VERIFY(b.toMap().value(QStringLiteral("online")).toBool() || (m->refreshReferenceBoards(), false));

    // A measurement never spans the two boards.
    LinkReply r;
    bool done = false;
    sim->request(protocol::kMeasRead, {{QStringLiteral("mode"), QStringLiteral("res")}, {QStringLiteral("a"), QStringLiteral("1")},
                                       {QStringLiteral("b"), QStringLiteral("3")}},
                 [&](const LinkReply &x) { r = x; done = true; });
    QTRY_VERIFY(done);
    QVERIFY(!r.ok);
    QCOMPARE(r.message, QStringLiteral("contacts on different measurement boards"));

    // External meter routing.
    m->connectMeter(QStringLiteral("3"), QStringLiteral("ref"));
    QTRY_COMPARE(m->meterRoute(), QStringLiteral("3,ref"));
    m->releaseMeter();
    QTRY_COMPARE(m->meterRoute(), QString());

    // Every planned step stays on one board; bottom pads are measured by the lower heads.
    int lowerSteps = 0;
    for (const TestStep &s : app->testSteps()->steps()) {
        if (!s.isPlanned())
            continue;
        QVERIFY(s.usesReference() || app->settings()->config().canMeasurePair(s.headA, s.headB));
        lowerSteps += s.headA >= 2;
    }
    QVERIFY(lowerSteps > 0);

    // Align (the 1.27 mm pads are ambiguous otherwise), learn on the golden
    // board, then test: no rejected measurements anywhere.
    app->machine()->homeAll();
    QTest::qWait(100);
    QVERIFY(waitIdle(60000));
    alignBoard(0);
    if (QTest::currentTestFailed())
        return;
    TestRunner *run = app->runner();
    QSignalSpy finished(run, &TestRunner::finished);
    run->setMode(TestRunner::Learn);
    run->start();
    QVERIFY(finished.wait(300000));
    if (run->errorCount() > 0)
        qWarning().noquote() << app->log()->toText().right(2500);
    QCOMPARE(run->errorCount(), 0);
    run->setMode(TestRunner::Test);
    run->start();
    QVERIFY(finished.wait(300000));
    if (finished.last().first().toString() != QLatin1String("PASS")) {
        for (const TestStep &s : app->testSteps()->steps())
            if (s.isPlanned() && s.status != StepStatus::Pass)
                qWarning().noquote() << s.name << stepStatusToString(s.status) << s.measured << s.minValue << s.maxValue << s.message;
    }
    QCOMPARE(finished.last().first().toString(), QStringLiteral("PASS"));
}

// The firmware dialog lists every board the controller reports.
void TestSimulation::firmwareDiscovery()
{
    MachineConfig mc = MachineConfig::defaults(4);
    app->settings()->setConfig(mc);
    app->machine()->connectSimulator();
    QTRY_VERIFY(!app->machine()->boardSerial().isEmpty());  // version handshake done
    FirmwareUpdater *u = app->updater();
    u->discover();
    QTRY_VERIFY(!u->discovering());

    auto devices = [u] {
        QMap<QString, QVariantMap> byKey;
        for (const QVariant &v : u->devices())
            byKey.insert(v.toMap().value(QStringLiteral("key")).toString(), v.toMap());
        return byKey;
    };
    // Current controller firmware: every node from sys.nodes, with versions.
    QMap<QString, QVariantMap> byKey = devices();
    QVERIFY(byKey.value(QStringLiteral("main:0")).value(QStringLiteral("detail")).toString().contains(QLatin1String("IPM-SIM-0001")));
    for (int n = 1; n <= 4; ++n) {
        QVERIFY(byKey.value(QStringLiteral("gantry:%1").arg(n)).value(QStringLiteral("updatable")).toBool());
        const QVariantMap probe = byKey.value(QStringLiteral("probe:%1").arg(4 + n));
        QVERIFY(probe.value(QStringLiteral("updatable")).toBool());  // probe heads have the CAN bootloader now
        QCOMPARE(probe.value(QStringLiteral("image")).toString(), QStringLiteral("instaprobe_probe.bin"));
        QVERIFY(probe.value(QStringLiteral("detail")).toString().contains(QLatin1String("1.2")));
    }
    QCOMPARE(byKey.value(QStringLiteral("reference:9")).value(QStringLiteral("image")).toString(),
             QStringLiteral("instaprobe_reference.bin"));
    QVERIFY(byKey.contains(QStringLiteral("reference:10")));
    QCOMPARE(byKey.size(), 1 + 4 + 4 + 2);

    // Older controller firmware without sys.nodes: gantry.info / meas.info,
    // probe heads listed but not updatable over CAN.
    app->machine()->simulator()->setLegacyFirmware(true);
    u->discover();
    QTRY_VERIFY(!u->discovering());
    byKey = devices();
    QCOMPARE(byKey.size(), 1 + 4 + 4 + 2);
    QVERIFY(byKey.value(QStringLiteral("gantry:1")).value(QStringLiteral("updatable")).toBool());
    QVERIFY(!byKey.value(QStringLiteral("probe:5")).value(QStringLiteral("updatable")).toBool());
    app->machine()->simulator()->setLegacyFirmware(false);

    // Images of another board are refused before anything is sent.
    QVERIFY(!FirmwareUpdater::imageMismatch(QStringLiteral("reference"), QStringLiteral("/fw/instaprobe_gantry.bin")).isEmpty());
    QVERIFY(!FirmwareUpdater::imageMismatch(QStringLiteral("gantry"), QStringLiteral("instaprobe_gantry_bl.bin")).isEmpty());
    QVERIFY(FirmwareUpdater::imageMismatch(QStringLiteral("gantry"), QStringLiteral("instaprobe_gantry.bin")).isEmpty());
    QVERIFY(FirmwareUpdater::imageMismatch(QStringLiteral("gantry"), QStringLiteral("gantry-1.3.bin")).isEmpty());
    QVERIFY(FirmwareUpdater::imageMismatch(QStringLiteral("bootloader"), QStringLiteral("instaprobe_reference.bin")).isEmpty());
    QVERIFY(!FirmwareUpdater::imageMismatch(QStringLiteral("bootloader"), QStringLiteral("instaprobe_main.bin")).isEmpty());
    QVERIFY(FirmwareUpdater::imageMismatch(QStringLiteral("bootloader"), QStringLiteral("instaprobe_probe.bin")).isEmpty());
    QVERIFY(!FirmwareUpdater::imageMismatch(QStringLiteral("probe"), QStringLiteral("instaprobe_gantry.bin")).isEmpty());
    QSignalSpy finished(u, &FirmwareUpdater::finished);
    u->updateDevice(byKey.value(QStringLiteral("probe:5")), QUrl::fromLocalFile(QStringLiteral("/fw/instaprobe_probe.bin")), {}, false);
    QCOMPARE(finished.count(), 1);
    QCOMPARE(finished.last().first().toBool(), false);
    QVERIFY(!u->busy());
}

// Usage statistics and problem reports: nothing without consent, only the
// documented fields, and the user's home folder never leaves the PC.
void TestSimulation::telemetryNeedsConsent()
{
    QList<QJsonObject> usage, reports;
    QHttpServer server;
    server.route(QStringLiteral("/v1/usage"), QHttpServerRequest::Method::Post, [&](const QHttpServerRequest &req) {
        usage.append(QJsonDocument::fromJson(req.body()).object());
        return QHttpServerResponse(QHttpServerResponse::StatusCode::NoContent);
    });
    server.route(QStringLiteral("/v1/reports"), QHttpServerRequest::Method::Post, [&](const QHttpServerRequest &req) {
        reports.append(QJsonDocument::fromJson(req.body()).object());
        return QHttpServerResponse(QHttpServerResponse::StatusCode::Created);
    });
    auto *tcp = new QTcpServer();
    QVERIFY(tcp->listen(QHostAddress::LocalHost) && server.bind(tcp));

    QSettings().remove(QStringLiteral("privacy"));
    QSettings().remove(QStringLiteral("usage"));
    LogModel log;
    UpdateChecker updates(QStringLiteral("0.2.0"));
    Telemetry t(&log, app->settings(), &updates, QStringLiteral("0.2.0"));
    t.setEndpoint(QUrl(QStringLiteral("http://127.0.0.1:%1/v1").arg(tcp->serverPort())));

    // Fresh install: asks first, everything off, nothing counted or sent.
    QVERIFY(t.consentNeeded());
    QVERIFY(!t.usageEnabled());
    QVERIFY(!updates.autoCheck());
    t.count(QStringLiteral("runsTest"));
    t.sendUsage(true);
    QTest::qWait(300);
    QVERIFY(usage.isEmpty());
    QVERIFY(t.usagePayload().value(QStringLiteral("counters")).toObject().isEmpty());

    // Consent to usage statistics only.
    t.setConsent(false, true, false);
    QVERIFY(!t.consentNeeded());
    QVERIFY(!updates.autoCheck());
    const QString id = t.usagePayload().value(QStringLiteral("installId")).toString();
    QVERIFY(!QUuid::fromString(id).isNull());
    t.count(QStringLiteral("runsTest"), 3);
    t.count(QStringLiteral("verdictPass"), 2);
    t.count(QStringLiteral("boardName"));  // not a known counter: ignored
    t.sendUsage(false);                    // first batch not due yet (period just started)
    QTest::qWait(300);
    QVERIFY(usage.isEmpty());
    t.sendUsage(true);
    QTRY_COMPARE(usage.size(), 1);
    const QJsonObject u = usage.first();
    QCOMPARE(u.value(QStringLiteral("installId")).toString(), id);
    const QJsonObject counters = u.value(QStringLiteral("counters")).toObject();
    QCOMPARE(counters.keys(), (QStringList{QStringLiteral("runsTest"), QStringLiteral("verdictPass")}));
    QCOMPARE(counters.value(QStringLiteral("runsTest")).toInt(), 3);
    const QStringList topLevel = u.keys();
    QCOMPARE(QSet<QString>(topLevel.cbegin(), topLevel.cend()),
             (QSet<QString>{QStringLiteral("schema"), QStringLiteral("installId"), QStringLiteral("periodStart"),
                            QStringLiteral("periodEnd"), QStringLiteral("environment"), QStringLiteral("setup"),
                            QStringLiteral("counters")}));
    QTRY_VERIFY(t.usagePayload().value(QStringLiteral("counters")).toObject().isEmpty());  // reset after sending

    // Problem report: home folder redacted, contact only if given.
    log.add(LogModel::Info, QStringLiteral("Opened %1/boards/x.ipp").arg(QDir::homePath()));
    QSignalSpy finished(&t, &Telemetry::reportFinished);
    t.sendReport(QStringLiteral("probe 2 does not home"), QString(), true, true, false);
    QTRY_COMPARE(finished.count(), 1);
    QVERIFY(finished.first().first().toBool());
    QCOMPARE(reports.size(), 1);
    const QJsonObject r = reports.first();
    QCOMPARE(r.value(QStringLiteral("kind")).toString(), QStringLiteral("problem"));
    QVERIFY(!r.contains(QStringLiteral("contact")));
    const QString logText = QJsonDocument(r.value(QStringLiteral("log")).toArray()).toJson();
    QVERIFY(logText.contains(QLatin1String("~/boards/x.ipp")));
    QVERIFY(!logText.contains(QDir::homePath()));
    QVERIFY(!QJsonDocument(t.reportPayload({}, {}, false, false, false)).toJson().contains("\"log\""));

    // Withdrawing consent deletes the id and the counters.
    t.count(QStringLiteral("runsLearn"));
    t.setUsageEnabled(false);
    QVERIFY(t.usagePayload().value(QStringLiteral("installId")).toString().isEmpty());
    QVERIFY(QSettings().value(QStringLiteral("usage/installId")).toString().isEmpty());
    t.sendUsage(true);
    QTest::qWait(300);
    QCOMPARE(usage.size(), 1);

    // Crash detection: a session that never ended is reported, with its log.
    {
        LogModel crashedLog;
        Telemetry crashed(&crashedLog, app->settings(), nullptr, QStringLiteral("0.2.0"));
        crashed.startSession();
        crashedLog.add(LogModel::Error, QStringLiteral("last words"));
        QVERIFY(!crashed.previousSessionCrashed());
        // no endSession(): as if the process died here
    }
    LogModel nextLog;
    Telemetry next(&nextLog, app->settings(), nullptr, QStringLiteral("0.2.0"));
    next.startSession();
    QVERIFY(next.previousSessionCrashed());
    const QJsonObject crashReport = next.reportPayload({}, {}, true, false, true);
    QCOMPARE(crashReport.value(QStringLiteral("kind")).toString(), QStringLiteral("crash"));
    QVERIFY(QJsonDocument(crashReport.value(QStringLiteral("log")).toArray()).toJson().contains("last words"));
    next.endSession();
    LogModel cleanLog;
    Telemetry clean(&cleanLog, app->settings(), nullptr, QStringLiteral("0.2.0"));
    clean.startSession();
    QVERIFY(!clean.previousSessionCrashed());
    clean.endSession();
}

// Probe head light, needle rotation, output and extension UART; controller
// self-test, production data and node list.
void TestSimulation::probeIoAndDiagnostics()
{
    MachineConfig mc = MachineConfig::defaults(2);
    mc.settleMs = 0;
    app->settings()->setConfig(mc);
    Machine *m = app->machine();
    m->connectSimulator();
    QTRY_VERIFY(!m->boardSerial().isEmpty());
    QCOMPARE(m->boardSerial(), QStringLiteral("IPM-SIM-0001"));
    QCOMPARE(m->hardwareRevision(), QStringLiteral("B"));
    QSignalSpy errors(m, &Machine::error);

    // Rotation needs homing (which homes the rotation too).
    HeadState *h = m->head(0);
    m->rotate(0, 30);
    QTRY_COMPARE(errors.count(), 1);
    QVERIFY(errors.last().first().toString().contains(QLatin1String("rotation not homed")));
    m->homeAll();
    QTRY_VERIFY_WITH_TIMEOUT(m->allHomed(), 20000);
    m->rotate(0, 37.5);
    QTRY_VERIFY(h->angleKnown() && qAbs(h->angle() - 37.5) < 1e-6);
    m->rotate(0, 0);
    QTRY_VERIFY(qAbs(h->angle()) < 1e-6);
    // Never with the needle in the board.
    m->setProbe(0, true);
    QTRY_VERIFY(h->probeDown() && !h->busy());
    m->rotate(0, 90);
    QTRY_COMPARE(errors.count(), 2);
    QVERIFY(errors.last().first().toString().contains(QLatin1String("probe is down")));
    m->setProbe(0, false);
    QTRY_VERIFY(!h->probeDown() && !h->busy());
    // A turned needle's tip is off the axis: no touching down until it is back at 0°.
    m->rotate(0, 45);
    QTRY_VERIFY(qAbs(h->angle() - 45) < 1e-6);
    m->setProbe(0, true);
    QTRY_COMPARE(errors.count(), 3);
    QVERIFY(errors.last().first().toString().contains(QLatin1String("needle not at home angle")));
    QVERIFY(!h->probeDown());
    m->rotate(0, 0);
    QTRY_VERIFY(qAbs(h->angle()) < 1e-6);

    m->setLight(0, true, 60);
    QTRY_VERIFY(h->light());
    m->setLight(0, false);
    QTRY_VERIFY(!h->light());
    m->setDout(1, 25);
    QTRY_COMPARE(m->head(1)->dout(), 25);

    // Extension UART, looped back in the simulator; longer data is split
    // into 15-byte requests.
    QSignalSpy rx(m, &Machine::uartReceived);
    m->uartSend(0, QStringLiteral("x"), false);
    QTRY_COMPARE(errors.count(), 4);
    QVERIFY(errors.last().first().toString().contains(QLatin1String("uart is off")));
    m->uartConfigure(0, 115200);
    const QString msg = QStringLiteral("*IDN? from the instaprobe head\n");
    m->uartSend(0, msg, false);
    QTest::qWait(50);
    m->uartPoll(0);
    QString got;
    QTRY_VERIFY((got = [&] { QString t; for (const auto &a : rx) t += a.at(1).toString(); return t; }()) == msg);
    QCOMPARE(rx.first().first().toInt(), 0);
    m->uartSend(0, QStringLiteral("00 ff 7f"), true);
    QTest::qWait(50);
    m->uartPoll(0);
    QTRY_VERIFY(rx.last().at(2).toString() == QLatin1String("00 ff 7f"));

    // Diagnostics.
    QSignalSpy selftest(m, &Machine::selfTestFinished);
    m->runSelfTest();
    QTRY_COMPARE(selftest.count(), 1);
    QCOMPARE(selftest.first().at(1).toString(), QStringLiteral("pass"));
    QCOMPARE(selftest.first().at(2).toList().size(), 7);
    QSignalSpy pdb(m, &Machine::productionDataRead);
    m->readProductionData();
    QTRY_COMPARE(pdb.count(), 1);
    QCOMPARE(pdb.first().at(1).toMap().value(QStringLiteral("serial")).toString(), QStringLiteral("IPM-SIM-0001"));
    QSignalSpy nodes(m, &Machine::nodesListed);
    m->listNodes();
    QTRY_COMPARE(nodes.count(), 1);
    QCOMPARE(nodes.first().at(1).toList().size(), 2 + 2 + 1);  // 2 gantries, 2 probe heads, 1 reference board
    QCOMPARE(nodes.first().at(1).toList().first().toMap().value(QStringLiteral("type")).toString(), QStringLiteral("gantry"));
}

QTEST_MAIN(TestSimulation)
#include "tst_simulation.moc"
