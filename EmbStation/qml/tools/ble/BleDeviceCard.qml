import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import AppleTheme 1.0
import "qrc:/components"

AppleCard {
    id: card
    height: 82

    property string deviceName: ""
    property string address: ""
    property int rssi: -100
    property int lastSeenMs: 0
    property string updatedAt: ""
    property string manufacturer: ""
    property string advDataHex: ""
    property string servicesSummary: ""
    property bool connectable: true

    signal connectClicked()
    signal copyAddressClicked()

    readonly property int signalBars: rssi >= -55 ? 4 : (rssi >= -70 ? 3 : (rssi >= -82 ? 2 : 1))
    readonly property color rssiColor: rssi >= -60 ? AppleTheme.success : (rssi >= -78 ? AppleTheme.warning : AppleTheme.danger)

    color: cardHover.containsMouse ? (AppleTheme.dark ? "#242426" : "#FCFCFE") : AppleTheme.cardBg

    MouseArea {
        id: cardHover
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.NoButton
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 14
        anchors.rightMargin: 14
        spacing: 14

        // Signal Indicator Pod
        Rectangle {
            Layout.preferredWidth: 48
            Layout.preferredHeight: 48
            radius: 12
            color: AppleTheme.surfaceSubtle
            Layout.alignment: Qt.AlignVCenter

            ColumnLayout {
                anchors.centerIn: parent
                spacing: 4
                Row {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 2.5
                    Repeater {
                        model: 4
                        Rectangle {
                            width: 4
                            height: 5 + index * 3
                            anchors.bottom: parent.bottom
                            radius: 1.5
                            color: index < card.signalBars ? card.rssiColor : AppleTheme.border
                        }
                    }
                }
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: card.rssi + ""
                    font.family: AppleTheme.fontMono
                    font.pixelSize: 10
                    font.bold: true
                    color: card.rssiColor
                }
            }
        }

        // Info Column
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Layout.alignment: Qt.AlignVCenter

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Label {
                    text: deviceName === "" ? "N/A" : deviceName
                    font.family: AppleTheme.fontDisplay
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                    color: AppleTheme.textPrimary
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                AppleBadge {
                    visible: manufacturer !== ""
                    tone: "accent"
                    text: manufacturer
                    implicitHeight: 20
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Label {
                    text: address
                    font.family: AppleTheme.fontMono
                    font.pixelSize: 11
                    color: AppleTheme.textSecondary
                }
                AppleButton {
                    visible: cardHover.containsMouse
                    variant: "ghost"
                    implicitHeight: 20
                    font.pixelSize: 10
                    text: "Copy MAC"
                    onClicked: card.copyAddressClicked()
                }
                Item { Layout.fillWidth: true }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                Label {
                    text: connectable ? "Connectable" : "Broadcast only"
                    font.pixelSize: 11
                    color: connectable ? AppleTheme.success : AppleTheme.textTertiary
                }
                Label {
                    visible: servicesSummary !== "" || advDataHex !== ""
                    text: servicesSummary !== ""
                          ? ("Svc: " + servicesSummary + (advDataHex !== "" ? ("  ·  Data: " + advDataHex) : ""))
                          : ("Data: " + advDataHex)
                    font.family: AppleTheme.fontMono
                    font.pixelSize: 10
                    color: AppleTheme.textSecondary
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                Item { visible: servicesSummary === "" && advDataHex === ""; Layout.fillWidth: true }
                Label {
                    text: lastSeenMs > 0 ? ("Δ " + lastSeenMs + " ms") : (updatedAt !== "" ? updatedAt : "New")
                    font.family: AppleTheme.fontMono
                    font.pixelSize: 10
                    color: AppleTheme.textTertiary
                }
            }
        }

        AppleButton {
            variant: "primary"
            text: "Connect"
            enabled: connectable
            Layout.alignment: Qt.AlignVCenter
            onClicked: card.connectClicked()
        }
    }
}
