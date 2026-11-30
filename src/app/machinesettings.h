// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QVariantMap>

#include "machineconfig.h"
#include "testplan.h"

// Persistent machine and test-generation settings.
//
// QML reads `config`/`plan` as plain maps (the JSON form of MachineConfig /
// PlanOptions) and writes them back in one go with apply(); this keeps the
// settings dialog free of per-field C++ properties.
class MachineSettings : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Use App.settings")

    Q_PROPERTY(QVariantMap config READ configMap NOTIFY changed)
    Q_PROPERTY(QVariantMap plan READ planMap NOTIFY changed)
    Q_PROPERTY(int headCount READ headCount NOTIFY changed)
    Q_PROPERTY(QStringList headNames READ headNames NOTIFY changed)
    Q_PROPERTY(double learnTolerance READ learnTolerance NOTIFY changed)
    Q_PROPERTY(QString lastPort READ lastPort WRITE setLastPort NOTIFY lastPortChanged)

   public:
    explicit MachineSettings(QObject *parent = nullptr);

    const instaprobe::MachineConfig &config() const { return m_config; }
    const instaprobe::PlanOptions &planOptions() const { return m_plan; }

    QVariantMap configMap() const;
    QVariantMap planMap() const;
    int headCount() const { return m_config.headCount; }
    QStringList headNames() const;
    double learnTolerance() const { return m_learnTolerance; }
    QString lastPort() const { return m_lastPort; }
    void setLastPort(const QString &port);

    Q_INVOKABLE void apply(const QVariantMap &config, const QVariantMap &plan, double learnTolerance);
    Q_INVOKABLE QVariantMap defaultConfig(int headCount) const;
    void setHeadCount(int count);
    void setConfig(const instaprobe::MachineConfig &config);

   signals:
    void changed();
    void lastPortChanged();

   private:
    void load();
    void save() const;

    instaprobe::MachineConfig m_config;
    instaprobe::PlanOptions m_plan;
    double m_learnTolerance = 10.0;
    QString m_lastPort;
};
