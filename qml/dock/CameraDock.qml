// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
// Docked (right half) copy of IPCamera popup content.
import QtQuick
import QtQuick.Window
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia
import AOG
import ".."
import "../components" as Comp

Item {
    id: cameraDock

    function loadCam1() {
        mediaPlayer.stop()
        if (!mediaPlayer.videoSink)
            mediaPlayer.videoSink = videoOutput.videoSink
        mediaPlayer.source = SettingsManager.cam_camLink
        mediaPlayer.play()
    }

    onVisibleChanged: {
        if (visible)
            loadCam1()
        else
            mediaPlayer.stop()
    }

    Rectangle {
        id: cameraData
        anchors.fill: parent
        color: aogInterface.backgroundColor

        RtspVideoPlayer {
            id: mediaPlayer
            onErrorStringChanged: {
                if (mediaPlayer.errorString)
                    console.log("RtspVideoPlayer error:", mediaPlayer.errorString)
            }
        }

        VideoOutput {
            id: videoOutput
            anchors.fill: parent
            fillMode: VideoOutput.PreserveAspectCrop
            Component.onCompleted: mediaPlayer.videoSink = videoOutput.videoSink
        }

        Comp.CameraLatencyOverlay {
            id: latencyOverlay
            anchors.fill: parent
        }

        MouseArea {
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            onPressAndHold: contextMenu.popup()
            onClicked: contextMenu.visible = !contextMenu.visible

            Menu {
                id: contextMenu
                MenuItem {
                    text: qsTr("Open URL")
                    onTriggered: urlInputDialog.open()
                }
                MenuItem {
                    text: qsTr("Load cam1")
                    onTriggered: loadCam1()
                }
                MenuItem {
                    text: qsTr("Latency test")
                    checkable: true
                    onTriggered: latencyOverlay.active = checked
                }
                MenuItem {
                    text: mediaPlayer.playing ? qsTr("Stop") : qsTr("Play")
                    onTriggered: {
                        if (mediaPlayer.playing) mediaPlayer.stop()
                        else mediaPlayer.play()
                    }
                }
                MenuItem {
                    text: qsTr("Close")
                    onTriggered: { mediaPlayer.stop(); mainWindow.closeRightView() }
                }
            }
        }

        Popup {
            id: urlInputDialog
            anchors.centerIn: parent
            ColumnLayout {
                Comp.KeyboardTextField {
                    id: urlInput
                    placeholderText: qsTr("RTSP URL")
                    text: SettingsManager.cam_camLink
                    Layout.minimumWidth: 300
                }
                RowLayout {
                    Button {
                        text: qsTr("Open")
                        onClicked: {
                            SettingsManager.cam_camLink = urlInput.text
                            loadCam1()
                            urlInputDialog.close()
                        }
                    }
                    Button {
                        text: qsTr("Cancel")
                        onClicked: urlInputDialog.close()
                    }
                }
            }
        }
    }
}
