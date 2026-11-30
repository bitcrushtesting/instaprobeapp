// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#pragma once

#include <QList>
#include <QString>

#include "machineconfig.h"

// Command and parameter names of the controller host protocol
// (docs/PROTOCOL.md; firmware repository instaprobe_main/README.md "Host protocol").
// Shared by Machine and SimulatedLink so they cannot drift apart.
namespace protocol {

inline const QString kVersion = QStringLiteral("version");
inline const QString kGantryInfo = QStringLiteral("gantry.info");
inline const QString kGantryStatus = QStringLiteral("gantry.status");
inline const QString kGantryMove = QStringLiteral("gantry.move");
inline const QString kGantryHome = QStringLiteral("gantry.home");
inline const QString kGantryProbe = QStringLiteral("gantry.probe");
inline const QString kGantryLight = QStringLiteral("gantry.light");    // gantry, on, duty 0..100: probe head light
inline const QString kGantryRotate = QStringLiteral("gantry.rotate");  // gantry, angle (deg, absolute): tilted needle
inline const QString kGantryDout = QStringLiteral("gantry.dout");      // gantry, duty 0..100: open-drain output
inline const QString kGantryUartConfig = QStringLiteral("gantry.uart.config");  // gantry, baud (0 = off)
inline const QString kGantryUartSend = QStringLiteral("gantry.uart.send");      // gantry, text= or hex= (<= 15 bytes)
inline const QString kGantryUartRecv = QStringLiteral("gantry.uart.recv");      // gantry -> hex, more
inline const QString kSysNodes = QStringLiteral("sys.nodes");          // count, nodes "1,2,5,9"; ready/discovering
inline const QString kSysNode = QStringLiteral("sys.node");            // node -> type, uid, firmware, position, alive
inline const QString kSysDiscover = QStringLiteral("sys.discover");    // nodes drop their id and are found again
inline const QString kSysSelftest = QStringLiteral("sys.selftest");    // pass/warn/fail + one entry per check
inline const QString kSysPdb = QStringLiteral("sys.pdb");              // serial, product, date, hw_rev
inline const QString kGantryStop = QStringLiteral("gantry.stop");
inline const QString kMeasRead = QStringLiteral("meas.read");
inline const QString kMeasInfo = QStringLiteral("meas.info");      // boards "9:1,2;10:3,4"
inline const QString kMeasStatus = QStringLiteral("meas.status");  // b<node>, route
inline const QString kMeasConnect = QStringLiteral("meas.connect");  // a -> METER HI, b -> LO
inline const QString kMeasRelease = QStringLiteral("meas.release");

// Parameters / data keys
inline const QString kGantry = QStringLiteral("gantry");  // "1".."4"
inline const QString kCount = QStringLiteral("count");
inline const QString kReference = QStringLiteral("ref");

inline const QString kPresent = QStringLiteral("present");  // gantry.info: "1,2,4"
inline const QString kAngle = QStringLiteral("angle");      // gantry.status/rotate: degrees, "unknown" until homed
inline const QString kDuty = QStringLiteral("duty");        // gantry.light/dout: 0..100
inline constexpr int kUartChunk = 15;  // gantry.uart.send/recv: bytes per request
inline const QString kWarning = QStringLiteral("warning");  // gantry.info: "duplicate position 2"

// Firmware rejects that mean "home first".
inline bool isNotHomed(const QString &message)
{
    return message.contains(QLatin1String("not homed"));
}

// App heads are slots 0..headCount-1; each is bound to a controller gantry
// position (HeadConfig::gantry, 1..4), which need not be contiguous.
inline QString gantryOf(const instaprobe::MachineConfig &config, int head)
{
    return QString::number(config.heads[head].gantry);
}

// Head slot for a gantry number string, -1 if not fitted/invalid.
inline int headOf(const instaprobe::MachineConfig &config, const QString &s)
{
    bool ok = false;
    const int g = s.toInt(&ok);
    return ok ? config.headForGantry(g) : -1;
}

// "1,2,4" -> {1, 2, 4}
inline QList<int> parseGantryList(const QString &s)
{
    QList<int> out;
    for (const QString &t : s.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        bool ok = false;
        const int g = t.trimmed().toInt(&ok);
        if (ok)
            out << g;
    }
    return out;
}

// ---------------------------------------------------------------------------
// Finding the controller: the main board's FT230X USB-UART, EEPROM programmed
// as described in docs/FT230X.md. FTDI's VID/PID are kept so the stock
// drivers work; the product string and serial prefix identify our board.
inline constexpr quint16 kFtdiVid = 0x0403;
inline constexpr quint16 kFt230xPid = 0x6015;
inline const QString kUsbProduct = QStringLiteral("Instaprobe Controller");
inline const QString kUsbSerialPrefix = QStringLiteral("IPC");
// `version` reply message of the main controller firmware.
inline const QString kControllerName = QStringLiteral("instaprobe_main");

enum class PortMatch {
    None,           // not an FT230X: never probed automatically
    GenericFt230x,  // FT230X with factory EEPROM: probed only on request
    Instaprobe,     // programmed FT230X: probed automatically
};

inline PortMatch classifyPort(bool hasIds, quint16 vid, quint16 pid, const QString &description,
                              const QString &manufacturer, const QString &serial)
{
    // Product strings show up as the description on macOS/Linux; Windows
    // reports the driver's name instead, so the serial prefix matters there.
    if (description.contains(QLatin1String("Instaprobe"), Qt::CaseInsensitive) ||
        manufacturer.contains(QLatin1String("Instaprobe"), Qt::CaseInsensitive) ||
        serial.startsWith(kUsbSerialPrefix, Qt::CaseInsensitive))
        return PortMatch::Instaprobe;
    if (hasIds && vid == kFtdiVid && pid == kFt230xPid)
        return PortMatch::GenericFt230x;
    return PortMatch::None;
}

struct PortCandidate {
    QString name;
    QString serial;
    PortMatch match = PortMatch::None;
};

struct Selection {
    QStringList ports;      // probe in this order
    QStringList ambiguous;  // several controllers, none remembered: let the user pick
};

// Which ports to probe for the controller.
//  * A remembered controller serial wins: with it present, only that port is
//    tried, so a PC with several testers never grabs the wrong one.
//  * Several Instaprobe controllers and none remembered: nothing is probed
//    automatically; `ambiguous` lists them for the user to choose.
//  * Otherwise Instaprobe-labelled ports (last used first), then - only when
//    `includeGeneric` - factory FT230X chips.
inline Selection selectPorts(const QList<PortCandidate> &ports, const QString &preferredSerial,
                             const QString &lastPort, bool includeGeneric)
{
    Selection sel;
    QStringList strong, generic;
    for (const PortCandidate &p : ports) {
        if (!preferredSerial.isEmpty() && p.serial.compare(preferredSerial, Qt::CaseInsensitive) == 0) {
            sel.ports = {p.name};
            return sel;
        }
        if (p.match == PortMatch::Instaprobe)
            strong << p.name;
        else if (p.match == PortMatch::GenericFt230x)
            generic << p.name;
    }
    if (strong.size() > 1 && preferredSerial.isEmpty() && !strong.contains(lastPort)) {
        sel.ambiguous = strong;
        return sel;
    }
    if (strong.size() > 1 && !preferredSerial.isEmpty()) {
        // The remembered controller is not plugged in: don't take another tester's.
        sel.ambiguous = strong;
        return sel;
    }
    if (strong.removeOne(lastPort))
        strong.prepend(lastPort);
    sel.ports = strong;
    if (includeGeneric)
        sel.ports += generic;
    return sel;
}

}  // namespace protocol
