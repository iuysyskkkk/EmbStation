import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import AppleTheme 1.0
import EmbScope 1.0
import "qrc:/components"

Page {
    id: scopePage

    property bool showChannelsPanel: true
    property bool showCommandsPanel: true

    background: Rectangle { color: AppleTheme.windowBg }

    // Support dragging a .json profile directly onto the Wave Scope page
    DropArea {
        anchors.fill: parent
        keys: ["text/uri-list"]
        onDropped: function(drop) {
            if (drop.hasUrls && drop.urls.length > 0 && scopeapp) {
                var u = String(drop.urls[0])
                if (u.toLowerCase().endsWith(".json"))
                    scopeapp.importProfileFromUrl(u)
            }
        }
    }

    // Floating overlay parent for cross-pane channel drag ghost
    Item {
        id: dragOverlay
        anchors.fill: parent
        z: 999
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 14
        spacing: 10

        // ── 1. Multi-Source Port & Protocol Toolbar ───────────
        ScopeSourceBar {
            Layout.fillWidth: true
            scope: scopeapp
            showChannelsPanel: scopePage.showChannelsPanel
            showCommandsPanel: scopePage.showCommandsPanel
            onToggleChannelsRequested: scopePage.showChannelsPanel = !scopePage.showChannelsPanel
            onToggleCommandsRequested: scopePage.showCommandsPanel = !scopePage.showCommandsPanel
            onProtocolHelpRequested: protocolSpecPopup.open()
        }

        // ── 2. Main Split Stage: Stacked Plots + Channels + Commands ─
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 10

            // Center Stacked Multi-Group Oscilloscope Canvas
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 8

                Repeater {
                    model: scopeapp ? scopeapp.groupsList : []

                    delegate: AppleCard {
                        id: plotCard
                        readonly property var groupData: modelData
                        readonly property int gid: groupData.id
                        readonly property var chList: groupData.channels || []

                        Layout.fillWidth: true
                        Layout.fillHeight: !groupData.collapsed
                        Layout.minimumHeight: groupData.collapsed ? 36 : 140
                        border.color: plotDrop.containsDrag ? AppleTheme.accent : AppleTheme.hairline
                        border.width: plotDrop.containsDrag ? 2 : 1

                        // Allow dragging any channel straight onto a plot pane to stack it here!
                        DropArea {
                            id: plotDrop
                            anchors.fill: parent
                            keys: ["scope-channel"]
                            onDropped: function(drop) {
                                if (scopeapp && channelPanel.draggingChannelIndex >= 0) {
                                    scopeapp.moveChannelToGroup(channelPanel.draggingChannelIndex, plotCard.gid)
                                    drop.accept()
                                }
                            }
                        }

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 8
                            spacing: 6

                            // Group Plot Header + Channel Legend Chips
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                Label {
                                    text: groupData.name
                                    font.family: AppleTheme.fontDisplay
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                    color: AppleTheme.textPrimary
                                }

                                // Stacked Channel Legend Pills
                                Flickable {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 22
                                    clip: true
                                    contentWidth: legendRow.implicitWidth
                                    contentHeight: height
                                    flickableDirection: Flickable.HorizontalFlick

                                    Row {
                                        id: legendRow
                                        anchors.verticalCenter: parent.verticalCenter
                                        spacing: 8
                                        Repeater {
                                            model: plotCard.chList
                                            delegate: Row {
                                                spacing: 4
                                                opacity: modelData.visible ? 1.0 : 0.4
                                                Rectangle {
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    width: 8; height: 8; radius: 4
                                                    color: modelData.color
                                                }
                                                Label {
                                                    text: modelData.name + " " + modelData.latestText
                                                    font.family: AppleTheme.fontMono
                                                    font.pixelSize: 10
                                                    color: AppleTheme.textSecondary
                                                }
                                            }
                                        }
                                    }
                                }

                                AppleButton {
                                    variant: "secondary"
                                    implicitHeight: 22
                                    font.pixelSize: 10
                                    active: !!groupData.autoY
                                    text: "Auto Y"
                                    onClicked: if (scopeapp) scopeapp.setGroupAutoY(plotCard.gid, !groupData.autoY)
                                }

                                AppleButton {
                                    variant: "ghost"
                                    pill: false
                                    implicitWidth: 22
                                    implicitHeight: 22
                                    font.pixelSize: 10
                                    text: groupData.collapsed ? "+" : "−"
                                    onClicked: if (scopeapp) scopeapp.setGroupCollapsed(plotCard.gid, !groupData.collapsed)
                                }
                            }

                            // Native High-FPS C++ WavePlot Renderer
                            WavePlot {
                                visible: !groupData.collapsed
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                store: scopeapp ? scopeapp.store : null
                                groupId: plotCard.gid
                                darkTheme: AppleTheme.dark
                            }
                        }
                    }
                }
            }

            // Right Panel 1: Drag-and-Drop Channel Grouping
            ScopeChannelSidebar {
                id: channelPanel
                visible: scopePage.showChannelsPanel
                Layout.fillHeight: true
                Layout.preferredWidth: 238
                scope: scopeapp
                dragOverlayParent: dragOverlay
            }

            // Right Panel 2: Custom Commands & Parameter Sliders
            ScopeCommandDrawer {
                visible: scopePage.showCommandsPanel
                Layout.fillHeight: true
                Layout.preferredWidth: 256
                scope: scopeapp
            }
        }

        // ── 3. Bottom Telemetry Status & Shortcut Bar ─────────
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 28
            radius: AppleTheme.radiusSm
            color: AppleTheme.surfaceSubtle

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                spacing: 12

                AppleBadge {
                    tone: (scopeapp && scopeapp.connected) ? "success" : "neutral"
                    text: (scopeapp && scopeapp.connected) ? (Math.round(scopeapp.sampleRateHz) + " Hz") : "Idle"
                }

                Label {
                    font.family: AppleTheme.fontMono
                    font.pixelSize: 11
                    color: AppleTheme.textSecondary
                    text: "Samples: " + (scopeapp ? scopeapp.sampleCount : 0)
                          + "  ·  X Win: " + (scopeapp ? scopeapp.xWindowText : "10.00 s")
                          + (scopeapp && scopeapp.crcErrors > 0 ? ("  ·  CRC Err: " + scopeapp.crcErrors) : "")
                }

                Item { Layout.fillWidth: true }

                Label {
                    font.pixelSize: 11
                    color: (scopeapp && scopeapp.statusIsError) ? AppleTheme.danger : AppleTheme.textSecondary
                    text: (scopeapp && scopeapp.statusMessage !== "")
                          ? scopeapp.statusMessage
                          : "Ctrl+Wheel: Zoom X  ·  Shift+Wheel: Zoom Y  ·  Drag: Pan  ·  Double-Click: Fit"
                    elide: Text.ElideRight
                    Layout.maximumWidth: 480
                }
            }
        }
    }

    // ── Protocol Reference Modal (C Firmware Snippets) ────────
    Popup {
        id: protocolSpecPopup
        anchors.centerIn: parent
        width: 560
        modal: true
        padding: 22

        Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, AppleTheme.dark ? 0.55 : 0.25) }
        background: Rectangle {
            color: AppleTheme.cardBg
            border.color: AppleTheme.hairline
            border.width: 1
            radius: 16
        }

        contentItem: ColumnLayout {
            spacing: 10

            Label {
                text: "Wave Scope Telemetry Protocols"
                font.family: AppleTheme.fontDisplay
                font.pixelSize: 17
                font.weight: Font.DemiBold
                color: AppleTheme.textPrimary
            }

            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                font.pixelSize: 12
                color: AppleTheme.textSecondary
                text: "Transport-agnostic: send any protocol below over UART, USB-CDC, J-Link RTT (TCP 127.0.0.1:19021), OpenOCD RTT (TCP 9090), or UDP."
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: AppleTheme.hairline }

            Label { text: "1. CSV / Key:Val (Easiest for printf / SEGGER_RTT_printf)"; font.weight: Font.DemiBold; font.pixelSize: 12; color: AppleTheme.accent }
            Label {
                Layout.fillWidth: true
                font.family: AppleTheme.fontMono
                font.pixelSize: 11
                color: AppleTheme.textPrimary
                wrapMode: Text.Wrap
                text: "printf(\"Id:%.3f,Iq:%.3f,Speed:%.1f\\n\", id, iq, rpm);\n// or plain CSV:  1.25, 3.40, 1500.0\\n"
            }

            Label { text: "2. JustFloat (VOFA+ Compatible High-Speed Binary)"; font.weight: Font.DemiBold; font.pixelSize: 12; color: AppleTheme.accent }
            Label {
                Layout.fillWidth: true
                font.family: AppleTheme.fontMono
                font.pixelSize: 11
                color: AppleTheme.textPrimary
                wrapMode: Text.Wrap
                text: "float ch[N] (Little-Endian) + 4-byte tail { 0x00, 0x00, 0x80, 0x7F }"
            }

            Label { text: "3. EmbFrame (CRC16-Protected Industrial Motor Frame)"; font.weight: Font.DemiBold; font.pixelSize: 12; color: AppleTheme.accent }
            Label {
                Layout.fillWidth: true
                font.family: AppleTheme.fontMono
                font.pixelSize: 11
                color: AppleTheme.textPrimary
                wrapMode: Text.Wrap
                text: "[0xAA][0x55][Type: 0x01=f32 / 0x02=i16 / 0x03=i32][Count: 1..32][Payload LE][CRC16-Modbus LE]"
            }

            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                AppleButton { variant: "primary"; text: "Got it"; onClicked: protocolSpecPopup.close() }
            }
        }
    }
}
