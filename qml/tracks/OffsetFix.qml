// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Offset Fix dialog - shifts the GPS position by northing/easting delta (cm)
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts
import AOG

import ".."
import "../components" as Comp

Comp.MoveablePopup {
    id: offsetFixDialog
    x: 40
    y: 40
    height: 440 * theme.scaleHeight
    width: 300 * theme.scaleWidth

    property double northCm
    property double eastCm

    function show() {
        offsetFixDialog.visible = true
        northCm = Backend.pn.fixOffsetNorthing() * 100
        eastCm = Backend.pn.fixOffsetEasting() * 100
        keepOffsetsBtn.checked = SettingsManager.feature_isKeepOffsetFixOn
        updateFixDelta()
    }

    function setNorth(value) {
        northCm = value
        if (northCm > 9999) northCm = 9999
        if (northCm < -9999) northCm = -9999
        northSpin.boundValue = northCm / 100
        updateFixDelta()
    }

    function setEast(value) {
        eastCm = value
        if (eastCm > 9999) eastCm = 9999
        if (eastCm < -9999) eastCm = -9999
        eastSpin.boundValue = eastCm / 100
        updateFixDelta()
    }

    function updateFixDelta() {
        Backend.pn.setFixOffset(northCm / 100, eastCm / 100)
    }

    Comp.TopLine {
        id: topLine
        titleText: qsTr("Shift GPS Position")
        onBtnCloseClicked: offsetFixDialog.visible = false
    }

    ColumnLayout {
        anchors.top: topLine.bottom
        anchors.right: parent.right
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: 10

        Comp.TextLine {
            id: infoText
            Layout.alignment: Qt.AlignHCenter
            Layout.fillWidth: true
            Layout.preferredHeight: 60
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            font.pixelSize: 13
            text: qsTr("This offset distance is added to Lat and Lon and saved in FIELD.KML file when closing the field.")
        }

        Item { Layout.fillHeight: true }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 40

            ColumnLayout {
                Layout.alignment: Qt.AlignTop
                Comp.TextLine {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("North (+)")
                }
                Comp.IconButtonTransparent {
                    icon.source: prefix + "/images/UpArrow64.png"
                    Layout.alignment: Qt.AlignHCenter
                    onClicked: offsetFixDialog.setNorth(northCm + 1)
                }
                Comp.SpinBoxCM {
                    id: northSpin
                    Layout.alignment: Qt.AlignHCenter
                    from: -9999
                    to: 9999
                    stepSize: 1
                    boundValue: northCm / 100
                    onValueModified: {
                        northCm = value * 100
                        updateFixDelta()
                    }
                }
                Comp.IconButtonTransparent {
                    icon.source: prefix + "/images/DnArrow64.png"
                    Layout.alignment: Qt.AlignHCenter
                    onClicked: offsetFixDialog.setNorth(northCm - 1)
                }
            }

            ColumnLayout {
                Layout.alignment: Qt.AlignTop
                Comp.TextLine {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("East (+)")
                }
                Comp.IconButtonTransparent {
                    icon.source: prefix + "/images/ArrowRight.png"
                    Layout.alignment: Qt.AlignHCenter
                    onClicked: offsetFixDialog.setEast(eastCm + 1)
                }
                Comp.SpinBoxCM {
                    id: eastSpin
                    Layout.alignment: Qt.AlignHCenter
                    from: -9999
                    to: 9999
                    stepSize: 1
                    boundValue: eastCm / 100
                    onValueModified: {
                        eastCm = value * 100
                        updateFixDelta()
                    }
                }
                Comp.IconButtonTransparent {
                    icon.source: prefix + "/images/ArrowLeft.png"
                    Layout.alignment: Qt.AlignHCenter
                    onClicked: offsetFixDialog.setEast(eastCm - 1)
                }
            }
        }

        Item { Layout.fillHeight: true }

        CheckBox {
            id: keepOffsetsBtn
            Layout.alignment: Qt.AlignHCenter
            text: qsTr("Keep offset even after field is closed?")
            checked: SettingsManager.feature_isKeepOffsetFixOn
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.bottomMargin: 10

            Comp.IconButtonTransparent {
                icon.source: prefix + "/images/SteerZero.png"
                onClicked: {
                    northCm = 0
                    eastCm = 0
                    northSpin.boundValue = 0
                    eastSpin.boundValue = 0
                    updateFixDelta()
                }
            }

            Comp.IconButtonTransparent {
                icon.source: prefix + "/images/OK64.png"
                onClicked: {
                    SettingsManager.feature_isKeepOffsetFixOn = keepOffsetsBtn.checked
                    updateFixDelta()
                    offsetFixDialog.visible = false
                }
            }
        }
    }
}