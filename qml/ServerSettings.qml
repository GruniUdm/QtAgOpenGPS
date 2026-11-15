// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts

import AOG
import "components" as Comp

Dialog {
    id: serverSettings
    visible: false
    height: 480 * theme.scaleHeight
    width: 600 * theme.scaleWidth
    anchors.centerIn: parent
    modal: false

    property bool settingsChanged: false

    function show() {
        serverUrlField.text = SettingsManager.serverImport_serverUrl
        passwordField.text = ""
        errorText.visible = false
        autoLoginCheck.checked = SettingsManager.serverImport_autoLogin
        updateStatus()
        visible = true
    }

    function updateStatus() {
        if (ServerImportService.loggedIn) {
            statusIcon.text = "\u2713"
            statusIcon.color = "green"
            statusText.text = qsTr("Connected to %1").arg(SettingsManager.serverImport_serverUrl)
            btnLogin.text = qsTr("Logout")
        } else if (ServerImportService.loginPending) {
            statusIcon.text = ""
            statusText.text = qsTr("Connecting...")
            btnLogin.text = qsTr("Sign In")
        } else {
            statusIcon.text = "\u2717"
            statusIcon.color = "red"
            statusText.text = qsTr("Not connected")
            btnLogin.text = qsTr("Sign In")
        }
    }

    Connections{
        target: ServerImportService
        function onLoginSuccess() {
            loadingIndicator.visible = false
            SettingsManager.serverImport_autoLogin = autoLoginCheck.checked
            updateStatus()
            settingsChanged = true
        }
        function onLoginFailed(error) {
            loadingIndicator.visible = false
            errorText.text = error
            errorText.visible = true
            updateStatus()
        }
        function onLoginPendingChanged() {
            updateStatus()
        }
        function onLoggedInChanged() {
            updateStatus()
        }
    }

    Comp.TopLine{
        id: topLine
        titleText: qsTr("Server Settings")
        onBtnCloseClicked: serverSettings.close()
    }

    ColumnLayout{
        anchors.top: topLine.bottom
        anchors.bottom: bottomRow.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: 20 * theme.scaleWidth
        spacing: 15 * theme.scaleHeight

        Text{
            text: qsTr("Server URL")
            font.bold: true
            font.pixelSize: 14
        }
        Comp.KeyboardTextField{
            id: serverUrlField
            Layout.fillWidth: true
            height: 40
            selectByMouse: true
        }
        Text{
            text: qsTr("Password")
            font.bold: true
            font.pixelSize: 14
        }
        Comp.KeyboardTextField{
            id: passwordField
            Layout.fillWidth: true
            height: 40
            placeholderText: qsTr("Enter server password")
            echoMode: TextInput.Password
            selectByMouse: true
            enabled: !ServerImportService.loggedIn
            onAccepted: btnLogin.clicked()
            // See the other login fields: the custom keyboard's Enter
            // cannot emit accepted() from QML.
            kbOnEnter: function() { btnLogin.clicked() }
        }

        Item{ height: 5; width: 1 }

        CheckBox{
            id: autoLoginCheck
            text: qsTr("Auto-login on application startup")
            checked: SettingsManager.serverImport_autoLogin
        }

        RowLayout{
            Layout.fillWidth: true
            spacing: 10

            Item{ Layout.fillWidth: true }

            Comp.IconButtonTransparent{
                id: btnLogin
                Layout.alignment: Qt.AlignHCenter
                icon.source: prefix + "/images/OK64.png"
                enabled: (ServerImportService.loggedIn) ||
                         (serverUrlField.text.trim() && passwordField.text)
                onClicked: {
                    if (ServerImportService.loggedIn) {
                        ServerImportService.logout()
                        updateStatus()
                    } else {
                        errorText.visible = false
                        loadingIndicator.visible = true
                        ServerImportService.login(serverUrlField.text.trim(), passwordField.text)
                    }
                }
            }
        }

        RowLayout{
            Layout.fillWidth: true
            spacing: 10

            Text{
                id: statusIcon
                font.pixelSize: 20
            }
            Text{
                id: statusText
                font.pixelSize: 14
                Layout.fillWidth: true
                elide: Text.ElideRight
            }
        }

        Text{
            id: loadingIndicator
            visible: false
            text: qsTr("Connecting...")
            font.pixelSize: 14
            Layout.alignment: Qt.AlignHCenter
        }
        Text{
            id: errorText
            color: "red"
            visible: false
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }

        Item{ Layout.fillHeight: true }
    }

    RowLayout {
        id: bottomRow
        spacing: 20 * theme.scaleWidth
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: btnSave.height + 20 * theme.scaleHeight

        Item { Layout.fillWidth: true }

        Comp.IconButtonTransparent{
            id: btnSave
            Layout.topMargin: 20 * theme.scaleHeight
            Layout.bottomMargin: 5 * theme.scaleHeight
            icon.source: prefix + "/images/ToolAcceptChange.png"
            text: qsTr("Save")
            enabled: serverUrlField.text.trim()
            onClicked: {
                SettingsManager.serverImport_serverUrl = serverUrlField.text.trim()
                SettingsManager.serverImport_autoLogin = autoLoginCheck.checked
                settingsChanged = true
                serverSettings.close()
            }
        }

        Comp.IconButtonTransparent{
            Layout.topMargin: 20 * theme.scaleHeight
            Layout.bottomMargin: 5 * theme.scaleHeight
            Layout.rightMargin: 20 * theme.scaleHeight
            icon.source: prefix + "/images/Cancel64.png"
            text: qsTr("Close")
            onClicked: serverSettings.close()
        }
    }
}
