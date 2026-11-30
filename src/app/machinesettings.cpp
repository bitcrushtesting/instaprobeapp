// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#include "machinesettings.h"

#include <QJsonDocument>
#include <QSettings>

#include <algorithm>

using namespace instaprobe;

static QJsonObject planToJson(const PlanOptions &p)
{
    return {{QStringLiteral("continuity"), p.continuity},
            {QStringLiteral("isolation"), p.isolation},
            {QStringLiteral("referenceTests"), p.referenceTests},
            {QStringLiteral("continuityMaxOhm"), p.continuityMaxOhm},
            {QStringLiteral("isolationMinOhm"), p.isolationMinOhm},
            {QStringLiteral("isolationNeighbours"), p.isolationNeighbours}};
}

static PlanOptions planFromJson(const QJsonObject &o)
{
    PlanOptions p;
    p.continuity = o.value(QStringLiteral("continuity")).toBool(p.continuity);
    p.isolation = o.value(QStringLiteral("isolation")).toBool(p.isolation);
    p.referenceTests = o.value(QStringLiteral("referenceTests")).toBool(p.referenceTests);
    p.continuityMaxOhm = o.value(QStringLiteral("continuityMaxOhm")).toDouble(p.continuityMaxOhm);
    p.isolationMinOhm = o.value(QStringLiteral("isolationMinOhm")).toDouble(p.isolationMinOhm);
    p.isolationNeighbours = o.value(QStringLiteral("isolationNeighbours")).toInt(p.isolationNeighbours);
    return p;
}

MachineSettings::MachineSettings(QObject *parent) : QObject(parent), m_config(MachineConfig::defaults(2))
{
    load();
}

void MachineSettings::load()
{
    QSettings s;
    const QByteArray cfg = s.value(QStringLiteral("machine/config")).toByteArray();
    if (!cfg.isEmpty())
        m_config = MachineConfig::fromJson(QJsonDocument::fromJson(cfg).object());
    const QByteArray plan = s.value(QStringLiteral("machine/plan")).toByteArray();
    if (!plan.isEmpty())
        m_plan = planFromJson(QJsonDocument::fromJson(plan).object());
    m_learnTolerance = s.value(QStringLiteral("machine/learnTolerance"), m_learnTolerance).toDouble();
    m_lastPort = s.value(QStringLiteral("machine/lastPort")).toString();
}

void MachineSettings::save() const
{
    QSettings s;
    s.setValue(QStringLiteral("machine/config"), QJsonDocument(m_config.toJson()).toJson(QJsonDocument::Compact));
    s.setValue(QStringLiteral("machine/plan"), QJsonDocument(planToJson(m_plan)).toJson(QJsonDocument::Compact));
    s.setValue(QStringLiteral("machine/learnTolerance"), m_learnTolerance);
    s.setValue(QStringLiteral("machine/lastPort"), m_lastPort);
}

QVariantMap MachineSettings::configMap() const
{
    return m_config.toJson().toVariantMap();
}

QVariantMap MachineSettings::planMap() const
{
    return planToJson(m_plan).toVariantMap();
}

QStringList MachineSettings::headNames() const
{
    QStringList n;
    for (int i = 0; i < m_config.headCount; ++i)
        n << m_config.heads[i].name;
    return n;
}

void MachineSettings::setLastPort(const QString &port)
{
    if (port == m_lastPort)
        return;
    m_lastPort = port;
    save();
    emit lastPortChanged();
}

void MachineSettings::apply(const QVariantMap &config, const QVariantMap &plan, double learnTolerance)
{
    m_config = MachineConfig::fromJson(QJsonObject::fromVariantMap(config));
    m_plan = planFromJson(QJsonObject::fromVariantMap(plan));
    m_learnTolerance = std::clamp(learnTolerance, 0.1, 100.0);
    save();
    emit changed();
}

QVariantMap MachineSettings::defaultConfig(int headCount) const
{
    return MachineConfig::defaults(headCount).toJson().toVariantMap();
}

void MachineSettings::setHeadCount(int count)
{
    count = std::clamp(count, 1, kMaxHeads);
    if (count == m_config.headCount)
        return;
    m_config.headCount = count;
    save();
    emit changed();
}

void MachineSettings::setConfig(const MachineConfig &config)
{
    m_config = config;
    save();
    emit changed();
}
