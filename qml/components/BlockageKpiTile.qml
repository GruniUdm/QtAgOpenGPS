// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// KPI tile for BlockageDock: caption, big value, small subtitle.
import QtQuick
import QtQuick.Layouts

Rectangle {
    id: tile
    property string title: ""
    property string value: ""
    property string subtitle: ""
    property color valueColor: "white"

    implicitHeight: 80 * theme.scaleHeight
    color: "#3a3a3a"
    radius: 6 * theme.scaleWidth
    border.color: "#2b2b2b"

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 4 * theme.scaleHeight
        spacing: 0
        Text {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            color: "#cccccc"
            font.pixelSize: 13 * theme.scaleHeight
            elide: Text.ElideRight
            text: tile.title
        }
        Text {
            Layout.fillWidth: true
            Layout.fillHeight: true
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            color: tile.valueColor
            font.pixelSize: 26 * theme.scaleHeight
            font.bold: true
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: 10
            text: tile.value
        }
        Text {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            color: "#aaaaaa"
            font.pixelSize: 11 * theme.scaleHeight
            elide: Text.ElideRight
            visible: text !== ""
            text: tile.subtitle
        }
    }
}
