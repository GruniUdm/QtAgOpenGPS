// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Steering Configuration Wizard
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts
import QtQuick.Effects
import AOG

import ".."
import "../components"
import "../steerconfig"
Dialog {
    id: steerWizardDialog
    visible: false
    height: 500 * theme.scaleHeight
    width: 700 * theme.scaleWidth
    anchors.centerIn: parent
    modal: true

    property int currentPage: 0
    readonly property int totalPages: 13

    function show() {
        steerWizardDialog.visible = true
        steerWizardDialog.currentPage = 0
    }

    function closeWizard() {
        VehicleInterface.isInFreeDriveMode = false
        VehicleInterface.driveFreeSteerAngle = 0
        steerWizardDialog.currentPage = 0
        steerWizardDialog.visible = false
    }

    onVisibleChanged: {
        if (!visible) {
            VehicleInterface.isInFreeDriveMode = false
            VehicleInterface.driveFreeSteerAngle = 0
            currentPage = 0
        }
    }

    function nextPage() {
        if (currentPage < totalPages - 1) {
            currentPage++
        }
    }

    function prevPage() {
        if (currentPage > 0) {
            currentPage--
        }
    }

    Rectangle {
        id: backRectangle
        color: aogInterface.backgroundColor
        anchors.fill: parent

        TopLine {
            id: steerWizardTopLine
            onBtnCloseClicked: steerWizardDialog.closeWizard()
            titleText: qsTr("Steering Wizard")
        }

        ProgressBar {
            id: progBar
            anchors.top: steerWizardTopLine.bottom
            from: 0
            to: steerWizardDialog.totalPages - 1
            value: steerWizardDialog.currentPage
            width: parent.width*0.8
            height: 15 * theme.scaleHeight
            Layout.margins: 5
            background: Rectangle {
                color: aogInterface.backgroundColor
                radius: 4
                border.color: "lightgray"
                border.width: 1
            }
        }

        Rectangle {
            id: wizardContent
            border.color: aogInterface.blackDayWhiteNight
            border.width: 2
            anchors.top: progBar.bottom
            anchors.left: parent.left
            anchors.bottom: bottomPanel.top
            anchors.bottomMargin: 5 * theme.scaleHeight
            width: parent.width*0.8

            ColumnLayout {
                id: mainLayout
                anchors.fill: parent
                spacing: 5

                Rectangle {
                    id: mainPanel
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    color: aogInterface.backgroundColor
                    border.color: aogInterface.blackDayWhiteNight
                    border.width: 1

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 5

                        // Page content
                        StackLayout {
                            id: pageStack
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            currentIndex: steerWizardDialog.currentPage
                            onCurrentIndexChanged: {
                                if (steerWizardDialog.currentPage === 0) steerWizardTopLine.titleText =  qsTr("Steering Wizard");
                                if (steerWizardDialog.currentPage === 1) steerWizardTopLine.titleText =  qsTr("Wheelbases Dimensions");
                                if (steerWizardDialog.currentPage === 2) steerWizardTopLine.titleText =  qsTr("Antenna Settings");
                                if (steerWizardDialog.currentPage === 3) steerWizardTopLine.titleText =  qsTr("Hardware Configuration");
                                if (steerWizardDialog.currentPage === 4) steerWizardTopLine.titleText =  qsTr("Sensor Type");
                                if (steerWizardDialog.currentPage === 5) steerWizardTopLine.titleText =  qsTr("Wheel Angle Sensor");
                                if (steerWizardDialog.currentPage === 6) steerWizardTopLine.titleText =  qsTr("Smart WAS");
                                if (steerWizardDialog.currentPage === 7) steerWizardTopLine.titleText =  qsTr("CPD Settings");
                                if (steerWizardDialog.currentPage === 8) steerWizardTopLine.titleText =  qsTr("Ackermann Settings");
                                if (steerWizardDialog.currentPage === 9) steerWizardTopLine.titleText =  qsTr("PWM Settings");
                                if (steerWizardDialog.currentPage === 10) steerWizardTopLine.titleText =  SettingsManager.vehicle_isStanleyUsed ? qsTr("Stanley Controller") : qsTr("Pure Pursuit Controller");
                                if (steerWizardDialog.currentPage === 11) steerWizardTopLine.titleText =  qsTr("IMU / Roll Settings");
                                if (steerWizardDialog.currentPage === 12) steerWizardTopLine.titleText =  qsTr("Test Steering");
                            }

                            // Page 0: Start
                            Item {
                                id: pageStart
                                ColumnLayout {
                                    anchors.centerIn: parent
                                    spacing: 20
                                    Text {
                                        text: qsTr("Auto Steer Configuration")
                                        font.bold: true
                                        font.pixelSize: 20
                                        Layout.alignment: Qt.AlignHCenter
                                    }
                                    Text {
                                        text: qsTr("Follow the wizard steps to configure your steering system")
                                        wrapMode: Text.WordWrap
                                        width: 300
                                        horizontalAlignment: Text.AlignHCenter
                                    }
                                    IconButton {
                                        text: qsTr("Start Wizard")
                                        icon.source: prefix + "/images/OK64.png"
                                        onClicked: steerWizardDialog.nextPage()
                                        Layout.alignment: Qt.AlignHCenter
                                    }
                                }
                            }

                            // Page 1: Wheelbase + Track Width
                            Item {
                                id: pageWheelbaseDimensions
                                RowLayout {
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 10 * theme.scaleWidth

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 10 * theme.scaleHeight

                                        Text { text: qsTr("Wheelbase (m)") }
                                        SpinBoxOneDecimal {
                                            id: wheelbaseSpin
                                            from: 0.5
                                            to: 20
                                            boundValue: SettingsManager.vehicle_wheelbase
                                            onValueModified: SettingsManager.vehicle_wheelbase = value
                                        }

                                        Text { text: qsTr("Track Width (m)") }
                                        SpinBoxOneDecimal {
                                            id: trackWidthSpin
                                            from: 0.5
                                            to: 20
                                            boundValue: SettingsManager.vehicle_trackWidth
                                            onValueModified: SettingsManager.vehicle_trackWidth = value
                                        }

                                        Item { Layout.fillHeight: true }
                                    }

                                    Image {
                                        source: prefix + "/images/RadiusWheelBase.png"
                                        Layout.preferredWidth: 260 * theme.scaleWidth
                                        Layout.fillHeight: true
                                        fillMode: Image.PreserveAspectFit
                                    }
                                }
                            }

                            // Page 2: Antenna
                            Item {
                                id: pageAntenna
                                RowLayout {
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 10 * theme.scaleWidth

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 10 * theme.scaleHeight

                                        Text { text: qsTr("Antenna Pivot (m)") }
                                        SpinBoxOneDecimal {
                                            id: antennaPivotSpin
                                            from: 0
                                            to: 5
                                            boundValue: SettingsManager.vehicle_antennaPivot
                                            onValueModified: SettingsManager.vehicle_antennaPivot = value
                                        }

                                        Text { text: qsTr("Antenna Height (m)") }
                                        SpinBoxOneDecimal {
                                            id: antennaHeightSpin
                                            from: 0
                                            to: 10
                                            boundValue: SettingsManager.vehicle_antennaHeight
                                            onValueModified: SettingsManager.vehicle_antennaHeight = value
                                        }

                                        Text { text: qsTr("Antenna Offset (m)") }
                                        SpinBoxOneDecimal {
                                            id: antennaOffsetSpin
                                            from: -5
                                            to: 5
                                            boundValue: SettingsManager.vehicle_antennaOffset
                                            onValueModified: SettingsManager.vehicle_antennaOffset = value
                                        }

                                        Item { Layout.fillHeight: true }
                                    }

                                    Image {
                                        source: prefix + "/images/AntennaTractor.png"
                                        Layout.preferredWidth: 260 * theme.scaleWidth
                                        Layout.fillHeight: true
                                        fillMode: Image.PreserveAspectFit
                                    }
                                }
                            }

                            // Page 3: Hardware Config
                            Item {
                                id: pageHardware
                                RowLayout {
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 20 * theme.scaleWidth

                                    // Левая колонка: ComboBox'ы
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        spacing: 10 * theme.scaleHeight

                                        Text { text: qsTr("Motor Driver") }
                                        ComboBox {
                                            id: motorDriverCombo
                                            model: ["IBT2", "Cytron"]
                                            currentIndex: (SettingsManager.ardSteer_setting0 & 16) ? 1 : 0
                                            onCurrentIndexChanged: {
                                                var sett = SettingsManager.ardSteer_setting0
                                                if (currentIndex === 1) sett |= 16
                                                else sett &= ~16
                                                SettingsManager.ardSteer_setting0 = sett
                                                sendUdptimer.running = true
                                            }
                                            Layout.preferredWidth: 180 * theme.scaleWidth
                                        }

                                        Text { text: qsTr("A/D Converter") }
                                        ComboBox {
                                            id: adcConverterCombo
                                            model: ["Differential", "Single"]
                                            currentIndex: (SettingsManager.ardSteer_setting0 & 8) ? 1 : 0
                                            onCurrentIndexChanged: {
                                                var sett = SettingsManager.ardSteer_setting0
                                                if (currentIndex === 1) sett |= 8
                                                else sett &= ~8
                                                SettingsManager.ardSteer_setting0 = sett
                                                sendUdptimer.running = true
                                            }
                                            Layout.preferredWidth: 180 * theme.scaleWidth
                                        }

                                        Text { text: qsTr("Steer Enable") }
                                        ComboBox {
                                            id: steerEnableCombo
                                            model: ["None", "Switch", "Button"]
                                            currentIndex: (SettingsManager.ardSteer_setting0 & 32) ? 1 : ((SettingsManager.ardSteer_setting0 & 64) ? 2 : 0)
                                            onCurrentIndexChanged: {
                                                var sett = SettingsManager.ardSteer_setting0
                                                sett &= ~(32 | 64)
                                                if (currentIndex === 1) sett |= 32
                                                else if (currentIndex === 2) sett |= 64
                                                SettingsManager.ardSteer_setting0 = sett
                                                sendUdptimer.running = true
                                            }
                                            Layout.preferredWidth: 180 * theme.scaleWidth
                                        }

                                        Item { Layout.fillHeight: true }
                                    }

                                    ColumnLayout {
                                        Layout.fillHeight: true
                                        spacing: 10 * theme.scaleHeight

                                        CheckBox {
                                            text: qsTr("Invert WAS")
                                            checked: SettingsManager.ardSteer_setting0 & 1
                                            onCheckedChanged: {
                                                var sett = SettingsManager.ardSteer_setting0
                                                if (checked) sett |= 1
                                                else sett &= ~1
                                                SettingsManager.ardSteer_setting0 = sett
                                                sendUdptimer.running = true
                                            }
                                        }

                                        CheckBox {
                                            text: qsTr("Invert Steer")
                                            checked: SettingsManager.ardSteer_setting0 & 4
                                            onCheckedChanged: {
                                                var sett = SettingsManager.ardSteer_setting0
                                                if (checked) sett |= 4
                                                else sett &= ~4
                                                SettingsManager.ardSteer_setting0 = sett
                                                sendUdptimer.running = true
                                            }
                                        }

                                        CheckBox {
                                            text: qsTr("Invert Relays")
                                            checked: SettingsManager.ardSteer_setting0 & 2
                                            onCheckedChanged: {
                                                var sett = SettingsManager.ardSteer_setting0
                                                if (checked) sett |= 2
                                                else sett &= ~2
                                                SettingsManager.ardSteer_setting0 = sett
                                                sendUdptimer.running = true
                                            }
                                        }

                                        Item { Layout.fillHeight: true }
                                    }
                                }
                            }

                            // Page 4: Sensor Type
                            Item {
                                id: pageSensor
                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 10 * theme.scaleHeight

                                    CheckBox {
                                        id: chkEncoder
                                        text: qsTr("Encoder")
                                        checked: SettingsManager.ardSteer_setting0 & 128
                                        onCheckedChanged: {
                                            if (checked) {
                                                chkPressure.checked = false
                                                chkCurrent.checked = false
                                            }
                                            var sett = SettingsManager.ardSteer_setting0
                                            if (checked) sett |= 128
                                            else sett &= ~128
                                            SettingsManager.ardSteer_setting0 = sett
                                            sendUdptimer.running = true
                                        }
                                    }

                                    CheckBox {
                                        id: chkPressure
                                        text: qsTr("Pressure Sensor")
                                        checked: SettingsManager.ardSteer_setting1 & 2
                                        onCheckedChanged: {
                                            if (checked) {
                                                chkEncoder.checked = false
                                                chkCurrent.checked = false
                                            }
                                            var sett = SettingsManager.ardSteer_setting1
                                            if (checked) sett |= 2
                                            else sett &= ~2
                                            SettingsManager.ardSteer_setting1 = sett
                                            sendUdptimer.running = true
                                        }
                                    }

                                    CheckBox {
                                        id: chkCurrent
                                        text: qsTr("Current Sensor")
                                        checked: SettingsManager.ardSteer_setting1 & 4
                                        onCheckedChanged: {
                                            if (checked) {
                                                chkEncoder.checked = false
                                                chkPressure.checked = false
                                            }
                                            var sett = SettingsManager.ardSteer_setting1
                                            if (checked) sett |= 4
                                            else sett &= ~4
                                            SettingsManager.ardSteer_setting1 = sett
                                            sendUdptimer.running = true
                                        }
                                    }

                                    CheckBox {
                                        text: qsTr("Danfoss Valve")
                                        checked: SettingsManager.ardSteer_setting1 & 1
                                        onCheckedChanged: {
                                            var sett = SettingsManager.ardSteer_setting1
                                            if (checked) sett |= 1
                                            else sett &= ~1
                                            SettingsManager.ardSteer_setting1 = sett
                                            sendUdptimer.running = true
                                        }
                                    }

                                    RowLayout {
                                        Text { text: qsTr("Turn Counts:") }
                                        SpinBox {
                                            id: maxPulseSpin
                                            from: 1
                                            to: 255
                                            value: SettingsManager.ardSteer_maxPulseCounts
                                            onValueModified: {
                                                SettingsManager.ardSteer_maxPulseCounts = value
                                                sendUdptimer.running = true
                                            }
                                        }
                                    }

                                    Item { Layout.fillHeight: true }
                                }
                            }

        // WAS Settings (right panel)
                            Item {
                                id: pageWAS
                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 10 * theme.scaleHeight

                                    RowLayout {
                                        Text { text: qsTr("WAS Offset:") }
                                        Text { text: SettingsManager.as_wasOffset }
                                    }

                                    RowLayout {
                                        Text { text: qsTr("Counts Per Degree:") }
                                        Text { text: SettingsManager.as_countsPerDegree }
                                    }

                                    RowLayout {
                                        Text { text: qsTr("Ackermann:") }
                                        Text { text: SettingsManager.as_ackerman }
                                    }

                                    Text {
                                        text: qsTr("Turn steering wheel full left, then right to center. Click Zero WAS when centered.")
                                        wrapMode: Text.WordWrap
                                        font.pixelSize: 12
                                    }

                                    Text {
                                        text: qsTr("Drive straight forward and Touch Zero")
                                        wrapMode: Text.WordWrap
                                        font.pixelSize: 12
                                        font.bold: true
                                    }

                                    RowLayout {
                                        IconButton {
                                            text: qsTr("Zero WAS")
                                            icon.source: prefix + "/images/SteerZeroSmall.png"
                                            onClicked: {
                                                let newOffset = SettingsManager.as_wasOffset - SettingsManager.as_countsPerDegree * ModuleComm.actualSteerAngleDegrees;
                                                if (Math.abs(newOffset) > 3900) {
                                                    timedMessage.addMessage(2000, qsTr("Exceeded Range"), qsTr("Excessive Steer Angle - Cannot Zero"));
                                                } else {
                                                    SettingsManager.as_wasOffset = newOffset;
                                                    sendUdptimer.running = true;
                                                }
                                            }
                                        }
                                        IconButton {
                                            text: qsTr("Reset")
                                            icon.source: prefix + "/images/Trash.png"
                                            onClicked: {
                                                SettingsManager.as_wasOffset = 0
                                                sendUdptimer.running = true
                                            }
                                        }
                                    }
                                    Item { Layout.fillHeight: true }
                                }
                            }

                            // Page 6: smartWAS Settings
                            Item {
                                id: smartWAS

                                onVisibleChanged: {if (visible){ SteerConfig.startDataCollection()}
                                    else {SteerConfig.stopDataCollection()}}

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 10 * theme.scaleHeight

                                    Text {
                                        text: qsTr("Smart WAS Calibration")
                                        font.bold: true
                                        font.pixelSize: 13
                                    }

                                    Text {
                                        text: (SteerConfig.hasValidRecommendation?qsTr("Ready for Calibration"):(SteerConfig.sampleCount>=200?qsTr("Low Confidence"):qsTr("Collecting Data")))
                                        font.pixelSize: 11
                                        color: (SteerConfig.hasValidRecommendation?"darkGreen":(SteerConfig.sampleCount>=200?"orange":"red"))
                                    }

                                    RowLayout {
                                        Text {
                                            text: qsTr("Samples: %1").arg(SteerConfig.sampleCount)
                                            font.pixelSize: 11
                                        }
                                        Text {
                                            text: qsTr("Confidence: %1%").arg(Math.round(SteerConfig.confidenceLevel * 100) / 100)
                                            font.pixelSize: 11
                                        }
                                    }

                                    RowLayout {
                                        IconButtonTransparent{
                                            icon.source: prefix + "/images/Trash.png"
                                            onClicked: SteerConfig.smartCalLabelClick()
                                        }
                                        IconButtonTransparent{
                                            id: btnSmartZeroWAS
                                            icon.source: prefix + "/images/SteerZeroSmall.png"
                                            enabled: SteerConfig.hasValidRecommendation
                                            onClicked: SteerConfig.zeroWAS()
                                        }
                                        Text {
                                            text: qsTr("Drive on AB line to collect samples")
                                            font.pixelSize: 10
                                            wrapMode: Text.WordWrap
                                        }
                                    }


                                    Item { Layout.fillHeight: true }
                                }
                            }

                            // Page 7: CPD Settings
                            Item {
                                id: pageCPD
                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 10 * theme.scaleHeight

                                    RowLayout {
                                        Text { text: qsTr("Counts Per Degree:") }
                                        Text { text: SettingsManager.as_countsPerDegree }
                                    }

                                    Text {
                                        text: qsTr("Turn steering wheel to RIGHT about 20 degrees. While driving in a steady circle, Press Rec and wait.")
                                        wrapMode: Text.WordWrap
                                        font.pixelSize: 12
                                        Layout.preferredWidth: 400 * theme.scaleWidth
                                    }

                                    // CPD measurement button
                                    RowLayout {
                                        IconButton {
                                            text: qsTr("Start CPD")
                                            icon.source: SteerConfig.isSA ? prefix + "/images/Stop.png" : prefix + "/images/BoundaryRecord.png"
                                            onClicked: {
                                                if (SteerConfig.isSA) {
                                                    SteerConfig.stopSA();
                                                } else {
                                                    SteerConfig.startSA();
                                                }
                                            }
                                        }
                                        Text {
                                            text: SteerConfig.isSA ? qsTr("Drive Steady...") : qsTr("Drive circles right")
                                            font.pixelSize: 11
                                        }
                                        ColumnLayout {
                                            // CPD measurement display
                                            Text { text: qsTr("Diameter:") }
                                            Text { text: SteerConfig.diameter.toFixed(2) + " m"
                                                font.bold: true}


                                            Text { text: qsTr("Calc Angle:") }
                                            Text { text: SteerConfig.calcSteerAngleInner.toFixed(1) + "°"
                                                font.bold: true}
                                        }
                                    }

                                    Item { Layout.fillHeight: true }

                                    RowLayout {
                                        IconButton {
                                            text: qsTr("Skip CPD Setup")
                                            icon.source: prefix + "/images/Cancel64.png"
                                            onClicked: {
                                                SettingsManager.as_countsPerDegree = 100
                                                SettingsManager.as_ackerman = 100
                                                sendUdptimer.running = true
                                                steerWizardDialog.nextPage()
                                            }
                                        }
                                        Item { Layout.fillWidth: true }
                                    }
                                }
                            }

                            // Page 8: Ackermann Settings
                            Item {
                                id: pageAckerman
                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 10 * theme.scaleHeight

                                    RowLayout {
                                        Text { text: qsTr("Ackermann:") }
                                        Text { text: SettingsManager.as_ackerman }
                                    }

                                    Text {
                                        text: qsTr("Turn steering wheel to LEFT roughly the same degrees as right. While driving in a steady circle, Press Rec and wait.")
                                        wrapMode: Text.WordWrap
                                        font.pixelSize: 12
                                        Layout.preferredWidth: 400 * theme.scaleWidth
                                    }

                                    // CPD measurement button
                                    RowLayout {
                                        IconButton {
                                            text: qsTr("Start Ackermann")
                                            icon.source: SteerConfig.isSALeft ? prefix + "/images/Stop.png" : prefix + "/images/BoundaryRecord.png"
                                            enabled: SettingsManager.as_ackerman === 100
                                            onClicked: {
                                                if (SteerConfig.isSALeft) {
                                                    SteerConfig.stopSALeft();
                                                } else {
                                                    SteerConfig.startSALeft();
                                                }
                                            }
                                        }
                                        Text {
                                            text: SteerConfig.isSALeft ? qsTr("Drive Steady...") : qsTr("Drive circles left")
                                            font.pixelSize: 11
                                        }


                                        ColumnLayout {
                                            // Ackermann measurement display
                                            Text { text: qsTr("Diameter L:") }
                                            Text { text: SteerConfig.diameterLeft.toFixed(2) + " m"
                                                font.bold: true}


                                            Text { text: qsTr("Calc Angle L:") }
                                            Text { text: SteerConfig.calcSteerAngleLeft.toFixed(1) + "°"
                                                font.bold: true}

                                        }
                                    }

                                    Item { Layout.fillHeight: true }
                                }
                            }

                            // Page 9: PWM Settings
                            Item {
                                id: pagePWM

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 20 * theme.scaleWidth
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        anchors.margins: 10
                                        spacing: 5
                                        SteerConfigSliderCustomized {
                                            id: propGainlider
                                            centerTopText: qsTr("Proportional Gain")
                                            from: 0
                                            leftText: value
                                            onValueChanged: SettingsManager.as_Kp = value, sendUdptimer.running = true
                                            stepSize: 1
                                            to: 200
                                            value: Math.round(SettingsManager.as_Kp, 0)
                                            Layout.maximumWidth: 180 * theme.scaleWidth
                                            Layout.alignment: Qt.AlignLeft
                                        }

                                        SteerConfigSliderCustomized {
                                            id: maxLimitSlider
                                            centerTopText: qsTr("Maximum Limit")
                                            from: 0
                                            leftText: value
                                            onValueChanged: SettingsManager.as_highSteerPWM = value, sendUdptimer.running = true
                                            stepSize: 1
                                            to: 254
                                            value: Math.round(SettingsManager.as_highSteerPWM, 0)
                                            Layout.maximumWidth: 180 * theme.scaleWidth
                                            Layout.alignment: Qt.AlignLeft
                                        }

                                        SteerConfigSliderCustomized {
                                            id: min2moveSlider
                                            centerTopText: qsTr("Minimum to Move")
                                            from: 0
                                            leftText: value
                                            onValueChanged: SettingsManager.as_minSteerPWM = value, sendUdptimer.running = true
                                            stepSize: 1
                                            to: 100
                                            value: Math.round(SettingsManager.as_minSteerPWM, 0)
                                            Layout.maximumWidth: 180 * theme.scaleWidth
                                            Layout.alignment: Qt.AlignLeft
                                        }

                                        SteerConfigSliderCustomized {
                                            id: steerExpSlider
                                            centerTopText: qsTr("Exp Curve")
                                            from: 1
                                            leftText: value
                                            rightTopText: qsTr("γ = ") + (value * 0.01).toFixed(2)
                                            onValueChanged: SettingsManager.as_steerExp = value, sendUdptimer.running = true
                                            stepSize: 1
                                            to: 254
                                            value: Math.round(SettingsManager.as_steerExp, 0)
                                            Layout.maximumWidth: 180 * theme.scaleWidth
                                            Layout.alignment: Qt.AlignLeft
                                        }

                                    }

                                }
                            }

                            // Page 10: Controller Settings
                            Item {
                                id: pageController
                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 5

                                    // Stanley controls
                                    ColumnLayout {
                                        visible: SettingsManager.vehicle_isStanleyUsed
                                        SteerConfigSliderCustomized {
                                            id: stanleyAggressivenessSlider
                                            centerTopText: qsTr("Agressiveness")
                                            from: .1
                                            onValueChanged: SettingsManager.vehicle_stanleyDistanceErrorGain = value
                                            stepSize: .1
                                            to: 4
                                            leftText: Math.round(value * 10)/10
                                            value: SettingsManager.vehicle_stanleyDistanceErrorGain
                                            Layout.maximumWidth: 180 * theme.scaleWidth
                                            Layout.alignment: Qt.AlignLeft
                                        }

                                        SteerConfigSliderCustomized {
                                            id: overShootReductionSlider
                                            centerTopText: qsTr("OverShoot Reduction")
                                            from: .1
                                            onValueChanged: SettingsManager.vehicle_stanleyHeadingErrorGain = value
                                            stepSize: .1
                                            to: 1.5
                                            leftText: Math.round(value * 10) / 10
                                            value: SettingsManager.vehicle_stanleyHeadingErrorGain
                                            Layout.maximumWidth: 180 * theme.scaleWidth
                                            Layout.alignment: Qt.AlignLeft
                                        }

                                        SteerConfigSliderCustomized {
                                            id: integralStanleySlider
                                            centerTopText: qsTr("Integral Gain")
                                            from: 0
                                            leftText: value
                                            onValueChanged: SettingsManager.vehicle_stanleyIntegralGainAB = value / 100
                                            stepSize: 1
                                            to: 100
                                            value: Math.round(SettingsManager.vehicle_stanleyIntegralGainAB * 100, 0)
                                            Layout.maximumWidth: 180 * theme.scaleWidth
                                            Layout.alignment: Qt.AlignLeft
                                        }
                                    }

                                    // Pure Pursuit controls
                                    ColumnLayout {
                                        visible: !SettingsManager.vehicle_isStanleyUsed
                                        SteerConfigSliderCustomized {
                                            id: lookAheadSpeedGainSlider
                                            centerTopText: qsTr("Look Ahead Speed Gain")
                                            from: .5
                                            onValueChanged: SettingsManager.vehicle_goalPointLookAheadMult = value
                                            stepSize: .1
                                            to: 3
                                            leftText: Math.round(value * 10) / 10
                                            value: SettingsManager.vehicle_goalPointLookAheadMult
                                            Layout.maximumWidth: 180 * theme.scaleWidth
                                            Layout.alignment: Qt.AlignLeft
                                        }

                                        SteerConfigSliderCustomized {
                                            id: ppIntegralSlider
                                            centerTopText: qsTr("Integral Gain")
                                            from: 0
                                            onValueChanged: SettingsManager.vehicle_purePursuitIntegralGainAB = value / 100
                                            stepSize: 1
                                            to: 100
                                            leftText: Math.round(value *10) / 10
                                            value: SettingsManager.vehicle_purePursuitIntegralGainAB * 100
                                            Layout.maximumWidth: 180 * theme.scaleWidth
                                            Layout.alignment: Qt.AlignLeft
                                        }
                                    }

                                    Item { Layout.fillHeight: true }
                                }
                            }

                            // Page 11: IMU/Roll Settings
                            Item {
                                id: pageIMU
                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 10 * theme.scaleHeight

                                    RowLayout {
                                        Image {
                                            width: 32 * theme.scaleWidth
                                            height: 32 * theme.scaleHeight
                                            source: prefix + "/images/Config/ConDa_InvertRoll.png"
                                            fillMode: Image.PreserveAspectFit
                                        }
                                        CheckBox {
                                            text: qsTr("Invert Roll")
                                            checked: SettingsManager.imu_invertRoll === true
                                            onCheckedChanged: SettingsManager.imu_invertRoll = checked
                                        }
                                    }

                                    Text {
                                        text: qsTr("Put vehicle leaning strongly to the right. Roll to the right must be POSITIVE. If not, select Invert Roll.")
                                        wrapMode: Text.WordWrap
                                        font.pixelSize: 12
                                    }

                                    Text { text: qsTr("Roll Zero Offset: ") + (SettingsManager.imu_rollZero || 0) }

                                    Text {
                                        text: qsTr("Park on level surface and touch \"Zero Roll\"")
                                        wrapMode: Text.WordWrap
                                        font.pixelSize: 12
                                        font.bold: true
                                    }

                                    RowLayout {
                                        IconButton {
                                            text: qsTr("Zero Roll")
                                            icon.source: prefix + "/images/Config/ConDa_RollSetZero.png"
                                            onClicked: {
                                                var roll = Backend.fixFrame.imuRollDegrees
                                                if (roll !== undefined && roll !== 88888) {
                                                    SettingsManager.imu_rollZero = roll
                                                }
                                            }
                                        }
                                        IconButton {
                                            text: qsTr("Remove Offset")
                                            icon.source: prefix + "/images/Config/ConDa_RemoveOffset.png"
                                            onClicked: SettingsManager.imu_rollZero = 0
                                        }
                                    }

                                    Text {
                                        text: qsTr("Current Roll: ") + ((Backend.fixFrame.imuRollDegrees !== undefined && Backend.fixFrame.imuRollDegrees !== 88888) ? Backend.fixFrame.imuRollDegrees.toFixed(1) : "---") + "°"
                                        font.pixelSize: 16
                                    }

                                    Image {
                                        source: prefix + "/images/Config/ConD_RollHelper.png"
                                        Layout.alignment: Qt.AlignHCenter
                                        Layout.preferredHeight: 90 * theme.scaleHeight
                                        fillMode: Image.PreserveAspectFit
                                    }

                                    Item { Layout.fillHeight: true }
                                }
                            }

                            // Page 12: Free Drive / Test
                            Item {
                                id: pageTest

                                onVisibleChanged: {
                                    if (visible) {
                                        VehicleInterface.isInFreeDriveMode = true
                                        VehicleInterface.driveFreeSteerAngle = 0
                                        btnFreeDrive.checked = true
                                    } else {
                                        VehicleInterface.isInFreeDriveMode = false
                                        VehicleInterface.driveFreeSteerAngle = 0
                                    }
                                }

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 10 * theme.scaleHeight

                                    RowLayout {
                                        Text { text: qsTr("Set Angle: ") }
                                        Text { text: VehicleInterface.driveFreeSteerAngle }
                                    }

                                    Text {
                                        text: qsTr("Drive slowly and test with the arrows. Invert Direction if the steer motor turns the wrong way.")
                                        wrapMode: Text.WordWrap
                                        font.pixelSize: 12
                                    }

                                    RowLayout {
                                        Text { text: qsTr("Actual: ") }
                                        Text { text: ModuleComm.actualSteerAngleDegrees.toFixed(1) + "°" }
                                    }

                                    RowLayout {
                                        IconButton {
                                            id: btnFreeDrive
                                            checkable: true
                                            icon.source: prefix + "/images/SteerDriveOff.png"
                                            iconChecked: prefix + "/images/SteerDriveOn.png"
                                            onClicked: {
                                                VehicleInterface.isInFreeDriveMode = checked
                                                VehicleInterface.driveFreeSteerAngle = 0
                                            }
                                        }
                                        IconButton {
                                            icon.source: prefix + "/images/SteerLeft.png"
                                            enabled: btnFreeDrive.checked
                                            onClicked: {
                                                if (--VehicleInterface.driveFreeSteerAngle < -40)
                                                    VehicleInterface.driveFreeSteerAngle = -40
                                            }
                                        }
                                        IconButton {
                                            icon.source: prefix + "/images/SteerZero.png"
                                            enabled: btnFreeDrive.checked
                                            onClicked: VehicleInterface.driveFreeSteerAngle = 0
                                        }
                                        IconButton {
                                            icon.source: prefix + "/images/SteerRight.png"
                                            enabled: btnFreeDrive.checked
                                            onClicked: {
                                                if (++VehicleInterface.driveFreeSteerAngle > 40)
                                                    VehicleInterface.driveFreeSteerAngle = 40
                                            }
                                        }
                                    }

                                    Text { text: qsTr("Max Steer Angle") }
                                    SpinBox {
                                        id: maxSteerSpin
                                        from: 10
                                        to: 80
                                        value: SettingsManager.vehicle_maxSteerAngle
                                        onValueModified: {
                                            SettingsManager.vehicle_maxSteerAngle = value
                                            sendUdptimer.running = true
                                        }
                                    }

                                    Item { Layout.fillHeight: true }

                                    Text {
                                        text: qsTr("Wizard Complete!")
                                        font.bold: true
                                        font.pixelSize: 18
                                        color: "green"
                                        Layout.alignment: Qt.AlignHCenter
                                    }
                                }
                            }
                        }
                        // Navigation buttons
                        RowLayout {
                            Layout.fillWidth: true
                            height: 50 * theme.scaleHeight
                            spacing: 10 * theme.scaleHeight

                            Item { Layout.fillWidth: true }

                            IconButton {
                                text: qsTr("Previous")
                                icon.source: prefix + "/images/Previous.png"
                                visible: steerWizardDialog.currentPage >= 1
                                onClicked: steerWizardDialog.prevPage()
                            }

                            IconButton {
                                text: qsTr("Next")
                                icon.source: prefix + "/images/Next.png"
                                visible: {steerWizardDialog.currentPage < steerWizardDialog.totalPages - 1 && steerWizardDialog.currentPage >= 1}
                                onClicked: steerWizardDialog.nextPage()
                            }

                            IconButton {
                                icon.source: prefix + "/images/OK64.png"
                                onClicked: {
                                    ModuleComm.modulesSend252()
                                    ModuleComm.modulesSend251()
                                    timedMessage.addMessage(2000, qsTr("Settings Saved"), qsTr("Steering configuration saved"))
                                    steerWizardDialog.closeWizard()
                                }
                                visible: steerWizardDialog.currentPage === steerWizardDialog.totalPages -1
                            }
                        }
                    }
                }

                Timer {
                    id: sendUdptimer
                    interval: 1000
                    onTriggered: {
                        ModuleComm.modulesSend252()
                        ModuleComm.modulesSend251()
                    }
                }
            }
        }
        // Bottom panel: WAS bar + Set/Act/Err/PWM


        Rectangle {
            id: bottomPanel
            width: parent.width*0.8
            height: 120 * theme.scaleHeight
            color: aogInterface.backgroundColor
            border.color: aogInterface.blackDayWhiteNight
            border.width: 1
            anchors.left: parent.left
            anchors.bottom: parent.bottom

            RowLayout {
                anchors.fill: parent
                anchors.margins: 5
                spacing: 10 * theme.scaleHeight

                // Steer Status indicator (WizSteerDot equivalent)
                Rectangle {
                    height: 80 * theme.scaleHeight
                    width: height
                    color: aogInterface.backgroundColor

                    Image {
                        id: steerStatusIndicator
                        anchors.fill: parent
                        source: prefix + "/images/WizSteerDot.png"
                        visible: true
                        property bool steerSwitchHigh: ModuleComm.steerSwitchHigh
                        property bool autoSteerOn: MainWindowState.isBtnAutoSteerOn
                        property int moduleCounter: ModuleComm.steerModuleConnectedCounter

                        onSteerSwitchHighChanged: updateColor()
                        onAutoSteerOnChanged: updateColor()
                        onModuleCounterChanged: updateColor()
                        onVisibleChanged: updateColor()
                        Component.onCompleted: updateColor()

                        function updateColor() {
                            if (steerSwitchHigh) {
                                parent.color = "#ff0000"
                            } else if (autoSteerOn) {
                                parent.color = "#00ff00"
                            } else if (moduleCounter > 30) {
                                parent.color = "#ff00ff"
                            } else {
                                parent.color = "#ffff00"
                            }
                        }
                    }
                }

                // WAS bar (pbarLeft + pbarRight equivalent)
                WasBar {
                    id: wizardWasBar
                    wasvalue: ModuleComm.actualSteerAngleDegrees * 10
                    Layout.preferredWidth: 200 * theme.scaleWidth
                    height: 20 * theme.scaleHeight
                }

                // Values panel
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2* theme.scaleHeight

                    // Set
                    Text {
                        text: qsTr("Set: %1").arg(Math.round(VehicleInterface.driveFreeSteerAngle * 10) / 10)
                        font.bold: true
                        font.pixelSize: 14
                    }

                    // Act
                    Text {
                        text: qsTr("Act: %1").arg(Math.round(ModuleComm.actualSteerAngleDegrees * 10) / 10)
                        font.bold: true
                        font.pixelSize: 14
                    }

                    // Error
                    Text {
                        property double err: ModuleComm.actualSteerAngleDegrees - VehicleInterface.driveFreeSteerAngle
                        text: qsTr("Err: %1").arg(Math.round(err * 10) / 10)
                        font.bold: true
                        font.pixelSize: 14
                        color: err > 0 ? "red" : "darkgreen"
                    }

                    // PWM
                    Text {
                        text: qsTr("PWM: %1").arg(ModuleComm.pwmDisplay)
                        font.bold: true
                        font.pixelSize: 16
                    }
                }
            }
        }

        // Page 5: WAS Settings
        Rectangle {
            id: rightPanel
            width: parent.width*0.2
            //height: 120 * theme.scaleHeight
            color: aogInterface.backgroundColor
            anchors.right: parent.right
            anchors.top: progBar.bottom
            anchors.bottom: stopBtn.top
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 10
                spacing: 10 * theme.scaleHeight

                Text { text: qsTr("WAS Offset:") }
                Text { text: SettingsManager.as_wasOffset
                    font.bold: true}


                Text { text: qsTr("Counts P Deg:") }
                Text { text: SettingsManager.as_countsPerDegree
                    font.bold: true}


                Text { text: qsTr("Ackermann:") }
                Text { text: SettingsManager.as_ackerman
                    font.bold: true}

                Item { Layout.fillHeight: true }
            }
        }

        IconButtonTransparent {
            id: stopBtn
            icon.source: prefix + "/images/Stop.png"
            icon.color: "white"
            onClicked: steerWizardDialog.closeWizard()
            anchors.right: parent.right
            anchors.bottom: parent.bottom
        }
    }
}
