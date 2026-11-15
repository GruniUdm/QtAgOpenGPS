// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Bar chart of seed count per row with min/max/avg lines.
// counts/states: Blockage.rowCounts/rowStates; tap on a bar emits rowClicked(index).
import QtQuick

Canvas {
    id: chart
    property list<int> counts
    property list<int> states
    property real countMin: 0
    property real countMax: 0
    property real avg: 0
    property int maxIndex: -1
    property int minIndex1: -1
    property int minIndex2: -1
    property color lowColor: "Red"
    property color normColor: "Lime"
    property color highColor: "Yellow"
    property int selectedRow: -1

    signal rowClicked(int row)

    readonly property real leftPad: 40 * theme.scaleWidth
    readonly property real bottomPad: 18 * theme.scaleHeight
    readonly property real topPad: 6 * theme.scaleHeight

    implicitHeight: 200 * theme.scaleHeight
    renderTarget: Canvas.FramebufferObject

    onCountsChanged: requestPaint()
    onSelectedRowChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()

    function yMax() {
        var m = Math.max(countMax * 1.2, avg * 1.5, 1)
        for (var i = 0; i < counts.length; i++)
            m = Math.max(m, counts[i] * 1.1)
        return m
    }

    function stateColor(st) {
        return st === 1 ? lowColor : (st === 2 ? highColor : normColor)
    }

    onPaint: {
        var ctx = getContext("2d")
        ctx.reset()
        ctx.fillStyle = "#2b2b2b"
        ctx.fillRect(0, 0, width, height)

        var n = counts.length
        var plotW = width - leftPad - 4
        var plotH = height - bottomPad - topPad
        if (n === 0 || plotW <= 0 || plotH <= 0) {
            ctx.fillStyle = "#aaaaaa"
            ctx.font = Math.round(14 * theme.scaleHeight) + "px sans-serif"
            ctx.textAlign = "center"
            ctx.fillText(qsTr("No data"), width / 2, height / 2)
            return
        }

        var ym = yMax()
        function yOf(v) { return topPad + plotH - v / ym * plotH }

        // grid + y labels
        ctx.strokeStyle = "#444444"
        ctx.lineWidth = 1
        ctx.fillStyle = "#aaaaaa"
        ctx.font = Math.round(11 * theme.scaleHeight) + "px sans-serif"
        ctx.textAlign = "right"
        for (var g = 0; g <= 4; g++) {
            var gv = ym * g / 4
            var gy = yOf(gv)
            ctx.beginPath(); ctx.moveTo(leftPad, gy); ctx.lineTo(width - 4, gy); ctx.stroke()
            ctx.fillText(Math.round(gv), leftPad - 4, gy + 4)
        }

        var slot = plotW / n
        var bw = Math.max(1, slot * 0.8)
        for (var i = 0; i < n; i++) {
            var x = leftPad + i * slot + (slot - bw) / 2
            var y = yOf(counts[i])
            ctx.fillStyle = stateColor(i < states.length ? states[i] : 0)
            ctx.fillRect(x, y, bw, topPad + plotH - y)
            if (i === maxIndex || i === minIndex1 || i === minIndex2 || i === selectedRow) {
                ctx.strokeStyle = i === selectedRow ? "cyan" : "white"
                ctx.lineWidth = 2
                ctx.strokeRect(x, y, bw, topPad + plotH - y)
            }
        }

        // row numbers, thinned to fit
        ctx.fillStyle = "#cccccc"
        ctx.textAlign = "center"
        var step = Math.max(1, Math.ceil(n / Math.max(1, plotW / (22 * theme.scaleWidth))))
        for (var j = 0; j < n; j += step)
            ctx.fillText(j + 1, leftPad + j * slot + slot / 2, height - 4)

        function hline(v, color, dashed) {
            if (v <= 0) return
            var ly = yOf(v)
            ctx.strokeStyle = color
            ctx.lineWidth = 2
            ctx.setLineDash(dashed ? [6, 4] : [])
            ctx.beginPath(); ctx.moveTo(leftPad, ly); ctx.lineTo(width - 4, ly); ctx.stroke()
            ctx.setLineDash([])
        }
        hline(countMin, lowColor, true)
        hline(countMax, highColor, true)
        hline(avg, "white", false)
    }

    MouseArea {
        anchors.fill: parent
        onClicked: (mouse) => {
            var n = chart.counts.length
            var plotW = chart.width - chart.leftPad - 4
            if (n === 0 || mouse.x < chart.leftPad) return
            var i = Math.floor((mouse.x - chart.leftPad) / (plotW / n))
            if (i >= 0 && i < n) chart.rowClicked(i)
        }
    }
}
