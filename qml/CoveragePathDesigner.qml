// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Coverage Path Designer: plans headland laps, passes and turns for the
// whole field and saves them as the recorded path.
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts
import QtQuick.Shapes
import AOG
import "components" as Comp

Popup{
    id: coveragePathDesigner
    width: parent.width
    height: parent.height
    closePolicy: Popup.NoAutoClose

    function show(){
        coveragePathDesigner.visible = true
    }

    // any parameter change re-plans (debounced on the C++ side)
    function rebuild() {
        CoveragePathInterface.build()
    }

    Connections {
        target: coverageRenderer

        function onWidthChanged() {
            CoveragePathInterface.viewportWidth = coverageRenderer.width
            CoveragePathInterface.updateLines()
        }

        function onHeightChanged() {
            CoveragePathInterface.viewportHeight = coverageRenderer.height
            CoveragePathInterface.updateLines()
        }
    }

    onVisibleChanged: {
        if (visible) {
            CoveragePathInterface.viewportWidth = coverageRenderer.width
            CoveragePathInterface.viewportHeight = coverageRenderer.height
            CoveragePathInterface.load()
        } else {
            CoveragePathInterface.close()
        }
    }

    Rectangle {
        id: leftSide
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: buttons.left
        anchors.rightMargin: 20
        layer.enabled: true
        layer.samples: 8

        Rectangle {
            id: coverageRenderer
            objectName: "coverageRenderer"
            anchors.verticalCenter: parent.verticalCenter
            anchors.horizontalCenter: parent.horizontalCenter

            width: parent.width > parent.height ? parent.height : parent.width
            height: width
            color: "black"
            clip: true

            Comp.SatelliteUnderlay {
                shown: coveragePathDesigner.visible
                zoom: CoveragePathInterface.zoom
                sX: CoveragePathInterface.sX
                sY: CoveragePathInterface.sY
            }

            Repeater {
                model: CoveragePathInterface.boundaryLineModel

                Shape {
                    smooth: true
                    anchors.fill: parent
                    ShapePath {
                        strokeColor: model.color
                        strokeWidth: model.width
                        strokeStyle: model.dashed ? ShapePath.DashLine : ShapePath.SolidLine
                        fillColor: "transparent"
                        startX: model.points[0].x
                        startY: model.points[0].y
                        joinStyle: ShapePath.RoundJoin
                        PathPolyline {
                            path: model.points
                        }
                    }
                }
            }

            // planned route, one Shape per kind of piece
            Shape {
                anchors.fill: parent
                visible: !CoveragePathInterface.isPathEmpty
                ShapePath {
                    strokeColor: "#21f305"
                    strokeWidth: 2
                    fillColor: "transparent"
                    PathMultiline {
                        paths: CoveragePathInterface.swathLines
                    }
                }
                ShapePath {
                    strokeColor: "#40a0ff"
                    strokeWidth: 2
                    fillColor: "transparent"
                    joinStyle: ShapePath.RoundJoin
                    PathMultiline {
                        paths: CoveragePathInterface.lapLines
                    }
                }
                ShapePath {
                    strokeColor: "#ffb020"
                    strokeWidth: 2
                    fillColor: "transparent"
                    joinStyle: ShapePath.RoundJoin
                    PathMultiline {
                        paths: CoveragePathInterface.turnLines
                    }
                }
                ShapePath {
                    strokeColor: "#ff4040"
                    strokeWidth: 2
                    strokeStyle: ShapePath.DashLine
                    fillColor: "transparent"
                    joinStyle: ShapePath.RoundJoin
                    PathMultiline {
                        paths: CoveragePathInterface.transitLines
                    }
                }
            }

            Rectangle {
                id: vehiclePointRect
                width: 24
                height: 24
                radius: 12
                color: "#f33033"
                border.color: "white"
                x: CoveragePathInterface.vehiclePoint.x - 12
                y: CoveragePathInterface.vehiclePoint.y - 12
            }

            // chosen start on the field edge
            Rectangle {
                id: startHintRect
                width: 30
                height: 30
                radius: 15
                color: "transparent"
                border.color: "white"
                border.width: 3
                x: CoveragePathInterface.startHintPoint.x - 15
                y: CoveragePathInterface.startHintPoint.y - 15
            }

            Rectangle {
                id: startPointRect
                visible: !CoveragePathInterface.isPathEmpty
                width: 18
                height: 18
                radius: 9
                color: "#21f305"
                border.color: "black"
                x: CoveragePathInterface.startPoint.x - 9
                y: CoveragePathInterface.startPoint.y - 9
            }

            Rectangle {
                id: endPointRect
                visible: !CoveragePathInterface.isPathEmpty
                width: 18
                height: 18
                color: "#ff4040"
                border.color: "black"
                x: CoveragePathInterface.endPoint.x - 9
                y: CoveragePathInterface.endPoint.y - 9
            }

            BusyIndicator {
                anchors.centerIn: parent
                running: CoveragePathInterface.busy
                visible: running
            }

            MouseArea {
                id: coverageMouseArea
                anchors.fill: parent

                onClicked: {
                    if (!cboxIsZoom.checked) {
                        // pick the field edge the route starts from
                        CoveragePathInterface.mouseClicked(mouseX, mouseY)
                    } else if (CoveragePathInterface.zoom === 1) {
                        CoveragePathInterface.sX = ((parent.width / 2 - mouseX) / parent.width) * 1.1
                        CoveragePathInterface.sY = ((parent.height / 2 - mouseY) / -parent.height) * 1.1
                        CoveragePathInterface.zoom = 0.1
                        CoveragePathInterface.updateLines()
                    } else {
                        CoveragePathInterface.zoom = 1.0
                        CoveragePathInterface.sX = 0
                        CoveragePathInterface.sY = 0
                        CoveragePathInterface.updateLines()
                    }
                }
            }
        }
    }

    ColumnLayout {
        id: statusColumn
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 10
        anchors.left: parent.left
        anchors.leftMargin: 10

        Comp.TextLine {
            visible: !CoveragePathInterface.isPathEmpty
            text: qsTr("Passes: ") + CoveragePathInterface.swathCount
                  + "   " + qsTr("Turns: ") + CoveragePathInterface.turnCount
                  + "   " + qsTr("Angle: ") + CoveragePathInterface.swathAngle.toFixed(1) + "°"
        }
        Comp.TextLine {
            visible: !CoveragePathInterface.isPathEmpty
            text: qsTr("Length: ") + Utils.km_to_unit_string(CoveragePathInterface.pathLength, 2) + " " + Utils.km_unit()
                  + "   " + qsTr("Time: ") + Math.floor(CoveragePathInterface.timeMinutes / 60) + ":"
                  + String(Math.round(CoveragePathInterface.timeMinutes % 60)).padStart(2, '0')
        }
        Comp.TextLine {
            visible: !CoveragePathInterface.isPathEmpty
            text: qsTr("Area: ") + Utils.area_to_unit_string(CoveragePathInterface.fieldArea, 2) + " " + Utils.area_unit()
                  + "   " + qsTr("Covered: ") + CoveragePathInterface.coveragePercent.toFixed(0) + "%"
        }
        Comp.TextLine {
            visible: !CoveragePathInterface.isPathEmpty && CoveragePathInterface.turnsOutside > 0
            color: "red"
            text: qsTr("Turns or transits that do not fit in the field: ") + CoveragePathInterface.turnsOutside
                  + " - " + qsTr("add headland passes or reduce the turn radius")
        }
        Comp.TextLine {
            visible: !CoveragePathInterface.isPathEmpty && CoveragePathInterface.ownTurns > 0
            color: "darkorange"
            text: qsTr("Turns the AOG builder could not place, planned here instead: ") + CoveragePathInterface.ownTurns
        }
        Comp.TextLine {
            visible: !CoveragePathInterface.isPathEmpty && CoveragePathInterface.eatenMeters > 1
            color: "darkorange"
            text: qsTr("As in AOG, the turns start inside the pass: %1 m of the passes by the turn line is not driven")
                  .arg(Math.round(CoveragePathInterface.eatenMeters))
                  + " - " + qsTr("more headland passes close that strip")
        }
        Comp.TextLine {
            visible: !CoveragePathInterface.isPathEmpty && CoveragePathInterface.kTurnReplaced
            color: "darkorange"
            text: qsTr("K-turns need reversing, which a recorded path cannot do - U-turns are planned instead")
        }
        Comp.TextLine {
            text: qsTr("Tap the field edge to choose where to start")
        }
        Comp.TextLine {
            visible: CoveragePathInterface.statusMsg.length > 0
            color: "red"
            text: CoveragePathInterface.statusMsg
        }
    }

    GridLayout{
        id: buttons
        anchors.bottom: parent.bottom
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.margins: 20
        flow: Grid.LeftToRight
        columns: 2

        Comp.IconButtonColor{
            id: cboxIsZoom
            objectName: "cboxIsZoom"
            checkable: true
            icon.source: prefix + "/images/ZoomOGL.png"
            Layout.alignment: Qt.AlignCenter
        }
        Comp.IconButtonTransparent{
            objectName: "btnBuild"
            icon.source: prefix + "/images/HeadlandBuild.png"
            enabled: !CoveragePathInterface.busy
            Layout.alignment: Qt.AlignCenter
            onClicked: rebuild()
        }

        Comp.SpinBoxCustomized {
            objectName: "nudHeadlandPasses"
            editable: true
            from: 0
            to: 20
            boundValue: SettingsManager.coverage_headlandPasses
            text: qsTr("Headland passes")
            Layout.alignment: Qt.AlignCenter
            onValueModified: {
                SettingsManager.coverage_headlandPasses = value
                rebuild()
            }
        }
        Comp.ButtonColor {
            objectName: "btnHeadlandMode"
            implicitWidth: 170 * theme.scaleWidth
            property var names: [qsTr("Not driven"), qsTr("Drive first"), qsTr("Drive last")]
            text: qsTr("Headland") + "\n" + names[SettingsManager.coverage_headlandMode % 3]
            Layout.alignment: Qt.AlignCenter
            onClicked: {
                SettingsManager.coverage_headlandMode = (SettingsManager.coverage_headlandMode + 1) % 3
                rebuild()
            }
        }

        Comp.ButtonColor {
            objectName: "btnAngleMode"
            implicitWidth: 170 * theme.scaleWidth
            // AB line (3) is chosen with the button below, not by cycling
            property var names: [qsTr("Fewest turns"), qsTr("Longest edge"), qsTr("Manual"), qsTr("AB line")]
            text: qsTr("Direction") + "\n" + names[Math.max(0, Math.min(SettingsManager.coverage_angleMode, 3))]
            Layout.alignment: Qt.AlignCenter
            onClicked: {
                SettingsManager.coverage_angleMode = SettingsManager.coverage_angleMode >= 2 ? 0 : SettingsManager.coverage_angleMode + 1
                rebuild()
            }
        }
        Comp.SpinBoxCustomized {
            objectName: "nudAngle"
            editable: true
            enabled: SettingsManager.coverage_angleMode === 2
            from: 0
            to: 179
            boundValue: Math.round(SettingsManager.coverage_angle)
            text: qsTr("Heading (°)")
            Layout.alignment: Qt.AlignCenter
            onValueModified: {
                SettingsManager.coverage_angle = value
                rebuild()
            }
        }

        Comp.IconButtonTransparent{
            objectName: "btnAngleFromTrack"
            icon.source: prefix + "/images/ABLineOn.png"
            enabled: CoveragePathInterface.hasTrack
            Layout.alignment: Qt.AlignCenter
            onClicked: CoveragePathInterface.useTrackAngle()
            Comp.TextLine {
                anchors.top: parent.bottom
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("Along AB line")
            }
        }
        Comp.ButtonColor {
            objectName: "btnOrder"
            implicitWidth: 170 * theme.scaleWidth
            property var names: [qsTr("One by one"), qsTr("Every other"), qsTr("Auto")]
            text: qsTr("Pass order") + "\n" + names[SettingsManager.coverage_order % 3]
            Layout.alignment: Qt.AlignCenter
            onClicked: {
                SettingsManager.coverage_order = (SettingsManager.coverage_order + 1) % 3
                rebuild()
            }
        }

        Comp.SpinBoxM {
            objectName: "nudTurnRadius"
            from: 1
            to: 50
            decimals: 1
            boundValue: SettingsManager.youturn_radius
            text: qsTr("Turn radius")
            Layout.alignment: Qt.AlignCenter
            onValueModified: {
                SettingsManager.youturn_radius = value
                rebuild()
            }
        }
        Comp.CheckBoxCustomized {
            objectName: "cboxSmoothLaps"
            text: qsTr("Round corners")
            checked: SettingsManager.coverage_smoothLaps
            Layout.alignment: Qt.AlignCenter
            onClicked: {
                SettingsManager.coverage_smoothLaps = checked
                rebuild()
            }
        }

        Comp.SpinBoxKM {
            objectName: "nudWorkSpeed"
            from: 1
            to: 40
            boundValue: SettingsManager.coverage_workSpeed
            text: qsTr("Work speed")
            Layout.alignment: Qt.AlignCenter
            onValueModified: {
                SettingsManager.coverage_workSpeed = value
                rebuild()
            }
        }
        Comp.SpinBoxKM {
            objectName: "nudTurnSpeed"
            from: 1
            to: 30
            boundValue: SettingsManager.coverage_turnSpeed
            text: qsTr("Turn speed")
            Layout.alignment: Qt.AlignCenter
            onValueModified: {
                SettingsManager.coverage_turnSpeed = value
                rebuild()
            }
        }

        Comp.IconButtonTransparent{
            objectName: "btnCancel"
            icon.source: prefix + "/images/SwitchOff.png"
            Layout.alignment: Qt.AlignCenter
            onClicked: coveragePathDesigner.visible = false
        }
        Comp.IconButtonTransparent{
            objectName: "btnSave"
            icon.source: prefix + "/images/FileSave.png"
            enabled: !CoveragePathInterface.isPathEmpty && !CoveragePathInterface.busy
            Layout.alignment: Qt.AlignCenter
            onClicked: {
                CoveragePathInterface.save()
                if (CoveragePathInterface.statusMsg.length === 0) {
                    coveragePathDesigner.visible = false
                    // offer to keep a named copy as well
                    pathNew.visible = true
                }
            }
        }
    }
}
