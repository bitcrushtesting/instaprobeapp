// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#pragma once

#include <QQueue>
#include <QSerialPort>
#include <QTimer>

#include "ip_frame.h"
#include "machinelink.h"

// ControlRequest/ControlResponse protobuf messages in ip_frame frames over
// the controller's FT230X USB-UART (921600 8N1). One request is in flight at
// a time (the protocol has no request ids); further requests are queued.
class SerialLink : public MachineLink
{
    Q_OBJECT
   public:
    static constexpr qint32 kHostBaud = 921600;
    // Tests only: pseudo-terminals reject 921600 (a custom rate on macOS).
    static void setBaudOverrideForTests(qint32 baud) { s_baudOverride = baud; }
    explicit SerialLink(QObject *parent = nullptr);
    ~SerialLink() override;

    bool open(const QString &portName, QString *error);
    bool isOpen() const override;
    QString description() const override;
    void close() override;
    void request(const QString &command, const QVariantMap &params, ReplyHandler handler,
                 int timeoutMs = 2000) override;

   private:
    struct Pending {
        QString command;
        QVariantMap params;
        ReplyHandler handler;
        int timeoutMs;
    };

    void sendNext();
    void finish(const LinkReply &reply);
    void onReadyRead();
    void failAll(const QString &reason);

    QSerialPort m_port;
    QTimer m_timeout;
    QQueue<Pending> m_queue;
    bool m_inFlight = false;
    Pending m_current;
    ip_frame_decoder_t m_decoder{};
    static inline qint32 s_baudOverride = 0;
};
