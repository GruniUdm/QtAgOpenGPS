// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Job (work session) details: work type, task name and notes. Used by the
// field-create dialogs (first job of the new field) and StartWorkSession.
// The task name follows "YYYY-MM-DD_<work type>" until the user edits it.
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts

GridLayout {
    id: jobFields
    columns: 2
    columnSpacing: 8
    rowSpacing: 4

    readonly property string workType: workTypeField.text.trim()
    readonly property string taskName: taskNameField.text.trim()
    readonly property string notes: notesField.text

    property string lastAutoName: ""

    function defaultTaskName() {
        var d = new Date()
        var iso = d.getFullYear() + "-" + String(d.getMonth() + 1).padStart(2, "0")
                  + "-" + String(d.getDate()).padStart(2, "0")
        return iso + "_" + (workType !== "" ? workType : "job")
    }

    function updateTaskName() {
        // follow the work type only while the name is untouched
        if (taskNameField.text === lastAutoName || taskNameField.text === "") {
            lastAutoName = defaultTaskName()
            taskNameField.text = lastAutoName
        }
    }

    // call when the hosting dialog opens
    function reset() {
        workTypeBox.model = aog.fieldWorkTypeSuggestions()
        workTypeField.text = ""
        notesField.text = ""
        taskNameField.text = ""
        lastAutoName = ""
        updateTaskName()
    }

    Text { text: qsTr("Work type"); color: aogInterface.textColor }
    RowLayout {
        Layout.fillWidth: true
        spacing: 4
        KeyboardTextField {
            id: workTypeField
            Layout.fillWidth: true
            Layout.preferredHeight: 40 * theme.scaleHeight
            selectByMouse: true
            kbCaption: qsTr("Work type")
            placeholderText: focus || text ? "" : qsTr("e.g. spraying")
            onTextChanged: jobFields.updateTaskName()
        }
        ComboBox {
            id: workTypeBox
            Layout.preferredWidth: 160 * theme.scaleWidth
            Layout.preferredHeight: 40 * theme.scaleHeight
            displayText: qsTr("Choose")
            onActivated: workTypeField.text = currentText
        }
    }

    Text { text: qsTr("Task name"); color: aogInterface.textColor }
    KeyboardTextField {
        id: taskNameField
        Layout.fillWidth: true
        Layout.preferredHeight: 40 * theme.scaleHeight
        selectByMouse: true
        kbCaption: qsTr("Task name")
    }

    Text { text: qsTr("Notes"); color: aogInterface.textColor }
    KeyboardTextField {
        id: notesField
        Layout.fillWidth: true
        Layout.preferredHeight: 40 * theme.scaleHeight
        selectByMouse: true
        kbCaption: qsTr("Notes")
    }
}
