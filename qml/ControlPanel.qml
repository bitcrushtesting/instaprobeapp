// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Instaprobe

// Manual control of one head: jogging, probe, go-to.
PanelFrame {
    id: root
    title: qsTr("Manual control")
    accentColor: Theme.headColors[activeHead]
    implicitHeight: Theme.headerHeight + content.implicitHeight + 20

    property int activeHead: 0
    signal activeHeadSelected(int head)

    readonly property var head: App.machine.head(activeHead)
    readonly property bool canMove: App.machine.connected && !App.runner.running && head && !head.busy && head.homed
    property real stepSize: 1.0
    readonly property int iSize: 34

    function jog(dx, dy) {
        if (canMove)
            App.machine.jog(activeHead, dx * stepSize, dy * stepSize)
    }

    ColumnLayout {
        id: content
        anchors.fill: parent
        anchors.margins: 10
        spacing: 8
        focus: true

        Keys.onLeftPressed: root.jog(-1, 0)
        Keys.onRightPressed: root.jog(1, 0)
        Keys.onUpPressed: root.jog(0, 1)
        Keys.onDownPressed: root.jog(0, -1)

        // Head selector
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Repeater {
                model: App.settings.headCount
                Button {
                    required property int index
                    Layout.fillWidth: true
                    text: "H" + (index + 1)
                    checkable: true
                    checked: root.activeHead === index
                    onClicked: root.activeHeadSelected(index)
                    ToolTip.visible: hovered
                    ToolTip.text: App.settings.headNames[index] ?? ""
                    palette.button: checked ? Theme.headColors[index] : "#2a2a2a"
                    contentItem: Label {
                        text: parent.text
                        font.bold: true
                        horizontalAlignment: Text.AlignHCenter
                        color: parent.checked ? "black" : Theme.headColors[parent.index]
                    }
                    background: Rectangle {
                        radius: 3
                        color: parent.checked ? Theme.headColors[parent.index] : "#1e1e1e"
                        border.color: Theme.headColors[parent.index]
                    }
                }
            }
        }

        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 8
            rowSpacing: 2
            Label { text: "X"; color: Theme.textDim }
            Label { text: root.head ? root.head.x.toFixed(3) + " mm" : "—"; font.family: Theme.monoFont; Layout.fillWidth: true; horizontalAlignment: Text.AlignRight }
            Label { text: "Y"; color: Theme.textDim }
            Label { text: root.head ? root.head.y.toFixed(3) + " mm" : "—"; font.family: Theme.monoFont; Layout.fillWidth: true; horizontalAlignment: Text.AlignRight }
            Label { text: qsTr("State"); color: Theme.textDim }
            Label {
                text: !root.head ? ""
                      : root.head.state === "fault" ? qsTr("fault: %1").arg(root.head.fault)
                      : !root.head.homed && App.machine.connected ? qsTr("not homed")
                      : (root.head.state + (root.head.probeDown ? qsTr(", probe down") : ""))
                color: root.head && (root.head.state === "fault" || (!root.head.homed && App.machine.connected)) ? Theme.fail : Theme.text
                elide: Text.ElideRight
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignRight
            }
        }

        // Step size
        RowLayout {
            Layout.fillWidth: true
            spacing: 2
            Label { text: qsTr("Step"); color: Theme.textDim; Layout.rightMargin: 4 }
            Repeater {
                model: [0.01, 0.1, 1, 10]
                Button {
                    required property real modelData
                    Layout.fillWidth: true
                    text: modelData < 1 ? modelData.toString() : modelData.toFixed(0)
                    checkable: true
                    checked: root.stepSize === modelData
                    onClicked: root.stepSize = modelData
                    font.pixelSize: 11
                    padding: 2
                }
            }
        }

        // Jog cross
        GridLayout {
            Layout.alignment: Qt.AlignHCenter
            columns: 3
            rowSpacing: 4
            columnSpacing: 4

            Item { width: root.iSize; height: root.iSize }
            IconButton { iconSize: root.iSize; iconSource: "qrc:/icons/white/arrow-up-circle.svg"; tooltip: "+Y"; enabled: root.canMove; onIconClicked: root.jog(0, 1) }
            Item { width: root.iSize; height: root.iSize }
            IconButton { iconSize: root.iSize; iconSource: "qrc:/icons/white/arrow-back-circle.svg"; tooltip: "−X"; enabled: root.canMove; onIconClicked: root.jog(-1, 0) }
            IconButton {
                iconSize: root.iSize
                iconSource: "qrc:/icons/orange/home.svg"
                tooltip: qsTr("Home this head (Alt+H)")
                enabled: App.machine.connected && !App.runner.running && root.head && !root.head.busy
                onIconClicked: App.machine.home(root.activeHead)
            }
            IconButton { iconSize: root.iSize; iconSource: "qrc:/icons/white/arrow-forward-circle.svg"; tooltip: "+X"; enabled: root.canMove; onIconClicked: root.jog(1, 0) }
            Item { width: root.iSize; height: root.iSize }
            IconButton { iconSize: root.iSize; iconSource: "qrc:/icons/white/arrow-down-circle.svg"; tooltip: "−Y"; enabled: root.canMove; onIconClicked: root.jog(0, -1) }
            Item { width: root.iSize; height: root.iSize }
        }

        RowLayout {
            Layout.fillWidth: true
            enabled: App.machine.connected && !App.runner.running
            Button {
                Layout.fillWidth: true
                text: root.head && root.head.probeDown ? qsTr("Probe up") : qsTr("Probe down")
                enabled: root.head && !root.head.busy && root.head.homed
                onClicked: App.machine.setProbe(root.activeHead, !root.head.probeDown)
            }
        }
        RowLayout {
            Layout.fillWidth: true
            enabled: App.machine.connected && !App.runner.running
            Button {
                Layout.fillWidth: true
                text: qsTr("Go to…")
                enabled: root.canMove
                onClicked: {
                    xField.value = root.head.x
                    yField.value = root.head.y
                    goToDialog.open()
                }
            }
            Button {
                Layout.fillWidth: true
                text: qsTr("Home all")
                onClicked: App.machine.homeAll()
            }
        }
        // Probe head: needle rotation, open-drain output, extension UART.
        GridLayout {
            Layout.fillWidth: true
            Layout.topMargin: 6
            columns: 3
            columnSpacing: 6
            rowSpacing: 4
            enabled: App.machine.connected && !App.runner.running && root.head !== null

            Label { text: qsTr("Needle"); color: Theme.textDim }
            NumberField {
                id: angleField
                Layout.fillWidth: true
                decimals: 1
                value: root.head && root.head.angleKnown ? root.head.angle : 0
                onModified: (v) => value = v
                ToolTip.visible: hovered
                ToolTip.text: root.head && root.head.angleKnown
                              ? qsTr("Rotation of the tilted needle, now %1°. Turning moves the tip; the probe only touches down at 0°.").arg(root.head.angle.toFixed(1))
                              : qsTr("Home the head to reference the needle rotation")
            }
            Button {
                text: qsTr("Turn")
                enabled: root.head && root.head.angleKnown && !root.head.probeDown && !root.head.busy
                onClicked: App.machine.rotate(root.activeHead, angleField.value)
            }

            Label { text: qsTr("Output"); color: Theme.textDim }
            Slider {
                id: doutSlider
                Layout.fillWidth: true
                from: 0; to: 100; stepSize: 5
                value: root.head ? root.head.dout : 0
                onPressedChanged: if (!pressed) App.machine.setDout(root.activeHead, Math.round(value))
            }
            Label { text: Math.round(doutSlider.value) + " %"; font.family: Theme.monoFont; Layout.minimumWidth: 44 }

            Item { Layout.preferredWidth: 1 }
            Button {
                Layout.columnSpan: 2
                Layout.fillWidth: true
                text: qsTr("Extension UART…")
                onClicked: uartDialog.open()
            }
        }

        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            font.pixelSize: 11
            color: Theme.textDim
            text: App.machine.connected && root.head && !root.head.homed
                  ? qsTr("Home the head (⌂) before moving it: the controller refuses to move unreferenced axes.")
                  : qsTr("Alt+arrow keys jog (with Shift: ten steps), Alt+- / Alt+= change the step. Double-click a point on the board to bring the camera there.")
        }
    }

    ProbeUartDialog { id: uartDialog; head: root.activeHead }

    Dialog {
        id: goToDialog
        title: qsTr("Move %1 to").arg(App.settings.headNames[root.activeHead] ?? "")
        modal: true
        parent: Overlay.overlay
        anchors.centerIn: parent
        standardButtons: Dialog.Ok | Dialog.Cancel

        GridLayout {
            columns: 2
            Label { text: qsTr("X [mm]") }
            NumberField { id: xField; onModified: (v) => value = v }
            Label { text: qsTr("Y [mm]") }
            NumberField { id: yField; onModified: (v) => value = v }
        }
        onAccepted: App.machine.moveTo(root.activeHead, Number(xField.text), Number(yField.text))
    }
}
