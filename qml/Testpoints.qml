// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Instaprobe

PanelFrame {
    id: root
    title: qsTr("Test points")
    property int activeHead: 0
    signal importRequested()

    leftTools: [
        IconButton {
            iconSize: root.toolSize
            iconSource: "qrc:/icons/white/document-text.svg"
            tooltip: qsTr("Import from KiCad")
            onIconClicked: root.importRequested()
        },
        IconButton {
            iconSize: root.toolSize
            iconSource: "qrc:/icons/white/add-circle.svg"
            tooltip: qsTr("Add test point manually")
            onIconClicked: addDialog.open()
        },
        IconButton {
            iconSize: root.toolSize
            iconSource: "qrc:/icons/white/trash-bin.svg"
            tooltip: qsTr("Clear all test points")
            enabled: App.testPoints.count > 0 && !App.runner.running
            onIconClicked: clearDialog.open()
        }
    ]
    rightTools: [
        IconButton {
            iconSize: root.toolSize
            iconSource: "qrc:/icons/white/checkmark-circle.svg"
            tooltip: qsTr("Enable all")
            onIconClicked: App.testPoints.setAllEnabled(true)
        },
        IconButton {
            iconSize: root.toolSize
            iconSource: "qrc:/icons/white/remove-circle.svg"
            tooltip: qsTr("Disable all")
            onIconClicked: App.testPoints.setAllEnabled(false)
        }
    ]

    DataTable {
        id: table
        anchors.fill: parent
        model: App.testPoints
        columnWidths: [2, 3, 1.4, 1.4, 1, 1, 0.8]
        selectedRow: App.selectedPoint
        onRowClicked: (row) => App.selectedPoint = row
        onRowDoubleClicked: (row) => {
            if (App.machine.connected && !App.runner.running)
                App.moveCameraToPoint(root.activeHead, row)
        }
        Connections {
            target: App
            function onSelectedPointChanged() { table.positionViewAtRow(App.selectedPoint) }
        }
    }

    Dialog {
        id: addDialog
        title: qsTr("Add test point")
        width: 380
        modal: true
        parent: Overlay.overlay
        anchors.centerIn: parent
        standardButtons: Dialog.Ok | Dialog.Cancel

        GridLayout {
            columns: 2
            Label { text: qsTr("Reference") }
            TextField { id: refField; placeholderText: "TP1" }
            Label { text: qsTr("Net") }
            TextField { id: netField; placeholderText: "GND" }
            Label { text: qsTr("X [mm]") }
            NumberField { id: xField }
            Label { text: qsTr("Y [mm]") }
            NumberField { id: yField }
            Label { text: qsTr("Side") }
            ComboBox { id: sideBox; model: ["top", "bottom", "both"] }
        }
        onOpened: refField.forceActiveFocus()
        onAccepted: {
            if (refField.text === "") return
            App.addTestPoint(refField.text, netField.text, Number(xField.text), Number(yField.text), sideBox.currentText)
            refField.text = ""
        }
    }

    Dialog {
        id: clearDialog
        title: qsTr("Clear test points")
        width: 380
        modal: true
        parent: Overlay.overlay
        anchors.centerIn: parent
        standardButtons: Dialog.Ok | Dialog.Cancel
        Label { text: qsTr("Remove all %1 test points and their tests?").arg(App.testPoints.count) }
        onAccepted: App.clearTestPoints()
    }
}
