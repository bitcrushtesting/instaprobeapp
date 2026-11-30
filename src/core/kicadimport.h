// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
//
// This file is part of instaprobe.
#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

#include "testpoint.h"

namespace instaprobe {

// Import test points exported from KiCad.
//
// Supported inputs:
//  * IPC-D-356 netlist  (KiCad: File > Fabrication Outputs > IPC-D-356, or
//                        `kicad-cli pcb export ipcd356`). Preferred: carries
//                        nets, pad sizes and access side.
//  * Position CSV       (`kicad-cli pcb export pos --format csv`). No nets;
//                        the footprint Value can be used as net name, which
//                        matches the usual KiCad TestPoint footprint usage.
//  * instaprobe JSON    ({"testPoints": [...]}, see TestPoint::toJson()).
struct ImportOptions {
    // Only references matching this regular expression are kept. Empty keeps all.
    QString referenceFilter = QStringLiteral("^TP\\d+");
    // Keep vias (IPC-D-356 only). Ignored if referenceFilter excludes "VIA".
    bool includeVias = false;
    // Drop pads without a net (IPC-D-356 "N/C").
    bool skipUnconnected = true;
    // Position CSV: coordinates are inches instead of millimetres.
    bool csvInches = false;
    // Position CSV: use the Value column as the net name.
    bool csvValueAsNet = true;
};

struct ImportResult {
    TestPointList points;
    QStringList warnings;
    QString error;    // non-empty on failure
    QString format;   // "IPC-D-356", "KiCad position CSV" or "JSON"
    bool ok() const { return error.isEmpty(); }
};

class KicadImport
{
   public:
    static ImportResult importFile(const QString &path, const ImportOptions &options = {});
    static ImportResult importData(const QByteArray &data, const QString &fileNameHint,
                                   const ImportOptions &options = {});

    static ImportResult parseIpcD356(const QByteArray &data, const ImportOptions &options = {});
    static ImportResult parsePositionCsv(const QByteArray &data, const ImportOptions &options = {});
    static ImportResult parseJson(const QByteArray &data, const ImportOptions &options = {});

    // Split one CSV line, honouring double quotes.
    static QStringList splitCsvLine(const QString &line);
};

}  // namespace instaprobe
