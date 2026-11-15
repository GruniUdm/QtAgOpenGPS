import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts
import QtQuick.Dialogs
import AOG
import ".."
import "../components"

Rectangle {
    id: colorEditor
    anchors.fill: parent
    color: aogInterface.backgroundColor
    visible: false

    property var stopModel: ListModel {}
    property bool isDirty: false

    function parseStops(str) {
        stopModel.clear()
        if (!str || str.length === 0) return
        const parts = str.split(',')
        for (let i = 0; i < parts.length; ++i) {
            const kv = parts[i].split(':')
            if (kv.length === 2) {
                const val = parseFloat(kv[0])
                const argb = parseInt(kv[1])
                if (!isNaN(val) && !isNaN(argb))
                    stopModel.append({ value: val, color: argb })
            }
        }
    }

    function serialize() {
        let parts = []
        for (let i = 0; i < stopModel.count; ++i) {
            const item = stopModel.get(i)
            parts.push(item.value.toFixed(1) + ':' + item.color)
        }
        return parts.join(',')
    }

    function openEditor() {
        parseStops(SettingsManager.yield_colorStops)
        isDirty = false
        visible = true
    }

    TopLine {
        id: topLine
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        titleText: qsTr("Yield Color Stops")
        onBtnCloseClicked: {
            if (isDirty)
                parseStops(SettingsManager.yield_colorStops)
            colorEditor.visible = false
        }
    }

    ColumnLayout {
        anchors.top: topLine.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 10

        Rectangle {
            id: gradientBar
            Layout.fillWidth: true
            Layout.preferredHeight: 40 * theme.scaleHeight
            radius: 5
            border.width: 1
            border.color: "gray"

            Canvas {
                id: gradCanvas
                anchors.fill: parent
                onPaint: {
                    const ctx = getContext("2d")
                    const w = width
                    const h = height
                    ctx.clearRect(0, 0, w, h)

                    const cnt = stopModel.count
                    if (cnt < 2) {
                        if (cnt === 1) {
                            const c = Qt.rgba(
                                ((stopModel.get(0).color >> 16) & 0xFF) / 255,
                                ((stopModel.get(0).color >> 8) & 0xFF) / 255,
                                (stopModel.get(0).color & 0xFF) / 255, 1)
                            ctx.fillStyle = c
                            ctx.fillRect(0, 0, w, h)
                        } else {
                            ctx.fillStyle = "#333"
                            ctx.fillRect(0, 0, w, h)
                            ctx.fillStyle = "#666"
                            ctx.font = "14px sans-serif"
                            ctx.textAlign = "center"
                            ctx.fillText(qsTr("No color stops"), w / 2, h / 2 + 5)
                        }
                        return
                    }

                    for (let x = 0; x < w; ++x) {
                        const seg = Math.floor(x / w * cnt)
                        const idx = Math.min(seg, cnt - 1)
                        const stop = stopModel.get(idx)
                        const c = stop.color
                        const r = ((c >> 16) & 0xFF)
                        const g = ((c >> 8) & 0xFF)
                        const b = (c & 0xFF)

                        ctx.fillStyle = Qt.rgba(r / 255, g / 255, b / 255, 1)
                        ctx.fillRect(x, 0, 1, h)
                    }
                }
            }

            Connections {
                target: stopModel
                function onRowsInserted() { gradCanvas.requestPaint() }
                function onRowsRemoved() { gradCanvas.requestPaint() }
                function onDataChanged() { gradCanvas.requestPaint() }
                function onModelReset() { gradCanvas.requestPaint() }
            }
        }

        Frame {
            Layout.fillWidth: true
            Layout.fillHeight: true
            padding: 5

            ListView {
                id: listView
                anchors.fill: parent
                model: stopModel
                clip: true
                spacing: 5

                delegate: Rectangle {
                    id: delRow
                    width: listView.width
                    height: 40 * theme.scaleHeight
                    color: "transparent"

                    required property var model
                    required property int index

                    RowLayout {
                        anchors.fill: parent
                        spacing: 8

                        Rectangle {
                            Layout.preferredWidth: 36 * theme.scaleWidth
                            Layout.preferredHeight: 30 * theme.scaleHeight
                            radius: 4
                            border.width: 1
                            border.color: "gray"

                            color: Qt.rgba(
                                ((model.color >> 16) & 0xFF) / 255,
                                ((model.color >> 8) & 0xFF) / 255,
                                (model.color & 0xFF) / 255, 1)

                            MouseArea {
                                anchors.fill: parent
                                onClicked: {
                                    colorDialog.targetIndex = index
                                    colorDialog.selectedColor = parent.color
                                    colorDialog.open()
                                }
                            }
                        }

                        Text {
                            color: "white"
                            text: qsTr("Yield:")
                        }

                        SpinBoxOneDecimal {
                            id: valSpin
                            from: 0
                            to: 10000
                            stepSize: 1
                            boundValue: model.value
                            onValueModified: {
                                model.value = value
                                isDirty = true
                            }
                        }

                        Item { Layout.fillWidth: true }

                        IconButtonTransparent {
                            implicitWidth: 36 * theme.scaleWidth
                            implicitHeight: 36 * theme.scaleHeight
                            icon.source: prefix + "/images/Cancel64.png"
                            visible: stopModel.count > 1
                            onClicked: {
                                stopModel.remove(index)
                                isDirty = true
                            }
                        }
                    }
                }
            }
        }

        IconButtonTransparent {
            id: addBtn
            Layout.alignment: Qt.AlignHCenter
            implicitWidth: 160 * theme.scaleWidth
            implicitHeight: 40 * theme.scaleHeight
            icon.source: prefix + "/images/AddNew.png"
            text: qsTr("Add Stop")
            onClicked: {
                const last = stopModel.count > 0 ? stopModel.get(stopModel.count - 1) : null
                const newVal = last ? last.value + 10 : 10
                const argb = last ? last.color : -65536
                stopModel.append({ value: newVal, color: argb })
                isDirty = true
            }
        }

        RowLayout {
            Layout.alignment: Qt.AlignRight
            Layout.fillWidth: true
            spacing: 10

            IconButtonTransparent {
                icon.source: prefix + "/images/Cancel64.png"
                onClicked: {
                    parseStops(SettingsManager.yield_colorStops)
                    isDirty = false
                    colorEditor.visible = false
                }
            }

            IconButtonTransparent {
                icon.source: prefix + "/images/OK64.png"
                onClicked: {
                    SettingsManager.yield_colorStops = serialize()
                    aog.settingsSave()
                    isDirty = false
                    colorEditor.visible = false
                }
            }
        }
    }

    ColorDialog {
        id: colorDialog
        property int targetIndex: -1
        onAccepted: {
            if (targetIndex >= 0 && targetIndex < stopModel.count) {
                const c = selectedColor
                const argb = (Math.round(c.a * 255) << 24)
                           | (Math.round(c.r * 255) << 16)
                           | (Math.round(c.g * 255) << 8)
                           | Math.round(c.b * 255)
                stopModel.setProperty(targetIndex, "color", argb)
                isDirty = true
            }
        }
    }
}
