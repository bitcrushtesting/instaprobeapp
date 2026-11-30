// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
import QtQuick
import QtQuick.Layouts
import Instaprobe

// One camera feed per configured head: 1x1, 2x1, or 2x2.
Item {
    id: root
    property int activeHead: 0
    signal activeHeadSelected(int head)

    readonly property int count: App.settings.headCount

    GridLayout {
        anchors.fill: parent
        columns: root.count === 1 ? 1 : 2
        rowSpacing: 2
        columnSpacing: 2

        Repeater {
            model: root.count
            CameraFeed {
                required property int index
                head: index
                active: root.activeHead === index
                Layout.fillWidth: true
                Layout.fillHeight: true
                // With three heads the third feed spans the bottom row.
                Layout.columnSpan: root.count === 3 && index === 2 ? 2 : 1
                onSelected: root.activeHeadSelected(index)
            }
        }
    }
}
