import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import AppleTheme 1.0
import "qrc:/components"

AppleCard {
    id: card
    implicitHeight: rootCol.implicitHeight + 20

    property string deviceName: ""
    property string address: ""
    property int rssi: -100
    property int lastSeenMs: 0
    property string updatedAt: ""
    property string manufacturer: ""
    property string advDataHex: ""
    property string rawAdvHex: ""
    property string advType: "LE Adv"
    property string addressType: "LE"
    property string txPower: ""
    property string servicesSummary: ""
    property bool connectable: true
    property bool bonded: false
    property bool isIBeacon: false
    property int packetCount: 1
    property var adRecords: []

    property bool expanded: false
    property bool showRawView: false
    property bool favorite: false

    signal connectClicked()
    signal bondClicked(string protectionLevel)
    signal unbondClicked()
    signal copyAddressClicked()
    signal copyRawClicked(string hexText)
    signal toggleExpandClicked()
    signal toggleFavoriteClicked()

    readonly property bool hasLiveRssi: rssi < 0
    readonly property int signalBars: !hasLiveRssi ? 0 : (rssi >= -55 ? 4 : (rssi >= -70 ? 3 : (rssi >= -82 ? 2 : 1)))
    readonly property color rssiColor: !hasLiveRssi ? AppleTheme.textTertiary : (rssi >= -60 ? AppleTheme.success : (rssi >= -78 ? AppleTheme.warning : AppleTheme.danger))

    color: cardHover.containsMouse ? (AppleTheme.dark ? "#242426" : "#FCFCFE") : AppleTheme.cardBg
    border.color: expanded ? AppleTheme.accent : AppleTheme.hairline
    border.width: expanded ? 1.5 : 1

    MouseArea {
        id: cardHover
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.NoButton
    }

    ColumnLayout {
        id: rootCol
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 10
        anchors.leftMargin: 14
        anchors.rightMargin: 14
        spacing: 10

        // ── Header Row (Click anywhere on info to expand like Android nRF Connect) ──
        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            // Signal Indicator Pod + RSSI dBm
            Rectangle {
                Layout.preferredWidth: 50
                Layout.preferredHeight: 50
                radius: 12
                color: AppleTheme.surfaceSubtle
                Layout.alignment: Qt.AlignVCenter

                ColumnLayout {
                    anchors.centerIn: parent
                    spacing: 3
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
                        text: card.hasLiveRssi ? (card.rssi + "") : "--"
                        font.family: AppleTheme.fontMono
                        font.pixelSize: 10
                        font.bold: true
                        color: card.rssiColor
                    }
                }
            }

            // Clickable Info Area (Expands/Collapses Advertising Details)
            Item {
                Layout.fillWidth: true
                implicitHeight: infoCol.implicitHeight

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: card.toggleExpandClicked()
                }

                ColumnLayout {
                    id: infoCol
                    anchors.left: parent.left
                    anchors.right: parent.right
                    spacing: 3

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        Label {
                            readonly property bool isUnnamed: deviceName === "" || deviceName === "N/A"
                            text: isUnnamed ? "N/A" : deviceName
                            font.family: AppleTheme.fontDisplay
                            font.pixelSize: 14
                            font.weight: isUnnamed ? Font.Normal : Font.DemiBold
                            color: isUnnamed ? AppleTheme.textTertiary : AppleTheme.textPrimary
                            elide: Text.ElideRight
                        }

                        AppleBadge {
                            visible: manufacturer !== ""
                            tone: "accent"
                            text: manufacturer
                            implicitHeight: 19
                        }

                        AppleBadge {
                            visible: isIBeacon
                            tone: "warning"
                            text: "iBeacon"
                            implicitHeight: 19
                        }

                        AppleBadge {
                            visible: bonded
                            tone: "success"
                            text: qsTr("Bonded")
                            implicitHeight: 19
                        }

                        Item { Layout.fillWidth: true }

                        Label {
                            text: expanded ? qsTr("Hide Adv ▴") : qsTr("Adv Details ▾")
                            font.pixelSize: 10
                            font.weight: Font.Medium
                            color: expanded ? AppleTheme.accent : AppleTheme.textTertiary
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
                        Label {
                            text: addressType
                            font.pixelSize: 10
                            color: AppleTheme.textTertiary
                        }
                        Label {
                            text: connectable ? qsTr("Connectable") : qsTr("Non-connectable")
                            font.pixelSize: 10
                            font.weight: Font.Medium
                            color: connectable ? AppleTheme.success : AppleTheme.textTertiary
                        }
                        Label {
                            text: advType
                            font.family: AppleTheme.fontMono
                            font.pixelSize: 10
                            color: AppleTheme.textTertiary
                        }
                        Item { Layout.fillWidth: true }
                        Label {
                            text: (lastSeenMs > 0 ? ("↔ " + lastSeenMs + " ms") : (updatedAt !== "" ? updatedAt : "New"))
                                  + "  ·  " + packetCount + " pkt"
                            font.family: AppleTheme.fontMono
                            font.pixelSize: 10
                            color: AppleTheme.textTertiary
                        }
                    }

                    // Collapsed 1-line Advertising Summary (always visible when any Adv data exists)
                    Label {
                        visible: !expanded && (servicesSummary !== "" || advDataHex !== "" || rawAdvHex !== "")
                        Layout.fillWidth: true
                        font.family: AppleTheme.fontMono
                        font.pixelSize: 10
                        color: AppleTheme.textSecondary
                        elide: Text.ElideRight
                        text: {
                            var parts = []
                            if (servicesSummary !== "") parts.push("Services: " + servicesSummary)
                            if (advDataHex !== "") parts.push(advDataHex)
                            else if (rawAdvHex !== "") parts.push("RAW: " + rawAdvHex)
                            return parts.join("  ·  ")
                        }
                    }
                }
            }

            // Favorite Star + Connect Button
            AppleButton {
                variant: "ghost"
                pill: false
                implicitWidth: 28
                implicitHeight: AppleTheme.controlHeight
                Layout.alignment: Qt.AlignVCenter
                text: favorite ? "★" : "☆"
                ToolTip.visible: hovered
                ToolTip.text: favorite ? qsTr("Unpin device") : qsTr("Pin device to top")
                onClicked: card.toggleFavoriteClicked()
            }

            AppleButton {
                variant: "primary"
                text: qsTr("Connect")
                enabled: connectable
                Layout.alignment: Qt.AlignVCenter
                onClicked: card.connectClicked()
            }

            // Device overflow menu (Bond / Delete Bond / Copy MAC)
            AppleButton {
                id: cardMoreBtn
                visible: typeof bleapp !== "undefined" && bleapp && bleapp.pairingSupported
                variant: "ghost"
                pill: false
                implicitWidth: 26
                implicitHeight: AppleTheme.controlHeight
                Layout.alignment: Qt.AlignVCenter
                text: "⋮"
                font.pixelSize: 14
                ToolTip.visible: hovered && !(cardMorePopupLoader.item && cardMorePopupLoader.item.visible)
                ToolTip.text: qsTr("Bond / Unbond & device actions")
                onClicked: {
                    cardMorePopupLoader.active = true
                    if (cardMorePopupLoader.item)
                        cardMorePopupLoader.item.open()
                }

                Loader {
                    id: cardMorePopupLoader
                    active: false
                    sourceComponent: Component {
                        Popup {
                            id: cardMorePopup
                            parent: cardMorePopupLoader.parent
                            x: parent ? (parent.width - width) : 0
                            y: parent ? (parent.height + 4) : 0
                            width: 176
                            padding: 6
                            closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
                            background: Rectangle {
                                radius: AppleTheme.radiusMd
                                color: AppleTheme.cardBg
                                border.width: 1
                                border.color: AppleTheme.border
                            }
                            contentItem: ColumnLayout {
                                spacing: 3
                                Repeater {
                                    model: card.bonded
                                           ? [
                                               { key: "unbond", label: qsTr("Delete Bond (Unpair)"), danger: true },
                                               { key: "copy",   label: qsTr("Copy MAC Address"),     danger: false }
                                             ]
                                           : [
                                               { key: "bond_auto", label: qsTr("Bond (Auto)"),            danger: false },
                                               { key: "bond_mitm", label: qsTr("Bond (MITM / Passkey)"),  danger: false },
                                               { key: "copy",      label: qsTr("Copy MAC Address"),       danger: false }
                                             ]
                                    delegate: Rectangle {
                                        readonly property bool actionBlocked: modelData.key !== "copy" && typeof bleapp !== "undefined" && bleapp && bleapp.pairingBusy
                                        Layout.fillWidth: true
                                        height: 28
                                        radius: 6
                                        opacity: actionBlocked ? 0.45 : 1.0
                                        color: (!actionBlocked && cardActMouse.containsMouse) ? AppleTheme.surfaceHover : "transparent"
                                        Label {
                                            anchors.verticalCenter: parent.verticalCenter
                                            anchors.left: parent.left
                                            anchors.leftMargin: 8
                                            text: modelData.label
                                            font.pixelSize: 12
                                            color: modelData.danger ? AppleTheme.danger : AppleTheme.textPrimary
                                        }
                                        MouseArea {
                                            id: cardActMouse
                                            anchors.fill: parent
                                            enabled: !actionBlocked
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                cardMorePopup.close()
                                                if (modelData.key === "bond_auto") card.bondClicked("Default")
                                                else if (modelData.key === "bond_mitm") card.bondClicked("EncryptionAndAuthentication")
                                                else if (modelData.key === "unbond") card.unbondClicked()
                                                else if (modelData.key === "copy") card.copyAddressClicked()
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // ── Expanded nRF Connect–Style Advertising Data Inspector (Lazy-loaded ONLY when expanded!) ──
        Loader {
            id: expandedAdvLoader
            active: card.expanded
            visible: active
            Layout.fillWidth: true
            Layout.preferredHeight: item ? item.implicitHeight : 0
            sourceComponent: Component {
                Rectangle {
                    width: expandedAdvLoader.width
                    implicitHeight: advCol.implicitHeight + 18
                    radius: AppleTheme.radiusMd
                    color: AppleTheme.surfaceSubtle
                    border.color: AppleTheme.hairline
                    border.width: 1

                    ColumnLayout {
                        id: advCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 10
                        spacing: 8

                        // Metadata Chips + Action Bar
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Label {
                                text: qsTr("Advertising Data") + " (" + (card.adRecords ? card.adRecords.length : 0) + " " + qsTr("AD records") + ")"
                                      + (card.txPower !== "" ? ("  ·  Tx Power: " + card.txPower) : "")
                                font.family: AppleTheme.fontSans
                                font.pixelSize: 11
                                font.weight: Font.DemiBold
                                color: AppleTheme.textPrimary
                                Layout.fillWidth: true
                            }

                            AppleButton {
                                variant: "secondary"
                                implicitHeight: 24
                                font.pixelSize: 10
                                active: card.showRawView
                                text: "RAW"
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("Toggle raw BLE advertising bytes table (Len / Type / Value)")
                                onClicked: card.showRawView = !card.showRawView
                            }

                            AppleButton {
                                variant: "secondary"
                                implicitHeight: 24
                                font.pixelSize: 10
                                text: qsTr("Copy RAW")
                                enabled: card.rawAdvHex !== ""
                                onClicked: card.copyRawClicked(card.rawAdvHex)
                            }

                            AppleButton {
                                variant: "ghost"
                                implicitHeight: 24
                                font.pixelSize: 10
                                text: qsTr("Copy MAC")
                                onClicked: card.copyAddressClicked()
                            }
                        }

                        // Parsed AD Records Table (Android nRF Connect style: Type | Decoded Value)
                        ColumnLayout {
                            visible: !card.showRawView
                            Layout.fillWidth: true
                            spacing: 4

                            Repeater {
                                model: !card.showRawView ? (card.adRecords || []) : []
                                delegate: Rectangle {
                                    readonly property var rec: modelData
                                    readonly property bool isVendorData: rec && (rec.type === 255 || rec.typeHex === "0xFF")
                                    readonly property bool isScanRsp: rec && !!rec.fromScanResponse
                                    Layout.fillWidth: true
                                    implicitHeight: recRow.implicitHeight + 8
                                    radius: AppleTheme.radiusSm
                                    color: isVendorData ? (AppleTheme.dark ? "#1D2838" : "#F2F7FF") : AppleTheme.cardBg
                                    border.color: isVendorData ? Qt.rgba(AppleTheme.accent.r, AppleTheme.accent.g, AppleTheme.accent.b, 0.45) : AppleTheme.hairline
                                    border.width: 1

                                    RowLayout {
                                        id: recRow
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.margins: 6
                                        spacing: 8

                                        Label {
                                            Layout.preferredWidth: 210
                                            font.family: AppleTheme.fontSans
                                            font.pixelSize: 11
                                            font.weight: isVendorData ? Font.DemiBold : Font.Medium
                                            color: AppleTheme.accent
                                            elide: Text.ElideRight
                                            text: (rec.typeHex || "") + "  " + (rec.typeName || "")
                                        }

                                        AppleBadge {
                                            visible: isScanRsp
                                            tone: "success"
                                            text: "SCAN_RSP"
                                            implicitHeight: 18
                                        }

                                        Label {
                                            Layout.fillWidth: true
                                            font.family: AppleTheme.fontMono
                                            font.pixelSize: 11
                                            color: AppleTheme.textPrimary
                                            wrapMode: Text.WrapAnywhere
                                            text: rec.valueText || ""
                                        }
                                    }
                                }
                            }

                            Label {
                                visible: !card.adRecords || card.adRecords.length === 0
                                font.pixelSize: 11
                                color: AppleTheme.textTertiary
                                text: qsTr("No advertising AD sections received yet (device may be broadcasting minimal/empty payload).")
                            }
                        }

                        // RAW Advertising Bytes View (Len | Type | Value + Full Hex Stream)
                        ColumnLayout {
                            visible: card.showRawView
                            Layout.fillWidth: true
                            spacing: 6

                            Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: rawHexLbl.implicitHeight + 12
                                radius: AppleTheme.radiusSm
                                color: AppleTheme.cardBg
                                border.color: AppleTheme.hairline
                                border.width: 1

                                Label {
                                    id: rawHexLbl
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    anchors.margins: 6
                                    font.family: AppleTheme.fontMono
                                    font.pixelSize: 11
                                    color: AppleTheme.textPrimary
                                    wrapMode: Text.WrapAnywhere
                                    text: card.rawAdvHex !== "" ? ("0x" + card.rawAdvHex.replace(/\s+/g, "")) : "(No raw bytes)"
                                }
                            }

                            // Structured Len | Type | Value table
                            Repeater {
                                model: card.showRawView ? (card.adRecords || []) : []
                                delegate: RowLayout {
                                    readonly property var r: modelData
                                    Layout.fillWidth: true
                                    spacing: 8
                                    Label {
                                        Layout.preferredWidth: 46
                                        font.family: AppleTheme.fontMono
                                        font.pixelSize: 10
                                        color: AppleTheme.textTertiary
                                        text: "Len:" + (r.lenByte || 0)
                                    }
                                    Label {
                                        Layout.preferredWidth: 42
                                        font.family: AppleTheme.fontMono
                                        font.pixelSize: 10
                                        font.bold: true
                                        color: AppleTheme.accent
                                        text: r.typeHex || ""
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        font.family: AppleTheme.fontMono
                                        font.pixelSize: 10
                                        color: AppleTheme.textSecondary
                                        wrapMode: Text.WrapAnywhere
                                        text: r.rawHex || "(empty)"
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
