// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#include "seriallink.h"

#include <QProtobufSerializer>

#include "control.qpb.h"

SerialLink::SerialLink(QObject *parent) : MachineLink(parent)
{
    ip_frame_decoder_reset(&m_decoder);
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        // Drop any half-received frame so a late reply cannot be mistaken
        // for the answer to the next request.
        ip_frame_decoder_reset(&m_decoder);
        finish({false, QStringLiteral("timeout waiting for reply to '%1'").arg(m_current.command), {}});
    });
    connect(&m_port, &QSerialPort::readyRead, this, &SerialLink::onReadyRead);
    connect(&m_port, &QSerialPort::errorOccurred, this, [this](QSerialPort::SerialPortError e) {
        if (e == QSerialPort::NoError || e == QSerialPort::TimeoutError)
            return;
        if (e == QSerialPort::ResourceError || e == QSerialPort::PermissionError) {
            const QString reason = m_port.errorString();
            close();
            emit closed(reason);
        }
    });
}

SerialLink::~SerialLink()
{
    m_queue.clear();
    m_inFlight = false;
    m_port.close();
}

bool SerialLink::open(const QString &portName, QString *error)
{
    close();
    m_port.setPortName(portName);
    // The controller's host link is USART1 behind the FT230X USB-UART
    // (instaprobe_main BOARD_HOST_BAUD): 921600 8N1.
    m_port.setBaudRate(s_baudOverride > 0 ? s_baudOverride : kHostBaud);
    m_port.setParity(QSerialPort::NoParity);
    if (!m_port.open(QIODevice::ReadWrite)) {
        if (error)
            *error = m_port.errorString();
        return false;
    }
    m_port.setDataTerminalReady(true);
    m_port.clear();
    ip_frame_decoder_reset(&m_decoder);
    return true;
}

bool SerialLink::isOpen() const
{
    return m_port.isOpen();
}

QString SerialLink::description() const
{
    return m_port.portName();
}

void SerialLink::close()
{
    m_timeout.stop();
    if (m_port.isOpen())
        m_port.close();
    failAll(QStringLiteral("link closed"));
}

void SerialLink::failAll(const QString &reason)
{
    QList<Pending> all;
    if (m_inFlight)
        all << m_current;
    while (!m_queue.isEmpty())
        all << m_queue.dequeue();
    m_inFlight = false;
    m_current = {};
    for (const Pending &p : all)
        if (p.handler)
            p.handler({false, reason, {}});
}

void SerialLink::request(const QString &command, const QVariantMap &params, ReplyHandler handler, int timeoutMs)
{
    if (!m_port.isOpen()) {
        QMetaObject::invokeMethod(
            this, [handler] { handler({false, QStringLiteral("not connected"), {}}); }, Qt::QueuedConnection);
        return;
    }
    m_queue.enqueue({command, params, std::move(handler), timeoutMs});
    if (!m_inFlight)
        sendNext();
}

void SerialLink::sendNext()
{
    if (m_inFlight || m_queue.isEmpty())
        return;
    m_current = m_queue.dequeue();
    m_inFlight = true;

    instaprobe::ControlRequest req;
    req.setCommand(m_current.command);
    QHash<QString, QString> params;
    for (auto it = m_current.params.cbegin(); it != m_current.params.cend(); ++it)
        params.insert(it.key(), it.value().toString());
    req.setParameters(params);

    QProtobufSerializer serializer;
    const QByteArray payload = req.serialize(&serializer);
    if (payload.size() > qsizetype(IP_FRAME_MAX_PAYLOAD)) {
        finish({false, QStringLiteral("request too large (%1 bytes)").arg(payload.size()), {}});
        return;
    }
    QByteArray frame(payload.size() + qsizetype(IP_FRAME_OVERHEAD), Qt::Uninitialized);
    const size_t n = ip_frame_encode(reinterpret_cast<const uint8_t *>(payload.constData()), size_t(payload.size()),
                                     reinterpret_cast<uint8_t *>(frame.data()), size_t(frame.size()));
    if (n == 0 || m_port.write(frame) != frame.size()) {
        finish({false, QStringLiteral("serial write failed: %1").arg(m_port.errorString()), {}});
        return;
    }
    m_timeout.start(m_current.timeoutMs);
}

void SerialLink::onReadyRead()
{
    const QByteArray bytes = m_port.readAll();
    for (char c : bytes) {
        const ip_frame_result_t r = ip_frame_feed(&m_decoder, uint8_t(c));
        if (r != IP_FRAME_COMPLETE)
            continue;  // CRC/length errors: firmware will be timed out and the request reported
        const QByteArray payload(reinterpret_cast<const char *>(m_decoder.payload), m_decoder.length);
        if (!m_inFlight)
            continue;  // unsolicited or late frame

        instaprobe::ControlResponse resp;
        QProtobufSerializer serializer;
        if (!resp.deserialize(&serializer, payload)) {
            finish({false, QStringLiteral("malformed reply to '%1'").arg(m_current.command), {}});
            continue;
        }
        LinkReply reply;
        reply.ok = resp.success();
        reply.message = resp.message();
        const auto data = resp.data();
        for (auto it = data.cbegin(); it != data.cend(); ++it)
            reply.data.insert(it.key(), it.value());
        finish(reply);
    }
}

void SerialLink::finish(const LinkReply &reply)
{
    m_timeout.stop();
    if (!m_inFlight)
        return;
    Pending done = std::move(m_current);
    m_current = {};
    m_inFlight = false;
    if (done.handler)
        done.handler(reply);
    sendNext();
}
