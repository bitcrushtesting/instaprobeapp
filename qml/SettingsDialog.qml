// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Instaprobe

// Machine, head and test generation settings. Edits a copy of
// App.settings.config/plan and applies it in one go.
Popup {
    id: root
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(760, parent.width - 40)
    height: Math.min(640, parent.height - 40)
    modal: true
    padding: 1
    background: Rectangle { color: "#161616"; border.color: "#3a3a3a"; radius: 6 }
    Overlay.modal: Rectangle { color: "#b0000000" }

    property var cfg: ({})
    property var plan: ({})
    property real learnTolerance: 10

    function load() {
        cfg = JSON.parse(JSON.stringify(App.settings.config))
        plan = JSON.parse(JSON.stringify(App.settings.plan))
        learnTolerance = App.settings.learnTolerance
        App.refreshVideoInputs()
    }
    // Reassigning the object re-evaluates every binding that reads it.
    function touch() { cfg = cfg }

    onAboutToShow: load()

    signal reportProblemRequested()
    signal diagnosticsRequested()
    signal firmwareRequested()
    readonly property int privacyTab: 4
    function openTab(index) {
        open()
        bar.currentIndex = index
    }


    component Caption: Label { color: Theme.textDim; Layout.alignment: Qt.AlignRight }
    component Hint: Label { color: Theme.textDim; font.pixelSize: 11; wrapMode: Text.WordWrap; Layout.columnSpan: 2; Layout.fillWidth: true }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        ToolBar {
            Layout.fillWidth: true
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 20
                Label { text: qsTr("Settings"); font.pixelSize: 20; Layout.fillWidth: true }
                ToolButton {
                    icon.source: "qrc:/icons/white/close-circle-outline.svg"
                    display: AbstractButton.IconOnly
                    onClicked: root.close()
                }
            }
        }

        TabBar {
            id: bar
            Layout.fillWidth: true
            TabButton { font.pixelSize: 15; text: qsTr("Machine") }
            TabButton { font.pixelSize: 15; text: qsTr("Heads") }
            TabButton { font.pixelSize: 15; text: qsTr("Tests") }
            TabButton { font.pixelSize: 15; text: qsTr("API") }
            TabButton { font.pixelSize: 15; text: qsTr("Privacy") }
            TabButton { font.pixelSize: 15; text: qsTr("About") }
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: bar.currentIndex

            // ---------------------------------------------------------- Machine
            ScrollView {
                contentWidth: availableWidth
                contentHeight: scrollContent1.implicitHeight + scrollContent1.y + 24
                GridLayout {
                    id: scrollContent1
                    width: parent.width - 40
                    x: 20; y: 16
                    columns: 2
                    columnSpacing: 16
                    rowSpacing: 8

                    Caption { text: qsTr("Connection") }
                    CheckBox {
                        text: qsTr("Connect automatically when the controller is plugged in")
                        checked: App.machine.autoConnect
                        onToggled: App.machine.autoConnect = checked
                    }
                    Hint { text: qsTr("Recognises the controller by its USB name (see docs/FT230X.md) and confirms it by asking for its firmware version. Other FTDI devices are only probed when you press Find.") }

                    Caption { text: qsTr("Port list") }
                    CheckBox {
                        text: qsTr("Show all serial ports")
                        checked: App.machine.showAllPorts
                        onToggled: App.machine.showAllPorts = checked
                    }
                    Hint { text: qsTr("Normally only FT230X chips are listed, programmed Instaprobe controllers first. Turn this on to pick any other serial port, for example a USB serial adapter.") }

                    Caption { text: qsTr("Number of test heads") }
                    SpinBox {
                        from: 1; to: 4
                        value: root.cfg.headCount ?? 2
                        onValueModified: { root.cfg.headCount = value; root.touch() }
                    }
                    Hint { text: qsTr("The ICT may carry 1 to 4 heads, each with its own camera. With a single head every measurement uses the fixture reference contact.") }

                    Caption { text: qsTr("Board side facing up") }
                    ComboBox {
                        model: [qsTr("Top"), qsTr("Bottom (board flipped)")]
                        currentIndex: root.cfg.boardSideUp === "bottom" ? 1 : 0
                        onActivated: (i) => root.cfg.boardSideUp = i === 1 ? "bottom" : "top"
                    }
                    Caption { text: qsTr("Nominal board origin X / Y [mm]") }
                    RowLayout {
                        NumberField { value: root.cfg.boardOrigin?.x ?? 0; onModified: (v) => root.cfg.boardOrigin.x = v }
                        NumberField { value: root.cfg.boardOrigin?.y ?? 0; onModified: (v) => root.cfg.boardOrigin.y = v }
                    }
                    Hint { text: qsTr("Machine position of the board's lower-left corner before alignment.") }

                    Caption { text: qsTr("Reference contact") }
                    RowLayout {
                        CheckBox {
                            text: qsTr("Fixed contact on net")
                            checked: root.cfg.referenceContact ?? false
                            onToggled: root.cfg.referenceContact = checked
                        }
                        TextField {
                            text: root.cfg.referenceNet ?? ""
                            placeholderText: "GND"
                            onEditingFinished: root.cfg.referenceNet = text
                        }
                    }

                    Caption { text: qsTr("Head clearance [mm]") }
                    NumberField { value: root.cfg.headClearance ?? 0; decimals: 1; minimum: 0; onModified: (v) => root.cfg.headClearance = v }
                    Caption { text: qsTr("Minimum probe pitch [mm]") }
                    NumberField { value: root.cfg.minProbePitch ?? 0; decimals: 2; minimum: 0; onModified: (v) => root.cfg.minProbePitch = v }
                    Hint { text: qsTr("Idle heads closer than the clearance to a moving head's path are parked first. Two probes of one measurement must be at least the pitch apart.") }

                    Caption { text: qsTr("Camera correction") }
                    CheckBox {
                        text: qsTr("Locate every pad with the head camera before touching down")
                        checked: root.cfg.visionCorrection ?? true
                        onToggled: root.cfg.visionCorrection = checked
                    }
                    Caption { text: qsTr("Max. correction [mm]") }
                    NumberField { value: root.cfg.maxVisionCorrection ?? 1; decimals: 2; minimum: 0; onModified: (v) => root.cfg.maxVisionCorrection = v }
                    Caption { text: qsTr("Settle time [ms]") }
                    SpinBox {
                        from: 0; to: 2000; stepSize: 10; editable: true
                        value: root.cfg.settleMs ?? 80
                        onValueModified: root.cfg.settleMs = value
                    }
                }
            }

            // ---------------------------------------------------------- Heads
            ColumnLayout {
                spacing: 0
                TabBar {
                    id: headBar
                    Layout.fillWidth: true
                    Repeater {
                        model: root.cfg.headCount ?? 1
                        TabButton {
                            required property int index
                            font.pixelSize: 15
                            text: "H" + (index + 1) + (root.cfg.heads ? " · G" + root.cfg.heads[index].gantry : "")
                            palette.buttonText: Theme.headColors[index]
                        }
                    }
                }
                StackLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    currentIndex: headBar.currentIndex
                    Repeater {
                        model: root.cfg.headCount ?? 1
                        ScrollView {
                            id: headPage
                            required property int index
                            readonly property var h: root.cfg.heads ? root.cfg.heads[index] : ({})
                            contentWidth: availableWidth
                            contentHeight: scrollContent2.implicitHeight + scrollContent2.y + 24
                            GridLayout {
                                id: scrollContent2
                                width: parent.width - 40
                                x: 20; y: 16
                                columns: 2
                                columnSpacing: 16
                                rowSpacing: 8

                                Caption { text: qsTr("Controller gantry") }
                                RowLayout {
                                    SpinBox {
                                        from: 1; to: 4
                                        value: headPage.h.gantry ?? (headPage.index + 1)
                                        onValueModified: { headPage.h.gantry = value; root.touch() }
                                    }
                                    Label {
                                        readonly property bool measures: (root.cfg.measurementBoards ?? []).some(b => b.gantries.indexOf(headPage.h.gantry ?? 1) >= 0)
                                        text: ["TOP_1", "TOP_2", "BOT_1", "BOT_2"][(headPage.h.gantry ?? 1) - 1] + " · "
                                              + (measures ? qsTr("measurement input") : qsTr("positioning only, no measurement input"))
                                        color: measures ? Theme.textDim : Theme.error
                                    }
                                }
                                Hint { text: qsTr("Gantry position set by the DIP switch. Taken from the controller automatically when it reports its fitted gantries.") }
                                Caption { text: qsTr("Name") }
                                TextField { text: headPage.h.name ?? ""; onEditingFinished: headPage.h.name = text }
                                Caption { text: qsTr("Probes from") }
                                ComboBox {
                                    model: [qsTr("Above (upper head)"), qsTr("Below (lower head)")]
                                    currentIndex: headPage.h.side === "lower" ? 1 : 0
                                    onActivated: (i) => headPage.h.side = i === 1 ? "lower" : "upper"
                                }
                                Caption { text: qsTr("Travel X / Y / width / height [mm]") }
                                RowLayout {
                                    NumberField { decimals: 1; value: headPage.h.travel?.x ?? 0; onModified: (v) => headPage.h.travel.x = v }
                                    NumberField { decimals: 1; value: headPage.h.travel?.y ?? 0; onModified: (v) => headPage.h.travel.y = v }
                                    NumberField { decimals: 1; value: headPage.h.travel?.width ?? 0; onModified: (v) => headPage.h.travel.width = v }
                                    NumberField { decimals: 1; value: headPage.h.travel?.height ?? 0; onModified: (v) => headPage.h.travel.height = v }
                                }
                                Caption { text: qsTr("Park position X / Y [mm]") }
                                RowLayout {
                                    NumberField { decimals: 1; value: headPage.h.home?.x ?? 0; onModified: (v) => headPage.h.home.x = v }
                                    NumberField { decimals: 1; value: headPage.h.home?.y ?? 0; onModified: (v) => headPage.h.home.y = v }
                                }

                                Label { text: qsTr("Camera"); font.bold: true; Layout.columnSpan: 2; Layout.topMargin: 10 }
                                Caption { text: qsTr("Device") }
                                ComboBox {
                                    Layout.fillWidth: true
                                    readonly property var inputs: [{ id: "", description: qsTr("None") }].concat(App.videoInputs)
                                    model: inputs.map(d => d.description)
                                    currentIndex: Math.max(0, inputs.findIndex(d => d.id === headPage.h.cameraDevice))
                                    onActivated: (i) => headPage.h.cameraDevice = inputs[i].id
                                }
                                Caption { text: qsTr("Offset from probe tip X / Y [mm]") }
                                RowLayout {
                                    NumberField { value: headPage.h.cameraOffset?.x ?? 0; onModified: (v) => headPage.h.cameraOffset.x = v }
                                    NumberField { value: headPage.h.cameraOffset?.y ?? 0; onModified: (v) => headPage.h.cameraOffset.y = v }
                                }
                                Caption { text: qsTr("Scale [mm/pixel]") }
                                NumberField { decimals: 5; minimum: 0.00001; value: headPage.h.mmPerPixel ?? 0.02; onModified: (v) => headPage.h.mmPerPixel = v }
                                Caption { text: qsTr("Rotation [°]") }
                                NumberField { decimals: 2; value: headPage.h.cameraRotationDeg ?? 0; onModified: (v) => headPage.h.cameraRotationDeg = v }
                                Hint {
                                    text: qsTr("Calibrate: jog so a pad sits on the crosshair, touch down, and adjust the offset until the probe mark is centred. "
                                             + "Scale: move 1 mm and divide by the pixel shift of the pad.")
                                }
                            }
                        }
                    }
                }
            }

            // ---------------------------------------------------------- Tests
            ScrollView {
                contentWidth: availableWidth
                contentHeight: scrollContent3.implicitHeight + scrollContent3.y + 24
                GridLayout {
                    id: scrollContent3
                    width: parent.width - 40
                    x: 20; y: 16
                    columns: 2
                    columnSpacing: 16
                    rowSpacing: 8

                    Caption { text: qsTr("Generate") }
                    ColumnLayout {
                        CheckBox { text: qsTr("Continuity within each net"); checked: root.plan.continuity ?? true; onToggled: root.plan.continuity = checked }
                        CheckBox { text: qsTr("Isolation between neighbouring nets"); checked: root.plan.isolation ?? true; onToggled: root.plan.isolation = checked }
                        CheckBox { text: qsTr("Every net against the reference contact"); checked: root.plan.referenceTests ?? false; onToggled: root.plan.referenceTests = checked }
                    }
                    Caption { text: qsTr("Continuity max. [Ω]") }
                    NumberField { decimals: 2; minimum: 0; value: root.plan.continuityMaxOhm ?? 10; onModified: (v) => root.plan.continuityMaxOhm = v }
                    Caption { text: qsTr("Isolation min. [Ω]") }
                    NumberField { decimals: 0; minimum: 0; value: root.plan.isolationMinOhm ?? 1e6; onModified: (v) => root.plan.isolationMinOhm = v }
                    Caption { text: qsTr("Neighbour nets checked per net") }
                    SpinBox {
                        from: 0; to: 20
                        value: root.plan.isolationNeighbours ?? 2
                        onValueModified: root.plan.isolationNeighbours = value
                    }
                    Caption { text: qsTr("Learn tolerance [%]") }
                    NumberField { decimals: 1; minimum: 0.1; maximum: 100; value: root.learnTolerance; onModified: (v) => root.learnTolerance = v }
                    Hint {
                        text: qsTr("On an assembled board many nets are connected through components. Run once in Learn mode on a known good board: "
                                 + "tests that fail their fixed threshold get a window of ± tolerance around the measured value. "
                                 + "Changes apply to newly generated tests.")
                    }
                }
            }

            // ---------------------------------------------------------- API
            ScrollView {
                contentWidth: availableWidth
                contentHeight: scrollContent4.implicitHeight + scrollContent4.y + 24
                GridLayout {
                    id: scrollContent4
                    width: parent.width - 40
                    x: 20; y: 16
                    columns: 2
                    columnSpacing: 16
                    rowSpacing: 8

                    Caption { text: qsTr("Local API") }
                    Switch {
                        text: App.api.enabled ? qsTr("Active") : qsTr("Off")
                        checked: App.api.enabled
                        onToggled: App.api.enabled = checked
                    }
                    Caption { text: qsTr("Port") }
                    SpinBox {
                        from: 1024; to: 65535; editable: true
                        value: App.api.port
                        onValueModified: App.api.port = value
                    }
                    Caption { text: qsTr("Access token") }
                    TextField {
                        Layout.fillWidth: true
                        text: App.api.token
                        echoMode: TextInput.PasswordEchoOnEdit
                        placeholderText: qsTr("none: any program on this computer may use the API")
                        onEditingFinished: App.api.token = text
                    }
                    Hint { text: qsTr("When set, every request that changes something (transfer, start test, stop) must send \"Authorization: Bearer <token>\". Set INSTAPROBE_API_TOKEN for the KiCad plugin.") }
                    Caption { text: qsTr("Status") }
                    Label {
                        text: App.api.listening ? App.api.url
                                                : (App.api.enabled ? qsTr("Not listening: %1").arg(App.api.errorString) : qsTr("Off"))
                        color: App.api.listening ? Theme.pass : Theme.error
                        font.family: Theme.monoFont
                    }
                    Hint {
                        text: qsTr("The KiCad plugin \"Send test points to Instaprobe\" transfers test points from the PCB editor "
                                 + "through this interface. It only accepts connections from this computer. "
                                 + "API changes take effect immediately.")
                    }
                }
            }

            // ---------------------------------------------------------- Privacy
            ScrollView {
                contentWidth: availableWidth
                contentHeight: privacyContent.implicitHeight + privacyContent.y + 24
                ColumnLayout {
                    id: privacyContent
                    width: parent.width - 40
                    x: 20; y: 16
                    spacing: 6

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        color: Theme.textDim
                        text: qsTr("Instaprobe only uses the network for what you allow here. Changes apply at once.")
                    }

                    Switch {
                        text: qsTr("Check for updates once a day")
                        checked: App.updates.autoCheck
                        onToggled: App.updates.autoCheck = checked
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.leftMargin: 8
                        wrapMode: Text.WordWrap; font.pixelSize: 11; color: Theme.textDim
                        text: qsTr("Asks GitHub for the latest release. Sends only the application version.")
                    }

                    Switch {
                        visible: App.telemetry.configured
                        text: qsTr("Send anonymous usage statistics")
                        checked: App.telemetry.usageEnabled
                        onToggled: App.telemetry.usageEnabled = checked
                    }
                    Label {
                        visible: App.telemetry.configured
                        Layout.fillWidth: true
                        Layout.leftMargin: 8
                        wrapMode: Text.WordWrap; font.pixelSize: 11; color: Theme.textDim
                        text: qsTr("Once a day: counts of runs, verdicts and imports, the machine setup and the app and OS "
                                 + "versions, with a random ID. Never board data, file names, serial numbers or results. "
                                 + "Turning this off deletes the ID and the collected counts.")
                    }
                    RowLayout {
                        visible: App.telemetry.configured && App.telemetry.usageEnabled
                        Layout.leftMargin: 8
                        Button {
                            text: usagePreview.visible ? qsTr("Hide collected data") : qsTr("Show collected data")
                            onClicked: {
                                usagePreview.text = App.telemetry.usagePreview()
                                usagePreview.visible = !usagePreview.visible
                            }
                        }
                        Button {
                            text: qsTr("Delete collected data")
                            onClicked: {
                                App.telemetry.clearUsageData()
                                usagePreview.text = App.telemetry.usagePreview()
                            }
                        }
                    }
                    TextArea {
                        id: usagePreview
                        visible: false
                        readOnly: true
                        Layout.fillWidth: true
                        font.family: Theme.monoFont
                        font.pixelSize: 11
                        wrapMode: TextEdit.Wrap
                    }

                    Switch {
                        text: qsTr("Offer to send a problem report after a crash")
                        checked: App.telemetry.crashOfferEnabled
                        onToggled: App.telemetry.crashOfferEnabled = checked
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.leftMargin: 8
                        wrapMode: Text.WordWrap; font.pixelSize: 11; color: Theme.textDim
                        text: qsTr("You always see the report and decide whether to send it.")
                    }

                    RowLayout {
                        Layout.topMargin: 12
                        Button {
                            text: qsTr("Report a problem…")
                            onClicked: {
                                root.close()
                                root.reportProblemRequested()
                            }
                        }
                        Button {
                            text: qsTr("Privacy notice")
                            onClicked: Qt.openUrlExternally("https://github.com/bitcrushtesting/instaprobeapp/blob/main/docs/PRIVACY.md")
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.topMargin: 8
                        wrapMode: Text.WordWrap; font.pixelSize: 11; color: Theme.textDim
                        text: (App.telemetry.consentDate.getTime()
                               ? qsTr("Choices made on %1.").arg(App.telemetry.consentDate.toLocaleDateString(Qt.locale(), Locale.ShortFormat)) + " "
                               : "")
                              + qsTr("The session log is kept locally in %1.").arg(App.telemetry.logFile)
                    }
                }
            }

            // ---------------------------------------------------------- About
            ScrollView {
                contentWidth: availableWidth
                contentHeight: scrollContent5.implicitHeight + scrollContent5.y + 24
                ColumnLayout {
                    id: scrollContent5
                    width: parent.width - 40
                    x: 20; y: 16
                    spacing: 10

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        textFormat: Text.StyledText
                        text: qsTr("<h3>Instaprobe %1</h3>"
                                 + "<p>Flying-probe in-circuit test control software.</p>"
                                 + "<p>Copyright © 2025-2026 Bitcrush QA FlexCo · <a href=\"https://bitcrushtesting.com\">bitcrushtesting.com</a></p>"
                                 + "<p>This program is free software: you can redistribute it and/or modify it under the terms of the "
                                 + "GNU General Public License as published by the Free Software Foundation, either version 3 of the "
                                 + "License, or (at your option) any later version.</p>"
                                 + "<p>This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without "
                                 + "even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General "
                                 + "Public License for more details: <a href=\"https://www.gnu.org/licenses/gpl-3.0.html\">gnu.org/licenses/gpl-3.0</a>.</p>").arg(App.version)
                        onLinkActivated: (link) => Qt.openUrlExternally(link)
                    }
                    Button {
                        text: qsTr("Third-party licenses…")
                        onClicked: licensesDialog.open()
                    }

                    Label { text: qsTr("Language"); font.bold: true; Layout.topMargin: 10 }
                    ComboBox {
                        Layout.preferredWidth: 260
                        readonly property var codes: ["", "en", "de"]
                        model: [qsTr("System default"), "English", "Deutsch"]
                        currentIndex: Math.max(0, codes.indexOf(App.language))
                        onActivated: (i) => App.language = codes[i]
                    }

                    Label { text: qsTr("Updates"); font.bold: true; Layout.topMargin: 10 }
                    RowLayout {
                        Button {
                            text: App.updates.checking ? qsTr("Checking…") : qsTr("Check now")
                            enabled: !App.updates.checking
                            onClicked: App.updates.check()
                        }
                        Button {
                            visible: App.updates.updateAvailable
                            text: qsTr("Download %1").arg(App.updates.latestVersion)
                            highlighted: true
                            onClicked: App.updates.openRelease()
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        color: App.updates.errorString !== "" ? Theme.error : Theme.textDim
                        text: App.updates.errorString !== "" ? App.updates.errorString
                              : App.updates.updateAvailable ? qsTr("Version %1 is available.").arg(App.updates.latestVersion)
                              : App.updates.latestVersion !== "" ? qsTr("Instaprobe is up to date.")
                              : qsTr("Not checked yet.")
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        font.pixelSize: 11
                        color: Theme.textDim
                        text: qsTr("The check asks GitHub for the latest published release. Only the application version is sent.")
                    }
                }
            }
        }

        // Buttons
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 12
            Button {
                text: qsTr("Defaults")
                visible: bar.currentIndex < 2
                onClicked: {
                    root.cfg = App.settings.defaultConfig(root.cfg.headCount ?? 2)
                    root.cfg = JSON.parse(JSON.stringify(root.cfg))
                }
            }
            Button {
                text: qsTr("Firmware…")
                onClicked: { root.close(); root.firmwareRequested() }
            }
            Button {
                text: qsTr("Diagnostics…")
                onClicked: { root.close(); root.diagnosticsRequested() }
            }
            Item { Layout.fillWidth: true }
            Label {
                visible: App.runner.running
                text: qsTr("Settings cannot be changed while a test is running")
                color: Theme.error
            }
            Button { text: qsTr("Cancel"); onClicked: root.close() }
            Button {
                text: qsTr("Apply")
                highlighted: true
                enabled: !App.runner.running
                onClicked: {
                    App.settings.apply(root.cfg, root.plan, root.learnTolerance)
                    root.close()
                }
            }
        }
    }

    Dialog {
        id: licensesDialog
        title: qsTr("Licenses")
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(820, parent.width - 60)
        height: Math.min(680, parent.height - 60)
        modal: true
        standardButtons: Dialog.Close

        ColumnLayout {
            anchors.fill: parent
            TabBar {
                id: licenseTabs
                Layout.fillWidth: true
                TabButton { font.pixelSize: 15; text: qsTr("Third-party notices") }
                TabButton { font.pixelSize: 15; text: "GPL-3.0" }
                TabButton { font.pixelSize: 15; text: "LGPL-3.0" }
                TabButton { font.pixelSize: 15; text: "LGPL-2.1" }
            }
            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                TextArea {
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.NoWrap
                    font.family: Theme.monoFont
                    font.pixelSize: 11
                    text: licensesDialog.opened
                          ? App.licenseText(["THIRD_PARTY_NOTICES", "LICENSE", "LGPL-3.0", "LGPL-2.1"][licenseTabs.currentIndex])
                          : ""
                }
            }
        }
    }
}
