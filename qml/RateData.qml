// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts
import "components" as Comp

Comp.MoveablePopup {
    id: rcDataPopup
    height: 320 * theme.scaleHeight
    width: 240 * theme.scaleWidth
    visible: false
    modal: false

    property int currentProductIndex: 0
    property var rcModel: RateControl.rcModel

    // Свойства для данных текущего продукта
    property double currentSmoothRate: 0
    property double currentActualRate: 0
    property double currentQuantity: 0
    property double currentSetRate: 0
    property double currentPWM: 0
    property double currentActualPWM: 0
    property string currentProductName: ""
    property bool currentProductActive: false
    property double tankQtty: 0

    // Свойства для активности кнопок
    property bool product1Active: false
    property bool product2Active: false
    property bool product3Active: false
    property bool product4Active: false

    // Единица нормы продукта: «л/га», «кг/мин», «об/ч» и т.п. (слоты 17 и 13)
    function rateUnits(idx) {
        var s = SettingsManager["rate_confProduct" + idx];
        var u = (s && s.length > 17) ? s[17] : 0;
        var c = (s && s.length > 13) ? s[13] : 0;
        var qabbr = ["л", "гал", "кг", "г", "lb", "об"];
        var cabbr = ["акр", "га", "мин", "ч"];
        return qabbr[u] + "/" + cabbr[c];
    }

    // Фактический ШИМ с модуля (PGN 240, byte 10)
    function actualPWM(idx) {
        var d = rcModel.get(idx);
        return d ? (d.productActualPWM || 0) : 0;
    }

    // Функция для обновления всех данных
    function updateAllData() {
        if (!rcModel) return;

        // Обновляем данные текущего продукта
        if (currentProductIndex >= 0 && currentProductIndex < rcModel.count) {
            var data = rcModel.get(currentProductIndex);
            if (data) {
                currentSmoothRate = data.productSmoothRate || 0;
                currentActualRate = data.productActualRate || 0;
                currentQuantity = data.productQuantity || 0;
                currentSetRate = data.productSetRate || 0;
                currentPWM = data.productPWM || 0;
                currentActualPWM = data.productActualPWM || 0;
                currentProductName = data.productName || ("Product " + (currentProductIndex + 1));
                currentProductActive = data.productIsActive || false;
            }
        }

        tankQtty = SettingsManager["rate_confProduct" + currentProductIndex][16] || 0;

        // Обновляем активности кнопок
        for (var i = 0; i < 4 && i < rcModel.count; i++) {
            var productData = rcModel.get(i);
            var isActive = productData ? productData.productIsActive || false : false;

            switch(i) {
            case 0: product1Active = isActive; break;
            case 1: product2Active = isActive; break;
            case 2: product3Active = isActive; break;
            case 3: product4Active = isActive; break;
            }
        }
    }

    // Подписываемся на изменения модели
    Connections {
        target: rcModel
        enabled: rcDataPopup.visible

        function onDataChanged(topLeft, bottomRight, roles) {
            if (topLeft.row <= currentProductIndex && bottomRight.row >= currentProductIndex) {
                updateAllData();
            }
            updateAllData();
        }

        function onCountChanged() {
            updateAllData()
        }
    }

    // Обновляем данные при изменении индекса
    onCurrentProductIndexChanged: updateAllData()

    // Обновляем при показе
    onVisibleChanged: {
        if (visible) {
            currentProductIndex = 0;
            updateAllData();
        }
    }

    Rectangle {
        id: rcData
        width: parent.width
        height: parent.height
        color: "#4d4d4d"

        Comp.TopLine {
            id: rcDataTopLine
            maximize: true
            onBtnCloseClicked: rcDataPopup.visible = false;
            titleText: currentProductName
        }

        // ButtonGroup для кнопок продуктов
        ButtonGroup {
            id: productButtonGroup
            buttons: [product1, product2, product3, product4]
        }

        // Основная табличная структура
        GridLayout {
            id: mainGrid
            anchors.top: rcDataTopLine.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: 5 * theme.scaleWidth

            columns: 4
            rows: 5
            rowSpacing: 5 * theme.scaleHeight
            columnSpacing: 5 * theme.scaleWidth

            // Строка 0: 4 кнопки продуктов
            Comp.IconButtonColor {
                id: product1
                Layout.row: 0
                Layout.column: 0
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: 40 * theme.scaleHeight
                checkable: true
                colorChecked: product1Active?"green":"grey"
                icon.source: prefix + "/images/ratec1.png"
                checked: currentProductIndex === 0
                enabled: SettingsManager.rate_confProduct0[2]
                onClicked: currentProductIndex = 0
            }

            Comp.IconButtonColor {
                id: product2
                Layout.row: 0
                Layout.column: 1
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: 40 * theme.scaleHeight
                checkable: true
                colorChecked: product2Active?"green":"grey"
                icon.source: prefix + "/images/ratec2.png"
                checked: currentProductIndex === 1
                enabled: SettingsManager.rate_confProduct1[2]
                onClicked: currentProductIndex = 1
            }

            Comp.IconButtonColor {
                id: product3
                Layout.row: 0
                Layout.column: 2
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: 40 * theme.scaleHeight
                checkable: true
                colorChecked: product3Active?"green":"grey"
                icon.source: prefix + "/images/ratec3.png"
                checked: currentProductIndex === 2
                enabled: SettingsManager.rate_confProduct2[2]
                onClicked: currentProductIndex = 2
            }

            Comp.IconButtonColor {
                id: product4
                Layout.row: 0
                Layout.column: 3
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: 40 * theme.scaleHeight
                checkable: true
                colorChecked: product4Active?"green":"grey"
                icon.source: prefix + "/images/ratec4.png"
                checked: currentProductIndex === 3
                enabled: SettingsManager.rate_confProduct3[2]
                onClicked: currentProductIndex = 3
            }

            // Строка 1: Уставка
            // Текст "Уставка" - занимает 2 колонки, текст по центру
            Rectangle {
                Layout.row: 1
                Layout.column: 0
                Layout.columnSpan: 2
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: 40 * theme.scaleHeight
                color: "transparent"

                Text {
                    anchors.fill: parent
                    text: RateControl.manualMode ? qsTr("Man PWM") : qsTr("Rate Target: %1").arg(rateUnits(currentProductIndex))
                    font.pixelSize: 18 * theme.scaleHeight
                    color: aogInterface.backgroundColor
                    verticalAlignment: Text.AlignVCenter
                    horizontalAlignment: Text.AlignHCenter
                }
            }

            // Поле уставки/ручного PWM - занимает 2 колонки, текст по центру
            Rectangle {
                id: target
                Layout.row: 1
                Layout.column: 2
                Layout.columnSpan: 2
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: 40 * theme.scaleHeight
                property bool clicked: false
                color: aogInterface.backgroundColor
                border.color: "black"
                radius: 10

                Text {
                    anchors.fill: parent
                    text: RateControl.manualMode ? Math.round(currentPWM) : Math.round(currentSetRate)
                    font.pixelSize: 18 * theme.scaleHeight
                    verticalAlignment: Text.AlignVCenter
                    horizontalAlignment: Text.AlignHCenter
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: target.clicked = !target.clicked
                }
            }

            // Строка 2: Расход
            // Текст "Расход" - занимает 2 колонки, текст по центру
            Rectangle {
                Layout.row: 2
                Layout.column: 0
                Layout.columnSpan: 2
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: 40 * theme.scaleHeight
                color: "transparent"

                Text {
                    anchors.fill: parent
                    text: applied.pwmShow ? qsTr("PWM:") : (applied.clicked ? qsTr("Rate Act: %1").arg(rateUnits(currentProductIndex)):qsTr("Rate Mom: %1").arg(rateUnits(currentProductIndex)))
                    font.pixelSize: 18 * theme.scaleHeight
                    color: aogInterface.backgroundColor
                    verticalAlignment: Text.AlignVCenter
                    horizontalAlignment: Text.AlignHCenter
                }
            }

            // Поле расхода - занимает 2 колонки, текст по центру
            Rectangle {
                id: applied
                Layout.row: 2
                Layout.column: 2
                Layout.columnSpan: 2
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: 40 * theme.scaleHeight
                property bool clicked: false
                property bool pwmShow: false
                color: aogInterface.backgroundColor
                border.color: "black"
                radius: 10

                Text {
                    anchors.fill: parent
                    text: applied.pwmShow ? Math.round(currentActualPWM) : (applied.clicked ? Math.round(currentActualRate) : Math.round(currentSmoothRate))
                    font.pixelSize: 18 * theme.scaleHeight
                    color: "black"
                    verticalAlignment: Text.AlignVCenter
                    horizontalAlignment: Text.AlignHCenter
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        // Цикл: плавная → фактическая → ШИМ → плавная
                        if (applied.clicked) {
                            applied.clicked = false;
                            applied.pwmShow = true;
                        } else if (applied.pwmShow) {
                            applied.pwmShow = false;
                        } else {
                            applied.clicked = true;
                        }
                    }
                }
            }

            // Строка 3: Применено
            // Текст "Применено" - занимает 2 колонки, текст по центру
            Rectangle {
                Layout.row: 3
                Layout.column: 0
                Layout.columnSpan: 2
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: 40 * theme.scaleHeight
                color: "transparent"

                Text {
                    anchors.fill: parent
                    text: qtty.clicked ? qsTr("Applied") : qsTr("Left")
                    font.pixelSize: 18 * theme.scaleHeight
                    color: aogInterface.backgroundColor
                    verticalAlignment: Text.AlignVCenter
                    horizontalAlignment: Text.AlignHCenter
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        if (qtty.clicked) {
                            RateControl.resetQuantity(currentProductIndex);
                        } else {
                            tankQtty = SettingsManager["rate_confProduct" + currentProductIndex][16];
                        }
                    }
                    onPressAndHold: {
                        tankVol.value = SettingsManager["rate_confProduct" + currentProductIndex][16];
                        resetTank.visible = true;
                    }
                }
            }

            // Поле примененного количества - занимает 2 колонки, текст по центру
            Rectangle {
                id: qtty
                Layout.row: 3
                Layout.column: 2
                Layout.columnSpan: 2
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: 40 * theme.scaleHeight
                property bool clicked: false
                color: aogInterface.backgroundColor
                border.color: "black"
                radius: 10

                Text {
                    anchors.fill: parent
                    text: qtty.clicked ? Math.round(currentQuantity) : Math.round(tankQtty - currentQuantity)
                    font.pixelSize: 18 * theme.scaleHeight
                    verticalAlignment: Text.AlignVCenter
                    horizontalAlignment: Text.AlignHCenter
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: qtty.clicked = !qtty.clicked
                }
            }

            // Строка 4: Нижняя панель
            // Кнопка режима Авто/Руч - 2 колонки
            Rectangle {
                id: automan
                Layout.row: 4
                Layout.column: 0
                Layout.columnSpan: 2
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: 40 * theme.scaleHeight
                color: RateControl.manualMode ? "green" : aogInterface.backgroundColor
                border.color: "black"
                radius: 10

                Text {
                    anchors.fill: parent
                    text: RateControl.manualMode ? qsTr("Man")
                        : (MainWindowState.autoBtnState == SectionState.Auto
                           || MainWindowState.manualBtnState == SectionState.On)
                            ? qsTr("Auto") : qsTr("Off")
                    font.pixelSize: 18 * theme.scaleHeight
                    verticalAlignment: Text.AlignVCenter
                    horizontalAlignment: Text.AlignHCenter
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: RateControl.manualMode = !RateControl.manualMode
                }
            }

            // Кнопка уменьшения - 1 колонка
            Comp.IconButtonColor {
                id: rateDown
                Layout.row: 4
                Layout.column: 2
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: 40 * theme.scaleHeight
                icon.source: prefix + "/images/ratec-down.png"
                enabled: currentProductIndex >= 0 && currentProductIndex < 4 && currentProductActive
                onClicked: {
                    if (RateControl.manualMode)
                        RateControl.rate_bump(false, currentProductIndex);
                    else
                        RateControl.decreaseSetRate(currentProductIndex, 10);
                }
            }

            // Кнопка увеличения - 1 колонка
            Comp.IconButtonColor {
                id: rateUp
                Layout.row: 4
                Layout.column: 3
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: 40 * theme.scaleHeight
                icon.source: prefix + "/images/ratec-up.png"
                enabled: currentProductIndex >= 0 && currentProductIndex < 4 && currentProductActive
                onClicked: {
                    if (RateControl.manualMode)
                        RateControl.rate_bump(true, currentProductIndex);
                    else
                        RateControl.increaseSetRate(currentProductIndex, 10);
                }
            }
        }
    }

    Dialog{
        id: resetTank
        height: 350  * theme.scaleHeight
        width:350  * theme.scaleWidth
        visible: false
        anchors.centerIn: parent

        modal: true

        Comp.TopLine{
            id: resetTopLine
            titleText: qsTr("Reset Qtty")
            onBtnCloseClicked: resetTank.visible = false
        }

        Rectangle{
            id: resetMain
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: resetTopLine.bottom
            color: "lightgray"
            border.color: "black"
            border.width: 2
            Column{
                anchors.top: parent.top
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.topMargin: 10  * theme.scaleHeight
                width: children.width
                height: children.height
                spacing: 20 * theme.scaleHeight
                Comp.SpinBoxCustomized {
                    id: tankVol
                    from: 0
                    to: 10000
                    editable: true
                    text: qsTr("Tank Qtty: ")
                    onValueModified: {
                        var idx = currentProductIndex;
                        var settings = SettingsManager["rate_confProduct" + idx];
                        settings[16] = tankVol.value;
                    }
                }
                Comp.IconButtonTransparent{
                    text: qsTr("Reset Applied")
                    icon.source: prefix + "/images/tank_empty.png"
                    onClicked: RateControl.resetQuantity(currentProductIndex);
                }
                Comp.IconButtonTransparent{
                    text: qsTr("Fill Tank")
                    icon.source: prefix + "/images/tank_full.png"
                    onClicked: {
                        var idx = currentProductIndex;
                        var settings = SettingsManager["rate_confProduct" + idx];
                        settings[16] = tankVol.value;
                        tankQtty = tankVol.value;
                    }
                }
            }
            Comp.IconButtonTransparent{
                anchors.margins: 10  * theme.scaleHeight
                anchors.bottom: parent.bottom
                anchors.right: parent.right
                icon.source: prefix + "/images/Cancel64.png"
                onClicked: resetTank.visible = false
            }
        }
    }
}
