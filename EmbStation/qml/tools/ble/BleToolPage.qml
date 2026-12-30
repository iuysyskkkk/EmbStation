import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import AppleTheme 1.0
import "qrc:/components"

Page {
    id: bleToolPage

    BleSessionStore {
        id: bleStore
    }

    property int activePromptReqId: 0
    property string activePromptAddr: ""
    property string activePromptName: ""
    property string activePromptKind: ""
    property string activePromptPin: ""
    property bool activePromptHandled: false

    function formatSixDigitPin(pin) {
        var s = (pin || "").trim()
        if (s.length === 6) return s.slice(0, 3) + " " + s.slice(3)
        return s
    }

    function submitPairingPrompt(accept) {
        if (activePromptHandled || activePromptReqId <= 0) {
            smpPromptPopup.close()
            return
        }
        activePromptHandled = true
        if (typeof bleapp !== "undefined" && bleapp && activePromptKind !== "DisplayPin") {
            bleapp.respondToPairingPrompt(activePromptReqId, !!accept,
                                          activePromptKind === "ProvidePin" ? smpPinInput.text.trim() : "")
        }
        smpPromptPopup.close()
    }

    Connections {
        target: typeof bleapp !== "undefined" ? bleapp : null
        function onPairingPromptRequested(requestId, address, deviceName, pairingKind, pin) {
            activePromptReqId = requestId
            activePromptAddr = address || ""
            activePromptName = deviceName || address || "BLE Device"
            activePromptKind = pairingKind || "ConfirmOnly"
            activePromptPin = pin || ""
            activePromptHandled = false
            smpPinInput.text = ""
            smpPromptPopup.open()
            if (activePromptKind === "ProvidePin")
                smpPinInput.forceActiveFocus()
        }
        function onPairingFinished(address, ok, status, message) {
            if (smpPromptPopup.visible) {
                activePromptHandled = true
                smpPromptPopup.close()
            }
        }
    }

    onVisibleChanged: {
        if (!visible && smpPromptPopup.opened)
            smpPromptPopup.close()
    }

    background: Rectangle { color: AppleTheme.windowBg }

    StackView {
        id: stackView
        anchors.fill: parent
        initialItem: scannerComponent

        Component {
            id: scannerComponent
            BleScannerView {
                bleManager: bleStore
                onDeviceConnectRequested: function(deviceObj) {
                    bleStore.connectDevice(deviceObj)
                    stackView.push(sessionComponent)
                }
            }
        }

        Component {
            id: sessionComponent
            BleSessionView {
                bleManager: bleStore
                onBackRequested: {
                    bleStore.disconnectDevice()
                    stackView.pop()
                }
            }
        }
    }

    // ── Interactive SMP Pairing Ceremony Modal (Passkey / Numeric Comparison / Display PIN) ──
    Popup {
        id: smpPromptPopup
        popupType: Popup.Item
        anchors.centerIn: Overlay.overlay
        parent: Overlay.overlay
        modal: true
        focus: true
        width: 380
        padding: 16
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

        onClosed: {
            if (!activePromptHandled && activePromptReqId > 0 && activePromptKind !== "DisplayPin"
                    && typeof bleapp !== "undefined" && bleapp) {
                activePromptHandled = true
                bleapp.respondToPairingPrompt(activePromptReqId, false, "")
            }
        }

        Overlay.modal: Rectangle { color: "#66000000" }

        background: Rectangle {
            radius: AppleTheme.radiusLg
            color: AppleTheme.cardBg
            border.width: 1
            border.color: AppleTheme.border
        }

        contentItem: ColumnLayout {
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Label {
                    Layout.fillWidth: true
                    text: activePromptKind === "ProvidePin" ? qsTr("Enter BLE Passkey")
                          : (activePromptKind === "ConfirmPinMatch" ? qsTr("Confirm Passkey Match")
                             : (activePromptKind === "DisplayPin" ? qsTr("Enter Passkey on Peripheral")
                                : qsTr("Confirm BLE Pairing")))
                    font.family: AppleTheme.fontDisplay
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                    color: AppleTheme.textPrimary
                }
                AppleBadge {
                    tone: "accent"
                    text: activePromptKind
                }
            }

            Label {
                Layout.fillWidth: true
                text: activePromptName + " (" + activePromptAddr + ")"
                font.family: AppleTheme.fontMono
                font.pixelSize: 11
                color: AppleTheme.textSecondary
                elide: Text.ElideRight
            }

            // Large 6-digit PIN display (ConfirmPinMatch / DisplayPin)
            Rectangle {
                visible: activePromptKind === "ConfirmPinMatch" || activePromptKind === "DisplayPin"
                Layout.fillWidth: true
                implicitHeight: 64
                radius: AppleTheme.radiusMd
                color: AppleTheme.surfaceSubtle
                border.width: 1
                border.color: AppleTheme.hairline

                Label {
                    anchors.centerIn: parent
                    text: formatSixDigitPin(activePromptPin)
                    font.family: AppleTheme.fontMono
                    font.pixelSize: 28
                    font.bold: true
                    color: AppleTheme.accent
                }
            }

            // Passkey input (ProvidePin)
            ColumnLayout {
                visible: activePromptKind === "ProvidePin"
                Layout.fillWidth: true
                spacing: 4
                Label {
                    text: qsTr("Enter the 6-digit passkey shown on the peripheral (e.g. 000000 or 123456):")
                    font.pixelSize: 11
                    color: AppleTheme.textSecondary
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }
                AppleTextField {
                    id: smpPinInput
                    Layout.fillWidth: true
                    font.family: AppleTheme.fontMono
                    font.pixelSize: 16
                    placeholderText: "000000"
                    onAccepted: if (text.trim().length > 0) submitPairingPrompt(true)
                }
            }

            Label {
                visible: activePromptKind !== "ProvidePin"
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                font.pixelSize: 11
                color: AppleTheme.textSecondary
                text: activePromptKind === "ConfirmPinMatch"
                      ? qsTr("Check that the 6-digit number above matches the value displayed on the BLE peripheral.")
                      : (activePromptKind === "DisplayPin"
                         ? qsTr("Type the passkey above on the peripheral device. This dialog will close automatically once bonding completes.")
                         : qsTr("Allow Windows to pair and exchange encryption keys with this BLE device?"))
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Item { Layout.fillWidth: true }
                AppleButton {
                    visible: activePromptKind !== "DisplayPin"
                    variant: "secondary"
                    text: qsTr("Reject")
                    onClicked: submitPairingPrompt(false)
                }
                AppleButton {
                    visible: activePromptKind === "DisplayPin"
                    variant: "secondary"
                    text: qsTr("Dismiss")
                    onClicked: {
                        activePromptHandled = true
                        smpPromptPopup.close()
                    }
                }
                AppleButton {
                    visible: activePromptKind !== "DisplayPin"
                    variant: "primary"
                    enabled: activePromptKind !== "ProvidePin" || smpPinInput.text.trim().length > 0
                    text: activePromptKind === "ProvidePin" ? qsTr("Pair") : qsTr("Confirm & Bond")
                    onClicked: submitPairingPrompt(true)
                }
            }
        }
    }
}
