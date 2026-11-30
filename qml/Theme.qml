// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
pragma Singleton
import QtQuick

QtObject {
    readonly property color background: "#000000"
    readonly property color panel: "#0a0a0a"
    readonly property color panelAlt: "#121212"
    readonly property color border: "#1e1e1e"
    readonly property color header: "#3c3c3c"
    readonly property color headerText: "#ffffff"
    readonly property color text: "#f0f0f0"
    readonly property color textDim: "#8c8c8c"
    readonly property color accent: "#FF5F1F"
    readonly property color selection: "#33FF5F1F"

    readonly property color pass: "#2ecc71"
    readonly property color fail: "#e74c3c"
    readonly property color error: "#f39c12"
    readonly property color running: "#3498db"
    readonly property color pending: "#5a5a5a"

    readonly property color boardMask: "#0f3d22"
    readonly property color padTop: "#d6b05c"
    readonly property color padBottom: "#7c9cc4"

    // One colour per head, used consistently in cameras, board view and tables.
    readonly property var headColors: ["#FF5F1F", "#3fa7ff", "#2ecc71", "#c678dd"]

    readonly property int headerHeight: 26
    readonly property int iconSize: 20
    readonly property string monoFont: Qt.platform.os === "osx" ? "Menlo" : "monospace"

    function statusColor(status) {
        switch (status) {
        case "pass": return pass
        case "fail": return fail
        case "error": return error
        case "running": return running
        case "skipped": return textDim
        default: return text
        }
    }

    // Board point status from App.pointStatus: 0 untested, 1 pass, 2 fail, 3 error, 4 running.
    function pointColor(code, fallback) {
        switch (code) {
        case 1: return pass
        case 2: return fail
        case 3: return error
        case 4: return running
        default: return fallback
        }
    }

    function verdictColor(v) {
        return v === "PASS" || v === "LEARNED" ? pass : (v === "FAIL" ? fail : (v === "" ? textDim : error))
    }
}
