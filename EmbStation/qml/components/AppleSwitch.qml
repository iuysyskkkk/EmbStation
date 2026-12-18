import QtQuick
import QtQuick.Controls
import AppleTheme 1.0

Switch {
    id: control
    implicitHeight: AppleTheme.controlHeight
    spacing: 8
    leftPadding: 0
    rightPadding: 0
    hoverEnabled: true

    indicator: Rectangle {
        implicitWidth: 38
        implicitHeight: 22
        x: control.leftPadding
        y: (control.availableHeight - height) / 2
        radius: 11
        color: control.checked ? AppleTheme.success : AppleTheme.border
        opacity: control.enabled ? 1.0 : 0.45

        Behavior on color { ColorAnimation { duration: 150 } }

        Rectangle {
            x: control.checked ? parent.width - width - 2 : 2
            y: 2
            width: 18
            height: 18
            radius: 9
            color: "#FFFFFF"
            Behavior on x { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
        }
    }

    contentItem: Text {
        visible: control.text !== ""
        text: control.text
        font.family: AppleTheme.fontSans
        font.pixelSize: 12
        color: AppleTheme.textPrimary
        leftPadding: control.indicator.width + control.spacing
        verticalAlignment: Text.AlignVCenter
        opacity: control.enabled ? 1.0 : 0.45
    }
}
