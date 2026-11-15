// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// A Textfield input box where we can enter lat/lon
import QtQuick
import QtQuick.Controls.Fusion

KeyboardTextField {
    id: latlon_textfield

    property bool suppress_onchange: false
    property color defaultTextColor

    signal manualTextChanged()

    // The custom keyboard's numpad would otherwise send the locale's decimal
    // point, which is ',' under ru_RU.  Both the check below and the callers
    // (they use Number(text)) need a plain '.', so pin the key to it.
    readonly property string kbLayout: "numeric"
    readonly property string kbDecimalPoint: "."

    Component.onCompleted: {
        defaultTextColor = color
    }

    function set_without_onchange(new_value) {
        suppress_onchange = true
        // Fixed '.' rather than the locale, to match what the check accepts.
        text = Number(new_value).toLocaleString(Qt.locale("en_US"), 'f', 9)
        suppress_onchange = false
    }

    // Save the previous text if validation is not passed.
    property string _lastValidText: ""
    // ... and the caret, so that refusing a character does not throw the caret
    // to the end.  The custom keyboard calls this path for every key that does
    // not fit the format.
    property int _lastCursor: 0

    function _formatIsAccepted(str) {
        // "" , "-" and "12," are half finished input, not mistakes.
        if (str === "" || str === "-" || str === ".")
            return true
        var re = /^-?(\d+\.?\d*|\.\d+)$/
        return re.test(str)
    }

    onTextChanged: {
        if (_formatIsAccepted(text)) {
            _lastValidText = text
            _lastCursor = cursorPosition
        } else {
            // Returning the last valid text
            text = _lastValidText
            // Restoring the cursor position
            cursorPosition = _lastCursor
            return
        }

        var value = Number(text)
        if ((value > 180) || (value < -180)) {
            color = "red"
        } else {
            color = defaultTextColor
        }

        if (!suppress_onchange) {
            manualTextChanged()
        }
    }

    onEditingFinished: {
        var value = Number(text)
        if (value > 180) {
            text = "180.000000000"
        } else if (value < -180) {
            text = "-180.000000000"
        }
    }

    selectByMouse: true
}
