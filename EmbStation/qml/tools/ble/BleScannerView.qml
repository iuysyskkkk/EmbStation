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
    property int activeTab: 0   // 0 = Scanner, 1 = Bonded (mirrors nRF Connect tabs)
    property string bondedSearchText: ""
    property string confirmUnbondAddress: ""
    property var expandedMap: ({})
    property var favoriteMap: ({})
    ListModel { id: sortedDeviceModel }

    readonly property int bondedTotalCount: (typeof bleapp !== "undefined" && bleapp && bleapp.bondedDevices)
                                            ? bleapp.bondedDevices.length : 0

    readonly property var filteredBondedDevices: {
        if (activeTab !== 1)
            return []
        var _rev = bleManager ? bleManager.detailsRevision : 0
        var list = (typeof bleapp !== "undefined" && bleapp && bleapp.bondedDevices) ? bleapp.bondedDevices : []
        var kw = bondedSearchText.trim().toLowerCase()
        var scanLookup = {}
        if (bleManager && bleManager.allDevices) {
            for (var s = 0; s < bleManager.allDevices.length; ++s) {
                var sd = bleManager.allDevices[s]
                scanLookup[(sd.address || "").toUpperCase()] = sd
            }
        }
        var out = []
        for (var i = 0; i < list.length; ++i) {
            var d = list[i]
            var name = d.name || "N/A"
            var addr = (d.address || "").toUpperCase()
            if (kw !== "" && name.toLowerCase().indexOf(kw) === -1 && addr.toLowerCase().indexOf(kw) === -1)
                continue
            var live = scanLookup[addr]
            out.push({
                name: name,
                address: addr,
                protectionLevel: d.protectionLevel || "Default",
                liveRssi: (live && live.rssi < 0) ? live.rssi : 0,
                inRange: !!(live && live.rssi < 0)
            })
        }
        return out
    }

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
                                              || localFilter.bondedOnly

    readonly property bool hasActiveQuickFilter: localFilter.nameFilter !== ""
                                                 || localFilter.rssiMin > -100
                                                 || localFilter.rssiMax < 0
                                                 || hasAdvancedFilter

    readonly property string compactFilterLabel: {
        var parts = []
        if (localFilter.dataFilter !== "") parts.push("HEX")
        if (localFilter.connectableOnly) parts.push(qsTr("Conn"))
        if (localFilter.bondedOnly) parts.push(qsTr("Bonded"))
        return parts.length > 0 ? (qsTr("Filter") + " · " + parts.join(" ") + " ▾") : qsTr("Filter ▾")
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
                bonded: !!item.bonded,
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

                // nRF Connect-style Scanner | Bonded Tab Switcher
                AppleSegmentedControl {
                    id: bleMainTabs
                    visible: typeof bleapp !== "undefined" && bleapp && bleapp.pairingSupported
                    model: [qsTr("Scanner"), qsTr("Bonded") + " (" + scannerView.bondedTotalCount + ")"]
                    currentIndex: scannerView.activeTab
                    onSelected: function(idx) {
                        scannerView.activeTab = idx
                        scannerView.confirmUnbondAddress = ""
                        if (idx === 1 && bleManager)
                            bleManager.refreshBondStatus("")
                    }
                }

                Rectangle {
                    visible: bleMainTabs.visible
                    width: 1
                    Layout.preferredHeight: 18
                    color: AppleTheme.hairline
                }

                // ── Shared Scan Control (works in both Scanner & Bonded tabs to check live RSSI/In-Range) ──
                AppleButton {
                    variant: (bleManager && bleManager.isScanning) ? "danger" : "primary"
                    text: (bleManager && bleManager.isScanning) ? qsTr("Stop Scan") : qsTr("Start Scan")
                    Layout.preferredWidth: 94
                    ToolTip.visible: hovered
                    ToolTip.text: scannerView.activeTab === 1
                                  ? qsTr("Scan BLE advertisements to check which bonded devices are online & update live RSSI")
                                  : qsTr("Start / Stop active WinRT BLE scanning")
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
                    visible: scannerView.activeTab === 0
                    Layout.fillWidth: true
                    Layout.minimumWidth: 120
                    placeholderText: qsTr("Name, MAC, or vendor...")
                    text: localFilter.nameFilter
                    onTextChanged: {
                        localFilter = Object.assign({}, localFilter, { nameFilter: text })
                        applyFilter()
                    }
                }

                // Inline Always-Visible RSSI Quick Slider (high-frequency live filtering!)
                RowLayout {
                    visible: scannerView.activeTab === 0
                    spacing: 5
                    Layout.preferredWidth: 224
                    Layout.minimumWidth: 170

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

                // Secondary Filter Popover (Adv Data / UUID HEX + Connectable / Bonded only)
                AppleButton {
                    id: bleFilterBtn
                    visible: scannerView.activeTab === 0
                    variant: hasAdvancedFilter ? "tinted" : "secondary"
                    implicitHeight: AppleTheme.controlHeight
                    font.pixelSize: 11
                    text: scannerView.compactFilterLabel
                    ToolTip.visible: hovered && !bleFilterPopup.visible
                    ToolTip.text: qsTr("Raw Adv Data / UUID HEX filter & connectable/bonded toggles")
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
                                    text: qsTr("More Filters")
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
                                    text: qsTr("Reset All")
                                    onClicked: resetAllFilters()
                                }
                            }

                            // Raw Adv Data / UUID HEX Filter
                            AppleTextField {
                                id: quickDataField
                                Layout.fillWidth: true
                                font.family: AppleTheme.fontMono
                                placeholderText: qsTr("Adv Data / UUID (HEX), e.g. FFFF or 180D...")
                                text: localFilter.dataFilter
                                onTextChanged: {
                                    localFilter = Object.assign({}, localFilter, { dataFilter: text })
                                    applyFilter()
                                }
                            }

                            AppleCheckBox {
                                text: qsTr("Connectable devices only")
                                checked: localFilter.connectableOnly
                                onToggled: {
                                    localFilter = Object.assign({}, localFilter, { connectableOnly: checked })
                                    applyFilter()
                                }
                            }

                            AppleCheckBox {
                                text: qsTr("Bonded devices only")
                                checked: localFilter.bondedOnly
                                onToggled: {
                                    localFilter = Object.assign({}, localFilter, { bondedOnly: checked })
                                    applyFilter()
                                }
                            }
                        }
                    }
                }

                Label {
                    visible: scannerView.activeTab === 0
                    text: qsTr("Sort")
                    font.pixelSize: 11
                    color: AppleTheme.textSecondary
                }

                AppleComboBox {
                    visible: scannerView.activeTab === 0
                    Layout.preferredWidth: 128
                    model: [qsTr("RSSI Strongest"), qsTr("Name A–Z"), qsTr("Interval")]
                    ToolTip.visible: hovered && !popup.visible
                    ToolTip.text: qsTr("Sort scanned BLE devices")
                    onActivated: {
                        if (currentIndex === 0) sortMode = "RSSI_DESC"
                        else if (currentIndex === 1) sortMode = "NAME_ASC"
                        else sortMode = "LAST_SEEN_ASC"
                    }
                }

                AppleButton {
                    id: scanExpBtn
                    visible: scannerView.activeTab === 0
                    variant: "secondary"
                    implicitHeight: AppleTheme.controlHeight
                    font.pixelSize: 11
                    text: qsTr("Export ▾")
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
                                    { label: qsTr("Export CSV…"), fmt: "CSV" },
                                    { label: qsTr("Export JSON…"), fmt: "JSON" }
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

                // ── Tab 1: Bonded Devices Controls ───────────
                AppleTextField {
                    visible: scannerView.activeTab === 1
                    Layout.fillWidth: true
                    placeholderText: qsTr("Filter bonded devices by name or MAC address...")
                    text: scannerView.bondedSearchText
                    onTextChanged: scannerView.bondedSearchText = text
                }

                AppleButton {
                    visible: scannerView.activeTab === 1
                    variant: "secondary"
                    text: qsTr("Refresh Bonds")
                    enabled: !(typeof bleapp !== "undefined" && bleapp && bleapp.pairingBusy)
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Reload paired/bonded BLE devices stored in Windows OS")
                    onClicked: {
                        scannerView.confirmUnbondAddress = ""
                        if (bleManager) bleManager.refreshBondStatus("")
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
                text: scannerView.activeTab === 0
                      ? (sortedDeviceModel.count + " " + qsTr("device(s)")
                         + (bleManager && bleManager.allDevices.length !== sortedDeviceModel.count
                            ? (" / " + bleManager.allDevices.length) : ""))
                      : (scannerView.filteredBondedDevices.length + " " + qsTr("bonded device(s)")
                         + (scannerView.bondedTotalCount !== scannerView.filteredBondedDevices.length
                            ? (" / " + scannerView.bondedTotalCount) : ""))
                font.pixelSize: 12
                font.weight: Font.DemiBold
                color: AppleTheme.textSecondary
            }

            AppleButton {
                visible: scannerView.activeTab === 0 && hasActiveQuickFilter
                variant: "ghost"
                implicitHeight: 22
                font.pixelSize: 11
                text: qsTr("Reset Filters")
                onClicked: resetAllFilters()
            }

            AppleButton {
                visible: scannerView.activeTab === 1 && scannerView.bondedSearchText !== ""
                variant: "ghost"
                implicitHeight: 22
                font.pixelSize: 11
                text: qsTr("Clear Search")
                onClicked: scannerView.bondedSearchText = ""
            }

            Item { Layout.fillWidth: true }

            Label {
                visible: bleManager && bleManager.lastStatusMessage !== ""
                text: bleManager ? bleManager.lastStatusMessage : ""
                font.pixelSize: 11
                color: (bleManager && bleManager.lastStatusError) ? AppleTheme.danger : AppleTheme.textSecondary
                elide: Text.ElideRight
                Layout.maximumWidth: 360
            }
        }

        // ── Tab 0: Scanner Device Cards List ─────────────────
        ListView {
            id: deviceListView
            visible: scannerView.activeTab === 0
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
                bonded: !!model.bonded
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
                onBondClicked: function(level) { if (bleManager) bleManager.pairDevice(address, level, true) }
                onUnbondClicked: if (bleManager) bleManager.unpairDevice(address)
                onConnectClicked: scannerView.deviceConnectRequested({
                    name: deviceName, address: address, rssi: rssi,
                    manufacturer: manufacturer, connectable: connectable, bonded: bonded
                })
            }

            ColumnLayout {
                anchors.centerIn: parent
                visible: deviceListView.count === 0
                spacing: 6
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: (bleManager && bleManager.isScanning)
                          ? qsTr("Scanning for peripherals...")
                          : (hasActiveQuickFilter ? qsTr("No devices match current filters") : qsTr("No Bluetooth LE devices yet"))
                    font.family: AppleTheme.fontDisplay
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                    color: AppleTheme.textPrimary
                }
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: hasActiveQuickFilter
                          ? qsTr("Try lowering the RSSI threshold or clearing search filters.")
                          : qsTr("Click Start Scan above to discover nearby BLE devices.")
                    font.pixelSize: 12
                    color: AppleTheme.textSecondary
                }
            }
        }

        // ── Tab 1: Bonded BLE Devices Manager (nRF Connect Style) ──
        ListView {
            id: bondedListView
            visible: scannerView.activeTab === 1
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: scannerView.filteredBondedDevices
            spacing: 8
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            delegate: AppleCard {
                readonly property var dev: modelData
                readonly property bool isConfirmingDelete: scannerView.confirmUnbondAddress === dev.address
                readonly property bool isPairingBusy: typeof bleapp !== "undefined" && bleapp && bleapp.pairingBusy

                width: bondedListView.width - 6
                implicitHeight: 68

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    spacing: 12

                    // Bonded Badge Pod
                    Rectangle {
                        Layout.preferredWidth: 44
                        Layout.preferredHeight: 44
                        radius: 11
                        color: AppleTheme.successTint
                        border.width: 1
                        border.color: AppleTheme.hairline

                        ColumnLayout {
                            anchors.centerIn: parent
                            spacing: 1
                            Label {
                                Layout.alignment: Qt.AlignHCenter
                                text: "BLE"
                                font.family: AppleTheme.fontMono
                                font.pixelSize: 10
                                font.bold: true
                                color: AppleTheme.success
                            }
                            Label {
                                Layout.alignment: Qt.AlignHCenter
                                text: "BOND"
                                font.family: AppleTheme.fontMono
                                font.pixelSize: 8
                                font.bold: true
                                color: AppleTheme.success
                            }
                        }
                    }

                    // Device Name, Security Badges & MAC
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            Label {
                                readonly property bool isUnnamed: dev.name === "" || dev.name === "N/A"
                                text: isUnnamed ? qsTr("Unnamed BLE Device") : dev.name
                                font.family: AppleTheme.fontDisplay
                                font.pixelSize: 14
                                font.weight: Font.DemiBold
                                color: isUnnamed ? AppleTheme.textSecondary : AppleTheme.textPrimary
                                elide: Text.ElideRight
                            }

                            AppleBadge {
                                tone: "success"
                                text: qsTr("Bonded")
                                implicitHeight: 19
                            }

                            AppleBadge {
                                visible: dev.protectionLevel && dev.protectionLevel !== "None" && dev.protectionLevel !== "Default"
                                tone: dev.protectionLevel === "Encryption + MITM" ? "accent" : "neutral"
                                text: dev.protectionLevel
                                implicitHeight: 19
                            }

                            AppleBadge {
                                visible: !!dev.inRange
                                tone: "neutral"
                                text: qsTr("In Range") + " · " + dev.liveRssi + " dBm"
                                implicitHeight: 19
                            }

                            Item { Layout.fillWidth: true }
                        }

                        RowLayout {
                            spacing: 6
                            Label {
                                text: dev.address
                                font.family: AppleTheme.fontMono
                                font.pixelSize: 11
                                color: AppleTheme.textSecondary
                            }
                            AppleButton {
                                variant: "ghost"
                                implicitHeight: 20
                                font.pixelSize: 10
                                text: qsTr("Copy")
                                onClicked: if (bleManager) bleManager.copyText(dev.address)
                            }
                        }
                    }

                    // Actions: Connect + 2-step safe Delete Bond
                    RowLayout {
                        spacing: 6

                        AppleButton {
                            visible: !isConfirmingDelete
                            variant: "primary"
                            text: qsTr("Connect")
                            enabled: !isPairingBusy
                            onClicked: scannerView.deviceConnectRequested({
                                name: dev.name,
                                address: dev.address,
                                rssi: dev.liveRssi || 0,
                                manufacturer: "",
                                connectable: true,
                                bonded: true
                            })
                        }

                        AppleButton {
                            visible: !isConfirmingDelete
                            variant: "secondary"
                            text: qsTr("Delete Bond")
                            enabled: !isPairingBusy
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Unpair and remove LTK bond keys from Windows")
                            onClicked: scannerView.confirmUnbondAddress = dev.address
                        }

                        AppleButton {
                            visible: isConfirmingDelete
                            variant: "danger"
                            text: qsTr("Confirm Delete")
                            enabled: !isPairingBusy
                            onClicked: {
                                scannerView.confirmUnbondAddress = ""
                                if (bleManager) bleManager.unpairDevice(dev.address)
                            }
                        }

                        AppleButton {
                            visible: isConfirmingDelete
                            variant: "secondary"
                            text: qsTr("Cancel")
                            onClicked: scannerView.confirmUnbondAddress = ""
                        }
                    }
                }
            }

            ColumnLayout {
                anchors.centerIn: parent
                visible: bondedListView.count === 0
                spacing: 6
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: scannerView.bondedSearchText !== ""
                          ? qsTr("No bonded devices match your search")
                          : qsTr("No bonded BLE devices in Windows")
                    font.family: AppleTheme.fontDisplay
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                    color: AppleTheme.textPrimary
                }
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: scannerView.bondedSearchText !== ""
                          ? qsTr("Try clearing the search box above.")
                          : qsTr("Switch to Scanner to bond with a BLE peripheral, or click Refresh.")
                    font.pixelSize: 12
                    color: AppleTheme.textSecondary
                }
            }
        }
    }
}
