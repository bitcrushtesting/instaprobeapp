// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Instaprobe

// Controller self-test, production data and the CAN nodes it knows about.
Popup {
    id: root
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(720, parent.width - 40)
    height: Math.min(640, parent.height - 40)
    modal: true
    padding: 1
    background: Rectangle { color: "#161616"; border.color: "#3a3a3a"; radius: 6 }
    Overlay.modal: Rectangle { color: "#b0000000" }

    property string verdict: ""
    property var checks: []
    property var pdb: ({})
    property string pdbError: ""
    property var nodes: []
    property string nodesState: ""
    property bool nodesSupported: true

    function refresh() {
        verdict = ""
        checks = []
        App.machine.runSelfTest()
        App.machine.readProductionData()
        App.machine.listNodes()
    }
    onOpened: refresh()

    function statusColor(s) {
        return s === "pass" ? Theme.pass : s === "warn" ? Theme.error : s === "fail" ? Theme.fail : Theme.textDim
    }

    Connections {
        target: App.machine
        function onSelfTestFinished(ok, verdict, checks) {
            root.verdict = ok ? verdict : qsTr("not available: %1").arg(verdict)
            root.checks = checks
        }
        function onProductionDataRead(ok, data, error) {
            root.pdb = ok ? data : ({})
            root.pdbError = ok ? "" : error
        }
        function onNodesListed(ok, nodes, state) {
            root.nodesSupported = ok
            root.nodes = ok ? nodes : []
            root.nodesState = state
        }
        function onConnectedChanged() {
            if (root.opened && App.machine.connected)
                root.refresh()
        }
    }

    component Section: Label { font.pixelSize: 15; font.bold: true; Layout.topMargin: 10 }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        ToolBar {
            Layout.fillWidth: true
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 20
                Label { text: qsTr("Machine diagnostics"); font.pixelSize: 20; Layout.fillWidth: true }
                Button { text: qsTr("Refresh"); enabled: App.machine.connected; onClicked: root.refresh() }
                ToolButton {
                    icon.source: "qrc:/icons/white/close-circle-outline.svg"
                    display: AbstractButton.IconOnly
                    onClicked: root.close()
                }
            }
        }

        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            contentHeight: content.implicitHeight + content.y + 24

            ColumnLayout {
                id: content
                width: parent.width - 40
                x: 20; y: 8
                spacing: 4

                Label {
                    visible: !App.machine.connected
                    text: qsTr("Connect to the controller first.")
                    color: Theme.error
                }

                // ---- self-test
                Section { text: qsTr("Self-test") }
                Label {
                    text: root.verdict === "" ? qsTr("running…") : root.verdict.toUpperCase()
                    font.bold: true
                    color: root.statusColor(root.verdict)
                }
                Repeater {
                    model: root.checks
                    RowLayout {
                        required property var modelData
                        spacing: 12
                        Label { text: modelData.name; color: Theme.textDim; Layout.preferredWidth: 80 }
                        Label { text: modelData.status; color: root.statusColor(modelData.status); Layout.preferredWidth: 44 }
                        Label { text: modelData.detail; color: Theme.text; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                    }
                }

                // ---- production data
                Section { text: qsTr("Main controller") }
                GridLayout {
                    columns: 2
                    columnSpacing: 12
                    visible: root.pdbError === ""
                    Label { text: qsTr("Serial number"); color: Theme.textDim }
                    Label { text: root.pdb.serial ?? "" ; font.family: Theme.monoFont }
                    Label { text: qsTr("Product"); color: Theme.textDim }
                    Label { text: root.pdb.product ?? "" }
                    Label { text: qsTr("Hardware revision"); color: Theme.textDim }
                    Label { text: root.pdb.hw_rev ?? "" }
                    Label { text: qsTr("Production date"); color: Theme.textDim }
                    Label { text: root.pdb.date ?? "" }
                    Label { text: qsTr("Firmware"); color: Theme.textDim }
                    Label { text: App.machine.firmware }
                }
                Label {
                    visible: root.pdbError !== ""
                    text: qsTr("No production data: %1").arg(root.pdbError)
                    color: Theme.textDim
                }

                // ---- CAN nodes
                RowLayout {
                    Layout.fillWidth: true
                    Section { text: qsTr("CAN nodes"); Layout.fillWidth: true }
                    Button {
                        text: qsTr("Discover again")
                        enabled: App.machine.connected && root.nodesSupported && !App.runner.running
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("All boards drop their node id and announce themselves again. Not possible while anything moves.")
                        onClicked: App.machine.rediscoverNodes()
                    }
                }
                Label {
                    visible: !root.nodesSupported
                    text: qsTr("This controller firmware does not list its nodes. Update the main controller.")
                    color: Theme.textDim
                }
                Label {
                    visible: root.nodesSupported && root.nodesState === "discovering"
                    text: qsTr("Discovery is still running…")
                    color: Theme.error
                }
                RowLayout {
                    visible: root.nodesSupported
                    spacing: 14
                    Label { text: qsTr("Node"); color: Theme.textDim; Layout.preferredWidth: 36 }
                    Label { text: qsTr("Type"); color: Theme.textDim; Layout.preferredWidth: 110 }
                    Label { text: qsTr("Position"); color: Theme.textDim; Layout.preferredWidth: 60 }
                    Label { text: qsTr("Firmware"); color: Theme.textDim; Layout.preferredWidth: 70 }
                    Label { text: qsTr("UID"); color: Theme.textDim; Layout.preferredWidth: 90 }
                    Label { text: qsTr("Status"); color: Theme.textDim }
                }
                Repeater {
                    model: root.nodesSupported ? root.nodes : []
                    RowLayout {
                        required property var modelData
                        spacing: 14
                        Label { text: modelData.node; color: Theme.text; font.family: Theme.monoFont; Layout.preferredWidth: 36 }
                        Label {
                            color: Theme.text
                            Layout.preferredWidth: 110
                            text: modelData.type === "gantry" ? qsTr("gantry")
                                : modelData.type === "probe" ? qsTr("probe head")
                                : modelData.type === "measure" ? qsTr("reference board") : modelData.type
                        }
                        Label { text: modelData.position ?? ""; color: Theme.text; Layout.preferredWidth: 60 }
                        Label { text: modelData.firmware; color: Theme.text; font.family: Theme.monoFont; Layout.preferredWidth: 70 }
                        Label { text: modelData.uid; color: Theme.text; font.family: Theme.monoFont; Layout.preferredWidth: 90 }
                        Label {
                            text: modelData.alive ? qsTr("ok") : qsTr("not responding")
                            color: modelData.alive ? Theme.pass : Theme.fail
                        }
                    }
                }
            }
        }
    }
}
