// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Menu when we send a field to the server (RTKBase geozones)
import QtQuick
import QtQuick.Controls.Fusion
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
    background: Rectangle {
        color: aogInterface.backgroundColor
    }

    property string selectedFieldName: ""
    property string currentPage: "login"
    property bool includeFullField: true
    property bool uploadSucceeded: false

    // 1 = name A→Z, 2 = name Z→A
    property int sortBy: 1
    // Отфильтрованный и отсортированный список полей с границей
    property var visibleFields: []

    function rebuildList() {
        var src = FieldInterface.field_list
        var arr = []
        for (var i = 0; i < src.length; ++i) {
            if (src[i].hasBoundary) {
                arr.push({
                    name: src[i].name,
                    hasBoundary: src[i].hasBoundary
                })
            }
        }
        if (sortBy === 1) {
            arr.sort(function(a, b) { return String(a.name).localeCompare(String(b.name)) })
        } else {
            arr.sort(function(a, b) { return String(b.name).localeCompare(String(a.name)) })
        }
        visibleFields = arr

        // Восстанавливаем выделение по имени, если строка ещё есть
        fieldList.currentIndex = -1
        if (selectedFieldName !== "") {
            for (var j = 0; j < arr.length; ++j) {
                if (arr[j].name === selectedFieldName) {
                    fieldList.currentIndex = j
                    break
                }
            }
            // если поле пропало — сбрасываем выбор
            if (fieldList.currentIndex === -1) {
                selectedFieldName = ""
            }
        }
    }

    function clearSelection() {
        selectedFieldName = ""
        fieldList.currentIndex = -1
    }

    function show() {
        parent.visible = true
        fieldSendToServer.visible = true
        currentPage = "login"
        serverUrlField.text = SettingsManager.serverImport_serverUrl
        passwordField.text = SettingsManager.serverImport_password
        errorText.visible = false
        statusText.visible = false
        progressIndicator.visible = false
        uploadSucceeded = false
        clearSelection()
        rebuildList()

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
        onBtnCloseClicked: fieldSendToServer.visible = false
        titleText: currentPage === "login" ? qsTr("Server Login") :
                   currentPage === "list" ? qsTr("Send Field To Server") :
                   qsTr("Uploading Field")
    }

    Connections {
        target: FieldInterface
        function onField_listChanged() {
            rebuildList()
        }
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
            statusText.color = "green"
            statusText.text = qsTr("Field '%1' sent successfully!").arg(fieldSendToServer.selectedFieldName)
            statusText.visible = true
            progressIndicator.visible = false
            uploadSucceeded = true
        }
        function onUploadFailed(error) {
            statusText.color = "red"
            statusText.text = qsTr("Failed: %1").arg(error)
            statusText.visible = true
            progressIndicator.visible = false
        }
        function onUploadFullFieldSuccess() {
            statusText.color = "green"
            statusText.text = qsTr("Field '%1' sent successfully!").arg(fieldSendToServer.selectedFieldName)
            statusText.visible = true
            progressIndicator.visible = false
            uploadSucceeded = true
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
            }
            KeyboardTextField{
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
            KeyboardTextField{
                id: passwordField
                Layout.fillWidth: true
                height: 40
                placeholderText: qsTr("Enter server password")
                echoMode: TextInput.Password
                selectByMouse: true
                onAccepted: btnLogin.clicked()
                kbOnEnter: function() { btnLogin.clicked() }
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
            spacing: 2
            model: fieldSendToServer.visibleFields
            currentIndex: -1

            delegate: Rectangle{
                width: fieldList.width
                height: 40
                radius: 4
                border.color: "black"
                border.width: 1
                color: ListView.isCurrentItem ? "light blue" : "light grey"

                MouseArea{
                    id: ma
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: {
                        // Только выделяем строку — переход не делаем
                        fieldList.currentIndex = index
                        fieldSendToServer.selectedFieldName = modelData.name
                        statusText.visible = false
                        progressIndicator.visible = false
                        uploadSucceeded = false
                    }
                }
                Text{
                    anchors.left: parent.left
                    anchors.leftMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: modelData.name
                    font.pixelSize: 14
                    elide: Text.ElideRight
                    color: ListView.isCurrentItem ? "white" : "black"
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
            }

            Text{
                id: zoneInfo
                Layout.alignment: Qt.AlignHCenter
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
        height: sort.height + 10
        anchors.left: parent.left
        anchors.leftMargin: 5
        anchors.bottom: parent.bottom
        color: aogInterface.backgroundColor

        Row {
            spacing: 5
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.rightMargin: 10

            IconButtonTransparent {
                id: sort
                icon.source: prefix + "/images/Sort.png"
                text: qsTr("Toggle Sort")
                visible: currentPage === "list"
                onClicked: {
                    fieldSendToServer.sortBy = fieldSendToServer.sortBy === 1 ? 2 : 1
                    rebuildList()
                }
            }

            IconButtonTransparent {
                id: cancelBtn
                icon.source: currentPage === "import" ? prefix + "/images/back-button.png" : prefix + "/images/Cancel64.png"
                text: currentPage === "import" ? qsTr("Back") : currentPage === "list" ? qsTr("Cancel") : qsTr("Close")
                enabled: !progressIndicator.visible
                onClicked: {
                    if (currentPage === "import") {
                        currentPage = "list"
                    } else {
                        fieldSendToServer.close()
                    }
                }
            }

            IconButtonTransparent {
                id: actionBtn
                // На странице списка — активна только когда что-то выделено
                visible: currentPage === "list" || currentPage === "import"
                icon.source: prefix + "/images/OK64.png"
                text: uploadSucceeded ? qsTr("Exit")
                                      : (currentPage === "import" ? qsTr("Send") : qsTr("Select Field"))
                enabled: currentPage === "import"
                         ? (fieldSendToServer.selectedFieldName !== "" && !progressIndicator.visible)
                         : (currentPage === "list" && selectedFieldName !== "")
                onClicked: {
                    if (uploadSucceeded) {
                        fieldSendToServer.close()
                        return
                    }
                    if (currentPage === "list") {
                        // Переходим на страницу подтверждения
                        statusText.visible = false
                        progressIndicator.visible = false
                        uploadSucceeded = false
                        currentPage = "import"
                        return
                    }
                    if (currentPage === "import") {
                        statusText.visible = false
                        uploadSucceeded = false
                        if (!fieldSendToServer.includeFullField &&
                                aog.getFieldBoundaryCount(fieldSendToServer.selectedFieldName) > 1) {
                            fieldSendToServer.includeFullField = true
                            statusText.color = "orange"
                            statusText.text = qsTr("This field has inner boundaries. A geozone can only hold the outer boundary, so full field upload was selected. Press Send again.")
                            statusText.visible = true
                            progressIndicator.visible = false
                            return
                        }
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
