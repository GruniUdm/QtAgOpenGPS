// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Drop down box
import QtQuick
import QtQuick.Controls.Fusion

Item{
    id: itemCombo
    property string text: ""
    property alias model: rootCombo.model
    property alias editable: rootCombo.editable
    property alias currentIndex: rootCombo.currentIndex
    property alias currentText: rootCombo.currentText
    property alias editText: rootCombo.editText
    // When true, pressing Enter after editing only fires editAccepted() so the
    // caller can rename the current item instead of appending a new one.
    property bool renameMode: false

    signal activated()
    signal editAccepted()

    // What a finished edit means.  Shared by the system keyboard (via the
    // ComboBox's accepted) and the custom one (via kbOnEnter), so the two do not
    // drift apart.
    function acceptEdit() {
        // Read the typed text before touching the model.  Appending to it makes
        // the ComboBox call updateCurrentText(), which resets editText to
        // currentText - and it only skips that while its internal "accepting"
        // flag is set, which the system keyboard path goes through but a
        // QML-driven Enter cannot.
        var typed = editText
        if (renameMode) {
            itemCombo.editAccepted()
        } else {
            if (rootCombo.find(currentText) === -1){
                rootComboModel.append({text: typed})
                currentIndex = rootCombo.find(typed)
            }
        }
    }

    implicitWidth: Math.max(combo_text.implicitWidth, rootCombo.implicitWidth)
    implicitHeight: combo_text.implicitHeight + rootCombo.implicitHeight
    TextLine{
        id: combo_text
        anchors.bottom: rootCombo.top
        anchors.left: rootCombo.left
        text: itemCombo.text
    }
    ComboBox{
        id: rootCombo
        editable: true
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.verticalCenter: parent.verticalCenter
        implicitHeight: 40 * theme.scaleHeight
        implicitWidth: 150 * theme.scaleWidth

        // The style's own content item is a plain TextField, which the custom
        // keyboard cannot drive.  This is that same TextField with the bindings
        // Fusion puts on it, swapped for KeyboardTextField so it registers
        // itself and keeps the platform IME out of the way.
        contentItem: KeyboardTextField {
            topPadding: 4
            leftPadding: 4 - rootCombo.padding
            rightPadding: 4 - rootCombo.padding
            bottomPadding: 4

            text: rootCombo.editable ? rootCombo.editText : rootCombo.displayText
            enabled: rootCombo.editable
            autoScroll: rootCombo.editable
            // Fusion binds readOnly to control.down; readOnly itself is the
            // custom keyboard's, hence baseReadOnly.
            baseReadOnly: rootCombo.down
            inputMethodHints: rootCombo.inputMethodHints
            validator: rootCombo.validator
            selectByMouse: rootCombo.selectTextByMouse

            color: rootCombo.editable ? rootCombo.palette.text : rootCombo.palette.buttonText
            selectionColor: rootCombo.palette.highlight
            selectedTextColor: rootCombo.palette.highlightedText
            verticalAlignment: Text.AlignVCenter

            // Enter cannot emit accepted() on a TextInput from QML, so send the
            // keyboard's Enter to the same code the system keyboard reaches.
            kbOnEnter: function() { itemCombo.acceptEdit() }
        }

        model: ListModel{
            id: rootComboModel
        }
        onActivated: itemCombo.activated()
        onAccepted: itemCombo.acceptEdit()
    }
}
