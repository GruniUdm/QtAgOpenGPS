// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Base TextInput for the custom on screen keyboard.
//
// The TextInput twin of components/KeyboardTextField.qml; read that file for the
// reasoning behind the readOnly binding.  Kept separate because a TextInput has
// no Control features, but the keyboard needs exactly the same registration,
// activation and IME suppression.

import QtQuick
import AOG

TextInput {
    id: root

    property bool baseReadOnly: false
    property string kbCaption: ""
    property string kbLayout: ""
    property string kbDecimalPoint: ""
    property var kbOnEnter: null

    readonly property bool kbOn: SettingsManager.menu_isKeyboardOn
    readonly property bool kbWanted: baseReadOnly || kbOn
    readOnly: kbWanted

    function kbRestoreReadOnlyBinding() {
        readOnly = Qt.binding(function() { return root.kbWanted })
    }

    Component.onCompleted: {
        KeyboardManager.register(this)
    }

    Component.onDestruction: {
        KeyboardManager.unregister(this)
    }

    onActiveFocusChanged: {
        // See components/KeyboardTextField.qml: a permanently read only field is
        // not something the keyboard can edit.
        if (!kbOn || baseReadOnly) {
            KeyboardManager.release()
            return
        }
        if (activeFocus)
            KeyboardManager.activate(this)
        else
            KeyboardManager.release()
    }

    // See components/KeyboardTextField.qml: readOnly flips live when the setting
    // is toggled, so both directions are handled without waiting for a focus
    // event that will not come.
    onKbOnChanged: {
        if (!kbOn) {
            KeyboardManager.refresh()
            return
        }
        if (activeFocus && !baseReadOnly)
            KeyboardManager.activate(this)
    }
}
