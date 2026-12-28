import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore
import AppleTheme 1.0
import "qrc:/components"

Page {
    id: calcPage

    property alias inputAsHex: protocolUiSettings.inputAsHex
    onInputAsHexChanged: recompute()

    Settings {
        id: protocolUiSettings
        category: "ProtocolCalc"
        property bool inputAsHex: true
    }
    property string sampleText: "01 03 00 00 00 02"
    property var result: protocolCalc ? protocolCalc.analyze(sampleText, inputAsHex) : ({})
    property string copiedNotice: ""

    Component.onCompleted: recompute()

    function recompute() {
        if (protocolCalc)
            result = protocolCalc.analyze(inputArea.text, inputAsHex)
    }

    function copyVal(label, val) {
        if (!val || val === "—") return
        protocolCalc.copyText(val)
        copiedNotice = "Copied " + label + ": " + val
        noticeTimer.restart()
    }

    Timer {
        id: noticeTimer
        interval: 2200
        onTriggered: copiedNotice = ""
    }

    component MetricTile: Rectangle {
        property string title: ""
        property string value: "—"
        property string subtitle: ""
        signal tileClicked()

        Layout.fillWidth: true
        implicitHeight: 74
        radius: AppleTheme.radiusMd
        color: tileMouse.containsMouse ? AppleTheme.surfaceHover : AppleTheme.surfaceSubtle

        Behavior on color { ColorAnimation { duration: 120 } }

        MouseArea {
            id: tileMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: parent.tileClicked()
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 2

            RowLayout {
                Layout.fillWidth: true
                Label {
                    text: title
                    font.family: AppleTheme.fontSans
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                    color: AppleTheme.textSecondary
                    Layout.fillWidth: true
                }
                Label {
                    visible: tileMouse.containsMouse && value !== "—"
                    text: qsTr("Copy")
                    font.pixelSize: 10
                    font.weight: Font.DemiBold
                    color: AppleTheme.accent
                }
            }

            Label {
                text: value
                font.family: AppleTheme.fontMono
                font.pixelSize: 16
                font.weight: Font.DemiBold
                color: AppleTheme.textPrimary
                elide: Text.ElideRight
                Layout.fillWidth: true
            }

            Label {
                visible: subtitle !== ""
                text: subtitle
                font.pixelSize: 10
                color: AppleTheme.textTertiary
            }
        }
    }

    background: Rectangle { color: AppleTheme.windowBg }

    ScrollView {
        anchors.fill: parent
        contentWidth: availableWidth
        clip: true

        ColumnLayout {
            x: AppleTheme.pageMargin
            y: AppleTheme.pageMargin
            width: parent.width - AppleTheme.pageMargin * 2
            spacing: AppleTheme.sectionGap

            // ── Input Payload Card ───────────────────────────
            AppleCard {
                Layout.fillWidth: true
                implicitHeight: inputCol.implicitHeight + 16

                ColumnLayout {
                    id: inputCol
                    anchors.fill: parent
                    anchors.margins: AppleTheme.cardPadding
                    spacing: AppleTheme.sectionGap

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        Label {
                            text: qsTr("Payload Input")
                            font.family: AppleTheme.fontDisplay
                            font.pixelSize: 15
                            font.weight: Font.DemiBold
                            color: AppleTheme.textPrimary
                        }

                        AppleSegmentedControl {
                            model: ["HEX", "ASCII / UTF-8"]
                            currentIndex: inputAsHex ? 0 : 1
                            onSelected: function(idx) {
                                inputAsHex = (idx === 0)
                                recompute()
                            }
                        }

                        AppleBadge {
                            tone: result.valid ? "accent" : "danger"
                            text: result.valid ? ((result.byteLength || 0) + " " + qsTr("bytes")) : qsTr("Invalid HEX")
                        }

                        Item { Layout.fillWidth: true }

                        Label {
                            visible: copiedNotice !== ""
                            text: copiedNotice
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                            color: AppleTheme.success
                            elide: Text.ElideRight
                            Layout.maximumWidth: 260
                        }

                        AppleButton {
                            variant: "ghost"
                            text: qsTr("Clear")
                            onClicked: { inputArea.text = ""; recompute() }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 82
                        radius: AppleTheme.radiusMd
                        color: inputArea.activeFocus ? AppleTheme.inputFocusBg : AppleTheme.inputBg
                        border.width: (!result.valid || inputArea.activeFocus) ? 2 : 0
                        border.color: !result.valid ? AppleTheme.danger : AppleTheme.accent

                        ScrollView {
                            anchors.fill: parent
                            anchors.margins: 6
                            clip: true
                            TextArea {
                                id: inputArea
                                text: sampleText
                                placeholderText: inputAsHex ? qsTr("Enter HEX bytes, e.g. 01 03 00 00 00 02") : qsTr("Enter ASCII / UTF-8 text...")
                                placeholderTextColor: AppleTheme.textTertiary
                                color: AppleTheme.textPrimary
                                font.family: AppleTheme.fontMono
                                font.pixelSize: 13
                                wrapMode: TextEdit.Wrap
                                selectByMouse: true
                                background: null
                                ContextMenu.menu: AppleTextContextMenu { editor: inputArea }
                                onTextChanged: recompute()
                            }
                        }
                    }

                    // Instant Cross-Representation Preview
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        Label {
                            text: inputAsHex ? "ASCII:" : "HEX:"
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                            color: AppleTheme.textSecondary
                        }
                        Label {
                            Layout.fillWidth: true
                            text: inputAsHex ? (result.ascii || "—") : (result.hex || "—")
                            font.family: AppleTheme.fontMono
                            font.pixelSize: 12
                            color: AppleTheme.textPrimary
                            elide: Text.ElideRight
                        }
                        AppleButton {
                            variant: "tinted"
                            implicitHeight: 26
                            text: qsTr("Copy Modbus Frame")
                            enabled: !!result.frameModbusLe
                            onClicked: copyVal("Modbus Frame", result.frameModbusLe)
                        }
                    }
                }
            }

            // ── Checksum Bento Card ──────────────────────────
            AppleCard {
                Layout.fillWidth: true
                implicitHeight: crcCol.implicitHeight + 32

                ColumnLayout {
                    id: crcCol
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 12

                    Label {
                        text: qsTr("Checksums & CRCs")
                        font.family: AppleTheme.fontDisplay
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                        color: AppleTheme.textPrimary
                    }

                    GridLayout {
                        Layout.fillWidth: true
                        columns: 3
                        columnSpacing: 10
                        rowSpacing: 10

                        MetricTile { title: "CRC16-Modbus (LE)"; value: result.crc16ModbusLe || "—"; subtitle: qsTr("Low byte first"); onTileClicked: copyVal(title, value) }
                        MetricTile { title: "CRC16-Modbus (BE)"; value: result.crc16ModbusBe || "—"; subtitle: qsTr("High byte first"); onTileClicked: copyVal(title, value) }
                        MetricTile { title: "CRC16-CCITT (0x1021)"; value: result.crc16Ccitt || "—"; subtitle: "Init 0xFFFF"; onTileClicked: copyVal(title, value) }
                        MetricTile { title: "CRC32 (IEEE 802.3)"; value: result.crc32 || "—"; subtitle: "Poly 0xEDB88320"; onTileClicked: copyVal(title, value) }
                        MetricTile { title: qsTr("Checksum Sum8"); value: result.sum8 || "—"; subtitle: qsTr("Sum mod 256"); onTileClicked: copyVal(title, value) }
                        MetricTile { title: qsTr("Checksum XOR8"); value: result.xor8 || "—"; subtitle: qsTr("Bitwise XOR"); onTileClicked: copyVal(title, value) }
                    }
                }
            }

            // ── Endian & Scalar Inspector Card ───────────────
            AppleCard {
                Layout.fillWidth: true
                implicitHeight: endCol.implicitHeight + 32

                ColumnLayout {
                    id: endCol
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 12

                    Label {
                        text: qsTr("Byte Endian Inspector (First 2 / 4 Bytes)")
                        font.family: AppleTheme.fontDisplay
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                        color: AppleTheme.textPrimary
                    }

                    GridLayout {
                        Layout.fillWidth: true
                        columns: 3
                        columnSpacing: 10
                        rowSpacing: 10

                        MetricTile { title: qsTr("UInt16 (Little-Endian)"); value: result.uint16Le || "—"; onTileClicked: copyVal(title, value) }
                        MetricTile { title: qsTr("Int32 (Little-Endian)"); value: result.int32Le || "—"; onTileClicked: copyVal(title, value) }
                        MetricTile { title: qsTr("Float32 (Little-Endian)"); value: result.float32Le || "—"; onTileClicked: copyVal(title, value) }
                        MetricTile { title: qsTr("UInt16 (Big-Endian)"); value: result.uint16Be || "—"; onTileClicked: copyVal(title, value) }
                        MetricTile { title: qsTr("Int32 (Big-Endian)"); value: result.int32Be || "—"; onTileClicked: copyVal(title, value) }
                        MetricTile { title: qsTr("Float32 (Big-Endian)"); value: result.float32Be || "—"; onTileClicked: copyVal(title, value) }
                    }
                }
            }

            Item { Layout.preferredHeight: 16 }
        }
    }
}
