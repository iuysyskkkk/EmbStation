import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import AppleTheme 1.0

Rectangle {
    id: seg
    property var model: []
    property int currentIndex: 0
    readonly property bool hovered: segHover.hovered
    signal selected(int index, string text)

    HoverHandler { id: segHover }

    implicitHeight: AppleTheme.controlHeight
    implicitWidth: row.implicitWidth + 6
    radius: AppleTheme.radiusSm + 1
    color: AppleTheme.surfaceSubtle

    RowLayout {
        id: row
        anchors.fill: parent
        anchors.margins: 3
        spacing: 2

        Repeater {
            model: seg.model
            delegate: Rectangle {
                id: segItem
                readonly property bool isSelected: index === seg.currentIndex
                Layout.fillHeight: true
                implicitWidth: segLabel.implicitWidth + 18
                radius: AppleTheme.radiusSm - 1
                color: isSelected
                       ? (AppleTheme.dark ? "#3A3A3C" : "#FFFFFF")
                       : (segMouse.containsMouse ? AppleTheme.surfaceHover : "transparent")
                border.width: isSelected && !AppleTheme.dark ? 1 : 0
                border.color: AppleTheme.hairline

                Behavior on color { ColorAnimation { duration: 120 } }

                Label {
                    id: segLabel
                    anchors.centerIn: parent
                    text: modelData
                    font.family: AppleTheme.fontSans
                    font.pixelSize: 12
                    font.weight: segItem.isSelected ? Font.DemiBold : Font.Normal
                    color: segItem.isSelected ? AppleTheme.textPrimary : AppleTheme.textSecondary
                }

                MouseArea {
                    id: segMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        seg.currentIndex = index
                        seg.selected(index, modelData)
                    }
                }
            }
        }
    }
}
