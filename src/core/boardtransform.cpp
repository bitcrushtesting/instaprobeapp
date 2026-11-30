// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#include "boardtransform.h"

#include <QtMath>

#include <cmath>

namespace instaprobe {

BoardTransform::BoardTransform(double rotationDeg, QPointF translation, bool mirrored)
    : m_rotationDeg(rotationDeg), m_translation(translation), m_mirrored(mirrored)
{
}

static QPointF rotate(QPointF p, double rad)
{
    const double c = std::cos(rad);
    const double s = std::sin(rad);
    return {c * p.x() - s * p.y(), s * p.x() + c * p.y()};
}

QPointF BoardTransform::map(QPointF board) const
{
    if (m_mirrored)
        board.setX(-board.x());
    return rotate(board, qDegreesToRadians(m_rotationDeg)) + m_translation;
}

QPointF BoardTransform::inverted(QPointF machine) const
{
    QPointF b = rotate(machine - m_translation, -qDegreesToRadians(m_rotationDeg));
    if (m_mirrored)
        b.setX(-b.x());
    return b;
}

bool BoardTransform::fit(const QVector<QPointF> &board, const QVector<QPointF> &machine, bool mirrored,
                         BoardTransform *out, double *rmsErrorMm, double fallbackRotationDeg)
{
    const qsizetype n = board.size();
    if (n == 0 || n != machine.size() || out == nullptr)
        return false;

    QVector<QPointF> b(board);
    if (mirrored)
        for (QPointF &p : b)
            p.setX(-p.x());

    QPointF cb, cm;
    for (qsizetype i = 0; i < n; ++i) {
        cb += b[i];
        cm += machine[i];
    }
    cb /= double(n);
    cm /= double(n);

    double rotationRad = qDegreesToRadians(fallbackRotationDeg);
    if (n >= 2) {
        // 2D Kabsch: maximise sum of dot products of centred pairs.
        double sDot = 0.0;
        double sCross = 0.0;
        for (qsizetype i = 0; i < n; ++i) {
            const QPointF p = b[i] - cb;
            const QPointF q = machine[i] - cm;
            sDot += p.x() * q.x() + p.y() * q.y();
            sCross += p.x() * q.y() - p.y() * q.x();
        }
        if (sDot != 0.0 || sCross != 0.0)
            rotationRad = std::atan2(sCross, sDot);
    }

    const QPointF t = cm - rotate(cb, rotationRad);
    *out = BoardTransform(qRadiansToDegrees(rotationRad), t, mirrored);

    if (rmsErrorMm) {
        double sum = 0.0;
        for (qsizetype i = 0; i < n; ++i) {
            const QPointF d = out->map(board[i]) - machine[i];
            sum += d.x() * d.x() + d.y() * d.y();
        }
        *rmsErrorMm = std::sqrt(sum / double(n));
    }
    return true;
}

QJsonObject BoardTransform::toJson() const
{
    return {{QStringLiteral("rotationDeg"), m_rotationDeg},
            {QStringLiteral("tx"), m_translation.x()},
            {QStringLiteral("ty"), m_translation.y()},
            {QStringLiteral("mirrored"), m_mirrored}};
}

BoardTransform BoardTransform::fromJson(const QJsonObject &o)
{
    return BoardTransform(o.value(QStringLiteral("rotationDeg")).toDouble(),
                          QPointF(o.value(QStringLiteral("tx")).toDouble(), o.value(QStringLiteral("ty")).toDouble()),
                          o.value(QStringLiteral("mirrored")).toBool());
}

}  // namespace instaprobe
