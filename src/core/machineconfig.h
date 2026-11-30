// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#pragma once

#include <QJsonObject>
#include <QPointF>
#include <QRectF>
#include <QList>
#include <QString>

#include <array>

#include "testpoint.h"

namespace instaprobe {

inline constexpr int kMaxHeads = 4;

// Whether a head probes from above or below the fixture.
enum class HeadSide { Upper = 0, Lower = 1 };

// A reference (measurement) board: a relay matrix plus instrument that
// connects two contacts. Each board serves its own gantries and has its own
// fixture reference contact; a measurement never spans two boards.
struct MeasurementBoard {
    int node = 9;               // CAN node id
    QList<int> gantries{1, 2};  // controller gantry positions wired to its probe inputs
    bool reference = true;      // REF contact fitted

    bool operator==(const MeasurementBoard &) const = default;
    QJsonObject toJson() const;
    static MeasurementBoard fromJson(const QJsonObject &o);
};

// "9:1,2;10:3,4" (controller meas.info) <-> boards. Invalid parts are skipped.
QList<MeasurementBoard> parseMeasurementBoards(const QString &text);
QString formatMeasurementBoards(const QList<MeasurementBoard> &boards);

// Static description of one test head. All coordinates are machine mm.
struct HeadConfig {
    // Controller gantry position (DIP switch), 1..4: 1 TOP_1, 2 TOP_2,
    // 3 BOT_1, 4 BOT_2. Fitted gantries need not be contiguous.
    int gantry = 1;
    QString name;
    HeadSide side = HeadSide::Upper;
    QRectF travel;        // reachable probe-tip area
    QPointF home;         // park position
    QPointF cameraOffset; // camera centre minus probe tip
    double mmPerPixel = 0.02;
    double cameraRotationDeg = 0.0;  // image X axis vs machine X axis
    QString cameraDevice;            // QCameraDevice::id(), empty = none

    QJsonObject toJson() const;
    static HeadConfig fromJson(const QJsonObject &o, const HeadConfig &defaults);
};

struct MachineConfig {
    int headCount = 2;  // 1..kMaxHeads
    std::array<HeadConfig, kMaxHeads> heads;

    // Minimum distance between a head and any other head's path (mm).
    double headClearance = 15.0;
    // Minimum spacing of two probe tips taking part in one measurement (mm).
    double minProbePitch = 0.5;

    // Board placement: which side faces the upper heads, and where the board
    // lower-left corner sits in the fixture (nominal, before alignment).
    BoardSide boardSideUp = BoardSide::Top;
    QPointF boardOrigin{40.0, 30.0};

    // Reference boards and the gantries they serve. Heads on other gantries
    // can move (and look) but never take part in a measurement. Default: one
    // board for up to two heads, two boards (1+2, 3+4) for a full setup.
    QList<MeasurementBoard> measurementBoards{MeasurementBoard{}};

    // A fixed fixture contact (e.g. a GND clamp) usable as the second probe.
    bool referenceContact = true;
    QString referenceNet = QStringLiteral("GND");

    // Vision correction before each probe touch-down.
    bool visionCorrection = true;
    double maxVisionCorrection = 1.0;  // mm
    int settleMs = 80;

    static MachineConfig defaults(int headCount = 2);

    // Upper heads touch the side facing up, lower heads the opposite side.
    BoardSide sideForHead(int head) const;
    // Index of the configured head on controller gantry `gantry`, or -1.
    int headForGantry(int gantry) const;
    // Make the heads match the gantries the controller reports (e.g. {1, 2, 4}).
    // Existing per-gantry settings are kept; new gantries get defaults.
    // Returns true if the configuration changed.
    bool adoptGantries(QList<int> present);
    bool canReach(int head, QPointF machinePos) const;
    bool canContact(int head, const TestPoint &tp) const;
    // Index into measurementBoards for a head, -1 if it has no probe input.
    int measurementBoard(int head) const;
    bool canMeasure(int head) const { return measurementBoard(head) >= 0; }
    // Both heads on the same board (a measurement can't span two boards).
    bool canMeasurePair(int headA, int headB) const;
    // Head can be measured against the fixture reference.
    bool canMeasureToReference(int head) const;
    int measuringHeadCount() const;
    // Most measuring heads on any one board: two-probe tests need >= 2.
    int maxHeadsPerBoard() const;

    QJsonObject toJson() const;
    static MachineConfig fromJson(const QJsonObject &o);
};

}  // namespace instaprobe
