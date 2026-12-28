import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore
import AppleTheme 1.0
import "qrc:/components"

Page {
    id: sessionView

    property var bleManager
    signal backRequested()

    property bool logVisible: true
    property bool logHorizontal: true
    property string bondSecurityLevel: "Default"
    property bool autoAcceptJustWorks: true

    readonly property string stateText: bleManager ? bleManager.connectState : "Disconnected"
    readonly property bool isConnectedOrReady: stateText === "Ready" || stateText === "Connected" || stateText === "Discovering"
    readonly property bool isBusy: stateText === "Connecting" || stateText === "Discovering" || stateText === "Reconnecting"

    readonly property bool pairingSupported: typeof bleapp !== "undefined" && bleapp && bleapp.pairingSupported
    readonly property bool isBonded: typeof bleapp !== "undefined" && bleapp && bleapp.activeBonded
    readonly property bool isPairingBusy: typeof bleapp !== "undefined" && bleapp && bleapp.pairingBusy
    readonly property string bondProtection: (typeof bleapp !== "undefined" && bleapp) ? bleapp.activeBondProtection : "None"

    readonly property bool linkParamsSupported: typeof bleapp !== "undefined" && bleapp && bleapp.linkParamsSupported
    readonly property bool hasLinkParams: typeof bleapp !== "undefined" && bleapp && bleapp.hasLinkParams
    readonly property int connIntervalRaw: (typeof bleapp !== "undefined" && bleapp) ? bleapp.connIntervalRaw : 0
    readonly property real connIntervalMs: (typeof bleapp !== "undefined" && bleapp) ? bleapp.connIntervalMs : 0
    readonly property int connLatency: (typeof bleapp !== "undefined" && bleapp) ? bleapp.connLatency : 0
    readonly property int supervisionTimeoutMs: (typeof bleapp !== "undefined" && bleapp) ? bleapp.supervisionTimeoutMs : 0
    readonly property string txPhy: (typeof bleapp !== "undefined" && bleapp) ? bleapp.txPhy : ""
    readonly property string rxPhy: (typeof bleapp !== "undefined" && bleapp) ? bleapp.rxPhy : ""
    readonly property string compactPhy: (typeof bleapp !== "undefined" && bleapp) ? bleapp.compactPhy : ""
    readonly property string preferredPreset: (typeof bleapp !== "undefined" && bleapp) ? bleapp.preferredConnPreset : "Default"
    readonly property string linkPresetStatus: (typeof bleapp !== "undefined" && bleapp) ? bleapp.linkPresetStatus : "OS Default"
    readonly property var linkPresetProfiles: (typeof bleapp !== "undefined" && bleapp) ? bleapp.linkPresetProfiles : ({})
    readonly property bool hasSecurityInfo: typeof bleapp !== "undefined" && bleapp && bleapp.hasSecurityInfo
    readonly property bool wasLescUsed: typeof bleapp !== "undefined" && bleapp && bleapp.wasSecureConnectionUsed
    readonly property var adapterCaps: (typeof bleapp !== "undefined" && bleapp) ? bleapp.adapterCapabilities : ({})
    readonly property bool gattCacheRefreshing: typeof bleapp !== "undefined" && bleapp && bleapp.gattCacheRefreshing

    readonly property var presetOrder: ["Default", "Throughput", "Balanced", "Power"]

    function formatIntervalShort(ms) {
        if (ms <= 0) return "—"
        return (Math.abs(ms - Math.round(ms)) < 0.01 ? ms.toFixed(0) : ms.toFixed(2).replace(/0$/, "")) + "ms"
    }

    function presetSummaryText(name) {
        if (name === "Default")
            return "OS Default — release custom preference so Windows / peripheral negotiate freely."
        var p = linkPresetProfiles ? linkPresetProfiles[name] : null
        if (p && p.summary)
            return name + " (" + p.summary + ") · actual interval is negotiated by peripheral."
        if (name === "Throughput")
            return "ThroughputOptimized — shortest interval & 0 latency for fast GATT / OTA."
        if (name === "Balanced")
            return "Balanced — moderate interval balancing responsiveness and power."
        return "PowerOptimized — longer interval & latency for low-power peripherals."
    }

    function buildLinkPillText() {
        if (isPairingBusy)
            return (bleapp ? bleapp.pairingStatusText : "Bonding...") + " ▾"
        if (gattCacheRefreshing)
            return "Refreshing GATT... ▾"
        var parts = []
        if (isConnectedOrReady) {
            parts.push("MTU " + (bleManager ? bleManager.mtu : 23))
            if (hasLinkParams && connIntervalMs > 0)
                parts.push(formatIntervalShort(connIntervalMs))
            if (compactPhy !== "")
                parts.push(compactPhy)
        } else {
            parts.push(isBonded ? "Bonded · Link" : "Link & Bond")
        }
        return (isBonded && isConnectedOrReady ? "● " : "") + parts.join(" · ") + " ▾"
    }

    function buildLinkTooltip() {
        var lines = []
        var curMtu = bleManager ? bleManager.mtu : 23
        lines.push("ATT MTU: " + curMtu + " B (max payload " + Math.max(0, curMtu - 3) + " B · OS auto-negotiated)")
        if (hasLinkParams) {
            lines.push("Interval: " + connIntervalMs.toFixed(2) + " ms (" + connIntervalRaw + " × 1.25 ms)"
                       + "  ·  Latency: " + connLatency
                       + "  ·  Timeout: " + supervisionTimeoutMs + " ms")
        }
        if (txPhy !== "" || rxPhy !== "")
            lines.push("PHY: TX " + (txPhy || "—") + " / RX " + (rxPhy || "—"))
        if (adapterCaps && adapterCaps.summary)
            lines.push("Adapter: " + adapterCaps.summary)
        if (linkParamsSupported)
            lines.push("Interval Preset: " + preferredPreset + " (" + linkPresetStatus + ")")
        if (pairingSupported) {
            var bondStr = isBonded ? ("Bonded (" + bondProtection + (hasSecurityInfo ? (wasLescUsed ? ", LESC" : ", Legacy") : "") + ")") : "Not Bonded"
            lines.push("Bonding: " + bondStr)
        }
        lines.push("Auto-Reconnect: " + ((bleapp && bleapp.autoReconnect) ? "ON" : "OFF"))
        lines.push("Click to manage connection interval, GATT cache, PHY & bonding")
        return lines.join("\n")
    }

    Settings {
        id: bleSessionUiSettings
        category: "BleSessionView"
        property bool logVisible: true
        property bool logHorizontal: true
    }

    Component.onCompleted: {
        logVisible = bleSessionUiSettings.logVisible
        logHorizontal = bleSessionUiSettings.logHorizontal
    }

    function setLogVisible(v) {
        logVisible = v
        bleSessionUiSettings.logVisible = v
    }

    function toggleLogOrientation() {
        logHorizontal = !logHorizontal
        bleSessionUiSettings.logHorizontal = logHorizontal
        if (!logVisible)
            setLogVisible(true)
    }

    background: Rectangle { color: AppleTheme.windowBg }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: AppleTheme.pageMargin
        spacing: AppleTheme.sectionGap

        // ── Unified Compact Session Header ───────────────────
        AppleCard {
            Layout.fillWidth: true
            Layout.preferredHeight: 44

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                spacing: 6

                AppleButton {
                    variant: "secondary"
                    implicitWidth: 30
                    text: "←"
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Disconnect & back to BLE Scanner")
                    onClicked: backRequested()
                }

                // Device Name + Click-to-copy MAC (vertically centered)
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 110
                    Layout.alignment: Qt.AlignVCenter
                    spacing: 1

                    Label {
                        Layout.fillWidth: true
                        text: (bleManager && bleManager.selectedDevice && bleManager.selectedDevice.name)
                              ? bleManager.selectedDevice.name : "BLE Session"
                        font.family: AppleTheme.fontDisplay
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        color: AppleTheme.textPrimary
                        elide: Text.ElideRight
                    }

                    RowLayout {
                        spacing: 6
                        Label {
                            id: macLabel
                            text: (bleManager && bleManager.selectedDevice && bleManager.selectedDevice.address)
                                  ? bleManager.selectedDevice.address : ""
                            font.family: AppleTheme.fontMono
                            font.pixelSize: 10
                            color: macCopyMouse.containsMouse ? AppleTheme.accent : AppleTheme.textSecondary
                            MouseArea {
                                id: macCopyMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (bleManager && macLabel.text !== "")
                                        bleManager.copyText(macLabel.text)
                                }
                            }
                            ToolTip.visible: macCopyMouse.containsMouse && macLabel.text !== ""
                            ToolTip.text: qsTr("Click to copy MAC address")
                        }
                        Label {
                            visible: bleapp && bleapp.autoReconnect
                            text: "· Auto"
                            font.pixelSize: 10
                            font.weight: Font.Medium
                            color: AppleTheme.accent
                        }
                    }
                }

                // Connection State Badge — aligned on the exact same vertical centerline as toolbar controls
                AppleBadge {
                    Layout.alignment: Qt.AlignVCenter
                    implicitHeight: AppleTheme.controlHeight
                    showDot: true
                    text: stateText
                    tone: (stateText === "Ready" || stateText === "Connected") ? "success"
                          : ((stateText === "Error" || stateText === "Timeout") ? "danger"
                          : (isBusy ? "warning" : "neutral"))
                }

                // Unified Link Parameters, PHY, GATT Cache, Bonding & Session Policy Pill
                AppleButton {
                    id: linkControlBtn
                    variant: (isBonded || preferredPreset !== "Default") ? "tinted" : "secondary"
                    implicitHeight: AppleTheme.controlHeight
                    font.family: AppleTheme.fontMono
                    font.pixelSize: 11
                    text: sessionView.buildLinkPillText()
                    ToolTip.visible: hovered && !linkPopup.visible
                    ToolTip.text: sessionView.buildLinkTooltip()
                    onClicked: linkPopup.open()

                    Popup {
                        id: linkPopup
                        x: Math.max(-linkControlBtn.x + 8, parent.width - width)
                        y: parent.height + 6
                        width: 392
                        padding: 12
                        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent

                        onOpened: {
                            if (bleManager && bleManager.selectedDevice && bleManager.selectedDevice.address)
                                bleManager.refreshBondStatus(bleManager.selectedDevice.address)
                            if (typeof bleapp !== "undefined" && bleapp && isConnectedOrReady)
                                bleapp.refreshLinkParams()
                        }

                        background: Rectangle {
                            radius: AppleTheme.radiusMd
                            color: AppleTheme.cardBg
                            border.width: 1
                            border.color: AppleTheme.border
                        }

                        contentItem: ColumnLayout {
                            spacing: 10

                            // ── Popup Header ────────────────────────────────
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                Label {
                                    text: qsTr("BLE Link & Security")
                                    font.family: AppleTheme.fontDisplay
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                    color: AppleTheme.textPrimary
                                    Layout.fillWidth: true
                                }
                                AppleButton {
                                    variant: "secondary"
                                    implicitHeight: 24
                                    font.pixelSize: 10
                                    text: gattCacheRefreshing ? qsTr("Refreshing...") : qsTr("Refresh GATT")
                                    enabled: isConnectedOrReady && !gattCacheRefreshing
                                    ToolTip.visible: hovered
                                    ToolTip.text: qsTr("Bypass Windows GATT cache (Uncached) and re-discover all services and characteristics")
                                    onClicked: {
                                        if (typeof bleapp !== "undefined" && bleapp)
                                            bleapp.refreshGattCache()
                                    }
                                }
                                AppleButton {
                                    variant: "secondary"
                                    implicitHeight: 24
                                    font.pixelSize: 10
                                    text: "↻"
                                    enabled: !isPairingBusy
                                    ToolTip.visible: hovered
                                    ToolTip.text: qsTr("Re-read live Link Parameters, PHY & Bond status")
                                    onClicked: {
                                        if (bleManager && bleManager.selectedDevice && bleManager.selectedDevice.address)
                                            bleManager.refreshBondStatus(bleManager.selectedDevice.address)
                                        if (typeof bleapp !== "undefined" && bleapp && isConnectedOrReady)
                                            bleapp.refreshLinkParams()
                                    }
                                }
                            }

                            Rectangle { Layout.fillWidth: true; height: 1; color: AppleTheme.border; opacity: 0.55 }

                            // ── Section 1: Connection Parameters & PHY ──────
                            Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: linkSectionCol.implicitHeight + 16
                                radius: AppleTheme.radiusSm + 2
                                color: AppleTheme.surfaceSubtle
                                border.width: 1
                                border.color: AppleTheme.border

                                ColumnLayout {
                                    id: linkSectionCol
                                    anchors.fill: parent
                                    anchors.margins: 8
                                    spacing: 8

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 6
                                        Label {
                                            text: qsTr("LINK PARAMETERS")
                                            font.pixelSize: 10
                                            font.weight: Font.DemiBold
                                            font.letterSpacing: 0.7
                                            color: AppleTheme.textSecondary
                                            Layout.fillWidth: true
                                        }
                                        AppleBadge {
                                            visible: txPhy !== "" || rxPhy !== ""
                                            tone: (txPhy === "2M" || rxPhy === "2M") ? "accent" : "neutral"
                                            text: "PHY " + (txPhy === rxPhy && txPhy !== "" ? txPhy : ((txPhy || "?") + "/" + (rxPhy || "?")))
                                        }
                                    }

                                    // 4 crisp metric tiles using unified AppleTheme tokens
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 6

                                        // Tile 1: ATT MTU
                                        Rectangle {
                                            Layout.fillWidth: true
                                            Layout.preferredWidth: 1
                                            implicitHeight: mtuTileCol.implicitHeight + 10
                                            radius: AppleTheme.radiusSm + 1
                                            color: AppleTheme.cardBg
                                            border.width: 1
                                            border.color: AppleTheme.border

                                            ColumnLayout {
                                                id: mtuTileCol
                                                anchors.fill: parent
                                                anchors.margins: 5
                                                spacing: 1
                                                Label { text: "ATT MTU"; font.pixelSize: 9; font.weight: Font.DemiBold; color: AppleTheme.textTertiary }
                                                Label {
                                                    text: isConnectedOrReady ? ((bleManager ? bleManager.mtu : 23) + " B") : "—"
                                                    font.family: AppleTheme.fontMono
                                                    font.pixelSize: 12
                                                    font.weight: Font.Bold
                                                    color: AppleTheme.textPrimary
                                                }
                                                Label {
                                                    text: isConnectedOrReady ? (Math.max(0, (bleManager ? bleManager.mtu : 23) - 3) + "B max") : "OS auto"
                                                    font.family: AppleTheme.fontMono
                                                    font.pixelSize: 9
                                                    color: AppleTheme.textTertiary
                                                }
                                            }
                                            MouseArea {
                                                id: mtuTipArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                acceptedButtons: Qt.NoButton
                                            }
                                            ToolTip.visible: mtuTipArea.containsMouse
                                            ToolTip.text: "Windows automatically exchanges max ATT MTU (up to 517 B).\nWinRT does not expose custom MTU request — change MTU on the peripheral firmware if testing smaller sizes."
                                        }

                                        // Tile 2: Connection Interval
                                        Rectangle {
                                            Layout.fillWidth: true
                                            Layout.preferredWidth: 1
                                            implicitHeight: ciTileCol.implicitHeight + 10
                                            radius: AppleTheme.radiusSm + 1
                                            color: AppleTheme.cardBg
                                            border.width: 1
                                            border.color: AppleTheme.border

                                            ColumnLayout {
                                                id: ciTileCol
                                                anchors.fill: parent
                                                anchors.margins: 5
                                                spacing: 1
                                                Label { text: "INTERVAL"; font.pixelSize: 9; font.weight: Font.DemiBold; color: AppleTheme.textTertiary }
                                                Label {
                                                    text: hasLinkParams ? (connIntervalMs.toFixed(2).replace(/\.?0+$/, "") + " ms") : "—"
                                                    font.family: AppleTheme.fontMono
                                                    font.pixelSize: 12
                                                    font.weight: Font.Bold
                                                    color: hasLinkParams ? AppleTheme.accent : AppleTheme.textPrimary
                                                }
                                                Label {
                                                    text: hasLinkParams ? (connIntervalRaw + "×1.25") : "units"
                                                    font.family: AppleTheme.fontMono
                                                    font.pixelSize: 9
                                                    color: AppleTheme.textTertiary
                                                }
                                            }
                                        }

                                        // Tile 3: Slave Latency
                                        Rectangle {
                                            Layout.fillWidth: true
                                            Layout.preferredWidth: 1
                                            implicitHeight: latTileCol.implicitHeight + 10
                                            radius: AppleTheme.radiusSm + 1
                                            color: AppleTheme.cardBg
                                            border.width: 1
                                            border.color: AppleTheme.border

                                            ColumnLayout {
                                                id: latTileCol
                                                anchors.fill: parent
                                                anchors.margins: 5
                                                spacing: 1
                                                Label { text: "LATENCY"; font.pixelSize: 9; font.weight: Font.DemiBold; color: AppleTheme.textTertiary }
                                                Label {
                                                    text: hasLinkParams ? String(connLatency) : "—"
                                                    font.family: AppleTheme.fontMono
                                                    font.pixelSize: 12
                                                    font.weight: Font.Bold
                                                    color: AppleTheme.textPrimary
                                                }
                                                Label {
                                                    text: "events"
                                                    font.family: AppleTheme.fontMono
                                                    font.pixelSize: 9
                                                    color: AppleTheme.textTertiary
                                                }
                                            }
                                        }

                                        // Tile 4: Supervision Timeout
                                        Rectangle {
                                            Layout.fillWidth: true
                                            Layout.preferredWidth: 1
                                            implicitHeight: toTileCol.implicitHeight + 10
                                            radius: AppleTheme.radiusSm + 1
                                            color: AppleTheme.cardBg
                                            border.width: 1
                                            border.color: AppleTheme.border

                                            ColumnLayout {
                                                id: toTileCol
                                                anchors.fill: parent
                                                anchors.margins: 5
                                                spacing: 1
                                                Label { text: "TIMEOUT"; font.pixelSize: 9; font.weight: Font.DemiBold; color: AppleTheme.textTertiary }
                                                Label {
                                                    text: hasLinkParams ? (supervisionTimeoutMs + " ms") : "—"
                                                    font.family: AppleTheme.fontMono
                                                    font.pixelSize: 12
                                                    font.weight: Font.Bold
                                                    color: AppleTheme.textPrimary
                                                }
                                                Label {
                                                    text: "supervision"
                                                    font.family: AppleTheme.fontMono
                                                    font.pixelSize: 9
                                                    color: AppleTheme.textTertiary
                                                }
                                            }
                                        }
                                    }

                                    Rectangle { Layout.fillWidth: true; height: 1; color: AppleTheme.border; opacity: 0.55 }

                                    // Windows WinRT Connection Interval Preset Control (unified theme track)
                                    ColumnLayout {
                                        visible: linkParamsSupported
                                        Layout.fillWidth: true
                                        spacing: 5

                                        RowLayout {
                                            Layout.fillWidth: true
                                            Label {
                                                text: qsTr("Preferred Interval Preset")
                                                font.pixelSize: 10
                                                font.weight: Font.DemiBold
                                                color: AppleTheme.textPrimary
                                                Layout.fillWidth: true
                                            }
                                            Label {
                                                text: linkPresetStatus
                                                font.family: AppleTheme.fontMono
                                                font.pixelSize: 10
                                                font.weight: Font.Medium
                                                color: linkPresetStatus.indexOf("Active") === 0 ? AppleTheme.success
                                                     : (linkPresetStatus === "OS Default" ? AppleTheme.textSecondary : AppleTheme.warning)
                                            }
                                        }

                                        Rectangle {
                                            Layout.fillWidth: true
                                            implicitHeight: 28
                                            radius: AppleTheme.radiusSm + 2
                                            color: AppleTheme.cardBg
                                            border.width: 1
                                            border.color: AppleTheme.border
                                            opacity: isConnectedOrReady ? 1.0 : 0.55

                                            RowLayout {
                                                anchors.fill: parent
                                                anchors.margins: 3
                                                spacing: 3

                                                Repeater {
                                                    model: sessionView.presetOrder
                                                    delegate: Rectangle {
                                                        readonly property bool selected: sessionView.preferredPreset === modelData
                                                        Layout.fillWidth: true
                                                        Layout.fillHeight: true
                                                        Layout.preferredWidth: 1
                                                        radius: AppleTheme.radiusSm
                                                        color: selected
                                                               ? AppleTheme.accent
                                                               : (presetMouse.containsMouse && isConnectedOrReady
                                                                  ? AppleTheme.surfaceHover
                                                                  : AppleTheme.surfaceSubtle)
                                                        border.width: selected ? 0 : 1
                                                        border.color: AppleTheme.border

                                                        Label {
                                                            anchors.centerIn: parent
                                                            text: modelData
                                                            font.family: AppleTheme.fontSans
                                                            font.pixelSize: 10
                                                            font.weight: selected ? Font.DemiBold : Font.Medium
                                                            color: selected ? AppleTheme.accentOnFill : AppleTheme.textPrimary
                                                        }

                                                        MouseArea {
                                                            id: presetMouse
                                                            anchors.fill: parent
                                                            hoverEnabled: true
                                                            enabled: isConnectedOrReady
                                                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                                            onClicked: {
                                                                if (typeof bleapp !== "undefined" && bleapp)
                                                                    bleapp.requestConnectionPreset(modelData)
                                                            }
                                                        }
                                                    }
                                                }
                                            }
                                        }

                                        Label {
                                            Layout.fillWidth: true
                                            wrapMode: Text.WordWrap
                                            font.pixelSize: 10
                                            color: AppleTheme.textSecondary
                                            text: isConnectedOrReady
                                                  ? sessionView.presetSummaryText(sessionView.preferredPreset)
                                                  : "Connect to read live interval/PHY and request Windows interval presets."
                                        }
                                    }

                                    // Adapter Capabilities & Windows Stack Note
                                    Label {
                                        visible: (adapterCaps && adapterCaps.summary) || isConnectedOrReady
                                        Layout.fillWidth: true
                                        wrapMode: Text.WordWrap
                                        font.family: AppleTheme.fontMono
                                        font.pixelSize: 9
                                        color: AppleTheme.textTertiary
                                        text: ((adapterCaps && adapterCaps.summary) ? ("Adapter: " + adapterCaps.summary + "  ·  ") : "")
                                              + "MTU/PHY: OS auto-negotiated"
                                    }
                                }
                            }

                            // ── Section 2: Security & Bonding (SMP) ─────────
                            Rectangle {
                                visible: pairingSupported
                                Layout.fillWidth: true
                                implicitHeight: bondSectionCol.implicitHeight + 16
                                radius: AppleTheme.radiusSm + 2
                                color: AppleTheme.surfaceSubtle
                                border.width: 1
                                border.color: AppleTheme.border

                                ColumnLayout {
                                    id: bondSectionCol
                                    anchors.fill: parent
                                    anchors.margins: 8
                                    spacing: 7

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 6
                                        Label {
                                            text: qsTr("SECURITY & BONDING (SMP)")
                                            font.pixelSize: 10
                                            font.weight: Font.DemiBold
                                            font.letterSpacing: 0.7
                                            color: AppleTheme.textSecondary
                                            Layout.fillWidth: true
                                        }
                                        AppleBadge {
                                            visible: hasSecurityInfo && isBonded
                                            tone: wasLescUsed ? "accent" : "neutral"
                                            text: wasLescUsed ? "LESC" : "Legacy"
                                        }
                                        AppleBadge {
                                            tone: isBonded ? "success" : "neutral"
                                            text: isBonded ? qsTr("Bonded") : qsTr("Not Bonded")
                                        }
                                    }

                                    Rectangle { Layout.fillWidth: true; height: 1; color: AppleTheme.border; opacity: 0.55 }

                                    Label {
                                        Layout.fillWidth: true
                                        text: "Protection: " + (isBonded ? bondProtection : "None (unencrypted / unbonded)")
                                        font.family: AppleTheme.fontMono
                                        font.pixelSize: 11
                                        color: AppleTheme.textPrimary
                                        elide: Text.ElideRight
                                    }

                                    // Unbonded controls
                                    ColumnLayout {
                                        visible: !isBonded
                                        Layout.fillWidth: true
                                        spacing: 6

                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 6
                                            Label {
                                                text: qsTr("Level")
                                                font.pixelSize: 10
                                                font.weight: Font.DemiBold
                                                color: AppleTheme.textSecondary
                                            }
                                            AppleComboBox {
                                                id: bondLevelCombo
                                                Layout.fillWidth: true
                                                model: [qsTr("Auto (Default)"), qsTr("Encryption (Just Works)"), qsTr("Encryption + MITM (Passkey)")]
                                                currentIndex: bondSecurityLevel === "Encryption" ? 1
                                                            : (bondSecurityLevel === "EncryptionAndAuthentication" ? 2 : 0)
                                                onActivated: {
                                                    if (currentIndex === 1) bondSecurityLevel = "Encryption"
                                                    else if (currentIndex === 2) bondSecurityLevel = "EncryptionAndAuthentication"
                                                    else bondSecurityLevel = "Default"
                                                }
                                            }
                                        }

                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 6
                                            AppleCheckBox {
                                                Layout.fillWidth: true
                                                text: qsTr("Auto-accept Just Works")
                                                checked: autoAcceptJustWorks
                                                onToggled: autoAcceptJustWorks = checked
                                            }
                                            AppleButton {
                                                variant: "primary"
                                                text: isPairingBusy ? qsTr("Bonding...") : qsTr("Bond Now")
                                                enabled: !isPairingBusy
                                                onClicked: {
                                                    linkPopup.close()
                                                    if (bleManager) bleManager.pairDevice(
                                                        bleManager.selectedDevice ? bleManager.selectedDevice.address : "",
                                                        bondSecurityLevel,
                                                        autoAcceptJustWorks)
                                                }
                                            }
                                        }
                                    }

                                    // Bonded controls
                                    RowLayout {
                                        visible: isBonded
                                        Layout.fillWidth: true
                                        spacing: 8
                                        Label {
                                            Layout.fillWidth: true
                                            wrapMode: Text.WordWrap
                                            font.pixelSize: 10
                                            color: AppleTheme.textSecondary
                                            text: qsTr("LTK stored in Windows. Delete bond if MCU firmware was reflashed.")
                                        }
                                        AppleButton {
                                            variant: "danger"
                                            text: qsTr("Delete Bond")
                                            enabled: !isPairingBusy
                                            onClicked: {
                                                linkPopup.close()
                                                if (bleManager) bleManager.unpairDevice(
                                                    bleManager.selectedDevice ? bleManager.selectedDevice.address : "")
                                            }
                                        }
                                    }
                                }
                            }

                            Rectangle { Layout.fillWidth: true; height: 1; color: AppleTheme.border; opacity: 0.55 }

                            // ── Section 3: Session Policy ───────────────────
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Label {
                                    text: qsTr("Auto-Reconnect on Link Loss")
                                    font.pixelSize: 11
                                    color: AppleTheme.textPrimary
                                    Layout.fillWidth: true
                                }
                                AppleSwitch {
                                    checked: bleapp ? bleapp.autoReconnect : false
                                    onToggled: if (bleapp) bleapp.setAutoReconnect(checked)
                                }
                            }
                        }
                    }
                }

                Rectangle { width: 1; height: 20; color: AppleTheme.hairline }

                // Log Layout & Collapse Controls
                AppleButton {
                    variant: "ghost"
                    pill: false
                    implicitWidth: 26
                    text: logHorizontal ? "⇅" : "⇄"
                    ToolTip.visible: hovered
                    ToolTip.text: logHorizontal ? qsTr("Switch to Top/Bottom Layout") : qsTr("Switch to Left/Right Layout")
                    onClicked: toggleLogOrientation()
                }

                AppleButton {
                    active: logVisible
                    text: logVisible
                          ? qsTr("Log")
                          : (qsTr("Log") + " (" + (bleManager ? bleManager.sessionLogs.count : 0) + ")")
                    ToolTip.visible: hovered
                    ToolTip.text: logVisible ? qsTr("Collapse Session Log") : qsTr("Expand Session Log")
                    onClicked: setLogVisible(!logVisible)
                }

                AppleButton {
                    variant: (isConnectedOrReady || isBusy) ? "danger" : "primary"
                    text: (isConnectedOrReady || isBusy) ? qsTr("Disconnect") : qsTr("Reconnect")
                    onClicked: {
                        if (isConnectedOrReady || isBusy) bleManager.disconnectDevice()
                        else bleManager.reconnectDevice()
                    }
                }
            }
        }

        // ── GATT Inspector + Collapsible Session Log SplitView ─
        SplitView {
            id: sessionSplit
            Layout.fillWidth: true
            Layout.fillHeight: true
            orientation: sessionView.logHorizontal ? Qt.Horizontal : Qt.Vertical

            handle: Rectangle {
                implicitWidth: sessionView.logHorizontal ? 10 : 0
                implicitHeight: sessionView.logHorizontal ? 0 : 10
                color: "transparent"
                Rectangle {
                    anchors.centerIn: parent
                    width: sessionView.logHorizontal ? 4 : 48
                    height: sessionView.logHorizontal ? 48 : 4
                    radius: 2
                    color: parent.SplitHandle.pressed ? AppleTheme.accent
                         : (parent.SplitHandle.hovered ? AppleTheme.textSecondary : AppleTheme.border)
                }
            }

            AppleCard {
                SplitView.fillWidth: true
                SplitView.fillHeight: true
                SplitView.minimumWidth: 320
                SplitView.minimumHeight: 200

                BleGattView {
                    anchors.fill: parent
                    anchors.margins: 10
                    bleManager: sessionView.bleManager
                }
            }

            AppleCard {
                visible: sessionView.logVisible
                SplitView.fillWidth: !sessionView.logHorizontal
                SplitView.fillHeight: sessionView.logHorizontal
                SplitView.preferredWidth: sessionView.logHorizontal ? Math.max(340, sessionSplit.width * 0.42) : sessionSplit.width
                SplitView.preferredHeight: sessionView.logHorizontal ? sessionSplit.height : Math.max(180, sessionSplit.height * 0.36)
                SplitView.minimumWidth: 260
                SplitView.minimumHeight: 140

                BleLogView {
                    anchors.fill: parent
                    anchors.margins: 10
                    bleManager: sessionView.bleManager
                    collapsible: true
                    collapseGlyph: sessionView.logHorizontal ? "»" : "⌄"
                    onCollapseRequested: sessionView.setLogVisible(false)
                }
            }
        }
    }

    // Floating status / error toast inside BLE Session (surfaces export errors & copy feedback)
    Rectangle {
        readonly property string toastMsg: bleManager ? (bleManager.lastStatusMessage || "") : ""
        readonly property bool toastErr: bleManager ? !!bleManager.lastStatusError : false
        visible: toastMsg !== ""
        z: 30
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.leftMargin: 16
        anchors.bottomMargin: 14
        implicitWidth: Math.min(parent.width - 48, bleToastLbl.implicitWidth + 32)
        height: 28
        radius: 14
        color: toastErr ? AppleTheme.dangerTint : AppleTheme.cardBg
        border.width: 1
        border.color: toastErr ? AppleTheme.danger : AppleTheme.border

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 8
            spacing: 6
            Label {
                id: bleToastLbl
                Layout.fillWidth: true
                text: parent.parent.toastMsg
                font.pixelSize: 11
                color: parent.parent.toastErr ? AppleTheme.danger : AppleTheme.textPrimary
                elide: Text.ElideRight
            }
            Label {
                text: "×"
                font.pixelSize: 12
                color: AppleTheme.textTertiary
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: if (bleManager) bleManager.setNotice("", false)
                }
            }
        }
    }
}
