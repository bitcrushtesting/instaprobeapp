// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Instaprobe

// Terminal for the probe head's extension UART (J7, 8N1), bridged over CAN
// by the controller. Received bytes are polled while the dialog is open.
Popup {
    id: root
    property int head: 0
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(640, parent.width - 40)
    height: Math.min(520, parent.height - 40)
    modal: true
    padding: 16
    background: Rectangle { color: "#161616"; border.color: "#3a3a3a"; radius: 6 }
    Overlay.modal: Rectangle { color: "#b0000000" }

    readonly property var bauds: [0, 9600, 19200, 38400, 57600, 115200, 230400, 460800, 1000000]

    Connections {
        target: App.machine
        function onUartReceived(h, text, hex) {
            if (h !== root.head)
                return
            terminal.text += hexView.checked ? hex + " " : text
            terminal.cursorPosition = terminal.length
        }
    }
    Timer {
        interval: 200
        repeat: true
        running: root.opened && App.machine.connected && baud.currentIndex > 0
        onTriggered: App.machine.uartPoll(root.head)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        RowLayout {
            Label {
                text: qsTr("Extension UART · %1").arg(App.settings.headNames[root.head] ?? "")
                font.pixelSize: 18
                Layout.fillWidth: true
            }
            ToolButton {
                icon.source: "qrc:/icons/white/close-circle-outline.svg"
                display: AbstractButton.IconOnly
                onClicked: root.close()
            }
        }

        RowLayout {
            Label { text: qsTr("Baud rate") }
            ComboBox {
                id: baud
                model: root.bauds.map(b => b === 0 ? qsTr("off") : String(b))
                onActivated: (i) => App.machine.uartConfigure(root.head, root.bauds[i])
            }
            Label { text: qsTr("8N1 on J7"); color: Theme.textDim }
            Item { Layout.fillWidth: true }
            CheckBox { id: hexView; text: qsTr("Show hex") }
            Button { text: qsTr("Clear"); onClicked: terminal.clear() }
        }

        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            TextArea {
                id: terminal
                readOnly: true
                font.family: Theme.monoFont
                font.pixelSize: 12
                wrapMode: TextEdit.WrapAnywhere
                placeholderText: baud.currentIndex > 0 ? qsTr("Nothing received yet") : qsTr("Choose a baud rate to switch the UART on")
            }
        }

        RowLayout {
            TextField {
                id: input
                Layout.fillWidth: true
                font.family: Theme.monoFont
                placeholderText: hexInput.checked ? qsTr("Bytes in hex, e.g. 2a 49 44 4e 3f 0a") : qsTr("Text to send")
                enabled: baud.currentIndex > 0
                onAccepted: send.clicked()
            }
            CheckBox { id: hexInput; text: qsTr("Hex") }
            CheckBox { id: newline; text: qsTr("+ CR LF"); checked: true; visible: !hexInput.checked }
            Button {
                id: send
                text: qsTr("Send")
                highlighted: true
                enabled: baud.currentIndex > 0 && input.text.length > 0
                onClicked: {
                    App.machine.uartSend(root.head, input.text + (!hexInput.checked && newline.checked ? "\r\n" : ""), hexInput.checked)
                    input.clear()
                }
            }
        }
    }
}
