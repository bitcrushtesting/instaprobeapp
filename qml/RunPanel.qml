// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Instaprobe

PanelFrame {
    id: root
    title: qsTr("Test run")
    implicitHeight: Theme.headerHeight + content.implicitHeight + 20
    readonly property var runner: App.runner

    ColumnLayout {
        id: content
        anchors.fill: parent
        anchors.margins: 10
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            Label { text: qsTr("Mode") }
            ComboBox {
                Layout.fillWidth: true
                enabled: !root.runner.running
                model: [qsTr("Test"), qsTr("Learn (golden board)")]
                currentIndex: root.runner.mode
                onActivated: (i) => root.runner.mode = i
            }
        }
        TextField {
            Layout.fillWidth: true
            placeholderText: qsTr("Board serial number")
            text: root.runner.serialNumber
            enabled: !root.runner.running
            onTextEdited: root.runner.serialNumber = text
        }

        // Verdict
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 44
            radius: 4
            color: Qt.darker(Theme.verdictColor(root.runner.verdict), root.runner.verdict === "" ? 3.0 : 1.6)
            Label {
                anchors.centerIn: parent
                font.pixelSize: 22
                font.bold: true
                text: root.runner.running ? Math.round(root.runner.progress * 100) + " %"
                                          : (root.runner.verdict !== "" ? root.runner.verdict : qsTr("READY"))
            }
        }
        ProgressBar {
            Layout.fillWidth: true
            value: root.runner.progress
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Label { text: "✔ " + root.runner.passCount; color: Theme.pass; font.bold: true }
            Label { text: "✘ " + root.runner.failCount; color: Theme.fail; font.bold: true }
            Label { text: "⚠ " + root.runner.errorCount; color: Theme.error; font.bold: true }
            Item { Layout.fillWidth: true }
            Label {
                // Refreshed by the ticker below while running.
                property int tick: 0
                text: (tick, root.runner.elapsed.toFixed(1)) + " s"
                color: Theme.textDim
                Timer { interval: 200; running: root.runner.running; repeat: true; onTriggered: parent.tick++ }
            }
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 10
            IconButton {
                iconSize: 32
                iconSource: "qrc:/icons/white/play-back-circle.svg"
                tooltip: qsTr("Back one step")
                enabled: root.runner.running && root.runner.paused
                onIconClicked: root.runner.back()
            }
            IconButton {
                iconSize: 40
                iconSource: root.runner.running && !root.runner.paused ? "qrc:/icons/orange/pause-circle.svg"
                                                                       : "qrc:/icons/orange/play-circle.svg"
                tooltip: root.runner.running && !root.runner.paused ? qsTr("Pause after this step (F6)") : qsTr("Start (F5)")
                enabled: App.machine.connected && App.testSteps.count > 0
                onIconClicked: {
                    if (!root.runner.running) root.runner.start()
                    else if (root.runner.paused) root.runner.resume()
                    else root.runner.pause()
                }
            }
            IconButton {
                iconSize: 32
                iconSource: "qrc:/icons/white/stop-circle.svg"
                tooltip: qsTr("Stop after this step (Shift+F5)")
                enabled: root.runner.running
                onIconClicked: root.runner.stop()
            }
            IconButton {
                iconSize: 32
                iconSource: "qrc:/icons/white/play-forward-circle.svg"
                tooltip: qsTr("Skip step")
                enabled: root.runner.running && root.runner.paused
                onIconClicked: root.runner.skip()
            }
        }
        Label {
            Layout.fillWidth: true
            visible: root.runner.running
            readonly property int step: root.runner.currentStep
            text: step >= 0 && step < App.testSteps.count
                  ? qsTr("Step %1/%2").arg(step + 1).arg(App.testSteps.count) : ""
            color: Theme.textDim
            horizontalAlignment: Text.AlignHCenter
        }
    }
}
