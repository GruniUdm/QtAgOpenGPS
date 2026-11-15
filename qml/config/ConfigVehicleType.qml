// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Tractor/4wd/Harvester
import QtQuick
import QtQuick.Controls.Fusion
//import Settings

import ".."
import "../components"
import AOG 1.0

Rectangle{
    id: configTractor
    anchors.fill: parent
    visible: true
    color: aogInterface.backgroundColor
    Text {
        id: text
        text: qsTr("<h1>Choose Vehicle Type</h1>")
        anchors.top: parent.top
        anchors.horizontalCenter: parent.horizontalCenter
    }

    ButtonGroup {
        id: typeGroup
        buttons: typesButtons.children
    }

    Row{
        id: typesButtons
        anchors.top: text.bottom
        anchors.horizontalCenter: parent.horizontalCenter


        IconButtonColor{
            id: harvester
            width:150  * theme.scaleWidth
            height:100 * theme.scaleHeight
            checkable: true
            icon.source: prefix + "/images/vehiclePageHarvester.png"
            // Threading Phase 1: Harvester vehicle type
            isChecked: SettingsManager.vehicle_vehicleType === 1
            onClicked:{ SettingsManager.vehicle_vehicleType = 1;
                SettingsManager.tool_isToolFront = true;
                SettingsManager.tool_isToolRearFixed = false
                SettingsManager.tool_isToolTrailing = false
                SettingsManager.tool_isTBT = false
            }
        }
        IconButtonColor{
            width:150 * theme.scaleWidth
            height:100 * theme.scaleHeight
            id: tractor
            icon.source: prefix + "/images/vehiclePageTractor.png"
            checkable: true
            // Threading Phase 1: Tractor vehicle type
            isChecked: SettingsManager.vehicle_vehicleType === 0
            onClicked: SettingsManager.vehicle_vehicleType = 0
        }
        IconButtonColor{
            width:150 * theme.scaleWidth
            height:100 * theme.scaleHeight
            id: tr4wd
            icon.source: prefix + "/images/vehiclePage4WD.png"
            checkable: true
            // Threading Phase 1: 4WD vehicle type
            isChecked: SettingsManager.vehicle_vehicleType === 2
            onClicked: SettingsManager.vehicle_vehicleType = 2
        }
    }
    // IconButtonColor{//triangle, no vehicle image
    //     anchors.top: typesButtons.bottom
    //     anchors.horizontalCenter: typesButtons.horizontalCenter
    //     anchors.topMargin: 10
    //     width:150 * theme.scaleWidth
    //     height:100 * theme.scaleHeight
    //     icon.source: prefix + "/images/Config/Brand/TriangleVehicle.png"
    //     checkable: true
    //     // Threading Phase 1: Vehicle image display toggle
    //     isChecked: !SettingsManager.display_isVehicleImage
    //     onCheckedChanged: {
    //         SettingsManager.display_isVehicleImage = !checked
    //         console.log(SettingsManager.display_isVehicleImage)
    //     }
    // }

    Text {
        id: brandText
        text: qsTr("<h1>Brand</h1>")
        anchors.top: typesButtons.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.topMargin: 5
    }

    function currentBrandForType(kind) {
        if (kind === 1) return SettingsManager.brand_HBrand
        if (kind === 2) return SettingsManager.brand_WDBrand
        return SettingsManager.brand_TBrand
    }

    function setBrandForType(kind, brand) {
        if (kind === 1) SettingsManager.brand_HBrand = brand
        else if (kind === 2) SettingsManager.brand_WDBrand = brand
        else SettingsManager.brand_TBrand = brand
    }

    ButtonGroup {
        id: brandGroup
    }

    Flow {
        id: brandFlow
        anchors.top: brandText.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.topMargin: 10
        width: Math.min(parent.width * 0.8, 900 * theme.scaleWidth)
        spacing: 6

        IconButtonColor{//triangle, no vehicle image
            id: triangle
            width: 90 * theme.scaleWidth
            height: 90 * theme.scaleHeight
            icon.source: prefix + "/images/Config/Brand/TriangleVehicle.png"
            checkable: true
            ButtonGroup.group: brandGroup
            isChecked: !SettingsManager.display_isVehicleImage
            onClicked: SettingsManager.display_isVehicleImage = false
        }

        Repeater {
            model: VehicleBrands.brands(SettingsManager.vehicle_vehicleType)
            IconButtonColor {
                width: 90 * theme.scaleWidth
                height: 90 * theme.scaleHeight
                checkable: true
                ButtonGroup.group: brandGroup
                icon.source: prefix + "/images/" + VehicleBrands.iconRelativePath(modelData)
                isChecked: SettingsManager.display_isVehicleImage &&
                           VehicleBrands.canonicalBrand(configTractor.currentBrandForType(SettingsManager.vehicle_vehicleType), SettingsManager.vehicle_vehicleType) === modelData
                onClicked: {
                    configTractor.setBrandForType(SettingsManager.vehicle_vehicleType, modelData)
                    SettingsManager.display_isVehicleImage = true
                }
            }
        }
    }

    Image {
        id: brandPreview
        anchors.top: brandFlow.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.topMargin: 10
        width: 256 * theme.scaleWidth
        height: 256 * theme.scaleHeight
        fillMode: Image.PreserveAspectFit
        source: !SettingsManager.display_isVehicleImage
                ? prefix + "/images/Config/Brand/TriangleVehicle.png"
                : prefix + "/images/" + VehicleBrands.textureRelativePath(SettingsManager.vehicle_vehicleType, configTractor.currentBrandForType(SettingsManager.vehicle_vehicleType))
        smooth: true
    }
}
