// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Loaded by FieldOpen.qml. Contains the list of fields
import QtQuick
import AOG
import "../" //bring in Utils


pragma ComponentBehavior: Bound

ListView {
    id: tableView
    //frameVisible: true
    //sortIndicatorVisible: true
    //sortIndicatorColumn: 0

    //needed for qmlscene testing
    Component.onCompleted: update_model()
    clip: true

    property int sortBy: 1 //1 = name, 2 = distance, negative is reverse

    // the user tapped a row; the owner decides what to do with it
    signal fieldActivated(string fieldName)

    onSortByChanged: sort()

    function clear_selection() {
        currentIndex = -1
        currentFieldName = ""
    }

    // Rows are kept in a plain JS array and sorted there; the ListModel is
    // only rebuilt once per sort. The old move/insert/remove dance did O(n)
    // model operations per item, which was slow on weak devices with many fields.
    property var fieldRows: []

    function update_model() {
        var rows = []
        var fix = Backend.fixFrame
        for (var i = 0; i < FieldInterface.field_list.length; i++) {
            var f = FieldInterface.field_list[i]
            rows.push( { name: f.name,
                         distance: Utils.distanceLatLon(fix.latitude, fix.longitude,
                                                        f.latitude, f.longitude),
                         boundaryArea: f.boundaryArea } )
        }
        fieldRows = rows
        sort()
    }

    function sort() {
        var rows = fieldRows.slice()
        var cmp
        if (sortBy === -1) {
            cmp = (a, b) => -a.name.localeCompare(b.name)
        } else if (sortBy === 1) {
            cmp = (a, b) => a.name.localeCompare(b.name)
        } else if (sortBy === 2) {
            cmp = (a, b) => a.distance - b.distance
        } else if (sortBy === -2) {
            cmp = (a, b) => -(a.distance - b.distance)
        } else if (sortBy === -3) {
            cmp = (a, b) => -(a.boundaryArea - b.boundaryArea)
        } else {
            cmp = (a, b) => a.boundaryArea - b.boundaryArea
        }
        rows.sort(cmp)

        fieldsModel.clear()
        for (var j = 0; j < rows.length; j++) {
            fieldsModel.append( { index: j,
                                  name: rows[j].name,
                                  distance: rows[j].distance,
                                  boundaryArea: rows[j].boundaryArea } )
        }

        currentIndex = -1
        currentFieldName = ""
    }

    //TODO implement a model sort function

    Connections {
        target: FieldInterface
        function onField_listChanged() {
            tableView.update_model()
        }
    }

    property string currentFieldName: ""
    property int adjustWidth: -10

    //Layout.minimumWidth: 200
    //Layout.minimumHeight: 200
    //Layout.preferredWidth: 400
    //Layout.preferredHeight: 400

    keyNavigationEnabled: true

    model: fieldsModel
    currentIndex: -1
    focus: true
    headerPositioning: ListView.OverlayHeader

    header: Rectangle {
        z: 2
        color: "white"
        implicitWidth: tableView.width + tableView.adjustWidth
        height: childrenRect.height

        Rectangle {
            id: nameHeaderRect

            anchors.top: parent.top
            anchors.left: parent.left
            width: tableView.width * 0.5
            height: nameHeaderText.height + 10

            border.color: "black"
            border.width: 1
            color: "white"

            Text {
                id: nameHeaderText
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.leftMargin: 5
                //anchors.verticalCenter: parent.verticalCenter

                text: qsTr("Field name")
                font.pixelSize: 20
            }
            MouseArea {
                anchors.fill: parent

                onClicked: {
                    if (Math.abs(tableView.sortBy) != 1) {
                        tableView.sortBy = 1
                    } else {
                        tableView.sortBy = -tableView.sortBy
                    }
                }
            }
        }

        Rectangle {
            id: distanceHeaderRect

            anchors.top: parent.top
            anchors.left: nameHeaderRect.right
            height: nameHeaderText.height + 10

            width: tableView.width * 0.2
            border.color: "black"
            border.width: 1
            color: "white"

            Text {
                anchors.fill: parent
                anchors.margins: 5
                //anchors.verticalCenter: parent.verticalCenter

                id: distanceHeader

                text: qsTr("Distance")
                font.pixelSize: 20
            }
            MouseArea {
                anchors.fill: parent

                onClicked: {
                    if (Math.abs(tableView.sortBy) != 2) {
                        tableView.sortBy = 2
                    } else {
                        tableView.sortBy = -tableView.sortBy
                    }
                }
            }

        }

        Rectangle {
            id: areaHeaderRect

            anchors.top: parent.top
            anchors.right: parent.right
            anchors.left: distanceHeaderRect.right
            border.color: "black"
            border.width: 1
            color: "white"

            height: nameHeaderText.height + 10
            Text {
                anchors.fill: parent
                anchors.margins: 5
                //anchors.verticalCenter: parent.verticalCenter

                id: areaHeader

                text: qsTr("Area")
                font.pixelSize: 20
            }
            MouseArea {
                anchors.fill: parent

                onClicked: {
                    if (Math.abs(tableView.sortBy) != 3) {
                        tableView.sortBy = 3
                    } else {
                        tableView.sortBy = -tableView.sortBy
                    }
                }
            }
        }
    }

    spacing: 2

    delegate: Rectangle {
        id: fieldDelegate
        height: childrenRect.height
        implicitWidth: tableView.width + tableView.adjustWidth

        required property double boundaryArea
        required property double distance
        required property string name
        required property int index

        color: ListView.isCurrentItem ? "light blue" : "light grey" //TODO: use AOGTheme item

        Text {
            id: fieldName
            anchors.top: parent.top
            anchors.left: parent.left
            width: parent.width * 0.5

            anchors.topMargin: 5
            anchors.leftMargin: 5

            text: fieldDelegate.name
            elide: Text.ElideRight
            font.pixelSize: 18
        }
        Text {
            anchors.top: parent.top
            anchors.left: fieldName.right
            anchors.leftMargin: 5
            anchors.topMargin: 5
            width: parent.width * 0.2

            id: distanceArea
            text: Utils.km_to_unit_string(fieldDelegate.distance,1)+ " " + Utils.km_unit()
            font.pixelSize: 16
        }
        Text {
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.left: distanceArea.right

            text: (fieldDelegate.boundaryArea < 1 ?
                       qsTr("No boundary") :
                       Utils.area_to_unit_string(fieldDelegate.boundaryArea,1) + " " + Utils.area_unit())
            font.pixelSize: 16
        }

        MouseArea {
            id: thisisdumb
            anchors.fill: parent
            onClicked: {
                tableView.currentIndex = fieldDelegate.index
                tableView.currentFieldName = fieldDelegate.name
                tableView.fieldActivated(fieldDelegate.name)
            }
        }
    }

    ListModel {
        id: fieldsModel
        ListElement {
            index: 0
            name: "Field 1"
            hasBoundary: false
            boundaryArea: -10
            distance: 1023
        }
        ListElement {
            index: 1
            name: "Field 2"
            hasBoundary: true
            boundaryArea: 25234
            distance: 500
        }
        ListElement {
            index: 2
            name: "Field 3"
            hasBoundary: true
            boundaryArea: 493718
            distance: 1023
        }
    }
}
