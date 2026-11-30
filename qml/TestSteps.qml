// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
import QtQuick
import QtQuick.Controls
import Instaprobe

PanelFrame {
    id: root
    title: qsTr("Tests")
    property int activeHead: 0

    leftTools: [
        IconButton {
            iconSize: root.toolSize
            iconSource: "qrc:/icons/white/reload-circle.svg"
            tooltip: qsTr("Regenerate tests from test points (discards learned limits)")
            enabled: App.testPoints.count > 0 && !App.runner.running
            onIconClicked: App.generateTests()
        },
        IconButton {
            iconSize: root.toolSize
            iconSource: "qrc:/icons/white/stopwatch.svg"
            tooltip: qsTr("Re-plan head assignment and order")
            enabled: App.testSteps.count > 0 && !App.runner.running
            onIconClicked: App.planTests()
        }
    ]
    rightTools: [
        IconButton {
            iconSize: root.toolSize
            iconSource: "qrc:/icons/white/play-circle.svg"
            tooltip: qsTr("Run selected test only")
            enabled: table.selectedRow >= 0 && App.machine.connected && !App.runner.running
            onIconClicked: App.runner.runSingle(table.selectedRow)
        }
    ]

    DataTable {
        id: table
        anchors.fill: parent
        model: App.testSteps
        columnWidths: [4, 1.4, 1.2, 1.2, 1.2, 1.4, 3, 0.6]
        statusColumn: 6
        highlightedRow: App.runner.running ? App.runner.currentStep : -1
        onRowDoubleClicked: (row) => {
            if (App.machine.connected && !App.runner.running)
                App.runner.runSingle(row)
        }
        onHighlightedRowChanged: positionViewAtRow(highlightedRow)
    }
}
