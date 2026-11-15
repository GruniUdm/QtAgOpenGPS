// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Line Drawer - Create AB Lines and Curves from Boundary
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts
import QtQuick.Shapes

import ".."
import "../components" as Comp
import AOG

Popup {
    id: lineDrawer
    width: parent.width
    height: parent.height
    closePolicy: Popup.NoAutoClose

    function show() {
        lineDrawer.visible = true
        TracksInterface.load()
    }

    onVisibleChanged: {
        if (visible) {
            TracksInterface.load()
        } else {
            TracksInterface.close()
        }
    }

    Connections {
        target: trackRenderer

        function onWidthChanged() {
            TracksInterface.viewportWidth = trackRenderer.width
            TracksInterface.updateLines()
        }

        function onHeightChanged() {
            TracksInterface.viewportHeight = trackRenderer.height
            TracksInterface.updateLines()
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
            id: trackRenderer
            objectName: "trackRenderer"
            anchors.verticalCenter: parent.verticalCenter
            anchors.horizontalCenter: parent.horizontalCenter

            width: parent.width > parent.height ? parent.height : parent.width
            height: width
            color: "black"
            clip: true

            Comp.SatelliteUnderlay {
                shown: lineDrawer.visible
                zoom: TracksInterface.zoom
                sX: TracksInterface.sX
                sY: TracksInterface.sY
            }

            Rectangle {
                id: a_rect
                visible: TracksInterface.showa
                width: 24
                height: 24
                radius: 12
                color: "#ff0000"
                x: TracksInterface.apoint.x - 12
                y: TracksInterface.apoint.y - 12
                z: 1
            }

            Rectangle {
                id: b_rect
                visible: TracksInterface.showb
                width: 24
                height: 24
                radius: 12
                color: "#00E5F3"
                x: TracksInterface.bpoint.x - 12
                y: TracksInterface.bpoint.y - 12
                z: 1
            }

            Rectangle {
                id: vehicle_point
                visible: true
                width: 24
                height: 24
                radius: 12
                color: "#f33033"
                x: TracksInterface.vehiclePoint.x - 12
                y: TracksInterface.vehiclePoint.y - 12
            }

            Repeater {
                id: boundaryRepeater
                model: TracksInterface.boundaryLineModel

                Shape {
                    smooth: true
                    anchors.fill: parent

                    ShapePath {
                        id: shapePath
                        strokeColor: model.color
                        strokeWidth: model.width
                        fillColor: "transparent"
                        startX: model.points[0].x
                        startY: model.points[0].y
                        scale: Qt.size(1, 1)
                        joinStyle: ShapePath.RoundJoin

                        PathPolyline {
                            id: ps
                            path: model.points
                        }
                    }
                }
            }

            Shape {
                id: currentTrackShape
                visible: TracksInterface.zoom === 1.0 && TracksInterface.isTrackVisible && TracksInterface.currentTrackLine && TracksInterface.currentTrackLine.length > 1
                anchors.fill: parent
                ShapePath {
                    id: currentTrackShapePath
                    strokeColor: "#4AF74A"
                    strokeWidth: 4
                    fillColor: "transparent"
                    startX: TracksInterface.currentTrackLine && TracksInterface.currentTrackLine.length > 0 ? TracksInterface.currentTrackLine[0].x : 0
                    startY: TracksInterface.currentTrackLine && TracksInterface.currentTrackLine.length > 0 ? TracksInterface.currentTrackLine[0].y : 0
                    joinStyle: ShapePath.RoundJoin

                    PathPolyline {
                        id: currentTrackPolyLine
                        path: TracksInterface.currentTrackLine ? TracksInterface.currentTrackLine : []
                    }
                }
            }

            MouseArea {
                id: trackMouseArea
                anchors.fill: parent

                property int fromX: 0
                property int fromY: 0

                onClicked: {
                    if (cboxIsZoom.checked && TracksInterface.zoom === 1) {
                        TracksInterface.sX = ((parent.width / 2 - mouseX) / parent.width) * 1.1
                        TracksInterface.sY = ((parent.height / 2 - mouseY) / -parent.height) * 1.1
                        TracksInterface.zoom = 0.1
                        TracksInterface.updateLines()
                    } else {
                        TracksInterface.mouseClicked(mouseX, mouseY)
                        if (TracksInterface.zoom !== 1.0) {
                            TracksInterface.zoom = 1.0
                            TracksInterface.sX = 0
                            TracksInterface.sY = 0
                            TracksInterface.updateLines()
                        }
                    }
                }

                onPressed: {
                    fromX = mouseX
                    fromY = mouseY
                }
            }
        }
    }

    Comp.TopLine {
        id: topLine
        titleText: TracksInterface.sliceCount === 0 ? qsTr("Click 1st point on Boundary") :
                   TracksInterface.sliceCount === 1 ? qsTr("Click 2nd point on Boundary") :
                   TracksInterface.sliceCount >= 2 ? qsTr("Ready - Choose AB Line or Curve") : qsTr("Click 2 points on the Boundary to Begin")
    }

    GridLayout {
        id: buttons
        anchors.bottom: parent.bottom
        anchors.top: topLine.bottom
        anchors.right: parent.right
        anchors.margins: 10
        flow: Grid.LeftToRight
        columns: 2
        rows: 10

        Comp.IconButtonTransparent {
            objectName: "btnBLength"
            icon.source: prefix + "/images/APlusPlusB.png"
            Layout.alignment: Qt.AlignCenter
            onClicked: TracksInterface.blength()
        }
        Comp.IconButtonTransparent {
            objectName: "btnALength"
            icon.source: prefix + "/images/APlusPlusA.png"
            Layout.alignment: Qt.AlignCenter
            onClicked: TracksInterface.alength()
        }
        Comp.IconButtonTransparent {
            icon.source: prefix + "/images/ABTrackCurve.png"
            Layout.alignment: Qt.AlignCenter
            onClicked: {
                TracksInterface.curveLine = true
            }
        }
        Comp.IconButtonTransparent {
            icon.source: prefix + "/images/ABTrackAB.png"
            Layout.alignment: Qt.AlignCenter
            onClicked: {
                TracksInterface.curveLine = false
            }
        }
        Comp.IconButtonTransparent {
            icon.source: prefix + "/images/Boundary.png"
            Layout.columnSpan: 2
            Layout.alignment: Qt.AlignCenter
            onClicked: TracksInterface.createBoundaryCurve()
        }

        Comp.IconButtonTransparent {
            id: cboxIsZoom
            objectName: "cboxIsZoom"
            checkable: true
            icon.source: prefix + "/images/ZoomOGL.png"
            Layout.alignment: Qt.AlignCenter
        }

        Comp.IconButtonTransparent {
            objectName: "btnDeletePoints"
            icon.source: prefix + "/images/HeadlandReset.png"
            Layout.alignment: Qt.AlignCenter
            onClicked: TracksInterface.cancelTouch()
        }

        Comp.IconButtonTransparent {
            icon.source: prefix + "/images/ABLineCycleBk.png"
            Layout.alignment: Qt.AlignCenter
            onClicked: TracksInterface.cycleBackward()
        }
        Comp.IconButtonTransparent {
            icon.source: prefix + "/images/ABLineCycle.png"
            Layout.alignment: Qt.AlignCenter
            onClicked: TracksInterface.cycleForward()
        }
        Comp.IconButtonTransparent {
            icon.source: prefix + "/images/TrackVisible.png"
            Layout.alignment: Qt.AlignCenter
            onClicked: TracksInterface.setTrackVisible(!TracksInterface.isTrackVisible)
        }
        Comp.IconButtonTransparent {
            icon.source: prefix + "/images/Trash.png"
            Layout.alignment: Qt.AlignCenter
            onClicked: TracksInterface.deleteTrack()
        }
        Comp.IconButtonTransparent {
            icon.source: prefix + "/images/Time.png"
            Layout.alignment: Qt.AlignCenter
            onClicked: {
                var time = Qt.formatDateTime(new Date(), "dd.MM.yyyy HH:mm:ss")
                newLine.text += " " + time
            }
        }

        Text {
            text: TracksInterface.trackCount > 0 ? "%1/%2".arg(TracksInterface.currentTrackIndex + 1).arg(TracksInterface.trackCount) : "0/0"
            Layout.alignment: Qt.AlignCenter
        }

        Rectangle {
            id: curveNameInput
            Layout.columnSpan: 2
            Layout.fillWidth: true
            Layout.margins: 4
            color: "ghostwhite"
            border.color: "darkgray"
            border.width: 1
            height: 40
            Comp.KeyboardTextInput{
                id: newLine
                objectName: "drawerCurveName"
                anchors.fill: parent
                anchors.margins: 4
                text: TracksInterface.trackName
                onTextChanged: TracksInterface.trackName = text
            }
        }

        Comp.IconButtonTransparent {
            icon.source: prefix + "/images/Cancel64.png"
            Layout.alignment: Qt.AlignCenter
            onClicked: {
                TracksInterface.cancelTrackCreation()
                lineDrawer.visible = false
            }
        }

        Comp.IconButtonTransparent {
            objectName: "btnDrawerSave"
            icon.source: prefix + "/images/OK64.png"
            onClicked: {
                TracksInterface.trackName = newLine.text
                TracksInterface.curveLine?TracksInterface.createCurve():TracksInterface.createABLine()
                TracksInterface.saveExit()
            }
            Layout.alignment: Qt.AlignCenter
        }
    }
}
