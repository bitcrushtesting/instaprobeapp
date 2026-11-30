// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#include "logmodel.h"

static constexpr int kMaxEntries = 5000;

int LogModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_entries.size());
}

QVariant LogModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_entries.size())
        return {};
    const Entry &e = m_entries[index.row()];
    switch (role) {
    case Qt::DisplayRole:
    case TextRole:
        return e.text;
    case TimeRole:
        return e.time.toString(QStringLiteral("HH:mm:ss.zzz"));
    case LevelRole:
        return int(e.level);
    }
    return {};
}

QHash<int, QByteArray> LogModel::roleNames() const
{
    return {{TimeRole, "time"}, {LevelRole, "level"}, {TextRole, "text"}};
}

void LogModel::add(Level level, const QString &text)
{
    if (m_entries.size() >= kMaxEntries) {
        beginRemoveRows({}, 0, 0);
        m_entries.removeFirst();
        endRemoveRows();
    }
    beginInsertRows({}, int(m_entries.size()), int(m_entries.size()));
    m_entries.append({QDateTime::currentDateTime(), level, text});
    endInsertRows();
    emit added(level, text);
}

void LogModel::clear()
{
    beginResetModel();
    m_entries.clear();
    endResetModel();
}

QString LogModel::toText() const
{
    static const char *levels[] = {"INFO", "WARN", "ERROR"};
    QString out;
    for (const Entry &e : m_entries)
        out += QStringLiteral("%1 %2 %3\n")
                   .arg(e.time.toString(Qt::ISODateWithMs), QLatin1String(levels[e.level]), e.text);
    return out;
}
