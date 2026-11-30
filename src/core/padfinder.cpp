// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#include "padfinder.h"

#include <QtMath>

#include <algorithm>
#include <cmath>
#include <limits>

namespace instaprobe {

int PadFinder::otsuThreshold(const QVector<int> &hist)
{
    long long total = 0;
    double sumAll = 0;
    for (int i = 0; i < hist.size(); ++i) {
        total += hist[i];
        sumAll += double(i) * hist[i];
    }
    if (total == 0)
        return 128;
    double sumB = 0;
    long long wB = 0;
    double bestVar = -1;
    int best = 128;
    for (int t = 0; t < hist.size(); ++t) {
        wB += hist[t];
        if (wB == 0)
            continue;
        const long long wF = total - wB;
        if (wF == 0)
            break;
        sumB += double(t) * hist[t];
        const double mB = sumB / double(wB);
        const double mF = (sumAll - sumB) / double(wF);
        const double var = double(wB) * double(wF) * (mB - mF) * (mB - mF);
        if (var > bestVar) {
            bestVar = var;
            best = t;
        }
    }
    return best;
}

PadDetection PadFinder::find(const QImage &input, const Options &opt)
{
    PadDetection result;
    if (input.isNull() || input.width() < 8 || input.height() < 8)
        return result;

    const double scale = input.width() > opt.workWidth ? double(opt.workWidth) / input.width() : 1.0;
    const QImage img = (scale < 1.0 ? input.scaledToWidth(opt.workWidth, Qt::SmoothTransformation) : input)
                           .convertToFormat(QImage::Format_Grayscale8);
    const int w = img.width();
    const int h = img.height();

    QVector<int> hist(256, 0);
    for (int y = 0; y < h; ++y) {
        const uchar *row = img.constScanLine(y);
        for (int x = 0; x < w; ++x)
            hist[row[x]]++;
    }
    const int threshold = otsuThreshold(hist);

    // Reject frames without contrast (lens cap, lights off).
    int lo = 0, hi = 255;
    while (lo < 255 && hist[lo] == 0)
        ++lo;
    while (hi > 0 && hist[hi] == 0)
        --hi;
    if (hi - lo < 40)
        return result;

    QVector<int> label(w * h, 0);
    QVector<int> stack;
    stack.reserve(1024);

    const QPointF center = opt.searchCenterPx.x() >= 0 ? opt.searchCenterPx * scale : QPointF(w / 2.0, h / 2.0);
    const double radius = opt.searchRadiusPx > 0 ? opt.searchRadiusPx * scale : std::min(w, h) / 2.0;
    const double expD = opt.expectedDiameterPx * scale;

    double bestDist = std::numeric_limits<double>::max();
    int nextLabel = 0;

    for (int y0 = 0; y0 < h; ++y0) {
        for (int x0 = 0; x0 < w; ++x0) {
            if (label[y0 * w + x0] != 0 || img.constScanLine(y0)[x0] <= threshold)
                continue;
            ++nextLabel;
            long long area = 0;
            double sx = 0, sy = 0;
            int minX = x0, maxX = x0, minY = y0, maxY = y0;
            bool touchesBorder = false;
            stack.clear();
            stack.append(y0 * w + x0);
            label[y0 * w + x0] = nextLabel;
            while (!stack.isEmpty()) {
                const int idx = stack.takeLast();
                const int x = idx % w;
                const int y = idx / w;
                ++area;
                sx += x;
                sy += y;
                minX = std::min(minX, x);
                maxX = std::max(maxX, x);
                minY = std::min(minY, y);
                maxY = std::max(maxY, y);
                if (x == 0 || y == 0 || x == w - 1 || y == h - 1)
                    touchesBorder = true;
                const int nb[4][2] = {{x + 1, y}, {x - 1, y}, {x, y + 1}, {x, y - 1}};
                for (const auto &n : nb) {
                    if (n[0] < 0 || n[1] < 0 || n[0] >= w || n[1] >= h)
                        continue;
                    const int j = n[1] * w + n[0];
                    if (label[j] == 0 && img.constScanLine(n[1])[n[0]] > threshold) {
                        label[j] = nextLabel;
                        stack.append(j);
                    }
                }
            }

            if (touchesBorder || area < 9)
                continue;
            const int bw = maxX - minX + 1;
            const int bh = maxY - minY + 1;
            const double fill = double(area) / double(bw * bh);
            const double aspect = double(std::max(bw, bh)) / double(std::min(bw, bh));
            if (fill < 0.45 || aspect > 3.0)
                continue;
            const double diameter = 2.0 * std::sqrt(double(area) / M_PI);
            if (expD > 0) {
                const double extent = std::max(bw, bh);  // tolerant to rings (TH pads)
                if (extent < expD * (1.0 - opt.sizeTolerance) || extent > expD * (1.0 + opt.sizeTolerance))
                    continue;
            }
            const QPointF c(sx / double(area) + 0.5, sy / double(area) + 0.5);
            const double d = std::hypot(c.x() - center.x(), c.y() - center.y());
            if (d > radius || d >= bestDist)
                continue;
            bestDist = d;
            result.found = true;
            result.centerPx = c / scale;
            result.diameterPx = diameter / scale;
            result.fill = fill;
        }
    }
    return result;
}

QPointF pixelOffsetToMachine(QPointF px, double mmPerPixel, double rotationDeg)
{
    const QPointF m(px.x() * mmPerPixel, -px.y() * mmPerPixel);
    const double r = qDegreesToRadians(rotationDeg);
    return {std::cos(r) * m.x() - std::sin(r) * m.y(), std::sin(r) * m.x() + std::cos(r) * m.y()};
}

QPointF machineOffsetToPixel(QPointF mm, double mmPerPixel, double rotationDeg)
{
    const double r = -qDegreesToRadians(rotationDeg);
    const QPointF m(std::cos(r) * mm.x() - std::sin(r) * mm.y(), std::sin(r) * mm.x() + std::cos(r) * mm.y());
    return {m.x() / mmPerPixel, -m.y() / mmPerPixel};
}

}  // namespace instaprobe
