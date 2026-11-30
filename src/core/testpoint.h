// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#pragma once

#include <QJsonObject>
#include <QPointF>
#include <QString>
#include <QVector>

namespace instaprobe {

// Which copper side of the board a pad can be contacted from.
enum class BoardSide { Top = 0, Bottom = 1, Both = 2 };

QString boardSideToString(BoardSide side);
BoardSide boardSideFromString(const QString &s, BoardSide fallback = BoardSide::Top);

// One contactable pad, in board coordinates.
//
// Board coordinates are millimetres with the Y axis pointing *up*, exactly as
// KiCad writes them into IPC-D-356 and position files (KiCad negates its
// internal Y-down coordinates on export).
struct TestPoint {
    QString reference;  // footprint reference, e.g. "TP3" or "VIA"
    QString pin;        // pad number, may be empty
    QString net;        // net name, empty if unknown/unconnected
    QPointF position;   // mm, board coordinates
    BoardSide side = BoardSide::Top;
    double padSize = 1.0;  // mm, largest pad dimension (used by vision)
    bool throughHole = false;
    bool enabled = true;

    // Human readable identifier, "TP3" or "U1.4" when a reference has several pads.
    QString label;

    QJsonObject toJson() const;
    static TestPoint fromJson(const QJsonObject &o);
};

using TestPointList = QVector<TestPoint>;

// Assign `label` for every point: the bare reference if it is unique,
// otherwise "reference.pin".
void assignLabels(TestPointList &points);

}  // namespace instaprobe
