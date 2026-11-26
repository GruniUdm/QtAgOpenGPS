// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Menu when we create new field
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts
import AOG

import ".."
import "../components"

Dialog {
    id: fieldNew
    height: 470  * theme.scaleHeight
    width:700  * theme.scaleWidth
    anchors.centerIn: parent
    visible: false
    background: Rectangle {
        color: aogInterface.backgroundColor
    }
    function show(){
        parent.visible = true
    }

    onVisibleChanged: {
        if (visible) {
            newField.text = ""
            jobFields.reset()
        }
    }
    TopLine{
        id: topLine
        titleText: qsTr("New Field")
        onBtnCloseClicked: fieldNew.visible = false
    }

    //color: "lightgray"
    Rectangle{
        id: textEntry
        width:parent.width*0.75
        height: 50  * theme.scaleHeight
        anchors.top:parent.top
        anchors.topMargin: 50
        anchors.horizontalCenter: parent.horizontalCenter
        color: aogInterface.backgroundColor
        border.color: "darkgray"
        border.width: 1
        Text {
            id: newFieldLabel
            anchors.left: parent.left
            anchors.bottom: parent.top
            font.bold: true
            font.pixelSize: 15
            text: qsTr("Enter Field Name")
        }
        KeyboardTextField{
            id: newField
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: newFieldLabel.bottom
            height: 49  * theme.scaleHeight
            selectByMouse: true
            placeholderText: focus || text ? "" : qsTr("New Field Name")
            onTextChanged: {
                for (var i=0; i < FieldInterface.field_list.length ; i++) {
                    if (text === FieldInterface.field_list[i].name) {
                        errorMessage.visible = true
                        break
                    } else
                        errorMessage.visible = false
                }
            }
        }
        Text {
            id: errorMessage
            anchors.top: newField.bottom
            anchors.left: newField.left
            color: "red"
            visible: false
            text: qsTr("This field exists already; please choose another name.")
        }
    }
    Row{
        id: nameAdditives
        anchors.left: parent.left
        anchors.top: textEntry.bottom
        anchors.margins: 30
        spacing: 30
        IconButtonTransparent{
            objectName: "btnAddDate"
            id: marker
            icon.source: prefix + "/images/JobNameCalendar.png"
            Text{
                rightPadding: 10
                anchors.right: parent.left
                anchors.verticalCenter: parent.verticalCenter
                text: "+"
            }
            onClicked: {
                var date = new Date();
                var year = date.getFullYear();
                var month = String(date.getMonth() + 1).padStart(2, '0');
                var day = String(date.getDate()).padStart(2, '0');
                newField.text += " " + `${year}-${month}-${day}`
            }

        }
        IconButtonTransparent{
            objectName: "btnAddTime"
            icon.source: prefix + "/images/JobNameTime.png"
            Text{
                rightPadding: 10
                anchors.right: parent.left
                anchors.verticalCenter: parent.verticalCenter
                text: "+"
            }
            onClicked: {
                var date = new Date();
                var hours = String(date.getHours()).padStart(2, '0');
                var minutes = String(date.getMinutes()).padStart(2, '0');
                newField.text += " " + `${hours}-${minutes}`
            }
        }
    }

    // first job (work session) of the new field
    Text {
        id: jobLabel
        anchors.left: jobFields.left
        anchors.top: nameAdditives.bottom
        anchors.topMargin: 10
        font.bold: true
        font.pixelSize: 15
        color: aogInterface.textColor
        text: qsTr("First Job")
    }
    JobFields {
        id: jobFields
        anchors.top: jobLabel.bottom
        anchors.topMargin: 4
        anchors.horizontalCenter: parent.horizontalCenter
        width: parent.width * 0.75
    }

    Row{
        id: saveClose
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 10
        width: children.width
        height: children.height
        spacing: 10
        IconButtonTransparent{
            onClicked: {
                fieldNew.visible = false
                newField.text = ""
            }
            icon.source: prefix + "/images/Cancel64.png"
        }
        IconButtonTransparent{
            enabled: newField.text !== "" && errorMessage.visible === false;
            objectName: "btnSave"
            icon.source: prefix + "/images/OK64.png"

            onClicked: {
                fieldNew.visible = false
                aog.fieldNew(newField.text.trim(), jobFields.workType, jobFields.taskName, jobFields.notes)
            }
        }
    }
}
