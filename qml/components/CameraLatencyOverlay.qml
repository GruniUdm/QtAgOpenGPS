// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Local millisecond clock used for glass-to-glass camera latency tests.

import QtQuick

Item {
    id: root
    property bool active: false
    property int padding: 10
    property color textColor: "white"
    property color backgroundColor: "#a0000000"

    visible: active
    z: 1000

    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: 8
        width: clockText.implicitWidth + 2 * root.padding
        height: clockText.implicitHeight + 2 * root.padding
        radius: 4
        color: root.backgroundColor

        Text {
            id: clockText
            anchors.centerIn: parent
            color: root.textColor
            font.pixelSize: Math.max(16, Math.min(root.width, root.height) * 0.12)
            font.family: "monospace"
            font.bold: true
            text: "LOCAL " + Qt.formatTime(new Date(), "hh:mm:ss.zzz")
        }
    }

    Timer {
        interval: 10
        repeat: true
        running: root.active
        triggeredOnStart: true
        onTriggered: clockText.text = "LOCAL " + Qt.formatTime(new Date(), "hh:mm:ss.zzz")
    }
}
