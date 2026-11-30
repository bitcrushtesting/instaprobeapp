// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#pragma once

#include <QAbstractTableModel>
#include <QQmlEngine>

#include "testplan.h"

class TestStepModel : public QAbstractTableModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Use App.testSteps")
    Q_PROPERTY(int count READ count NOTIFY countChanged)

   public:
    enum Column { ColName, ColKind, ColHeads, ColMin, ColMax, ColMeasured, ColStatus, ColEnabled, ColumnCount };
    enum Role { StatusRole = Qt::UserRole + 1, EnabledRole, CheckableRole, EditableRole, AlignRightRole };

    using QAbstractTableModel::QAbstractTableModel;

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role) override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return int(m_steps.size()); }
    const instaprobe::TestStepList &steps() const { return m_steps; }
    const instaprobe::TestStep &step(int row) const { return m_steps[row]; }
    // Header texts after a language change.
    void retranslate() { emit headerDataChanged(Qt::Horizontal, 0, ColumnCount - 1); }
    void setSteps(const instaprobe::TestStepList &steps);
    void updateStep(int row, const instaprobe::TestStep &step);
    void resetResults();

    // Format a value with SI prefix, e.g. "4.70 kΩ"; infinity -> "OL".
    static QString formatValue(double value, const QString &unit);
    // Parse "4k7", "4.7k", "1M", "10m", "OL"/"inf" or plain numbers. Empty -> NaN.
    static bool parseValue(const QString &text, double *value);

   signals:
    void countChanged();
    void stepsChanged();

   private:
    instaprobe::TestStepList m_steps;
};
