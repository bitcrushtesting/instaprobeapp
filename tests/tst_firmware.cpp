// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
//
// Firmware update tests:
//  - CanUpdater against the real gantry bootloader core
//    (instaprobe_gantry/bootloader/bl.c) behind a simulated main controller
//    that implements can.send / can.recv;
//  - Stm32Rom against a simulated STM32 ROM bootloader (AN3155).
#include <QElapsedTimer>
#include <QQueue>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QTest>
#include <QTimer>
#include <QtEndian>

#include <cstring>

#include "canupdater.h"
#include "stm32rom.h"

extern "C" {
#include "bl.h"
#include "flash_layout.h"
#include "instaprobe_can.h"
}

using namespace instaprobe;

// ---- simulated gantry bootloader flash --------------------------------------
static uint8_t g_flash[FL_FLASH_SIZE];

static bool fErase(uint32_t addr)
{
    if (addr < FL_APP_BASE || addr % FL_PAGE_SIZE)
        return false;
    std::memset(&g_flash[addr - FL_FLASH_BASE], 0xFF, FL_PAGE_SIZE);
    return true;
}
static bool fProgram(uint32_t addr, const uint8_t *d, uint32_t len)
{
    if (addr < FL_APP_BASE || (addr & 1) || (len & 1))
        return false;
    for (uint32_t i = 0; i < len; ++i)
        g_flash[addr - FL_FLASH_BASE + i] &= d[i];
    return true;
}
static const uint8_t *fPtr(uint32_t addr) { return &g_flash[addr - FL_FLASH_BASE]; }

// The main controller as seen through can.send / can.recv, with one gantry
// that runs its application at node 3 until told to enter the bootloader.
class FakeController : public QObject
{
   public:
    static FakeController *self;
    QQueue<QPair<quint16, QByteArray>> rx;  // frames waiting for can.recv
    bool inBootloader = false;
    double busyRate = 0;        // fraction of can.send answered "tx busy"
    int dropWriteAcks = 0;      // drop this many BL WRITE ACKs
    int sends = 0;
    QElapsedTimer lastHello;

    FakeController()
    {
        self = this;
        std::memset(g_flash, 0xFF, sizeof g_flash);
        static const bl_port_t port = {fErase, fProgram, fPtr, &FakeController::blSend};
        bl_init(&port, 0xC0FFEE11u);
    }
    ~FakeController() override { self = nullptr; }

    static bool blSend(uint16_t id, const uint8_t *d, uint8_t len)
    {
        QByteArray data(reinterpret_cast<const char *>(d), len);
        if (id == IPCAN_ID(IPCAN_BL_ACK, 0) && len >= 1 && d[0] == IPCAN_BL_OP_WRITE && self->dropWriteAcks > 0) {
            --self->dropWriteAcks;
            return true;  // lost on the way (e.g. RX queue full on the controller)
        }
        self->rx.enqueue({id, data});
        return true;
    }

    void enterBootloader()
    {
        inBootloader = true;
        bl_send_hello();
        lastHello.start();
    }

    CanUpdater::RequestFn requestFn()
    {
        return [this](const QString &cmd, const QVariantMap &params, CanUpdater::Reply reply) {
            // Like the real link: answers arrive later, from the event loop.
            QTimer::singleShot(0, this, [=, this] { handle(cmd, params, reply); });
        };
    }

    void handle(const QString &cmd, const QVariantMap &params, const CanUpdater::Reply &reply)
    {
        if (cmd == QLatin1String("can.send")) {
            ++sends;
            if (busyRate > 0 && QRandomGenerator::global()->generateDouble() < busyRate)
                return reply(false, QStringLiteral("tx busy or bus off"), {});
            const quint16 id = quint16(params.value(QStringLiteral("id")).toString().toUInt(nullptr, 0));
            const QByteArray d = QByteArray::fromHex(params.value(QStringLiteral("data")).toString().toLatin1());
            const auto *u = reinterpret_cast<const uint8_t *>(d.constData());
            if (!inBootloader && id == IPCAN_ID(IPCAN_CMD, 3) && d.size() == 1 && u[0] == IPCAN_OP_BOOTLOADER) {
                rx.enqueue({quint16(IPCAN_ID(IPCAN_ACK, 3)), QByteArray::fromHex("0c00")});
                enterBootloader();
            } else if (inBootloader) {
                bl_on_frame(id, u, uint8_t(d.size()));
            }
            return reply(true, QStringLiteral("queued"), {});
        }
        if (cmd == QLatin1String("can.recv")) {
            if (inBootloader && !bl_selected() && lastHello.elapsed() > 100) {
                bl_send_hello();
                lastHello.restart();
            }
            QVariantMap data;
            for (int i = 0; i < 8 && !rx.isEmpty(); ++i) {
                const auto f = rx.dequeue();
                data.insert(QStringLiteral("f%1").arg(i),
                            QStringLiteral("%1:%2").arg(f.first, 0, 16).arg(QString::fromLatin1(f.second.toHex())));
            }
            return reply(true, data.isEmpty() ? QStringLiteral("empty") : QStringLiteral("frames"), data);
        }
        reply(false, QStringLiteral("unknown command"), {});
    }
};
FakeController *FakeController::self = nullptr;

static QByteArray gantryImage(int size, quint32 seed)
{
    QByteArray img(size, Qt::Uninitialized);
    QRandomGenerator rng(seed);
    for (char &c : img)
        c = char(rng.generate());
    qToLittleEndian<quint32>(0x20004FF0u, img.data());
    qToLittleEndian<quint32>(CanUpdater::kAppBase + 0x101u, img.data() + 4);
    return img;
}

// ---- simulated STM32 ROM bootloader -----------------------------------------
class FakeRom : public Stm32RomIo
{
   public:
    QByteArray flash = QByteArray(int(Stm32Rom::kFlashSize), char(0xFF));
    quint16 pid = 0x410;
    int failWriteAt = -1;
    bool synced = false;
    bool started = false;
    bool extendedErase = false;  // advertise 0x44 instead of 0x43
    bool massErased = false;     // would have wiped the production data

    bool write(const QByteArray &data) override
    {
        for (char c : data)
            feed(quint8(c));
        return true;
    }
    QByteArray read(int n, int) override
    {
        const QByteArray o = m_out.left(n);
        m_out.remove(0, o.size());
        return o;
    }
    void clearInput() override { m_out.clear(); }

   private:
    enum State { Idle, Cmd2, Addr, ReadLen, WriteN, WriteData, WriteChk, EraseCount, ErasePages };
    State m_state = Idle;
    quint8 m_cmd = 0;
    QByteArray m_acc;
    int m_want = 1;
    quint32 m_addr = 0;
    QByteArray m_out;

    void expect(State s, int n)
    {
        m_state = s;
        m_want = n;
        m_acc.clear();
    }
    void reply(quint8 b) { m_out.append(char(b)); }

    void feed(quint8 b)
    {
        m_acc.append(char(b));
        if (m_acc.size() < m_want)
            return;
        const QByteArray a = m_acc;
        switch (m_state) {
        case Idle:
            if (!synced) {
                if (b == 0x7F) {
                    synced = true;
                    reply(Stm32Rom::Ack);
                }
                return expect(Idle, 1);
            }
            if (b == 0x7F) {
                reply(Stm32Rom::Nack);
                return expect(Idle, 1);
            }
            m_cmd = b;
            return expect(Cmd2, 1);
        case Cmd2:
            if ((m_cmd ^ b) != 0xFF) {
                reply(Stm32Rom::Nack);
                return expect(Idle, 1);
            }
            switch (m_cmd) {
            case Stm32Rom::Get:
                m_out += QByteArray::fromHex(extendedErase ? "790b22000102112131446373829279"
                                                           : "790b22000102112131436373829279");
                return expect(Idle, 1);
            case Stm32Rom::GetId:
                reply(Stm32Rom::Ack);
                reply(1);
                reply(quint8(pid >> 8));
                reply(quint8(pid));
                reply(Stm32Rom::Ack);
                return expect(Idle, 1);
            case Stm32Rom::ReadMemory:
            case Stm32Rom::WriteMemory:
            case Stm32Rom::Go:
                reply(Stm32Rom::Ack);
                return expect(Addr, 5);
            case Stm32Rom::Erase:
            case Stm32Rom::ExtErase:
                if ((m_cmd == Stm32Rom::ExtErase) != extendedErase) {
                    reply(Stm32Rom::Nack);
                    return expect(Idle, 1);
                }
                reply(Stm32Rom::Ack);
                return expect(EraseCount, extendedErase ? 2 : 1);
            default:
                reply(Stm32Rom::Nack);
                return expect(Idle, 1);
            }
        case Addr: {
            if ((quint8(a[0]) ^ quint8(a[1]) ^ quint8(a[2]) ^ quint8(a[3])) != quint8(a[4])) {
                reply(Stm32Rom::Nack);
                return expect(Idle, 1);
            }
            m_addr = qFromBigEndian<quint32>(a.constData());
            reply(Stm32Rom::Ack);
            if (m_cmd == Stm32Rom::Go) {
                started = true;
                return expect(Idle, 1);
            }
            return expect(m_cmd == Stm32Rom::ReadMemory ? ReadLen : WriteN, m_cmd == Stm32Rom::ReadMemory ? 2 : 1);
        }
        case ReadLen:
            if ((quint8(a[0]) ^ quint8(a[1])) != 0xFF) {
                reply(Stm32Rom::Nack);
                return expect(Idle, 1);
            }
            reply(Stm32Rom::Ack);
            m_out += flash.mid(m_addr - Stm32Rom::kFlashBase, quint8(a[0]) + 1);
            return expect(Idle, 1);
        case WriteN:
            m_cmd = quint8(a[0]);  // reuse: N-1
            return expect(WriteData, quint8(a[0]) + 1);
        case WriteData:
            m_acc = a;
            m_state = WriteChk;
            m_want = a.size() + 1;
            return;
        case WriteChk: {
            const QByteArray data = a.left(a.size() - 1);
            quint8 x = m_cmd;
            for (char c : data)
                x ^= quint8(c);
            const int off = int(m_addr - Stm32Rom::kFlashBase);
            if (x != quint8(a.back()) || data.size() % 4 || off == failWriteAt) {
                failWriteAt = -1;
                reply(Stm32Rom::Nack);
            } else {
                for (int i = 0; i < data.size(); ++i)
                    flash[off + i] = char(quint8(flash[off + i]) & quint8(data[i]));
                reply(Stm32Rom::Ack);
            }
            return expect(Idle, 1);
        }
        case EraseCount: {
            // Mass erase: 0xFF (+ checksum 0x00), or 0xFFFF (+ 0x00) for 0x44.
            const bool mass = extendedErase ? (quint8(a[0]) == 0xFF && quint8(a[1]) == 0xFF) : quint8(a[0]) == 0xFF;
            const int pages = mass ? 0 : (extendedErase ? qFromBigEndian<quint16>(a.constData()) : quint8(a[0])) + 1;
            m_acc = a;
            m_state = ErasePages;
            m_want = a.size() + (mass ? 1 : pages * (extendedErase ? 2 : 1) + 1);
            return;
        }
        case ErasePages: {
            quint8 x = 0;
            for (int i = 0; i < a.size() - 1; ++i)
                x ^= quint8(a[i]);
            const int width = extendedErase ? 2 : 1;
            const int head = width;
            const bool mass = a.size() == head + 1;
            if (x != quint8(a.back()) && !(mass && quint8(a.back()) == 0x00)) {
                reply(Stm32Rom::Nack);
                return expect(Idle, 1);
            }
            if (mass) {
                massErased = true;
                flash.fill(char(0xFF));
            } else {
                for (int i = head; i < a.size() - 1; i += width) {
                    const int page = width == 2 ? qFromBigEndian<quint16>(a.constData() + i) : quint8(a[i]);
                    flash.replace(page * int(Stm32Rom::kPageSize), int(Stm32Rom::kPageSize),
                                  QByteArray(int(Stm32Rom::kPageSize), char(0xFF)));
                }
            }
            reply(Stm32Rom::Ack);
            return expect(Idle, 1);
        }
        }
    }
};

static QByteArray mainImage(int size)
{
    QByteArray img(size, Qt::Uninitialized);
    QRandomGenerator rng(5);
    for (char &c : img)
        c = char(rng.generate());
    qToLittleEndian<quint32>(0x20005000u, img.data());
    qToLittleEndian<quint32>(Stm32Rom::kFlashBase + 0x131u, img.data() + 4);
    return img;
}

// ---------------------------------------------------------------------------
class TstFirmware : public QObject
{
    Q_OBJECT
   private slots:
    void gantryUpdateFromApplication()
    {
        FakeController ctl;
        CanUpdater up(ctl.requestFn());
        QSignalSpy done(&up, &CanUpdater::finished);
        QSignalSpy progress(&up, &CanUpdater::progress);
        const QByteArray image = gantryImage(13 * 1024 + 321, 1);
        up.start(image, 3, 0);  // reboot node 3, find the bootloader by HELLO
        QVERIFY(done.wait(30000));
        QVERIFY2(done.first().at(0).toBool(), qPrintable(done.first().at(1).toString()));
        QVERIFY(bl_app_valid());
        QVERIFY(bl_boot_requested());
        QCOMPARE(QByteArray(reinterpret_cast<const char *>(&g_flash[FL_APP_BASE - FL_FLASH_BASE]), image.size()), image);
        QVERIFY(progress.size() > 14);
    }

    void gantryUpdateWithBusyAndLostAcks()
    {
        FakeController ctl;
        ctl.enterBootloader();
        ctl.busyRate = 0.2;
        ctl.dropWriteAcks = 2;
        CanUpdater up(ctl.requestFn());
        QSignalSpy done(&up, &CanUpdater::finished);
        const QByteArray image = gantryImage(5000, 2);
        up.start(image, -1, 0xC0FFEE11u);
        QVERIFY(done.wait(60000));
        QVERIFY2(done.first().at(0).toBool(), qPrintable(done.first().at(1).toString()));
        QVERIFY(bl_app_valid());
        QCOMPARE(QByteArray(reinterpret_cast<const char *>(&g_flash[FL_APP_BASE - FL_FLASH_BASE]), image.size()), image);
    }

    void gantryNoBootloader()
    {
        FakeController ctl;  // application running, nobody asked it to reboot
        CanUpdater up(ctl.requestFn());
        QSignalSpy done(&up, &CanUpdater::finished);
        up.start(gantryImage(4096, 3), -1, 0);
        QVERIFY(done.wait(10000));
        QVERIFY(!done.first().at(0).toBool());
        QVERIFY(done.first().at(1).toString().contains(QLatin1String("no gantry bootloader")));
    }

    void gantryScan()
    {
        FakeController ctl;
        ctl.enterBootloader();
        CanUpdater up(ctl.requestFn());
        QSignalSpy spy(&up, &CanUpdater::scanFinished);
        up.scan(400);
        QVERIFY(spy.wait(5000));
        const auto found = spy.first().at(0).value<QList<CanUpdater::Bootloader>>();
        QCOMPARE(found.size(), 1);
        QCOMPARE(found.first().uid, 0xC0FFEE11u);
        QVERIFY(!found.first().appValid);
    }

    void gantryImageChecks()
    {
        QVERIFY(!CanUpdater::checkImage(QByteArray(100, 0)).isEmpty());          // no vector table
        QVERIFY(!CanUpdater::checkImage(mainImage(4096)).isEmpty());             // linked at 0x08000000
        QVERIFY(CanUpdater::checkImage(gantryImage(4096, 4)).isEmpty());
        QCOMPARE(CanUpdater::crc32("123456789"), 0xCBF43926u);
    }

    void mainFlashSuccess_data()
    {
        QTest::addColumn<bool>("extended");
        QTest::newRow("erase 0x43") << false;
        QTest::newRow("extended erase 0x44") << true;
    }
    void mainFlashSuccess()
    {
        QFETCH(bool, extended);
        FakeRom rom;
        rom.extendedErase = extended;
        rom.flash.fill(char(0x5A));  // old firmware everywhere ...
        const QByteArray pdb = QByteArray("IPM-000123 B production data").leftJustified(int(Stm32Rom::kPageSize), '\0');
        rom.flash.replace(int(Stm32Rom::kPdbPage * Stm32Rom::kPageSize), pdb.size(), pdb);  // ... and the serial number
        Stm32Rom bl(&rom);
        const QByteArray image = mainImage(23 * 1024 + 7);
        QStringList stages;
        const QString err = bl.flash(image, [&](qint64, qint64, const QString &s) {
            if (stages.isEmpty() || stages.last() != s)
                stages << s;
        });
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QVERIFY(!rom.massErased);
        QCOMPARE(rom.flash.left(image.size()), image);
        // The rest of the image's last page is erased; pages beyond it are untouched.
        QCOMPARE(rom.flash.mid(image.size(), 24 * 1024 - image.size()).count(char(0xFF)), 24 * 1024 - image.size());
        QCOMPARE(rom.flash.mid(int(Stm32Rom::kPdbPage * Stm32Rom::kPageSize)), pdb);
        QVERIFY(rom.started);
        QCOMPARE(stages, (QStringList{"connecting", "erasing", "writing", "verifying", "starting"}));
    }

    void mainImageMustNotReachProductionData()
    {
        FakeRom rom;
        Stm32Rom bl(&rom);
        QVERIFY(Stm32Rom::checkImage(mainImage(int(Stm32Rom::kAppMaxSize))).isEmpty());
        const QString err = bl.flash(mainImage(int(Stm32Rom::kAppMaxSize) + 4));
        QVERIFY2(err.contains(QLatin1String("production data")), qPrintable(err));
        QVERIFY(!rom.synced);  // refused before talking to the bootloader
        QVERIFY(!bl.erasePages({quint16(Stm32Rom::kPdbPage)}).isEmpty());
    }

    void mainWriteNackAborts()
    {
        FakeRom rom;
        rom.failWriteAt = 4096;
        Stm32Rom bl(&rom);
        const QString err = bl.flash(mainImage(8192));
        QVERIFY(err.contains(QLatin1String("NACK")));
        QVERIFY(!rom.started);
    }

    void mainWrongDevice()
    {
        FakeRom rom;
        rom.pid = 0x412;
        rom.flash[0] = 0x12;  // must stay untouched
        Stm32Rom bl(&rom);
        QVERIFY(bl.flash(mainImage(4096)).contains(QLatin1String("0x412")));
        QCOMPARE(quint8(rom.flash[0]), quint8(0x12));
    }

    void mainImageChecks()
    {
        QVERIFY(!Stm32Rom::checkImage(gantryImage(4096, 5)).isEmpty());  // linked at 0x08002000
        QVERIFY(Stm32Rom::checkImage(mainImage(4096)).isEmpty());
    }
};

QTEST_GUILESS_MAIN(TstFirmware)
#include "tst_firmware.moc"
