// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#pragma once

#include <QAbstractTableModel>
#include <QQmlEngine>

#include "testpoint.h"

class TestPointModel : public QAbstractTableModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Use App.testPoints")
    Q_PROPERTY(int count READ count NOTIFY countChanged)

   public:
    enum Column { ColLabel, ColNet, ColX, ColY, ColSide, ColPad, ColEnabled, ColumnCount };
    // Role names match TestStepModel so both share the DataTable delegate.
    enum Role { EnabledRole = Qt::UserRole + 1, CheckableRole, AlignRightRole, EditableRole, StatusRole };

    using QAbstractTableModel::QAbstractTableModel;

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role) override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return int(m_points.size()); }
    const instaprobe::TestPointList &points() const { return m_points; }
    // Header texts after a language change.
    void retranslate() { emit headerDataChanged(Qt::Horizontal, 0, ColumnCount - 1); }
    void setPoints(const instaprobe::TestPointList &points);
    void append(const instaprobe::TestPoint &point);

    Q_INVOKABLE void setAllEnabled(bool enabled);
    Q_INVOKABLE int findLabel(const QString &label) const;

   signals:
    void countChanged();
    void pointsChanged();

   private:
    instaprobe::TestPointList m_points;
};
