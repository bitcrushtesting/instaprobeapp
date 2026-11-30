// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QPointF>
#include <QQmlEngine>

#include <functional>
#include <memory>

#include "boardtransform.h"
#include "machine.h"

class HeadCamera;
class MachineSettings;
class TestPointModel;
class TestStepModel;

// Executes the planned test steps on the machine.
class TestRunner : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Use App.runner")
    Q_PROPERTY(bool running READ running NOTIFY stateChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY stateChanged)
    Q_PROPERTY(int mode READ mode WRITE setMode NOTIFY modeChanged)
    Q_PROPERTY(int currentStep READ currentStep NOTIFY progressChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(int passCount READ passCount NOTIFY progressChanged)
    Q_PROPERTY(int failCount READ failCount NOTIFY progressChanged)
    Q_PROPERTY(int errorCount READ errorCount NOTIFY progressChanged)
    Q_PROPERTY(int totalCount READ totalCount NOTIFY progressChanged)
    Q_PROPERTY(double elapsed READ elapsed NOTIFY progressChanged)
    Q_PROPERTY(QString verdict READ verdict NOTIFY stateChanged)
    Q_PROPERTY(QString serialNumber READ serialNumber WRITE setSerialNumber NOTIFY serialNumberChanged)

   public:
    enum Mode { Test = 0, Learn = 1 };
    Q_ENUM(Mode)

    struct Context {
        Machine *machine = nullptr;
        MachineSettings *settings = nullptr;
        TestPointModel *points = nullptr;
        TestStepModel *steps = nullptr;
        std::function<instaprobe::BoardTransform()> transform;
        std::function<HeadCamera *(int)> camera;
        std::function<void(int level, const QString &)> log;
    };

    explicit TestRunner(Context context, QObject *parent = nullptr);

    bool running() const { return m_running; }
    bool paused() const { return m_paused; }
    int mode() const { return m_mode; }
    void setMode(int mode);
    int currentStep() const { return m_index; }
    double progress() const;
    int passCount() const { return m_pass; }
    int failCount() const { return m_fail; }
    int errorCount() const { return m_error; }
    int totalCount() const { return m_total; }
    double elapsed() const;
    QString verdict() const { return m_verdict; }
    QString serialNumber() const { return m_serial; }
    void setSerialNumber(const QString &s);

    Q_INVOKABLE void start();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void resume();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void skip();
    Q_INVOKABLE void back();
    Q_INVOKABLE void runSingle(int row);

   signals:
    void stateChanged();
    void modeChanged();
    void progressChanged();
    void serialNumberChanged();
    void finished(const QString &verdict);

   private:
    using Done = Machine::Done;
    struct StepRun;

    void next();
    // Home unreferenced heads first, then continue with `then`.
    void homeThen(std::function<void()> then);
    void finish(const QString &verdict);
    void execute(int row, std::function<void()> done);
    void approach(const std::shared_ptr<StepRun> &run, int head, int point, int partner, Done done);
    void parkBlockers(int head, int partner, QPointF from, QPointF to, Done done);
    void raiseAll(Done done);
    int nextRunnable(int from) const;
    int previousRunnable(int from) const;
    void recount();
    void log(int level, const QString &text) const;

    Context m_ctx;
    bool m_running = false;
    bool m_paused = false;
    bool m_stopRequested = false;
    bool m_single = false;
    bool m_stepActive = false;
    int m_mode = Test;
    int m_index = -1;
    int m_pass = 0, m_fail = 0, m_error = 0, m_total = 0;
    QString m_verdict;
    QString m_serial;
    QElapsedTimer m_clock;
    qint64 m_elapsedMs = 0;
};
