// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Trend over time: avg / min / max (left axis) and CV % (right axis).
// Background is shaded where at least one row was below the minimum.
// samples: Blockage.historyFlat(windowSec), stride 6: [seconds ago, avg, min, max, cv, blocked]
import QtQuick

Canvas {
    id: chart
    property list<real> samples
    readonly property int stride: 6
    property int windowSec: 300
    property real countMin: 0
    property color lowColor: "Red"
    property color highColor: "Yellow"
    property color cvColor: "#4fc3f7"

    readonly property real leftPad: 40 * theme.scaleWidth
    readonly property real rightPad: 34 * theme.scaleWidth
    readonly property real bottomPad: 18 * theme.scaleHeight
    readonly property real topPad: 6 * theme.scaleHeight

    implicitHeight: 200 * theme.scaleHeight
    renderTarget: Canvas.FramebufferObject

    onSamplesChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()

    onPaint: {
        var ctx = getContext("2d")
        ctx.reset()
        ctx.fillStyle = "#2b2b2b"
        ctx.fillRect(0, 0, width, height)

        var plotW = width - leftPad - rightPad
        var plotH = height - bottomPad - topPad
        var n = Math.floor(samples.length / stride)
        function at(k, f) { return samples[k * stride + f] }
        if (n < 2 || plotW <= 0) {
            ctx.fillStyle = "#aaaaaa"
            ctx.font = Math.round(14 * theme.scaleHeight) + "px sans-serif"
            ctx.textAlign = "center"
            ctx.fillText(qsTr("Collecting data..."), width / 2, height / 2)
            return
        }

        var ym = Math.max(countMin * 1.2, 1)
        var cvm = 30
        for (var i = 0; i < n; i++) {
            ym = Math.max(ym, at(i, 3) * 1.1)
            cvm = Math.max(cvm, at(i, 4) * 1.1)
        }
        // время в секундах назад: -windowSec .. 0
        function xOf(t) { return leftPad + (t + windowSec) / windowSec * plotW }
        function yOf(v) { return topPad + plotH - v / ym * plotH }
        function yCv(v) { return topPad + plotH - v / cvm * plotH }

        // blockage bands
        ctx.fillStyle = Qt.rgba(1, 0, 0, 0.18)
        for (var b = 1; b < n; b++) {
            if (at(b, 5) > 0) {
                var bx0 = xOf(at(b - 1, 0))
                ctx.fillRect(bx0, topPad, xOf(at(b, 0)) - bx0, plotH)
            }
        }

        // grid + axes labels
        ctx.strokeStyle = "#444444"
        ctx.lineWidth = 1
        ctx.font = Math.round(11 * theme.scaleHeight) + "px sans-serif"
        for (var g = 0; g <= 4; g++) {
            var gy = topPad + plotH * (1 - g / 4)
            ctx.beginPath(); ctx.moveTo(leftPad, gy); ctx.lineTo(leftPad + plotW, gy); ctx.stroke()
            ctx.fillStyle = "#aaaaaa"
            ctx.textAlign = "right"
            ctx.fillText(Math.round(ym * g / 4), leftPad - 4, gy + 4)
            ctx.fillStyle = cvColor
            ctx.textAlign = "left"
            ctx.fillText(Math.round(cvm * g / 4) + "%", leftPad + plotW + 3, gy + 4)
        }
        ctx.fillStyle = "#aaaaaa"
        ctx.textAlign = "center"
        for (var m = 0; m <= 4; m++) {
            var sec = Math.round(windowSec * (1 - m / 4))
            var label = sec === 0 ? qsTr("now") : ("-" + (sec >= 60 ? Math.round(sec / 60) + qsTr("m") : sec + qsTr("s")))
            ctx.fillText(label, leftPad + plotW * m / 4, height - 4)
        }

        function line(field, color, yf, width_) {
            ctx.strokeStyle = color
            ctx.lineWidth = width_
            ctx.beginPath()
            for (var k = 0; k < n; k++) {
                var px = xOf(at(k, 0)), py = yf(at(k, field))
                if (k === 0) ctx.moveTo(px, py); else ctx.lineTo(px, py)
            }
            ctx.stroke()
        }
        if (countMin > 0) {
            ctx.strokeStyle = lowColor
            ctx.setLineDash([6, 4])
            ctx.beginPath(); ctx.moveTo(leftPad, yOf(countMin)); ctx.lineTo(leftPad + plotW, yOf(countMin)); ctx.stroke()
            ctx.setLineDash([])
        }
        line(3, highColor, yOf, 1)
        line(2, lowColor, yOf, 1)
        line(4, cvColor, yCv, 1)
        line(1, "white", yOf, 2)
    }
}
