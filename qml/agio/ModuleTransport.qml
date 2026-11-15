// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Transport (UDP / Serial / CAN) for Blockage, RateControl, Yield and Machine modules.
// Shown as a tab of EthernetConfig.
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts
import AOG

import "../components" as Comp

Item {
    id: moduleTransport

    readonly property var transports: ["UDP", "Serial", "CAN"]
    readonly property var canInterfaces: ["can0", "can1"]

    component TransportCombo: Comp.ComboBoxCustomized {
        property string value
        signal picked(string value)
        Layout.alignment: Qt.AlignHCenter
        Layout.topMargin: 30 * theme.scaleHeight
        editable: false
        model: moduleTransport.transports
        currentIndex: Math.max(0, moduleTransport.transports.indexOf(value))
        onActivated: picked(currentText)
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 10 * theme.scaleWidth

        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 20 * theme.scaleWidth
            rowSpacing: 10 * theme.scaleHeight

            TransportCombo {
                text: qsTr("Blockage")
                value: SettingsManager.transport_blockage
                onPicked: (value) => SettingsManager.transport_blockage = value
            }
            TransportCombo {
                text: qsTr("Rate Control")
                value: SettingsManager.transport_rateControl
                onPicked: (value) => SettingsManager.transport_rateControl = value
            }
            TransportCombo {
                text: qsTr("Yield")
                value: SettingsManager.transport_yield
                onPicked: (value) => SettingsManager.transport_yield = value
            }
            TransportCombo {
                text: qsTr("Machine (PGN 239)")
                value: SettingsManager.transport_machine
                onPicked: (value) => SettingsManager.transport_machine = value
            }
            Comp.ComboBoxCustomized {
                text: qsTr("CAN interface")
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: 30 * theme.scaleHeight
                editable: false
                model: moduleTransport.canInterfaces
                currentIndex: Math.max(0, moduleTransport.canInterfaces.indexOf(SettingsManager.can_interface))
                onActivated: SettingsManager.can_interface = currentText
            }
            Comp.TextLine {
                Layout.alignment: Qt.AlignVCenter
                Layout.topMargin: 30 * theme.scaleHeight
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: AgIOService.canStatusText
            }
        }

        Comp.TextLine {
            Layout.fillWidth: true
            Layout.topMargin: 15 * theme.scaleHeight
            wrapMode: Text.WordWrap
            font.pixelSize: 12
            text: qsTr("Serial: Blockage uses the Blockage port, the others use the Machine port.")
        }
        Item { Layout.fillHeight: true }
    }
}
