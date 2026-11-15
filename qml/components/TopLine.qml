// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
import QtQuick
import QtQuick.Controls.Fusion
//the top line on most of the little windows. Basically
//a title, help button, and close button

Rectangle{
    property string titleText: ""
    property bool maximize: false
    signal btnCloseClicked()
    signal btnHelpClicked()
    signal btnMaximizeClicked()
    id: topLine
    anchors.top: parent.top
    anchors.left: parent.left
    anchors.right: parent.right
    height: 30  * theme.scaleHeight
    color: aogInterface.backgroundColor
    Text {
        text: topLine.titleText
        font.pixelSize: 20
        anchors.verticalCenter: parent.verticalCenter
        anchors.left: parent.left
        anchors.leftMargin: 5
    }
    Button{
        objectName: "lineHelp"
        id: btnHelp
        height: parent.height
        width: parent.height * 2
        text: "?"
        font.pixelSize: 15
        anchors.right: btnMaximize.visible ? btnMaximize.left : btnClose.left
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        onClicked: topLine.btnHelpClicked()
    }

    Button {
        id: btnMaximize
        anchors.right: btnClose.left
        anchors.rightMargin: 10
        height: parent.height
        width: parent.height * 2
        anchors.verticalCenter: parent.verticalCenter
        visible: maximize

        // Рисуем квадрат (иконку maximize) с помощью Rectangle
        contentItem: Item {
            Rectangle {
                anchors.centerIn: parent
                width: 20 * theme.scaleWidth
                height: 20 * theme.scaleHeight
                color: "transparent"
                border.color: "black" // Цвет иконки
                border.width: 2
            }
        }

        onClicked: topLine.btnMaximizeClicked()
    }

    Button{
        id: btnClose
        height: parent.height
        width: parent.height * 2
        text: "×"
        font.pixelSize: 15
        anchors.right: parent.right
        anchors.rightMargin: 2
        anchors.verticalCenter: parent.verticalCenter
        onClicked: topLine.btnCloseClicked()
    }
}
