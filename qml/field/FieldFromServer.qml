// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Menu when we import a field from the server (RTKBase geozones)
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts

import AOG
import ".."
import "../components"

Dialog{
    id: fieldFromServer
    height: 600  * theme.scaleHeight
    width: 750  * theme.scaleWidth
    anchors.centerIn: parent
    visible: false
    modal: false
    background: Rectangle {
        color: aogInterface.backgroundColor
    }

    property string selectedZoneId: ""
    property string selectedZoneName: ""
    property var selectedZonePoints: []
    property string currentPage: "login"
    property string sourceType: "fullfield"

    property string fullFieldName: ""
    property string fullFieldJson: ""

    // 1 = name A→Z, 2 = name Z→A, 3 = crop / type
    property int sortBy: 1

    function applySort(list) {
        var arr = list.slice()
        if (sortBy === 1) {
            arr.sort(function(a, b) {
                return String(a.name).localeCompare(String(b.name))
            })
        } else if (sortBy === 2) {
            arr.sort(function(a, b) {
                return String(b.name).localeCompare(String(a.name))
            })
        } else {
            arr.sort(function(a, b) {
                var c = String(a.crop || "").localeCompare(String(b.crop || ""))
                if (c !== 0) return c
                return String(a.name).localeCompare(String(b.name))
            })
        }
        return arr
    }

    function clearSelection() {
        selectedZoneId = ""
        selectedZoneName = ""
        selectedZonePoints = []
        geozoneList.currentIndex = -1
    }

    function show() {
        parent.visible = true
        fieldFromServer.visible = true
        currentPage = "login"
        serverUrlField.text = SettingsManager.serverImport_serverUrl
        passwordField.text = SettingsManager.serverImport_password
        errorText.visible = false
        loadingOverlay.visible = false
        geozoneList.model = []
        clearSelection()
        sourceType = "fullfield"

        if (ServerImportService.loggedIn) {
            currentPage = "list"
            loadFullFields()
        } else if (ServerImportService.loginPending) {
            loadingOverlay.visible = true
        } else if (serverUrlField.text && passwordField.text) {
            loadingOverlay.visible = true
            ServerImportService.login(serverUrlField.text, passwordField.text)
        }
    }

    function loadGeozones() {
        clearSelection()
        loadingOverlay.visible = true
        ServerImportService.fetchGeozones()
    }

    function loadFullFields() {
        clearSelection()
        loadingOverlay.visible = true
        ServerImportService.fetchFieldList()
    }

    // ===== Loading Overlay =====
    Rectangle {
        id: loadingOverlay
        anchors.fill: parent
        color: "#80000000"
        visible: false
        z: 100

        MouseArea { anchors.fill: parent }

        ColumnLayout {
            anchors.centerIn: parent
            spacing: 10

            BusyIndicator {
                running: loadingOverlay.visible
                Layout.alignment: Qt.AlignHCenter
            }
            Text {
                text: qsTr("Loading...")
                color: "white"
                font.pixelSize: 16
                Layout.alignment: Qt.AlignHCenter
            }
        }
    }

    TopLine{
        id: topLine
        onBtnCloseClicked: fieldFromServer.visible = false
        titleText: currentPage === "login" ? qsTr("Server Login") :
                   currentPage === "list" ? (sourceType === "fullfield" ? qsTr("Select Full Field From Server") : qsTr("Select Geozone From Server")) :
                   qsTr("Import Field")
    }

    Connections{
        target: ServerImportService
        function onLoginSuccess() {
            loadingOverlay.visible = false
            currentPage = "list"
            if (fieldFromServer.sourceType === "fullfield")
                loadFullFields()
            else
                loadGeozones()
        }
        function onLoginFailed(error) {
            loadingOverlay.visible = false
            errorText.text = error
            errorText.visible = true
        }
        function onLoginPendingChanged() {
            if (ServerImportService.loginPending && currentPage === "login") {
                loadingOverlay.visible = true
            }
        }
        function onLoggedInChanged() {
            if (ServerImportService.loggedIn && currentPage === "login") {
                currentPage = "list"
                if (fieldFromServer.sourceType === "fullfield")
                    loadFullFields()
                else
                    loadGeozones()
            }
        }
        function onGeozonesReady(geozones) {
            loadingOverlay.visible = false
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
            geozoneList.model = applySort(list)
            clearSelection()
            if (list.length === 0) {
                errorText.text = qsTr("No fields found on server")
                errorText.visible = true
            }
        }
        function onFetchFailed(error) {
            loadingOverlay.visible = false
            errorText.text = error
            errorText.visible = true
        }
        function onFieldListReady(fields) {
            loadingOverlay.visible = false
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
            geozoneList.model = applySort(list)
            clearSelection()
            if (list.length === 0) {
                errorText.text = qsTr("No full fields found on server")
                errorText.visible = true
            }
        }
        function onFieldDownloadReady(name, json) {
            loadingOverlay.visible = false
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
            loadingOverlay.visible = false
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
            IconButtonTransparent{
                id: btnLogin
                Layout.alignment: Qt.AlignHCenter
                icon.source: prefix + "/images/OK64.png"
                text: qsTr("Sign In")
                enabled: serverUrlField.text && passwordField.text
                onClicked: {
                    errorText.visible = false
                    loadingOverlay.visible = true
                    Qt.callLater(function() {
                        ServerImportService.login(serverUrlField.text.trim(), passwordField.text)
                    })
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

                // Button{
                //     id: geoBtn
                //     text: qsTr("Geozones")
                //     flat: true
                //     highlighted: fieldFromServer.sourceType === "geozone"
                //     onClicked: {
                //         fieldFromServer.sourceType = "geozone"
                //         errorText.visible = false
                //         loadGeozones()
                //     }
                // }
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
                spacing: 2
                currentIndex: -1

                delegate: Rectangle{
                    width: geozoneList.width
                    height: 40
                    radius: 4
                    color: ListView.isCurrentItem ? "light blue" : "light grey"

                    MouseArea{
                        id: ma
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            // Только выделяем — никаких скачиваний и переходов
                            geozoneList.currentIndex = index
                            selectedZoneId = modelData.zoneId
                            selectedZoneName = modelData.name
                            selectedZonePoints = modelData.points
                        }
                    }
                    Text{
                        anchors.left: parent.left
                        anchors.leftMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.info
                        font.pixelSize: 14
                        elide: Text.ElideRight
                        color: ListView.isCurrentItem ? "white" : "black"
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
        width: parent.width - 10
        height: deleteField.height + 10
        anchors.left: parent.left
        anchors.leftMargin: 5
        anchors.bottom: parent.bottom
        color: aogInterface.backgroundColor

        // Левая группа: Delete (скрыта, как и раньше)
        Row {
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            IconButtonTransparent {
                id: deleteField
                visible: false
                icon.source: prefix + "/images/skull.png"
                text: qsTr("Delete Field")
            }
        }

        // Правая группа: Sort / Cancel(Back) / Open(Import)
        Row {
            spacing: 5
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter

            IconButtonTransparent {
                id: sort
                icon.source: prefix + "/images/Sort.png"
                text: qsTr("Toggle Sort")
                visible: currentPage === "list"
                onClicked: {
                    fieldFromServer.sortBy = (fieldFromServer.sortBy % 3) + 1
                    // сохраняем выделение
                    var selId = selectedZoneId
                    geozoneList.model = applySort(geozoneList.model)
                    // после пересортировки currentIndex сбрасывается
                    geozoneList.currentIndex = -1
                    if (selId !== "") {
                        // пытаемся найти элемент обратно по id
                        for (var i = 0; i < geozoneList.model.length; ++i) {
                            if (geozoneList.model[i].zoneId === selId) {
                                geozoneList.currentIndex = i
                                break
                            }
                        }
                    }
                }
            }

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
                icon.source: currentPage === "import" ? prefix + "/images/OK64.png"
                                                   : prefix + "/images/FileOpen.png"
                text: currentPage === "import" ? qsTr("Import") : qsTr("Open")
                // На странице списка включаем только когда что-то выделено
                enabled: currentPage === "import"
                         ? (fieldNameField.text.trim().length > 0 && !nameError.visible)
                         : (selectedZoneId !== "")
                visible: currentPage !== "login"
                onClicked: {
                    if (currentPage === "import") {
                        // Geozone: импорт из уже загруженных в память точек
                        loadingOverlay.visible = true
                        fieldFromServer.visible = false
                        aog.fieldNewFromServer(fieldNameField.text.trim(),
                                               JSON.stringify({
                                                   id: selectedZoneId,
                                                   name: selectedZoneName,
                                                   points: selectedZonePoints
                                               }),
                                               jobFields.workType, jobFields.taskName, jobFields.notes)
                    } else if (sourceType === "geozone") {
                        // Geozone: переходим на страницу ввода имени
                        currentPage = "import"
                    } else if (sourceType === "fullfield") {
                        // Fullfield: скачиваем файл с сервера и импортируем
                        loadingOverlay.visible = true
                        var fname = selectedZoneId
                        Qt.callLater(function() {
                            ServerImportService.downloadField(fname)
                        })
                    }
                }
            }
        }
    }

    // ===== Import Page =====
    Rectangle{
        id: importPage
        visible: currentPage === "import"
        onVisibleChanged: if (visible) jobFields.reset()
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
            }
            Rectangle{
                Layout.fillWidth: true
                height: 50
                color: "transparent"
                border.color: "darkgray"
                border.width: 1
                KeyboardTextField{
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
                text: qsTr("Field: %1 | Points: %2").arg(selectedZoneName).arg(selectedZonePoints.length)
                font.pixelSize: 14
            }

            Text{
                text: qsTr("First Job")
                font.bold: true
                font.pixelSize: 15
            }
            JobFields {
                id: jobFields
                Layout.fillWidth: true
            }

            Item{
                Layout.fillHeight: true
            }
        }
    }
}
