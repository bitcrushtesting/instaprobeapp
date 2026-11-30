// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
import QtQuick
import QtQuick.Controls
import Instaprobe

// All keyboard shortcuts, plus the help text the shortcut sheet (F1) shows.
// Keys that move the machine always need a modifier (Alt / ⌥), so a stray key
// press in a text field never moves a head.
Item {
    id: root

    // Wired up by Main.qml
    property var window
    property var sidebar
    property var boardView
    property var tableTabs
    property var footer
    property var dialogs: ({})   // import, open, saveAs, report, align, settings, help
    property int activeHead: 0
    signal activeHeadSelected(int head)
    signal saveRequested()

    readonly property var head: App.machine.head(activeHead)
    readonly property bool canMove: App.machine.connected && !App.runner.running && head && !head.busy && head.homed
    readonly property bool idle: App.machine.connected && !App.runner.running
    readonly property var steps: [0.01, 0.1, 1, 10]
    // Qt maps "Ctrl" to ⌘ on macOS; ⌘Tab and F11 belong to the system there.
    readonly property bool mac: Qt.platform.os === "osx"
    readonly property string nextTableKey: mac ? "Meta+Tab" : "Ctrl+Tab"
    readonly property string previousTableKey: mac ? "Meta+Shift+Tab" : "Ctrl+Shift+Tab"
    readonly property string fullScreenKey: mac ? "Ctrl+Meta+F" : "F11"

    function jog(dx, dy, factor) {
        if (!canMove)
            return
        const s = sidebar.controlPanel.stepSize * factor
        App.machine.jog(activeHead, dx * s, dy * s)
    }
    function changeStep(direction) {
        const i = steps.indexOf(sidebar.controlPanel.stepSize)
        sidebar.controlPanel.stepSize = steps[Math.max(0, Math.min(steps.length - 1, i + direction))]
    }

    // Help: [group, [[keys, description], ...]]. Keys use Qt's portable names.
    readonly property var groups: [
        [qsTr("Project"), [
            ["Ctrl+O", qsTr("Open project")],
            ["Ctrl+S", qsTr("Save project")],
            ["Ctrl+Shift+S", qsTr("Save project as")],
            ["Ctrl+I", qsTr("Import KiCad test points")],
            ["Ctrl+E", qsTr("Export test report")],
            ["Ctrl+,", qsTr("Settings")],
            ["Ctrl+Q", qsTr("Quit")]]],
        [qsTr("Test run"), [
            ["F5", qsTr("Start / resume")],
            ["F6", qsTr("Pause after this step / resume")],
            ["Shift+F5", qsTr("Stop after this step")],
            ["Esc", qsTr("Emergency stop: all heads, immediately")],
            ["Ctrl+G", qsTr("Regenerate tests")],
            ["Ctrl+R", qsTr("Re-plan head assignment")]]],
        [qsTr("Machine"), [
            ["Ctrl+1 … Ctrl+4", qsTr("Select head 1–4")],
            ["Alt+←→↑↓", qsTr("Jog the selected head by one step")],
            ["Alt+Shift+←→↑↓", qsTr("Jog by ten steps")],
            ["Alt+- / Alt+=", qsTr("Smaller / larger jog step")],
            ["Alt+H", qsTr("Home the selected head")],
            ["Alt+Shift+H", qsTr("Home all heads")],
            ["Alt+P", qsTr("Probe down / up")],
            ["Alt+L", qsTr("Probe head light on / off")],
            ["Ctrl+D", qsTr("Detect the pad under the camera")],
            ["Ctrl+L", qsTr("Board alignment")],
            ["Ctrl+K", qsTr("Find the controller")]]],
        [qsTr("View"), [
            ["Ctrl+T", qsTr("Show / hide tables")],
            [nextTableKey, qsTr("Next table (tests, test points, log)")],
            ["Ctrl+B", qsTr("Board labels on / off")],
            ["Ctrl++ / Ctrl+-", qsTr("Zoom the board view")],
            ["Ctrl+0", qsTr("Fit the board")],
            [fullScreenKey, qsTr("Full screen")],
            ["F1", qsTr("This overview")]]]
    ]

    // Show a portable key name the way the platform writes it (⌘⌥⇧ on macOS).
    function nativeKeys(keys) {
        if (Qt.platform.os !== "osx")
            return keys
        return keys.replace(/Ctrl\+/g, "⌘").replace(/Alt\+/g, "⌥").replace(/Shift\+/g, "⇧").replace(/Meta\+/g, "⌃")
    }

    // ---- Project
    Shortcut { sequences: [StandardKey.Open]; onActivated: root.dialogs.open.open() }
    Shortcut { sequences: [StandardKey.Save]; onActivated: root.saveRequested() }
    Shortcut { sequences: [StandardKey.SaveAs]; onActivated: root.dialogs.saveAs.open() }
    Shortcut { sequence: "Ctrl+I"; onActivated: root.dialogs.import.open() }
    Shortcut { sequence: "Ctrl+E"; enabled: App.testSteps.count > 0; onActivated: root.dialogs.report.open() }
    Shortcut { sequences: [StandardKey.Preferences, "Ctrl+,"]; onActivated: root.dialogs.settings.open() }
    Shortcut { sequences: [StandardKey.Quit]; enabled: !App.runner.running; onActivated: Qt.quit() }

    // ---- Test run
    Shortcut { sequence: "F5"; onActivated: App.runner.running ? App.runner.resume() : App.runner.start() }
    Shortcut { sequence: "F6"; onActivated: App.runner.paused ? App.runner.resume() : App.runner.pause() }
    Shortcut { sequence: "Shift+F5"; onActivated: App.runner.stop() }
    // Emergency stop works everywhere, also while a dialog is open.
    Shortcut {
        sequence: "Esc"
        context: Qt.ApplicationShortcut
        onActivated: { App.runner.stop(); App.machine.emergencyStop() }
    }
    Shortcut { sequence: "Ctrl+G"; enabled: App.testPoints.count > 0 && !App.runner.running; onActivated: App.generateTests() }
    Shortcut { sequence: "Ctrl+R"; enabled: App.testSteps.count > 0 && !App.runner.running; onActivated: App.planTests() }

    // ---- Machine
    Repeater {
        model: 4
        Item {
            required property int index
            Shortcut {
                sequence: "Ctrl+" + (index + 1)
                enabled: index < App.settings.headCount
                onActivated: root.activeHeadSelected(index)
            }
        }
    }
    Shortcut { sequence: "Alt+Left"; onActivated: root.jog(-1, 0, 1) }
    Shortcut { sequence: "Alt+Right"; onActivated: root.jog(1, 0, 1) }
    Shortcut { sequence: "Alt+Up"; onActivated: root.jog(0, 1, 1) }
    Shortcut { sequence: "Alt+Down"; onActivated: root.jog(0, -1, 1) }
    Shortcut { sequence: "Alt+Shift+Left"; onActivated: root.jog(-1, 0, 10) }
    Shortcut { sequence: "Alt+Shift+Right"; onActivated: root.jog(1, 0, 10) }
    Shortcut { sequence: "Alt+Shift+Up"; onActivated: root.jog(0, 1, 10) }
    Shortcut { sequence: "Alt+Shift+Down"; onActivated: root.jog(0, -1, 10) }
    Shortcut { sequence: "Alt+-"; onActivated: root.changeStep(-1) }
    Shortcut { sequences: ["Alt+=", "Alt++"]; onActivated: root.changeStep(1) }
    Shortcut { sequence: "Alt+H"; enabled: root.idle; onActivated: App.machine.home(root.activeHead) }
    Shortcut { sequence: "Alt+Shift+H"; enabled: root.idle; onActivated: App.machine.homeAll() }
    Shortcut {
        sequence: "Alt+P"
        enabled: root.idle && root.head && root.head.homed && !root.head.busy
        onActivated: App.machine.setProbe(root.activeHead, !root.head.probeDown)
    }
    Shortcut {
        sequence: "Alt+L"
        enabled: App.machine.connected && root.head
        onActivated: App.machine.setLight(root.activeHead, !root.head.light)
    }
    Shortcut { sequence: "Ctrl+D"; onActivated: App.camera(root.activeHead).detect() }
    Shortcut { sequence: "Ctrl+L"; enabled: App.testPoints.count > 0; onActivated: root.dialogs.align.open() }
    Shortcut { sequence: "Ctrl+K"; enabled: !App.machine.connected; onActivated: App.machine.findController() }

    // ---- View
    Shortcut { sequence: "Ctrl+T"; onActivated: root.footer.tablesVisible = !root.footer.tablesVisible }
    Shortcut {
        sequences: [StandardKey.NextChild, root.nextTableKey]
        onActivated: root.tableTabs.currentIndex = (root.tableTabs.currentIndex + 1) % root.tableTabs.count
    }
    Shortcut {
        sequences: [StandardKey.PreviousChild, root.previousTableKey]
        onActivated: root.tableTabs.currentIndex = (root.tableTabs.currentIndex + root.tableTabs.count - 1) % root.tableTabs.count
    }
    Shortcut { sequence: "Ctrl+B"; onActivated: root.boardView.toggleLabels() }
    Shortcut { sequences: [StandardKey.ZoomIn, "Ctrl+="]; onActivated: root.boardView.zoomBy(1.25) }
    Shortcut { sequences: [StandardKey.ZoomOut]; onActivated: root.boardView.zoomBy(0.8) }
    Shortcut { sequence: "Ctrl+0"; onActivated: root.boardView.fit() }
    Shortcut {
        sequences: [StandardKey.FullScreen, root.fullScreenKey]
        onActivated: root.window.visibility = root.window.visibility === Window.FullScreen ? Window.Windowed : Window.FullScreen
    }
    Shortcut { sequences: [StandardKey.HelpContents, "F1"]; onActivated: root.dialogs.help.open() }
}
