// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Menu when we import a field from the server (RTKBase geozones)
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Controls.Material
import QtQuick.Layouts

import AOG
import ".."
import "../components"

Dialog{
    id: fieldFromServer
    height: 500  * theme.scaleHeight
    width: 750  * theme.scaleWidth
    anchors.centerIn: parent
    visible: false
    modal: false

    property string selectedZoneId: ""
    property string selectedZoneName: ""
    property var selectedZonePoints: []
    property string currentPage: "login"
    property string sourceType: "geozone"

    property string fullFieldName: ""
    property string fullFieldJson: ""

    function show() {
        parent.visible = true
        fieldFromServer.visible = true
        currentPage = "login"
        serverUrlField.text = SettingsManager.serverImport_serverUrl
        passwordField.text = SettingsManager.serverImport_password
        errorText.visible = false
        loadingIndicator.visible = false
        geozoneList.model = []
        sourceType = "geozone"

        if (ServerImportService.loggedIn) {
            currentPage = "list"
            loadGeozones()
        } else if (ServerImportService.loginPending) {
            loadingIndicator.visible = true
        } else if (serverUrlField.text && passwordField.text) {
            loadingIndicator.visible = true
            ServerImportService.login(serverUrlField.text, passwordField.text)
        }
    }

    function loadGeozones() {
        loadingIndicator.visible = true
        ServerImportService.fetchGeozones()
    }

    function loadFullFields() {
        loadingIndicator.visible = true
        ServerImportService.fetchFieldList()
    }

    TopLine{
        id: topLine
        titleText: currentPage === "login" ? qsTr("Server Login") :
                   currentPage === "list" ? (sourceType === "fullfield" ? qsTr("Select Full Field From Server") : qsTr("Select Geozone From Server")) :
                   qsTr("Import Field")
        onBtnCloseClicked: fieldFromServer.close()
    }

    Connections{
        target: ServerImportService
        function onLoginSuccess() {
            loadingIndicator.visible = false
            currentPage = "list"
            loadGeozones()
        }
        function onLoginFailed(error) {
            loadingIndicator.visible = false
            errorText.text = error
            errorText.visible = true
        }
        function onLoginPendingChanged() {
            if (ServerImportService.loginPending && currentPage === "login") {
                loadingIndicator.visible = true
            }
        }
        function onLoggedInChanged() {
            if (ServerImportService.loggedIn && currentPage === "login") {
                currentPage = "list"
                loadGeozones()
            }
        }
        function onGeozonesReady(geozones) {
            loadingIndicator.visible = false
            var list = []
            for (var i = 0; i < geozones.length; i++) {
                var zone = geozones[i]
                list.push({
                    index: i,
                    zoneId: zone.id,
                    name: zone.name,
                    crop: zone.crop || "",
                    points: zone.points,
                    info: zone.name + (zone.crop ? " (" + zone.crop + ")" : "")
                })
            }
            geozoneList.model = list
            if (list.length === 0) {
                errorText.text = qsTr("No fields found on server")
                errorText.visible = true
            }
        }
        function onFetchFailed(error) {
            loadingIndicator.visible = false
            errorText.text = error
            errorText.visible = true
        }
        function onFieldListReady(fields) {
            loadingIndicator.visible = false
            var list = []
            for (var i = 0; i < fields.length; i++) {
                var f = fields[i]
                list.push({
                    index: i,
                    zoneId: f.name,
                    name: f.name,
                    crop: "",
                    points: [],
                    info: f.name + " (" + qsTr("full field") + ")"
                })
            }
            geozoneList.model = list
            if (list.length === 0) {
                errorText.text = qsTr("No full fields found on server")
                errorText.visible = true
            }
        }
        function onFieldDownloadReady(name, json) {
            loadingIndicator.visible = false
            var ok = aog.importFieldFromJson(name, json)
            if (ok) {
                aog.field_open(name)
                fieldFromServer.visible = false
            } else {
                errorText.text = qsTr("Failed to import field data")
                errorText.visible = true
            }
        }
        function onFieldDownloadFailed(error) {
            loadingIndicator.visible = false
            errorText.text = error
            errorText.visible = true
        }
    }

    // ===== Login Page =====
    Rectangle{
        id: loginPage
        visible: currentPage === "login"
        anchors.top: topLine.bottom
        anchors.bottom: parent.bottom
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
                placeholderText: "http://"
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
            IconButtonTransparent{
                id: btnLogin
                Layout.alignment: Qt.AlignHCenter
                icon.source: prefix + "/images/OK64.png"
                text: qsTr("Sign In")
                enabled: serverUrlField.text && passwordField.text
                onClicked: {
                    errorText.visible = false
                    loadingIndicator.visible = true
                    ServerImportService.login(serverUrlField.text.trim(), passwordField.text)
                }
            }
        }
    }

    Text{
        id: errorText
        color: "red"
        visible: false
        wrapMode: Text.WordWrap
        anchors.top: topLine.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: 10
        z: 10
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

        ColumnLayout{
            anchors.fill: parent
            spacing: 5

            RowLayout{
                Layout.fillWidth: true
                spacing: 5

                Button{
                    id: geoBtn
                    text: qsTr("Geozones")
                    flat: true
                    highlighted: fieldFromServer.sourceType === "geozone"
                    onClicked: {
                        fieldFromServer.sourceType = "geozone"
                        errorText.visible = false
                        loadGeozones()
                    }
                }
                Button{
                    id: fullBtn
                    text: qsTr("Full Fields")
                    flat: true
                    highlighted: fieldFromServer.sourceType === "fullfield"
                    onClicked: {
                        fieldFromServer.sourceType = "fullfield"
                        errorText.visible = false
                        loadFullFields()
                    }
                }
                Item{ Layout.fillWidth: true }
            }

            ListView{
                id: geozoneList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: []
                delegate: Rectangle{
                    width: geozoneList.width
                    height: 40
                    color: ma.containsMouse ? Material.listHighlightColor : "transparent"
                    border.color: Material.frameColor
                    border.width: 1
                    radius: 4

                    MouseArea{
                        id: ma
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            selectedZoneId = modelData.zoneId
                            selectedZoneName = modelData.name
                            selectedZonePoints = modelData.points
                            fieldNameField.text = modelData.name
                            if (fieldFromServer.sourceType === "fullfield") {
                                // Full field: download and import directly
                                loadingIndicator.visible = true
                                ServerImportService.downloadField(modelData.name)
                            } else {
                                currentPage = "import"
                            }
                        }
                    }
                    Text{
                        anchors.left: parent.left
                        anchors.leftMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.info
                        color: Material.foreground
                        font.pixelSize: 14
                        elide: Text.ElideRight
                    }
                }

                ScrollBar.vertical: ScrollBar{}
            }
        }
    }

    // ===== Bottom Bar =====
    Rectangle{
        id: grid3
        z: 4
        visible: true
        width: parent.width - 10
        height: deleteField.height + 10
        anchors.left: parent.left
        anchors.leftMargin: 5
        anchors.bottom: parent.bottom
        color: Material.backgroundColor
        Row {
            anchors.fill: parent
            spacing: 4
            IconButtonTransparent {
                id: deleteField
                visible: false
                icon.source: prefix + "/images/skull.png"
                text: qsTr("Delete Field")
            }
        }
        Row {
            spacing: 5
            anchors.right: parent.right
            IconButtonTransparent {
                id: cancelBtn
                icon.source: currentPage === "import" ? prefix + "/images/back-button.png" : prefix + "/images/Cancel64.png"
                text: currentPage === "import" ? qsTr("Back") : qsTr("Cancel")
                onClicked: {
                    if (currentPage === "import") {
                        currentPage = "list"
                    } else {
                        fieldFromServer.close()
                    }
                }
            }
            IconButtonTransparent {
                id: actionBtn
                icon.source: prefix + "/images/OK64.png"
                text: (currentPage === "import" || sourceType === "fullfield") ? qsTr("Import") : qsTr("Import Selected")
                enabled: currentPage === "import"
                         ? (fieldNameField.text.trim().length > 0 && !nameError.visible)
                         : (sourceType === "geozone" && selectedZoneId !== "")
                visible: currentPage !== "list" || sourceType === "geozone"
                onClicked: {
                    if (currentPage === "import") {
                        loadingIndicator.visible = true
                        fieldFromServer.visible = false
                        aog.fieldNewFromServer(fieldNameField.text.trim(),
                                               JSON.stringify({
                                                   id: selectedZoneId,
                                                   name: selectedZoneName,
                                                   points: selectedZonePoints
                                               }))
                    } else if (sourceType === "geozone") {
                        currentPage = "import"
                    }
                }
            }
        }
    }

    // ===== Import Page =====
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
            anchors.fill: parent
            spacing: 15

            Text{
                text: qsTr("Enter Field Name")
                font.bold: true
                font.pixelSize: 15
                color: Material.foreground
            }
            Rectangle{
                Layout.fillWidth: true
                height: 50
                color: "transparent"
                border.color: Material.frameColor
                border.width: 1
                TextField{
                    id: fieldNameField
                    anchors.fill: parent
                    anchors.margins: 1
                    selectByMouse: true
                    placeholderText: focus || text ? "" : selectedZoneName || "Field Name"
                    onTextChanged: {
                        for (var i = 0; i < FieldInterface.field_list.length ; i++) {
                            if (text === FieldInterface.field_list[i].name) {
                                nameError.visible = true
                                return
                            }
                        }
                        nameError.visible = false
                    }
                }
            }
            Text{
                id: nameError
                color: "red"
                visible: false
                text: qsTr("This field exists already")
            }

            Text{
                color: Material.foreground
                text: qsTr("Field: %1 | Points: %2").arg(selectedZoneName).arg(selectedZonePoints.length)
                font.pixelSize: 14
            }

            Item{
                Layout.fillHeight: true
            }

            Text{
                id: loadingIndicator
                visible: false
                color: Material.foreground
                text: qsTr("Loading...")
                font.pixelSize: 16
                Layout.alignment: Qt.AlignHCenter
            }
        }
    }
}
