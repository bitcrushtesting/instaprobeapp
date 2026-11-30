// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#pragma once

#include <QJsonObject>
#include <QPointF>
#include <QVector>

namespace instaprobe {

// Rigid 2D transform from board coordinates (KiCad export, mm, Y up) to
// machine coordinates (mm, as seen from above the fixture).
//
//   machine = R(rotation) * M * board + translation
//
// where M mirrors X when the board is loaded bottom side up. PCBs do not
// scale, so the fit is rigid (Kabsch); the residual reveals bad references.
class BoardTransform
{
   public:
    BoardTransform() = default;
    BoardTransform(double rotationDeg, QPointF translation, bool mirrored);

    QPointF map(QPointF board) const;
    QPointF inverted(QPointF machine) const;

    double rotationDeg() const { return m_rotationDeg; }
    QPointF translation() const { return m_translation; }
    bool mirrored() const { return m_mirrored; }

    // Least-squares rigid fit. One pair yields translation only (keeping
    // `fallbackRotationDeg`), two or more also solve the rotation.
    // Returns false if the inputs are empty or of different length.
    static bool fit(const QVector<QPointF> &board, const QVector<QPointF> &machine, bool mirrored,
                    BoardTransform *out, double *rmsErrorMm = nullptr, double fallbackRotationDeg = 0.0);

    QJsonObject toJson() const;
    static BoardTransform fromJson(const QJsonObject &o);

    bool operator==(const BoardTransform &o) const = default;

   private:
    double m_rotationDeg = 0.0;
    QPointF m_translation;
    bool m_mirrored = false;
};

}  // namespace instaprobe
