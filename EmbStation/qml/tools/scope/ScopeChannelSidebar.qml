import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import AppleTheme 1.0
import "qrc:/components"

Item {
    id: channelSidebar

    property var scope
    readonly property var latestTextMap: scope ? scope.channelLatestTexts : ({})
    property Item dragOverlayParent: null
    property int draggingChannelIndex: -1
    property int draggingGroupId: -1
    property string channelFilter: ""

    signal beginChannelDrag(int chIdx, string chName, string chColor, point overlayPt)
    signal updateChannelDrag(point overlayPt)
    signal finishChannelDrag()
    signal cancelChannelDrag()
    signal beginGroupDrag(int gid, string gName, point overlayPt)
    signal updateGroupDrag(point overlayPt)
    signal finishGroupDrag()
    signal cancelGroupDrag()
    signal fftRequested(int chIdx, string chName)

    readonly property var paletteColors: [
        "#0071E3", "#30D158", "#FF9F0A", "#FF453A",
        "#BF5AF2", "#64D2FF", "#FF375F", "#FFD60A", "#5E5CE6"
    ]

    function nextColor(curHex) {
        var idx = paletteColors.indexOf((curHex || "").toUpperCase())
        return paletteColors[(idx + 1) % paletteColors.length]
    }

    // Shared context menu for channel actions (keeps each channel row uncluttered)
    AppleMenu {
        id: channelContextMenu
        property int targetIndex: -1
        property string targetName: ""
        property string targetKind: "A"
        property bool targetVisible: true

        AppleMenuItem {
            text: qsTr("Open FFT Spectrum…")
            enabled: (channelContextMenu.targetKind || "A") === "A"
            onTriggered: channelSidebar.fftRequested(channelContextMenu.targetIndex, channelContextMenu.targetName)
        }
        AppleMenuItem {
            text: channelContextMenu.targetVisible ? qsTr("Hide Channel") : qsTr("Show Channel")
            onTriggered: if (scope) scope.setChannelVisible(channelContextMenu.targetIndex, !channelContextMenu.targetVisible)
        }
        AppleMenuItem {
            text: qsTr("Move to New Group")
            onTriggered: if (scope) scope.createGroupWithChannel(channelContextMenu.targetIndex)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 8
        spacing: 6

        // Compact Signal Filter + All/None Visibility Strip
        RowLayout {
            Layout.fillWidth: true
            spacing: 4

            AppleTextField {
                Layout.fillWidth: true
                implicitHeight: 24
                font.pixelSize: 11
                placeholderText: qsTr("Filter signals…")
                text: channelSidebar.channelFilter
                onTextChanged: channelSidebar.channelFilter = text
            }
            AppleButton {
                variant: "secondary"
                implicitHeight: 24
                font.pixelSize: 10
                text: qsTr("All")
                onClicked: if (scope) scope.setAllChannelsVisible(true, channelSidebar.channelFilter)
            }
            AppleButton {
                variant: "secondary"
                implicitHeight: 24
                font.pixelSize: 10
                text: qsTr("None")
                onClicked: if (scope) scope.setAllChannelsVisible(false, channelSidebar.channelFilter)
            }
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
                        opacity: channelSidebar.draggingGroupId === groupDropCard.gid ? 0.42 : 1.0
                        color: (groupDrop.containsDrag && channelSidebar.draggingGroupId !== groupDropCard.gid)
                               ? AppleTheme.accentTint : AppleTheme.surfaceSubtle
                        border.color: (groupDrop.containsDrag && channelSidebar.draggingGroupId !== groupDropCard.gid)
                                      ? AppleTheme.accent : AppleTheme.hairline
                        border.width: (groupDrop.containsDrag && channelSidebar.draggingGroupId !== groupDropCard.gid) ? 2 : 1

                        DropArea {
                            id: groupDrop
                            anchors.fill: parent
                            keys: ["scope-channel", "scope-group"]
                            onDropped: function(drop) {
                                if (!scope) return
                                if (channelSidebar.draggingChannelIndex >= 0) {
                                    scope.moveChannelToGroup(channelSidebar.draggingChannelIndex, groupDropCard.gid)
                                    drop.accept()
                                } else if (channelSidebar.draggingGroupId >= 0 && channelSidebar.draggingGroupId !== groupDropCard.gid) {
                                    scope.moveGroup(channelSidebar.draggingGroupId, groupDropCard.gid)
                                    drop.accept()
                                }
                            }
                        }

                        ColumnLayout {
                            id: groupCol
                            anchors.fill: parent
                            anchors.margins: 8
                            spacing: 6

                            // Group Title Row (with drag grip for group reordering)
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 4

                                Item {
                                    Layout.preferredWidth: 18
                                    Layout.preferredHeight: 22
                                    Label {
                                        anchors.centerIn: parent
                                        text: "⋮⋮"
                                        font.pixelSize: 11
                                        color: groupDragArea.containsMouse ? AppleTheme.accent : AppleTheme.textTertiary
                                    }
                                    MouseArea {
                                        id: groupDragArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        preventStealing: true
                                        cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                                        onPressed: function(mouse) {
                                            var p = groupDragArea.mapToItem(channelSidebar.dragOverlayParent || channelSidebar, mouse.x, mouse.y)
                                            channelSidebar.beginGroupDrag(groupDropCard.gid, groupData.name, p)
                                        }
                                        onPositionChanged: function(mouse) {
                                            if (!pressed) return
                                            var p = groupDragArea.mapToItem(channelSidebar.dragOverlayParent || channelSidebar, mouse.x, mouse.y)
                                            channelSidebar.updateGroupDrag(p)
                                        }
                                        onReleased: channelSidebar.finishGroupDrag()
                                        onCanceled: channelSidebar.cancelGroupDrag()
                                    }
                                }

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
                                    visible: !groupData.isLogic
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
                                    ToolTip.text: qsTr("Delete group (moves channels to Group 1)")
                                    onClicked: if (scope) scope.removeGroup(groupDropCard.gid)
                                }
                            }

                            // Channel Pills inside this Group (Draggable + Right-click for FFT)
                            Repeater {
                                model: groupDropCard.chList

                                delegate: Rectangle {
                                    id: chPill
                                    readonly property var chData: modelData
                                    readonly property bool matchesFilter: channelSidebar.channelFilter.trim() === ""
                                                                          || String(chData.name || "").toLowerCase().indexOf(channelSidebar.channelFilter.trim().toLowerCase()) >= 0
                                    visible: matchesFilter
                                    Layout.fillWidth: true
                                    implicitHeight: 30
                                    radius: AppleTheme.radiusSm
                                    color: AppleTheme.cardBg
                                    border.color: AppleTheme.hairline
                                    border.width: 1
                                    opacity: chData.visible ? (channelSidebar.draggingChannelIndex === chData.index ? 0.35 : 1.0) : 0.48

                                    MouseArea {
                                        anchors.fill: parent
                                        acceptedButtons: Qt.RightButton
                                        onClicked: {
                                            channelContextMenu.targetIndex = chData.index
                                            channelContextMenu.targetName = chData.name
                                            channelContextMenu.targetKind = chData.kind || "A"
                                            channelContextMenu.targetVisible = !!chData.visible
                                            channelContextMenu.popup()
                                        }
                                    }

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 6
                                        anchors.rightMargin: 6
                                        spacing: 6

                                        // Wide, reliable drag handle (prevents ScrollView from stealing drag)
                                        Item {
                                            Layout.preferredWidth: 22
                                            Layout.fillHeight: true
                                            Label {
                                                anchors.centerIn: parent
                                                text: "⋮⋮"
                                                font.pixelSize: 12
                                                color: dragArea.containsMouse ? AppleTheme.accent : AppleTheme.textTertiary
                                            }
                                            MouseArea {
                                                id: dragArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                preventStealing: true
                                                cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                                                onPressed: function(mouse) {
                                                    var p = dragArea.mapToItem(channelSidebar.dragOverlayParent || channelSidebar, mouse.x, mouse.y)
                                                    channelSidebar.beginChannelDrag(chData.index, chData.name, chData.color, p)
                                                }
                                                onPositionChanged: function(mouse) {
                                                    if (!pressed) return
                                                    var p = dragArea.mapToItem(channelSidebar.dragOverlayParent || channelSidebar, mouse.x, mouse.y)
                                                    channelSidebar.updateChannelDrag(p)
                                                }
                                                onReleased: channelSidebar.finishChannelDrag()
                                                onCanceled: channelSidebar.cancelChannelDrag()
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

                                        // Channel kind tag (A=Analog, L=Logic, S=State)
                                        Label {
                                            text: chData.kind || "A"
                                            font.family: AppleTheme.fontMono
                                            font.pixelSize: 9
                                            font.weight: Font.Bold
                                            color: (chData.kind === "L" || chData.kind === "S") ? AppleTheme.accent : AppleTheme.textTertiary
                                        }

                                        // Editable channel name (right-click opens FFT / channel actions)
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

                                        // Live value (updates smoothly via cached map without rebuilding Repeaters!)
                                        Label {
                                            readonly property string liveVal: channelSidebar.latestTextMap[String(chData.index)] || ""
                                            text: liveVal !== "" ? liveVal : chData.latestText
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
                                text: qsTr("Drop channel here")
                                font.pixelSize: 10
                                color: AppleTheme.textTertiary
                                padding: 4
                            }
                        }
                    }
                }

                // Bottom drop zone inside sidebar to auto-create a new group on drop
                Rectangle {
                    visible: channelSidebar.draggingChannelIndex >= 0
                    Layout.fillWidth: true
                    implicitHeight: 44
                    radius: AppleTheme.radiusMd
                    color: newSidebarGroupDrop.containsDrag ? AppleTheme.accentTint : AppleTheme.surfaceSubtle
                    border.color: newSidebarGroupDrop.containsDrag ? AppleTheme.accent : AppleTheme.border
                    border.width: newSidebarGroupDrop.containsDrag ? 2 : 1

                    DropArea {
                        id: newSidebarGroupDrop
                        anchors.fill: parent
                        keys: ["scope-channel"]
                        onDropped: function(drop) {
                            if (scope && channelSidebar.draggingChannelIndex >= 0) {
                                scope.createGroupWithChannel(channelSidebar.draggingChannelIndex)
                                drop.accept()
                            }
                        }
                    }

                    Label {
                        anchors.centerIn: parent
                        text: newSidebarGroupDrop.containsDrag ? qsTr("Release to create new group") : qsTr("+ Drop here for new group")
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                        color: newSidebarGroupDrop.containsDrag ? AppleTheme.accent : AppleTheme.textSecondary
                    }
                }
            }
        }
    }
}
