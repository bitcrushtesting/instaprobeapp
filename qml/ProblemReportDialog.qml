// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Instaprobe

// Problem report: the user describes the problem, chooses what to attach and
// sees the exact payload before sending it (or saving it to a file).
// `crash`: offered at start-up after an abnormal exit, with that session's log.
Popup {
    id: root
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(720, parent.width - 40)
    height: Math.min(660, parent.height - 40)
    modal: true
    padding: 1
    closePolicy: App.telemetry.sending ? Popup.NoAutoClose : Popup.CloseOnEscape
    background: Rectangle { color: "#161616"; border.color: "#3a3a3a"; radius: 6 }
    Overlay.modal: Rectangle { color: "#b0000000" }

    property bool crash: false
    property string result: ""
    property bool resultOk: true
    property bool showPayload: false

    readonly property string payload: App.telemetry.reportPreview(description.text, contact.text, includeLog.checked,
                                                                  includeConfig.checked, crash)

    function openFor(isCrash) {
        crash = isCrash
        description.text = ""
        result = ""
        showPayload = false
        open()
    }

    onClosed: {
        // Closing the crash offer without sending answers it, too.
        if (crash)
            App.telemetry.dismissCrash()
    }

    Connections {
        target: App.telemetry
        function onReportFinished(ok, message) {
            root.resultOk = ok
            root.result = message
            if (ok)
                closeTimer.start()
        }
    }
    Timer { id: closeTimer; interval: 1500; onTriggered: root.close() }

    FileDialog {
        id: saveDialog
        title: qsTr("Save problem report")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "json"
        nameFilters: [qsTr("Problem report (*.json)")]
        currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        onAccepted: App.telemetry.saveReport(selectedFile, description.text, contact.text, includeLog.checked,
                                             includeConfig.checked, root.crash)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        ToolBar {
            Layout.fillWidth: true
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 20
                Label {
                    text: root.crash ? qsTr("Instaprobe did not exit properly") : qsTr("Report a problem")
                    font.pixelSize: 20
                    Layout.fillWidth: true
                }
                ToolButton {
                    icon.source: "qrc:/icons/white/close-circle-outline.svg"
                    display: AbstractButton.IconOnly
                    enabled: !App.telemetry.sending
                    onClicked: root.close()
                }
            }
        }

        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            contentHeight: form.implicitHeight + form.y + 24

            ColumnLayout {
                id: form
                width: parent.width - 40
                x: 20; y: 16
                spacing: 10

                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    color: Theme.textDim
                    text: root.crash
                          ? qsTr("The last session ended unexpectedly. Sending a report helps us fix the cause. "
                               + "Below is exactly what would be sent; nothing is sent unless you press Send.")
                          : qsTr("Describe what happened and what you expected. Below is exactly what will be sent.")
                }

                Label { text: qsTr("What happened?") }
                TextArea {
                    id: description
                    Layout.fillWidth: true
                    Layout.preferredHeight: 110
                    wrapMode: TextEdit.Wrap
                    placeholderText: root.crash ? qsTr("Optional: what were you doing when it happened?")
                                                : qsTr("Steps, what you expected, what happened instead")
                }

                Label { text: qsTr("Contact (optional)") }
                TextField {
                    id: contact
                    Layout.fillWidth: true
                    placeholderText: qsTr("E-mail address, if you would like an answer")
                }

                CheckBox {
                    id: includeLog
                    checked: true
                    text: root.crash ? qsTr("Attach the log of the crashed session (last 300 lines)")
                                     : qsTr("Attach the application log (last 300 lines)")
                }
                Label {
                    Layout.fillWidth: true
                    Layout.leftMargin: 32
                    wrapMode: Text.WordWrap
                    font.pixelSize: 11
                    color: Theme.textDim
                    text: qsTr("The log can contain test point labels, net names and file names of your board. "
                             + "Your home folder is replaced by ~.")
                }
                CheckBox {
                    id: includeConfig
                    checked: true
                    text: qsTr("Attach the machine setup (heads, gantries, reference boards)")
                }

                Button {
                    flat: true
                    text: root.showPayload ? qsTr("Hide what will be sent") : qsTr("Show what will be sent")
                    onClicked: root.showPayload = !root.showPayload
                }
                ScrollView {
                    visible: root.showPayload
                    Layout.fillWidth: true
                    Layout.preferredHeight: 220
                    TextArea {
                        readOnly: true
                        text: root.payload
                        font.family: Theme.monoFont
                        font.pixelSize: 11
                        wrapMode: TextEdit.NoWrap
                    }
                }
                Label {
                    visible: !App.telemetry.configured
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    color: Theme.error
                    text: qsTr("This build has no report server. Save the report to a file and send it to us.")
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 12
            spacing: 8
            Label {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: App.telemetry.sending ? qsTr("Sending…") : root.result
                color: App.telemetry.sending || root.resultOk ? Theme.text : Theme.error
            }
            Button {
                text: root.crash ? qsTr("Don't send") : qsTr("Cancel")
                enabled: !App.telemetry.sending
                onClicked: root.close()
            }
            Button {
                text: qsTr("Save to file…")
                enabled: !App.telemetry.sending
                onClicked: saveDialog.open()
            }
            Button {
                text: qsTr("Send")
                highlighted: true
                enabled: App.telemetry.configured && !App.telemetry.sending
                         && (root.crash || description.text.trim().length > 0)
                onClicked: {
                    root.result = ""
                    App.telemetry.sendReport(description.text, contact.text, includeLog.checked,
                                             includeConfig.checked, root.crash)
                }
            }
        }
    }
}
