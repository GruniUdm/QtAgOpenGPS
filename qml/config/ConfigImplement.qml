// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Implement type(drawn, front 3pt, etc)
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Fusion

import ".."
import "../components"

Rectangle {
    anchors.fill: parent
    visible: true
    color: aogInterface.backgroundColor

    TextLine {
        id: text
        anchors.top: parent.top
        anchors.horizontalCenter: parent.horizontalCenter
        text: qsTr("<h1>Attachment Style</h1>")
    }

    // Картинка для комбайна (vehicleType === 1)
    Image {
        id: harvesterImage
        anchors.top: text.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.topMargin: 20 * theme.scaleHeight
        visible: SettingsManager.vehicle_vehicleType === 1
        source: prefix + "/images/vehiclePageHarvester.png"
        fillMode: Image.PreserveAspectFit
        width: 650 * theme.scaleWidth
        height: 450 * theme.scaleHeight
    }

    GridLayout {
        id: attachmentGrid
        anchors.top: text.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        width: 650 * theme.scaleWidth
        height: 450 * theme.scaleHeight
        rows: 2
        columns: 2
        flow: Grid.TopToBottom

        // Скрываем сетку кнопок, если выбран комбайн
        visible: SettingsManager.vehicle_vehicleType !== 1

        ButtonGroup {
            buttons: [i3pt, i3ptfront, itrailed, iTBT]
        }

        IconButtonColor {
            implicitWidth: 300 * theme.scaleWidth
            implicitHeight: 200 * theme.scaleHeight
            id: i3pt
            icon.source: prefix + "/images/ToolChkRear.png"
            checkable: true
            isChecked: SettingsManager.tool_isToolRearFixed
            onClicked: {
                SettingsManager.tool_isToolRearFixed = true
                SettingsManager.tool_isToolFront = false
                SettingsManager.tool_isToolTrailing = false
                SettingsManager.tool_isTBT = false
            }
        }

        IconButtonColor {
            implicitWidth: 300 * theme.scaleWidth
            implicitHeight: 200 * theme.scaleHeight
            id: i3ptfront
            icon.source: prefix + "/images/ToolChkFront.png"
            checkable: true
            isChecked: SettingsManager.tool_isToolFront
            onClicked: {
                SettingsManager.tool_isToolRearFixed = false
                SettingsManager.tool_isToolFront = true
                SettingsManager.tool_isToolTrailing = false
                SettingsManager.tool_isTBT = false
            }
        }

        IconButtonColor {
            implicitWidth: 300 * theme.scaleWidth
            implicitHeight: 200 * theme.scaleHeight
            id: itrailed
            icon.source: prefix + "/images/ToolChkTrailing.png"
            checkable: true
            isChecked: SettingsManager.tool_isToolTrailing
            onClicked: {
                SettingsManager.tool_isToolRearFixed = false
                SettingsManager.tool_isToolFront = false
                SettingsManager.tool_isToolTrailing = true
                SettingsManager.tool_isTBT = false
            }
        }

        IconButtonColor {
            implicitWidth: 300 * theme.scaleWidth
            implicitHeight: 200 * theme.scaleHeight
            id: iTBT
            icon.source: prefix + "/images/ToolChkTBT.png"
            checkable: true
            isChecked: SettingsManager.tool_isTBT
            onClicked: {
                SettingsManager.tool_isToolRearFixed = false
                SettingsManager.tool_isToolFront = false
                SettingsManager.tool_isToolTrailing = false
                SettingsManager.tool_isTBT = true
            }
        }
    }
}
