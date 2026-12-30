import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import AppleTheme 1.0
import "qrc:/components"

Item {
    id: logViewRoot

    property var bleManager
    property bool collapsible: false
    property string collapseGlyph: "»"
    signal collapseRequested()

    property bool paused: false
    property int pausedCountSnapshot: 0
    property int pausedDroppedBase: 0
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
        if (!multiSelActive || multiSelMin < 0 || !bleManager || !bleManager.sessionLogs)
            return false
        var logs = bleManager.sessionLogs
        var lo = Math.max(0, multiSelMin)
        var hi = Math.min(logs.count - 1, multiSelMax)
        if (hi - lo + 1 > 5000)
            hi = lo + 4999
        var lines = []
        for (var i = lo; i <= hi; ++i) {
            var row = logs.get(i)
            if (!row) continue
            if (!rowMatches(i, row.direction, row.operation, row.status, row.payload))
                continue
            lines.push("[" + (row.timestamp || "") + "] [" + (row.direction || "") + "] "
                       + (row.operation || "") + " (" + (row.status || "") + "): " + (row.payload || ""))
        }
        clearMultiSelection()
        if (lines.length > 0) {
            bleManager.copyText(lines.join("\n"))
            return true
        }
        return false
    }

    Shortcut {
        sequence: StandardKey.Copy
        enabled: logViewRoot.visible && logViewRoot.multiSelActive && !bleLogFilterField.activeFocus
        onActivated: logViewRoot.copyMultiSelection()
    }

    Shortcut {
        sequence: "Escape"
        enabled: logViewRoot.visible && logViewRoot.multiSelActive
        onActivated: logViewRoot.clearMultiSelection()
    }
    readonly property int pendingPausedRows: {
        if (!paused || !bleManager) return 0
        var curTotal = bleManager.sessionLogs.count + (bleManager.droppedLogCount || 0)
        var baseTotal = pausedCountSnapshot + pausedDroppedBase
        return Math.max(0, curTotal - baseTotal)
    }
    property string keyword: ""
    property bool showRx: true
    property bool showTx: true
    property bool showEvent: true
    property bool showErrOnly: false

    function rowMatches(index, direction, operation, status, payload) {
        if (paused && bleManager) {
            var droppedSincePause = Math.max(0, (bleManager.droppedLogCount || 0) - pausedDroppedBase)
            var cutoff = Math.max(0, pausedCountSnapshot - droppedSincePause)
            if (index >= cutoff) return false
        }
        if (showErrOnly && status !== "ERROR") return false
        if (direction === "RX" && !showRx) return false
        if (direction === "TX" && !showTx) return false
        if (direction !== "RX" && direction !== "TX" && !showEvent) return false
        var kw = keyword.trim().toLowerCase()
        if (kw === "") return true
        return (payload || "").toLowerCase().indexOf(kw) !== -1
               || (operation || "").toLowerCase().indexOf(kw) !== -1
               || (status || "").toLowerCase().indexOf(kw) !== -1
    }

    function triggerExport(formatName) {
        if (!exportService || !bleManager) return
        var devName = (bleManager.selectedDevice && bleManager.selectedDevice.name) ? bleManager.selectedDevice.name : "session"
        var suggested = exportService.buildSuggestedFileName("ble", devName, formatName)
        var target = exportService.pickSaveFile("Export BLE Session Log (" + formatName + ")", suggested, formatName)
        if (target !== "") {
            var finalFmt = exportService.detectFormatFromPath(target, formatName)
            bleManager.exportLogs(finalFmt, target)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 5

        // Row 1: Title + Search + Collapse
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Label {
                text: qsTr("Session Log")
                font.family: AppleTheme.fontDisplay
                font.pixelSize: 15
                font.weight: Font.DemiBold
                color: AppleTheme.textPrimary
            }

            AppleTextField {
                id: bleLogFilterField
                Layout.fillWidth: true
                placeholderText: qsTr("Filter log...")
                text: keyword
                onTextChanged: keyword = text
            }

            AppleButton {
                visible: logViewRoot.collapsible
                variant: "ghost"
                pill: false
                implicitWidth: 26
                implicitHeight: AppleTheme.controlHeight
                text: logViewRoot.collapseGlyph
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Collapse Session Log")
                onClicked: logViewRoot.collapseRequested()
            }
        }

        // Row 2: Filter toggles & Actions (never clipped in side-by-side mode)
        Flickable {
            Layout.fillWidth: true
            Layout.preferredHeight: 30
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.HorizontalFlick
            contentWidth: Math.max(width, actionRow.implicitWidth + 4)
            contentHeight: height

            RowLayout {
                id: actionRow
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8

                AppleCheckBox { text: "RX"; checked: showRx; onToggled: showRx = checked }
                AppleCheckBox { text: "TX"; checked: showTx; onToggled: showTx = checked }
                AppleCheckBox { text: qsTr("Event"); checked: showEvent; onToggled: showEvent = checked }
                AppleCheckBox { text: qsTr("Err"); checked: showErrOnly; onToggled: showErrOnly = checked }

                Item { Layout.preferredWidth: 4 }

                AppleButton {
                    active: paused
                    implicitHeight: 26
                    text: paused
                          ? (qsTr("Resume") + (pendingPausedRows > 0 ? (" +" + pendingPausedRows) : ""))
                          : qsTr("Pause")
                    onClicked: {
                        if (!paused) {
                            pausedCountSnapshot = bleManager ? bleManager.sessionLogs.count : 0
                            pausedDroppedBase = bleManager ? (bleManager.droppedLogCount || 0) : 0
                            paused = true
                        } else {
                            paused = false
                            Qt.callLater(function() { logList.positionViewAtEnd() })
                        }
                    }
                }

                AppleButton {
                    implicitHeight: 26
                    text: "CSV"
                    enabled: bleManager && bleManager.sessionLogs.count > 0
                    onClicked: triggerExport("CSV")
                }
                AppleButton {
                    implicitHeight: 26
                    text: "JSON"
                    enabled: bleManager && bleManager.sessionLogs.count > 0
                    onClicked: triggerExport("JSON")
                }
                AppleButton {
                    variant: "ghost"
                    implicitHeight: 26
                    text: qsTr("Clear")
                    onClicked: {
                        logViewRoot.clearMultiSelection()
                        paused = false; pausedCountSnapshot = 0; pausedDroppedBase = 0
                        if (bleManager) bleManager.clearLogs()
                    }
                }
            }
        }

        // Log Console List (full-width payload, uniform zero-spacing for hidden rows)
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: AppleTheme.radiusMd
            color: AppleTheme.logBg

            ListView {
                id: logList
                anchors.fill: parent
                anchors.margins: 4
                clip: true
                interactive: false
                model: bleManager ? bleManager.sessionLogs : null
                spacing: 0
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                WheelHandler {
                    target: null
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                    onWheel: function(event) {
                        var dy = (event.pixelDelta && event.pixelDelta.y !== 0)
                                 ? event.pixelDelta.y
                                 : (event.angleDelta.y * 0.55)
                        if (dy === 0) return
                        var minY = logList.originY
                        var maxY = minY + Math.max(0, logList.contentHeight - logList.height)
                        logList.contentY = Math.max(minY, Math.min(maxY, logList.contentY - dy))
                        event.accepted = true
                    }
                }

                delegate: Item {
                    property bool shown: logViewRoot.rowMatches(index, direction, operation, status, payload)
                    readonly property bool isMultiSelected: shown && logViewRoot.multiSelActive
                                                            && index >= logViewRoot.multiSelMin
                                                            && index <= logViewRoot.multiSelMax
                    visible: shown
                    width: logList.width - 6
                    height: shown ? (entryCard.implicitHeight + 2) : 0

                    Rectangle {
                        id: entryCard
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.topMargin: 1
                        implicitHeight: entryCol.implicitHeight + 6
                        radius: 6
                        color: isMultiSelected
                               ? AppleTheme.logSelectionBg
                               : (bMouse.containsMouse ? AppleTheme.surfaceHover : "transparent")

                        Rectangle {
                            visible: isMultiSelected
                            anchors.left: parent.left
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            width: 2
                            radius: 1
                            color: AppleTheme.accent
                        }

                        MouseArea {
                            id: bMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            onPressed: function(mouse) {
                                if (mouse.button === Qt.RightButton) {
                                    if (logViewRoot.multiSelActive) {
                                        logViewRoot.copyMultiSelection()
                                        return
                                    }
                                    if (bleManager) {
                                        var sel = logViewRoot.selectedLogText
                                        bleManager.copyText(sel && sel.length > 0 ? sel : payload)
                                        logViewRoot.selectedLogText = ""
                                    }
                                    return
                                }
                                logViewRoot.selectedLogText = ""
                            }
                            onDoubleClicked: {
                                logViewRoot.clearMultiSelection()
                                if (bleManager) bleManager.copyText(payload)
                            }
                        }

                        ColumnLayout {
                            id: entryCol
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.leftMargin: 6
                            anchors.rightMargin: 6
                            anchors.topMargin: 3
                            spacing: 2

                            // Meta header line
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6

                                Label {
                                    text: timestamp
                                    font.family: AppleTheme.fontMono
                                    font.pixelSize: 10
                                    color: AppleTheme.textTertiary
                                }

                                Rectangle {
                                    implicitWidth: dirLbl.implicitWidth + 12
                                    implicitHeight: 17
                                    radius: 8.5
                                    color: direction === "RX" ? AppleTheme.successTint
                                         : (direction === "TX" ? AppleTheme.accentTint : AppleTheme.purpleTint)
                                    Text {
                                        id: dirLbl
                                        anchors.centerIn: parent
                                        text: direction
                                        font.family: AppleTheme.fontMono
                                        font.pixelSize: 9
                                        font.bold: true
                                        color: direction === "RX" ? AppleTheme.success
                                             : (direction === "TX" ? AppleTheme.accent : AppleTheme.purple)
                                    }
                                }

                                Label {
                                    text: operation
                                    font.family: AppleTheme.fontMono
                                    font.pixelSize: 11
                                    font.bold: true
                                    color: AppleTheme.textPrimary
                                }

                                Label {
                                    text: status
                                    font.family: AppleTheme.fontMono
                                    font.pixelSize: 10
                                    font.bold: true
                                    color: status === "OK" ? AppleTheme.success
                                         : (status === "INFO" ? AppleTheme.textSecondary
                                         : (status === "RUNNING" ? AppleTheme.warning : AppleTheme.danger))
                                }

                                Item { Layout.fillWidth: true }

                                AppleButton {
                                    visible: bMouse.containsMouse
                                    variant: "ghost"
                                    implicitHeight: 18
                                    font.pixelSize: 9
                                    text: qsTr("Copy")
                                    onClicked: if (bleManager) bleManager.copyText(payload)
                                }
                            }

                            // Full-width payload body (selectable + Ctrl+C / Right-Click / Double-Click copy)
                            TextEdit {
                                id: bleRowText
                                Layout.fillWidth: true
                                readOnly: true
                                selectByMouse: true
                                persistentSelection: true
                                padding: 0
                                selectedTextColor: logViewRoot.multiSelActive ? color : AppleTheme.textPrimary
                                selectionColor: logViewRoot.multiSelActive ? "transparent" : AppleTheme.logSelectionBg
                                text: payload
                                textFormat: TextEdit.PlainText
                                font.family: AppleTheme.fontMono
                                font.pixelSize: AppleTheme.logFontSize
                                color: status === "ERROR" ? AppleTheme.danger : AppleTheme.textPrimary
                                wrapMode: TextEdit.WrapAnywhere

                                readonly property int clearTick: logViewRoot.selClearTick
                                onClearTickChanged: if (selectedText.length > 0) deselect()

                                onSelectedTextChanged: {
                                    if (logViewRoot.multiSelActive) {
                                        if (selectedText.length > 0) deselect()
                                        return
                                    }
                                    if (selectedText && selectedText.length > 0)
                                        logViewRoot.selectedLogText = selectedText
                                }

                                Keys.onPressed: function(event) {
                                    if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_C) {
                                        if (logViewRoot.multiSelActive) {
                                            logViewRoot.copyMultiSelection()
                                            event.accepted = true
                                            return
                                        }
                                        var sel = bleRowText.selectedText || logViewRoot.selectedLogText
                                        if (sel && sel.length > 0 && bleManager) {
                                            bleManager.copyText(sel)
                                            bleRowText.deselect()
                                            logViewRoot.selectedLogText = ""
                                            event.accepted = true
                                        }
                                    } else if (event.key === Qt.Key_Escape && logViewRoot.multiSelActive) {
                                        logViewRoot.clearMultiSelection()
                                        event.accepted = true
                                    }
                                }

                                TapHandler {
                                    acceptedButtons: Qt.LeftButton
                                    onDoubleTapped: {
                                        if (bleManager) {
                                            logViewRoot.clearMultiSelection()
                                            bleManager.copyText(payload)
                                            bleRowText.deselect()
                                            logViewRoot.selectedLogText = ""
                                        }
                                    }
                                }

                                TapHandler {
                                    acceptedButtons: Qt.RightButton
                                    onTapped: {
                                        if (!bleManager) return
                                        if (logViewRoot.multiSelActive) {
                                            logViewRoot.copyMultiSelection()
                                            return
                                        }
                                        var sel = bleRowText.selectedText || logViewRoot.selectedLogText
                                        bleManager.copyText(sel && sel.length > 0 ? sel : payload)
                                        bleRowText.deselect()
                                        logViewRoot.selectedLogText = ""
                                    }
                                }
                            }
                        }

                        // Subtle bottom hairline separator
                        Rectangle {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8
                            height: 1
                            color: AppleTheme.hairline
                            opacity: 0.45
                        }
                    }
                }

                onCountChanged: { if (!paused && !logViewRoot.multiSelActive) Qt.callLater(function() { logList.positionViewAtEnd() }) }
            }

            // Above-ListView passive pointer overlay for cross-row drag & Shift+Click multi-line selection
            Item {
                id: bleRowSelectOverlay
                anchors.fill: logList
                anchors.rightMargin: 14
                z: 10

                Timer {
                    id: bleEdgeScrollTimer
                    interval: 35
                    repeat: true
                    property int dir: 0
                    onTriggered: {
                        if (!bleRowSelectHandler.active || !bleRowSelectHandler.dragSelecting || dir === 0) {
                            stop()
                            return
                        }
                        var minY = logList.originY
                        var maxY = minY + Math.max(0, logList.contentHeight - logList.height)
                        logList.contentY = Math.max(minY, Math.min(maxY, logList.contentY + dir * 20))
                        var probeY = dir < 0 ? 4 : Math.max(4, logList.height - 6)
                        var row = logList.indexAt(16, probeY + logList.contentY)
                        if (row >= 0)
                            logViewRoot.multiSelEnd = row
                    }
                }

                PointHandler {
                    id: bleRowSelectHandler
                    acceptedButtons: Qt.LeftButton
                    target: null
                    property int pressRow: -1
                    property bool dragSelecting: false

                    onActiveChanged: {
                        if (active) {
                            var hitX = Math.max(8, Math.min(logList.width - 18, point.position.x))
                            var row = logList.indexAt(hitX, point.position.y + logList.contentY)
                            if (row < 0) {
                                pressRow = -1
                                dragSelecting = false
                                logViewRoot.clearMultiSelection()
                                return
                            }
                            var shiftDown = (typeof windowAppearance !== "undefined" && windowAppearance)
                                            ? windowAppearance.isShiftPressed() : false
                            if (shiftDown && logViewRoot.multiSelAnchor >= 0) {
                                logViewRoot.multiSelEnd = row
                                logViewRoot.multiSelActive = true
                                pressRow = logViewRoot.multiSelAnchor
                                dragSelecting = true
                                logViewRoot.selectedLogText = ""
                                logViewRoot.selClearTick += 1
                            } else {
                                pressRow = row
                                dragSelecting = false
                                logViewRoot.multiSelActive = false
                                logViewRoot.multiSelAnchor = row
                                logViewRoot.multiSelEnd = row
                            }
                        } else {
                            dragSelecting = false
                            pressRow = -1
                            bleEdgeScrollTimer.stop()
                        }
                    }

                    onPointChanged: {
                        if (!active || pressRow < 0)
                            return
                        var py = point.position.y
                        var clampedY = Math.max(2, Math.min(logList.height - 2, py))
                        var hitX = Math.max(8, Math.min(logList.width - 18, point.position.x))
                        var row = logList.indexAt(hitX, clampedY + logList.contentY)
                        if (row >= 0 && (dragSelecting || row !== pressRow)) {
                            if (!dragSelecting) {
                                dragSelecting = true
                                logViewRoot.multiSelActive = true
                                logViewRoot.multiSelAnchor = pressRow
                                logViewRoot.selectedLogText = ""
                                logViewRoot.selClearTick += 1
                            }
                            logViewRoot.multiSelEnd = row
                        }
                        if (dragSelecting && (py < 16 || py > logList.height - 16)) {
                            bleEdgeScrollTimer.dir = py < 16 ? -1 : 1
                            if (!bleEdgeScrollTimer.running)
                                bleEdgeScrollTimer.start()
                        } else {
                            bleEdgeScrollTimer.stop()
                        }
                    }
                }
            }

            // Floating multi-line selection pill
            Rectangle {
                z: 20
                visible: logViewRoot.multiSelActive && logViewRoot.multiSelCount > 0
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.topMargin: 8
                anchors.rightMargin: 16
                implicitWidth: bleSelPillRow.implicitWidth + 16
                height: 24
                radius: 12
                color: AppleTheme.cardBg
                border.width: 1
                border.color: AppleTheme.accent

                RowLayout {
                    id: bleSelPillRow
                    anchors.centerIn: parent
                    spacing: 6

                    Label {
                        text: logViewRoot.multiSelCount + (logViewRoot.multiSelCount === 1 ? qsTr(" row") : qsTr(" rows"))
                        font.family: AppleTheme.fontMono
                        font.pixelSize: 10
                        font.bold: true
                        color: AppleTheme.accent
                    }
                    Label {
                        text: qsTr("Copy")
                        font.pixelSize: 10
                        font.bold: true
                        color: bleCopySelMouse.containsMouse ? AppleTheme.accent : AppleTheme.textPrimary
                        MouseArea {
                            id: bleCopySelMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: logViewRoot.copyMultiSelection()
                        }
                    }
                    Label {
                        text: "×"
                        font.pixelSize: 12
                        color: bleClearSelMouse.containsMouse ? AppleTheme.textPrimary : AppleTheme.textTertiary
                        MouseArea {
                            id: bleClearSelMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: logViewRoot.clearMultiSelection()
                        }
                    }
                }
            }
        }
    }
}
