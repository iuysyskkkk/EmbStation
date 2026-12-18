import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import AppleTheme 1.0
import EmbUI 1.0

Page {
    id: root
    background: Rectangle { color: AppleTheme.windowBg }

    property int regValue: 0x0000A53C
    property real sampleTime: 0.0

    function hexString(v) {
        return "0x" + ((v >>> 0).toString(16).toUpperCase().padStart(8, "0"))
    }

    function toggleBit(b) {
        regValue = (regValue ^ (1 << b)) >>> 0
        if (typeof toolHost !== "undefined" && toolHost)
            toolHost.setStatus(hexString(regValue), true)
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 18
        spacing: 14

        AppleCard {
            Layout.fillWidth: true
            implicitHeight: topRow.implicitHeight + 28

            RowLayout {
                id: topRow
                anchors.fill: parent
                anchors.margins: 14
                spacing: 12

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Label {
                        text: "32-bit MCU Register Bitfield Inspector (External QML Plugin)"
                        font.family: AppleTheme.fontDisplay
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                        color: AppleTheme.textPrimary
                    }
                    Label {
                        text: "Loaded dynamically from disk without recompiling EmbStation.exe — uses AppleTheme & EmbUI 1.0"
                        font.pixelSize: 11
                        color: AppleTheme.textSecondary
                    }
                }

                AppleBadge {
                    tone: "accent"
                    text: root.hexString(root.regValue)
                }

                AppleButton {
                    variant: "secondary"
                    text: "Copy HEX"
                    onClicked: if (typeof toolHost !== "undefined" && toolHost) toolHost.copyText(root.hexString(root.regValue))
                }

                AppleButton {
                    variant: "primary"
                    text: "Push to Wave Scope"
                    onClicked: {
                        if (typeof toolHost !== "undefined" && toolHost) {
                            toolHost.configureScopeSchema(9, JSON.stringify({
                                name: "Bitfield_Plugin",
                                mode: "event",
                                ch: [
                                    { n: "BIT0", kind: "logic", t: "u8", g: "Plugin Logic", c: "#0071E3" },
                                    { n: "BIT1", kind: "logic", t: "u8", g: "Plugin Logic", c: "#30D158" },
                                    { n: "BIT2", kind: "logic", t: "u8", g: "Plugin Logic", c: "#FF9F0A" },
                                    { n: "BIT3", kind: "logic", t: "u8", g: "Plugin Logic", c: "#FF453A" }
                                ]
                            }))
                            toolHost.pushScopeSample(9, root.sampleTime, [
                                (root.regValue >> 0) & 1,
                                (root.regValue >> 1) & 1,
                                (root.regValue >> 2) & 1,
                                (root.regValue >> 3) & 1
                            ])
                            root.sampleTime += 0.1
                            toolHost.setStatus("Pushed @ " + root.sampleTime.toFixed(1) + "s", true)
                        }
                    }
                }
            }
        }

        AppleCard {
            Layout.fillWidth: true
            Layout.fillHeight: true

            GridLayout {
                anchors.fill: parent
                anchors.margins: 16
                columns: 8
                rowSpacing: 10
                columnSpacing: 10

                Repeater {
                    model: 32
                    delegate: Rectangle {
                        readonly property int bitIndex: 31 - index
                        readonly property bool bitOn: ((root.regValue >>> bitIndex) & 1) === 1
                        Layout.fillWidth: true
                        Layout.preferredHeight: 54
                        radius: AppleTheme.radiusMd
                        color: bitOn ? AppleTheme.accentTint : AppleTheme.surfaceSubtle
                        border.color: bitOn ? AppleTheme.accent : AppleTheme.hairline
                        border.width: bitOn ? 1.5 : 1

                        ColumnLayout {
                            anchors.centerIn: parent
                            spacing: 2
                            Label {
                                Layout.alignment: Qt.AlignHCenter
                                text: "B" + bitIndex
                                font.family: AppleTheme.fontMono
                                font.pixelSize: 10
                                color: AppleTheme.textTertiary
                            }
                            Label {
                                Layout.alignment: Qt.AlignHCenter
                                text: bitOn ? "1" : "0"
                                font.family: AppleTheme.fontMono
                                font.pixelSize: 16
                                font.weight: Font.Bold
                                color: bitOn ? AppleTheme.accent : AppleTheme.textPrimary
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.toggleBit(bitIndex)
                        }
                    }
                }
            }
        }
    }
}
