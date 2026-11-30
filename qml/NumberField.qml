// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Bitcrush QA FlexCo
import QtQuick
import QtQuick.Controls

// Numeric text field. `value` is the displayed value (bind it), `modified`
// reports what the user entered.
TextField {
    id: root
    property real value: 0
    property int decimals: 3
    property real minimum: -1e12
    property real maximum: 1e12
    signal modified(real value)

    text: Number(value).toFixed(decimals)
    horizontalAlignment: TextInput.AlignRight
    selectByMouse: true
    implicitWidth: 90
    validator: DoubleValidator {
        bottom: root.minimum
        top: root.maximum
        decimals: root.decimals
        notation: DoubleValidator.StandardNotation
        locale: "C"
    }
    color: acceptableInput ? palette.text : "#e74c3c"
    onEditingFinished: {
        const v = Number(text)
        if (!isNaN(v))
            root.modified(v)
    }
}
