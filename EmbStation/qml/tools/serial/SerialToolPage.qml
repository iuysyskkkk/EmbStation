import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore
import AppleTheme 1.0
import "qrc:/components"

Page {
    id: serialPage

    readonly property bool connected: typeof serialapp !== "undefined" && serialapp && serialapp.connected
    readonly property var logModel: typeof serialapp !== "undefined" && serialapp ? serialapp.logModel : null

    property bool periodicSending: false
    property bool autoScrollLog: true
    property bool quickToolsVisible: false
    property int editQuickIndex: -1
    property string quickGroupFilter: "All"
    property string quickSearchText: ""
    property string actionMessage: ""
    property bool actionIsError: false
    property var sendHistory: []

    readonly property bool hexValid: !txHexMode.checked || !serialapp || serialapp.validateHex(sendArea.text)
    readonly property int previewBytes: serialapp
                                        ? serialapp.previewByteCount(sendArea.text, txHexMode.checked,
                                                                     newlineCombo.currentText, checksumCombo.currentText)
                                        : 0
    readonly property string previewChecksum: serialapp
                                              ? serialapp.previewChecksumHex(sendArea.text, txHexMode.checked,
                                                                             newlineCombo.currentText, checksumCombo.currentText)
                                              : ""

    Settings {
        id: serialUiSettings
        category: "SerialTools"
        property string quickSendJson: ""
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
        property int lastLoopMs: 200
        property bool lastDtr: true
        property bool lastRts: false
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

    function recordSendHistory(text, asHex) {
        var trimmed = (text || "").trim()
        if (trimmed === "") return
        var label = (asHex ? "[HEX] " : "[TXT] ") + trimmed.replace(/\r?\n/g, " ")
        var next = [{ label: label, text: text, asHex: asHex }]
        for (var i = 0; i < sendHistory.length && next.length < 20; ++i) {
            if (sendHistory[i].text === text && sendHistory[i].asHex === asHex) continue
            next.push(sendHistory[i])
        }
        sendHistory = next
    }

    function sendCurrentPayload(addToHistory) {
        if (!serialapp || !connected) return
        if (!hexValid) {
            setToast("Invalid HEX payload", true)
            return
        }
        var ok = serialapp.sendText(sendArea.text, txHexMode.checked,
                                    newlineCombo.currentText, checksumCombo.currentText)
        if (ok) {
            if (addToHistory !== false) recordSendHistory(sendArea.text, txHexMode.checked)
            setToast("", false)
        } else {
            setToast(serialapp.lastError || "Send failed", true)
        }
    }

    function quickGroups() {
        var seen = { "All": true }
        var out = ["All"]
        for (var i = 0; i < quickSendModel.count; ++i) {
            var g = (quickSendModel.get(i).groupName || "General").trim()
            if (g === "") g = "General"
            if (!seen[g]) { seen[g] = true; out.push(g) }
        }
        return out
    }

    function quickItemVisible(item) {
        if (!item) return false
        var g = (item.groupName || "General").trim()
        if (quickGroupFilter !== "All" && g !== quickGroupFilter) return false
        var kw = quickSearchText.trim().toLowerCase()
        if (kw === "") return true
        return (item.title || "").toLowerCase().indexOf(kw) !== -1
               || (item.payload || "").toLowerCase().indexOf(kw) !== -1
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
            serialapp.refreshPorts()
            serialapp.setDtr(serialUiSettings.lastDtr)
            serialapp.setRts(serialUiSettings.lastRts)
        }
        if (logModel) {
            logModel.viewMode = serialUiSettings.lastRxViewMode || "ASCII"
            logModel.showTimestamp = serialUiSettings.lastShowTimestamp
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
        target: logModel
        function onCountChanged() {
            if (autoScrollLog && logModel && !logModel.paused && logModel.count > 0)
                Qt.callLater(function() { logListView.positionViewAtEnd() })
        }
        function onSearchHitsChanged() {
            if (logModel && logModel.currentHitRow >= 0)
                logListView.positionViewAtIndex(logModel.currentHitRow, ListView.Center)
        }
    }

    background: Rectangle { color: AppleTheme.windowBg }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12

        // ── 1. Connection Bar Card (Responsive Flow) ─────────
        AppleCard {
            Layout.fillWidth: true
            implicitHeight: portBarRow.implicitHeight + 20

            RowLayout {
                id: portBarRow
                anchors.fill: parent
                anchors.margins: 10
                anchors.leftMargin: 14
                anchors.rightMargin: 14
                spacing: 10

                Flow {
                    Layout.fillWidth: true
                    spacing: 8

                    Row {
                        spacing: 6
                        AppleComboBox {
                            id: portCombo
                            width: 215
                            enabled: !connected
                            model: serialapp ? serialapp.availablePortsDisplay : []
                        }
                        AppleButton {
                            variant: "secondary"
                            text: "Refresh"
                            enabled: !connected
                            onClicked: {
                                serialapp.refreshPorts()
                                setToast("Found " + serialapp.availablePorts.length + " port(s)", false)
                            }
                        }
                    }

                    Row {
                        spacing: 6
                        AppleComboBox {
                            id: baudCombo
                            width: 98
                            enabled: !connected
                            editable: true
                            model: ["9600", "19200", "38400", "57600", "115200", "230400", "460800", "921600", "1500000", "2000000"]
                            currentIndex: 4
                        }
                        AppleComboBox { id: dataBitsCombo; width: 52; enabled: !connected; model: ["8", "7", "6", "5"] }
                        AppleComboBox { id: stopBitsCombo; width: 52; enabled: !connected; model: ["1", "2"] }
                        AppleComboBox { id: parityCombo; width: 74; enabled: !connected; model: ["None", "Even", "Odd", "Space", "Mark"] }
                        AppleComboBox { id: flowCombo; width: 84; enabled: !connected; model: ["None", "Hardware", "Software"] }
                    }

                    Row {
                        spacing: 6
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

                AppleButton {
                    Layout.alignment: Qt.AlignTop
                    variant: connected ? "danger" : "primary"
                    text: connected ? "Disconnect" : "Connect"
                    Layout.preferredWidth: 104
                    onClicked: {
                        if (connected) {
                            serialapp.closePort()
                        } else {
                            var pName = currentPortName()
                            var baud = Number(baudCombo.editText || baudCombo.currentText)
                            if (pName === "") { setToast("No port selected", true); return }
                            if (!baud || baud <= 0) { setToast("Invalid baud rate", true); return }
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
                }
            }
        }

        // ── 2. Console Log Card ──────────────────────────────
        AppleCard {
            Layout.fillWidth: true
            Layout.fillHeight: true

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 14
                spacing: 10

                // Console Top Bar: Display Mode, Search & Filters (clean, uncluttered)
                Flow {
                    Layout.fillWidth: true
                    spacing: 8

                    // Group 1: Display Mode & Search
                    Row {
                        spacing: 6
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
                        AppleTextField {
                            width: 170
                            placeholderText: "Search console..."
                            onTextChanged: if (logModel) logModel.searchKeyword = text
                            Keys.onReturnPressed: if (logModel) logModel.nextSearchHit()
                        }
                        AppleButton {
                            variant: "ghost"; pill: false; implicitWidth: 26; text: "▲"
                            enabled: logModel && logModel.searchHitCount > 0
                            onClicked: logModel.prevSearchHit()
                        }
                        AppleButton {
                            variant: "ghost"; pill: false; implicitWidth: 26; text: "▼"
                            enabled: logModel && logModel.searchHitCount > 0
                            onClicked: logModel.nextSearchHit()
                        }
                        Label {
                            height: AppleTheme.controlHeight
                            verticalAlignment: Text.AlignVCenter
                            text: (logModel && logModel.searchHitCount > 0)
                                  ? ((logModel.searchCurrentIndex + 1) + "/" + logModel.searchHitCount)
                                  : "0/0"
                            font.family: AppleTheme.fontMono
                            font.pixelSize: 11
                            color: AppleTheme.textTertiary
                        }
                        AppleCheckBox {
                            text: "Aa"
                            checked: logModel ? logModel.searchCaseSensitive : false
                            onToggled: if (logModel) logModel.searchCaseSensitive = checked
                        }
                        AppleCheckBox {
                            text: "Word"
                            checked: logModel ? logModel.searchWholeWord : false
                            onToggled: if (logModel) logModel.searchWholeWord = checked
                        }
                    }

                    // Group 2: Tag & View Filters
                    Row {
                        spacing: 6
                        AppleCheckBox { text: "RX"; checked: logModel ? logModel.filterRx : true; onToggled: if (logModel) logModel.filterRx = checked }
                        AppleCheckBox { text: "TX"; checked: logModel ? logModel.filterTx : true; onToggled: if (logModel) logModel.filterTx = checked }
                        AppleCheckBox { text: "ERR"; checked: logModel ? logModel.filterErr : true; onToggled: if (logModel) logModel.filterErr = checked }
                        AppleCheckBox { text: "INFO"; checked: logModel ? logModel.filterInfo : true; onToggled: if (logModel) logModel.filterInfo = checked }
                        Rectangle {
                            width: 1; height: 16
                            anchors.verticalCenter: parent.verticalCenter
                            color: AppleTheme.hairline
                        }
                        AppleCheckBox {
                            text: "Time"
                            checked: logModel ? logModel.showTimestamp : true
                            onToggled: {
                                if (logModel) {
                                    logModel.showTimestamp = checked
                                    serialUiSettings.lastShowTimestamp = checked
                                }
                            }
                        }
                        AppleCheckBox { text: "Scroll"; checked: autoScrollLog; onToggled: autoScrollLog = checked }
                    }
                }

                // Virtualized Console View
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: AppleTheme.radiusMd
                    color: AppleTheme.logBg

                    ListView {
                        id: logListView
                        anchors.fill: parent
                        anchors.margins: 8
                        clip: true
                        model: logModel
                        spacing: 2
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        delegate: Rectangle {
                            width: logListView.width - 8
                            height: Math.max(24, lineRow.implicitHeight + 6)
                            radius: 6
                            color: model.isCurrentHit
                                   ? AppleTheme.searchCurrentBg
                                   : (model.isSearchHit
                                      ? AppleTheme.searchHitBg
                                      : (rMouse.containsMouse ? AppleTheme.surfaceHover : "transparent"))

                            MouseArea {
                                id: rMouse
                                anchors.fill: parent
                                hoverEnabled: true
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
                                anchors.leftMargin: 8
                                anchors.rightMargin: 8
                                spacing: 8

                                Label {
                                    visible: logModel && logModel.showTimestamp
                                    text: model.timestamp
                                    font.family: AppleTheme.fontMono
                                    font.pixelSize: AppleTheme.logFontSize - 1
                                    color: AppleTheme.textTertiary
                                    Layout.alignment: Qt.AlignTop
                                }

                                Rectangle {
                                    implicitWidth: 38
                                    implicitHeight: 18
                                    radius: 9
                                    Layout.alignment: Qt.AlignTop
                                    color: model.tag === "RX" ? AppleTheme.successTint
                                         : (model.tag === "TX" ? AppleTheme.accentTint
                                         : (model.tag === "ERR" ? AppleTheme.dangerTint : AppleTheme.purpleTint))
                                    Text {
                                        anchors.centerIn: parent
                                        text: model.tag
                                        font.family: AppleTheme.fontMono
                                        font.pixelSize: 10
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
                                    Layout.preferredWidth: 34
                                    horizontalAlignment: Text.AlignRight
                                    Layout.alignment: Qt.AlignTop
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: model.displayText
                                    font.family: AppleTheme.fontMono
                                    font.pixelSize: AppleTheme.logFontSize
                                    color: model.tag === "ERR" ? AppleTheme.danger : AppleTheme.textPrimary
                                    wrapMode: Text.WrapAnywhere
                                }
                            }
                        }

                        Label {
                            anchors.centerIn: parent
                            visible: logListView.count === 0
                            text: connected
                                  ? ("Listening on " + serialapp.activePort + " · " + serialapp.activeBaudRate + " bps")
                                  : "Choose a port above and click Connect."
                            font.family: AppleTheme.fontSans
                            font.pixelSize: 13
                            color: AppleTheme.textTertiary
                        }
                    }
                }

                // Console Bottom Bar: Telemetry on Left + Uniform Console Action Pills on Right
                Flow {
                    Layout.fillWidth: true
                    spacing: 8

                    Row {
                        spacing: 10
                        height: AppleTheme.controlHeight

                        AppleBadge {
                            anchors.verticalCenter: parent.verticalCenter
                            tone: connected ? "success" : "neutral"
                            showDot: true
                            text: connected ? (serialapp.activePort + " · " + serialapp.activeBaudRate) : "Disconnected"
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
                            width: Math.min(implicitWidth, 220)
                        }
                    }

                    Row {
                        spacing: 6

                        AppleButton {
                            variant: "secondary"
                            active: logModel && logModel.paused
                            text: (logModel && logModel.paused)
                                  ? ("Resume" + (logModel.pausedNewCount > 0 ? (" +" + logModel.pausedNewCount) : ""))
                                  : "Pause"
                            onClicked: if (logModel) logModel.paused = !logModel.paused
                        }
                        AppleButton {
                            variant: "secondary"
                            active: serialapp && serialapp.capturing
                            text: serialapp && serialapp.capturing ? "Stop Capture" : "Capture"
                            onClicked: {
                                if (serialapp.capturing) {
                                    serialapp.stopCapture()
                                    setToast("Capture stopped", false)
                                } else {
                                    triggerCaptureStart()
                                }
                            }
                        }
                        AppleButton {
                            variant: "secondary"
                            text: serialapp && serialapp.exporting ? "Exporting..." : "Export"
                            enabled: !serialapp || !serialapp.exporting
                            ToolTip.visible: hovered
                            ToolTip.text: "Export log (default " + (exportService ? exportService.defaultFormat : "TXT") + "; configure in Preferences)"
                            onClicked: triggerDirectExport()
                        }
                        AppleButton {
                            variant: "secondary"
                            text: "Copy"
                            onClicked: {
                                if (logModel && serialapp) {
                                    serialapp.copyToClipboard(logModel.allVisibleText(2000))
                                    setToast("Copied console output", false)
                                }
                            }
                        }
                        AppleButton {
                            variant: "secondary"
                            text: "Clear RX"
                            onClicked: if (serialapp) serialapp.clearLog()
                        }
                        AppleButton {
                            variant: "secondary"
                            text: "Reset Stats"
                            onClicked: if (serialapp) serialapp.resetStats()
                        }
                    }
                }
            }
        }

        // ── 3. Composer & Quick Send Card (Responsive) ───────
        AppleCard {
            Layout.fillWidth: true
            Layout.preferredHeight: quickToolsVisible ? Math.max(330, composerCol.implicitHeight + 28) : (sendOptFlow.implicitHeight + 90)

            ColumnLayout {
                id: composerCol
                anchors.fill: parent
                anchors.margins: 14
                spacing: 8

                // Send Options (Responsive Flow)
                Flow {
                    id: sendOptFlow
                    Layout.fillWidth: true
                    spacing: 8

                    Row {
                        spacing: 6
                        AppleCheckBox {
                            id: txHexMode
                            text: "HEX"
                            onToggled: serialUiSettings.lastTxHex = checked
                        }
                        AppleComboBox {
                            id: newlineCombo
                            width: 78
                            model: ["None", "CR", "LF", "CRLF"]
                            onActivated: serialUiSettings.lastNewlineIdx = currentIndex
                        }
                        AppleComboBox {
                            id: checksumCombo
                            width: 136
                            model: ["None", "CRC16-Modbus", "CRC16-Modbus-BE", "CRC16-CCITT", "Sum8", "XOR8"]
                            onActivated: serialUiSettings.lastChecksumIdx = currentIndex
                        }
                        AppleBadge {
                            visible: previewChecksum !== ""
                            tone: "accent"
                            text: "+" + previewChecksum
                        }
                        Label {
                            height: AppleTheme.controlHeight
                            verticalAlignment: Text.AlignVCenter
                            text: hexValid ? (Math.max(0, previewBytes) + " B") : "Invalid HEX"
                            font.family: AppleTheme.fontMono
                            font.pixelSize: 11
                            font.bold: !hexValid
                            color: hexValid ? AppleTheme.textTertiary : AppleTheme.danger
                        }
                    }

                    Row {
                        spacing: 6
                        AppleTextField {
                            id: intervalField
                            text: "200"
                            validator: IntValidator { bottom: 20; top: 600000 }
                            width: 66
                            horizontalAlignment: Text.AlignHCenter
                            onEditingFinished: serialUiSettings.lastLoopMs = Math.max(20, Number(text) || 200)
                        }
                        AppleButton {
                            variant: periodicSending ? "danger" : "secondary"
                            text: periodicSending ? "Stop Loop" : "Loop ms"
                            enabled: connected
                            onClicked: periodicSending = !periodicSending
                        }
                        AppleButton {
                            id: histBtn
                            variant: "secondary"
                            text: "History (" + sendHistory.length + ")"
                            enabled: sendHistory.length > 0
                            onClicked: histMenu.open()
                            Menu {
                                id: histMenu
                                y: -height
                                Repeater {
                                    model: sendHistory
                                    MenuItem {
                                        text: modelData.label
                                        onTriggered: {
                                            sendArea.text = modelData.text
                                            txHexMode.checked = modelData.asHex
                                        }
                                    }
                                }
                            }
                        }
                        AppleButton {
                            active: quickToolsVisible
                            text: quickToolsVisible ? "Hide Quick" : ("Quick Send (" + quickSendModel.count + ")")
                            onClicked: quickToolsVisible = !quickToolsVisible
                        }
                    }
                }

                // Multi-line Input + Uniform Pill Buttons
                RowLayout {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 48
                    spacing: 8

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        radius: AppleTheme.radiusMd
                        color: sendArea.activeFocus ? AppleTheme.inputFocusBg : AppleTheme.inputBg
                        border.width: (!hexValid || sendArea.activeFocus) ? 2 : 0
                        border.color: !hexValid ? AppleTheme.danger : AppleTheme.accent

                        ScrollView {
                            anchors.fill: parent
                            anchors.margins: 4
                            clip: true
                            TextArea {
                                id: sendArea
                                placeholderText: txHexMode.checked
                                                 ? "HEX payload, e.g. 01 03 00 00 00 02  (Ctrl+Enter to send)"
                                                 : "Enter message...  (Ctrl+Enter to send)"
                                placeholderTextColor: AppleTheme.textTertiary
                                color: AppleTheme.textPrimary
                                font.family: AppleTheme.fontMono
                                font.pixelSize: AppleTheme.logFontSize
                                wrapMode: TextEdit.Wrap
                                selectByMouse: true
                                background: null
                                Keys.onPressed: function(event) {
                                    if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                                        && (event.modifiers & Qt.ControlModifier)) {
                                        sendCurrentPayload(true)
                                        event.accepted = true
                                    }
                                }
                            }
                        }
                    }

                    AppleButton {
                        variant: "secondary"
                        text: "Clear TX"
                        Layout.alignment: Qt.AlignVCenter
                        onClicked: sendArea.text = ""
                    }
                    AppleButton {
                        variant: "primary"
                        text: "Send"
                        Layout.preferredWidth: 88
                        Layout.alignment: Qt.AlignVCenter
                        enabled: connected && hexValid
                        onClicked: sendCurrentPayload(true)
                    }
                }

                // Quick Send Manager
                ColumnLayout {
                    visible: quickToolsVisible
                    Layout.fillWidth: true
                    Layout.fillHeight: quickToolsVisible
                    spacing: 8

                    Rectangle { Layout.fillWidth: true; height: 1; color: AppleTheme.hairline }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        AppleComboBox {
                            Layout.preferredWidth: 92
                            model: quickGroups()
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
                            property bool shown: quickItemVisible(quickSendModel.get(index))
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
