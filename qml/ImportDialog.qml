// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Instaprobe

Dialog {
    id: root
    title: qsTr("Import test points from KiCad")
    modal: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: 560
    standardButtons: Dialog.Ok | Dialog.Cancel

    property url file
    readonly property bool isCsv: file.toString().toLowerCase().endsWith(".csv")

    Settings {
        id: persisted
        category: "import"
        property string filter: "^TP\\d+"
        property bool includeVias: false
        property url lastFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textDim
            text: qsTr("Preferred: IPC-D-356 netlist (File ▸ Fabrication Outputs ▸ IPC-D-356, or <tt>kicad-cli pcb export ipcd356</tt>). "
                     + "It carries nets, pad sizes and sides. Position files (<tt>kicad-cli pcb export pos --format csv</tt>) "
                     + "carry no nets; the footprint value is used as net name.")
            textFormat: Text.StyledText
        }

        RowLayout {
            Layout.fillWidth: true
            TextField {
                Layout.fillWidth: true
                readOnly: true
                text: root.file.toString() !== "" ? decodeURIComponent(root.file.toString().replace("file://", "")) : ""
                placeholderText: qsTr("Select a .d356, .ipc, .csv or .json file")
            }
            Button {
                text: qsTr("Browse…")
                onClicked: fileDialog.open()
            }
        }

        GroupBox {
            title: qsTr("Which pads")
            Layout.fillWidth: true
            ColumnLayout {
                anchors.fill: parent
                RadioButton {
                    id: tpOnly
                    text: qsTr("Test point footprints only (TP*)")
                    checked: persisted.filter === "^TP\\d+"
                    onToggled: if (checked) filterField.text = "^TP\\d+"
                }
                RadioButton {
                    id: allPads
                    text: qsTr("All pads")
                    checked: persisted.filter === ""
                    onToggled: if (checked) filterField.text = ""
                }
                RadioButton {
                    id: custom
                    text: qsTr("References matching")
                    checked: !tpOnly.checked && !allPads.checked
                }
                TextField {
                    id: filterField
                    Layout.fillWidth: true
                    enabled: custom.checked
                    text: persisted.filter
                    placeholderText: qsTr("regular expression, e.g. %1").arg("^(TP|J)\\d+")
                    font.family: Theme.monoFont
                }
                CheckBox {
                    id: viasBox
                    text: qsTr("Include vias as test points")
                    checked: persisted.includeVias
                    enabled: !root.isCsv
                }
            }
        }

        GroupBox {
            title: qsTr("Position CSV")
            Layout.fillWidth: true
            visible: root.isCsv
            ColumnLayout {
                CheckBox { id: inchBox; text: qsTr("Coordinates are in inches") }
                CheckBox { id: valueNetBox; text: qsTr("Use footprint value as net name"); checked: true }
            }
        }

        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            visible: App.testSteps.count > 0
            color: Theme.error
            text: qsTr("Importing replaces the current test points and tests.")
        }
    }

    FileDialog {
        id: fileDialog
        title: qsTr("Select KiCad export")
        currentFolder: persisted.lastFolder
        nameFilters: [qsTr("KiCad exports (*.d356 *.ipc *.356 *.csv *.json)"), qsTr("All files (*)")]
        onAccepted: {
            root.file = selectedFile
            persisted.lastFolder = currentFolder
        }
    }

    onOpened: if (root.file.toString() === "") fileDialog.open()
    onAccepted: {
        if (root.file.toString() === "")
            return
        const filter = allPads.checked ? "" : (tpOnly.checked ? "^TP\\d+" : filterField.text)
        persisted.filter = filter
        persisted.includeVias = viasBox.checked
        App.importBoard(root.file, filter, viasBox.checked, inchBox.checked, valueNetBox.checked)
    }
}
