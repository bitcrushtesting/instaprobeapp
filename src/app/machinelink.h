// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#pragma once

#include <QObject>
#include <QString>
#include <QVariantMap>

#include <functional>

// Result of one ControlRequest/ControlResponse exchange.
struct LinkReply {
    bool ok = false;      // transport ok *and* ControlResponse.success
    QString message;      // ControlResponse.message, or the transport error
    QVariantMap data;     // ControlResponse.data
};

using ReplyHandler = std::function<void(const LinkReply &)>;

// Asynchronous request/response transport to the ICT controller.
// See docs/PROTOCOL.md for the command set.
class MachineLink : public QObject
{
    Q_OBJECT
   public:
    using QObject::QObject;

    virtual bool isOpen() const = 0;
    virtual QString description() const = 0;
    virtual void close() = 0;

    // Queue a request. `handler` is always called exactly once, on the
    // object's thread, unless the link is destroyed first.
    virtual void request(const QString &command, const QVariantMap &params, ReplyHandler handler,
                         int timeoutMs = 2000) = 0;

   signals:
    void closed(const QString &reason);
};
