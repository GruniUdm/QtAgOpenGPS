// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Phase 3: two-column "Start Work Session" picker (modelled on AgOpenWeb's
// StartWorkSessionDialog). Left: fields list. Right: selected field's job
// history + a New-Job mini-form. Opening a field goes through a job (work
// session); "Open Field Only" opens geometry without an active session.
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts
import AOG

import ".."
import "../components"

Dialog {
    id: startWorkSession
    visible: false
    height: 620 * theme.scaleHeight
    width: 1040 * theme.scaleWidth
    anchors.centerIn: parent
    modal: false

    background: Rectangle { color: aogInterface.backgroundColor }

    property string selectedField: ""
    property int selectedJobId: -1

    function open() {
        FieldInterface.updateList()
        visible = true
    }

    function refreshJobs() {
        if (selectedField !== "")
            aog.fieldRequestJobList(selectedField)
    }

    function defaultTaskName() {
        var d = new Date()
        var iso = d.getFullYear() + "-" + String(d.getMonth()+1).padStart(2,"0")
                  + "-" + String(d.getDate()).padStart(2,"0")
        var wt = workTypeBox.editText.trim()
        return iso + "_" + (wt !== "" ? wt : "job")
    }

    TopLine {
        id: topLine
        titleText: qsTr("Start Work Session")
        onBtnCloseClicked: startWorkSession.visible = false
    }

    RowLayout {
        anchors.top: topLine.bottom
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: 8
        spacing: 8

        // ===== Left column: fields =====
        ColumnLayout {
            Layout.preferredWidth: parent.width * 0.42
            Layout.fillHeight: true
            spacing: 4

            FieldTable {
                id: fieldTable
                Layout.fillWidth: true
                Layout.fillHeight: true
                adjustWidth: -10
                sortBy: 1
                onCurrentFieldNameChanged: {
                    startWorkSession.selectedField = currentFieldName
                    startWorkSession.selectedJobId = -1
                    startWorkSession.refreshJobs()
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                IconButtonTransparent {
                    id: newFieldBtn
                    icon.source: prefix + "/images/FileNew.png"
                    text: qsTr("New Field")
                    onClicked: {
                        startWorkSession.visible = false
                        fieldNew.visible = true
                    }
                }
                IconButtonTransparent {
                    id: deleteFieldBtn
                    icon.source: prefix + "/images/skull.png"
                    text: qsTr("Delete Field")
                    enabled: startWorkSession.selectedField !== ""
                    onClicked: {
                        FieldInterface.deleteField(startWorkSession.selectedField)
                        fieldTable.clear_selection()
                        startWorkSession.selectedField = ""
                        startWorkSession.selectedJobId = -1
                    }
                }
            }
        }

        // ===== Right column: selected field detail =====
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 6

            Text {
                text: startWorkSession.selectedField !== "" ? startWorkSession.selectedField
                                                            : qsTr("Select a field")
                font.pixelSize: 22
                font.bold: true
                color: aogInterface.textColor
            }

            Text {
                text: qsTr("Jobs (tap to resume)")
                font.pixelSize: 16
                color: aogInterface.textColor
                visible: startWorkSession.selectedField !== ""
            }

            // job history
            ListView {
                id: jobList
                Layout.fillWidth: true
                Layout.preferredHeight: 180 * theme.scaleHeight
                clip: true
                visible: startWorkSession.selectedField !== ""
                model: FieldInterface.job_list
                spacing: 2
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                delegate: Rectangle {
                    id: jobDelegate
                    width: jobList.width
                    height: 46 * theme.scaleHeight
                    required property var modelData
                    color: jobDelegate.modelData.id === startWorkSession.selectedJobId
                           ? "light blue" : "light grey"
                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 5
                        spacing: 8
                        Text {
                            Layout.fillWidth: true
                            text: jobDelegate.modelData.taskName
                            font.pixelSize: 16
                            elide: Text.ElideRight
                        }
                        Text {
                            text: jobDelegate.modelData.workType
                            font.pixelSize: 14
                            color: "#555"
                        }
                        Text {
                            text: jobDelegate.modelData.status
                            font.pixelSize: 13
                            color: jobDelegate.modelData.status === "done" ? "#2a7" : "#a60"
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: startWorkSession.selectedJobId = jobDelegate.modelData.id
                        onDoubleClicked: {
                            aog.fieldOpenJob(startWorkSession.selectedField, jobDelegate.modelData.id)
                            startWorkSession.visible = false
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                visible: startWorkSession.selectedField !== ""
                IconButtonTransparent {
                    icon.source: prefix + "/images/pathResumeStart.png"
                    text: qsTr("Resume Job")
                    enabled: startWorkSession.selectedJobId > 0
                    onClicked: {
                        aog.fieldOpenJob(startWorkSession.selectedField, startWorkSession.selectedJobId)
                        startWorkSession.visible = false
                    }
                }
                IconButtonTransparent {
                    icon.source: prefix + "/images/skull.png"
                    text: qsTr("Delete Job")
                    enabled: startWorkSession.selectedJobId > 0
                    onClicked: {
                        aog.fieldDeleteJob(startWorkSession.selectedJobId)
                        startWorkSession.selectedJobId = -1
                        startWorkSession.refreshJobs()
                    }
                }
            }

            // ===== New job mini-form =====
            Rectangle { Layout.fillWidth: true; height: 1; color: "#999"; visible: startWorkSession.selectedField !== "" }

            Text {
                text: qsTr("New Job")
                font.pixelSize: 16
                font.bold: true
                color: aogInterface.textColor
                visible: startWorkSession.selectedField !== ""
            }

            GridLayout {
                columns: 2
                Layout.fillWidth: true
                visible: startWorkSession.selectedField !== ""
                columnSpacing: 8
                rowSpacing: 4

                Text { text: qsTr("Work type"); color: aogInterface.textColor }
                ComboBox {
                    id: workTypeBox
                    Layout.fillWidth: true
                    editable: true
                    model: ["fertilizing", "spraying", "seeding", "cultivating", "tillage", "harvesting"]
                    onEditTextChanged: taskNameField.text = startWorkSession.defaultTaskName()
                }

                Text { text: qsTr("Task name"); color: aogInterface.textColor }
                TextField {
                    id: taskNameField
                    Layout.fillWidth: true
                    text: startWorkSession.defaultTaskName()
                }

                Text { text: qsTr("Notes"); color: aogInterface.textColor; Layout.alignment: Qt.AlignTop }
                TextArea {
                    id: notesField
                    Layout.fillWidth: true
                    Layout.preferredHeight: 60 * theme.scaleHeight
                    wrapMode: TextEdit.Wrap
                }
            }

            RowLayout {
                Layout.fillWidth: true
                visible: startWorkSession.selectedField !== ""
                IconButtonTransparent {
                    icon.source: prefix + "/images/FileOpen.png"
                    text: qsTr("Open Field Only")
                    onClicked: {
                        aog.fieldOpenOnly(startWorkSession.selectedField)
                        startWorkSession.visible = false
                    }
                }
                IconButtonTransparent {
                    icon.source: prefix + "/images/FileNewAndGo.png"
                    text: qsTr("Start New Job")
                    onClicked: {
                        aog.fieldOpenNewJob(startWorkSession.selectedField,
                                            workTypeBox.editText.trim(),
                                            notesField.text,
                                            taskNameField.text.trim())
                        startWorkSession.visible = false
                    }
                }
            }

            Item { Layout.fillHeight: true }
        }
    }
}