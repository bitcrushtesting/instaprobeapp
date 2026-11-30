// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Instaprobe

// A panel with the grey title bar used throughout the application.
Rectangle {
    id: root
    property string title: ""
    property color titleColor: Theme.headerText
    property color accentColor: "transparent"
    default property alias content: body.data
    property alias leftTools: leftRow.data
    property alias rightTools: rightRow.data
    readonly property int toolSize: Theme.headerHeight - 6

    color: Theme.panel
    border.color: Theme.border
    border.width: 1
    clip: true

    Rectangle {
        id: header
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: Theme.headerHeight
        color: Theme.header

        Rectangle {
            width: 3
            height: parent.height
            color: root.accentColor
        }

        Row {
            id: leftRow
            spacing: 6
            anchors.left: parent.left
            anchors.leftMargin: 8
            anchors.verticalCenter: parent.verticalCenter
        }

        Label {
            text: root.title
            color: root.titleColor
            font.bold: true
            elide: Text.ElideRight
            anchors.centerIn: parent
            width: Math.min(implicitWidth, parent.width - leftRow.width - rightRow.width - 24)
            horizontalAlignment: Text.AlignHCenter
        }

        Row {
            id: rightRow
            spacing: 6
            anchors.right: parent.right
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    Item {
        id: body
        anchors.top: header.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 1
    }
}
