// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#pragma once

#include <QByteArray>
#include <QString>

#include <atomic>
#include <functional>

namespace instaprobe {

// Blocking byte transport for the STM32 ROM bootloader (115200 8E1).
class Stm32RomIo
{
   public:
    virtual ~Stm32RomIo() = default;
    virtual bool write(const QByteArray &data) = 0;
    // Read up to `n` bytes, waiting at most `timeoutMs` in total.
    virtual QByteArray read(int n, int timeoutMs) = 0;
    virtual void clearInput() = 0;
};

// STM32 USART bootloader protocol (ST AN3155) and the flashing sequence used
// for the main controller (STM32F103C8, firmware linked at 0x08000000).
class Stm32Rom
{
   public:
    static constexpr quint32 kFlashBase = 0x08000000;
    static constexpr quint32 kFlashSize = 64 * 1024;
    static constexpr quint32 kPageSize = 1024;
    // The last page holds the production data block (serial number, hardware
    // revision; firmware Core/Inc/pdb.h). It is never erased, so images may
    // use the pages below it only.
    static constexpr quint32 kPdbPage = kFlashSize / kPageSize - 1;
    static constexpr quint32 kAppMaxSize = kPdbPage * kPageSize;
    static constexpr quint32 kRamBase = 0x20000000;
    static constexpr quint32 kRamSize = 20 * 1024;
    static constexpr quint16 kPidF103Medium = 0x410;

    enum : quint8 { Ack = 0x79, Nack = 0x1F };
    enum : quint8 { Get = 0x00, GetId = 0x02, ReadMemory = 0x11, Go = 0x21, WriteMemory = 0x31, Erase = 0x43, ExtErase = 0x44 };

    // Progress: bytes done of total, with a short stage name.
    using Progress = std::function<void(qint64 done, qint64 total, const QString &stage)>;

    explicit Stm32Rom(Stm32RomIo *io) : m_io(io) {}

    // Empty string = success.
    QString sync(int attempts = 10);
    QString get(quint8 *version = nullptr);
    QString getId(quint16 *pid);
    // Erases the given 1 KB pages, never the production data page (no mass erase).
    QString erasePages(const QList<quint16> &pages);
    QString write(quint32 addr, const QByteArray &data);  // <= 256 bytes, multiple of 4
    QString read(quint32 addr, int n, QByteArray *out);   // <= 256 bytes
    QString go(quint32 addr);

    // Sync, identify, erase the image's pages, write, read back, GO. `cancel`
    // is checked between pages; a cancelled update leaves the flash erased.
    QString flash(const QByteArray &image, const Progress &progress = {}, const std::atomic<bool> *cancel = nullptr);

    // Plausibility check for a main-controller image; empty = ok.
    static QString checkImage(const QByteArray &image);

   private:
    QString cmd(quint8 c, int timeoutMs = 1000);
    QString ack(const QString &what, int timeoutMs = 1000);
    QString address(quint32 addr);

    Stm32RomIo *m_io;
    QByteArray m_commands;
};

}  // namespace instaprobe
