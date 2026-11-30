// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// instaprobe - control software for the instaprobe flying-probe ICT.
//
// This program is free software: you can redistribute it and/or modify it
// under the terms of the GNU General Public License as published by the Free
// Software Foundation, either version 3 of the License, or (at your option)
// any later version.
//
// This program is distributed in the hope that it will be useful, but WITHOUT
// ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
// FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
// more details.
//
// You should have received a copy of the GNU General Public License along
// with this program. If not, see <https://www.gnu.org/licenses/>.
#include <QCommandLineParser>
#include <QFileInfo>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSettings>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <csignal>
#include <cstdio>
#include <cstring>

#include "appcontroller.h"

namespace {

// Exit codes of --headless --run.
enum ExitCode { ExitPass = 0, ExitFail = 1, ExitAborted = 2, ExitSetup = 3 };

volatile std::sig_atomic_t g_stopRequested = 0;
extern "C" void onSignal(int)
{
    g_stopRequested = 1;
}

struct Options {
    QCommandLineOption simulate{QStringLiteral("simulate"), QStringLiteral("Connect to the built-in simulator")};
    QCommandLineOption port{QStringLiteral("port"), QStringLiteral("Connect to serial <port> instead of finding the controller"),
                            QStringLiteral("port")};
    QCommandLineOption screenshot{QStringLiteral("screenshot"), QStringLiteral("Save a window screenshot to <file> and quit"),
                                  QStringLiteral("file")};
    QCommandLineOption headless{QStringLiteral("headless"),
                                QStringLiteral("Run without a window; control the tester through the API (docs/API.md)")};
    QCommandLineOption run{QStringLiteral("run"),
                           QStringLiteral("Headless: run the tests once, then exit (0 pass, 1 fail, 2 aborted, 3 setup error)")};
    QCommandLineOption learn{QStringLiteral("learn"), QStringLiteral("Headless --run: learn limits instead of testing")};
    QCommandLineOption serial{QStringLiteral("serial"), QStringLiteral("Headless --run: board serial number"),
                              QStringLiteral("number")};
    QCommandLineOption controller{QStringLiteral("controller"),
                                  QStringLiteral("Use the controller with this USB serial number (e.g. IPC00002) "
                                                 "when several are connected; remembered"),
                                  QStringLiteral("serial")};
    QCommandLineOption apiPort{QStringLiteral("api-port"), QStringLiteral("Headless: API port (default: settings, 8765)"),
                               QStringLiteral("port")};
    QCommandLineOption apiToken{QStringLiteral("api-token"),
                                QStringLiteral("Headless: require this token on API write requests "
                                               "(also INSTAPROBE_API_TOKEN)"),
                                QStringLiteral("token")};
};

void connectMachine(AppController *c, const QCommandLineParser &p, const Options &o)
{
    if (p.isSet(o.controller))
        c->machine()->setPreferredController(p.value(o.controller));
    if (p.isSet(o.simulate))
        c->machine()->connectSimulator();
    else if (p.isSet(o.port))
        c->machine()->connectSerial(p.value(o.port));
    else
        c->machine()->startAutoConnect();  // finds the controller when plugged in
}

bool openFile(AppController *c, const QCommandLineParser &p)
{
    if (p.positionalArguments().isEmpty())
        return true;
    const QString f = p.positionalArguments().first();
    const QUrl url = QUrl::fromLocalFile(QFileInfo(f).absoluteFilePath());
    if (f.endsWith(QLatin1String(".ipp"), Qt::CaseInsensitive))
        return c->openProject(url);
    return c->importBoard(url, QStringLiteral("^TP\\d+"), false, false, true);
}

int runHeadless(QGuiApplication &app, const QCommandLineParser &p, const Options &o)
{
    AppController controller;
    // Headless runs never ask for consent, so they send nothing; the session
    // log file and crash marker are still kept locally.
    controller.telemetry()->startSession();
    QObject::connect(&app, &QCoreApplication::aboutToQuit, controller.telemetry(), &Telemetry::endSession);
    // The log is the console output.
    QObject::connect(controller.log(), &LogModel::added, &app, [](int level, const QString &text) {
        static const char *names[] = {"INFO ", "WARN ", "ERROR"};
        FILE *out = level >= LogModel::Error ? stderr : stdout;
        std::fprintf(out, "%s %s\n", names[std::clamp(level, 0, 2)], qPrintable(text));
        std::fflush(out);
    });
    const QString token = p.value(o.apiToken);
    bool portOk = false;
    const int apiPort = p.value(o.apiPort).toInt(&portOk);
    controller.api()->overrideForSession(true, portOk ? apiPort : -1, token);
    if (!controller.api()->listening() && !p.isSet(o.run)) {
        std::fprintf(stderr, "ERROR the API is not available: %s\n", qPrintable(controller.api()->errorString()));
        return ExitSetup;
    }
    if (controller.api()->token().isEmpty())
        controller.logMessage(LogModel::Warning, QStringLiteral("No API token set: any program on this computer can start tests "
                                                                "(use --api-token or INSTAPROBE_API_TOKEN)"));

    connectMachine(&controller, p, o);
    if (!openFile(&controller, p))
        return ExitSetup;

    TestRunner *runner = controller.runner();
    const bool learn = p.isSet(o.learn);
    // Learned limits must survive the process: save them back to the project.
    QObject::connect(runner, &TestRunner::finished, &app, [&controller, runner](const QString &verdict) {
        if (runner->mode() == TestRunner::Learn && verdict == QLatin1String("LEARNED") &&
            controller.projectFile().isLocalFile())
            controller.saveProject(controller.projectFile());
    });

    if (p.isSet(o.run)) {
        QObject::connect(runner, &TestRunner::finished, &app, [](const QString &verdict) {
            QCoreApplication::exit(verdict == QLatin1String("PASS") || verdict == QLatin1String("LEARNED") ? ExitPass
                                   : verdict == QLatin1String("FAIL")                                     ? ExitFail
                                                                                                          : ExitAborted);
        });
        auto start = [runner, learn, &p, &o, &controller] {
            controller.telemetry()->count(QStringLiteral("headlessRuns"));
            runner->setMode(learn ? TestRunner::Learn : TestRunner::Test);
            runner->setSerialNumber(p.value(o.serial));
            runner->start();
            if (!runner->running())
                QCoreApplication::exit(ExitSetup);  // reason is in the log
        };
        if (controller.machine()->connected()) {
            QTimer::singleShot(0, &app, start);
        } else {
            auto *conn = new QMetaObject::Connection;
            *conn = QObject::connect(controller.machine(), &Machine::connectedChanged, &app, [conn, &controller, start] {
                if (!controller.machine()->connected())
                    return;
                QObject::disconnect(*conn);
                delete conn;
                QTimer::singleShot(0, start);
            });
            QTimer::singleShot(30000, &app, [&controller] {
                if (!controller.machine()->connected()) {
                    controller.logMessage(LogModel::Error, QStringLiteral("No controller connected within 30 s"));
                    QCoreApplication::exit(ExitSetup);
                }
            });
        }
    }

    // Ctrl+C / SIGTERM: finish the current step (probes up), then exit.
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
    QTimer signalPoll;
    QObject::connect(&signalPoll, &QTimer::timeout, &app, [runner] {
        if (!g_stopRequested)
            return;
        g_stopRequested = 0;
        if (runner->running()) {
            std::fprintf(stderr, "Stopping after the current step...\n");
            runner->stop();
            QObject::connect(runner, &TestRunner::finished, [] { QCoreApplication::exit(ExitAborted); });
        } else {
            QCoreApplication::quit();
        }
    });
    signalPoll.start(200);

    return app.exec();
}

}  // namespace

int main(int argc, char *argv[])
{
    // Headless: no window system needed (servers, CI, production PCs).
    bool headless = false;
    for (int i = 1; i < argc; ++i)
        headless |= std::strcmp(argv[i], "--headless") == 0;
    if (headless && !qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "offscreen");

    QGuiApplication app(argc, argv);
    QGuiApplication::setOrganizationName(QStringLiteral("Bitcrush QA FlexCo"));
    QGuiApplication::setOrganizationDomain(QStringLiteral("bitcrushtesting.com"));
    QGuiApplication::setApplicationName(QStringLiteral("Instaprobe"));
    QGuiApplication::setApplicationVersion(QStringLiteral(INSTAPROBE_VERSION));
    AppController::installTranslators(QSettings().value(QStringLiteral("ui/language")).toString());

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Flying-probe ICT control software"));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("file"),
                                 QStringLiteral("Project (.ipp) or KiCad export (.d356, .ipc, .csv) to open"));
    const Options o;
    parser.addOptions({o.simulate, o.port, o.controller, o.screenshot, o.headless, o.run, o.learn, o.serial, o.apiPort,
                       o.apiToken});
    parser.process(app);

    if (parser.isSet(o.headless))
        return runHeadless(app, parser, o);

    QQuickStyle::setStyle(QStringLiteral("Universal"));
    QQmlApplicationEngine engine;
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(-1); },
        Qt::QueuedConnection);
    // Created before the UI, so the session log and crash marker cover
    // everything and Main.qml sees startupPrompts as configured here.
    auto *controller = engine.singletonInstance<AppController *>("Instaprobe", "App");
    if (controller) {
        controller->setStartupPrompts(!parser.isSet(o.screenshot));
        controller->telemetry()->startSession();
        QObject::connect(&app, &QCoreApplication::aboutToQuit, controller->telemetry(), &Telemetry::endSession);
    }
    engine.loadFromModule("Instaprobe", "Main");
    if (engine.rootObjects().isEmpty())
        return -1;

    if (controller) {
        connectMachine(controller, parser, o);
        openFile(controller, parser);
    }

    if (parser.isSet(o.screenshot)) {
        const QString file = parser.value(o.screenshot);
        QTimer::singleShot(2500, &app, [&engine, file] {
            if (auto *w = qobject_cast<QQuickWindow *>(engine.rootObjects().first())) {
                const bool ok = w->grabWindow().save(file);
                QCoreApplication::exit(ok ? 0 : 2);
            } else {
                QCoreApplication::exit(2);
            }
        });
    }

    return app.exec();
}
