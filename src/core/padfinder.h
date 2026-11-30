// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#pragma once

#include <QImage>
#include <QPointF>
#include <QVector>

namespace instaprobe {

struct PadDetection {
    bool found = false;
    QPointF centerPx;       // in the input image
    double diameterPx = 0;  // equivalent circle diameter
    double fill = 0;        // blob area / bounding box area
};

// Locates a bright copper/gold/HASL pad on darker solder mask.
//
// Works on a downscaled grey image: Otsu threshold, connected components,
// shape filter, then picks the blob nearest the expected position. No
// external vision library is needed for this task.
class PadFinder
{
   public:
    struct Options {
        double expectedDiameterPx = 0;  // 0 = accept any plausible size
        double sizeTolerance = 0.6;     // +/- fraction of expected diameter
        QPointF searchCenterPx{-1, -1}; // default: image centre
        double searchRadiusPx = -1;     // default: half the shorter side
        int workWidth = 320;            // processing resolution
    };

    static PadDetection find(const QImage &image, const Options &options);
    static PadDetection find(const QImage &image) { return find(image, Options{}); }

    // Exposed for tests.
    static int otsuThreshold(const QVector<int> &histogram);
};

// Camera pixel offset from the image centre -> machine mm offset.
// Image Y grows downwards, machine Y upwards; `rotationDeg` is the angle of
// the image X axis in machine coordinates.
QPointF pixelOffsetToMachine(QPointF pixelOffset, double mmPerPixel, double rotationDeg);
QPointF machineOffsetToPixel(QPointF machineOffset, double mmPerPixel, double rotationDeg);

}  // namespace instaprobe
