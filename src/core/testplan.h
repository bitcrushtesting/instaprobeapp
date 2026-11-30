// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <limits>

#include "boardtransform.h"
#include "machineconfig.h"
#include "testpoint.h"

namespace instaprobe {

enum class TestKind { Continuity = 0, Isolation, Resistance, Voltage, Diode };
enum class StepStatus { Pending = 0, Running, Pass, Fail, Error, Skipped };

QString testKindToString(TestKind k);
TestKind testKindFromString(const QString &s);
QString stepStatusToString(StepStatus s);
QString testKindUnit(TestKind k);
// Measurement mode sent to the machine: "res", "volt" or "diode".
QString testKindMode(TestKind k);

// Isolation threshold set when learning finds an open circuit.
inline constexpr double kLearnIsolationMinOhm = 1.0e6;

// Second probe of a step is the fixed fixture reference contact.
inline constexpr int kReferencePoint = -2;

struct TestStep {
    QString name;
    TestKind kind = TestKind::Continuity;
    int pointA = -1;
    int pointB = kReferencePoint;
    // Pass window, inclusive. NaN = unbounded on that side.
    double minValue = std::numeric_limits<double>::quiet_NaN();
    double maxValue = std::numeric_limits<double>::quiet_NaN();
    bool enabled = true;

    // Filled by TestPlanner::plan().
    int headA = -1;
    int headB = -1;  // -1 when pointB is the reference contact

    // Filled by the test runner.
    StepStatus status = StepStatus::Pending;
    double measured = std::numeric_limits<double>::quiet_NaN();
    QString message;

    bool usesReference() const { return pointB == kReferencePoint; }
    bool isPlanned() const { return headA >= 0 && (usesReference() || headB >= 0); }

    // Compare `value` with the limits and set status/measured.
    void evaluate(double value);
    // Golden-board learning: keep passing threshold tests, otherwise centre a
    // +/- tolerance window on the measured value.
    void learn(double value, double tolerancePercent);
    void resetResult();

    QJsonObject toJson(bool withResult) const;
    static TestStep fromJson(const QJsonObject &o);
};

using TestStepList = QVector<TestStep>;

struct PlanOptions {
    bool continuity = true;      // chain test points within each net
    bool isolation = true;       // neighbouring nets must not be shorted
    bool referenceTests = false; // every net against the reference contact
    double continuityMaxOhm = 10.0;
    double isolationMinOhm = 1.0e6;
    int isolationNeighbours = 2;  // nearest other nets checked per net
};

class TestPlanner
{
   public:
    // Create test steps from the enabled test points.
    static TestStepList generate(const TestPointList &points, const PlanOptions &options,
                                 const MachineConfig &machine, QStringList *warnings = nullptr);

    // Assign heads to every step and reorder for short travel. Steps that no
    // head (pair) can execute are moved to the end, marked Skipped, with the
    // reason in `message`. Returns human readable warnings.
    static QStringList plan(TestStepList &steps, const TestPointList &points, const BoardTransform &transform,
                            const MachineConfig &machine);
};

}  // namespace instaprobe
