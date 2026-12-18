import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import AppleTheme 1.0

Rectangle {
    id: sidebar
    property var registry
    property string activeToolId: ""
    property string secondaryToolId: ""
    property bool splitEnabled: false
    property bool collapsed: false
    readonly property real collapsedWidth: 68
    readonly property real expandedWidth: 228
    property bool dragging: false
    property real dragWidth: expandedWidth
    readonly property bool compactVisual: dragging ? (dragWidth < 140) : collapsed

    signal toolSelected(string toolId)
    signal pinSecondaryRequested(string toolId)
    signal toggleCollapseRequested()
    signal settingsRequested()
    signal aboutRequested()
    signal toggleThemeRequested()
    signal managePluginsRequested()

    implicitWidth: dragging
                   ? Math.max(collapsedWidth, Math.min(expandedWidth, dragWidth))
                   : (collapsed ? collapsedWidth : expandedWidth)
    color: AppleTheme.sidebarBg
    clip: true

    Behavior on implicitWidth {
        enabled: !sidebar.dragging
        NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: sidebar.compactVisual ? 10 : 14
        spacing: 12

        // ── Brand Header ─────────────────────────────────────
        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            Image {
                source: "qrc:/icons/app.png"
                Layout.preferredWidth: 26
                Layout.preferredHeight: 26
                Layout.alignment: sidebar.compactVisual ? (Qt.AlignHCenter | Qt.AlignVCenter) : Qt.AlignVCenter
                Layout.fillWidth: sidebar.compactVisual
                fillMode: Image.PreserveAspectFit
                smooth: true
            }

            ColumnLayout {
                visible: !sidebar.compactVisual
                Layout.fillWidth: true
                spacing: 0
                Label {
                    Layout.fillWidth: true
                    text: "EmbStation"
                    font.family: AppleTheme.fontDisplay
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                    color: AppleTheme.textPrimary
                    elide: Text.ElideRight
                }
                Label {
                    text: "Embedded Workstation"
                    font.family: AppleTheme.fontSans
                    font.pixelSize: 10
                    color: AppleTheme.textTertiary
                }
            }
        }

        // ── Dynamic Extensible Tool List (from ToolRegistry) ─
        ListView {
            id: toolList
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: sidebar.registry
            spacing: 4
            boundsBehavior: Flickable.StopAtBounds

            section.property: "category"
            section.criteria: ViewSection.FullString
            section.delegate: Item {
                width: toolList.width
                height: sidebar.compactVisual ? 10 : 28
                Label {
                    visible: !sidebar.compactVisual
                    anchors.left: parent.left
                    anchors.leftMargin: 10
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 4
                    text: section.toUpperCase()
                    font.family: AppleTheme.fontSans
                    font.pixelSize: 10
                    font.weight: Font.DemiBold
                    font.letterSpacing: 0.8
                    color: AppleTheme.textTertiary
                }
                Rectangle {
                    visible: sidebar.compactVisual
                    anchors.centerIn: parent
                    width: 24
                    height: 1
                    color: AppleTheme.hairline
                }
            }

            delegate: Rectangle {
                id: navItem
                readonly property bool isSelected: sidebar.activeToolId === model.toolId
                readonly property bool isSecondary: sidebar.splitEnabled && sidebar.secondaryToolId === model.toolId

                width: toolList.width
                height: sidebar.compactVisual ? 44 : 50
                radius: AppleTheme.radiusMd
                color: isSelected
                       ? AppleTheme.accentTint
                       : (navMouse.containsMouse ? AppleTheme.surfaceHover : "transparent")

                Behavior on color { ColorAnimation { duration: 120 } }

                MouseArea {
                    id: navMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    onClicked: function(mouse) {
                        if (mouse.button === Qt.RightButton)
                            sidebar.pinSecondaryRequested(model.toolId)
                        else
                            sidebar.toolSelected(model.toolId)
                    }
                }

                ToolTip.visible: sidebar.compactVisual && navMouse.containsMouse
                ToolTip.text: model.name + " (" + model.statusText + ")"

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: sidebar.compactVisual ? 0 : 10
                    anchors.rightMargin: sidebar.compactVisual ? 0 : 10
                    spacing: 10

                    // Monogram Icon Badge
                    Rectangle {
                        Layout.alignment: sidebar.compactVisual ? Qt.AlignHCenter | Qt.AlignVCenter : Qt.AlignVCenter
                        Layout.fillWidth: false
                        implicitWidth: 32
                        implicitHeight: 32
                        radius: 9
                        color: navItem.isSelected ? AppleTheme.accent : AppleTheme.surfaceSubtle

                        Text {
                            anchors.centerIn: parent
                            text: model.iconGlyph
                            font.family: AppleTheme.fontMono
                            font.pixelSize: 10
                            font.bold: true
                            color: navItem.isSelected ? AppleTheme.accentOnFill : AppleTheme.textPrimary
                        }

                        // Live active status dot
                        Rectangle {
                            visible: model.active
                            width: 8
                            height: 8
                            radius: 4
                            color: AppleTheme.success
                            border.width: 1.5
                            border.color: AppleTheme.sidebarBg
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: -2
                        }
                    }

                    // Title + Live Status
                    ColumnLayout {
                        visible: !sidebar.compactVisual
                        Layout.fillWidth: true
                        spacing: 1

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            Label {
                                text: model.name
                                font.family: AppleTheme.fontSans
                                font.pixelSize: 13
                                font.weight: navItem.isSelected ? Font.DemiBold : Font.Medium
                                color: navItem.isSelected ? AppleTheme.accent : AppleTheme.textPrimary
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                            Label {
                                visible: navItem.isSecondary
                                text: "2"
                                font.pixelSize: 9
                                font.bold: true
                                color: AppleTheme.accent
                                padding: 2
                            }
                        }

                        Label {
                            text: model.statusText
                            font.family: AppleTheme.fontSans
                            font.pixelSize: 11
                            color: model.active ? AppleTheme.success : AppleTheme.textTertiary
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }
                }
            }
        }

        // ── Bottom Utility Controls ──────────────────────────
        Rectangle { Layout.fillWidth: true; height: 1; color: AppleTheme.hairline }

        AppleButton {
            visible: !sidebar.compactVisual
            Layout.fillWidth: true
            variant: "tinted"
            pill: false
            text: "+ Tools & Plugins"
            ToolTip.visible: hovered
            ToolTip.text: "Add external plugins, manage tool visibility, or load custom Wave Scope codecs"
            onClicked: sidebar.managePluginsRequested()
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            visible: !sidebar.compactVisual

            AppleButton {
                Layout.fillWidth: true
                variant: "secondary"
                pill: false
                text: AppleTheme.dark ? "Light Mode" : "Dark Mode"
                ToolTip.visible: hovered
                ToolTip.text: "Toggle Appearance (Ctrl+D)"
                onClicked: sidebar.toggleThemeRequested()
            }
            AppleButton {
                variant: "secondary"
                pill: false
                implicitWidth: 34
                text: "⚙"
                ToolTip.visible: hovered
                ToolTip.text: "Settings (Ctrl+,)"
                onClicked: sidebar.settingsRequested()
            }
            AppleButton {
                variant: "ghost"
                pill: false
                implicitWidth: 30
                text: "?"
                ToolTip.visible: hovered
                ToolTip.text: "About"
                onClicked: sidebar.aboutRequested()
            }
        }

        ColumnLayout {
            visible: sidebar.compactVisual
            Layout.alignment: Qt.AlignHCenter
            spacing: 6
            AppleButton {
                variant: "tinted"
                pill: false
                implicitWidth: 34
                text: "+"
                ToolTip.visible: hovered
                ToolTip.text: "Tools & Plugins Manager"
                onClicked: sidebar.managePluginsRequested()
            }
            AppleButton {
                variant: "ghost"
                pill: false
                implicitWidth: 34
                text: AppleTheme.dark ? "☀" : "☾"
                ToolTip.visible: hovered
                ToolTip.text: "Toggle Theme (Ctrl+D)"
                onClicked: sidebar.toggleThemeRequested()
            }
            AppleButton {
                variant: "ghost"
                pill: false
                implicitWidth: 34
                text: "⚙"
                ToolTip.visible: hovered
                ToolTip.text: "Settings (Ctrl+,)"
                onClicked: sidebar.settingsRequested()
            }
        }
    }

    // Subtle right hairline divider (accent glow while dragging)
    Rectangle {
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        width: sidebar.dragging ? 2 : 1
        color: sidebar.dragging ? AppleTheme.accent : AppleTheme.hairline
        Behavior on color { ColorAnimation { duration: 120 } }
    }
}
