import QtQuick
import QtQuick.Controls
import AppleTheme 1.0

Rectangle {
    id: card
    radius: AppleTheme.radiusLg
    color: AppleTheme.cardBg
    border.width: AppleTheme.dark ? 1 : 0
    border.color: AppleTheme.hairline
}
