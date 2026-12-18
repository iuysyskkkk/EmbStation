import QtQuick
import QtQuick.Controls
import AppleTheme 1.0

ComboBox {
    id: control
    font.family: AppleTheme.fontSans
    font.pixelSize: 12
    implicitHeight: AppleTheme.controlHeight
    hoverEnabled: true

    background: Rectangle {
        radius: AppleTheme.radiusSm
        border.width: control.activeFocus ? 2 : 0
        border.color: control.activeFocus ? AppleTheme.accent : "transparent"
        color: control.hovered ? AppleTheme.surfaceHover : AppleTheme.inputBg
        opacity: control.enabled ? 1.0 : 0.45
    }

    indicator: Text {
        x: control.width - width - 9
        y: (control.availableHeight - height) / 2
        text: "▾"
        font.pixelSize: 10
        color: AppleTheme.textSecondary
    }

    contentItem: TextInput {
        leftPadding: 10
        rightPadding: control.indicator.width + 16
        text: control.editable ? control.editText : control.displayText
        enabled: control.editable
        readOnly: !control.editable
        selectByMouse: true
        font.family: control.font.family
        font.pixelSize: control.font.pixelSize
        color: AppleTheme.textPrimary
        selectionColor: AppleTheme.accent
        selectedTextColor: AppleTheme.accentOnFill
        verticalAlignment: Text.AlignVCenter
        clip: true
        opacity: control.enabled ? 1.0 : 0.5
    }

    delegate: ItemDelegate {
        id: comboDelegate
        width: ListView.view ? ListView.view.width : control.popup.width
        height: 30
        highlighted: control.highlightedIndex === index
        hoverEnabled: true

        readonly property string resolvedText: {
            if (control.textRole && control.textRole !== "") {
                if (typeof modelData === "object" && modelData !== null && modelData[control.textRole] !== undefined)
                    return String(modelData[control.textRole])
                if (typeof model === "object" && model !== null && model[control.textRole] !== undefined)
                    return String(model[control.textRole])
            }
            if (modelData !== undefined && modelData !== null)
                return String(modelData)
            return ""
        }

        background: Rectangle {
            radius: 6
            color: comboDelegate.highlighted
                   ? AppleTheme.accentTint
                   : (comboDelegate.hovered ? AppleTheme.surfaceHover : "transparent")
        }

        contentItem: Text {
            text: comboDelegate.resolvedText
            color: comboDelegate.highlighted ? AppleTheme.accent : AppleTheme.textPrimary
            font.family: control.font.family
            font.pixelSize: control.font.pixelSize
            font.weight: comboDelegate.highlighted ? Font.DemiBold : Font.Normal
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
            leftPadding: 10
            rightPadding: 10
        }
    }

    popup: Popup {
        y: control.height + 4
        width: Math.max(control.width, 140)
        implicitHeight: Math.min(contentItem.implicitHeight + 12, 300)
        padding: 4

        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: control.popup.visible ? control.delegateModel : null
            currentIndex: control.highlightedIndex
            ScrollIndicator.vertical: ScrollIndicator { }
        }

        background: Rectangle {
            color: AppleTheme.cardBg
            border.color: AppleTheme.border
            border.width: 1
            radius: AppleTheme.radiusMd
        }
    }
}
