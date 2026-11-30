// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#include "simulatedlink.h"

#include "protocol.h"

#include <QLineF>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <limits>

using namespace instaprobe;

static constexpr qint64 kZTravelMs = 120;

SimulatedLink::SimulatedLink(const MachineConfig &config, QObject *parent) : MachineLink(parent), m_config(config)
{
    m_clock.start();
    for (int i = 0; i < kMaxHeads; ++i)
        m_heads[i].from = m_heads[i].to = config.heads[i].home;
}

void SimulatedLink::close()
{
    if (!m_open)
        return;
    m_open = false;
}

void SimulatedLink::setConfig(const MachineConfig &config)
{
    m_config = config;
}

void SimulatedLink::setBoard(const QVector<BoardPad> &pads)
{
    m_pads = pads;
}

bool SimulatedLink::moving(int h) const
{
    return now() < m_heads[h].start + m_heads[h].duration;
}

QPointF SimulatedLink::headPosition(int h) const
{
    const Head &hd = m_heads[h];
    if (hd.duration <= 0)
        return hd.to;
    const double t = std::clamp(double(now() - hd.start) / double(hd.duration), 0.0, 1.0);
    return hd.from + (hd.to - hd.from) * t;
}

bool SimulatedLink::probeDown(int h) const
{
    return m_heads[h].down && now() >= m_heads[h].zDoneAt;
}

QVector<SimPad> SimulatedLink::padsNear(QPointF p, double radius) const
{
    QVector<SimPad> out;
    for (const BoardPad &b : m_pads)
        if (std::abs(b.pos.x() - p.x()) < radius && std::abs(b.pos.y() - p.y()) < radius)
            out.append({b.pos, b.size, b.throughHole});
    return out;
}

void SimulatedLink::request(const QString &command, const QVariantMap &params, ReplyHandler handler, int timeoutMs)
{
    Q_UNUSED(timeoutMs);
    const LinkReply reply = m_open ? handle(command, params) : LinkReply{false, QStringLiteral("not connected"), {}};
    // Round trip latency of the USB link.
    QTimer::singleShot(2, this, [handler, reply] { handler(reply); });
}

int SimulatedLink::headParam(const QVariantMap &params, LinkReply *error) const
{
    const int h = protocol::headOf(m_config, params.value(protocol::kGantry).toString());
    if (h < 0) {
        error->ok = false;
        error->message = QStringLiteral("invalid gantry");
        return -1;
    }
    return h;
}

LinkReply SimulatedLink::status(int h) const
{
    LinkReply r{true, QStringLiteral("ok"), {}};
    const QPointF p = headPosition(h);
    r.data[QStringLiteral("x")] = QString::number(p.x(), 'f', 3);
    r.data[QStringLiteral("y")] = QString::number(p.y(), 'f', 3);
    const bool zBusy = now() < m_heads[h].zDoneAt;
    r.data[QStringLiteral("z")] = m_heads[h].down ? QStringLiteral("down") : QStringLiteral("up");
    r.data[QStringLiteral("state")] = (moving(h) || zBusy) ? QStringLiteral("moving") : QStringLiteral("idle");
    r.data[QStringLiteral("light")] = QStringLiteral("0");  // no lighting fitted
    return r;
}

LinkReply SimulatedLink::handle(const QString &cmd, const QVariantMap &params)
{
    LinkReply r{true, QStringLiteral("ok"), {}};
    if (cmd == QLatin1String("ping")) {
        r.message = QStringLiteral("pong");
        return r;
    }
    if (cmd == protocol::kVersion) {
        r.message = QStringLiteral("instaprobe_sim");
        r.data[QStringLiteral("firmware")] = QStringLiteral("sim");
        r.data[QStringLiteral("protocol")] = QStringLiteral("1");
        return r;
    }
    if (cmd == protocol::kGantryInfo) {
        QStringList present;
        for (int i = 0; i < m_config.headCount; ++i)
            present << QString::number(m_config.heads[i].gantry);
        r.data[protocol::kCount] = QString::number(m_config.headCount);
        r.data[protocol::kPresent] = present.join(QLatin1Char(','));
        return r;
    }
    if (cmd == protocol::kGantryStop) {
        for (int h = 0; h < kMaxHeads; ++h) {
            const QPointF p = headPosition(h);
            m_heads[h].from = m_heads[h].to = p;
            m_heads[h].duration = 0;
        }
        return r;
    }

    // measure addresses heads as 'a'/'b' instead of 'head'.
    if (cmd == protocol::kMeasInfo) {
        r.data[QStringLiteral("boards")] = formatMeasurementBoards(m_config.measurementBoards);
        return r;
    }
    if (cmd == protocol::kMeasConnect) {
        QString why;
        const QString a = params.value(QStringLiteral("a")).toString();
        const QString b = params.value(QStringLiteral("b")).toString();
        if (measurementBoardFor(a, b, &why) < 0) {
            r = {false, why, {}};
            return r;
        }
        m_route = a + QLatin1Char(',') + b;
        return r;
    }
    if (cmd == protocol::kMeasRelease) {
        m_route.clear();
        return r;
    }
    if (cmd == protocol::kMeasStatus) {
        // Like the controller: "idle", plus " route=a,b" on the board whose jacks are connected.
        QString routed;
        if (!m_route.isEmpty()) {
            QString why;
            const int b = measurementBoardFor(m_route.section(QLatin1Char(','), 0, 0),
                                              m_route.section(QLatin1Char(','), 1, 1), &why);
            routed = b >= 0 ? QString::number(m_config.measurementBoards[b].node) : QString();
        }
        for (const MeasurementBoard &mb : m_config.measurementBoards) {
            const QString node = QString::number(mb.node);
            r.data[QStringLiteral("b") + node] =
                node == routed ? QStringLiteral("idle route=") + m_route : QStringLiteral("idle");
        }
        return r;
    }
    if (cmd == protocol::kMeasRead) {
        const QString mode = params.value(QStringLiteral("mode")).toString();
        const QString a = params.value(QStringLiteral("a")).toString();
        const QString b = params.value(QStringLiteral("b")).toString();
        QString why;
        if (measurementBoardFor(a, b, &why) < 0) {
            r = {false, why, {}};
            return r;
        }
        m_route.clear();  // a measurement ends any meter route
        // Like the reference board: no resistance/diode measurement on a live circuit.
        if (mode != QLatin1String("volt") && std::abs(voltageBetween(a, b)) > 0.15) {
            r = {false, QStringLiteral("circuit is powered"), {}};
            return r;
        }
        const double v = measure(mode, a, b);
        // Firmware format: 5 significant digits as mantissa e exponent, "47000e-1".
        r.data[QStringLiteral("value")] = std::isinf(v) || std::abs(v) > 1e12 ? QStringLiteral("OL") : QString::number(v, 'g', 5);
        r.data[QStringLiteral("unit")] = mode == QLatin1String("res") ? QStringLiteral("ohm") : QStringLiteral("V");
        return r;
    }

    const int h = headParam(params, &r);
    if (h < 0)
        return r;
    Head &hd = m_heads[h];

    if (cmd == protocol::kGantryStatus)
        return status(h);

    if (cmd == protocol::kGantryLight) {
        r = {false, QStringLiteral("no lighting fitted"), {}};
        return r;
    }

    if (cmd == protocol::kGantryMove || cmd == protocol::kGantryHome) {
        if (moving(h)) {
            r = {false, QStringLiteral("busy"), {}};
            return r;
        }
        // Homing lifts the probe to its Z sensor first; a move must not.
        if (cmd == protocol::kGantryMove && (hd.down || now() < hd.zDoneAt)) {
            r = {false, QStringLiteral("probe is down"), {}};
            return r;
        }
        QPointF target = m_config.heads[h].home;
        if (cmd == protocol::kGantryMove && !hd.homed) {
            r = {false, QStringLiteral("head not homed"), {}};
            return r;
        }
        if (cmd == protocol::kGantryMove) {
            bool okX = false, okY = false;
            target = QPointF(params.value(QStringLiteral("x")).toString().toDouble(&okX),
                             params.value(QStringLiteral("y")).toString().toDouble(&okY));
            if (!okX || !okY) {
                r = {false, QStringLiteral("invalid coordinates"), {}};
                return r;
            }
            const QRectF t = m_config.heads[h].travel;
            if (target.x() < t.left() || target.x() > t.right() || target.y() < t.top() || target.y() > t.bottom()) {
                r = {false, QStringLiteral("target outside travel"), {}};
                return r;
            }
        } else {
            hd.homed = true;
            hd.down = false;
        }
        hd.from = headPosition(h);
        hd.to = target;
        hd.start = std::max(now(), hd.zDoneAt);
        // Trapezoid-ish: constant speed plus a fixed acceleration overhead.
        hd.duration = qint64(QLineF(hd.from, hd.to).length() / m_speed * 1000.0) + 30;
        return r;
    }

    if (cmd == protocol::kGantryProbe) {
        if (moving(h)) {
            r = {false, QStringLiteral("busy"), {}};
            return r;
        }
        if (!hd.homed) {
            r = {false, QStringLiteral("probe not homed"), {}};
            return r;
        }
        const QString action = params.value(QStringLiteral("action")).toString();
        if (action != QLatin1String("down") && action != QLatin1String("up")) {
            r = {false, QStringLiteral("action must be down or up"), {}};
            return r;
        }
        hd.down = action == QLatin1String("down");
        hd.zDoneAt = now() + kZTravelMs;
        return r;
    }

    r = {false, QStringLiteral("unknown command"), {}};
    return r;
}

QString SimulatedLink::netUnderProbe(int h) const
{
    if (!probeDown(h))
        return {};
    const QPointF tip = headPosition(h);
    for (const BoardPad &p : m_pads)
        if (QLineF(p.pos, tip).length() <= p.size / 2.0)
            return p.net;
    return {};
}

static double netVoltage(const QString &net)
{
    // "+3V3", "+3.3V", "5V_OUT", "+12V" -> volts. Ground nets are 0 V; any
    // other net of a powered board is taken to be a 3.3 V logic signal.
    static const QRegularExpression re(QStringLiteral("(\\d+)(?:[V.](\\d+))?V?"));
    constexpr double kLogicLevel = 3.3;
    if (net.contains(QLatin1String("GND"), Qt::CaseInsensitive))
        return 0.0;
    if (!net.contains(QLatin1Char('V')))
        return kLogicLevel;
    const auto m = re.match(net);
    if (!m.hasMatch())
        return kLogicLevel;
    return (m.captured(1) + QLatin1Char('.') + (m.captured(2).isEmpty() ? QStringLiteral("0") : m.captured(2)))
        .toDouble();
}

int SimulatedLink::measurementBoardFor(const QString &a, const QString &b, QString *why) const
{
    // Like the controller: the board serving the gantry contacts; "ref" is
    // that board's reference contact.
    if (a == b) {
        *why = QStringLiteral("a and b must be two different contacts");
        return -1;
    }
    int board = -1;
    for (const QString &c : {a, b}) {
        if (c == protocol::kReference)
            continue;
        const int h = protocol::headOf(m_config, c);
        const int mb = h >= 0 ? m_config.measurementBoard(h) : -1;
        if (mb < 0) {
            *why = QStringLiteral("measurement rejected");
            return -1;
        }
        if (board >= 0 && board != mb) {
            *why = QStringLiteral("contacts on different measurement boards");
            return -1;
        }
        board = mb;
    }
    if (board < 0 || ((a == protocol::kReference || b == protocol::kReference) && !m_config.measurementBoards[board].reference)) {
        *why = QStringLiteral("measurement rejected");
        return -1;
    }
    return board;
}

QString SimulatedLink::netAt(const QString &contact) const
{
    if (contact == protocol::kReference)
        return m_config.referenceContact ? m_config.referenceNet : QString();
    const int h = protocol::headOf(m_config, contact);
    return h >= 0 ? netUnderProbe(h) : QString();
}

double SimulatedLink::voltageBetween(const QString &a, const QString &b) const
{
    const QString na = netAt(a);
    const QString nb = netAt(b);
    if (!m_powered || na.isEmpty() || nb.isEmpty())
        return 0.0;
    return netVoltage(na) - netVoltage(nb);
}

double SimulatedLink::measure(const QString &mode, const QString &a, const QString &b) const
{
    const QString na = netAt(a);
    const QString nb = netAt(b);
    auto *rng = QRandomGenerator::global();
    const double noise = 1.0 + (rng->generateDouble() - 0.5) * 0.02;

    if (mode == QLatin1String("volt")) {
        const double v = voltageBetween(a, b) * noise;  // a - b, may be negative
        return std::abs(v) > 35.0 ? std::numeric_limits<double>::infinity() : v;
    }
    if (na.isEmpty() || nb.isEmpty())
        return std::numeric_limits<double>::infinity();  // a probe missed its pad
    if (na == nb)
        return 0.05 + rng->generateDouble() * 0.2;

    // Deterministic "assembled board": most net pairs are isolated, some are
    // joined by components.
    const QString key = na < nb ? na + QLatin1Char('|') + nb : nb + QLatin1Char('|') + na;
    // FNV-1a: stable across processes (qHash is seeded per process), so a
    // golden-board learn run and later test runs see the same board.
    quint32 hsh = 2166136261u;
    for (const char c : key.toUtf8())
        hsh = (hsh ^ quint8(c)) * 16777619u;
    if (mode == QLatin1String("diode"))
        return (hsh % 3 == 0) ? 0.62 * noise : std::numeric_limits<double>::infinity();
    if (hsh % 10 < 7)
        return std::numeric_limits<double>::infinity();
    const double decade = std::pow(10.0, 1 + double(hsh % 5));  // 10 .. 100k
    return decade * (1.0 + double((hsh / 7) % 9)) * noise;
}
