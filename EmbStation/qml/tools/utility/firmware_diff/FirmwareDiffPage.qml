import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore
import AppleTheme 1.0
import "qrc:/components"

Page {
    id: fwDiffPage

    property int selectedRow: -1
    property var selectedDetail: ({})
    property int editSide: 0 // 0 = File A, 1 = File B

    background: Rectangle { color: AppleTheme.windowBg }

    Shortcut {
        sequence: StandardKey.Undo
        enabled: fwDiffPage.visible && fwDiff && fwDiff.canUndo
                 && !(Window.activeFocusItem instanceof TextInput || Window.activeFocusItem instanceof TextEdit)
        onActivated: if (fwDiff) fwDiff.undoEdit()
    }

    // Keep RichText diff highlight palette synchronized with Light / Dark mode
    Binding {
        target: fwDiff ? fwDiff.diffModel : null
        property: "darkTheme"
        value: AppleTheme.dark
    }

    function selectAndScrollTo(row) {
        if (row < 0 || !fwDiff || !fwDiff.diffModel || row >= fwDiff.diffModel.count)
            return
        selectedRow = row
        selectedDetail = fwDiff.inspectRow(row)
        if (selectedDetail.firstDiffAddr)
            patchAddrField.text = selectedDetail.firstDiffAddr
        diffListView.positionViewAtIndex(row, ListView.Center)
    }

    Connections {
        target: fwDiff
        function onStateChanged() {
            if (selectedRow >= 0 && fwDiff && fwDiff.diffModel && selectedRow < fwDiff.diffModel.count) {
                selectedDetail = fwDiff.inspectRow(selectedRow)
                if (selectedDetail.firstDiffAddr && !patchAddrField.activeFocus)
                    patchAddrField.text = selectedDetail.firstDiffAddr
            } else {
                selectedRow = -1
                selectedDetail = ({})
            }
            if (fwDiff) {
                var idxA = formatComboA.model.indexOf(fwDiff.fileAFormat)
                if (idxA >= 0 && formatComboA.currentIndex !== idxA) formatComboA.currentIndex = idxA
                var idxB = formatComboB.model.indexOf(fwDiff.fileBFormat)
                if (idxB >= 0 && formatComboB.currentIndex !== idxB) formatComboB.currentIndex = idxB
                if (!baseAddrA.activeFocus && baseAddrA.text !== fwDiff.fileABaseAddr)
                    baseAddrA.text = fwDiff.fileABaseAddr
                if (!baseAddrB.activeFocus && baseAddrB.text !== fwDiff.fileBBaseAddr)
                    baseAddrB.text = fwDiff.fileBBaseAddr
            }
        }
    }

    Settings {
        id: fwDiffUiSettings
        category: "FirmwareDiff"
        property bool diffOnly: false
        property int groupSize: 1
        property bool littleEndian: true
    }

    Component.onCompleted: {
        if (fwDiff && fwDiff.diffModel) {
            fwDiff.diffModel.diffOnly = fwDiffUiSettings.diffOnly
            fwDiff.diffModel.groupSize = fwDiffUiSettings.groupSize
            fwDiff.diffModel.littleEndian = fwDiffUiSettings.littleEndian
        }
    }

    Connections {
        target: fwDiff ? fwDiff.diffModel : null
        function onDiffOnlyChanged() {
            if (fwDiff && fwDiff.diffModel)
                fwDiffUiSettings.diffOnly = fwDiff.diffModel.diffOnly
            selectedRow = -1
            selectedDetail = ({})
        }
        function onDisplayFormatChanged() {
            if (fwDiff && fwDiff.diffModel) {
                fwDiffUiSettings.groupSize = fwDiff.diffModel.groupSize
                fwDiffUiSettings.littleEndian = fwDiff.diffModel.littleEndian
            }
            if (selectedRow >= 0 && fwDiff && fwDiff.diffModel && selectedRow < fwDiff.diffModel.count)
                selectedDetail = fwDiff.inspectRow(selectedRow)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: AppleTheme.pageMargin
        spacing: AppleTheme.sectionGap

        // ── 1. Compact Single-Row Dual File Drop Bar (File A ⇄ File B, + Options Popovers) ─
        RowLayout {
            Layout.fillWidth: true
            spacing: AppleTheme.sectionGap

            // File A Compact Drop Card
            AppleCard {
                id: cardA
                Layout.fillWidth: true
                implicitHeight: (fwDiff && fwDiff.fileAError !== "") ? 60 : 42
                border.color: dropA.containsDrag ? AppleTheme.accent : AppleTheme.hairline
                border.width: dropA.containsDrag ? 2 : 1
                color: dropA.containsDrag ? AppleTheme.accentTint : AppleTheme.cardBg

                DropArea {
                    id: dropA
                    anchors.fill: parent
                    keys: ["text/uri-list"]
                    onDropped: function(drop) {
                        if (drop.hasUrls && fwDiff)
                            fwDiff.handleDroppedUrls(drop.urls, 0)
                    }
                }

                ColumnLayout {
                    anchors.fill: parent
                    anchors.topMargin: 6
                    anchors.bottomMargin: 6
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    spacing: 3

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        AppleBadge { tone: "accent"; text: "A" }
                        AppleBadge {
                            visible: fwDiff && fwDiff.fileADirty
                            tone: "warning"
                            text: qsTr("Modified")
                        }

                        Label {
                            Layout.fillWidth: true
                            text: (fwDiff && fwDiff.fileAName !== "")
                                  ? fwDiff.fileAName
                                  : qsTr("Drop .bin / .hex / .s19 (File A)...")
                            font.family: AppleTheme.fontSans
                            font.pixelSize: 12
                            font.weight: (fwDiff && fwDiff.fileALoaded) ? Font.DemiBold : Font.Normal
                            color: (fwDiff && fwDiff.fileALoaded) ? AppleTheme.textPrimary : AppleTheme.textTertiary
                            elide: Text.ElideMiddle
                            ToolTip.visible: fileAMouse.containsMouse && fwDiff && fwDiff.fileASummary !== ""
                            ToolTip.text: fwDiff ? fwDiff.fileASummary : ""
                            MouseArea {
                                id: fileAMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                acceptedButtons: Qt.NoButton
                            }
                        }

                        AppleButton {
                            id: optABtn
                            variant: "secondary"
                            implicitHeight: AppleTheme.controlHeight
                            font.pixelSize: 11
                            text: {
                                if (!fwDiff) return "⚙ Auto ▾"
                                if (fwDiff.fileAIsBin && fwDiff.fileABaseAddr !== "")
                                    return "BIN @ " + fwDiff.fileABaseAddr + " ▾"
                                return "⚙ " + fwDiff.fileAFormat + " ▾"
                            }
                            ToolTip.visible: hovered && !optAPopup.visible
                            ToolTip.text: (fwDiff && fwDiff.fileASummary !== "")
                                          ? fwDiff.fileASummary
                                          : "File A format & BIN base address"
                            onClicked: optAPopup.open()

                            Popup {
                                id: optAPopup
                                x: parent.width - width
                                y: parent.height + 6
                                width: 290
                                padding: 10
                                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
                                background: Rectangle {
                                    radius: AppleTheme.radiusMd
                                    color: AppleTheme.cardBg
                                    border.width: 1
                                    border.color: AppleTheme.border
                                }
                                contentItem: ColumnLayout {
                                    spacing: 8
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 6
                                        Label { text: qsTr("Format"); font.pixelSize: 11; color: AppleTheme.textSecondary }
                                        AppleComboBox {
                                            id: formatComboA
                                            Layout.preferredWidth: 88
                                            model: ["Auto", "BIN", "HEX", "S19"]
                                            currentIndex: {
                                                var f = fwDiff ? fwDiff.fileAFormat : "Auto"
                                                var idx = model.indexOf(f)
                                                return idx >= 0 ? idx : 0
                                            }
                                            onActivated: if (fwDiff) fwDiff.fileAFormat = currentText
                                        }
                                        Item { Layout.fillWidth: true }
                                    }
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 6
                                        Label {
                                            text: qsTr("Base Addr")
                                            font.pixelSize: 11
                                            color: (fwDiff && fwDiff.fileAIsBin) ? AppleTheme.textSecondary : AppleTheme.textTertiary
                                        }
                                        AppleTextField {
                                            id: baseAddrA
                                            Layout.fillWidth: true
                                            font.family: AppleTheme.fontMono
                                            font.pixelSize: 11
                                            text: fwDiff ? fwDiff.fileABaseAddr : "0x00000000"
                                            placeholderText: "0x00000000"
                                            enabled: !fwDiff || fwDiff.fileAIsBin || !fwDiff.fileALoaded
                                            onEditingFinished: if (fwDiff) fwDiff.fileABaseAddr = text
                                        }
                                    }
                                    Label {
                                        visible: fwDiff && fwDiff.fileASummary !== ""
                                        Layout.fillWidth: true
                                        font.family: AppleTheme.fontMono
                                        font.pixelSize: 10
                                        wrapMode: Text.Wrap
                                        color: AppleTheme.textTertiary
                                        text: fwDiff ? fwDiff.fileASummary : ""
                                    }
                                }
                            }
                        }

                        AppleButton {
                            visible: fwDiff && fwDiff.fileALoaded
                            variant: (fwDiff && fwDiff.fileADirty) ? "primary" : "secondary"
                            implicitHeight: AppleTheme.controlHeight
                            font.pixelSize: 11
                            text: (fwDiff && fwDiff.fileADirty) ? qsTr("Save A*") : qsTr("Save A")
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Save File A as BIN / Intel HEX / Motorola S19")
                            onClicked: if (fwDiff) fwDiff.saveSideAs(0)
                        }

                        AppleButton {
                            variant: "secondary"
                            implicitHeight: AppleTheme.controlHeight
                            font.pixelSize: 11
                            text: qsTr("Open…")
                            onClicked: if (fwDiff) fwDiff.pickFileA()
                        }
                    }

                    Label {
                        visible: fwDiff && fwDiff.fileAError !== ""
                        Layout.fillWidth: true
                        font.family: AppleTheme.fontMono
                        font.pixelSize: 10
                        elide: Text.ElideRight
                        color: AppleTheme.danger
                        text: fwDiff ? fwDiff.fileAError : ""
                    }
                }
            }

            // Center Swap Button
            AppleButton {
                variant: "secondary"
                pill: false
                implicitWidth: 30
                implicitHeight: 30
                text: "⇄"
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Swap File A and File B")
                enabled: fwDiff && (fwDiff.fileALoaded || fwDiff.fileBLoaded)
                onClicked: if (fwDiff) fwDiff.swapFiles()
            }

            // File B Compact Drop Card
            AppleCard {
                id: cardB
                Layout.fillWidth: true
                implicitHeight: (fwDiff && fwDiff.fileBError !== "") ? 60 : 42
                border.color: dropB.containsDrag ? AppleTheme.accent : AppleTheme.hairline
                border.width: dropB.containsDrag ? 2 : 1
                color: dropB.containsDrag ? AppleTheme.accentTint : AppleTheme.cardBg

                DropArea {
                    id: dropB
                    anchors.fill: parent
                    keys: ["text/uri-list"]
                    onDropped: function(drop) {
                        if (drop.hasUrls && fwDiff)
                            fwDiff.handleDroppedUrls(drop.urls, 1)
                    }
                }

                ColumnLayout {
                    anchors.fill: parent
                    anchors.topMargin: 6
                    anchors.bottomMargin: 6
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    spacing: 3

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        AppleBadge { tone: "success"; text: "B" }
                        AppleBadge {
                            visible: fwDiff && fwDiff.fileBDirty
                            tone: "warning"
                            text: qsTr("Modified")
                        }

                        Label {
                            Layout.fillWidth: true
                            text: (fwDiff && fwDiff.fileBName !== "")
                                  ? fwDiff.fileBName
                                  : qsTr("Drop .bin / .hex / .s19 (File B)...")
                            font.family: AppleTheme.fontSans
                            font.pixelSize: 12
                            font.weight: (fwDiff && fwDiff.fileBLoaded) ? Font.DemiBold : Font.Normal
                            color: (fwDiff && fwDiff.fileBLoaded) ? AppleTheme.textPrimary : AppleTheme.textTertiary
                            elide: Text.ElideMiddle
                            ToolTip.visible: fileBMouse.containsMouse && fwDiff && fwDiff.fileBSummary !== ""
                            ToolTip.text: fwDiff ? fwDiff.fileBSummary : ""
                            MouseArea {
                                id: fileBMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                acceptedButtons: Qt.NoButton
                            }
                        }

                        AppleButton {
                            id: optBBtn
                            variant: "secondary"
                            implicitHeight: AppleTheme.controlHeight
                            font.pixelSize: 11
                            text: {
                                if (!fwDiff) return "⚙ Auto ▾"
                                if (fwDiff.fileBIsBin && fwDiff.fileBBaseAddr !== "")
                                    return "BIN @ " + fwDiff.fileBBaseAddr + " ▾"
                                return "⚙ " + fwDiff.fileBFormat + " ▾"
                            }
                            ToolTip.visible: hovered && !optBPopup.visible
                            ToolTip.text: (fwDiff && fwDiff.fileBSummary !== "")
                                          ? fwDiff.fileBSummary
                                          : "File B format & BIN base address"
                            onClicked: optBPopup.open()

                            Popup {
                                id: optBPopup
                                x: parent.width - width
                                y: parent.height + 6
                                width: 290
                                padding: 10
                                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
                                background: Rectangle {
                                    radius: AppleTheme.radiusMd
                                    color: AppleTheme.cardBg
                                    border.width: 1
                                    border.color: AppleTheme.border
                                }
                                contentItem: ColumnLayout {
                                    spacing: 8
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 6
                                        Label { text: qsTr("Format"); font.pixelSize: 11; color: AppleTheme.textSecondary }
                                        AppleComboBox {
                                            id: formatComboB
                                            Layout.preferredWidth: 88
                                            model: ["Auto", "BIN", "HEX", "S19"]
                                            currentIndex: {
                                                var f = fwDiff ? fwDiff.fileBFormat : "Auto"
                                                var idx = model.indexOf(f)
                                                return idx >= 0 ? idx : 0
                                            }
                                            onActivated: if (fwDiff) fwDiff.fileBFormat = currentText
                                        }
                                        Item { Layout.fillWidth: true }
                                    }
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 6
                                        Label {
                                            text: qsTr("Base Addr")
                                            font.pixelSize: 11
                                            color: (fwDiff && fwDiff.fileBIsBin) ? AppleTheme.textSecondary : AppleTheme.textTertiary
                                        }
                                        AppleTextField {
                                            id: baseAddrB
                                            Layout.fillWidth: true
                                            font.family: AppleTheme.fontMono
                                            font.pixelSize: 11
                                            text: fwDiff ? fwDiff.fileBBaseAddr : "0x00000000"
                                            placeholderText: "0x00000000"
                                            enabled: !fwDiff || fwDiff.fileBIsBin || !fwDiff.fileBLoaded
                                            onEditingFinished: if (fwDiff) fwDiff.fileBBaseAddr = text
                                        }
                                    }
                                    Label {
                                        visible: fwDiff && fwDiff.fileBSummary !== ""
                                        Layout.fillWidth: true
                                        font.family: AppleTheme.fontMono
                                        font.pixelSize: 10
                                        wrapMode: Text.Wrap
                                        color: AppleTheme.textTertiary
                                        text: fwDiff ? fwDiff.fileBSummary : ""
                                    }
                                }
                            }
                        }

                        AppleButton {
                            visible: fwDiff && fwDiff.fileBLoaded
                            variant: (fwDiff && fwDiff.fileBDirty) ? "primary" : "secondary"
                            implicitHeight: AppleTheme.controlHeight
                            font.pixelSize: 11
                            text: (fwDiff && fwDiff.fileBDirty) ? qsTr("Save B*") : qsTr("Save B")
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Save File B as BIN / Intel HEX / Motorola S19")
                            onClicked: if (fwDiff) fwDiff.saveSideAs(1)
                        }

                        AppleButton {
                            variant: "secondary"
                            implicitHeight: AppleTheme.controlHeight
                            font.pixelSize: 11
                            text: qsTr("Open…")
                            onClicked: if (fwDiff) fwDiff.pickFileB()
                        }
                    }

                    Label {
                        visible: fwDiff && fwDiff.fileBError !== ""
                        Layout.fillWidth: true
                        font.family: AppleTheme.fontMono
                        font.pixelSize: 10
                        elide: Text.ElideRight
                        color: AppleTheme.danger
                        text: fwDiff ? fwDiff.fileBError : ""
                    }
                }
            }
        }

        // ── 2. Diff Toolbar & Stats Card ─────────────────────
        AppleCard {
            Layout.fillWidth: true
            implicitHeight: toolbarCol.implicitHeight + 18

            ColumnLayout {
                id: toolbarCol
                anchors.fill: parent
                anchors.margins: 9
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 8

                Flow {
                    Layout.fillWidth: true
                    spacing: 6

                    AppleSegmentedControl {
                        model: [qsTr("All Rows"), qsTr("Diffs Only")]
                        currentIndex: (fwDiff && fwDiff.diffModel && fwDiff.diffModel.diffOnly) ? 1 : 0
                        onCurrentIndexChanged: {
                            if (fwDiff && fwDiff.diffModel)
                                fwDiff.diffModel.diffOnly = (currentIndex === 1)
                        }
                    }

                    AppleSegmentedControl {
                        id: widthSeg
                        model: ["1B", "2B", "4B"]
                        currentIndex: {
                            var gs = (fwDiff && fwDiff.diffModel) ? fwDiff.diffModel.groupSize : 1
                            return gs === 4 ? 2 : (gs === 2 ? 1 : 0)
                        }
                        onCurrentIndexChanged: {
                            if (!fwDiff || !fwDiff.diffModel) return
                            fwDiff.diffModel.groupSize = (currentIndex === 2 ? 4 : (currentIndex === 1 ? 2 : 1))
                        }
                    }

                    AppleSegmentedControl {
                        id: endianSeg
                        model: ["LE", "BE"]
                        currentIndex: (fwDiff && fwDiff.diffModel && !fwDiff.diffModel.littleEndian) ? 1 : 0
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Byte order for 2B / 4B display & word inspector (LE = ARM/x86, BE = Big-Endian)")
                        onCurrentIndexChanged: {
                            if (fwDiff && fwDiff.diffModel)
                                fwDiff.diffModel.littleEndian = (currentIndex === 0)
                        }
                    }

                    Row {
                        spacing: 4
                        AppleButton {
                            variant: "secondary"
                            text: qsTr("↑ Prev")
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Jump to previous differing row")
                            enabled: fwDiff && fwDiff.diffRows > 0
                            onClicked: selectAndScrollTo(fwDiff.prevDiffRow(selectedRow))
                        }
                        AppleButton {
                            variant: "secondary"
                            text: qsTr("↓ Next")
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Jump to next differing row")
                            enabled: fwDiff && fwDiff.diffRows > 0
                            onClicked: selectAndScrollTo(fwDiff.nextDiffRow(selectedRow))
                        }
                    }

                    Row {
                        spacing: 4
                        AppleTextField {
                            id: jumpAddrField
                            width: 108
                            font.family: AppleTheme.fontMono
                            font.pixelSize: 11
                            placeholderText: qsTr("Jump 0x...")
                            onAccepted: {
                                if (!fwDiff || !fwDiff.hasComparison || text.trim() === "") return
                                var r = fwDiff.jumpToAddress(text)
                                if (r >= 0) selectAndScrollTo(r)
                            }
                        }
                        AppleButton {
                            variant: "secondary"
                            text: qsTr("Go")
                            enabled: fwDiff && fwDiff.hasComparison
                            onClicked: {
                                var r = fwDiff.jumpToAddress(jumpAddrField.text)
                                if (r >= 0) selectAndScrollTo(r)
                            }
                        }
                    }

                    AppleButton {
                        variant: "secondary"
                        text: (fwDiff && fwDiff.undoCount > 0) ? (qsTr("Undo") + " (" + fwDiff.undoCount + ")") : qsTr("Undo")
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Undo last byte patch or block sync (Ctrl+Z)")
                        enabled: fwDiff && fwDiff.canUndo
                        onClicked: if (fwDiff) fwDiff.undoEdit()
                    }

                    AppleButton {
                        id: syncAllBtn
                        variant: "secondary"
                        text: qsTr("Sync All ▾")
                        ToolTip.visible: hovered && !syncAllMenu.visible
                        ToolTip.text: qsTr("Copy entire firmware image between File A and File B")
                        enabled: fwDiff && fwDiff.hasComparison && fwDiff.diffRows > 0
                        onClicked: syncAllMenu.open()

                        AppleMenu {
                            id: syncAllMenu
                            y: parent.height + 4
                            AppleMenuItem {
                                text: qsTr("Sync All: A → B (overwrite File B)")
                                onTriggered: if (fwDiff) fwDiff.syncAllDiffs(true)
                            }
                            AppleMenuItem {
                                text: qsTr("Sync All: B → A (overwrite File A)")
                                onTriggered: if (fwDiff) fwDiff.syncAllDiffs(false)
                            }
                        }
                    }

                    AppleButton {
                        variant: "secondary"
                        text: qsTr("Reload")
                        enabled: fwDiff && (fwDiff.fileALoaded || fwDiff.fileBLoaded || fwDiff.fileAPath !== "" || fwDiff.fileBPath !== "")
                        onClicked: if (fwDiff) fwDiff.reloadAndCompare()
                    }

                    AppleButton {
                        variant: "secondary"
                        text: qsTr("Export")
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Export firmware diff report")
                        enabled: fwDiff && fwDiff.hasComparison
                        onClicked: if (fwDiff) fwDiff.exportDiffReport()
                    }

                    AppleButton {
                        variant: "secondary"
                        text: qsTr("Copy")
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Copy diff summary to clipboard")
                        enabled: fwDiff && fwDiff.hasComparison
                        onClicked: if (fwDiff) fwDiff.copySummary()
                    }

                    AppleButton {
                        variant: "secondary"
                        text: qsTr("Clear")
                        enabled: fwDiff && (fwDiff.fileALoaded || fwDiff.fileBLoaded || fwDiff.fileAPath !== "" || fwDiff.fileBPath !== "" || fwDiff.fileAError !== "" || fwDiff.fileBError !== "")
                        onClicked: { selectedRow = -1; selectedDetail = ({}); if (fwDiff) fwDiff.clearAll() }
                    }
                }

                // Diff Summary Badges Row
                Flow {
                    Layout.fillWidth: true
                    spacing: 8
                    visible: fwDiff && (fwDiff.hasComparison || fwDiff.statusMessage !== "")

                    AppleBadge {
                        visible: fwDiff && fwDiff.hasComparison
                        tone: (fwDiff && fwDiff.diffRows === 0) ? "success" : "warning"
                        text: qsTr("Match") + " " + (fwDiff ? fwDiff.identicalPercentText : "—")
                    }
                    AppleBadge {
                        visible: fwDiff && fwDiff.hasComparison
                        tone: (fwDiff && fwDiff.modifiedBytes > 0) ? "danger" : "neutral"
                        text: qsTr("Modified") + " " + (fwDiff ? fwDiff.modifiedBytes : 0) + " B"
                    }
                    AppleBadge {
                        visible: fwDiff && fwDiff.hasComparison && fwDiff.leftOnlyBytes > 0
                        tone: "accent"
                        text: qsTr("A-Only") + " " + (fwDiff ? fwDiff.leftOnlyBytes : 0) + " B"
                    }
                    AppleBadge {
                        visible: fwDiff && fwDiff.hasComparison && fwDiff.rightOnlyBytes > 0
                        tone: "success"
                        text: qsTr("B-Only") + " " + (fwDiff ? fwDiff.rightOnlyBytes : 0) + " B"
                    }
                    AppleBadge {
                        visible: fwDiff && fwDiff.hasComparison
                        tone: "neutral"
                        text: (fwDiff ? fwDiff.diffBlocks : 0) + " " + qsTr("block(s)") + " · " + (fwDiff && fwDiff.diffModel ? fwDiff.diffModel.count : 0) + " " + qsTr("rows")
                    }

                    Label {
                        height: 24
                        verticalAlignment: Text.AlignVCenter
                        font.pixelSize: 11
                        color: (fwDiff && fwDiff.statusIsError) ? AppleTheme.danger : AppleTheme.textSecondary
                        text: fwDiff ? fwDiff.statusMessage : ""
                    }
                }
            }
        }

        // ── 3. Synchronized Dual-Pane Hex + ASCII Diff Table ─
        AppleCard {
            Layout.fillWidth: true
            Layout.fillHeight: true
            border.color: dropCanvas.containsDrag ? AppleTheme.accent : AppleTheme.hairline
            border.width: dropCanvas.containsDrag ? 2 : 1

            DropArea {
                id: dropCanvas
                anchors.fill: parent
                keys: ["text/uri-list"]
                onDropped: function(drop) {
                    if (drop.hasUrls && fwDiff)
                        fwDiff.handleDroppedUrls(drop.urls, -1)
                }
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 10
                spacing: 6

                // Horizontally scrollable synchronized Hex table container
                Flickable {
                    id: tableScroll
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    contentWidth: Math.max(width, 1080)
                    contentHeight: height
                    flickableDirection: Flickable.HorizontalFlick
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }

                    ColumnLayout {
                        width: tableScroll.contentWidth
                        height: tableScroll.height
                        spacing: 4

                        // Sticky Column Header
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 26
                            radius: AppleTheme.radiusSm
                            color: AppleTheme.surfaceSubtle

                            Row {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                spacing: 12

                                Label {
                                    width: 78
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: qsTr("Address")
                                    font.family: AppleTheme.fontMono
                                    font.pixelSize: 11
                                    font.bold: true
                                    color: AppleTheme.textSecondary
                                }
                                Label {
                                    width: 348
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: (fwDiff && fwDiff.diffModel) ? fwDiff.diffModel.hexColumnHeader : "00 01 02 03 04 05 06 07  08 09 0A 0B 0C 0D 0E 0F"
                                    font.family: AppleTheme.fontMono
                                    font.pixelSize: 11
                                    font.bold: true
                                    color: AppleTheme.accent
                                }
                                Label {
                                    width: 120
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "File A · ASCII"
                                    font.family: AppleTheme.fontMono
                                    font.pixelSize: 10
                                    font.bold: true
                                    color: AppleTheme.accent
                                }
                                Rectangle { width: 1; height: 14; anchors.verticalCenter: parent.verticalCenter; color: AppleTheme.hairline }
                                Label {
                                    width: 348
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: (fwDiff && fwDiff.diffModel) ? fwDiff.diffModel.hexColumnHeader : "00 01 02 03 04 05 06 07  08 09 0A 0B 0C 0D 0E 0F"
                                    font.family: AppleTheme.fontMono
                                    font.pixelSize: 11
                                    font.bold: true
                                    color: AppleTheme.success
                                }
                                Label {
                                    width: 120
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "File B · ASCII"
                                    font.family: AppleTheme.fontMono
                                    font.pixelSize: 10
                                    font.bold: true
                                    color: AppleTheme.success
                                }
                            }
                        }

                        // Virtualized Diff Rows
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: AppleTheme.radiusSm
                            color: AppleTheme.logBg

                            ListView {
                                id: diffListView
                                anchors.fill: parent
                                anchors.margins: 4
                                clip: true
                                model: fwDiff ? fwDiff.diffModel : null
                                spacing: 0
                                boundsBehavior: Flickable.StopAtBounds
                                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                                delegate: Rectangle {
                                    width: diffListView.width - 6
                                    height: 23
                                    radius: 4
                                    color: {
                                        if (index === fwDiffPage.selectedRow)
                                            return AppleTheme.accentTint
                                        if (hasDiff) {
                                            if (rowKind === "LEFT_ONLY") return Qt.rgba(0.0, 0.44, 0.89, AppleTheme.dark ? 0.10 : 0.06)
                                            if (rowKind === "RIGHT_ONLY") return Qt.rgba(0.19, 0.82, 0.35, AppleTheme.dark ? 0.10 : 0.06)
                                            return Qt.rgba(1.0, 0.27, 0.23, AppleTheme.dark ? 0.10 : 0.06)
                                        }
                                        return (index % 2 === 1) ? Qt.rgba(0.5, 0.5, 0.55, 0.03) : "transparent"
                                    }

                                    // Left diff kind indicator bar
                                    Rectangle {
                                        anchors.left: parent.left
                                        anchors.top: parent.top
                                        anchors.bottom: parent.bottom
                                        anchors.topMargin: 2
                                        anchors.bottomMargin: 2
                                        width: 3
                                        radius: 1.5
                                        visible: hasDiff
                                        color: rowKind === "LEFT_ONLY" ? AppleTheme.accent
                                             : (rowKind === "RIGHT_ONLY" ? AppleTheme.success
                                             : (rowKind === "MIXED" ? AppleTheme.warning : AppleTheme.danger))
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        onClicked: {
                                            fwDiffPage.selectedRow = index
                                            if (fwDiff) {
                                                fwDiffPage.selectedDetail = fwDiff.inspectRow(index)
                                                if (fwDiffPage.selectedDetail.firstDiffAddr)
                                                    patchAddrField.text = fwDiffPage.selectedDetail.firstDiffAddr
                                            }
                                        }
                                    }

                                    Row {
                                        anchors.fill: parent
                                        anchors.leftMargin: 10
                                        anchors.rightMargin: 10
                                        spacing: 12

                                        Text {
                                            width: 78
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: address
                                            font.family: AppleTheme.fontMono
                                            font.pixelSize: 11
                                            font.bold: hasDiff
                                            color: hasDiff ? AppleTheme.textPrimary : AppleTheme.textTertiary
                                        }

                                        Text {
                                            width: 348
                                            anchors.verticalCenter: parent.verticalCenter
                                            textFormat: hasDiff ? Text.RichText : Text.PlainText
                                            text: leftHexHtml
                                            color: AppleTheme.textPrimary
                                            font.family: AppleTheme.fontMono
                                            font.pixelSize: 11
                                        }

                                        Text {
                                            width: 120
                                            anchors.verticalCenter: parent.verticalCenter
                                            textFormat: hasDiff ? Text.StyledText : Text.PlainText
                                            text: leftAsciiHtml
                                            color: AppleTheme.textSecondary
                                            font.family: AppleTheme.fontMono
                                            font.pixelSize: 11
                                        }

                                        Rectangle {
                                            width: 1
                                            height: 14
                                            anchors.verticalCenter: parent.verticalCenter
                                            color: AppleTheme.hairline
                                        }

                                        Text {
                                            width: 348
                                            anchors.verticalCenter: parent.verticalCenter
                                            textFormat: hasDiff ? Text.RichText : Text.PlainText
                                            text: rightHexHtml
                                            color: AppleTheme.textPrimary
                                            font.family: AppleTheme.fontMono
                                            font.pixelSize: 11
                                        }

                                        Text {
                                            width: 120
                                            anchors.verticalCenter: parent.verticalCenter
                                            textFormat: hasDiff ? Text.StyledText : Text.PlainText
                                            text: rightAsciiHtml
                                            color: AppleTheme.textSecondary
                                            font.family: AppleTheme.fontMono
                                            font.pixelSize: 11
                                        }
                                    }
                                }

                                // Empty / Drop-hint overlay
                                ColumnLayout {
                                    anchors.centerIn: parent
                                    visible: diffListView.count === 0
                                    spacing: 6

                                    Label {
                                        Layout.alignment: Qt.AlignHCenter
                                        text: (fwDiff && fwDiff.hasComparison && fwDiff.diffRows === 0)
                                              ? qsTr("No differences found — firmware images are identical")
                                              : qsTr("Drag & drop two MCU firmware files here to compare")
                                        font.family: AppleTheme.fontDisplay
                                        font.pixelSize: 15
                                        font.weight: Font.DemiBold
                                        color: AppleTheme.textPrimary
                                    }
                                    Label {
                                        Layout.alignment: Qt.AlignHCenter
                                        text: qsTr("Supports BIN ↔ HEX ↔ S19 cross-format comparison at matching flash addresses.")
                                        font.pixelSize: 12
                                        color: AppleTheme.textSecondary
                                    }
                                }
                            }
                        }
                    }
                }

                // Bottom Row Inspector + Block Sync & Inline Hex Patcher Footer
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: inspectorCol.implicitHeight + 12
                    radius: AppleTheme.radiusSm
                    color: AppleTheme.surfaceSubtle
                    border.width: 1
                    border.color: AppleTheme.hairline
                    visible: fwDiff && fwDiff.hasComparison

                    ColumnLayout {
                        id: inspectorCol
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        anchors.topMargin: 6
                        anchors.bottomMargin: 6
                        spacing: 6

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10

                            Label {
                                font.family: AppleTheme.fontMono
                                font.pixelSize: 11
                                font.bold: true
                                color: AppleTheme.accent
                                text: selectedDetail.address ? selectedDetail.address : qsTr("Click any row to inspect, sync diff blocks, or patch bytes")
                            }

                            Label {
                                visible: !!selectedDetail.address
                                font.family: AppleTheme.fontMono
                                font.pixelSize: 11
                                color: AppleTheme.textSecondary
                                text: "u32[0] (" + (selectedDetail.endianLabel || "LE") + "): "
                                      + (selectedDetail.leftWord0 || "—") + " → " + (selectedDetail.rightWord0 || "—")
                            }

                            Label {
                                Layout.fillWidth: true
                                visible: !!selectedDetail.diffList
                                font.family: AppleTheme.fontMono
                                font.pixelSize: 11
                                color: AppleTheme.textPrimary
                                elide: Text.ElideRight
                                text: selectedDetail.diffList || ""
                            }

                            // Row / Diff-Block Synchronization Actions
                            Row {
                                visible: fwDiffPage.selectedRow >= 0
                                spacing: 4

                                AppleButton {
                                    variant: "secondary"
                                    implicitHeight: 24
                                    font.pixelSize: 11
                                    text: qsTr("Block A → B")
                                    enabled: !!selectedDetail.hasDiff
                                    ToolTip.visible: hovered
                                    ToolTip.text: selectedDetail.blockStartAddr
                                                  ? (qsTr("Sync contiguous diff block") + " " + selectedDetail.blockStartAddr + ".." + selectedDetail.blockEndAddr + " (A → B)")
                                                  : qsTr("Select a differing row to sync its diff block")
                                    onClicked: if (fwDiff) fwDiff.syncDiffBlock(fwDiffPage.selectedRow, true)
                                }
                                AppleButton {
                                    variant: "secondary"
                                    implicitHeight: 24
                                    font.pixelSize: 11
                                    text: qsTr("Block B → A")
                                    enabled: !!selectedDetail.hasDiff
                                    ToolTip.visible: hovered
                                    ToolTip.text: selectedDetail.blockStartAddr
                                                  ? (qsTr("Sync contiguous diff block") + " " + selectedDetail.blockStartAddr + ".." + selectedDetail.blockEndAddr + " (B → A)")
                                                  : qsTr("Select a differing row to sync its diff block")
                                    onClicked: if (fwDiff) fwDiff.syncDiffBlock(fwDiffPage.selectedRow, false)
                                }
                                AppleButton {
                                    variant: "secondary"
                                    implicitHeight: 24
                                    font.pixelSize: 11
                                    text: qsTr("Row A → B")
                                    enabled: !!selectedDetail.hasDiff
                                    ToolTip.visible: hovered
                                    ToolTip.text: qsTr("Copy this 16-byte row from File A to File B")
                                    onClicked: if (fwDiff) fwDiff.syncRow(fwDiffPage.selectedRow, true)
                                }
                                AppleButton {
                                    variant: "secondary"
                                    implicitHeight: 24
                                    font.pixelSize: 11
                                    text: qsTr("Row B → A")
                                    enabled: !!selectedDetail.hasDiff
                                    ToolTip.visible: hovered
                                    ToolTip.text: qsTr("Copy this 16-byte row from File B to File A")
                                    onClicked: if (fwDiff) fwDiff.syncRow(fwDiffPage.selectedRow, false)
                                }
                            }
                        }

                        // Compact Inline Hex Patch Bar
                        RowLayout {
                            Layout.fillWidth: true
                            visible: fwDiffPage.selectedRow >= 0
                            spacing: 6

                            Label {
                                text: qsTr("Edit")
                                font.pixelSize: 11
                                font.weight: Font.Medium
                                color: AppleTheme.textSecondary
                            }

                            AppleSegmentedControl {
                                model: [qsTr("File A"), qsTr("File B")]
                                currentIndex: fwDiffPage.editSide
                                onCurrentIndexChanged: fwDiffPage.editSide = currentIndex
                            }

                            Label {
                                text: qsTr("Addr")
                                font.pixelSize: 11
                                color: AppleTheme.textSecondary
                            }

                            AppleTextField {
                                id: patchAddrField
                                Layout.preferredWidth: 112
                                implicitHeight: 26
                                font.family: AppleTheme.fontMono
                                font.pixelSize: 11
                                placeholderText: "0x08000000"
                            }

                            Label {
                                text: qsTr("Hex Bytes")
                                font.pixelSize: 11
                                color: AppleTheme.textSecondary
                            }

                            AppleTextField {
                                id: patchHexField
                                Layout.fillWidth: true
                                implicitHeight: 26
                                font.family: AppleTheme.fontMono
                                font.pixelSize: 11
                                placeholderText: {
                                    var cur = fwDiffPage.editSide === 0
                                        ? (selectedDetail.leftFirstByte || "")
                                        : (selectedDetail.rightFirstByte || "")
                                    return cur !== ""
                                        ? (qsTr("e.g.") + " " + cur + " / DE AD BE EF")
                                        : (qsTr("e.g.") + " DE AD BE EF")
                                }
                                onAccepted: {
                                    if (patchAddrField.text.trim() === "" || text.trim() === "") return
                                    if (fwDiff && fwDiff.patchBytes(fwDiffPage.editSide, patchAddrField.text, text))
                                        text = ""
                                }
                            }

                            AppleButton {
                                variant: "primary"
                                implicitHeight: 26
                                font.pixelSize: 11
                                text: qsTr("Patch")
                                enabled: patchAddrField.text.trim() !== "" && patchHexField.text.trim() !== ""
                                onClicked: {
                                    if (fwDiff && fwDiff.patchBytes(fwDiffPage.editSide, patchAddrField.text, patchHexField.text))
                                        patchHexField.text = ""
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
