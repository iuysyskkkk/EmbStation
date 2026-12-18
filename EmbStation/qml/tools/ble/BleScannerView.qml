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

    readonly property bool hasActiveQuickFilter: localFilter.nameFilter !== ""
                                                 || localFilter.dataFilter !== ""
                                                 || localFilter.macFilter !== ""
                                                 || localFilter.rssiMin > -100
                                                 || localFilter.rssiMax < 0
                                                 || localFilter.connectableOnly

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
        anchors.margins: 16
        spacing: 12

        // ── 2-Row Quick Filter & Control Card (Name + Data + RSSI) ──
        AppleCard {
            Layout.fillWidth: true
            implicitHeight: controlCol.implicitHeight + 24

            ColumnLayout {
                id: controlCol
                anchors.fill: parent
                anchors.margins: 12
                spacing: 10

                // Row 1: Scan + Name/MAC Search + Raw Data Filter + Sort + Export
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    AppleButton {
                        variant: (bleManager && bleManager.isScanning) ? "danger" : "primary"
                        text: (bleManager && bleManager.isScanning) ? "Stop Scan" : "Start Scan"
                        Layout.preferredWidth: 102
                        onClicked: bleManager.toggleScan()
                    }

                    BusyIndicator {
                        running: bleManager && bleManager.isScanning
                        visible: running
                        Layout.preferredWidth: 20
                        Layout.preferredHeight: 20
                    }

                    AppleTextField {
                        id: quickSearchField
                        Layout.fillWidth: true
                        Layout.preferredWidth: 220
                        placeholderText: "Name, MAC, or vendor..."
                        text: localFilter.nameFilter
                        onTextChanged: {
                            localFilter = Object.assign({}, localFilter, { nameFilter: text })
                            applyFilter()
                        }
                    }

                    AppleTextField {
                        id: quickDataField
                        Layout.preferredWidth: 190
                        placeholderText: "Adv Data / UUID (HEX)..."
                        text: localFilter.dataFilter
                        onTextChanged: {
                            localFilter = Object.assign({}, localFilter, { dataFilter: text })
                            applyFilter()
                        }
                    }

                    AppleComboBox {
                        Layout.preferredWidth: 118
                        model: ["RSSI Strongest", "Name A–Z", "Interval"]
                        onActivated: {
                            if (currentIndex === 0) sortMode = "RSSI_DESC"
                            else if (currentIndex === 1) sortMode = "NAME_ASC"
                            else sortMode = "LAST_SEEN_ASC"
                        }
                    }

                    AppleButton {
                        id: scanExpBtn
                        text: "Export ▾"
                        enabled: sortedDeviceModel.count > 0
                        onClicked: scanExpMenu.open()
                        Menu {
                            id: scanExpMenu
                            y: scanExpBtn.height + 4
                            MenuItem { text: "Export CSV..."; onTriggered: triggerExport("CSV") }
                            MenuItem { text: "Export JSON..."; onTriggered: triggerExport("JSON") }
                        }
                    }
                }

                // Row 2: Inline RSSI Signal Strength Slider + Connectable + Reset
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    Label {
                        text: "RSSI ≥"
                        font.family: AppleTheme.fontSans
                        font.pixelSize: 12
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
                        Layout.preferredWidth: 74
                    }

                    Rectangle { width: 1; height: 18; color: AppleTheme.hairline }

                    AppleCheckBox {
                        text: "Connectable only"
                        checked: localFilter.connectableOnly
                        onToggled: {
                            localFilter = Object.assign({}, localFilter, { connectableOnly: checked })
                            applyFilter()
                        }
                    }

                    AppleButton {
                        visible: hasActiveQuickFilter
                        variant: "ghost"
                        implicitHeight: 26
                        text: "Reset"
                        onClicked: resetAllFilters()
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
