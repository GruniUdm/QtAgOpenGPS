// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Menu when we create a field from existing
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts
import AOG
//import Settings

import ".."
import "../components"

Dialog {
    id: fieldFromExisting
    height: 820  * theme.scaleHeight
    width:1000  * theme.scaleWidth
    anchors.centerIn: parent
    visible: false
    background: Rectangle {
        color: aogInterface.backgroundColor
    }
    function show(){
        parent.visible = true
        fieldFromExisting.visible = true
        btnKeepHeadland.isChecked = true
        btnKeepLines.isChecked = true
        jobFields.reset()
    }
    TopLine{
        id: topLine
        titleText: qsTr("Create New Field from Existing Field")
        onBtnCloseClicked: fieldFromExisting.visible = false
    }

    FieldTable {
        id: fieldView
        anchors.top: topLine.bottom
        anchors.bottom: bottomRect.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.rightMargin: 20

        ScrollBar.vertical: ScrollBar {
            id: scrollbar
            anchors.left: fieldFromExisting.right
            anchors.rightMargin: 10
            width: 10
            policy: ScrollBar.AlwaysOn
            active: true
            contentItem.opacity: 1
        }

        onCurrentFieldNameChanged: {
            existingField.text = currentFieldName
            newField.text = currentFieldName
        }
    }

    Rectangle{
        id: bottomRect
        height: parent.height*0.5
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        color: aogInterface.backgroundColor

        // first job (work session) of the new field
        Text {
            id: jobLabel
            anchors.left: jobFields.left
            anchors.top: parent.top
            anchors.topMargin: 8
            font.bold: true
            font.pixelSize: 15
            color: aogInterface.textColor
            text: qsTr("First Job")
        }
        JobFields {
            id: jobFields
            anchors.top: jobLabel.bottom
            anchors.topMargin: 4
            anchors.left: parent.left
            anchors.leftMargin: 10
            width: parent.width * 0.6
        }
        Rectangle{
            id: editFieldName
            height: 50  * theme.scaleHeight
            width: parent.width*0.5
            anchors.left: parent.left
            anchors.bottom: bottomButtons.top
            anchors.bottomMargin: 50
            anchors.topMargin: 20
            anchors.leftMargin: 10
            color: "lightgray"
            border.color: "darkgray"
            border.width: 1
            Text {
                id: existingField
                anchors.left: parent.left
                anchors.bottom: parent.top
                font.bold: true
                font.pixelSize: 15
                text: qsTr("---")
            }
            KeyboardTextField{
                id: newField
                objectName: "fieldFromExisting"
                placeholderText: focus || text ? "" : qsTr("New field name")
                anchors.fill: parent
                selectByMouse: true
                height: 50  * theme.scaleHeight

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
                id: newFieldLabel
                anchors.left: parent.left
                anchors.top: parent.bottom
                font.bold: true
                font.pixelSize: 15
                text: qsTr("Edit Field Name")
            }
            Text {
                id: errorMessage
                anchors.top: newFieldLabel.bottom
                anchors.left: newFieldLabel.left
                color: "red"
                visible: false
                text: qsTr("This field exists already; please change the new name.")
            }

        }
        IconButtonTransparent{
            anchors.verticalCenter: editFieldName.verticalCenter
            anchors.left: editFieldName.right
            anchors.leftMargin: 5
            objectName: "btnBackSpace"
            icon.source: prefix + "/images/BackSpace.png"
            onClicked: newField.text = ""
            height: 50  * theme.scaleHeight
            width: 100  * theme.scaleWidth
        }

        RowLayout{
            id: bottomButtons
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: saveClose.left
            anchors.rightMargin: 10
            anchors.bottomMargin: 20
            anchors.leftMargin: 10
            width: children.width
            height: children.height
            IconButtonTransparent{
                id: btnAddVehicleName
                icon.source: prefix + "/images/Config/Con_VehicleMenu.png"
                Text{
                    rightPadding: 3
                    anchors.right: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    text: "+"
                }
                onClicked: {
                    // Threading Phase 1: Add vehicle name to field
                    newField.text += " " + SettingsManager.vehicle_vehicleName
                }
            }
            IconButtonTransparent{
                id: marker
                icon.source: prefix + "/images/JobNameCalendar.png"
                Text{
                    rightPadding: 3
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
                id: btnAddTime
                icon.source: prefix + "/images/JobNameTime.png"
                Text{
                    rightPadding: 3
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
            IconButtonColor{
                id: btnKeepFlags
                checkable: true
                checked: false
                width: marker.width
                height: marker.height
                icon.source: prefix + "/images/FlagRed.png"
                text: qsTr("Flags")
            }
            IconButtonColor{
                id: btnKeepMapping
                checkable: true
                checked: false
                width: marker.width
                height: marker.height
                icon.source: prefix + "/images/ManualOff.png"
                text: qsTr("Mapping")
            }
            IconButtonColor{
                id: btnKeepHeadland
                checkable: true
                //checked: true
                width: marker.width
                height: marker.height
                icon.source: prefix + "/images/HeadlandMenu.png"
                text: qsTr("Headland")
            }
            IconButtonColor{
                id: btnKeepLines
                checkable: true
                //checked: true
                width: marker.width
                height: marker.height
                icon.source: prefix + "/images/ABLineEdit.png"
                text: qsTr("Lines")
            }
        }
        Row{
            id: saveClose
            anchors.bottom: parent.bottom
            anchors.right: parent.right
            anchors.margins: 5
            width: children.width
            height: children.height
            spacing: 10
            IconButtonTransparent{
                onClicked: {
                    fieldFromExisting.visible = false
                    newField.text = ""
                    existingField.text = ""
                    fieldView.clear_selection()
                }
                icon.source: prefix + "/images/Cancel64.png"
            }
            IconButtonTransparent{
                objectName: "btnSave"
                icon.source: prefix + "/images/OK64.png"
                enabled: (newField.text !== "" && existingField.text !== "" &&
                          newField.text != existingField.text &&
                          errorMessage.visible === false)
                onClicked: {
                    if(newField.text !== "" && existingField.text !== "" &&
                            newField.text != existingField.text) {
                        var flag = 0;
                        if (btnKeepFlags.checked)
                            flag |= FieldInterface.Flags.Flags
                        if (btnKeepHeadland.checked)
                            flag |= FieldInterface.Flags.Headland
                        if (btnKeepLines.checked)
                            flag |= FieldInterface.Flags.Lines
                        if (btnKeepMapping.checked)
                            flag |= FieldInterface.Flags.Mapping

                        fieldFromExisting.visible = false
                        aog.fieldNewFrom(fieldView.currentFieldName, newField.text.trim(), flag,
                                        jobFields.workType, jobFields.taskName, jobFields.notes)
                        newField.text = ""
                        existingField.text = ""
                        fieldView.clear_selection()
                    }
                }
            }
        }
    }
}
