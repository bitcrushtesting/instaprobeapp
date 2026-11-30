// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Instaprobe

// Asked once (and again when Telemetry::kConsentVersion grows): may the app
// check for updates, send anonymous usage statistics, and offer a problem
// report after a crash? Every choice starts unchecked; nothing is sent
// before the user answers. Settings ▸ Privacy changes the answer later.
Popup {
    id: root
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(640, parent.width - 40)
    modal: true
    padding: 24
    closePolicy: Popup.NoAutoClose
    background: Rectangle { color: "#161616"; border.color: "#3a3a3a"; radius: 6 }
    Overlay.modal: Rectangle { color: "#b0000000" }

    signal answered()

    readonly property string privacyUrl: "https://github.com/bitcrushtesting/instaprobeapp/blob/main/docs/PRIVACY.md"

    function answer(updates, usage, crashOffer) {
        App.telemetry.setConsent(updates, usage, crashOffer)
        close()
        answered()
    }

    component Choice: ColumnLayout {
        property alias checked: box.checked
        property alias text: box.text
        property string hint
        Layout.fillWidth: true
        spacing: 0
        CheckBox { id: box; Layout.fillWidth: true }
        Label {
            Layout.fillWidth: true
            Layout.leftMargin: box.indicator.width + box.spacing + box.leftPadding
            text: parent.hint
            wrapMode: Text.WordWrap
            color: Theme.textDim
            font.pixelSize: 11
        }
    }

    ColumnLayout {
        width: parent.width
        spacing: 14

        Label { text: qsTr("Your privacy"); font.pixelSize: 20 }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("Instaprobe works fully offline. It can also use the network for the following, "
                     + "but only if you allow it. Nothing is sent until you choose.")
        }

        Choice {
            id: updates
            text: qsTr("Check for updates once a day")
            hint: qsTr("Asks GitHub for the latest release. Sends only the application version; GitHub sees your IP address.")
        }
        Choice {
            id: usage
            visible: App.telemetry.configured
            text: qsTr("Send anonymous usage statistics")
            hint: qsTr("Once a day: counts such as test runs, verdicts and imports, the machine setup (number of heads), "
                     + "and the app and OS versions, with a random ID. Never board data, file names, serial numbers "
                     + "or measurement results.")
        }
        Choice {
            id: crashOffer
            text: qsTr("Offer to send a problem report after a crash")
            hint: qsTr("If Instaprobe did not exit properly, the next start shows the report it would send. "
                     + "You review it and decide whether to send it.")
        }

        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            textFormat: Text.StyledText
            color: Theme.textDim
            linkColor: Theme.accent
            text: qsTr("Change this at any time in Settings ▸ Privacy. <a href=\"%1\">What exactly is sent</a>")
                  .arg(root.privacyUrl)
            onLinkActivated: (link) => Qt.openUrlExternally(link)
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 6
            spacing: 8
            Button {
                text: qsTr("Decline all")
                onClicked: root.answer(false, false, false)
            }
            Item { Layout.fillWidth: true }
            Button {
                text: qsTr("Save selection")
                onClicked: root.answer(updates.checked, usage.checked && App.telemetry.configured, crashOffer.checked)
            }
            Button {
                text: qsTr("Allow all")
                onClicked: root.answer(true, App.telemetry.configured, true)
            }
        }
    }
}
