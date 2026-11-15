// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Blockage event log (Blockage.event* lists, newest first).
import QtQuick
import QtQuick.Layouts

Rectangle {
    id: eventList
    property list<string> times
    property list<string> types
    property list<int> rows            // row number starting from 1
    property list<real> durations
    property color lowColor: "Red"
    property color normColor: "Lime"

    signal rowClicked(int row)

    implicitHeight: 200 * theme.scaleHeight
    color: "#2b2b2b"
    clip: true

    function fmtDuration(sec) {
        sec = Math.round(sec)
        return sec >= 60 ? Math.floor(sec / 60) + qsTr("m") + " " + (sec % 60) + qsTr("s")
                         : sec + qsTr("s")
    }

    Text {
        anchors.centerIn: parent
        visible: eventList.rows.length === 0
        color: "#aaaaaa"
        font.pixelSize: 14 * theme.scaleHeight
        text: qsTr("No events")
    }

    ListView {
        anchors.fill: parent
        anchors.margins: 4 * theme.scaleWidth
        model: eventList.rows.length
        spacing: 2
        delegate: Rectangle {
            id: eventDelegate
            required property int index
            readonly property bool blocked: eventList.types[index] === "blocked"
            readonly property int row: eventList.rows[index]
            width: ListView.view.width
            height: 26 * theme.scaleHeight
            color: "#3a3a3a"
            radius: 3
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 6 * theme.scaleWidth
                anchors.rightMargin: 6 * theme.scaleWidth
                Rectangle {
                    Layout.preferredWidth: 10 * theme.scaleWidth; Layout.preferredHeight: 10 * theme.scaleWidth; radius: width / 2
                    color: eventDelegate.blocked ? eventList.lowColor : eventList.normColor
                }
                Text { color: "#cccccc"; font.pixelSize: 13 * theme.scaleHeight; text: eventList.times[eventDelegate.index] }
                Text {
                    color: "white"; font.pixelSize: 13 * theme.scaleHeight; font.bold: true
                    text: qsTr("Row %1").arg(eventDelegate.row)
                }
                Text {
                    Layout.fillWidth: true
                    color: "white"; font.pixelSize: 13 * theme.scaleHeight
                    elide: Text.ElideRight
                    text: eventDelegate.blocked
                          ? qsTr("blocked")
                          : qsTr("recovered after %1").arg(eventList.fmtDuration(eventList.durations[eventDelegate.index]))
                }
            }
            MouseArea { anchors.fill: parent; onClicked: eventList.rowClicked(eventDelegate.row - 1) }
        }
    }
}
