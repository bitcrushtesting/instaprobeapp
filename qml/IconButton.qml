// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
import QtQuick
import QtQuick.Controls

// Flat icon-only button with tooltip.
AbstractButton {
    id: root
    property int iconSize: 40
    property string iconSource: "qrc:/icons/orange/add-circle.svg"
    property string tooltip: ""
    signal iconClicked()

    implicitWidth: iconSize
    implicitHeight: iconSize
    hoverEnabled: true
    focusPolicy: Qt.NoFocus
    opacity: enabled ? (pressed ? 0.4 : (hovered ? 0.85 : 1.0)) : 0.3

    contentItem: Image {
        source: root.iconSource
        sourceSize: Qt.size(root.iconSize * 2, root.iconSize * 2)
        fillMode: Image.PreserveAspectFit
        smooth: true
        mipmap: true
    }
    background: Item {}

    onClicked: iconClicked()

    ToolTip.visible: hovered && tooltip !== ""
    ToolTip.text: tooltip
    ToolTip.delay: 600
}
