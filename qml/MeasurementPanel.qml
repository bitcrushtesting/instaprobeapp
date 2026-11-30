// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Instaprobe

// Reference (measurement) boards: status, manual measurement, external meter.
PanelFrame {
    id: root
    title: qsTr("Reference boards")
    implicitHeight: Theme.headerHeight + content.implicitHeight + 20

    readonly property bool usable: App.machine.connected && !App.runner.running
    // Contacts the controller understands: gantry numbers on a board, plus REF.
    readonly property var contacts: {
        const out = []
        const heads = App.settings.config.heads ?? []
        for (const b of App.machine.referenceBoards)
            for (const g of b.gantries) {
                const h = heads.findIndex((x, i) => i < App.settings.headCount && x.gantry === g)
                if (h >= 0)
                    out.push({ value: String(g), label: "G%1 · H%2".arg(g).arg(h + 1) })
            }
        out.push({ value: "ref", label: qsTr("REF (fixture)") })
        return out
    }

    rightTools: [
        IconButton {
            iconSize: root.toolSize
            iconSource: "qrc:/icons/white/reload-circle.svg"
            tooltip: qsTr("Refresh")
            enabled: App.machine.connected
            onIconClicked: App.machine.refreshReferenceBoards()
        }
    ]

    ColumnLayout {
        id: content
        anchors.fill: parent
        anchors.margins: 10
        spacing: 6

        Repeater {
            model: App.machine.referenceBoards
            RowLayout {
                required property var modelData
                Layout.fillWidth: true
                Rectangle {
                    width: 9; height: 9; radius: 4.5
                    color: !App.machine.connected ? Theme.pending : (modelData.online ? Theme.pass : Theme.fail)
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Node %1 · gantries %2%3").arg(modelData.node).arg(modelData.gantries.join(", "))
                          .arg(modelData.reference ? " · REF" : "")
                    elide: Text.ElideRight
                    color: modelData.online || !App.machine.connected ? Theme.text : Theme.fail
                }
            }
        }

        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 6
            rowSpacing: 4
            enabled: root.usable
            Label { text: qsTr("A / HI"); color: Theme.textDim }
            ComboBox {
                id: contactA
                Layout.fillWidth: true
                model: root.contacts
                textRole: "label"
                valueRole: "value"
            }
            Label { text: qsTr("B / LO"); color: Theme.textDim }
            ComboBox {
                id: contactB
                Layout.fillWidth: true
                model: root.contacts
                textRole: "label"
                valueRole: "value"
                currentIndex: Math.max(0, count - 1)  // REF
            }
            Label { text: qsTr("Mode"); color: Theme.textDim }
            ComboBox {
                id: mode
                Layout.fillWidth: true
                textRole: "label"
                valueRole: "value"
                model: [{ value: "res", label: qsTr("Resistance") },
                        { value: "volt", label: qsTr("Voltage") },
                        { value: "diode", label: qsTr("Diode") }]
            }
        }
        RowLayout {
            Layout.fillWidth: true
            enabled: root.usable
            Button {
                Layout.fillWidth: true
                text: qsTr("Measure")
                onClicked: App.machine.measureContacts(mode.currentValue, contactA.currentValue, contactB.currentValue)
            }
            Button {
                Layout.fillWidth: true
                text: App.machine.meterRoute !== "" ? qsTr("Release meter") : qsTr("To meter")
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Connect A to METER HI and B to METER LO for an external instrument")
                onClicked: App.machine.meterRoute !== "" ? App.machine.releaseMeter()
                                                         : App.machine.connectMeter(contactA.currentValue, contactB.currentValue)
            }
        }
        Label {
            Layout.fillWidth: true
            visible: App.machine.lastMeasurement !== ""
            text: App.machine.lastMeasurement
            font.family: Theme.monoFont
            wrapMode: Text.Wrap
        }
        Label {
            Layout.fillWidth: true
            visible: App.machine.meterRoute !== ""
            text: qsTr("Meter jacks: %1 → HI, %2 → LO").arg(App.machine.meterRoute.split(",")[0]).arg(App.machine.meterRoute.split(",")[1] ?? "")
            color: Theme.accent
            wrapMode: Text.Wrap
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            font.pixelSize: 11
            color: Theme.textDim
            text: qsTr("A measurement uses one board: both contacts must belong to the same board (its gantries or its REF).")
        }
    }
}
