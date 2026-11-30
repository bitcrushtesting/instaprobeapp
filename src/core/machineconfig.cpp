// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#include "machineconfig.h"

#include <QCoreApplication>
#include <QJsonArray>

#include <algorithm>

namespace instaprobe {

namespace {

QJsonObject pointToJson(QPointF p)
{
    return {{QStringLiteral("x"), p.x()}, {QStringLiteral("y"), p.y()}};
}

QPointF pointFromJson(const QJsonValue &v, QPointF fallback)
{
    if (!v.isObject())
        return fallback;
    const QJsonObject o = v.toObject();
    return {o.value(QStringLiteral("x")).toDouble(fallback.x()), o.value(QStringLiteral("y")).toDouble(fallback.y())};
}

}  // namespace

QJsonObject MeasurementBoard::toJson() const
{
    QJsonArray g;
    for (int x : gantries)
        g.append(x);
    return {{QStringLiteral("node"), node}, {QStringLiteral("gantries"), g}, {QStringLiteral("reference"), reference}};
}

MeasurementBoard MeasurementBoard::fromJson(const QJsonObject &o)
{
    MeasurementBoard b;
    b.node = o.value(QStringLiteral("node")).toInt(9);
    b.gantries.clear();
    for (const QJsonValue &v : o.value(QStringLiteral("gantries")).toArray())
        b.gantries << v.toInt();
    b.reference = o.value(QStringLiteral("reference")).toBool(true);
    return b;
}

QList<MeasurementBoard> parseMeasurementBoards(const QString &text)
{
    QList<MeasurementBoard> out;
    for (const QString &part : text.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        const QStringList nodeAndGantries = part.split(QLatin1Char(':'));
        bool ok = false;
        MeasurementBoard b;
        b.node = nodeAndGantries.value(0).trimmed().toInt(&ok);
        if (!ok || nodeAndGantries.size() != 2)
            continue;
        b.gantries.clear();
        for (const QString &g : nodeAndGantries[1].split(QLatin1Char(','), Qt::SkipEmptyParts)) {
            const int v = g.trimmed().toInt(&ok);
            if (ok && v >= 1 && v <= kMaxHeads)
                b.gantries << v;
        }
        if (!b.gantries.isEmpty())
            out << b;
    }
    return out;
}

QString formatMeasurementBoards(const QList<MeasurementBoard> &boards)
{
    QStringList parts;
    for (const MeasurementBoard &b : boards) {
        QStringList g;
        for (int x : b.gantries)
            g << QString::number(x);
        parts << QStringLiteral("%1:%2").arg(b.node).arg(g.join(QLatin1Char(',')));
    }
    return parts.join(QLatin1Char(';'));
}

QJsonObject HeadConfig::toJson() const
{
    QJsonObject o;
    o[QStringLiteral("gantry")] = gantry;
    o[QStringLiteral("name")] = name;
    o[QStringLiteral("side")] = side == HeadSide::Upper ? QStringLiteral("upper") : QStringLiteral("lower");
    o[QStringLiteral("travel")] = QJsonObject{{QStringLiteral("x"), travel.x()},
                                              {QStringLiteral("y"), travel.y()},
                                              {QStringLiteral("width"), travel.width()},
                                              {QStringLiteral("height"), travel.height()}};
    o[QStringLiteral("home")] = pointToJson(home);
    o[QStringLiteral("cameraOffset")] = pointToJson(cameraOffset);
    o[QStringLiteral("mmPerPixel")] = mmPerPixel;
    o[QStringLiteral("cameraRotationDeg")] = cameraRotationDeg;
    o[QStringLiteral("cameraDevice")] = cameraDevice;
    return o;
}

HeadConfig HeadConfig::fromJson(const QJsonObject &o, const HeadConfig &d)
{
    HeadConfig h = d;
    h.gantry = std::clamp(o.value(QStringLiteral("gantry")).toInt(d.gantry), 1, kMaxHeads);
    h.name = o.value(QStringLiteral("name")).toString(d.name);
    if (o.contains(QStringLiteral("side")))
        h.side = o.value(QStringLiteral("side")).toString() == QLatin1String("lower") ? HeadSide::Lower
                                                                                      : HeadSide::Upper;
    if (o.value(QStringLiteral("travel")).isObject()) {
        const QJsonObject t = o.value(QStringLiteral("travel")).toObject();
        h.travel = QRectF(t.value(QStringLiteral("x")).toDouble(), t.value(QStringLiteral("y")).toDouble(),
                          t.value(QStringLiteral("width")).toDouble(), t.value(QStringLiteral("height")).toDouble());
    }
    h.home = pointFromJson(o.value(QStringLiteral("home")), d.home);
    h.cameraOffset = pointFromJson(o.value(QStringLiteral("cameraOffset")), d.cameraOffset);
    h.mmPerPixel = o.value(QStringLiteral("mmPerPixel")).toDouble(d.mmPerPixel);
    h.cameraRotationDeg = o.value(QStringLiteral("cameraRotationDeg")).toDouble(d.cameraRotationDeg);
    h.cameraDevice = o.value(QStringLiteral("cameraDevice")).toString(d.cameraDevice);
    return h;
}

MachineConfig MachineConfig::defaults(int headCount)
{
    MachineConfig c;
    c.headCount = std::clamp(headCount, 1, kMaxHeads);
    // A 300 x 200 mm bed. Heads 1/2 probe from above, 3/4 from below, each
    // parked in its own corner so idle heads stay out of each other's way.
    const QRectF bed(0, 0, 300, 200);
    const QPointF homes[kMaxHeads] = {{0, 0}, {300, 200}, {300, 0}, {0, 200}};
    for (int i = 0; i < kMaxHeads; ++i) {
        HeadConfig &h = c.heads[i];
        h.gantry = i + 1;
        h.name = QCoreApplication::translate("MachineConfig", "Head %1").arg(i + 1);
        h.side = i < 2 ? HeadSide::Upper : HeadSide::Lower;
        h.travel = bed;
        h.home = homes[i];
        h.cameraOffset = QPointF(i % 2 == 0 ? 20.0 : -20.0, 0.0);
        h.mmPerPixel = 0.02;
    }
    // Each reference board has inputs for two gantries.
    c.measurementBoards = {MeasurementBoard{9, {1, 2}, true}};
    if (c.headCount > 2)
        c.measurementBoards << MeasurementBoard{10, {3, 4}, true};
    return c;
}

BoardSide MachineConfig::sideForHead(int head) const
{
    const bool upper = heads[head].side == HeadSide::Upper;
    const bool topUp = boardSideUp != BoardSide::Bottom;
    return (upper == topUp) ? BoardSide::Top : BoardSide::Bottom;
}

int MachineConfig::headForGantry(int gantry) const
{
    for (int i = 0; i < headCount; ++i)
        if (heads[i].gantry == gantry)
            return i;
    return -1;
}

bool MachineConfig::adoptGantries(QList<int> present)
{
    std::sort(present.begin(), present.end());
    present.erase(std::unique(present.begin(), present.end()), present.end());
    present.removeIf([](int g) { return g < 1 || g > kMaxHeads; });
    if (present.isEmpty())
        return false;

    QList<int> current;
    for (int i = 0; i < headCount; ++i)
        current << heads[i].gantry;
    if (current == present)
        return false;

    // Every gantry position keeps its settings: look them up in all slots,
    // including the inactive ones.
    const MachineConfig fresh = defaults(kMaxHeads);
    std::array<HeadConfig, kMaxHeads> byGantry = fresh.heads;
    std::array<bool, kMaxHeads> known{};
    for (const HeadConfig &h : heads) {
        if (h.gantry >= 1 && h.gantry <= kMaxHeads && !known[h.gantry - 1]) {
            byGantry[h.gantry - 1] = h;
            known[h.gantry - 1] = true;
        }
    }
    int slot = 0;
    for (int g : present)
        heads[slot++] = byGantry[g - 1];
    for (int g = 1; g <= kMaxHeads; ++g)
        if (!present.contains(g))
            heads[slot++] = byGantry[g - 1];
    headCount = int(present.size());
    return true;
}

bool MachineConfig::canReach(int head, QPointF p) const
{
    if (head < 0 || head >= headCount)
        return false;
    const QRectF &t = heads[head].travel;
    // QRectF::contains() excludes the right/bottom edge; travel limits are inclusive.
    return p.x() >= t.left() && p.x() <= t.right() && p.y() >= t.top() && p.y() <= t.bottom();
}

int MachineConfig::measurementBoard(int head) const
{
    if (head < 0 || head >= headCount)
        return -1;
    for (int i = 0; i < measurementBoards.size(); ++i)
        if (measurementBoards[i].gantries.contains(heads[head].gantry))
            return i;
    return -1;
}

bool MachineConfig::canMeasurePair(int headA, int headB) const
{
    const int a = measurementBoard(headA);
    return a >= 0 && a == measurementBoard(headB);
}

bool MachineConfig::canMeasureToReference(int head) const
{
    const int b = measurementBoard(head);
    return b >= 0 && measurementBoards[b].reference;
}

int MachineConfig::measuringHeadCount() const
{
    int n = 0;
    for (int h = 0; h < headCount; ++h)
        n += canMeasure(h);
    return n;
}

int MachineConfig::maxHeadsPerBoard() const
{
    int best = 0;
    for (int b = 0; b < measurementBoards.size(); ++b) {
        int n = 0;
        for (int h = 0; h < headCount; ++h)
            n += measurementBoard(h) == b;
        best = std::max(best, n);
    }
    return best;
}

bool MachineConfig::canContact(int head, const TestPoint &tp) const
{
    if (head < 0 || head >= headCount)
        return false;
    return tp.side == BoardSide::Both || tp.side == sideForHead(head);
}

QJsonObject MachineConfig::toJson() const
{
    QJsonObject o;
    o[QStringLiteral("headCount")] = headCount;
    QJsonArray hs;
    for (const HeadConfig &h : heads)
        hs.append(h.toJson());
    o[QStringLiteral("heads")] = hs;
    o[QStringLiteral("headClearance")] = headClearance;
    o[QStringLiteral("minProbePitch")] = minProbePitch;
    o[QStringLiteral("boardSideUp")] = boardSideToString(boardSideUp);
    o[QStringLiteral("boardOrigin")] = pointToJson(boardOrigin);
    QJsonArray mb;
    for (const MeasurementBoard &b : measurementBoards)
        mb.append(b.toJson());
    o[QStringLiteral("measurementBoards")] = mb;
    o[QStringLiteral("referenceContact")] = referenceContact;
    o[QStringLiteral("referenceNet")] = referenceNet;
    o[QStringLiteral("visionCorrection")] = visionCorrection;
    o[QStringLiteral("maxVisionCorrection")] = maxVisionCorrection;
    o[QStringLiteral("settleMs")] = settleMs;
    return o;
}

MachineConfig MachineConfig::fromJson(const QJsonObject &o)
{
    MachineConfig c = defaults(o.value(QStringLiteral("headCount")).toInt(2));
    const QJsonArray hs = o.value(QStringLiteral("heads")).toArray();
    for (int i = 0; i < kMaxHeads && i < hs.size(); ++i)
        c.heads[i] = HeadConfig::fromJson(hs[i].toObject(), c.heads[i]);
    c.headClearance = o.value(QStringLiteral("headClearance")).toDouble(c.headClearance);
    c.minProbePitch = o.value(QStringLiteral("minProbePitch")).toDouble(c.minProbePitch);
    c.boardSideUp = boardSideFromString(o.value(QStringLiteral("boardSideUp")).toString(), c.boardSideUp);
    c.boardOrigin = pointFromJson(o.value(QStringLiteral("boardOrigin")), c.boardOrigin);
    if (o.value(QStringLiteral("measurementBoards")).isArray()) {
        c.measurementBoards.clear();
        for (const QJsonValue &v : o.value(QStringLiteral("measurementBoards")).toArray())
            c.measurementBoards << MeasurementBoard::fromJson(v.toObject());
    }
    c.referenceContact = o.value(QStringLiteral("referenceContact")).toBool(c.referenceContact);
    c.referenceNet = o.value(QStringLiteral("referenceNet")).toString(c.referenceNet);
    c.visionCorrection = o.value(QStringLiteral("visionCorrection")).toBool(c.visionCorrection);
    c.maxVisionCorrection = o.value(QStringLiteral("maxVisionCorrection")).toDouble(c.maxVisionCorrection);
    c.settleMs = o.value(QStringLiteral("settleMs")).toInt(c.settleMs);
    return c;
}

}  // namespace instaprobe
