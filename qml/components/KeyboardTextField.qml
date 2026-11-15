// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Base TextField for the custom on screen keyboard.
//
// Every text input the keyboard can drive derives from this (directly or via
// another component) instead of TextField, so that the registration, the
// activation and the platform IME suppression live in exactly one place.
//
// Why readOnly is bound to the user setting
// ----------------------------------------
// Suppressing the platform IME needs QQuickTextInput::readOnly, and it has to
// be set *before* the item takes focus, not from a focus-changed handler:
// QQuickTextInputPrivate::handleFocusEvent() runs inside the focus event and
// calls inputMethod()->show() right there when the input is not read only, so a
// handler of ours would be too late and the system keyboard would already be on
// its way up.  A binding therefore has to do it, and SettingsManager does
// notify (menu_isKeyboardOnChanged exists), so a live binding works.
//
// The trade off is that readOnly cannot be assigned anywhere without losing the
// binding - which is why baseReadOnly exists as a separate property, and why
// KeyboardManager asks for kbRestoreReadOnlyBinding() after it has lifted
// readOnly for one edit.

import QtQuick
import QtQuick.Controls.Fusion
import AOG

TextField {
    id: root

    // The field's own read only state, kept separate from readOnly because
    // assigning readOnly destroys its binding.  Components that used to bind
    // readOnly directly (SpinBoxCustomized, SpinBoxOneDecimal, ...) have to
    // move their condition here.
    property bool baseReadOnly: false

    // Optional label shown on the left of the keyboard's preview strip.
    property string kbCaption: ""

    // Force a layout when KeyboardManager cannot tell from the field itself.
    // "numeric" or "alpha"; empty means "work it out".
    property string kbLayout: ""

    // Force the numpad's decimal separator.  Needed by fields that validate
    // with their own regex instead of a QValidator, which is LatLonTextField.
    property string kbDecimalPoint: ""

    // Invoked when the user presses the keyboard's Enter key, with this field as
    // its argument.  QML cannot emit accepted() or call editingFinished(), so a
    // component that needs that behaviour on Enter routes it through here.
    // Leave null for the plain "close the keyboard" behaviour.
    property var kbOnEnter: null

    // Live: Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS ties the setter to
    // menu_isKeyboardOnChanged(), so toggling the setting takes effect at once.
    readonly property bool kbOn: SettingsManager.menu_isKeyboardOn
    readonly property bool kbWanted: baseReadOnly || kbOn
    readOnly: kbWanted

    // Called by KeyboardManager once it has finished an edit during which it
    // lifted readOnly.  Restores the binding that assigning readOnly destroyed.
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
        // A permanently read only field is not something the keyboard can edit,
        // so it must not take the target away from a field that can be.  It
        // also must not leave a stale keyboard up: release() is a no-op when
        // there is no target.
        if (!kbOn || baseReadOnly) {
            KeyboardManager.release()
            return
        }
        if (activeFocus)
            KeyboardManager.activate(this)
        else
            KeyboardManager.release()
    }

    // The setting can be toggled while this field is focused, and no focus
    // event will come, so both directions are handled here: turning it off drops
    // the target (readOnly also flips live, so the field is back to the platform
    // IME), turning it on raises the keyboard for a field that already has focus.
    onKbOnChanged: {
        if (!kbOn) {
            KeyboardManager.refresh()
            return
        }
        if (activeFocus && !baseReadOnly)
            KeyboardManager.activate(this)
    }
}
