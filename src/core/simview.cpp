// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#include "simview.h"

#include <QPainter>
#include <QRandomGenerator>

#include "padfinder.h"

namespace instaprobe {

QImage renderSimulatedView(const QVector<SimPad> &pads, QPointF cameraCenter, QSize size, double mmPerPixel,
                           double rotationDeg, bool probeDown, quint32 noiseSeed)
{
    QImage img(size, QImage::Format_RGB32);
    img.fill(QColor(18, 72, 38));  // green solder mask

    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    const QPointF c(size.width() / 2.0, size.height() / 2.0);
    const double fovMm = std::max(size.width(), size.height()) * mmPerPixel;

    for (const SimPad &pad : pads) {
        const QPointF d = pad.pos - cameraCenter;
        if (std::abs(d.x()) > fovMm || std::abs(d.y()) > fovMm)
            continue;
        const QPointF px = c + machineOffsetToPixel(d, mmPerPixel, rotationDeg);
        const double r = pad.size / mmPerPixel / 2.0;
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(214, 176, 92));  // ENIG gold
        p.drawEllipse(px, r, r);
        if (pad.throughHole) {
            p.setBrush(QColor(10, 10, 10));
            p.drawEllipse(px, r * 0.45, r * 0.45);
        }
    }

    if (probeDown) {
        // The probe needle enters the view from the upper right.
        p.setPen(QPen(QColor(170, 170, 180), 6));
        p.drawLine(c, QPointF(size.width(), 0));
    }
    p.end();

    if (noiseSeed != 0) {
        QRandomGenerator rng(noiseSeed);
        for (int y = 0; y < img.height(); y += 2) {
            QRgb *row = reinterpret_cast<QRgb *>(img.scanLine(y));
            for (int x = 0; x < img.width(); x += 2) {
                const int n = int(rng.bounded(17)) - 8;
                const QRgb v = row[x];
                row[x] = qRgb(std::clamp(qRed(v) + n, 0, 255), std::clamp(qGreen(v) + n, 0, 255),
                              std::clamp(qBlue(v) + n, 0, 255));
            }
        }
    }
    return img;
}

}  // namespace instaprobe
