import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore
import AppleTheme 1.0
import "qrc:/components"

ApplicationWindow {
    id: window
    visible: false
    width: 1320
    height: 820
    minimumWidth: splitEnabled ? 1160 : 960
    minimumHeight: 640
    title: "EmbStation"
    color: AppleTheme.windowBg

    property bool geometryReady: false
    property string activeToolId: "serial"
    property string secondaryToolId: "ble"
    property bool splitEnabled: false
    property int focusedSplitPane: 0 // 0 = left/primary, 1 = right/secondary
    readonly property string focusedToolId: (splitEnabled && focusedSplitPane === 1) ? secondaryToolId : activeToolId
    property bool sidebarCollapsed: false
    property var loadedTools: ({})
    property var reloadVersions: ({})
    property var secondaryItems: []
    property var secondaryNames: []
    property var allToolsSnapshot: []

    readonly property string _langRev: (typeof i18n !== "undefined" && i18n) ? i18n.effectiveLanguage : ""
    readonly property var activeToolInfo: (toolRegistry && _langRev !== undefined) ? toolRegistry.toolInfo(activeToolId) : ({})
    readonly property var secondaryToolInfo: (toolRegistry && _langRev !== undefined) ? toolRegistry.toolInfo(secondaryToolId) : ({})

    Settings {
        id: appUiSettings
        category: "WorkbenchV3"
        property bool hasWinPos: false
        property int winX: -1
        property int winY: -1
        property int winWidth: 1320
        property int winHeight: 820
        property bool winMaximized: false
        property string lastToolId: "serial"
        property string lastSecondaryToolId: "ble"
        property bool lastSplitEnabled: false
        property real splitSecondaryRatio: 0.5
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

    function refreshAllToolsSnapshot() {
        allToolsSnapshot = toolRegistry ? toolRegistry.allTools() : []
    }

    function markLoaded(toolId) {
        if (!toolId || loadedTools[toolId])
            return
        var next = Object.assign({}, loadedTools)
        next[toolId] = true
        loadedTools = next
        if (typeof pluginManager !== "undefined" && pluginManager)
            pluginManager.onToolActivated(toolId)
    }

    function markUnloaded(toolId) {
        if (!toolId || !loadedTools[toolId])
            return
        var next = Object.assign({}, loadedTools)
        delete next[toolId]
        loadedTools = next
    }

    function bumpReload(toolId) {
        markUnloaded(toolId)
        var rv = Object.assign({}, reloadVersions)
        rv[toolId] = (rv[toolId] || 0) + 1
        reloadVersions = rv
        Qt.callLater(function() { markLoaded(toolId) })
    }

    function selectTool(toolId) {
        if (!toolRegistry || toolRegistry.indexOf(toolId) < 0)
            return
        if (splitEnabled && secondaryToolId === toolId) {
            // Already open in right split pane — switch active focus & highlight to right pane without swapping!
            focusedSplitPane = 1
            secondaryFocusPulse.restart()
            if (typeof pluginManager !== "undefined" && pluginManager)
                pluginManager.onToolActivated(toolId)
            return
        }
        if (splitEnabled && activeToolId === toolId) {
            focusedSplitPane = 0
            primaryFocusPulse.restart()
            if (typeof pluginManager !== "undefined" && pluginManager)
                pluginManager.onToolActivated(toolId)
            return
        }
        var prevId = activeToolId
        activeToolId = toolId
        focusedSplitPane = 0
        if (splitEnabled)
            primaryFocusPulse.restart()
        markLoaded(toolId)
        if (typeof pluginManager !== "undefined" && pluginManager) {
            if (prevId && prevId !== toolId)
                pluginManager.onToolDeactivated(prevId)
            pluginManager.onToolActivated(toolId)
        }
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
            if (splitEnabled) {
                focusedSplitPane = 0
                primaryFocusPulse.restart()
                return
            }
            // Pick another available tool if user tries to enter split with same tool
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
        focusedSplitPane = 1
        markLoaded(toolId)
        secondaryFocusPulse.restart()
        syncSplitPicker()
        appUiSettings.lastSecondaryToolId = secondaryToolId
        appUiSettings.lastSplitEnabled = true
    }

    function syncSplitPicker() {
        if (typeof splitPicker === "undefined" || !splitPicker)
            return
        for (var i = 0; i < window.secondaryItems.length; ++i) {
            if (window.secondaryItems[i].toolId === window.secondaryToolId) {
                if (splitPicker.currentIndex !== i)
                    splitPicker.currentIndex = i
                return
            }
        }
    }

    function toggleSplit() {
        if (splitEnabled) {
            splitEnabled = false
            focusedSplitPane = 0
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
        Qt.callLater(syncSplitPicker)
    }

    onActiveToolIdChanged: refreshSecondaryChoices()
    onSecondaryToolIdChanged: Qt.callLater(syncSplitPicker)
    onSplitEnabledChanged: Qt.callLater(syncSplitPicker)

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
        if (typeof sshapp !== "undefined" && sshapp) {
            sshapp.logModel.maxEntries = appUiSettings.serialMaxLogEntries
        }
        if (bleapp) {
            bleapp.setConnectTimeoutMs(appUiSettings.bleConnectTimeoutMs)
            bleapp.setAutoReconnect(appUiSettings.bleAutoReconnect)
            bleapp.setReconnectIntervalMs(appUiSettings.bleReconnectIntervalMs)
            bleapp.setMaxReconnectAttempts(appUiSettings.bleMaxReconnectAttempts)
        }
    }

    function saveWindowGeometry(syncNow) {
        if (!window.geometryReady)
            return
        if (window.visibility === Window.Maximized) {
            appUiSettings.winMaximized = true
            if (syncNow) appUiSettings.sync()
            return
        }
        if (window.visibility !== Window.Windowed)
            return
        appUiSettings.winMaximized = false
        if (window.width >= 720 && window.height >= 500) {
            appUiSettings.winX = Math.round(window.x)
            appUiSettings.winY = Math.round(window.y)
            appUiSettings.hasWinPos = true
            appUiSettings.winWidth = Math.round(window.width)
            appUiSettings.winHeight = Math.round(window.height)
        }
        if (syncNow)
            appUiSettings.sync()
    }

    Timer {
        id: geometrySaveTimer
        interval: 250
        repeat: false
        onTriggered: window.saveWindowGeometry(true)
    }

    Timer {
        id: geometryReadyTimer
        interval: 300
        repeat: false
        onTriggered: window.geometryReady = true
    }

    Component.onCompleted: {
        // Snapshot persisted geometry BEFORE anything modifies window state
        var savedW = appUiSettings.winWidth
        var savedH = appUiSettings.winHeight
        var savedX = appUiSettings.winX
        var savedY = appUiSettings.winY
        var savedHasPos = appUiSettings.hasWinPos || (savedX >= 0 && savedY >= 0)
        var savedMax = appUiSettings.winMaximized

        applyBackendSettings()

        sidebarCollapsed = appUiSettings.lastSidebarCollapsed
        var initialId = appUiSettings.lastToolId
        if (!toolRegistry || toolRegistry.indexOf(initialId) < 0)
            initialId = toolRegistry && toolRegistry.count > 0 ? toolRegistry.idAt(0) : ""
        activeToolId = initialId
        markLoaded(activeToolId)
        refreshSecondaryChoices()
        refreshAllToolsSnapshot()

        secondaryToolId = appUiSettings.lastSecondaryToolId
        if (appUiSettings.lastSplitEnabled && secondaryToolId && secondaryToolId !== activeToolId
            && toolRegistry && toolRegistry.indexOf(secondaryToolId) >= 0) {
            splitEnabled = true
            markLoaded(secondaryToolId)
        }

        // Restore window size & position cleanly before showing
        var availW = Screen.desktopAvailableWidth
        var availH = Screen.desktopAvailableHeight
        var targetW = Math.max(window.minimumWidth, savedW >= 720 ? savedW : 1320)
        var targetH = Math.max(window.minimumHeight, savedH >= 500 ? savedH : 820)
        if (availW >= window.minimumWidth)
            targetW = Math.min(targetW, availW)
        if (availH >= window.minimumHeight)
            targetH = Math.min(targetH, availH)

        window.width = targetW
        window.height = targetH

        if (savedHasPos) {
            var vx = Screen.virtualX
            var vy = Screen.virtualY
            var vw = Math.max(availW, 1920) * 4
            var vh = Math.max(availH, 1080) * 4
            if (savedX >= vx - targetW + 80 && savedX <= vx + vw
                && savedY >= vy - 40 && savedY <= vy + vh) {
                window.x = savedX
                window.y = savedY
            }
        }

        if (savedMax) {
            window.showMaximized()
        } else {
            window.visible = true
        }

        Qt.callLater(syncNativeTitleBar)
        geometryReadyTimer.start()
    }

    onWidthChanged: if (geometryReady) geometrySaveTimer.restart()
    onHeightChanged: if (geometryReady) geometrySaveTimer.restart()
    onXChanged: if (geometryReady) geometrySaveTimer.restart()
    onYChanged: if (geometryReady) geometrySaveTimer.restart()
    onVisibilityChanged: {
        if (!geometryReady)
            return
        if (window.visibility === Window.Maximized || window.visibility === Window.Windowed)
            geometrySaveTimer.restart()
    }
    onClosing: {
        geometrySaveTimer.stop()
        saveWindowGeometry(true)
    }

    function setSidebarCollapsed(collapsedState) {
        window.sidebarCollapsed = collapsedState
        appUiSettings.lastSidebarCollapsed = collapsedState
    }

    // ── Extensible Keyboard Shortcuts ────────────────────────
    Shortcut { sequence: "Ctrl+1"; onActivated: selectToolByIndex(0) }
    Shortcut { sequence: "Ctrl+2"; onActivated: selectToolByIndex(1) }
    Shortcut { sequence: "Ctrl+3"; onActivated: selectToolByIndex(2) }
    Shortcut { sequence: "Ctrl+4"; onActivated: selectToolByIndex(3) }
    Shortcut { sequence: "Ctrl+5"; onActivated: selectToolByIndex(4) }
    Shortcut { sequence: "Ctrl+6"; onActivated: selectToolByIndex(5) }
    Shortcut { sequence: "Ctrl+7"; onActivated: selectToolByIndex(6) }
    Shortcut { sequence: "Ctrl+8"; onActivated: selectToolByIndex(7) }
    Shortcut { sequence: "Ctrl+9"; onActivated: selectToolByIndex(8) }
    Shortcut { sequence: "Ctrl+Tab"; context: Qt.ApplicationShortcut; onActivated: toggleSplit() }
    Shortcut { sequence: "Ctrl+\\"; context: Qt.ApplicationShortcut; onActivated: toggleSplit() }
    Shortcut {
        sequence: "Ctrl+D"
        enabled: !(window.activeFocusItem && window.activeFocusItem.objectName === "sshTerminalKeySink")
        onActivated: toggleTheme()
    }
    function openSettingsModal() {
        settingsPopupLoader.active = true
        if (settingsPopupLoader.item)
            settingsPopupLoader.item.open()
    }
    function openAboutModal() {
        aboutPopupLoader.active = true
        if (aboutPopupLoader.item)
            aboutPopupLoader.item.open()
    }
    function openPluginModal() {
        window.refreshAllToolsSnapshot()
        pluginPopupLoader.active = true
        if (pluginPopupLoader.item)
            pluginPopupLoader.item.open()
    }
    function openMcpModal() {
        mcpPopupLoader.active = true
        if (mcpPopupLoader.item)
            mcpPopupLoader.item.open()
    }

    Shortcut { sequence: "Ctrl+,"; onActivated: window.openSettingsModal() }

    Connections {
        target: (typeof mcpServer !== "undefined" && mcpServer) ? mcpServer : null
        function onSwitchToolRequested(toolId, asSplit) {
            if (asSplit)
                window.pinSecondaryTool(toolId)
            else
                window.selectTool(toolId)
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // ── Left macOS-Style Extensible Sidebar ──────────────
        SidebarNav {
            id: sidebarNav
            Layout.fillHeight: true
            registry: toolRegistry
            activeToolId: window.activeToolId
            secondaryToolId: window.secondaryToolId
            focusedToolId: window.focusedToolId
            splitEnabled: window.splitEnabled
            collapsed: window.sidebarCollapsed
            onToolSelected: function(id) { window.selectTool(id) }
            onPinSecondaryRequested: function(id) { window.pinSecondaryTool(id) }
            onToggleCollapseRequested: window.setSidebarCollapsed(!window.sidebarCollapsed)
            onToggleThemeRequested: window.toggleTheme()
            onSettingsRequested: window.openSettingsModal()
            onAboutRequested: window.openAboutModal()
            onManagePluginsRequested: window.openPluginModal()
        }

        // ── Right Main Stage ─────────────────────────────────
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // Apple-Style Ultra-Slim Top Bar (shows aligned left + right titles in Split View)
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: AppleTheme.toolbarHeight
                color: AppleTheme.headerBg

                RowLayout {
                    anchors.fill: parent
                    spacing: 0

                    // Left / Primary Pane Header (exact width of primarySlot in Split View)
                    Item {
                        Layout.preferredWidth: splitEnabled ? Math.max(120, primarySlot.width) : -1
                        Layout.fillWidth: !splitEnabled
                        Layout.fillHeight: true
                        clip: true

                        MouseArea {
                            anchors.fill: parent
                            enabled: splitEnabled
                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: {
                                window.focusedSplitPane = 0
                                primaryFocusPulse.restart()
                            }
                        }

                        Label {
                            anchors.left: parent.left
                            anchors.leftMargin: 8
                            anchors.right: parent.right
                            anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            text: activeToolInfo.name || "EmbStation"
                            font.family: AppleTheme.fontDisplay
                            font.pixelSize: 14
                            font.weight: Font.DemiBold
                            color: (!splitEnabled || focusedSplitPane === 0) ? AppleTheme.textPrimary : AppleTheme.textSecondary
                            elide: Text.ElideRight
                        }

                        // Active split pane accent underline
                        Rectangle {
                            visible: splitEnabled && focusedSplitPane === 0
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            height: 2
                            color: AppleTheme.accent
                        }
                    }

                    // Divider aligned directly above the SplitView handle
                    Item {
                        visible: splitEnabled
                        Layout.preferredWidth: 5
                        Layout.fillHeight: true
                        Rectangle {
                            anchors.centerIn: parent
                            width: 1
                            height: parent.height
                            color: AppleTheme.hairline
                        }
                    }

                    // Right / Secondary Pane Header + Global Actions
                    Item {
                        Layout.fillWidth: splitEnabled
                        Layout.preferredWidth: splitEnabled ? -1 : rightHeaderRow.implicitWidth + 8
                        Layout.fillHeight: true

                        RowLayout {
                            id: rightHeaderRow
                            anchors.fill: parent
                            anchors.leftMargin: splitEnabled ? 8 : 0
                            anchors.rightMargin: 8
                            spacing: 6

                            Label {
                                visible: splitEnabled
                                text: secondaryToolInfo.name || ""
                                font.family: AppleTheme.fontDisplay
                                font.pixelSize: 14
                                font.weight: Font.DemiBold
                                color: focusedSplitPane === 1 ? AppleTheme.textPrimary : AppleTheme.textSecondary
                                elide: Text.ElideRight
                                Layout.maximumWidth: 200

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        window.focusedSplitPane = 1
                                        secondaryFocusPulse.restart()
                                    }
                                }
                            }

                            Item {
                                visible: splitEnabled
                                Layout.fillWidth: true
                            }

                            // Secondary Tool Picker (shown when Split View is enabled)
                            RowLayout {
                                visible: splitEnabled
                                spacing: 6
                                Label {
                                    text: qsTr("Side Pane")
                                    font.family: AppleTheme.fontSans
                                    font.pixelSize: 11
                                    color: AppleTheme.textSecondary
                                }
                                AppleComboBox {
                                    id: splitPicker
                                    Layout.preferredWidth: 150
                                    model: window.secondaryNames
                                    onActivated: function(idx) {
                                        if (idx >= 0 && idx < window.secondaryItems.length)
                                            pinSecondaryTool(window.secondaryItems[idx].toolId)
                                    }
                                }
                            }

                            AppleButton {
                                visible: typeof i18n !== "undefined" && i18n
                                variant: "secondary"
                                implicitWidth: 42
                                text: (typeof i18n !== "undefined" && i18n) ? i18n.activeShortLabel : "EN"
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("Switch Language (English / 简体中文)")
                                onClicked: if (typeof i18n !== "undefined" && i18n) i18n.toggleQuickLanguage()
                            }

                            AppleButton {
                                variant: (typeof mcpServer !== "undefined" && mcpServer && mcpServer.running) ? "tinted" : "secondary"
                                text: (typeof mcpServer !== "undefined" && mcpServer) ? mcpServer.statusText : "AI · OFF"
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("AI Automation / Local MCP Server (Click to enable, configure permissions, or copy MCP config)")
                                onClicked: window.openMcpModal()
                            }

                            AppleButton {
                                variant: splitEnabled ? "tinted" : "secondary"
                                text: splitEnabled ? qsTr("Exit Split") : qsTr("Split View")
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("View any two tools side-by-side (Ctrl+Tab or Ctrl+\\, or right-click any sidebar tool)")
                                onClicked: toggleSplit()
                            }
                        }

                        // Active split pane accent underline
                        Rectangle {
                            visible: splitEnabled && focusedSplitPane === 1
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            height: 2
                            color: AppleTheme.accent
                        }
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

            // Extensible Multi-Tool Split Host (Primary ALWAYS Left, Secondary ALWAYS Right; every opened tool stays alive!)
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                SplitView {
                    id: workspaceSplit
                    anchors.fill: parent
                    orientation: Qt.Horizontal
                    onResizingChanged: {
                        if (!resizing && window.splitEnabled && width > 0 && secondarySlot.width > 0) {
                            appUiSettings.splitSecondaryRatio = Math.max(0.2, Math.min(0.8, secondarySlot.width / width))
                        }
                    }

                    handle: Rectangle {
                        implicitWidth: 5
                        color: SplitHandle.pressed
                               ? AppleTheme.accent
                               : (SplitHandle.hovered ? AppleTheme.border : AppleTheme.hairline)
                    }

                    Item {
                        id: primarySlot
                        SplitView.fillHeight: true
                        SplitView.fillWidth: true
                        SplitView.minimumWidth: 360
                        clip: true

                        TapHandler {
                            acceptedButtons: Qt.AllButtons
                            gesturePolicy: TapHandler.ReleaseWithinBounds
                            grabPermissions: PointerHandler.CanTakeOverFromNothing
                            onPressedChanged: if (pressed && window.splitEnabled) window.focusedSplitPane = 0
                        }

                        Rectangle {
                            id: primaryFocusRing
                            anchors.fill: parent
                            z: 100
                            color: "transparent"
                            border.width: 2
                            border.color: AppleTheme.accent
                            opacity: 0.0
                            SequentialAnimation {
                                id: primaryFocusPulse
                                NumberAnimation { target: primaryFocusRing; property: "opacity"; from: 0.85; to: 0.0; duration: 360; easing.type: Easing.OutCubic }
                            }
                        }
                    }

                    Item {
                        id: secondarySlot
                        visible: window.splitEnabled
                        SplitView.fillHeight: true
                        SplitView.preferredWidth: Math.max(360, workspaceSplit.width * Math.max(0.2, Math.min(0.8, appUiSettings.splitSecondaryRatio)))
                        SplitView.minimumWidth: 360
                        clip: true

                        TapHandler {
                            acceptedButtons: Qt.AllButtons
                            gesturePolicy: TapHandler.ReleaseWithinBounds
                            grabPermissions: PointerHandler.CanTakeOverFromNothing
                            onPressedChanged: if (pressed && window.splitEnabled) window.focusedSplitPane = 1
                        }

                        Rectangle {
                            id: secondaryFocusRing
                            anchors.fill: parent
                            z: 100
                            color: "transparent"
                            border.width: 2
                            border.color: AppleTheme.accent
                            opacity: 0.0
                            SequentialAnimation {
                                id: secondaryFocusPulse
                                NumberAnimation { target: secondaryFocusRing; property: "opacity"; from: 0.85; to: 0.0; duration: 360; easing.type: Easing.OutCubic }
                            }
                        }
                    }
                }

                // Hidden live-tool vault: keeps every opened tool alive without disconnecting;
                // active primary/secondary panes reparent cleanly into primarySlot (left) / secondarySlot (right).
                Item {
                    id: toolVault
                    anchors.fill: parent
                    visible: false

                    Repeater {
                        model: toolRegistry
                        delegate: Item {
                            id: toolHolder
                            anchors.fill: parent
                            readonly property string tid: model.toolId
                            readonly property bool isBuiltin: model.builtin
                            readonly property bool isLoaded: !!window.loadedTools[tid]
                            readonly property int rev: window.reloadVersions[tid] || 0
                            // Declared on the Repeater delegate root (context object) so external disk
                            // QML plugins loaded by pageLoader can resolve `toolHost` and `backend` directly.
                            readonly property var toolHost: (!isBuiltin && isLoaded && rev >= 0 && typeof pluginManager !== "undefined" && pluginManager)
                                                            ? pluginManager.hostBridge(tid) : null
                            readonly property var backend: (!isBuiltin && isLoaded && rev >= 0 && typeof pluginManager !== "undefined" && pluginManager)
                                                           ? pluginManager.backendFor(tid) : null

                            Item {
                                id: toolPane
                                readonly property string tid: toolHolder.tid
                                readonly property bool isBuiltin: toolHolder.isBuiltin
                                readonly property bool isLoaded: toolHolder.isLoaded
                                readonly property int rev: toolHolder.rev
                                readonly property var toolHost: toolHolder.toolHost
                                readonly property var backend: toolHolder.backend

                                Connections {
                                    target: toolHolder.toolHost
                                    function onOpenToolRequested(targetId, asSplit) {
                                        if (asSplit)
                                            window.pinSecondaryTool(targetId)
                                        else
                                            window.selectTool(targetId)
                                    }
                                }

                                readonly property bool isPrimaryPane: tid === window.activeToolId
                                readonly property bool isSecondaryPane: window.splitEnabled
                                                                        && tid === window.secondaryToolId
                                                                        && tid !== window.activeToolId
                                parent: isPrimaryPane ? primarySlot : (isSecondaryPane ? secondarySlot : toolHolder)
                                anchors.fill: parent
                                visible: isPrimaryPane || isSecondaryPane

                                Loader {
                                    id: pageLoader
                                    anchors.fill: parent
                                    active: toolHolder.isLoaded && (toolHolder.isBuiltin || (toolHolder.toolHost !== null && toolHolder.backend !== undefined))
                                    source: active ? (model.qmlSource + (toolHolder.rev > 0 ? ("?r=" + toolHolder.rev) : "")) : ""
                                }

                                // Error Boundary for external QML plugins (prevents broken plugin from crashing Workbench Shell)
                                Rectangle {
                                    anchors.fill: parent
                                    visible: pageLoader.active && pageLoader.status === Loader.Error
                                    color: AppleTheme.windowBg

                                    AppleCard {
                                        anchors.centerIn: parent
                                        width: Math.min(parent.width - 48, 520)
                                        implicitHeight: errCol.implicitHeight + 36

                                        ColumnLayout {
                                            id: errCol
                                            anchors.fill: parent
                                            anchors.margins: 18
                                            spacing: 10

                                            Label {
                                                text: qsTr("Plugin Page Failed to Load")
                                                font.family: AppleTheme.fontDisplay
                                                font.pixelSize: 16
                                                font.weight: Font.DemiBold
                                                color: AppleTheme.danger
                                            }
                                            Label {
                                                Layout.fillWidth: true
                                                wrapMode: Text.Wrap
                                                font.family: AppleTheme.fontMono
                                                font.pixelSize: 11
                                                color: AppleTheme.textSecondary
                                                text: qsTr("Tool") + ": " + model.name + " (" + toolPane.tid + ")\n" + qsTr("Source") + ": " + model.qmlSource
                                            }
                                            RowLayout {
                                                spacing: 8
                                                AppleButton {
                                                    variant: "primary"
                                                    text: qsTr("Reload Plugin")
                                                    visible: !toolPane.isBuiltin
                                                    onClicked: if (typeof pluginManager !== "undefined" && pluginManager) pluginManager.reloadPlugin(toolPane.tid)
                                                }
                                                AppleButton {
                                                    variant: "danger"
                                                    text: qsTr("Uninstall")
                                                    visible: !toolPane.isBuiltin
                                                    onClicked: if (typeof pluginManager !== "undefined" && pluginManager) pluginManager.uninstallPlugin(toolPane.tid)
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
        }
    }

    // ── Sidebar Edge Pull-Tab ("小拉片" — Click or Drag to Collapse/Expand) ─
    Item {
        id: sidebarHandleLayer
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        x: sidebarNav.width - 11
        width: 22
        z: 50

        property real dragStartX: 0
        property real dragStartWidth: 228
        property bool dragMoved: false
        readonly property bool handleActive: sidebarPullMouse.containsMouse || sidebarEdgeMouse.containsMouse || sidebarNav.dragging

        function beginDrag(sceneX) {
            dragStartX = sceneX
            dragStartWidth = sidebarNav.width
            dragMoved = false
        }

        function updateDrag(sceneX) {
            var dx = sceneX - dragStartX
            if (!dragMoved && Math.abs(dx) >= 5) {
                dragMoved = true
                sidebarNav.dragging = true
            }
            if (dragMoved) {
                sidebarNav.dragWidth = Math.max(sidebarNav.collapsedWidth,
                                                Math.min(sidebarNav.expandedWidth, dragStartWidth + dx))
            }
        }

        function finishDrag(sceneX, allowClickToggle) {
            if (!dragMoved) {
                sidebarNav.dragging = false
                if (allowClickToggle)
                    window.setSidebarCollapsed(!window.sidebarCollapsed)
                return
            }
            var dx = sceneX - dragStartX
            var mid = (sidebarNav.collapsedWidth + sidebarNav.expandedWidth) * 0.5
            var targetCollapsed = window.sidebarCollapsed
            if (!window.sidebarCollapsed) {
                targetCollapsed = (dx <= -32 || sidebarNav.dragWidth < mid)
            } else {
                targetCollapsed = !(dx >= 32 || sidebarNav.dragWidth >= mid)
            }
            sidebarNav.dragging = false
            window.setSidebarCollapsed(targetCollapsed)
        }

        // Thin full-height edge drag zone along the sidebar seam
        MouseArea {
            id: sidebarEdgeMouse
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.horizontalCenter: parent.horizontalCenter
            width: 6
            hoverEnabled: true
            preventStealing: true
            cursorShape: Qt.SplitHCursor
            onPressed: function(mouse) {
                sidebarHandleLayer.beginDrag(mapToItem(window.contentItem, mouse.x, 0).x)
            }
            onPositionChanged: function(mouse) {
                if (pressed)
                    sidebarHandleLayer.updateDrag(mapToItem(window.contentItem, mouse.x, 0).x)
            }
            onReleased: function(mouse) {
                sidebarHandleLayer.finishDrag(mapToItem(window.contentItem, mouse.x, 0).x, false)
            }
            onCanceled: sidebarNav.dragging = false
        }

        // Centered tactile pull-tab pill ("小拉片")
        Item {
            id: sidebarPullHit
            width: 22
            height: 84
            anchors.centerIn: parent

            Rectangle {
                id: sidebarPullPill
                anchors.centerIn: parent
                width: sidebarHandleLayer.handleActive ? 16 : 12
                height: sidebarHandleLayer.handleActive ? 68 : 56
                radius: 7
                color: sidebarHandleLayer.handleActive
                       ? (AppleTheme.dark ? "#1D2C42" : "#E8F2FF")
                       : AppleTheme.cardBg
                border.width: 1
                border.color: sidebarHandleLayer.handleActive ? AppleTheme.accent : AppleTheme.border
                opacity: sidebarHandleLayer.handleActive ? 1.0 : 0.88

                Behavior on width { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
                Behavior on height { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
                Behavior on color { ColorAnimation { duration: 120 } }
                Behavior on border.color { ColorAnimation { duration: 120 } }
                Behavior on opacity { NumberAnimation { duration: 120 } }

                Column {
                    anchors.centerIn: parent
                    spacing: 4

                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 3
                        height: 3
                        radius: 1.5
                        color: sidebarHandleLayer.handleActive ? AppleTheme.accent : AppleTheme.textTertiary
                    }

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: sidebarNav.compactVisual ? "›" : "‹"
                        font.family: AppleTheme.fontSans
                        font.pixelSize: 13
                        font.weight: Font.Bold
                        color: sidebarHandleLayer.handleActive ? AppleTheme.accent : AppleTheme.textSecondary
                    }

                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 3
                        height: 3
                        radius: 1.5
                        color: sidebarHandleLayer.handleActive ? AppleTheme.accent : AppleTheme.textTertiary
                    }
                }
            }

            MouseArea {
                id: sidebarPullMouse
                anchors.fill: parent
                hoverEnabled: true
                preventStealing: true
                cursorShape: sidebarNav.dragging ? Qt.SizeHorCursor : Qt.PointingHandCursor
                onPressed: function(mouse) {
                    sidebarHandleLayer.beginDrag(mapToItem(window.contentItem, mouse.x, 0).x)
                }
                onPositionChanged: function(mouse) {
                    if (pressed)
                        sidebarHandleLayer.updateDrag(mapToItem(window.contentItem, mouse.x, 0).x)
                }
                onReleased: function(mouse) {
                    sidebarHandleLayer.finishDrag(mapToItem(window.contentItem, mouse.x, 0).x, true)
                }
                onCanceled: sidebarNav.dragging = false
            }

            ToolTip.visible: sidebarPullMouse.containsMouse && !sidebarNav.dragging
            ToolTip.delay: 400
            ToolTip.text: sidebarNav.compactVisual
                          ? qsTr("Click or drag right to expand sidebar")
                          : qsTr("Click or drag left to collapse sidebar")
        }
    }

    // ── Apple-Style Settings Modal (Lazy-loaded on first open) ──
    Loader {
        id: settingsPopupLoader
        active: false
        sourceComponent: Component {
            Popup {
        id: settingsPopup
        popupType: Popup.Item
        anchors.centerIn: Overlay.overlay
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
            if (typeof i18n !== "undefined" && i18n) {
                langSeg.currentIndex = (i18n.language === "en_US") ? 1 : ((i18n.language === "zh_CN") ? 2 : 0)
            }
            if (typeof exportService !== "undefined" && exportService) {
                exportDirField.text = exportService.defaultDir
                exportPrefixField.text = exportService.filePrefix
                exportIncludePortSwitch.checked = exportService.includePortInName
                exportIncludeTsSwitch.checked = exportService.includeTimestamp
                var fIdx = ["TXT", "CSV", "JSON"].indexOf(exportService.defaultFormat)
                exportFormatSeg.currentIndex = fIdx >= 0 ? fIdx : 0
            }
            frameTimeoutField.text = String(appUiSettings.serialFrameTimeoutMs)
            batchFlushField.text = String(appUiSettings.serialBatchFlushMs)
            maxEntriesField.text = String(appUiSettings.serialMaxLogEntries)
            bleAutoReconnectSwitch.checked = appUiSettings.bleAutoReconnect
            bleTimeoutField.text = String(appUiSettings.bleConnectTimeoutMs)
            bleReconnectIntervalField.text = String(appUiSettings.bleReconnectIntervalMs)
            bleMaxRetriesField.text = String(appUiSettings.bleMaxReconnectAttempts)
        }

        contentItem: ColumnLayout {
            spacing: 14

            ColumnLayout {
                spacing: 2
                Label {
                    text: qsTr("Preferences")
                    font.family: AppleTheme.fontDisplay
                    font.pixelSize: 20
                    font.weight: Font.DemiBold
                    color: AppleTheme.textPrimary
                }
                Label {
                    text: qsTr("Appearance, language, export naming rules, and device connection defaults.")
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

                    // Appearance & Language Section
                    Label {
                        text: qsTr("APPEARANCE & LANGUAGE")
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                        font.letterSpacing: 0.8
                        color: AppleTheme.textTertiary
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Label { text: qsTr("Language"); color: AppleTheme.textPrimary; font.pixelSize: 13; Layout.fillWidth: true }
                        AppleSegmentedControl {
                            id: langSeg
                            visible: typeof i18n !== "undefined" && i18n
                            model: [qsTr("System"), "English", "简体中文"]
                            currentIndex: {
                                if (typeof i18n === "undefined" || !i18n) return 0
                                if (i18n.language === "en_US") return 1
                                if (i18n.language === "zh_CN") return 2
                                return 0
                            }
                            onSelected: function(idx) {
                                if (typeof i18n === "undefined" || !i18n) return
                                if (idx === 1) i18n.setLanguage("en_US")
                                else if (idx === 2) i18n.setLanguage("zh_CN")
                                else i18n.setLanguage("auto")
                            }
                            Connections {
                                target: typeof i18n !== "undefined" ? i18n : null
                                function onLanguageChanged() {
                                    langSeg.currentIndex = (i18n.language === "en_US") ? 1 : ((i18n.language === "zh_CN") ? 2 : 0)
                                }
                            }
                        }
                        AppleButton {
                            visible: typeof i18n !== "undefined" && i18n
                            variant: "ghost"
                            implicitHeight: 26
                            font.pixelSize: 10
                            text: qsTr("Reload Packs")
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Rescan external JSON language packs in i18n/ folder: ")
                                          + ((typeof i18n !== "undefined" && i18n) ? i18n.userPacksDir : "")
                            onClicked: if (typeof i18n !== "undefined" && i18n) i18n.reloadPacks()
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: qsTr("Dark Appearance"); color: AppleTheme.textPrimary; font.pixelSize: 13; Layout.fillWidth: true }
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
                        Label { text: qsTr("Console Font Size"); color: AppleTheme.textPrimary; font.pixelSize: 13; Layout.fillWidth: true }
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
                        text: qsTr("EXPORT & FILE NAMING")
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

                        Label { text: qsTr("Default Folder"); color: AppleTheme.textSecondary; font.pixelSize: 12 }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            AppleTextField {
                                id: exportDirField
                                Layout.fillWidth: true
                                placeholderText: qsTr("Last used folder...")
                            }
                            AppleButton {
                                variant: "secondary"
                                text: qsTr("Browse")
                                onClicked: {
                                    if (typeof exportService !== "undefined" && exportService) {
                                        var picked = exportService.pickDirectory(qsTr("Choose Default Export Folder"), exportDirField.text)
                                        if (picked !== "") exportDirField.text = picked
                                    }
                                }
                            }
                        }

                        Label { text: qsTr("Default Format"); color: AppleTheme.textSecondary; font.pixelSize: 12 }
                        AppleSegmentedControl {
                            id: exportFormatSeg
                            model: ["TXT", "CSV", "JSON"]
                            currentIndex: 0
                        }

                        Label { text: qsTr("Filename Prefix"); color: AppleTheme.textSecondary; font.pixelSize: 12 }
                        AppleTextField {
                            id: exportPrefixField
                            Layout.fillWidth: true
                            text: "serial"
                            placeholderText: "e.g. serial / uart / esp32"
                        }

                        Label { text: qsTr("Include Port & Baud"); color: AppleTheme.textSecondary; font.pixelSize: 12 }
                        AppleSwitch { id: exportIncludePortSwitch; checked: true }

                        Label { text: qsTr("Include Timestamp"); color: AppleTheme.textSecondary; font.pixelSize: 12 }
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
                            return qsTr("Preview") + ": " + parts.join("_") + "." + ext
                        }
                    }

                    Rectangle { Layout.fillWidth: true; height: 1; color: AppleTheme.hairline }

                    // Serial Section
                    Label {
                        text: qsTr("SERIAL ENGINE")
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

                        Label { text: qsTr("RX Frame Idle Flush (ms)"); color: AppleTheme.textSecondary; font.pixelSize: 12 }
                        AppleTextField {
                            id: frameTimeoutField
                            Layout.fillWidth: true
                            text: String(appUiSettings.serialFrameTimeoutMs)
                            validator: IntValidator { bottom: 5; top: 500 }
                        }

                        Label { text: qsTr("UI Batch Flush Interval (ms)"); color: AppleTheme.textSecondary; font.pixelSize: 12 }
                        AppleTextField {
                            id: batchFlushField
                            Layout.fillWidth: true
                            text: String(appUiSettings.serialBatchFlushMs)
                            validator: IntValidator { bottom: 16; top: 100 }
                        }

                        Label { text: qsTr("Ring Buffer Capacity (rows)"); color: AppleTheme.textSecondary; font.pixelSize: 12 }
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
                        text: qsTr("BLUETOOTH LE")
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

                        Label { text: qsTr("Auto-Reconnect on Drop"); color: AppleTheme.textSecondary; font.pixelSize: 12 }
                        AppleSwitch {
                            id: bleAutoReconnectSwitch
                            checked: appUiSettings.bleAutoReconnect
                        }

                        Label { text: qsTr("Connection Timeout (ms)"); color: AppleTheme.textSecondary; font.pixelSize: 12 }
                        AppleTextField {
                            id: bleTimeoutField
                            Layout.fillWidth: true
                            text: String(appUiSettings.bleConnectTimeoutMs)
                            validator: IntValidator { bottom: 3000; top: 60000 }
                        }

                        Label { text: qsTr("Reconnect Interval / Max Retries"); color: AppleTheme.textSecondary; font.pixelSize: 12 }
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
                        text: qsTr("Shortcuts: Ctrl+1..9 Switch Tools · Ctrl+Tab / Ctrl+\\ Split View · Ctrl+D Theme · Ctrl+, Settings · Enter Send")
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
                    text: qsTr("Cancel")
                    onClicked: settingsPopup.close()
                }
                AppleButton {
                    variant: "primary"
                    text: qsTr("Done")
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
        }
    }

    // ── Apple-Style About Modal (Lazy-loaded on first open) ──
    Loader {
        id: aboutPopupLoader
        active: false
        sourceComponent: Component {
            Popup {
        id: aboutPopup
        popupType: Popup.Item
        anchors.centerIn: Overlay.overlay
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
                text: qsTr("Version") + " " + (typeof appVersion !== "undefined" ? appVersion : "4.7.4")
                font.pixelSize: 12
                color: AppleTheme.textSecondary
                Layout.alignment: Qt.AlignHCenter
            }

            Label {
                text: qsTr("Embedded Workstation — Extensible desktop suite for BLE GATT, High-Throughput Serial, SSH/SFTP, Wave Scope, Firmware Diff, Protocol & Crypto Inspection.")
                font.pixelSize: 12
                color: AppleTheme.textSecondary
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: AppleTheme.hairline }

            Label {
                text: qsTr("Build") + ": " + (typeof buildStamp !== "undefined" ? buildStamp : "unknown") + "  ·  Qt " + (typeof qtVersion !== "undefined" ? qtVersion : "")
                font.pixelSize: 11
                color: AppleTheme.textTertiary
                Layout.alignment: Qt.AlignHCenter
            }

            AppleButton {
                variant: "primary"
                text: qsTr("Done")
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: 6
                onClicked: aboutPopup.close()
            }
        }
            }
        }
    }

    // ── Connections for Dynamic Tool & Plugin Lifecycle ──────
    Connections {
        target: toolRegistry
        function onCountChanged() {
            window.refreshSecondaryChoices()
            if (pluginPopupLoader.active && pluginPopupLoader.item && pluginPopupLoader.item.opened)
                window.refreshAllToolsSnapshot()
            if (toolRegistry && toolRegistry.count > 0 && toolRegistry.indexOf(window.activeToolId) < 0)
                window.selectTool(toolRegistry.idAt(0))
            if (window.splitEnabled && toolRegistry && toolRegistry.indexOf(window.secondaryToolId) < 0) {
                window.splitEnabled = false
                appUiSettings.lastSplitEnabled = false
            }
        }
        function onAllToolsChanged() {
            window.refreshSecondaryChoices()
            if (pluginPopupLoader.active && pluginPopupLoader.item && pluginPopupLoader.item.opened)
                window.refreshAllToolsSnapshot()
        }
    }

    Connections {
        target: typeof i18n !== "undefined" ? i18n : null
        function onLanguageChanged() {
            window.refreshSecondaryChoices()
            if (pluginPopupLoader.active && pluginPopupLoader.item && pluginPopupLoader.item.opened)
                window.refreshAllToolsSnapshot()
        }
    }

    Connections {
        target: typeof pluginManager !== "undefined" ? pluginManager : null
        function onToolHibernated(toolId) {
            window.markUnloaded(toolId)
        }
        function onPluginReloadRequested(toolId) {
            window.bumpReload(toolId)
        }
    }

    // ── Sidebar '+' Tools, Plugins & Codecs Manager Modal (Lazy-loaded) ──
    Loader {
        id: pluginPopupLoader
        active: false
        sourceComponent: Component {
            Popup {
        id: pluginPopup
        popupType: Popup.Item
        anchors.centerIn: Overlay.overlay
        width: 660
        height: Math.min(window.height - 60, 620)
        modal: true
        focus: true
        padding: 22

        property int activeTab: 0

        Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, AppleTheme.dark ? 0.55 : 0.25) }
        background: Rectangle {
            color: AppleTheme.cardBg
            border.color: AppleTheme.hairline
            border.width: 1
            radius: 18
        }

        contentItem: ColumnLayout {
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                ColumnLayout {
                    spacing: 2
                    Layout.fillWidth: true
                    Label {
                        text: qsTr("Tools, Plugins & Codecs")
                        font.family: AppleTheme.fontDisplay
                        font.pixelSize: 19
                        font.weight: Font.DemiBold
                        color: AppleTheme.textPrimary
                    }
                    Label {
                        text: qsTr("Toggle or reorder sidebar tools, mount external QML / C-ABI plugins, or load custom Wave Scope codecs.")
                        font.pixelSize: 11
                        color: AppleTheme.textSecondary
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                    }
                }
                AppleButton {
                    variant: "ghost"
                    pill: false
                    text: "✕"
                    onClicked: pluginPopup.close()
                }
            }

            AppleSegmentedControl {
                Layout.fillWidth: true
                model: [qsTr("Sidebar Tools"), qsTr("External Plugins"), qsTr("Wave Scope Codecs")]
                currentIndex: pluginPopup.activeTab
                onSelected: function(idx) {
                    pluginPopup.activeTab = idx
                    window.refreshAllToolsSnapshot()
                }
            }

            // Tab 0: All Tools (Visibility, Order, Hibernation)
            ScrollView {
                visible: pluginPopup.activeTab === 0
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                contentWidth: availableWidth

                ColumnLayout {
                    width: parent.width - 6
                    spacing: 6

                    Repeater {
                        model: window.allToolsSnapshot
                        delegate: Rectangle {
                            readonly property var t: modelData
                            Layout.fillWidth: true
                            implicitHeight: 54
                            radius: AppleTheme.radiusMd
                            color: AppleTheme.surfaceSubtle
                            border.color: AppleTheme.hairline
                            border.width: 1

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 12
                                spacing: 10

                                AppleSwitch {
                                    checked: !!t.enabled
                                    onToggled: if (typeof pluginManager !== "undefined" && pluginManager) pluginManager.setToolEnabled(t.toolId, checked)
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 1
                                    RowLayout {
                                        spacing: 6
                                        Label {
                                            text: t.name
                                            font.pixelSize: 13
                                            font.weight: Font.DemiBold
                                            color: AppleTheme.textPrimary
                                        }
                                        AppleBadge {
                                            tone: t.builtin ? "neutral" : "accent"
                                            text: t.builtin ? qsTr("Built-in") : (qsTr("Plugin") + " v" + t.version)
                                        }
                                        AppleBadge {
                                            visible: !!t.loaded
                                            tone: "success"
                                            text: qsTr("Loaded")
                                        }
                                    }
                                    Label {
                                        text: t.description + "  ·  " + t.category
                                        font.pixelSize: 11
                                        color: AppleTheme.textSecondary
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                    }
                                }

                                AppleButton {
                                    visible: !!t.loaded && t.toolId !== window.activeToolId
                                             && !(window.splitEnabled && t.toolId === window.secondaryToolId)
                                    variant: "secondary"
                                    implicitHeight: 24
                                    font.pixelSize: 10
                                    text: qsTr("Hibernate")
                                    ToolTip.visible: hovered
                                    ToolTip.text: qsTr("Unload UI/backend to reclaim memory")
                                    onClicked: if (typeof pluginManager !== "undefined" && pluginManager) pluginManager.hibernateTool(t.toolId)
                                }

                                AppleButton {
                                    variant: "ghost"
                                    pill: false
                                    implicitWidth: 26
                                    implicitHeight: 24
                                    text: "↑"
                                    onClicked: if (typeof pluginManager !== "undefined" && pluginManager) pluginManager.moveTool(t.toolId, -1)
                                }
                                AppleButton {
                                    variant: "ghost"
                                    pill: false
                                    implicitWidth: 26
                                    implicitHeight: 24
                                    text: "↓"
                                    onClicked: if (typeof pluginManager !== "undefined" && pluginManager) pluginManager.moveTool(t.toolId, 1)
                                }
                            }
                        }
                    }
                }
            }

            // Tab 1: External Plugins (Mount Dev Folder / Install / Reload / Uninstall)
            ColumnLayout {
                visible: pluginPopup.activeTab === 1
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    AppleButton {
                        variant: "primary"
                        text: qsTr("+ Mount Plugin Folder (Dev)")
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Mount a folder containing manifest.json (supports live QML hot-reload)")
                        onClicked: if (typeof pluginManager !== "undefined" && pluginManager) pluginManager.pickAndMountPluginFolder(false)
                    }
                    AppleButton {
                        variant: "secondary"
                        text: qsTr("Install Copy")
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Copy plugin folder into EmbStation AppData plugins directory")
                        onClicked: if (typeof pluginManager !== "undefined" && pluginManager) pluginManager.pickAndMountPluginFolder(true)
                    }
                    AppleButton {
                        variant: "ghost"
                        text: qsTr("Rescan")
                        onClicked: if (typeof pluginManager !== "undefined" && pluginManager) pluginManager.rescanPlugins()
                    }
                    Item { Layout.fillWidth: true }
                }

                Label {
                    Layout.fillWidth: true
                    font.family: AppleTheme.fontMono
                    font.pixelSize: 10
                    color: AppleTheme.textTertiary
                    wrapMode: Text.Wrap
                    text: "Try sample plugin: sdk/examples/sample-qml-tool  ·  User plugins dir: "
                          + (typeof pluginManager !== "undefined" && pluginManager ? pluginManager.userPluginsDir : "")
                }

                ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    contentWidth: availableWidth

                    ColumnLayout {
                        width: parent.width - 6
                        spacing: 6

                        Repeater {
                            model: window.allToolsSnapshot.filter(function(x) { return !x.builtin })
                            delegate: Rectangle {
                                readonly property var p: modelData
                                Layout.fillWidth: true
                                implicitHeight: 60
                                radius: AppleTheme.radiusMd
                                color: AppleTheme.surfaceSubtle
                                border.color: AppleTheme.hairline
                                border.width: 1

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 12
                                    anchors.rightMargin: 12
                                    spacing: 8

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2
                                        RowLayout {
                                            spacing: 6
                                            Label { text: p.name; font.pixelSize: 13; font.weight: Font.DemiBold; color: AppleTheme.textPrimary }
                                            AppleBadge { tone: "accent"; text: "v" + p.version + " · " + p.backendType }
                                        }
                                        Label {
                                            text: p.pluginDir
                                            font.family: AppleTheme.fontMono
                                            font.pixelSize: 10
                                            color: AppleTheme.textTertiary
                                            elide: Text.ElideMiddle
                                            Layout.fillWidth: true
                                        }
                                    }

                                    AppleButton {
                                        variant: "secondary"
                                        implicitHeight: 26
                                        font.pixelSize: 11
                                        text: qsTr("Reload")
                                        onClicked: if (typeof pluginManager !== "undefined" && pluginManager) pluginManager.reloadPlugin(p.toolId)
                                    }
                                    AppleButton {
                                        variant: "danger"
                                        implicitHeight: 26
                                        font.pixelSize: 11
                                        text: qsTr("Remove")
                                        onClicked: if (typeof pluginManager !== "undefined" && pluginManager) pluginManager.uninstallPlugin(p.toolId)
                                    }
                                }
                            }
                        }

                        Label {
                            visible: window.allToolsSnapshot.filter(function(x) { return !x.builtin }).length === 0
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            padding: 28
                            font.pixelSize: 12
                            color: AppleTheme.textTertiary
                            text: qsTr("No external plugins installed yet. Click '+ Mount Plugin Folder (Dev)' and pick sdk/examples/sample-qml-tool to test.")
                        }
                    }
                }
            }

            // Tab 2: Wave Scope Pluggable Protocol Codecs (.json / C-ABI .dll)
            ColumnLayout {
                visible: pluginPopup.activeTab === 2
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    AppleButton {
                        variant: "primary"
                        text: qsTr("+ Load Codec (.json / .dll)")
                        onClicked: if (typeof scopeapp !== "undefined" && scopeapp) scopeapp.pickAndLoadExternalCodec()
                    }
                    Item { Layout.fillWidth: true }
                }

                Label {
                    Layout.fillWidth: true
                    font.family: AppleTheme.fontMono
                    font.pixelSize: 10
                    color: AppleTheme.textTertiary
                    wrapMode: Text.Wrap
                    text: "Try JSON template: sdk/examples/custom-codec-json/demo_frame_codec.json  ·  Or compile sdk/examples/sample-native-codec/sample_codec.c into a zero-Qt DLL."
                }

                ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    contentWidth: availableWidth

                    ColumnLayout {
                        width: parent.width - 6
                        spacing: 6

                        Repeater {
                            model: (typeof scopeapp !== "undefined" && scopeapp) ? scopeapp.externalCodecsList : []
                            delegate: Rectangle {
                                readonly property var c: modelData
                                Layout.fillWidth: true
                                implicitHeight: 54
                                radius: AppleTheme.radiusMd
                                color: AppleTheme.surfaceSubtle
                                border.color: AppleTheme.hairline
                                border.width: 1

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 12
                                    anchors.rightMargin: 12
                                    spacing: 8

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2
                                        RowLayout {
                                            spacing: 6
                                            Label { text: c.name; font.pixelSize: 13; font.weight: Font.DemiBold; color: AppleTheme.textPrimary }
                                            AppleBadge { tone: c.kind === "C-ABI DLL" ? "accent" : "success"; text: c.kind }
                                        }
                                        Label {
                                            text: c.path
                                            font.family: AppleTheme.fontMono
                                            font.pixelSize: 10
                                            color: AppleTheme.textTertiary
                                            elide: Text.ElideMiddle
                                            Layout.fillWidth: true
                                        }
                                    }

                                    AppleButton {
                                        variant: "danger"
                                        implicitHeight: 26
                                        font.pixelSize: 11
                                        text: qsTr("Remove")
                                        onClicked: if (typeof scopeapp !== "undefined" && scopeapp) scopeapp.removeExternalCodec(c.id)
                                    }
                                }
                            }
                        }

                        Label {
                            visible: !(typeof scopeapp !== "undefined" && scopeapp && scopeapp.externalCodecsList.length > 0)
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            padding: 28
                            font.pixelSize: 12
                            color: AppleTheme.textTertiary
                            text: qsTr("No external protocol codecs loaded yet. Built-in codecs: EmbPlot (Standard), CSV / Key:Val, JustFloat.")
                        }
                    }
                }
            }

            // Status footer inside modal
            RowLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    font.pixelSize: 11
                    elide: Text.ElideRight
                    color: (typeof pluginManager !== "undefined" && pluginManager && pluginManager.lastMessageIsError)
                           ? AppleTheme.danger : AppleTheme.textSecondary
                    text: (typeof pluginManager !== "undefined" && pluginManager) ? pluginManager.lastMessage : ""
                }
                AppleButton {
                    variant: "primary"
                    text: qsTr("Done")
                    onClicked: pluginPopup.close()
                }
            }
        }
            }
        }
    }

    // ── AI Automation / Local MCP Server Control Panel (Lazy-loaded) ──
    Loader {
        id: mcpPopupLoader
        active: false
        sourceComponent: Component {
            Popup {
        id: mcpPopup
        popupType: Popup.Item
        anchors.centerIn: Overlay.overlay
        width: Math.min(640, window.width - 48)
        height: Math.min(600, window.height - 64)
        modal: true
        focus: true
        padding: 20

        property string copyToast: ""

        Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, AppleTheme.dark ? 0.55 : 0.25) }

        background: Rectangle {
            radius: AppleTheme.radiusLg
            color: AppleTheme.cardBg
            border.color: AppleTheme.hairline
            border.width: 1
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 12

            // Header
            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    RowLayout {
                        spacing: 8
                        Label {
                            text: qsTr("AI Automation Bridge (MCP)")
                            font.family: AppleTheme.fontDisplay
                            font.pixelSize: 17
                            font.weight: Font.DemiBold
                            color: AppleTheme.textPrimary
                        }
                        AppleBadge {
                            tone: (mcpServer && mcpServer.running)
                                  ? (mcpServer.allowHardwareWrite ? "warning" : "success")
                                  : "neutral"
                            text: (mcpServer && mcpServer.running)
                                  ? (mcpServer.allowHardwareWrite ? qsTr("RUNNING · R/W") : qsTr("RUNNING · READ-ONLY"))
                                  : qsTr("STOPPED")
                        }
                    }
                    Label {
                        text: qsTr("Localhost-only Model Context Protocol server (127.0.0.1) for Claude Code, Cursor, Antigravity & custom Agents.")
                        font.pixelSize: 11
                        color: AppleTheme.textSecondary
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                }

                AppleSwitch {
                    checked: mcpServer ? mcpServer.running : false
                    onToggled: if (mcpServer) mcpServer.toggle()
                }
            }

            // Safety Policy & Port Controls
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: cfgCol.implicitHeight + 20
                radius: AppleTheme.radiusMd
                color: AppleTheme.surfaceSubtle
                border.color: AppleTheme.hairline
                border.width: 1

                ColumnLayout {
                    id: cfgCol
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 10

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        Label {
                            text: qsTr("Safety Policy")
                            font.pixelSize: 12
                            font.weight: Font.Medium
                            color: AppleTheme.textPrimary
                            Layout.preferredWidth: 96
                        }
                        AppleSegmentedControl {
                            id: mcpPolicySeg
                            model: [qsTr("Read-Only (Safe)"), qsTr("Read + Hardware Write")]
                            currentIndex: (mcpServer && mcpServer.allowHardwareWrite) ? 1 : 0
                            onSelected: function(idx) {
                                if (mcpServer)
                                    mcpServer.allowHardwareWrite = (idx === 1)
                            }
                            Connections {
                                target: typeof mcpServer !== "undefined" ? mcpServer : null
                                function onAllowHardwareWriteChanged() {
                                    mcpPolicySeg.currentIndex = mcpServer.allowHardwareWrite ? 1 : 0
                                }
                            }
                        }
                        Item { Layout.fillWidth: true }
                        Label {
                            text: qsTr("Port")
                            font.pixelSize: 11
                            color: AppleTheme.textSecondary
                        }
                        AppleTextField {
                            id: mcpPortField
                            Layout.preferredWidth: 74
                            implicitHeight: 28
                            font.family: AppleTheme.fontMono
                            font.pixelSize: 11
                            validator: IntValidator { bottom: 1024; top: 65535 }
                            text: mcpServer ? String(mcpServer.port) : "27182"
                            onEditingFinished: {
                                var p = parseInt(text)
                                if (mcpServer && !isNaN(p)) {
                                    mcpServer.port = p
                                    text = String(mcpServer.port)
                                } else if (mcpServer) {
                                    text = String(mcpServer.port)
                                }
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        Label {
                            text: qsTr("Auto-Start")
                            font.pixelSize: 12
                            font.weight: Font.Medium
                            color: AppleTheme.textPrimary
                            Layout.preferredWidth: 96
                        }
                        AppleSwitch {
                            checked: mcpServer ? mcpServer.autoStart : true
                            onToggled: if (mcpServer) mcpServer.autoStart = checked
                        }
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Start automatically in Read-Only mode on app launch (auto-picks next free port if busy)")
                            font.pixelSize: 11
                            color: AppleTheme.textSecondary
                            elide: Text.ElideRight
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Label {
                            text: qsTr("Endpoint")
                            font.pixelSize: 12
                            font.weight: Font.Medium
                            color: AppleTheme.textPrimary
                            Layout.preferredWidth: 96
                        }
                        Label {
                            Layout.fillWidth: true
                            font.family: AppleTheme.fontMono
                            font.pixelSize: 11
                            color: AppleTheme.accent
                            elide: Text.ElideMiddle
                            text: mcpServer ? mcpServer.endpointUrl : "http://127.0.0.1:27182/mcp"
                        }
                        AppleButton {
                            variant: "secondary"
                            implicitHeight: 26
                            font.pixelSize: 11
                            text: qsTr("Copy STDIO Config")
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Recommended: auto-reads local token via EmbStation.exe --mcp-stdio")
                            onClicked: {
                                if (mcpServer) {
                                    mcpServer.copyStdioConfig()
                                    mcpPopup.copyToast = qsTr("Copied STDIO MCP config to clipboard")
                                }
                            }
                        }
                        AppleButton {
                            variant: "secondary"
                            implicitHeight: 26
                            font.pixelSize: 11
                            text: qsTr("Copy HTTP Config")
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Copy Streamable HTTP MCP config with current Bearer token")
                            onClicked: {
                                if (mcpServer) {
                                    mcpServer.copyHttpConfig()
                                    mcpPopup.copyToast = qsTr("Copied Streamable HTTP MCP config to clipboard")
                                }
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Label {
                            text: qsTr("Bearer Token")
                            font.pixelSize: 12
                            font.weight: Font.Medium
                            color: AppleTheme.textPrimary
                            Layout.preferredWidth: 96
                        }
                        Label {
                            Layout.fillWidth: true
                            font.family: AppleTheme.fontMono
                            font.pixelSize: 11
                            color: AppleTheme.textSecondary
                            elide: Text.ElideMiddle
                            text: mcpServer ? mcpServer.authToken : ""
                        }
                        AppleButton {
                            variant: "ghost"
                            implicitHeight: 24
                            font.pixelSize: 10
                            text: qsTr("Rotate Token")
                            onClicked: if (mcpServer) mcpServer.regenerateToken()
                        }
                    }
                }
            }

            // Live AI Audit Log
            RowLayout {
                Layout.fillWidth: true
                Label {
                    text: qsTr("AI Audit Log") + " (" + (mcpServer ? mcpServer.callCount : 0) + " " + qsTr("calls") + ")"
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    color: AppleTheme.textPrimary
                    Layout.fillWidth: true
                }
                AppleButton {
                    variant: "ghost"
                    implicitHeight: 24
                    font.pixelSize: 10
                    text: qsTr("Clear")
                    onClicked: if (mcpServer) mcpServer.clearAuditLogs()
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: AppleTheme.radiusSm
                color: AppleTheme.logBg
                border.color: AppleTheme.hairline
                border.width: 1

                ListView {
                    anchors.fill: parent
                    anchors.margins: 6
                    clip: true
                    spacing: 4
                    model: mcpServer ? mcpServer.auditLogs : []
                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                    delegate: Rectangle {
                        readonly property var entry: modelData
                        width: ListView.view.width - 4
                        implicitHeight: auditRow.implicitHeight + 8
                        radius: 5
                        color: AppleTheme.cardBg
                        border.color: AppleTheme.hairline
                        border.width: 1

                        RowLayout {
                            id: auditRow
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8
                            spacing: 8

                            Label {
                                text: entry.time || ""
                                font.family: AppleTheme.fontMono
                                font.pixelSize: 10
                                color: AppleTheme.textTertiary
                            }
                            AppleBadge {
                                tone: entry.status === "OK" ? "success"
                                      : (entry.status === "BLOCKED" ? "warning" : "danger")
                                text: entry.status || ""
                                implicitHeight: 18
                            }
                            Label {
                                text: entry.tool || ""
                                font.family: AppleTheme.fontMono
                                font.pixelSize: 11
                                font.weight: Font.DemiBold
                                color: AppleTheme.accent
                            }
                            Label {
                                Layout.fillWidth: true
                                text: entry.summary || ""
                                font.family: AppleTheme.fontMono
                                font.pixelSize: 10
                                color: AppleTheme.textSecondary
                                elide: Text.ElideRight
                            }
                        }
                    }

                    Label {
                        anchors.centerIn: parent
                        visible: !mcpServer || mcpServer.auditLogs.length === 0
                        text: qsTr("No AI tool calls yet. Copy the MCP config above into your AI client to connect.")
                        font.pixelSize: 11
                        color: AppleTheme.textTertiary
                    }
                }
            }

            // Footer
            RowLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    font.pixelSize: 11
                    elide: Text.ElideRight
                    color: (mcpServer && mcpServer.lastError !== "") ? AppleTheme.danger : AppleTheme.textSecondary
                    text: (mcpServer && mcpServer.lastError !== "") ? mcpServer.lastError : mcpPopup.copyToast
                }
                AppleButton {
                    variant: "primary"
                    text: qsTr("Done")
                    onClicked: mcpPopup.close()
                }
            }
        }
            }
        }
    }
}
