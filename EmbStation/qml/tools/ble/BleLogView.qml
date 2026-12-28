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
                    onClicked: { paused = false; pausedCountSnapshot = 0; pausedDroppedBase = 0; if (bleManager) bleManager.clearLogs() }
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
                model: bleManager ? bleManager.sessionLogs : null
                spacing: 0
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                delegate: Item {
                    property bool shown: logViewRoot.rowMatches(index, direction, operation, status, payload)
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
                        color: bMouse.containsMouse ? AppleTheme.surfaceHover : "transparent"

                        MouseArea {
                            id: bMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onDoubleClicked: if (bleManager) bleManager.copyText(payload)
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
                                selectedTextColor: "#FFFFFF"
                                selectionColor: AppleTheme.accent
                                text: payload
                                textFormat: TextEdit.PlainText
                                font.family: AppleTheme.fontMono
                                font.pixelSize: AppleTheme.logFontSize
                                color: status === "ERROR" ? AppleTheme.danger : AppleTheme.textPrimary
                                wrapMode: TextEdit.WrapAnywhere

                                onSelectedTextChanged: {
                                    if (selectedText && selectedText.length > 0)
                                        logViewRoot.selectedLogText = selectedText
                                }

                                Keys.onPressed: function(event) {
                                    if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_C) {
                                        var sel = bleRowText.selectedText || logViewRoot.selectedLogText
                                        if (sel && sel.length > 0 && bleManager) {
                                            bleManager.copyText(sel)
                                            bleRowText.deselect()
                                            logViewRoot.selectedLogText = ""
                                            event.accepted = true
                                        }
                                    }
                                }

                                TapHandler {
                                    acceptedButtons: Qt.LeftButton
                                    onDoubleTapped: {
                                        if (bleManager) {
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

                onCountChanged: { if (!paused) Qt.callLater(function() { logList.positionViewAtEnd() }) }
            }
        }
    }
}
