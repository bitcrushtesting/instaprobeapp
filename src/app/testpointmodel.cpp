// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#include "testpointmodel.h"

using namespace instaprobe;

int TestPointModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_points.size());
}

int TestPointModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant TestPointModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_points.size())
        return {};
    const TestPoint &p = m_points[index.row()];
    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case ColLabel:
            return p.label;
        case ColNet:
            return p.net;
        case ColX:
            return QString::number(p.position.x(), 'f', 3);
        case ColY:
            return QString::number(p.position.y(), 'f', 3);
        case ColSide:
            return boardSideToString(p.side);
        case ColPad:
            return QString::number(p.padSize, 'f', 2);
        case ColEnabled:
            return p.enabled;
        }
        break;
    case EnabledRole:
        return p.enabled;
    case CheckableRole:
        return index.column() == ColEnabled;
    case AlignRightRole:
        return index.column() == ColX || index.column() == ColY || index.column() == ColPad;
    case EditableRole:
        return false;
    case StatusRole:
        return QString();
    }
    return {};
}

bool TestPointModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (!index.isValid() || index.column() != ColEnabled || role != Qt::EditRole)
        return false;
    TestPoint &p = m_points[index.row()];
    if (p.enabled == value.toBool())
        return false;
    p.enabled = value.toBool();
    emit dataChanged(this->index(index.row(), 0), this->index(index.row(), ColumnCount - 1));
    emit pointsChanged();
    return true;
}

QVariant TestPointModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (role != Qt::DisplayRole)
        return {};
    if (orientation == Qt::Vertical)
        return section + 1;
    static const char *names[] = {QT_TR_NOOP("Point"), QT_TR_NOOP("Net"),  QT_TR_NOOP("X [mm]"), QT_TR_NOOP("Y [mm]"),
                                  QT_TR_NOOP("Side"),  QT_TR_NOOP("Pad"),  QT_TR_NOOP("Test")};
    return section >= 0 && section < ColumnCount ? tr(names[section]) : QVariant();
}

Qt::ItemFlags TestPointModel::flags(const QModelIndex &index) const
{
    Qt::ItemFlags f = QAbstractTableModel::flags(index);
    if (index.column() == ColEnabled)
        f |= Qt::ItemIsEditable;
    return f;
}

QHash<int, QByteArray> TestPointModel::roleNames() const
{
    QHash<int, QByteArray> r = QAbstractTableModel::roleNames();
    r[EnabledRole] = "rowEnabled";
    r[CheckableRole] = "checkable";
    r[AlignRightRole] = "alignRight";
    r[EditableRole] = "editable";
    r[StatusRole] = "status";
    return r;
}

void TestPointModel::setPoints(const TestPointList &points)
{
    beginResetModel();
    m_points = points;
    endResetModel();
    emit countChanged();
    emit pointsChanged();
}

void TestPointModel::append(const TestPoint &point)
{
    beginInsertRows({}, int(m_points.size()), int(m_points.size()));
    m_points.append(point);
    assignLabels(m_points);
    endInsertRows();
    emit countChanged();
    emit pointsChanged();
}

void TestPointModel::setAllEnabled(bool enabled)
{
    for (TestPoint &p : m_points)
        p.enabled = enabled;
    if (!m_points.isEmpty())
        emit dataChanged(index(0, 0), index(int(m_points.size()) - 1, ColumnCount - 1));
    emit pointsChanged();
}

int TestPointModel::findLabel(const QString &label) const
{
    for (int i = 0; i < m_points.size(); ++i)
        if (m_points[i].label.compare(label, Qt::CaseInsensitive) == 0)
            return i;
    return -1;
}
