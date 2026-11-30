// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Instaprobe

ToolBar {
    id: root
    property int activeHead: 0
    property bool notificationsEnabled: true
    property bool tablesVisible: true
    readonly property var head: App.machine.head(activeHead)
    readonly property int buttonSize: 20

    height: 26
    background: Rectangle { color: "#141414" }

    component Separator: Rectangle {
        Layout.preferredHeight: root.height * 0.6
        Layout.preferredWidth: 1
        color: "#3f3f3f"
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        spacing: 12

        Label {
            text: App.runner.running ? (App.runner.paused ? qsTr("Paused") : (App.runner.mode === TestRunner.Learn ? qsTr("Learning") : qsTr("Testing")))
                                     : (App.machine.connected ? qsTr("Manual") : qsTr("Offline"))
            color: App.runner.running ? Theme.accent : Theme.text
            font.bold: true
        }
        Separator {}
        Label {
            text: App.aligned ? qsTr("Aligned: %1°, residual %2 mm").arg(App.alignmentRotation.toFixed(3)).arg(App.alignmentRms.toFixed(3))
                              : qsTr("Board not aligned (nominal placement)")
            color: App.aligned ? (App.alignmentRms > 0.2 ? Theme.error : Theme.text) : Theme.error
        }
        Item { Layout.fillWidth: true }

        Rectangle { width: 10; height: 10; radius: 2; color: Theme.headColors[root.activeHead] }
        Label {
            text: root.head ? qsTr("%1  X %2  Y %3  %4")
                              .arg(App.settings.headNames[root.activeHead] ?? "")
                              .arg(root.head.x.toFixed(3)).arg(root.head.y.toFixed(3))
                              .arg(root.head.probeDown ? qsTr("▼ down") : qsTr("▲ up"))
                            : ""
            font.family: Theme.monoFont
        }
        Separator {}
        Label {
            readonly property var offset: App.settings.config.heads[root.activeHead].cameraOffset
            readonly property point cam: root.head ? Qt.point(root.head.x + offset.x, root.head.y + offset.y) : Qt.point(0, 0)
            // Re-evaluated when the alignment changes.
            readonly property point board: (App.alignmentRotation, App.alignmentOffset, App.alignmentMirrored,
                                            App.machineToBoard(cam.x, cam.y))
            text: qsTr("camera @ board X %1  Y %2").arg(board.x.toFixed(2)).arg(board.y.toFixed(2))
            font.family: Theme.monoFont
            color: Theme.textDim
        }
        Separator {}
        ToolButton {
            icon.source: root.notificationsEnabled ? "qrc:/icons/white/notifications-outline.svg" : "qrc:/icons/white/notifications-off-circle.svg"
            display: AbstractButton.IconOnly
            padding: 2
            Layout.preferredHeight: root.buttonSize
            Layout.preferredWidth: root.buttonSize
            ToolTip.visible: hovered
            ToolTip.text: qsTr("Toggle notifications")
            onClicked: root.notificationsEnabled = !root.notificationsEnabled
        }
        ToolButton {
            icon.source: "qrc:/icons/white/list.svg"
            display: AbstractButton.IconOnly
            padding: 2
            Layout.preferredHeight: root.buttonSize
            Layout.preferredWidth: root.buttonSize
            ToolTip.visible: hovered
            ToolTip.text: qsTr("Toggle tables")
            onClicked: root.tablesVisible = !root.tablesVisible
        }
    }
}
