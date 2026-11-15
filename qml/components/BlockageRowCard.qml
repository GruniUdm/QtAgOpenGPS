// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Popup with details for one row: current/session values and a mini trend.
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts
import AOG

Popup {
    id: card
    property int row: -1
    property list<int> trendData
    // текущие значения ряда из списков Blockage
    readonly property bool valid: row >= 0 && row < Blockage.rowCounts.length
    readonly property int count: valid ? Blockage.rowCounts[row] : 0
    readonly property real deviation: valid ? Blockage.rowDeviations[row] : 0
    readonly property int rowState: valid ? Blockage.rowStates[row] : 0
    readonly property real sessionAvg: valid ? Blockage.rowSessionAvg[row] : 0
    readonly property real blockedSeconds: valid ? Blockage.rowBlockedSeconds[row] : 0
    readonly property int blockEvents: valid ? Blockage.rowBlockEvents[row] : 0
    property real countMin: 0
    property real countMax: 0
    property color lowColor: "Red"
    property color normColor: "Lime"
    property color highColor: "Yellow"

    modal: true
    focus: true
    width: 360 * theme.scaleWidth
    height: 330 * theme.scaleHeight
    background: Rectangle { color: "#3a3a3a"; border.color: "black"; radius: 8 }

    function open_(r) { row = r; refresh(); open() }
    function refresh() {
        trendData = Blockage.rowTrend(row)
        trend.requestPaint()
    }
    function fmt(v, dec) { return Utils.area_to_unit_string(v * 10000, dec) }
    function fmtDuration(sec) {
        sec = Math.round(sec || 0)
        var m = Math.floor(sec / 60), s = sec % 60
        return m > 0 ? m + qsTr("m") + " " + s + qsTr("s") : s + qsTr("s")
    }

    Connections {
        target: Blockage
        enabled: card.visible
        function onUpdated() { card.refresh() }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 4 * theme.scaleHeight
        Text {
            Layout.fillWidth: true
            color: "white"; font.pixelSize: 20 * theme.scaleHeight; font.bold: true
            text: qsTr("Row %1").arg(card.row + 1)
        }
        GridLayout {
            columns: 2
            columnSpacing: 12 * theme.scaleWidth
            Layout.fillWidth: true
            property int fs: 14 * theme.scaleHeight
            Text { color: "#cccccc"; font.pixelSize: parent.fs; text: qsTr("Current") }
            Text {
                color: card.rowState === 1 ? card.lowColor : (card.rowState === 2 ? card.highColor : "white")
                font.pixelSize: parent.fs; font.bold: true
                text: card.fmt(card.count, 0)
            }
            Text { color: "#cccccc"; font.pixelSize: parent.fs; text: qsTr("Deviation") }
            Text { color: "white"; font.pixelSize: parent.fs; text: Number(card.deviation).toFixed(1) + " %" }
            Text { color: "#cccccc"; font.pixelSize: parent.fs; text: qsTr("Session average") }
            Text { color: "white"; font.pixelSize: parent.fs; text: card.fmt(card.sessionAvg, 1) }
            Text { color: "#cccccc"; font.pixelSize: parent.fs; text: qsTr("Time below minimum") }
            Text { color: "white"; font.pixelSize: parent.fs; text: card.fmtDuration(card.blockedSeconds) }
            Text { color: "#cccccc"; font.pixelSize: parent.fs; text: qsTr("Blockage events") }
            Text { color: "white"; font.pixelSize: parent.fs; text: card.blockEvents }
        }
        Canvas {
            id: trend
            Layout.fillWidth: true
            Layout.fillHeight: true
            onPaint: {
                var ctx = getContext("2d")
                ctx.reset()
                ctx.fillStyle = "#2b2b2b"
                ctx.fillRect(0, 0, width, height)
                var d = card.trendData
                if (d.length < 2) return
                var ym = Math.max(card.countMax * 1.2, 1)
                for (var i = 0; i < d.length; i++) ym = Math.max(ym, d[i] * 1.1)
                function yOf(v) { return height - 2 - v / ym * (height - 4) }
                ctx.strokeStyle = card.lowColor
                ctx.setLineDash([6, 4])
                ctx.beginPath(); ctx.moveTo(0, yOf(card.countMin)); ctx.lineTo(width, yOf(card.countMin)); ctx.stroke()
                ctx.setLineDash([])
                ctx.strokeStyle = "white"
                ctx.lineWidth = 2
                ctx.beginPath()
                for (var k = 0; k < d.length; k++) {
                    var x = k / (d.length - 1) * width
                    if (k === 0) ctx.moveTo(x, yOf(d[k])); else ctx.lineTo(x, yOf(d[k]))
                }
                ctx.stroke()
            }
        }
        Text {
            color: "#aaaaaa"; font.pixelSize: 11 * theme.scaleHeight
            text: qsTr("Last 2 minutes")
        }
    }
}
