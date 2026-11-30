// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Instaprobe

Rectangle {
    id: root
    property int activeHead: 0
    signal activeHeadSelected(int head)
    // For keyboard shortcuts: jog() and stepSize.
    readonly property alias controlPanel: controlPanel

    color: "#050505"
    border.color: "#151515"
    border.width: 1

    ScrollView {
        anchors.fill: parent
        contentWidth: availableWidth
        clip: true

        ColumnLayout {
            width: parent.width
            spacing: 0

            RunPanel {
                Layout.fillWidth: true
            }
            ControlPanel {
                id: controlPanel
                Layout.fillWidth: true
                activeHead: root.activeHead
                onActiveHeadSelected: (h) => root.activeHeadSelected(h)
            }
            MeasurementPanel {
                Layout.fillWidth: true
            }
        }
    }
}
