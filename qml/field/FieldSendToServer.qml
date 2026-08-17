// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Menu when we send a field to the server (RTKBase geozones)
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Controls.Material
import QtQuick.Layouts

import AOG
import ".."
import "../components"

Dialog{
    id: fieldSendToServer
    height: 500  * theme.scaleHeight
    width: 750  * theme.scaleWidth
    anchors.centerIn: parent
    visible: false
    modal: false

    property string selectedFieldName: ""
    property string currentPage: "login"
    property bool includeFullField: true

    function show() {
        parent.visible = true
        fieldSendToServer.visible = true
        currentPage = "login"
        serverUrlField.text = SettingsManager.serverImport_serverUrl
        passwordField.text = SettingsManager.serverImport_password
        errorText.visible = false
        statusText.visible = false
        progressIndicator.visible = false

        if (ServerImportService.loggedIn) {
            currentPage = "list"
        } else if (ServerImportService.loginPending) {
            statusText.text = qsTr("Connecting...")
            statusText.visible = true
            progressIndicator.visible = true
        } else if (serverUrlField.text && passwordField.text) {
            statusText.text = qsTr("Connecting...")
            statusText.visible = true
            progressIndicator.visible = true
            ServerImportService.login(serverUrlField.text, passwordField.text)
        }
    }

    TopLine{
        id: topLine
        titleText: currentPage === "login" ? qsTr("Server Login") :
                   currentPage === "list" ? qsTr("Send Field To Server") :
                   qsTr("Uploading Field")
    }

    Connections{
        target: ServerImportService
        function onLoginSuccess() {
            currentPage = "list"
        }
        function onLoginFailed(error) {
            errorText.text = error
            errorText.visible = true
            progressIndicator.visible = false
            statusText.visible = false
        }
        function onLoginPendingChanged() {
            // Auto-login started externally (e.g. at app startup)
            if (ServerImportService.loginPending && currentPage === "login") {
                statusText.text = qsTr("Connecting...")
                statusText.visible = true
                progressIndicator.visible = true
            }
        }
        function onLoggedInChanged() {
            if (ServerImportService.loggedIn && currentPage === "login") {
                currentPage = "list"
            }
        }
        function onUploadSuccess() {
            statusText.color = Material.accent
            statusText.text = qsTr("Field '%1' sent successfully!").arg(fieldSendToServer.selectedFieldName)
            statusText.visible = true
            progressIndicator.visible = false
        }
        function onUploadFailed(error) {
            statusText.color = "red"
            statusText.text = qsTr("Failed: %1").arg(error)
            statusText.visible = true
            progressIndicator.visible = false
        }
        function onUploadFullFieldSuccess() {
            statusText.color = Material.accent
            statusText.text = qsTr("Field '%1' sent successfully!").arg(fieldSendToServer.selectedFieldName)
            statusText.visible = true
            progressIndicator.visible = false
        }
        function onUploadFullFieldFailed(error) {
            statusText.color = "red"
            statusText.text = qsTr("Failed: %1").arg(error)
            statusText.visible = true
            progressIndicator.visible = false
        }
    }

    // ===== Login Page =====
    Rectangle{
        id: loginPage
        visible: currentPage === "login"
        anchors.top: topLine.bottom
        anchors.bottom: grid3.top
        anchors.left: parent.left
        anchors.right: parent.right
        color: "transparent"

        ColumnLayout{
            anchors.centerIn: parent
            spacing: 15
            width: parent.width * 0.6

            Text{
                text: qsTr("Server URL")
                font.bold: true
                font.pixelSize: 14
                color: Material.foreground
            }
            TextField{
                id: serverUrlField
                Layout.fillWidth: true
                height: 40
                placeholderText: "Server URL"
                selectByMouse: true
            }
            Text{
                text: qsTr("Password")
                font.bold: true
                font.pixelSize: 14
                color: Material.foreground
            }
            TextField{
                id: passwordField
                Layout.fillWidth: true
                height: 40
                placeholderText: qsTr("Enter server password")
                echoMode: TextInput.Password
                selectByMouse: true
                onAccepted: btnLogin.clicked()
            }
            Text{
                id: errorText
                color: "red"
                visible: false
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            IconButtonTransparent{
                id: btnLogin
                Layout.alignment: Qt.AlignHCenter
                icon.source: prefix + "/images/OK64.png"
                text: qsTr("Sign In")
                enabled: serverUrlField.text && passwordField.text
                onClicked: {
                    errorText.visible = false
                    ServerImportService.login(serverUrlField.text.trim(), passwordField.text)
                }
            }
        }
    }

    // ===== Field List Page =====
    Rectangle{
        id: listPage
        visible: currentPage === "list"
        anchors.top: topLine.bottom
        anchors.bottom: grid3.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: 5
        color: "transparent"

        ListView{
            id: fieldList
            anchors.fill: parent
            clip: true
            model: FieldInterface.field_list
            delegate: Rectangle{
                width: fieldList.width
                height: modelData.hasBoundary ? 40 : 0
                color: ma.containsMouse ? Material.listHighlightColor : "transparent"
                border.color: Material.frameColor
                border.width: 1
                radius: 4
                clip: true

                MouseArea{
                    id: ma
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: modelData.hasBoundary
                    onClicked: {
                        fieldSendToServer.selectedFieldName = modelData.name
                        statusText.visible = false
                        progressIndicator.visible = false
                        currentPage = "import"
                    }
                }
                Text{
                    anchors.left: parent.left
                    anchors.leftMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: modelData.name
                    color: Material.foreground
                    font.pixelSize: 14
                    elide: Text.ElideRight
                    opacity: modelData.hasBoundary ? 1.0 : 0.0
                }
            }

            ScrollBar.vertical: ScrollBar{}
        }
    }

    // ===== Import / Status Page =====
    Rectangle{
        id: importPage
        visible: currentPage === "import"
        anchors.top: topLine.bottom
        anchors.bottom: grid3.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: 20
        color: "transparent"

        ColumnLayout{
            anchors.centerIn: parent
            spacing: 20
            width: parent.width * 0.8

            Text{
                Layout.alignment: Qt.AlignHCenter
                text: qsTr("Send field '%1' to server?").arg(fieldSendToServer.selectedFieldName)
                font.pixelSize: 16
                font.bold: true
                color: Material.foreground
            }

            Text{
                id: zoneInfo
                Layout.alignment: Qt.AlignHCenter
                color: Material.foreground
                text: includeFullField
                      ? qsTr("Full field data (boundary, AB lines, flags, tracks, contour, etc.) will be uploaded.")
                      : qsTr("Only the field boundary will be uploaded as a geozone.")
                font.pixelSize: 13
                wrapMode: Text.WordWrap
            }

            CheckBox{
                id: fullFieldCheck
                Layout.alignment: Qt.AlignHCenter
                checked: fieldSendToServer.includeFullField
                text: qsTr("Include full field data (all files)")
                onCheckedChanged: fieldSendToServer.includeFullField = checked
            }

            Item{ height: 20; width: 1 }

            BusyIndicator{
                id: progressIndicator
                Layout.alignment: Qt.AlignHCenter
                visible: false
                running: visible
            }

            Text{
                id: statusText
                visible: false
                Layout.alignment: Qt.AlignHCenter
                font.pixelSize: 15
                font.bold: true
                wrapMode: Text.WordWrap
                horizontalAlignment: Text.AlignHCenter
            }
        }
    }

    // ===== Bottom Bar =====
    Rectangle{
        id: grid3
        z: 4
        width: parent.width - 10
        height: 50
        anchors.left: parent.left
        anchors.leftMargin: 5
        anchors.bottom: parent.bottom
        color: Material.backgroundColor
        Row {
            anchors.fill: parent
            spacing: 4
        }
        Row {
            spacing: 5
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.rightMargin: 10
            IconButtonTransparent {
                id: cancelBtn
                icon.source:  prefix + "/images/Cancel64.png"
                text: qsTr("Close")
                enabled: true
                onClicked: fieldSendToServer.close()
            }
            IconButtonTransparent {
                id: backBtn
                icon.source: prefix + "/images/back-button.png"
                text: qsTr("Back")
                visible: currentPage === "import"
                onClicked: {
                    if (currentPage === "import") {
                        currentPage = "list"
                    }
                }
            }
            IconButtonTransparent {
                id: actionBtn
                visible: currentPage === "list" || currentPage === "import"
                icon.source: prefix + "/images/OK64.png"
                text: currentPage === "import" ? qsTr("Send") : qsTr("Select Field")
                enabled: currentPage === "import"
                         ? (fieldSendToServer.selectedFieldName !== "" && !progressIndicator.visible)
                         : false
                onClicked: {
                    if (currentPage === "import") {
                        statusText.visible = false
                        progressIndicator.visible = true
                        if (fieldSendToServer.includeFullField) {
                            var fullJson = aog.getFieldFullJson(fieldSendToServer.selectedFieldName)
                            if (fullJson === "{}") {
                                statusText.color = "red"
                                statusText.text = qsTr("Could not read field data")
                                statusText.visible = true
                                progressIndicator.visible = false
                            } else {
                                ServerImportService.uploadFullField(fieldSendToServer.selectedFieldName, fullJson)
                            }
                        } else {
                            var json = aog.getFieldBoundaryJson(fieldSendToServer.selectedFieldName)
                            if (json === "[]") {
                                statusText.color = "red"
                                statusText.text = qsTr("Could not read boundary for this field")
                                statusText.visible = true
                                progressIndicator.visible = false
                            } else {
                                ServerImportService.uploadField(fieldSendToServer.selectedFieldName, json)
                            }
                        }
                    }
                }
            }
        }
    }
}
