import QtQuick
import QtQuick.Controls
import AppleTheme 1.0

ComboBox {
    id: control
    font.family: AppleTheme.fontSans
    font.pixelSize: 12
    implicitHeight: AppleTheme.controlHeight
    hoverEnabled: true

    property real popupMinWidth: 0
    property real popupMaxWidth: 520
    property real computedPopupWidth: Math.max(control.width, control.popupMinWidth, 140)

    TextMetrics {
        id: itemMetrics
        font.family: control.font.family
        font.pixelSize: control.font.pixelSize
        font.weight: Font.DemiBold
    }

    function recalcPopupWidth() {
        var maxW = Math.max(control.width, control.popupMinWidth, 140)
        var limit = Math.min(control.count, 200)
        for (var i = 0; i < limit; ++i) {
            var s = control.textAt(i)
            if (s && s.length > 0) {
                itemMetrics.text = s
                var w = Math.ceil(itemMetrics.advanceWidth) + 38
                if (w > maxW)
                    maxW = w
            }
        }
        computedPopupWidth = Math.min(control.popupMaxWidth, maxW)
    }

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

    contentItem: Item {
        implicitHeight: control.implicitHeight

        Text {
            id: closedLabel
            visible: !control.editable
            anchors.fill: parent
            anchors.leftMargin: 9
            anchors.rightMargin: control.indicator.width + 14
            text: control.displayText
            font.family: control.font.family
            font.pixelSize: control.font.pixelSize
            color: AppleTheme.textPrimary
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            opacity: control.enabled ? 1.0 : 0.5
            ToolTip.visible: control.hovered && !control.popup.visible && truncated && !control.ToolTip.visible
            ToolTip.delay: 300
            ToolTip.text: control.displayText
        }

        TextInput {
            visible: control.editable
            anchors.fill: parent
            leftPadding: 9
            rightPadding: control.indicator.width + 14
            text: control.editText
            enabled: control.editable
            selectByMouse: true
            font.family: control.font.family
            font.pixelSize: control.font.pixelSize
            color: AppleTheme.textPrimary
            selectionColor: AppleTheme.accent
            selectedTextColor: AppleTheme.accentOnFill
            verticalAlignment: Text.AlignVCenter
            clip: true
            opacity: control.enabled ? 1.0 : 0.5
            onTextEdited: control.editText = text
        }
    }

    delegate: ItemDelegate {
        id: comboDelegate
        width: ListView.view ? ListView.view.width : control.popup.availableWidth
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

        ToolTip.visible: comboDelegate.hovered && delegateText.truncated
        ToolTip.delay: 250
        ToolTip.text: comboDelegate.resolvedText

        background: Rectangle {
            radius: 6
            color: comboDelegate.highlighted
                   ? AppleTheme.accentTint
                   : (comboDelegate.hovered ? AppleTheme.surfaceHover : "transparent")
        }

        contentItem: Text {
            id: delegateText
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
        popupType: Popup.Item
        y: control.height + 4
        width: Math.max(control.width, control.computedPopupWidth)
        margins: 8
        implicitHeight: Math.min(contentItem.implicitHeight + 12, 300)
        padding: 4
        onAboutToShow: control.recalcPopupWidth()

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
