// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Menu when we want to open a field.
//
// Two pages in one dialog: the field list is shown first; tapping a field
// switches the page to that field's jobs, where a job can be resumed. The
// field page has "Delete Field" / "New Field", the job page has
// "Delete Job" / "Create Job" / "Resume Job".
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts
import AOG

import ".."
import "../components"

Dialog {
    id: fieldOpen
    visible: false
    height: 560 * theme.scaleHeight
    width: 900 * theme.scaleWidth
    anchors.centerIn: parent
    modal: false

    // 0 = field list, 1 = jobs of selectedField
    property int page: 0
    property int sortBy: 1
    property string selectedField: ""
    property int selectedJobId: -1
    property bool creatingJob: false

    function show() {
        page = 0
        selectedField = ""
        selectedJobId = -1
        creatingJob = false
        fieldTable.clear_selection()
        FieldInterface.updateList()
        parent.visible = true
        visible = true
    }

    function openJobs(fieldName) {
        selectedField = fieldName
        selectedJobId = -1
        creatingJob = false
        jobTable.refresh()
        aog.fieldRequestJobList(fieldName)   // Qt 6.8 MODERN: Direct Q_INVOKABLE call
        page = 1
    }

    function refreshJobs() {
        if (selectedField !== "")
            aog.fieldRequestJobList(selectedField)
    }

    onVisibleChanged: {
        if (!visible) {
            page = 0
            selectedField = ""
            selectedJobId = -1
            creatingJob = false
            fieldTable.clear_selection()
        }
    }

    background: Rectangle {
        color: aogInterface.backgroundColor
    }

    TopLine {
        id: topLine
        titleText: fieldOpen.page === 0
                   ? qsTr("Open Field")
                   : qsTr("Jobs — %1").arg(fieldOpen.selectedField)
        onBtnCloseClicked: fieldOpen.visible = false
    }

    // ===== Page 0: field list =====
    FieldTable {
        id: fieldTable
        anchors.top: topLine.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: fieldButtons.top
        anchors.margins: 10
        anchors.rightMargin: 25
        visible: fieldOpen.page === 0

        adjustWidth: -scrollbar.width
        sortBy: fieldOpen.sortBy
        onFieldActivated: (fieldName) => fieldOpen.openJobs(fieldName)

        ScrollBar.vertical: ScrollBar {
            id: scrollbar
            width: 10
            policy: ScrollBar.AlwaysOn
            active: true
            contentItem.opacity: 1
        }
    }

    Rectangle {
        id: fieldButtons
        z: 4
        visible: fieldOpen.page === 0
        height: deleteField.implicitHeight
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.leftMargin: 5
        anchors.rightMargin: 5
        anchors.bottomMargin: 5
        color: aogInterface.backgroundColor

        Row {
            anchors.left: parent.left
            spacing: 4
            IconButtonTransparent {
                id: deleteField
                objectName: "btnDeleteField"
                icon.source: prefix + "/images/skull.png"
                text: qsTr("Delete Field")
                enabled: fieldTable.currentIndex > -1
                onClicked: {
                    FieldInterface.deleteField(fieldTable.currentFieldName) // Qt 6.8 MODERN: Direct Q_INVOKABLE call
                    fieldTable.clear_selection()
                }
            }
            IconButtonTransparent {
                id: newField
                objectName: "btnNewField"
                icon.source: prefix + "/images/FileNew.png"
                text: qsTr("New Field")
                onClicked: {
                    fieldOpen.visible = false
                    fieldNew.visible = true
                }
            }
        }

        Row {
            anchors.right: parent.right
            spacing: 4
            IconButtonTransparent {
                id: closeFields
                objectName: "btnCancel"
                icon.source: prefix + "/images/Cancel64.png"
                text: qsTr("Cancel")
                onClicked: {
                    fieldTable.clear_selection()
                    fieldOpen.close()
                }
            }
        }
    }

    // ===== Page 1: jobs of the selected field =====
    JobTable {
        id: jobTable
        anchors.top: topLine.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: newJobPanel.visible ? newJobPanel.top : jobButtons.top
        anchors.margins: 10
        anchors.rightMargin: 25
        visible: fieldOpen.page === 1

        adjustWidth: -jobScrollbar.width
        jobs: FieldInterface.job_list
        onCurrentJobIdChanged: fieldOpen.selectedJobId = currentJobId

        ScrollBar.vertical: ScrollBar {
            id: jobScrollbar
            width: 10
            policy: ScrollBar.AlwaysOn
            active: true
            contentItem.opacity: 1
        }
    }

    // first job of a brand new field is entered in the New Field dialog;
    // here the user adds a further job to an existing field
    Rectangle {
        id: newJobPanel
        z: 4
        visible: fieldOpen.page === 1 && fieldOpen.creatingJob
        // sized from its own children: jobTable anchors to top/bottom of this
        // panel, so binding the height to jobForm/jobFormButtons (which live
        // inside it) would make the panel depend on itself
        height: jobFormLayout.implicitHeight + jobFormButtons.implicitHeight + 25
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: jobButtons.top
        anchors.margins: 10
        color: aogInterface.backgroundColor
        border.color: aogInterface.borderColor
        border.width: 1

        Column {
            id: jobFormLayout
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.margins: 10
            spacing: 4

            JobFields {
                id: jobForm
                width: parent.width
            }
        }

        Row {
            id: jobFormButtons
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: 5
            spacing: 4
            IconButtonTransparent {
                icon.source: prefix + "/images/Cancel64.png"
                text: qsTr("Cancel")
                onClicked: fieldOpen.creatingJob = false
            }
            IconButtonTransparent {
                objectName: "btnSaveJob"
                icon.source: prefix + "/images/OK64.png"
                text: qsTr("Save")
                enabled: jobForm.taskName !== ""
                onClicked: {
                    aog.fieldOpenNewJob(fieldOpen.selectedField,
                                        jobForm.workType,
                                        jobForm.notes,
                                        jobForm.taskName)
                    fieldOpen.creatingJob = false
                    fieldOpen.visible = false
                }
            }
        }
    }

    Rectangle {
        id: jobButtons
        z: 4
        visible: fieldOpen.page === 1
        height: deleteJob.implicitHeight
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.leftMargin: 5
        anchors.rightMargin: 5
        anchors.bottomMargin: 5
        color: aogInterface.backgroundColor

        Row {
            anchors.left: parent.left
            spacing: 4
            IconButtonTransparent {
                icon.source: prefix + "/images/back-button.png"
                text: qsTr("Fields")
                onClicked: {
                    fieldOpen.page = 0
                    fieldOpen.selectedField = ""
                    fieldOpen.selectedJobId = -1
                    fieldOpen.creatingJob = false
                    jobTable.refresh()
                }
            }
            IconButtonTransparent {
                id: deleteJob
                objectName: "btnDeleteJob"
                icon.source: prefix + "/images/skull.png"
                text: qsTr("Delete Job")
                enabled: fieldOpen.selectedJobId > 0
                onClicked: {
                    aog.fieldDeleteJob(fieldOpen.selectedJobId) // Qt 6.8 MODERN: Direct Q_INVOKABLE call
                    fieldOpen.selectedJobId = -1
                    jobTable.refresh()
                    fieldOpen.refreshJobs()
                }
            }
            IconButtonTransparent {
                id: createJob
                objectName: "btnCreateJob"
                icon.source: prefix + "/images/FileNew.png"
                text: qsTr("Create Job")
                enabled: !fieldOpen.creatingJob
                onClicked: {
                    jobForm.reset()
                    fieldOpen.creatingJob = true
                }
            }
        }

        Row {
            anchors.right: parent.right
            spacing: 4
            IconButtonTransparent {
                id: resumeJob
                objectName: "btnResumeJob"
                icon.source: prefix + "/images/OK64.png"
                text: qsTr("Resume Job")
                enabled: fieldOpen.selectedJobId > 0
                onClicked: {
                    aog.fieldOpenJob(fieldOpen.selectedField, fieldOpen.selectedJobId)
                    jobTable.refresh()
                    fieldOpen.visible = false
                }
            }
        }
    }
}
