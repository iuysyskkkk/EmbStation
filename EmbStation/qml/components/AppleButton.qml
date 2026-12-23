import QtQuick
import QtQuick.Controls
import AppleTheme 1.0

Button {
    id: control
    // "primary" | "tinted" | "secondary" | "danger" | "ghost"
    property string variant: "secondary"
    property bool pill: true
    property bool active: false

    implicitHeight: AppleTheme.controlHeight
    padding: 0
    font.family: AppleTheme.fontSans
    font.pixelSize: 12
    hoverEnabled: true

    readonly property bool isPrimary: variant === "primary"
    readonly property bool isDanger: variant === "danger"
    readonly property bool isTinted: variant === "tinted" || active
    readonly property bool isGhost: variant === "ghost" && !active
    readonly property bool isCompactIcon: !control.pill && ((implicitWidth > 0 && implicitWidth <= 32) || (width > 0 && width <= 32))

    background: Rectangle {
        radius: control.pill ? height / 2 : AppleTheme.radiusSm
        color: {
            if (control.isPrimary)
                return control.down ? AppleTheme.accentDown : (control.hovered ? AppleTheme.accentHover : AppleTheme.accent)
            if (control.isDanger)
                return control.down ? AppleTheme.dangerHover : (control.hovered ? AppleTheme.dangerHover : AppleTheme.danger)
            if (control.isTinted)
                return control.down ? AppleTheme.surfaceDown : AppleTheme.accentTint
            if (control.isGhost)
                return control.down ? AppleTheme.surfaceDown : (control.hovered ? AppleTheme.surfaceHover : "transparent")
            return control.down ? AppleTheme.surfaceDown : (control.hovered ? AppleTheme.surfaceHover : AppleTheme.surfaceSubtle)
        }
        opacity: control.enabled ? 1.0 : 0.42

        Behavior on color { ColorAnimation { duration: 120 } }
    }

    contentItem: Text {
        text: control.text
        font.family: control.font.family
        font.pixelSize: control.font.pixelSize
        font.weight: (control.isPrimary || control.isDanger || control.isTinted) ? Font.DemiBold : Font.Medium
        color: {
            if (control.isPrimary || control.isDanger)
                return AppleTheme.accentOnFill
            if (control.isTinted)
                return AppleTheme.accent
            return AppleTheme.textPrimary
        }
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        leftPadding: control.isCompactIcon ? 0 : (control.pill ? 14 : 10)
        rightPadding: control.isCompactIcon ? 0 : (control.pill ? 14 : 10)
        opacity: control.enabled ? 1.0 : 0.5
    }
}
