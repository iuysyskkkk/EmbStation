import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import AppleTheme 1.0

Rectangle {
    id: badge
    property string text: ""
    // "neutral" | "accent" | "success" | "danger" | "warning" | "purple"
    property string tone: "neutral"
    property bool showDot: false

    implicitHeight: 24
    implicitWidth: row.implicitWidth + 16
    radius: height / 2

    color: {
        if (tone === "accent") return AppleTheme.accentTint
        if (tone === "success") return AppleTheme.successTint
        if (tone === "danger") return AppleTheme.dangerTint
        if (tone === "warning") return AppleTheme.warningTint
        if (tone === "purple") return AppleTheme.purpleTint
        return AppleTheme.surfaceSubtle
    }

    readonly property color fgColor: {
        if (tone === "accent") return AppleTheme.accent
        if (tone === "success") return AppleTheme.success
        if (tone === "danger") return AppleTheme.danger
        if (tone === "warning") return AppleTheme.warning
        if (tone === "purple") return AppleTheme.purple
        return AppleTheme.textSecondary
    }

    RowLayout {
        id: row
        anchors.centerIn: parent
        spacing: 6

        Rectangle {
            visible: badge.showDot
            width: 7
            height: 7
            radius: 3.5
            color: badge.fgColor
        }

        Label {
            text: badge.text
            font.family: AppleTheme.fontSans
            font.pixelSize: 11
            font.weight: Font.DemiBold
            color: badge.fgColor
        }
    }
}
