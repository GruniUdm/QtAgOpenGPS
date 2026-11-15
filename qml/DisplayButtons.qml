// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// The panel with display controls (+, -, 2d/3d etc.
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts
//import Settings
import AOG
import "components" as Comp

Comp.TimedRectangle {
    id: displayButtons
    color: aogInterface.backgroundColor

    // Pan mode is toggled from here, but the map's mouse area lives in
    // MainWindow.qml and needs to read the state, so expose it.
    property alias panEnabled: panButton.checked

    Connections {
        target: mainWindow
        function onHotKeyPressed(index) {
            switch (index) {
            case 11:
                btnZoomOut.clicked()
                break
            case 12:
                btnZoomIn.clicked()
                break
            }
        }
    }

    GridLayout {
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.leftMargin: 5
        anchors.topMargin: 5
        columns: 2
        flow: GridLayout.LeftToRight
        rowSpacing: 6
        columnSpacing: 6

        // --- Ряд 1 ---
        Comp.IconButtonTransparent {
            id: btnTiltDown
            icon.source: prefix + "/images/TiltDown.png"
            onClicked: {
                Backend.tiltDown() // Qt 6.8 MODERN: Direct Q_INVOKABLE call
                displayButtons.resetTimer()
            }
        }
        Comp.IconButtonTransparent {
            id: btnTiltUp
            icon.source: prefix + "/images/TiltUp.png"
            onClicked: {
                Backend.tiltUp() // Qt 6.8 MODERN: Direct Q_INVOKABLE call
                displayButtons.resetTimer()
            }
        }

        // --- Ряд 2 ---
        Comp.IconButtonTransparent {
            id: btnCamera2d
            icon.source: prefix + "/images/Camera2D64.png"
            onClicked: {
                Backend.view2D() // Qt 6.8 MODERN: Direct Q_INVOKABLE call
                displayButtons.resetTimer()
            }
        }
        Comp.IconButtonTransparent {
            id: btnCamera3d
            icon.source: prefix + "/images/Camera3D64.png"
            onClicked: {
                Backend.view3D() // Qt 6.8 MODERN: Direct Q_INVOKABLE call
                displayButtons.resetTimer()
            }
        }

        // --- Ряд 3 ---
        Comp.IconButtonTransparent {
            id: btnCameraNorth2d
            icon.source: prefix + "/images/CameraNorth2D.png"
            onClicked: {
                Backend.normal2D() // Qt 6.8 MODERN: Direct Q_INVOKABLE call
                displayButtons.resetTimer()
            }
        }
        Comp.IconButtonTransparent {
            id: btnCameraNorth3d
            icon.source: prefix + "/images/CameraNorth64.png"
            onClicked: {
                Backend.normal3D() // Qt 6.8 MODERN: Direct Q_INVOKABLE call
                displayButtons.resetTimer()
            }
        }

        // --- Ряд 4 ---
        Comp.IconButtonTransparent {
            id: btnZoomOut
            icon.source: prefix + "/images/ZoomOut48.png"
            onClicked: {
                Backend.zoomOut() // Qt 6.8 MODERN: Direct Q_INVOKABLE call
                displayButtons.resetTimer()
            }
        }
        Comp.IconButtonTransparent {
            id: btnZoomIn
            icon.source: prefix + "/images/ZoomIn48.png"
            onClicked: {
                Backend.zoomIn() // Qt 6.8 MODERN: Direct Q_INVOKABLE call
                displayButtons.resetTimer()
            }
        }

        // --- Ряд 5 ---
        Comp.IconButtonTransparent {
            id: btnWindowDayNight
            icon.source: prefix + "/images/WindowDayMode.png"
            iconChecked: prefix + "/images/WindowNightMode.png"
            checkable: true
            // Threading Phase 1: Display day/night mode
            isChecked: SettingsManager.display_isDayMode
            onCheckedChanged: SettingsManager.display_isDayMode = checked
            onClicked: {
                displayButtons.resetTimer()
                aog.settingsReload() // Qt 6.8 MODERN: Direct Q_INVOKABLE call
            }
        }
        Rectangle {
            id: btnHZ
            width: btnWindowDayNight.width
            height: btnWindowDayNight.height
            radius: 10

            Comp.TextLine {
                anchors.centerIn: parent
                color: "black"
                text: qsTr("Hz ", "abbreviation for Hertz")
                      + Number(Backend.fixFrame.hz).toLocaleString(Qt.locale(), 'f', 1)
            }
        }

        // --- Ряд 6 ---
        Comp.IconButtonTransparent {
            id: btnBrightnessDown
            icon.source: prefix + "/images/BrightnessDn.png"
            visible: SettingsManager.display_isBrightnessOn
            onClicked: {
                BrightnessController.brightnessDown()
                displayButtons.resetTimer()
            }
        }
        Comp.IconButtonTransparent {
            id: btnBrightnessUp
            icon.source: prefix + "/images/BrightnessUp.png"
            visible: SettingsManager.display_isBrightnessOn
            onClicked: {
                BrightnessController.brightnessUp()
                displayButtons.resetTimer()
            }
        }

        // --- Ряд 7 ---
        Comp.IconButtonTransparent {
            id: panButton
            icon.source: prefix + "/images/Pan.png"
            iconChecked: prefix + "/images/SwitchOff.png"
            checkable: true
            visible: !noGPS.visible
            onClicked: {
                if (!checked) {
                    // Leaving pan mode recentres the map on the vehicle.
                    fieldView.resetPan()
                }
                displayButtons.resetTimer()
            }
        }
        Comp.IconButtonTransparent {
            id: toggleButtons
            icon.source: prefix + "/images/MenuHideShow.png"
            visible: Backend.isJobStarted
            onClicked: {
                leftColumn.visible = !leftColumn.visible
                displayButtons.resetTimer()
            }
        }
    }
}
