// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QVariantMap>

#include <functional>

namespace instaprobe {

// Gantry firmware update over CAN, through the main controller's generic
// `can.send` / `can.recv` commands. Protocol: IPCAN_BL_* in
// common/can_proto/instaprobe_can.h (gantry bootloader, 1 KB blocks).
//
// Everything is asynchronous: each step issues requests through `request`
// and continues in the reply handlers, so the caller's event loop keeps
// running.
class CanUpdater : public QObject
{
    Q_OBJECT
   public:
    using Reply = std::function<void(bool ok, const QString &message, const QVariantMap &data)>;
    using RequestFn = std::function<void(const QString &command, const QVariantMap &params, Reply reply)>;

    struct Bootloader {
        quint32 uid = 0;
        int version = 0;
        bool appValid = false;
    };

    static constexpr quint32 kAppBase = 0x08002000;
    static constexpr quint32 kAppMaxSize = 55 * 1024;

    explicit CanUpdater(RequestFn request, QObject *parent = nullptr);

    bool running() const { return m_running; }

    // Update one gantry. `node` (1..15) reboots a running gantry into its
    // bootloader first; -1 if it is already there. `uid` selects the
    // bootloader; 0 = the only one that answers.
    void start(const QByteArray &image, int node, quint32 uid);
    // List bootloaders on the bus (HELLO frames) for `ms` milliseconds.
    void scan(int ms = 2000);
    void cancel();

    static QString checkImage(const QByteArray &image);
    static quint32 crc32(const QByteArray &data);

   signals:
    void progress(qint64 done, qint64 total, const QString &stage);
    void finished(bool ok, const QString &message);
    void scanFinished(const QList<instaprobe::CanUpdater::Bootloader> &found);

   private:
    struct Frame {
        quint16 id;
        QByteArray data;
    };
    using Match = std::function<bool(const Frame &)>;

    void fail(const QString &message);
    void done(const QString &message);
    bool stale(quint64 gen) const { return gen != m_generation || !m_running; }

    void sendFrame(quint16 id, const QByteArray &data, std::function<void()> next, int retries = 500);
    void waitFor(const Match &match, int timeoutMs, std::function<void(const Frame &)> onMatch,
                 std::function<void()> onTimeout);
    void poll(const Match &match, qint64 deadline, std::function<void(const Frame &)> onMatch,
              std::function<void()> onTimeout, quint64 gen);
    void blCommand(const QByteArray &payload, int timeoutMs, std::function<void(quint8 res, const QByteArray &info)> next,
                   std::function<void()> onTimeout = {});

    void stepEnterBootloader();
    void stepFindBootloader();
    void stepSelect();
    void stepErase();
    void stepBlock(int block, int attempt);
    void stepFinish();
    void stepBoot();

    static QList<Frame> parseRecv(const QVariantMap &data);

    RequestFn m_request;
    bool m_running = false;
    quint64 m_generation = 0;
    QElapsedTimer m_clock;

    QByteArray m_image;
    int m_node = -1;
    quint32 m_uid = 0;
    int m_blocks = 0;
};

}  // namespace instaprobe

Q_DECLARE_METATYPE(instaprobe::CanUpdater::Bootloader)
