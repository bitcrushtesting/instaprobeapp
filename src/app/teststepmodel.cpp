// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#include "teststepmodel.h"

#include <QRegularExpression>

#include <cmath>

using namespace instaprobe;

int TestStepModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_steps.size());
}

int TestStepModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QString TestStepModel::formatValue(double v, const QString &unit)
{
    if (std::isnan(v))
        return QString();
    if (std::isinf(v))
        return v > 0 ? QStringLiteral("OL") : QStringLiteral("-OL");
    static const struct {
        double f;
        const char *p;
    } prefixes[] = {{1e9, "G"}, {1e6, "M"}, {1e3, "k"}, {1, ""}, {1e-3, "m"}, {1e-6, "µ"}};
    const double a = std::abs(v);
    for (const auto &p : prefixes) {
        if (a >= p.f || p.f == 1e-6)
            return QStringLiteral("%1 %2%3").arg(v / p.f, 0, 'g', 3).arg(QString::fromUtf8(p.p), unit);
    }
    return QStringLiteral("%1 %2").arg(v, 0, 'g', 3).arg(unit);
}

bool TestStepModel::parseValue(const QString &text, double *value)
{
    const QString t = text.trimmed().remove(QStringLiteral("Ω")).remove(QStringLiteral("ohm")).remove(QLatin1Char('V'));
    if (t.isEmpty()) {
        *value = std::nan("");
        return true;
    }
    if (t.compare(QLatin1String("OL"), Qt::CaseInsensitive) == 0 ||
        t.compare(QLatin1String("inf"), Qt::CaseInsensitive) == 0) {
        *value = std::numeric_limits<double>::infinity();
        return true;
    }
    // "4k7" -> 4.7k
    static const QRegularExpression re(QStringLiteral("^\\s*([-+]?\\d*(?:\\.\\d*)?)\\s*([GMkKmuµ]?)(\\d*)\\s*$"));
    const auto m = re.match(t);
    if (!m.hasMatch() || (m.captured(1).isEmpty() && m.captured(3).isEmpty()))
        return false;
    QString num = m.captured(1);
    if (!m.captured(3).isEmpty()) {
        if (num.contains(QLatin1Char('.')))
            return false;
        num += QLatin1Char('.') + m.captured(3);
    }
    bool ok = false;
    double v = num.toDouble(&ok);
    if (!ok)
        return false;
    const QString p = m.captured(2);
    if (p == QLatin1String("G"))
        v *= 1e9;
    else if (p == QLatin1String("M"))
        v *= 1e6;
    else if (p == QLatin1String("k") || p == QLatin1String("K"))
        v *= 1e3;
    else if (p == QLatin1String("m"))
        v *= 1e-3;
    else if (p == QLatin1String("u") || p == QStringLiteral("µ"))
        v *= 1e-6;
    *value = v;
    return true;
}

static QString statusText(StepStatus s)
{
    switch (s) {
    case StepStatus::Pending:
        return QStringLiteral("—");
    case StepStatus::Running:
        return QStringLiteral("RUN");
    case StepStatus::Pass:
        return QStringLiteral("PASS");
    case StepStatus::Fail:
        return QStringLiteral("FAIL");
    case StepStatus::Error:
        return QStringLiteral("ERROR");
    case StepStatus::Skipped:
        return QStringLiteral("SKIP");
    }
    return {};
}

QVariant TestStepModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_steps.size())
        return {};
    const TestStep &s = m_steps[index.row()];
    const QString unit = testKindUnit(s.kind);
    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case ColName:
            return s.name;
        case ColKind:
            switch (s.kind) {
            case TestKind::Continuity: return tr("continuity");
            case TestKind::Isolation: return tr("isolation");
            case TestKind::Resistance: return tr("resistance");
            case TestKind::Voltage: return tr("voltage");
            case TestKind::Diode: return tr("diode");
            }
            return testKindToString(s.kind);
        case ColHeads: {
            if (s.headA < 0)
                return QStringLiteral("—");
            const QString b = s.usesReference() ? QStringLiteral("REF") : QStringLiteral("H%1").arg(s.headB + 1);
            return QStringLiteral("H%1 / %2").arg(s.headA + 1).arg(b);
        }
        case ColMin:
            return formatValue(s.minValue, unit);
        case ColMax:
            return formatValue(s.maxValue, unit);
        case ColMeasured:
            return formatValue(s.measured, unit);
        case ColStatus:
            return s.message.isEmpty() || s.message == QLatin1String("learned")
                       ? statusText(s.status) + (s.message == QLatin1String("learned") ? QStringLiteral(" (L)") : QString())
                       : statusText(s.status) + QStringLiteral(": ") + s.message;
        case ColEnabled:
            return s.enabled;
        }
        break;
    case Qt::EditRole:
        if (index.column() == ColMin)
            return formatValue(s.minValue, QString()).trimmed();
        if (index.column() == ColMax)
            return formatValue(s.maxValue, QString()).trimmed();
        return data(index, Qt::DisplayRole);
    case StatusRole:
        return stepStatusToString(s.status);
    case EnabledRole:
        return s.enabled;
    case CheckableRole:
        return index.column() == ColEnabled;
    case EditableRole:
        return index.column() == ColMin || index.column() == ColMax;
    case AlignRightRole:
        return index.column() == ColMin || index.column() == ColMax || index.column() == ColMeasured;
    }
    return {};
}

bool TestStepModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (!index.isValid() || role != Qt::EditRole)
        return false;
    TestStep &s = m_steps[index.row()];
    if (index.column() == ColEnabled) {
        s.enabled = value.toBool();
        s.resetResult();
    } else if (index.column() == ColMin || index.column() == ColMax) {
        double v = 0;
        if (!parseValue(value.toString(), &v))
            return false;
        (index.column() == ColMin ? s.minValue : s.maxValue) = v;
        if (s.message == QLatin1String("learned"))
            s.message.clear();
    } else {
        return false;
    }
    emit dataChanged(this->index(index.row(), 0), this->index(index.row(), ColumnCount - 1));
    emit stepsChanged();
    return true;
}

QVariant TestStepModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (role != Qt::DisplayRole)
        return {};
    if (orientation == Qt::Vertical)
        return section + 1;
    static const char *names[] = {QT_TR_NOOP("Test"),     QT_TR_NOOP("Kind"),   QT_TR_NOOP("Heads"),
                                  QT_TR_NOOP("Min"),      QT_TR_NOOP("Max"),    QT_TR_NOOP("Measured"),
                                  QT_TR_NOOP("Result"),   QT_TR_NOOP("Run")};
    return section >= 0 && section < ColumnCount ? tr(names[section]) : QVariant();
}

Qt::ItemFlags TestStepModel::flags(const QModelIndex &index) const
{
    Qt::ItemFlags f = QAbstractTableModel::flags(index);
    if (index.column() == ColEnabled || index.column() == ColMin || index.column() == ColMax)
        f |= Qt::ItemIsEditable;
    return f;
}

QHash<int, QByteArray> TestStepModel::roleNames() const
{
    QHash<int, QByteArray> r = QAbstractTableModel::roleNames();
    r[StatusRole] = "status";
    r[EnabledRole] = "rowEnabled";
    r[CheckableRole] = "checkable";
    r[EditableRole] = "editable";
    r[AlignRightRole] = "alignRight";
    return r;
}

void TestStepModel::setSteps(const TestStepList &steps)
{
    beginResetModel();
    m_steps = steps;
    endResetModel();
    emit countChanged();
    emit stepsChanged();
}

void TestStepModel::updateStep(int row, const TestStep &step)
{
    if (row < 0 || row >= m_steps.size())
        return;
    m_steps[row] = step;
    emit dataChanged(index(row, 0), index(row, ColumnCount - 1));
    emit stepsChanged();
}

void TestStepModel::resetResults()
{
    for (TestStep &s : m_steps)
        if (s.isPlanned())  // unplannable steps keep their "Skipped: reason"
            s.resetResult();
    if (!m_steps.isEmpty())
        emit dataChanged(index(0, 0), index(int(m_steps.size()) - 1, ColumnCount - 1));
    emit stepsChanged();
}
