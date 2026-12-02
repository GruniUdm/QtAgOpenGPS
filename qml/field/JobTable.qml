// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Loaded by FieldOpen.qml. Contains the jobs (work sessions) of the selected
// field: task name, work type, start date and time, status. Same look and
// sorting behaviour as FieldTable.
import QtQuick
import AOG
import "../" //bring in Utils


pragma ComponentBehavior: Bound

ListView {
    id: jobView

    clip: true

    // filled by the owner after aog.fieldRequestJobList(fieldName)
    property var jobs: []

    property int sortBy: -3 //1 = task, 2 = work type, 3 = started, 4 = status, negative is reverse
    property int currentJobId: -1
    property int adjustWidth: -10

    onJobsChanged: update_model()
    onSortByChanged: sort()

    function clear_selection() {
        currentIndex = -1
        currentJobId = -1
    }

    function refresh() {
        clear_selection()
    }

    function jobStatusText(status) {
        if (status === "done")
            return qsTr("Done")
        if (status === "in_progress")
            return qsTr("In progress")
        return status
    }

    // "startedAt" is an ISO UTC timestamp; show it in the local time zone
    function startedText(iso) {
        if (!iso)
            return "—"
        var d = new Date(iso)
        if (isNaN(d.getTime()))
            return iso
        return d.toLocaleDateString(Qt.locale(), Locale.ShortFormat) + " "
                + d.toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
    }

    function update_model() {
        jobsModel.clear()
        for (var i = 0; i < jobs.length; i++) {
            var j = jobs[i]
            jobsModel.append( { index: i,
                                jobId: j.id,
                                taskName: j.taskName ? j.taskName : "",
                                workType: j.workType ? j.workType : "",
                                startedAt: j.startedAt ? j.startedAt
                                                       : (j.lastOpenedAt ? j.lastOpenedAt : ""),
                                status: j.status ? j.status : ""
                            } )
        }
        sort()
    }

    function listModelSort(listModel, compare_function) {
        let indexes = [ ...Array(listModel.count).keys() ]

        indexes.sort( (a, b) => compare_function( listModel.get(a), listModel.get(b) ) )
        let sorted = 0

        while ( sorted < indexes.length && sorted === indexes[sorted] ) sorted++

        if ( sorted === indexes.length ) return

        for ( let i = sorted; i < indexes.length; i++ ) {
            listModel.move( indexes[i], listModel.count - 1, 1 )
            listModel.insert( indexes[i], { } )
        }

        listModel.remove( sorted, indexes.length - sorted )

        for( let j = 0; j < listModel.count ; j++) {
            listModel.get(j).index = j
        }
    }

    function sort() {
        let key = Math.abs(sortBy)
        let dir = sortBy < 0 ? -1 : 1
        let field = key === 2 ? "workType"
                  : key === 3 ? "startedAt"   // ISO strings sort chronologically
                  : key === 4 ? "status"
                  : "taskName"
        listModelSort( jobsModel, (a, b) => dir * a[field].localeCompare(b[field]) )

        clear_selection()
    }

    function toggleSort(key) {
        sortBy = Math.abs(sortBy) !== key ? key : -sortBy
    }

    function sortMark(key) {
        if (Math.abs(sortBy) !== key)
            return ""
        return sortBy > 0 ? " ▲" : " ▼"
    }

    keyNavigationEnabled: true

    model: jobsModel
    currentIndex: -1
    focus: true
    headerPositioning: ListView.OverlayHeader

    header: Rectangle {
        z: 2
        color: "white"
        implicitWidth: jobView.width + jobView.adjustWidth
        height: childrenRect.height

        Row {
            Repeater {
                model: [
                    { key: 1, title: qsTr("Task"),      fraction: 0.34 },
                    { key: 2, title: qsTr("Work type"), fraction: 0.22 },
                    { key: 3, title: qsTr("Started"),   fraction: 0.26 },
                    { key: 4, title: qsTr("Status"),    fraction: 0.18 }
                ]
                delegate: Rectangle {
                    id: headerRect
                    required property var modelData

                    width: (jobView.width + jobView.adjustWidth) * modelData.fraction
                    height: headerText.height + 10

                    border.color: "black"
                    border.width: 1
                    color: "white"

                    Text {
                        id: headerText
                        anchors.top: parent.top
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: 5

                        text: headerRect.modelData.title + jobView.sortMark(headerRect.modelData.key)
                        elide: Text.ElideRight
                        font.pixelSize: 20
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: jobView.toggleSort(headerRect.modelData.key)
                    }
                }
            }
        }
    }

    spacing: 2

    delegate: Rectangle {
        id: jobDelegate
        height: childrenRect.height
        implicitWidth: jobView.width + jobView.adjustWidth

        required property int index
        required property int jobId
        required property string taskName
        required property string workType
        required property string startedAt
        required property string status

        color: ListView.isCurrentItem ? "light blue" : "light grey" //TODO: use AOGTheme item

        Text {
            id: taskText
            anchors.top: parent.top
            anchors.left: parent.left
            width: parent.width * 0.34 - 5

            anchors.topMargin: 5
            anchors.leftMargin: 5

            text: jobDelegate.taskName
            elide: Text.ElideRight
            font.pixelSize: 18
        }
        Text {
            id: workTypeText
            anchors.top: parent.top
            anchors.left: taskText.right
            anchors.leftMargin: 5
            anchors.topMargin: 5
            width: parent.width * 0.22 - 5

            text: jobDelegate.workType
            elide: Text.ElideRight
            font.pixelSize: 16
        }
        Text {
            id: startedText
            anchors.top: parent.top
            anchors.left: workTypeText.right
            anchors.leftMargin: 5
            anchors.topMargin: 5
            width: parent.width * 0.26 - 5

            text: jobView.startedText(jobDelegate.startedAt)
            elide: Text.ElideRight
            font.pixelSize: 16
        }
        Text {
            anchors.top: parent.top
            anchors.left: startedText.right
            anchors.right: parent.right
            anchors.leftMargin: 5
            anchors.topMargin: 5

            text: jobView.jobStatusText(jobDelegate.status)
            elide: Text.ElideRight
            font.pixelSize: 16
        }

        MouseArea {
            anchors.fill: parent
            onClicked: {
                jobView.currentIndex = jobDelegate.index
                jobView.currentJobId = jobDelegate.jobId
            }
        }
    }

    ListModel {
        id: jobsModel
    }
}
