// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#include "headcamera.h"

#include <QCameraDevice>
#include <QCoreApplication>
#include <QMediaDevices>
#include <QPermissions>
#include <QUrl>

using namespace instaprobe;

static constexpr int kSimFps = 15;
static constexpr int kFreshFrameTimeoutMs = 1500;

HeadCamera::HeadCamera(int head, QObject *parent) : QObject(parent), m_head(head)
{
    m_session.setVideoSink(&m_captureSink);
    connect(&m_captureSink, &QVideoSink::videoFrameChanged, this, &HeadCamera::onFrame);

    m_simTimer.setInterval(1000 / kSimFps);
    connect(&m_simTimer, &QTimer::timeout, this, [this] {
        if (!m_source)
            return;
        m_lastImage = m_source(m_head);
        ++m_frameCount;
        emit frameCountChanged();
        if (m_sink)
            m_sink->setVideoFrame(QVideoFrame(m_lastImage));
    });
}

HeadCamera::~HeadCamera()
{
    stopCamera();
}

void HeadCamera::setVideoSink(QVideoSink *sink)
{
    if (sink == m_sink)
        return;
    m_sink = sink;
    emit videoSinkChanged();
}

void HeadCamera::setActive(bool active)
{
    if (active == m_active)
        return;
    m_active = active;
    if (m_source) {
        if (active)
            m_simTimer.start();
        else
            m_simTimer.stop();
    } else if (active) {
        startCamera();
    } else {
        stopCamera();
    }
    emit activeChanged();
}

void HeadCamera::setCalibration(double mmPerPixel, double rotationDeg)
{
    m_mmPerPixel = mmPerPixel > 0 ? mmPerPixel : 0.02;
    m_rotationDeg = rotationDeg;
}

void HeadCamera::useDevice(const QByteArray &deviceId)
{
    m_source = nullptr;
    m_simTimer.stop();
    if (deviceId == m_deviceId && m_camera)
        return;
    m_deviceId = deviceId;
    stopCamera();
    if (m_active)
        startCamera();
    emit sourceChanged();
}

void HeadCamera::useSimulation(FrameSource source)
{
    stopCamera();
    m_deviceId.clear();
    m_source = std::move(source);
    m_deviceName = tr("Simulated camera");
    m_error.clear();
    if (m_active && m_source)
        m_simTimer.start();
    emit sourceChanged();
}

void HeadCamera::startCamera()
{
    if (m_source || m_camera)
        return;
    m_error.clear();
    if (m_deviceId.isEmpty()) {
        m_deviceName = tr("No camera assigned");
        emit sourceChanged();
        return;
    }

#if QT_CONFIG(permissions)
    QCameraPermission permission;
    switch (qApp->checkPermission(permission)) {
    case Qt::PermissionStatus::Undetermined:
        qApp->requestPermission(permission, this, [this] { startCamera(); });
        return;
    case Qt::PermissionStatus::Denied:
        m_error = tr("Camera access denied");
        emit sourceChanged();
        return;
    case Qt::PermissionStatus::Granted:
        break;
    }
#endif

    QCameraDevice device;
    for (const QCameraDevice &d : QMediaDevices::videoInputs())
        if (d.id() == m_deviceId)
            device = d;
    if (device.isNull()) {
        m_deviceName = tr("Camera not found");
        m_error = tr("Configured camera is not connected");
        emit sourceChanged();
        return;
    }
    m_deviceName = device.description();
    m_camera = std::make_unique<QCamera>(device);
    connect(m_camera.get(), &QCamera::errorOccurred, this, [this](QCamera::Error, const QString &s) {
        m_error = s;
        emit sourceChanged();
    });
    m_session.setCamera(m_camera.get());
    m_camera->start();
    emit sourceChanged();
}

void HeadCamera::stopCamera()
{
    if (!m_camera)
        return;
    m_camera->stop();
    m_session.setCamera(nullptr);
    m_camera.reset();
}

void HeadCamera::onFrame(const QVideoFrame &frame)
{
    m_lastFrame = frame;
    ++m_frameCount;
    emit frameCountChanged();
    if (m_sink)
        m_sink->setVideoFrame(frame);
}

QImage HeadCamera::latestImage() const
{
    if (m_source)
        return m_lastImage;
    if (!m_lastFrame.isValid())
        return {};
    return m_lastFrame.toImage();
}

QPointF HeadCamera::detectionCenter() const
{
    if (!m_detection.found || m_detectionFrameSize.isEmpty())
        return {0.5, 0.5};
    return {m_detection.centerPx.x() / m_detectionFrameSize.width(),
            m_detection.centerPx.y() / m_detectionFrameSize.height()};
}

double HeadCamera::detectionDiameter() const
{
    if (!m_detection.found || m_detectionFrameSize.isEmpty())
        return 0;
    return m_detection.diameterPx / m_detectionFrameSize.width();
}

void HeadCamera::runDetection(DetectDone done)
{
    const QImage img = latestImage();
    PadFinder::Options opt;
    if (m_expectedPadMm > 0)
        opt.expectedDiameterPx = m_expectedPadMm / m_mmPerPixel;
    m_detection = PadFinder::find(img, opt);
    m_detectionFrameSize = img.size();
    m_offsetMm = {};
    if (m_detection.found) {
        const QPointF centre(img.width() / 2.0, img.height() / 2.0);
        m_offsetMm = pixelOffsetToMachine(m_detection.centerPx - centre, m_mmPerPixel, m_rotationDeg);
    }
    emit detectionChanged();
    if (done)
        done(m_detection.found, m_offsetMm);
}

void HeadCamera::detect()
{
    runDetection(nullptr);
}

void HeadCamera::detectAfter(int settleMs, DetectDone done)
{
    QPointer<HeadCamera> self(this);
    QTimer::singleShot(settleMs, this, [self, done] {
        if (!self)
            return;
        // Wait for a frame captured after the settle time.
        const quint64 start = self->m_frameCount;
        // The timer owns the frame connection's lifetime: deleting it on
        // completion drops every lambda below.
        auto *timer = new QTimer(self);
        timer->setSingleShot(true);
        auto finish = [self, done, timer](bool fresh) {
            if (timer->property("done").toBool())
                return;
            timer->setProperty("done", true);
            timer->deleteLater();
            if (!fresh && self->latestImage().isNull()) {
                done(false, {});
                return;
            }
            self->runDetection(done);
        };
        connect(self, &HeadCamera::frameCountChanged, timer, [self, start, finish] {
            if (self->m_frameCount > start + 1)  // skip a frame possibly exposed during motion
                finish(true);
        });
        connect(timer, &QTimer::timeout, timer, [finish] { finish(false); });
        timer->start(kFreshFrameTimeoutMs);
    });
}

bool HeadCamera::saveSnapshot(const QUrl &file)
{
    const QImage img = latestImage();
    return !img.isNull() && img.save(file.isLocalFile() ? file.toLocalFile() : file.toString());
}
