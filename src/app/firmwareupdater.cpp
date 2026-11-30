// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#include "firmwareupdater.h"

#include <QElapsedTimer>
#include <QFile>
#include <QPointer>
#include <QSerialPort>
#include <QTimer>

#include <QFileInfo>

#include "logmodel.h"
#include "machine.h"
#include "machinelink.h"
#include "instaprobe_can.h"
#include "protocol.h"
#include "stm32rom.h"

using instaprobe::CanUpdater;
using instaprobe::Stm32Rom;

namespace {

// Blocking QSerialPort transport for Stm32Rom; lives in the worker thread.
class SerialRomIo : public instaprobe::Stm32RomIo
{
   public:
    explicit SerialRomIo(QSerialPort *port) : m_port(port) {}

    bool write(const QByteArray &data) override
    {
        if (m_port->write(data) != data.size())
            return false;
        return m_port->waitForBytesWritten(1000);
    }

    QByteArray read(int n, int timeoutMs) override
    {
        QElapsedTimer t;
        t.start();
        while (m_buf.size() < n) {
            const qint64 left = timeoutMs - t.elapsed();
            if (left <= 0 || !m_port->waitForReadyRead(int(left)))
                break;
            m_buf += m_port->readAll();
        }
        const QByteArray out = m_buf.left(n);
        m_buf.remove(0, out.size());
        return out;
    }

    void clearInput() override
    {
        m_port->clear(QSerialPort::Input);
        m_port->readAll();
        m_buf.clear();
    }

   private:
    QSerialPort *m_port;
    QByteArray m_buf;
};

constexpr int kRomBaud = 115200;

}  // namespace

FirmwareUpdater::FirmwareUpdater(Machine *machine, QObject *parent) : QObject(parent), m_machine(machine)
{
    // Requests go to whatever link the machine has at the time.
    m_can = new CanUpdater(
        [this](const QString &command, const QVariantMap &params, CanUpdater::Reply reply) {
            MachineLink *link = m_machine->link();
            if (!link) {
                QTimer::singleShot(0, this, [reply] { reply(false, QStringLiteral("not connected"), {}); });
                return;
            }
            link->request(command, params, [reply](const LinkReply &r) { reply(r.ok, r.message, r.data); }, 1000);
        },
        this);
    connect(m_can, &CanUpdater::progress, this, [this](qint64 done, qint64 total, const QString &stage) {
        setProgress(total > 0 ? double(done) / double(total) : 0, stage);
    });
    connect(m_can, &CanUpdater::finished, this, [this](bool ok, const QString &msg) {
        if (m_discovering) {  // the bootloader scan of a discovery failed: list what we have
            emit message(LogModel::Warning, tr("Could not listen for bootloaders: %1").arg(msg));
            setBusy(false);
            finishDiscovery();
            return;
        }
        finish(ok, msg);
    });
    connect(m_can, &CanUpdater::scanFinished, this, [this](const QList<CanUpdater::Bootloader> &found) {
        m_bootloaders.clear();
        for (const auto &b : found)
            m_bootloaders.append(QVariantMap{{QStringLiteral("uid"), QStringLiteral("0x%1").arg(b.uid, 8, 16, QChar('0'))},
                                             {QStringLiteral("version"), b.version},
                                             {QStringLiteral("appValid"), b.appValid}});
        emit bootloadersChanged();
        emit message(LogModel::Info, tr("%n bootloader(s) on the bus", nullptr, int(found.size())));
        setBusy(false);
        if (m_discovering)
            finishDiscovery();
    });
}

FirmwareUpdater::~FirmwareUpdater()
{
    m_cancel = true;
    if (m_worker) {
        m_worker->wait();
        delete m_worker;
    }
}

void FirmwareUpdater::setBusy(bool busy)
{
    if (busy == m_busy)
        return;
    m_busy = busy;
    emit busyChanged();
}

void FirmwareUpdater::setProgress(double p, const QString &stage)
{
    m_progress = p;
    m_stage = stage;
    emit progressChanged();
}

void FirmwareUpdater::finish(bool ok, const QString &msg)
{
    setProgress(ok ? 1.0 : m_progress, ok ? tr("done") : tr("failed"));
    emit message(ok ? LogModel::Info : LogModel::Error, ok ? msg : tr("Firmware update failed: %1").arg(msg));
    setBusy(false);
    emit finished(ok, msg);
}

QByteArray FirmwareUpdater::readFile(const QUrl &file, QString *error)
{
    QFile f(file.isLocalFile() ? file.toLocalFile() : file.toString());
    if (!f.open(QIODevice::ReadOnly)) {
        *error = tr("cannot open %1: %2").arg(f.fileName(), f.errorString());
        return {};
    }
    return f.readAll();
}

// ---- main controller ---------------------------------------------------------

void FirmwareUpdater::updateMain(const QUrl &file, const QString &portArg, bool inBootloader)
{
    if (m_busy)
        return;
    QString err;
    const QByteArray image = readFile(file, &err);
    if (err.isEmpty())
        err = Stm32Rom::checkImage(image);
    const QString port = portArg.isEmpty() ? m_machine->serialPort() : portArg;
    if (err.isEmpty() && port.isEmpty())
        err = tr("connect to the controller over a serial port first, or choose a port");
    if (!err.isEmpty()) {
        emit message(LogModel::Error, tr("Firmware update failed: %1").arg(err));
        emit finished(false, err);
        return;
    }
    setBusy(true);
    m_cancel = false;
    setProgress(0, tr("starting"));

    if (inBootloader) {
        if (m_machine->serialPort() == port)
            m_machine->disconnectLink();
        runRom(port, image, true);
        return;
    }
    MachineLink *link = m_machine->link();
    if (!link || m_machine->serialPort() != port) {
        finish(false, tr("not connected to %1; connect first or tick 'already in bootloader'").arg(port));
        return;
    }
    setProgress(0, tr("rebooting the controller into its bootloader"));
    link->request(QStringLiteral("sys.bootloader"), {}, [this, port, image](const LinkReply &r) {
        if (!r.ok) {
            finish(false, tr("controller refused sys.bootloader: %1").arg(r.message));
            return;
        }
        // Free the port for the worker; the ROM bootloader starts within ~100 ms.
        m_machine->disconnectLink();
        QTimer::singleShot(300, this, [this, port, image] { runRom(port, image, true); });
    });
}

void FirmwareUpdater::runRom(const QString &port, const QByteArray &image, bool reconnect)
{
    QPointer<FirmwareUpdater> self(this);
    m_worker = QThread::create([self, port, image, cancel = &m_cancel] {
        QSerialPort sp;
        sp.setPortName(port);
        sp.setBaudRate(kRomBaud);
        sp.setParity(QSerialPort::EvenParity);
        sp.setDataBits(QSerialPort::Data8);
        sp.setStopBits(QSerialPort::OneStop);
        QString err;
        if (!sp.open(QIODevice::ReadWrite)) {
            err = QStringLiteral("cannot open %1: %2").arg(port, sp.errorString());
        } else {
            SerialRomIo io(&sp);
            Stm32Rom rom(&io);
            err = rom.flash(
                image,
                [self](qint64 done, qint64 total, const QString &stage) {
                    QMetaObject::invokeMethod(
                        self, [self, done, total, stage] {
                            if (self)
                                self->setProgress(total > 0 ? double(done) / double(total) : 0, stage);
                        },
                        Qt::QueuedConnection);
                },
                cancel);
            sp.close();
        }
        QMetaObject::invokeMethod(
            self, [self, err] {
                if (self)
                    self->finish(err.isEmpty(), err.isEmpty() ? QStringLiteral("main controller updated") : err);
            },
            Qt::QueuedConnection);
    });
    connect(m_worker, &QThread::finished, this, [this, port, reconnect] {
        m_worker->deleteLater();
        m_worker = nullptr;
        if (reconnect) {
            // Give the new firmware time to start (hub attach, CAN, ...).
            QTimer::singleShot(1500, this, [this, port] { m_machine->connectSerial(port); });
        }
    });
    m_worker->start();
}

// ---- gantries ------------------------------------------------------------------

void FirmwareUpdater::updateGantry(const QUrl &file, int node, const QString &uidHex)
{
    if (m_busy)
        return;
    QString err;
    const QByteArray image = readFile(file, &err);
    bool ok = true;
    const quint32 uid = uidHex.trimmed().isEmpty() ? 0 : uidHex.trimmed().toUInt(&ok, 16);
    if (err.isEmpty() && !ok)
        err = tr("invalid UID '%1'").arg(uidHex);
    if (err.isEmpty() && !m_machine->link())
        err = tr("connect to the controller first");
    if (!err.isEmpty()) {
        emit message(LogModel::Error, tr("Firmware update failed: %1").arg(err));
        emit finished(false, err);
        return;
    }
    setBusy(true);
    setProgress(0, tr("starting"));
    m_can->start(image, node >= 1 ? node : -1, uid);
    if (!m_can->running())
        setBusy(false);  // rejected (finished() already emitted)
}

void FirmwareUpdater::scanBootloaders()
{
    if (m_busy || !m_machine->link())
        return;
    setBusy(true);
    setProgress(0, tr("listening for gantry bootloaders"));
    m_can->scan(2000);
}

void FirmwareUpdater::cancel()
{
    m_cancel = true;  // main controller: checked between pages
    if (m_can->running())
        m_can->cancel();
}

// ---- discovery -------------------------------------------------------------------

namespace {

const char *const kGantryPositions[] = {"TOP_1", "TOP_2", "BOT_1", "BOT_2"};

QVariantMap device(const QString &kind, int node, const QString &title, const QString &detail, bool updatable,
                   const QString &uid = {})
{
    return {{QStringLiteral("key"), kind + QLatin1Char(':') + (uid.isEmpty() ? QString::number(node) : uid)},
            {QStringLiteral("kind"), kind},
            {QStringLiteral("node"), node},
            {QStringLiteral("uid"), uid},
            {QStringLiteral("title"), title},
            {QStringLiteral("detail"), detail},
            {QStringLiteral("image"), FirmwareUpdater::expectedImage(kind)},
            {QStringLiteral("updatable"), updatable}};
}

}  // namespace

QString FirmwareUpdater::expectedImage(const QString &kind)
{
    if (kind == QLatin1String("main"))
        return QStringLiteral("instaprobe_main.bin");
    if (kind == QLatin1String("gantry"))
        return QStringLiteral("instaprobe_gantry.bin");
    if (kind == QLatin1String("reference"))
        return QStringLiteral("instaprobe_reference.bin");
    if (kind == QLatin1String("probe"))
        return QStringLiteral("instaprobe_probe.bin");
    return {};  // a bootloader does not say which board it is on
}

QString FirmwareUpdater::imageMismatch(const QString &kind, const QString &fileName)
{
    // Only refuse names that clearly belong to another board; renamed or
    // versioned files ("gantry-1.3.bin") are accepted.
    static const QStringList kinds{QStringLiteral("main"), QStringLiteral("gantry"), QStringLiteral("reference"),
                                   QStringLiteral("probe")};
    const QString name = QFileInfo(fileName).fileName().toLower();
    for (const QString &other : kinds) {
        if (other == kind)
            continue;
        if (!name.contains(QStringLiteral("instaprobe_") + other))
            continue;
        // A node in its bootloader may be a gantry or a reference board.
        if (kind == QLatin1String("bootloader") && other != QLatin1String("main"))
            continue;
        if (name.endsWith(QLatin1String("_bl.bin")))
            return tr("%1 is a bootloader image; it is flashed over SWD, not by the app").arg(QFileInfo(fileName).fileName());
        return tr("%1 is firmware for a different board (%2)").arg(QFileInfo(fileName).fileName(), other);
    }
    if (name.endsWith(QLatin1String("_bl.bin")))
        return tr("%1 is a bootloader image; it is flashed over SWD, not by the app").arg(QFileInfo(fileName).fileName());
    return {};
}

void FirmwareUpdater::discover()
{
    if (m_busy)
        return;
    ++m_discoverGeneration;
    m_devices.clear();
    MachineLink *link = m_machine->link();
    if (!link) {
        // Recovery only: a controller held in its ROM bootloader has no link.
        m_devices.append(device(QStringLiteral("main"), 0, tr("Main controller"),
                                tr("Not connected: only a recovery update through the ROM bootloader is possible"), true));
        m_discovering = false;
        emit devicesChanged();
        return;
    }
    QStringList mainDetail{m_machine->firmware()};
    if (!m_machine->boardSerial().isEmpty())
        mainDetail << tr("serial %1, rev %2").arg(m_machine->boardSerial(), m_machine->hardwareRevision());
    if (!m_machine->serialPort().isEmpty())
        mainDetail << m_machine->serialPort();
    m_devices.append(device(QStringLiteral("main"), 0, tr("Main controller"), mainDetail.join(QStringLiteral(" · ")), true));
    m_discovering = true;
    emit devicesChanged();

    // Current firmware lists its CAN nodes (sys.nodes); older firmware only
    // reports gantries and reference boards.
    const int gen = m_discoverGeneration;
    m_machine->queryNodes([this, gen](bool ok, const QVariantList &nodes, const QString &) {
        if (gen != m_discoverGeneration)
            return;
        if (!ok) {
            discoverStep(0);
            return;
        }
        for (const QVariant &v : nodes) {
            const QVariantMap n = v.toMap();
            const int node = n.value(QStringLiteral("node")).toInt();
            const QString type = n.value(QStringLiteral("type")).toString();
            const bool alive = n.value(QStringLiteral("alive")).toBool();
            QString detail = tr("CAN node %1 · firmware %2").arg(node).arg(n.value(QStringLiteral("firmware")).toString());
            if (!alive)
                detail += QStringLiteral(" · ") + tr("not responding");
            if (type == QLatin1String("gantry") && node >= 1 && node <= 4)
                m_devices.append(device(QStringLiteral("gantry"), node,
                                        tr("Gantry %1 (%2)").arg(node).arg(QLatin1String(kGantryPositions[node - 1])),
                                        detail, alive));
            else if (type == QLatin1String("probe") && node >= 5 && node <= 8)
                m_devices.append(device(QStringLiteral("probe"), node, tr("Probe head %1").arg(node - 4), detail, alive));
            else if (type == QLatin1String("measure"))
                m_devices.append(device(QStringLiteral("reference"), node,
                                        tr("Reference board %1").arg(node - int(IPCAN_NODE_MEAS(0)) + 1), detail, alive));
        }
        emit devicesChanged();
        discoverStep(2);
    });
}

void FirmwareUpdater::discoverStep(int step)
{
    MachineLink *link = m_machine->link();
    if (!link) {
        finishDiscovery();
        return;
    }
    const int gen = m_discoverGeneration;
    if (step == 0) {
        link->request(protocol::kGantryInfo, {}, [this, gen](const LinkReply &r) {
            if (gen != m_discoverGeneration)
                return;
            if (r.ok) {
                const QStringList present =
                    r.data.value(protocol::kPresent).toString().split(QLatin1Char(','), Qt::SkipEmptyParts);
                for (const QString &g : present) {
                    const int n = g.trimmed().toInt();
                    if (n < 1 || n > 4)
                        continue;
                    m_devices.append(device(QStringLiteral("gantry"), IPCAN_NODE_GANTRY(n - 1),
                                            tr("Gantry %1 (%2)").arg(n).arg(QLatin1String(kGantryPositions[n - 1])),
                                            tr("CAN node %1").arg(IPCAN_NODE_GANTRY(n - 1)), true));
                }
                for (const QString &g : present) {
                    const int n = g.trimmed().toInt();
                    if (n < 1 || n > 4)
                        continue;
                    m_devices.append(device(QStringLiteral("probe"), IPCAN_NODE_PROBE(n - 1), tr("Probe head %1").arg(n),
                                            tr("CAN node %1 · older controller firmware: update the main controller first, or flash over SWD")
                                                .arg(IPCAN_NODE_PROBE(n - 1)),
                                            false));
                }
            } else {
                emit message(LogModel::Warning, tr("gantry.info failed: %1").arg(r.message));
            }
            emit devicesChanged();
            discoverStep(1);
        });
        return;
    }
    if (step == 1) {
        link->request(protocol::kMeasInfo, {}, [this, gen](const LinkReply &r) {
            if (gen != m_discoverGeneration)
                return;
            if (r.ok) {
                // "9:1,2;10:3,4"
                for (const QString &entry : r.data.value(QStringLiteral("boards")).toString().split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
                    const int node = entry.section(QLatin1Char(':'), 0, 0).trimmed().toInt();
                    const QString gantries = entry.section(QLatin1Char(':'), 1).replace(QLatin1Char(','), QLatin1Char('+'));
                    if (node < int(IPCAN_NODE_MEAS(0)) || node >= int(IPCAN_NODE_MEAS(IPCAN_MAX_MEAS)))
                        continue;
                    m_devices.append(device(QStringLiteral("reference"), node,
                                            tr("Reference board %1").arg(node - int(IPCAN_NODE_MEAS(0)) + 1),
                                            tr("CAN node %1 · gantries %2").arg(node).arg(gantries), true));
                }
            } else {
                emit message(LogModel::Warning, tr("meas.info failed: %1").arg(r.message));
            }
            emit devicesChanged();
            discoverStep(2);
        });
        return;
    }
    // Nodes waiting in their bootloader (no valid firmware, or caught after
    // power-up). The simulator has no CAN bus.
    if (m_machine->simulated()) {
        finishDiscovery();
        return;
    }
    setBusy(true);
    setProgress(0, tr("listening for bootloaders"));
    m_can->scan(1500);
}

void FirmwareUpdater::finishDiscovery()
{
    for (const QVariant &v : std::as_const(m_bootloaders)) {
        const QVariantMap b = v.toMap();
        const QString uid = b.value(QStringLiteral("uid")).toString();
        m_devices.append(device(QStringLiteral("bootloader"), 0, tr("Board in bootloader %1").arg(uid),
                                tr("bootloader v%1 · %2 · gantry, probe head or reference board")
                                    .arg(b.value(QStringLiteral("version")).toInt())
                                    .arg(b.value(QStringLiteral("appValid")).toBool() ? tr("firmware valid") : tr("no firmware")),
                                true, uid));
    }
    m_discovering = false;
    emit devicesChanged();
    emit message(LogModel::Info, tr("%n board(s) found", nullptr, int(m_devices.size())));
}

void FirmwareUpdater::updateDevice(const QVariantMap &dev, const QUrl &file, const QString &port, bool inBootloader)
{
    if (m_busy)
        return;
    const QString kind = dev.value(QStringLiteral("kind")).toString();
    QString err;
    if (!dev.value(QStringLiteral("updatable")).toBool())
        err = tr("%1 cannot be updated by the app").arg(dev.value(QStringLiteral("title")).toString());
    if (err.isEmpty())
        err = imageMismatch(kind, file.isLocalFile() ? file.toLocalFile() : file.toString());
    if (!err.isEmpty()) {
        emit message(LogModel::Error, tr("Firmware update failed: %1").arg(err));
        emit finished(false, err);
        return;
    }
    if (kind == QLatin1String("main")) {
        updateMain(file, port, inBootloader);
        return;
    }
    // Running gantry / reference board: rebooted into the bootloader by node id.
    // Bootloader entry: selected by UID.
    const bool waiting = kind == QLatin1String("bootloader");
    updateGantry(file, waiting ? 0 : dev.value(QStringLiteral("node")).toInt(),
                 waiting ? dev.value(QStringLiteral("uid")).toString() : QString());
}
