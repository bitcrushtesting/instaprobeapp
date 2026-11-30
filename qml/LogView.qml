// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
import QtQuick
import QtQuick.Controls
import Instaprobe

PanelFrame {
    id: root
    title: qsTr("Log")

    rightTools: [
        IconButton {
            iconSize: root.toolSize
            iconSource: "qrc:/icons/white/document-text.svg"
            tooltip: qsTr("Copy log to clipboard")
            onIconClicked: { clip.text = App.log.toText(); clip.selectAll(); clip.copy() }
        },
        IconButton {
            iconSize: root.toolSize
            iconSource: "qrc:/icons/white/trash-bin.svg"
            tooltip: qsTr("Clear log")
            onIconClicked: App.log.clear()
        }
    ]

    TextEdit { id: clip; visible: false }

    ListView {
        id: list
        anchors.fill: parent
        anchors.margins: 4
        clip: true
        model: App.log
        ScrollBar.vertical: ScrollBar {}
        onCountChanged: if (atYEnd || count < 3) Qt.callLater(positionViewAtEnd)
        delegate: Row {
            required property string time
            required property int level
            required property string text
            spacing: 10
            Label { text: parent.time; color: Theme.textDim; font.family: Theme.monoFont; font.pixelSize: 11 }
            Label {
                text: parent.text
                width: list.width - 110
                wrapMode: Text.Wrap
                font.pixelSize: 12
                color: parent.level === LogModel.Error ? Theme.fail : (parent.level === LogModel.Warning ? Theme.error : Theme.text)
            }
        }
    }
}
