import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import AppleTheme 1.0

// Reusable floating overlay panel with:
// - Smooth title-bar & empty-area drag (parent-space tracking, zero jitter)
// - Full 8-direction resize (all 4 edges + all 4 corners)
// - Complete wheel & mouse event shield (never leaks to underlying plots)
// - Translucent idle opacity transitioning smoothly to 1.0 on hover/interaction
Item {
    id: panel

    property Item boundsItem: parent
    property string title: ""
    property string subtitle: ""
    property real minPanelWidth: 220
    property real minPanelHeight: 160
    property real defaultWidth: 320
    property real defaultHeight: 300
    property real defaultRightMargin: 14
    property real defaultBottomMargin: 14
    property bool collapsible: true
    property bool closable: true
    property bool collapsed: false
    property real idleOpacity: 0.48
    property bool forceOpaque: false

    default property alias contentData: bodyContainer.data
    property alias headerExtraData: headerExtraRow.data

    signal closeRequested()

    readonly property real boundsW: boundsItem ? boundsItem.width : 800
    readonly property real boundsH: boundsItem ? boundsItem.height : 600
    readonly property real titleBarHeight: 34

    property bool positioned: false
    property real px: 0
    property real py: 0
    property real pw: defaultWidth
    property real ph: defaultHeight
    property bool resizingNow: false

    function ensurePositioned() {
        if (!positioned) {
            px = panel.x
            py = panel.y
            pw = panel.width
            ph = collapsed ? ph : panel.height
            positioned = true
        }
    }

    width: Math.min(Math.max(minPanelWidth, pw), Math.max(minPanelWidth, boundsW - 16))
    height: collapsed
            ? titleBarHeight
            : Math.min(Math.max(minPanelHeight, ph), Math.max(minPanelHeight, boundsH - 16))

    x: positioned
       ? Math.max(8, Math.min(Math.max(8, boundsW - width - 8), px))
       : Math.max(8, boundsW - width - defaultRightMargin)
    y: positioned
       ? Math.max(8, Math.min(Math.max(8, boundsH - height - 8), py))
       : Math.max(8, boundsH - height - defaultBottomMargin)

    HoverHandler { id: panelHover }
    opacity: (panelHover.hovered || titleDragArea.pressed || bgDragArea.pressed || resizingNow || forceOpaque || collapsed)
             ? 1.0 : idleOpacity
    Behavior on opacity { NumberAnimation { duration: 150 } }

    Rectangle {
        id: cardFrame
        anchors.fill: parent
        radius: AppleTheme.radiusMd
        color: AppleTheme.cardBg
        border.width: 1
        border.color: (panelHover.hovered || titleDragArea.pressed || resizingNow) ? AppleTheme.accent : AppleTheme.border
        clip: true

        // Complete wheel & mouse shield underneath content; dragging any empty card padding also moves the panel!
        MouseArea {
            id: bgDragArea
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.AllButtons
            property point startGlobal: Qt.point(0, 0)
            property real startX: 0
            property real startY: 0
            onPressed: function(mouse) {
                if (mouse.button === Qt.LeftButton) {
                    panel.ensurePositioned()
                    startGlobal = mapToItem(panel.boundsItem, mouse.x, mouse.y)
                    startX = panel.px
                    startY = panel.py
                }
            }
            onPositionChanged: function(mouse) {
                if (pressed && (mouse.buttons & Qt.LeftButton)) {
                    var cur = mapToItem(panel.boundsItem, mouse.x, mouse.y)
                    panel.px = Math.max(8, Math.min(Math.max(8, panel.boundsW - panel.width - 8), startX + (cur.x - startGlobal.x)))
                    panel.py = Math.max(8, Math.min(Math.max(8, panel.boundsH - panel.height - 8), startY + (cur.y - startGlobal.y)))
                }
            }
            onWheel: function(wheel) { wheel.accepted = true }
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // Full-width Draggable Title Bar (zero dead zones except interactive buttons)
            Rectangle {
                id: titleBar
                Layout.fillWidth: true
                Layout.preferredHeight: panel.titleBarHeight
                Layout.minimumHeight: panel.titleBarHeight
                Layout.maximumHeight: panel.titleBarHeight
                color: AppleTheme.surfaceSubtle

                MouseArea {
                    id: titleDragArea
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.AllButtons
                    cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                    property point startGlobal: Qt.point(0, 0)
                    property real startX: 0
                    property real startY: 0

                    onPressed: function(mouse) {
                        if (mouse.button === Qt.LeftButton) {
                            panel.ensurePositioned()
                            startGlobal = mapToItem(panel.boundsItem, mouse.x, mouse.y)
                            startX = panel.px
                            startY = panel.py
                        }
                    }
                    onPositionChanged: function(mouse) {
                        if (pressed && (mouse.buttons & Qt.LeftButton)) {
                            var cur = mapToItem(panel.boundsItem, mouse.x, mouse.y)
                            panel.px = Math.max(8, Math.min(Math.max(8, panel.boundsW - panel.width - 8), startX + (cur.x - startGlobal.x)))
                            panel.py = Math.max(8, Math.min(Math.max(8, panel.boundsH - panel.height - 8), startY + (cur.y - startGlobal.y)))
                        }
                    }
                    onDoubleClicked: {
                        if (panel.collapsible)
                            panel.collapsed = !panel.collapsed
                    }
                    onWheel: function(wheel) { wheel.accepted = true }
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 6
                    spacing: 4

                    Label {
                        text: "⋮⋮"
                        font.pixelSize: 10
                        color: AppleTheme.textTertiary
                    }
                    Label {
                        text: panel.title
                        font.family: AppleTheme.fontDisplay
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                        color: AppleTheme.textPrimary
                        elide: Text.ElideRight
                        Layout.minimumWidth: 32
                    }
                    Label {
                        visible: panel.subtitle !== ""
                        text: panel.subtitle
                        font.pixelSize: 10
                        color: AppleTheme.textSecondary
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    Item {
                        visible: panel.subtitle === ""
                        Layout.fillWidth: true
                    }

                    Row {
                        id: headerExtraRow
                        visible: !panel.collapsed
                        spacing: 4
                    }

                    AppleButton {
                        visible: panel.collapsible
                        variant: "ghost"
                        pill: false
                        implicitWidth: 22
                        implicitHeight: 22
                        Layout.preferredWidth: 22
                        Layout.preferredHeight: 22
                        font.pixelSize: 12
                        text: panel.collapsed ? "+" : "−"
                        ToolTip.visible: hovered
                        ToolTip.text: panel.collapsed ? "Expand panel" : "Collapse panel"
                        onClicked: panel.collapsed = !panel.collapsed
                    }
                    AppleButton {
                        visible: panel.closable
                        variant: "ghost"
                        pill: false
                        implicitWidth: 22
                        implicitHeight: 22
                        Layout.preferredWidth: 22
                        Layout.preferredHeight: 22
                        font.pixelSize: 12
                        text: "×"
                        ToolTip.visible: hovered
                        ToolTip.text: "Hide panel"
                        onClicked: panel.closeRequested()
                    }
                }

                Rectangle {
                    visible: !panel.collapsed
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: AppleTheme.hairline
                }
            }

            // Content Slot
            Item {
                id: bodyContainer
                visible: !panel.collapsed
                Layout.fillWidth: true
                Layout.fillHeight: true
            }
        }
    }

    // ── 8-Direction Resize Handles (All 4 Edges + All 4 Corners) ───
    component EdgeResizeHandle: MouseArea {
        property int dxSign: 0 // -1 left, 0 none, +1 right
        property int dySign: 0 // -1 top,  0 none, +1 bottom
        property point startGlobal: Qt.point(0, 0)
        property real sX: 0
        property real sY: 0
        property real sW: 0
        property real sH: 0

        z: 30
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton
        cursorShape: {
            if ((dxSign < 0 && dySign < 0) || (dxSign > 0 && dySign > 0)) return Qt.SizeFDiagCursor
            if ((dxSign > 0 && dySign < 0) || (dxSign < 0 && dySign > 0)) return Qt.SizeBDiagCursor
            if (dxSign !== 0) return Qt.SizeHorCursor
            return Qt.SizeVerCursor
        }

        onPressed: function(mouse) {
            panel.ensurePositioned()
            panel.resizingNow = true
            startGlobal = mapToItem(panel.boundsItem, mouse.x, mouse.y)
            sX = panel.px
            sY = panel.py
            sW = panel.pw
            sH = panel.ph
        }
        onPositionChanged: function(mouse) {
            if (!pressed) return
            var cur = mapToItem(panel.boundsItem, mouse.x, mouse.y)
            var dx = cur.x - startGlobal.x
            var dy = cur.y - startGlobal.y

            if (dxSign > 0) {
                var maxRightW = Math.max(panel.minPanelWidth, panel.boundsW - sX - 8)
                panel.pw = Math.max(panel.minPanelWidth, Math.min(maxRightW, sW + dx))
            } else if (dxSign < 0) {
                var maxLeftW = Math.max(panel.minPanelWidth, sX + sW - 8)
                var nw = Math.max(panel.minPanelWidth, Math.min(maxLeftW, sW - dx))
                panel.px = sX + (sW - nw)
                panel.pw = nw
            }

            if (dySign > 0) {
                var maxBotH = Math.max(panel.minPanelHeight, panel.boundsH - sY - 8)
                panel.ph = Math.max(panel.minPanelHeight, Math.min(maxBotH, sH + dy))
            } else if (dySign < 0) {
                var maxTopH = Math.max(panel.minPanelHeight, sY + sH - 8)
                var nh = Math.max(panel.minPanelHeight, Math.min(maxTopH, sH - dy))
                panel.py = sY + (sH - nh)
                panel.ph = nh
            }
        }
        onReleased: panel.resizingNow = false
        onCanceled: panel.resizingNow = false
        onWheel: function(wheel) { wheel.accepted = true }
    }

    // 4 Edges (6px hit strip overhanging 2px outside so it never blocks inner scrollbars)
    EdgeResizeHandle { dxSign: -1; dySign: 0;  x: -2; y: 10; width: 6; height: Math.max(0, panel.height - 20) }
    EdgeResizeHandle { dxSign:  1; dySign: 0;  x: panel.width - 4; y: 10; width: 6; height: Math.max(0, panel.height - 20) }
    EdgeResizeHandle { visible: !panel.collapsed; dxSign: 0; dySign: -1; x: 10; y: -2; width: Math.max(0, panel.width - 20); height: 6 }
    EdgeResizeHandle { visible: !panel.collapsed; dxSign: 0; dySign:  1; x: 10; y: panel.height - 4; width: Math.max(0, panel.width - 20); height: 6 }

    // 4 Corners (12x12px hit zones)
    EdgeResizeHandle { visible: !panel.collapsed; dxSign: -1; dySign: -1; x: -2; y: -2; width: 12; height: 12 }
    EdgeResizeHandle { visible: !panel.collapsed; dxSign:  1; dySign: -1; x: panel.width - 10; y: -2; width: 12; height: 12 }
    EdgeResizeHandle { visible: !panel.collapsed; dxSign: -1; dySign:  1; x: -2; y: panel.height - 10; width: 12; height: 12 }
    EdgeResizeHandle { visible: !panel.collapsed; dxSign:  1; dySign:  1; x: panel.width - 10; y: panel.height - 10; width: 12; height: 12 }
}
