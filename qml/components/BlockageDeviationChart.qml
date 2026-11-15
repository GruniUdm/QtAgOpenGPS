// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Per-row deviation from the average, % (bars up/down from zero).
import QtQuick

Canvas {
    id: chart
    property list<real> deviations     // Blockage.rowDeviations
    property real tolerance: 10      // ±% considered normal
    property color lowColor: "Red"
    property color normColor: "Lime"
    property color highColor: "Yellow"

    signal rowClicked(int row)

    readonly property real leftPad: 40 * theme.scaleWidth

    implicitHeight: 140 * theme.scaleHeight
    renderTarget: Canvas.FramebufferObject

    onDeviationsChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()

    onPaint: {
        var ctx = getContext("2d")
        ctx.reset()
        ctx.fillStyle = "#2b2b2b"
        ctx.fillRect(0, 0, width, height)

        var n = deviations.length
        var plotW = width - leftPad - 4
        var pad = 6 * theme.scaleHeight
        var plotH = height - 2 * pad
        if (n === 0 || plotW <= 0) return

        var range = tolerance * 2
        for (var i = 0; i < n; i++)
            range = Math.max(range, Math.abs(deviations[i]) * 1.1)
        var zeroY = pad + plotH / 2
        function yOf(v) { return zeroY - v / range * plotH / 2 }

        ctx.font = Math.round(11 * theme.scaleHeight) + "px sans-serif"
        ctx.textAlign = "right"
        ctx.fillStyle = "#aaaaaa"
        ctx.lineWidth = 1
        var marks = [range, tolerance, 0, -tolerance, -range]
        for (var m = 0; m < marks.length; m++) {
            var my = yOf(marks[m])
            // при большом разбросе линии допуска сливаются с нулём
            if (Math.abs(marks[m]) === tolerance && Math.abs(my - zeroY) < 14 * theme.scaleHeight) continue
            ctx.strokeStyle = marks[m] === 0 ? "#cccccc" : "#444444"
            ctx.setLineDash(Math.abs(marks[m]) === tolerance ? [4, 4] : [])
            ctx.beginPath(); ctx.moveTo(leftPad, my); ctx.lineTo(width - 4, my); ctx.stroke()
            ctx.fillText(Math.round(marks[m]) + "%", leftPad - 4, my + 4)
        }
        ctx.setLineDash([])

        var slot = plotW / n
        var bw = Math.max(1, slot * 0.8)
        for (var j = 0; j < n; j++) {
            var d = deviations[j]
            var x = leftPad + j * slot + (slot - bw) / 2
            var y = yOf(d)
            ctx.fillStyle = Math.abs(d) <= tolerance ? normColor : (d < 0 ? lowColor : highColor)
            ctx.fillRect(x, Math.min(y, zeroY), bw, Math.abs(zeroY - y))
        }
    }

    MouseArea {
        anchors.fill: parent
        onClicked: (mouse) => {
            var n = chart.deviations.length
            var plotW = chart.width - chart.leftPad - 4
            if (n === 0 || mouse.x < chart.leftPad) return
            var i = Math.floor((mouse.x - chart.leftPad) / (plotW / n))
            if (i >= 0 && i < n) chart.rowClicked(i)
        }
    }
}
