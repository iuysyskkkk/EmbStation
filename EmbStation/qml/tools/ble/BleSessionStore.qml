import QtQuick

Item {
    id: store

    property bool useBackend: typeof bleapp !== "undefined" && bleapp !== null
    property bool isScanning: false
    property string connectState: "Disconnected"
    property string connectDetail: ""
    property int mtu: 23
    property var selectedDevice: ({})
    property var filterCriteria: ({
        nameFilter: "",
        macFilter: "",
        dataFilter: "",
        rssiMin: -100,
        rssiMax: 0,
        connectableOnly: false,
        bondedOnly: false
    })
    property int maxLogEntries: 5000
    property int droppedLogCount: 0
    property bool pendingDeviceRefresh: false
    property bool logScanEvents: false
    property var readbackCache: ({})
    property string selectedNodeUuid: ""
    property string selectedNodeType: ""
    property string selectedNodeTitle: ""
    property string selectedNodeProperties: ""
    property var activeSubscriptions: ({})
    property string dataFormat: "HEX"
    property var writeHistory: []
    property string lastStatusMessage: ""
    property bool lastStatusError: false
    property var allDevices: []
    property var deviceDetailsMap: ({})
    property int detailsRevision: 0

    ListModel { id: filteredDeviceModel }
    ListModel { id: gattTreeModel }
    ListModel { id: sessionLogModel }

    property alias filteredDevices: filteredDeviceModel
    property alias gattNodes: gattTreeModel
    property alias sessionLogs: sessionLogModel

    Timer {
        interval: 250
        repeat: true
        running: store.isScanning
        onTriggered: {
            if (!store.pendingDeviceRefresh) return
            store.pendingDeviceRefresh = false
            store.refreshFilteredDevices()
        }
    }

    Connections {
        target: store.useBackend ? bleapp : null

        function onScanStateChanged(scanning) {
            store.isScanning = scanning
            store.appendLog("Event", "BLE", scanning ? "ScanStart" : "ScanStop", "OK",
                            scanning ? "Scanner started" : "Scanner stopped")
            if (!scanning) store.refreshFilteredDevices()
        }

        function onDeviceDiscovered(deviceInfo) {
            store.upsertDevice(deviceInfo)
            store.pendingDeviceRefresh = true
        }

        function onConnectionStateChanged(address, state, message) {
            store.connectState = state
            store.connectDetail = message
            if (state === "Disconnected") {
                store.selectedNodeType = ""
                store.selectedNodeUuid = ""
                store.selectedNodeTitle = ""
                store.selectedNodeProperties = ""
                store.activeSubscriptions = ({})
            }
            var st = (state === "Error" || state === "Timeout") ? "ERROR"
                   : ((state === "Connecting" || state === "Discovering" || state === "Reconnecting") ? "RUNNING" : "OK")
            store.appendLog("Event", "BLE", "State", st, address + " [" + state + "] " + message)
        }

        function onMtuChanged(nextMtu) { store.mtu = nextMtu }

        function onGattReset() {
            gattTreeModel.clear()
            store.selectedNodeType = ""
            store.selectedNodeUuid = ""
            store.selectedNodeTitle = ""
            store.selectedNodeProperties = ""
            store.readbackCache = ({})
            store.activeSubscriptions = ({})
        }

        function onGattNodeDiscovered(nodeInfo) { store.appendGattNode(nodeInfo) }

        function onNodeValueUpdated(nodeKey, displayUuid, hexValue, asciiValue, timestamp) {
            var nextMap = Object.assign({}, store.readbackCache)
            var entry = { hex: hexValue || "", ascii: asciiValue || "", timestamp: timestamp || "" }
            if (nodeKey && nodeKey !== "") nextMap[nodeKey] = entry
            if (displayUuid && displayUuid !== "") nextMap[displayUuid] = entry
            store.readbackCache = nextMap
        }

        function onSubscriptionChanged(characteristicKey, mode) {
            var nextMap = Object.assign({}, store.activeSubscriptions)
            if (mode && mode !== "") nextMap[characteristicKey] = mode
            else delete nextMap[characteristicKey]
            store.activeSubscriptions = nextMap
        }

        function onErrorOccurred(message) {
            store.lastStatusMessage = message
            store.lastStatusError = true
        }

        function onIoEvent(direction, objectType, operation, status, payload) {
            if (!store.logScanEvents && (operation === "ScanDevice" || operation === "ScanUpdate")) return
            store.appendLog(direction, objectType, operation, status, payload)
        }

        function onExportFinished(ok, path, error) {
            store.lastStatusMessage = ok ? ("Exported: " + path) : ("Export failed: " + error)
            store.lastStatusError = !ok
        }

        function onDeviceBondChanged(address, bonded, protectionLevel) {
            var norm = (address || "").toUpperCase()
            var changed = false
            for (var i = 0; i < store.allDevices.length; ++i) {
                if ((store.allDevices[i].address || "").toUpperCase() === norm) {
                    store.allDevices[i].bonded = !!bonded
                    changed = true
                    break
                }
            }
            if (store.selectedDevice && (store.selectedDevice.address || "").toUpperCase() === norm) {
                store.selectedDevice = Object.assign({}, store.selectedDevice, {
                    bonded: !!bonded,
                    bondProtection: protectionLevel || "None"
                })
            }
            if (changed) store.refreshFilteredDevices()
        }

        function onPairingFinished(address, ok, status, message) {
            store.setNotice(message || (ok ? "Bonded" : "Bond failed"), !ok)
        }
    }

    function setNotice(msg, isErr) {
        lastStatusMessage = msg
        lastStatusError = !!isErr
    }

    function startScan() {
        if (isScanning || !useBackend) return
        allDevices = []
        deviceDetailsMap = ({})
        detailsRevision = 0
        filteredDeviceModel.clear()
        pendingDeviceRefresh = false
        setNotice("Scanning nearby Bluetooth LE devices (Active WinRT AD Sniffer)...", false)
        bleapp.startScan()
    }

    function stopScan() {
        if (!isScanning || !useBackend) return
        pendingDeviceRefresh = false
        bleapp.stopScan()
        setNotice("Scan stopped (" + allDevices.length + " found)", false)
    }

    function toggleScan() { if (isScanning) stopScan(); else startScan() }

    function updateFilter(nextFilter) {
        filterCriteria = {
            nameFilter: nextFilter.nameFilter || "",
            macFilter: nextFilter.macFilter || "",
            dataFilter: nextFilter.dataFilter || "",
            rssiMin: nextFilter.rssiMin,
            rssiMax: nextFilter.rssiMax,
            connectableOnly: !!nextFilter.connectableOnly,
            bondedOnly: !!nextFilter.bondedOnly
        }
        refreshFilteredDevices()
    }

    function compactHexStr(s) {
        return (s || "").replace(/[\s,:\-\|]/g, "").toLowerCase()
    }

    function passesFilter(device) {
        if (device.rssi < 0) {
            if (device.rssi < filterCriteria.rssiMin || device.rssi > filterCriteria.rssiMax) return false
        } else if (filterCriteria.rssiMin > -100) {
            return false
        }
        var kw = filterCriteria.nameFilter.trim().toLowerCase()
        var textOk = kw === ""
                     || device.name.toLowerCase().indexOf(kw) !== -1
                     || device.address.toLowerCase().indexOf(kw) !== -1
                     || (device.manufacturer || "").toLowerCase().indexOf(kw) !== -1
                     || (device.advDataHex || "").toLowerCase().indexOf(kw) !== -1
        var macOk = filterCriteria.macFilter.trim() === ""
                    || device.address.toLowerCase().indexOf(filterCriteria.macFilter.trim().toLowerCase()) !== -1
        var dataKw = compactHexStr(filterCriteria.dataFilter)
        var dataOk = dataKw === ""
                     || compactHexStr(device.advDataHex).indexOf(dataKw) !== -1
                     || compactHexStr(device.rawAdvHex).indexOf(dataKw) !== -1
                     || compactHexStr(device.servicesSummary).indexOf(dataKw) !== -1
        return textOk && macOk && dataOk
               && (!filterCriteria.connectableOnly || device.connectable)
               && (!filterCriteria.bondedOnly || !!device.bonded)
    }

    function refreshFilteredDevices() {
        var desired = []
        var desiredMap = {}
        for (var i = 0; i < allDevices.length; ++i) {
            var d = allDevices[i]
            if (!passesFilter(d)) continue
            desired.push(d)
            desiredMap[d.address] = d
        }
        for (var r = filteredDeviceModel.count - 1; r >= 0; --r) {
            if (!desiredMap[filteredDeviceModel.get(r).address])
                filteredDeviceModel.remove(r)
        }
        var existingIdx = {}
        for (var k = 0; k < filteredDeviceModel.count; ++k)
            existingIdx[filteredDeviceModel.get(k).address] = k
        for (var j = 0; j < desired.length; ++j) {
            var dev = desired[j]
            var rowObj = {
                name: dev.name, address: dev.address,
                bonded: !!dev.bonded,
                rssi: dev.rssi, lastSeenMs: dev.lastSeenMs,
                updatedAt: dev.updatedAt || "", manufacturer: dev.manufacturer || "",
                advDataHex: dev.advDataHex || "", rawAdvHex: dev.rawAdvHex || "",
                advType: dev.advType || "LE Adv", addressType: dev.addressType || "LE",
                txPower: dev.txPower || "", flagsText: dev.flagsText || "",
                isIBeacon: !!dev.isIBeacon, packetCount: dev.packetCount || 1,
                serviceCount: dev.serviceCount || 0, servicesSummary: dev.servicesSummary || "",
                connectable: dev.connectable
            }
            if (existingIdx[dev.address] !== undefined) filteredDeviceModel.set(existingIdx[dev.address], rowObj)
            else filteredDeviceModel.append(rowObj)
        }
        detailsRevision += 1
    }

    function upsertDevice(deviceObj) {
        var next = {
            name: deviceObj.name || "N/A", address: deviceObj.address || "",
            bonded: !!deviceObj.bonded,
            rssi: typeof deviceObj.rssi === "number" ? deviceObj.rssi : -100,
            lastSeenMs: typeof deviceObj.lastSeenMs === "number" ? deviceObj.lastSeenMs : 0,
            updatedAt: deviceObj.updatedAt || "", manufacturer: deviceObj.manufacturer || "",
            advDataHex: deviceObj.advDataHex || "", rawAdvHex: deviceObj.rawAdvHex || "",
            advType: deviceObj.advType || "LE Adv", addressType: deviceObj.addressType || "LE",
            txPower: deviceObj.txPower || "", flagsText: deviceObj.flagsText || "",
            isIBeacon: !!deviceObj.isIBeacon, packetCount: deviceObj.packetCount || 1,
            serviceCount: deviceObj.serviceCount || 0, servicesSummary: deviceObj.servicesSummary || "",
            connectable: deviceObj.connectable === undefined ? true : !!deviceObj.connectable
        }
        if (next.address === "") return

        var incomingRecords = deviceObj.adRecords || []
        if (incomingRecords.length > 0 || !deviceDetailsMap[next.address]) {
            deviceDetailsMap[next.address] = {
                rawAdvHex: next.rawAdvHex,
                adRecords: incomingRecords
            }
        } else if (next.rawAdvHex === "" && deviceDetailsMap[next.address]) {
            next.rawAdvHex = deviceDetailsMap[next.address].rawAdvHex || ""
        }

        for (var i = 0; i < allDevices.length; ++i) {
            if (allDevices[i].address === next.address) {
                if (next.rssi >= 0 && allDevices[i].rssi < 0) next.rssi = allDevices[i].rssi
                if (next.packetCount === 0 && allDevices[i].packetCount > 0) next.packetCount = allDevices[i].packetCount
                if (next.name === "N/A" && allDevices[i].name !== "N/A") next.name = allDevices[i].name
                if (next.manufacturer === "" && allDevices[i].manufacturer !== "") next.manufacturer = allDevices[i].manufacturer
                if (next.advDataHex === "" && allDevices[i].advDataHex !== "") next.advDataHex = allDevices[i].advDataHex
                if (next.rawAdvHex === "" && allDevices[i].rawAdvHex !== "") next.rawAdvHex = allDevices[i].rawAdvHex
                if (next.txPower === "" && allDevices[i].txPower !== "") next.txPower = allDevices[i].txPower
                if (next.servicesSummary === "" && allDevices[i].servicesSummary !== "") {
                    next.servicesSummary = allDevices[i].servicesSummary
                    next.serviceCount = allDevices[i].serviceCount
                }
                allDevices[i] = next
                return
            }
        }
        allDevices.push(next)
    }

    function connectDevice(deviceObj) {
        if (!deviceObj || !deviceObj.address) return
        if (isScanning) stopScan()
        selectedDevice = Object.assign({}, deviceObj)
        pendingDeviceRefresh = false
        connectState = "Connecting"
        mtu = 23
        if (useBackend) bleapp.connectToDevice(selectedDevice.address)
    }

    function reconnectDevice() { if (useBackend) bleapp.reconnectCurrentDevice() }

    function disconnectDevice() {
        if (useBackend) bleapp.disconnectCurrentDevice()
        connectState = "Disconnected"
        activeSubscriptions = ({})
    }

    function pairDevice(address, protectionLevel, autoAcceptJustWorks) {
        if (!useBackend) return
        bleapp.pairDevice(address || "", protectionLevel || "Default",
                          autoAcceptJustWorks === undefined ? true : !!autoAcceptJustWorks)
    }

    function unpairDevice(address) {
        if (!useBackend) return
        bleapp.unpairDevice(address || "")
    }

    function refreshBondStatus(address) {
        if (!useBackend) return
        if (address && address !== "") bleapp.queryPairingStatus(address)
        else bleapp.refreshBondedDevices()
    }

    function selectGattNode(nodeType, uuid, properties, title) {
        selectedNodeType = nodeType
        selectedNodeUuid = uuid
        selectedNodeProperties = properties || ""
        selectedNodeTitle = title || ""
    }

    function readbackEntryFor(uuid) { return uuid ? (readbackCache[uuid] || null) : null }

    function appendGattNode(nodeInfo) {
        if (!nodeInfo) return
        var normalized = {
            level: nodeInfo.level === undefined ? 0 : nodeInfo.level,
            nodeType: nodeInfo.nodeType || "Unknown",
            title: nodeInfo.title || "Unknown",
            uuid: nodeInfo.uuid || "",
            displayUuid: nodeInfo.displayUuid || nodeInfo.uuid || "",
            fullUuid: nodeInfo.fullUuid || nodeInfo.displayUuid || nodeInfo.uuid || "",
            properties: nodeInfo.properties || "",
            parentServiceUuid: nodeInfo.parentServiceUuid || "",
            parentCharacteristicUuid: nodeInfo.parentCharacteristicUuid || "",
            sortHandle: nodeInfo.sortHandle === undefined ? -1 : nodeInfo.sortHandle
        }
        function svcKey(n) { return n.level === 0 ? (n.uuid || "") : (n.parentServiceUuid || "") }
        function lessThan(a, b) {
            var sA = svcKey(a), sB = svcKey(b)
            if (sA !== sB) return sA < sB
            var hA = a.sortHandle === undefined ? -1 : a.sortHandle
            var hB = b.sortHandle === undefined ? -1 : b.sortHandle
            if (hA !== hB) return hA < hB
            if (a.level !== b.level) return a.level < b.level
            return (a.uuid || "") < (b.uuid || "")
        }
        var insertAt = gattTreeModel.count
        for (var i = 0; i < gattTreeModel.count; ++i) {
            if (lessThan(normalized, gattTreeModel.get(i))) { insertAt = i; break }
        }
        gattTreeModel.insert(insertAt, normalized)
    }

    function recordWriteHistory(payload, format) {
        var trimmed = (payload || "").trim()
        if (trimmed === "") return
        var next = [{ label: "[" + format + "] " + trimmed, payload: payload, format: format }]
        for (var i = 0; i < writeHistory.length && next.length < 15; ++i) {
            if (writeHistory[i].payload === payload && writeHistory[i].format === format) continue
            next.push(writeHistory[i])
        }
        writeHistory = next
    }

    function readSelected() { if (selectedNodeUuid !== "" && useBackend) bleapp.readNode(selectedNodeType, selectedNodeUuid) }
    function writeSelected(payload, withResponse) {
        if (selectedNodeUuid === "" || !useBackend) return
        recordWriteHistory(payload, dataFormat)
        bleapp.writeNode(selectedNodeType, selectedNodeUuid, payload, withResponse, dataFormat)
    }
    function subscribeNotify(enableIndicate) { if (selectedNodeUuid !== "" && useBackend) bleapp.subscribeNode(selectedNodeUuid, enableIndicate) }
    function unsubscribe() { if (selectedNodeUuid !== "" && useBackend) bleapp.unsubscribeNode(selectedNodeUuid) }
    function isSubscribed(uuid) { return !!activeSubscriptions[uuid] }
    function subscriptionMode(uuid) { return activeSubscriptions[uuid] || "" }
    function readDescriptor() { if (selectedNodeType === "Descriptor" && useBackend) bleapp.readNode(selectedNodeType, selectedNodeUuid) }
    function writeDescriptor(payload) {
        if (selectedNodeType !== "Descriptor" || !useBackend) return
        recordWriteHistory(payload, dataFormat)
        bleapp.writeNode(selectedNodeType, selectedNodeUuid, payload, true, dataFormat)
    }

    function clearLogs() { sessionLogModel.clear(); droppedLogCount = 0 }

    function appendLog(direction, objectType, operation, status, payload) {
        if (sessionLogModel.count >= maxLogEntries) {
            sessionLogModel.remove(0)
            droppedLogCount += 1
        }
        var d = new Date()
        var ts = ("0" + d.getHours()).slice(-2) + ":" + ("0" + d.getMinutes()).slice(-2) + ":"
               + ("0" + d.getSeconds()).slice(-2) + "." + ("00" + d.getMilliseconds()).slice(-3)
        sessionLogModel.append({ timestamp: ts, direction: direction, objectType: objectType, operation: operation, status: status, payload: payload })
    }

    function exportScanDevices(formatName, targetPath) {
        if (!useBackend) return
        var list = []
        for (var i = 0; i < filteredDeviceModel.count; ++i) {
            var d = filteredDeviceModel.get(i)
            list.push({
                name: d.name, address: d.address, rssi: d.rssi, connectable: d.connectable,
                manufacturer: d.manufacturer || "", lastSeenMs: d.lastSeenMs,
                updatedAt: d.updatedAt || "", servicesSummary: d.servicesSummary || ""
            })
        }
        bleapp.exportScanDevicesAsync(formatName, list, targetPath || "")
    }

    function exportLogs(formatName, targetPath) {
        if (!useBackend) return
        var list = []
        for (var i = 0; i < sessionLogModel.count; ++i) {
            var item = sessionLogModel.get(i)
            list.push({
                timestamp: item.timestamp, direction: item.direction, objectType: item.objectType,
                operation: item.operation, status: item.status, payload: item.payload
            })
        }
        bleapp.exportSessionLogsAsync(formatName, list, targetPath || "")
    }

    function copyText(text) {
        if (useBackend) {
            bleapp.copyToClipboard(text)
            setNotice("Copied to clipboard", false)
        }
    }
}
