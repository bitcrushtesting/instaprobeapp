// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#pragma once

#include <QElapsedTimer>
#include <QPointF>
#include <QVector>

#include <array>

#include "machineconfig.h"
#include "machinelink.h"
#include "simview.h"

// In-process stand-in for the ICT controller. Implements the command set of
// docs/PROTOCOL.md with simulated motion times and a virtual board whose
// true placement differs slightly from the nominal one, so that board
// alignment and camera correction can be exercised without hardware.
class SimulatedLink : public MachineLink
{
    Q_OBJECT
   public:
    struct BoardPad {
        QPointF pos;  // true machine position
        double size = 1.0;
        bool throughHole = false;
        QString net;
    };

    explicit SimulatedLink(const instaprobe::MachineConfig &config, QObject *parent = nullptr);

    bool isOpen() const override { return m_open; }
    QString description() const override { return QStringLiteral("Simulator"); }
    void close() override;
    void request(const QString &command, const QVariantMap &params, ReplyHandler handler,
                 int timeoutMs = 2000) override;

    void setConfig(const instaprobe::MachineConfig &config);
    void setBoard(const QVector<BoardPad> &pads);
    // Board under test powered: net voltages follow their names ("+3V3" -> 3.3 V)
    // and resistance/diode measurements are refused, as on the real board.
    void setPowered(bool powered) { m_powered = powered; }
    // Behave like controller firmware from before sys.nodes / probe I/O.
    void setLegacyFirmware(bool legacy) { m_legacy = legacy; }

    // Ground truth for the simulated cameras.
    QPointF headPosition(int head) const;
    bool probeDown(int head) const;
    QVector<instaprobe::SimPad> padsNear(QPointF machinePos, double radius) const;

   private:
    struct Head {
        QPointF from;
        QPointF to;
        qint64 start = 0;
        qint64 duration = 0;
        bool down = false;
        qint64 zDoneAt = 0;
        bool homed = false;
        // Probe head I/O. The extension UART is looped back (TX -> RX), as
        // with a loopback plug on J7.
        bool rotHomed = false;
        double angle = 0;
        bool light = false;
        int dout = 0;
        int uartBaud = 0;
        QByteArray uartRx;
    };

    LinkReply handle(const QString &command, const QVariantMap &params);
    LinkReply handleSystem(const QString &command, const QVariantMap &params, bool *handled);
    LinkReply handleProbeIo(int head, const QString &command, const QVariantMap &params, bool *handled);
    LinkReply status(int head) const;
    int headParam(const QVariantMap &params, LinkReply *error) const;
    QString netUnderProbe(int head) const;
    double measure(const QString &mode, const QString &a, const QString &b) const;
    double voltageBetween(const QString &a, const QString &b) const;
    QString netAt(const QString &contact) const;
    int measurementBoardFor(const QString &a, const QString &b, QString *why) const;
    qint64 now() const { return m_clock.elapsed(); }
    bool moving(int h) const;

    instaprobe::MachineConfig m_config;
    QVector<BoardPad> m_pads;
    std::array<Head, instaprobe::kMaxHeads> m_heads;
    QElapsedTimer m_clock;
    bool m_open = true;
    bool m_powered = false;
    bool m_legacy = false;
    QString m_route;  // external meter route "a,b"
    double m_speed = 200.0;  // mm/s
};
