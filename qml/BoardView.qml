// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
import QtQuick
import QtQuick.Controls
import Instaprobe

// Top view of the board in board coordinates (KiCad, Y up), with test point
// results and the live head positions.
PanelFrame {
    id: root
    title: qsTr("Board")
    property int activeHead: 0

    property real zoom: 1.0
    property point pan: Qt.point(0, 0)
    property bool showLabels: false
    property bool showTop: true
    property bool showBottom: true

    readonly property rect bounds: App.boardBounds
    readonly property real baseScale: Math.min(canvas.width / bounds.width, canvas.height / bounds.height) * 0.95
    readonly property real scale: baseScale * zoom

    // Keyboard shortcuts (Ctrl+B, Ctrl+0, Ctrl++ / Ctrl+-)
    function toggleLabels() { showLabels = !showLabels; canvas.requestPaint() }
    function fit() { zoom = 1; pan = Qt.point(0, 0) }
    function zoomBy(f) { zoom = Math.max(0.2, Math.min(80, zoom * f)) }

    function toScreen(bx, by) {
        return Qt.point(canvas.width / 2 + (bx - (bounds.x + bounds.width / 2)) * scale + pan.x,
                        canvas.height / 2 - (by - (bounds.y + bounds.height / 2)) * scale + pan.y)
    }
    function toBoard(sx, sy) {
        return Qt.point((sx - canvas.width / 2 - pan.x) / scale + bounds.x + bounds.width / 2,
                        -(sy - canvas.height / 2 - pan.y) / scale + bounds.y + bounds.height / 2)
    }
    function nearestPoint(sx, sy) {
        const pts = App.boardPoints
        let best = -1, bestD = 15 * 15
        for (let i = 0; i < pts.length; ++i) {
            const p = toScreen(pts[i].x, pts[i].y)
            const d = (p.x - sx) * (p.x - sx) + (p.y - sy) * (p.y - sy)
            if (d < bestD) { bestD = d; best = i }
        }
        return best
    }

    rightTools: [
        IconButton {
            iconSize: root.toolSize
            iconSource: "qrc:/icons/white/list.svg"
            tooltip: qsTr("Toggle labels")
            onIconClicked: root.toggleLabels()
        },
        IconButton {
            iconSize: root.toolSize
            iconSource: "qrc:/icons/white/reload-circle.svg"
            tooltip: qsTr("Fit board")
            onIconClicked: root.fit()
        }
    ]

    onScaleChanged: canvas.requestPaint()
    onPanChanged: canvas.requestPaint()

    Connections {
        target: App
        function onBoardChanged() { canvas.requestPaint() }
        function onResultsChanged() { canvas.requestPaint() }
        function onSelectedPointChanged() { canvas.requestPaint() }
    }

    Canvas {
        id: canvas
        anchors.fill: parent
        renderStrategy: Canvas.Cooperative
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()

        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.fillStyle = Theme.panel
            ctx.fillRect(0, 0, width, height)
            if (App.testPoints.count === 0) {
                ctx.fillStyle = Theme.textDim
                ctx.font = "14px sans-serif"
                ctx.textAlign = "center"
                ctx.fillText(qsTr("Import a KiCad IPC-D-356 or position file"), width / 2, height / 2)
                return
            }
            // Board extent
            const a = root.toScreen(root.bounds.x, root.bounds.y + root.bounds.height)
            const b = root.toScreen(root.bounds.x + root.bounds.width, root.bounds.y)
            ctx.fillStyle = Theme.boardMask
            ctx.fillRect(a.x, a.y, b.x - a.x, b.y - a.y)
            ctx.strokeStyle = "#2b6b45"
            ctx.strokeRect(a.x, a.y, b.x - a.x, b.y - a.y)

            const pts = App.boardPoints
            const st = App.pointStatus
            ctx.font = "10px sans-serif"
            ctx.textAlign = "left"
            for (let i = 0; i < pts.length; ++i) {
                const p = pts[i]
                if ((p.side === 0 && !root.showTop) || (p.side === 1 && !root.showBottom))
                    continue
                const s = root.toScreen(p.x, p.y)
                const r = Math.max(2.5, p.size * root.scale / 2)
                const base = p.side === 1 ? Theme.padBottom : Theme.padTop
                ctx.globalAlpha = p.enabled ? 1.0 : 0.3
                ctx.fillStyle = Theme.pointColor(st[i] ?? 0, base)
                ctx.beginPath()
                if (p.side === 1) {
                    ctx.rect(s.x - r, s.y - r, 2 * r, 2 * r)  // bottom pads drawn square
                } else {
                    ctx.arc(s.x, s.y, r, 0, 2 * Math.PI)
                }
                ctx.fill()
                if (i === App.selectedPoint) {
                    ctx.strokeStyle = "white"
                    ctx.lineWidth = 2
                    ctx.beginPath()
                    ctx.arc(s.x, s.y, r + 4, 0, 2 * Math.PI)
                    ctx.stroke()
                    ctx.lineWidth = 1
                }
                if (root.showLabels || i === App.selectedPoint) {
                    ctx.fillStyle = "#e0e0e0"
                    ctx.fillText(p.label + (p.net ? " " + p.net : ""), s.x + r + 3, s.y + 3)
                }
            }
            ctx.globalAlpha = 1.0
        }
    }

    // Head markers, kept out of the canvas so motion does not trigger full repaints.
    Item {
        id: heads
        anchors.fill: parent
        Repeater {
            model: App.settings.headCount
            Item {
                id: marker
                required property int index
                readonly property var hs: App.machine.head(index)
                readonly property var off: App.settings.config.heads[index].cameraOffset
                readonly property point tip: (App.alignmentRotation, App.alignmentOffset, root.scale, root.pan,
                                              root.toScreenFromMachine(hs.x, hs.y))
                readonly property point cam: (App.alignmentRotation, App.alignmentOffset, root.scale, root.pan,
                                              root.toScreenFromMachine(hs.x + off.x, hs.y + off.y))
                readonly property color c: Theme.headColors[index]
                // Probe tip
                Rectangle {
                    x: marker.tip.x - width / 2; y: marker.tip.y - height / 2
                    width: marker.hs.probeDown ? 10 : 14; height: width; radius: width / 2
                    color: marker.hs.probeDown ? marker.c : "transparent"
                    border.color: marker.c; border.width: 2
                }
                Label {
                    x: marker.tip.x + 9; y: marker.tip.y - 18
                    text: "H" + (marker.index + 1)
                    color: marker.c
                    font.bold: true
                    font.pixelSize: 11
                }
                // Camera centre
                Rectangle {
                    x: marker.cam.x - 6; y: marker.cam.y - 6
                    width: 12; height: 12
                    color: "transparent"
                    border.color: marker.c
                    opacity: root.activeHead === marker.index ? 0.9 : 0.4
                }
            }
        }
    }

    function toScreenFromMachine(mx, my) {
        const b = App.machineToBoard(mx, my)
        return toScreen(b.x, b.y)
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        hoverEnabled: true
        property point last
        property bool dragged: false
        onPressed: (m) => { last = Qt.point(m.x, m.y); dragged = false }
        onPositionChanged: (m) => {
            if (pressed) {
                const dx = m.x - last.x, dy = m.y - last.y
                if (Math.abs(dx) + Math.abs(dy) > 2) dragged = true
                if (dragged) {
                    root.pan = Qt.point(root.pan.x + dx, root.pan.y + dy)
                    last = Qt.point(m.x, m.y)
                }
            }
            const b = root.toBoard(m.x, m.y)
            cursorLabel.text = "%1, %2".arg(b.x.toFixed(2)).arg(b.y.toFixed(2))
        }
        onClicked: (m) => {
            if (dragged) return
            App.selectedPoint = root.nearestPoint(m.x, m.y)
            if (m.button === Qt.RightButton && App.selectedPoint >= 0)
                pointMenu.popup()
        }
        onDoubleClicked: (m) => {
            const i = root.nearestPoint(m.x, m.y)
            if (i >= 0 && App.machine.connected && !App.runner.running)
                App.moveCameraToPoint(root.activeHead, i)
        }
        onWheel: (w) => {
            const f = w.angleDelta.y > 0 ? 1.15 : 1 / 1.15
            const nz = Math.max(0.2, Math.min(80, root.zoom * f))
            // Keep the point under the cursor fixed.
            const k = nz / root.zoom
            root.pan = Qt.point((root.pan.x - (w.x - canvas.width / 2)) * k + (w.x - canvas.width / 2),
                                (root.pan.y - (w.y - canvas.height / 2)) * k + (w.y - canvas.height / 2))
            root.zoom = nz
        }
    }

    Menu {
        id: pointMenu
        readonly property bool can: App.machine.connected && !App.runner.running
        MenuItem { text: qsTr("Camera of H%1 to point").arg(root.activeHead + 1); enabled: pointMenu.can; onTriggered: App.moveCameraToPoint(root.activeHead, App.selectedPoint) }
        MenuItem { text: qsTr("Probe of H%1 to point").arg(root.activeHead + 1); enabled: pointMenu.can; onTriggered: App.moveProbeToPoint(root.activeHead, App.selectedPoint) }
    }

    Row {
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: 6
        spacing: 10
        CheckBox { text: qsTr("Top"); checked: root.showTop; onToggled: { root.showTop = checked; canvas.requestPaint() } }
        CheckBox { text: qsTr("Bottom"); checked: root.showBottom; onToggled: { root.showBottom = checked; canvas.requestPaint() } }
    }
    Label {
        id: cursorLabel
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 8
        color: Theme.textDim
        font.family: Theme.monoFont
        font.pixelSize: 11
    }
}
