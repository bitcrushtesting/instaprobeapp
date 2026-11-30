// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#pragma once

#include <QObject>
#include <QPointF>
#include <QQmlEngine>
#include <QRectF>
#include <QUrl>
#include <QVariantList>

#include <array>

#include "apiserver.h"
#include "boardtransform.h"
#include "firmwareupdater.h"
#include "telemetry.h"
#include "headcamera.h"
#include "logmodel.h"
#include "machine.h"
#include "machinesettings.h"
#include "testpointmodel.h"
#include "updatechecker.h"
#include "testrunner.h"
#include "teststepmodel.h"

// Application root, available in QML as the `App` singleton.
//
// Owns the project (test points, test steps, board alignment) and wires the
// machine, cameras and test runner together.
class AppController : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(App)
    QML_SINGLETON

    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(MachineSettings *settings READ settings CONSTANT)
    Q_PROPERTY(Machine *machine READ machine CONSTANT)
    Q_PROPERTY(TestRunner *runner READ runner CONSTANT)
    Q_PROPERTY(TestPointModel *testPoints READ testPoints CONSTANT)
    Q_PROPERTY(TestStepModel *testSteps READ testSteps CONSTANT)
    Q_PROPERTY(LogModel *log READ log CONSTANT)
    Q_PROPERTY(ApiServer *api READ api CONSTANT)
    Q_PROPERTY(UpdateChecker *updates READ updates CONSTANT)
    Q_PROPERTY(Telemetry *telemetry READ telemetry CONSTANT)
    // false for --screenshot: no consent dialog, crash offer or update toast.
    Q_PROPERTY(bool startupPrompts READ startupPrompts WRITE setStartupPrompts NOTIFY startupPromptsChanged)
    Q_PROPERTY(FirmwareUpdater *updater READ updater CONSTANT)

    Q_PROPERTY(QString projectName READ projectName NOTIFY projectChanged)
    Q_PROPERTY(QUrl projectFile READ projectFile NOTIFY projectChanged)
    Q_PROPERTY(bool dirty READ dirty NOTIFY projectChanged)
    Q_PROPERTY(QString sourceFile READ sourceFile NOTIFY projectChanged)

    Q_PROPERTY(QRectF boardBounds READ boardBounds NOTIFY boardChanged)
    Q_PROPERTY(QVariantList boardPoints READ boardPoints NOTIFY boardChanged)
    Q_PROPERTY(QVariantList pointStatus READ pointStatus NOTIFY resultsChanged)
    Q_PROPERTY(int selectedPoint READ selectedPoint WRITE setSelectedPoint NOTIFY selectedPointChanged)

    Q_PROPERTY(double alignmentRotation READ alignmentRotation NOTIFY alignmentChanged)
    Q_PROPERTY(QPointF alignmentOffset READ alignmentOffset NOTIFY alignmentChanged)
    Q_PROPERTY(bool alignmentMirrored READ alignmentMirrored NOTIFY alignmentChanged)
    Q_PROPERTY(double alignmentRms READ alignmentRms NOTIFY alignmentChanged)
    Q_PROPERTY(bool aligned READ aligned NOTIFY alignmentChanged)
    Q_PROPERTY(QVariantList alignmentReferences READ alignmentReferences NOTIFY alignmentChanged)

    Q_PROPERTY(QVariantList videoInputs READ videoInputs NOTIFY videoInputsChanged)
    // "" = follow the system, otherwise a language code ("en", "de").
    Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY languageChanged)

   public:
    explicit AppController(QObject *parent = nullptr);
    ~AppController() override;

    QString version() const;
    MachineSettings *settings() const { return m_settings; }
    Machine *machine() const { return m_machine; }
    TestRunner *runner() const { return m_runner; }
    TestPointModel *testPoints() const { return m_points; }
    TestStepModel *testSteps() const { return m_steps; }
    LogModel *log() const { return m_log; }
    ApiServer *api() const { return m_api; }
    UpdateChecker *updates() const { return m_updates; }
    Telemetry *telemetry() const { return m_telemetry; }
    bool startupPrompts() const { return m_startupPrompts; }
    void setStartupPrompts(bool on)
    {
        if (on != m_startupPrompts) {
            m_startupPrompts = on;
            emit startupPromptsChanged();
        }
    }
    FirmwareUpdater *updater() const { return m_updater; }

    QString projectName() const { return m_projectName; }
    QUrl projectFile() const { return m_projectFile; }
    bool dirty() const { return m_dirty; }
    QString sourceFile() const { return m_sourceFile; }

    QRectF boardBounds() const;
    QVariantList boardPoints() const;
    QVariantList pointStatus() const;
    int selectedPoint() const { return m_selectedPoint; }
    void setSelectedPoint(int index);

    double alignmentRotation() const { return m_transform.rotationDeg(); }
    QPointF alignmentOffset() const { return m_transform.translation(); }
    bool alignmentMirrored() const { return m_transform.mirrored(); }
    double alignmentRms() const { return m_alignmentRms; }
    bool aligned() const { return m_aligned; }
    QVariantList alignmentReferences() const;
    QVariantList videoInputs() const;

    Q_INVOKABLE HeadCamera *camera(int head) const;

    QString language() const;
    void setLanguage(const QString &language);
    // Install the translators for the stored language. Called from main()
    // before any UI is created; setLanguage() re-installs them live.
    static void installTranslators(const QString &language);

    // Project
    Q_INVOKABLE void newProject();
    Q_INVOKABLE bool importBoard(const QUrl &file, const QString &referenceFilter, bool includeVias, bool csvInches,
                                 bool csvValueAsNet);
    Q_INVOKABLE bool openProject(const QUrl &file);
    Q_INVOKABLE bool saveProject(const QUrl &file);
    Q_INVOKABLE bool exportReport(const QUrl &file);
    Q_INVOKABLE void addTestPoint(const QString &reference, const QString &net, double x, double y, const QString &side);
    Q_INVOKABLE void clearTestPoints();

    // Tests
    Q_INVOKABLE void generateTests();
    Q_INVOKABLE void planTests();

    // Coordinates
    Q_INVOKABLE QPointF boardToMachine(double x, double y) const;
    Q_INVOKABLE QPointF machineToBoard(double x, double y) const;
    Q_INVOKABLE QPointF cameraCenter(int head) const;
    Q_INVOKABLE void moveCameraToPoint(int head, int point);
    Q_INVOKABLE void moveProbeToPoint(int head, int point);

    // Alignment: centre a head camera on a known test point and record it.
    Q_INVOKABLE void clearAlignment();
    Q_INVOKABLE bool addAlignmentReference(int point, int head, bool useDetection);
    Q_INVOKABLE void removeAlignmentReference(int index);
    Q_INVOKABLE bool computeAlignment();
    Q_INVOKABLE void resetNominalAlignment();
    // Two well separated points for the alignment wizard.
    Q_INVOKABLE QVariantList suggestAlignmentPoints() const;

    // Replace the project's test points (file import and the HTTP API).
    // Returns the number of generated tests.
    int loadTestPoints(instaprobe::TestPointList points, const QString &source, const QString &projectName,
                       const QString &origin);

    // Licence text from the resources: "LICENSE", "LGPL-3.0", "LGPL-2.1", "THIRD_PARTY_NOTICES".
    Q_INVOKABLE QString licenseText(const QString &name) const;

    Q_INVOKABLE void refreshVideoInputs();
    Q_INVOKABLE void logMessage(int level, const QString &text);

   signals:
    void startupPromptsChanged();
    void projectChanged();
    void boardChanged();
    void resultsChanged();
    void selectedPointChanged();
    void alignmentChanged();
    void videoInputsChanged();
    void languageChanged();
    void notify(int level, const QString &text);

   private:
    void setDirty(bool dirty = true);
    void setTransform(const instaprobe::BoardTransform &t, bool aligned, double rms);
    instaprobe::BoardTransform nominalTransform() const;
    void updateSimulation();
    void initSimTruth();
    void configureCameras();
    void autoSaveReport(const QString &verdict);
    bool writeReport(const QString &path) const;

    MachineSettings *m_settings;
    LogModel *m_log;
    Machine *m_machine;
    TestPointModel *m_points;
    TestStepModel *m_steps;
    TestRunner *m_runner;
    ApiServer *m_api;
    UpdateChecker *m_updates;
    Telemetry *m_telemetry = nullptr;
    bool m_startupPrompts = true;
    FirmwareUpdater *m_updater;
    std::array<HeadCamera *, instaprobe::kMaxHeads> m_cameras{};

    QString m_projectName;
    QUrl m_projectFile;
    QString m_sourceFile;
    bool m_dirty = false;
    int m_selectedPoint = -1;

    instaprobe::BoardTransform m_transform;
    bool m_aligned = false;
    double m_alignmentRms = 0;
    struct AlignmentRef {
        int point;
        QPointF machine;
    };
    QVector<AlignmentRef> m_alignmentRefs;

    // Simulator ground truth: the board's real placement.
    instaprobe::BoardTransform m_simTruth;
};
