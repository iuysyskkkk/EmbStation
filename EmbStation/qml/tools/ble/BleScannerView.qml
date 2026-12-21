import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import AppleTheme 1.0
import "qrc:/components"

Item {
    id: scannerView

    property var bleManager
    signal deviceConnectRequested(var deviceObj)

    property string sortMode: "RSSI_DESC"
    property var expandedMap: ({})
    property var favoriteMap: ({})
    ListModel { id: sortedDeviceModel }

    function toggleExpanded(addr) {
        var next = Object.assign({}, expandedMap)
        next[addr] = !next[addr]
        expandedMap = next
    }

    function toggleFavorite(addr) {
        var next = Object.assign({}, favoriteMap)
        next[addr] = !next[addr]
        favoriteMap = next
        rebuildSortedDevices()
    }

    property var localFilter: ({
        nameFilter: "", macFilter: "", dataFilter: "", rssiMin: -100, rssiMax: 0, connectableOnly: false, bondedOnly: false
    })

    readonly property bool hasAdvancedFilter: localFilter.dataFilter !== ""
                                              || localFilter.macFilter !== ""
                                              || localFilter.connectableOnly

    readonly property bool hasActiveQuickFilter: localFilter.nameFilter !== ""
                                                 || localFilter.rssiMin > -100
                                                 || localFilter.rssiMax < 0
                                                 || hasAdvancedFilter

    readonly property string compactFilterLabel: {
        var parts = []
        if (localFilter.dataFilter !== "") parts.push("HEX")
        if (localFilter.connectableOnly) parts.push("Conn")
        return parts.length > 0 ? ("Filter · " + parts.join(" ") + " ▾") : "Filter ▾"
    }

    function applyFilter() {
        if (!bleManager) return
        bleManager.updateFilter(localFilter)
        rebuildSortedDevices()
    }

    function resetAllFilters() {
        localFilter = {
            nameFilter: "", macFilter: "", dataFilter: "",
            rssiMin: -100, rssiMax: 0, connectableOnly: false, bondedOnly: false
        }
        quickSearchField.text = ""
        quickDataField.text = ""
        inlineRssiSlider.value = -100
        applyFilter()
    }

    function rebuildSortedDevices() {
        if (!bleManager) return
        var buffer = []
        for (var i = 0; i < bleManager.filteredDevices.count; ++i) {
            var item = bleManager.filteredDevices.get(i)
            buffer.push({
                name: item.name, address: item.address, rssi: item.rssi,
                lastSeenMs: item.lastSeenMs, updatedAt: item.updatedAt || "",
                manufacturer: item.manufacturer || "", advDataHex: item.advDataHex || "",
                rawAdvHex: item.rawAdvHex || "", advType: item.advType || "LE Adv",
                addressType: item.addressType || "LE", txPower: item.txPower || "",
                isIBeacon: !!item.isIBeacon, packetCount: item.packetCount || 1,
                servicesSummary: item.servicesSummary || "", connectable: item.connectable,
                favorite: !!favoriteMap[item.address]
            })
        }
        buffer.sort(function(a, b) {
            if (a.favorite !== b.favorite) return a.favorite ? -1 : 1
            if (sortMode === "LAST_SEEN_ASC") return a.lastSeenMs - b.lastSeenMs
            if (sortMode === "NAME_ASC") return a.name.localeCompare(b.name)
            var ra = a.rssi < 0 ? a.rssi : -999
            var rb = b.rssi < 0 ? b.rssi : -999
            return rb - ra
        })
        while (sortedDeviceModel.count > buffer.length)
            sortedDeviceModel.remove(sortedDeviceModel.count - 1)
        for (var j = 0; j < buffer.length; ++j) {
            if (j < sortedDeviceModel.count) sortedDeviceModel.set(j, buffer[j])
            else sortedDeviceModel.append(buffer[j])
        }
    }

    function triggerExport(formatName) {
        if (!exportService || !bleManager) return
        var suggested = exportService.buildSuggestedFileName("ble_scan", "", formatName)
        var target = exportService.pickSaveFile("Export BLE Scan (" + formatName + ")", suggested, formatName)
        if (target !== "") {
            var finalFmt = exportService.detectFormatFromPath(target, formatName)
            bleManager.exportScanDevices(finalFmt, target)
        }
    }

    Component.onCompleted: applyFilter()
    onSortModeChanged: rebuildSortedDevices()

    Timer { id: resortTimer; interval: 220; onTriggered: scannerView.rebuildSortedDevices() }

    Connections {
        target: bleManager ? bleManager.filteredDevices : null
        function onCountChanged() { resortTimer.restart() }
        function onDataChanged() { resortTimer.restart() }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: AppleTheme.pageMargin
        spacing: AppleTheme.sectionGap

        // ── Single-Row Compact Control Bar (+ Filter Popover) ──
        AppleCard {
            Layout.fillWidth: true
            implicitHeight: bleBarRow.implicitHeight + 12

            RowLayout {
                id: bleBarRow
                anchors.fill: parent
                anchors.topMargin: 6
                anchors.bottomMargin: 6
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                spacing: 6

                AppleButton {
                    variant: (bleManager && bleManager.isScanning) ? "danger" : "primary"
                    text: (bleManager && bleManager.isScanning) ? "Stop Scan" : "Start Scan"
                    Layout.preferredWidth: 94
                    onClicked: bleManager.toggleScan()
                }

                BusyIndicator {
                    running: bleManager && bleManager.isScanning
                    visible: running
                    Layout.preferredWidth: 18
                    Layout.preferredHeight: 18
                }

                AppleTextField {
                    id: quickSearchField
                    Layout.fillWidth: true
                    Layout.minimumWidth: 140
                    placeholderText: "Name, MAC, or vendor..."
                    text: localFilter.nameFilter
                    onTextChanged: {
                        localFilter = Object.assign({}, localFilter, { nameFilter: text })
                        applyFilter()
                    }
                }

                // Inline Always-Visible RSSI Quick Slider (high-frequency live filtering!)
                RowLayout {
                    spacing: 5
                    Layout.preferredWidth: 236
                    Layout.minimumWidth: 184

                    Label {
                        text: "RSSI"
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                        color: AppleTheme.textSecondary
                    }
                    AppleSlider {
                        id: inlineRssiSlider
                        Layout.fillWidth: true
                        from: -100
                        to: -20
                        stepSize: 1
                        value: localFilter.rssiMin
                        onMoved: {
                            var v = Math.round(value)
                            localFilter = Object.assign({}, localFilter, { rssiMin: v })
                            applyFilter()
                        }
                    }
                    AppleBadge {
                        tone: localFilter.rssiMin > -100 ? "accent" : "neutral"
                        text: Math.round(inlineRssiSlider.value) + " dBm"
                        Layout.preferredWidth: 64
                    }
                }

                // Secondary Filter Popover (Adv Data / UUID HEX + Connectable only)
                AppleButton {
                    id: bleFilterBtn
                    variant: hasAdvancedFilter ? "tinted" : "secondary"
                    implicitHeight: AppleTheme.controlHeight
                    font.pixelSize: 11
                    text: scannerView.compactFilterLabel
                    ToolTip.visible: hovered && !bleFilterPopup.visible
                    ToolTip.text: "Raw Adv Data / UUID HEX filter & connectable-only toggle"
                    onClicked: bleFilterPopup.open()

                    Popup {
                        id: bleFilterPopup
                        x: parent.width - width
                        y: parent.height + 6
                        width: 320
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

                            RowLayout {
                                Layout.fillWidth: true
                                Label {
                                    text: "More Filters"
                                    font.family: AppleTheme.fontDisplay
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                    color: AppleTheme.textPrimary
                                    Layout.fillWidth: true
                                }
                                AppleButton {
                                    visible: hasActiveQuickFilter
                                    variant: "ghost"
                                    implicitHeight: 24
                                    font.pixelSize: 11
                                    text: "Reset All"
                                    onClicked: resetAllFilters()
                                }
                            }

                            // Raw Adv Data / UUID HEX Filter
                            AppleTextField {
                                id: quickDataField
                                Layout.fillWidth: true
                                font.family: AppleTheme.fontMono
                                placeholderText: "Adv Data / UUID (HEX), e.g. FFFF or 180D..."
                                text: localFilter.dataFilter
                                onTextChanged: {
                                    localFilter = Object.assign({}, localFilter, { dataFilter: text })
                                    applyFilter()
                                }
                            }

                            AppleCheckBox {
                                text: "Connectable devices only"
                                checked: localFilter.connectableOnly
                                onToggled: {
                                    localFilter = Object.assign({}, localFilter, { connectableOnly: checked })
                                    applyFilter()
                                }
                            }
                        }
                    }
                }

                Label {
                    text: "Sort"
                    font.pixelSize: 11
                    color: AppleTheme.textSecondary
                }

                AppleComboBox {
                    Layout.preferredWidth: 128
                    model: ["RSSI Strongest", "Name A–Z", "Interval"]
                    ToolTip.visible: hovered && !popup.visible
                    ToolTip.text: "Sort scanned BLE devices"
                    onActivated: {
                        if (currentIndex === 0) sortMode = "RSSI_DESC"
                        else if (currentIndex === 1) sortMode = "NAME_ASC"
                        else sortMode = "LAST_SEEN_ASC"
                    }
                }

                AppleButton {
                    id: scanExpBtn
                    variant: "secondary"
                    implicitHeight: AppleTheme.controlHeight
                    font.pixelSize: 11
                    text: "Export ▾"
                    enabled: sortedDeviceModel.count > 0
                    onClicked: scanExpPopup.open()

                    Popup {
                        id: scanExpPopup
                        x: parent.width - width
                        y: parent.height + 6
                        width: 150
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
                                model: [
                                    { label: "Export CSV…", fmt: "CSV" },
                                    { label: "Export JSON…", fmt: "JSON" }
                                ]
                                delegate: Rectangle {
                                    Layout.fillWidth: true
                                    height: 28
                                    radius: 6
                                    color: bleExpMouse.containsMouse ? AppleTheme.surfaceHover : "transparent"
                                    Label {
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.left: parent.left
                                        anchors.leftMargin: 8
                                        text: modelData.label
                                        font.pixelSize: 12
                                        color: AppleTheme.textPrimary
                                    }
                                    MouseArea {
                                        id: bleExpMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            scanExpPopup.close()
                                            triggerExport(modelData.fmt)
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // ── Summary Row ──────────────────────────────────────
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 4
            Layout.rightMargin: 4
            spacing: 10

            Label {
                text: sortedDeviceModel.count + " device(s)"
                      + (bleManager && bleManager.allDevices.length !== sortedDeviceModel.count
                         ? (" of " + bleManager.allDevices.length) : "")
                font.pixelSize: 12
                font.weight: Font.DemiBold
                color: AppleTheme.textSecondary
            }

            AppleButton {
                visible: hasActiveQuickFilter
                variant: "ghost"
                implicitHeight: 22
                font.pixelSize: 11
                text: "Reset Filters"
                onClicked: resetAllFilters()
            }

            Item { Layout.fillWidth: true }

            Label {
                visible: bleManager && bleManager.lastStatusMessage !== ""
                text: bleManager ? bleManager.lastStatusMessage : ""
                font.pixelSize: 11
                color: (bleManager && bleManager.lastStatusError) ? AppleTheme.danger : AppleTheme.textSecondary
                elide: Text.ElideRight
                Layout.maximumWidth: 320
            }
        }

        // ── Device Cards List ────────────────────────────────
        ListView {
            id: deviceListView
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: sortedDeviceModel
            spacing: 10
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            delegate: BleDeviceCard {
                width: deviceListView.width - 6
                deviceName: model.name
                address: model.address
                rssi: model.rssi
                lastSeenMs: model.lastSeenMs
                updatedAt: model.updatedAt
                manufacturer: model.manufacturer
                advDataHex: model.advDataHex
                rawAdvHex: model.rawAdvHex
                advType: model.advType
                addressType: model.addressType
                txPower: model.txPower
                isIBeacon: model.isIBeacon
                packetCount: model.packetCount
                servicesSummary: model.servicesSummary
                connectable: model.connectable
                favorite: !!scannerView.favoriteMap[model.address]
                expanded: !!scannerView.expandedMap[model.address]
                adRecords: {
                    var rev = bleManager ? bleManager.detailsRevision : 0
                    var det = (bleManager && bleManager.deviceDetailsMap) ? bleManager.deviceDetailsMap[model.address] : null
                    return det ? (det.adRecords || []) : []
                }
                onToggleExpandClicked: scannerView.toggleExpanded(address)
                onToggleFavoriteClicked: scannerView.toggleFavorite(address)
                onCopyAddressClicked: if (bleManager) bleManager.copyText(address)
                onCopyRawClicked: function(hexStr) { if (bleManager) bleManager.copyText(hexStr) }
                onConnectClicked: scannerView.deviceConnectRequested({
                    name: deviceName, address: address, rssi: rssi,
                    manufacturer: manufacturer, connectable: connectable
                })
            }

            ColumnLayout {
                anchors.centerIn: parent
                visible: deviceListView.count === 0
                spacing: 6
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: (bleManager && bleManager.isScanning)
                          ? "Scanning for peripherals..."
                          : (hasActiveQuickFilter ? "No devices match current filters" : "No Bluetooth LE devices yet")
                    font.family: AppleTheme.fontDisplay
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                    color: AppleTheme.textPrimary
                }
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: hasActiveQuickFilter
                          ? "Try lowering the RSSI threshold or clearing search filters."
                          : "Click Start Scan above to discover nearby BLE devices."
                    font.pixelSize: 12
                    color: AppleTheme.textSecondary
                }
            }
        }
    }
}
