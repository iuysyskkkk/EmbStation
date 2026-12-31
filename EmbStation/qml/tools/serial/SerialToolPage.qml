import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore
import AppleTheme 1.0
import "qrc:/components"

Page {
    id: serialPage

    readonly property bool connected: typeof serialapp !== "undefined" && serialapp && serialapp.connected
    readonly property bool waitingReconnect: typeof serialapp !== "undefined" && serialapp && serialapp.waitingReconnect
    readonly property var logModel: typeof serialapp !== "undefined" && serialapp ? serialapp.logModel : null
    readonly property bool isRttMode: typeof serialapp !== "undefined" && serialapp && serialapp.transportMode === "J-Link RTT"

    property bool periodicSending: false
    property bool autoScrollLog: true
    property bool programmaticScroll: false
    property real lastLogContentY: 0
    property bool quickToolsVisible: false
    property int editQuickIndex: -1
    property string quickGroupFilter: "All"
    property string quickSearchText: ""
    property string actionMessage: ""
    property bool actionIsError: false
    property string selectedLogText: ""
    property int multiSelAnchor: -1
    property int multiSelEnd: -1
    property bool multiSelActive: false
    property int selClearTick: 0
    readonly property int multiSelMin: (multiSelActive && multiSelAnchor >= 0 && multiSelEnd >= 0)
                                       ? Math.min(multiSelAnchor, multiSelEnd) : -1
    readonly property int multiSelMax: (multiSelActive && multiSelAnchor >= 0 && multiSelEnd >= 0)
                                       ? Math.max(multiSelAnchor, multiSelEnd) : -1
    readonly property int multiSelCount: (multiSelActive && multiSelMin >= 0)
                                         ? (multiSelMax - multiSelMin + 1) : 0

    function clearMultiSelection() {
        multiSelActive = false
        multiSelAnchor = -1
        multiSelEnd = -1
        selClearTick += 1
    }

    function copyMultiSelection() {
        if (!multiSelActive || multiSelMin < 0 || !logModel || !serialapp)
            return false
        var text = logModel.copyRangeText(multiSelMin, multiSelMax, false)
        var count = multiSelCount
        clearMultiSelection()
        if (text && text.length > 0) {
            serialapp.copyToClipboard(text)
            setToast("Copied " + count + (count === 1 ? " line" : " lines"), false)
            return true
        }
        return false
    }
    property var sendHistory: []
    property int historyIndex: -1
    property string historyDraft: ""
    property bool historyDraftHex: false
    property string sessionTypeFilter: "All"
    property string editingSessionId: ""

    readonly property bool hexValid: !txHexMode.checked || !serialapp || serialapp.validateHex(sendArea.text)
    readonly property int previewBytes: serialapp
                                        ? serialapp.previewByteCount(sendArea.text, txHexMode.checked,
                                                                     newlineCombo.currentText, checksumCombo.currentText)
                                        : 0
    readonly property string previewChecksum: serialapp
                                              ? serialapp.previewChecksumHex(sendArea.text, txHexMode.checked,
                                                                             newlineCombo.currentText, checksumCombo.currentText)
                                              : ""

    readonly property var filteredSavedSessions: {
        if (!serialapp || !serialapp.savedSessions) return []
        var list = serialapp.savedSessions
        if (sessionTypeFilter === "All") return list
        var out = []
        for (var i = 0; i < list.length; ++i) {
            if (list[i].type === sessionTypeFilter)
                out.push(list[i])
        }
        return out
    }

    Shortcut {
        sequence: "Ctrl+F"
        enabled: serialPage.visible
        onActivated: {
            searchField.forceActiveFocus()
            searchField.selectAll()
        }
    }

    Shortcut {
        sequence: StandardKey.Copy
        enabled: serialPage.visible && serialPage.multiSelActive
                 && !searchField.activeFocus && !sendArea.activeFocus
        onActivated: serialPage.copyMultiSelection()
    }

    Shortcut {
        sequence: "Escape"
        enabled: serialPage.visible && serialPage.multiSelActive
        onActivated: serialPage.clearMultiSelection()
    }

    Settings {
        id: serialUiSettings
        category: "SerialTools"
        property string quickSendJson: ""
        property string sendHistoryJson: ""
        property string lastPort: ""
        property string lastBaud: "115200"
        property int lastDataBitsIdx: 0
        property int lastStopBitsIdx: 0
        property int lastParityIdx: 0
        property int lastFlowIdx: 0
        property bool lastTxHex: false
        property int lastNewlineIdx: 3
        property int lastChecksumIdx: 0
        property string lastRxViewMode: "ASCII"
        property bool lastShowTimestamp: true
        property bool lastScrollOnSend: true
        property int lastLoopMs: 200
        property bool lastDtr: true
        property bool lastRts: false
        property string lastTransportMode: "Serial"
        property string lastRttDevice: "STM32F407VG"
        property int lastRttIfaceIdx: 0
        property string lastRttSpeed: "4000"
        property int lastRttUpCh: 0
        property int lastRttDownCh: 0
        property string lastRttAddr: ""
    }

    ListModel {
        id: quickSendModel
        ListElement { groupName: "AT"; title: "AT Ping"; payload: "AT"; asHex: false; hitCount: 0 }
        ListElement { groupName: "AT"; title: "Version"; payload: "AT+VER?"; asHex: false; hitCount: 0 }
        ListElement { groupName: "Modbus"; title: "Read Regs"; payload: "01 03 00 00 00 02"; asHex: true; hitCount: 0 }
    }

    Timer {
        id: periodicTimer
        interval: Math.max(20, Number(intervalField.text) || 200)
        repeat: true
        running: periodicSending && connected
        onTriggered: sendCurrentPayload(false)
    }

    onConnectedChanged: {
        if (!connected && periodicSending) {
            periodicSending = false
            periodicTimer.stop()
        }
    }

    function setToast(msg, isErr) {
        actionMessage = msg
        actionIsError = !!isErr
    }

    function currentPortName() {
        if (!serialapp || serialapp.availablePorts.length === 0) return ""
        if (portCombo.currentIndex < 0 || portCombo.currentIndex >= serialapp.availablePorts.length)
            return serialapp.portNameAt(0)
        return serialapp.portNameAt(portCombo.currentIndex)
    }

    function restoreSelectedPort() {
        if (!serialapp || serialapp.availablePorts.length === 0) return
        if (serialUiSettings.lastPort !== "") {
            var idx = serialapp.indexOfPort(serialUiSettings.lastPort)
            if (idx >= 0) {
                portCombo.currentIndex = idx
                return
            }
        }
        if (portCombo.currentIndex < 0)
            portCombo.currentIndex = 0
    }

    function loadSendHistory() {
        if (!serialUiSettings.sendHistoryJson || serialUiSettings.sendHistoryJson.trim() === "") return
        try {
            var arr = JSON.parse(serialUiSettings.sendHistoryJson)
            if (!arr || typeof arr.length !== "number") return
            var out = []
            for (var i = 0; i < arr.length && out.length < 50; ++i) {
                var it = arr[i]
                if (!it || typeof it.text !== "string" || it.text.trim() === "") continue
                out.push({ text: it.text, asHex: !!it.asHex })
            }
            sendHistory = out
        } catch (e) {}
    }

    function saveSendHistory() {
        try {
            serialUiSettings.sendHistoryJson = JSON.stringify(sendHistory)
        } catch (e) {}
    }

    function recordSendHistory(text, asHex) {
        var trimmed = (text || "").trim()
        if (trimmed === "") return
        var next = [{ text: text, asHex: !!asHex }]
        for (var i = 0; i < sendHistory.length && next.length < 50; ++i) {
            if (sendHistory[i].text === text && !!sendHistory[i].asHex === !!asHex) continue
            next.push(sendHistory[i])
        }
        sendHistory = next
        historyIndex = -1
        historyDraft = ""
        saveSendHistory()
    }

    function navigateSendHistory(step) {
        if (sendHistory.length === 0) return
        if (step > 0) {
            // Up arrow: move to older entry
            if (historyIndex === -1) {
                historyDraft = sendArea.text
                historyDraftHex = txHexMode.checked
                historyIndex = 0
            } else if (historyIndex < sendHistory.length - 1) {
                historyIndex += 1
            } else {
                return
            }
            var older = sendHistory[historyIndex]
            sendArea.text = older.text
            txHexMode.checked = !!older.asHex
            sendArea.cursorPosition = sendArea.text.length
        } else if (step < 0) {
            // Down arrow: move to newer entry or restore draft
            if (historyIndex === -1) return
            if (historyIndex > 0) {
                historyIndex -= 1
                var newer = sendHistory[historyIndex]
                sendArea.text = newer.text
                txHexMode.checked = !!newer.asHex
            } else {
                historyIndex = -1
                sendArea.text = historyDraft
                txHexMode.checked = historyDraftHex
            }
            sendArea.cursorPosition = sendArea.text.length
        }
    }

    function jumpToLatestOnSend() {
        if (!serialUiSettings.lastScrollOnSend) return
        autoScrollLog = true
        Qt.callLater(function() { scrollToBottom(true) })
    }

    function sendCurrentPayload(addToHistory, clearAfter) {
        if (!serialapp || !connected) return
        if (!hexValid) {
            setToast("Invalid HEX payload", true)
            return
        }
        var payloadText = sendArea.text
        var asHex = txHexMode.checked
        var ok = serialapp.sendText(payloadText, asHex,
                                    newlineCombo.currentText, checksumCombo.currentText)
        if (ok) {
            jumpToLatestOnSend()
            if (addToHistory !== false && payloadText.trim() !== "")
                recordSendHistory(payloadText, asHex)
            if (clearAfter) {
                sendArea.text = ""
                historyIndex = -1
            }
            setToast("", false)
        } else {
            setToast(serialapp.lastError || "Send failed", true)
        }
    }

    property int quickSendVersion: 0

    function quickGroups(ver) {
        var _unused = ver
        var seen = { "All": true }
        var out = ["All"]
        for (var i = 0; i < quickSendModel.count; ++i) {
            var g = (quickSendModel.get(i).groupName || "General").trim()
            if (g === "") g = "General"
            if (!seen[g]) { seen[g] = true; out.push(g) }
        }
        return out
    }

    function quickItemVisible(groupName, title, payload) {
        var g = (groupName || "General").trim()
        if (quickGroupFilter !== "All" && g !== quickGroupFilter) return false
        var kw = quickSearchText.trim().toLowerCase()
        if (kw === "") return true
        return (title || "").toLowerCase().indexOf(kw) !== -1
               || (payload || "").toLowerCase().indexOf(kw) !== -1
               || g.toLowerCase().indexOf(kw) !== -1
    }

    function loadQuickSends() {
        if (!serialUiSettings.quickSendJson || serialUiSettings.quickSendJson.trim() === "") return
        try {
            var data = JSON.parse(serialUiSettings.quickSendJson)
            if (!data || typeof data.length !== "number") return
            quickSendModel.clear()
            for (var i = 0; i < data.length; ++i) {
                var item = data[i] || {}
                quickSendModel.append({
                    groupName: item.groupName || "General",
                    title: item.title || "Cmd",
                    payload: item.payload || "",
                    asHex: typeof item.asHex === "boolean" ? item.asHex : false,
                    hitCount: typeof item.hitCount === "number" ? item.hitCount : 0
                })
            }
        } catch (e) {}
    }

    function saveQuickSends() {
        var out = []
        for (var i = 0; i < quickSendModel.count; ++i) {
            var item = quickSendModel.get(i)
            out.push({
                groupName: item.groupName || "General",
                title: item.title,
                payload: item.payload,
                asHex: !!item.asHex,
                hitCount: item.hitCount || 0
            })
        }
        serialUiSettings.quickSendJson = JSON.stringify(out)
        quickSendVersion += 1
    }

    function quickSendJsonText() {
        var out = []
        for (var i = 0; i < quickSendModel.count; ++i) {
            var item = quickSendModel.get(i)
            out.push({
                groupName: item.groupName || "General",
                title: item.title,
                payload: item.payload,
                asHex: !!item.asHex,
                hitCount: item.hitCount || 0
            })
        }
        return JSON.stringify(out)
    }

    function applyQuickSendJsonText(jsonText) {
        if (!jsonText || jsonText.trim() === "") return false
        try {
            var data = JSON.parse(jsonText)
            if (!data || typeof data.length !== "number") return false
            quickSendModel.clear()
            for (var i = 0; i < data.length; ++i) {
                var item = data[i] || {}
                quickSendModel.append({
                    groupName: item.groupName || "General",
                    title: item.title || "Cmd",
                    payload: item.payload || "",
                    asHex: typeof item.asHex === "boolean" ? item.asHex : false,
                    hitCount: typeof item.hitCount === "number" ? item.hitCount : 0
                })
            }
            saveQuickSends()
            editQuickIndex = -1
            quickGroupField.text = ""
            quickTitle.text = ""
            quickPayload.text = ""
            return true
        } catch (e) { return false }
    }

    function beginEditQuickItem(index) {
        if (index < 0 || index >= quickSendModel.count) return
        var item = quickSendModel.get(index)
        quickGroupField.text = item.groupName || "General"
        quickTitle.text = item.title
        quickPayload.text = item.payload
        quickHexCheck.checked = !!item.asHex
        editQuickIndex = index
    }

    function applyQuickInput() {
        if (quickPayload.text.trim() === "") return
        var gVal = quickGroupField.text.trim() === "" ? "General" : quickGroupField.text.trim()
        var tVal = quickTitle.text.trim() === "" ? "Cmd" : quickTitle.text.trim()
        if (editQuickIndex >= 0 && editQuickIndex < quickSendModel.count) {
            var oldItem = quickSendModel.get(editQuickIndex)
            quickSendModel.set(editQuickIndex, {
                groupName: gVal, title: tVal, payload: quickPayload.text,
                asHex: quickHexCheck.checked, hitCount: oldItem.hitCount || 0
            })
        } else {
            quickSendModel.append({
                groupName: gVal, title: tVal, payload: quickPayload.text,
                asHex: quickHexCheck.checked, hitCount: 0
            })
        }
        saveQuickSends()
        quickTitle.text = ""
        quickPayload.text = ""
        editQuickIndex = -1
    }

    function moveQuickItem(fromIndex, toIndex) {
        if (fromIndex < 0 || fromIndex >= quickSendModel.count) return
        if (toIndex < 0 || toIndex >= quickSendModel.count || fromIndex === toIndex) return
        quickSendModel.move(fromIndex, toIndex, 1)
        saveQuickSends()
    }

    function sendQuickItem(index) {
        if (!serialapp || !connected || index < 0 || index >= quickSendModel.count) return
        var item = quickSendModel.get(index)
        var ok = serialapp.sendText(item.payload, !!item.asHex,
                                    newlineCombo.currentText, checksumCombo.currentText)
        if (ok) {
            jumpToLatestOnSend()
            quickSendModel.setProperty(index, "hitCount", (item.hitCount || 0) + 1)
            saveQuickSends()
            setToast("Sent " + item.title, false)
        } else {
            setToast(serialapp.lastError || "Send failed", true)
        }
    }

    function currentSerialContextTag() {
        var port = connected ? serialapp.activePort : currentPortName()
        var baud = connected ? String(serialapp.activeBaudRate) : (baudCombo.editText || baudCombo.currentText || "")
        if (port !== "" && baud !== "") return port + "_" + baud
        return port
    }

    function triggerDirectExport() {
        if (!exportService || !serialapp) return
        var fmt = exportService.defaultFormat || "TXT"
        var suggested = exportService.buildSuggestedFileName("", currentSerialContextTag(), fmt)
        var target = exportService.pickSaveFile("Export Serial Log", suggested, fmt)
        if (target === "") return
        var finalFmt = exportService.detectFormatFromPath(target, fmt)
        serialapp.exportLogAsync(finalFmt, target)
    }

    function triggerCaptureStart() {
        if (!exportService || !serialapp) return
        var suggested = exportService.buildSuggestedFileName("capture", currentSerialContextTag(), "LOG")
        var target = exportService.pickSaveFile("Stream Capture To File", suggested, "LOG")
        if (target !== "") {
            serialapp.startCapture(target)
            setToast("Streaming capture to " + target, false)
        }
    }

    function triggerQuickExport() {
        if (!exportService || !serialapp) return
        var target = exportService.pickSaveFile("Export Quick Send Config", "quick-send.json", "JSON")
        if (target === "") return
        var path = serialapp.exportQuickSendConfig(quickSendJsonText(), target)
        setToast(path === "" ? (serialapp.lastError || "Export failed") : ("Exported: " + path), path === "")
    }

    function triggerQuickImport() {
        if (!exportService || !serialapp) return
        var sourcePath = exportService.pickOpenFile("Import Quick Send JSON", "JSON")
        if (sourcePath === "") return
        var raw = serialapp.importQuickSendConfig(sourcePath)
        if (raw === "") {
            setToast(serialapp.lastError || "Import failed", true)
            return
        }
        if (applyQuickSendJsonText(raw))
            setToast("Imported " + quickSendModel.count + " commands", false)
        else
            setToast("Invalid Quick Send JSON structure", true)
    }

    Component.onCompleted: {
        if (serialapp) {
            serialapp.setDtr(serialUiSettings.lastDtr)
            serialapp.setRts(serialUiSettings.lastRts)
            serialapp.transportMode = serialUiSettings.lastTransportMode || "Serial"
        }
        if (logModel) {
            logModel.viewMode = serialUiSettings.lastRxViewMode || "ASCII"
            logModel.showTimestamp = serialUiSettings.lastShowTimestamp
            logModel.darkTheme = AppleTheme.dark
        }
        baudCombo.editText = serialUiSettings.lastBaud || "115200"
        var bIdx = baudCombo.find(baudCombo.editText)
        if (bIdx >= 0) baudCombo.currentIndex = bIdx
        dataBitsCombo.currentIndex = serialUiSettings.lastDataBitsIdx
        stopBitsCombo.currentIndex = serialUiSettings.lastStopBitsIdx
        parityCombo.currentIndex = serialUiSettings.lastParityIdx
        flowCombo.currentIndex = serialUiSettings.lastFlowIdx
        txHexMode.checked = serialUiSettings.lastTxHex
        newlineCombo.currentIndex = serialUiSettings.lastNewlineIdx
        checksumCombo.currentIndex = serialUiSettings.lastChecksumIdx
        intervalField.text = String(serialUiSettings.lastLoopMs || 200)
        loadQuickSends()
        loadSendHistory()
        restoreSelectedPort()
    }

    Connections {
        target: serialapp ? serialapp : null
        function onAvailablePortsChanged() { restoreSelectedPort() }
        function onExportFinished(ok, path, error) {
            setToast(ok ? ("Exported to " + path) : ("Export failed: " + error), !ok)
        }
    }

    Connections {
        target: AppleTheme
        function onDarkChanged() {
            if (logModel) logModel.darkTheme = AppleTheme.dark
        }
    }

    function scrollToBottom(force) {
        if ((!force && !autoScrollLog) || !logListView || logListView.count <= 0) return
        programmaticScroll = true
        logListView.positionViewAtEnd()
        lastLogContentY = logListView.contentY
        programmaticScroll = false
    }

    onVisibleChanged: {
        if (visible && autoScrollLog && logModel && !logModel.paused && logModel.count > 0)
            Qt.callLater(scrollToBottom)
    }

    Connections {
        target: logModel
        function onCountChanged() {
            if (serialPage.visible && autoScrollLog && logModel && !logModel.paused && logModel.count > 0)
                Qt.callLater(scrollToBottom)
        }
        function onModelReset() {
            serialPage.clearMultiSelection()
        }
        function onRowsRemoved(parent, first, last) {
            if (!serialPage.multiSelActive || first !== 0) return
            var removed = last - first + 1
            serialPage.multiSelAnchor -= removed
            serialPage.multiSelEnd -= removed
            if (serialPage.multiSelAnchor < 0 && serialPage.multiSelEnd < 0) {
                serialPage.clearMultiSelection()
            } else {
                serialPage.multiSelAnchor = Math.max(0, serialPage.multiSelAnchor)
                serialPage.multiSelEnd = Math.max(0, serialPage.multiSelEnd)
            }
        }
        function onSearchNavigated() {
            if (logModel && logModel.currentHitRow >= 0) {
                autoScrollLog = false
                programmaticScroll = true
                logListView.positionViewAtIndex(logModel.currentHitRow, ListView.Center)
                lastLogContentY = logListView.contentY
                programmaticScroll = false
            }
        }
    }

    function applySavedSession(session, autoConnect) {
        if (!session || !serialapp) return
        var cfg = session.config || {}
        var t = session.type || "Serial"
        if (autoConnect && t === "Serial" && session.online === false) {
            setToast((cfg.portName || session.name || "COM port") + " is offline — plug in device first", true)
            return
        }
        if (connected) {
            if (!autoConnect) {
                setToast("Disconnect first to switch target", true)
                return
            }
            serialapp.closePort()
        } else if (waitingReconnect && autoConnect) {
            serialapp.cancelReconnect()
        }

        serialapp.transportMode = t
        serialUiSettings.lastTransportMode = t

        if (t === "J-Link RTT") {
            serialUiSettings.lastRttDevice = cfg.device || ""
            serialUiSettings.lastRttIfaceIdx = ((cfg.iface || "SWD").toUpperCase() === "JTAG") ? 1 : 0
            serialUiSettings.lastRttSpeed = String(cfg.speedKhz || 4000)
            serialUiSettings.lastRttUpCh = Number(cfg.upChannel || 0)
            serialUiSettings.lastRttDownCh = Number(cfg.downChannel || 0)
            serialUiSettings.lastRttAddr = cfg.rttAddress || ""
            serialRttBar.applyRecentItem({
                device: serialUiSettings.lastRttDevice,
                iface: serialUiSettings.lastRttIfaceIdx === 1 ? "JTAG" : "SWD",
                speedKhz: Number(serialUiSettings.lastRttSpeed) || 4000,
                rttAddress: serialUiSettings.lastRttAddr
            })
        } else {
            var pName = cfg.portName || ""
            serialUiSettings.lastPort = pName
            serialapp.refreshPorts()
            var pIdx = serialapp.indexOfPort(pName)
            if (pIdx >= 0) portCombo.currentIndex = pIdx
            baudCombo.editText = String(cfg.baudRate || 115200)
            var bIdx = baudCombo.find(baudCombo.editText)
            if (bIdx >= 0) baudCombo.currentIndex = bIdx
            var dbIdx = dataBitsCombo.find(String(cfg.dataBits || 8))
            if (dbIdx >= 0) dataBitsCombo.currentIndex = dbIdx
            var sbIdx = stopBitsCombo.find(String(cfg.stopBits || 1))
            if (sbIdx >= 0) stopBitsCombo.currentIndex = sbIdx
            parityCombo.currentIndex = Math.max(0, Math.min(4, Number(cfg.parity || 0)))
            flowCombo.currentIndex = Math.max(0, Math.min(2, Number(cfg.flowControl || 0)))
            serialUiSettings.lastBaud = baudCombo.editText
            serialUiSettings.lastDataBitsIdx = dataBitsCombo.currentIndex
            serialUiSettings.lastStopBitsIdx = stopBitsCombo.currentIndex
            serialUiSettings.lastParityIdx = parityCombo.currentIndex
            serialUiSettings.lastFlowIdx = flowCombo.currentIndex
        }

        if (autoConnect) {
            connConfigPopup.close()
            toggleSerialConnect()
        } else {
            setToast("Loaded " + (session.name || t), false)
        }
    }

    function saveCurrentFormAsSession() {
        if (!serialapp) return
        if (isRttMode) {
            var dev = (serialRttBar.currentDeviceText || "").trim()
            if (dev === "") { setToast("Enter J-Link target Device first", true); return }
            serialapp.saveSessionProfile({
                type: "J-Link RTT",
                pinned: true,
                config: {
                    device: dev,
                    iface: serialRttBar.currentIfaceText || "SWD",
                    speedKhz: serialRttBar.currentSpeedKhz || 4000,
                    upChannel: serialRttBar.currentUpChannel,
                    downChannel: serialRttBar.currentDownChannel,
                    rttAddress: (serialRttBar.currentRttAddressText || "").trim()
                }
            })
            setToast("Saved & pinned RTT target " + dev, false)
        } else {
            var pName = currentPortName()
            if (pName === "") { setToast("Select a serial port first", true); return }
            serialapp.saveSessionProfile({
                type: "Serial",
                pinned: true,
                config: {
                    portName: pName,
                    description: serialapp.portDescription(pName),
                    baudRate: Number(baudCombo.editText || baudCombo.currentText) || 115200,
                    dataBits: Number(dataBitsCombo.currentText) || 8,
                    stopBits: Number(stopBitsCombo.currentText) || 1,
                    parity: parityCombo.currentIndex,
                    flowControl: flowCombo.currentIndex
                }
            })
            setToast("Saved & pinned " + pName, false)
        }
    }

    readonly property bool isConnecting: !!serialapp && serialapp.connectionState === "Connecting"

    function toggleSerialConnect() {
        if (connected || isConnecting) {
            serialapp.closePort()
        } else if (waitingReconnect) {
            serialapp.cancelReconnect()
        } else if (serialapp && serialapp.transportMode === "J-Link RTT") {
            var dev = (serialRttBar.currentDeviceText || "").trim()
            var spd = serialRttBar.currentSpeedKhz || 4000
            var ifaceName = serialRttBar.currentIfaceText || "SWD"
            var upCh = serialRttBar.currentUpChannel
            var dnCh = serialRttBar.currentDownChannel
            var addrStr = (serialRttBar.currentRttAddressText || "").trim()
            if (dev === "") { setToast("Enter a J-Link target Device", true); connConfigPopup.open(); return }
            serialUiSettings.lastRttDevice = dev
            serialUiSettings.lastRttIfaceIdx = (ifaceName === "JTAG" ? 1 : 0)
            serialUiSettings.lastRttSpeed = String(spd)
            serialUiSettings.lastRttUpCh = upCh
            serialUiSettings.lastRttDownCh = dnCh
            serialUiSettings.lastRttAddr = addrStr
            var ok = serialapp.openJLinkRtt(dev, ifaceName, spd, upCh, dnCh, addrStr)
            if (!ok) setToast(serialapp.lastError || "J-Link RTT open failed", true)
            else setToast("", false)
        } else {
            var pName = currentPortName()
            var baud = Number(baudCombo.editText || baudCombo.currentText)
            if (pName === "") { setToast("No port selected", true); connConfigPopup.open(); return }
            if (!baud || baud <= 0) { setToast("Invalid baud rate", true); connConfigPopup.open(); return }
            serialUiSettings.lastPort = pName
            serialUiSettings.lastBaud = String(baud)
            serialUiSettings.lastDataBitsIdx = dataBitsCombo.currentIndex
            serialUiSettings.lastStopBitsIdx = stopBitsCombo.currentIndex
            serialUiSettings.lastParityIdx = parityCombo.currentIndex
            serialUiSettings.lastFlowIdx = flowCombo.currentIndex
            serialapp.openPort(pName, baud, Number(dataBitsCombo.currentText),
                               Number(stopBitsCombo.currentText),
                               parityCombo.currentIndex, flowCombo.currentIndex)
        }
    }

    readonly property string compactConnSummary: {
        if (waitingReconnect && serialapp)
            return "Waiting " + serialapp.reconnectPort + "..."
        if (serialapp && serialapp.transportMode === "J-Link RTT") {
            var dev = (serialRttBar.currentDeviceText || serialUiSettings.lastRttDevice || "Select MCU").trim()
            return "RTT · " + dev + " · U" + serialUiSettings.lastRttUpCh + "/D" + serialUiSettings.lastRttDownCh
        }
        var p = connected ? serialapp.activePort : (currentPortName() || qsTr("Select Port"))
        var b = connected ? String(serialapp.activeBaudRate) : (baudCombo.editText || serialUiSettings.lastBaud || "115200")
        var desc = connected
                   ? (serialapp ? serialapp.activePortDescription : "")
                   : ((currentPortName() !== "" && serialapp) ? serialapp.portDescription(currentPortName()) : "")
        if (desc && desc !== "") {
            var shortDesc = desc.length > 22 ? (desc.slice(0, 21) + "…") : desc
            return p + " · " + shortDesc + " · " + b
        }
        return p + " · " + b
    }

    function serialFramingLabel(cfg) {
        if (!cfg) return "115200 bps · 8N1"
        var pChars = ["N", "E", "O", "S", "M"]
        var pIdx = Number(cfg.parity || 0)
        var pChar = (pIdx >= 0 && pIdx < pChars.length) ? pChars[pIdx] : "N"
        return String(cfg.baudRate || 115200) + " bps · "
               + String(cfg.dataBits || 8) + pChar + String(cfg.stopBits || 1)
    }

    background: Rectangle { color: AppleTheme.windowBg }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: AppleTheme.pageMargin
        spacing: AppleTheme.sectionGap

        // ── 1. Unified Primary Console Card (Connection Pill + Tools + Log + Status) ─
        AppleCard {
            Layout.fillWidth: true
            Layout.fillHeight: true

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: AppleTheme.cardPadding
                spacing: AppleTheme.sectionGap

                // Single Unified Top Bar: Connection Pill + Connect + View Mode + Search + Tag Filters
                Flow {
                    Layout.fillWidth: true
                    spacing: 5

                    // Group 0: Connection Config Pill + Connect/Disconnect CTA (mirrors Wave Scope!)
                    Row {
                        spacing: 5

                        AppleButton {
                            id: connConfigBtn
                            variant: (connected || waitingReconnect) ? "tinted" : "secondary"
                            implicitHeight: AppleTheme.controlHeight
                            font.pixelSize: 11
                            text: (connected ? "● " : (waitingReconnect ? "◌ " : "⚙ ")) + serialPage.compactConnSummary + " ▾"
                            ToolTip.visible: hovered && !connConfigPopup.visible
                            ToolTip.text: {
                                if (waitingReconnect && serialapp)
                                    return "Link lost — waiting for " + serialapp.reconnectPort + " to reconnect"
                                if (!isRttMode && serialapp) {
                                    var pName = connected ? serialapp.activePort : currentPortName()
                                    var d = connected ? serialapp.activePortDescription : serialapp.portDescription(pName)
                                    if (pName && d)
                                        return pName + " — " + d + " (Click to configure)"
                                }
                                return qsTr("Configure Serial / J-Link RTT & Saved Devices")
                            }
                            onClicked: connConfigPopup.open()

                            Popup {
                                id: connConfigPopup
                                x: 0
                                y: parent.height + 6
                                width: Math.min(640, Math.max(520, serialPage.width - 28))
                                padding: 12
                                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
                                onOpened: if (serialapp) serialapp.refreshPorts()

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
                                        Layout.fillHeight: false
                                        spacing: 8
                                        AppleSegmentedControl {
                                            id: serialTransportSeg
                                            enabled: !connected && !isConnecting && !waitingReconnect
                                            model: [qsTr("Serial"), "J-Link RTT"]
                                            currentIndex: isRttMode ? 1 : 0
                                            onSelected: function(idx, text) {
                                                var nextMode = (idx === 1) ? "J-Link RTT" : "Serial"
                                                if (serialapp) serialapp.transportMode = nextMode
                                                serialUiSettings.lastTransportMode = nextMode
                                            }
                                        }
                                        Item { Layout.fillWidth: true }
                                        AppleButton {
                                            variant: "ghost"
                                            pill: false
                                            implicitWidth: 24
                                            implicitHeight: 24
                                            text: "×"
                                            onClicked: connConfigPopup.close()
                                        }
                                    }

                                    Rectangle { Layout.fillWidth: true; height: 1; color: AppleTheme.hairline }

                                    // COM / UART Serial Settings
                                    ColumnLayout {
                                        visible: !isRttMode
                                        Layout.fillWidth: true
                                        Layout.fillHeight: false
                                        spacing: 8

                                        // Row 1: Port selector (full width, auto-sized dropdown) + Refresh
                                        RowLayout {
                                            Layout.fillWidth: true
                                            Layout.fillHeight: false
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
                                                    id: portCombo
                                                    Layout.fillWidth: true
                                                    popupMinWidth: 360
                                                    enabled: !connected
                                                    model: serialapp ? serialapp.availablePortsDisplay : []
                                                }
                                            }

                                            AppleButton {
                                                Layout.alignment: Qt.AlignBottom
                                                variant: "secondary"
                                                text: qsTr("Refresh")
                                                enabled: !connected
                                                onClicked: {
                                                    serialapp.refreshPorts()
                                                    setToast("Found " + serialapp.availablePorts.length + " port(s)", false)
                                                }
                                            }
                                        }

                                        // Row 2: Clearly labeled UART framing & modem control lines
                                        RowLayout {
                                            Layout.fillWidth: true
                                            Layout.fillHeight: false
                                            spacing: 6

                                            ColumnLayout {
                                                Layout.preferredWidth: 102
                                                spacing: 3

                                                Label {
                                                    text: qsTr("Baud Rate")
                                                    font.pixelSize: 10
                                                    color: AppleTheme.textSecondary
                                                }

                                                AppleComboBox {
                                                    id: baudCombo
                                                    Layout.fillWidth: true
                                                    enabled: !connected
                                                    editable: true
                                                    model: ["9600", "19200", "38400", "57600", "115200", "230400", "460800", "921600", "1500000", "2000000"]
                                                    currentIndex: 4
                                                }
                                            }

                                            ColumnLayout {
                                                Layout.preferredWidth: 54
                                                spacing: 3

                                                Label {
                                                    text: qsTr("Data")
                                                    font.pixelSize: 10
                                                    color: AppleTheme.textSecondary
                                                }

                                                AppleComboBox {
                                                    id: dataBitsCombo
                                                    Layout.fillWidth: true
                                                    enabled: !connected
                                                    model: ["8", "7", "6", "5"]
                                                }
                                            }

                                            ColumnLayout {
                                                Layout.preferredWidth: 52
                                                spacing: 3

                                                Label {
                                                    text: qsTr("Stop")
                                                    font.pixelSize: 10
                                                    color: AppleTheme.textSecondary
                                                }

                                                AppleComboBox {
                                                    id: stopBitsCombo
                                                    Layout.fillWidth: true
                                                    enabled: !connected
                                                    model: ["1", "2"]
                                                }
                                            }

                                            ColumnLayout {
                                                Layout.preferredWidth: 78
                                                spacing: 3

                                                Label {
                                                    text: qsTr("Parity")
                                                    font.pixelSize: 10
                                                    color: AppleTheme.textSecondary
                                                }

                                                AppleComboBox {
                                                    id: parityCombo
                                                    Layout.fillWidth: true
                                                    enabled: !connected
                                                    model: ["None", "Even", "Odd", "Space", "Mark"]
                                                }
                                            }

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                Layout.minimumWidth: 88
                                                spacing: 3

                                                Label {
                                                    text: qsTr("Flow Control")
                                                    font.pixelSize: 10
                                                    color: AppleTheme.textSecondary
                                                }

                                                AppleComboBox {
                                                    id: flowCombo
                                                    Layout.fillWidth: true
                                                    enabled: !connected
                                                    model: ["None", "Hardware", "Software"]
                                                }
                                            }

                                            ColumnLayout {
                                                spacing: 3

                                                Label {
                                                    text: qsTr("Lines")
                                                    font.pixelSize: 10
                                                    color: AppleTheme.textSecondary
                                                }

                                                Row {
                                                    spacing: 4
                                                    AppleButton {
                                                        text: "DTR"
                                                        active: serialapp && serialapp.dtr
                                                        onClicked: {
                                                            var next = !serialapp.dtr
                                                            serialapp.setDtr(next)
                                                            serialUiSettings.lastDtr = next
                                                        }
                                                    }
                                                    AppleButton {
                                                        text: "RTS"
                                                        active: serialapp && serialapp.rts
                                                        onClicked: {
                                                            var next = !serialapp.rts
                                                            serialapp.setRts(next)
                                                            serialUiSettings.lastRts = next
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }

                                    // Native SEGGER J-Link RTT Settings (all fields visible inside popover; Up/Down live-switchable)
                                    JLinkRttConfigBar {
                                        id: serialRttBar
                                        visible: isRttMode
                                        Layout.fillWidth: true
                                        allowSharedReuse: false
                                        controlsEnabled: !connected && !isConnecting && !waitingReconnect
                                        channelsEnabled: true
                                        sessionConnected: connected
                                        device: serialUiSettings.lastRttDevice
                                        iface: serialUiSettings.lastRttIfaceIdx === 1 ? "JTAG" : "SWD"
                                        speedKhz: Number(serialUiSettings.lastRttSpeed) || 4000
                                        upChannel: Math.max(0, Math.min(15, serialUiSettings.lastRttUpCh))
                                        downChannel: Math.max(0, Math.min(15, serialUiSettings.lastRttDownCh))
                                        showDownChannel: true
                                        rttAddress: serialUiSettings.lastRttAddr
                                        dllDetected: serialapp && serialapp.rttDllDetected
                                        dllPath: serialapp ? serialapp.rttDllPath : ""
                                        onDeviceEdited: function(v) { serialUiSettings.lastRttDevice = v }
                                        onIfaceEdited: function(v) { serialUiSettings.lastRttIfaceIdx = (v === "JTAG" ? 1 : 0) }
                                        onSpeedKhzEdited: function(v) { serialUiSettings.lastRttSpeed = String(v) }
                                        onUpChannelEdited: function(v) {
                                            serialUiSettings.lastRttUpCh = v
                                            if (connected && serialapp)
                                                serialapp.setRttChannels(v, serialUiSettings.lastRttDownCh)
                                        }
                                        onDownChannelEdited: function(v) {
                                            serialUiSettings.lastRttDownCh = v
                                            if (connected && serialapp)
                                                serialapp.setRttChannels(serialUiSettings.lastRttUpCh, v)
                                        }
                                        onRttAddressEdited: function(v) { serialUiSettings.lastRttAddr = v }
                                        onLocateDllClicked: if (serialapp) serialapp.pickJLinkDll()
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: false
                                        spacing: 6

                                        Label {
                                            Layout.fillWidth: true
                                            text: connected
                                                  ? (isRttMode
                                                     ? qsTr("Connected (RTT Up/Down channels switch live)")
                                                     : qsTr("Connected — monitoring COM link health"))
                                                  : (waitingReconnect && serialapp
                                                     ? (qsTr("Waiting for") + " " + serialapp.reconnectPort + "...")
                                                     : qsTr("Auto-saved to Recent Devices upon connect"))
                                            font.pixelSize: 11
                                            color: waitingReconnect ? AppleTheme.warning : AppleTheme.textTertiary
                                            elide: Text.ElideRight
                                        }
                                        AppleButton {
                                            visible: !isRttMode
                                            variant: "secondary"
                                            active: serialapp && serialapp.autoReconnect
                                            font.pixelSize: 11
                                            text: (serialapp && serialapp.autoReconnect) ? ("↻ " + qsTr("Auto-Reconnect")) : qsTr("Auto-Reconnect")
                                            ToolTip.visible: hovered
                                            ToolTip.text: qsTr("Monitor COM disconnect and auto-reconnect when USB/UART returns")
                                            onClicked: if (serialapp) serialapp.autoReconnect = !serialapp.autoReconnect
                                        }
                                        AppleButton {
                                            visible: !connected && !waitingReconnect
                                            variant: "secondary"
                                            Layout.preferredWidth: 72
                                            text: qsTr("★ Save")
                                            ToolTip.visible: hovered
                                            ToolTip.text: qsTr("Save & pin current target to Saved Devices")
                                            onClicked: saveCurrentFormAsSession()
                                        }
                                        AppleButton {
                                            variant: (connected || isConnecting || waitingReconnect) ? "danger" : "primary"
                                            Layout.preferredWidth: 96
                                            text: connected ? qsTr("Disconnect") : ((isConnecting || waitingReconnect) ? qsTr("Cancel") : qsTr("Connect"))
                                            onClicked: {
                                                var wasActive = connected || isConnecting || waitingReconnect
                                                toggleSerialConnect()
                                                if (wasActive || connected || isConnecting || waitingReconnect)
                                                    connConfigPopup.close()
                                            }
                                        }
                                    }

                                    Rectangle { Layout.fillWidth: true; height: 1; color: AppleTheme.hairline }

                                    // ── Saved & Recent Devices (Serial · J-Link RTT) ──
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: false
                                        spacing: 6

                                        RowLayout {
                                            Layout.fillWidth: true
                                            Layout.fillHeight: false
                                            spacing: 6

                                            Label {
                                                text: qsTr("Saved & Recent Devices") + " (" + filteredSavedSessions.length + ")"
                                                font.pixelSize: 11
                                                font.bold: true
                                                color: AppleTheme.textSecondary
                                            }
                                            Item { Layout.fillWidth: true }
                                            Repeater {
                                                model: [
                                                    { key: "All", label: "All" },
                                                    { key: "Serial", label: "COM" },
                                                    { key: "J-Link RTT", label: "RTT" }
                                                ]
                                                delegate: Rectangle {
                                                    readonly property bool sel: sessionTypeFilter === modelData.key
                                                    implicitWidth: fLbl.implicitWidth + 12
                                                    height: 20
                                                    radius: 10
                                                    color: sel ? AppleTheme.accentTint : "transparent"
                                                    border.width: 1
                                                    border.color: sel ? AppleTheme.accent : AppleTheme.hairline
                                                    Label {
                                                        id: fLbl
                                                        anchors.centerIn: parent
                                                        text: modelData.label
                                                        font.family: AppleTheme.fontMono
                                                        font.pixelSize: 10
                                                        font.bold: sel
                                                        color: sel ? AppleTheme.accent : AppleTheme.textTertiary
                                                    }
                                                    MouseArea {
                                                        anchors.fill: parent
                                                        cursorShape: Qt.PointingHandCursor
                                                        onClicked: sessionTypeFilter = modelData.key
                                                    }
                                                }
                                            }
                                        }

                                        // Inline Alias & Note Editor for any saved Serial / RTT device
                                        Rectangle {
                                            visible: editingSessionId !== ""
                                            Layout.fillWidth: true
                                            Layout.fillHeight: false
                                            Layout.preferredHeight: 36
                                            Layout.maximumHeight: 36
                                            radius: AppleTheme.radiusSm
                                            color: AppleTheme.accentTint
                                            border.width: 1
                                            border.color: AppleTheme.accent

                                            RowLayout {
                                                anchors.fill: parent
                                                anchors.leftMargin: 6
                                                anchors.rightMargin: 6
                                                spacing: 5

                                                AppleTextField {
                                                    id: editDevNameField
                                                    Layout.preferredWidth: 148
                                                    implicitHeight: 26
                                                    font.pixelSize: 11
                                                    placeholderText: "Alias (e.g. 电机主控板)"
                                                    onAccepted: {
                                                        if (serialapp && editingSessionId !== "")
                                                            serialapp.updateSessionMeta(editingSessionId, editDevNameField.text, editDevNoteField.text)
                                                        editingSessionId = ""
                                                    }
                                                    Keys.onEscapePressed: editingSessionId = ""
                                                }
                                                AppleTextField {
                                                    id: editDevNoteField
                                                    Layout.fillWidth: true
                                                    implicitHeight: 26
                                                    font.pixelSize: 11
                                                    placeholderText: "Note / Tag (e.g. 115200 调试口)"
                                                    onAccepted: {
                                                        if (serialapp && editingSessionId !== "")
                                                            serialapp.updateSessionMeta(editingSessionId, editDevNameField.text, editDevNoteField.text)
                                                        editingSessionId = ""
                                                    }
                                                    Keys.onEscapePressed: editingSessionId = ""
                                                }
                                                AppleButton {
                                                    variant: "primary"
                                                    Layout.preferredWidth: 50
                                                    implicitHeight: 26
                                                    font.pixelSize: 10
                                                    text: "Save"
                                                    onClicked: {
                                                        if (serialapp && editingSessionId !== "")
                                                            serialapp.updateSessionMeta(editingSessionId, editDevNameField.text, editDevNoteField.text)
                                                        editingSessionId = ""
                                                    }
                                                }
                                                AppleButton {
                                                    variant: "ghost"
                                                    pill: false
                                                    Layout.preferredWidth: 22
                                                    implicitHeight: 26
                                                    text: "×"
                                                    onClicked: editingSessionId = ""
                                                }
                                            }
                                        }

                                        Rectangle {
                                            Layout.fillWidth: true
                                            Layout.preferredHeight: filteredSavedSessions.length === 0
                                                                    ? 40
                                                                    : Math.min(220, filteredSavedSessions.length * 46 + 6)
                                            radius: AppleTheme.radiusSm
                                            color: AppleTheme.surfaceSubtle
                                            border.width: 1
                                            border.color: AppleTheme.hairline

                                            Label {
                                                anchors.centerIn: parent
                                                visible: filteredSavedSessions.length === 0
                                                text: qsTr("No saved devices yet — connect any Serial or J-Link RTT target.")
                                                font.pixelSize: 11
                                                color: AppleTheme.textTertiary
                                            }

                                            ListView {
                                                id: savedSessionsList
                                                anchors.fill: parent
                                                anchors.margins: 3
                                                visible: filteredSavedSessions.length > 0
                                                clip: true
                                                model: filteredSavedSessions
                                                spacing: 2
                                                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                                                delegate: Rectangle {
                                                    readonly property var sess: modelData
                                                    readonly property bool isSerialRow: sess.type === "Serial"
                                                    readonly property bool isOnlineRow: !isSerialRow || sess.online !== false
                                                    readonly property bool isActiveRow: !!sess.isActive
                                                    readonly property bool isWaitingRow: !!sess.isWaitingReconnect
                                                    readonly property string rowDesc: (sess.portDescription || "").trim()

                                                    width: savedSessionsList.width - 4
                                                    height: 44
                                                    radius: 6
                                                    color: editingSessionId === sess.id
                                                           ? AppleTheme.accentTint
                                                           : (sessRowMouse.containsMouse ? AppleTheme.surfaceHover : "transparent")

                                                    MouseArea {
                                                        id: sessRowMouse
                                                        anchors.fill: parent
                                                        hoverEnabled: true
                                                        cursorShape: Qt.PointingHandCursor
                                                        onClicked: applySavedSession(sess, false)
                                                        onDoubleClicked: applySavedSession(sess, true)
                                                    }

                                                    ToolTip.visible: sessRowMouse.containsMouse && isSerialRow
                                                    ToolTip.delay: 450
                                                    ToolTip.text: (sess.portName || sess.name || "")
                                                                  + (rowDesc !== "" ? (" — " + rowDesc) : " — No device description")
                                                                  + "\n" + serialFramingLabel(sess.config)
                                                                  + (isActiveRow ? " · Connected"
                                                                     : (isWaitingRow ? " · Waiting to reconnect"
                                                                        : (isOnlineRow ? " · Online" : " · Offline (unplugged)")))

                                                    RowLayout {
                                                        anchors.fill: parent
                                                        anchors.leftMargin: 8
                                                        anchors.rightMargin: 6
                                                        spacing: 6

                                                        Rectangle {
                                                            Layout.preferredWidth: 34
                                                            Layout.preferredHeight: 18
                                                            radius: 4
                                                            color: sess.type === "J-Link RTT"
                                                                   ? AppleTheme.accentTint
                                                                   : (isWaitingRow ? AppleTheme.warningTint
                                                                      : (isOnlineRow ? AppleTheme.successTint : AppleTheme.surfaceHover))
                                                            Label {
                                                                anchors.centerIn: parent
                                                                text: sess.type === "J-Link RTT" ? "RTT" : "COM"
                                                                font.family: AppleTheme.fontMono
                                                                font.pixelSize: 9
                                                                font.bold: true
                                                                color: sess.type === "J-Link RTT"
                                                                       ? AppleTheme.accent
                                                                       : (isWaitingRow ? AppleTheme.warning
                                                                          : (isOnlineRow ? AppleTheme.success : AppleTheme.textTertiary))
                                                            }
                                                        }

                                                        ColumnLayout {
                                                            Layout.fillWidth: true
                                                            spacing: 2
                                                            RowLayout {
                                                                Layout.fillWidth: true
                                                                spacing: 5
                                                                Label {
                                                                    text: sess.name || sess.id
                                                                    font.pixelSize: 12
                                                                    font.weight: Font.DemiBold
                                                                    color: (isOnlineRow || isActiveRow || isWaitingRow)
                                                                           ? AppleTheme.textPrimary
                                                                           : AppleTheme.textSecondary
                                                                    elide: Text.ElideRight
                                                                    Layout.maximumWidth: 160
                                                                }
                                                                Label {
                                                                    visible: isSerialRow && rowDesc !== ""
                                                                    Layout.fillWidth: true
                                                                    Layout.minimumWidth: 36
                                                                    text: rowDesc
                                                                    font.pixelSize: 11
                                                                    color: isOnlineRow ? AppleTheme.textSecondary : AppleTheme.textTertiary
                                                                    elide: Text.ElideRight
                                                                }
                                                                Rectangle {
                                                                    visible: isSerialRow
                                                                    implicitWidth: statePillLbl.implicitWidth + 10
                                                                    implicitHeight: 16
                                                                    radius: 8
                                                                    color: isActiveRow
                                                                           ? AppleTheme.successTint
                                                                           : (isWaitingRow ? AppleTheme.warningTint
                                                                              : (isOnlineRow ? AppleTheme.successTint : AppleTheme.surfaceHover))
                                                                    Label {
                                                                        id: statePillLbl
                                                                        anchors.centerIn: parent
                                                                        text: isActiveRow
                                                                              ? ("● " + qsTr("Active"))
                                                                              : (isWaitingRow ? ("◌ " + qsTr("Waiting"))
                                                                                 : (isOnlineRow ? ("● " + qsTr("Online")) : ("○ " + qsTr("Offline"))))
                                                                        font.pixelSize: 9
                                                                        font.bold: true
                                                                        color: isActiveRow
                                                                               ? AppleTheme.success
                                                                               : (isWaitingRow ? AppleTheme.warning
                                                                                  : (isOnlineRow ? AppleTheme.success : AppleTheme.textTertiary))
                                                                    }
                                                                }
                                                                Rectangle {
                                                                    visible: !!sess.note && sess.note !== ""
                                                                    implicitWidth: Math.min(110, devNoteLbl.implicitWidth + 10)
                                                                    implicitHeight: 16
                                                                    radius: 8
                                                                    color: AppleTheme.accentTint
                                                                    Label {
                                                                        id: devNoteLbl
                                                                        anchors.centerIn: parent
                                                                        width: Math.min(implicitWidth, 100)
                                                                        text: sess.note || ""
                                                                        font.pixelSize: 9
                                                                        font.bold: true
                                                                        color: AppleTheme.accent
                                                                        elide: Text.ElideRight
                                                                    }
                                                                }
                                                                Item {
                                                                    visible: !(isSerialRow && rowDesc !== "")
                                                                    Layout.fillWidth: true
                                                                }
                                                            }
                                                            Label {
                                                                Layout.fillWidth: true
                                                                text: {
                                                                    if (!isSerialRow) return sess.subtitle || ""
                                                                    var prefix = (sess.customName && sess.portName) ? (sess.portName + " · ") : ""
                                                                    var suffix = rowDesc === "" ? " · No device description" : ""
                                                                    return prefix + serialFramingLabel(sess.config) + suffix
                                                                }
                                                                font.family: AppleTheme.fontMono
                                                                font.pixelSize: 10
                                                                color: AppleTheme.textTertiary
                                                                elide: Text.ElideRight
                                                            }
                                                        }

                                                        AppleButton {
                                                            variant: "ghost"
                                                            pill: false
                                                            Layout.preferredWidth: 24
                                                            implicitHeight: 24
                                                            text: "✎"
                                                            font.pixelSize: 11
                                                            ToolTip.visible: hovered
                                                            ToolTip.text: "Edit alias & note"
                                                            onClicked: {
                                                                editingSessionId = sess.id
                                                                editDevNameField.text = sess.customName ? (sess.name || "") : ""
                                                                editDevNoteField.text = sess.note || ""
                                                                editDevNameField.forceActiveFocus()
                                                            }
                                                        }

                                                        AppleButton {
                                                            variant: "ghost"
                                                            pill: false
                                                            Layout.preferredWidth: 24
                                                            implicitHeight: 24
                                                            text: sess.pinned ? "★" : "☆"
                                                            font.pixelSize: 12
                                                            ToolTip.visible: hovered
                                                            ToolTip.text: sess.pinned ? "Unpin favorite" : "Pin to top"
                                                            onClicked: if (serialapp) serialapp.togglePinSession(sess.id)
                                                        }

                                                        AppleButton {
                                                            variant: (isActiveRow || isWaitingRow)
                                                                     ? "danger"
                                                                     : (isOnlineRow ? "tinted" : "secondary")
                                                            Layout.preferredWidth: isActiveRow ? 74 : 64
                                                            implicitHeight: 24
                                                            font.pixelSize: 10
                                                            enabled: isActiveRow || isWaitingRow || isOnlineRow
                                                            text: isActiveRow
                                                                  ? qsTr("Disconnect")
                                                                  : (isWaitingRow ? qsTr("Cancel")
                                                                     : (isOnlineRow ? qsTr("Connect") : qsTr("Offline")))
                                                            ToolTip.visible: hovered && !enabled
                                                            ToolTip.text: qsTr("Port unplugged — waiting for device")
                                                            onClicked: {
                                                                var act = isActiveRow
                                                                var wait = isWaitingRow
                                                                var rowObj = sess
                                                                Qt.callLater(function() {
                                                                    if (act && serialapp)
                                                                        serialapp.closePort()
                                                                    else if (wait && serialapp)
                                                                        serialapp.cancelReconnect()
                                                                    else
                                                                        applySavedSession(rowObj, true)
                                                                })
                                                            }
                                                        }

                                                        AppleButton {
                                                            variant: "ghost"
                                                            pill: false
                                                            Layout.preferredWidth: 22
                                                            implicitHeight: 24
                                                            text: "×"
                                                            ToolTip.visible: hovered
                                                            ToolTip.text: "Remove from history"
                                                            onClicked: {
                                                                var sid = sess.id
                                                                Qt.callLater(function() {
                                                                    if (editingSessionId === sid) editingSessionId = ""
                                                                    if (serialapp) serialapp.deleteSession(sid)
                                                                })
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

                        AppleButton {
                            variant: (connected || isConnecting || waitingReconnect) ? "danger" : "primary"
                            implicitHeight: AppleTheme.controlHeight
                            implicitWidth: connected ? 82 : 74
                            font.pixelSize: 11
                            text: connected ? qsTr("Disconnect") : ((isConnecting || waitingReconnect) ? qsTr("Cancel") : qsTr("Connect"))
                            onClicked: toggleSerialConnect()
                        }

                        Rectangle {
                            width: 1; height: 18
                            anchors.verticalCenter: parent.verticalCenter
                            color: AppleTheme.hairline
                        }
                    }

                    // Group 1: Display Mode & Search
                    Row {
                        spacing: 5
                        AppleSegmentedControl {
                            model: ["HEX", "ASCII", "BOTH"]
                            currentIndex: logModel ? (logModel.viewMode === "ASCII" ? 1 : (logModel.viewMode === "BOTH" ? 2 : 0)) : 1
                            onSelected: function(idx, txt) {
                                if (logModel) {
                                    logModel.viewMode = txt
                                    serialUiSettings.lastRxViewMode = txt
                                }
                            }
                        }

                        Rectangle {
                            width: 184
                            height: AppleTheme.controlHeight
                            radius: AppleTheme.radiusSm
                            color: searchField.activeFocus ? AppleTheme.inputFocusBg : AppleTheme.inputBg
                            border.width: searchField.activeFocus ? 2 : 1
                            border.color: searchField.activeFocus ? AppleTheme.accent : AppleTheme.hairline

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                anchors.rightMargin: 6
                                spacing: 4

                                TextField {
                                    id: searchField
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    leftPadding: 0
                                    rightPadding: 0
                                    topPadding: 0
                                    bottomPadding: 0
                                    verticalAlignment: TextInput.AlignVCenter
                                    placeholderText: qsTr("Search console...")
                                    placeholderTextColor: AppleTheme.textTertiary
                                    color: AppleTheme.textPrimary
                                    font.family: AppleTheme.fontSans
                                    font.pixelSize: 12
                                    selectByMouse: true
                                    background: null
                                    ContextMenu.menu: AppleTextContextMenu { editor: searchField }
                                    onTextChanged: if (logModel) logModel.searchKeyword = text
                                    Keys.onPressed: function(event) {
                                        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                                            if (logModel) {
                                                if (event.modifiers & Qt.ShiftModifier)
                                                    logModel.prevSearchHit()
                                                else
                                                    logModel.nextSearchHit()
                                            }
                                            event.accepted = true
                                        } else if (event.key === Qt.Key_Escape && text !== "") {
                                            text = ""
                                            event.accepted = true
                                        }
                                    }
                                }

                                Item {
                                    visible: searchField.text !== ""
                                    Layout.preferredWidth: 16
                                    Layout.preferredHeight: 16
                                    Layout.alignment: Qt.AlignVCenter
                                    Label {
                                        anchors.centerIn: parent
                                        text: "×"
                                        font.pixelSize: 13
                                        color: clearSearchMouse.containsMouse ? AppleTheme.textPrimary : AppleTheme.textTertiary
                                    }
                                    MouseArea {
                                        id: clearSearchMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: searchField.text = ""
                                    }
                                }
                            }
                        }

                        // On-demand search navigation & options (visible only while searching)
                        Row {
                            visible: searchField.text.length > 0
                            spacing: 4
                            height: AppleTheme.controlHeight

                            Label {
                                height: AppleTheme.controlHeight
                                verticalAlignment: Text.AlignVCenter
                                text: (logModel && logModel.searchHitCount > 0)
                                      ? ((logModel.searchCurrentIndex + 1) + "/" + logModel.searchHitCount)
                                      : "0/0"
                                font.family: AppleTheme.fontMono
                                font.pixelSize: 11
                                color: (logModel && logModel.searchHitCount > 0) ? AppleTheme.textSecondary : AppleTheme.danger
                            }
                            AppleButton {
                                variant: "ghost"; pill: false; implicitWidth: 24; text: "▲"
                                enabled: logModel && logModel.searchHitCount > 0
                                onClicked: logModel.prevSearchHit()
                            }
                            AppleButton {
                                variant: "ghost"; pill: false; implicitWidth: 24; text: "▼"
                                enabled: logModel && logModel.searchHitCount > 0
                                onClicked: logModel.nextSearchHit()
                            }
                            AppleButton {
                                variant: "secondary"; pill: false; implicitWidth: 30; text: "Aa"
                                active: logModel && logModel.searchCaseSensitive
                                ToolTip.visible: hovered
                                ToolTip.text: "Match Case"
                                onClicked: if (logModel) logModel.searchCaseSensitive = !logModel.searchCaseSensitive
                            }
                            AppleButton {
                                variant: "secondary"; pill: false; implicitWidth: 44; text: "Word"
                                active: logModel && logModel.searchWholeWord
                                ToolTip.visible: hovered
                                ToolTip.text: "Match Whole Word"
                                onClicked: if (logModel) logModel.searchWholeWord = !logModel.searchWholeWord
                            }
                        }
                    }

                    // Group 2: Compact Tag Filter Pills & Timestamp Toggle
                    Row {
                        spacing: 5
                        height: AppleTheme.controlHeight

                        Repeater {
                            model: [
                                { key: "RX",   label: "RX",   tint: AppleTheme.successTint, fg: AppleTheme.success },
                                { key: "TX",   label: "TX",   tint: AppleTheme.accentTint,  fg: AppleTheme.accent },
                                { key: "ERR",  label: "ERR",  tint: AppleTheme.dangerTint,  fg: AppleTheme.danger },
                                { key: "INFO", label: "INFO", tint: AppleTheme.purpleTint,  fg: AppleTheme.purple }
                            ]
                            delegate: Rectangle {
                                readonly property bool isOn: {
                                    if (!logModel) return true
                                    if (modelData.key === "RX") return logModel.filterRx
                                    if (modelData.key === "TX") return logModel.filterTx
                                    if (modelData.key === "ERR") return logModel.filterErr
                                    return logModel.filterInfo
                                }
                                anchors.verticalCenter: parent.verticalCenter
                                implicitWidth: tagLbl.implicitWidth + 14
                                height: 24
                                radius: 12
                                color: isOn ? modelData.tint : "transparent"
                                border.width: 1
                                border.color: isOn ? modelData.fg : AppleTheme.hairline
                                opacity: isOn ? 1.0 : 0.55

                                Label {
                                    id: tagLbl
                                    anchors.centerIn: parent
                                    text: modelData.label
                                    font.family: AppleTheme.fontMono
                                    font.pixelSize: 10
                                    font.bold: true
                                    color: isOn ? modelData.fg : AppleTheme.textTertiary
                                }
                                MouseArea {
                                    id: tagFilterMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        if (!logModel) return
                                        if (modelData.key === "RX") logModel.filterRx = !logModel.filterRx
                                        else if (modelData.key === "TX") logModel.filterTx = !logModel.filterTx
                                        else if (modelData.key === "ERR") logModel.filterErr = !logModel.filterErr
                                        else logModel.filterInfo = !logModel.filterInfo
                                    }
                                }
                                ToolTip.visible: tagFilterMouse.containsMouse
                                ToolTip.text: (isOn ? "Hide " : "Show ") + modelData.label + " rows"
                            }
                        }

                        Rectangle {
                            width: 1; height: 16
                            anchors.verticalCenter: parent.verticalCenter
                            color: AppleTheme.hairline
                        }

                        AppleCheckBox {
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Time")
                            checked: logModel ? logModel.showTimestamp : true
                            onToggled: {
                                if (logModel) {
                                    logModel.showTimestamp = checked
                                    serialUiSettings.lastShowTimestamp = checked
                                }
                            }
                        }

                        AppleCheckBox {
                            id: scrollOnSendCheck
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("TX → Latest")
                            checked: serialUiSettings.lastScrollOnSend
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Automatically jump to the latest log line when sending data")
                            onToggled: serialUiSettings.lastScrollOnSend = checked
                        }
                    }
                }

                // Virtualized Console View (with Smart Auto-Follow)
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: AppleTheme.radiusMd
                    color: AppleTheme.logBg

                    ListView {
                        id: logListView
                        readonly property bool atBottom: contentHeight <= height + 4
                                                         || ((contentY - originY) + height >= contentHeight - 16)
                        anchors.fill: parent
                        anchors.margins: 2
                        clip: true
                        interactive: false
                        model: logModel
                        spacing: 0
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar {
                            id: logScrollBar
                            policy: ScrollBar.AsNeeded
                        }

                        // Deterministic wheel scrolling (both up & down) with immediate auto-scroll unlock
                        WheelHandler {
                            target: null
                            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                            onWheel: function(event) {
                                var dy = (event.pixelDelta && event.pixelDelta.y !== 0)
                                         ? event.pixelDelta.y
                                         : (event.angleDelta.y * 0.55)
                                if (dy === 0) return
                                var minY = logListView.originY
                                var maxY = minY + Math.max(0, logListView.contentHeight - logListView.height)
                                var nextY = Math.max(minY, Math.min(maxY, logListView.contentY - dy))
                                if (dy > 0) {
                                    autoScrollLog = false
                                } else if (nextY >= maxY - 4) {
                                    autoScrollLog = true
                                }
                                programmaticScroll = true
                                logListView.contentY = nextY
                                lastLogContentY = nextY
                                programmaticScroll = false
                                event.accepted = true
                            }
                        }

                        onContentYChanged: {
                            if (programmaticScroll) {
                                lastLogContentY = contentY
                                return
                            }
                            if (contentHeight > height + 4) {
                                if (contentY < lastLogContentY - 1 && !atBottom)
                                    autoScrollLog = false
                                else if (atBottom && contentY > lastLogContentY + 1)
                                    autoScrollLog = true
                            }
                            lastLogContentY = contentY
                        }

                        delegate: Rectangle {
                            readonly property bool isMultiSelected: serialPage.multiSelActive
                                                                    && index >= serialPage.multiSelMin
                                                                    && index <= serialPage.multiSelMax
                            width: logListView.width - 4
                            height: Math.max(AppleTheme.logFontSize + 2, lineRow.implicitHeight)
                            radius: 2
                            color: isMultiSelected
                                   ? AppleTheme.logSelectionBg
                                   : (model.isCurrentHit
                                      ? AppleTheme.searchCurrentBg
                                      : (model.isSearchHit
                                         ? AppleTheme.searchHitBg
                                         : (rMouse.containsMouse ? AppleTheme.surfaceHover : "transparent")))

                            Rectangle {
                                visible: isMultiSelected
                                anchors.left: parent.left
                                anchors.top: parent.top
                                anchors.bottom: parent.bottom
                                width: 2
                                color: AppleTheme.accent
                            }

                            MouseArea {
                                id: rMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                onPressed: function(mouse) {
                                    if (mouse.button === Qt.RightButton) {
                                        if (serialPage.multiSelActive) {
                                            serialPage.copyMultiSelection()
                                            return
                                        }
                                        var sel = serialPage.selectedLogText
                                        if (sel && sel.length > 0) {
                                            serialapp.copyToClipboard(sel)
                                            serialPage.selectedLogText = ""
                                            setToast("Copied selection", false)
                                        } else {
                                            serialapp.copyToClipboard(model.formattedLine)
                                            setToast("Copied line", false)
                                        }
                                        return
                                    }
                                    serialPage.selectedLogText = ""
                                }
                                onDoubleClicked: {
                                    serialapp.copyToClipboard(model.formattedLine)
                                    setToast("Copied line", false)
                                }
                            }

                            RowLayout {
                                id: lineRow
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.leftMargin: 4
                                anchors.rightMargin: 4
                                spacing: 5

                                Label {
                                    visible: logModel && logModel.showTimestamp
                                    text: model.timestamp
                                    font.family: AppleTheme.fontMono
                                    font.pixelSize: Math.max(10, AppleTheme.logFontSize - 1)
                                    color: AppleTheme.textTertiary
                                    Layout.alignment: Qt.AlignTop
                                }

                                Rectangle {
                                    implicitWidth: 30
                                    implicitHeight: 13
                                    radius: 3
                                    Layout.alignment: Qt.AlignTop
                                    Layout.topMargin: 1
                                    color: model.tag === "RX" ? AppleTheme.successTint
                                         : (model.tag === "TX" ? AppleTheme.accentTint
                                         : (model.tag === "ERR" ? AppleTheme.dangerTint : AppleTheme.purpleTint))
                                    Text {
                                        anchors.centerIn: parent
                                        text: model.tag
                                        font.family: AppleTheme.fontMono
                                        font.pixelSize: 9
                                        font.bold: true
                                        color: model.tag === "RX" ? AppleTheme.success
                                             : (model.tag === "TX" ? AppleTheme.accent
                                             : (model.tag === "ERR" ? AppleTheme.danger : AppleTheme.purple))
                                    }
                                }

                                Label {
                                    visible: model.byteLength > 0
                                    text: model.byteLength + "B"
                                    font.family: AppleTheme.fontMono
                                    font.pixelSize: 10
                                    color: AppleTheme.textTertiary
                                    Layout.preferredWidth: 28
                                    horizontalAlignment: Text.AlignRight
                                    Layout.alignment: Qt.AlignTop
                                }

                                TextEdit {
                                    id: serialRowText
                                    Layout.fillWidth: true
                                    readOnly: true
                                    selectByMouse: true
                                    persistentSelection: true
                                    padding: 0
                                    selectedTextColor: serialPage.multiSelActive ? color : AppleTheme.textPrimary
                                    selectionColor: serialPage.multiSelActive ? "transparent" : AppleTheme.logSelectionBg
                                    readonly property string rowStyled: model.styledText
                                    readonly property bool useRich: model.isSearchHit && rowStyled !== ""
                                    readonly property bool useStyled: !useRich && logModel && logModel.viewMode !== "HEX" && rowStyled !== ""
                                    text: (useRich || useStyled) ? rowStyled : model.displayText
                                    textFormat: (useRich || useStyled) ? TextEdit.RichText : TextEdit.PlainText
                                    font.family: AppleTheme.fontMono
                                    font.pixelSize: AppleTheme.logFontSize
                                    color: model.tag === "ERR" ? AppleTheme.danger : AppleTheme.textPrimary
                                    wrapMode: TextEdit.WrapAnywhere

                                    readonly property int clearTick: serialPage.selClearTick
                                    onClearTickChanged: if (selectedText.length > 0) deselect()

                                    onSelectedTextChanged: {
                                        if (serialPage.multiSelActive) {
                                            if (selectedText.length > 0) deselect()
                                            return
                                        }
                                        if (selectedText && selectedText.length > 0)
                                            serialPage.selectedLogText = selectedText
                                    }

                                    Keys.onPressed: function(event) {
                                        if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_C) {
                                            if (serialPage.multiSelActive) {
                                                serialPage.copyMultiSelection()
                                                event.accepted = true
                                                return
                                            }
                                            var sel = serialRowText.selectedText || serialPage.selectedLogText
                                            if (sel && sel.length > 0 && serialapp) {
                                                serialapp.copyToClipboard(sel)
                                                serialRowText.deselect()
                                                serialPage.selectedLogText = ""
                                                setToast("Copied selection", false)
                                                event.accepted = true
                                            }
                                        } else if (event.key === Qt.Key_Escape && serialPage.multiSelActive) {
                                            serialPage.clearMultiSelection()
                                            event.accepted = true
                                        }
                                    }

                                    TapHandler {
                                        acceptedButtons: Qt.LeftButton
                                        onDoubleTapped: {
                                            if (serialapp) {
                                                serialPage.clearMultiSelection()
                                                serialapp.copyToClipboard(model.formattedLine)
                                                serialRowText.deselect()
                                                serialPage.selectedLogText = ""
                                                setToast("Copied line", false)
                                            }
                                        }
                                    }

                                    TapHandler {
                                        acceptedButtons: Qt.RightButton
                                        onTapped: {
                                            if (!serialapp) return
                                            if (serialPage.multiSelActive) {
                                                serialPage.copyMultiSelection()
                                                return
                                            }
                                            var sel = serialRowText.selectedText || serialPage.selectedLogText
                                            if (sel && sel.length > 0) {
                                                serialapp.copyToClipboard(sel)
                                                setToast("Copied selection", false)
                                            } else {
                                                serialapp.copyToClipboard(model.formattedLine)
                                                setToast("Copied line", false)
                                            }
                                            serialRowText.deselect()
                                            serialPage.selectedLogText = ""
                                        }
                                    }
                                }
                            }
                        }

                        Label {
                            anchors.centerIn: parent
                            visible: logListView.count === 0
                            text: connected
                                  ? (qsTr("Listening on") + " " + serialapp.activePort
                                     + (serialapp.activePortDescription ? (" (" + serialapp.activePortDescription + ")") : "")
                                     + (serialapp.activeBaudRate > 0 ? (" · " + serialapp.activeBaudRate + " bps") : ""))
                                  : (waitingReconnect && serialapp
                                     ? (qsTr("Link lost — waiting for") + " " + serialapp.reconnectPort + "...")
                                     : qsTr("Choose a Serial port or J-Link RTT target above and click Connect."))
                            font.family: AppleTheme.fontSans
                            font.pixelSize: 13
                            color: waitingReconnect ? AppleTheme.warning : AppleTheme.textTertiary
                        }
                    }

                    // Above-ListView passive pointer overlay so PointHandler receives presses BEFORE
                    // delegate TextEdit/MouseArea accept them, while letting single-line selection pass through
                    Item {
                        id: rowSelectOverlay
                        anchors.fill: logListView
                        anchors.rightMargin: 14
                        z: 10

                        Timer {
                            id: edgeScrollTimer
                            interval: 35
                            repeat: true
                            property int dir: 0
                            onTriggered: {
                                if (!rowSelectHandler.active || !rowSelectHandler.dragSelecting || dir === 0) {
                                    stop()
                                    return
                                }
                                var minY = logListView.originY
                                var maxY = minY + Math.max(0, logListView.contentHeight - logListView.height)
                                var nextY = Math.max(minY, Math.min(maxY, logListView.contentY + dir * 20))
                                programmaticScroll = true
                                logListView.contentY = nextY
                                lastLogContentY = nextY
                                programmaticScroll = false
                                var probeY = dir < 0 ? 4 : Math.max(4, logListView.height - 6)
                                var row = logListView.indexAt(16, probeY + logListView.contentY)
                                if (row >= 0)
                                    serialPage.multiSelEnd = row
                            }
                        }

                        PointHandler {
                            id: rowSelectHandler
                            acceptedButtons: Qt.LeftButton
                            target: null
                            property int pressRow: -1
                            property bool dragSelecting: false

                            onActiveChanged: {
                                if (active) {
                                    var hitX = Math.max(8, Math.min(logListView.width - 18, point.position.x))
                                    var row = logListView.indexAt(hitX, point.position.y + logListView.contentY)
                                    if (row < 0) {
                                        pressRow = -1
                                        dragSelecting = false
                                        serialPage.clearMultiSelection()
                                        return
                                    }
                                    var shiftDown = (typeof windowAppearance !== "undefined" && windowAppearance)
                                                    ? windowAppearance.isShiftPressed() : false
                                    if (shiftDown && serialPage.multiSelAnchor >= 0) {
                                        serialPage.multiSelEnd = row
                                        serialPage.multiSelActive = true
                                        pressRow = serialPage.multiSelAnchor
                                        dragSelecting = true
                                        serialPage.selectedLogText = ""
                                        serialPage.selClearTick += 1
                                        autoScrollLog = false
                                    } else {
                                        pressRow = row
                                        dragSelecting = false
                                        serialPage.multiSelActive = false
                                        serialPage.multiSelAnchor = row
                                        serialPage.multiSelEnd = row
                                    }
                                } else {
                                    dragSelecting = false
                                    pressRow = -1
                                    edgeScrollTimer.stop()
                                }
                            }

                            onPointChanged: {
                                if (!active || pressRow < 0)
                                    return
                                var py = point.position.y
                                var clampedY = Math.max(2, Math.min(logListView.height - 2, py))
                                var hitX = Math.max(8, Math.min(logListView.width - 18, point.position.x))
                                var row = logListView.indexAt(hitX, clampedY + logListView.contentY)
                                if (row >= 0 && (dragSelecting || row !== pressRow)) {
                                    if (!dragSelecting) {
                                        dragSelecting = true
                                        serialPage.multiSelActive = true
                                        serialPage.multiSelAnchor = pressRow
                                        serialPage.selectedLogText = ""
                                        serialPage.selClearTick += 1
                                        autoScrollLog = false
                                    }
                                    serialPage.multiSelEnd = row
                                }
                                if (dragSelecting && (py < 16 || py > logListView.height - 16)) {
                                    edgeScrollTimer.dir = py < 16 ? -1 : 1
                                    if (!edgeScrollTimer.running)
                                        edgeScrollTimer.start()
                                } else {
                                    edgeScrollTimer.stop()
                                }
                            }
                        }
                    }

                    // Floating multi-line selection pill
                    Rectangle {
                        z: 20
                        visible: serialPage.multiSelActive && serialPage.multiSelCount > 0
                        anchors.top: parent.top
                        anchors.right: parent.right
                        anchors.topMargin: 8
                        anchors.rightMargin: 16
                        implicitWidth: selPillRow.implicitWidth + 16
                        height: 24
                        radius: 12
                        color: AppleTheme.cardBg
                        border.width: 1
                        border.color: AppleTheme.accent

                        RowLayout {
                            id: selPillRow
                            anchors.centerIn: parent
                            spacing: 6

                            Label {
                                text: serialPage.multiSelCount + (serialPage.multiSelCount === 1 ? qsTr(" line") : qsTr(" lines"))
                                font.family: AppleTheme.fontMono
                                font.pixelSize: 10
                                font.bold: true
                                color: AppleTheme.accent
                            }
                            Label {
                                text: qsTr("Copy")
                                font.pixelSize: 10
                                font.bold: true
                                color: copySelMouse.containsMouse ? AppleTheme.accent : AppleTheme.textPrimary
                                MouseArea {
                                    id: copySelMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: serialPage.copyMultiSelection()
                                }
                            }
                            Label {
                                text: "×"
                                font.pixelSize: 12
                                color: clearSelMouse.containsMouse ? AppleTheme.textPrimary : AppleTheme.textTertiary
                                MouseArea {
                                    id: clearSelMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: serialPage.clearMultiSelection()
                                }
                            }
                        }
                    }

                    // Floating "Jump to Bottom" pill shown only when scrolled up away from tail
                    AppleButton {
                        z: 20
                        visible: !autoScrollLog && logListView.count > 0 && !logListView.atBottom
                                 && !(logModel && logModel.paused)
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        anchors.rightMargin: 16
                        anchors.bottomMargin: 10
                        variant: "secondary"
                        text: qsTr("↓ Latest")
                        onClicked: {
                            autoScrollLog = true
                            scrollToBottom()
                        }
                    }
                }

                // Console & TX Control Strip: Telemetry + Inline TX Options + Console Actions (zero wasted space!)
                Flow {
                    Layout.fillWidth: true
                    spacing: 6

                    // Telemetry
                    Row {
                        spacing: 6
                        height: AppleTheme.controlHeight

                        Rectangle {
                            visible: waitingReconnect && serialapp
                            anchors.verticalCenter: parent.verticalCenter
                            implicitWidth: waitPillLbl.implicitWidth + 14
                            height: 20
                            radius: 10
                            color: AppleTheme.warningTint
                            border.width: 1
                            border.color: AppleTheme.warning
                            Label {
                                id: waitPillLbl
                                anchors.centerIn: parent
                                text: "◌ Waiting " + (serialapp ? serialapp.reconnectPort : "") + "…"
                                font.family: AppleTheme.fontMono
                                font.pixelSize: 10
                                font.bold: true
                                color: AppleTheme.warning
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: if (serialapp) serialapp.cancelReconnect()
                            }
                            ToolTip.visible: waitPillHover.hovered
                            ToolTip.text: "Click to cancel auto-reconnect"
                            HoverHandler { id: waitPillHover }
                        }

                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "RX " + (serialapp ? serialapp.rxBytes : 0) + " B (" + (serialapp ? serialapp.rxRateText : "0 B/s") + ")"
                            font.family: AppleTheme.fontMono
                            font.pixelSize: 11
                            color: AppleTheme.textSecondary
                        }
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "TX " + (serialapp ? serialapp.txBytes : 0) + " B (" + (serialapp ? serialapp.txRateText : "0 B/s") + ")"
                            font.family: AppleTheme.fontMono
                            font.pixelSize: 11
                            color: AppleTheme.textSecondary
                        }
                        Item {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 20
                            height: 20
                            Rectangle {
                                anchors.fill: parent
                                radius: 10
                                color: resetStatMouse.containsMouse ? AppleTheme.surfaceHover : "transparent"
                            }
                            Label {
                                anchors.centerIn: parent
                                text: "↺"
                                font.pixelSize: 12
                                color: resetStatMouse.containsMouse ? AppleTheme.textPrimary : AppleTheme.textTertiary
                            }
                            MouseArea {
                                id: resetStatMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: if (serialapp) serialapp.resetStats()
                            }
                            ToolTip.visible: resetStatMouse.containsMouse
                            ToolTip.text: "Reset RX/TX byte counters"
                        }
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            text: (logModel ? logModel.count : 0) + " rows"
                                  + (logModel && logModel.droppedCount > 0 ? (" · " + logModel.droppedCount + " drop") : "")
                            font.pixelSize: 11
                            color: AppleTheme.textTertiary
                        }
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: (serialapp && serialapp.lastError !== "") || actionMessage !== ""
                            text: (serialapp && serialapp.lastError !== "") ? serialapp.lastError : actionMessage
                            color: ((serialapp && serialapp.lastError !== "") || actionIsError) ? AppleTheme.danger : AppleTheme.textSecondary
                            font.pixelSize: 11
                            elide: Text.ElideRight
                            width: Math.min(implicitWidth, 180)
                        }
                    }

                    Rectangle { width: 1; height: 18; y: 5; color: AppleTheme.hairline }

                    // Console Actions
                    Row {
                        spacing: 5

                        AppleButton {
                            variant: "secondary"
                            active: logModel && logModel.paused
                            text: (logModel && logModel.paused)
                                  ? (qsTr("Resume") + (logModel.pausedNewCount > 0 ? (" +" + logModel.pausedNewCount) : ""))
                                  : qsTr("Pause")
                            ToolTip.visible: hovered
                            ToolTip.text: (logModel && logModel.paused)
                                          ? qsTr("Resume live display and flush buffered logs")
                                          : qsTr("Freeze log display while buffering incoming data")
                            onClicked: {
                                if (!logModel) return
                                logModel.paused = !logModel.paused
                                if (!logModel.paused) {
                                    autoScrollLog = true
                                    Qt.callLater(scrollToBottom)
                                }
                            }
                        }
                        AppleButton {
                            variant: "secondary"
                            text: qsTr("Copy")
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Copy visible logs (tip: double-click any row to copy 1 line)")
                            onClicked: {
                                if (logModel && serialapp) {
                                    serialapp.copyToClipboard(logModel.allVisibleText(2000))
                                    setToast(qsTr("Copied console output"), false)
                                }
                            }
                        }
                        AppleButton {
                            variant: "secondary"
                            text: qsTr("Clear")
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Clear console log")
                            onClicked: {
                                if (serialapp) serialapp.clearLog()
                                autoScrollLog = true
                            }
                        }
                        AppleButton {
                            id: saveMenuBtn
                            variant: (serialapp && serialapp.capturing) ? "danger" : "secondary"
                            text: (serialapp && serialapp.capturing)
                                  ? qsTr("● Stop Capture")
                                  : ((serialapp && serialapp.exporting)
                                     ? qsTr("Exporting...")
                                     : ((serialapp && serialapp.autoSaveFilePath !== "") ? qsTr("Save ● ▾") : qsTr("Save ▾")))
                            enabled: !serialapp || !serialapp.exporting
                            ToolTip.visible: hovered
                            ToolTip.text: (serialapp && serialapp.capturing)
                                          ? ("Recording to: " + serialapp.capturePath)
                                          : ((serialapp && serialapp.autoSaveFilePath !== "")
                                             ? ("Auto-saving to: " + serialapp.autoSaveFilePath)
                                             : ("Auto-Save " + (serialapp && serialapp.autoSaveEnabled ? "ON" : "OFF")
                                                + " (" + (serialapp ? serialapp.autoSaveDir : "") + ")"))
                            onClicked: {
                                if (serialapp && serialapp.capturing) {
                                    serialapp.stopCapture()
                                    setToast("Capture stopped", false)
                                } else {
                                    savePopup.open()
                                }
                            }

                            Popup {
                                id: savePopup
                                x: parent.width - width
                                y: -height - 6
                                width: 256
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

                                    // Auto-Save Toggle Row
                                    Rectangle {
                                        Layout.fillWidth: true
                                        height: 32
                                        radius: 6
                                        color: autoSaveItemMouse.containsMouse ? AppleTheme.surfaceHover : "transparent"
                                        RowLayout {
                                            anchors.fill: parent
                                            anchors.leftMargin: 10
                                            anchors.rightMargin: 10
                                            spacing: 8
                                            Label {
                                                text: qsTr("Auto-Save Logs")
                                                font.pixelSize: 12
                                                font.bold: true
                                                color: AppleTheme.textPrimary
                                                Layout.fillWidth: true
                                            }
                                            Rectangle {
                                                implicitWidth: 34
                                                implicitHeight: 18
                                                radius: 9
                                                color: (serialapp && serialapp.autoSaveEnabled)
                                                       ? AppleTheme.successTint : AppleTheme.surfaceSubtle
                                                border.width: 1
                                                border.color: (serialapp && serialapp.autoSaveEnabled)
                                                              ? AppleTheme.success : AppleTheme.hairline
                                                Label {
                                                    anchors.centerIn: parent
                                                    text: (serialapp && serialapp.autoSaveEnabled) ? "ON" : "OFF"
                                                    font.family: AppleTheme.fontMono
                                                    font.pixelSize: 9
                                                    font.bold: true
                                                    color: (serialapp && serialapp.autoSaveEnabled)
                                                           ? AppleTheme.success : AppleTheme.textTertiary
                                                }
                                            }
                                        }
                                        MouseArea {
                                            id: autoSaveItemMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                if (serialapp)
                                                    serialapp.autoSaveEnabled = !serialapp.autoSaveEnabled
                                            }
                                        }
                                    }

                                    // Active filename + folder path hint (consistent with Wave Scope & SSH)
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Layout.leftMargin: 10
                                        Layout.rightMargin: 10
                                        spacing: 2

                                        Label {
                                            visible: serialapp && serialapp.autoSaveFilePath !== ""
                                            Layout.fillWidth: true
                                            text: {
                                                var p = serialapp ? serialapp.autoSaveFilePath : ""
                                                var idx = Math.max(p.lastIndexOf("\\"), p.lastIndexOf("/"))
                                                return qsTr("File: ") + (idx >= 0 ? p.substring(idx + 1) : p)
                                            }
                                            font.family: AppleTheme.fontMono
                                            font.pixelSize: 10
                                            color: AppleTheme.textSecondary
                                            elide: Text.ElideMiddle
                                            ToolTip.visible: serFileHover.hovered && serialapp && serialapp.autoSaveFilePath !== ""
                                            ToolTip.text: serialapp ? serialapp.autoSaveFilePath : ""
                                            HoverHandler { id: serFileHover }
                                        }

                                        Label {
                                            Layout.fillWidth: true
                                            text: qsTr("Folder: ") + (serialapp ? serialapp.autoSaveDir : "")
                                            font.family: AppleTheme.fontMono
                                            font.pixelSize: 10
                                            color: AppleTheme.textTertiary
                                            elide: Text.ElideMiddle
                                        }
                                    }

                                    Rectangle {
                                        Layout.fillWidth: true
                                        height: 30
                                        radius: 6
                                        color: openDirMouse.containsMouse ? AppleTheme.surfaceHover : "transparent"
                                        Label {
                                            anchors.verticalCenter: parent.verticalCenter
                                            anchors.left: parent.left
                                            anchors.leftMargin: 10
                                            text: qsTr("Open Log Folder…")
                                            font.pixelSize: 12
                                            color: AppleTheme.textPrimary
                                        }
                                        MouseArea {
                                            id: openDirMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                savePopup.close()
                                                if (serialapp) serialapp.openAutoSaveFolder()
                                            }
                                        }
                                    }

                                    Rectangle {
                                        Layout.fillWidth: true
                                        height: 30
                                        radius: 6
                                        color: changeDirMouse.containsMouse ? AppleTheme.surfaceHover : "transparent"
                                        Label {
                                            anchors.verticalCenter: parent.verticalCenter
                                            anchors.left: parent.left
                                            anchors.leftMargin: 10
                                            text: qsTr("Change Log Folder…")
                                            font.pixelSize: 12
                                            color: AppleTheme.textPrimary
                                        }
                                        MouseArea {
                                            id: changeDirMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                savePopup.close()
                                                if (serialapp) serialapp.pickAutoSaveDir()
                                            }
                                        }
                                    }

                                    Rectangle {
                                        Layout.fillWidth: true
                                        height: 1
                                        color: AppleTheme.hairline
                                    }

                                    Rectangle {
                                        Layout.fillWidth: true
                                        height: 30
                                        radius: 6
                                        color: expItemMouse.containsMouse ? AppleTheme.surfaceHover : "transparent"
                                        Label {
                                            anchors.verticalCenter: parent.verticalCenter
                                            anchors.left: parent.left
                                            anchors.leftMargin: 10
                                            text: qsTr("Export Snapshot") + " (" + (exportService ? exportService.defaultFormat : "TXT") + ")…"
                                            font.pixelSize: 12
                                            color: AppleTheme.textPrimary
                                        }
                                        MouseArea {
                                            id: expItemMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                savePopup.close()
                                                triggerDirectExport()
                                            }
                                        }
                                    }

                                    Rectangle {
                                        Layout.fillWidth: true
                                        height: 30
                                        radius: 6
                                        color: capItemMouse.containsMouse ? AppleTheme.surfaceHover : "transparent"
                                        Label {
                                            anchors.verticalCenter: parent.verticalCenter
                                            anchors.left: parent.left
                                            anchors.leftMargin: 10
                                            text: qsTr("Stream Capture to File…")
                                            font.pixelSize: 12
                                            color: AppleTheme.textPrimary
                                        }
                                        MouseArea {
                                            id: capItemMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                savePopup.close()
                                                triggerCaptureStart()
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    Rectangle { width: 1; height: 18; y: 5; color: AppleTheme.hairline }

                    // Inline TX Options (Serial/RTT)
                    Row {
                        spacing: 8
                        height: AppleTheme.controlHeight

                        AppleCheckBox {
                            id: txHexMode
                            anchors.verticalCenter: parent.verticalCenter
                            text: "HEX"
                            onToggled: serialUiSettings.lastTxHex = checked
                        }
                        Row {
                            spacing: 4
                            Label {
                                height: AppleTheme.controlHeight
                                verticalAlignment: Text.AlignVCenter
                                text: "EOL"
                                font.pixelSize: 11
                                color: AppleTheme.textTertiary
                            }
                            AppleComboBox {
                                id: newlineCombo
                                width: 68
                                model: ["None", "CR", "LF", "CRLF"]
                                onActivated: serialUiSettings.lastNewlineIdx = currentIndex
                            }
                        }
                        Row {
                            spacing: 4
                            Label {
                                height: AppleTheme.controlHeight
                                verticalAlignment: Text.AlignVCenter
                                text: "CRC"
                                font.pixelSize: 11
                                color: AppleTheme.textTertiary
                            }
                            AppleComboBox {
                                id: checksumCombo
                                width: 118
                                model: ["None", "CRC16-Modbus", "CRC16-Modbus-BE", "CRC16-CCITT", "Sum8", "XOR8"]
                                onActivated: serialUiSettings.lastChecksumIdx = currentIndex
                            }
                        }
                        AppleBadge {
                            visible: previewChecksum !== ""
                            anchors.verticalCenter: parent.verticalCenter
                            tone: "accent"
                            text: "+" + previewChecksum
                        }
                        Row {
                            spacing: 4
                            AppleTextField {
                                id: intervalField
                                text: "200"
                                validator: IntValidator { bottom: 20; top: 600000 }
                                width: 52
                                horizontalAlignment: Text.AlignHCenter
                                ToolTip.visible: hovered
                                ToolTip.text: "Periodic loop interval (ms)"
                                onEditingFinished: serialUiSettings.lastLoopMs = Math.max(20, Number(text) || 200)
                            }
                            Label {
                                height: AppleTheme.controlHeight
                                verticalAlignment: Text.AlignVCenter
                                text: "ms"
                                font.pixelSize: 11
                                color: AppleTheme.textTertiary
                            }
                            AppleButton {
                                variant: periodicSending ? "danger" : "secondary"
                                implicitHeight: AppleTheme.controlHeight
                                font.pixelSize: 11
                                text: periodicSending ? qsTr("Stop Loop") : qsTr("Loop")
                                enabled: connected
                                onClicked: periodicSending = !periodicSending
                            }
                        }
                    }
                }

                // Single-Line Terminal Input Bar (integrated seamlessly into the bottom of the Console Card!)
                RowLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: false
                    Layout.preferredHeight: 32
                    Layout.minimumHeight: 32
                    Layout.maximumHeight: 32
                    spacing: 6

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 32
                        Layout.maximumHeight: 32
                        radius: AppleTheme.radiusSm
                        color: sendArea.activeFocus ? AppleTheme.inputFocusBg : AppleTheme.inputBg
                        border.width: (!hexValid || sendArea.activeFocus) ? 2 : 1
                        border.color: !hexValid ? AppleTheme.danger
                                                : (sendArea.activeFocus ? AppleTheme.accent : AppleTheme.hairline)

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 6
                            spacing: 6

                            Rectangle {
                                implicitWidth: txModePrefixLbl.implicitWidth + 8
                                implicitHeight: 20
                                radius: 4
                                color: txHexMode.checked
                                       ? AppleTheme.accentTint
                                       : (txModePrefixMouse.containsMouse ? AppleTheme.surfaceHover : "transparent")
                                Layout.alignment: Qt.AlignVCenter

                                Label {
                                    id: txModePrefixLbl
                                    anchors.centerIn: parent
                                    text: txHexMode.checked ? "HEX" : "›"
                                    font.family: AppleTheme.fontMono
                                    font.pixelSize: txHexMode.checked ? 10 : 15
                                    font.bold: true
                                    color: txHexMode.checked ? AppleTheme.accent : (connected ? AppleTheme.accent : AppleTheme.textTertiary)
                                }
                                MouseArea {
                                    id: txModePrefixMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        txHexMode.checked = !txHexMode.checked
                                        serialUiSettings.lastTxHex = txHexMode.checked
                                    }
                                }
                                ToolTip.visible: txModePrefixMouse.containsMouse
                                ToolTip.text: txHexMode.checked ? "HEX input mode (click to switch to ASCII)" : "ASCII input mode (click to switch to HEX)"
                            }

                            TextField {
                                id: sendArea
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                leftPadding: 0
                                rightPadding: 0
                                topPadding: 0
                                bottomPadding: 0
                                verticalAlignment: TextInput.AlignVCenter
                                placeholderText: txHexMode.checked
                                                 ? qsTr("HEX payload, e.g. 01 03 00 00 00 02  (Enter send · ↑↓ history)")
                                                 : qsTr("Enter command...  (Enter send · ↑↓ history)")
                                placeholderTextColor: AppleTheme.textTertiary
                                color: AppleTheme.textPrimary
                                font.family: AppleTheme.fontMono
                                font.pixelSize: AppleTheme.logFontSize
                                selectByMouse: true
                                background: null
                                ContextMenu.menu: AppleTextContextMenu { editor: sendArea }
                                onTextEdited: historyIndex = -1
                                Keys.onPressed: function(event) {
                                    if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                                        sendCurrentPayload(true, true)
                                        event.accepted = true
                                    } else if (event.key === Qt.Key_Up) {
                                        navigateSendHistory(1)
                                        event.accepted = true
                                    } else if (event.key === Qt.Key_Down) {
                                        navigateSendHistory(-1)
                                        event.accepted = true
                                    } else if (event.key === Qt.Key_Escape) {
                                        sendArea.text = ""
                                        historyIndex = -1
                                        event.accepted = true
                                    }
                                }
                            }

                            Label {
                                visible: !hexValid || sendArea.text !== ""
                                text: hexValid ? (Math.max(0, previewBytes) + "B") : "Invalid HEX"
                                font.family: AppleTheme.fontMono
                                font.pixelSize: 10
                                font.bold: !hexValid
                                color: hexValid ? AppleTheme.textTertiary : AppleTheme.danger
                                Layout.alignment: Qt.AlignVCenter
                            }

                            Label {
                                visible: historyIndex >= 0
                                text: (historyIndex + 1) + "/" + sendHistory.length
                                font.family: AppleTheme.fontMono
                                font.pixelSize: 10
                                color: AppleTheme.textTertiary
                                Layout.alignment: Qt.AlignVCenter
                            }

                            Item {
                                visible: sendArea.text !== ""
                                Layout.preferredWidth: 18
                                Layout.preferredHeight: 18
                                Layout.alignment: Qt.AlignVCenter

                                Label {
                                    anchors.centerIn: parent
                                    text: "×"
                                    font.pixelSize: 14
                                    color: clearTxMouse.containsMouse ? AppleTheme.textPrimary : AppleTheme.textTertiary
                                }
                                MouseArea {
                                    id: clearTxMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        sendArea.text = ""
                                        historyIndex = -1
                                        sendArea.forceActiveFocus()
                                    }
                                }
                            }
                        }
                    }

                    AppleButton {
                        variant: "secondary"
                        active: quickToolsVisible
                        implicitHeight: 30
                        font.pixelSize: 11
                        text: quickToolsVisible ? qsTr("Hide Quick") : (qsTr("Quick") + " (" + quickSendModel.count + ")")
                        onClicked: quickToolsVisible = !quickToolsVisible
                    }

                    AppleButton {
                        variant: "primary"
                        implicitHeight: 30
                        text: qsTr("Send")
                        Layout.preferredWidth: 74
                        Layout.alignment: Qt.AlignVCenter
                        enabled: connected && hexValid
                        onClicked: sendCurrentPayload(true, false)
                    }
                }

                // Quick Send Manager (expandable drawer inside the same unified Console Card)
                ColumnLayout {
                    visible: quickToolsVisible
                    Layout.fillWidth: true
                    Layout.fillHeight: false
                    Layout.preferredHeight: quickToolsVisible ? 190 : 0
                    Layout.maximumHeight: quickToolsVisible ? 220 : 0
                    spacing: 6

                    Rectangle { Layout.fillWidth: true; height: 1; color: AppleTheme.hairline }

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: false
                        Layout.maximumHeight: 32
                        spacing: 6

                        Label {
                            text: "Group"
                            font.pixelSize: 11
                            color: AppleTheme.textSecondary
                        }
                        AppleComboBox {
                            Layout.preferredWidth: 92
                            model: quickGroups(quickSendVersion)
                            onCurrentTextChanged: quickGroupFilter = currentText || "All"
                        }
                        AppleTextField {
                            Layout.preferredWidth: 110
                            placeholderText: "Filter..."
                            text: quickSearchText
                            onTextChanged: quickSearchText = text
                        }
                        AppleTextField { id: quickGroupField; Layout.preferredWidth: 74; placeholderText: "Group" }
                        AppleTextField { id: quickTitle; Layout.preferredWidth: 94; placeholderText: "Title" }
                        AppleTextField {
                            id: quickPayload
                            Layout.fillWidth: true
                            placeholderText: "Payload"
                            onAccepted: applyQuickInput()
                        }
                        AppleCheckBox { id: quickHexCheck; text: "HEX" }
                        AppleButton { variant: "primary"; text: editQuickIndex >= 0 ? "Save" : "Add"; onClicked: applyQuickInput() }
                        AppleButton {
                            visible: editQuickIndex >= 0
                            variant: "secondary"
                            text: "Cancel"
                            onClicked: { editQuickIndex = -1; quickGroupField.text = ""; quickTitle.text = ""; quickPayload.text = "" }
                        }
                        AppleButton { text: "Export Quick"; onClicked: triggerQuickExport() }
                        AppleButton { text: "Import Quick"; onClicked: triggerQuickImport() }
                    }

                    ListView {
                        id: quickListView
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        model: quickSendModel
                        spacing: 0
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        delegate: Item {
                            property bool shown: quickItemVisible(model.groupName, model.title, model.payload)
                            visible: shown
                            width: quickListView.width - 8
                            height: shown ? 38 : 0

                            Rectangle {
                                anchors.fill: parent
                                anchors.topMargin: 2
                                anchors.bottomMargin: 2
                                radius: AppleTheme.radiusSm
                                color: AppleTheme.surfaceSubtle

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 8
                                    anchors.rightMargin: 8
                                    spacing: 8

                                    AppleBadge { tone: "accent"; text: model.groupName || "General"; implicitHeight: 20 }
                                    Label { text: model.title; font.weight: Font.DemiBold; font.pixelSize: 12; color: AppleTheme.textPrimary; Layout.preferredWidth: 92; elide: Text.ElideRight }
                                    Label { text: model.payload; font.family: AppleTheme.fontMono; font.pixelSize: 11; color: AppleTheme.textSecondary; Layout.fillWidth: true; elide: Text.ElideRight }
                                    Label { text: "×" + (model.hitCount || 0); font.pixelSize: 10; color: AppleTheme.textTertiary }
                                    AppleCheckBox {
                                        text: "HEX"
                                        checked: !!model.asHex
                                        onToggled: { quickSendModel.setProperty(index, "asHex", checked); saveQuickSends() }
                                    }
                                    AppleButton { variant: "secondary"; implicitHeight: 24; text: "Use"; onClicked: { sendArea.text = model.payload; txHexMode.checked = !!model.asHex } }
                                    AppleButton { variant: "secondary"; implicitHeight: 24; text: "Edit"; onClicked: beginEditQuickItem(index) }
                                    AppleButton { variant: "primary"; implicitHeight: 24; text: "Send"; enabled: connected; onClicked: sendQuickItem(index) }
                                    AppleButton { variant: "ghost"; pill: false; implicitWidth: 24; implicitHeight: 24; text: "↑"; enabled: index > 0; onClicked: moveQuickItem(index, index - 1) }
                                    AppleButton { variant: "ghost"; pill: false; implicitWidth: 24; implicitHeight: 24; text: "↓"; enabled: index < quickSendModel.count - 1; onClicked: moveQuickItem(index, index + 1) }
                                    AppleButton {
                                        variant: "ghost"; pill: false; implicitWidth: 24; implicitHeight: 24; text: "✕"
                                        onClicked: { if (editQuickIndex === index) editQuickIndex = -1; quickSendModel.remove(index); saveQuickSends() }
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
