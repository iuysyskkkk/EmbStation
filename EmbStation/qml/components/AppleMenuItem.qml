import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import AppleTheme 1.0

MenuItem {
    id: item
    property string shortcutHint: ""
    property bool danger: false

    implicitWidth: Math.max(168, contentRow.implicitWidth + 24)
    implicitHeight: visible ? 28 : 0
    leftPadding: 10
    rightPadding: 10
    topPadding: 0
    bottomPadding: 0
    hoverEnabled: true

    background: Rectangle {
        radius: AppleTheme.radiusSm - 1
        color: (item.highlighted && item.enabled)
               ? (item.danger ? AppleTheme.dangerTint : AppleTheme.accent)
               : "transparent"
    }

    contentItem: RowLayout {
        id: contentRow
        spacing: 16
        opacity: item.enabled ? 1.0 : 0.42

        Label {
            Layout.fillWidth: true
            text: item.text
            font.family: AppleTheme.fontSans
            font.pixelSize: 12
            font.weight: Font.Normal
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
            color: (item.highlighted && item.enabled)
                   ? (item.danger ? AppleTheme.danger : "#FFFFFF")
                   : (item.danger ? AppleTheme.danger : AppleTheme.textPrimary)
        }

        Label {
            visible: item.shortcutHint !== ""
            text: item.shortcutHint
            font.family: AppleTheme.fontMono
            font.pixelSize: 10
            verticalAlignment: Text.AlignVCenter
            color: (item.highlighted && item.enabled)
                   ? (item.danger ? AppleTheme.danger : Qt.rgba(1, 1, 1, 0.78))
                   : AppleTheme.textTertiary
        }
    }
}
