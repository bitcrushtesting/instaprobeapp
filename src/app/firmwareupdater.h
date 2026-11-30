// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QThread>
#include <QUrl>
#include <QVariantList>

#include <atomic>

#include "canupdater.h"

class Machine;

// Firmware updates, available in QML as App.updater.
//
// Main controller: `sys.bootloader` over the normal link, then the STM32 ROM
// bootloader on the same FT230X port (115200 8E1, AN3155) in a worker
// thread; the link is reconnected afterwards.
//
// Gantries, probe heads and reference boards: the shared CAN bootloader,
// driven through the controller's `can.send` / `can.recv`
// (instaprobe::CanUpdater).
//
// discover() lists every board in `devices`: the main controller, the CAN
// nodes the controller reports (`sys.nodes` / `sys.node`, with firmware
// versions; older controller firmware: `gantry.info` and `meas.info`), and
// nodes waiting in their bootloader:
//   [{key, kind, node, uid, title, detail, image, updatable}]
// kind: "main", "gantry", "probe", "reference" or "bootloader" (a node
// without valid firmware, or caught after power-up).
class FirmwareUpdater : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Use App.updater")
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString stage READ stage NOTIFY progressChanged)
    Q_PROPERTY(QVariantList bootloaders READ bootloaders NOTIFY bootloadersChanged)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)
    Q_PROPERTY(bool discovering READ discovering NOTIFY devicesChanged)

   public:
    explicit FirmwareUpdater(Machine *machine, QObject *parent = nullptr);
    ~FirmwareUpdater() override;

    bool busy() const { return m_busy; }
    double progress() const { return m_progress; }
    QString stage() const { return m_stage; }
    QVariantList bootloaders() const { return m_bootloaders; }
    QVariantList devices() const { return m_devices; }
    bool discovering() const { return m_discovering; }

    // Firmware file name expected for a device kind ("" = any).
    static QString expectedImage(const QString &kind);
    // Error text if `fileName` is clearly the image of another board kind.
    static QString imageMismatch(const QString &kind, const QString &fileName);

    // `port` empty = the port of the current connection. `inBootloader`:
    // the controller is already in its ROM bootloader (BOOT0 bridged).
    Q_INVOKABLE void updateMain(const QUrl &file, const QString &port, bool inBootloader);
    // `node` 1..15 reboots a running gantry first (0 = already in its
    // bootloader); `uidHex` selects a bootloader ("" = the only one).
    Q_INVOKABLE void updateGantry(const QUrl &file, int node, const QString &uidHex);
    Q_INVOKABLE void scanBootloaders();
    Q_INVOKABLE void discover();
    // Update one entry of `devices`. `port`/`inBootloader` only matter for
    // the main controller (see updateMain).
    Q_INVOKABLE void updateDevice(const QVariantMap &device, const QUrl &file, const QString &port, bool inBootloader);
    Q_INVOKABLE void cancel();

   signals:
    void busyChanged();
    void progressChanged();
    void bootloadersChanged();
    void devicesChanged();
    void message(int level, const QString &text);  // LogModel levels
    void finished(bool ok, const QString &message);

   private:
    void setBusy(bool busy);
    void setProgress(double p, const QString &stage);
    void finish(bool ok, const QString &message);
    void runRom(const QString &port, const QByteArray &image, bool reconnect);
    static QByteArray readFile(const QUrl &file, QString *error);
    void discoverStep(int step);
    void finishDiscovery();

    Machine *m_machine;
    instaprobe::CanUpdater *m_can = nullptr;
    QThread *m_worker = nullptr;
    std::atomic<bool> m_cancel{false};
    bool m_busy = false;
    double m_progress = 0;
    QString m_stage;
    QVariantList m_bootloaders;
    QVariantList m_devices;
    bool m_discovering = false;
    int m_discoverGeneration = 0;
};
