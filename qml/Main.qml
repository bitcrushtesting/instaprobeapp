// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Universal
import QtQuick.Dialogs
import QtQuick.Layouts
import Instaprobe

ApplicationWindow {
    id: root
    visible: true
    width: 1440
    height: 900
    minimumWidth: 1024
    minimumHeight: 640
    color: Theme.background
    title: (App.dirty ? "• " : "") + App.projectName + " — Instaprobe"

    Universal.theme: Universal.Dark
    Universal.accent: Universal.Orange

    // Head used by jogging, board view double-click and alignment.
    property int activeHead: 0
    readonly property int headCount: App.settings.headCount
    onHeadCountChanged: if (activeHead >= headCount) activeHead = 0

    function saveProject() {
        if (App.projectFile.toString() !== "")
            App.saveProject(App.projectFile)
        else
            saveProjectDialog.open()
    }

    menuBar: HeaderBar {
        onImportClicked: importDialog.open()
        onOpenClicked: openProjectDialog.open()
        onSaveClicked: root.saveProject()
        onAlignClicked: alignmentDialog.open()
        onSettingsClicked: settingsDialog.open()
        onReportClicked: reportDialog.open()
        onHelpClicked: shortcutsDialog.open()
        onReportProblemClicked: problemReportDialog.openFor(false)
        onPrivacyClicked: settingsDialog.openTab(settingsDialog.privacyTab)
        onDiagnosticsClicked: diagnosticsDialog.open()
    }

    footer: FooterBar {
        id: footerBar
        activeHead: root.activeHead
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        Sidebar {
            id: sidebar
            Layout.fillHeight: true
            Layout.preferredWidth: 250
            activeHead: root.activeHead
            onActiveHeadSelected: (h) => root.activeHead = h
        }

        SplitView {
            id: mainSplit
            Layout.fillWidth: true
            Layout.fillHeight: true
            orientation: Qt.Vertical

            handle: Rectangle {
                implicitHeight: 4
                implicitWidth: 4
                color: SplitHandle.pressed ? Theme.accent : (SplitHandle.hovered ? "#444" : "transparent")
            }

            SplitView {
                SplitView.fillHeight: true
                SplitView.minimumHeight: 200
                orientation: Qt.Horizontal
                handle: mainSplit.handle

                CameraGrid {
                    SplitView.fillWidth: true
                    SplitView.minimumWidth: 300
                    activeHead: root.activeHead
                    onActiveHeadSelected: (h) => root.activeHead = h
                }
                BoardView {
                    id: boardView
                    SplitView.preferredWidth: 460
                    SplitView.minimumWidth: 240
                    activeHead: root.activeHead
                }
            }

            ColumnLayout {
                SplitView.preferredHeight: 300
                SplitView.minimumHeight: 120
                visible: footerBar.tablesVisible
                spacing: 0

                TabBar {
                    id: tableTabs
                    Layout.fillWidth: true
                    font.pixelSize: 14
                    TabButton { text: qsTr("Tests (%1)").arg(App.testSteps.count) }
                    TabButton { text: qsTr("Test points (%1)").arg(App.testPoints.count) }
                    TabButton { text: qsTr("Log") }
                }
                StackLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    currentIndex: tableTabs.currentIndex
                    TestSteps { activeHead: root.activeHead }
                    Testpoints {
                        activeHead: root.activeHead
                        onImportRequested: importDialog.open()
                    }
                    LogView {}
                }
            }
        }
    }

    NotificationPanel {
        id: notifications
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 12
        width: 340
        enabled: footerBar.notificationsEnabled
    }

    // Network use starts only after the consent question has been answered.
    // Deferred, so main.cpp can switch the prompts off (--screenshot) first.
    Component.onCompleted: Qt.callLater(startup)
    function startup() {
        if (!App.startupPrompts)
            return
        if (App.telemetry.consentNeeded)
            consentDialog.open()
        else
            afterConsent()
    }
    function afterConsent() {
        App.updates.checkOnStartup()
        App.telemetry.sendUsage(false)
        if (App.telemetry.previousSessionCrashed && App.telemetry.crashOfferEnabled)
            problemReportDialog.openFor(true)
        else
            App.telemetry.dismissCrash()
    }

    Connections {
        target: App.machine
        function onControllerChoiceNeeded(labels) {
            notifications.show(LogModel.Warning,
                               qsTr("Several Instaprobe controllers are connected: %1. Pick one in the port list and press Connect.")
                               .arg(labels.join(", ")))
        }
    }

    // Test points pushed from the KiCad plugin.
    Connections {
        target: App.api
        function onTestPointsReceived(source, count) {
            root.raise()
            root.requestActivate()
            notifications.show(LogModel.Info, qsTr("Received %1 test points from %2").arg(count).arg(source))
        }
    }

    ImportDialog { id: importDialog }
    AlignmentDialog { id: alignmentDialog; activeHead: root.activeHead; onActiveHeadSelected: (h) => root.activeHead = h }
    SettingsDialog {
        id: settingsDialog
        onReportProblemRequested: problemReportDialog.openFor(false)
        onDiagnosticsRequested: diagnosticsDialog.open()
        onFirmwareRequested: firmwareDialog.open()
    }
    DiagnosticsDialog { id: diagnosticsDialog }
    FirmwareDialog { id: firmwareDialog }
    ConsentDialog { id: consentDialog; onAnswered: root.afterConsent() }
    ProblemReportDialog { id: problemReportDialog }

    FileDialog {
        id: openProjectDialog
        title: qsTr("Open project")
        nameFilters: [qsTr("Instaprobe projects (*.ipp)"), qsTr("All files (*)")]
        currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        onAccepted: App.openProject(selectedFile)
    }
    FileDialog {
        id: saveProjectDialog
        title: qsTr("Save project")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "ipp"
        nameFilters: [qsTr("Instaprobe projects (*.ipp)")]
        currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        onAccepted: App.saveProject(selectedFile)
    }
    FileDialog {
        id: reportDialog
        title: qsTr("Export test report")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "csv"
        nameFilters: [qsTr("CSV files (*.csv)")]
        currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        onAccepted: App.exportReport(selectedFile)
    }

    KeyboardShortcuts {
        id: shortcuts
        window: root
        sidebar: sidebar
        boardView: boardView
        tableTabs: tableTabs
        footer: footerBar
        dialogs: ({ "import": importDialog, "open": openProjectDialog, "saveAs": saveProjectDialog,
                    "report": reportDialog, "align": alignmentDialog, "settings": settingsDialog,
                    "help": shortcutsDialog })
        activeHead: root.activeHead
        onActiveHeadSelected: (h) => root.activeHead = h
        onSaveRequested: root.saveProject()
    }
    ShortcutsDialog { id: shortcutsDialog; shortcuts: shortcuts }
}
