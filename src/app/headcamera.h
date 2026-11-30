// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#pragma once

#include <QCamera>
#include <QImage>
#include <QMediaCaptureSession>
#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QQmlEngine>
#include <QTimer>
#include <QVideoFrame>
#include <QVideoSink>

#include <functional>
#include <memory>

#include "padfinder.h"

// The camera of one test head.
//
// The QML VideoOutput hands its videoSink to this object; frames come either
// from a real QCamera or, in simulation, from a renderer. The latest frame is
// kept for pad detection.
class HeadCamera : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Use App.camera(i)")
    Q_PROPERTY(int head READ head CONSTANT)
    Q_PROPERTY(QVideoSink *videoSink READ videoSink WRITE setVideoSink NOTIFY videoSinkChanged)
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(bool simulated READ simulated NOTIFY sourceChanged)
    Q_PROPERTY(QString deviceName READ deviceName NOTIFY sourceChanged)
    Q_PROPERTY(QString errorString READ errorString NOTIFY sourceChanged)
    // Last detection, for the overlay. Centre is normalised to 0..1.
    Q_PROPERTY(bool detectionFound READ detectionFound NOTIFY detectionChanged)
    Q_PROPERTY(QPointF detectionCenter READ detectionCenter NOTIFY detectionChanged)
    Q_PROPERTY(double detectionDiameter READ detectionDiameter NOTIFY detectionChanged)
    Q_PROPERTY(QPointF detectionOffsetMm READ detectionOffsetMm NOTIFY detectionChanged)

   public:
    using FrameSource = std::function<QImage(int head)>;
    using DetectDone = std::function<void(bool found, QPointF offsetMm)>;

    explicit HeadCamera(int head, QObject *parent = nullptr);
    ~HeadCamera() override;

    int head() const { return m_head; }
    QVideoSink *videoSink() const { return m_sink; }
    void setVideoSink(QVideoSink *sink);
    bool active() const { return m_active; }
    void setActive(bool active);
    bool simulated() const { return bool(m_source); }
    QString deviceName() const { return m_deviceName; }
    QString errorString() const { return m_error; }

    bool detectionFound() const { return m_detection.found; }
    QPointF detectionCenter() const;
    double detectionDiameter() const;
    QPointF detectionOffsetMm() const { return m_offsetMm; }

    // Calibration, from the head configuration.
    void setCalibration(double mmPerPixel, double rotationDeg);
    // Expected pad diameter for the next detection (mm, 0 = any).
    void setExpectedPadSize(double mm) { m_expectedPadMm = mm; }

    // Use a physical camera (QCameraDevice id) or a simulated frame source.
    void useDevice(const QByteArray &deviceId);
    void useSimulation(FrameSource source);

    // Wait `settleMs`, then for a fresh frame, then detect the pad nearest
    // the image centre. Reports the pad position relative to the camera
    // centre in machine mm.
    void detectAfter(int settleMs, DetectDone done);
    Q_INVOKABLE void detect();
    Q_INVOKABLE bool saveSnapshot(const QUrl &file);

   signals:
    void videoSinkChanged();
    void activeChanged();
    void sourceChanged();
    void detectionChanged();
    void frameCountChanged();

   private:
    void startCamera();
    void stopCamera();
    void onFrame(const QVideoFrame &frame);
    void runDetection(DetectDone done);
    QImage latestImage() const;

    int m_head;
    QPointer<QVideoSink> m_sink;
    bool m_active = true;
    QString m_deviceName;
    QString m_error;
    QByteArray m_deviceId;

    std::unique_ptr<QCamera> m_camera;
    QMediaCaptureSession m_session;
    QVideoSink m_captureSink;  // receives camera frames, forwarded to m_sink
    QVideoFrame m_lastFrame;
    QImage m_lastImage;  // simulation frames
    quint64 m_frameCount = 0;

    FrameSource m_source;
    QTimer m_simTimer;

    double m_mmPerPixel = 0.02;
    double m_rotationDeg = 0;
    double m_expectedPadMm = 0;
    instaprobe::PadDetection m_detection;
    QSize m_detectionFrameSize;
    QPointF m_offsetMm;
};
