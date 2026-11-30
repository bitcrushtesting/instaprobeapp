// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#include <QtTest>

#include <cmath>

#include "boardtransform.h"
#include "kicadimport.h"
#include "machineconfig.h"
#include "padfinder.h"
#include "simview.h"
#include "testplan.h"

using namespace instaprobe;

class TestCore : public QObject
{
    Q_OBJECT

   private slots:
    void ipc356_realKicadExport();
    void ipc356_unitsAndAliases();
    void positionCsv();
    void csvQuoting();
    void json_roundTrip();
    void transform_fit_data();
    void transform_fit();
    void transform_singlePoint();
    void otsu();
    void padFinder_data();
    void padFinder();
    void padFinder_noPad();
    void pixelMapping();
    void generate_twoHeads();
    void generate_singleHead();
    void plan_assignsReachableHeads();
    void plan_sidesAndMirroring();
    void step_evaluateAndLearn();
    void adoptGantries();
    void plan_measurementInputs();
};

static TestPoint tp(const QString &ref, const QString &net, double x, double y, BoardSide side = BoardSide::Top)
{
    TestPoint p;
    p.reference = ref;
    p.net = net;
    p.position = QPointF(x, y);
    p.side = side;
    p.label = ref;
    return p;
}

void TestCore::ipc356_realKicadExport()
{
    // Generated with `kicad-cli pcb export ipcd356` (KiCad 10) from examples/golden_board.
    const ImportResult r = KicadImport::importFile(QStringLiteral(EXAMPLES_DIR "/golden_board.d356"));
    QVERIFY2(r.ok(), qPrintable(r.error));
    QCOMPARE(r.format, QStringLiteral("IPC-D-356"));
    QCOMPARE(r.points.size(), 33);  // TP1..TP33

    auto find = [&](const QString &ref) {
        for (const TestPoint &p : r.points)
            if (p.reference == ref)
                return p;
        return TestPoint{};
    };
    // 327/RES_10R         TP1   -1          A01X+044094Y-043307X0394Y0000R000S2
    const TestPoint tp1 = find(QStringLiteral("TP1"));
    QCOMPARE(tp1.net, QStringLiteral("/RES_10R"));
    QCOMPARE(tp1.pin, QStringLiteral("1"));
    QCOMPARE(tp1.label, QStringLiteral("TP1"));
    QCOMPARE(tp1.side, BoardSide::Top);
    QVERIFY(qAbs(tp1.position.x() - 111.99876) < 1e-3);
    QVERIFY(qAbs(tp1.position.y() - -109.99978) < 1e-3);
    QVERIFY(qAbs(tp1.padSize - 1.00076) < 1e-3);
    QVERIFY(!tp1.throughHole);

    // Bottom pad on a 2-layer board has access code A02; same net as TP1.
    const TestPoint tp2 = find(QStringLiteral("TP2"));
    QCOMPARE(tp2.side, BoardSide::Bottom);
    QCOMPARE(tp2.net, tp1.net);

    // Plated through-hole test point, and the smallest vision target.
    QVERIFY(find(QStringLiteral("TP22")).throughHole);
    QVERIFY(qAbs(find(QStringLiteral("TP30")).padSize - 0.59944) < 1e-3);

    // Cross-check against the position file of the same board (footprint origin == pad centre for TPs).
    const ImportResult pos = KicadImport::importFile(QStringLiteral(EXAMPLES_DIR "/golden_board-pos.csv"));
    QVERIFY2(pos.ok(), qPrintable(pos.error));
    QCOMPARE(pos.points.size(), r.points.size());
    for (const TestPoint &p : pos.points) {
        const TestPoint q = find(p.reference);
        QVERIFY2(QLineF(p.position, q.position).length() < 0.01, qPrintable(p.reference));
        if (!q.throughHole)  // a position file only knows the footprint side
            QCOMPARE(p.side, q.side);
    }

    // All pads, vias included.
    ImportOptions all;
    all.referenceFilter.clear();
    all.includeVias = true;
    const ImportResult everything = KicadImport::importFile(QStringLiteral(EXAMPLES_DIR "/golden_board.d356"), all);
    QVERIFY(everything.ok());
    QVERIFY(everything.points.size() > 80);
    int vias = 0;
    for (const TestPoint &p : everything.points)
        vias += p.reference == QLatin1String("VIA");
    QCOMPARE(vias, 12);  // grep -cE "^3.7.{17}VIA"
}

void TestCore::ipc356_unitsAndAliases()
{
    const QByteArray data =
        "C  test\n"
        "P  UNITS CUST 1\n"
        "P  NNAME1     /a/very/long/net/name\n"
        "327NNAME1             R1    -2          A01X+010000Y-020000X0500Y0300R000S0\r\n"
        "317GND                J1    -1    D0800PA00X+001000Y+002000X1600Y1600R000S3\r\n"
        "327N/C                R2    -1          A02X+000000Y+000000X0500Y0300R000S0\n"
        "999\n";
    ImportOptions o;
    o.referenceFilter.clear();
    const ImportResult r = KicadImport::parseIpcD356(data, o);
    QVERIFY2(r.ok(), qPrintable(r.error));
    QCOMPARE(r.points.size(), 2);  // N/C skipped
    QCOMPARE(r.points[0].net, QStringLiteral("/a/very/long/net/name"));
    QCOMPARE(r.points[0].position, QPointF(10.0, -20.0));
    QCOMPARE(r.points[0].padSize, 0.5);
    QCOMPARE(r.points[1].side, BoardSide::Both);
    QVERIFY(r.points[1].throughHole);
    QCOMPARE(r.points[1].padSize, 1.6);

    QVERIFY(!KicadImport::parseIpcD356("hello\n").ok());
}

void TestCore::positionCsv()
{
    const QByteArray csv =
        "Ref,Val,Package,PosX,PosY,Rot,Side\n"
        "\"TP1\",\"VCC\",\"TestPoint\",1.5,-2.25,0,top\n"
        "\"TP2\",\"GND\",\"TestPoint\",3,-4,0,bottom\n"
        "\"R1\",\"10k\",\"R_0402\",5,5,0,top\n";
    const ImportResult r = KicadImport::importData(csv, QStringLiteral("board-pos.csv"));
    QVERIFY(r.ok());
    QCOMPARE(r.points.size(), 2);
    QCOMPARE(r.points[0].net, QStringLiteral("VCC"));
    QCOMPARE(r.points[1].side, BoardSide::Bottom);
    QCOMPARE(r.points[0].position, QPointF(1.5, -2.25));

    ImportOptions inch;
    inch.csvInches = true;
    inch.csvValueAsNet = false;
    const ImportResult ri = KicadImport::parsePositionCsv(csv, inch);
    QCOMPARE(ri.points[1].position, QPointF(3 * 25.4, -4 * 25.4));
    QVERIFY(ri.points[1].net.isEmpty());

    QVERIFY(!KicadImport::parsePositionCsv("a,b,c\n1,2,3\n").ok());
}

void TestCore::csvQuoting()
{
    QCOMPARE(KicadImport::splitCsvLine(QStringLiteral("\"a,b\",c,\"d\"\"e\"")),
             QStringList({QStringLiteral("a,b"), QStringLiteral("c"), QStringLiteral("d\"e")}));
}

void TestCore::json_roundTrip()
{
    TestPointList pts{tp(QStringLiteral("TP1"), QStringLiteral("A"), 1, 2),
                      tp(QStringLiteral("TP2"), QStringLiteral("B"), 3, 4, BoardSide::Bottom)};
    pts[1].enabled = false;
    QJsonArray arr;
    for (const TestPoint &p : pts)
        arr.append(p.toJson());
    const QByteArray data = QJsonDocument(QJsonObject{{QStringLiteral("testPoints"), arr}}).toJson();
    const ImportResult r = KicadImport::importData(data, QStringLiteral("x.json"));
    QVERIFY(r.ok());
    QCOMPARE(r.points.size(), 2);
    QCOMPARE(r.points[1].side, BoardSide::Bottom);
    QCOMPARE(r.points[1].enabled, false);
    QCOMPARE(r.points[1].position, QPointF(3, 4));
}

void TestCore::transform_fit_data()
{
    QTest::addColumn<double>("rotation");
    QTest::addColumn<QPointF>("translation");
    QTest::addColumn<bool>("mirrored");
    QTest::newRow("identity") << 0.0 << QPointF(0, 0) << false;
    QTest::newRow("shift") << 0.0 << QPointF(40, 30) << false;
    QTest::newRow("rotated") << 1.7 << QPointF(55.5, -12.25) << false;
    QTest::newRow("mirrored") << -3.0 << QPointF(200, 50) << true;
    QTest::newRow("big rotation") << 90.0 << QPointF(10, 10) << false;
}

void TestCore::transform_fit()
{
    QFETCH(double, rotation);
    QFETCH(QPointF, translation);
    QFETCH(bool, mirrored);
    const BoardTransform truth(rotation, translation, mirrored);
    const QVector<QPointF> board{{0, 0}, {100, -5}, {20, -70}, {85, -60}};
    QVector<QPointF> machine;
    for (QPointF p : board)
        machine << truth.map(p);

    for (int n : {2, 4}) {
        BoardTransform fitted;
        double rms = -1;
        QVERIFY(BoardTransform::fit(board.mid(0, n), machine.mid(0, n), mirrored, &fitted, &rms));
        QVERIFY(rms < 1e-9);
        QVERIFY(qAbs(fitted.rotationDeg() - rotation) < 1e-9);
        QVERIFY(QLineF(fitted.translation(), translation).length() < 1e-9);
        for (QPointF p : board) {
            QVERIFY(QLineF(fitted.map(p), truth.map(p)).length() < 1e-9);
            QVERIFY(QLineF(fitted.inverted(fitted.map(p)), p).length() < 1e-9);
        }
    }

    // Noise shows up in the residual.
    QVector<QPointF> noisy = machine;
    noisy[0] += QPointF(0.1, 0);
    BoardTransform fitted;
    double rms = 0;
    QVERIFY(BoardTransform::fit(board, noisy, mirrored, &fitted, &rms));
    QVERIFY(rms > 0.01 && rms < 0.1);
}

void TestCore::transform_singlePoint()
{
    BoardTransform t;
    QVERIFY(BoardTransform::fit({QPointF(1, 1)}, {QPointF(11, 21)}, false, &t, nullptr, 0));
    QCOMPARE(t.map(QPointF(2, 2)), QPointF(12, 22));
    QVERIFY(!BoardTransform::fit({}, {}, false, &t));
    const BoardTransform j = BoardTransform::fromJson(BoardTransform(12.5, {3, 4}, true).toJson());
    QCOMPARE(j, BoardTransform(12.5, QPointF(3, 4), true));
}

void TestCore::otsu()
{
    QVector<int> h(256, 0);
    h[40] = 1000;
    h[200] = 300;
    const int t = PadFinder::otsuThreshold(h);
    QVERIFY(t >= 40 && t < 200);
}

void TestCore::padFinder_data()
{
    QTest::addColumn<QPointF>("offsetMm");
    QTest::addColumn<double>("rotation");
    QTest::addColumn<bool>("throughHole");
    QTest::newRow("centred") << QPointF(0, 0) << 0.0 << false;
    QTest::newRow("offset") << QPointF(0.8, -0.45) << 0.0 << false;
    QTest::newRow("rotated camera") << QPointF(-0.6, 0.7) << 30.0 << false;
    QTest::newRow("through hole") << QPointF(0.3, 0.3) << 0.0 << true;
}

void TestCore::padFinder()
{
    QFETCH(QPointF, offsetMm);
    QFETCH(double, rotation);
    QFETCH(bool, throughHole);
    const double mmpp = 0.02;
    const QPointF camera(100, 50);
    // Target pad plus a neighbour 2.54 mm away that must not be picked.
    const QVector<SimPad> pads{{camera + offsetMm, 1.0, throughHole}, {camera + offsetMm + QPointF(2.54, 0), 1.0, false}};
    const QImage img = renderSimulatedView(pads, camera, QSize(640, 480), mmpp, rotation, false, 1234);

    PadFinder::Options o;
    o.expectedDiameterPx = 1.0 / mmpp;
    const PadDetection d = PadFinder::find(img, o);
    QVERIFY(d.found);
    const QPointF px = d.centerPx - QPointF(320, 240);
    const QPointF mm = pixelOffsetToMachine(px, mmpp, rotation);
    QVERIFY2(QLineF(mm, offsetMm).length() < 0.03,
             qPrintable(QStringLiteral("detected %1,%2").arg(mm.x()).arg(mm.y())));
    QVERIFY(qAbs(d.diameterPx * mmpp - 1.0) < 0.15 || throughHole);
}

void TestCore::padFinder_noPad()
{
    const QImage blank = renderSimulatedView({}, QPointF(0, 0), QSize(320, 240), 0.02, 0, false, 99);
    QVERIFY(!PadFinder::find(blank).found);
    QVERIFY(!PadFinder::find(QImage()).found);
}

void TestCore::pixelMapping()
{
    for (double rot : {0.0, 17.0, -90.0}) {
        const QPointF mm(0.3, -1.2);
        const QPointF back = pixelOffsetToMachine(machineOffsetToPixel(mm, 0.01, rot), 0.01, rot);
        QVERIFY(QLineF(back, mm).length() < 1e-9);
    }
    // Image up (negative y) is machine +Y for an unrotated camera.
    QCOMPARE(pixelOffsetToMachine(QPointF(0, -10), 0.1, 0), QPointF(0, 1));
}

static TestPointList sampleBoard()
{
    return {tp(QStringLiteral("TP1"), QStringLiteral("GND"), 0, 0),   tp(QStringLiteral("TP2"), QStringLiteral("GND"), 50, 0),
            tp(QStringLiteral("TP3"), QStringLiteral("VCC"), 10, 0),  tp(QStringLiteral("TP4"), QStringLiteral("VCC"), 40, 0),
            tp(QStringLiteral("TP5"), QStringLiteral("SIG"), 25, 10), tp(QStringLiteral("TP6"), QString(), 5, 5)};
}

void TestCore::generate_twoHeads()
{
    MachineConfig mc = MachineConfig::defaults(2);
    PlanOptions po;
    po.isolationNeighbours = 2;
    QStringList warnings;
    const TestStepList steps = TestPlanner::generate(sampleBoard(), po, mc, &warnings);

    int cont = 0, iso = 0, ref = 0;
    for (const TestStep &s : steps) {
        cont += s.kind == TestKind::Continuity;
        iso += s.kind == TestKind::Isolation;
        ref += s.usesReference();
        if (s.kind == TestKind::Isolation)
            QVERIFY(sampleBoard()[s.pointA].net != sampleBoard()[s.pointB].net);
    }
    // GND chain (1) + VCC chain (1) + reference contact check (1).
    QCOMPARE(cont, 3);
    QCOMPARE(ref, 1);
    // 3 nets, 2 neighbours each -> all 3 pairs.
    QCOMPARE(iso, 3);
    QVERIFY(warnings.join(' ').contains(QLatin1String("without net")));
}

void TestCore::generate_singleHead()
{
    MachineConfig mc = MachineConfig::defaults(1);
    QStringList warnings;
    const TestStepList steps = TestPlanner::generate(sampleBoard(), PlanOptions{}, mc, &warnings);
    for (const TestStep &s : steps)
        QVERIFY(s.usesReference());
    // GND: both TPs vs REF; VCC and SIG: one resistance step each.
    QCOMPARE(steps.size(), 4);

    mc.referenceContact = false;
    warnings.clear();
    QVERIFY(TestPlanner::generate(sampleBoard(), PlanOptions{}, mc, &warnings).isEmpty());
    QVERIFY(!warnings.isEmpty());
}

void TestCore::plan_assignsReachableHeads()
{
    MachineConfig mc = MachineConfig::defaults(2);
    // Head 1 only reaches the left half, head 2 only the right half.
    mc.heads[0].travel = QRectF(0, 0, 70, 200);
    mc.heads[1].travel = QRectF(60, 0, 240, 200);
    const BoardTransform t(0, QPointF(40, 30), false);
    const TestPointList pts = sampleBoard();
    TestStepList steps = TestPlanner::generate(pts, PlanOptions{}, mc);
    const qsizetype n = steps.size();
    TestPlanner::plan(steps, pts, t, mc);
    QCOMPARE(steps.size(), n);
    for (const TestStep &s : steps) {
        if (s.status == StepStatus::Skipped)
            continue;
        QVERIFY(s.isPlanned());
        QVERIFY(mc.canReach(s.headA, t.map(pts[s.pointA].position)));
        if (!s.usesReference()) {
            QVERIFY(s.headA != s.headB);
            QVERIFY(mc.canReach(s.headB, t.map(pts[s.pointB].position)));
        }
    }

    // TP1 (x=40) and TP3 (x=50) are only reachable by head 1: their isolation
    // test needs two heads there and must be skipped.
    bool sawSkipped = false;
    for (const TestStep &s : steps)
        if (s.status == StepStatus::Skipped) {
            sawSkipped = true;
            QVERIFY(!s.message.isEmpty());
        }
    QVERIFY(sawSkipped);
    // Skipped steps are sorted to the end.
    bool skippedSeen = false;
    for (const TestStep &s : steps) {
        if (s.status == StepStatus::Skipped)
            skippedSeen = true;
        else
            QVERIFY(!skippedSeen);
    }
}

void TestCore::plan_sidesAndMirroring()
{
    MachineConfig mc = MachineConfig::defaults(4);  // heads 1,2 upper; 3,4 lower
    mc.measurementBoards = {MeasurementBoard{9, {1, 2, 3, 4}, true}};  // side logic only; see plan_measurementInputs
    TestPointList pts{tp(QStringLiteral("TP1"), QStringLiteral("A"), 10, -10, BoardSide::Top),
                      tp(QStringLiteral("TP2"), QStringLiteral("B"), 20, -10, BoardSide::Bottom)};
    TestStep s;
    s.kind = TestKind::Isolation;
    s.pointA = 0;
    s.pointB = 1;
    s.minValue = 1e6;

    const BoardTransform t(0, QPointF(100, 100), false);
    TestStepList steps{s};
    TestPlanner::plan(steps, pts, t, mc);
    QVERIFY(steps[0].isPlanned());
    QVERIFY(steps[0].headA < 2);   // top pad, top facing up -> upper head
    QVERIFY(steps[0].headB >= 2);  // bottom pad -> lower head

    // Flip the board: now the lower heads see the top side.
    mc.boardSideUp = BoardSide::Bottom;
    steps = {s};
    TestPlanner::plan(steps, pts, BoardTransform(0, QPointF(100, 100), true), mc);
    QVERIFY(steps[0].headA >= 2);
    QVERIFY(steps[0].headB < 2);

    // With two upper heads only, the bottom pad is unreachable.
    MachineConfig two = MachineConfig::defaults(2);
    steps = {s};
    TestPlanner::plan(steps, pts, t, two);
    QCOMPARE(steps[0].status, StepStatus::Skipped);
}

void TestCore::step_evaluateAndLearn()
{
    TestStep s;
    s.kind = TestKind::Continuity;
    s.maxValue = 10;
    s.evaluate(0.3);
    QCOMPARE(s.status, StepStatus::Pass);
    s.evaluate(50);
    QCOMPARE(s.status, StepStatus::Fail);
    s.evaluate(std::nan(""));
    QCOMPARE(s.status, StepStatus::Error);

    // Isolation that measures 4.7k on the golden board becomes a learned window.
    TestStep iso;
    iso.kind = TestKind::Isolation;
    iso.minValue = 1e6;
    iso.learn(4700, 10);
    QCOMPARE(iso.kind, TestKind::Resistance);
    QCOMPARE(iso.status, StepStatus::Pass);
    QVERIFY(qAbs(iso.minValue - 4230) < 1e-6 && qAbs(iso.maxValue - 5170) < 1e-6);

    // Re-learning: a learned window that now measures open becomes isolation.
    iso.learn(std::numeric_limits<double>::infinity(), 10);
    QCOMPARE(iso.kind, TestKind::Isolation);
    QCOMPARE(iso.status, StepStatus::Pass);
    QCOMPARE(iso.minValue, kLearnIsolationMinOhm);
    QVERIFY(std::isnan(iso.maxValue));
    iso.evaluate(std::numeric_limits<double>::infinity());
    QCOMPARE(iso.status, StepStatus::Pass);
    iso.learn(4700, 10);  // and back to a window
    QCOMPARE(iso.kind, TestKind::Resistance);

    // JSON keeps limits, drops results unless asked.
    const TestStep j = TestStep::fromJson(iso.toJson(false));
    QCOMPARE(j.kind, TestKind::Resistance);
    QCOMPARE(j.minValue, iso.minValue);
    QCOMPARE(j.status, StepStatus::Pending);
    TestStep open;
    open.maxValue = std::numeric_limits<double>::infinity();
    QVERIFY(std::isinf(TestStep::fromJson(open.toJson(false)).maxValue));
    QVERIFY(std::isnan(TestStep::fromJson(open.toJson(false)).minValue));
}

void TestCore::adoptGantries()
{
    MachineConfig mc = MachineConfig::defaults(2);
    mc.heads[1].mmPerPixel = 0.0123;  // calibrated gantry 2
    mc.heads[3].name = QStringLiteral("Bottom right");  // inactive gantry 4 keeps its settings too

    QVERIFY(mc.adoptGantries({4, 1, 2}));
    QCOMPARE(mc.headCount, 3);
    QCOMPARE(mc.heads[0].gantry, 1);
    QCOMPARE(mc.heads[1].gantry, 2);
    QCOMPARE(mc.heads[2].gantry, 4);
    QCOMPARE(mc.heads[1].mmPerPixel, 0.0123);
    QCOMPARE(mc.heads[2].name, QStringLiteral("Bottom right"));
    QCOMPARE(mc.heads[2].side, HeadSide::Lower);  // BOT_2
    QCOMPARE(mc.heads[3].gantry, 3);              // unfitted, parked in the spare slot
    QCOMPARE(mc.headForGantry(4), 2);
    QCOMPARE(mc.headForGantry(3), -1);

    QVERIFY(!mc.adoptGantries({1, 2, 4}));  // unchanged
    QVERIFY(!mc.adoptGantries({}));
    QVERIFY(!mc.adoptGantries({7}));

    // JSON round trip keeps the mapping.
    const MachineConfig j = MachineConfig::fromJson(mc.toJson());
    QCOMPARE(j.headCount, 3);
    QCOMPARE(j.heads[2].gantry, 4);
}

// Reference boards: each serves two gantries; measurements never span boards.
void TestCore::plan_measurementInputs()
{
    TestPointList pts{tp(QStringLiteral("TP1"), QStringLiteral("A"), 10, -10, BoardSide::Top),
                      tp(QStringLiteral("TP2"), QStringLiteral("B"), 20, -10, BoardSide::Top),
                      tp(QStringLiteral("TP3"), QStringLiteral("C"), 30, -10, BoardSide::Bottom),
                      tp(QStringLiteral("TP4"), QStringLiteral("D"), 40, -10, BoardSide::Bottom)};
    const BoardTransform t(0, QPointF(100, 100), false);

    // One board (gantries 1+2) on a 4-head machine: the lower heads only position.
    MachineConfig one = MachineConfig::defaults(4);
    one.measurementBoards = {MeasurementBoard{9, {1, 2}, true}};
    QCOMPARE(one.measuringHeadCount(), 2);
    QVERIFY(one.canMeasure(0) && one.canMeasure(1));
    QVERIFY(!one.canMeasure(2) && !one.canMeasure(3));
    TestStepList steps = TestPlanner::generate(pts, PlanOptions{}, one);
    TestPlanner::plan(steps, pts, t, one);
    bool bottomSkipped = false;
    for (const TestStep &s : steps) {
        if (s.isPlanned()) {
            QVERIFY(one.canMeasure(s.headA));
            QVERIFY(s.usesReference() || one.canMeasurePair(s.headA, s.headB));
        }
        if (pts[s.pointA].side == BoardSide::Bottom || (!s.usesReference() && pts[s.pointB].side == BoardSide::Bottom))
            bottomSkipped |= s.status == StepStatus::Skipped;
    }
    QVERIFY(bottomSkipped);

    // Full setup: two boards (1+2 upper, 3+4 lower). Bottom pads are measured
    // by the lower heads; a top-to-bottom measurement would span both boards.
    MachineConfig full = MachineConfig::defaults(4);
    QCOMPARE(full.measurementBoards.size(), 2);
    QCOMPARE(full.measuringHeadCount(), 4);
    QVERIFY(full.canMeasurePair(0, 1) && full.canMeasurePair(2, 3));
    QVERIFY(!full.canMeasurePair(0, 2) && !full.canMeasurePair(1, 3));
    TestStep cont;  // C (bottom) and D (bottom) on the lower board
    cont.kind = TestKind::Isolation;
    cont.pointA = 2;
    cont.pointB = 3;
    cont.minValue = 1e6;
    TestStep cross = cont;  // A (top) against C (bottom)
    cross.pointA = 0;
    steps = {cont, cross};
    TestPlanner::plan(steps, pts, t, full);
    QVERIFY(steps[0].isPlanned());
    QVERIFY(steps[0].headA >= 2 && steps[0].headB >= 2);
    QCOMPARE(steps[1].status, StepStatus::Skipped);

    // Gantries 1 and 4 fitted: one measuring head per board, so tests use the reference.
    MachineConfig split = MachineConfig::defaults(4);
    QVERIFY(split.adoptGantries({1, 4}));
    QCOMPARE(split.maxHeadsPerBoard(), 1);
    for (const TestStep &s : TestPlanner::generate(pts, PlanOptions{}, split))
        QVERIFY(s.usesReference());

    // Controller format and JSON round trip.
    const QList<MeasurementBoard> parsed = parseMeasurementBoards(QStringLiteral("9:1,2;10:3,4;x;11:"));
    QCOMPARE(parsed, full.measurementBoards);
    QCOMPARE(formatMeasurementBoards(parsed), QStringLiteral("9:1,2;10:3,4"));
    QCOMPARE(MachineConfig::fromJson(full.toJson()).measurementBoards, full.measurementBoards);
    QCOMPARE(MachineConfig::defaults(2).measurementBoards.size(), 1);
}

QTEST_MAIN(TestCore)
#include "tst_core.moc"
