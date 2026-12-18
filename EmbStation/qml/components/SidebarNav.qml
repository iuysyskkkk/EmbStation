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

    signal toolSelected(string toolId)
    signal pinSecondaryRequested(string toolId)
    signal toggleCollapseRequested()
    signal settingsRequested()
    signal aboutRequested()
    signal toggleThemeRequested()
    signal managePluginsRequested()

    implicitWidth: collapsed ? 68 : 228
    color: AppleTheme.sidebarBg

    Behavior on implicitWidth { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: collapsed ? 10 : 14
        spacing: 12

        // ── Brand Header ─────────────────────────────────────
        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            Image {
                source: "qrc:/icons/app.png"
                Layout.preferredWidth: 26
                Layout.preferredHeight: 26
                Layout.alignment: Qt.AlignVCenter
                fillMode: Image.PreserveAspectFit
                smooth: true
            }

            ColumnLayout {
                visible: !sidebar.collapsed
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

            AppleButton {
                visible: !sidebar.collapsed
                variant: "ghost"
                pill: false
                implicitWidth: 28
                implicitHeight: 28
                text: "«"
                ToolTip.visible: hovered
                ToolTip.text: "Collapse Sidebar"
                onClicked: sidebar.toggleCollapseRequested()
            }
        }

        AppleButton {
            visible: sidebar.collapsed
            Layout.alignment: Qt.AlignHCenter
            variant: "ghost"
            pill: false
            implicitWidth: 34
            implicitHeight: 28
            text: "»"
            ToolTip.visible: hovered
            ToolTip.text: "Expand Sidebar"
            onClicked: sidebar.toggleCollapseRequested()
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
                height: sidebar.collapsed ? 10 : 28
                Label {
                    visible: !sidebar.collapsed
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
                    visible: sidebar.collapsed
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
                height: sidebar.collapsed ? 44 : 50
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

                ToolTip.visible: sidebar.collapsed && navMouse.containsMouse
                ToolTip.text: model.name + " (" + model.statusText + ")"

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: sidebar.collapsed ? 0 : 10
                    anchors.rightMargin: sidebar.collapsed ? 0 : 10
                    spacing: 10

                    // Monogram Icon Badge
                    Rectangle {
                        Layout.alignment: sidebar.collapsed ? Qt.AlignHCenter | Qt.AlignVCenter : Qt.AlignVCenter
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
                        visible: !sidebar.collapsed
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
            visible: !sidebar.collapsed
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
            visible: !sidebar.collapsed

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
            visible: sidebar.collapsed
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

    // Subtle right hairline divider
    Rectangle {
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        width: 1
        color: AppleTheme.hairline
    }
}
