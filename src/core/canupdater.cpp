// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#include "canupdater.h"

#include <QMap>
#include <QTimer>
#include <QtEndian>

#include "instaprobe_can.h"

namespace instaprobe {

namespace {
constexpr int kPollIntervalMs = 5;
constexpr int kAckTimeoutMs = 2000;
constexpr int kFinishTimeoutMs = 5000;
constexpr int kBlockAttempts = 3;

QByteArray le16(quint16 v)
{
    QByteArray b(2, Qt::Uninitialized);
    qToLittleEndian(v, b.data());
    return b;
}
QByteArray le32(quint32 v)
{
    QByteArray b(4, Qt::Uninitialized);
    qToLittleEndian(v, b.data());
    return b;
}
const char *blResult(int r)
{
    switch (r) {
    case IPCAN_BL_RES_OK: return "ok";
    case IPCAN_BL_RES_BAD_ARG: return "bad argument";
    case IPCAN_BL_RES_CRC: return "CRC mismatch";
    case IPCAN_BL_RES_FLASH: return "flash error";
    case IPCAN_BL_RES_INVALID: return "no valid application";
    }
    return "unknown result";
}
}  // namespace

CanUpdater::CanUpdater(RequestFn request, QObject *parent) : QObject(parent), m_request(std::move(request))
{
    m_clock.start();
}

quint32 CanUpdater::crc32(const QByteArray &data)
{
    quint32 crc = 0xFFFFFFFFu;
    for (char c : data) {
        crc ^= quint8(c);
        for (int k = 0; k < 8; ++k)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

QString CanUpdater::checkImage(const QByteArray &image)
{
    if (image.size() < 8 || quint32(image.size()) > kAppMaxSize)
        return QStringLiteral("image size %1 is out of range (max %2)").arg(image.size()).arg(kAppMaxSize);
    const quint32 sp = qFromLittleEndian<quint32>(image.constData());
    const quint32 pc = qFromLittleEndian<quint32>(image.constData() + 4);
    if (!(sp > 0x20000000u && sp <= 0x20005000u && (pc & 1u) && (pc & ~1u) >= kAppBase &&
          (pc & ~1u) < kAppBase + quint32(image.size())))
        return QStringLiteral("not a gantry application (no vector table for 0x08002000)");
    return {};
}

QList<CanUpdater::Frame> CanUpdater::parseRecv(const QVariantMap &data)
{
    QMap<QString, QString> sorted;  // f0..f7 in order
    for (auto it = data.cbegin(); it != data.cend(); ++it)
        sorted.insert(it.key(), it.value().toString());
    QList<Frame> frames;
    for (const QString &v : sorted) {
        const qsizetype colon = v.indexOf(QLatin1Char(':'));
        if (colon < 0)
            continue;
        QString id = v.left(colon);
        if (id.contains(QLatin1Char('x')))
            continue;  // extended frames are not ours
        id.remove(QLatin1Char('r'));
        bool ok = false;
        const uint cid = id.toUInt(&ok, 16);
        if (ok)
            frames.append({quint16(cid), QByteArray::fromHex(v.mid(colon + 1).toLatin1())});
    }
    return frames;
}

// ---------------------------------------------------------------------------

void CanUpdater::fail(const QString &message)
{
    if (!m_running)
        return;
    m_running = false;
    ++m_generation;
    emit finished(false, message);
}

void CanUpdater::done(const QString &message)
{
    m_running = false;
    ++m_generation;
    emit finished(true, message);
}

void CanUpdater::cancel()
{
    fail(QStringLiteral("cancelled"));
}

void CanUpdater::sendFrame(quint16 id, const QByteArray &data, std::function<void()> next, int retries)
{
    const quint64 gen = m_generation;
    const QVariantMap params{{QStringLiteral("id"), QStringLiteral("0x%1").arg(id, 0, 16)},
                             {QStringLiteral("data"), QString::fromLatin1(data.toHex())}};
    m_request(QStringLiteral("can.send"), params,
              [this, id, data, next, retries, gen](bool ok, const QString &msg, const QVariantMap &) {
                  if (stale(gen))
                      return;
                  if (ok) {
                      next();
                  } else if (msg.contains(QLatin1String("busy")) && retries > 0) {
                      QTimer::singleShot(1, this, [this, id, data, next, retries, gen] {
                          if (!stale(gen))
                              sendFrame(id, data, next, retries - 1);
                      });
                  } else {
                      fail(QStringLiteral("can.send failed: %1").arg(msg));
                  }
              });
}

void CanUpdater::waitFor(const Match &match, int timeoutMs, std::function<void(const Frame &)> onMatch,
                         std::function<void()> onTimeout)
{
    poll(match, m_clock.elapsed() + timeoutMs, std::move(onMatch), std::move(onTimeout), m_generation);
}

void CanUpdater::poll(const Match &match, qint64 deadline, std::function<void(const Frame &)> onMatch,
                      std::function<void()> onTimeout, quint64 gen)
{
    m_request(QStringLiteral("can.recv"), {},
              [=, this](bool ok, const QString &msg, const QVariantMap &data) {
                  if (stale(gen))
                      return;
                  if (!ok) {
                      fail(QStringLiteral("can.recv failed: %1").arg(msg));
                      return;
                  }
                  const QList<Frame> frames = parseRecv(data);
                  for (const Frame &f : frames) {
                      if (match(f)) {
                          onMatch(f);
                          return;
                      }
                  }
                  if (m_clock.elapsed() >= deadline) {
                      onTimeout();
                      return;
                  }
                  // Poll again at once if frames are still queued, else back off briefly.
                  QTimer::singleShot(frames.size() >= 8 ? 0 : kPollIntervalMs, this, [this, match, deadline, onMatch, onTimeout, gen] {
                      if (!stale(gen))
                          poll(match, deadline, onMatch, onTimeout, gen);
                  });
              });
}

void CanUpdater::blCommand(const QByteArray &payload, int timeoutMs,
                           std::function<void(quint8, const QByteArray &)> next, std::function<void()> onTimeout)
{
    const quint8 op = quint8(payload.at(0));
    sendFrame(IPCAN_ID(IPCAN_BL_CMD, 0), payload, [=, this] {
        waitFor(
            [op](const Frame &f) {
                return f.id == IPCAN_ID(IPCAN_BL_ACK, 0) && f.data.size() >= 2 && quint8(f.data[0]) == op;
            },
            timeoutMs, [next](const Frame &f) { next(quint8(f.data[1]), f.data.mid(2)); },
            onTimeout ? onTimeout : [this, op] {
                fail(QStringLiteral("no answer from the bootloader (op 0x%1)").arg(op, 2, 16, QChar('0')));
            });
    });
}

// ---------------------------------------------------------------------------

void CanUpdater::start(const QByteArray &image, int node, quint32 uid)
{
    if (m_running)
        return;
    if (QString e = checkImage(image); !e.isEmpty()) {
        emit finished(false, e);
        return;
    }
    m_running = true;
    ++m_generation;
    m_image = image;
    m_node = node;
    m_uid = uid;
    m_blocks = int((image.size() + IPCAN_BL_BLOCK_SIZE - 1) / IPCAN_BL_BLOCK_SIZE);
    if (node >= 1 && node <= 15)
        stepEnterBootloader();
    else
        stepFindBootloader();
}

void CanUpdater::stepEnterBootloader()
{
    emit progress(0, m_blocks, QStringLiteral("rebooting node %1 into its bootloader").arg(m_node));
    const int node = m_node;
    sendFrame(IPCAN_ID(IPCAN_CMD, node), QByteArray(1, char(IPCAN_OP_BOOTLOADER)), [=, this] {
        waitFor(
            [node](const Frame &f) {
                return f.id == IPCAN_ID(IPCAN_ACK, node) && f.data.size() >= 2 &&
                       quint8(f.data[0]) == IPCAN_OP_BOOTLOADER;
            },
            1000,
            [this, node](const Frame &f) {
                if (quint8(f.data[1]) != IPCAN_RES_OK) {
                    fail(QStringLiteral("node %1 refused (result %2, axis moving?)").arg(node).arg(quint8(f.data[1])));
                    return;
                }
                stepFindBootloader();
            },
            [this, node] { fail(QStringLiteral("node %1 did not answer").arg(node)); });
    });
}

void CanUpdater::stepFindBootloader()
{
    if (m_uid != 0) {
        stepSelect();
        return;
    }
    emit progress(0, m_blocks, QStringLiteral("looking for the bootloader"));
    // Collect HELLOs for a while, then require exactly one.
    auto found = std::make_shared<QList<quint32>>();
    waitFor(
        [found](const Frame &f) {
            if (f.id == IPCAN_ID(IPCAN_BL_HELLO, 0) && f.data.size() >= 6) {
                const quint32 uid = qFromLittleEndian<quint32>(f.data.constData());
                if (!found->contains(uid))
                    found->append(uid);
            }
            return false;  // keep listening until the timeout
        },
        1500, [](const Frame &) {},
        [this, found] {
            if (found->size() != 1) {
                fail(found->isEmpty() ? QStringLiteral("no gantry bootloader on the bus")
                                      : QStringLiteral("%1 bootloaders on the bus; choose one by UID").arg(found->size()));
                return;
            }
            m_uid = found->first();
            stepSelect();
        });
}

void CanUpdater::stepSelect()
{
    emit progress(0, m_blocks, QStringLiteral("selecting 0x%1").arg(m_uid, 8, 16, QChar('0')));
    blCommand(QByteArray(1, char(IPCAN_BL_OP_SELECT)) + le32(m_uid), kAckTimeoutMs,
              [this](quint8 res, const QByteArray &) {
                  if (res != IPCAN_BL_RES_OK)
                      return fail(QStringLiteral("select: %1").arg(blResult(res)));
                  stepErase();
              });
}

void CanUpdater::stepErase()
{
    blCommand(QByteArray(1, char(IPCAN_BL_OP_ERASE)), kAckTimeoutMs, [this](quint8 res, const QByteArray &) {
        if (res != IPCAN_BL_RES_OK)
            return fail(QStringLiteral("erase: %1").arg(blResult(res)));
        stepBlock(0, 0);
    });
}

void CanUpdater::stepBlock(int block, int attempt)
{
    if (block == m_blocks) {
        stepFinish();
        return;
    }
    emit progress(block, m_blocks, QStringLiteral("writing block %1 of %2").arg(block + 1).arg(m_blocks));
    QByteArray chunk = m_image.mid(qsizetype(block) * IPCAN_BL_BLOCK_SIZE, IPCAN_BL_BLOCK_SIZE);
    chunk.append(QByteArray(IPCAN_BL_BLOCK_SIZE - chunk.size(), char(0xFF)));

    // Queue every data frame at once (the link serialises them); data frames
    // carry their offset, so a busy-retry arriving late is harmless.
    const int frames = int((IPCAN_BL_BLOCK_SIZE + IPCAN_BL_DATA_BYTES - 1) / IPCAN_BL_DATA_BYTES);
    auto remaining = std::make_shared<int>(frames);
    const quint32 crc = crc32(chunk);
    auto afterData = [=, this] {
        if (--*remaining > 0)
            return;
        blCommand(
            QByteArray(1, char(IPCAN_BL_OP_WRITE)) + le16(quint16(block)) + le32(crc), kAckTimeoutMs,
            [=, this](quint8 res, const QByteArray &) {
                if (res == IPCAN_BL_RES_OK)
                    return stepBlock(block + 1, 0);
                if (attempt + 1 < kBlockAttempts)
                    return stepBlock(block, attempt + 1);
                fail(QStringLiteral("block %1: %2").arg(block).arg(blResult(res)));
            },
            [=, this] {  // ACK lost (e.g. the main board's RX queue was full): rewriting is safe
                if (attempt + 1 < kBlockAttempts)
                    return stepBlock(block, attempt + 1);
                fail(QStringLiteral("block %1: no answer").arg(block));
            });
    };
    for (int off = 0; off < int(IPCAN_BL_BLOCK_SIZE); off += IPCAN_BL_DATA_BYTES)
        sendFrame(IPCAN_ID(IPCAN_BL_DATA, 0), le16(quint16(off)) + chunk.mid(off, IPCAN_BL_DATA_BYTES), afterData);
}

void CanUpdater::stepFinish()
{
    emit progress(m_blocks, m_blocks, QStringLiteral("verifying"));
    const quint32 size = quint32(m_image.size());
    QByteArray p(1, char(IPCAN_BL_OP_FINISH));
    p.append(le32(size).left(3));
    p.append(le32(crc32(m_image)));
    blCommand(p, kFinishTimeoutMs, [this](quint8 res, const QByteArray &) {
        if (res != IPCAN_BL_RES_OK)
            return fail(QStringLiteral("verify: %1").arg(blResult(res)));
        stepBoot();
    });
}

void CanUpdater::stepBoot()
{
    blCommand(QByteArray(1, char(IPCAN_BL_OP_BOOT)), kAckTimeoutMs, [this](quint8 res, const QByteArray &) {
        if (res != IPCAN_BL_RES_OK)
            return fail(QStringLiteral("boot: %1").arg(blResult(res)));
        done(QStringLiteral("gantry 0x%1 updated (%2 bytes, CRC32 %3)")
                 .arg(m_uid, 8, 16, QChar('0'))
                 .arg(m_image.size())
                 .arg(crc32(m_image), 8, 16, QChar('0')));
    });
}

// ---------------------------------------------------------------------------

void CanUpdater::scan(int ms)
{
    if (m_running)
        return;
    m_running = true;
    ++m_generation;
    auto found = std::make_shared<QMap<quint32, Bootloader>>();
    waitFor(
        [found](const Frame &f) {
            if (f.id == IPCAN_ID(IPCAN_BL_HELLO, 0) && f.data.size() >= 6) {
                Bootloader b;
                b.uid = qFromLittleEndian<quint32>(f.data.constData());
                b.version = quint8(f.data[4]);
                b.appValid = f.data[5] != 0;
                found->insert(b.uid, b);
            }
            return false;
        },
        ms, [](const Frame &) {},
        [this, found] {
            m_running = false;
            ++m_generation;
            emit scanFinished(found->values());
        });
}

}  // namespace instaprobe
