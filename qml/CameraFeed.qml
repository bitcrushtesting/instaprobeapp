// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
import QtQuick
import QtQuick.Controls
import QtMultimedia
import Instaprobe

PanelFrame {
    id: root
    property int head: 0
    property bool active: false
    signal selected()

    readonly property HeadCamera camera: App.camera(head)
    readonly property HeadState state: App.machine.head(head)
    readonly property color headColor: Theme.headColors[head]

    title: (App.settings.headNames[head] ?? ("Head " + (head + 1))) + (camera ? " · " + camera.deviceName : "")
    accentColor: headColor
    border.color: active ? headColor : Theme.border

    leftTools: [
        IconButton {
            iconSize: root.toolSize
            iconSource: root.camera && root.camera.active ? "qrc:/icons/white/videocam.svg" : "qrc:/icons/white/videocam-off.svg"
            tooltip: qsTr("Camera on/off")
            onIconClicked: root.camera.active = !root.camera.active
        }
    ]
    rightTools: [
        IconButton {
            iconSize: root.toolSize
            visible: App.machine.connected
            iconSource: root.state && root.state.light ? "qrc:/icons/white/flash.svg" : "qrc:/icons/white/flash-off.svg"
            tooltip: qsTr("Probe head light on/off")
            onIconClicked: App.machine.setLight(root.head, !root.state.light)
        },
        IconButton {
            iconSize: root.toolSize
            iconSource: "qrc:/icons/white/scan-circle.svg"
            tooltip: qsTr("Detect pad")
            onIconClicked: root.camera.detect()
        }
    ]

    Component.onCompleted: camera.videoSink = video.videoSink
    Component.onDestruction: if (camera && camera.videoSink === video.videoSink) camera.videoSink = null

    Rectangle {
        anchors.fill: parent
        color: "black"
    }

    VideoOutput {
        id: video
        anchors.fill: parent
        fillMode: VideoOutput.PreserveAspectFit
    }

    // Overlay in the coordinate system of the displayed video.
    Item {
        id: overlay
        x: video.contentRect.x
        y: video.contentRect.y
        width: video.contentRect.width
        height: video.contentRect.height

        // Crosshair at the optical centre.
        Rectangle { x: parent.width / 2 - 0.5; y: 0; width: 1; height: parent.height; color: root.headColor; opacity: 0.6 }
        Rectangle { x: 0; y: parent.height / 2 - 0.5; width: parent.width; height: 1; color: root.headColor; opacity: 0.6 }
        Rectangle {
            anchors.centerIn: parent
            width: 24; height: 24; radius: 12
            color: "transparent"
            border.color: root.headColor
            border.width: 1
        }

        // Last pad detection.
        Rectangle {
            visible: root.camera && root.camera.detectionFound
            readonly property real d: root.camera ? Math.max(8, root.camera.detectionDiameter * overlay.width) : 0
            x: root.camera ? root.camera.detectionCenter.x * overlay.width - d / 2 : 0
            y: root.camera ? root.camera.detectionCenter.y * overlay.height - d / 2 : 0
            width: d; height: d; radius: d / 2
            color: "transparent"
            border.color: Theme.pass
            border.width: 2
        }
    }

    Column {
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: 6
        spacing: 2
        Label {
            visible: root.camera && root.camera.detectionFound
            text: root.camera ? qsTr("pad Δ %1, %2 mm").arg(root.camera.detectionOffsetMm.x.toFixed(3)).arg(root.camera.detectionOffsetMm.y.toFixed(3)) : ""
            color: Theme.pass
            font.family: Theme.monoFont
            font.pixelSize: 11
            style: Text.Outline; styleColor: "black"
        }
        Label {
            text: root.state ? "X %1  Y %2%3".arg(root.state.x.toFixed(3)).arg(root.state.y.toFixed(3)).arg(root.state.probeDown ? "  ▼" : "") : ""
            font.family: Theme.monoFont
            font.pixelSize: 11
            style: Text.Outline; styleColor: "black"
        }
    }

    Label {
        anchors.centerIn: parent
        visible: root.camera && root.camera.errorString !== ""
        text: root.camera ? root.camera.errorString : ""
        color: Theme.error
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton
        onClicked: root.selected()
        // Double-click: move so that the clicked spot becomes the image centre.
        onDoubleClicked: (mouse) => {
            if (!App.machine.connected || App.runner.running || !root.state)
                return
            const cfg = App.settings.config.heads[root.head]
            if (overlay.width <= 0 || video.sourceRect.width <= 0)
                return
            // Offset in camera pixels (the same pixels mmPerPixel is calibrated for).
            const px = (mouse.x - overlay.x - overlay.width / 2) / overlay.width * video.sourceRect.width
            const py = (mouse.y - overlay.y - overlay.height / 2) / overlay.height * video.sourceRect.height
            const r = cfg.cameraRotationDeg * Math.PI / 180
            const mx = px * cfg.mmPerPixel, my = -py * cfg.mmPerPixel
            App.machine.jog(root.head, Math.cos(r) * mx - Math.sin(r) * my, Math.sin(r) * mx + Math.cos(r) * my)
        }
    }
}
