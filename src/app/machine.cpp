// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#include "machine.h"

#include <QDateTime>
#include <QDebug>
#include <QSettings>
#include <QSerialPortInfo>

#include <cmath>

#include "machinesettings.h"
#include "protocol.h"
#include "seriallink.h"
#include "simulatedlink.h"

using namespace instaprobe;

static constexpr int kPollIntervalMs = 40;
static constexpr int kMoveTimeoutMs = 60000;
static constexpr int kProbeTimeoutMs = 5000;
// Homing lifts the probe to its Z sensor, then drives X/Y to the switches.
static constexpr int kHomeTimeoutMs = 150000;
static constexpr int kMeasureTimeoutMs = 5000;

void HeadState::update(QPointF pos, bool probeDown, const QString &state)
{
    if (pos == m_pos && probeDown == m_probeDown && state == m_state)
        return;
    m_pos = pos;
    m_probeDown = probeDown;
    m_state = state;
    emit changed();
}

void HeadState::updateIo(bool angleKnown, double angle, bool light, int dout)
{
    if (angleKnown == m_angleKnown && qFuzzyCompare(angle + 1000.0, m_angle + 1000.0) && light == m_light && dout == m_dout)
        return;
    m_angleKnown = angleKnown;
    m_angle = angle;
    m_light = light;
    m_dout = dout;
    emit changed();
}

void HeadState::setHomed(bool homed)
{
    if (homed == m_homed)
        return;
    m_homed = homed;
    emit changed();
}

void HeadState::setFault(const QString &fault)
{
    if (fault == m_fault)
        return;
    m_fault = fault;
    emit changed();
}

void HeadState::setBusy(bool busy)
{
    if (busy == m_busy)
        return;
    m_busy = busy;
    emit changed();
}

// ---------------------------------------------------------------------------

Machine::Machine(MachineSettings *settings, QObject *parent) : QObject(parent), m_settings(settings)
{
    for (int i = 0; i < kMaxHeads; ++i) {
        m_heads[i] = new HeadState(i, this);
        m_heads[i]->update(settings->config().heads[i].home, false, QStringLiteral("unknown"));
    }
    m_showAllPorts = QSettings().value(QStringLiteral("machine/showAllPorts"), false).toBool();
    refreshPorts();

    // Keep head positions fresh while idle (e.g. after a manual move on the
    // controller or an emergency stop).
    m_idlePoll.setInterval(500);
    connect(&m_idlePoll, &QTimer::timeout, this, [this] {
        for (int h = 0; h < m_settings->headCount(); ++h)
            if (!m_heads[h]->busy())
                pollStatus(h, nullptr);
    });

    connect(m_settings, &MachineSettings::changed, this, [this] {
        if (auto *sim = simulator())
            sim->setConfig(m_settings->config());
        emit referenceBoardsChanged();
    });
}

Machine::~Machine()
{
    if (m_link)
        m_link->close();
}

bool Machine::connected() const
{
    return m_link && m_link->isOpen();
}

bool Machine::simulated() const
{
    return simulator() != nullptr;
}

SimulatedLink *Machine::simulator() const
{
    return qobject_cast<SimulatedLink *>(m_link.data());
}

QString Machine::linkName() const
{
    return m_link ? m_link->description() : QString();
}

void Machine::refreshPorts()
{
    QStringList ports;
    QList<PortInfo> infos;
    for (const QSerialPortInfo &info : QSerialPortInfo::availablePorts()) {
#ifdef Q_OS_MACOS
        // Each device appears as tty.* and cu.*; only cu.* is usable for us.
        if (info.portName().startsWith(QLatin1String("tty.")))
            continue;
#endif
        const auto match = protocol::classifyPort(info.hasVendorIdentifier() && info.hasProductIdentifier(),
                                                  info.vendorIdentifier(), info.productIdentifier(),
                                                  info.description(), info.manufacturer(), info.serialNumber());
        // System ports (debug console, Bluetooth, modems) and other USB
        // adapters are hidden unless the user asks for all ports.
        if (match == protocol::PortMatch::None && !m_showAllPorts)
            continue;
        QString label = info.portName();
        if (match == protocol::PortMatch::Instaprobe)
            label += QStringLiteral("  ·  Instaprobe %1").arg(info.serialNumber()).trimmed();
        else if (match == protocol::PortMatch::GenericFt230x)
            label += QStringLiteral("  ·  ") + tr("FT230X, not programmed");
        else if (!info.description().isEmpty())
            label += QStringLiteral("  ·  %1").arg(info.description());
        ports << info.portName();
        infos.append({info.portName(), label, info.serialNumber(), int(match)});
    }
    // Forget failed probes of ports that went away (replugged boards get a new chance).
    for (auto it = m_tried.begin(); it != m_tried.end();)
        it = ports.contains(*it) ? std::next(it) : m_tried.erase(it);

    // Instaprobe boards first.
    std::stable_sort(infos.begin(), infos.end(), [](const PortInfo &a, const PortInfo &b) { return a.match > b.match; });
    QStringList sorted;
    for (const PortInfo &p : infos)
        sorted << p.name;
    if (sorted != m_ports || infos.size() != m_portInfo.size()) {
        m_ports = sorted;
        m_portInfo = infos;
        emit availablePortsChanged();
    }
}

QVariantList Machine::ports() const
{
    QVariantList out;
    for (const PortInfo &p : m_portInfo)
        out.append(QVariantMap{{QStringLiteral("name"), p.name},
                               {QStringLiteral("label"), p.label},
                               {QStringLiteral("instaprobe"), p.match == int(protocol::PortMatch::Instaprobe)}});
    return out;
}

void Machine::setShowAllPorts(bool on)
{
    if (on == m_showAllPorts)
        return;
    m_showAllPorts = on;
    QSettings().setValue(QStringLiteral("machine/showAllPorts"), on);
    m_portInfo.clear();  // force a change notification
    refreshPorts();
    emit availablePortsChanged();
}

void Machine::setAutoConnect(bool on)
{
    if (on == m_autoConnect)
        return;
    m_autoConnect = on;
    QSettings().setValue(QStringLiteral("machine/autoConnect"), on);
    emit autoConnectChanged();
}

protocol::Selection Machine::candidates(bool includeGeneric) const
{
    QList<protocol::PortCandidate> list;
    for (const PortInfo &p : m_portInfo)
        list.append({p.name, p.serial, protocol::PortMatch(p.match)});
    const QString preferred = QSettings().value(QStringLiteral("machine/controllerSerial")).toString();
    return protocol::selectPorts(list, preferred, m_settings->lastPort(), includeGeneric);
}

void Machine::setPreferredController(const QString &serial)
{
    QSettings().setValue(QStringLiteral("machine/controllerSerial"), serial);
}

QString Machine::portForSerial(const QString &serial)
{
    refreshPorts();
    for (const PortInfo &p : m_portInfo)
        if (!serial.isEmpty() && p.serial.compare(serial, Qt::CaseInsensitive) == 0)
            return p.name;
    return {};
}

void Machine::rememberController(const QString &port)
{
    m_settings->setLastPort(port);
    m_controllerSerial.clear();
    for (const PortInfo &p : m_portInfo)
        if (p.name == port && p.match == int(protocol::PortMatch::Instaprobe))
            m_controllerSerial = p.serial;
    // Only labelled controllers are remembered: generic chips share no stable identity.
    if (!m_controllerSerial.isEmpty())
        setPreferredController(m_controllerSerial);
}

void Machine::findController()
{
    if (m_searching || connected())
        return;
    refreshPorts();
    m_tried.clear();  // explicit request: try everything again
    const protocol::Selection sel = candidates(true);
    if (!sel.ambiguous.isEmpty()) {
        QStringList labels;
        for (const PortInfo &p : m_portInfo)
            if (sel.ambiguous.contains(p.name))
                labels << p.label;
        emit info(tr("Several Instaprobe controllers are connected (%1). Pick one in the port list and press "
                     "Connect; it is remembered.").arg(labels.join(QLatin1String(", "))));
        emit controllerChoiceNeeded(labels);
        emit searchFinished(false);
        return;
    }
    if (sel.ports.isEmpty()) {
        emit error(tr("No Instaprobe controller found. Connect its USB cable; see docs/FT230X.md if the "
                      "FT230X has not been programmed."));
        emit searchFinished(false);
        return;
    }
    probePorts(sel.ports);
}

void Machine::startAutoConnect()
{
    m_autoConnect = QSettings().value(QStringLiteral("machine/autoConnect"), true).toBool();
    emit autoConnectChanged();
    m_hotplug.setInterval(2000);
    connect(&m_hotplug, &QTimer::timeout, this, &Machine::hotplugCheck);
    m_hotplug.start();
    QMetaObject::invokeMethod(this, &Machine::hotplugCheck, Qt::QueuedConnection);  // right away
}

void Machine::hotplugCheck()
{
    if (!m_autoConnect || connected() || m_searching)
        return;
    refreshPorts();
    const protocol::Selection sel = candidates(false);
    QStringList fresh;
    for (const QString &p : sel.ports)
        if (!m_tried.contains(p))
            fresh << p;
    if (!fresh.isEmpty())
        probePorts(fresh);
    // Ambiguous: wait for the user (the port list shows the controllers).
}

void Machine::probePorts(const QStringList &ports)
{
    if (m_searching || connected())
        return;
    m_probeQueue = ports;
    m_searching = true;
    emit searchingChanged();
    probeNext();
}

void Machine::probeNext()
{
    if (m_probeQueue.isEmpty()) {
        m_searching = false;
        emit searchingChanged();
        emit searchFinished(connected());
        return;
    }
    const QString port = m_probeQueue.takeFirst();
    auto *link = new SerialLink(this);
    QString err;
    if (!link->open(port, &err)) {
        qInfo().noquote() << "controller search: cannot open" << port << '-' << err;
        delete link;
        m_tried.insert(port);
        QMetaObject::invokeMethod(this, &Machine::probeNext, Qt::QueuedConnection);
        return;
    }
    QPointer<SerialLink> probe(link);
    link->request(
        protocol::kVersion, {},
        [this, probe, port](const LinkReply &r) {
            if (!probe)
                return;
            if (r.ok && r.message.contains(protocol::kControllerName)) {
                m_probeQueue.clear();
                m_searching = false;
                emit info(tr("Instaprobe controller found on %1").arg(port));
                attach(probe);
                rememberController(port);
                emit connectedChanged();
                emit searchingChanged();
                emit searchFinished(true);
                return;
            }
            m_tried.insert(port);
            probe->close();
            probe->deleteLater();
            QMetaObject::invokeMethod(this, &Machine::probeNext, Qt::QueuedConnection);
        },
        1000);
}

void Machine::attach(MachineLink *link)
{
    if (m_link) {
        m_link->close();
        m_link->deleteLater();
    }
    m_link = link;
    m_firmware.clear();
    m_boardSerial.clear();
    m_hwRev.clear();
    m_controllerSerial.clear();
    m_onlineBoards.clear();
    m_boardsReported = false;
    m_meterRoute.clear();
    emit referenceBoardsChanged();
    if (link) {
        connect(link, &MachineLink::closed, this, [this](const QString &reason) {
            emit error(QStringLiteral("Connection lost: %1").arg(reason));
            m_idlePoll.stop();
            emit connectedChanged();
        });
        m_idlePoll.start();
        handshake();
    } else {
        m_idlePoll.stop();
    }
    for (HeadState *h : m_heads) {
        h->setBusy(false);
        h->setHomed(false);  // a new connection must re-reference the axes
        h->setFault({});
    }
    emit connectedChanged();
}

QString Machine::gantry(int head) const
{
    return protocol::gantryOf(m_settings->config(), head);
}

QString Machine::headName(int head) const
{
    return QStringLiteral("%1 (gantry %2)").arg(m_settings->config().heads[head].name, gantry(head));
}

bool Machine::connectSerial(const QString &port)
{
    auto *link = new SerialLink(this);
    QString err;
    if (!link->open(port, &err)) {
        delete link;
        emit error(QStringLiteral("Cannot open %1: %2").arg(port, err));
        return false;
    }
    attach(link);
    refreshPorts();
    rememberController(port);  // an explicit choice also selects the controller
    emit connectedChanged();
    return true;
}

MachineLink *Machine::link() const
{
    return m_link.data();
}

QString Machine::serialPort() const
{
    return qobject_cast<SerialLink *>(m_link.data()) ? m_link->description() : QString();
}

void Machine::connectSimulator()
{
    attach(new SimulatedLink(m_settings->config(), this));
}

void Machine::disconnectLink()
{
    attach(nullptr);
}

void Machine::handshake()
{
    m_link->request(protocol::kVersion, {}, [this](const LinkReply &r) {
        if (!r.ok) {
            emit error(QStringLiteral("Controller did not answer 'version': %1").arg(r.message));
            return;
        }
        m_firmware = QStringLiteral("%1 %2").arg(r.message, r.data.value(QStringLiteral("firmware")).toString());
        m_boardSerial = r.data.value(QStringLiteral("serial")).toString();
        m_hwRev = r.data.value(QStringLiteral("hw_rev")).toString();
        emit connectedChanged();
        emit info(QStringLiteral("Connected to %1 (%2)").arg(linkName(), m_firmware));
    });
    refreshReferenceBoards();
    // The controller reports which gantry positions are fitted (DIP switches).
    m_link->request(protocol::kGantryInfo, {}, [this](const LinkReply &r) {
        if (!r.ok)
            return;  // firmware without gantry support
        const QString warning = r.data.value(protocol::kWarning).toString();
        if (!warning.isEmpty())
            emit error(QStringLiteral("Controller: %1").arg(warning));
        QList<int> present =
            protocol::parseGantryList(r.data.value(protocol::kPresent).toString());
        if (present.isEmpty()) {
            // Older reply with only a count: gantries 1..count.
            const int count = r.data.value(protocol::kCount).toString().toInt();
            for (int g = 1; g <= std::min(count, kMaxHeads); ++g)
                present << g;
        }
        instaprobe::MachineConfig cfg = m_settings->config();
        if (cfg.adoptGantries(present)) {
            QStringList names;
            for (int g : present)
                names << QString::number(g);
            emit info(QStringLiteral("Controller reports gantries %1; head configuration updated").arg(names.join(QLatin1String(", "))));
            m_settings->setConfig(cfg);
        }
        for (int h = 0; h < m_settings->headCount(); ++h)
            pollStatus(h, nullptr);
    });
    for (int h = 0; h < m_settings->headCount(); ++h)
        pollStatus(h, nullptr);
}

HeadState *Machine::head(int index) const
{
    return index >= 0 && index < kMaxHeads ? m_heads[index] : nullptr;
}

bool Machine::checkHead(int head, const Done &done) const
{
    QString err;
    if (!connected())
        err = QStringLiteral("not connected");
    else if (head < 0 || head >= m_settings->headCount())
        err = QStringLiteral("invalid head %1").arg(head + 1);
    else if (m_heads[head]->busy())
        err = QStringLiteral("%1 is busy").arg(m_settings->config().heads[head].name);
    if (err.isEmpty())
        return true;
    if (done)
        QMetaObject::invokeMethod(const_cast<Machine *>(this), [done, err] { done(false, err); }, Qt::QueuedConnection);
    return false;
}

void Machine::pollStatus(int head, std::function<void(bool, const QString &, const QString &)> done)
{
    if (!m_link)
        return;
    QPointer<Machine> self(this);
    m_link->request(protocol::kGantryStatus, {{protocol::kGantry, gantry(head)}},
                    [self, head, done](const LinkReply &r) {
                        if (!self)
                            return;
                        const QString state = r.data.value(QStringLiteral("state")).toString();
                        HeadState *hs = self->m_heads[head];
                        if (r.ok) {
                            const QPointF p(r.data.value(QStringLiteral("x")).toString().toDouble(),
                                            r.data.value(QStringLiteral("y")).toString().toDouble());
                            hs->update(p, r.data.value(QStringLiteral("z")).toString() == QLatin1String("down"), state);
                            hs->setFault(state == QLatin1String("fault") ? r.message : QString());
                            // Probe head I/O; absent on older firmware.
                            bool angleOk = false;
                            const double angle = r.data.value(protocol::kAngle).toString().toDouble(&angleOk);
                            hs->updateIo(angleOk, angleOk ? angle : 0.0,
                                         r.data.value(QStringLiteral("light")).toString() == QLatin1String("1"),
                                         r.data.value(QStringLiteral("dout")).toString().toInt());
                        }
                        if (done)
                            done(r.ok, r.ok ? state : QString(), r.ok ? r.message : r.message);
                    });
}

void Machine::waitIdle(int head, qint64 deadlineMs, Done done)
{
    QPointer<Machine> self(this);
    pollStatus(head, [self, head, deadlineMs, done](bool ok, const QString &state, const QString &detail) {
        if (!self)
            return;
        if (!ok) {
            done(false, detail);
        } else if (state == QLatin1String("idle")) {
            done(true, {});
        } else if (state == QLatin1String("fault")) {
            done(false, QStringLiteral("%1: %2").arg(self->headName(head),
                                                     detail.isEmpty() ? QStringLiteral("fault") : detail));
        } else if (QDateTime::currentMSecsSinceEpoch() > deadlineMs) {
            done(false, QStringLiteral("%1: motion timeout").arg(self->headName(head)));
        } else {
            QTimer::singleShot(kPollIntervalMs, self, [self, head, deadlineMs, done] {
                if (self)
                    self->waitIdle(head, deadlineMs, done);
            });
        }
    });
}

void Machine::moveHead(int head, QPointF target, Done done)
{
    if (!checkHead(head, done))
        return;
    if (!m_settings->config().canReach(head, target)) {
        const QString err = QStringLiteral("(%1, %2) is outside the travel of %3")
                                .arg(target.x(), 0, 'f', 2)
                                .arg(target.y(), 0, 'f', 2)
                                .arg(m_settings->config().heads[head].name);
        QMetaObject::invokeMethod(this, [done, err] { done(false, err); }, Qt::QueuedConnection);
        return;
    }
    HeadState *hs = m_heads[head];
    hs->setBusy(true);
    QPointer<Machine> self(this);
    const QVariantMap params{{protocol::kGantry, gantry(head)},
                             {QStringLiteral("x"), QString::number(target.x(), 'f', 3)},
                             {QStringLiteral("y"), QString::number(target.y(), 'f', 3)}};
    m_link->request(protocol::kGantryMove, params, [self, head, hs, done](const LinkReply &r) {
        if (!self)
            return;
        if (!r.ok) {
            hs->setBusy(false);
            if (protocol::isNotHomed(r.message))
                hs->setHomed(false);
            done(false, QStringLiteral("move rejected: %1%2")
                            .arg(r.message, protocol::isNotHomed(r.message) ? QStringLiteral(" (home the head first)")
                                                                            : QString()));
            return;
        }
        self->waitIdle(head, QDateTime::currentMSecsSinceEpoch() + kMoveTimeoutMs,
                       [hs, done](bool ok, const QString &err) {
                           hs->setBusy(false);
                           done(ok, err);
                       });
    });
}

void Machine::homeHead(int head, Done done)
{
    if (!checkHead(head, done))
        return;
    HeadState *hs = m_heads[head];
    hs->setBusy(true);
    QPointer<Machine> self(this);
    m_link->request(protocol::kGantryHome, {{protocol::kGantry, gantry(head)}},
                    [self, head, hs, done](const LinkReply &r) {
                        if (!self)
                            return;
                        if (!r.ok) {
                            hs->setBusy(false);
                            done(false, QStringLiteral("home rejected: %1").arg(r.message));
                            return;
                        }
                        self->waitIdle(head, QDateTime::currentMSecsSinceEpoch() + kHomeTimeoutMs,
                                       [hs, done](bool ok, const QString &err) {
                                           hs->setBusy(false);
                                           hs->setHomed(ok);
                                           done(ok, err);
                                       });
                    });
}

bool Machine::allHomed() const
{
    for (int h = 0; h < m_settings->headCount(); ++h)
        if (!m_heads[h]->homed())
            return false;
    return true;
}

void Machine::homeUnhomed(Done done)
{
    for (int h = 0; h < m_settings->headCount(); ++h) {
        if (m_heads[h]->homed())
            continue;
        emit info(QStringLiteral("Homing %1").arg(headName(h)));
        QPointer<Machine> self(this);
        homeHead(h, [self, done](bool ok, const QString &err) {
            if (!self)
                return;
            if (!ok)
                done(false, err);
            else
                self->homeUnhomed(done);  // next one
        });
        return;
    }
    QMetaObject::invokeMethod(this, [done] { done(true, {}); }, Qt::QueuedConnection);
}

void Machine::probe(int head, bool down, Done done)
{
    if (!checkHead(head, done))
        return;
    HeadState *hs = m_heads[head];
    hs->setBusy(true);
    QPointer<Machine> self(this);
    const QVariantMap params{{protocol::kGantry, gantry(head)},
                             {QStringLiteral("action"), down ? QStringLiteral("down") : QStringLiteral("up")}};
    m_link->request(protocol::kGantryProbe, params, [self, head, hs, done](const LinkReply &r) {
        if (!self)
            return;
        if (!r.ok) {
            hs->setBusy(false);
            if (protocol::isNotHomed(r.message))
                hs->setHomed(false);
            done(false, QStringLiteral("probe rejected: %1").arg(r.message));
            return;
        }
        self->waitIdle(head, QDateTime::currentMSecsSinceEpoch() + kProbeTimeoutMs,
                       [hs, done](bool ok, const QString &err) {
                           hs->setBusy(false);
                           done(ok, err);
                       });
    });
}

void Machine::measure(const QString &mode, int headA, int headB, MeasureDone done)
{
    if (!connected()) {
        QMetaObject::invokeMethod(this, [done] { done(false, NAN, QStringLiteral("not connected")); },
                                  Qt::QueuedConnection);
        return;
    }
    auto contact = [this](int head) { return head >= 0 ? gantry(head) : protocol::kReference; };
    const QVariantMap params{{QStringLiteral("mode"), mode},
                             {QStringLiteral("a"), contact(headA)},
                             {QStringLiteral("b"), contact(headB)}};
    m_link->request(
        protocol::kMeasRead, params,
        [done](const LinkReply &r) {
            if (!r.ok) {
                done(false, NAN, QStringLiteral("measure failed: %1").arg(r.message));
                return;
            }
            const QString v = r.data.value(QStringLiteral("value")).toString().trimmed();
            if (v.compare(QLatin1String("OL"), Qt::CaseInsensitive) == 0 ||
                v.compare(QLatin1String("inf"), Qt::CaseInsensitive) == 0) {
                done(true, std::numeric_limits<double>::infinity(), {});
                return;
            }
            bool ok = false;
            const double value = v.toDouble(&ok);
            if (!ok)
                done(false, NAN, QStringLiteral("invalid measurement value '%1'").arg(v));
            else
                done(true, value, {});
        },
        kMeasureTimeoutMs);
}

// ---------------------------------------------------------------------------
// Manual control from the UI: fire and forget, errors are reported.

void Machine::home(int head)
{
    homeHead(head, [this](bool ok, const QString &err) {
        if (!ok)
            emit error(err);
    });
}

void Machine::homeAll()
{
    // One after another: homing drives to the switches, and the controller
    // refuses commands to a gantry that is still moving.
    for (HeadState *h : m_heads)
        h->setHomed(false);
    homeUnhomed([this](bool ok, const QString &err) {
        if (!ok)
            emit error(err);
    });
}

void Machine::moveTo(int head, double x, double y)
{
    moveHead(head, QPointF(x, y), [this](bool ok, const QString &err) {
        if (!ok)
            emit error(err);
    });
}

void Machine::jog(int head, double dx, double dy)
{
    if (head < 0 || head >= kMaxHeads)
        return;
    moveTo(head, m_heads[head]->x() + dx, m_heads[head]->y() + dy);
}

void Machine::setProbe(int head, bool down)
{
    probe(head, down, [this](bool ok, const QString &err) {
        if (!ok)
            emit error(err);
    });
}

void Machine::emergencyStop()
{
    if (!m_link)
        return;
    emit emergencyStopRequested();
    m_link->request(protocol::kGantryStop, {}, [this](const LinkReply &r) {
        if (!r.ok)
            emit error(QStringLiteral("STOP not acknowledged: %1").arg(r.message));
    });
}

// ---------------------------------------------------------------------------
// Probe head I/O

void Machine::setLight(int head, bool on, int duty)
{
    if (!m_link || head < 0 || head >= kMaxHeads)
        return;
    QVariantMap params{{protocol::kGantry, gantry(head)}, {QStringLiteral("on"), on ? QStringLiteral("1") : QStringLiteral("0")}};
    if (on)
        params.insert(protocol::kDuty, QString::number(std::clamp(duty, 0, 100)));
    m_link->request(protocol::kGantryLight, params, [this, head](const LinkReply &r) {
        if (!r.ok)
            emit error(tr("%1: light: %2").arg(headName(head), r.message));
        pollStatus(head, {});
    });
}

void Machine::rotate(int head, double angle)
{
    if (!m_link || head < 0 || head >= kMaxHeads)
        return;
    const QVariantMap params{{protocol::kGantry, gantry(head)}, {protocol::kAngle, QString::number(angle, 'f', 3)}};
    m_link->request(protocol::kGantryRotate, params, [this, head](const LinkReply &r) {
        if (!r.ok)
            emit error(tr("%1: rotation: %2").arg(headName(head), r.message));
        pollStatus(head, {});
    });
}

void Machine::setDout(int head, int duty)
{
    if (!m_link || head < 0 || head >= kMaxHeads)
        return;
    const QVariantMap params{{protocol::kGantry, gantry(head)}, {protocol::kDuty, QString::number(std::clamp(duty, 0, 100))}};
    m_link->request(protocol::kGantryDout, params, [this, head](const LinkReply &r) {
        if (!r.ok)
            emit error(tr("%1: output: %2").arg(headName(head), r.message));
        pollStatus(head, {});
    });
}

void Machine::uartConfigure(int head, int baud)
{
    if (!m_link || head < 0 || head >= kMaxHeads)
        return;
    const QVariantMap params{{protocol::kGantry, gantry(head)}, {QStringLiteral("baud"), QString::number(baud)}};
    m_link->request(protocol::kGantryUartConfig, params, [this, head, baud](const LinkReply &r) {
        if (!r.ok)
            emit error(tr("%1: UART: %2").arg(headName(head), r.message));
        else
            emit info(baud > 0 ? tr("%1: extension UART at %2 baud").arg(headName(head)).arg(baud)
                               : tr("%1: extension UART off").arg(headName(head)));
    });
}

void Machine::uartSend(int head, const QString &data, bool hex)
{
    if (!m_link || head < 0 || head >= kMaxHeads)
        return;
    const QByteArray bytes = hex ? QByteArray::fromHex(data.toLatin1()) : data.toUtf8();
    if (bytes.isEmpty())
        return;
    // Always sent as hex: no escaping problems with any byte value.
    for (qsizetype off = 0; off < bytes.size(); off += protocol::kUartChunk) {
        const QVariantMap params{{protocol::kGantry, gantry(head)},
                                 {QStringLiteral("hex"), QString::fromLatin1(bytes.mid(off, protocol::kUartChunk).toHex())}};
        m_link->request(protocol::kGantryUartSend, params, [this, head](const LinkReply &r) {
            if (!r.ok)
                emit error(tr("%1: UART: %2").arg(headName(head), r.message));
        });
    }
}

void Machine::uartPoll(int head)
{
    if (!m_link || head < 0 || head >= kMaxHeads)
        return;
    QPointer<Machine> self(this);
    m_link->request(protocol::kGantryUartRecv, {{protocol::kGantry, gantry(head)}}, [self, head](const LinkReply &r) {
        if (!self || !r.ok)
            return;
        const QByteArray bytes = QByteArray::fromHex(r.data.value(QStringLiteral("hex")).toString().toLatin1());
        if (!bytes.isEmpty()) {
            QString text;
            for (char c : bytes)
                text += (c >= 0x20 && c < 0x7F) || c == '\n' || c == '\r' || c == '\t' ? QChar::fromLatin1(c) : QChar(0xB7);
            emit self->uartReceived(head, text, QString::fromLatin1(bytes.toHex(' ')));
        }
        if (r.data.value(QStringLiteral("more")).toString() == QLatin1String("1"))
            self->uartPoll(head);
    });
}

// ---------------------------------------------------------------------------
// Diagnostics

void Machine::runSelfTest()
{
    if (!m_link) {
        emit selfTestFinished(false, {}, {});
        return;
    }
    m_link->request(protocol::kSysSelftest, {}, [this](const LinkReply &r) {
        QVariantList checks;
        for (auto it = r.data.cbegin(); it != r.data.cend(); ++it) {
            const QString v = it.value().toString();  // "pass: ...", "warn: ...", "fail: ..."
            const int colon = v.indexOf(QLatin1Char(':'));
            checks.append(QVariantMap{{QStringLiteral("name"), it.key()},
                                      {QStringLiteral("status"), colon > 0 ? v.left(colon).trimmed() : v.trimmed()},
                                      {QStringLiteral("detail"), colon > 0 ? v.mid(colon + 1).trimmed() : QString()}});
        }
        emit selfTestFinished(r.ok, r.ok ? r.message : r.message, checks);
    });
}

void Machine::readProductionData()
{
    if (!m_link) {
        emit productionDataRead(false, {}, tr("not connected"));
        return;
    }
    m_link->request(protocol::kSysPdb, {}, [this](const LinkReply &r) {
        emit productionDataRead(r.ok, r.data, r.ok ? QString() : r.message);
    });
}

void Machine::queryNodes(std::function<void(bool, const QVariantList &, const QString &)> done)
{
    if (!m_link) {
        done(false, {}, tr("not connected"));
        return;
    }
    QPointer<Machine> self(this);
    m_link->request(protocol::kSysNodes, {}, [self, done](const LinkReply &r) {
        if (!self)
            return;
        if (!r.ok) {
            done(false, {}, r.message);
            return;
        }
        const QStringList ids = r.data.value(QStringLiteral("nodes")).toString().split(QLatin1Char(','), Qt::SkipEmptyParts);
        auto nodes = std::make_shared<QVariantList>();
        auto left = std::make_shared<int>(int(ids.size()));
        const QString state = r.message;
        if (ids.isEmpty()) {
            done(true, {}, state);
            return;
        }
        for (const QString &id : ids) {
            self->m_link->request(protocol::kSysNode, {{QStringLiteral("node"), id.trimmed()}},
                                  [nodes, left, done, id, state](const LinkReply &n) {
                                      if (n.ok)
                                          nodes->append(QVariantMap{
                                              {QStringLiteral("node"), id.trimmed().toInt()},
                                              {QStringLiteral("type"), n.data.value(QStringLiteral("type"))},
                                              {QStringLiteral("uid"), n.data.value(QStringLiteral("uid"))},
                                              {QStringLiteral("firmware"), n.data.value(QStringLiteral("firmware"))},
                                              {QStringLiteral("protocol"), n.data.value(QStringLiteral("protocol"))},
                                              {QStringLiteral("position"), n.data.value(QStringLiteral("position"))},
                                              {QStringLiteral("alive"), n.data.value(QStringLiteral("alive")) == QLatin1String("1")},
                                              {QStringLiteral("ageMs"), n.data.value(QStringLiteral("age_ms")).toString().toInt()}});
                                      if (--*left == 0) {
                                          std::sort(nodes->begin(), nodes->end(), [](const QVariant &a, const QVariant &b) {
                                              return a.toMap().value(QStringLiteral("node")).toInt() <
                                                     b.toMap().value(QStringLiteral("node")).toInt();
                                          });
                                          done(true, *nodes, state);
                                      }
                                  });
        }
    });
}

void Machine::listNodes()
{
    queryNodes([this](bool ok, const QVariantList &nodes, const QString &state) { emit nodesListed(ok, nodes, state); });
}

void Machine::rediscoverNodes()
{
    if (!m_link)
        return;
    m_link->request(protocol::kSysDiscover, {}, [this](const LinkReply &r) {
        if (!r.ok) {
            emit error(tr("Node discovery refused: %1").arg(r.message));
            return;
        }
        emit info(tr("CAN nodes are being discovered again"));
        // Discovery takes a moment; list the nodes when it is done.
        QTimer::singleShot(1500, this, &Machine::listNodes);
    });
}

// ---------------------------------------------------------------------------
// Reference (measurement) boards

QVariantList Machine::referenceBoards() const
{
    QVariantList out;
    for (const instaprobe::MeasurementBoard &b : m_settings->config().measurementBoards) {
        QVariantList g;
        for (int x : b.gantries)
            g << x;
        out.append(QVariantMap{{QStringLiteral("node"), b.node},
                               {QStringLiteral("gantries"), g},
                               {QStringLiteral("reference"), b.reference},
                               // Unknown until the controller reports (older firmware: assume present).
                               {QStringLiteral("online"), connected() && (!m_boardsReported || m_onlineBoards.contains(b.node))}});
    }
    return out;
}

void Machine::refreshReferenceBoards()
{
    if (!m_link)
        return;
    QPointer<Machine> self(this);
    m_link->request(protocol::kMeasInfo, {}, [self](const LinkReply &r) {
        if (!self)
            return;
        if (!r.ok) {
            if (r.message.contains(QLatin1String("no measurement board"))) {
                // Controller knows the command, but no board answered.
                self->m_boardsReported = true;
                self->m_onlineBoards.clear();
                emit self->error(tr("No reference board is responding: measurements are not possible"));
            } else {
                // Firmware without meas.info: keep the configured boards.
                self->m_boardsReported = false;
            }
            emit self->referenceBoardsChanged();
            return;
        }
        const QList<instaprobe::MeasurementBoard> reported =
            instaprobe::parseMeasurementBoards(r.data.value(QStringLiteral("boards")).toString());
        self->m_boardsReported = true;
        self->m_onlineBoards.clear();
        for (const instaprobe::MeasurementBoard &b : reported)
            self->m_onlineBoards << b.node;
        const QString warning = r.data.value(protocol::kWarning).toString();
        if (!warning.isEmpty())
            emit self->error(tr("Reference boards: %1").arg(warning));

        instaprobe::MachineConfig cfg = self->m_settings->config();
        for (const instaprobe::MeasurementBoard &b : cfg.measurementBoards)
            if (!self->m_onlineBoards.contains(b.node))
                emit self->error(tr("Reference board %1 (gantries %2) is not responding; its heads are not used "
                                    "for measurements").arg(b.node).arg(instaprobe::formatMeasurementBoards({b}).section(':', 1)));
        // The controller knows the wiring: adopt it (keeping configured REF flags).
        QList<instaprobe::MeasurementBoard> adopted = reported;
        for (instaprobe::MeasurementBoard &b : adopted)
            for (const instaprobe::MeasurementBoard &old : cfg.measurementBoards)
                if (old.node == b.node)
                    b.reference = old.reference;
        if (adopted != cfg.measurementBoards) {
            cfg.measurementBoards = adopted;
            emit self->info(tr("Controller reports reference boards %1").arg(instaprobe::formatMeasurementBoards(adopted)));
            self->m_settings->setConfig(cfg);
        }
        emit self->referenceBoardsChanged();
    });
    m_link->request(protocol::kMeasStatus, {}, [self](const LinkReply &r) {
        if (!self || !r.ok)
            return;
        // Per board: "offline" | "idle" | "busy", plus " route=<a>,<b>" while its jacks are connected.
        self->m_meterRoute.clear();
        for (auto it = r.data.cbegin(); it != r.data.cend(); ++it) {
            const QString v = it.value().toString();
            const qsizetype i = v.indexOf(QLatin1String("route="));
            if (it.key().startsWith(QLatin1Char('b')) && i >= 0)
                self->m_meterRoute = v.mid(i + 6).trimmed();
        }
        emit self->referenceBoardsChanged();
    });
}

void Machine::measureContacts(const QString &mode, const QString &a, const QString &b)
{
    if (!connected())
        return;
    QPointer<Machine> self(this);
    const QVariantMap params{{QStringLiteral("mode"), mode}, {QStringLiteral("a"), a}, {QStringLiteral("b"), b}};
    m_link->request(
        protocol::kMeasRead, params,
        [self, mode, a, b](const LinkReply &r) {
            if (!self)
                return;
            if (!r.ok) {
                self->m_lastMeasurement = tr("%1 – %2: %3").arg(a, b, r.message);
            } else {
                const QString v = r.data.value(QStringLiteral("value")).toString();
                const QString unit = r.data.value(QStringLiteral("unit")).toString() == QLatin1String("ohm") ? QStringLiteral("Ω")
                                                                                                           : QStringLiteral("V");
                bool ok = false;
                const double value = v.toDouble(&ok);
                self->m_lastMeasurement = QStringLiteral("%1 – %2: %3").arg(a, b,
                    ok ? QStringLiteral("%1 %2").arg(value, 0, 'g', 5).arg(unit) : v);
            }
            self->m_meterRoute.clear();  // a measurement ends any meter route
            emit self->lastMeasurementChanged();
            emit self->referenceBoardsChanged();
        },
        6000);
}

void Machine::connectMeter(const QString &a, const QString &b)
{
    if (!connected())
        return;
    QPointer<Machine> self(this);
    m_link->request(protocol::kMeasConnect, {{QStringLiteral("a"), a}, {QStringLiteral("b"), b}},
                    [self, a, b](const LinkReply &r) {
                        if (!self)
                            return;
                        if (!r.ok) {
                            emit self->error(tr("Meter routing failed: %1").arg(r.message));
                            return;
                        }
                        self->m_meterRoute = a + QLatin1Char(',') + b;
                        emit self->referenceBoardsChanged();
                    });
}

void Machine::releaseMeter()
{
    if (!connected())
        return;
    QPointer<Machine> self(this);
    m_link->request(protocol::kMeasRelease, {}, [self](const LinkReply &r) {
        if (!self)
            return;
        if (!r.ok)
            emit self->error(tr("Meter release failed: %1").arg(r.message));
        self->m_meterRoute.clear();
        emit self->referenceBoardsChanged();
    });
}
