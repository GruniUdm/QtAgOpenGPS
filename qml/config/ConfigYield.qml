import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts
import AOG
import ".."
import "../components" as Comp
import "../yield" as YieldPages
import "steercomponents"

Rectangle {
    id: configYield
    anchors.fill: parent
    color: aogInterface.backgroundColor
    visible: false

    property int calDirtyStat: 0
    property int calCleanStat: 0
    property bool notSaved: false

    function calStatText(s) {
        return s === Yield.CAL_IDLE     ? qsTr("Idle")
                                        : s === Yield.CAL_AUTO     ? qsTr("Auto")
                                                                   : s === Yield.CAL_MANUAL   ? qsTr("Manual")
                                                                                              : s === Yield.CAL_DONE     ? qsTr("Done")
                                                                                                                         : s === Yield.CAL_CANCELLED ? qsTr("Cancelled")
                                                                                                                                                     : qsTr("Error")
    }
    function calStatColor(s) {
        return s === Yield.CAL_IDLE      ? "#888"
                                         : s === Yield.CAL_AUTO      ? "#f0a030"
                                                                     : s === Yield.CAL_MANUAL    ? "#f0a030"
                                                                                                 : s === Yield.CAL_DONE      ? "#30c030"
                                                                                                                             : s === Yield.CAL_CANCELLED ? "#888"
                                                                                                                                                         : "#c03030"
    }

    property int cropID: 0

    function cropName(i) {
        return i === 0 ? SettingsManager.yield_cropName0
                       : i === 1 ? SettingsManager.yield_cropName1
                                 : i === 2 ? SettingsManager.yield_cropName2
                                           :            SettingsManager.yield_cropName3
    }

    function setCropName(i, name) {
        if (i === 0) SettingsManager.yield_cropName0 = name
        else if (i === 1) SettingsManager.yield_cropName1 = name
        else if (i === 2) SettingsManager.yield_cropName2 = name
        else SettingsManager.yield_cropName3 = name
    }

    function cropSettingsCopy(i) {
        var cfg
        switch (i) {
        case 0: cfg = SettingsManager.yield_confCrop0; break
        case 1: cfg = SettingsManager.yield_confCrop1; break
        case 2: cfg = SettingsManager.yield_confCrop2; break
        default: cfg = SettingsManager.yield_confCrop3; break
        }
        // fresh copy so mutation + reassignment triggers the setter/persistence
        return [cfg.length > 0 ? Number(cfg[0]) : 1,
                cfg.length > 1 ? Number(cfg[1]) : 750]
    }

    function saveCropSettings(i) {
        var s = [sensorFactorBox.value, testWeightBox.value]
        if (i === 0) SettingsManager.yield_confCrop0 = s
        else if (i === 1) SettingsManager.yield_confCrop1 = s
        else if (i === 2) SettingsManager.yield_confCrop2 = s
        else SettingsManager.yield_confCrop3 = s
    }

    function loadCrop(i) {
        var s = cropSettingsCopy(i)
        sensorFactorBox.setValue(s[0])
        testWeightBox.setValue(s[1])
        cropCombo.currentIndex = i
        cropID = i
        Yield.setCurrentCropIndex(i)
        notSaved = false
    }

    function renameCurrentCrop() {
        setCropName(cropID, cropCombo.editText)
        reloadCropModel()
    }

    function reloadCropModel() {
        cropCombo.model = [cropName(0), cropName(1), cropName(2), cropName(3)]
        cropCombo.currentIndex = cropID
    }

    function resetYieldDefaults() {
        // Set the defaults first and save them afterwards: saving before
        // setValue() stored the previous (often zero) crop entry on disk.
        sensorFactorBox.setValue(7)
        testWeightBox.setValue(740)
        delayTimeBox.setValue(8)
        binCapacityBox.setValue(9000)
        setCropName(cropID, qsTr("Wheat"))
        reloadCropModel()
        saveCropSettings(cropID)
        SettingsManager.yield_delayTime = delayTimeBox.value
        SettingsManager.yield_binCapacity = binCapacityBox.value
        notSaved = true
    }

    function reloadYieldSettings() {
        loadCrop(cropID)
        delayTimeBox.setValue(SettingsManager.yield_delayTime)
        binCapacityBox.setValue(SettingsManager.yield_binCapacity)
    }

    function saveYieldSettings() {
        saveCropSettings(cropID)
        SettingsManager.yield_delayTime = delayTimeBox.value
        SettingsManager.yield_binCapacity = binCapacityBox.value
        Yield.sendYieldCalCmd(Yield.CMD_SAVE)
        notSaved = false
    }

    Connections {
        target: Yield
        function onCalStatusChanged() {
            calDirtyStat = (Yield.calStatus >> 4) & 0x0F
            calCleanStat = Yield.calStatus & 0x0F
        }
    }

    onVisibleChanged: {
        if (visible) {
            cropID = Yield.currentCropIndex
            reloadCropModel()
            loadCrop(cropID)
            delayTimeBox.setValue(SettingsManager.yield_delayTime)
            binCapacityBox.setValue(SettingsManager.yield_binCapacity)
        }
    }

    ColumnLayout {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: btnYieldSave.top
        anchors.margins: 10 * theme.scaleWidth

        Label {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 10 * theme.scaleHeight
            Layout.bottomMargin: 20 * theme.scaleHeight
            text: qsTr("Yield Monitor Settings")
            font.bold: true
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 20 * theme.scaleWidth

            // ── Left column: Monitor Settings ──
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 300 * theme.scaleWidth
                spacing: 0

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.bottomMargin: 15 * theme.scaleHeight
                    Layout.preferredHeight: 30 * theme.scaleHeight
                    text: qsTr("Monitor Settings")
                    font.bold: true
                    color: aogInterface.textColor
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 0

                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        ColumnLayout {
                            anchors.fill: parent

                            Comp.ComboBoxCustomized {
                                id: cropCombo
                                Layout.alignment: Qt.AlignHCenter
                                Layout.preferredWidth: 240 * theme.scaleWidth
                                editable: true
                                renameMode: true
                                text: qsTr("Crop")
                                currentIndex: cropID
                                onActivated: {
                                    loadCrop(cropCombo.currentIndex)
                                }
                                onEditAccepted: {
                                    renameCurrentCrop()
                                }
                            }

                        }
                    }

                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        ColumnLayout {
                            anchors.fill: parent

                            Comp.SpinBoxCustomized {
                                id: sensorFactorBox
                                Layout.fillWidth: true
                                from: 1; to: 10000000; stepSize: 1
                                editable: true
                                text: qsTr("Sensor Factor (L/s)")
                                onValueModified: notSaved = true
                            }
                        }
                    }

                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        ColumnLayout {
                            anchors.fill: parent

                            Comp.SpinBoxCustomized {
                                id: delayTimeBox
                                Layout.fillWidth: true
                                from: 0; to: 60; stepSize: 1
                                boundValue: SettingsManager.yield_delayTime
                                text: qsTr("Delay Time (s)")
                                onValueModified: notSaved = true
                            }
                        }
                    }

                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        ColumnLayout {
                            anchors.fill: parent

                            Comp.SpinBoxCustomized {
                                id: binCapacityBox
                                Layout.fillWidth: true
                                from: 100; to: 50000; stepSize: 1
                                editable: true
                                boundValue: SettingsManager.yield_binCapacity
                                text: qsTr("Bin Capacity (L)")
                                onValueModified: notSaved = true
                            }
                        }
                    }

                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        ColumnLayout {
                            anchors.fill: parent

                            Comp.SpinBoxCustomized {
                                id: testWeightBox
                                Layout.fillWidth: true
                                from: 200; to: 900; stepSize: 10
                                editable: true
                                text: qsTr("Test Weight (g/l)")
                                onValueModified: notSaved = true
                            }
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillHeight: true
                Layout.preferredWidth: 1
                color: aogInterface.borderColor
            }

            // ── Right column: Elevator Calibration ──
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 300 * theme.scaleWidth
                spacing: 0

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.bottomMargin: 15 * theme.scaleHeight
                    Layout.preferredHeight: 30 * theme.scaleHeight
                    text: qsTr("Elevator Calibration")
                    font.bold: true
                    color: aogInterface.textColor
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 0

                    // ── CalDirty / CalClean buttons ──
                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        ColumnLayout {
                            anchors.fill: parent
                            spacing: 6 * theme.scaleHeight

                            // ── Dirty Cal ──
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6 * theme.scaleWidth

                                Rectangle {
                                    implicitWidth: 10; implicitHeight: 10; radius: 5
                                    Layout.alignment: Qt.AlignVCenter
                                    color: calStatColor(calDirtyStat)
                                }
                                Text {
                                    color: aogInterface.textColor
                                    font.bold: true
                                    text: qsTr("Dirty:") + " " + calStatText(calDirtyStat)
                                }
                                Item { Layout.fillWidth: true }

                                DisplayAndFeaturesBtns {
                                    implicitHeight: 60 * theme.scaleHeight
                                    implicitWidth: 60 * theme.scaleWidth
                                    color: calStatColor(calDirtyStat)
                                    checkable: false
                                    enabled: calDirtyStat === Yield.CAL_IDLE
                                    text: qsTr("Cal. Dirty")
                                    onClicked: Yield.sendYieldCalCmd(Yield.CMD_DIRTY | Yield.CMD_START)
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6 * theme.scaleWidth

                                Comp.SpinBoxCustomized {
                                    id: dirtyManSpin
                                    Layout.fillWidth: true
                                    from: 0; to: 95; stepSize: 1
                                    editable: true
                                    value: 0
                                    text: "overlap %"
                                }

                                DisplayAndFeaturesBtns {
                                    implicitHeight: 60 * theme.scaleHeight
                                    implicitWidth: 60 * theme.scaleWidth
                                    text: qsTr("Set Man"); checkable: false
                                    enabled: calDirtyStat === Yield.CAL_IDLE
                                    onClicked: Yield.sendYieldCalCmd(
                                                   Yield.CMD_DIRTY | Yield.CMD_SET,
                                                   dirtyManSpin.value)
                                }
                            }

                            // ── Clean Cal ──
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6 * theme.scaleWidth

                                Rectangle {
                                    implicitWidth: 10; implicitHeight: 10; radius: 5
                                    Layout.alignment: Qt.AlignVCenter
                                    color: calStatColor(calCleanStat)
                                }
                                Text {
                                    color: aogInterface.textColor
                                    font.bold: true
                                    text: qsTr("Clean:") + " " + calStatText(calCleanStat)
                                }
                                Item { Layout.fillWidth: true }

                                DisplayAndFeaturesBtns {
                                    implicitHeight: 60 * theme.scaleHeight
                                    implicitWidth: 60 * theme.scaleWidth
                                    color: calStatColor(calCleanStat)
                                    checkable: false
                                    enabled: calCleanStat === Yield.CAL_IDLE
                                    text: qsTr("Cal. Clean")
                                    onClicked: Yield.sendYieldCalCmd(Yield.CMD_CLEAN | Yield.CMD_START)
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6 * theme.scaleWidth

                                Comp.SpinBoxCustomized {
                                    id: cleanManSpin
                                    Layout.fillWidth: true
                                    from: 0; to: 1500; stepSize: 10
                                    editable: true
                                    value: 0
                                    text: "overlap ms"
                                }

                                DisplayAndFeaturesBtns {
                                    implicitHeight: 60 * theme.scaleHeight
                                    implicitWidth: 60 * theme.scaleWidth
                                    text: qsTr("Set Man"); checkable: false
                                    enabled: calCleanStat === Yield.CAL_IDLE
                                    onClicked: Yield.sendYieldCalCmd(
                                                   Yield.CMD_CLEAN | Yield.CMD_SET,
                                                   cleanManSpin.value)
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // ── Bottom bar ──

    Comp.IconButtonTransparent {
        id: back
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.bottomMargin: 20 * theme.scaleHeight
        anchors.leftMargin: 20 * theme.scaleWidth
        icon.source: prefix + "/images/back-button.png"
        onClicked: reloadYieldSettings()
    }

    Comp.IconButtonTransparent {
        id: loadSetYieldBtn
        anchors.bottom: parent.bottom
        anchors.left: back.right
        anchors.bottomMargin: 20 * theme.scaleHeight
        anchors.leftMargin: 20 * theme.scaleWidth
        icon.source: prefix + "/images/UpArrow64.png"
        onClicked: resetYieldDefaults()
    }

    Comp.IconButtonColor {
        id: yieldEnable
        height: loadSetYieldBtn.height
        anchors.bottom: parent.bottom
        anchors.left: loadSetYieldBtn.right
        anchors.bottomMargin: 20 * theme.scaleHeight
        anchors.leftMargin: 20 * theme.scaleWidth
        icon.source: prefix + "/images/SwitchOff.png"
        iconChecked: prefix + "/images/SwitchOn.png"
        checkable: true
        checked: SettingsManager.yield_isOn
        onClicked: {
            SettingsManager.yield_isOn = checked
            notSaved = true
        }
    }

    Comp.IconButtonTransparent {
        id: colorEditorBtn
        anchors.bottom: parent.bottom
        anchors.left: yieldEnable.right
        anchors.bottomMargin: 20 * theme.scaleHeight
        anchors.leftMargin: 20 * theme.scaleWidth
        icon.source: prefix + "/images/ColourPick.png"
        text: qsTr("Color Stops")
        onClicked: colorEditor.openEditor()
    }

    Comp.IconButtonTransparent {
        id: btnYieldSave
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        anchors.bottomMargin: 20 * theme.scaleHeight
        anchors.rightMargin: 20 * theme.scaleWidth
        icon.source: notSaved ? prefix + "/images/ToolAcceptNotSaved.png" : prefix + "/images/ToolAcceptChange.png"
        onClicked: saveYieldSettings()
    }

    YieldPages.YieldColorEditor {
        id: colorEditor
    }
}
