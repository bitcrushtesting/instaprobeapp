// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#pragma once

#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QQmlEngine>
#include <QSet>
#include <QTimer>
#include <QVariantList>

#include <array>
#include <functional>

#include "machineconfig.h"
#include "protocol.h"

class MachineLink;
class MachineSettings;
class SimulatedLink;

// Last reported state of one test head.
class HeadState : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Use App.machine.head(i)")
    Q_PROPERTY(int index READ index CONSTANT)
    Q_PROPERTY(double x READ x NOTIFY changed)
    Q_PROPERTY(double y READ y NOTIFY changed)
    Q_PROPERTY(bool probeDown READ probeDown NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool homed READ homed NOTIFY changed)
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString fault READ fault NOTIFY changed)
    // Probe head I/O (firmware with a rotating needle): angle of the tilted
    // needle (valid once the rotation is homed), light on/off, output duty %.
    Q_PROPERTY(bool angleKnown READ angleKnown NOTIFY changed)
    Q_PROPERTY(double angle READ angle NOTIFY changed)
    Q_PROPERTY(bool light READ light NOTIFY changed)
    Q_PROPERTY(int dout READ dout NOTIFY changed)

   public:
    explicit HeadState(int index, QObject *parent = nullptr) : QObject(parent), m_index(index) {}
    int index() const { return m_index; }
    double x() const { return m_pos.x(); }
    double y() const { return m_pos.y(); }
    QPointF pos() const { return m_pos; }
    bool probeDown() const { return m_probeDown; }
    bool busy() const { return m_busy; }
    // The controller refuses moves until the head has been homed.
    bool homed() const { return m_homed; }
    QString state() const { return m_state; }
    QString fault() const { return m_fault; }
    bool angleKnown() const { return m_angleKnown; }
    double angle() const { return m_angle; }
    bool light() const { return m_light; }
    int dout() const { return m_dout; }

    void update(QPointF pos, bool probeDown, const QString &state);
    void updateIo(bool angleKnown, double angle, bool light, int dout);
    void setBusy(bool busy);
    void setHomed(bool homed);
    void setFault(const QString &fault);

   signals:
    void changed();

   private:
    int m_index;
    QPointF m_pos;
    bool m_probeDown = false;
    bool m_busy = false;
    bool m_homed = false;
    QString m_state = QStringLiteral("unknown");
    QString m_fault;
    bool m_angleKnown = false;
    double m_angle = 0;
    bool m_light = false;
    int m_dout = 0;
};

// High level, asynchronous machine API on top of a MachineLink.
class Machine : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Use App.machine")
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(bool simulated READ simulated NOTIFY connectedChanged)
    Q_PROPERTY(QString linkName READ linkName NOTIFY connectedChanged)
    Q_PROPERTY(QString firmware READ firmware NOTIFY connectedChanged)
    // From `version`, once the controller's production data block is written.
    Q_PROPERTY(QString boardSerial READ boardSerial NOTIFY connectedChanged)
    Q_PROPERTY(QString hardwareRevision READ hardwareRevision NOTIFY connectedChanged)
    Q_PROPERTY(QStringList availablePorts READ availablePorts NOTIFY availablePortsChanged)
    // [{name, label, instaprobe}] for the port selector.
    Q_PROPERTY(QVariantList ports READ ports NOTIFY availablePortsChanged)
    Q_PROPERTY(bool searching READ searching NOTIFY searchingChanged)
    Q_PROPERTY(bool autoConnect READ autoConnect WRITE setAutoConnect NOTIFY autoConnectChanged)
    // false: the port lists only show FT230X chips (programmed Instaprobe
    // controllers first); true: every serial port, e.g. for an adapter cable.
    Q_PROPERTY(bool showAllPorts READ showAllPorts WRITE setShowAllPorts NOTIFY availablePortsChanged)
    // USB serial (IPC...) of the connected controller; the app reconnects to this one.
    Q_PROPERTY(QString controllerSerial READ controllerSerial NOTIFY connectedChanged)
    // Reference (measurement) boards: [{node, gantries:[..], reference, online}].
    Q_PROPERTY(QVariantList referenceBoards READ referenceBoards NOTIFY referenceBoardsChanged)
    // Contacts currently routed to the METER HI/LO jacks, e.g. "1,ref"; empty if none.
    Q_PROPERTY(QString meterRoute READ meterRoute NOTIFY referenceBoardsChanged)
    Q_PROPERTY(QString lastMeasurement READ lastMeasurement NOTIFY lastMeasurementChanged)

   public:
    using Done = std::function<void(bool ok, const QString &error)>;
    using MeasureDone = std::function<void(bool ok, double value, const QString &error)>;

    explicit Machine(MachineSettings *settings, QObject *parent = nullptr);
    ~Machine() override;

    bool connected() const;
    bool simulated() const;
    QString linkName() const;
    QString firmware() const { return m_firmware; }
    QString boardSerial() const { return m_boardSerial; }
    QString hardwareRevision() const { return m_hwRev; }
    QStringList availablePorts() const { return m_ports; }
    QVariantList ports() const;
    bool searching() const { return m_searching; }
    bool autoConnect() const { return m_autoConnect; }
    bool showAllPorts() const { return m_showAllPorts; }
    void setShowAllPorts(bool on);
    QString controllerSerial() const { return m_controllerSerial; }
    QVariantList referenceBoards() const;
    QString meterRoute() const { return m_meterRoute; }
    QString lastMeasurement() const { return m_lastMeasurement; }

    // Manual measurement / external meter. Contacts are controller gantry
    // numbers ("1".."4") or "ref"; both must be on the same reference board.
    Q_INVOKABLE void measureContacts(const QString &mode, const QString &a, const QString &b);
    Q_INVOKABLE void connectMeter(const QString &a, const QString &b);
    Q_INVOKABLE void releaseMeter();
    Q_INVOKABLE void refreshReferenceBoards();
    // Remember the controller with this USB serial (empty: forget). Saved.
    void setPreferredController(const QString &serial);
    // Port of the controller with this USB serial, or empty.
    QString portForSerial(const QString &serial);
    void setAutoConnect(bool on);
    SimulatedLink *simulator() const;

    Q_INVOKABLE void refreshPorts();
    Q_INVOKABLE bool connectSerial(const QString &port);
    Q_INVOKABLE void connectSimulator();
    Q_INVOKABLE void disconnectLink();

    // Look for the controller: ports whose USB descriptors identify an
    // Instaprobe board first, then (only here, on request) any FT230X. A port
    // is accepted once the controller answers `version`.
    Q_INVOKABLE void findController();
    // Watch for the controller being plugged in and connect automatically
    // (Instaprobe-labelled ports only). Called at startup.
    void startAutoConnect();
    // Probe the given ports in order; used by findController() and tests.
    void probePorts(const QStringList &ports);

    Q_INVOKABLE HeadState *head(int index) const;
    Q_INVOKABLE void home(int head);
    Q_INVOKABLE void homeAll();
    Q_INVOKABLE void moveTo(int head, double x, double y);
    Q_INVOKABLE void jog(int head, double dx, double dy);
    Q_INVOKABLE void setProbe(int head, bool down);
    Q_INVOKABLE void emergencyStop();

    // Probe head I/O. Errors go to error(); the head state is refreshed after.
    Q_INVOKABLE void setLight(int head, bool on, int duty = 100);
    Q_INVOKABLE void rotate(int head, double angle);
    Q_INVOKABLE void setDout(int head, int duty);
    // Extension UART on the probe head (J7, 8N1), bridged over CAN.
    Q_INVOKABLE void uartConfigure(int head, int baud);  // 0 = off
    Q_INVOKABLE void uartSend(int head, const QString &data, bool hex);
    Q_INVOKABLE void uartPoll(int head);  // drains the receive buffer -> uartReceived

    // Diagnostics (results arrive as signals).
    Q_INVOKABLE void runSelfTest();
    Q_INVOKABLE void readProductionData();
    Q_INVOKABLE void listNodes();
    Q_INVOKABLE void rediscoverNodes();
    // For FirmwareUpdater: every assigned CAN node with its sys.node details
    // ({node, type, uid, firmware, protocol, position, alive, ageMs}).
    // ok = false: the controller firmware has no sys.nodes.
    void queryNodes(std::function<void(bool ok, const QVariantList &nodes, const QString &error)> done);

    // Asynchronous primitives used by the test runner. `done` is called once
    // the motion has finished (status reports idle) or failed.
    void moveHead(int head, QPointF target, Done done);
    void homeHead(int head, Done done);
    // Home every configured head that is not homed yet, one after another.
    void homeUnhomed(Done done);
    bool allHomed() const;
    void probe(int head, bool down, Done done);
    // Measure between two heads; a head of -1 is the fixture reference contact.
    void measure(const QString &mode, int headA, int headB, MeasureDone done);

    // Raw access for maintenance (firmware update): the current link, or
    // nullptr, and the serial port it uses (empty for the simulator).
    MachineLink *link() const;
    QString serialPort() const;

   signals:
    void connectedChanged();
    void availablePortsChanged();
    void emergencyStopRequested();
    void uartReceived(int head, const QString &text, const QString &hex);
    void selfTestFinished(bool ok, const QString &verdict, const QVariantList &checks);  // [{name, status, detail}]
    void productionDataRead(bool ok, const QVariantMap &data, const QString &error);
    void nodesListed(bool ok, const QVariantList &nodes, const QString &state);
    void searchingChanged();
    void autoConnectChanged();
    void searchFinished(bool found);
    void referenceBoardsChanged();
    void lastMeasurementChanged();
    // Several controllers and none remembered: the user must pick one.
    void controllerChoiceNeeded(const QStringList &labels);
    void error(const QString &message);
    void info(const QString &message);

   private:
    void attach(MachineLink *link);
    void waitIdle(int head, qint64 deadlineMs, Done done);
    // `detail` is the state on success, the error otherwise; on "fault" the
    // controller's fault message.
    void pollStatus(int head, std::function<void(bool ok, const QString &state, const QString &detail)> done);
    QString gantry(int head) const;
    QString headName(int head) const;
    void handshake();
    void probeNext();
    void hotplugCheck();
    protocol::Selection candidates(bool includeGeneric) const;
    void rememberController(const QString &port);
    bool checkHead(int head, const Done &done) const;

    MachineSettings *m_settings;
    QPointer<MachineLink> m_link;
    std::array<HeadState *, instaprobe::kMaxHeads> m_heads{};
    QStringList m_ports;
    struct PortInfo {
        QString name;
        QString label;
        QString serial;
        int match = 0;  // protocol::PortMatch
    };
    QString m_controllerSerial;  // USB serial of the connected controller
    QList<int> m_onlineBoards;   // nodes reported by meas.info
    bool m_boardsReported = false;
    QString m_meterRoute;
    QString m_lastMeasurement;
    QList<PortInfo> m_portInfo;
    QStringList m_probeQueue;
    QSet<QString> m_tried;  // failed probes, cleared when the port disappears
    bool m_searching = false;
    bool m_autoConnect = true;
    bool m_showAllPorts = false;
    QTimer m_hotplug;
    QString m_firmware;
    QString m_boardSerial;
    QString m_hwRev;
    QTimer m_idlePoll;
};
