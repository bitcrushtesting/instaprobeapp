// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Instaprobe

ToolBar {
    id: root
    height: 46

    signal importClicked
    signal openClicked
    signal saveClicked
    signal alignClicked
    signal settingsClicked
    signal reportClicked
    signal helpClicked
    signal reportProblemClicked
    signal privacyClicked
    signal diagnosticsClicked

    readonly property bool connected: App.machine.connected

    background: Rectangle { color: "#141414"; Rectangle { width: parent.width; height: 1; anchors.bottom: parent.bottom; color: Theme.border } }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        spacing: 10

        IconButton {
            iconSize: 30
            iconSource: "qrc:/icons/orange/document-text.svg"
            tooltip: qsTr("Import KiCad test points (Ctrl+I)")
            onIconClicked: root.importClicked()
        }
        IconButton {
            iconSize: 30
            iconSource: "qrc:/icons/orange/add-circle.svg"
            tooltip: qsTr("Open project (Ctrl+O)")
            onIconClicked: root.openClicked()
        }
        IconButton {
            iconSize: 30
            iconSource: "qrc:/icons/orange/disc.svg"
            tooltip: qsTr("Save project (Ctrl+S)")
            enabled: App.testPoints.count > 0
            onIconClicked: root.saveClicked()
        }
        ToolSeparator {}
        IconButton {
            iconSize: 30
            iconSource: "qrc:/icons/orange/scan-circle.svg"
            tooltip: qsTr("Align board (Ctrl+L)")
            enabled: App.testPoints.count > 0
            onIconClicked: root.alignClicked()
        }
        IconButton {
            iconSize: 30
            iconSource: "qrc:/icons/orange/terminal.svg"
            tooltip: qsTr("Export test report (Ctrl+E)")
            enabled: App.testSteps.count > 0
            onIconClicked: root.reportClicked()
        }
        IconButton {
            iconSize: 30
            iconSource: "qrc:/icons/orange/cog.svg"
            tooltip: qsTr("Settings (Ctrl+,)")
            onIconClicked: root.settingsClicked()
        }
        IconButton {
            id: helpButton
            iconSize: 30
            iconSource: "qrc:/icons/orange/help-circle.svg"
            tooltip: qsTr("Help")
            onIconClicked: helpMenu.popup(helpButton, 0, helpButton.height)
            Menu {
                id: helpMenu
                MenuItem { text: qsTr("Keyboard shortcuts (F1)"); onTriggered: root.helpClicked() }
                MenuItem { text: qsTr("Report a problem…"); onTriggered: root.reportProblemClicked() }
                MenuItem { text: qsTr("Machine diagnostics…"); onTriggered: root.diagnosticsClicked() }
                MenuItem { text: qsTr("Privacy settings…"); onTriggered: root.privacyClicked() }
            }
        }
        ToolSeparator {}

        ColumnLayout {
            spacing: 0
            Layout.fillWidth: true
            Label {
                text: App.projectName + (App.dirty ? " •" : "")
                font.bold: true
                font.pixelSize: 15
                elide: Text.ElideMiddle
                Layout.fillWidth: true
            }
            Label {
                text: App.sourceFile !== "" ? App.sourceFile : qsTr("No board loaded")
                color: Theme.textDim
                font.pixelSize: 11
                elide: Text.ElideMiddle
                Layout.fillWidth: true
            }
        }

        // Connection
        Rectangle {
            width: 10; height: 10; radius: 5
            color: root.connected ? (App.machine.simulated ? Theme.running : Theme.pass) : Theme.fail
        }
        Label {
            text: root.connected ? App.machine.linkName + (App.machine.firmware ? " · " + App.machine.firmware : "")
                                 : qsTr("Disconnected")
            color: Theme.textDim
        }
        BusyIndicator {
            visible: App.machine.searching
            running: visible
            Layout.preferredWidth: 26
            Layout.preferredHeight: 26
        }
        Button {
            visible: !root.connected
            text: App.machine.searching ? qsTr("Searching…") : qsTr("Find")
            enabled: !App.machine.searching
            ToolTip.visible: hovered
            ToolTip.text: qsTr("Find the Instaprobe controller on the USB ports (Ctrl+K)")
            onClicked: App.machine.findController()
        }
        ComboBox {
            id: portBox
            visible: !root.connected
            Layout.preferredWidth: 280
            model: App.machine.ports
            textRole: "label"
            valueRole: "name"
            displayText: count === 0 ? (App.machine.showAllPorts ? qsTr("No serial ports") : qsTr("No controller connected")) : currentText
            Component.onCompleted: {
                const i = indexOfValue(App.settings.lastPort)
                if (i >= 0) currentIndex = i
            }
            onPressedChanged: if (pressed) App.machine.refreshPorts()
        }
        Button {
            visible: !root.connected
            text: qsTr("Connect")
            enabled: portBox.count > 0 && !App.machine.searching
            onClicked: App.machine.connectSerial(portBox.currentValue)
        }
        Button {
            visible: !root.connected
            text: qsTr("Simulator")
            onClicked: App.machine.connectSimulator()
        }
        Button {
            visible: root.connected
            text: qsTr("Disconnect")
            enabled: !App.runner.running
            onClicked: App.machine.disconnectLink()
        }
        ToolSeparator {}
        Button {
            id: estop
            text: qsTr("STOP")
            font.bold: true
            enabled: root.connected
            implicitWidth: 80
            ToolTip.visible: hovered
            ToolTip.text: qsTr("Emergency stop all heads (Esc)")
            background: Rectangle {
                radius: 4
                color: estop.pressed ? "#8e1b10" : (estop.enabled ? "#c0392b" : "#3a1a17")
            }
            onClicked: {
                App.runner.stop()
                App.machine.emergencyStop()
            }
        }
    }
}
