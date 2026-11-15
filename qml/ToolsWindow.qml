// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// The "Tools" button on main screen
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
//import Settings
import AOG
// Interface import removed - now QML_SINGLETON
import "components" as Comp
import "wizards" as Wiz

//Item{
//    id: toolsWindowItem
//    visible: false
//    height: mainWindow.height
    Drawer {
        id: toolsMenu
        width: 270 * theme.scaleWidth
        height: mainWindow.height
        modal: true
//        onVisibleChanged: if (visible === false){
//                             toolsWindowItem.visible = false
//                          }

        contentItem: Rectangle{
            id: toolsMenuContent
            anchors.fill: parent
            height: toolsMenu.height
            color: aogInterface.blackDayWhiteNight
        }

            Grid {
                id: toolsGrid
                height: childrenRect.height
                width: childrenRect.width
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.topMargin: 5
                spacing: 10
                flow: Grid.TopToBottom
                rows: 8
                columns: 1

            Comp.IconButtonTextBeside {
                id: wizards
                icon.source: prefix + "/images/WizardWand.png"
                text: qsTr("Wizards")
                onClicked: wizardMenu.visible = !wizardMenu.visible
                visible: true //todo later
            }

            Comp.IconButtonTextBeside {
                id: charts
                icon.source: prefix + "/images/Chart.png"
                text: qsTr("Charts")
                onClicked: chartsMenu.visible = !chartsMenu.visible
                visible: true
            }

            Comp.IconButtonTextBeside{
                text: qsTr("All Settings")
                icon.source: prefix + "/images/ScreenShot.png"
                onClicked: {
                    toolsMenu.visible = false
                    allSettings.open()
                }
                visible: true
            }

            Comp.IconButtonTextBeside {
                id: smABCurve
                icon.source: prefix + "/images/ABSmooth.png"
                text: qsTr("Smooth AB Curve")
                visible: SettingsManager.feature_isABSmoothOn
                enabled: !!Backend.isJobStarted && TracksInterface.idx > -1
                onClicked: {
                    if (!Backend.isJobStarted) {
                        aogInterface.timedMessage(2000, qsTr("Field Not Open"), qsTr("Start a new field"))
                    } else if (TracksInterface.idx < 0) {
                        aogInterface.timedMessage(2000, qsTr("Curve Not On"), qsTr("Turn AB Curve on"))
                    } else {
                        smoothABDialog.show()
                        toolsMenu.visible = false
                    }
                }
            }

            Comp.IconButtonTextBeside {
                id: delContourPaths
                icon.source: prefix + "/images/TrashContourRef.png"
                text: qsTr("Delete Contour Paths")
                // Threading Phase 1: Contour hide feature visibility
                visible: SettingsManager.feature_isHideContourOn
            }

            Comp.IconButtonTextBeside {
                id: webcam
                icon.source: prefix + "/images/Webcam.png"
                text: qsTr("IP Camera")
                visible: SettingsManager.feature_isWebCamOn === true
                onClicked: { mainWindow.toggleRightView("camera"); toolsMenu.close() }
            }

            Comp.IconButtonTextBeside {
                id: offsetFix
                icon.source: prefix + "/images/YouTurnReverse.png" // this is horrible. This has nothing to do with YouTurnReverse.
                text: qsTr("Offset Fix")
                // Threading Phase 1: Offset fix feature visibility
                visible: SettingsManager.feature_isOffsetFixOn
                enabled: Backend.isJobStarted
                onClicked: {
                    if (!Backend.isJobStarted) {
                        aogInterface.timedMessage(2000, qsTr("Field Not Open"), qsTr("Start a new field"))
                    } else {
                        offsetFixDialog.show()
                        toolsMenu.visible = false
                    }
                }
            }
        }


        Drawer {
            id: wizardMenu
            width: 270 * theme.scaleWidth
            height: mainWindow.height
            modal: true

            contentItem: Rectangle{
                id: wizardMenuContent
                anchors.fill: parent
                height: wizardMenu.height
                color: aogInterface.blackDayWhiteNight
            }

            Grid {
                id: grid2
                height: childrenRect.height
                width: childrenRect.width
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.topMargin: 5
                spacing: 10
                flow: Grid.TopToBottom
                rows: 2
                columns: 1

            Comp.IconButtonTextBeside{
                id: wasWiz
                text: qsTr("Was Wizard")
                onClicked: { wizardMenu.visible = false, toolsMenu.visible = false, wasWizard.show()}
            }

            Comp.IconButtonTextBeside{
                id: steerWiz
                icon.source: prefix + "/images/AutoSteerOn.png"
                text: qsTr("Steer Wizard")
                onClicked: { wizardMenu.visible = false, toolsMenu.visible = false, steerWizard.show()}
            }
        }
    }
    Drawer {
        id: chartsMenu
        width: 270 * theme.scaleWidth
        height: mainWindow.height
        modal: true
//        onVisibleChanged: if (visible === false){ AutoSteerOn.png
//                             toolsWindowItem.visible = false
//                          }

        contentItem: Rectangle{
            id: chartsMenuContent
            anchors.fill: parent
            height: chartsMenu.height
            color: aogInterface.blackDayWhiteNight
        }

        Grid {
            id: chartsGrid
            height: childrenRect.height
            width: childrenRect.width
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.topMargin: 5
            spacing: 10
            flow: Grid.TopToBottom
            rows: 8
            columns: 1

            Comp.IconButtonTextBeside{
                id: steerChart
                text: qsTr("Steer Chart")
                icon.source: prefix + "/images/AutoSteerOn.png"
                onClicked: chartsMenu.visible = !chartsMenu.visible, toolsMenu.visible = false, steerCharta.show(), toolsMenu.visible = false
                visible: true
            }
            Comp.IconButtonTextBeside{
                id: headingChart
                text: qsTr("Heading Chart")
                onClicked: chartsMenu.visible = !chartsMenu.visible, toolsMenu.visible = false, headingCharta.show()
                icon.source: prefix + "/images/Config/ConS_SourcesHeading.png"

            }
            Comp.IconButtonTextBeside{
                id: xteChart
                text: qsTr("XTE Chart")
                icon.source: prefix + "/images/AutoManualIsAuto.png"
                onClicked: chartsMenu.visible = !chartsMenu.visible, toolsMenu.visible = false, xteCharta.show()
                visible: true
            }
            Comp.IconButtonTextBeside{
                id: rollChart
                text: qsTr("Roll Chart")
                icon.source: prefix + "/images/Config/ConDa_InvertRoll.png"
            }
            Comp.IconButtonTextBeside{
                id: upmChart
                text: qsTr("UPM Chart")
                icon.source: prefix + "/images/spray2.png"
                onClicked: chartsMenu.visible = !chartsMenu.visible, toolsMenu.visible = false, rateChart.show()
                visible: true
            }
            Comp.IconButtonTextBeside{
                id: yieldChartBtn
                text: qsTr("Yield Chart")
                icon.source: prefix + "/images/yield.png"
                onClicked: chartsMenu.visible = !chartsMenu.visible, toolsMenu.visible = false, yieldChart.show()
                visible: true
            }
        }
    }

}
