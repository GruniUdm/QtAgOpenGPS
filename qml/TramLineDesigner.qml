// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts
import QtQuick.Shapes
import AOG
import "components" as Comp

Popup{
    id: tramLineDesigner
    width: parent.width
    height: parent.height
    closePolicy: Popup.NoAutoClose

    function show(){
        tramLineDesigner.visible = true
    }

    Connections {
        target: tramRenderer

        function onWidthChanged() {
            TramInterface.viewportWidth = tramRenderer.width;
            TramInterface.updateLines();
        }

        function onHeightChanged() {
            TramInterface.viewportHeight = tramRenderer.height;
            TramInterface.updateLines();
        }
    }

    onVisibleChanged: {
        if(visible) {
            TramInterface.designerLoad()
            // FormTramLine.cs: nothing to build from without AB lines or curves
            if (TramInterface.lineCount === 0)
                Qt.callLater(function() { tramLineDesigner.visible = false })
        } else {
            TramInterface.designerClose()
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
            id: tramRenderer
            objectName: "tramRenderer"
            anchors.verticalCenter: parent.verticalCenter
            anchors.horizontalCenter: parent.horizontalCenter

            width: parent.width > parent.height ? parent.height : parent.width
            height: width
            color: "black"
            clip: true

            Comp.SatelliteUnderlay {
                shown: tramLineDesigner.visible
                zoom: TramInterface.zoom
                sX: TramInterface.sX
                sY: TramInterface.sY
            }

            Rectangle {
                id: vehiclePointRect
                visible: true
                width: 24
                height: 24
                radius: 12
                color: "#f33033"
                x: TramInterface.vehiclePoint.x - 12
                y: TramInterface.vehiclePoint.y - 12
            }

            // cut tool points: ptA (red), ptB (green)
            Rectangle {
                id: cutPtARect
                visible: TramInterface.cutStep >= 1
                width: 16
                height: 16
                radius: 8
                color: "#ffc059"
                x: TramInterface.cutPtA.x - 8
                y: TramInterface.cutPtA.y - 8
                z: 2
            }

            Rectangle {
                id: cutPtBRect
                visible: TramInterface.cutStep >= 2
                width: 16
                height: 16
                radius: 8
                color: "#80c0ff"
                x: TramInterface.cutPtB.x - 8
                y: TramInterface.cutPtB.y - 8
                z: 2
            }

            Shape {
                id: cutABLine
                visible: TramInterface.cutStep >= 2
                anchors.fill: parent
                z: 1
                ShapePath {
                    strokeColor: "#ff4040"
                    strokeWidth: 4
                    fillColor: "transparent"
                    startX: TramInterface.cutPtA.x
                    startY: TramInterface.cutPtA.y
                    PathLine {
                        relativeX: TramInterface.cutPtB.x - TramInterface.cutPtA.x
                        relativeY: TramInterface.cutPtB.y - TramInterface.cutPtA.y
                    }
                }
            }

            Repeater {
                id: boundaryRepeater
                model: TramInterface.boundaryLineModel

                Shape {
                    smooth: true
                    anchors.fill: parent
                    ShapePath {
                        strokeColor: model.color
                        strokeWidth: model.width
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

            Repeater {
                id: guidanceRepeater
                model: TramInterface.guidanceLineModel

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

            Repeater {
                id: tramRepeater
                model: TramInterface.tramLineModel

                Shape {
                    smooth: true
                    anchors.fill: parent
                    ShapePath {
                        strokeColor: model.color
                        strokeWidth: model.width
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

            Repeater {
                id: previewRepeater
                model: TramInterface.previewLineModel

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

            MouseArea {
                id: tramMouseArea
                anchors.fill: parent

                property int fromX: 0
                property int fromY: 0

                onClicked: {
                    if (cboxIsZoom.checked && TramInterface.zoom === 1) {
                        TramInterface.sX = ((parent.width / 2 - mouseX) / parent.width) * 1.1
                        TramInterface.sY = ((parent.height / 2 - mouseY) / -parent.height) * 1.1
                        TramInterface.zoom = 0.1
                        TramInterface.updateLines()
                    } else {
                        TramInterface.mouseClicked(mouseX, mouseY)
                        if (TramInterface.zoom != 1.0) {
                            TramInterface.zoom = 1.0
                            TramInterface.sX = 0
                            TramInterface.sY = 0
                            TramInterface.updateLines()
                        }
                    }
                }

                onPressed: {
                    fromX = mouseX
                    fromY = mouseY
                }

                onPositionChanged: {
                    TramInterface.mouseDragged(fromX, fromY, mouseX, mouseY)
                    fromX = mouseX
                    fromY = mouseY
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
            text: qsTr("Line: ") + (TramInterface.lineCount > 0 ? (TramInterface.currentLineIndex + 1) : 0)
                  + " / " + TramInterface.lineCount + "  " + TramInterface.currentLineName
        }
        Comp.TextLine {
            text: qsTr("Track: ") + Utils.m_to_ft_string(SettingsManager.vehicle_trackWidth)
        }
        Comp.TextLine {
            text: qsTr("Tram: ") + Utils.m_to_ft_string(TramInterface.tramWidth)
        }
        Comp.TextLine {
            text: qsTr("Seed: ") + Utils.m_to_ft_string(SettingsManager.vehicle_toolWidth)
        }
        Comp.TextLine {
            text: TramInterface.cutStep === 1 ? qsTr("Cut start") :
                  TramInterface.cutStep === 2 ? qsTr("Cut end") :
                  qsTr("Cut: tap start, end, side")
            font.pixelSize: 16
            color: "yellow"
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

        Comp.IconButtonTransparent{
            objectName: "btnSelectCurveBk"
            icon.source: prefix + "/images/ABLineCycleBk.png"
            Layout.alignment: Qt.AlignCenter
            onClicked: TramInterface.cycleBackward()
        }
        Comp.IconButtonTransparent{
            objectName: "btnSelectCurve"
            icon.source: prefix + "/images/ABLineCycle.png"
            Layout.alignment: Qt.AlignCenter
            onClicked: TramInterface.cycleForward()
        }

        Comp.IconButtonTransparent{
            objectName: "btnSwapAB"
            icon.source: prefix + "/images/ABSwapPoints.png"
            Layout.alignment: Qt.AlignCenter
            onClicked: TramInterface.designerSwapSide()
        }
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
            onClicked: TramInterface.designerSetMode((TramInterface.generateMode + 1) % 3)
        }

        Comp.SpinBoxCustomized {
            id: tramPassesSpin
            objectName: "nudPasses"
            editable: true
            from: 1
            to: 99
            value: TramInterface.designerPasses
            text: qsTr("Passes")
            Layout.alignment: Qt.AlignCenter
            onValueModified: TramInterface.designerSetPasses(value)
        }
        Comp.SpinBoxCustomized {
            id: tramStartSpin
            objectName: "nudStartPass"
            editable: true
            from: 0
            to: 99
            value: TramInterface.designerStartPass
            text: qsTr("Start")
            Layout.alignment: Qt.AlignCenter
            onValueModified: TramInterface.designerSetStartPass(value)
        }

        Comp.IconButtonTransparent{
            objectName: "btnAddLines"
            icon.source: prefix + "/images/AddNew.png"
            Layout.alignment: Qt.AlignCenter
            onClicked: TramInterface.addLines()
        }
        Comp.IconButtonTransparent{
            objectName: "btnCancelTouch"
            icon.source: prefix + "/images/HeadlandDeletePoints.png"
            Layout.alignment: Qt.AlignCenter
            onClicked: TramInterface.cancelTouch()
        }

        Comp.IconButtonColor{
            id: cboxIsZoom
            objectName: "cboxIsZoom"
            checkable: true
            icon.source: prefix + "/images/ZoomOGL.png"
            Layout.alignment: Qt.AlignCenter
        }
        Comp.IconButtonTransparent{
            objectName: "btnDeleteAllTrams"
            icon.source: prefix + "/images/Trash.png"
            Layout.alignment: Qt.AlignCenter
            onClicked: TramInterface.deleteAllTrams()
        }

        Comp.SpinBoxCustomized {
            id: tramAlpha
            editable: true
            text: qsTr("Alpha")
            from: 20
            to: 100
            stepSize: 10
            value: SettingsManager.tram_alpha * 100
            Layout.columnSpan: 2
            Layout.alignment: Qt.AlignCenter
            onValueModified: TramInterface.setAlpha(value / 100)
        }

        Comp.IconButtonTransparent{
            objectName: "btnCancel"
            icon.source: prefix + "/images/SwitchOff.png"
            Layout.alignment: Qt.AlignCenter
            onClicked: tramLineDesigner.visible = false
        }
        Comp.IconButtonTransparent{
            objectName: "btnSave"
            icon.source: prefix + "/images/FileSave.png"
            Layout.alignment: Qt.AlignCenter
            onClicked: {
                TramInterface.designerSave()
                tramLineDesigner.visible = false
            }
        }
    }
}
