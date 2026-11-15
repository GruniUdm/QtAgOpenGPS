// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
//
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts

import ".."
import "../components"

Item {
    anchors.fill: parent
    Rectangle{
        anchors.fill: parent
        color: aogInterface.backgroundColor

        Image {
            source: prefix + "/images/Config/ConT_TramSpacing.png"
            id: imageTram
            anchors.right: parent.horizontalCenter
            anchors.verticalCenter: parent.verticalCenter
            anchors.topMargin: 10 * theme.scaleHeight
            anchors.bottomMargin: 10 * theme.scaleHeight
            anchors.leftMargin: 10 * theme.scaleWidth
            anchors.rightMargin: 10 * theme.scaleWidth
            width: 300 * theme.scaleWidth
            height: 300 * theme.scaleHeight
        }

        GridLayout {
            anchors.left: imageTram.right
            anchors.leftMargin: 20 * theme.scaleWidth
            anchors.verticalCenter: imageTram.verticalCenter
            columns: 2
            rows: 4
            columnSpacing: 10 * theme.scaleWidth
            rowSpacing: 10 * theme.scaleHeight

            SpinBoxCM{
                id: tramWidth
                editable: true
                text: qsTr("Tram Width")
                from: 1
                value: SettingsManager.tram_width
                to: 5000
                onValueChanged: SettingsManager.tram_width = value
            }
            TextLine {
                text: qsTr("cm")
            }
        }

        Text {
            id: infoText
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 20 * theme.scaleHeight
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("Tram lines are generated relative to the boundary and vehicle settings")
            color: "white"
            font.pixelSize: 18 * theme.scaleHeight
        }
    }
}
