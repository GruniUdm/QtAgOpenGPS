// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
// Docked (right half) copy of RateData popup content.
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts
import AOG
import ".."
import "../components" as Comp

Item {
    id: rateDock

    property var rcModel: RateControl.rcModel

    // Крутилки
    property real rowHeight:   40 * theme.scaleHeight
    property real gaugeWidth: 110 * theme.scaleWidth
    property int  labelFont:   Math.round(16 * theme.scaleHeight)
    property int  valueFont:   Math.round(18 * theme.scaleHeight)
    property int  nameFont:    Math.round(20 * theme.scaleHeight)

    // ── Антидребезг кнопок +/− ──────────────────────────────────
    Timer { id: debounce1; interval: 150; running: false }
    Timer { id: debounce2; interval: 150; running: false }

    // ── Данные продукта 1 ────────────────────────────────────────
    property double p1SmoothRate: 0
    property double p1ActualRate: 0
    property double p1Quantity: 0
    property double p1SetRate: 0
    property double p1PWM: 0
    property double p1ActualPWM: 0
    property string p1Name: ""
    property bool   p1Active: false
    property double p1Tank: 0
    property double p1Flow: 0

    // ── Данные продукта 2 ────────────────────────────────────────
    property double p2SmoothRate: 0
    property double p2ActualRate: 0
    property double p2Quantity: 0
    property double p2SetRate: 0
    property double p2PWM: 0
    property double p2ActualPWM: 0
    property string p2Name: ""
    property bool   p2Active: false
    property double p2Tank: 0
    property double p2Flow: 0

    property int dialogProductIndex: 0

    function rateUnits(idx) {
        var s = SettingsManager["rate_confProduct" + idx];
        var u = (s && s.length > 17) ? s[17] : 0;
        var c = (s && s.length > 13) ? s[13] : 0;
        var qabbr = ["л", "гал", "кг", "г", "lb", "об"];
        var cabbr = ["акр", "га", "мин", "ч"];
        return qabbr[u] + "/" + cabbr[c];
    }

    // Единица расхода — количество в минуту (л/мин, кг/мин и т.п.)
    function flowUnit(idx) {
        return RateControl.quantityUnitAbbr(idx) + "/мин";
    }

    function getProductName(idx) {
        if (!rcModel || idx < 0 || idx >= rcModel.count)
            return qsTr("Product %1").arg(idx + 1);
        var d = rcModel.get(idx);
        var n = (d && d.productName) ? String(d.productName).trim() : "";
        return n.length > 0 ? n : qsTr("Product %1").arg(idx + 1);
    }

    function readProduct(idx) {
        var d = (rcModel && idx < rcModel.count) ? rcModel.get(idx) : null;
        var s = SettingsManager["rate_confProduct" + idx];
        return {
            smoothRate: d ? (d.productSmoothRate || 0) : 0,
            actualRate: d ? (d.productActualRate || 0) : 0,
            quantity:   d ? (d.productQuantity   || 0) : 0,
            setRate:    d ? (d.productSetRate    || 0) : 0,
            pwm:        d ? (d.productPWM        || 0) : 0,
            actualPWM:  d ? (d.productActualPWM  || 0) : 0,
            name:       getProductName(idx),
            active:     d ? !!d.productIsActive : false,
            tank:       s ? (s[16] || 0) : 0,
            flow:       d ? (d.productAppliedUPM || 0) : 0
        };
    }

    function updateAllData() {
        if (!rcModel) return;
        var a = readProduct(0);
        p1SmoothRate = a.smoothRate; p1ActualRate = a.actualRate;
        p1Quantity = a.quantity; p1SetRate = a.setRate;
        p1PWM = a.pwm; p1ActualPWM = a.actualPWM;
        p1Name = a.name; p1Active = a.active; p1Tank = a.tank;
        p1Flow = a.flow;

        var b = readProduct(1);
        p2SmoothRate = b.smoothRate; p2ActualRate = b.actualRate;
        p2Quantity = b.quantity; p2SetRate = b.setRate;
        p2PWM = b.pwm; p2ActualPWM = b.actualPWM;
        p2Name = b.name; p2Active = b.active; p2Tank = b.tank;
        p2Flow = b.flow;
    }

    Connections {
        target: rcModel
        enabled: rateDock.visible
        function onDataChanged(topLeft, bottomRight, roles) { updateAllData(); }
        function onCountChanged() { updateAllData(); }
    }

    onVisibleChanged: if (visible) updateAllData()
    Component.onCompleted: updateAllData()

    // ══════════════════════════════════════════════════════════════
    //  ВЕРХНЯЯ ПОЛОВИНА — ПРОДУКТ 1
    // ══════════════════════════════════════════════════════════════
    Rectangle {
        id: rcData1
        anchors.top:    parent.top
        anchors.left:   parent.left
        anchors.right:  parent.right
        anchors.bottom: parent.verticalCenter
        color: "#4d4d4d"

        // ── 1) Gauge как ФОН (позади сетки) ────────────────────────
        Rectangle {
            id: gauge1
            anchors.top:    parent.top
            anchors.bottom: parent.bottom
            anchors.right:  parent.right
            anchors.margins: 4 * theme.scaleWidth
            anchors.rightMargin: 80 * theme.scaleWidth
            width: rateDock.gaugeWidth
            color: "#2b2b2b"
            border.color: "black"
            border.width: 1
            radius: 4
            clip: true

            // Зелёная заливка уровня
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: parent.height * Math.max(0, Math.min(1,
                    (p1Tank > 0 ? (p1Tank - p1Quantity) / p1Tank : 0)))
                color: "#4caf50"
                opacity: 0.55
            }
        }

        // ── 2) Сетка поверх gauge ──────────────────────────────────
        GridLayout {
            id: grid1
            anchors.fill: parent
            anchors.margins: 4 * theme.scaleWidth
            anchors.rightMargin: 80 * theme.scaleWidth
            columns: 3
            rows: 7
            rowSpacing: 3 * theme.scaleHeight
            columnSpacing: 4 * theme.scaleWidth

            // ── Row 0: имя продукта (cols 0-1) + spacer (col 2)
            Rectangle {
                Layout.row: 0; Layout.column: 0; Layout.columnSpan: 2
                Layout.fillWidth: true
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: "transparent"
                Text {
                    anchors.fill: parent
                    text: rateDock.p1Name
                    font.pixelSize: rateDock.nameFont
                    font.bold: true
                    color: p1Active ? "#7fff7f" : "white"
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                }
            }
            Item {
                Layout.row: 0; Layout.column: 2
                Layout.preferredWidth: rateDock.gaugeWidth
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
            }

            // ── Row 1: Target (col 0) | значение (col 1) | Applied label (col 2)
            Rectangle {
                Layout.row: 1; Layout.column: 0
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: "transparent"
                Text {
                    anchors.fill: parent
                    anchors.leftMargin: 4 * theme.scaleWidth
                    anchors.rightMargin: 4 * theme.scaleWidth
                    text: RateControl.manualMode
                          ? qsTr("Man PWM")
                          : qsTr("Target (%1)").arg(rateUnits(0))
                    font.pixelSize: rateDock.labelFont
                    color: aogInterface.backgroundColor
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                }
            }
            Rectangle {
                Layout.row: 1; Layout.column: 1
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: aogInterface.backgroundColor
                border.color: "black"; radius: 8
                Text {
                    anchors.fill: parent
                    text: RateControl.manualMode ? Math.round(p1PWM) : Math.round(p1SetRate)
                    font.pixelSize: rateDock.valueFont
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
            Text {
                Layout.row: 1; Layout.column: 2
                Layout.preferredWidth: rateDock.gaugeWidth
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                text: qsTr("Applied")
                color: "white"
                font.pixelSize: rateDock.labelFont
                font.bold: true
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }

            // ── Row 2: Moment (col 0) | значение (col 1) | Applied value (col 2)
            Rectangle {
                Layout.row: 2; Layout.column: 0
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: "transparent"
                Text {
                    anchors.fill: parent
                    anchors.leftMargin: 4 * theme.scaleWidth
                    anchors.rightMargin: 4 * theme.scaleWidth
                    text: qsTr("Moment (%1)").arg(rateUnits(0))
                    font.pixelSize: rateDock.labelFont
                    color: aogInterface.backgroundColor
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                }
            }
            Rectangle {
                Layout.row: 2; Layout.column: 1
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: aogInterface.backgroundColor
                border.color: "black"; radius: 8
                Text {
                    anchors.fill: parent
                    text: Math.round(p1SmoothRate)
                    font.pixelSize: rateDock.valueFont
                    color: "black"
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
            Rectangle {
                Layout.row: 2; Layout.column: 2
                Layout.preferredWidth: rateDock.gaugeWidth
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: Qt.rgba(1, 1, 1, 0.82)
                border.color: "black"
                radius: 6
                Text {
                    anchors.fill: parent
                    text: Math.round(p1Quantity)
                    font.pixelSize: rateDock.valueFont
                    color: "black"
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                MouseArea {
                    anchors.fill: parent
                    onClicked: RateControl.resetQuantity(0)
                    onPressAndHold: {
                        rateDock.dialogProductIndex = 0;
                        tankVol.value = rateDock.p1Tank;
                        resetTank.visible = true;
                    }
                }
            }

            // ── Row 3: Actual (col 0) | значение (col 1) | Left label (col 2)
            Rectangle {
                Layout.row: 3; Layout.column: 0
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: "transparent"
                Text {
                    anchors.fill: parent
                    anchors.leftMargin: 4 * theme.scaleWidth
                    anchors.rightMargin: 4 * theme.scaleWidth
                    text: qsTr("Actual (%1)").arg(rateUnits(0))
                    font.pixelSize: rateDock.labelFont
                    color: aogInterface.backgroundColor
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                }
            }
            Rectangle {
                Layout.row: 3; Layout.column: 1
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: aogInterface.backgroundColor
                border.color: "black"; radius: 8
                Text {
                    anchors.fill: parent
                    text: Math.round(p1ActualRate)
                    font.pixelSize: rateDock.valueFont
                    color: "black"
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
            Text {
                Layout.row: 3; Layout.column: 2
                Layout.preferredWidth: rateDock.gaugeWidth
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                text: qsTr("Left")
                color: "white"
                font.pixelSize: rateDock.labelFont
                font.bold: true
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }

            // ── Row 4: PWM (col 0) | значение (col 1) | Left value (col 2)
            Rectangle {
                Layout.row: 4; Layout.column: 0
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: "transparent"
                Text {
                    anchors.fill: parent
                    anchors.leftMargin: 4 * theme.scaleWidth
                    anchors.rightMargin: 4 * theme.scaleWidth
                    text: qsTr("PWM")
                    font.pixelSize: rateDock.labelFont
                    color: aogInterface.backgroundColor
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                }
            }
            Rectangle {
                Layout.row: 4; Layout.column: 1
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: aogInterface.backgroundColor
                border.color: "black"; radius: 8
                Text {
                    anchors.fill: parent
                    text: Math.round(p1ActualPWM)
                    font.pixelSize: rateDock.valueFont
                    color: "black"
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
            Rectangle {
                Layout.row: 4; Layout.column: 2
                Layout.preferredWidth: rateDock.gaugeWidth
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: Qt.rgba(1, 1, 1, 0.82)
                border.color: "black"
                radius: 6
                Text {
                    anchors.fill: parent
                    text: Math.round(p1Tank - p1Quantity)
                    font.pixelSize: rateDock.valueFont
                    color: "black"
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                MouseArea {
                    anchors.fill: parent
                    onPressAndHold: {
                        rateDock.dialogProductIndex = 0;
                        tankVol.value = rateDock.p1Tank;
                        resetTank.visible = true;
                    }
                }
            }

            // ── Row 6: Auto/Man (col 0) | [−][+] (col 1) | spacer (col 2)
            Rectangle {
                id: automan1
                Layout.row: 6; Layout.column: 0
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: RateControl.manualMode ? "green" : aogInterface.backgroundColor
                border.color: "black"; radius: 8
                Text {
                    anchors.fill: parent
                    text: RateControl.manualMode ? qsTr("Man")
                        : (MainWindowState.autoBtnState == SectionState.Auto
                           || MainWindowState.manualBtnState == SectionState.On)
                            ? qsTr("Auto") : qsTr("Off")
                    font.pixelSize: rateDock.valueFont
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                MouseArea {
                    anchors.fill: parent
                    onClicked: RateControl.manualMode = !RateControl.manualMode
                }
            }
            RowLayout {
                Layout.row: 6; Layout.column: 1
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                spacing: 4 * theme.scaleWidth

                Item {
                    Layout.fillWidth: true; Layout.preferredWidth: 1
                    Layout.fillHeight: true
                    Comp.IconButtonColor {
                        anchors.fill: parent
                        icon.source: prefix + "/images/ratec-down.png"
                        enabled: p1Active
                        onClicked: {
                            if (debounce1.running) return;
                            debounce1.start();
                            if (RateControl.manualMode) RateControl.rate_bump(false, 0);
                            else RateControl.decreaseSetRate(0, 10);
                        }
                    }
                }
                Item {
                    Layout.fillWidth: true; Layout.preferredWidth: 1
                    Layout.fillHeight: true
                    Comp.IconButtonColor {
                        anchors.fill: parent
                        icon.source: prefix + "/images/ratec-up.png"
                        enabled: p1Active
                        onClicked: {
                            if (debounce1.running) return;
                            debounce1.start();
                            if (RateControl.manualMode) RateControl.rate_bump(true, 0);
                            else RateControl.increaseSetRate(0, 10);
                        }
                    }
                }
            }
            Item {
                Layout.row: 6; Layout.column: 2
                Layout.preferredWidth: rateDock.gaugeWidth
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                Text {
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.topMargin: 2 * theme.scaleHeight
                    text: p1Tank > 0
                          ? Math.round(100 * Math.max(0, Math.min(1,
                                (p1Tank - p1Quantity) / p1Tank))) + "%"
                          : "—"
                    color: "white"
                    font.pixelSize: rateDock.valueFont
                    font.bold: true
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }

            // ── Row 5: Расход (col 0) | значение (col 1) | spacer (col 2)
            Rectangle {
                Layout.row: 5; Layout.column: 0
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: "transparent"
                Text {
                    anchors.fill: parent
                    anchors.leftMargin: 4 * theme.scaleWidth
                    anchors.rightMargin: 4 * theme.scaleWidth
                    text: qsTr("Flow (%1)").arg(rateDock.flowUnit(0))
                    font.pixelSize: rateDock.labelFont
                    color: aogInterface.backgroundColor
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                }
            }
            Rectangle {
                Layout.row: 5; Layout.column: 1
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: aogInterface.backgroundColor
                border.color: "black"; radius: 8
                Text {
                    anchors.fill: parent
                    text: Math.round(p1Flow)
                    font.pixelSize: rateDock.valueFont
                    color: "black"
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
            Item {
                Layout.row: 5; Layout.column: 2
                Layout.preferredWidth: rateDock.gaugeWidth
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
            }
        }
    }

    // ══════════════════════════════════════════════════════════════
    //  НИЖНЯЯ ПОЛОВИНА — ПРОДУКТ 2
    // ══════════════════════════════════════════════════════════════
    Rectangle {
        id: rcData2
        anchors.top:    parent.verticalCenter
        anchors.left:   parent.left
        anchors.right:  parent.right
        anchors.bottom: parent.bottom
        color: "#4d4d4d"

        // Gauge — фон
        Rectangle {
            id: gauge2
            anchors.top:    parent.top
            anchors.bottom: parent.bottom
            anchors.right:  parent.right
            anchors.margins: 4 * theme.scaleWidth
            anchors.rightMargin: 80 * theme.scaleWidth
            width: rateDock.gaugeWidth
            color: "#2b2b2b"
            border.color: "black"
            border.width: 1
            radius: 4
            clip: true

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: parent.height * Math.max(0, Math.min(1,
                    (p2Tank > 0 ? (p2Tank - p2Quantity) / p2Tank : 0)))
                color: "#4caf50"
                opacity: 0.55
            }
        }

        // Сетка поверх
        GridLayout {
            id: grid2
            anchors.fill: parent
            anchors.rightMargin: 80 * theme.scaleWidth
            anchors.margins: 4 * theme.scaleWidth
            columns: 3
            rows: 7
            rowSpacing: 3 * theme.scaleHeight
            columnSpacing: 4 * theme.scaleWidth

            Rectangle {
                Layout.row: 0; Layout.column: 0; Layout.columnSpan: 2
                Layout.fillWidth: true
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: "transparent"
                Text {
                    anchors.fill: parent
                    text: rateDock.p2Name
                    font.pixelSize: rateDock.nameFont
                    font.bold: true
                    color: p2Active ? "#7fff7f" : "white"
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                }
            }
            Item {
                Layout.row: 0; Layout.column: 2
                Layout.preferredWidth: rateDock.gaugeWidth
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
            }

            // Row 1: Target | знач | Applied label
            Rectangle {
                Layout.row: 1; Layout.column: 0
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: "transparent"
                Text {
                    anchors.fill: parent
                    anchors.leftMargin: 4 * theme.scaleWidth
                    anchors.rightMargin: 4 * theme.scaleWidth
                    text: RateControl.manualMode
                          ? qsTr("Man PWM")
                          : qsTr("Target (%1)").arg(rateUnits(1))
                    font.pixelSize: rateDock.labelFont
                    color: aogInterface.backgroundColor
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                }
            }
            Rectangle {
                Layout.row: 1; Layout.column: 1
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: aogInterface.backgroundColor
                border.color: "black"; radius: 8
                Text {
                    anchors.fill: parent
                    text: RateControl.manualMode ? Math.round(p2PWM) : Math.round(p2SetRate)
                    font.pixelSize: rateDock.valueFont
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
            Text {
                Layout.row: 1; Layout.column: 2
                Layout.preferredWidth: rateDock.gaugeWidth
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                text: qsTr("Applied")
                color: "white"
                font.pixelSize: rateDock.labelFont
                font.bold: true
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }

            // Row 2: Moment | знач | Applied value
            Rectangle {
                Layout.row: 2; Layout.column: 0
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: "transparent"
                Text {
                    anchors.fill: parent
                    anchors.leftMargin: 4 * theme.scaleWidth
                    anchors.rightMargin: 4 * theme.scaleWidth
                    text: qsTr("Moment (%1)").arg(rateUnits(1))
                    font.pixelSize: rateDock.labelFont
                    color: aogInterface.backgroundColor
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                }
            }
            Rectangle {
                Layout.row: 2; Layout.column: 1
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: aogInterface.backgroundColor
                border.color: "black"; radius: 8
                Text {
                    anchors.fill: parent
                    text: Math.round(p2SmoothRate)
                    font.pixelSize: rateDock.valueFont
                    color: "black"
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
            Rectangle {
                Layout.row: 2; Layout.column: 2
                Layout.preferredWidth: rateDock.gaugeWidth
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: Qt.rgba(1, 1, 1, 0.82)
                border.color: "black"
                radius: 6
                Text {
                    anchors.fill: parent
                    text: Math.round(p2Quantity)
                    font.pixelSize: rateDock.valueFont
                    color: "black"
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                MouseArea {
                    anchors.fill: parent
                    onClicked: RateControl.resetQuantity(1)
                    onPressAndHold: {
                        rateDock.dialogProductIndex = 1;
                        tankVol.value = rateDock.p2Tank;
                        resetTank.visible = true;
                    }
                }
            }

            // Row 3: Actual | знач | Left label
            Rectangle {
                Layout.row: 3; Layout.column: 0
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: "transparent"
                Text {
                    anchors.fill: parent
                    anchors.leftMargin: 4 * theme.scaleWidth
                    anchors.rightMargin: 4 * theme.scaleWidth
                    text: qsTr("Actual (%1)").arg(rateUnits(1))
                    font.pixelSize: rateDock.labelFont
                    color: aogInterface.backgroundColor
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                }
            }
            Rectangle {
                Layout.row: 3; Layout.column: 1
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: aogInterface.backgroundColor
                border.color: "black"; radius: 8
                Text {
                    anchors.fill: parent
                    text: Math.round(p2ActualRate)
                    font.pixelSize: rateDock.valueFont
                    color: "black"
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
            Text {
                Layout.row: 3; Layout.column: 2
                Layout.preferredWidth: rateDock.gaugeWidth
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                text: qsTr("Left")
                color: "white"
                font.pixelSize: rateDock.labelFont
                font.bold: true
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }

            // Row 4: PWM | знач | Left value
            Rectangle {
                Layout.row: 4; Layout.column: 0
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: "transparent"
                Text {
                    anchors.fill: parent
                    anchors.leftMargin: 4 * theme.scaleWidth
                    anchors.rightMargin: 4 * theme.scaleWidth
                    text: qsTr("PWM")
                    font.pixelSize: rateDock.labelFont
                    color: aogInterface.backgroundColor
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                }
            }
            Rectangle {
                Layout.row: 4; Layout.column: 1
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: aogInterface.backgroundColor
                border.color: "black"; radius: 8
                Text {
                    anchors.fill: parent
                    text: Math.round(p2ActualPWM)
                    font.pixelSize: rateDock.valueFont
                    color: "black"
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
            Rectangle {
                Layout.row: 4; Layout.column: 2
                Layout.preferredWidth: rateDock.gaugeWidth
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: Qt.rgba(1, 1, 1, 0.82)
                border.color: "black"
                radius: 6
                Text {
                    anchors.fill: parent
                    text: Math.round(p2Tank - p2Quantity)
                    font.pixelSize: rateDock.valueFont
                    color: "black"
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                MouseArea {
                    anchors.fill: parent
                    onPressAndHold: {
                        rateDock.dialogProductIndex = 1;
                        tankVol.value = rateDock.p2Tank;
                        resetTank.visible = true;
                    }
                }
            }

            // Row 5: Auto/Man | [−][+] | spacer
            Rectangle {
                id: automan2
                Layout.row: 6; Layout.column: 0
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: RateControl.manualMode ? "green" : aogInterface.backgroundColor
                border.color: "black"; radius: 8
                Text {
                    anchors.fill: parent
                    text: RateControl.manualMode ? qsTr("Man")
                        : (MainWindowState.autoBtnState == SectionState.Auto
                           || MainWindowState.manualBtnState == SectionState.On)
                            ? qsTr("Auto") : qsTr("Off")
                    font.pixelSize: rateDock.valueFont
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                MouseArea {
                    anchors.fill: parent
                    onClicked: RateControl.manualMode = !RateControl.manualMode
                }
            }
            RowLayout {
                Layout.row: 6; Layout.column: 1
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                spacing: 4 * theme.scaleWidth

                Item {
                    Layout.fillWidth: true; Layout.preferredWidth: 1
                    Layout.fillHeight: true
                    Comp.IconButtonColor {
                        anchors.fill: parent
                        icon.source: prefix + "/images/ratec-down.png"
                        enabled: p2Active
                        onClicked: {
                            if (debounce2.running) return;
                            debounce2.start();
                            if (RateControl.manualMode) RateControl.rate_bump(false, 1);
                            else RateControl.decreaseSetRate(1, 10);
                        }
                    }
                }
                Item {
                    Layout.fillWidth: true; Layout.preferredWidth: 1
                    Layout.fillHeight: true
                    Comp.IconButtonColor {
                        anchors.fill: parent
                        icon.source: prefix + "/images/ratec-up.png"
                        enabled: p2Active
                        onClicked: {
                            if (debounce2.running) return;
                            debounce2.start();
                            if (RateControl.manualMode) RateControl.rate_bump(true, 1);
                            else RateControl.increaseSetRate(1, 10);
                        }
                    }
                }
            }
            Item {
                Layout.row: 6; Layout.column: 2
                Layout.preferredWidth: rateDock.gaugeWidth
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight

                Text {
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.topMargin: 2 * theme.scaleHeight
                    text: p2Tank > 0
                          ? Math.round(100 * Math.max(0, Math.min(1,
                                (p2Tank - p2Quantity) / p2Tank))) + "%"
                          : "—"
                    color: "white"
                    font.pixelSize: rateDock.valueFont
                    font.bold: true
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }

            // ── Row 5: Расход (col 0) | значение (col 1) | spacer (col 2)
            Rectangle {
                Layout.row: 5; Layout.column: 0
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: "transparent"
                Text {
                    anchors.fill: parent
                    anchors.leftMargin: 4 * theme.scaleWidth
                    anchors.rightMargin: 4 * theme.scaleWidth
                    text: qsTr("Flow (%1)").arg(rateDock.flowUnit(1))
                    font.pixelSize: rateDock.labelFont
                    color: aogInterface.backgroundColor
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                }
            }
            Rectangle {
                Layout.row: 5; Layout.column: 1
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
                color: aogInterface.backgroundColor
                border.color: "black"; radius: 8
                Text {
                    anchors.fill: parent
                    text: Math.round(p2Flow)
                    font.pixelSize: rateDock.valueFont
                    color: "black"
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
            Item {
                Layout.row: 5; Layout.column: 2
                Layout.preferredWidth: rateDock.gaugeWidth
                Layout.preferredHeight: rateDock.rowHeight
                Layout.maximumHeight:   rateDock.rowHeight
            }
        }
    }

    // ── Диалог сброса бака ────────────────────────────────────────
    Dialog {
        id: resetTank
        height: 350 * theme.scaleHeight
        width:  350 * theme.scaleWidth
        visible: false
        anchors.centerIn: parent
        modal: true

        Comp.TopLine {
            id: resetTopLine
            titleText: qsTr("Reset Qtty")
            onBtnCloseClicked: resetTank.visible = false
        }

        Rectangle {
            id: resetMain
            anchors.bottom: parent.bottom
            anchors.left:   parent.left
            anchors.right:  parent.right
            anchors.top:    resetTopLine.bottom
            color: "lightgray"
            border.color: "black"
            border.width: 2

            Column {
                anchors.top: parent.top
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.topMargin: 10 * theme.scaleHeight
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
                        var s = SettingsManager["rate_confProduct" + rateDock.dialogProductIndex];
                        s[16] = tankVol.value;
                        updateAllData();
                    }
                }
                Comp.IconButtonTransparent {
                    text: qsTr("Reset Applied")
                    icon.source: prefix + "/images/tank_empty.png"
                    onClicked: RateControl.resetQuantity(rateDock.dialogProductIndex)
                }
                Comp.IconButtonTransparent {
                    text: qsTr("Fill Tank")
                    icon.source: prefix + "/images/tank_full.png"
                    onClicked: {
                        var s = SettingsManager["rate_confProduct" + rateDock.dialogProductIndex];
                        s[16] = tankVol.value;
                        updateAllData();
                    }
                }
            }
            Comp.IconButtonTransparent {
                anchors.margins: 10 * theme.scaleHeight
                anchors.bottom: parent.bottom
                anchors.right:  parent.right
                icon.source: prefix + "/images/Cancel64.png"
                onClicked: resetTank.visible = false
            }
        }
    }
}
