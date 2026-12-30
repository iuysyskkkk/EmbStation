import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore
import AppleTheme 1.0
import EmbScope 1.0
import "qrc:/components"

Page {
    id: scopePage

    property alias showChannelsPanel: scopeUiSettings.showChannelsPanel
    property alias showCommandsPanel: scopeUiSettings.showCommandsPanel
    property alias gridColumns: scopeUiSettings.gridColumns

    Settings {
        id: scopeUiSettings
        category: "ScopeUi"
        property bool showChannelsPanel: true
        property bool showCommandsPanel: false
        property int gridColumns: 1
    }

    readonly property var latestTextMap: scopeapp ? scopeapp.channelLatestTexts : ({})

    readonly property int lastExpandedGroupId: {
        if (!scopeapp || !scopeapp.groupsList) return -1
        var list = scopeapp.groupsList
        for (var i = list.length - 1; i >= 0; --i) {
            if (!list[i].collapsed)
                return list[i].id
        }
        return -1
    }

    // Centralized drag state in top overlay so ScrollView / Repeater never breaks drag-and-drop
    property int draggingChannelIndex: -1
    property string draggingChannelName: ""
    property string draggingChannelColor: "#0071E3"
    property int draggingGroupId: -1
    property string draggingGroupName: ""
    property int dropTargetGroupId: -1
    property real dragX: 0
    property real dragY: 0

    function beginChannelDrag(chIdx, chName, chColor, overlayPt) {
        draggingGroupId = -1
        draggingChannelIndex = chIdx
        draggingChannelName = chName
        draggingChannelColor = chColor
        dragX = overlayPt.x
        dragY = overlayPt.y
    }

    function updateChannelDrag(overlayPt) {
        if (draggingChannelIndex < 0) return
        dragX = overlayPt.x
        dragY = overlayPt.y
    }

    function finishChannelDrag() {
        if (draggingChannelIndex < 0) return
        dragGhost.Drag.drop()
        draggingChannelIndex = -1
    }

    function cancelChannelDrag() {
        draggingChannelIndex = -1
    }

    function hitTestPlotGroup(overlayPt) {
        if (!plotGrid) return -1
        var gp = dragOverlay.mapToItem(plotGrid, overlayPt.x, overlayPt.y)
        for (var i = 0; i < plotGrid.children.length; ++i) {
            var item = plotGrid.children[i]
            if (item && item.visible && item.gid !== undefined) {
                if (gp.x >= item.x && gp.x <= item.x + item.width
                    && gp.y >= item.y && gp.y <= item.y + item.height) {
                    return item.gid
                }
            }
        }
        return -1
    }

    function beginGroupDrag(gid, gName, overlayPt) {
        draggingChannelIndex = -1
        draggingGroupId = gid
        draggingGroupName = gName
        dragX = overlayPt.x
        dragY = overlayPt.y
        dropTargetGroupId = hitTestPlotGroup(overlayPt)
    }

    function updateGroupDrag(overlayPt) {
        if (draggingGroupId < 0) return
        dragX = overlayPt.x
        dragY = overlayPt.y
        dropTargetGroupId = hitTestPlotGroup(overlayPt)
    }

    function finishGroupDrag() {
        if (draggingGroupId < 0) return
        var srcGid = draggingGroupId
        var dstGid = dropTargetGroupId
        if (dstGid >= 0 && dstGid !== srcGid && scopeapp) {
            scopeapp.moveGroup(srcGid, dstGid)
        } else {
            groupDragGhost.Drag.drop()
        }
        draggingGroupId = -1
        dropTargetGroupId = -1
    }

    function cancelGroupDrag() {
        draggingGroupId = -1
        dropTargetGroupId = -1
    }

    background: Rectangle { color: AppleTheme.windowBg }

    // Support dragging a .embcap/.csv capture (replay) or .json profile directly onto the Wave Scope page
    DropArea {
        anchors.fill: parent
        keys: ["text/uri-list"]
        onDropped: function(drop) {
            if (drop.hasUrls && drop.urls.length > 0 && scopeapp) {
                var u = String(drop.urls[0])
                var low = u.toLowerCase()
                if (low.endsWith(".embcap") || low.endsWith(".csv"))
                    scopeapp.loadCaptureFromUrl(u)
                else if (low.endsWith(".json"))
                    scopeapp.importProfileFromUrl(u)
            }
        }
    }

    // Floating overlay parent for cross-pane channel drag ghost (never clipped by ScrollView)
    Item {
        id: dragOverlay
        anchors.fill: parent
        z: 999

        Rectangle {
            id: dragGhost
            visible: scopePage.draggingChannelIndex >= 0
            width: 176
            height: 32
            x: Math.max(8, Math.min(dragOverlay.width - width - 8, scopePage.dragX - width / 2))
            y: Math.max(8, Math.min(dragOverlay.height - height - 8, scopePage.dragY - height / 2))
            radius: AppleTheme.radiusSm
            color: AppleTheme.dark ? "#22242A" : "#FFFFFF"
            border.color: AppleTheme.accent
            border.width: 2

            Drag.active: scopePage.draggingChannelIndex >= 0
            Drag.hotSpot.x: Math.max(4, Math.min(width - 4, scopePage.dragX - x))
            Drag.hotSpot.y: Math.max(4, Math.min(height - 4, scopePage.dragY - y))
            Drag.keys: ["scope-channel"]

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                spacing: 8
                Rectangle {
                    width: 9; height: 9; radius: 4.5
                    color: scopePage.draggingChannelColor
                }
                Label {
                    Layout.fillWidth: true
                    text: scopePage.draggingChannelName
                    font.family: AppleTheme.fontSans
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    color: AppleTheme.textPrimary
                    elide: Text.ElideRight
                }
            }
        }

        Rectangle {
            id: groupDragGhost
            visible: scopePage.draggingGroupId >= 0
            width: Math.min(200, Math.max(96, groupGhostRow.implicitWidth + 24))
            height: 30
            x: Math.max(8, Math.min(dragOverlay.width - width - 8, scopePage.dragX - 24))
            y: Math.max(8, Math.min(dragOverlay.height - height - 8, scopePage.dragY - height / 2))
            radius: AppleTheme.radiusSm
            color: AppleTheme.dark ? "#22242A" : "#FFFFFF"
            border.color: AppleTheme.accent
            border.width: 2

            Drag.active: scopePage.draggingGroupId >= 0
            Drag.hotSpot.x: Math.max(4, Math.min(width - 4, scopePage.dragX - x))
            Drag.hotSpot.y: Math.max(4, Math.min(height - 4, scopePage.dragY - y))
            Drag.keys: ["scope-group"]

            Row {
                id: groupGhostRow
                anchors.centerIn: parent
                spacing: 6
                Label {
                    text: "⋮⋮"
                    font.pixelSize: 12
                    color: AppleTheme.accent
                }
                Label {
                    text: scopePage.draggingGroupName
                    font.family: AppleTheme.fontDisplay
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    color: AppleTheme.textPrimary
                }
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 6
        spacing: 4

        // ── 1. Multi-Source Port & Protocol Toolbar ───────────
        ScopeSourceBar {
            Layout.fillWidth: true
            scope: scopeapp
            showChannelsPanel: scopePage.showChannelsPanel
            showCommandsPanel: scopePage.showCommandsPanel
            gridColumns: scopePage.gridColumns
            onToggleChannelsRequested: scopePage.showChannelsPanel = !scopePage.showChannelsPanel
            onToggleCommandsRequested: scopePage.showCommandsPanel = !scopePage.showCommandsPanel
            onToggleGridColumnsRequested: scopePage.gridColumns = (scopePage.gridColumns === 1 ? 2 : 1)
            onProtocolHelpRequested: protocolSpecPopup.open()
        }

        // ── 1b. Offline Capture Replay Bar (shown when a capture is loaded) ─
        AppleCard {
            visible: scopeapp && scopeapp.replayLoaded
            Layout.fillWidth: true
            implicitHeight: 44
            color: AppleTheme.accentTint
            border.color: Qt.rgba(AppleTheme.accent.r, AppleTheme.accent.g, AppleTheme.accent.b, 0.35)

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 8

                AppleBadge {
                    tone: (scopeapp && scopeapp.replayPlaying) ? "success" : "accent"
                    text: (scopeapp && scopeapp.replayPlaying) ? qsTr("PLAYING") : qsTr("REPLAY")
                }

                Label {
                    text: scopeapp ? scopeapp.replayFileName : ""
                    font.family: AppleTheme.fontSans
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    color: AppleTheme.textPrimary
                    elide: Text.ElideMiddle
                    Layout.maximumWidth: 200
                }

                AppleButton {
                    variant: (scopeapp && scopeapp.replayPlaying) ? "tinted" : "primary"
                    font.pixelSize: 11
                    text: (scopeapp && scopeapp.replayPlaying) ? qsTr("⏸ Pause") : qsTr("▶ Play")
                    onClicked: if (scopeapp) scopeapp.toggleReplayPlay()
                }

                AppleButton {
                    variant: "secondary"
                    font.pixelSize: 11
                    text: qsTr("Full View")
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Show 100% of captured waveform without playback clipping")
                    onClicked: if (scopeapp) scopeapp.replayFullView()
                }

                AppleSlider {
                    id: replayScrubber
                    Layout.fillWidth: true
                    from: scopeapp ? scopeapp.replayStartSec : 0
                    to: scopeapp ? Math.max(scopeapp.replayStartSec + 0.001, scopeapp.replayEndSec) : 1
                    value: scopeapp ? scopeapp.replayPositionSec : 0
                    onMoved: if (scopeapp) scopeapp.seekReplay(value)
                }

                Label {
                    font.family: AppleTheme.fontMono
                    font.pixelSize: 11
                    color: AppleTheme.textPrimary
                    text: {
                        if (!scopeapp) return "0.00s / 0.00s"
                        var cur = Math.max(0, scopeapp.replayPositionSec - scopeapp.replayStartSec)
                        var tot = Math.max(0, scopeapp.replayEndSec - scopeapp.replayStartSec)
                        return cur.toFixed(2) + "s / " + tot.toFixed(2) + "s"
                    }
                }

                Label {
                    text: qsTr("Speed")
                    font.pixelSize: 11
                    color: AppleTheme.textSecondary
                }

                AppleComboBox {
                    Layout.preferredWidth: 74
                    model: ["0.25x", "0.5x", "1x", "2x", "4x"]
                    currentIndex: {
                        if (!scopeapp) return 2
                        var sp = scopeapp.replaySpeed
                        if (sp <= 0.3) return 0
                        if (sp <= 0.7) return 1
                        if (sp <= 1.5) return 2
                        if (sp <= 3.0) return 3
                        return 4
                    }
                    onActivated: {
                        var speeds = [0.25, 0.5, 1.0, 2.0, 4.0]
                        if (scopeapp && currentIndex >= 0 && currentIndex < speeds.length)
                            scopeapp.replaySpeed = speeds[currentIndex]
                    }
                }

                AppleButton {
                    variant: "ghost"
                    pill: false
                    implicitWidth: 26
                    implicitHeight: 26
                    text: "×"
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Close replay bar")
                    onClicked: if (scopeapp) scopeapp.closeReplay()
                }
            }
        }

        // ── 2. Main Split Stage: Full-Width Plots + Optional Command Drawer + Floating Groups Panel ─
        Item {
            id: stageContainer
            Layout.fillWidth: true
            Layout.fillHeight: true

            RowLayout {
                anchors.fill: parent
                spacing: 4

                // Center Multi-Group Oscilloscope Canvas (1-Col aligned stack or 2-Col widescreen grid!)
                GridLayout {
                    id: plotGrid
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    columns: scopePage.gridColumns
                    rowSpacing: 4
                    columnSpacing: 4

                Repeater {
                    model: scopeapp ? scopeapp.groupsList : []

                    delegate: AppleCard {
                        id: plotCard
                        readonly property var groupData: modelData
                        readonly property int gid: groupData.id
                        readonly property var chList: groupData.channels || []
                        readonly property int visibleTrackCount: {
                            var cnt = 0
                            for (var i = 0; i < chList.length; ++i) {
                                if (chList[i].visible) ++cnt
                            }
                            return Math.max(1, cnt)
                        }
                        readonly property bool compactLogicCard: !!groupData.isLogic && !groupData.collapsed && scopePage.gridColumns === 1
                        readonly property int compactLogicHeight: Math.min(220, Math.max(68, visibleTrackCount * 28 + 38 + (gid === scopePage.lastExpandedGroupId ? 14 : 0)))

                        Layout.fillWidth: true
                        Layout.columnSpan: groupData.collapsed ? scopePage.gridColumns : 1
                        Layout.fillHeight: !groupData.collapsed && !compactLogicCard
                        Layout.preferredHeight: groupData.collapsed ? 30 : (compactLogicCard ? compactLogicHeight : -1)
                        Layout.minimumHeight: groupData.collapsed ? 30 : (compactLogicCard ? compactLogicHeight : 115)
                        opacity: scopePage.draggingGroupId === plotCard.gid ? 0.42 : 1.0
                        readonly property bool isDropHover: (plotDrop.containsDrag && scopePage.draggingChannelIndex >= 0)
                                                            || (scopePage.dropTargetGroupId === plotCard.gid
                                                                && scopePage.draggingGroupId >= 0
                                                                && scopePage.draggingGroupId !== plotCard.gid)
                        border.color: isDropHover ? AppleTheme.accent : AppleTheme.hairline
                        border.width: isDropHover ? 2 : 1

                        // Allow dragging channels onto a plot pane OR dragging plot groups to reorder them!
                        DropArea {
                            id: plotDrop
                            anchors.fill: parent
                            keys: ["scope-channel", "scope-group"]
                            onDropped: function(drop) {
                                if (!scopeapp) return
                                if (scopePage.draggingChannelIndex >= 0) {
                                    scopeapp.moveChannelToGroup(scopePage.draggingChannelIndex, plotCard.gid)
                                    drop.accept()
                                } else if (scopePage.draggingGroupId >= 0 && scopePage.draggingGroupId !== plotCard.gid) {
                                    scopeapp.moveGroup(scopePage.draggingGroupId, plotCard.gid)
                                    drop.accept()
                                }
                            }
                        }

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 4
                            spacing: 2

                            // Group Plot Header + Channel Legend Chips (click to expand/collapse, drag to reorder!)
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 22
                                radius: AppleTheme.radiusSm
                                color: headerMouse.containsMouse ? AppleTheme.surfaceHover : "transparent"

                                MouseArea {
                                    id: headerMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                                    preventStealing: true
                                    cursorShape: dragStarted ? Qt.ClosedHandCursor : Qt.PointingHandCursor
                                    property point pressPt: Qt.point(0, 0)
                                    property bool dragStarted: false

                                    onPressed: function(mouse) {
                                        if (mouse.button === Qt.RightButton) {
                                            if (scopeapp) scopeapp.soloGroup(plotCard.gid)
                                            return
                                        }
                                        pressPt = Qt.point(mouse.x, mouse.y)
                                        dragStarted = false
                                    }
                                    onPositionChanged: function(mouse) {
                                        if (!pressed || !(mouse.buttons & Qt.LeftButton)) return
                                        if (!dragStarted && (Math.abs(mouse.x - pressPt.x) > 6 || Math.abs(mouse.y - pressPt.y) > 6)) {
                                            dragStarted = true
                                            var p0 = headerMouse.mapToItem(dragOverlay, mouse.x, mouse.y)
                                            scopePage.beginGroupDrag(plotCard.gid, groupData.name, p0)
                                        }
                                        if (dragStarted) {
                                            var p = headerMouse.mapToItem(dragOverlay, mouse.x, mouse.y)
                                            scopePage.updateGroupDrag(p)
                                        }
                                    }
                                    onReleased: function(mouse) {
                                        if (mouse.button !== Qt.LeftButton) return
                                        if (dragStarted) {
                                            scopePage.finishGroupDrag()
                                            dragStarted = false
                                        } else if (scopeapp) {
                                            scopeapp.setGroupCollapsed(plotCard.gid, !groupData.collapsed)
                                        }
                                    }
                                    onCanceled: {
                                        if (dragStarted) {
                                            scopePage.cancelGroupDrag()
                                            dragStarted = false
                                        }
                                    }
                                    Component.onDestruction: {
                                        if (dragStarted)
                                            scopePage.cancelGroupDrag()
                                    }
                                }

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 2
                                    anchors.rightMargin: 2
                                    spacing: 6

                                    Label {
                                        text: "⋮⋮"
                                        font.pixelSize: 10
                                        color: headerMouse.containsMouse ? AppleTheme.accent : AppleTheme.textTertiary
                                    }

                                    Label {
                                        text: groupData.name
                                        font.family: AppleTheme.fontDisplay
                                        font.pixelSize: 12
                                        font.weight: Font.DemiBold
                                        color: AppleTheme.textPrimary
                                    }

                                    // Interactive Stacked Channel Legend Pills (Click: toggle visibility, Right-click: solo/show-all)
                                    Flickable {
                                        id: legendFlick
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: 24
                                        clip: true
                                        contentWidth: legendRow.implicitWidth
                                        contentHeight: height
                                        interactive: contentWidth > width
                                        flickableDirection: Flickable.HorizontalFlick

                                        Row {
                                            id: legendRow
                                            anchors.verticalCenter: parent.verticalCenter
                                            spacing: 4
                                            Repeater {
                                                model: plotCard.chList
                                                delegate: Rectangle {
                                                    id: chPill
                                                    readonly property bool chVis: !!modelData.visible
                                                    height: 20
                                                    width: pillRow.implicitWidth + 10
                                                    radius: 5
                                                    color: chPillMouse.containsMouse ? AppleTheme.surfaceHover : "transparent"
                                                    border.width: chPillMouse.containsMouse ? 1 : 0
                                                    border.color: AppleTheme.hairline

                                                    Row {
                                                        id: pillRow
                                                        anchors.centerIn: parent
                                                        spacing: 4
                                                        opacity: chPill.chVis ? 1.0 : 0.42

                                                        Rectangle {
                                                            anchors.verticalCenter: parent.verticalCenter
                                                            width: 8
                                                            height: 8
                                                            radius: 4
                                                            color: chPill.chVis ? modelData.color : "transparent"
                                                            border.width: chPill.chVis ? 0 : 1.5
                                                            border.color: modelData.color
                                                        }

                                                        Label {
                                                            readonly property string liveVal: scopePage.latestTextMap[String(modelData.index)] || ""
                                                            text: modelData.name + " " + (liveVal !== "" ? liveVal : modelData.latestText)
                                                            font.family: AppleTheme.fontMono
                                                            font.pixelSize: 10
                                                            font.strikeout: !chPill.chVis
                                                            color: chPill.chVis ? AppleTheme.textSecondary : AppleTheme.textTertiary
                                                        }
                                                    }

                                                    MouseArea {
                                                        id: chPillMouse
                                                        anchors.fill: parent
                                                        hoverEnabled: true
                                                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                                                        cursorShape: Qt.PointingHandCursor
                                                        onClicked: function(mouse) {
                                                            if (!scopeapp) return
                                                            if (mouse.button === Qt.RightButton)
                                                                scopeapp.soloGroupChannel(plotCard.gid, modelData.index)
                                                            else
                                                                scopeapp.setChannelVisible(modelData.index, !chPill.chVis)
                                                        }
                                                    }

                                                    ToolTip.visible: chPillMouse.containsMouse
                                                    ToolTip.delay: 450
                                                    ToolTip.text: (chPill.chVis ? qsTr("Click to hide") : qsTr("Click to show"))
                                                                  + " · " + qsTr("Right-click: Solo / Show All")
                                                }
                                            }
                                        }
                                    }

                                    AppleButton {
                                        variant: "secondary"
                                        implicitHeight: 22
                                        font.pixelSize: 10
                                        active: !!groupData.isLogic
                                        text: groupData.isLogic ? qsTr("Logic") : qsTr("Analog")
                                        ToolTip.visible: hovered
                                        ToolTip.text: qsTr("Toggle Analog curve vs Logic/State multi-track rendering")
                                        onClicked: if (scopeapp) scopeapp.setGroupLogicMode(plotCard.gid, !groupData.isLogic)
                                    }

                                    AppleButton {
                                        visible: !groupData.isLogic
                                        variant: "secondary"
                                        implicitHeight: 22
                                        font.pixelSize: 10
                                        active: !!groupData.autoY
                                        text: "Auto Y"
                                        onClicked: if (scopeapp) scopeapp.setGroupAutoY(plotCard.gid, !groupData.autoY)
                                    }

                                    AppleButton {
                                        variant: "ghost"
                                        pill: false
                                        implicitWidth: 22
                                        implicitHeight: 22
                                        font.pixelSize: 12
                                        text: groupData.collapsed ? "+" : "−"
                                        ToolTip.visible: hovered
                                        ToolTip.text: (groupData.collapsed ? qsTr("Expand group") : qsTr("Collapse group"))
                                                      + " · " + qsTr("Right-click: Solo / Expand All")
                                        onClicked: if (scopeapp) scopeapp.setGroupCollapsed(plotCard.gid, !groupData.collapsed)
                                        TapHandler {
                                            acceptedButtons: Qt.RightButton
                                            onTapped: if (scopeapp) scopeapp.soloGroup(plotCard.gid)
                                        }
                                    }

                                    AppleButton {
                                        visible: scopeapp && scopeapp.groupsList.length > 1
                                        variant: "ghost"
                                        pill: false
                                        implicitWidth: 22
                                        implicitHeight: 22
                                        font.pixelSize: 12
                                        text: "×"
                                        ToolTip.visible: hovered
                                        ToolTip.text: qsTr("Delete group (moves channels to first group)")
                                        onClicked: if (scopeapp) scopeapp.removeGroup(plotCard.gid)
                                    }
                                }
                            }

                            // Native High-FPS GPU WavePlot Renderer
                            WavePlot {
                                visible: !groupData.collapsed
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                store: scopeapp ? scopeapp.store : null
                                groupId: plotCard.gid
                                darkTheme: AppleTheme.dark
                                showXAxis: scopePage.gridColumns > 1 || (plotCard.gid === scopePage.lastExpandedGroupId)
                            }
                        }
                    }
                }

                // Auto-create new plot group drop zone (appears whenever dragging a channel — works even with 1 group!)
                Rectangle {
                    visible: scopePage.draggingChannelIndex >= 0
                    Layout.fillWidth: true
                    Layout.columnSpan: scopePage.gridColumns
                    Layout.preferredHeight: 48
                    radius: AppleTheme.radiusMd
                    color: newPlotDrop.containsDrag ? AppleTheme.accentTint : AppleTheme.surfaceSubtle
                    border.color: newPlotDrop.containsDrag ? AppleTheme.accent : AppleTheme.border
                    border.width: newPlotDrop.containsDrag ? 2 : 1.5

                    DropArea {
                        id: newPlotDrop
                        anchors.fill: parent
                        keys: ["scope-channel"]
                        onDropped: function(drop) {
                            if (scopeapp && scopePage.draggingChannelIndex >= 0) {
                                scopeapp.createGroupWithChannel(scopePage.draggingChannelIndex)
                                drop.accept()
                            }
                        }
                    }

                    Label {
                        anchors.centerIn: parent
                        text: newPlotDrop.containsDrag
                              ? (qsTr("Release to create new plot group for") + " \"" + scopePage.draggingChannelName + "\"")
                              : qsTr("+ Drop channel here to auto-create a new plot group")
                        font.family: AppleTheme.fontSans
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                        color: newPlotDrop.containsDrag ? AppleTheme.accent : AppleTheme.textSecondary
                    }
                }
            }

                // Right Panel 2: Custom Commands & Parameter Sliders
                ScopeCommandDrawer {
                    visible: scopePage.showCommandsPanel
                    Layout.fillHeight: true
                    Layout.preferredWidth: 236
                    scope: scopeapp
                }
            }

            // Floating Draggable (full title bar), 8-Edge Resizable, Collapsible & Semi-Transparent Groups Panel
            AppleFloatingPanel {
                id: floatingGroupsWrap
                visible: scopePage.showChannelsPanel
                z: 20
                boundsItem: stageContainer
                title: qsTr("Groups")
                minPanelWidth: 268
                minPanelHeight: 180
                defaultWidth: 304
                defaultHeight: 360
                defaultRightMargin: scopePage.showCommandsPanel ? 250 : 14
                defaultBottomMargin: 14
                idleOpacity: 0.48
                forceOpaque: scopePage.draggingChannelIndex >= 0 || scopePage.draggingGroupId >= 0
                onCloseRequested: scopePage.showChannelsPanel = false

                headerExtraData: [
                    AppleButton {
                        variant: "tinted"
                        pill: false
                        implicitHeight: 22
                        font.pixelSize: 10
                        text: qsTr("+ Group")
                        onClicked: if (scopeapp) scopeapp.addGroup("", false)
                    },
                    AppleButton {
                        variant: "secondary"
                        pill: false
                        implicitHeight: 22
                        font.pixelSize: 10
                        text: qsTr("+ Logic")
                        onClicked: if (scopeapp) scopeapp.addGroup("", true)
                    }
                ]

                ScopeChannelSidebar {
                    id: channelPanel
                    anchors.fill: parent
                    scope: scopeapp
                    dragOverlayParent: dragOverlay
                    draggingChannelIndex: scopePage.draggingChannelIndex
                    draggingGroupId: scopePage.draggingGroupId
                    onBeginChannelDrag: function(chIdx, chName, chColor, pt) { scopePage.beginChannelDrag(chIdx, chName, chColor, pt) }
                    onUpdateChannelDrag: function(pt) { scopePage.updateChannelDrag(pt) }
                    onFinishChannelDrag: scopePage.finishChannelDrag()
                    onCancelChannelDrag: scopePage.cancelChannelDrag()
                    onBeginGroupDrag: function(gid, gName, pt) { scopePage.beginGroupDrag(gid, gName, pt) }
                    onUpdateGroupDrag: function(pt) { scopePage.updateGroupDrag(pt) }
                    onFinishGroupDrag: scopePage.finishGroupDrag()
                    onCancelGroupDrag: scopePage.cancelGroupDrag()
                    onFftRequested: function(chIdx, chName) {
                        scopeFftLoader.pendingChannelIdx = chIdx
                        scopeFftLoader.pendingChannelName = chName
                        if (scopeFftLoader.active && scopeFftLoader.item) {
                            scopeFftLoader.item.openForChannel(chIdx, chName)
                        } else {
                            scopeFftLoader.active = true
                        }
                    }
                }
            }

            // Lazy-loaded FFT Spectrum floating panel (zero startup overhead when unused).
            // Do NOT set anchors.fill: parent on Loader, or Qt Quick forces item.width/height
            // and breaks AppleFloatingPanel's independent resize & title-bar collapse bindings.
            Loader {
                id: scopeFftLoader
                x: 0
                y: 0
                z: 28
                active: false
                source: "qrc:/tools/scope/ScopeFftPanel.qml"
                property int pendingChannelIdx: -1
                property string pendingChannelName: ""

                onLoaded: {
                    item.scope = Qt.binding(function() { return scopeapp })
                    item.boundsItem = stageContainer
                    item.closeRequested.connect(function() { scopeFftLoader.active = false })
                    if (pendingChannelIdx >= 0)
                        item.openForChannel(pendingChannelIdx, pendingChannelName)
                }
            }
        }

        // ── 3. Bottom Telemetry Status & Shortcut Bar ─────────
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 24
            radius: AppleTheme.radiusSm
            color: AppleTheme.surfaceSubtle

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                spacing: 12

                AppleBadge {
                    tone: (scopeapp && scopeapp.connected) ? "success" : "neutral"
                    text: (scopeapp && scopeapp.connected) ? (Math.round(scopeapp.sampleRateHz) + " Hz") : qsTr("Idle")
                }

                Label {
                    font.family: AppleTheme.fontMono
                    font.pixelSize: 11
                    color: AppleTheme.textSecondary
                    text: qsTr("Streams") + ": " + (scopeapp ? scopeapp.streamCount : 0)
                          + "  ·  " + qsTr("Samples") + ": " + (scopeapp ? scopeapp.sampleCount : 0)
                          + "  ·  " + qsTr("X Win") + ": " + (scopeapp ? scopeapp.xWindowText : "10.00 s")
                          + (scopeapp && scopeapp.markerCount > 0 ? ("  ·  " + qsTr("Markers") + ": " + scopeapp.markerCount) : "")
                }

                Label {
                    font.family: AppleTheme.fontMono
                    font.pixelSize: 11
                    font.bold: scopeapp && (scopeapp.droppedFrames > 0 || scopeapp.crcErrors > 0)
                    color: (scopeapp && (scopeapp.droppedFrames > 0 || scopeapp.crcErrors > 0))
                           ? AppleTheme.danger : AppleTheme.textTertiary
                    text: "·  " + qsTr("Drop") + ": " + (scopeapp ? scopeapp.droppedFrames : 0)
                          + (scopeapp && scopeapp.crcErrors > 0 ? ("  ·  " + qsTr("CRC Err") + ": " + scopeapp.crcErrors) : "")
                }

                Item { Layout.fillWidth: true }

                Label {
                    font.pixelSize: 11
                    color: (scopeapp && scopeapp.statusIsError) ? AppleTheme.danger : AppleTheme.textSecondary
                    text: (scopeapp && scopeapp.statusMessage !== "")
                          ? scopeapp.statusMessage
                          : qsTr("Ctrl+Wheel: Zoom X  ·  Shift+Wheel: Zoom Y  ·  Shift+Click: A Cursor  ·  Double-Click: Fit")
                    elide: Text.ElideRight
                    Layout.maximumWidth: 540
                }
            }
        }
    }

    onVisibleChanged: {
        if (!visible && protocolSpecPopup.opened)
            protocolSpecPopup.close()
    }

    // ── Protocol Reference Modal (C Firmware Snippets) ────────
    Popup {
        id: protocolSpecPopup
        popupType: Popup.Item
        anchors.centerIn: parent
        width: 560
        modal: true
        padding: 22

        Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, AppleTheme.dark ? 0.55 : 0.25) }
        background: Rectangle {
            color: AppleTheme.cardBg
            border.color: AppleTheme.hairline
            border.width: 1
            radius: 16
        }

        contentItem: ColumnLayout {
            spacing: 10

            Label {
                text: qsTr("Wave Scope Telemetry Protocols")
                font.family: AppleTheme.fontDisplay
                font.pixelSize: 17
                font.weight: Font.DemiBold
                color: AppleTheme.textPrimary
            }

            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                font.pixelSize: 12
                color: AppleTheme.textSecondary
                text: "Transport-agnostic: send any protocol below over UART / USB-CDC, Native J-Link RTT, TCP (OpenOCD / RTT Telnet), UDP, USB HID, USB Raw (WinUSB), or Local Feeder (Named Pipe / UDP)."
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: AppleTheme.hairline }

            Label { text: "1. EmbPlot (Recommended — Multi-Stream Analog + Logic/State + Marker)"; font.weight: Font.DemiBold; font.pixelSize: 12; color: AppleTheme.accent }
            Label {
                Layout.fillWidth: true
                font.family: AppleTheme.fontMono
                font.pixelSize: 11
                color: AppleTheme.textPrimary
                wrapMode: Text.Wrap
                text: "Header(8B): [AA 55][Type: 0=SYNC,1=UNIFORM,2=MIXED,3=SCHEMA,4=MARKER,5=CMD][Flags][Seq:u16][Len:u16] + Payload + [CRC16?]\nSDKs: sdk/embplot_c/embplot.h (C99) · sdk/embplot_py/embplot.py (Pipe/UDP Feeder)"
            }

            Label { text: "2. CSV / Key:Val (Quick printf / SEGGER_RTT_printf)"; font.weight: Font.DemiBold; font.pixelSize: 12; color: AppleTheme.accent }
            Label {
                Layout.fillWidth: true
                font.family: AppleTheme.fontMono
                font.pixelSize: 11
                color: AppleTheme.textPrimary
                wrapMode: Text.Wrap
                text: "printf(\"Id:%.3f,Iq:%.3f,Speed:%.1f\\n\", id, iq, rpm);\n// or plain CSV:  1.25, 3.40, 1500.0\\n"
            }

            Label { text: "3. JustFloat (VOFA+ Compatible Binary)"; font.weight: Font.DemiBold; font.pixelSize: 12; color: AppleTheme.accent }
            Label {
                Layout.fillWidth: true
                font.family: AppleTheme.fontMono
                font.pixelSize: 11
                color: AppleTheme.textPrimary
                wrapMode: Text.Wrap
                text: "float ch[N] (Little-Endian) + 4-byte tail { 0x00, 0x00, 0x80, 0x7F }"
            }

            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                AppleButton { variant: "primary"; text: "Got it"; onClicked: protocolSpecPopup.close() }
            }
        }
    }
}
