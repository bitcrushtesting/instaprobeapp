// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#pragma once

#include <QImage>
#include <QPointF>
#include <QSize>
#include <QVector>

namespace instaprobe {

// A pad of the virtual board, in machine coordinates (true placement).
struct SimPad {
    QPointF pos;
    double size = 1.0;
    bool throughHole = false;
};

// Render what a head camera centred on `cameraCenter` would see.
QImage renderSimulatedView(const QVector<SimPad> &pads, QPointF cameraCenter, QSize size, double mmPerPixel,
                           double rotationDeg, bool probeDown = false, quint32 noiseSeed = 0);

}  // namespace instaprobe
