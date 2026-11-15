// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Custom on screen keyboard — restyled to match the legacy WinForms
// FormKeyboard look.  See the previous revision for the full styling
// rationale.
//
// Cursor buttons behave differently per layout:
//   * alpha layout   → btnCharLeft / btnCharRight move the caret
//   * numeric layout → btnCharLeft / btnCharRight step the value by ∓1
//                       (mirrors FormNumeric's btnDistanceDn / btnDistanceUp)

import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts
import AOG

Popup {
    id: root

    parent: Overlay.overlay
    modal: false
    focus: false
    closePolicy: Popup.NoAutoClose
    padding: 0
    visible: KeyboardManager.open

    x: parent ? (parent.width - width) / 2 : 0
    y: parent ? parent.height - height : 0
    // Alpha stretches over the whole window; the numeric keypad mirrors the
    // legacy FormNumeric, a compact panel centered on the window (C# NumKeypad
    // is 456x430 and FormNumeric 460x545, nowhere near full screen).
    width: numericMode ? numericWidth : (parent ? parent.width : 0)

    // ---- WinForms palette (System.Drawing.SystemColors) -----------------
    readonly property color colActiveCaption:         "lightgray"
    readonly property color colGradientActiveCaption: "gray"
    readonly property color colWhiteSmoke:            "#F5F5F5"
    readonly property color colTurquoise:             "darkgray"
    readonly property color colControlText:           "#000000"
    readonly property color colWindow:                "#FFFFFF"
    readonly property color colBorderDark:            "gray"
    readonly property color colError:                 "#FF0000"

    // ---- Custom key colours ---------------------------------------------
    // Modal keys (shift / lang / clear / backspace) are grey, OK is green,
    // hide is red.  Edit these constants to re-theme the keyboard.
    readonly property color colFnKey:          "#B0B0B0"   // серые служебные
    readonly property color colFnKeyPressed:   "#909090"
    readonly property color colOkKey:          "#4CAF50"   // зелёный OK
    readonly property color colOkKeyPressed:   "#388E3C"
    readonly property color colHideKey:        "#E53935"   // красный ▼
    readonly property color colHideKeyPressed: "#C62828"

    // ---- FormKeyboard.InitializeComponent() geometry --------------------
    readonly property real baseWidth:  942
    readonly property real baseHeight: 454
    // Scaled from the application window, not from this popup's own width:
    // the numeric keypad is deliberately narrower than the window.
    readonly property real uiScale: parent ? parent.width / baseWidth : 1
    readonly property real numericWidth: 460 * uiScale

    implicitHeight: baseHeight * uiScale

    readonly property real stripHeight: 46 * uiScale
    readonly property real keyGap:      4 * uiScale
    readonly property real keyHeight:
        (395 * uiScale - (root.rows.length - 1) * keyGap) / root.rows.length
    readonly property real keyFont:     30 * uiScale
    readonly property real fnKeyFont:   26 * uiScale
    readonly property real cursorBtnW:  73 * uiScale

    background: Rectangle {
        color: root.colActiveCaption
        border.width: 1
        border.color: root.colBorderDark
    }

    // ------------------------------------------------------------- state

    property bool shift: false
    property int manualLayout: -1
    readonly property int layout: manualLayout >= 0 ? manualLayout : KeyboardManager.layout

    // Сопоставление кода языка приложения с раскладкой клавиатуры.
    // Если для языка приложения нет отдельной раскладки, возвращаем "en".
    function languageFromMenu(l) {
        switch (l) {
            case "ru": return "ru"
            case "fr": return "fr"
            case "de": return "de"
            case "pt": return "pt"
            case "sr": return "sr"
            default:   return "en"
        }
    }

    // Клавиша ▼ переключает только два варианта: английский и активный в
    // приложении.  Если активный язык — английский (или для него ещё нет
    // раскладки), список содержит только "en" и переключение ничего не даёт.
    readonly property var kbLayouts: {
        var active = languageFromMenu(SettingsManager.menu_language)
        return active === "en" ? ["en"] : ["en", active]
    }

    property int manualLang: -1

    property string language: (manualLang >= 0 && manualLang < kbLayouts.length)
                              ? kbLayouts[manualLang]
                              : languageFromMenu(SettingsManager.menu_language)

    // True while the numeric keypad is showing; arrows become ±1 steppers.
    readonly property bool numericMode: layout === KeyboardManager.layoutNumeric

    Connections {
        target: KeyboardManager
        function onTargetChanged() { root.manualLayout = -1; root.manualLang = -1; root.shift = false }
    }

    // Сброс ручного выбора раскладки, когда пользователь меняет язык
    // приложения в настройках, иначе manualLang может указывать на
    // устаревший индекс в укороченном kbLayouts.
    Connections {
        target: SettingsManager
        function onMenu_languageChanged() { root.manualLang = -1 }
    }

    // ------------------------------------------------------------- layouts

    function letters(s) {
        var out = []
        for (var i = 0; i < s.length; i++)
            out.push({ t: s[i], u: s[i].toUpperCase() })
        return out
    }

    readonly property var shiftKey:     ({ a: "shift",     t: "⇧", w: 1.5 })
    readonly property var backKey:      ({ a: "backspace", t: "←", w: 1.5 })
    readonly property var clearKey:     ({ a: "clear",     t: "C", w: 1.2 })
    readonly property var spaceKey:     ({ a: "space",     t: "Space", w: 3 })
    readonly property var langKey:      ({ a: "lang",      t: "EN", w: 1.2 })
    readonly property var toNumericKey: ({ a: "layout",    t: "123", w: 1.2 })
    readonly property var toAlphaKey:   ({ a: "layout",    t: "ABC", w: 1.2 })
    readonly property var enterKey:     ({ a: "enter",     t: "OK", w: 2 })
    readonly property var hideKey:      ({ a: "hide",      t: "▼", w: 1.2 })

    // Верхняя строка в алфавитных раскладках — цифры.  При нажатом Shift
    // вместо цифр показываются знаки препинания (поле u), так что буквенные
    // строки не забиваются запятыми и точками.  Набор знаков легко
    // поменять: это просто пары { t, u }.
    readonly property var digitRow: [
        { t: "1", u: "!" },
        { t: "2", u: "?" },
        { t: "3", u: "," },
        { t: "4", u: "." },
        { t: "5", u: ":" },
        { t: "6", u: "/" },
        { t: "7", u: "-" },
        { t: "8", u: "_" },
        { t: "9", u: "(" },
        { t: "0", u: ")" }
    ]

    // Нижняя строка алфавитных раскладок: OK слева от ▼,
    // а ▼ — крайняя правая клавиша.
    readonly property var bottomRow: [clearKey, spaceKey, langKey, hideKey, enterKey]

    readonly property var rowsEn: [
        digitRow,
        letters("qwertyuiop"),
        letters("asdfghjkl"),
        [shiftKey].concat(letters("zxcvbnm").concat([backKey])),
        bottomRow
    ]

    readonly property var rowsRu: [
        digitRow,
        letters("йцукенгшщзх"),
        letters("фывапролджэ"),
        [shiftKey].concat(letters("ячсмитьбю").concat([backKey])),
        bottomRow
    ]

    // French AZERTY.
    readonly property var rowsFr: [
        digitRow,
        letters("azertyuiop"),
        letters("qsdfghjklm"),
        [shiftKey].concat(letters("wxcvbn").concat(letters("éèà")).concat([backKey])),
        bottomRow
    ]

    // German QWERTZ.  The umlauts and ß take uppercase forms of their own
    // ("ß".toUpperCase() would collapse to "SS"), so they are declared as maps.
    readonly property var rowsDe: [
        digitRow,
        letters("qwertzuiop"),
        letters("asdfghjkl"),
        [shiftKey].concat(letters("yxcvbnm"))
            .concat([{ t: "ä", u: "Ä" }, { t: "ö", u: "Ö" },
                     { t: "ü", u: "Ü" }, { t: "ß", u: "ẞ" }])
            .concat([backKey]),
        bottomRow
    ]

    // Portuguese: QWERTY with its own row of accented vowels.
    readonly property var rowsPt: [
        digitRow,
        letters("qwertyuiop"),
        letters("asdfghjkl"),
        [shiftKey].concat(letters("zxcvbnm").concat([backKey])),
        letters("áéíóúãõâêàôç"),
        bottomRow
    ]

    // Serbian, Cyrillic script (all 30 letters reachable).
    readonly property var rowsSr: [
        digitRow,
        letters("љњертзуиоп"),
        letters("асдфгхјклч"),
        [shiftKey].concat(letters("ћђжцвбнмшџ")).concat([backKey]),
        bottomRow
    ]

    // The 4th column follows the usual calculator naming: "⌫" deletes the
    // last symbol (DEL/erase-to-the-left), "AC" clears the whole entry
    // (All Clear).  The alpha layout keeps its own "←"/"C" spare, so these
    // rows declare their own key objects instead of reusing backKey / clearKey.
    readonly property var rowsNumeric: [
        [{ t: "1" }, { t: "2" }, { t: "3" }, { a: "backspace", t: "C" }],
        [{ t: "4" }, { t: "5" }, { t: "6" }, { a: "clear", t: "AC" }],
        [{ t: "7" }, { t: "8" }, { t: "9" }, hideKey],
        [{ t: "-" },{ t: "0" },{ t: KeyboardManager.decimalSeparator },enterKey]
    ]

    readonly property var rows: numericMode
        ? rowsNumeric
        : (language === "ru" ? rowsRu
           : language === "fr" ? rowsFr
           : language === "de" ? rowsDe
           : language === "pt" ? rowsPt
           : language === "sr" ? rowsSr
           : rowsEn)

    // ------------------------------------------------------------- handling

    function labelFor(key) {
        if (key.a === "lang")
            return root.language.toUpperCase()
        if (key.u !== undefined && shift)
            return key.u
        return key.t
    }

    // Цвет клавиши по её действию: служебные — серые, OK — зелёная,
    // ▼ (hide) — красная. Остальные — обычный светлый фон.
    function keyColor(key) {
        switch (key.a) {
            case "shift":
            case "lang":
            case "clear":
            case "backspace": return root.colFnKey
            case "enter":     return root.colOkKey
            case "hide":      return root.colHideKey
            default:          return root.colWhiteSmoke
        }
    }

    // Отдельный цвет нажатого состояния, чтобы зелёная/красная клавиша
    // не превращалась в бирюзовую при нажатии.
    function keyPressedColor(key) {
        switch (key.a) {
            case "shift":
            case "lang":
            case "clear":
            case "backspace": return root.colFnKeyPressed
            case "enter":     return root.colOkKeyPressed
            case "hide":      return root.colHideKeyPressed
            default:          return root.colTurquoise
        }
    }

    // На зелёной и красной клавишах чёрный текст плохо читается.
    function keyTextColor(key) {
        return (key.a === "enter" || key.a === "hide")
               ? "white" : root.colControlText
    }

    function pressKey(key) {
        if (key.a === "shift")     { shift = !shift; return }
        if (key.a === "backspace") { KeyboardManager.backspace(); return }
        if (key.a === "clear")     { KeyboardManager.clearAll(); return }
        if (key.a === "space")     { KeyboardManager.insert(" "); return }
        if (key.a === "lang") {
            var idx = root.kbLayouts.indexOf(root.language)
            if (idx < 0) idx = 0
            root.manualLang = (idx + 1) % root.kbLayouts.length
            return
        }
        if (key.a === "layout") {
            manualLayout = numericMode
                           ? KeyboardManager.layoutAlpha : KeyboardManager.layoutNumeric
            return
        }
        if (key.a === "enter")     { KeyboardManager.commit(); return }
        if (key.a === "hide")      { KeyboardManager.cancel(); return }

        KeyboardManager.insert(labelFor(key))
        if (key.u !== undefined)
            shift = false
    }

    // ------------------------------------------------------------- content

    contentItem: ColumnLayout {
        spacing: root.keyGap

        implicitHeight: root.stripHeight
                         + root.rows.length * root.keyHeight
                         + (root.rows.length + 1) * root.keyGap

        // =============================================================
        // Preview strip + two cursor / stepper buttons
        // =============================================================
        RowLayout {
            id: stripRow
            Layout.fillWidth: true
            Layout.preferredHeight: root.stripHeight
            Layout.topMargin: 4 * root.uiScale
            Layout.leftMargin: 11 * root.uiScale
            Layout.rightMargin: 9 * root.uiScale
            spacing: 6 * root.uiScale

            // ---- "keyboardString" TextBox
            Rectangle {
                id: strip
                Layout.fillWidth: true
                Layout.preferredHeight: root.stripHeight
                color: root.colWindow
                border.width: 1
                border.color: root.colBorderDark

                Text {
                    id: before
                    visible: false
                    text: KeyboardManager.previewText.substring(0, KeyboardManager.previewCursor)
                    font.bold: true
                    font.pixelSize: 24 * root.uiScale
                }
                TextInput {
                    id: hitTest
                    visible: false
                    width: strip.width
                    x: strip.offset
                    text: KeyboardManager.previewText
                    font.bold: true
                    font.pixelSize: 24 * root.uiScale
                }

                readonly property real offset: Math.min(0, width - before.contentWidth - 12)

                Text {
                    id: preview
                    anchors.verticalCenter: parent.verticalCenter
                    x: strip.offset
                    width: Math.max(0, strip.width - 12)
                    text: KeyboardManager.previewText
                    color: KeyboardManager.previewValid ? root.colControlText : root.colError
                    font.bold: true
                    font.pixelSize: 24 * root.uiScale
                    clip: true
                    elide: Text.ElideNone
                }

                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 4 * root.uiScale
                    anchors.verticalCenter: parent.verticalCenter
                    visible: KeyboardManager.caption !== ""
                    text: KeyboardManager.caption
                    color: root.colControlText
                    opacity: 0.5
                    font.pixelSize: 12 * root.uiScale
                }

                Rectangle {
                    // readOnly fields draw no caret themselves, so the keyboard
                    // renders its own, tracking previewCursor.
                    objectName: "kbCaret"
                    visible: KeyboardManager.open
                    anchors.verticalCenter: parent.verticalCenter
                    x: strip.offset + before.contentWidth
                    width: 2
                    height: 26 * root.uiScale
                    color: root.colControlText
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: function(mouse) {
                        // Caret placement only makes sense in text mode.
                        if (root.numericMode) return
                        var pos = hitTest.positionAt(mouse.x - hitTest.x)
                        KeyboardManager.moveToStart()
                        KeyboardManager.moveCursor(pos)
                    }
                }
            }

            // ---- btnCharLeft / btnDistanceDn
            // In numeric mode: step value by −1.  Otherwise: move caret left.
            // The same triangles as in numeric mode, rotated 90° to point left:
            // the solid ▼/▲ glyphs render identically (◀/▶ fell back to a
            // different-style glyph in the device font).
            Rectangle {
                id: btnCharLeft
                Layout.preferredWidth: root.cursorBtnW
                Layout.preferredHeight: root.stripHeight
                color: leftArea.pressed ? root.colTurquoise : root.colWhiteSmoke
                border.width: 0

                Text {
                    anchors.centerIn: parent
                    text: "▼"
                    rotation: root.numericMode ? 0 : 90
                    color: root.colControlText
                    font.pixelSize: 20 * root.uiScale
                }

                MouseArea {
                    id: leftArea
                    anchors.fill: parent
                    onClicked: {
                        if (root.numericMode)
                            KeyboardManager.stepValue(-1)
                        else
                            KeyboardManager.moveCursor(-1)
                    }
                }
            }

            // ---- btnCharRight / btnDistanceUp
            Rectangle {
                id: btnCharRight
                Layout.preferredWidth: root.cursorBtnW
                Layout.preferredHeight: root.stripHeight
                color: rightArea.pressed ? root.colTurquoise : root.colWhiteSmoke
                border.width: 0

                Text {
                    anchors.centerIn: parent
                    text: "▲"
                    rotation: root.numericMode ? 0 : 90
                    color: root.colControlText
                    font.pixelSize: 20 * root.uiScale
                }

                MouseArea {
                    id: rightArea
                    anchors.fill: parent
                    onClicked: {
                        if (root.numericMode)
                            KeyboardManager.stepValue(1)
                        else
                            KeyboardManager.moveCursor(1)
                    }
                }
            }
        }

        // =============================================================
        // Keyboard plate
        // =============================================================
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 5 * root.uiScale
            Layout.rightMargin: 5 * root.uiScale
            Layout.bottomMargin: 4 * root.uiScale
            color: root.colGradientActiveCaption
            border.width: 1
            border.color: root.colBorderDark

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 4 * root.uiScale
                spacing: root.keyGap

                Repeater {
                    model: root.rows

                    delegate: RowLayout {
                        Layout.fillWidth: true
                        Layout.preferredHeight: root.keyHeight
                        Layout.fillHeight: true
                        spacing: root.keyGap

                        Repeater {
                            id: innerRepeater
                            objectName: "kbInnerRepeater"
                            model: modelData

                            delegate: Rectangle {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                // The numeric keypad mirrors the C# NumKeypad,
                                // where every key is the same 93x92 size: the
                                // alpha widths (⇧/Space/OK spans) only apply in
                                // alpha mode.
                                Layout.preferredWidth: root.keyHeight
                                                    * ((root.numericMode
                                                        || modelData.w === undefined) ? 1
                                                      : modelData.w)
                                radius: 0
                                color: keyArea.pressed
                                       ? root.keyPressedColor(modelData)
                                       : root.keyColor(modelData)
                                border.width: 1
                                border.color: (modelData.a === "shift" && root.shift)
                                              ? root.colTurquoise : root.colBorderDark

                                Text {
                                    anchors.centerIn: parent
                                    text: root.labelFor(modelData)
                                    color: root.keyTextColor(modelData)
                                    font.bold: modelData.a !== undefined
                                    font.pixelSize: (modelData.a !== undefined
                                                     ? root.fnKeyFont
                                                     : root.keyFont)
                                }

                                MouseArea {
                                    id: keyArea
                                    anchors.fill: parent
                                    onClicked: root.pressKey(modelData)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
