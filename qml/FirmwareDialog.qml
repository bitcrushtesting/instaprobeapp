// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Instaprobe

// Firmware update for every board on the machine. The list comes from the
// controller (App.updater.discover()): main controller (STM32 ROM bootloader
// via the FT230X), gantries and reference boards (CAN bootloader through the
// controller), probe heads (SWD only) and boards waiting in their bootloader.
Popup {
    id: root
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(760, parent.width - 40)
    height: Math.min(660, parent.height - 40)
    modal: true
    padding: 1
    background: Rectangle { color: "#161616"; border.color: "#3a3a3a"; radius: 6 }
    Overlay.modal: Rectangle { color: "#b0000000" }
    closePolicy: App.updater.busy ? Popup.NoAutoClose : Popup.CloseOnEscape | Popup.CloseOnPressOutside

    property string result: ""
    property bool resultOk: true
    property string selectedKey: ""
    readonly property var selected: {
        for (const d of App.updater.devices)
            if (d.key === root.selectedKey)
                return d
        return null
    }

    onOpened: {
        result = ""
        App.updater.discover()
    }

    component Caption: Label { color: Theme.textDim; Layout.alignment: Qt.AlignRight }
    component Hint: Label { color: Theme.textDim; font.pixelSize: 11; wrapMode: Text.WordWrap; Layout.columnSpan: 3; Layout.fillWidth: true }
    component Section: Label { font.pixelSize: 15; font.bold: true; Layout.columnSpan: 3; Layout.topMargin: 8 }

    // Rediscover when the controller connects or reconnects (e.g. after its update).
    Connections {
        target: App.machine
        function onConnectedChanged() {
            if (root.opened && !App.updater.busy)
                App.updater.discover()
        }
    }

    Connections {
        target: App.updater
        function onFinished(ok, message) {
            root.resultOk = ok
            root.result = message
        }
        function onDevicesChanged() {
            // Keep the selection if the board is still there, else take the first updatable one.
            if (root.selected)
                return
            for (const d of App.updater.devices)
                if (d.updatable) {
                    root.selectedKey = d.key
                    return
                }
        }
    }

    FileDialog {
        id: imageFile
        title: qsTr("Firmware image")
        nameFilters: [qsTr("Firmware image (*.bin)"), qsTr("All files (*)")]
        onAccepted: imagePath.text = selectedFile
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        ToolBar {
            Layout.fillWidth: true
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 20
                Label { text: qsTr("Firmware update"); font.pixelSize: 20; Layout.fillWidth: true }
                ToolButton {
                    icon.source: "qrc:/icons/white/close-circle-outline.svg"
                    display: AbstractButton.IconOnly
                    enabled: !App.updater.busy
                    onClicked: root.close()
                }
            }
        }

        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            contentHeight: scrollContent.implicitHeight + scrollContent.y + 24

            GridLayout {
                id: scrollContent
                width: parent.width - 40
                x: 20; y: 12
                columns: 3
                columnSpacing: 12
                rowSpacing: 8
                enabled: !App.updater.busy

                // ------------------------------------------------------- boards
                RowLayout {
                    Layout.columnSpan: 3
                    Layout.fillWidth: true
                    Layout.topMargin: 8
                    Label { text: qsTr("Boards"); font.pixelSize: 15; font.bold: true; Layout.fillWidth: true }
                    BusyIndicator { running: App.updater.discovering; visible: running; implicitWidth: 24; implicitHeight: 24 }
                    Button {
                        text: qsTr("Discover")
                        enabled: !App.updater.discovering
                        onClicked: App.updater.discover()
                    }
                }
                Hint {
                    text: qsTr("Reported by the controller: the main controller, fitted gantries and probe heads, "
                             + "reference boards, and boards waiting in their bootloader (no valid firmware, or "
                             + "caught within 300 ms of power-up).")
                }

                ColumnLayout {
                    Layout.columnSpan: 3
                    Layout.fillWidth: true
                    spacing: 2
                    Repeater {
                        model: App.updater.devices
                        delegate: ItemDelegate {
                            id: row
                            required property var modelData
                            Layout.fillWidth: true
                            enabled: modelData.updatable
                            highlighted: root.selectedKey === modelData.key
                            onClicked: root.selectedKey = modelData.key
                            background: Rectangle {
                                radius: 4
                                color: row.highlighted ? Theme.selection : row.hovered ? "#1f1f1f" : "transparent"
                                border.color: row.highlighted ? Theme.accent : "transparent"
                            }
                            contentItem: RowLayout {
                                spacing: 10
                                RadioButton {
                                    checked: row.highlighted
                                    visible: row.modelData.updatable
                                    onClicked: root.selectedKey = row.modelData.key
                                }
                                Item { visible: !row.modelData.updatable; implicitWidth: 32 }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 0
                                    Label { text: row.modelData.title; color: row.modelData.updatable ? Theme.text : Theme.textDim }
                                    Label {
                                        Layout.fillWidth: true
                                        text: row.modelData.detail
                                        color: Theme.textDim
                                        font.pixelSize: 11
                                        elide: Text.ElideRight
                                    }
                                }
                                Label {
                                    text: row.modelData.image
                                    color: Theme.textDim
                                    font.family: Theme.monoFont
                                    font.pixelSize: 11
                                }
                            }
                        }
                    }
                }

                // ------------------------------------------------------- update
                Section { text: root.selected ? qsTr("Update %1").arg(root.selected.title) : qsTr("Select a board") }
                Hint {
                    visible: root.selected !== null
                    text: !root.selected ? ""
                        : root.selected.kind === "main"
                          ? qsTr("Uses the STM32 ROM bootloader on the controller's USB port (FT230X). The controller "
                               + "switches the gantry outputs off, restarts into the bootloader, is erased, written, "
                               + "verified and reconnected.")
                          : root.selected.kind === "bootloader"
                            ? qsTr("Written over CAN through the main controller. A bootloader does not tell which "
                                 + "board it is on: use the gantry or the reference board image, as fitted.")
                            : qsTr("Written over CAN through the main controller: the board restarts into its "
                                 + "bootloader, is erased, written, verified and started again.")
                }

                Caption { text: qsTr("Image"); visible: root.selected !== null }
                TextField {
                    id: imagePath
                    visible: root.selected !== null
                    Layout.fillWidth: true
                    placeholderText: root.selected && root.selected.image ? root.selected.image : qsTr("firmware image (.bin)")
                }
                Button { text: qsTr("Browse…"); visible: root.selected !== null; onClicked: imageFile.open() }

                Caption { text: qsTr("Port"); visible: root.selected && root.selected.kind === "main" }
                ComboBox {
                    id: mainPort
                    visible: root.selected && root.selected.kind === "main"
                    Layout.fillWidth: true
                    editable: true
                    model: App.machine.availablePorts
                    Component.onCompleted: {
                        const i = find(App.machine.linkName)
                        if (i >= 0) currentIndex = i
                    }
                }
                Button {
                    text: qsTr("Refresh")
                    visible: root.selected && root.selected.kind === "main"
                    onClicked: App.machine.refreshPorts()
                }

                Item { Layout.preferredWidth: 1; visible: root.selected && root.selected.kind === "main" }
                CheckBox {
                    id: inBootloader
                    visible: root.selected && root.selected.kind === "main"
                    Layout.columnSpan: 2
                    checked: !App.machine.connected
                    text: qsTr("Controller is already in the ROM bootloader (BOOT0 bridged, recovery)")
                }

                Item { Layout.preferredWidth: 1; visible: root.selected !== null }
                Button {
                    visible: root.selected !== null
                    Layout.columnSpan: 2
                    text: qsTr("Update")
                    highlighted: true
                    enabled: root.selected !== null && imagePath.text.length > 0 && !App.runner.running
                             && (root.selected.kind === "main" ? (inBootloader.checked || App.machine.connected)
                                                               : App.machine.connected)
                    onClicked: {
                        root.result = ""
                        App.updater.updateDevice(root.selected, imagePath.text, mainPort.editText, inBootloader.checked)
                    }
                }
            }
        }

        // ------------------------------------------------------ progress
        ColumnLayout {
            Layout.fillWidth: true
            Layout.margins: 12
            spacing: 6
            ProgressBar {
                Layout.fillWidth: true
                value: App.updater.progress
                visible: App.updater.busy || root.result.length > 0
            }
            RowLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    text: App.updater.busy ? App.updater.stage : root.result
                    color: App.updater.busy || root.resultOk ? Theme.text : Theme.error
                }
                Label {
                    visible: App.runner.running
                    text: qsTr("Not available while a test is running")
                    color: Theme.error
                }
                Button {
                    text: qsTr("Cancel")
                    visible: App.updater.busy
                    onClicked: App.updater.cancel()
                }
                Button {
                    text: qsTr("Close")
                    enabled: !App.updater.busy
                    onClicked: root.close()
                }
            }
        }
    }
}
