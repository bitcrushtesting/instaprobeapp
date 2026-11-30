// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#include "stm32rom.h"

#include <QThread>
#include <QtEndian>

namespace instaprobe {

namespace {
// Byte followed by its complement (command codes, read lengths).
// Note: QByteArray{a, b} would be QByteArray(size, fill), not two bytes.
QByteArray withComplement(quint8 v)
{
    QByteArray b(2, Qt::Uninitialized);
    b[0] = char(v);
    b[1] = char(v ^ 0xFF);
    return b;
}

quint8 xorOf(const QByteArray &d)
{
    quint8 x = 0;
    for (char c : d)
        x ^= quint8(c);
    return x;
}
}  // namespace

QString Stm32Rom::ack(const QString &what, int timeoutMs)
{
    const QByteArray b = m_io->read(1, timeoutMs);
    if (b.isEmpty())
        return QStringLiteral("%1: no answer").arg(what);
    if (quint8(b[0]) == Ack)
        return {};
    return quint8(b[0]) == Nack ? QStringLiteral("%1: NACK").arg(what)
                                : QStringLiteral("%1: unexpected 0x%2").arg(what).arg(quint8(b[0]), 2, 16, QChar('0'));
}

QString Stm32Rom::cmd(quint8 c, int timeoutMs)
{
    if (!m_io->write(withComplement(c)))
        return QStringLiteral("write failed");
    return ack(QStringLiteral("command 0x%1").arg(c, 2, 16, QChar('0')), timeoutMs);
}

QString Stm32Rom::address(quint32 addr)
{
    QByteArray a(4, Qt::Uninitialized);
    qToBigEndian(addr, a.data());
    a.append(char(xorOf(a)));
    m_io->write(a);
    return ack(QStringLiteral("address 0x%1").arg(addr, 8, 16, QChar('0')));
}

QString Stm32Rom::sync(int attempts)
{
    for (int i = 0; i < attempts; ++i) {
        m_io->clearInput();
        m_io->write(QByteArray(1, char(0x7F)));
        const QByteArray b = m_io->read(1, 300);
        // An already synchronised bootloader answers the extra 0x7F with NACK.
        if (!b.isEmpty() && (quint8(b[0]) == Ack || quint8(b[0]) == Nack))
            return {};
        QThread::msleep(100);
    }
    return QStringLiteral("no answer from the ROM bootloader");
}

QString Stm32Rom::get(quint8 *version)
{
    if (QString e = cmd(Get); !e.isEmpty())
        return e;
    const QByteArray n = m_io->read(1, 1000);
    if (n.isEmpty())
        return QStringLiteral("GET: no length");
    const QByteArray d = m_io->read(quint8(n[0]) + 1, 1000);
    if (d.size() != quint8(n[0]) + 1)
        return QStringLiteral("GET: short reply");
    if (version)
        *version = quint8(d[0]);
    m_commands = d.mid(1);
    return ack(QStringLiteral("GET"));
}

QString Stm32Rom::getId(quint16 *pid)
{
    if (QString e = cmd(GetId); !e.isEmpty())
        return e;
    const QByteArray n = m_io->read(1, 1000);
    if (n.isEmpty())
        return QStringLiteral("GET_ID: no length");
    const QByteArray d = m_io->read(quint8(n[0]) + 1, 1000);
    if (d.size() < 2)
        return QStringLiteral("GET_ID: short reply");
    *pid = quint16((quint8(d[d.size() - 2]) << 8) | quint8(d[d.size() - 1]));
    return ack(QStringLiteral("GET_ID"));
}

QString Stm32Rom::erasePages(const QList<quint16> &pages)
{
    if (pages.isEmpty() || pages.size() > 255)
        return QStringLiteral("erase: bad page count %1").arg(pages.size());
    for (quint16 p : pages)
        if (p >= kPdbPage)
            return QStringLiteral("erase: page %1 is outside the application area").arg(p);
    QByteArray body;
    if (m_commands.contains(char(ExtErase))) {
        if (QString e = cmd(ExtErase); !e.isEmpty())
            return e;
        // N-1 (u16 BE), then each page number (u16 BE).
        body.append(char((pages.size() - 1) >> 8)).append(char(pages.size() - 1));
        for (quint16 p : pages)
            body.append(char(p >> 8)).append(char(p));
    } else {
        if (QString e = cmd(Erase); !e.isEmpty())
            return e;
        body.append(char(pages.size() - 1));
        for (quint16 p : pages)
            body.append(char(p));
    }
    body.append(char(xorOf(body)));
    m_io->write(body);
    return ack(QStringLiteral("erase %1 pages").arg(pages.size()), 30000);
}

QString Stm32Rom::write(quint32 addr, const QByteArray &data)
{
    if (data.isEmpty() || data.size() > 256 || data.size() % 4 || addr % 4)
        return QStringLiteral("write: bad block");
    if (QString e = cmd(WriteMemory); !e.isEmpty())
        return e;
    if (QString e = address(addr); !e.isEmpty())
        return e;
    QByteArray p;
    p.append(char(data.size() - 1));
    p.append(data);
    p.append(char(xorOf(p)));
    m_io->write(p);
    return ack(QStringLiteral("write 0x%1").arg(addr, 8, 16, QChar('0')), 2000);
}

QString Stm32Rom::read(quint32 addr, int n, QByteArray *out)
{
    if (n <= 0 || n > 256)
        return QStringLiteral("read: bad length");
    if (QString e = cmd(ReadMemory); !e.isEmpty())
        return e;
    if (QString e = address(addr); !e.isEmpty())
        return e;
    m_io->write(withComplement(quint8(n - 1)));
    if (QString e = ack(QStringLiteral("read length")); !e.isEmpty())
        return e;
    *out = m_io->read(n, 2000);
    return out->size() == n ? QString() : QStringLiteral("read 0x%1: short").arg(addr, 8, 16, QChar('0'));
}

QString Stm32Rom::go(quint32 addr)
{
    if (QString e = cmd(Go); !e.isEmpty())
        return e;
    return address(addr);
}

QString Stm32Rom::checkImage(const QByteArray &image)
{
    if (image.size() < 8)
        return QStringLiteral("image size %1 is out of range").arg(image.size());
    if (quint32(image.size()) > kAppMaxSize)
        return QStringLiteral("image is %1 bytes; at most %2 fit (the last flash page holds the production data)")
            .arg(image.size())
            .arg(kAppMaxSize);
    const quint32 sp = qFromLittleEndian<quint32>(image.constData());
    const quint32 pc = qFromLittleEndian<quint32>(image.constData() + 4);
    if (!(sp > kRamBase && sp <= kRamBase + kRamSize && (pc & 1u) && (pc & ~1u) >= kFlashBase &&
          (pc & ~1u) < kFlashBase + quint32(image.size())))
        return QStringLiteral("not a main controller image (no vector table for 0x08000000)");
    return {};
}

QString Stm32Rom::flash(const QByteArray &image, const Progress &progress, const std::atomic<bool> *cancel)
{
    auto report = [&](qint64 done, qint64 total, const QString &stage) {
        if (progress)
            progress(done, total, stage);
    };
    if (QString e = checkImage(image); !e.isEmpty())
        return e;
    report(0, 1, QStringLiteral("connecting"));
    if (QString e = sync(); !e.isEmpty())
        return e;
    if (QString e = get(); !e.isEmpty())
        return e;
    quint16 pid = 0;
    if (QString e = getId(&pid); !e.isEmpty())
        return e;
    if (pid != kPidF103Medium)
        return QStringLiteral("unexpected device id 0x%1 (STM32F103C8 is 0x410)").arg(pid, 3, 16, QChar('0'));

    // Only the pages the image needs: the production data page stays.
    report(0, 1, QStringLiteral("erasing"));
    QList<quint16> pages;
    for (quint32 p = 0; p < (quint32(image.size()) + kPageSize - 1) / kPageSize; ++p)
        pages.append(quint16(p));
    if (QString e = erasePages(pages); !e.isEmpty())
        return e;

    QByteArray padded = image;
    padded.append(QByteArray((4 - padded.size() % 4) % 4, char(0xFF)));
    const qint64 total = qint64(padded.size()) * 2;  // write + verify
    for (qsizetype off = 0; off < padded.size(); off += 256) {
        if (cancel && cancel->load())
            return QStringLiteral("cancelled (flash left erased)");
        if (QString e = write(kFlashBase + quint32(off), padded.mid(off, 256)); !e.isEmpty())
            return e;
        report(off, total, QStringLiteral("writing"));
    }
    for (qsizetype off = 0; off < image.size(); off += 256) {
        const int n = int(qMin<qsizetype>(256, image.size() - off));
        QByteArray back;
        if (QString e = read(kFlashBase + quint32(off), n, &back); !e.isEmpty())
            return e;
        if (back != image.mid(off, n))
            return QStringLiteral("verify failed at 0x%1").arg(kFlashBase + quint32(off), 8, 16, QChar('0'));
        report(padded.size() + off, total, QStringLiteral("verifying"));
    }
    report(total, total, QStringLiteral("starting"));
    return go(kFlashBase);
}

}  // namespace instaprobe
