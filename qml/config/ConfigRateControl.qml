// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// RateControl config page
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts

import ".."
import "../components"

Rectangle{
    id: configRateControl
    anchors.fill: parent
    color: aogInterface.backgroundColor
    visible: false

    onVisibleChanged: {
        if (visible) loadCurrentProduct();
    }

    property int prodID: 0;
    property bool notSaved: false
    property bool calibrationMode: false

    function currentCalIndex() {
        RateControl.setCurrentProductIndex(prodID);
        return prodID;
    }

    // перечитывает настройки продукта из SettingsManager (калибровка пишет их напрямую)
    function reloadProductSettings() {
        var live = [];
        switch (prodID) {
        case 0: live = SettingsManager.rate_confProduct0; break;
        case 1: live = SettingsManager.rate_confProduct1; break;
        case 2: live = SettingsManager.rate_confProduct2; break;
        case 3: live = SettingsManager.rate_confProduct3; break;
        }
        if (live.length) {
            products[prodID].settings = live;
            loadCurrentProduct();
        }
    }

    function phaseText(phase) {
        if (phase === 1) return qsTr("In Process…");
        if (phase === 2) return qsTr("Input Result");
        return qsTr("Waiting");
    }

    property var products: [
        {
            id: 0,
            settings: SettingsManager.rate_confProduct0,
            name: SettingsManager.rate_productName0,
        },
        {
            id: 1,
            settings: SettingsManager.rate_confProduct1,
            name: SettingsManager.rate_productName1,
        },
        {
            id: 2,
            settings: SettingsManager.rate_confProduct2,
            name: SettingsManager.rate_productName2,
        },
        {
            id: 3,
            settings: SettingsManager.rate_confProduct3,
            name: SettingsManager.rate_productName3,
        }
    ]

    function loadCurrentProduct() {
        var product = products[prodID];
        RateControl.setCurrentProductIndex(prodID);

        moduleID.value = product.settings[0];
        prodDensityBox.value = product.settings[1];
        cboxIsRateControlOn.checked = product.settings[2] > 0;
        rateKP.value = product.settings[3];
        rateKI.value = product.settings[4];
        rateKD.value = product.settings[5];
        rateMinPWM.value = product.settings[6];
        rateMaxPWM.value = product.settings[7];
        ratePIDscale.value = product.settings[8];
        rateSensor.value = product.settings[9];
        setRate.value = product.settings[10];
        cboxRateMode.currentIndex = product.settings[11];
        cboxRateControlType.currentIndex = product.settings[12];
        cboxRateCoverageUnits.currentIndex = product.settings[13];
        minSpeed.value = product.settings[14];
        minUPM.value = product.settings[15];
        tankVol.value = product.settings[16];
        if (product.settings.length > 17)
            cboxRateQuantityUnits.currentIndex = product.settings[17];

        notSaved = false;
    }

    function saveCurrentProduct() {
        var product = products[prodID];

        product.settings[0] = moduleID.value;
        product.settings[1] = prodDensityBox.value;
        product.settings[2] = cboxIsRateControlOn.checked ? 1 : 0;
        product.settings[3] = rateKP.value;
        product.settings[4] = rateKI.value;
        product.settings[5] = rateKD.value;
        product.settings[6] = rateMinPWM.value;
        product.settings[7] = rateMaxPWM.value;
        product.settings[8] = ratePIDscale.value;
        product.settings[9] = rateSensor.value;
        product.settings[10] = setRate.value;
        product.settings[11] = Number(cboxRateMode.currentIndex);
        product.settings[12] = Number(cboxRateControlType.currentIndex);
        product.settings[13] = Number(cboxRateCoverageUnits.currentIndex);
        product.settings[14] = minSpeed.value;
        product.settings[15] = minUPM.value;
        product.settings[16] = tankVol.value;
        if (product.settings.length <= 17) product.settings.length = 18;
        product.settings[17] = Number(cboxRateQuantityUnits.currentIndex);

        SettingsManager.rate_productName0 = products[0].name;
        SettingsManager.rate_productName1 = products[1].name;
        SettingsManager.rate_productName2 = products[2].name;
        SettingsManager.rate_productName3 = products[3].name;

        // Пишем вектор настроек текущего продукта обратно в SettingsManager
        var s = products[prodID].settings;
        switch (prodID) {
        case 0: SettingsManager.rate_confProduct0 = s; break;
        case 1: SettingsManager.rate_confProduct1 = s; break;
        case 2: SettingsManager.rate_confProduct2 = s; break;
        case 3: SettingsManager.rate_confProduct3 = s; break;
        }

        notSaved = false;
        ModuleComm.modulesSend242()
    }

    // сокращение единицы количества/массы продукта (слот 17): 0=л,1=гал,2=кг,3=г,4=lb,5=об
    function qtyUnitAbbr(idx) {
        var u = (products[idx] && products[idx].settings.length > 17) ? products[idx].settings[17] : 0;
        switch (u) {
        case 1: return "гал";
        case 2: return "кг";
        case 3: return "г";
        case 4: return "lb";
        case 5: return "об";
        default: return "л";
        }
    }

    // сокращение единицы покрытия (слот 13): 0=акр,1=га,2=мин,3=ч
    function coverageAbbr(idx) {
        var c = (products[idx] && products[idx].settings.length > 13) ? products[idx].settings[13] : 0;
        switch (c) {
        case 1: return "га";
        case 2: return "мин";
        case 3: return "ч";
        default: return "акр";
        }
    }

    // полная единица нормы, напр. "кг/га"
    function rateUnitsString(idx) {
        return qtyUnitAbbr(idx) + "/" + coverageAbbr(idx);
    }

    Label{
        id: top
        anchors.top: parent.top
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.topMargin: 10
        font.bold: true
        text: qsTr("Rate Control");
    }

    RowLayout {
        id: topRateButtons
        anchors.right: parent.right
        anchors.rightMargin: 20 * theme.scaleWidth
        anchors.left: parent.left
        anchors.leftMargin: 20 * theme.scaleWidth
        anchors.top: top.bottom
        anchors.bottomMargin: 10 * theme.scaleHeight
        height: children.height

        IconButton {
            id: rateProductPrev
            Layout.alignment: Qt.AlignVCenter
            icon.source: prefix + "/images/ArrowLeft.png"
            onClicked: {
                prodID = (prodID - 1 + products.length) % products.length;
                loadCurrentProduct();
            }
        }

        Item {
            Layout.fillWidth: true
        }

        Item {
            Layout.preferredWidth: parent.width * 0.5
            Layout.alignment: Qt.AlignCenter
            Layout.preferredHeight: 50 * theme.scaleHeight

            Rectangle {
                anchors.centerIn: parent
                width: parent.width
                height: productName.height + 8
                color: "transparent"

                KeyboardTextField{
                    id: productName
                    anchors.centerIn: parent
                    width: parent.width
                    selectByMouse: true
                    placeholderText: qsTr("Product Name")
                    text: products[prodID].name
                    onTextChanged: products[prodID].name = text
                    horizontalAlignment: Text.AlignHCenter
                }
            }
        }

        Item {
            Layout.fillWidth: true
        }

        IconButtonTransparent {
            id: rateProductNext
            Layout.alignment: Qt.AlignVCenter
            icon.source: prefix + "/images/ArrowRight.png"
            onClicked: {
                prodID = (prodID + 1) % products.length;
                loadCurrentProduct();
            }
        }
    }
    Rectangle{
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: topRateButtons.bottom
        anchors.bottom: btnPinsSave.top
        anchors.margins: 20 * theme.scaleWidth
        color: "transparent"

    GridLayout {
        id: mainGrid
        anchors.fill: parent
        visible: !calibrationMode
        columns: 5
        rows: 5
        columnSpacing: 10 * theme.scaleWidth
        rowSpacing: 15 * theme.scaleHeight

        Item {
            Layout.row: 0
            Layout.column: 0
            Layout.fillWidth: true
            Layout.fillHeight: true

            SpinBoxCustomized {
                id: moduleID
                anchors.centerIn: parent
                from: 0
                to: 255
                editable: true
                enabled: cboxIsRateControlOn.checked
                onValueModified: notSaved = true
                text: qsTr("Module ID: ")
            }
        }

        Item {
            Layout.row: 0
            Layout.column: 1
            Layout.fillWidth: true
            Layout.fillHeight: true

            SpinBoxCustomized {
                id: rateKP
                anchors.centerIn: parent
                from: 0
                to: 255
                editable: true
                enabled: cboxIsRateControlOn.checked
                onValueModified: notSaved = true
                text: qsTr("PID KP: ")
            }
        }

        Item {
            Layout.row: 0
            Layout.column: 2
            Layout.fillWidth: true
            Layout.fillHeight: true

            SpinBoxCustomized {
                id: rateKI
                anchors.centerIn: parent
                from: 0
                to: 255
                editable: true
                enabled: cboxIsRateControlOn.checked
                onValueModified: notSaved = true
                text: qsTr("PID KI: ")
            }
        }

        Item {
            Layout.row: 0
            Layout.column: 3
            Layout.fillWidth: true
            Layout.fillHeight: true

            SpinBoxCustomized {
                id: rateKD
                anchors.centerIn: parent
                from: 0
                to: 255
                editable: true
                enabled: cboxIsRateControlOn.checked
                onValueModified: notSaved = true
                text: qsTr("PID KD: ")
            }
        }

        Item {
            Layout.row: 0
            Layout.column: 4
            Layout.fillWidth: true
            Layout.fillHeight: true

            ComboBoxCustomized {
                id: cboxRateControlType
                anchors.centerIn: parent
                enabled: cboxIsRateControlOn.checked
                editable: false
                model: ListModel {
                    ListElement { text: qsTr("Standard"); }
                    ListElement { text: qsTr("Combo Close"); }
                    ListElement { text: qsTr("Motor"); }
                    ListElement { text: qsTr("Combo Timed"); }
                    ListElement { text: qsTr("Fan"); }
                }
                text: qsTr("Control Type")
                onActivated: notSaved = true
            }
        }

        Item {
            Layout.row: 1
            Layout.column: 0
            Layout.fillWidth: true
            Layout.fillHeight: true

            SpinBoxCustomized {
                id: prodDensityBox
                anchors.centerIn: parent
                from: 0
                to: 255
                editable: true
                enabled: cboxIsRateControlOn.checked
                onValueModified: notSaved = true
                text: qsTr("ProdDensity: ")
            }
        }

        Item {
            Layout.row: 1
            Layout.column: 1
            Layout.fillWidth: true
            Layout.fillHeight: true

            SpinBoxCustomized {
                id: rateMinPWM
                anchors.centerIn: parent
                from: 0
                to: 255
                editable: true
                enabled: cboxIsRateControlOn.checked
                onValueModified: notSaved = true
                text: qsTr("Min PWM")
            }
        }

        Item {
            Layout.row: 1
            Layout.column: 2
            Layout.fillWidth: true
            Layout.fillHeight: true

            SpinBoxCustomized {
                id: rateMaxPWM
                anchors.centerIn: parent
                from: 0
                to: 255
                editable: true
                enabled: cboxIsRateControlOn.checked
                onValueModified: notSaved = true
                text: qsTr("Max PWM")
            }
        }

        Item {
            Layout.row: 1
            Layout.column: 3
            Layout.fillWidth: true
            Layout.fillHeight: true

            SpinBoxCustomized {
                id: ratePIDscale
                anchors.centerIn: parent
                from: 0
                to: 255
                editable: true
                enabled: cboxIsRateControlOn.checked
                onValueModified: notSaved = true
                text: qsTr("PID scale")
            }
        }

        Item {
            Layout.row: 1
            Layout.column: 4
            Layout.fillWidth: true
            Layout.fillHeight: true

            ComboBoxCustomized {
                id: cboxRateMode
                anchors.centerIn: parent
                enabled: cboxIsRateControlOn.checked
                editable: false
                model: ListModel {
                    ListElement { text: qsTr("Section UPM"); }
                    ListElement { text: qsTr("Constant UPM"); }
                    ListElement { text: qsTr("Applied rate"); }
                    ListElement { text: qsTr("Target rate"); }
                }
                text: qsTr("Mode")
                onActivated: notSaved = true
            }
        }

        Item {
            Layout.row: 2
            Layout.column: 0
            Layout.fillWidth: true
            Layout.fillHeight: true

            SpinBoxCustomized {
                id: setRate
                anchors.centerIn: parent
                from: 0
                to: 1000
                editable: true
                enabled: cboxIsRateControlOn.checked
                onValueModified: notSaved = true
                text: qsTr("Rate SET")
            }
        }

        Item {
            Layout.row: 2
            Layout.column: 1
            Layout.fillWidth: true
            Layout.fillHeight: true

            SpinBoxCustomized {
                id: rateSensor
                anchors.centerIn: parent
                from: 0
                to: 1000
                editable: true
                enabled: cboxIsRateControlOn.checked
                onValueModified: notSaved = true
                text: qsTr("Sensor Count")
            }
        }

        Item {
            Layout.row: 2
            Layout.column: 2
            Layout.fillWidth: true
            Layout.fillHeight: true

            SpinBoxCustomized {
                id: minSpeed
                anchors.centerIn: parent
                from: 0
                to: 10
                editable: true
                enabled: cboxIsRateControlOn.checked
                onValueModified: notSaved = true
                text: qsTr("Min Speed")
            }
        }

        Item {
            Layout.row: 2
            Layout.column: 3
            Layout.fillWidth: true
            Layout.fillHeight: true

            SpinBoxCustomized {
                id: minUPM
                anchors.centerIn: parent
                from: 0
                to: 100
                editable: true
                enabled: cboxIsRateControlOn.checked
                onValueModified: notSaved = true
                text: qsTr("Min UPM")
            }
        }

        Item {
            Layout.row: 2
            Layout.column: 4
            Layout.fillWidth: true
            Layout.fillHeight: true

            ComboBoxCustomized {
                id: cboxRateCoverageUnits
                anchors.centerIn: parent
                enabled: cboxIsRateControlOn.checked
                editable: false
                model: ListModel {
                    ListElement { text: qsTr("Acres"); }
                    ListElement { text: qsTr("Hectare"); }
                    ListElement { text: qsTr("Minutes"); }
                    ListElement { text: qsTr("Hours"); }
                }
                text: qsTr("Coverage Units")
                onActivated: notSaved = true
            }
        }

        Item {
            Layout.row: 3
            Layout.column: 3
            Layout.fillWidth: true
            Layout.fillHeight: true

            SpinBoxCustomized {
                id: tankVol
                anchors.centerIn: parent
                from: 0
                to: 10000
                editable: true
                enabled: cboxIsRateControlOn.checked
                onValueModified: notSaved = true
                text: qsTr("Tank Volume (L): ")
            }
        }

        Item {
            Layout.row: 3
            Layout.column: 4
            Layout.fillWidth: true
            Layout.fillHeight: true

            ComboBoxCustomized {
                id: cboxRateQuantityUnits
                anchors.centerIn: parent
                enabled: cboxIsRateControlOn.checked
                editable: false
                model: ListModel {
                    ListElement { text: qsTr("Liters (l)"); }
                    ListElement { text: qsTr("Gallons (gal)"); }
                    ListElement { text: qsTr("Kilograms (kg)"); }
                    ListElement { text: qsTr("Grams (g)"); }
                    ListElement { text: qsTr("Pounds (lb)"); }
                    ListElement { text: qsTr("Revolutions (rev)"); }
                }
                text: qsTr("Unit of quantity/mass")
                onActivated: notSaved = true
            }
        }
    }

    // === Calibration panel (norm/flow calibration) ===
    // Replaces the normal settings grid while calibrationMode is active.
    Item {
        id: calibrationPanel
        anchors.fill: parent
        visible: calibrationMode

        ColumnLayout {
            anchors.fill: parent
            spacing: 10 * theme.scaleHeight

            Label {
                text: qsTr("Sensor Calibration")
                font.bold: true
                horizontalAlignment: Text.AlignHCenter
                Layout.fillWidth: true
            }

            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 15 * theme.scaleWidth
                rowSpacing: 10 * theme.scaleHeight

                Label { text: qsTr("Pulses:"); Layout.alignment: Qt.AlignRight }
                Label { text: RateControl.calPulseCount.toFixed(0) }

                Label { text: qsTr("Expectation (%1):").arg(qtyUnitAbbr(prodID)); Layout.alignment: Qt.AlignRight }
                Label { text: RateControl.calExpectedAmount.toFixed(1) }

                Label { text: qsTr("Applied (%1):").arg(qtyUnitAbbr(prodID)); Layout.alignment: Qt.AlignRight }
                KeyboardTextField{
                    id: calMeasuredField
                    Layout.fillWidth: true
                    enabled: RateControl.calPowerOn && !RateControl.calRunning
                    text: "0"
                    // только числовые значения (пусть и с дробной частью) + числовая клавиатура
                    validator: DoubleValidator {
                        bottom: 0
                        // верхняя граница не ограничена — объём калибровки
                        // может быть большим (значение > 0)
                        decimals: 2
                        notation: DoubleValidator.StandardNotation
                    }
                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                    // живой пересчёт нового калибр. фактора по мере ввода (запятая→точка)
                    function commitMeasured() {
                        if (text.length === 0)
                            return
                        var v = Number(text.replace(/,/g, "."))
                        if (!isNaN(v))
                            RateControl.setCalMeasuredAmount(v)
                    }
                    onTextChanged: commitMeasured()
                    onEditingFinished: commitMeasured()
                    // The custom keyboard does not trigger editingFinished, so
                    // its Enter has to commit the value the same way.
                    kbOnEnter: function() { commitMeasured() }
                    onEnabledChanged: {
                        if (enabled) text = "0"
                    }
                }

                Label { text: qsTr("PWM:"); Layout.alignment: Qt.AlignRight }
                Label { text: RateControl.calPWM.toFixed(0) }

                Label { text: qsTr("New Factor (imp./%1):").arg(qtyUnitAbbr(prodID)); Layout.alignment: Qt.AlignRight }
                Label { text: RateControl.calMeterCal.toFixed(1) }

                Label { text: qsTr("Phase:"); Layout.alignment: Qt.AlignRight }
                Label { text: phaseText(RateControl.calPhase) }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignHCenter
                spacing: 10 * theme.scaleWidth

                IconButtonTransparent {
                    //text: qsTr("Старт калибровки")
                    enabled: !RateControl.calRunning && RateControl.calModuleOnline
                    onClicked: RateControl.calibrateStart(currentCalIndex())
                    icon.source: prefix + "/images/Play.png"
                }
                IconButtonTransparent {
                    //text: qsTr("Стоп")
                    enabled: RateControl.calRunning
                    onClicked: RateControl.calibrateStop(currentCalIndex())
                    icon.source: prefix + "/images/Stop.png"
                }
                IconButtonTransparent {
                    //text: qsTr("Сохранить калибровку")
                    enabled: RateControl.calPowerOn && !RateControl.calRunning
                    onClicked: {
                        calMeasuredField.commitMeasured();
                        RateControl.calibrateSave(currentCalIndex());
                        calibrationMode = false;
                        notSaved = false;
                        reloadProductSettings();
                    }
                    icon.source: prefix + "/images/ToolAcceptChange.png"
                }
                // IconButtonTransparent {
                //     //text: qsTr("Отмена")
                //     onClicked: {
                //         RateControl.calibrateCancel(currentCalIndex());
                //         calibrationMode = false;
                //     }
                //     icon.source: prefix + "/images/Cancel64.png"
                // }
            }
        }
    }
}

    IconButtonTransparent{
        id: back
        visible: !calibrationMode
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.topMargin: 20 * theme.scaleHeight
        anchors.bottomMargin: 20 * theme.scaleHeight
        anchors.rightMargin: 20 * theme.scaleHeight
        anchors.leftMargin: 20 * theme.scaleHeight
        enabled: cboxIsRateControlOn.checked
        icon.source: prefix + "/images/back-button.png"
        onClicked: {
            rateMinPWM.boundValue = 100;
            rateMaxPWM.boundValue = 255;
            rateKP.boundValue = 10;
            rateKI.boundValue = 0;
            rateKD.boundValue = 0;
            ratePIDscale.boundValue = 0;
            rateSensor.boundValue = 600;
            setRate.boundValue = 100;
            minSpeed.boundValue = 0;
            minUPM.boundValue = 0;
        }
    }

    IconButtonTransparent{
        id: loadSetRC
        visible: !calibrationMode
        anchors.bottom: parent.bottom
        anchors.left: back.right
        anchors.topMargin: 20 * theme.scaleHeight
        anchors.bottomMargin: 20 * theme.scaleHeight
        anchors.rightMargin: 20 * theme.scaleHeight
        anchors.leftMargin: 20 * theme.scaleHeight
        enabled: cboxIsRateControlOn.checked
        icon.source: prefix + "/images/UpArrow64.png"
        onClicked: {
            loadCurrentProduct();
            notSaved = true;
        }
    }

    IconButtonColor{
        id: cboxIsRateControlOn
        visible: !calibrationMode
        height: loadSetRC.height
        anchors.bottom: parent.bottom
        anchors.left: loadSetRC.right
        anchors.topMargin: 20 * theme.scaleHeight
        anchors.bottomMargin: 20 * theme.scaleHeight
        anchors.rightMargin: 20 * theme.scaleHeight
        anchors.leftMargin: 20 * theme.scaleHeight
        icon.source: prefix + "/images/SwitchOff.png"
        iconChecked: prefix + "/images/SwitchOn.png"
        checkable: true
        onClicked: notSaved = true
    }



    IconButtonTransparent{
        id: btnSpeedSource
        visible: !calibrationMode
        height: loadSetRC.height
        anchors.bottom: parent.bottom
        anchors.left: cboxIsRateControlOn.right
        anchors.topMargin: 20 * theme.scaleHeight
        anchors.bottomMargin: 20 * theme.scaleHeight
        anchors.rightMargin: 20 * theme.scaleHeight
        anchors.leftMargin: 20 * theme.scaleHeight
        checkable: true
        checked: RateControl.useWheelSpeed
        icon.source: prefix + "/images/Con_SourcesGPSSingle.png"
        iconChecked: prefix + "/images/Images/z_Tire.png"
        onClicked: RateControl.setSpeedSource(RateControl.useWheelSpeed ? 0 : 1)
        enabled: cboxIsRateControlOn.checked
        Text {
            anchors.bottom: parent.top
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottomMargin: 20 * theme.scaleHeight
            text: qsTr("GPS / Wheel")
            font.pixelSize: 14
        }
    }

    IconButtonTransparent{
        id: calibrationToggle
        visible: !calibrationMode
        height: loadSetRC.height
        anchors.bottom: parent.bottom
        anchors.left: btnSpeedSource.right
        anchors.topMargin: 20 * theme.scaleHeight
        anchors.bottomMargin: 20 * theme.scaleHeight
        anchors.rightMargin: 20 * theme.scaleHeight
        anchors.leftMargin: 20 * theme.scaleHeight
        enabled: cboxIsRateControlOn.checked
        //checkable: true
        //checked: calibrationMode
        icon.source: prefix + "/images/weight-scale.png"
        //iconChecked: prefix + "/images/back-button.png"
        onClicked: {
            calibrationMode = true;
            //RateControl.calibrateCancel(currentCalIndex());
            //if (calibrationMode) notSaved = false;
        }
    }

    IconButtonTransparent{
        id: btnCalCancel
        visible: calibrationMode
        anchors.right: parent.right
        anchors.topMargin: 20 * theme.scaleHeight
        anchors.bottomMargin: 20 * theme.scaleHeight
        anchors.rightMargin: 20 * theme.scaleHeight
        anchors.leftMargin: 20 * theme.scaleHeight
        anchors.bottom: parent.bottom
        icon.source: prefix + "/images/back-button.png"
        onClicked: {
            RateControl.calibrateCancel(currentCalIndex());
            calibrationMode = false;
        }
    }

    IconButtonTransparent{
        id: btnPinsSave
        visible: !calibrationMode
        anchors.right: parent.right
        anchors.topMargin: 20 * theme.scaleHeight
        anchors.bottomMargin: 20 * theme.scaleHeight
        anchors.rightMargin: 20 * theme.scaleHeight
        anchors.leftMargin: 20 * theme.scaleHeight
        anchors.bottom: parent.bottom
        icon.source: notSaved?prefix + "/images/ToolAcceptNotSaved.png":prefix + "/images/ToolAcceptChange.png"
        text: qsTr("Send + Save");
        onClicked: saveCurrentProduct()
    }
}
