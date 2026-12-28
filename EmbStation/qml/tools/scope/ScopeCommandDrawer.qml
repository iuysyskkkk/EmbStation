import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import AppleTheme 1.0
import "qrc:/components"

AppleCard {
    id: cmdDrawer

    property var scope
    property bool showAddForm: false
    property bool liveSliderSend: true

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 10
        spacing: 8

        // Header
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Label {
                text: qsTr("Control Commands")
                font.family: AppleTheme.fontDisplay
                font.pixelSize: 13
                font.weight: Font.DemiBold
                color: AppleTheme.textPrimary
                Layout.fillWidth: true
            }
            AppleCheckBox {
                text: qsTr("Live")
                checked: cmdDrawer.liveSliderSend
                onToggled: cmdDrawer.liveSliderSend = checked
            }
            AppleButton {
                variant: "tinted"
                implicitHeight: 24
                font.pixelSize: 11
                text: cmdDrawer.showAddForm ? qsTr("Close") : qsTr("+ Cmd")
                onClicked: cmdDrawer.showAddForm = !cmdDrawer.showAddForm
            }
        }

        // Quick Raw Send Row
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            AppleTextField {
                id: rawCmdField
                Layout.fillWidth: true
                implicitHeight: 28
                font.family: AppleTheme.fontMono
                font.pixelSize: 11
                placeholderText: rawHexCheck.checked ? "AA 55 01 02" : "SPEED=2000\\n"
                onAccepted: {
                    if (scope && text.trim() !== "")
                        scope.sendRawCommand(text, rawHexCheck.checked)
                }
            }
            AppleCheckBox { id: rawHexCheck; text: "HEX" }
            AppleButton {
                variant: "primary"
                implicitHeight: 28
                text: qsTr("Send")
                enabled: scope && scope.connected && rawCmdField.text.trim() !== ""
                onClicked: if (scope) scope.sendRawCommand(rawCmdField.text, rawHexCheck.checked)
            }
        }

        // Add Custom Command Form
        Rectangle {
            visible: cmdDrawer.showAddForm
            Layout.fillWidth: true
            implicitHeight: addFormCol.implicitHeight + 16
            radius: AppleTheme.radiusMd
            color: AppleTheme.surfaceSubtle
            border.color: AppleTheme.hairline
            border.width: 1

            ColumnLayout {
                id: addFormCol
                anchors.fill: parent
                anchors.margins: 8
                spacing: 6

                AppleTextField { id: newName; Layout.fillWidth: true; implicitHeight: 26; placeholderText: qsTr("Name (e.g. Target Speed)") }
                AppleTextField { id: newTpl; Layout.fillWidth: true; implicitHeight: 26; font.family: AppleTheme.fontMono; placeholderText: qsTr("Template (e.g. SPEED={val}\\n)") }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    AppleCheckBox { id: newHex; text: "HEX" }
                    AppleCheckBox { id: newHasParam; text: qsTr("Param Slider"); checked: true }
                }

                RowLayout {
                    visible: newHasParam.checked
                    Layout.fillWidth: true
                    spacing: 4
                    AppleTextField { id: newMin; Layout.fillWidth: true; implicitHeight: 24; text: "0"; placeholderText: qsTr("Min") }
                    AppleTextField { id: newMax; Layout.fillWidth: true; implicitHeight: 24; text: "100"; placeholderText: qsTr("Max") }
                    AppleTextField { id: newStep; Layout.fillWidth: true; implicitHeight: 24; text: "1"; placeholderText: qsTr("Step") }
                }

                AppleButton {
                    Layout.fillWidth: true
                    variant: "primary"
                    implicitHeight: 26
                    text: qsTr("Add Command")
                    onClicked: {
                        if (!scope || newTpl.text.trim() === "") return
                        var mnNum = Number(newMin.text)
                        var mxNum = Number(newMax.text)
                        var stNum = Number(newStep.text)
                        var mn = (newMin.text.trim() === "" || isNaN(mnNum)) ? 0 : mnNum
                        var mx = (newMax.text.trim() === "" || isNaN(mxNum)) ? 100 : mxNum
                        var st = (newStep.text.trim() === "" || isNaN(stNum) || stNum <= 0) ? 1 : stNum
                        var dec = st < 0.01 ? 3 : (st < 0.1 ? 2 : (st < 1 ? 1 : 0))
                        scope.addCommand(newName.text, newTpl.text, newHex.checked, newHasParam.checked, mn, mn, mx, st, dec)
                        newName.text = ""
                        newTpl.text = ""
                        cmdDrawer.showAddForm = false
                    }
                }
            }
        }

        // Scrollable Custom Commands List
        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: availableWidth

            ColumnLayout {
                width: parent.width
                spacing: 8

                Repeater {
                    model: scope ? scope.commandsList : []

                    delegate: Rectangle {
                        id: cmdCard
                        readonly property var cmd: modelData
                        property real localVal: Number(cmd.value)
                        Layout.fillWidth: true
                        implicitHeight: cmdItemCol.implicitHeight + 14
                        radius: AppleTheme.radiusMd
                        color: AppleTheme.surfaceSubtle
                        border.color: AppleTheme.hairline
                        border.width: 1

                        ColumnLayout {
                            id: cmdItemCol
                            anchors.fill: parent
                            anchors.margins: 7
                            spacing: 6

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                Label {
                                    text: cmd.name
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                    color: AppleTheme.textPrimary
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                }
                                Label {
                                    visible: !!cmd.hasParam
                                    text: cmdCard.localVal.toFixed(cmd.decimals || 0)
                                    font.family: AppleTheme.fontMono
                                    font.pixelSize: 11
                                    font.bold: true
                                    color: AppleTheme.accent
                                }
                                AppleButton {
                                    variant: "primary"
                                    implicitHeight: 22
                                    font.pixelSize: 10
                                    text: qsTr("Send")
                                    enabled: scope && scope.connected
                                    onClicked: if (scope) scope.sendCommand(cmd.index)
                                }
                                AppleButton {
                                    variant: "ghost"
                                    pill: false
                                    implicitWidth: 20
                                    implicitHeight: 20
                                    font.pixelSize: 10
                                    text: "✕"
                                    onClicked: if (scope) scope.removeCommand(cmd.index)
                                }
                            }

                            AppleSlider {
                                visible: !!cmd.hasParam
                                Layout.fillWidth: true
                                from: cmd.minVal
                                to: cmd.maxVal
                                stepSize: cmd.step
                                value: cmdCard.localVal
                                onMoved: {
                                    cmdCard.localVal = value
                                    if (scope)
                                        scope.setCommandValue(cmd.index, value, cmdDrawer.liveSliderSend)
                                }
                            }

                            Label {
                                Layout.fillWidth: true
                                text: (cmd.asHex ? "[HEX] " : "") + cmd.commandTemplate.replace(/\r/g, "\\r").replace(/\n/g, "\\n")
                                font.family: AppleTheme.fontMono
                                font.pixelSize: 10
                                color: AppleTheme.textTertiary
                                elide: Text.ElideRight
                            }
                        }
                    }
                }
            }
        }
    }
}
