import QtQuick
import QtQuick.Controls
import AppleTheme 1.0

CheckBox {
    id: control
    font.family: AppleTheme.fontSans
    font.pixelSize: 12
    implicitHeight: AppleTheme.controlHeight
    spacing: 6
    leftPadding: 2
    rightPadding: 2
    topPadding: 0
    bottomPadding: 0
    hoverEnabled: true

    indicator: Rectangle {
        implicitWidth: 16
        implicitHeight: 16
        x: control.leftPadding
        y: (control.availableHeight - height) / 2
        radius: 5
        border.width: control.checked ? 0 : 1
        border.color: control.hovered ? AppleTheme.textSecondary : AppleTheme.border
        color: control.checked ? AppleTheme.accent : AppleTheme.inputFocusBg

        Text {
            anchors.centerIn: parent
            text: "✓"
            font.pixelSize: 11
            font.bold: true
            color: AppleTheme.accentOnFill
            visible: control.checked
        }
    }

    contentItem: Text {
        text: control.text
        font.family: control.font.family
        font.pixelSize: control.font.pixelSize
        color: AppleTheme.textPrimary
        leftPadding: control.indicator.width + control.spacing
        verticalAlignment: Text.AlignVCenter
        opacity: control.enabled ? 1.0 : 0.45
    }
}
