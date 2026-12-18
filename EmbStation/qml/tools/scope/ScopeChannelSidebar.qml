import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import AppleTheme 1.0
import "qrc:/components"

AppleCard {
    id: channelSidebar

    property var scope
    property Item dragOverlayParent: null
    property int draggingChannelIndex: -1
    property string draggingChannelName: ""
    property string draggingChannelColor: "#0071E3"

    readonly property var paletteColors: [
        "#0071E3", "#30D158", "#FF9F0A", "#FF453A",
        "#BF5AF2", "#64D2FF", "#FF375F", "#FFD60A", "#5E5CE6"
    ]

    function nextColor(curHex) {
        var idx = paletteColors.indexOf((curHex || "").toUpperCase())
        return paletteColors[(idx + 1) % paletteColors.length]
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 10
        spacing: 8

        // Header
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Label {
                text: "Groups & Channels"
                font.family: AppleTheme.fontDisplay
                font.pixelSize: 13
                font.weight: Font.DemiBold
                color: AppleTheme.textPrimary
                Layout.fillWidth: true
            }
            AppleButton {
                variant: "tinted"
                implicitHeight: 24
                font.pixelSize: 11
                text: "+ Group"
                onClicked: if (scope) scope.addGroup()
            }
        }

        Label {
            Layout.fillWidth: true
            text: "Drag any channel into a group or plot pane to stack"
            font.pixelSize: 10
            color: AppleTheme.textTertiary
            wrapMode: Text.Wrap
        }

        // Scrollable Group Drop Cards
        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: availableWidth

            ColumnLayout {
                width: parent.width
                spacing: 8

                Repeater {
                    model: scope ? scope.groupsList : []

                    delegate: Rectangle {
                        id: groupDropCard
                        readonly property var groupData: modelData
                        readonly property int gid: groupData.id
                        readonly property var chList: groupData.channels || []

                        Layout.fillWidth: true
                        implicitHeight: groupCol.implicitHeight + 16
                        radius: AppleTheme.radiusMd
                        color: groupDrop.containsDrag ? AppleTheme.accentTint : AppleTheme.surfaceSubtle
                        border.color: groupDrop.containsDrag ? AppleTheme.accent : AppleTheme.hairline
                        border.width: groupDrop.containsDrag ? 2 : 1

                        DropArea {
                            id: groupDrop
                            anchors.fill: parent
                            keys: ["scope-channel"]
                            onDropped: function(drop) {
                                if (scope && channelSidebar.draggingChannelIndex >= 0) {
                                    scope.moveChannelToGroup(channelSidebar.draggingChannelIndex, groupDropCard.gid)
                                    drop.accept()
                                }
                            }
                        }

                        ColumnLayout {
                            id: groupCol
                            anchors.fill: parent
                            anchors.margins: 8
                            spacing: 6

                            // Group Title Row
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 4

                                TextInput {
                                    Layout.fillWidth: true
                                    text: groupData.name
                                    font.family: AppleTheme.fontSans
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                    color: AppleTheme.textPrimary
                                    selectByMouse: true
                                    onEditingFinished: if (scope) scope.renameGroup(groupDropCard.gid, text)
                                }

                                AppleButton {
                                    variant: "ghost"
                                    implicitHeight: 20
                                    font.pixelSize: 10
                                    active: !!groupData.autoY
                                    text: "Auto Y"
                                    onClicked: if (scope) scope.setGroupAutoY(groupDropCard.gid, !groupData.autoY)
                                }

                                AppleButton {
                                    visible: scope && scope.groupsList.length > 1
                                    variant: "ghost"
                                    pill: false
                                    implicitWidth: 20
                                    implicitHeight: 20
                                    font.pixelSize: 10
                                    text: "✕"
                                    ToolTip.visible: hovered
                                    ToolTip.text: "Delete group (moves channels to Group 1)"
                                    onClicked: if (scope) scope.removeGroup(groupDropCard.gid)
                                }
                            }

                            // Channel Pills inside this Group (Draggable!)
                            Repeater {
                                model: groupDropCard.chList

                                delegate: Rectangle {
                                    id: chPill
                                    readonly property var chData: modelData
                                    Layout.fillWidth: true
                                    implicitHeight: 30
                                    radius: AppleTheme.radiusSm
                                    color: AppleTheme.cardBg
                                    border.color: AppleTheme.hairline
                                    border.width: 1
                                    opacity: chData.visible ? 1.0 : 0.48

                                    // Invisible drag proxy that moves across the entire window cleanly
                                    Item {
                                        id: dragProxy
                                        width: chPill.width
                                        height: chPill.height
                                        Drag.active: dragArea.drag.active
                                        Drag.hotSpot.x: width / 2
                                        Drag.hotSpot.y: height / 2
                                        Drag.keys: ["scope-channel"]

                                        states: State {
                                            when: dragArea.drag.active
                                            ParentChange {
                                                target: dragProxy
                                                parent: channelSidebar.dragOverlayParent || channelSidebar
                                            }
                                        }

                                        Rectangle {
                                            visible: dragArea.drag.active
                                            anchors.fill: parent
                                            radius: AppleTheme.radiusSm
                                            color: AppleTheme.cardBg
                                            border.color: AppleTheme.accent
                                            border.width: 1.5
                                            opacity: 0.92
                                            RowLayout {
                                                anchors.fill: parent
                                                anchors.margins: 6
                                                spacing: 6
                                                Rectangle { width: 8; height: 8; radius: 4; color: chData.color }
                                                Label {
                                                    text: chData.name
                                                    font.pixelSize: 11
                                                    font.weight: Font.DemiBold
                                                    color: AppleTheme.textPrimary
                                                }
                                            }
                                        }
                                    }

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 6
                                        anchors.rightMargin: 6
                                        spacing: 6

                                        // Drag handle
                                        Item {
                                            Layout.preferredWidth: 16
                                            Layout.fillHeight: true
                                            Label {
                                                anchors.centerIn: parent
                                                text: "⋮⋮"
                                                font.pixelSize: 11
                                                color: AppleTheme.textTertiary
                                            }
                                            MouseArea {
                                                id: dragArea
                                                anchors.fill: parent
                                                cursorShape: Qt.OpenHandCursor
                                                drag.target: dragProxy
                                                onPressed: function(mouse) {
                                                    channelSidebar.draggingChannelIndex = chData.index
                                                    channelSidebar.draggingChannelName = chData.name
                                                    channelSidebar.draggingChannelColor = chData.color
                                                    var p = chPill.mapToItem(channelSidebar.dragOverlayParent || channelSidebar, 0, 0)
                                                    dragProxy.x = p.x
                                                    dragProxy.y = p.y
                                                }
                                                onReleased: {
                                                    dragProxy.Drag.drop()
                                                    dragProxy.x = 0
                                                    dragProxy.y = 0
                                                    channelSidebar.draggingChannelIndex = -1
                                                }
                                            }
                                        }

                                        // Clickable color swatch (cycles Apple palette)
                                        Rectangle {
                                            width: 10
                                            height: 10
                                            radius: 5
                                            color: chData.color
                                            MouseArea {
                                                anchors.fill: parent
                                                anchors.margins: -4
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: if (scope) scope.setChannelColor(chData.index, channelSidebar.nextColor(chData.color))
                                            }
                                        }

                                        // Editable channel name
                                        TextInput {
                                            Layout.fillWidth: true
                                            text: chData.name
                                            font.family: AppleTheme.fontSans
                                            font.pixelSize: 11
                                            font.weight: Font.Medium
                                            color: AppleTheme.textPrimary
                                            selectByMouse: true
                                            clip: true
                                            onEditingFinished: if (scope) scope.setChannelName(chData.index, text)
                                        }

                                        // Live value
                                        Label {
                                            text: chData.latestText
                                            font.family: AppleTheme.fontMono
                                            font.pixelSize: 10
                                            color: AppleTheme.textSecondary
                                        }

                                        // Visibility toggle
                                        AppleCheckBox {
                                            checked: !!chData.visible
                                            onToggled: if (scope) scope.setChannelVisible(chData.index, checked)
                                        }
                                    }
                                }
                            }

                            Label {
                                visible: groupDropCard.chList.length === 0
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                text: "Drop channel here"
                                font.pixelSize: 10
                                color: AppleTheme.textTertiary
                                padding: 4
                            }
                        }
                    }
                }
            }
        }
    }
}
