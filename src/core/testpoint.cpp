// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#include "testpoint.h"

#include <QHash>

namespace instaprobe {

QString boardSideToString(BoardSide side)
{
    switch (side) {
    case BoardSide::Top:
        return QStringLiteral("top");
    case BoardSide::Bottom:
        return QStringLiteral("bottom");
    case BoardSide::Both:
        return QStringLiteral("both");
    }
    return QStringLiteral("top");
}

BoardSide boardSideFromString(const QString &s, BoardSide fallback)
{
    const QString v = s.trimmed().toLower();
    if (v == QLatin1String("top") || v == QLatin1String("front") || v == QLatin1String("f.cu"))
        return BoardSide::Top;
    if (v == QLatin1String("bottom") || v == QLatin1String("back") || v == QLatin1String("b.cu"))
        return BoardSide::Bottom;
    if (v == QLatin1String("both") || v == QLatin1String("through"))
        return BoardSide::Both;
    return fallback;
}

QJsonObject TestPoint::toJson() const
{
    QJsonObject o;
    o[QStringLiteral("reference")] = reference;
    if (!pin.isEmpty())
        o[QStringLiteral("pin")] = pin;
    o[QStringLiteral("net")] = net;
    o[QStringLiteral("x")] = position.x();
    o[QStringLiteral("y")] = position.y();
    o[QStringLiteral("side")] = boardSideToString(side);
    o[QStringLiteral("padSize")] = padSize;
    if (throughHole)
        o[QStringLiteral("throughHole")] = true;
    if (!enabled)
        o[QStringLiteral("enabled")] = false;
    return o;
}

TestPoint TestPoint::fromJson(const QJsonObject &o)
{
    TestPoint p;
    p.reference = o.value(QStringLiteral("reference")).toString(o.value(QStringLiteral("name")).toString());
    p.pin = o.value(QStringLiteral("pin")).toString();
    p.net = o.value(QStringLiteral("net")).toString();
    p.position = QPointF(o.value(QStringLiteral("x")).toDouble(), o.value(QStringLiteral("y")).toDouble());
    p.side = boardSideFromString(o.value(QStringLiteral("side")).toString(), BoardSide::Top);
    p.padSize = o.value(QStringLiteral("padSize")).toDouble(1.0);
    p.throughHole = o.value(QStringLiteral("throughHole")).toBool(false);
    p.enabled = o.value(QStringLiteral("enabled")).toBool(true);
    return p;
}

void assignLabels(TestPointList &points)
{
    QHash<QString, int> pinsPerRef;
    for (const TestPoint &p : points)
        pinsPerRef[p.reference]++;
    for (TestPoint &p : points) {
        if (pinsPerRef.value(p.reference) <= 1 || p.pin.isEmpty())
            p.label = p.reference;
        else
            p.label = p.reference + QLatin1Char('.') + p.pin;
    }
}

}  // namespace instaprobe
