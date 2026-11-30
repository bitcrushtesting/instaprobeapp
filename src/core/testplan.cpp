// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#include "testplan.h"

#include <QCoreApplication>
#include <QHash>
#include <QLineF>
#include <QMap>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace instaprobe {

QString testKindToString(TestKind k)
{
    switch (k) {
    case TestKind::Continuity:
        return QStringLiteral("continuity");
    case TestKind::Isolation:
        return QStringLiteral("isolation");
    case TestKind::Resistance:
        return QStringLiteral("resistance");
    case TestKind::Voltage:
        return QStringLiteral("voltage");
    case TestKind::Diode:
        return QStringLiteral("diode");
    }
    return QStringLiteral("continuity");
}

TestKind testKindFromString(const QString &s)
{
    for (TestKind k : {TestKind::Continuity, TestKind::Isolation, TestKind::Resistance, TestKind::Voltage,
                       TestKind::Diode})
        if (s.compare(testKindToString(k), Qt::CaseInsensitive) == 0)
            return k;
    return TestKind::Resistance;
}

QString stepStatusToString(StepStatus s)
{
    switch (s) {
    case StepStatus::Pending:
        return QStringLiteral("pending");
    case StepStatus::Running:
        return QStringLiteral("running");
    case StepStatus::Pass:
        return QStringLiteral("pass");
    case StepStatus::Fail:
        return QStringLiteral("fail");
    case StepStatus::Error:
        return QStringLiteral("error");
    case StepStatus::Skipped:
        return QStringLiteral("skipped");
    }
    return {};
}

QString testKindUnit(TestKind k)
{
    switch (k) {
    case TestKind::Voltage:
    case TestKind::Diode:
        return QStringLiteral("V");
    default:
        return QStringLiteral("Ω");
    }
}

QString testKindMode(TestKind k)
{
    switch (k) {
    case TestKind::Voltage:
        return QStringLiteral("volt");
    case TestKind::Diode:
        return QStringLiteral("diode");
    default:
        return QStringLiteral("res");
    }
}

// ---------------------------------------------------------------------------

void TestStep::evaluate(double value)
{
    measured = value;
    if (std::isnan(value)) {
        status = StepStatus::Error;
        return;
    }
    const bool lowOk = std::isnan(minValue) || value >= minValue;
    const bool highOk = std::isnan(maxValue) || value <= maxValue;
    status = (lowOk && highOk) ? StepStatus::Pass : StepStatus::Fail;
}

void TestStep::learn(double value, double tolerancePercent)
{
    evaluate(value);
    if (std::isnan(value))
        return;
    if (std::isinf(value)) {
        // Open circuit on the golden board: the nets are isolated (again).
        if (value > 0 && (kind == TestKind::Resistance || kind == TestKind::Isolation || kind == TestKind::Continuity)) {
            kind = TestKind::Isolation;
            if (std::isnan(minValue) || std::isinf(minValue) || minValue < kLearnIsolationMinOhm)
                minValue = kLearnIsolationMinOhm;
            maxValue = std::numeric_limits<double>::quiet_NaN();
            status = StepStatus::Pass;
            message = QStringLiteral("learned");
        }
        return;
    }
    if ((kind == TestKind::Continuity || kind == TestKind::Isolation) && status == StepStatus::Pass)
        return;
    // Fixed thresholds do not hold on this (golden) board: learn a window.
    if (kind == TestKind::Continuity || kind == TestKind::Isolation)
        kind = TestKind::Resistance;
    const double tol = std::abs(value) * tolerancePercent / 100.0;
    minValue = value - tol;
    maxValue = value + tol;
    status = StepStatus::Pass;
    message = QStringLiteral("learned");
}

void TestStep::resetResult()
{
    status = enabled ? StepStatus::Pending : StepStatus::Skipped;
    measured = std::numeric_limits<double>::quiet_NaN();
    if (message != QLatin1String("learned"))
        message.clear();
}

static void putNumber(QJsonObject &o, const QString &key, double v)
{
    if (std::isfinite(v))
        o[key] = v;
    else if (std::isinf(v))
        o[key] = v > 0 ? QStringLiteral("inf") : QStringLiteral("-inf");
}

static double getNumber(const QJsonObject &o, const QString &key)
{
    const QJsonValue v = o.value(key);
    if (v.isDouble())
        return v.toDouble();
    if (v.toString() == QLatin1String("inf"))
        return std::numeric_limits<double>::infinity();
    if (v.toString() == QLatin1String("-inf"))
        return -std::numeric_limits<double>::infinity();
    return std::numeric_limits<double>::quiet_NaN();
}

QJsonObject TestStep::toJson(bool withResult) const
{
    QJsonObject o;
    o[QStringLiteral("name")] = name;
    o[QStringLiteral("kind")] = testKindToString(kind);
    o[QStringLiteral("pointA")] = pointA;
    o[QStringLiteral("pointB")] = pointB;
    putNumber(o, QStringLiteral("min"), minValue);
    putNumber(o, QStringLiteral("max"), maxValue);
    if (!enabled)
        o[QStringLiteral("enabled")] = false;
    if (withResult) {
        o[QStringLiteral("headA")] = headA;
        o[QStringLiteral("headB")] = headB;
        o[QStringLiteral("status")] = stepStatusToString(status);
        putNumber(o, QStringLiteral("measured"), measured);
        if (!message.isEmpty())
            o[QStringLiteral("message")] = message;
    }
    return o;
}

TestStep TestStep::fromJson(const QJsonObject &o)
{
    TestStep s;
    s.name = o.value(QStringLiteral("name")).toString();
    s.kind = testKindFromString(o.value(QStringLiteral("kind")).toString());
    s.pointA = o.value(QStringLiteral("pointA")).toInt(-1);
    s.pointB = o.value(QStringLiteral("pointB")).toInt(kReferencePoint);
    s.minValue = getNumber(o, QStringLiteral("min"));
    s.maxValue = getNumber(o, QStringLiteral("max"));
    s.enabled = o.value(QStringLiteral("enabled")).toBool(true);
    s.status = s.enabled ? StepStatus::Pending : StepStatus::Skipped;
    if (o.value(QStringLiteral("message")).toString() == QLatin1String("learned"))
        s.message = QStringLiteral("learned");
    return s;
}

// ---------------------------------------------------------------------------

namespace {

double dist(QPointF a, QPointF b)
{
    return QLineF(a, b).length();
}

// Order indices into a short path starting nearest to `start`.
QVector<int> nearestNeighbourChain(const TestPointList &points, QVector<int> idx, QPointF start)
{
    QVector<int> out;
    out.reserve(idx.size());
    QPointF cur = start;
    while (!idx.isEmpty()) {
        int best = 0;
        double bestD = std::numeric_limits<double>::max();
        for (int i = 0; i < idx.size(); ++i) {
            const double d = dist(cur, points[idx[i]].position);
            if (d < bestD) {
                bestD = d;
                best = i;
            }
        }
        cur = points[idx[best]].position;
        out.append(idx.takeAt(best));
    }
    return out;
}

}  // namespace

TestStepList TestPlanner::generate(const TestPointList &points, const PlanOptions &options,
                                   const MachineConfig &machine, QStringList *warnings)
{
    TestStepList steps;
    // Two-probe tests need two heads on the same reference board.
    const bool twoProbes = machine.maxHeadsPerBoard() >= 2;
    const bool haveRef = machine.referenceContact && !machine.referenceNet.isEmpty();

    // Group enabled points by net, in a stable order.
    QMap<QString, QVector<int>> byNet;
    int noNet = 0;
    for (int i = 0; i < points.size(); ++i) {
        if (!points[i].enabled)
            continue;
        if (points[i].net.isEmpty()) {
            ++noNet;
            continue;
        }
        byNet[points[i].net].append(i);
    }
    if (noNet > 0 && warnings)
        *warnings << QCoreApplication::translate("TestPlanner", "%1 test points without net are not tested").arg(noNet);

    QMap<QString, QVector<int>> chains;
    for (auto it = byNet.cbegin(); it != byNet.cend(); ++it)
        chains.insert(it.key(), nearestNeighbourChain(points, it.value(), points[it.value().first()].position));

    auto makeName = [&](const QString &kind, int a, int b) {
        const QString nb = b == kReferencePoint ? QStringLiteral("REF") : points[b].label;
        return QStringLiteral("%1 %2–%3").arg(kind, points[a].label, nb);
    };

    // Continuity within each net.
    int singleHeadSkipped = 0;
    if (options.continuity) {
        for (auto it = chains.cbegin(); it != chains.cend(); ++it) {
            const QVector<int> &c = it.value();
            const bool isRefNet = haveRef && it.key() == machine.referenceNet;
            if (twoProbes) {
                for (int i = 1; i < c.size(); ++i) {
                    TestStep s;
                    s.kind = TestKind::Continuity;
                    s.pointA = c[i - 1];
                    s.pointB = c[i];
                    s.maxValue = options.continuityMaxOhm;
                    s.name = makeName(QStringLiteral("CONT"), s.pointA, s.pointB);
                    steps.append(s);
                }
            }
            if (isRefNet) {
                // Every point of the reference net (one head) or the first one
                // (verifies the fixture contact) against the reference.
                const int n = twoProbes ? 1 : int(c.size());
                for (int i = 0; i < n; ++i) {
                    TestStep s;
                    s.kind = TestKind::Continuity;
                    s.pointA = c[i];
                    s.pointB = kReferencePoint;
                    s.maxValue = options.continuityMaxOhm;
                    s.name = makeName(QStringLiteral("CONT"), s.pointA, kReferencePoint);
                    steps.append(s);
                }
            } else if (!twoProbes && c.size() > 1) {
                singleHeadSkipped += int(c.size()) - 1;
            }
        }
    }

    // Isolation against the nearest neighbouring nets (most likely shorts).
    if (options.isolation && twoProbes && options.isolationNeighbours > 0) {
        const QStringList nets = chains.keys();
        QSet<QPair<int, int>> done;
        for (int a = 0; a < nets.size(); ++a) {
            struct Candidate {
                int net;
                double d;
                int pa;
                int pb;
            };
            QVector<Candidate> cands;
            for (int b = 0; b < nets.size(); ++b) {
                if (a == b)
                    continue;
                Candidate best{b, std::numeric_limits<double>::max(), -1, -1};
                for (int pa : chains[nets[a]])
                    for (int pb : chains[nets[b]]) {
                        const double d = dist(points[pa].position, points[pb].position);
                        if (d < best.d)
                            best = {b, d, pa, pb};
                    }
                cands.append(best);
            }
            std::sort(cands.begin(), cands.end(), [](const Candidate &x, const Candidate &y) { return x.d < y.d; });
            for (int k = 0; k < cands.size() && k < options.isolationNeighbours; ++k) {
                const QPair<int, int> key(std::min(a, cands[k].net), std::max(a, cands[k].net));
                if (done.contains(key))
                    continue;
                done.insert(key);
                TestStep s;
                s.kind = TestKind::Isolation;
                s.pointA = cands[k].pa;
                s.pointB = cands[k].pb;
                s.minValue = options.isolationMinOhm;
                s.name = QStringLiteral("ISO %1 / %2").arg(nets[a], nets[cands[k].net]);
                steps.append(s);
            }
        }
    }

    // Every other net against the reference (values learned from a golden board).
    if (haveRef && (options.referenceTests || !twoProbes)) {
        for (auto it = chains.cbegin(); it != chains.cend(); ++it) {
            if (it.key() == machine.referenceNet)
                continue;
            TestStep s;
            s.kind = TestKind::Resistance;
            s.pointA = it.value().first();
            s.pointB = kReferencePoint;
            s.name = QStringLiteral("RES %1–REF").arg(it.key());
            steps.append(s);
        }
    }

    if (warnings) {
        if (!twoProbes && !haveRef)
            *warnings << QCoreApplication::translate(
                "TestPlanner", "A single head needs a reference contact (Settings > Machine) for any measurement");
        if (singleHeadSkipped > 0)
            *warnings << QCoreApplication::translate("TestPlanner", "%1 net-internal continuity tests need two heads and were not generated")
                             .arg(singleHeadSkipped);
        if (steps.isEmpty())
            *warnings << QCoreApplication::translate("TestPlanner", "No tests generated");
    }
    return steps;
}

QStringList TestPlanner::plan(TestStepList &steps, const TestPointList &points, const BoardTransform &transform,
                              const MachineConfig &machine)
{
    QStringList warnings;
    const int heads = machine.headCount;

    QVector<QPointF> target(points.size());
    for (int i = 0; i < points.size(); ++i)
        target[i] = transform.map(points[i].position);

    auto canUse = [&](int h, int point) {
        return machine.canMeasure(h) && machine.canContact(h, points[point]) && machine.canReach(h, target[point]);
    };

    struct Choice {
        double cost = std::numeric_limits<double>::max();
        int ha = -1;
        int hb = -1;
    };

    QVector<QPointF> pos(heads);
    for (int h = 0; h < heads; ++h)
        pos[h] = machine.heads[h].home;

    auto bestChoice = [&](const TestStep &s) {
        Choice c;
        if (s.usesReference()) {
            for (int h = 0; h < heads; ++h)
                if (canUse(h, s.pointA) && machine.canMeasureToReference(h)) {
                    const double cost = dist(pos[h], target[s.pointA]);
                    if (cost < c.cost)
                        c = {cost, h, -1};
                }
            return c;
        }
        for (int ha = 0; ha < heads; ++ha) {
            if (!canUse(ha, s.pointA))
                continue;
            for (int hb = 0; hb < heads; ++hb) {
                // A measurement can't span two reference boards.
                if (hb == ha || !canUse(hb, s.pointB) || !machine.canMeasurePair(ha, hb))
                    continue;
                const double cost = dist(pos[ha], target[s.pointA]) + dist(pos[hb], target[s.pointB]);
                if (cost < c.cost)
                    c = {cost, ha, hb};
            }
        }
        return c;
    };

    TestStepList ordered;
    TestStepList unplannable;
    QVector<TestStep> remaining;
    for (TestStep &s : steps) {
        s.headA = s.headB = -1;
        s.resetResult();
        if (s.pointA < 0 || s.pointA >= points.size() ||
            (!s.usesReference() && (s.pointB < 0 || s.pointB >= points.size()))) {
            s.status = StepStatus::Skipped;
            s.message = QCoreApplication::translate("TestPlanner", "invalid test point");
            unplannable.append(s);
            continue;
        }
        if (!s.usesReference() && dist(target[s.pointA], target[s.pointB]) < machine.minProbePitch) {
            s.status = StepStatus::Skipped;
            s.message = QCoreApplication::translate("TestPlanner", "probe pitch below %1 mm").arg(machine.minProbePitch);
            unplannable.append(s);
            continue;
        }
        if (s.usesReference() && !machine.referenceContact) {
            s.status = StepStatus::Skipped;
            s.message = QCoreApplication::translate("TestPlanner", "no reference contact");
            unplannable.append(s);
            continue;
        }
        remaining.append(s);
    }

    // Greedy: always execute the cheapest next step from the current head positions.
    while (!remaining.isEmpty()) {
        int bestIdx = -1;
        Choice best;
        for (int i = 0; i < remaining.size(); ++i) {
            const Choice c = bestChoice(remaining[i]);
            if (c.ha < 0) {
                TestStep s = remaining.takeAt(i--);
                s.status = StepStatus::Skipped;
                s.message = s.usesReference() ? QCoreApplication::translate("TestPlanner", "no head can reach this point")
                                              : QCoreApplication::translate("TestPlanner", "no head pair can reach these points");
                unplannable.append(s);
                continue;
            }
            if (c.cost < best.cost) {
                best = c;
                bestIdx = i;
            }
        }
        if (bestIdx < 0)
            break;
        TestStep s = remaining.takeAt(bestIdx);
        s.headA = best.ha;
        s.headB = best.hb;
        pos[best.ha] = target[s.pointA];
        if (best.hb >= 0)
            pos[best.hb] = target[s.pointB];
        ordered.append(s);
    }

    if (!unplannable.isEmpty())
        warnings << QCoreApplication::translate("TestPlanner", "%1 tests cannot be executed with the current head configuration")
                        .arg(unplannable.size());
    steps = ordered + unplannable;
    return warnings;
}

}  // namespace instaprobe
