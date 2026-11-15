import QtQuick
import QtQuick.Controls
import QtQuick.Window
import QtQuick.Layouts
//
import "../components"
import "interfaces"
import AOG



Dialog {
    id: gpsInfo
    visible: false
    height: 520 * theme.scaleHeight
    width: 720 * theme.scaleWidth
    anchors.centerIn: parent
    modal: false
    background: Rectangle {
         color: aogInterface.backgroundColor
     }

    function show() {
        parent.visible = true
    }

    TopLine {
        id: topLine
        titleText: qsTr("Module and GPS Info")
        onBtnCloseClicked: gpsInfo.close()
    }

    NTripInterface {
        id: ntrip
    }

    AgIOInterface {
        id: agioInterface
    }

    ColumnLayout {
        anchors.top: topLine.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 4
        spacing: 4

        // Tab Bar
        TabBar {
            id: tabBar
            Layout.fillWidth: true
            anchors.bottomMargin: 10
            Layout.preferredHeight: 30 * theme.scaleHeight

            TabButton {
                text: qsTr("GPS Info")
                Layout.fillWidth: true
            }
            TabButton {
                text: qsTr("Satellites")
                Layout.fillWidth: true
            }
            TabButton {
                text: qsTr("NMEA")
                Layout.fillWidth: true
            }
        }

        // Tab Content
        StackLayout {
            id: tabContent
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: tabBar.currentIndex

            /// Tab 1: GPS Info
            GridLayout {
                id: layout
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.margins: 8
                columns: 4
                rows: 4
                columnSpacing: 12
                rowSpacing: 8

                Text {
                    font.pixelSize: 15
                    text: qsTr("Lon: ") + Number(Backend.fixFrame.longitude).toLocaleString(Qt.locale(), 'f', 7)
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                }
                Text {
                    font.pixelSize: 15
                    text: "HDOP: " + Backend.fixFrame.hdop
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                }
                Text {
                    font.pixelSize: 15
                    text: qsTr("VTG: ") + Number(Backend.fixFrame.vtgHeading).toLocaleString(Qt.locale(), 'f', 1)
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                }
                Text {
                    font.pixelSize: 15
                    text: qsTr("Yaw: ") + (Backend.fixFrame.imuHeading > 360 ? "-" : Number(Backend.fixFrame.imuHeading).toLocaleString(Qt.locale(), 'f', 1))
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                }
                Text {
                    font.pixelSize: 15
                    text: qsTr("Lat: ") + Number(Backend.fixFrame.latitude).toLocaleString(Qt.locale(), 'f', 7)
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                }
                Text {
                    font.pixelSize: 15
                    text: qsTr("# Sats: ") + AgIOService.satellites
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                }
                Text {
                    font.pixelSize: 15
                    text: qsTr("Dual: ") + Number(Backend.fixFrame.dualHeading).toLocaleString(Qt.locale(), 'f', 1)
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                }
                Text {
                    font.pixelSize: 15
                    text: qsTr("Roll: ") + Number(Backend.fixFrame.imuRoll).toLocaleString(Qt.locale(), 'f', 1)
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                }
                Text {
                    font.pixelSize: 15
                    text: qsTr("Speed KMH: ") + Math.round(Backend.fixFrame.speedKph * 100) / 100
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                }
                Text {
                    font.pixelSize: 15
                    text: qsTr("Altitude: ") + Number(Backend.fixFrame.altitude).toLocaleString(Qt.locale(), 'f', 2)
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                }
                Text {
                    font.pixelSize: 15
                    text: qsTr("Roll: ") + Number(Backend.fixFrame.imuRoll).toLocaleString(Qt.locale(), 'f', 1)
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                }
                Text {
                    font.pixelSize: 15
                    text: qsTr("Pitch: ") + Number(Backend.fixFrame.imuPitch).toLocaleString(Qt.locale(), 'f', 1)
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                }
                Text {
                    font.pixelSize: 15
                    text: {
                        switch(AgIOService.gpsQuality) {
                            case 0: return qsTr("GPS Quality: Invalid");
                            case 1: return qsTr("GPS Quality: GPS Single");
                            case 2: return qsTr("GPS Quality: DGPS");
                            case 3: return qsTr("GPS Quality: PPS");
                            case 4: return qsTr("GPS Quality: RTK Fix");
                            case 5: return qsTr("GPS Quality: RTK Float");
                            case 6: return qsTr("GPS Quality: Estimate");
                            case 7: return qsTr("GPS Quality: Man IP");
                            case 8: return qsTr("GPS Quality: Sim");
                            default: return qsTr("GPS Quality: ") + AgIOService.gpsQuality;
                        }
                    }
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                }
                Text {
                    font.pixelSize: 15
                    text: qsTr("Age: ") + Number(Backend.fixFrame.age).toLocaleString(Qt.locale(), 'f', 1)
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                }
                Text {
                    font.pixelSize: 15
                    text: qsTr("Hz: ") + Math.round(Backend.fixFrame.hz * 100) / 100
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                }
                Text {
                    font.pixelSize: 15
                    text: qsTr("Yaw Rate: ") + Number(Backend.fixFrame.yawRate).toLocaleString(Qt.locale(), 'f', 1)
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                }
            }

            // Tab 2: Satellites - signal level of every satellite in view (GSV), in use from GSA
            Rectangle {
                id: satDiagram
                color: theme.backgroundColor
                border.color: theme.borderColor
                border.width: 1
                Layout.fillWidth: true
                Layout.fillHeight: true

                readonly property var satModel: AgIOService.satelliteModel
                readonly property int maxSnr: 60          // dBHz, top of the scale
                readonly property color inUseColor: "#489d22"
                readonly property color inViewColor: "#f9a70e"
                readonly property color noSignalColor: "#9e9e9e"

                function systemColor(systemId) {
                    switch (systemId) {
                        case 1: return "#1f77b4"   // GPS
                        case 2: return "#d62728"   // GLONASS
                        case 3: return "#9467bd"   // Galileo
                        case 4: return "#17becf"   // BeiDou
                        case 5: return "#8c564b"   // QZSS
                        case 6: return "#e377c2"   // NavIC
                        default: return "#7f7f7f"
                    }
                }

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 4
                    spacing: 4

                    // Totals and legend
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        Text {
                            font.pixelSize: 12
                            font.bold: true
                            color: theme.textColor
                            text: qsTr("In View: ") + satDiagram.satModel.size
                        }
                        Text {
                            font.pixelSize: 12
                            font.bold: true
                            color: satDiagram.inViewColor
                            text: qsTr("Tracked: ") + satDiagram.satModel.trackedCount
                        }
                        Text {
                            font.pixelSize: 12
                            font.bold: true
                            color: satDiagram.inUseColor
                            text: qsTr("In Use: ") + satDiagram.satModel.inUseCount
                        }

                        Item { Layout.fillWidth: true }

                        Repeater {
                            model: [
                                { label: qsTr("In Use"), color: satDiagram.inUseColor },
                                { label: qsTr("In View"), color: satDiagram.inViewColor },
                                { label: qsTr("No Signal"), color: satDiagram.noSignalColor }
                            ]
                            delegate: Row {
                                spacing: 4
                                Rectangle {
                                    width: 12
                                    height: 12
                                    radius: 2
                                    color: modelData.color
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                                Text {
                                    font.pixelSize: 11
                                    color: theme.textColor
                                    text: modelData.label
                                }
                            }
                        }
                    }

                    // Per-system summary: used / in view
                    Flow {
                        Layout.fillWidth: true
                        spacing: 12

                        Repeater {
                            model: satDiagram.satModel.systems
                            delegate: Row {
                                spacing: 4
                                Rectangle {
                                    width: 4
                                    height: 14
                                    color: satDiagram.systemColor(modelData.systemId)
                                }
                                Text {
                                    font.pixelSize: 11
                                    color: theme.textColor
                                    text: modelData.system + ": " + modelData.inUse + " / " + modelData.inView
                                }
                            }
                        }
                    }

                    // Chart
                    Item {
                        id: chart
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        readonly property int axisWidth: 30
                        readonly property int valueLabelHeight: 12
                        readonly property int footerHeight: 30     // PRN + system label
                        readonly property real plotTop: valueLabelHeight
                        readonly property real plotHeight: height - valueLabelHeight - footerHeight

                        // Y axis labels and grid lines every 10 dBHz
                        Repeater {
                            model: satDiagram.maxSnr / 10 + 1
                            delegate: Item {
                                readonly property int snr: index * 10
                                y: chart.plotTop + chart.plotHeight * (1 - snr / satDiagram.maxSnr)
                                width: chart.width
                                height: 1

                                Text {
                                    width: chart.axisWidth - 4
                                    y: -height / 2
                                    horizontalAlignment: Text.AlignRight
                                    font.pixelSize: 9
                                    color: theme.textColor
                                    text: snr
                                }
                                Rectangle {
                                    x: chart.axisWidth
                                    width: parent.width - chart.axisWidth
                                    height: 1
                                    color: theme.borderColor
                                    opacity: snr === 0 ? 1 : 0.35
                                }
                            }
                        }

                        Text {
                            x: 0
                            y: chart.height - chart.footerHeight + 4
                            width: chart.axisWidth
                            horizontalAlignment: Text.AlignHCenter
                            font.pixelSize: 9
                            color: theme.textColor
                            text: "dBHz"
                        }

                        Text {
                            anchors.centerIn: barsFlick
                            visible: satDiagram.satModel.size === 0
                            font.pixelSize: 14
                            color: theme.textColor
                            text: qsTr("No GSV data from GNSS receiver")
                        }

                        Flickable {
                            id: barsFlick
                            x: chart.axisWidth
                            width: chart.width - chart.axisWidth
                            height: chart.height
                            clip: true
                            flickableDirection: Flickable.HorizontalFlick
                            contentWidth: barsRow.width
                            contentHeight: height
                            ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }

                            readonly property real barSlot: Math.max(18, width / Math.max(satDiagram.satModel.size, 1))

                            Row {
                                id: barsRow
                                height: parent.height

                                Repeater {
                                    model: satDiagram.satModel
                                    delegate: Item {
                                        width: barsFlick.barSlot
                                        height: barsRow.height

                                        readonly property bool hasSignal: model.rssi > 0
                                        readonly property real barHeight: hasSignal
                                            ? Math.max(2, chart.plotHeight * Math.min(model.rssi, satDiagram.maxSnr) / satDiagram.maxSnr)
                                            : 2

                                        // Separator before each system group
                                        Rectangle {
                                            visible: model.groupStart && index > 0
                                            x: 0
                                            y: chart.plotTop
                                            width: 1
                                            height: chart.plotHeight + chart.footerHeight
                                            color: theme.borderColor
                                        }

                                        Rectangle {
                                            id: bar
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            y: chart.plotTop + chart.plotHeight - height
                                            width: Math.min(parent.width - 4, 28)
                                            height: barHeight
                                            radius: 2
                                            color: model.inUse ? satDiagram.inUseColor
                                                 : hasSignal ? satDiagram.inViewColor
                                                 : satDiagram.noSignalColor

                                            Behavior on height { NumberAnimation { duration: 200 } }
                                        }

                                        Text {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            anchors.bottom: bar.top
                                            anchors.bottomMargin: 1
                                            font.pixelSize: 9
                                            color: theme.textColor
                                            text: hasSignal ? model.rssi : "-"
                                        }

                                        // PRN on a system-colored strip
                                        Rectangle {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            y: chart.plotTop + chart.plotHeight + 2
                                            width: parent.width - 2
                                            height: 13
                                            radius: 2
                                            color: satDiagram.systemColor(model.systemId)

                                            Text {
                                                anchors.centerIn: parent
                                                font.pixelSize: 9
                                                font.bold: model.inUse
                                                color: "white"
                                                text: model.id
                                            }
                                        }

                                        Text {
                                            visible: model.groupStart
                                            x: 2
                                            y: chart.plotTop + chart.plotHeight + 16
                                            font.pixelSize: 9
                                            color: satDiagram.systemColor(model.systemId)
                                            text: model.system
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // Tab 3: NMEA Sentences
            TitleFrame {
                id: nmeaFrame
                title: qsTr("NMEA Sentences")
                Layout.fillWidth: true
                Layout.fillHeight: true

                ScrollView {
                    anchors.fill: parent
                    clip: true

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.bottomMargin: 0
                        id: strings

                        Text {
                            font.pixelSize: 15
                            text: "GGA: " + AgIOService.gga
                            Layout.alignment: Qt.AlignLeft
                        }
                        Text {
                            font.pixelSize: 15
                            text: "VTG: " + AgIOService.vtg
                            Layout.alignment: Qt.AlignLeft
                        }
                        Text {
                            font.pixelSize: 15
                            text: "RMC: " + AgIOService.rmc
                            Layout.alignment: Qt.AlignLeft
                        }
                        Text {
                            font.pixelSize: 15
                            text: "NDA: " + AgIOService.panda
                            Layout.alignment: Qt.AlignLeft
                        }
                        Text {
                            font.pixelSize: 15
                            text: "OGI: " + AgIOService.paogi
                            Layout.alignment: Qt.AlignLeft
                        }
                        Text {
                            font.pixelSize: 15
                            text: "HDT: " + AgIOService.hdt
                            Layout.alignment: Qt.AlignLeft
                        }
                        Text {
                            font.pixelSize: 15
                            text: "AVR: " + AgIOService.avr
                            Layout.alignment: Qt.AlignLeft
                        }
                        Text {
                            font.pixelSize: 15
                            text: "HPD: " + AgIOService.hpd
                            Layout.alignment: Qt.AlignLeft
                        }
                        Text {
                            font.pixelSize: 15
                            text: "SXT: " + AgIOService.sxt
                            Layout.alignment: Qt.AlignLeft
                        }
                        Text {
                            color: "red"
                            font.pixelSize: 15
                            text: qsTr("Unknown: ") + AgIOService.unknownSentence
                            Layout.alignment: Qt.AlignLeft
                        }
                    }
                }
            }
        }
    }
}
