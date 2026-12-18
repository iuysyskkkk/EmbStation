import QtQuick
import QtQuick.Controls
import AppleTheme 1.0

Slider {
    id: control

    background: Rectangle {
        x: control.leftPadding
        y: control.topPadding + control.availableHeight / 2 - height / 2
        implicitWidth: 120
        width: control.availableWidth
        height: 4
        radius: 2
        color: AppleTheme.surfaceHover

        Rectangle {
            width: control.visualPosition * parent.width
            height: parent.height
            radius: 2
            color: AppleTheme.accent
        }
    }

    handle: Rectangle {
        x: control.leftPadding + control.visualPosition * (control.availableWidth - width)
        y: control.topPadding + control.availableHeight / 2 - height / 2
        implicitWidth: 16
        implicitHeight: 16
        radius: 8
        color: "#FFFFFF"
        border.width: 1
        border.color: AppleTheme.border
    }
}
