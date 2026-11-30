// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Instaprobe

// Toasts for warnings and errors from App.notify.
Item {
    id: root
    height: column.implicitHeight
    readonly property int maxToasts: 4

    ListModel { id: toasts }

    function show(level, text) {
        if (toasts.count >= root.maxToasts)
            toasts.remove(0)
        toasts.append({ level: level, message: text, kind: "" })
    }

    // Stays until the user reacts: Download / Skip this version.
    function showUpdate(version) {
        for (let i = 0; i < toasts.count; ++i)
            if (toasts.get(i).kind === "update")
                toasts.remove(i)
        toasts.append({ level: LogModel.Info, kind: "update",
                        message: qsTr("Instaprobe %1 is available (you have %2).").arg(version).arg(App.version) })
    }

    Connections {
        target: App.updates
        function onUpdateFound(version) { root.showUpdate(version) }
    }

    Connections {
        target: App
        enabled: root.enabled
        function onNotify(level, text) { root.show(level, text) }
    }

    Column {
        id: column
        width: parent.width
        anchors.bottom: parent.bottom
        spacing: 6

        Repeater {
            model: toasts
            Rectangle {
                id: toast
                required property int index
                required property int level
                required property string message
                required property string kind
                width: column.width
                height: content.implicitHeight + 20
                radius: 4
                color: "#181818"
                border.color: level === LogModel.Error ? Theme.fail : (level === LogModel.Warning ? Theme.error : Theme.pass)
                opacity: 0.96

                ColumnLayout {
                    id: content
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 8
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Image {
                        source: toast.level === LogModel.Info ? "qrc:/icons/white/checkmark-circle.svg" : "qrc:/icons/orange/alert-circle.svg"
                        sourceSize: Qt.size(36, 36)
                        Layout.preferredWidth: 18
                        Layout.preferredHeight: 18
                    }
                    Label {
                        id: msg
                        text: toast.message
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                    }
                    IconButton {
                        iconSize: 16
                        iconSource: "qrc:/icons/white/close-circle-outline.svg"
                        onIconClicked: toasts.remove(toast.index)
                    }
                }
                RowLayout {
                    visible: toast.kind === "update"
                    Layout.alignment: Qt.AlignRight
                    Button {
                        text: qsTr("Skip this version")
                        flat: true
                        onClicked: { App.updates.skipLatest(); toasts.remove(toast.index) }
                    }
                    Button {
                        text: qsTr("Download")
                        highlighted: true
                        onClicked: { App.updates.openRelease(); toasts.remove(toast.index) }
                    }
                }
                }
                Timer {
                    interval: toast.level === LogModel.Error ? 10000 : 6000
                    running: toast.kind !== "update"
                    onTriggered: toasts.remove(toast.index)
                }
            }
        }
    }
}
