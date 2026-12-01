// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Custom on screen keyboard controller.
//
// This singleton owns everything about the custom (VirtualKeyboard-free) on
// screen keyboard:
//
//   * the registry of text inputs that opted in explicitly (see
//     components/KeyboardTextField.qml and components/KeyboardTextInput.qml)
//   * which of them is currently active
//   * suppression of the platform soft keyboard
//   * the editing API used by components/Keyboard.qml
//   * automatic layout selection
//
// Why readOnly suppresses the platform IME
// ----------------------------------------
// Qt 6 has no input method hint that means "do not show a soft keyboard":
// Qt::ImhNoInputMethod does not exist and
// Qt::AA_DontShowNativeVirtualKeyboard is Windows only.  The one switch every
// platform honours is QQuickTextInput::readOnly:
//
//   * QQuickTextInput::setReadOnly() clears the QQuickItem::ItemAcceptsInputMethod
//     flag, so QQuickTextInput::inputMethodQuery(Qt::ImEnabled) answers false.
//   * QQuickTextInputPrivate::handleFocusEvent() and
//     QQuickTextInput::ensureActiveFocus() only call inputMethod()->show()
//     when the input is *not* read only, so the IME is never even requested.
//   * QQuickTextInput::insert(), remove(), clear() and cursorPosition are NOT
//     gated on readOnly, so the field can still be driven from QML.
//
// Consequences of readOnly, and where they are handled:
//   * a read only TextInput draws no blinking caret, which is why the custom
//     keyboard renders its own caret in the preview strip.
//   * QQuickTextInput::setReadOnly() ends with d->setCursorPosition(d->end()),
//     so every toggle moves the caret to the end; activate()/release() and
//     _edit() save and restore it.
//   * QQuickTextInputPrivate::isUndoAvailable() is
//         return !m_readOnly && m_undoState;
//     and finishChange() rejects an invalid edit with
//         internalUndo(validateFromState) ... if (m_transactions.size()) ...
//     which does nothing at all on a read only input.  A read only field
//     therefore accepts *any* character.  _edit() lifts readOnly for the
//     duration of a single edit so the field's own validator runs again; that
//     is safe because QAndroidInputContext::update() is a no-op and
//     inputMethod()->show() is only reached from ensureActiveFocus() and
//     handleFocusEvent(), neither of which we go through.
//   * assigning readOnly destroys an existing binding, so every component that
//     binds readOnly keeps its "natural" value in a separate property and
//     combines that with customEnabled itself.
//   * QQuickTextInput::insert() emits textChanged() but never textEdited(),
//     readOnly or not, so nothing may rely on textEdited() when the custom
//     keyboard is in use.
//   * QDoubleValidator validates against its own locale and the app runs under
//     ru_RU, where the decimal point is ','.  The numpad asks decimalSeparator
//     which character to press instead of hard coding '.'.
//
// The singleton's creation context is the AOG module, so it can only see
// module level names (SettingsManager).  theme / aogInterface are object ids of
// MainWindow.qml and are not available here.

pragma Singleton

import QtQuick
import AOG

QtObject {
    id: mgr

    // ------------------------------------------------------------------ layout
    //
    // These are plain int constants rather than a QML enum on purpose: a QML
    // enum is only reachable through the *registered* type name
    // (KeyboardManager.Layout.Numeric), which is not in scope inside this file
    // itself, so the singleton could not use its own enum.
    readonly property int layoutAlpha: 0
    readonly property int layoutNumeric: 1

    // Qt::ImhDigitsOnly / Qt::ImhFormattedNumbersOnly, mirrored because QML
    // enums cannot carry explicit values.
    readonly property int imhDigitsOnly: 0x00010000
    readonly property int imhNumbersOnly: 0x00020000

    // ----------------------------------------------------------- public state

    // The user setting (Config > Display > Keyboard).  When false we get out of
    // the way completely and the platform soft keyboard is used as before.
    readonly property bool customEnabled: SettingsManager.menu_isKeyboardOn

    // The text input the custom keyboard is currently driving.
    readonly property var target: _current

    // True while the custom keyboard should be on screen.
    readonly property bool open: customEnabled && _current !== null

    // Alpha or Numeric, derived from the active field.
    readonly property int layout: _pickLayout(_current)

    // Text shown in the preview strip above the keys (masked for passwords).
    readonly property string previewText: _previewText(_current)

    // False while the field's own validator is not happy with the text, used to
    // tint the preview.  QML cannot tell QValidator::Intermediate from
    // Invalid, and both come back as acceptableInput === false, so the check
    // has to let the states a number legitimately passes through on the way
    // in count as valid: a bare sign, a trailing separator.
    readonly property bool previewValid: _previewValid(_current)

    // Caret position inside previewText, for drawing and auto scrolling.
    readonly property int previewCursor: (_current !== null) ? _current.cursorPosition : 0

    // Optional per field caption, declared by the field wrapper.
    readonly property string caption: _readString(_current, "kbCaption")

    // The character the numpad's separator key has to insert.  A field may
    // override it with a kbDecimalPoint property (LatLonTextField does, because
    // its own regex is hard wired to '.').
    readonly property string decimalSeparator: _decimalSeparator(_current)

    // Escape hatch for the few places where Enter means "do the thing":
    // accepted() / editingFinished() are signals and cannot be emitted from
    // QML.  Assigned from Component.onCompleted of those dialogs.
    property var enterHandler: null

    // The application window, assigned once from MainWindow.qml so we can watch
    // active focus as a safety net.
    property var window: null

    // ---------------------------------------------------------- private state

    // Registry of opted in fields.  Not needed for normal operation, but it
    // lets releaseAll() clean up after a dialog was destroyed while focused.
    property var _fields: []
    property var _current: null
    property int _savedCursor: 0
    property string _savedText: ""
    property bool _freshEntry: false

    // Turning the setting off has to drop the current target, or a stale field
    // would still be "open" the next time the setting is turned back on.  The
    // fields watch the setting themselves (see onKbOnChanged in
    // components/KeyboardTextField.qml) and call refresh() from there; a
    // QtObject singleton cannot host a Connections child, and duplicating the
    // watcher in every field wrapper would be no better.

    // ---------------------------------------------------------------- registry

    function register(item) {
        if (item === null || item === undefined)
            return
        for (var i = 0; i < _fields.length; i++) {
            if (_fields[i] === item)
                return
        }
        _fields.push(item)
    }

    function unregister(item) {
        if (_current === item)
            release()
        var idx = _fields.indexOf(item)
        if (idx !== -1)
            _fields.splice(idx, 1)
    }

    // Called by every registered field when it gains or loses active focus.
    //
    // Note that readOnly is deliberately *not* touched here.  A field based on
    // components/KeyboardTextField keeps readOnly bound to the user setting, and
    // that binding has to be in place before the item takes focus: see the
    // handleFocusEvent() note in the header.  Assigning readOnly here would
    // destroy that binding.
    function activate(item) {
        if (item === _current)
            return
        release()
        if (!customEnabled)
            return
        if (!isTextInput(item))
            return
        _savedCursor = item.cursorPosition
        _savedText = item.text
        _current = item
        _freshEntry = _pickLayout(item) === mgr.layoutNumeric
    }

    function release(dropFocus) {
        if (_current === null)
            return
        var item = _current
        _current = null
        _freshEntry = false
        // setReadOnly() is not involved any more, but the caret still has to go
        // back where the user left it after all those edits.
        if (item.cursorPosition !== _savedCursor)
            item.cursorPosition = _savedCursor
        // A Qt Quick Controls TextField forceActiveFocus()es itself on tap, and
        // a read only field starts no IME session, so tapping the same field
        // again while it kept active focus fires no focus change and the
        // keyboard would never come back.  Dropping Item::focus recomputes the
        // whole focus chain (the Qt 6 implementation clears active focus even
        // on a forceActiveFocus()ed item), so the next tap re-focuses the field
        // and onActiveFocusChanged fires afresh.
        //
        // A single `item.focus = false` is not enough for fields nested inside
        // a control though: QQuickSpinBox::focusInEvent() re-asserts active
        // focus on its contentItem the moment its owning focus scope takes
        // focus, so this climbs the parent chain and clears focus on every
        // scope that still holds it (SpinBoxCustomized would otherwise keep a
        // permanently focused editor and never re-open the keyboard).
        if (dropFocus !== false && item.activeFocus === true)
            _dropFocus(item)
    }

    // Clear active focus on `start` and on each parent that still holds it.
    function _dropFocus(start) {
        var node = start
        while (node !== null && node.activeFocus === true) {
            node.focus = false
            node = node.parent
        }
    }

    // Hide / ▼ : "Cancel".  Restore the text as it was when the keyboard
    // started editing this field and do not run kbOnEnter / enterHandler.
    // A field that was untouched releases as-is.
    function cancel() {
        if (_current === null)
            return
        var t = _current
        if (t.text !== _savedText)
            _edit(t, function() { t.text = _savedText })
        release()
    }

    // Safety net for "dialog closed underneath us", window deactivation, ...
    function releaseAll() {
        release()
        _fields = []
    }

    // Called when the user toggles the setting.
    function refresh() {
        if (!customEnabled)
            release(false)
    }

    // ----------------------------------------------------------------- editing

    // True when an object exposes the TextInput API surface we need.  QML has
    // no clean typeof test, so probe for the functions instead.
    function isTextInput(obj) {
        if (obj === null || obj === undefined)
            return false
        return (typeof obj.insert === "function"
                && typeof obj.remove === "function"
                && typeof obj.clear === "function"
                && obj.text !== undefined
                && obj.cursorPosition !== undefined)
    }

    // Every mutation goes through here so the field's own validator keeps
    // working.  See the isUndoAvailable() note in the header: on a read only
    // input finishChange() cannot roll an invalid edit back, so we lift
    // readOnly for the length of the edit only.
    //
    // Lifting means assigning, which destroys a readOnly binding.  A field that
    // owns such a binding hands us kbRestoreReadOnlyBinding() and gets it back
    // afterwards; a field that does not simply stays read only.
    function _edit(t, fn) {
        if (!t.readOnly)
            return fn()

        var before = t.cursorPosition
        t.readOnly = false
        t.cursorPosition = before      // setReadOnly() moved it to the end
        var result = fn()
        var after = t.cursorPosition

        if (typeof t.kbRestoreReadOnlyBinding === "function")
            t.kbRestoreReadOnlyBinding()
        else
            t.readOnly = true

        // setReadOnly() moved the caret to the end again; and when the binding
        // came back it may have done so as well.
        if (t.cursorPosition !== after)
            t.cursorPosition = after
        return result
    }

    // Insert a literal string at the caret.  Returns true only if the field
    // really took the characters, so a rejected key can be answered with a beep
    // instead of silently doing nothing.
    function insert(str) {
        if (_current === null || str === undefined || str === null)
            return false
        var t = _current
        if (!isTextInput(t))
            return false
        if (str.length === 0)
            return true

        var replace = _freshEntry && mgr.layout === mgr.layoutNumeric
        _freshEntry = false

        // The first character replaces the selection, so only the remainder
        // makes the text grow.
        var selLen = (t.selectedText !== undefined) ? t.selectedText.length : 0
        var baseLen = replace ? 0 : t.text.length - selLen
        if (t.maximumLength > 0 && (baseLen + str.length) > t.maximumLength)
            return false

        var before = t.text
        _edit(t, function() {
            if (replace) {
                t.remove(0, t.text.length)
                t.insert(0, str)
                return
            }
            if (t.selectedText !== undefined && t.selectedText.length > 0)
                t.remove(t.selectionStart, t.selectionEnd)
            t.insert(t.cursorPosition, str)
        })
        if (replace && before.length > 0 && t.text.length === 0) {
            _edit(t, function() { t.text = before })
            _freshEntry = true
            return false
        }
        return t.text !== before
    }

    function backspace() {
        if (_current === null)
            return false
        var t = _current
        if (!isTextInput(t))
            return false
        _freshEntry = false
        if (t.selectedText !== undefined && t.selectedText.length === 0
                && t.cursorPosition <= 0)
            return false

        var before = t.text
        _edit(t, function() {
            if (t.selectedText !== undefined && t.selectedText.length > 0) {
                t.remove(t.selectionStart, t.selectionEnd)
            } else {
                t.remove(t.cursorPosition - 1, t.cursorPosition)
            }
        })
        return t.text !== before
    }

    function clearAll() {
        if (_current === null || !isTextInput(_current))
            return false
        _freshEntry = false
        var t = _current
        if (t.text.length === 0)
            return false
        var before = t.text
        _edit(t, function() { t.clear() })
        return t.text !== before
    }

    function moveCursor(delta) {
        if (_current === null)
            return
        var t = _current
        var pos = t.cursorPosition + delta
        if (pos < 0)
            pos = 0
        if (pos > t.text.length)
            pos = t.text.length
        t.deselect()
        t.cursorPosition = pos
    }

    function moveToStart() {
        if (_current === null)
            return
        _current.deselect()
        _current.cursorPosition = 0
    }

    function moveToEnd() {
        if (_current === null)
            return
        var t = _current
        t.deselect()
        t.cursorPosition = t.text.length
    }

    // Numeric "▲/▼" keys step the whole value by ∓1, mirroring the legacy
    // FormNumeric btnDistanceUp / btnDistanceDn.  The replacement goes through
    // _edit() as a remove+insert, so a result the field's own validator rejects
    // is rolled back just like any other rejected key.
    function stepValue(delta) {
        if (_current === null || !isTextInput(_current))
            return false
        _freshEntry = false
        var t = _current
        var before = t.text
        if (before.length === 0)
            return false

        // Map the field's decimal separator onto '.' so the text parses.
        var sep = mgr.decimalSeparator
        var normalized = before
        if (sep !== ".")
            normalized = normalized.split(sep).join(".")
        normalized = normalized.replace(/[^\d.\-+]/g, "")

        var value = Number(normalized)
        if (isNaN(value))
            return false

        // Preserve the precision already typed: "4.2" → "5.2", "4.20" → "5.20".
        var di = normalized.indexOf(".")
        var decimals = di === -1 ? 0 : normalized.length - di - 1
        var next = value + delta
        var out = decimals > 0 ? next.toFixed(Math.min(decimals, 6))
                               : String(next)
        if (sep !== ".")
            out = out.split(".").join(sep)

        if (out === before)
            return false
        _edit(t, function() {
            t.remove(0, t.text.length)
            t.insert(0, out)
        })
        return t.text !== before
    }

    // Enter / Done.
    //
    // QML cannot emit TextInput::accepted() nor call editingFinished(), so a
    // component that needs that behaviour when the user is done typing provides
    // a handler here.  A field's own kbOnEnter wins over the one shot global
    // enterHandler, which stays available for code that has no field to hang it on.
    function commit() {
        if (_current !== null && typeof _current.kbOnEnter === "function") {
            var field = _current
            var fieldHandler = field.kbOnEnter
            release()
            fieldHandler(field)
            return
        }
        if (typeof enterHandler === "function") {
            var handler = enterHandler
            enterHandler = null
            handler(_current)
            return
        }
        release()
    }

    // ----------------------------------------------------------------- helpers

    // A field may state its layout outright; LatLonTextField has neither input
    // method hints nor a validator, it only runs its own regex.
    function _pickLayout(t) {
        if (t === null || t === undefined)
            return mgr.layoutAlpha

        var declared = _readString(t, "kbLayout")
        if (declared !== "")
            return (declared === "numeric") ? mgr.layoutNumeric : mgr.layoutAlpha

        var hints = _readInt(t, "inputMethodHints", 0)
        if ((hints & mgr.imhDigitsOnly) || (hints & mgr.imhNumbersOnly))
            return mgr.layoutNumeric

        // Probe properties rather than String(obj), whose output is an
        // implementation detail: DoubleValidator has decimals, IntValidator has
        // bottom/top, RegExpValidator has regularExpression.
        var v = t.validator
        if (v !== undefined && v !== null) {
            if (_read(v, "decimals") !== undefined)
                return mgr.layoutNumeric
            if (_read(v, "bottom") !== undefined && _read(v, "top") !== undefined)
                return mgr.layoutNumeric
        }
        return mgr.layoutAlpha
    }

    // QDoubleValidator::validate() uses the validator's locale for the decimal
    // point, and under ru_RU that is ',' - a '.' typed into a DoubleValidator
    // field is rejected outright.  QValidator::locale is not exposed to QML, so
    // the app locale is the closest available answer.
    function _decimalSeparator(t) {
        var override = _readString(t, "kbDecimalPoint")
        if (override !== "")
            return override
        return Qt.locale().decimalPoint
    }

    function _previewValid(t) {
        if (t === null || t === undefined)
            return true
        if (_read(t, "acceptableInput") !== false)
            return true
        var s = _readString(t, "text")
        if (s.length === 0)
            return true
        // "-" and "1," are valid prefixes, not mistakes.
        var last = s.charAt(s.length - 1)
        if (last === "-" || last === "+" || last === mgr.decimalSeparator)
            return true
        return false
    }

    // Password fields must not leak into the preview strip either.
    // TextInput.Normal === 0, every other echoMode hides the text.
    function _previewText(t) {
        if (t === null || t === undefined)
            return ""
        if (t.echoMode !== undefined && t.echoMode !== 0) {
            var mask = ""
            for (var i = 0; i < t.text.length; i++)
                mask += "\u2022"
            return mask
        }
        return t.text
    }

    // Read an optional property without raising a binding error.
    function _read(obj, name) {
        if (obj === null || obj === undefined)
            return undefined
        try {
            return obj[name]
        } catch (e) {
            return undefined
        }
    }

    function _readString(obj, name) {
        var v = _read(obj, name)
        return (v === undefined || v === null) ? "" : String(v)
    }

    function _readInt(obj, name, fallback) {
        var v = _read(obj, name)
        return (v === undefined || v === null) ? fallback : Number(v)
    }
}
