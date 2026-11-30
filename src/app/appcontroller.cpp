// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#include "appcontroller.h"

#include <QCameraDevice>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QCoreApplication>
#include <QLibraryInfo>
#include <QLineF>
#include <QLocale>
#include <QSettings>
#include <QTranslator>
#include <QMediaDevices>
#include <QPainter>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>

#include <cmath>

#include "kicadimport.h"
#include "simulatedlink.h"
#include "simview.h"

using namespace instaprobe;

static constexpr int kProjectFormatVersion = 1;

static QString localPath(const QUrl &url)
{
    return url.isLocalFile() ? url.toLocalFile() : url.toString();
}

AppController::AppController(QObject *parent)
    : QObject(parent),
      m_settings(new MachineSettings(this)),
      m_log(new LogModel(this)),
      m_machine(new Machine(m_settings, this)),
      m_points(new TestPointModel(this)),
      m_steps(new TestStepModel(this))
{
    for (int i = 0; i < kMaxHeads; ++i)
        m_cameras[i] = new HeadCamera(i, this);

    TestRunner::Context ctx;
    ctx.machine = m_machine;
    ctx.settings = m_settings;
    ctx.points = m_points;
    ctx.steps = m_steps;
    ctx.transform = [this] { return m_transform; };
    ctx.camera = [this](int h) { return camera(h); };
    ctx.log = [this](int level, const QString &text) { logMessage(level, text); };
    m_runner = new TestRunner(ctx, this);

    connect(m_log, &LogModel::added, this, [this](int level, const QString &text) {
        if (level >= LogModel::Warning)
            emit notify(level, text);
    });
    connect(m_machine, &Machine::error, this, [this](const QString &e) { logMessage(LogModel::Error, e); });
    connect(m_machine, &Machine::info, this, [this](const QString &e) { logMessage(LogModel::Info, e); });
    connect(m_machine, &Machine::connectedChanged, this, [this] {
        configureCameras();
        updateSimulation();
    });
    connect(m_points, &TestPointModel::pointsChanged, this, [this] {
        setDirty();
        emit boardChanged();
        emit resultsChanged();
        updateSimulation();
    });
    connect(m_steps, &TestStepModel::stepsChanged, this, [this] {
        if (!m_runner->running())
            setDirty();
        emit resultsChanged();
    });

    BoardSide lastSide = m_settings->config().boardSideUp;
    connect(m_settings, &MachineSettings::changed, this, [this, lastSide]() mutable {
        configureCameras();
        if (m_settings->config().boardSideUp != lastSide) {
            lastSide = m_settings->config().boardSideUp;
            logMessage(LogModel::Info, tr("Board side changed, alignment reset to nominal"));
            m_simTruth = BoardTransform();
            resetNominalAlignment();
        } else if (m_steps->count() > 0) {
            planTests();
        }
        updateSimulation();
    });
    connect(m_runner, &TestRunner::finished, this, &AppController::autoSaveReport);

    configureCameras();
    newProject();
    logMessage(LogModel::Info, tr("Instaprobe %1 ready").arg(version()));

    m_api = new ApiServer(this, this);
    m_api->restart();

    m_updates = new UpdateChecker(version(), this);
    connect(m_updates, &UpdateChecker::updateFound, this, [this](const QString &v) {
        logMessage(LogModel::Info, tr("Instaprobe %1 is available").arg(v));
    });

    m_updater = new FirmwareUpdater(m_machine, this);
    connect(m_updater, &FirmwareUpdater::message, this, [this](int level, const QString &text) {
        logMessage(level, text);
    });

    // Usage statistics (no-ops unless the user agreed; see Telemetry).
    m_telemetry = new Telemetry(m_log, m_settings, m_updates, version(), this);
    connect(m_machine, &Machine::connectedChanged, this, [this] {
        if (m_machine->connected())
            m_telemetry->count(m_machine->simulated() ? QStringLiteral("simulatorConnections")
                                                      : QStringLiteral("hardwareConnections"));
    });
    connect(m_runner, &TestRunner::finished, this, [this](const QString &verdict) {
        m_telemetry->count(m_runner->mode() == TestRunner::Learn ? QStringLiteral("runsLearn") : QStringLiteral("runsTest"));
        if (verdict == QLatin1String("PASS"))
            m_telemetry->count(QStringLiteral("verdictPass"));
        else if (verdict == QLatin1String("FAIL"))
            m_telemetry->count(QStringLiteral("verdictFail"));
        else if (verdict == QLatin1String("ABORTED"))
            m_telemetry->count(QStringLiteral("verdictAborted"));
        m_telemetry->count(QStringLiteral("stepsRun"), m_runner->passCount() + m_runner->failCount() + m_runner->errorCount());
    });
    connect(m_api, &ApiServer::testPointsReceived, this, [this] { m_telemetry->count(QStringLiteral("importsKicadPlugin")); });
    connect(m_updater, &FirmwareUpdater::finished, this, [this](bool ok) {
        if (ok)
            m_telemetry->count(QStringLiteral("firmwareUpdates"));
    });
    connect(m_machine, &Machine::emergencyStopRequested, this, [this] { m_telemetry->count(QStringLiteral("emergencyStops")); });
}

AppController::~AppController() = default;

QString AppController::version() const
{
    return QStringLiteral(INSTAPROBE_VERSION);
}

HeadCamera *AppController::camera(int head) const
{
    return head >= 0 && head < kMaxHeads ? m_cameras[head] : nullptr;
}

void AppController::logMessage(int level, const QString &text)
{
    m_log->add(LogModel::Level(std::clamp(level, 0, 2)), text);
}

void AppController::setDirty(bool dirty)
{
    if (dirty == m_dirty)
        return;
    m_dirty = dirty;
    emit projectChanged();
}

// ---------------------------------------------------------------------------
// Board view

QRectF AppController::boardBounds() const
{
    const TestPointList &pts = m_points->points();
    if (pts.isEmpty())
        return QRectF(0, -100, 100, 100);
    double x0 = pts[0].position.x(), x1 = x0, y0 = pts[0].position.y(), y1 = y0;
    for (const TestPoint &p : pts) {
        x0 = std::min(x0, p.position.x());
        x1 = std::max(x1, p.position.x());
        y0 = std::min(y0, p.position.y());
        y1 = std::max(y1, p.position.y());
    }
    const double m = 3.0;
    return QRectF(x0 - m, y0 - m, std::max(x1 - x0, 1.0) + 2 * m, std::max(y1 - y0, 1.0) + 2 * m);
}

QVariantList AppController::boardPoints() const
{
    QVariantList out;
    const TestPointList &pts = m_points->points();
    out.reserve(pts.size());
    for (const TestPoint &p : pts)
        out.append(QVariantMap{{QStringLiteral("x"), p.position.x()},
                               {QStringLiteral("y"), p.position.y()},
                               {QStringLiteral("label"), p.label},
                               {QStringLiteral("net"), p.net},
                               {QStringLiteral("side"), int(p.side)},
                               {QStringLiteral("size"), p.padSize},
                               {QStringLiteral("enabled"), p.enabled}});
    return out;
}

QVariantList AppController::pointStatus() const
{
    // 0 untested, 1 pass, 2 fail, 3 error, 4 running. Worst result wins.
    QVector<int> st(m_points->count(), 0);
    auto merge = [&st](int idx, StepStatus s) {
        if (idx < 0 || idx >= st.size())
            return;
        int v = 0;
        switch (s) {
        case StepStatus::Pass:
            v = 1;
            break;
        case StepStatus::Fail:
            v = 2;
            break;
        case StepStatus::Error:
            v = 3;
            break;
        case StepStatus::Running:
            v = 4;
            break;
        default:
            return;
        }
        if (v == 4 || st[idx] == 0 || (st[idx] != 4 && v > st[idx]))
            st[idx] = v;
    };
    for (const TestStep &s : m_steps->steps()) {
        merge(s.pointA, s.status);
        merge(s.pointB, s.status);
    }
    QVariantList out;
    out.reserve(st.size());
    for (int v : st)
        out.append(v);
    return out;
}

void AppController::setSelectedPoint(int index)
{
    if (index == m_selectedPoint)
        return;
    m_selectedPoint = index;
    emit selectedPointChanged();
}

// ---------------------------------------------------------------------------
// Project

void AppController::newProject()
{
    m_points->setPoints({});
    m_steps->setSteps({});
    m_projectName = tr("Untitled");
    m_projectFile.clear();
    m_sourceFile.clear();
    m_alignmentRefs.clear();
    m_simTruth = BoardTransform();
    resetNominalAlignment();
    m_dirty = false;
    emit projectChanged();
}

bool AppController::importBoard(const QUrl &file, const QString &referenceFilter, bool includeVias, bool csvInches,
                                bool csvValueAsNet)
{
    ImportOptions opt;
    opt.referenceFilter = referenceFilter;
    opt.includeVias = includeVias;
    opt.csvInches = csvInches;
    opt.csvValueAsNet = csvValueAsNet;
    const QString path = localPath(file);
    const ImportResult r = KicadImport::importFile(path, opt);
    if (!r.ok()) {
        logMessage(LogModel::Error, tr("Import failed: %1").arg(r.error));
        return false;
    }
    if (r.points.isEmpty()) {
        logMessage(LogModel::Error, tr("No test points in %1 (reference filter '%2')")
                                        .arg(QFileInfo(path).fileName(), referenceFilter));
        return false;
    }
    for (const QString &w : r.warnings)
        logMessage(LogModel::Info, w);
    loadTestPoints(r.points, path, QFileInfo(path).completeBaseName(),
                   QStringLiteral("%1 (%2)").arg(QFileInfo(path).fileName(), r.format));
    m_telemetry->count(r.format == QLatin1String("IPC-D-356") ? QStringLiteral("importsIpcD356")
                                                              : QStringLiteral("importsPositionFile"));
    return true;
}

int AppController::loadTestPoints(TestPointList points, const QString &source, const QString &projectName,
                                  const QString &origin)
{
    assignLabels(points);
    m_steps->setSteps({});
    m_points->setPoints(points);
    m_sourceFile = source;
    m_projectName = projectName.isEmpty() ? tr("Untitled") : projectName;
    m_projectFile.clear();
    m_alignmentRefs.clear();
    m_simTruth = BoardTransform();
    resetNominalAlignment();
    setSelectedPoint(-1);
    emit projectChanged();
    logMessage(LogModel::Info, tr("Imported %1 test points from %2").arg(points.size()).arg(origin));
    generateTests();
    return int(m_steps->count());
}

bool AppController::openProject(const QUrl &file)
{
    const QString path = localPath(file);
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        logMessage(LogModel::Error, tr("Cannot open %1: %2").arg(path, f.errorString()));
        return false;
    }
    QJsonParseError err{};
    const QJsonObject o = QJsonDocument::fromJson(f.readAll(), &err).object();
    if (err.error != QJsonParseError::NoError || o.value(QStringLiteral("format")) != QLatin1String("instaprobe-project")) {
        logMessage(LogModel::Error, tr("%1 is not an instaprobe project").arg(path));
        return false;
    }
    if (o.value(QStringLiteral("version")).toInt() > kProjectFormatVersion)
        logMessage(LogModel::Warning, tr("Project was written by a newer version"));

    TestPointList pts;
    for (const QJsonValue &v : o.value(QStringLiteral("testPoints")).toArray())
        pts.append(TestPoint::fromJson(v.toObject()));
    assignLabels(pts);
    TestStepList steps;
    for (const QJsonValue &v : o.value(QStringLiteral("steps")).toArray())
        steps.append(TestStep::fromJson(v.toObject()));

    m_points->setPoints(pts);
    m_projectName = o.value(QStringLiteral("name")).toString(QFileInfo(path).completeBaseName());
    m_sourceFile = o.value(QStringLiteral("source")).toString();
    m_projectFile = QUrl::fromLocalFile(path);
    m_alignmentRefs.clear();
    m_simTruth = BoardTransform();
    if (o.value(QStringLiteral("transform")).isObject())
        setTransform(BoardTransform::fromJson(o.value(QStringLiteral("transform")).toObject()),
                     o.value(QStringLiteral("aligned")).toBool(), o.value(QStringLiteral("alignmentRms")).toDouble());
    else
        resetNominalAlignment();
    TestPlanner::plan(steps, pts, m_transform, m_settings->config());
    m_steps->setSteps(steps);
    initSimTruth();
    updateSimulation();
    m_dirty = false;
    emit projectChanged();
    logMessage(LogModel::Info, tr("Opened %1: %2 test points, %3 tests").arg(m_projectName).arg(pts.size()).arg(steps.size()));
    m_telemetry->count(QStringLiteral("projectsOpened"));
    return true;
}

bool AppController::saveProject(const QUrl &file)
{
    const QString path = localPath(file);
    QJsonArray pts;
    for (const TestPoint &p : m_points->points())
        pts.append(p.toJson());
    QJsonArray steps;
    for (const TestStep &s : m_steps->steps())
        steps.append(s.toJson(false));
    const QJsonObject o{{QStringLiteral("format"), QStringLiteral("instaprobe-project")},
                        {QStringLiteral("version"), kProjectFormatVersion},
                        {QStringLiteral("name"), m_projectName},
                        {QStringLiteral("source"), m_sourceFile},
                        {QStringLiteral("transform"), m_transform.toJson()},
                        {QStringLiteral("aligned"), m_aligned},
                        {QStringLiteral("alignmentRms"), m_alignmentRms},
                        {QStringLiteral("testPoints"), pts},
                        {QStringLiteral("steps"), steps}};
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(o).toJson()) < 0 || !f.commit()) {
        logMessage(LogModel::Error, tr("Cannot save %1: %2").arg(path, f.errorString()));
        return false;
    }
    m_projectFile = QUrl::fromLocalFile(path);
    m_projectName = QFileInfo(path).completeBaseName();
    m_dirty = false;
    emit projectChanged();
    logMessage(LogModel::Info, tr("Saved %1").arg(path));
    return true;
}

static QString csvField(const QString &s)
{
    if (s.contains(QLatin1Char(',')) || s.contains(QLatin1Char('"')) || s.contains(QLatin1Char('\n')))
        return QLatin1Char('"') + QString(s).replace(QLatin1Char('"'), QStringLiteral("\"\"")) + QLatin1Char('"');
    return s;
}

static QString csvNumber(double v)
{
    if (std::isnan(v))
        return {};
    if (std::isinf(v))
        return v > 0 ? QStringLiteral("inf") : QStringLiteral("-inf");
    return QString::number(v, 'g', 9);
}

bool AppController::writeReport(const QString &path) const
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    const TestPointList &pts = m_points->points();
    QString out;
    out += QStringLiteral("# instaprobe %1 test report\n").arg(version());
    out += QStringLiteral("# project,%1\n").arg(csvField(m_projectName));
    out += QStringLiteral("# serial,%1\n").arg(csvField(m_runner->serialNumber()));
    out += QStringLiteral("# date,%1\n").arg(QDateTime::currentDateTime().toString(Qt::ISODate));
    out += QStringLiteral("# machine,%1\n").arg(csvField(m_machine->linkName() + QLatin1Char(' ') + m_machine->firmware()));
    out += QStringLiteral("# controller,%1\n").arg(csvField(m_machine->controllerSerial()));
    out += QStringLiteral("# verdict,%1\n").arg(m_runner->verdict());
    out += QStringLiteral("# pass,%1,fail,%2,error,%3\n")
               .arg(m_runner->passCount())
               .arg(m_runner->failCount())
               .arg(m_runner->errorCount());
    out += QStringLiteral("step,name,kind,point_a,net_a,point_b,net_b,head_a,head_b,min,max,measured,unit,status,message\n");
    int n = 0;
    for (const TestStep &s : m_steps->steps()) {
        auto label = [&](int i) { return i >= 0 && i < pts.size() ? pts[i].label : QStringLiteral("REF"); };
        auto net = [&](int i) {
            return i >= 0 && i < pts.size() ? pts[i].net : m_settings->config().referenceNet;
        };
        const QStringList row{QString::number(++n),
                              csvField(s.name),
                              testKindToString(s.kind),
                              csvField(label(s.pointA)),
                              csvField(net(s.pointA)),
                              csvField(label(s.pointB)),
                              csvField(net(s.pointB)),
                              s.headA >= 0 ? QString::number(s.headA + 1) : QString(),
                              s.headB >= 0 ? QString::number(s.headB + 1) : (s.usesReference() ? QStringLiteral("ref") : QString()),
                              csvNumber(s.minValue),
                              csvNumber(s.maxValue),
                              csvNumber(s.measured),
                              testKindUnit(s.kind) == QStringLiteral("Ω") ? QStringLiteral("ohm") : QStringLiteral("V"),
                              stepStatusToString(s.status),
                              csvField(s.message)};
        out += row.join(QLatin1Char(',')) + QLatin1Char('\n');
    }
    f.write(out.toUtf8());
    return f.commit();
}

bool AppController::exportReport(const QUrl &file)
{
    const QString path = localPath(file);
    if (!writeReport(path)) {
        logMessage(LogModel::Error, tr("Cannot write report %1").arg(path));
        return false;
    }
    logMessage(LogModel::Info, tr("Report written to %1").arg(path));
    return true;
}

void AppController::autoSaveReport(const QString &verdict)
{
    if (verdict == QLatin1String("ABORTED") || !m_projectFile.isLocalFile())
        return;
    QDir dir = QFileInfo(m_projectFile.toLocalFile()).dir();
    if (!dir.mkpath(QStringLiteral("reports")) || !dir.cd(QStringLiteral("reports")))
        return;
    QString serial = m_runner->serialNumber();
    serial.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_.-]")), QStringLiteral("_"));
    const QString name = QStringLiteral("%1_%2_%3.csv")
                             .arg(m_projectName, serial.isEmpty() ? QStringLiteral("noserial") : serial,
                                  QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")));
    exportReport(QUrl::fromLocalFile(dir.filePath(name)));
}

void AppController::addTestPoint(const QString &reference, const QString &net, double x, double y, const QString &side)
{
    TestPoint p;
    p.reference = reference.trimmed();
    p.net = net.trimmed();
    p.position = QPointF(x, y);
    p.side = boardSideFromString(side, BoardSide::Top);
    m_points->append(p);
    if (m_points->count() == 1)
        resetNominalAlignment();
}

void AppController::clearTestPoints()
{
    m_steps->setSteps({});
    m_points->setPoints({});
    setSelectedPoint(-1);
}

// ---------------------------------------------------------------------------
// Tests

void AppController::generateTests()
{
    QStringList warnings;
    TestStepList steps = TestPlanner::generate(m_points->points(), m_settings->planOptions(), m_settings->config(), &warnings);
    warnings += TestPlanner::plan(steps, m_points->points(), m_transform, m_settings->config());
    m_steps->setSteps(steps);

    // Explain the most common reason for unreachable tests.
    const MachineConfig &mc = m_settings->config();
    int noHeadForSide = 0;
    for (const TestPoint &p : m_points->points()) {
        bool any = false;
        for (int h = 0; h < mc.headCount; ++h)
            any |= mc.canMeasure(h) && mc.canContact(h, p);
        noHeadForSide += p.enabled && !any;
    }
    if (noHeadForSide > 0)
        warnings << tr("%1 test points are on a side the measuring heads (gantries 1 and 2) cannot probe. "
                       "Flip the board (Settings ▸ Machine ▸ Board side facing up).")
                        .arg(noHeadForSide);

    for (const QString &w : std::as_const(warnings))
        logMessage(LogModel::Warning, w);
    logMessage(LogModel::Info, tr("Generated %1 tests for %2 head(s)").arg(steps.size()).arg(m_settings->headCount()));
}

void AppController::planTests()
{
    if (m_runner->running())
        return;
    TestStepList steps = m_steps->steps();
    const QStringList warnings = TestPlanner::plan(steps, m_points->points(), m_transform, m_settings->config());
    m_steps->setSteps(steps);
    for (const QString &w : warnings)
        logMessage(LogModel::Warning, w);
}

// ---------------------------------------------------------------------------
// Coordinates and alignment

QPointF AppController::boardToMachine(double x, double y) const
{
    return m_transform.map(QPointF(x, y));
}

QPointF AppController::machineToBoard(double x, double y) const
{
    return m_transform.inverted(QPointF(x, y));
}

QPointF AppController::cameraCenter(int head) const
{
    if (head < 0 || head >= kMaxHeads)
        return {};
    return m_machine->head(head)->pos() + m_settings->config().heads[head].cameraOffset;
}

void AppController::moveCameraToPoint(int head, int point)
{
    if (point < 0 || point >= m_points->count() || head < 0 || head >= kMaxHeads)
        return;
    const QPointF t = m_transform.map(m_points->points()[point].position) - m_settings->config().heads[head].cameraOffset;
    m_machine->moveTo(head, t.x(), t.y());
}

void AppController::moveProbeToPoint(int head, int point)
{
    if (point < 0 || point >= m_points->count())
        return;
    const QPointF t = m_transform.map(m_points->points()[point].position);
    m_machine->moveTo(head, t.x(), t.y());
}

BoardTransform AppController::nominalTransform() const
{
    const MachineConfig &mc = m_settings->config();
    const bool mirrored = mc.boardSideUp == BoardSide::Bottom;
    const QRectF b = boardBounds();
    // Place the lower-left corner of the (possibly mirrored) board at boardOrigin.
    const double minX = mirrored ? -b.right() : b.left();
    return BoardTransform(0.0, mc.boardOrigin - QPointF(minX, b.top()), mirrored);
}

void AppController::setTransform(const BoardTransform &t, bool aligned, double rms)
{
    m_transform = t;
    m_aligned = aligned;
    m_alignmentRms = rms;
    emit alignmentChanged();
}

void AppController::resetNominalAlignment()
{
    setTransform(nominalTransform(), false, 0);
    initSimTruth();
    if (m_steps->count() > 0)
        planTests();
}

void AppController::initSimTruth()
{
    if (!(m_simTruth == BoardTransform()))
        return;
    // The simulated board sits slightly off its nominal position, as a real
    // board in a fixture would. Rotate about the board centre (KiCad's origin
    // may be far away), so the error stays within what the fixture allows.
    const BoardTransform n = nominalTransform();
    const QPointF centre = boardBounds().center();
    const BoardTransform rotated(n.rotationDeg() + 0.35, n.translation(), n.mirrored());
    const QPointF shift = n.map(centre) - rotated.map(centre) + QPointF(0.6, -0.45);
    m_simTruth = BoardTransform(rotated.rotationDeg(), rotated.translation() + shift, n.mirrored());
    updateSimulation();
}

void AppController::clearAlignment()
{
    m_alignmentRefs.clear();
    emit alignmentChanged();
}

bool AppController::addAlignmentReference(int point, int head, bool useDetection)
{
    if (point < 0 || point >= m_points->count() || head < 0 || head >= m_settings->headCount())
        return false;
    QPointF m = cameraCenter(head);
    if (useDetection) {
        HeadCamera *cam = camera(head);
        if (!cam->detectionFound()) {
            logMessage(LogModel::Warning, tr("No pad detected in the camera image"));
            return false;
        }
        m += cam->detectionOffsetMm();
    }
    for (AlignmentRef &r : m_alignmentRefs)
        if (r.point == point) {
            r.machine = m;
            emit alignmentChanged();
            return true;
        }
    m_alignmentRefs.append({point, m});
    emit alignmentChanged();
    return true;
}

void AppController::removeAlignmentReference(int index)
{
    if (index < 0 || index >= m_alignmentRefs.size())
        return;
    m_alignmentRefs.removeAt(index);
    emit alignmentChanged();
}

QVariantList AppController::alignmentReferences() const
{
    QVariantList out;
    for (const AlignmentRef &r : m_alignmentRefs) {
        const TestPoint &p = m_points->points()[r.point];
        const QPointF predicted = m_transform.map(p.position);
        out.append(QVariantMap{{QStringLiteral("point"), r.point},
                               {QStringLiteral("label"), p.label},
                               {QStringLiteral("mx"), r.machine.x()},
                               {QStringLiteral("my"), r.machine.y()},
                               {QStringLiteral("residual"), QLineF(predicted, r.machine).length()}});
    }
    return out;
}

bool AppController::computeAlignment()
{
    if (m_alignmentRefs.isEmpty()) {
        logMessage(LogModel::Warning, tr("Record at least one reference point"));
        return false;
    }
    QVector<QPointF> b, m;
    for (const AlignmentRef &r : m_alignmentRefs) {
        b << m_points->points()[r.point].position;
        m << r.machine;
    }
    BoardTransform t;
    double rms = 0;
    const bool mirrored = m_settings->config().boardSideUp == BoardSide::Bottom;
    if (!BoardTransform::fit(b, m, mirrored, &t, &rms, m_transform.rotationDeg()))
        return false;
    setTransform(t, true, rms);
    logMessage(rms > 0.2 ? LogModel::Warning : LogModel::Info,
               tr("Board aligned: rotation %1°, offset (%2, %3) mm, residual %4 mm from %5 reference(s)")
                   .arg(t.rotationDeg(), 0, 'f', 3)
                   .arg(t.translation().x(), 0, 'f', 3)
                   .arg(t.translation().y(), 0, 'f', 3)
                   .arg(rms, 0, 'f', 3)
                   .arg(m_alignmentRefs.size()));
    m_telemetry->count(QStringLiteral("alignments"));
    setDirty();
    planTests();
    return true;
}

QVariantList AppController::suggestAlignmentPoints() const
{
    const TestPointList &pts = m_points->points();
    int best[2] = {-1, -1};
    double bestD = -1;
    // Points nearest the opposite corners of the board are far apart and
    // constrain rotation well; O(n) instead of all pairs.
    const QRectF r = boardBounds();
    const QPointF corners[2][2] = {{r.topLeft(), r.bottomRight()}, {r.topRight(), r.bottomLeft()}};
    for (const auto &pair : corners) {
        int idx[2] = {-1, -1};
        for (int k = 0; k < 2; ++k) {
            double dmin = std::numeric_limits<double>::max();
            for (int i = 0; i < pts.size(); ++i) {
                if (!pts[i].enabled)
                    continue;
                const double d = QLineF(pts[i].position, pair[k]).length();
                if (d < dmin) {
                    dmin = d;
                    idx[k] = i;
                }
            }
        }
        if (idx[0] >= 0 && idx[1] >= 0 && idx[0] != idx[1]) {
            const double d = QLineF(pts[idx[0]].position, pts[idx[1]].position).length();
            if (d > bestD) {
                bestD = d;
                best[0] = idx[0];
                best[1] = idx[1];
            }
        }
    }
    QVariantList out;
    for (int i : best)
        if (i >= 0)
            out << i;
    return out;
}

// ---------------------------------------------------------------------------
// Cameras and simulation

QVariantList AppController::videoInputs() const
{
    QVariantList out;
    for (const QCameraDevice &d : QMediaDevices::videoInputs())
        out.append(QVariantMap{{QStringLiteral("id"), QString::fromUtf8(d.id())},
                               {QStringLiteral("description"), d.description()}});
    return out;
}

// Application strings (embedded) and Qt's own (dialogs, standard buttons).
static QTranslator *s_appTranslator = nullptr;
static QTranslator *s_qtTranslator = nullptr;

void AppController::installTranslators(const QString &language)
{
    for (QTranslator *&t : {std::ref(s_appTranslator), std::ref(s_qtTranslator)}) {
        if (t) {
            QCoreApplication::removeTranslator(t);
            delete t;
            t = nullptr;
        }
    }
    const QLocale locale = language.isEmpty() ? QLocale::system() : QLocale(language);
    auto install = [&locale](const QString &name, const QString &dir) -> QTranslator * {
        auto *t = new QTranslator(QCoreApplication::instance());
        if (t->load(locale, name, QStringLiteral("_"), dir) && QCoreApplication::installTranslator(t))
            return t;
        delete t;  // English (source language) or no translation for this locale
        return nullptr;
    };
    s_appTranslator = install(QStringLiteral("instaprobe"), QStringLiteral(":/i18n"));
    s_qtTranslator = install(QStringLiteral("qt"), QLibraryInfo::path(QLibraryInfo::TranslationsPath));
}

QString AppController::language() const
{
    return QSettings().value(QStringLiteral("ui/language")).toString();
}

void AppController::setLanguage(const QString &language)
{
    if (language == this->language())
        return;
    QSettings().setValue(QStringLiteral("ui/language"), language);
    installTranslators(language);
    if (QQmlEngine *engine = qmlEngine(this))
        engine->retranslate();
    m_points->retranslate();
    m_steps->retranslate();
    emit languageChanged();
}

QString AppController::licenseText(const QString &name) const
{
    const QString path = name == QLatin1String("LICENSE") ? QStringLiteral(":/licenses/LICENSE")
                                                           : QStringLiteral(":/licenses/LICENSES/%1.txt").arg(name);
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

void AppController::refreshVideoInputs()
{
    emit videoInputsChanged();
}

void AppController::configureCameras()
{
    const MachineConfig &mc = m_settings->config();
    for (int i = 0; i < kMaxHeads; ++i) {
        HeadCamera *cam = m_cameras[i];
        cam->setCalibration(mc.heads[i].mmPerPixel, mc.heads[i].cameraRotationDeg);
        if (m_machine->simulated()) {
            cam->useSimulation([this](int h) {
                SimulatedLink *sim = m_machine->simulator();
                if (!sim)
                    return QImage();
                const HeadConfig &hc = m_settings->config().heads[h];
                const QPointF centre = sim->headPosition(h) + hc.cameraOffset;
                const QSize size(640, 480);
                const double fov = size.width() * hc.mmPerPixel;
                return renderSimulatedView(sim->padsNear(centre, fov), centre, size, hc.mmPerPixel,
                                           hc.cameraRotationDeg, false, QRandomGenerator::global()->generate() | 1);
            });
        } else {
            cam->useDevice(mc.heads[i].cameraDevice.toUtf8());
        }
        cam->setActive(i < mc.headCount);
    }
}

void AppController::updateSimulation()
{
    SimulatedLink *sim = m_machine->simulator();
    if (!sim)
        return;
    QVector<SimulatedLink::BoardPad> pads;
    for (const TestPoint &p : m_points->points())
        pads.append({m_simTruth.map(p.position), p.padSize, p.throughHole, p.net});
    sim->setBoard(pads);
}
