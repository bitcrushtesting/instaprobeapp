// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#include "kicadimport.h"

#include <QFile>
#include <QFileInfo>
#include <QCoreApplication>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>

namespace instaprobe {

namespace {

QRegularExpression makeFilter(const ImportOptions &options, ImportResult &result)
{
    if (options.referenceFilter.isEmpty())
        return {};
    QRegularExpression re(options.referenceFilter, QRegularExpression::CaseInsensitiveOption);
    if (!re.isValid()) {
        result.error = QCoreApplication::translate("KicadImport", "Invalid reference filter: %1").arg(re.errorString());
        return {};
    }
    return re;
}

bool referenceAccepted(const QRegularExpression &filter, const QString &ref)
{
    return filter.pattern().isEmpty() || filter.match(ref).hasMatch();
}

QString safeMid(const QString &line, int pos, int len)
{
    if (pos >= line.size())
        return {};
    return line.mid(pos, len);
}

}  // namespace

ImportResult KicadImport::importFile(const QString &path, const ImportOptions &options)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        ImportResult r;
        r.error = QCoreApplication::translate("KicadImport", "Cannot open %1: %2").arg(path, f.errorString());
        return r;
    }
    return importData(f.readAll(), QFileInfo(path).fileName(), options);
}

ImportResult KicadImport::importData(const QByteArray &data, const QString &fileNameHint, const ImportOptions &options)
{
    const QString suffix = QFileInfo(fileNameHint).suffix().toLower();
    if (suffix == QLatin1String("json"))
        return parseJson(data, options);
    if (suffix == QLatin1String("csv"))
        return parsePositionCsv(data, options);
    if (suffix == QLatin1String("d356") || suffix == QLatin1String("ipc") || suffix == QLatin1String("356"))
        return parseIpcD356(data, options);

    // Sniff the content.
    const QByteArray head = data.left(256).trimmed();
    if (head.startsWith('{') || head.startsWith('['))
        return parseJson(data, options);
    if (head.startsWith("P ") || head.startsWith("C ") || head.startsWith("P  ") || head.startsWith("C  "))
        return parseIpcD356(data, options);
    if (head.contains(','))
        return parsePositionCsv(data, options);

    ImportResult r;
    r.error = QCoreApplication::translate("KicadImport", "Unrecognised file format: %1").arg(fileNameHint);
    return r;
}

// IPC-D-356 (fixed column, 80 characters per record). Columns used (1-based):
//   1-3   operation code: 317 through-hole, 327 SMD, 367 non-plated tooling
//   4-17  net name (max 14 characters; KiCad keeps the *tail* of longer names)
//   21-26 reference designator, 27 '-', 28-31 pin
//   32    'M' = mid-point (vias)
//   33-38 'D' + hole diameter + 'P'/'U' plated
//   39-41 'A' + access code: 00 both sides, 01 primary (top), else secondary
//   42-57 'X'+/-nnnnnn 'Y'+/-nnnnnn  pad position
//   58-71 'X'nnnn 'Y'nnnn 'R'nnn      pad size and rotation
//   73-74 'S' + soldermask code
ImportResult KicadImport::parseIpcD356(const QByteArray &data, const ImportOptions &options)
{
    ImportResult result;
    result.format = QStringLiteral("IPC-D-356");
    const QRegularExpression filter = makeFilter(options, result);
    if (!result.ok())
        return result;

    // Default units per IPC-D-356: CUST 0 = inch, 0.0001" resolution.
    double unitToMm = 0.0001 * 25.4;
    QHash<QString, QString> netAliases;

    static const QRegularExpression posRe(QStringLiteral("X([+-]?\\d+)Y([+-]?\\d+)"));
    static const QRegularExpression sizeRe(QStringLiteral("X(\\d+)Y(\\d+)"));
    static const QRegularExpression accessRe(QStringLiteral("A(\\d{2})"));
    static const QRegularExpression drillRe(QStringLiteral("D(\\d{4})([PU])?"));
    static const QRegularExpression refPinRe(QStringLiteral("^\\s*(\\S+?)\\s*-\\s*(\\S*)"));

    const QList<QByteArray> lines = data.split('\n');
    int lineNo = 0;
    int skippedVias = 0;
    int skippedNc = 0;
    int skippedFilter = 0;
    int records = 0;
    bool sawEnd = false;

    for (QByteArray raw : lines) {
        ++lineNo;
        if (raw.endsWith('\r'))
            raw.chop(1);
        const QString line = QString::fromLatin1(raw);
        if (line.isEmpty() || line.startsWith(QLatin1Char('C')))
            continue;

        if (line.startsWith(QLatin1Char('P'))) {
            const QStringList tok = line.mid(1).simplified().split(QLatin1Char(' '));
            if (tok.size() >= 3 && tok[0].compare(QLatin1String("UNITS"), Qt::CaseInsensitive) == 0) {
                const QString sys = tok[1].toUpper();
                const QString code = tok[2];
                if (sys == QLatin1String("SI") || (sys == QLatin1String("CUST") && code == QLatin1String("1")))
                    unitToMm = 0.001;
                else
                    unitToMm = 0.0001 * 25.4;
            } else if (tok.size() >= 2 && tok[0].startsWith(QLatin1String("NNAME"), Qt::CaseInsensitive)) {
                // Long net name alias: "P  NNAME1     /some/very/long/net/name"
                netAliases.insert(tok[0], line.mid(1).simplified().section(QLatin1Char(' '), 1));
            }
            continue;
        }

        if (line.startsWith(QLatin1String("999"))) {
            sawEnd = true;
            break;
        }

        const QString op = line.left(3);
        if (op != QLatin1String("317") && op != QLatin1String("327"))
            continue;  // tooling holes, continuation records, ...
        ++records;

        QString net = safeMid(line, 3, 14).trimmed();
        if (netAliases.contains(net))
            net = netAliases.value(net);
        if (net == QLatin1String("N/C"))
            net.clear();

        QString ref;
        QString pin;
        if (line.size() > 27 && line.at(26) == QLatin1Char('-')) {
            ref = safeMid(line, 20, 6).trimmed();
            pin = safeMid(line, 27, 4).trimmed();
        } else {
            const auto m = refPinRe.match(safeMid(line, 20, 12));
            if (m.hasMatch()) {
                ref = m.captured(1);
                pin = m.captured(2);
            } else {
                ref = safeMid(line, 20, 6).trimmed();
            }
        }

        const bool isVia = ref.compare(QLatin1String("VIA"), Qt::CaseInsensitive) == 0 ||
                           (safeMid(line, 31, 1) == QLatin1String("M") && pin.isEmpty());
        if (isVia && !options.includeVias) {
            ++skippedVias;
            continue;
        }
        if (net.isEmpty() && options.skipUnconnected) {
            ++skippedNc;
            continue;
        }
        if (!referenceAccepted(filter, ref)) {
            ++skippedFilter;
            continue;
        }

        // Everything right of the pin field.
        const QString tail = safeMid(line, 32, -1);
        const auto pm = posRe.match(tail);
        if (!pm.hasMatch()) {
            result.warnings << QCoreApplication::translate("KicadImport", "Line %1: no coordinates, skipped").arg(lineNo);
            continue;
        }

        TestPoint tp;
        tp.reference = ref;
        tp.pin = pin;
        tp.net = net;
        tp.position = QPointF(pm.captured(1).toDouble() * unitToMm, pm.captured(2).toDouble() * unitToMm);
        tp.throughHole = op == QLatin1String("317");

        const auto am = accessRe.match(tail);
        const int access = am.hasMatch() ? am.captured(1).toInt() : (tp.throughHole ? 0 : 1);
        tp.side = access == 0 ? BoardSide::Both : (access == 1 ? BoardSide::Top : BoardSide::Bottom);

        // Pad size follows the position field.
        const auto sm = sizeRe.match(tail, pm.capturedEnd());
        double w = 0;
        double h = 0;
        if (sm.hasMatch()) {
            w = sm.captured(1).toDouble() * unitToMm;
            h = sm.captured(2).toDouble() * unitToMm;
        }
        const auto dm = drillRe.match(tail);
        const double drill = dm.hasMatch() ? dm.captured(1).toDouble() * unitToMm : 0.0;
        double size = std::max(w, h);
        if (size <= 0)
            size = drill > 0 ? drill : 1.0;
        tp.padSize = size;

        result.points.append(tp);
    }

    if (records == 0)
        result.error = QCoreApplication::translate("KicadImport", "No pad records (317/327) found; is this an IPC-D-356 file?");
    else if (!sawEnd)
        result.warnings << QCoreApplication::translate("KicadImport", "Missing 999 end record; file may be truncated");
    if (skippedVias > 0)
        result.warnings << QCoreApplication::translate("KicadImport", "%1 vias skipped").arg(skippedVias);
    if (skippedNc > 0)
        result.warnings << QCoreApplication::translate("KicadImport", "%1 unconnected pads skipped").arg(skippedNc);
    if (skippedFilter > 0)
        result.warnings << QCoreApplication::translate("KicadImport", "%1 pads excluded by reference filter").arg(skippedFilter);

    bool truncated = false;
    for (const TestPoint &p : std::as_const(result.points))
        truncated |= p.net.size() == 14;
    if (truncated)
        result.warnings << QStringLiteral(
            "IPC-D-356 limits net names to 14 characters; some names are truncated by KiCad");

    assignLabels(result.points);
    return result;
}

QStringList KicadImport::splitCsvLine(const QString &line)
{
    QStringList out;
    QString cur;
    bool quoted = false;
    for (int i = 0; i < line.size(); ++i) {
        const QChar c = line.at(i);
        if (quoted) {
            if (c == QLatin1Char('"')) {
                if (i + 1 < line.size() && line.at(i + 1) == QLatin1Char('"')) {
                    cur += QLatin1Char('"');
                    ++i;
                } else {
                    quoted = false;
                }
            } else {
                cur += c;
            }
        } else if (c == QLatin1Char('"')) {
            quoted = true;
        } else if (c == QLatin1Char(',')) {
            out << cur.trimmed();
            cur.clear();
        } else {
            cur += c;
        }
    }
    out << cur.trimmed();
    return out;
}

ImportResult KicadImport::parsePositionCsv(const QByteArray &data, const ImportOptions &options)
{
    ImportResult result;
    result.format = QStringLiteral("KiCad position CSV");
    const QRegularExpression filter = makeFilter(options, result);
    if (!result.ok())
        return result;

    const QStringList lines = QString::fromUtf8(data).split(QLatin1Char('\n'));
    int iRef = -1, iVal = -1, iX = -1, iY = -1, iSide = -1;
    int skippedFilter = 0;
    const double scale = options.csvInches ? 25.4 : 1.0;

    for (int n = 0; n < lines.size(); ++n) {
        const QString line = lines[n].trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        const QStringList f = splitCsvLine(line);

        if (iRef < 0) {
            for (int i = 0; i < f.size(); ++i) {
                const QString h = f[i].toLower();
                if (h == QLatin1String("ref") || h == QLatin1String("reference") || h == QLatin1String("designator"))
                    iRef = i;
                else if (h == QLatin1String("val") || h == QLatin1String("value"))
                    iVal = i;
                else if (h == QLatin1String("posx") || h == QLatin1String("x") || h == QLatin1String("mid x"))
                    iX = i;
                else if (h == QLatin1String("posy") || h == QLatin1String("y") || h == QLatin1String("mid y"))
                    iY = i;
                else if (h == QLatin1String("side") || h == QLatin1String("layer"))
                    iSide = i;
            }
            if (iRef < 0 || iX < 0 || iY < 0) {
                result.error = QCoreApplication::translate("KicadImport", "CSV header must contain Ref, PosX and PosY columns");
                return result;
            }
            continue;
        }

        if (f.size() <= std::max({iRef, iX, iY})) {
            result.warnings << QCoreApplication::translate("KicadImport", "Line %1: too few columns, skipped").arg(n + 1);
            continue;
        }
        if (!referenceAccepted(filter, f[iRef])) {
            ++skippedFilter;
            continue;
        }
        bool okX = false, okY = false;
        TestPoint tp;
        tp.reference = f[iRef];
        tp.position = QPointF(f[iX].toDouble(&okX) * scale, f[iY].toDouble(&okY) * scale);
        if (!okX || !okY) {
            result.warnings << QCoreApplication::translate("KicadImport", "Line %1: invalid coordinates, skipped").arg(n + 1);
            continue;
        }
        if (iSide >= 0 && iSide < f.size())
            tp.side = boardSideFromString(f[iSide], BoardSide::Top);
        if (options.csvValueAsNet && iVal >= 0 && iVal < f.size())
            tp.net = f[iVal];
        result.points.append(tp);
    }

    if (iRef < 0)
        result.error = QCoreApplication::translate("KicadImport", "Empty CSV file");
    if (skippedFilter > 0)
        result.warnings << QCoreApplication::translate("KicadImport", "%1 footprints excluded by reference filter").arg(skippedFilter);
    if (result.ok())
        result.warnings << QCoreApplication::translate("KicadImport", "Position files carry no pad sizes; 1.0 mm assumed");
    assignLabels(result.points);
    return result;
}

ImportResult KicadImport::parseJson(const QByteArray &data, const ImportOptions &options)
{
    ImportResult result;
    result.format = QStringLiteral("JSON");
    const QRegularExpression filter = makeFilter(options, result);
    if (!result.ok())
        return result;

    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(data, &err);
    if (err.error != QJsonParseError::NoError) {
        result.error = QCoreApplication::translate("KicadImport", "JSON error at offset %1: %2").arg(err.offset).arg(err.errorString());
        return result;
    }
    const QJsonArray arr = doc.isArray() ? doc.array() : doc.object().value(QStringLiteral("testPoints")).toArray();
    for (const QJsonValue &v : arr) {
        const TestPoint tp = TestPoint::fromJson(v.toObject());
        if (tp.reference.isEmpty()) {
            result.warnings << QCoreApplication::translate("KicadImport", "Entry without reference skipped");
            continue;
        }
        if (!referenceAccepted(filter, tp.reference))
            continue;
        result.points.append(tp);
    }
    if (result.points.isEmpty())
        result.warnings << QCoreApplication::translate("KicadImport", "No test points in file");
    assignLabels(result.points);
    return result;
}

}  // namespace instaprobe
