// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Heat map: X = row, Y = time (newest on top), color = seed count.
// Shows rows that periodically drop out.
// frames: Blockage.rowHistoryFlat(sec) = [rows n, frame0[0..n-1], frame1[0..n-1], ...]
import QtQuick

Canvas {
    id: chart
    property list<int> frames
    property real countMin: 0
    property real countMax: 0
    property color lowColor: "Red"
    property color normColor: "Lime"
    property color highColor: "Yellow"

    implicitHeight: 120 * theme.scaleHeight
    renderTarget: Canvas.FramebufferObject

    onFramesChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()

    function cellColor(c) {
        if (c < countMin) {
            // темнее, чем ближе к нулю
            var k = countMin > 0 ? 0.25 + 0.75 * c / countMin : 1
            return Qt.rgba(lowColor.r * k, lowColor.g * k, lowColor.b * k, 1)
        }
        return c >= countMax ? highColor : normColor
    }

    onPaint: {
        var ctx = getContext("2d")
        ctx.reset()
        ctx.fillStyle = "#2b2b2b"
        ctx.fillRect(0, 0, width, height)

        var n = frames.length > 0 ? frames[0] : 0
        if (n <= 0) return
        var t = Math.floor((frames.length - 1) / n)
        if (t === 0) return
        var cw = width / n
        var ch = height / t
        for (var y = 0; y < t; y++) {
            var base = 1 + (t - 1 - y) * n   // newest on top
            for (var x = 0; x < n; x++) {
                ctx.fillStyle = cellColor(frames[base + x])
                ctx.fillRect(x * cw, y * ch, Math.ceil(cw), Math.ceil(ch))
            }
        }
    }
}
