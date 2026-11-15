// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts
import QtQuick.Shapes
import AOG
import "components" as Comp

Comp.MoveablePopup {
    id: tramLinesEditor

    width: 350 * theme.scaleWidth
    height: 400 * theme.scaleHeight
    closePolicy: Popup.NoAutoClose

    function show() {
        tramLinesEditor.visible = true
    }

    onVisibleChanged: {
        if (visible)
            TramInterface.load()
        else
            TramInterface.close()
    }

    Comp.TopLine {
        id: tramLineTopLine
        onBtnCloseClicked: tramLinesEditor.visible = false
        titleText: qsTr("TramLine")
    }

    GridLayout {
        id: buttons

        anchors {
            top: tramLineTopLine.bottom
            right: parent.right
            bottom: parent.bottom
            margins: 10
        }

        columns: 2
        rows: 8
        flow: Grid.LeftToRight
        columnSpacing: 8
        rowSpacing: 4

        // ─── Row 1: Mode (left) | Swap AB (right) ────────────────
        Comp.IconButtonColor {
            objectName: "btnMode"
            checkable: false
            icon.source: {
                switch (TramInterface.generateMode) {
                case 0: return prefix + "/images/TramAll.png"
                case 1: return prefix + "/images/TramLines.png"
                default: return prefix + "/images/TramOuter.png"
                }
            }
            Layout.alignment: Qt.AlignCenter
            onClicked: TramInterface.setMode((TramInterface.generateMode + 1) % 3)
        }
        Comp.IconButtonTransparent {
            objectName: "btnSwapAB"
            icon.source: prefix + "/images/ABSwapPoints.png"
            Layout.alignment: Qt.AlignCenter
            onClicked: TramInterface.swapAB()
        }

        // ─── Row 2: labels ───────────────────────────────────────
        Comp.TextLine {
            text: qsTr("Mode")
            Layout.alignment: Qt.AlignCenter
        }
        Comp.TextLine {
            text: qsTr("Swap AB")
            Layout.alignment: Qt.AlignCenter
        }

        // ─── Row 3: Passes | Alpha ───────────────────────────────
        Comp.SpinBoxCustomized {
            objectName: "nudPasses"
            editable: true
            text: qsTr("Passes")
            from: 1
            to: 999
            value: TramInterface.passes
            Layout.alignment: Qt.AlignCenter
            onValueChanged: TramInterface.setPasses(value)
        }
        // tram_alpha is stored as a 0..1 fraction (CTram.cs passes it
        // straight to GL.Color4), so the percent shown here is converted
        // on both read and write.
        Comp.SpinBoxCustomized {
            id: tramAlpha
            editable: true
            text: qsTr("Alpha")
            from: 0
            to: 100
            value: SettingsManager.tram_alpha * 100
            onValueChanged: SettingsManager.tram_alpha = value / 100
        }

        // ─── Rows 5–7: Info rows (span both columns) ─────────────
        Comp.TextLine {
            text: qsTr("Seed: ") + Utils.m_to_ft_string(SettingsManager.vehicle_toolWidth)
            Layout.columnSpan: 2
            Layout.alignment: Qt.AlignCenter
        }
        Comp.TextLine {
            text: qsTr("Spray: ") + Utils.m_to_ft_string(TramInterface.tramWidth)
            Layout.columnSpan: 2
            Layout.alignment: Qt.AlignCenter
        }
        Comp.TextLine {
            text: qsTr("Track: ") + Utils.m_to_ft_string(SettingsManager.vehicle_trackWidth)
            Layout.columnSpan: 2
            Layout.alignment: Qt.AlignCenter
        }

        // ─── Row 8: Cancel (left) | Exit (right) ─────────────────
        Comp.IconButtonTransparent {
            objectName: "btnCancel"
            icon.source: prefix + "/images/SwitchOff.png"
            Layout.alignment: Qt.AlignCenter
            onClicked: {
                TramInterface.close()
                tramLinesEditor.visible = false
            }
        }
        Comp.IconButtonTransparent {
            objectName: "btnExit"
            icon.source: prefix + "/images/OK64.png"
            Layout.alignment: Qt.AlignCenter
            onClicked: {
                TramInterface.saveExit()
                tramLinesEditor.visible = false
            }
        }
    }
}
