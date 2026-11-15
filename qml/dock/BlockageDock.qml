// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
// Docked (right half) blockage monitor: KPIs, per-row charts, trend, session stats, event log.
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts
import AOG
import ".."
import "../components" as Comp

Item {
    id: blockageDock

    property bool isDayMode: SettingsManager.display_isDayMode
    property color lowColor: isDayMode ? "Red" : "Crimson"
    property color normColor: isDayMode ? "Lime" : "ForestGreen"
    property color highColor: isDayMode ? "Yellow" : "DarkGoldenRod"
    property real countMin: SettingsManager.seed_blockCountMin
    property real countMax: SettingsManager.seed_blockCountMax
    // порог коэффициента вариации, выше которого равномерность считается плохой
    property real cvWarning: SettingsManager.seed_blockCvWarning

    property int trendWindow: 300
    // отступ содержимого справа (под кнопками главного окна), фон остаётся на всю ширину
    property real rightInset: 0

    // per-row values are bound to Blockage.row* lists; only history needs polling
    function refresh() {
        trendChart.samples = Blockage.historyFlat(trendWindow)
        heatStrip.frames = Blockage.rowHistoryFlat(60)
    }

    function fmt(v, dec) { return Utils.area_to_unit_string(v * 10000, dec) }

    function fmtDuration(sec) {
        sec = Math.round(sec)
        var h = Math.floor(sec / 3600), m = Math.floor(sec % 3600 / 60), s = sec % 60
        function two(x) { return x < 10 ? "0" + x : "" + x }
        return (h > 0 ? h + ":" + two(m) : m) + ":" + two(s)
    }

    Connections {
        target: Blockage
        enabled: blockageDock.visible
        function onUpdated() { blockageDock.refresh() }
    }

    // новая работа — новая сессия статистики
    Connections {
        target: Backend
        function onIsJobStartedChanged() {
            if (Backend.isJobStarted) Blockage.resetSession()
        }
    }

    onVisibleChanged: if (visible) refresh()
    onTrendWindowChanged: refresh()
    Component.onCompleted: refresh()

    Rectangle {
        anchors.fill: parent
        color: "#4d4d4d"
    }

    Flickable {
        id: flick
        anchors.fill: parent
        anchors.margins: 8 * theme.scaleWidth
        //anchors.rightMargin: 8 * theme.scaleWidth + blockageDock.rightInset
        anchors.rightMargin: 80 * theme.scaleWidth
        contentHeight: content.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { }

        ColumnLayout {
            id: content
            width: flick.width - 10 * theme.scaleWidth
            spacing: 6 * theme.scaleHeight

            // ── Header ────────────────────────────────────────────
            RowLayout {
                Layout.fillWidth: true
                Rectangle {
                    Layout.preferredWidth: 14 * theme.scaleWidth; Layout.preferredHeight: 14 * theme.scaleWidth; radius: width / 2
                    color: Blockage.isMoving ? (Blockage.blocked > 0 ? blockageDock.lowColor : blockageDock.normColor) : "gray"
                }
                Text {
                    Layout.fillWidth: true
                    color: "white"; font.pixelSize: 20 * theme.scaleHeight; font.bold: true
                    text: qsTr("Blockage monitor") + (Blockage.isMoving ? "" : "  (" + qsTr("stopped") + ")")
                }
                Button {
                    text: qsTr("Reset session")
                    onClicked: resetDialog.open()
                }
            }

            // ── KPI tiles ─────────────────────────────────────────
            GridLayout {
                Layout.fillWidth: true
                columns: 4
                rowSpacing: 4 * theme.scaleHeight
                columnSpacing: 4 * theme.scaleWidth

                Comp.BlockageKpiTile {
                    Layout.fillWidth: true
                    title: qsTr("Average")
                    value: blockageDock.fmt(Blockage.avg, 1)
                    subtitle: qsTr("median") + " " + blockageDock.fmt(Blockage.median, 1)
                }
                Comp.BlockageKpiTile {
                    Layout.fillWidth: true
                    title: qsTr("Uniformity")
                    value: Number(Blockage.uniformity).toFixed(0) + "%"
                    subtitle: "CV " + Number(Blockage.cv).toFixed(1) + "%"
                    valueColor: Blockage.cv > blockageDock.cvWarning ? blockageDock.lowColor : "white"
                }
                Comp.BlockageKpiTile {
                    Layout.fillWidth: true
                    title: qsTr("Below min")
                    value: Blockage.blocked + " / " + Blockage.numRows
                    subtitle: qsTr("above max") + " " + Blockage.highRows
                    valueColor: Blockage.blocked > 0 ? blockageDock.lowColor : blockageDock.normColor
                }
                Comp.BlockageKpiTile {
                    Layout.fillWidth: true
                    title: qsTr("Speed")
                    value: Utils.speed_to_unit_string(Blockage.speed, 1)
                    subtitle: Utils.speed_unit()
                }
                Comp.BlockageKpiTile {
                    Layout.fillWidth: true
                    title: qsTr("Max")
                    value: blockageDock.fmt(Blockage.max, 0)
                    subtitle: qsTr("row %1").arg(Blockage.max_i + 1)
                }
                Comp.BlockageKpiTile {
                    Layout.fillWidth: true
                    title: qsTr("Min")
                    value: blockageDock.fmt(Blockage.min1, 0) + " / " + blockageDock.fmt(Blockage.min2, 0)
                    subtitle: qsTr("rows %1, %2").arg(Blockage.min1_i + 1).arg(Blockage.min2_i + 1)
                    valueColor: Blockage.min1 < blockageDock.countMin ? blockageDock.lowColor : "white"
                }
                Comp.BlockageKpiTile {
                    Layout.fillWidth: true
                    title: qsTr("Std. deviation")
                    value: blockageDock.fmt(Blockage.stdDev, 1)
                }
                Comp.BlockageKpiTile {
                    Layout.fillWidth: true
                    title: qsTr("Session events")
                    value: Blockage.sessionEvents
                    valueColor: Blockage.sessionEvents > 0 ? blockageDock.highColor : "white"
                }
            }

            // ── Per-row bars ──────────────────────────────────────
            Text {
                color: "white"; font.pixelSize: 15 * theme.scaleHeight; font.bold: true
                text: qsTr("Seeds per row")
            }
            Comp.BlockageBarChart {
                id: barChart
                Layout.fillWidth: true
                counts: Blockage.rowCounts
                states: Blockage.rowStates
                countMin: blockageDock.countMin
                countMax: blockageDock.countMax
                avg: Blockage.avg
                maxIndex: Blockage.max_i
                minIndex1: Blockage.min1_i
                minIndex2: Blockage.min2_i
                selectedRow: rowCard.visible ? rowCard.row : -1
                lowColor: blockageDock.lowColor
                normColor: blockageDock.normColor
                highColor: blockageDock.highColor
                onRowClicked: (row) => rowCard.open_(row)
            }

            // ── Deviation ─────────────────────────────────────────
            Text {
                color: "white"; font.pixelSize: 15 * theme.scaleHeight; font.bold: true
                text: qsTr("Deviation from average, %")
            }
            Comp.BlockageDeviationChart {
                Layout.fillWidth: true
                deviations: Blockage.rowDeviations
                lowColor: blockageDock.lowColor
                normColor: blockageDock.normColor
                highColor: blockageDock.highColor
                onRowClicked: (row) => rowCard.open_(row)
            }

            // ── Trend ─────────────────────────────────────────────
            RowLayout {
                Layout.fillWidth: true
                Text {
                    Layout.fillWidth: true
                    color: "white"; font.pixelSize: 15 * theme.scaleHeight; font.bold: true
                    text: qsTr("Trend")
                }
                ButtonGroup { id: trendGroup }
                Repeater {
                    model: [60, 300, 600]
                    Button {
                        required property int modelData
                        checkable: true
                        checked: blockageDock.trendWindow === modelData
                        ButtonGroup.group: trendGroup
                        text: qsTr("%1 min").arg(modelData / 60)
                        onClicked: blockageDock.trendWindow = modelData
                    }
                }
            }
            Comp.BlockageTrendChart {
                id: trendChart
                Layout.fillWidth: true
                windowSec: blockageDock.trendWindow
                countMin: blockageDock.countMin
                lowColor: blockageDock.lowColor
                highColor: blockageDock.highColor
            }
            Flow {
                Layout.fillWidth: true
                spacing: 12 * theme.scaleWidth
                Repeater {
                    model: [
                        { c: "white", t: qsTr("average") },
                        { c: blockageDock.lowColor, t: qsTr("minimum") },
                        { c: blockageDock.highColor, t: qsTr("maximum") },
                        { c: trendChart.cvColor, t: qsTr("CV, % (right axis)") }
                    ]
                    Row {
                        required property var modelData
                        spacing: 4
                        Rectangle { width: 16 * theme.scaleWidth; height: 3; color: modelData.c; anchors.verticalCenter: parent.verticalCenter }
                        Text { color: "#cccccc"; font.pixelSize: 12 * theme.scaleHeight; text: modelData.t }
                    }
                }
            }

            // ── Heat strip ────────────────────────────────────────
            Text {
                color: "white"; font.pixelSize: 15 * theme.scaleHeight; font.bold: true
                text: qsTr("Rows over the last minute (newest on top)")
            }
            Comp.BlockageHeatStrip {
                id: heatStrip
                Layout.fillWidth: true
                countMin: blockageDock.countMin
                countMax: blockageDock.countMax
                lowColor: blockageDock.lowColor
                normColor: blockageDock.normColor
                highColor: blockageDock.highColor
            }

            // ── Distribution ──────────────────────────────────────
            Text {
                color: "white"; font.pixelSize: 15 * theme.scaleHeight; font.bold: true
                text: qsTr("Distribution of rows")
            }
            Comp.BlockageHistogram {
                Layout.fillWidth: true
                counts: Blockage.rowCounts
                countMin: blockageDock.countMin
                countMax: blockageDock.countMax
                lowColor: blockageDock.lowColor
                normColor: blockageDock.normColor
                highColor: blockageDock.highColor
            }

            // ── Session ───────────────────────────────────────────
            Text {
                color: "white"; font.pixelSize: 15 * theme.scaleHeight; font.bold: true
                text: qsTr("Session")
            }
            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 12 * theme.scaleWidth
                property int fs: 15 * theme.scaleHeight

                Text { color: "#cccccc"; font.pixelSize: parent.fs; text: qsTr("Working time") }
                Text { color: "white"; font.pixelSize: parent.fs; text: blockageDock.fmtDuration(Blockage.sessionSeconds) }

                Text { color: "#cccccc"; font.pixelSize: parent.fs; text: qsTr("Time with blockage") }
                Text {
                    color: Blockage.sessionBlockedSeconds > 0 ? blockageDock.lowColor : "white"
                    font.pixelSize: parent.fs
                    text: blockageDock.fmtDuration(Blockage.sessionBlockedSeconds) + "  ("
                          + (Blockage.sessionSeconds > 0
                             ? Number(Blockage.sessionBlockedSeconds / Blockage.sessionSeconds * 100).toFixed(1)
                             : "0") + "%)"
                }

                Text { color: "#cccccc"; font.pixelSize: parent.fs; text: qsTr("Blockage events") }
                Text { color: "white"; font.pixelSize: parent.fs; text: Blockage.sessionEvents }

                Text { color: "#cccccc"; font.pixelSize: parent.fs; text: qsTr("Missed area (approx.)") }
                Text {
                    color: "white"; font.pixelSize: parent.fs
                    text: Utils.area_to_unit_string(Blockage.sessionMissedArea, 2) + " " + Utils.area_unit()
                }

                Text { color: "#cccccc"; font.pixelSize: parent.fs; text: qsTr("Average CV") }
                Text {
                    color: Blockage.sessionAvgCv > blockageDock.cvWarning ? blockageDock.lowColor : "white"
                    font.pixelSize: parent.fs
                    text: Number(Blockage.sessionAvgCv).toFixed(1) + " %"
                }
            }

            // ── Event log ─────────────────────────────────────────
            Text {
                color: "white"; font.pixelSize: 15 * theme.scaleHeight; font.bold: true
                text: qsTr("Events")
            }
            Comp.BlockageEventList {
                Layout.fillWidth: true
                times: Blockage.eventTimes
                types: Blockage.eventTypes
                rows: Blockage.eventRows
                durations: Blockage.eventDurations
                lowColor: blockageDock.lowColor
                normColor: blockageDock.normColor
                onRowClicked: (row) => rowCard.open_(row)
            }
        }
    }

    Comp.BlockageRowCard {
        id: rowCard
        anchors.centerIn: parent
        countMin: blockageDock.countMin
        countMax: blockageDock.countMax
        lowColor: blockageDock.lowColor
        normColor: blockageDock.normColor
        highColor: blockageDock.highColor
    }

    Dialog {
        id: resetDialog
        anchors.centerIn: parent
        modal: true
        title: qsTr("Reset session statistics?")
        standardButtons: Dialog.Yes | Dialog.No
        onAccepted: Blockage.resetSession()
    }
}
