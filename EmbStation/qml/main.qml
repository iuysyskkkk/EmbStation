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

    readonly property var activeToolInfo: toolRegistry ? toolRegistry.toolInfo(activeToolId) : ({})
    readonly property var secondaryToolInfo: toolRegistry ? toolRegistry.toolInfo(secondaryToolId) : ({})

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
    Shortcut { sequence: "Ctrl+,"; onActivated: settingsPopup.open() }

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
            onSettingsRequested: settingsPopup.open()
            onAboutRequested: aboutPopup.open()
            onManagePluginsRequested: {
                window.refreshAllToolsSnapshot()
                pluginPopup.open()
            }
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
                                    text: "Side Pane"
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
                                variant: (typeof mcpServer !== "undefined" && mcpServer && mcpServer.running) ? "tinted" : "secondary"
                                text: (typeof mcpServer !== "undefined" && mcpServer) ? mcpServer.statusText : "AI · OFF"
                                ToolTip.visible: hovered
                                ToolTip.text: "AI Automation / Local MCP Server (Click to enable, configure permissions, or copy MCP config)"
                                onClicked: mcpPopup.open()
                            }

                            AppleButton {
                                variant: splitEnabled ? "tinted" : "secondary"
                                text: splitEnabled ? "Exit Split" : "Split View"
                                ToolTip.visible: hovered
                                ToolTip.text: "View any two tools side-by-side (Ctrl+Tab or Ctrl+\\, or right-click any sidebar tool)"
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
                                                text: "Plugin Page Failed to Load"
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
                                                text: "Tool: " + model.name + " (" + toolPane.tid + ")\nSource: " + model.qmlSource
                                            }
                                            RowLayout {
                                                spacing: 8
                                                AppleButton {
                                                    variant: "primary"
                                                    text: "Reload Plugin"
                                                    visible: !toolPane.isBuiltin
                                                    onClicked: if (typeof pluginManager !== "undefined" && pluginManager) pluginManager.reloadPlugin(toolPane.tid)
                                                }
                                                AppleButton {
                                                    variant: "danger"
                                                    text: "Uninstall"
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
                          ? "Click or drag right to expand sidebar"
                          : "Click or drag left to collapse sidebar"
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
                        text: "Shortcuts: Ctrl+1..9 Switch Tools · Ctrl+Tab / Ctrl+\\ Split View · Ctrl+D Theme · Ctrl+, Settings · Enter Send"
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
                text: "Version " + (typeof appVersion !== "undefined" ? appVersion : "4.2.3")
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

    // ── Connections for Dynamic Tool & Plugin Lifecycle ──────
    Connections {
        target: toolRegistry
        function onCountChanged() {
            window.refreshSecondaryChoices()
            window.refreshAllToolsSnapshot()
            if (toolRegistry && toolRegistry.count > 0 && toolRegistry.indexOf(window.activeToolId) < 0)
                window.selectTool(toolRegistry.idAt(0))
            if (window.splitEnabled && toolRegistry && toolRegistry.indexOf(window.secondaryToolId) < 0) {
                window.splitEnabled = false
                appUiSettings.lastSplitEnabled = false
            }
        }
        function onAllToolsChanged() {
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

    // ── Sidebar '+' Tools, Plugins & Codecs Manager Modal ────
    Popup {
        id: pluginPopup
        anchors.centerIn: parent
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
                        text: "Tools, Plugins & Codecs"
                        font.family: AppleTheme.fontDisplay
                        font.pixelSize: 19
                        font.weight: Font.DemiBold
                        color: AppleTheme.textPrimary
                    }
                    Label {
                        text: "Toggle or reorder sidebar tools, mount external QML / C-ABI plugins, or load custom Wave Scope codecs."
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
                model: ["Sidebar Tools", "External Plugins", "Wave Scope Codecs"]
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
                                            text: t.builtin ? "Built-in" : ("Plugin v" + t.version)
                                        }
                                        AppleBadge {
                                            visible: !!t.loaded
                                            tone: "success"
                                            text: "Loaded"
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
                                    variant: "secondary"
                                    implicitHeight: 24
                                    font.pixelSize: 10
                                    text: "Hibernate"
                                    ToolTip.visible: hovered
                                    ToolTip.text: "Unload UI/backend to reclaim memory"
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
                        text: "+ Mount Plugin Folder (Dev)"
                        ToolTip.visible: hovered
                        ToolTip.text: "Mount a folder containing manifest.json (supports live QML hot-reload)"
                        onClicked: if (typeof pluginManager !== "undefined" && pluginManager) pluginManager.pickAndMountPluginFolder(false)
                    }
                    AppleButton {
                        variant: "secondary"
                        text: "Install Copy"
                        ToolTip.visible: hovered
                        ToolTip.text: "Copy plugin folder into EmbStation AppData plugins directory"
                        onClicked: if (typeof pluginManager !== "undefined" && pluginManager) pluginManager.pickAndMountPluginFolder(true)
                    }
                    AppleButton {
                        variant: "ghost"
                        text: "Rescan"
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
                                        text: "Reload"
                                        onClicked: if (typeof pluginManager !== "undefined" && pluginManager) pluginManager.reloadPlugin(p.toolId)
                                    }
                                    AppleButton {
                                        variant: "danger"
                                        implicitHeight: 26
                                        font.pixelSize: 11
                                        text: "Remove"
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
                            text: "No external plugins installed yet. Click '+ Mount Plugin Folder' and pick sdk/examples/sample-qml-tool to test."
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
                        text: "+ Load Codec (.json / .dll)"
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
                                        text: "Remove"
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
                            text: "No external protocol codecs loaded yet. Built-in codecs: EmbPlot (Standard), CSV / Key:Val, JustFloat."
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
                    text: "Done"
                    onClicked: pluginPopup.close()
                }
            }
        }
    }

    // ── AI Automation / Local MCP Server Control Panel ───────
    Popup {
        id: mcpPopup
        anchors.centerIn: Overlay.overlay
        width: Math.min(640, window.width - 48)
        height: Math.min(600, window.height - 64)
        modal: true
        focus: true
        padding: 20

        property string copyToast: ""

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
                            text: "AI Automation Bridge (MCP)"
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
                                  ? (mcpServer.allowHardwareWrite ? "RUNNING · R/W" : "RUNNING · READ-ONLY")
                                  : "STOPPED"
                        }
                    }
                    Label {
                        text: "Localhost-only Model Context Protocol server (127.0.0.1) for Claude Code, Cursor, Antigravity & custom Agents."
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
                            text: "Safety Policy"
                            font.pixelSize: 12
                            font.weight: Font.Medium
                            color: AppleTheme.textPrimary
                            Layout.preferredWidth: 96
                        }
                        AppleSegmentedControl {
                            model: ["Read-Only (Safe)", "Read + Hardware Write"]
                            currentIndex: (mcpServer && mcpServer.allowHardwareWrite) ? 1 : 0
                            onCurrentIndexChanged: {
                                if (mcpServer)
                                    mcpServer.allowHardwareWrite = (currentIndex === 1)
                            }
                        }
                        Item { Layout.fillWidth: true }
                        Label {
                            text: "Port"
                            font.pixelSize: 11
                            color: AppleTheme.textSecondary
                        }
                        AppleTextField {
                            id: mcpPortField
                            width: 74
                            implicitHeight: 28
                            font.family: AppleTheme.fontMono
                            font.pixelSize: 11
                            text: mcpServer ? String(mcpServer.port) : "27182"
                            onEditingFinished: {
                                var p = parseInt(text)
                                if (mcpServer && !isNaN(p)) mcpServer.port = p
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        Label {
                            text: "Auto-Start"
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
                            text: "Start automatically in Read-Only mode on app launch (auto-picks next free port if busy)"
                            font.pixelSize: 11
                            color: AppleTheme.textSecondary
                            elide: Text.ElideRight
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Label {
                            text: "Endpoint"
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
                            text: "Copy STDIO Config"
                            ToolTip.visible: hovered
                            ToolTip.text: "Recommended: auto-reads local token via EmbStation.exe --mcp-stdio"
                            onClicked: {
                                if (mcpServer) {
                                    mcpServer.copyStdioConfig()
                                    mcpPopup.copyToast = "Copied STDIO MCP config to clipboard"
                                }
                            }
                        }
                        AppleButton {
                            variant: "secondary"
                            implicitHeight: 26
                            font.pixelSize: 11
                            text: "Copy HTTP Config"
                            ToolTip.visible: hovered
                            ToolTip.text: "Copy Streamable HTTP MCP config with current Bearer token"
                            onClicked: {
                                if (mcpServer) {
                                    mcpServer.copyHttpConfig()
                                    mcpPopup.copyToast = "Copied Streamable HTTP MCP config to clipboard"
                                }
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Label {
                            text: "Bearer Token"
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
                            text: "Rotate Token"
                            onClicked: if (mcpServer) mcpServer.regenerateToken()
                        }
                    }
                }
            }

            // Live AI Audit Log
            RowLayout {
                Layout.fillWidth: true
                Label {
                    text: "AI Audit Log (" + (mcpServer ? mcpServer.callCount : 0) + " calls)"
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    color: AppleTheme.textPrimary
                    Layout.fillWidth: true
                }
                AppleButton {
                    variant: "ghost"
                    implicitHeight: 24
                    font.pixelSize: 10
                    text: "Clear"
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
                        text: "No AI tool calls yet. Enable the switch above and copy the MCP config into your AI client."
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
                    text: "Done"
                    onClicked: mcpPopup.close()
                }
            }
        }
    }
}
