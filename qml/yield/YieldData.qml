import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts
import AOG
import ".."
import "../components" as Comp

Comp.MoveablePopup {
    id: yieldDataPopup
    height: {
        var base = 260 * theme.scaleHeight;
        if (calState === "active" || calState === "paused") {
            return base + 130 * theme.scaleHeight;
        }
        return base;
    }
    width: 240 * theme.scaleWidth
    visible: false
    modal: false
    property string calState: "idle"

    Rectangle {
        id: yieldData
        width: parent.width
        height: parent.height
        color: "#4d4d4d"

        Comp.TopLine {
            id: topLine
            onBtnCloseClicked: {
                // Закрытие не отменяет калибровку
                yieldDataPopup.visible = false
            }
            titleText: qsTr("Yield Monitor")
        }

        // ----- Верхняя строка: легенда + информация (фиксированная высота) -----
        Row {
            id: upperRow
            anchors.top: topLine.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.margins: 10 * theme.scaleHeight
            spacing: 8 * theme.scaleWidth
            height: 200 * theme.scaleHeight   // фиксированная высота

            // Левая колонка – легенда (Canvas)
            Item {
                width: 80 * theme.scaleWidth
                height: parent.height

                Canvas {
                    id: legendCanvas
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: 200 * theme.scaleHeight   // не растягивается

                    onPaint: {
                        const ctx = getContext("2d")
                        const w = width
                        const h = height
                        ctx.clearRect(0, 0, w, h)

                        const str = SettingsManager.yield_colorStops
                        if (!str) return

                        const parts = str.split(',')
                        const values = []
                        const colors = []
                        for (let i = 0; i < parts.length; ++i) {
                            const kv = parts[i].split(':')
                            if (kv.length === 2) {
                                const val = parseFloat(kv[0])
                                const argb = parseInt(kv[1])
                                if (!isNaN(val) && !isNaN(argb)) {
                                    values.push(val)
                                    colors.push(argb)
                                }
                            }
                        }

                        const cnt = colors.length
                        if (cnt === 0) return

                        const colorW = Math.max(18, Math.min(26, w * 0.38))
                        const labelX = colorW + 5
                        const fontSz = Math.max(8, Math.min(11, h / cnt / 3))
                        ctx.font = fontSz + "px sans-serif"
                        ctx.textBaseline = "middle"

                        for (let i = 0; i < cnt; ++i) {
                            const idx = cnt - 1 - i
                            const y1 = Math.floor(i / cnt * h)
                            const y2 = (i + 1 === cnt) ? h : Math.floor((i + 1) / cnt * h)
                            const blockH = y2 - y1
                            if (blockH <= 0) continue

                            const c = colors[idx]
                            const r = ((c >> 16) & 0xFF)
                            const g = ((c >> 8) & 0xFF)
                            const b = (c & 0xFF)
                            ctx.fillStyle = Qt.rgba(r / 255, g / 255, b / 255, 1)
                            ctx.fillRect(0, y1, colorW, blockH)

                            ctx.fillStyle = "white"
                            ctx.textAlign = "left"
                            const label = (i === 0)
                                ? values[idx].toFixed(0) + "+"
                                : values[idx].toFixed(0)
                            ctx.fillText(label, labelX, y1 + blockH / 2)
                        }
                    }
                }

                Connections {
                    target: SettingsManager
                    function onYield_colorStopsChanged() { legendCanvas.requestPaint() }
                }
            }

            // Правая колонка – информационные тексты и индикатор загрузки
            Item {
                width: parent.width - 80 * theme.scaleWidth - parent.spacing
                height: parent.height

                Column {
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    spacing: 8 * theme.scaleHeight

                    Text {
                        color: "white"
                        font.pointSize: 16
                        text: qsTr("Avg Y.: ") + Number(Yield.totalAreaHa > 0 ? Yield.totalYield / Yield.totalAreaHa : 0).toFixed(1) + " ц/га"
                    }
                    Text {
                        color: "white"
                        font.pointSize: 16
                        text: qsTr("Yield: ") + Number(Yield.yieldCenHa).toFixed(1) + " ц/га"
                    }
                    Text {
                        color: "white"
                        font.pointSize: 16
                        text: qsTr("Total: ") + Number(Yield.totalYield).toFixed(1) + " ц"
                    }

                    Item { height: 6 * theme.scaleHeight; width: 1 }

                    // Индикатор загрузки
                    Item {
                        width: parent.width
                        height: 28 * theme.scaleHeight

                        Rectangle {
                            anchors.fill: parent
                            radius: 4
                            border.width: 1
                            border.color: "#888"
                            color: "#3a3a3a"
                        }

                        Rectangle {
                            id: loadBar
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            anchors.left: parent.left
                            anchors.leftMargin: 2
                            width: Math.max(2, (parent.width - 4) * Math.min(1, Yield.loadDirty / 100))
                            radius: 3
                            color: Yield.loadDirty < 40 ? "#3a8a3a"
                                 : Yield.loadDirty < 70 ? "#b8a030"
                                 : "#b83030"
                        }

                        Text {
                            anchors.centerIn: parent
                            color: "white"
                            font.pointSize: 14
                            font.bold: true
                            text: qsTr("Load: ") + Number(Yield.loadDirty).toFixed(0) + "%"
                        }
                    }

                    Item { height: 6 * theme.scaleHeight; width: 1 }

                    // Кнопка калибровки
                    Item {
                        width: parent.width
                        height: 28 * theme.scaleHeight

                    // --- Состояние idle: кнопка "Start Calibration" (центрирована) ---
                    Rectangle {
                        anchors.centerIn: parent
                        width: parent.width
                        height: 36 * theme.scaleHeight
                        radius: 4
                        border.width: 1
                        border.color: "#888"
                        color: "#5a5a5a"
                        visible: calState === "idle"

                        Text {
                            anchors.centerIn: parent
                            color: "white"
                            font.pointSize: 14
                            text: qsTr("Start Calibration")
                        }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                calState = "active"
                                Yield.startCalibration()
                            }
                        }
                    }

                    }
                }
            }
        }

        // ----- Нижняя область: калибровка / кнопка / результат -----
        Item {
            id: bottomArea
            anchors.top: upperRow.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: 10 * theme.scaleHeight

            // --- Состояние active / paused: поля калибровки (занимают всю высоту) ---
            Column {
                anchors.fill: parent
                spacing: 6 * theme.scaleHeight
                visible: calState === "active" || calState === "paused"

                Text {
                    width: parent.width
                    color: "white"
                    font.pointSize: 13
                    text: qsTr("Accum: ") + Number(Yield.calibrationAccumLowTime).toFixed(2) + " s"
                }

                SpinBox {
                    id: harvestMassSpin
                    width: parent.width
                    from: 1
                    to: 50000
                    stepSize: 100
                    editable: true
                    value: Math.round(SettingsManager.yield_binCapacity)
                    textFromValue: function(v) { return v + " kg" }
                    valueFromText: function(t) { return parseInt(t) }
                }

                Row {
                    width: parent.width
                    spacing: 6 * theme.scaleWidth

                    Rectangle {
                        width: (parent.width - 12 * theme.scaleWidth) / 3
                        height: 32 * theme.scaleHeight
                        radius: 4
                        color: calState === "paused" ? "#3d5b6b" : "#5b5b3d"
                        border.width: 1
                        border.color: "#888"

                        Text {
                            anchors.centerIn: parent
                            color: "white"
                            font.pointSize: 13
                            text: calState === "paused" ? qsTr("Resume") : qsTr("Pause")
                        }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                if (calState === "paused") {
                                    Yield.resumeCalibration()
                                    calState = "active"
                                } else {
                                    Yield.pauseCalibration()
                                    calState = "paused"
                                }
                            }
                        }
                    }

                    Rectangle {
                        width: (parent.width - 12 * theme.scaleWidth) / 3
                        height: 32 * theme.scaleHeight
                        radius: 4
                        color: "#3d6b3d"
                        border.width: 1
                        border.color: "#888"

                        Text {
                            anchors.centerIn: parent
                            color: "white"
                            font.pointSize: 13
                            text: qsTr("Save")
                        }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                var mass = parseInt(harvestMassSpin.contentItem.text)
                                if (isNaN(mass) || mass <= 0)
                                    mass = harvestMassSpin.value
                                Yield.finishCalibration(mass)
                                calState = "done"
                            }
                        }
                    }

                    Rectangle {
                        width: (parent.width - 12 * theme.scaleWidth) / 3
                        height: 32 * theme.scaleHeight
                        radius: 4
                        color: "#6b3d3d"
                        border.width: 1
                        border.color: "#888"

                        Text {
                            anchors.centerIn: parent
                            color: "white"
                            font.pointSize: 13
                            text: qsTr("Cancel")
                        }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                Yield.cancelCalibration()
                                calState = "idle"
                            }
                        }
                    }
                }
            }

            // --- Состояние done: результат калибровки (центрирован) ---
            Rectangle {
                anchors.centerIn: parent
                width: parent.width
                height: 70 * theme.scaleHeight
                radius: 4
                color: "#2d5d2d"
                border.width: 1
                border.color: "#888"
                visible: calState === "done"

                Column {
                    anchors.centerIn: parent
                    spacing: 4

                    Text {
                        color: "#8f8"
                        font.pointSize: 14
                        text: qsTr("Sensor: ") + Number(Yield.activeSensorFactor()).toFixed(0)
                    }

                    Text {
                        color: "#8f8"
                        font.pointSize: 14
                        text: qsTr("Test wt: ") + Number(Yield.activeTestWeight()).toFixed(0) + " g/l"
                    }
                }

                Timer {
                    interval: 3000
                    running: calState === "done"
                    onTriggered: calState = "idle"
                }
            }
        }
    }
}
