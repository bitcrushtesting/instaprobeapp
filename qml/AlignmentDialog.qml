// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Instaprobe

// Board alignment: centre a head camera on known test points, record their
// machine positions, fit the board transform. Non-modal so that cameras and
// jog controls stay usable.
Popup {
    id: root
    property int activeHead: 0
    signal activeHeadSelected(int head)

    parent: Overlay.overlay
    x: parent.width - width - 20
    y: 60
    width: 440
    height: Math.min(parent.height - 100, content.implicitHeight + 24)
    modal: false
    focus: false
    closePolicy: Popup.CloseOnEscape
    padding: 12

    readonly property var camera: App.camera(activeHead)
    readonly property var labels: App.boardPoints.map(p => p.label + (p.net ? "  (" + p.net + ")" : ""))
    readonly property bool canMove: App.machine.connected && !App.runner.running

    background: Rectangle { color: "#161616"; border.color: Theme.accent; radius: 4 }

    onOpened: {
        const s = App.suggestAlignmentPoints()
        if (s.length > 0) pointA.currentIndex = s[0]
        if (s.length > 1) pointB.currentIndex = s[1]
    }

    component RefRow: RowLayout {
        id: row
        property alias currentIndex: box.currentIndex
        property string caption
        Layout.fillWidth: true
        Label { text: row.caption; font.bold: true; Layout.preferredWidth: 18 }
        ComboBox {
            id: box
            Layout.fillWidth: true
            model: root.labels
        }
        Button {
            text: qsTr("Go")
            enabled: root.canMove && box.currentIndex >= 0
            ToolTip.visible: hovered
            ToolTip.text: qsTr("Move the camera of the active head to the expected position")
            onClicked: App.moveCameraToPoint(root.activeHead, box.currentIndex)
        }
        Button {
            text: qsTr("Record")
            highlighted: true
            enabled: App.machine.connected && box.currentIndex >= 0
            ToolTip.visible: hovered
            ToolTip.text: qsTr("Detect the pad and record its machine position")
            onClicked: {
                root.camera.detect()
                if (!App.addAlignmentReference(box.currentIndex, root.activeHead, true))
                    manualConfirm.openFor(box.currentIndex)
            }
        }
    }

    ColumnLayout {
        id: content
        anchors.fill: parent
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            Label { text: qsTr("Board alignment"); font.bold: true; font.pixelSize: 16; Layout.fillWidth: true }
            IconButton {
                iconSize: 20
                iconSource: "qrc:/icons/white/close-circle-outline.svg"
                onIconClicked: root.close()
            }
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textDim
            text: qsTr("1. Pick two test points far apart.  2. Press Go, then jog (or double-click the camera image) until the pad is under the crosshair.  "
                     + "3. Press Record: the camera detects the pad centre.  4. Compute. More points improve the fit.")
        }

        RowLayout {
            Layout.fillWidth: true
            Label { text: qsTr("Camera of") }
            Repeater {
                model: App.settings.headCount
                Button {
                    required property int index
                    text: "H" + (index + 1)
                    checkable: true
                    checked: root.activeHead === index
                    onClicked: root.activeHeadSelected(index)
                }
            }
            Item { Layout.fillWidth: true }
            Label {
                visible: root.camera && root.camera.detectionFound
                text: root.camera ? "Δ %1, %2".arg(root.camera.detectionOffsetMm.x.toFixed(3)).arg(root.camera.detectionOffsetMm.y.toFixed(3)) : ""
                color: Theme.pass
                font.family: Theme.monoFont
            }
        }

        RefRow { id: pointA; caption: "A" }
        RefRow { id: pointB; caption: "B" }
        RefRow { id: pointC; caption: "+"; currentIndex: -1 }

        // Recorded references
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.max(40, refList.contentHeight + 8)
            color: Theme.panel
            border.color: Theme.border
            ListView {
                id: refList
                anchors.fill: parent
                anchors.margins: 4
                interactive: false
                model: App.alignmentReferences
                delegate: RowLayout {
                    required property var modelData
                    required property int index
                    width: refList.width
                    Label { text: modelData.label; Layout.preferredWidth: 80; font.bold: true }
                    Label {
                        text: "%1, %2".arg(modelData.mx.toFixed(3)).arg(modelData.my.toFixed(3))
                        font.family: Theme.monoFont
                        Layout.fillWidth: true
                    }
                    Label {
                        text: qsTr("Δ %1 mm").arg(modelData.residual.toFixed(3))
                        color: modelData.residual > 0.2 ? Theme.error : Theme.textDim
                        font.family: Theme.monoFont
                    }
                    IconButton {
                        iconSize: 16
                        iconSource: "qrc:/icons/white/remove-circle.svg"
                        onIconClicked: App.removeAlignmentReference(index)
                    }
                }
                Label {
                    anchors.centerIn: parent
                    visible: refList.count === 0
                    text: qsTr("No reference recorded")
                    color: Theme.textDim
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Button {
                text: qsTr("Compute")
                highlighted: true
                enabled: App.alignmentReferences.length > 0
                onClicked: App.computeAlignment()
            }
            Button { text: qsTr("Clear"); onClicked: App.clearAlignment() }
            Button {
                text: qsTr("Nominal")
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Reset to the nominal placement from Settings ▸ Machine ▸ board origin")
                onClicked: App.resetNominalAlignment()
            }
            Item { Layout.fillWidth: true }
        }
        Label {
            Layout.fillWidth: true
            text: App.aligned
                  ? qsTr("Rotation %1°, offset %2 / %3 mm, residual %4 mm")
                        .arg(App.alignmentRotation.toFixed(3)).arg(App.alignmentOffset.x.toFixed(3))
                        .arg(App.alignmentOffset.y.toFixed(3)).arg(App.alignmentRms.toFixed(3))
                  : qsTr("Not aligned: using nominal placement")
            color: App.aligned ? Theme.pass : Theme.error
            wrapMode: Text.WordWrap
        }
    }

    // When no pad was detected the operator may accept the crosshair position.
    Dialog {
        id: manualConfirm
        property int point: -1
        function openFor(p) { point = p; open() }
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        title: qsTr("No pad detected")
        standardButtons: Dialog.Yes | Dialog.No
        Label { text: qsTr("Use the crosshair position as the pad centre?") }
        onAccepted: App.addAlignmentReference(point, root.activeHead, false)
    }
}
