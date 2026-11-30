// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#pragma once

#include <QAbstractListModel>
#include <QDateTime>
#include <QQmlEngine>

class LogModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Use App.log")

   public:
    enum Level { Info = 0, Warning, Error };
    Q_ENUM(Level)
    enum Role { TimeRole = Qt::UserRole + 1, LevelRole, TextRole };

    using QAbstractListModel::QAbstractListModel;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void add(Level level, const QString &text);
    Q_INVOKABLE void clear();
    Q_INVOKABLE QString toText() const;

   signals:
    void added(int level, const QString &text);

   private:
    struct Entry {
        QDateTime time;
        Level level;
        QString text;
    };
    QVector<Entry> m_entries;
};
