import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore
import AppleTheme 1.0
import "qrc:/components"

ApplicationWindow {
    id: window
    visible: true
    width: 1320
    height: 820
    minimumWidth: 920
    minimumHeight: 600
    title: "EmbStation"
    color: AppleTheme.windowBg

    property string activeToolId: "serial"
    property string secondaryToolId: "ble"
    property bool splitEnabled: false
    property bool sidebarCollapsed: false
    property var loadedTools: ({})
    property var secondaryItems: []
    property var secondaryNames: []

    readonly property var activeToolInfo: toolRegistry ? toolRegistry.toolInfo(activeToolId) : ({})

    Settings {
        id: appUiSettings
        category: "WorkbenchV3"
        property int winX: -1
        property int winY: -1
        property int winWidth: 1320
        property int winHeight: 820
        property bool winMaximized: false
        property string lastToolId: "serial"
        property string lastSecondaryToolId: "ble"
        property bool lastSplitEnabled: false
        property bool lastSidebarCollapsed: false
        property bool darkMode: false
        property int logFontSize: 12
        property int serialMaxLogEntries: 10000
        property int serialFrameTimeoutMs: 25
        property int serialBatchFlushMs: 25
        property int bleConnectTimeoutMs: 12000
        property bool bleAutoReconnect: false
        property int bleReconnectIntervalMs: 3000
        property int bleMaxReconnectAttempts: 5
    }

    function markLoaded(toolId) {
        if (!toolId || loadedTools[toolId])
            return
        var next = Object.assign({}, loadedTools)
        next[toolId] = true
        loadedTools = next
    }

    function selectTool(toolId) {
        if (!toolRegistry || toolRegistry.indexOf(toolId) < 0)
            return
        if (splitEnabled && secondaryToolId === toolId) {
            // Swap panes smoothly if clicking the currently pinned secondary tool
            secondaryToolId = activeToolId
            appUiSettings.lastSecondaryToolId = secondaryToolId
        }
        activeToolId = toolId
        markLoaded(toolId)
        appUiSettings.lastToolId = toolId
    }

    function selectToolByIndex(idx) {
        if (!toolRegistry || idx < 0 || idx >= toolRegistry.count)
            return
        selectTool(toolRegistry.idAt(idx))
    }

    function pinSecondaryTool(toolId) {
        if (!toolRegistry || toolRegistry.indexOf(toolId) < 0)
            return
        if (toolId === activeToolId) {
            // Pick another available tool if user tries to split with same tool
            for (var i = 0; i < toolRegistry.count; ++i) {
                var candidate = toolRegistry.idAt(i)
                if (candidate !== activeToolId) {
                    toolId = candidate
                    break
                }
            }
        }
        secondaryToolId = toolId
        splitEnabled = true
        markLoaded(toolId)
        appUiSettings.lastSecondaryToolId = secondaryToolId
        appUiSettings.lastSplitEnabled = true
    }

    function toggleSplit() {
        if (splitEnabled) {
            splitEnabled = false
            appUiSettings.lastSplitEnabled = false
            return
        }
        var target = secondaryToolId
        if (!target || target === activeToolId || toolRegistry.indexOf(target) < 0) {
            for (var i = 0; i < toolRegistry.count; ++i) {
                var id = toolRegistry.idAt(i)
                if (id !== activeToolId) {
                    target = id
                    break
                }
            }
        }
        if (target && target !== activeToolId)
            pinSecondaryTool(target)
    }

    function refreshSecondaryChoices() {
        var items = []
        var names = []
        if (toolRegistry) {
            for (var i = 0; i < toolRegistry.count; ++i) {
                var info = toolRegistry.toolInfoAt(i)
                if (info.toolId !== activeToolId) {
                    items.push(info)
                    names.push(info.name)
                }
            }
        }
        secondaryItems = items
        secondaryNames = names
    }

    onActiveToolIdChanged: refreshSecondaryChoices()

    function syncNativeTitleBar() {
        if (typeof windowAppearance !== "undefined" && windowAppearance) {
            windowAppearance.applyTitleBarTheme(window, AppleTheme.dark,
                                                AppleTheme.headerBg, AppleTheme.textPrimary)
        }
    }

    function toggleTheme() {
        AppleTheme.dark = !AppleTheme.dark
        appUiSettings.darkMode = AppleTheme.dark
        syncNativeTitleBar()
    }

    function applyBackendSettings() {
        AppleTheme.dark = appUiSettings.darkMode
        AppleTheme.logFontSize = Math.max(10, Math.min(18, appUiSettings.logFontSize))
        syncNativeTitleBar()

        if (serialapp) {
            serialapp.logModel.maxEntries = appUiSettings.serialMaxLogEntries
            serialapp.setFrameTimeoutMs(appUiSettings.serialFrameTimeoutMs)
            serialapp.setBatchFlushMs(appUiSettings.serialBatchFlushMs)
        }
        if (bleapp) {
            bleapp.setConnectTimeoutMs(appUiSettings.bleConnectTimeoutMs)
            bleapp.setAutoReconnect(appUiSettings.bleAutoReconnect)
            bleapp.setReconnectIntervalMs(appUiSettings.bleReconnectIntervalMs)
            bleapp.setMaxReconnectAttempts(appUiSettings.bleMaxReconnectAttempts)
        }
    }

    function saveWindowGeometry() {
        if (window.visibility === Window.Maximized || window.visibility === Window.FullScreen)
            return
        if (window.width < 720 || window.height < 500)
            return
        appUiSettings.winX = window.x
        appUiSettings.winY = window.y
        appUiSettings.winWidth = window.width
        appUiSettings.winHeight = window.height
    }

    Component.onCompleted: {
        applyBackendSettings()
        Qt.callLater(syncNativeTitleBar)
        if (appUiSettings.winWidth >= 920) window.width = appUiSettings.winWidth
        if (appUiSettings.winHeight >= 600) window.height = appUiSettings.winHeight
        if (appUiSettings.winX >= 0) window.x = appUiSettings.winX
        if (appUiSettings.winY >= 0) window.y = appUiSettings.winY
        if (appUiSettings.winMaximized) window.showMaximized()

        sidebarCollapsed = appUiSettings.lastSidebarCollapsed
        var initialId = appUiSettings.lastToolId
        if (!toolRegistry || toolRegistry.indexOf(initialId) < 0)
            initialId = toolRegistry && toolRegistry.count > 0 ? toolRegistry.idAt(0) : ""
        activeToolId = initialId
        markLoaded(activeToolId)
        refreshSecondaryChoices()

        secondaryToolId = appUiSettings.lastSecondaryToolId
        if (appUiSettings.lastSplitEnabled && secondaryToolId && secondaryToolId !== activeToolId
            && toolRegistry && toolRegistry.indexOf(secondaryToolId) >= 0) {
            splitEnabled = true
            markLoaded(secondaryToolId)
        }
    }

    onWidthChanged: saveWindowGeometry()
    onHeightChanged: saveWindowGeometry()
    onXChanged: saveWindowGeometry()
    onYChanged: saveWindowGeometry()
    onVisibilityChanged: {
        appUiSettings.winMaximized = (window.visibility === Window.Maximized)
        if (!appUiSettings.winMaximized)
            saveWindowGeometry()
    }

    // ── Extensible Keyboard Shortcuts ────────────────────────
    Shortcut { sequence: "Ctrl+1"; onActivated: selectToolByIndex(0) }
    Shortcut { sequence: "Ctrl+2"; onActivated: selectToolByIndex(1) }
    Shortcut { sequence: "Ctrl+3"; onActivated: selectToolByIndex(2) }
    Shortcut { sequence: "Ctrl+4"; onActivated: selectToolByIndex(3) }
    Shortcut { sequence: "Ctrl+5"; onActivated: selectToolByIndex(4) }
    Shortcut { sequence: "Ctrl+6"; onActivated: selectToolByIndex(5) }
    Shortcut { sequence: "Ctrl+\\"; onActivated: toggleSplit() }
    Shortcut { sequence: "Ctrl+D"; onActivated: toggleTheme() }
    Shortcut { sequence: "Ctrl+,"; onActivated: settingsPopup.open() }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // ── Left macOS-Style Extensible Sidebar ──────────────
        SidebarNav {
            Layout.fillHeight: true
            registry: toolRegistry
            activeToolId: window.activeToolId
            secondaryToolId: window.secondaryToolId
            splitEnabled: window.splitEnabled
            collapsed: window.sidebarCollapsed
            onToolSelected: function(id) { window.selectTool(id) }
            onPinSecondaryRequested: function(id) { window.pinSecondaryTool(id) }
            onToggleCollapseRequested: {
                window.sidebarCollapsed = !window.sidebarCollapsed
                appUiSettings.lastSidebarCollapsed = window.sidebarCollapsed
            }
            onToggleThemeRequested: window.toggleTheme()
            onSettingsRequested: settingsPopup.open()
            onAboutRequested: aboutPopup.open()
        }

        // ── Right Main Stage ─────────────────────────────────
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // Apple-Style Minimal Top Bar
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 54
                color: AppleTheme.headerBg

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 20
                    anchors.rightMargin: 20
                    spacing: 12

                    ColumnLayout {
                        spacing: 0
                        Label {
                            text: activeToolInfo.name || "EmbStation"
                            font.family: AppleTheme.fontDisplay
                            font.pixelSize: 18
                            font.weight: Font.DemiBold
                            color: AppleTheme.textPrimary
                        }
                        Label {
                            text: activeToolInfo.description || ""
                            font.family: AppleTheme.fontSans
                            font.pixelSize: 11
                            color: AppleTheme.textSecondary
                        }
                    }

                    Item { Layout.fillWidth: true }

                    // Secondary Tool Picker (shown when Split View is enabled)
                    RowLayout {
                        visible: splitEnabled
                        spacing: 6
                        Label {
                            text: "Side Pane"
                            font.family: AppleTheme.fontSans
                            font.pixelSize: 11
                            color: AppleTheme.textSecondary
                        }
                        AppleComboBox {
                            id: splitPicker
                            Layout.preferredWidth: 160
                            model: window.secondaryNames
                            currentIndex: {
                                for (var i = 0; i < window.secondaryItems.length; ++i) {
                                    if (window.secondaryItems[i].toolId === window.secondaryToolId)
                                        return i
                                }
                                return 0
                            }
                            onActivated: function(idx) {
                                if (idx >= 0 && idx < window.secondaryItems.length)
                                    pinSecondaryTool(window.secondaryItems[idx].toolId)
                            }
                        }
                    }

                    AppleButton {
                        variant: splitEnabled ? "tinted" : "secondary"
                        text: splitEnabled ? "Exit Split" : "Split View"
                        ToolTip.visible: hovered
                        ToolTip.text: "View any two tools side-by-side (Ctrl+\\, or right-click any sidebar tool)"
                        onClicked: toggleSplit()
                    }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: AppleTheme.hairline
                }
            }

            // Extensible Multi-Tool Split Host (every opened tool stays alive!)
            SplitView {
                id: workspaceSplit
                Layout.fillWidth: true
                Layout.fillHeight: true
                orientation: Qt.Horizontal

                handle: Rectangle {
                    implicitWidth: 7
                    color: SplitHandle.pressed
                           ? AppleTheme.accent
                           : (SplitHandle.hovered ? AppleTheme.border : AppleTheme.hairline)
                }

                Repeater {
                    model: toolRegistry
                    delegate: Item {
                        id: toolPane
                        readonly property bool isPrimaryPane: model.toolId === window.activeToolId
                        readonly property bool isSecondaryPane: window.splitEnabled
                                                                && model.toolId === window.secondaryToolId
                                                                && model.toolId !== window.activeToolId
                        visible: isPrimaryPane || isSecondaryPane
                        SplitView.fillHeight: true
                        SplitView.fillWidth: !window.splitEnabled || isPrimaryPane
                        SplitView.preferredWidth: window.splitEnabled ? workspaceSplit.width * 0.5 : workspaceSplit.width
                        SplitView.minimumWidth: 380

                        Loader {
                            anchors.fill: parent
                            active: !!window.loadedTools[model.toolId]
                            source: model.qmlSource
                        }
                    }
                }
            }
        }
    }

    // ── Apple-Style Settings Modal ───────────────────────────
    Popup {
        id: settingsPopup
        anchors.centerIn: parent
        width: 560
        height: Math.min(window.height - 60, 680)
        modal: true
        focus: true
        padding: 24

        Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, AppleTheme.dark ? 0.55 : 0.25) }

        background: Rectangle {
            color: AppleTheme.cardBg
            border.color: AppleTheme.hairline
            border.width: 1
            radius: 18
        }

        onOpened: {
            if (typeof exportService !== "undefined" && exportService) {
                exportDirField.text = exportService.defaultDir
                exportPrefixField.text = exportService.filePrefix
                exportIncludePortSwitch.checked = exportService.includePortInName
                exportIncludeTsSwitch.checked = exportService.includeTimestamp
                var fIdx = ["TXT", "CSV", "JSON"].indexOf(exportService.defaultFormat)
                exportFormatSeg.currentIndex = fIdx >= 0 ? fIdx : 0
            }
        }

        contentItem: ColumnLayout {
            spacing: 14

            ColumnLayout {
                spacing: 2
                Label {
                    text: "Preferences"
                    font.family: AppleTheme.fontDisplay
                    font.pixelSize: 20
                    font.weight: Font.DemiBold
                    color: AppleTheme.textPrimary
                }
                Label {
                    text: "Appearance, export naming rules, and device connection defaults."
                    font.family: AppleTheme.fontSans
                    font.pixelSize: 12
                    color: AppleTheme.textSecondary
                }
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: AppleTheme.hairline }

            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                contentWidth: availableWidth

                ColumnLayout {
                    width: parent.width - 8
                    spacing: 14

                    // Appearance Section
                    Label {
                        text: "APPEARANCE"
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                        font.letterSpacing: 0.8
                        color: AppleTheme.textTertiary
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: "Dark Appearance"; color: AppleTheme.textPrimary; font.pixelSize: 13; Layout.fillWidth: true }
                        AppleSwitch {
                            checked: AppleTheme.dark
                            onToggled: {
                                AppleTheme.dark = checked
                                appUiSettings.darkMode = checked
                                window.syncNativeTitleBar()
                            }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: "Console Font Size"; color: AppleTheme.textPrimary; font.pixelSize: 13; Layout.fillWidth: true }
                        AppleSegmentedControl {
                            model: ["11", "12", "13", "14"]
                            currentIndex: Math.max(0, model.indexOf(String(AppleTheme.logFontSize)))
                            onSelected: function(idx, txt) {
                                var sz = Number(txt)
                                AppleTheme.logFontSize = sz
                                appUiSettings.logFontSize = sz
                            }
                        }
                    }

                    Rectangle { Layout.fillWidth: true; height: 1; color: AppleTheme.hairline }

                    // Export Section
                    Label {
                        text: "EXPORT & FILE NAMING"
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                        font.letterSpacing: 0.8
                        color: AppleTheme.textTertiary
                    }
                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 14
                        rowSpacing: 10

                        Label { text: "Default Folder"; color: AppleTheme.textSecondary; font.pixelSize: 12 }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            AppleTextField {
                                id: exportDirField
                                Layout.fillWidth: true
                                placeholderText: "Last used folder..."
                            }
                            AppleButton {
                                variant: "secondary"
                                text: "Browse"
                                onClicked: {
                                    if (typeof exportService !== "undefined" && exportService) {
                                        var picked = exportService.pickDirectory("Choose Default Export Folder", exportDirField.text)
                                        if (picked !== "") exportDirField.text = picked
                                    }
                                }
                            }
                        }

                        Label { text: "Default Format"; color: AppleTheme.textSecondary; font.pixelSize: 12 }
                        AppleSegmentedControl {
                            id: exportFormatSeg
                            model: ["TXT", "CSV", "JSON"]
                            currentIndex: 0
                        }

                        Label { text: "Filename Prefix"; color: AppleTheme.textSecondary; font.pixelSize: 12 }
                        AppleTextField {
                            id: exportPrefixField
                            Layout.fillWidth: true
                            text: "serial"
                            placeholderText: "e.g. serial / uart / esp32"
                        }

                        Label { text: "Include Port & Baud"; color: AppleTheme.textSecondary; font.pixelSize: 12 }
                        AppleSwitch { id: exportIncludePortSwitch; checked: true }

                        Label { text: "Include Timestamp"; color: AppleTheme.textSecondary; font.pixelSize: 12 }
                        AppleSwitch { id: exportIncludeTsSwitch; checked: true }
                    }

                    Label {
                        Layout.fillWidth: true
                        font.family: AppleTheme.fontMono
                        font.pixelSize: 11
                        color: AppleTheme.accent
                        elide: Text.ElideMiddle
                        text: {
                            var p = (exportPrefixField.text || "serial").trim()
                            var parts = [p === "" ? "serial" : p]
                            if (exportIncludePortSwitch.checked) parts.push("COM5_115200")
                            if (exportIncludeTsSwitch.checked) parts.push(Qt.formatDateTime(new Date(), "yyyyMMdd_HHmmss"))
                            var ext = ["txt", "csv", "json"][exportFormatSeg.currentIndex] || "txt"
                            return "Preview: " + parts.join("_") + "." + ext
                        }
                    }

                    Rectangle { Layout.fillWidth: true; height: 1; color: AppleTheme.hairline }

                    // Serial Section
                    Label {
                        text: "SERIAL ENGINE"
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                        font.letterSpacing: 0.8
                        color: AppleTheme.textTertiary
                    }
                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 14
                        rowSpacing: 10

                        Label { text: "RX Frame Idle Flush (ms)"; color: AppleTheme.textSecondary; font.pixelSize: 12 }
                        AppleTextField {
                            id: frameTimeoutField
                            Layout.fillWidth: true
                            text: String(appUiSettings.serialFrameTimeoutMs)
                            validator: IntValidator { bottom: 5; top: 500 }
                        }

                        Label { text: "UI Batch Flush Interval (ms)"; color: AppleTheme.textSecondary; font.pixelSize: 12 }
                        AppleTextField {
                            id: batchFlushField
                            Layout.fillWidth: true
                            text: String(appUiSettings.serialBatchFlushMs)
                            validator: IntValidator { bottom: 16; top: 100 }
                        }

                        Label { text: "Ring Buffer Capacity (rows)"; color: AppleTheme.textSecondary; font.pixelSize: 12 }
                        AppleTextField {
                            id: maxEntriesField
                            Layout.fillWidth: true
                            text: String(appUiSettings.serialMaxLogEntries)
                            validator: IntValidator { bottom: 500; top: 100000 }
                        }
                    }

                    Rectangle { Layout.fillWidth: true; height: 1; color: AppleTheme.hairline }

                    // BLE Section
                    Label {
                        text: "BLUETOOTH LE"
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                        font.letterSpacing: 0.8
                        color: AppleTheme.textTertiary
                    }
                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 14
                        rowSpacing: 10

                        Label { text: "Auto-Reconnect on Drop"; color: AppleTheme.textSecondary; font.pixelSize: 12 }
                        AppleSwitch {
                            id: bleAutoReconnectSwitch
                            checked: appUiSettings.bleAutoReconnect
                        }

                        Label { text: "Connection Timeout (ms)"; color: AppleTheme.textSecondary; font.pixelSize: 12 }
                        AppleTextField {
                            id: bleTimeoutField
                            Layout.fillWidth: true
                            text: String(appUiSettings.bleConnectTimeoutMs)
                            validator: IntValidator { bottom: 3000; top: 60000 }
                        }

                        Label { text: "Reconnect Interval / Max Retries"; color: AppleTheme.textSecondary; font.pixelSize: 12 }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            AppleTextField {
                                id: bleReconnectIntervalField
                                Layout.fillWidth: true
                                text: String(appUiSettings.bleReconnectIntervalMs)
                                validator: IntValidator { bottom: 1000; top: 60000 }
                            }
                            AppleTextField {
                                id: bleMaxRetriesField
                                Layout.preferredWidth: 70
                                text: String(appUiSettings.bleMaxReconnectAttempts)
                                validator: IntValidator { bottom: 1; top: 50 }
                            }
                        }
                    }

                    Label {
                        text: "Shortcuts: Ctrl+1..5 Switch Tools · Ctrl+\\ Split View · Ctrl+D Appearance · Ctrl+Enter Send"
                        font.pixelSize: 11
                        color: AppleTheme.textTertiary
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                AppleButton {
                    variant: "secondary"
                    text: "Cancel"
                    onClicked: settingsPopup.close()
                }
                AppleButton {
                    variant: "primary"
                    text: "Done"
                    onClicked: {
                        appUiSettings.serialFrameTimeoutMs = Math.max(5, Number(frameTimeoutField.text) || 25)
                        appUiSettings.serialBatchFlushMs = Math.max(16, Number(batchFlushField.text) || 25)
                        appUiSettings.serialMaxLogEntries = Math.max(500, Number(maxEntriesField.text) || 10000)
                        appUiSettings.bleConnectTimeoutMs = Math.max(3000, Number(bleTimeoutField.text) || 12000)
                        appUiSettings.bleAutoReconnect = bleAutoReconnectSwitch.checked
                        appUiSettings.bleReconnectIntervalMs = Math.max(1000, Number(bleReconnectIntervalField.text) || 3000)
                        appUiSettings.bleMaxReconnectAttempts = Math.max(1, Number(bleMaxRetriesField.text) || 5)
                        if (typeof exportService !== "undefined" && exportService) {
                            if (exportDirField.text.trim() !== "")
                                exportService.defaultDir = exportDirField.text.trim()
                            exportService.filePrefix = exportPrefixField.text
                            exportService.defaultFormat = ["TXT", "CSV", "JSON"][exportFormatSeg.currentIndex] || "TXT"
                            exportService.includePortInName = exportIncludePortSwitch.checked
                            exportService.includeTimestamp = exportIncludeTsSwitch.checked
                        }
                        applyBackendSettings()
                        settingsPopup.close()
                    }
                }
            }
        }
    }

    // ── Apple-Style About Modal ──────────────────────────────
    Popup {
        id: aboutPopup
        anchors.centerIn: parent
        width: 400
        modal: true
        padding: 28

        Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, AppleTheme.dark ? 0.55 : 0.25) }

        background: Rectangle {
            color: AppleTheme.cardBg
            border.color: AppleTheme.hairline
            border.width: 1
            radius: 18
        }

        contentItem: ColumnLayout {
            spacing: 10

            Image {
                source: "qrc:/icons/app.png"
                Layout.preferredWidth: 52
                Layout.preferredHeight: 52
                Layout.alignment: Qt.AlignHCenter
                fillMode: Image.PreserveAspectFit
                smooth: true
            }

            Label {
                text: "EmbStation"
                font.family: AppleTheme.fontDisplay
                font.pixelSize: 20
                font.weight: Font.DemiBold
                color: AppleTheme.textPrimary
                Layout.alignment: Qt.AlignHCenter
            }

            Label {
                text: "Version " + (typeof appVersion !== "undefined" ? appVersion : "3.0.0")
                font.pixelSize: 12
                color: AppleTheme.textSecondary
                Layout.alignment: Qt.AlignHCenter
            }

            Label {
                text: "Embedded Workstation — Extensible desktop suite for BLE GATT, High-Throughput Serial, Firmware Diff, Protocol & Crypto Inspection."
                font.pixelSize: 12
                color: AppleTheme.textSecondary
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: AppleTheme.hairline }

            Label {
                text: "Build: " + (typeof buildStamp !== "undefined" ? buildStamp : "unknown") + "  ·  Qt " + (typeof qtVersion !== "undefined" ? qtVersion : "")
                font.pixelSize: 11
                color: AppleTheme.textTertiary
                Layout.alignment: Qt.AlignHCenter
            }

            AppleButton {
                variant: "primary"
                text: "Done"
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: 6
                onClicked: aboutPopup.close()
            }
        }
    }
}
