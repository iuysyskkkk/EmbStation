import QtQuick
import QtQuick.Controls
import AppleTheme 1.0

TextField {
    id: control
    implicitHeight: AppleTheme.controlHeight
    color: AppleTheme.textPrimary
    placeholderTextColor: AppleTheme.textTertiary
    selectionColor: AppleTheme.accent
    selectedTextColor: AppleTheme.accentOnFill
    font.family: AppleTheme.fontSans
    font.pixelSize: 12
    selectByMouse: true
    leftPadding: 10
    rightPadding: 10
    topPadding: 4
    bottomPadding: 4

    property bool errorState: false

    ContextMenu.menu: AppleTextContextMenu { editor: control }

    background: Rectangle {
        radius: AppleTheme.radiusSm
        border.width: control.activeFocus || control.errorState ? 2 : 1
        border.color: control.errorState
                      ? AppleTheme.danger
                      : (control.activeFocus ? AppleTheme.accent : "transparent")
        color: control.activeFocus ? AppleTheme.inputFocusBg : AppleTheme.inputBg

        Behavior on color { ColorAnimation { duration: 120 } }
    }
}
