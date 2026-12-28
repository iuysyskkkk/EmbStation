import QtQuick
import QtQuick.Controls
import AppleTheme 1.0

AppleMenu {
    id: ctxMenu
    property Item editor: null
    width: 176

    AppleMenuItem {
        text: qsTr("Undo")
        shortcutHint: "Ctrl+Z"
        enabled: !!ctxMenu.editor && !ctxMenu.editor.readOnly && !!ctxMenu.editor.canUndo
        onTriggered: if (ctxMenu.editor) ctxMenu.editor.undo()
    }
    AppleMenuItem {
        text: qsTr("Redo")
        shortcutHint: "Ctrl+Y"
        enabled: !!ctxMenu.editor && !ctxMenu.editor.readOnly && !!ctxMenu.editor.canRedo
        onTriggered: if (ctxMenu.editor) ctxMenu.editor.redo()
    }

    MenuSeparator {
        topPadding: 4
        bottomPadding: 4
        leftPadding: 6
        rightPadding: 6
        contentItem: Rectangle {
            implicitHeight: 1
            color: AppleTheme.hairline
        }
    }

    AppleMenuItem {
        text: qsTr("Cut")
        shortcutHint: "Ctrl+X"
        enabled: !!ctxMenu.editor && !ctxMenu.editor.readOnly && ctxMenu.editor.selectedText.length > 0
        onTriggered: if (ctxMenu.editor) ctxMenu.editor.cut()
    }
    AppleMenuItem {
        text: qsTr("Copy")
        shortcutHint: "Ctrl+C"
        enabled: !!ctxMenu.editor && ctxMenu.editor.selectedText.length > 0
        onTriggered: if (ctxMenu.editor) ctxMenu.editor.copy()
    }
    AppleMenuItem {
        text: qsTr("Paste")
        shortcutHint: "Ctrl+V"
        enabled: !!ctxMenu.editor && !ctxMenu.editor.readOnly && !!ctxMenu.editor.canPaste
        onTriggered: if (ctxMenu.editor) ctxMenu.editor.paste()
    }
    AppleMenuItem {
        text: qsTr("Delete")
        shortcutHint: "Del"
        danger: true
        enabled: !!ctxMenu.editor && !ctxMenu.editor.readOnly && ctxMenu.editor.selectedText.length > 0
        onTriggered: if (ctxMenu.editor) ctxMenu.editor.remove(ctxMenu.editor.selectionStart, ctxMenu.editor.selectionEnd)
    }

    MenuSeparator {
        topPadding: 4
        bottomPadding: 4
        leftPadding: 6
        rightPadding: 6
        contentItem: Rectangle {
            implicitHeight: 1
            color: AppleTheme.hairline
        }
    }

    AppleMenuItem {
        text: qsTr("Select All")
        shortcutHint: "Ctrl+A"
        enabled: !!ctxMenu.editor && ctxMenu.editor.length > 0
        onTriggered: if (ctxMenu.editor) ctxMenu.editor.selectAll()
    }
}
