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

        // ── Session Header Card (Compact) ────────────────────
        AppleCard {
            Layout.fillWidth: true
            Layout.preferredHeight: 46

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                spacing: 8

                AppleButton {
                    variant: "secondary"
                    text: "← Scanner"
                    onClicked: backRequested()
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    Label {
                        Layout.fillWidth: true
                        text: (bleManager && bleManager.selectedDevice && bleManager.selectedDevice.name)
                              ? bleManager.selectedDevice.name : "BLE Session"
                        font.family: AppleTheme.fontDisplay
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                        color: AppleTheme.textPrimary
                        elide: Text.ElideRight
                    }
                    RowLayout {
                        spacing: 6
                        Label {
                            text: (bleManager && bleManager.selectedDevice && bleManager.selectedDevice.address)
                                  ? bleManager.selectedDevice.address : ""
                            font.family: AppleTheme.fontMono
                            font.pixelSize: 11
                            color: AppleTheme.textSecondary
                        }
                        AppleButton {
                            variant: "ghost"
                            implicitHeight: 20
                            font.pixelSize: 10
                            text: "Copy"
                            visible: bleManager && bleManager.selectedDevice && bleManager.selectedDevice.address !== ""
                            onClicked: bleManager.copyText(bleManager.selectedDevice.address)
                        }
                    }
                }

                AppleBadge {
                    visible: isConnectedOrReady
                    tone: "neutral"
                    text: "MTU " + (bleManager ? bleManager.mtu : 23)
                }

                // nRF Connect-style Bond / Security Control Pill
                AppleButton {
                    id: bondControlBtn
                    visible: pairingSupported
                    variant: isBonded ? "tinted" : "secondary"
                    enabled: !isPairingBusy
                    implicitHeight: AppleTheme.controlHeight
                    font.pixelSize: 11
                    text: isPairingBusy
                          ? (bleapp ? bleapp.pairingStatusText : "Bonding...")
                          : (isBonded
                             ? (bondProtection === "Encryption + MITM" ? "● Bonded (MITM) ▾" : "● Bonded ▾")
                             : "Bond ▾")
                    ToolTip.visible: hovered && !bondPopup.visible
                    ToolTip.text: isBonded
                                  ? ("Bonded (" + bondProtection + ") — click to inspect or delete bond")
                                  : "Pair / Bond with this BLE peripheral (nRF Connect SMP)"
                    onClicked: bondPopup.open()

                    Popup {
                        id: bondPopup
                        x: parent.width - width
                        y: parent.height + 6
                        width: 286
                        padding: 12
                        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
                        onOpened: if (bleManager) bleManager.refreshBondStatus(bleManager.selectedDevice ? bleManager.selectedDevice.address : "")

                        background: Rectangle {
                            radius: AppleTheme.radiusMd
                            color: AppleTheme.cardBg
                            border.width: 1
                            border.color: AppleTheme.border
                        }

                        contentItem: ColumnLayout {
                            spacing: 10

                            RowLayout {
                                Layout.fillWidth: true
                                Label {
                                    text: "BLE Security & Bonding"
                                    font.family: AppleTheme.fontDisplay
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                    color: AppleTheme.textPrimary
                                    Layout.fillWidth: true
                                }
                                AppleBadge {
                                    tone: isBonded ? "success" : "neutral"
                                    text: isBonded ? "Bonded" : "Not Bonded"
                                }
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: bondInfoCol.implicitHeight + 12
                                radius: AppleTheme.radiusSm
                                color: AppleTheme.surfaceSubtle
                                border.width: 1
                                border.color: AppleTheme.hairline

                                ColumnLayout {
                                    id: bondInfoCol
                                    anchors.fill: parent
                                    anchors.margins: 8
                                    spacing: 3
                                    Label {
                                        text: "Protection: " + (isBonded ? bondProtection : "None (unencrypted / unbonded)")
                                        font.family: AppleTheme.fontMono
                                        font.pixelSize: 11
                                        color: AppleTheme.textPrimary
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        wrapMode: Text.WordWrap
                                        text: isBonded
                                              ? "Keys (LTK) are stored in Windows. Delete bond if the MCU firmware was reflashed."
                                              : "Initiate WinRT SMP pairing (Just Works, Passkey Entry, Numeric Comparison, Display PIN)."
                                        font.pixelSize: 10
                                        color: AppleTheme.textSecondary
                                    }
                                }
                            }

                            ColumnLayout {
                                visible: !isBonded
                                Layout.fillWidth: true
                                spacing: 6

                                Label {
                                    text: "Minimum Protection Level"
                                    font.pixelSize: 10
                                    font.weight: Font.DemiBold
                                    color: AppleTheme.textSecondary
                                }

                                AppleComboBox {
                                    id: bondLevelCombo
                                    Layout.fillWidth: true
                                    model: ["Auto (Default)", "Encryption (Just Works)", "Encryption + MITM (Passkey)"]
                                    currentIndex: bondSecurityLevel === "Encryption" ? 1
                                                : (bondSecurityLevel === "EncryptionAndAuthentication" ? 2 : 0)
                                    onActivated: {
                                        if (currentIndex === 1) bondSecurityLevel = "Encryption"
                                        else if (currentIndex === 2) bondSecurityLevel = "EncryptionAndAuthentication"
                                        else bondSecurityLevel = "Default"
                                    }
                                }

                                AppleCheckBox {
                                    text: "Auto-accept Just Works (ConfirmOnly)"
                                    checked: autoAcceptJustWorks
                                    onToggled: autoAcceptJustWorks = checked
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6

                                AppleButton {
                                    variant: "secondary"
                                    text: "Refresh"
                                    enabled: !isPairingBusy
                                    onClicked: if (bleManager) bleManager.refreshBondStatus(bleManager.selectedDevice ? bleManager.selectedDevice.address : "")
                                }

                                Item { Layout.fillWidth: true }

                                AppleButton {
                                    visible: isBonded
                                    variant: "danger"
                                    text: "Delete Bond"
                                    enabled: !isPairingBusy
                                    onClicked: {
                                        bondPopup.close()
                                        if (bleManager) bleManager.unpairDevice(bleManager.selectedDevice ? bleManager.selectedDevice.address : "")
                                    }
                                }

                                AppleButton {
                                    visible: !isBonded
                                    variant: "primary"
                                    text: "Bond Now"
                                    enabled: !isPairingBusy
                                    onClicked: {
                                        bondPopup.close()
                                        if (bleManager) bleManager.pairDevice(
                                            bleManager.selectedDevice ? bleManager.selectedDevice.address : "",
                                            bondSecurityLevel,
                                            autoAcceptJustWorks)
                                    }
                                }
                            }
                        }
                    }
                }

                AppleBadge {
                    showDot: true
                    text: stateText
                    tone: (stateText === "Ready" || stateText === "Connected") ? "success"
                          : ((stateText === "Error" || stateText === "Timeout") ? "danger"
                          : (isBusy ? "warning" : "neutral"))
                }

                RowLayout {
                    spacing: 6
                    Label { text: "Auto"; font.pixelSize: 11; color: AppleTheme.textSecondary }
                    AppleSwitch {
                        checked: bleapp ? bleapp.autoReconnect : false
                        onToggled: if (bleapp) bleapp.setAutoReconnect(checked)
                    }
                }

                Rectangle { width: 1; height: 22; color: AppleTheme.hairline }

                // Log Layout & Collapse Controls
                AppleButton {
                    variant: "ghost"
                    pill: false
                    implicitWidth: 30
                    text: logHorizontal ? "⇅" : "⇄"
                    ToolTip.visible: hovered
                    ToolTip.text: logHorizontal ? "Switch to Top/Bottom Layout" : "Switch to Left/Right Layout"
                    onClicked: toggleLogOrientation()
                }

                AppleButton {
                    active: logVisible
                    text: logVisible
                          ? "Hide Log"
                          : ("Log (" + (bleManager ? bleManager.sessionLogs.count : 0) + ")")
                    ToolTip.visible: hovered
                    ToolTip.text: logVisible ? "Collapse Session Log" : "Expand Session Log"
                    onClicked: setLogVisible(!logVisible)
                }

                AppleButton {
                    variant: (isConnectedOrReady || isBusy) ? "danger" : "primary"
                    text: (isConnectedOrReady || isBusy) ? "Disconnect" : "Reconnect"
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
                SplitView.minimumWidth: 340
                SplitView.minimumHeight: 200

                BleGattView {
                    anchors.fill: parent
                    anchors.margins: 14
                    bleManager: sessionView.bleManager
                }
            }

            AppleCard {
                visible: sessionView.logVisible
                SplitView.fillWidth: !sessionView.logHorizontal
                SplitView.fillHeight: sessionView.logHorizontal
                SplitView.preferredWidth: sessionView.logHorizontal ? Math.max(380, sessionSplit.width * 0.42) : sessionSplit.width
                SplitView.preferredHeight: sessionView.logHorizontal ? sessionSplit.height : Math.max(200, sessionSplit.height * 0.36)
                SplitView.minimumWidth: 300
                SplitView.minimumHeight: 150

                BleLogView {
                    anchors.fill: parent
                    anchors.margins: 14
                    bleManager: sessionView.bleManager
                    collapsible: true
                    collapseGlyph: sessionView.logHorizontal ? "»" : "⌄"
                    onCollapseRequested: sessionView.setLogVisible(false)
                }
            }
        }
    }
}
