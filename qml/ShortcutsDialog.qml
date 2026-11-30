// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Instaprobe

// Keyboard shortcut overview (F1).
Dialog {
    id: root
    property var shortcuts   // KeyboardShortcuts
    title: qsTr("Keyboard shortcuts")
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(860, parent.width - 60)
    height: Math.min(640, parent.height - 60)
    modal: true
    standardButtons: Dialog.Close

    ScrollView {
        anchors.fill: parent
        contentWidth: availableWidth
        GridLayout {
            width: parent.width
            columns: width > 640 ? 2 : 1
            columnSpacing: 28
            rowSpacing: 18
            Repeater {
                model: root.shortcuts ? root.shortcuts.groups : []
                ColumnLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    spacing: 4
                    Label {
                        text: modelData[0]
                        font.bold: true
                        color: Theme.accent
                    }
                    Repeater {
                        model: modelData[1]
                        RowLayout {
                            required property var modelData
                            Layout.fillWidth: true
                            spacing: 12
                            Label {
                                Layout.preferredWidth: 150
                                text: root.shortcuts.nativeKeys(modelData[0])
                                font.family: Theme.monoFont
                                color: Theme.text
                            }
                            Label {
                                Layout.fillWidth: true
                                text: modelData[1]
                                color: Theme.textDim
                                wrapMode: Text.WordWrap
                            }
                        }
                    }
                }
            }
        }
    }
}
