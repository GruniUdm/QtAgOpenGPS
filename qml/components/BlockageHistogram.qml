// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Distribution of rows by seed count (how many rows fall into each bin).
import QtQuick

Canvas {
    id: chart
    property list<int> counts          // Blockage.rowCounts
    property int bins: 10
    property real countMin: 0
    property real countMax: 0
    property color lowColor: "Red"
    property color normColor: "Lime"
    property color highColor: "Yellow"

    readonly property real leftPad: 30 * theme.scaleWidth
    readonly property real bottomPad: 18 * theme.scaleHeight

    implicitHeight: 140 * theme.scaleHeight
    renderTarget: Canvas.FramebufferObject

    onCountsChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()

    onPaint: {
        var ctx = getContext("2d")
        ctx.reset()
        ctx.fillStyle = "#2b2b2b"
        ctx.fillRect(0, 0, width, height)

        var n = counts.length
        var plotW = width - leftPad - 4
        var plotH = height - bottomPad - 6 * theme.scaleHeight
        if (n === 0 || plotW <= 0) return

        var top = Math.max(countMax * 1.2, 1)
        for (var i = 0; i < n; i++) top = Math.max(top, counts[i] + 1)
        var binW = top / bins
        var hist = []
        for (var b = 0; b < bins; b++) hist.push(0)
        for (var k = 0; k < n; k++)
            hist[Math.max(0, Math.min(bins - 1, Math.floor(counts[k] / binW)))]++
        var hMax = 1
        for (var h = 0; h < bins; h++) hMax = Math.max(hMax, hist[h])

        ctx.font = Math.round(11 * theme.scaleHeight) + "px sans-serif"
        ctx.fillStyle = "#aaaaaa"
        ctx.textAlign = "right"
        ctx.fillText(hMax, leftPad - 4, 6 * theme.scaleHeight + 10)
        ctx.fillText(0, leftPad - 4, 6 * theme.scaleHeight + plotH)

        var slot = plotW / bins
        ctx.textAlign = "center"
        for (var j = 0; j < bins; j++) {
            var center = (j + 0.5) * binW
            var bh = hist[j] / hMax * plotH
            var x = leftPad + j * slot + 1
            ctx.fillStyle = center < countMin ? lowColor : (center >= countMax ? highColor : normColor)
            ctx.fillRect(x, 6 * theme.scaleHeight + plotH - bh, slot - 2, bh)
            if (hist[j] > 0) {
                ctx.fillStyle = "white"
                ctx.fillText(hist[j], x + slot / 2, 6 * theme.scaleHeight + plotH - bh - 2)
            }
            ctx.fillStyle = "#aaaaaa"
            if (j % 2 === 0)
                ctx.fillText(Math.round(j * binW), leftPad + j * slot, height - 4)
        }
    }
}
