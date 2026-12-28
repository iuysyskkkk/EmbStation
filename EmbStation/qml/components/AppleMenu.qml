import QtQuick
import QtQuick.Controls
import AppleTheme 1.0

Menu {
    id: menu
    popupType: Popup.Item
    topPadding: 5
    bottomPadding: 5
    leftPadding: 5
    rightPadding: 5

    background: Rectangle {
        implicitWidth: 180
        radius: AppleTheme.radiusMd
        color: AppleTheme.cardBg
        border.width: 1
        border.color: AppleTheme.border
    }

    delegate: AppleMenuItem {}
}
