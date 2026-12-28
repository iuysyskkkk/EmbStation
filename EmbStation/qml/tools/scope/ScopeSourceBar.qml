import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import AppleTheme 1.0
import "qrc:/components"

AppleCard {
    id: sourceBar

    property var scope
    property bool showChannelsPanel: true
    property bool showCommandsPanel: false
    property int gridColumns: 1

    signal toggleChannelsRequested()
    signal toggleCommandsRequested()
    signal toggleGridColumnsRequested()
    signal protocolHelpRequested()

    readonly property bool rttSharedActive: scope && scope.sourceType === "J-Link RTT (Native)"
                                            && typeof jlinkHub !== "undefined" && jlinkHub
                                            && jlinkHub.sessionConnected

    readonly property string compactSourceSummary: {
        if (!scope) return "Source"
        var st = scope.sourceType
        if (st === "J-Link RTT (Native)") {
            var dev = rttSharedActive ? (jlinkHub.activeDevice || scope.rttDevice) : scope.rttDevice
            return (rttSharedActive ? "RTT Shared · " : "RTT · ")
                   + (dev || "Select MCU")
                   + " · U" + scope.rttUpChannel + "/D" + scope.rttDownChannel
        }
        if (st === "Serial (COM / CDC)")
            return (scope.serialPortName || "Serial") + " · " + scope.serialBaudRate
        if (st === "TCP / RTT Bridge")
            return "TCP · " + scope.tcpHost + ":" + scope.tcpPort
        if (st === "USB HID")
            return "USB HID"
        if (st === "USB Bulk (WinUSB)")
            return "WinUSB"
        if (st === "UDP")
            return "UDP :" + scope.udpListenPort
        if (st === "Local Feeder")
            return "Feeder :" + scope.feederUdpPort
        return "Motor FOC Sim"
    }

    implicitHeight: mainBarRow.implicitHeight + 12

    RowLayout {
        id: mainBarRow
        anchors.fill: parent
        anchors.topMargin: 6
        anchors.bottomMargin: 6
        anchors.leftMargin: 8
        anchors.rightMargin: 8
        spacing: 6

        // Left & Center: Single-Row Compact Toolbar (wraps gracefully only on very narrow split panes)
        Flow {
            Layout.fillWidth: true
            spacing: 5

            // 1. Source & Protocol Config Pill (opens clean spacious popover — zero vertical bloat!)
            AppleButton {
                id: sourceConfigBtn
                variant: (scope && scope.connected) ? "tinted" : "secondary"
                implicitHeight: AppleTheme.controlHeight
                font.pixelSize: 11
                text: ((scope && scope.connected) ? "● " : (rttSharedActive ? "● " : "⚙ "))
                      + sourceBar.compactSourceSummary + " ▾"
                ToolTip.visible: hovered && !sourceConfigPopup.visible
                ToolTip.text: "Configure data source, RTT Up/Down channels, and protocol ("
                              + (scope ? scope.protocolName : "EmbPlot") + ")"
                onClicked: sourceConfigPopup.open()

                Popup {
                    id: sourceConfigPopup
                    x: 0
                    y: parent.height + 6
                    width: Math.min(580, Math.max(460, sourceBar.width - 16))
                    padding: 12
                    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent

                    background: Rectangle {
                        radius: AppleTheme.radiusMd
                        color: AppleTheme.cardBg
                        border.width: 1
                        border.color: AppleTheme.border
                    }

                    contentItem: ColumnLayout {
                        spacing: 10

                        // Header
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            Label {
                                text: qsTr("Source & Protocol")
                                font.family: AppleTheme.fontDisplay
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                                color: AppleTheme.textPrimary
                                Layout.fillWidth: true
                            }
                            AppleButton {
                                variant: "ghost"
                                pill: false
                                implicitWidth: 24
                                implicitHeight: 24
                                text: "×"
                                onClicked: sourceConfigPopup.close()
                            }
                        }

                        // Source Type + Protocol Row
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            ColumnLayout {
                                Layout.preferredWidth: 174
                                spacing: 3

                                Label {
                                    text: qsTr("Data Source")
                                    font.pixelSize: 10
                                    color: AppleTheme.textSecondary
                                }

                                AppleComboBox {
                                    id: sourceTypeCombo
                                    Layout.fillWidth: true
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
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 3

                                Label {
                                    text: qsTr("Protocol")
                                    font.pixelSize: 10
                                    color: AppleTheme.textSecondary
                                }

                                AppleComboBox {
                                    id: protoCombo
                                    Layout.fillWidth: true
                                    model: scope ? scope.availableProtocols : ["EmbPlot (Standard)", "CSV / Key:Val", "JustFloat"]
                                    currentIndex: {
                                        var idx = scope ? model.indexOf(scope.protocolName) : 0
                                        return idx >= 0 ? idx : 0
                                    }
                                    onActivated: if (scope) scope.protocolName = currentText
                                }
                            }

                            AppleButton {
                                Layout.alignment: Qt.AlignBottom
                                variant: "secondary"
                                pill: false
                                implicitWidth: 26
                                implicitHeight: AppleTheme.controlHeight
                                text: "?"
                                ToolTip.visible: hovered
                                ToolTip.text: scope ? scope.protocolSpecHint : "Protocol specification"
                                onClicked: {
                                    sourceConfigPopup.close()
                                    sourceBar.protocolHelpRequested()
                                }
                            }

                            AppleButton {
                                Layout.alignment: Qt.AlignBottom
                                variant: "tinted"
                                implicitHeight: AppleTheme.controlHeight
                                font.pixelSize: 11
                                text: qsTr("+ Codec")
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("Load external JSON declarative protocol or pure C-ABI .dll codec")
                                onClicked: if (scope) scope.pickAndLoadExternalCodec()
                            }
                        }

                        Rectangle { Layout.fillWidth: true; height: 1; color: AppleTheme.hairline }

                        // ── Source-Specific Parameters ────────────────────
                        // 1) Native SEGGER J-Link RTT
                        JLinkRttConfigBar {
                            id: scopeRttBar
                            visible: scope && scope.sourceType === "J-Link RTT (Native)"
                            Layout.fillWidth: true
                            allowSharedReuse: true
                            controlsEnabled: !scope || (!scope.connected && !scope.connecting)
                            channelsEnabled: true
                            sessionConnected: scope && scope.connected
                            device: scope ? scope.rttDevice : "STM32F407VG"
                            iface: scope ? scope.rttInterface : "SWD"
                            speedKhz: scope ? scope.rttSpeedKhz : 4000
                            upChannel: scope ? scope.rttUpChannel : 1
                            downChannel: scope ? scope.rttDownChannel : 0
                            showDownChannel: true
                            rttAddress: scope ? scope.rttAddress : ""
                            dllDetected: scope && scope.rttDllDetected
                            dllPath: scope ? scope.rttDllPath : ""
                            onDeviceEdited: function(v) { if (scope) scope.rttDevice = v }
                            onIfaceEdited: function(v) { if (scope) scope.rttInterface = v }
                            onSpeedKhzEdited: function(v) { if (scope) scope.rttSpeedKhz = v }
                            onUpChannelEdited: function(v) { if (scope) scope.rttUpChannel = v }
                            onDownChannelEdited: function(v) { if (scope) scope.rttDownChannel = v }
                            onRttAddressEdited: function(v) { if (scope) scope.rttAddress = v }
                            onLocateDllClicked: if (scope) scope.pickJLinkDll()
                        }

                        // 2) Serial (COM / CDC)
                        RowLayout {
                            visible: scope && scope.sourceType === "Serial (COM / CDC)"
                            Layout.fillWidth: true
                            spacing: 6

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 3

                                Label {
                                    text: qsTr("Serial Port")
                                    font.pixelSize: 10
                                    color: AppleTheme.textSecondary
                                }

                                AppleComboBox {
                                    Layout.fillWidth: true
                                    popupMinWidth: 360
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
                            }

                            AppleButton {
                                Layout.alignment: Qt.AlignBottom
                                variant: "secondary"
                                text: qsTr("Refresh")
                                enabled: !scope.connected && !scope.connecting
                                onClicked: if (scope) scope.refreshSerialPorts()
                            }

                            ColumnLayout {
                                Layout.preferredWidth: 106
                                spacing: 3

                                Label {
                                    text: qsTr("Baud Rate")
                                    font.pixelSize: 10
                                    color: AppleTheme.textSecondary
                                }

                                AppleComboBox {
                                    id: scopeBaudCombo
                                    Layout.fillWidth: true
                                    editable: true
                                    enabled: !scope.connected && !scope.connecting
                                    model: ["115200", "230400", "460800", "921600", "1000000", "2000000", "57600", "9600"]
                                    Component.onCompleted: editText = scope ? String(scope.serialBaudRate) : "115200"
                                    onActivated: if (scope) scope.serialBaudRate = Number(currentText) || 115200
                                    onEditTextChanged: {
                                        var v = Number(editText)
                                        if (scope && v > 0) scope.serialBaudRate = v
                                    }
                                    Connections {
                                        target: scope
                                        function onSourceConfigChanged() {
                                            var desired = String(scope.serialBaudRate)
                                            if (scopeBaudCombo.editText !== desired && !scopeBaudCombo.activeFocus)
                                                scopeBaudCombo.editText = desired
                                        }
                                    }
                                }
                            }
                        }

                        // 3) TCP / RTT Bridge
                        RowLayout {
                            visible: scope && scope.sourceType === "TCP / RTT Bridge"
                            Layout.fillWidth: true
                            spacing: 6

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 3

                                Label {
                                    text: qsTr("Host / IP")
                                    font.pixelSize: 10
                                    color: AppleTheme.textSecondary
                                }

                                AppleTextField {
                                    Layout.fillWidth: true
                                    enabled: !scope.connected && !scope.connecting
                                    font.family: AppleTheme.fontMono
                                    text: scope ? scope.tcpHost : "127.0.0.1"
                                    placeholderText: "127.0.0.1"
                                    onEditingFinished: if (scope) scope.tcpHost = text
                                }
                            }

                            ColumnLayout {
                                Layout.preferredWidth: 76
                                spacing: 3

                                Label {
                                    text: qsTr("Port")
                                    font.pixelSize: 10
                                    color: AppleTheme.textSecondary
                                }

                                AppleTextField {
                                    Layout.fillWidth: true
                                    enabled: !scope.connected && !scope.connecting
                                    font.family: AppleTheme.fontMono
                                    text: scope ? String(scope.tcpPort) : "19021"
                                    validator: IntValidator { bottom: 1; top: 65535 }
                                    onEditingFinished: if (scope) scope.tcpPort = Number(text) || 19021
                                }
                            }

                            AppleButton {
                                Layout.alignment: Qt.AlignBottom
                                variant: "secondary"
                                text: "J-Link 19021"
                                enabled: !scope.connected && !scope.connecting
                                onClicked: if (scope) scope.applyTcpPreset("J-Link")
                            }

                            AppleButton {
                                Layout.alignment: Qt.AlignBottom
                                variant: "secondary"
                                text: "OpenOCD"
                                enabled: !scope.connected && !scope.connecting
                                onClicked: if (scope) scope.applyTcpPreset("OpenOCD")
                            }
                        }

                        // 4) Native USB HID
                        ColumnLayout {
                            visible: scope && scope.sourceType === "USB HID"
                            Layout.fillWidth: true
                            spacing: 6

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 3

                                    Label {
                                        text: qsTr("HID Device")
                                        font.pixelSize: 10
                                        color: AppleTheme.textSecondary
                                    }

                                    AppleComboBox {
                                        Layout.fillWidth: true
                                        popupMinWidth: 380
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
                                }

                                AppleButton {
                                    Layout.alignment: Qt.AlignBottom
                                    variant: "secondary"
                                    text: qsTr("Refresh")
                                    enabled: !scope.connected && !scope.connecting
                                    onClicked: if (scope) scope.refreshUsbHidDevices()
                                }
                            }

                            AppleCheckBox {
                                enabled: !scope.connected && !scope.connecting
                                text: qsTr("Strip leading HID Report ID byte")
                                checked: !scope || scope.hidStripReportId
                                onToggled: if (scope) scope.hidStripReportId = checked
                            }
                        }

                        // 5) Native USB Bulk (WinUSB)
                        ColumnLayout {
                            visible: scope && scope.sourceType === "USB Bulk (WinUSB)"
                            Layout.fillWidth: true
                            spacing: 8

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 3

                                    Label {
                                        text: qsTr("WinUSB Device")
                                        font.pixelSize: 10
                                        color: AppleTheme.textSecondary
                                    }

                                    AppleComboBox {
                                        Layout.fillWidth: true
                                        popupMinWidth: 380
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
                                }

                                AppleButton {
                                    Layout.alignment: Qt.AlignBottom
                                    variant: "secondary"
                                    text: qsTr("Refresh")
                                    enabled: !scope.connected && !scope.connecting
                                    onClicked: if (scope) scope.refreshWinUsbDevices()
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6

                                ColumnLayout {
                                    Layout.preferredWidth: 120
                                    spacing: 3

                                    Label {
                                        text: "IN Endpoint (Hex)"
                                        font.pixelSize: 10
                                        color: AppleTheme.textSecondary
                                    }

                                    AppleTextField {
                                        Layout.fillWidth: true
                                        enabled: !scope.connected && !scope.connecting
                                        font.family: AppleTheme.fontMono
                                        text: scope ? scope.winUsbInEpHex : ""
                                        placeholderText: "Auto (0x81)"
                                        onEditingFinished: if (scope) scope.winUsbInEpHex = text
                                    }
                                }

                                ColumnLayout {
                                    Layout.preferredWidth: 120
                                    spacing: 3

                                    Label {
                                        text: "OUT Endpoint (Hex)"
                                        font.pixelSize: 10
                                        color: AppleTheme.textSecondary
                                    }

                                    AppleTextField {
                                        Layout.fillWidth: true
                                        enabled: !scope.connected && !scope.connecting
                                        font.family: AppleTheme.fontMono
                                        text: scope ? scope.winUsbOutEpHex : ""
                                        placeholderText: "Auto (0x01)"
                                        onEditingFinished: if (scope) scope.winUsbOutEpHex = text
                                    }
                                }

                                Item { Layout.fillWidth: true }
                            }
                        }

                        // 6) UDP
                        RowLayout {
                            visible: scope && scope.sourceType === "UDP"
                            Layout.fillWidth: true
                            spacing: 6

                            ColumnLayout {
                                Layout.preferredWidth: 90
                                spacing: 3

                                Label {
                                    text: qsTr("Listen Port")
                                    font.pixelSize: 10
                                    color: AppleTheme.textSecondary
                                }

                                AppleTextField {
                                    Layout.fillWidth: true
                                    enabled: !scope.connected
                                    font.family: AppleTheme.fontMono
                                    text: scope ? String(scope.udpListenPort) : "9000"
                                    validator: IntValidator { bottom: 1; top: 65535 }
                                    onEditingFinished: if (scope) scope.udpListenPort = Number(text) || 9000
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 3

                                Label {
                                    text: qsTr("Target Host (TX)")
                                    font.pixelSize: 10
                                    color: AppleTheme.textSecondary
                                }

                                AppleTextField {
                                    Layout.fillWidth: true
                                    enabled: !scope.connected
                                    font.family: AppleTheme.fontMono
                                    text: scope ? scope.udpRemoteHost : "127.0.0.1"
                                    onEditingFinished: if (scope) scope.udpRemoteHost = text
                                }
                            }

                            ColumnLayout {
                                Layout.preferredWidth: 90
                                spacing: 3

                                Label {
                                    text: qsTr("Target Port")
                                    font.pixelSize: 10
                                    color: AppleTheme.textSecondary
                                }

                                AppleTextField {
                                    Layout.fillWidth: true
                                    enabled: !scope.connected
                                    font.family: AppleTheme.fontMono
                                    text: scope ? String(scope.udpRemotePort) : "9001"
                                    validator: IntValidator { bottom: 1; top: 65535 }
                                    onEditingFinished: if (scope) scope.udpRemotePort = Number(text) || 9001
                                }
                            }
                        }

                        // 7) Local External Feeder
                        RowLayout {
                            visible: scope && scope.sourceType === "Local Feeder"
                            Layout.fillWidth: true
                            spacing: 6

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 3

                                Label {
                                    text: "Named Pipe"
                                    font.pixelSize: 10
                                    color: AppleTheme.textSecondary
                                }

                                AppleTextField {
                                    Layout.fillWidth: true
                                    enabled: !scope.connected
                                    font.family: AppleTheme.fontMono
                                    text: scope ? scope.feederPipeName : "EmbStation.Scope"
                                    onEditingFinished: if (scope) scope.feederPipeName = text
                                }
                            }

                            ColumnLayout {
                                Layout.preferredWidth: 88
                                spacing: 3

                                Label {
                                    text: "UDP Port"
                                    font.pixelSize: 10
                                    color: AppleTheme.textSecondary
                                }

                                AppleTextField {
                                    Layout.fillWidth: true
                                    enabled: !scope.connected
                                    font.family: AppleTheme.fontMono
                                    text: scope ? String(scope.feederUdpPort) : "19520"
                                    validator: IntValidator { bottom: 1; top: 65535 }
                                    onEditingFinished: if (scope) scope.feederUdpPort = Number(text) || 19520
                                }
                            }

                            AppleButton {
                                Layout.alignment: Qt.AlignBottom
                                variant: "secondary"
                                text: "Copy Py Demo"
                                onClicked: if (scope) scope.copyFeederSnippet()
                            }
                        }

                        // 8) Built-in Motor FOC Simulator
                        RowLayout {
                            visible: scope && scope.sourceType === "Motor FOC Sim"
                            Layout.fillWidth: true
                            spacing: 8
                            AppleBadge {
                                tone: "accent"
                                text: "Analog 250 Hz + Logic/FSM"
                            }
                            Item { Layout.fillWidth: true }
                            AppleButton {
                                variant: "secondary"
                                text: qsTr("Smart Motor Layout")
                                onClicked: {
                                    if (scope) scope.applySmartMotorGrouping()
                                    sourceConfigPopup.close()
                                }
                            }
                        }

                        // Footer
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Protocol") + ": " + (scope ? scope.protocolName : "EmbPlot")
                                font.pixelSize: 11
                                color: AppleTheme.textTertiary
                                elide: Text.ElideRight
                            }
                            AppleButton {
                                variant: (scope && (scope.connected || scope.connecting)) ? "danger" : "primary"
                                implicitWidth: 88
                                text: (scope && scope.connected) ? qsTr("Stop") : ((scope && scope.connecting) ? qsTr("Cancel") : qsTr("Start"))
                                onClicked: {
                                    if (scope) scope.toggleConnection()
                                    sourceConfigPopup.close()
                                }
                            }
                        }
                    }
                }
            }

            // 2. Primary Start / Stop CTA
            AppleButton {
                implicitWidth: 68
                implicitHeight: AppleTheme.controlHeight
                font.pixelSize: 11
                variant: (scope && (scope.connected || scope.connecting)) ? "danger" : "primary"
                text: (scope && scope.connected) ? qsTr("Stop") : ((scope && scope.connecting) ? qsTr("Cancel") : qsTr("Start"))
                onClicked: if (scope) scope.toggleConnection()
            }

            Rectangle { width: 1; height: 18; y: 5; color: AppleTheme.hairline }

            // 3. Live Waveform Controls (inline on the same single bar!)
            AppleButton {
                variant: "secondary"
                active: scope && scope.paused
                implicitHeight: AppleTheme.controlHeight
                font.pixelSize: 11
                text: (scope && scope.paused) ? qsTr("Resume") : qsTr("Pause")
                onClicked: if (scope) scope.paused = !scope.paused
            }
            AppleButton {
                variant: "secondary"
                active: scope && scope.followLive
                implicitHeight: AppleTheme.controlHeight
                font.pixelSize: 11
                text: qsTr("Live")
                onClicked: if (scope) scope.followLive = !scope.followLive
            }
            AppleButton {
                variant: "secondary"
                implicitHeight: AppleTheme.controlHeight
                font.pixelSize: 11
                text: qsTr("Fit")
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Reset all axes to fit current waveforms")
                onClicked: if (scope) scope.resetAllAxes()
            }
            AppleButton {
                variant: "tinted"
                implicitHeight: AppleTheme.controlHeight
                font.pixelSize: 11
                text: (scope && scope.autoGroupMode) ? (qsTr("Auto Group") + " ●") : qsTr("Auto Group")
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Cluster channels by value magnitude (toggle Auto mode in Data ▾)")
                onClicked: if (scope) scope.autoGroupByValueRange()
            }
            AppleButton {
                variant: "secondary"
                implicitHeight: AppleTheme.controlHeight
                font.pixelSize: 11
                text: qsTr("Clear")
                onClicked: if (scope) scope.clearWaveforms()
            }
            AppleButton {
                id: dataMenuBtn
                variant: "secondary"
                implicitHeight: AppleTheme.controlHeight
                font.pixelSize: 11
                text: (scope && scope.autoSaveEnabled) ? qsTr("Data ● ▾") : qsTr("Data ▾")
                ToolTip.visible: hovered
                ToolTip.text: (scope && scope.autoSaveFilePath !== "")
                              ? (qsTr("Last auto-saved: ") + scope.autoSaveFilePath)
                              : (qsTr("Auto-Save ") + (scope && scope.autoSaveEnabled ? "ON" : "OFF")
                                 + " (" + (scope ? scope.autoSaveDir : "") + ")")
                onClicked: dataPopup.open()

                Popup {
                    id: dataPopup
                    y: parent.height + 6
                    x: 0
                    width: 268
                    padding: 6
                    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
                    background: Rectangle {
                        radius: AppleTheme.radiusMd
                        color: AppleTheme.cardBg
                        border.width: 1
                        border.color: AppleTheme.border
                    }
                    contentItem: ColumnLayout {
                        spacing: 4

                        // Auto-Save Capture Toggle (aligned with Serial/RTT & SSH Save popover)
                        Rectangle {
                            Layout.fillWidth: true
                            height: 32
                            radius: 6
                            color: autoSaveMouse.containsMouse ? AppleTheme.surfaceHover : "transparent"
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                spacing: 8
                                Label {
                                    text: qsTr("Auto-Save Capture")
                                    font.pixelSize: 12
                                    font.bold: true
                                    color: AppleTheme.textPrimary
                                    Layout.fillWidth: true
                                }
                                Rectangle {
                                    implicitWidth: 34
                                    implicitHeight: 18
                                    radius: 9
                                    color: (scope && scope.autoSaveEnabled)
                                           ? AppleTheme.successTint : AppleTheme.surfaceSubtle
                                    border.width: 1
                                    border.color: (scope && scope.autoSaveEnabled)
                                                  ? AppleTheme.success : AppleTheme.hairline
                                    Label {
                                        anchors.centerIn: parent
                                        text: (scope && scope.autoSaveEnabled) ? "ON" : "OFF"
                                        font.family: AppleTheme.fontMono
                                        font.pixelSize: 9
                                        font.bold: true
                                        color: (scope && scope.autoSaveEnabled)
                                               ? AppleTheme.success : AppleTheme.textTertiary
                                    }
                                }
                            }
                            MouseArea {
                                id: autoSaveMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: if (scope) scope.autoSaveEnabled = !scope.autoSaveEnabled
                            }
                        }

                        // Last saved filename (or naming pattern) + folder path hint
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.leftMargin: 10
                            Layout.rightMargin: 10
                            spacing: 2

                            Label {
                                visible: scope && (scope.autoSaveFileName !== "" || scope.autoSaveEnabled)
                                Layout.fillWidth: true
                                text: (scope && scope.autoSaveFileName !== "")
                                      ? (qsTr("Saved: ") + scope.autoSaveFileName)
                                      : (qsTr("File: ") + (scope ? scope.autoSavePreviewName : ""))
                                font.family: AppleTheme.fontMono
                                font.pixelSize: 10
                                color: (scope && scope.autoSaveFileName !== "") ? AppleTheme.textSecondary : AppleTheme.textTertiary
                                elide: Text.ElideMiddle
                                ToolTip.visible: savedNameHover.hovered && scope && scope.autoSaveFilePath !== ""
                                ToolTip.text: scope ? scope.autoSaveFilePath : ""
                                HoverHandler { id: savedNameHover }
                            }

                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Folder: ") + (scope ? scope.autoSaveDir : "")
                                font.family: AppleTheme.fontMono
                                font.pixelSize: 10
                                color: AppleTheme.textTertiary
                                elide: Text.ElideMiddle
                            }
                        }

                        Repeater {
                            model: [
                                { label: qsTr("Open Captures Folder…"),    action: "openAutoSaveDir", needSamples: false },
                                { label: qsTr("Change Captures Folder…"),  action: "pickAutoSaveDir", needSamples: false },
                                { label: "---",                            action: "",                needSamples: false },
                                { label: qsTr("Save Capture (.embcap)…"),  action: "saveData",        needSamples: true  },
                                { label: qsTr("Load / Replay Capture…"),   action: "loadData",        needSamples: false },
                                { label: qsTr("Export CSV…"),              action: "exportCsv",       needSamples: true  },
                                { label: "---",                            action: "",                needSamples: false },
                                { label: qsTr("Import Layout Profile…"),   action: "impProf",         needSamples: false },
                                { label: qsTr("Save Layout Profile…"),     action: "expProf",         needSamples: false }
                            ]
                            delegate: Item {
                                Layout.fillWidth: true
                                implicitHeight: modelData.label === "---" ? 5 : 30

                                Rectangle {
                                    visible: modelData.label === "---"
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width
                                    height: 1
                                    color: AppleTheme.hairline
                                }
                                Rectangle {
                                    visible: modelData.label !== "---"
                                    readonly property bool itemEnabled: !modelData.needSamples || (scope && scope.sampleCount > 0)
                                    anchors.fill: parent
                                    radius: 6
                                    color: (itemEnabled && dmMouse.containsMouse) ? AppleTheme.surfaceHover : "transparent"
                                    opacity: itemEnabled ? 1.0 : 0.45
                                    Label {
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.left: parent.left
                                        anchors.leftMargin: 10
                                        text: modelData.label
                                        font.pixelSize: 12
                                        color: AppleTheme.textPrimary
                                    }
                                    MouseArea {
                                        id: dmMouse
                                        anchors.fill: parent
                                        enabled: parent.itemEnabled
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            dataPopup.close()
                                            if (!scope) return
                                            if (modelData.action === "saveData") scope.saveCapture()
                                            else if (modelData.action === "loadData") scope.loadCapture()
                                            else if (modelData.action === "exportCsv") scope.exportCsv()
                                            else if (modelData.action === "pickAutoSaveDir") scope.pickAutoSaveDir()
                                            else if (modelData.action === "openAutoSaveDir") scope.openAutoSaveFolder()
                                            else if (modelData.action === "impProf") scope.importProfile()
                                            else if (modelData.action === "expProf") scope.exportProfile()
                                        }
                                    }
                                }
                            }
                        }

                        Rectangle { Layout.fillWidth: true; height: 1; color: AppleTheme.hairline }

                        // Auto-Group Mode Toggle (matching pill badge style)
                        Rectangle {
                            Layout.fillWidth: true
                            height: 30
                            radius: 6
                            color: autoGrpMouse.containsMouse ? AppleTheme.surfaceHover : "transparent"
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                spacing: 8
                                Label {
                                    text: qsTr("Auto-Group New Channels")
                                    font.pixelSize: 12
                                    color: AppleTheme.textPrimary
                                    Layout.fillWidth: true
                                }
                                Rectangle {
                                    implicitWidth: 34
                                    implicitHeight: 18
                                    radius: 9
                                    color: (scope && scope.autoGroupMode)
                                           ? AppleTheme.accentTint : AppleTheme.surfaceSubtle
                                    border.width: 1
                                    border.color: (scope && scope.autoGroupMode)
                                                  ? AppleTheme.accent : AppleTheme.hairline
                                    Label {
                                        anchors.centerIn: parent
                                        text: (scope && scope.autoGroupMode) ? "ON" : "OFF"
                                        font.family: AppleTheme.fontMono
                                        font.pixelSize: 9
                                        font.bold: true
                                        color: (scope && scope.autoGroupMode)
                                               ? AppleTheme.accent : AppleTheme.textTertiary
                                    }
                                }
                            }
                            MouseArea {
                                id: autoGrpMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: if (scope) scope.autoGroupMode = !scope.autoGroupMode
                            }
                        }
                    }
                }
            }
        }

        // Right-aligned Layout & Drawer Toggles
        Row {
            Layout.alignment: Qt.AlignTop
            spacing: 5
            AppleButton {
                variant: "secondary"
                active: sourceBar.gridColumns > 1
                implicitHeight: AppleTheme.controlHeight
                font.pixelSize: 11
                text: sourceBar.gridColumns > 1 ? qsTr("2 Col") : qsTr("1 Col")
                ToolTip.visible: hovered
                ToolTip.text: sourceBar.gridColumns > 1
                              ? qsTr("Switch to 1-column aligned stack (shared X-axis)")
                              : qsTr("Switch to 2-column widescreen grid (2× plot height)")
                onClicked: sourceBar.toggleGridColumnsRequested()
            }
            AppleButton {
                variant: "secondary"
                active: sourceBar.showChannelsPanel
                implicitHeight: AppleTheme.controlHeight
                font.pixelSize: 11
                text: qsTr("Groups")
                onClicked: sourceBar.toggleChannelsRequested()
            }
            AppleButton {
                variant: "secondary"
                active: sourceBar.showCommandsPanel
                implicitHeight: AppleTheme.controlHeight
                font.pixelSize: 11
                text: qsTr("Commands")
                onClicked: sourceBar.toggleCommandsRequested()
            }
        }
    }
}
