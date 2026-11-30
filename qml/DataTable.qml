// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
import QtQuick
import QtQuick.Controls
import Instaprobe

// TableView with header, row highlight, checkbox and inline-edit cells for
// TestPointModel / TestStepModel (they share role names).
Item {
    id: root
    property alias model: table.model
    property var columnWidths: []      // relative weights
    property int highlightedRow: -1    // e.g. the running step
    property int selectedRow: -1
    property int statusColumn: -1      // column coloured by the status role
    signal rowClicked(int row)
    signal rowDoubleClicked(int row)

    function positionViewAtRow(row) {
        if (row >= 0 && row < table.rows)
            table.positionViewAtRow(row, TableView.Contain)
    }

    HorizontalHeaderView {
        id: header
        anchors.left: table.left
        anchors.right: parent.right
        anchors.top: parent.top
        syncView: table
        clip: true
        delegate: Rectangle {
            required property string display
            implicitHeight: 24
            color: "#202020"
            Label {
                anchors.fill: parent
                anchors.leftMargin: 6
                text: parent.display
                font.bold: true
                color: Theme.textDim
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }
        }
    }

    TableView {
        id: table
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        columnSpacing: 0
        rowSpacing: 0
        editTriggers: TableView.DoubleTapped | TableView.EditKeyPressed
        ScrollBar.vertical: ScrollBar {}

        columnWidthProvider: function (column) {
            const w = root.columnWidths
            if (!w || w.length === 0)
                return width / Math.max(1, columns)
            let sum = 0
            for (let i = 0; i < w.length; ++i) sum += w[i]
            return Math.max(40, (width - 12) * (w[column] ?? 1) / sum)
        }
        onWidthChanged: forceLayout()

        delegate: Rectangle {
            id: cell
            required property var display
            required property bool rowEnabled
            required property bool checkable
            required property bool editable
            required property bool alignRight
            required property string status
            required property int row
            required property int column

            implicitHeight: 24
            ToolTip.visible: editable && hover.hovered
            ToolTip.text: qsTr("Double-click to edit, e.g. 4k7, 10M, OL")
            ToolTip.delay: 800
            HoverHandler { id: hover }
            color: row === root.highlightedRow ? "#1d3550"
                 : row === root.selectedRow ? Theme.selection
                 : (row % 2 ? Theme.panelAlt : Theme.panel)

            CheckBox {
                visible: cell.checkable
                anchors.centerIn: parent
                checked: cell.checkable && cell.display === true
                scale: 0.7
                onToggled: table.model.setData(table.index(cell.row, cell.column), checked, Qt.EditRole)
            }
            Label {
                visible: !cell.checkable
                anchors.fill: parent
                anchors.leftMargin: 6
                anchors.rightMargin: 6
                text: cell.display ?? ""
                elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
                horizontalAlignment: cell.alignRight ? Text.AlignRight : Text.AlignLeft
                font.family: cell.alignRight ? Theme.monoFont : Qt.application.font.family
                opacity: cell.rowEnabled ? 1 : 0.4
                color: cell.column === root.statusColumn ? Theme.statusColor(cell.status)
                                                          : (cell.editable ? "#ffd9b3" : Theme.text)
            }
            TapHandler {
                onTapped: { root.selectedRow = cell.row; root.rowClicked(cell.row) }
                onDoubleTapped: if (!cell.editable) root.rowDoubleClicked(cell.row)
            }

            TableView.editDelegate: TextField {
                anchors.fill: parent
                text: table.model.data(table.index(cell.row, cell.column), Qt.EditRole) ?? ""
                horizontalAlignment: TextInput.AlignRight
                selectByMouse: true
                Component.onCompleted: selectAll()
                TableView.onCommit: table.model.setData(table.index(cell.row, cell.column), text, Qt.EditRole)
            }
        }
    }

    Label {
        anchors.centerIn: table
        visible: table.rows === 0
        text: qsTr("Nothing here yet")
        color: Theme.textDim
    }
}
