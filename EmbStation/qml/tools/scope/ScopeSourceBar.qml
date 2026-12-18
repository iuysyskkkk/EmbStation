import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import AppleTheme 1.0
import "qrc:/components"

AppleCard {
    id: sourceBar

    property var scope
    property bool showChannelsPanel: true
    property bool showCommandsPanel: true

    signal toggleChannelsRequested()
    signal toggleCommandsRequested()
    signal protocolHelpRequested()

    implicitHeight: barCol.implicitHeight + 20

    ColumnLayout {
        id: barCol
        anchors.fill: parent
        anchors.margins: 10
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        spacing: 8

        // Row 1: Source Type + Port Settings + Protocol + Connect CTA
        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            Flow {
                Layout.fillWidth: true
                spacing: 8

                // Transport Type Picker
                AppleComboBox {
                    id: sourceTypeCombo
                    width: 168
                    enabled: !scope || (!scope.connected && !scope.connecting)
                    model: [
                        "Serial (COM / CDC)",
                        "J-Link RTT (Native)",
                        "TCP / RTT Bridge",
                        "USB HID",
                        "USB Bulk (WinUSB)",
                        "UDP",
                        "Local Feeder",
                        "Motor FOC Sim"
                    ]
                    currentIndex: {
                        var idx = scope ? model.indexOf(scope.sourceType) : 7
                        return idx >= 0 ? idx : 7
                    }
                    onActivated: if (scope) scope.sourceType = currentText
                }

                // ── Serial (COM / CDC) Port Controls ──────────
                Row {
                    visible: scope && scope.sourceType === "Serial (COM / CDC)"
                    spacing: 6
                    AppleComboBox {
                        id: serPortCombo
                        width: 210
                        enabled: !scope.connected && !scope.connecting
                        model: scope ? scope.availableSerialPortsDisplay : []
                        currentIndex: {
                            if (!scope || scope.availableSerialPorts.length === 0) return -1
                            var i = scope.availableSerialPorts.indexOf(scope.serialPortName)
                            return i >= 0 ? i : 0
                        }
                        onActivated: {
                            if (scope && currentIndex >= 0 && currentIndex < scope.availableSerialPorts.length)
                                scope.serialPortName = scope.availableSerialPorts[currentIndex]
                        }
                    }
                    AppleButton {
                        variant: "secondary"
                        text: "Refresh"
                        enabled: !scope.connected && !scope.connecting
                        onClicked: if (scope) scope.refreshSerialPorts()
                    }
                    AppleComboBox {
                        id: serBaudCombo
                        width: 102
                        editable: true
                        enabled: !scope.connected && !scope.connecting
                        model: ["115200", "230400", "460800", "921600", "1000000", "2000000", "57600", "9600"]
                        Component.onCompleted: editText = scope ? String(scope.serialBaudRate) : "115200"
                        onActivated: if (scope) scope.serialBaudRate = Number(currentText) || 115200
                        onEditTextChanged: {
                            var v = Number(editText)
                            if (scope && v > 0) scope.serialBaudRate = v
                        }
                    }
                }

                // ── Native SEGGER J-Link RTT Controls (Shared Component) ─
                JLinkRttConfigBar {
                    visible: scope && scope.sourceType === "J-Link RTT (Native)"
                    controlsEnabled: !scope || (!scope.connected && !scope.connecting)
                    channelsEnabled: true
                    sessionConnected: scope && scope.connected
                    device: scope ? scope.rttDevice : "STM32F407VG"
                    iface: scope ? scope.rttInterface : "SWD"
                    speedKhz: scope ? scope.rttSpeedKhz : 4000
                    upChannel: scope ? scope.rttUpChannel : 1
                    showDownChannel: false
                    rttAddress: scope ? scope.rttAddress : ""
                    dllDetected: scope && scope.rttDllDetected
                    dllPath: scope ? scope.rttDllPath : ""
                    onDeviceEdited: function(v) { if (scope) scope.rttDevice = v }
                    onIfaceEdited: function(v) { if (scope) scope.rttInterface = v }
                    onSpeedKhzEdited: function(v) { if (scope) scope.rttSpeedKhz = v }
                    onUpChannelEdited: function(v) { if (scope) scope.rttUpChannel = v }
                    onRttAddressEdited: function(v) { if (scope) scope.rttAddress = v }
                    onLocateDllClicked: if (scope) scope.pickJLinkDll()
                }

                // ── TCP / RTT Bridge Controls ─────────────────
                Row {
                    visible: scope && scope.sourceType === "TCP / RTT Bridge"
                    spacing: 6
                    AppleTextField {
                        width: 118
                        enabled: !scope.connected && !scope.connecting
                        font.family: AppleTheme.fontMono
                        text: scope ? scope.tcpHost : "127.0.0.1"
                        placeholderText: "Host IP"
                        onEditingFinished: if (scope) scope.tcpHost = text
                    }
                    Label { anchors.verticalCenter: parent.verticalCenter; text: ":"; color: AppleTheme.textTertiary }
                    AppleTextField {
                        width: 68
                        enabled: !scope.connected && !scope.connecting
                        font.family: AppleTheme.fontMono
                        text: scope ? String(scope.tcpPort) : "19021"
                        validator: IntValidator { bottom: 1; top: 65535 }
                        onEditingFinished: if (scope) scope.tcpPort = Number(text) || 19021
                    }
                    AppleButton {
                        variant: "secondary"
                        implicitHeight: 28
                        font.pixelSize: 11
                        text: "J-Link 19021"
                        enabled: !scope.connected && !scope.connecting
                        ToolTip.visible: hovered
                        ToolTip.text: "127.0.0.1:19021 (SEGGER Ozone / JLinkGDBServer RTT Bridge)"
                        onClicked: if (scope) scope.applyTcpPreset("J-Link")
                    }
                    AppleButton {
                        variant: "secondary"
                        implicitHeight: 28
                        font.pixelSize: 11
                        text: "OpenOCD"
                        enabled: !scope.connected && !scope.connecting
                        ToolTip.visible: hovered
                        ToolTip.text: "127.0.0.1:9090 (OpenOCD RTT Server)"
                        onClicked: if (scope) scope.applyTcpPreset("OpenOCD")
                    }
                }

                // ── Native USB HID Controls ───────────────────
                Row {
                    visible: scope && scope.sourceType === "USB HID"
                    spacing: 6
                    AppleComboBox {
                        width: 248
                        enabled: !scope.connected && !scope.connecting
                        model: scope ? scope.availableHidDevicesDisplay : []
                        currentIndex: {
                            if (!scope || scope.availableHidDevices.length === 0) return -1
                            var i = scope.availableHidDevices.indexOf(scope.hidDevicePath)
                            return i >= 0 ? i : 0
                        }
                        onActivated: {
                            if (scope && currentIndex >= 0 && currentIndex < scope.availableHidDevices.length)
                                scope.hidDevicePath = scope.availableHidDevices[currentIndex]
                        }
                    }
                    AppleButton {
                        variant: "secondary"
                        text: "Refresh"
                        enabled: !scope.connected && !scope.connecting
                        onClicked: if (scope) scope.refreshUsbHidDevices()
                    }
                    AppleCheckBox {
                        anchors.verticalCenter: parent.verticalCenter
                        enabled: !scope.connected && !scope.connecting
                        text: "Strip ID"
                        checked: !scope || scope.hidStripReportId
                        ToolTip.visible: hovered
                        ToolTip.text: "Strip Windows 1-byte HID Report ID prefix from received reports"
                        onToggled: if (scope) scope.hidStripReportId = checked
                    }
                }

                // ── Native USB Bulk (WinUSB) Controls ─────────
                Row {
                    visible: scope && scope.sourceType === "USB Bulk (WinUSB)"
                    spacing: 6
                    AppleComboBox {
                        width: 224
                        enabled: !scope.connected && !scope.connecting
                        model: scope ? scope.availableWinUsbDevicesDisplay : []
                        currentIndex: {
                            if (!scope || scope.availableWinUsbDevices.length === 0) return -1
                            var i = scope.availableWinUsbDevices.indexOf(scope.winUsbDevicePath)
                            return i >= 0 ? i : 0
                        }
                        onActivated: {
                            if (scope && currentIndex >= 0 && currentIndex < scope.availableWinUsbDevices.length)
                                scope.winUsbDevicePath = scope.availableWinUsbDevices[currentIndex]
                        }
                    }
                    AppleButton {
                        variant: "secondary"
                        text: "Refresh"
                        enabled: !scope.connected && !scope.connecting
                        onClicked: if (scope) scope.refreshWinUsbDevices()
                    }
                    AppleTextField {
                        width: 58
                        enabled: !scope.connected && !scope.connecting
                        font.family: AppleTheme.fontMono
                        text: scope ? scope.winUsbInEpHex : ""
                        placeholderText: "IN Auto"
                        ToolTip.visible: hovered
                        ToolTip.text: "Optional Bulk IN endpoint hex (e.g. 0x81). Leave empty for Auto."
                        onEditingFinished: if (scope) scope.winUsbInEpHex = text
                    }
                    AppleTextField {
                        width: 62
                        enabled: !scope.connected && !scope.connecting
                        font.family: AppleTheme.fontMono
                        text: scope ? scope.winUsbOutEpHex : ""
                        placeholderText: "OUT Auto"
                        ToolTip.visible: hovered
                        ToolTip.text: "Optional Bulk OUT endpoint hex (e.g. 0x01). Leave empty for Auto."
                        onEditingFinished: if (scope) scope.winUsbOutEpHex = text
                    }
                }

                // ── UDP Controls ──────────────────────────────
                Row {
                    visible: scope && scope.sourceType === "UDP"
                    spacing: 6
                    Label { anchors.verticalCenter: parent.verticalCenter; text: "Listen"; font.pixelSize: 11; color: AppleTheme.textSecondary }
                    AppleTextField {
                        width: 66
                        enabled: !scope.connected
                        font.family: AppleTheme.fontMono
                        text: scope ? String(scope.udpListenPort) : "9000"
                        validator: IntValidator { bottom: 1; top: 65535 }
                        onEditingFinished: if (scope) scope.udpListenPort = Number(text) || 9000
                    }
                    Label { anchors.verticalCenter: parent.verticalCenter; text: "TX"; font.pixelSize: 11; color: AppleTheme.textSecondary }
                    AppleTextField {
                        width: 108
                        enabled: !scope.connected
                        font.family: AppleTheme.fontMono
                        text: scope ? scope.udpRemoteHost : "127.0.0.1"
                        onEditingFinished: if (scope) scope.udpRemoteHost = text
                    }
                    AppleTextField {
                        width: 66
                        enabled: !scope.connected
                        font.family: AppleTheme.fontMono
                        text: scope ? String(scope.udpRemotePort) : "9001"
                        validator: IntValidator { bottom: 1; top: 65535 }
                        onEditingFinished: if (scope) scope.udpRemotePort = Number(text) || 9001
                    }
                }

                // ── Local External Feeder Controls (Pipe + UDP) ─
                Row {
                    visible: scope && scope.sourceType === "Local Feeder"
                    spacing: 6
                    Label { anchors.verticalCenter: parent.verticalCenter; text: "Pipe"; font.pixelSize: 11; color: AppleTheme.textSecondary }
                    AppleTextField {
                        width: 132
                        enabled: !scope.connected
                        font.family: AppleTheme.fontMono
                        text: scope ? scope.feederPipeName : "EmbStation.Scope"
                        onEditingFinished: if (scope) scope.feederPipeName = text
                    }
                    Label { anchors.verticalCenter: parent.verticalCenter; text: "UDP"; font.pixelSize: 11; color: AppleTheme.textSecondary }
                    AppleTextField {
                        width: 66
                        enabled: !scope.connected
                        font.family: AppleTheme.fontMono
                        text: scope ? String(scope.feederUdpPort) : "19520"
                        validator: IntValidator { bottom: 1; top: 65535 }
                        onEditingFinished: if (scope) scope.feederUdpPort = Number(text) || 19520
                    }
                    AppleButton {
                        variant: "secondary"
                        implicitHeight: 28
                        font.pixelSize: 11
                        text: "Copy Py Demo"
                        ToolTip.visible: hovered
                        ToolTip.text: "Copy command to push multi-stream EmbPlot data via sdk/embplot_py/embplot.py"
                        onClicked: if (scope) scope.copyFeederSnippet()
                    }
                }

                // ── Built-in Motor FOC Simulator Controls ─────
                Row {
                    visible: scope && scope.sourceType === "Motor FOC Sim"
                    spacing: 6
                    AppleBadge {
                        anchors.verticalCenter: parent.verticalCenter
                        tone: "accent"
                        text: "Analog 250 Hz + Logic/FSM"
                    }
                    AppleButton {
                        variant: "secondary"
                        implicitHeight: 28
                        text: "Smart Layout"
                        ToolTip.visible: hovered
                        ToolTip.text: "Auto-group channels into Current / Speed / Bus & Temp / Logic"
                        onClicked: if (scope) scope.applySmartMotorGrouping()
                    }
                }

                // ── Protocol Selector + Spec Button ───────────
                Row {
                    spacing: 4
                    AppleComboBox {
                        id: protoCombo
                        width: 158
                        model: scope ? scope.availableProtocols : ["EmbPlot (Standard)", "CSV / Key:Val", "JustFloat"]
                        currentIndex: {
                            var idx = scope ? model.indexOf(scope.protocolName) : 0
                            return idx >= 0 ? idx : 0
                        }
                        onActivated: if (scope) scope.protocolName = currentText
                    }
                    AppleButton {
                        variant: "secondary"
                        pill: false
                        implicitWidth: 28
                        implicitHeight: 30
                        text: "?"
                        ToolTip.visible: hovered
                        ToolTip.text: scope ? scope.protocolSpecHint : "Protocol specification"
                        onClicked: sourceBar.protocolHelpRequested()
                    }
                    AppleButton {
                        variant: "tinted"
                        implicitHeight: 30
                        font.pixelSize: 11
                        text: "+ Codec"
                        ToolTip.visible: hovered
                        ToolTip.text: "Load external JSON declarative protocol or pure C-ABI .dll codec"
                        onClicked: if (scope) scope.pickAndLoadExternalCodec()
                    }
                }
            }

            // Primary Start / Stop CTA pinned on right
            AppleButton {
                Layout.alignment: Qt.AlignTop
                Layout.preferredWidth: 96
                variant: (scope && (scope.connected || scope.connecting)) ? "danger" : "primary"
                text: (scope && scope.connected) ? "Stop" : ((scope && scope.connecting) ? "Cancel" : "Start")
                onClicked: if (scope) scope.toggleConnection()
            }
        }

        // Row 2: Acquisition, Profile Import/Export & Panel Toggles
        Flow {
            Layout.fillWidth: true
            spacing: 8

            AppleButton {
                variant: "secondary"
                active: scope && scope.paused
                implicitHeight: 28
                text: (scope && scope.paused) ? "Resume" : "Pause"
                onClicked: if (scope) scope.paused = !scope.paused
            }
            AppleButton {
                variant: "secondary"
                active: scope && scope.followLive
                implicitHeight: 28
                text: "Live"
                onClicked: if (scope) scope.followLive = !scope.followLive
            }
            AppleButton {
                variant: "secondary"
                implicitHeight: 28
                text: "Fit Axes"
                onClicked: if (scope) scope.resetAllAxes()
            }
            AppleButton {
                variant: "tinted"
                implicitHeight: 28
                text: "Auto Group"
                ToolTip.visible: hovered
                ToolTip.text: "Automatically cluster channels into plot groups by their numeric value range"
                onClicked: if (scope) scope.autoGroupByValueRange()
            }
            AppleCheckBox {
                text: "Auto"
                checked: scope && scope.autoGroupMode
                ToolTip.visible: hovered
                ToolTip.text: "Auto-group mode: automatically group newly arrived channels by value magnitude"
                onToggled: if (scope) scope.autoGroupMode = checked
            }
            AppleButton {
                variant: "secondary"
                implicitHeight: 28
                text: "Clear"
                onClicked: if (scope) scope.clearWaveforms()
            }
            AppleButton {
                variant: "tinted"
                implicitHeight: 28
                text: "Save Data"
                enabled: scope && scope.sampleCount > 0
                ToolTip.visible: hovered
                ToolTip.text: "Save lossless multi-stream capture (.embcap) or CSV for offline replay"
                onClicked: if (scope) scope.saveCapture()
            }
            AppleButton {
                variant: "secondary"
                implicitHeight: 28
                text: "Load / Replay"
                ToolTip.visible: hovered
                ToolTip.text: "Import a saved .embcap or .csv waveform capture and play it back"
                onClicked: if (scope) scope.loadCapture()
            }
            AppleButton {
                variant: "secondary"
                implicitHeight: 28
                text: "Export CSV"
                enabled: scope && scope.sampleCount > 0
                onClicked: if (scope) scope.exportCsv()
            }

            Rectangle { width: 1; height: 20; color: AppleTheme.hairline }

            AppleButton {
                variant: "secondary"
                implicitHeight: 28
                text: "Import Profile"
                onClicked: if (scope) scope.importProfile()
            }
            AppleButton {
                variant: "secondary"
                implicitHeight: 28
                text: "Save Profile"
                onClicked: if (scope) scope.exportProfile()
            }

            Rectangle { width: 1; height: 20; color: AppleTheme.hairline }

            AppleButton {
                variant: "secondary"
                active: sourceBar.showChannelsPanel
                implicitHeight: 28
                text: "Groups"
                onClicked: sourceBar.toggleChannelsRequested()
            }
            AppleButton {
                variant: "secondary"
                active: sourceBar.showCommandsPanel
                implicitHeight: 28
                text: "Commands"
                onClicked: sourceBar.toggleCommandsRequested()
            }
        }
    }
}
