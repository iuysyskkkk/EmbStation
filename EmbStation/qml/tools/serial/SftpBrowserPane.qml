import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import AppleTheme 1.0
import "qrc:/components"

// MobaXterm-style SFTP File Browser paired with SSH Terminal.
// - Drag files/folders FROM Windows Explorer onto list to upload.
// - Drag any remote file/folder OUT of list directly onto Desktop or ANY Windows Explorer folder!
// - Full Back/Forward/Up/Home/Refresh navigation, clickable breadcrumbs, double-click,
//   inline Rename/New Folder/Delete confirmation, dotfile toggle, filter, and right-click menu.
Rectangle {
    id: sftpPane

    property var serialApp: null
    property string selectedName: ""
    property var selectedEntry: null
    property bool editingPath: false
    property bool newDirVisible: false
    property bool renameVisible: false
    property string pendingDeleteName: ""
    property bool pendingDeleteIsDir: false
    property bool showHiddenFiles: true
    property string filterText: ""

    signal closeRequested()

    readonly property bool sftpReady: !!serialApp && serialApp.sftpConnected
    readonly property bool sftpBusy: !!serialApp && serialApp.sftpBusy
    readonly property string currentPath: serialApp ? serialApp.sftpCurrentPath : "/"
    readonly property var rawEntries: serialApp ? serialApp.sftpEntries : []
    readonly property string statusText: serialApp ? serialApp.sftpStatusText : ""
    readonly property bool canGoBack: !!serialApp && serialApp.sftpCanGoBack
    readonly property bool canGoForward: !!serialApp && serialApp.sftpCanGoForward

    readonly property var pathBreadcrumbs: {
        var p = currentPath || "/"
        var out = [{ label: "/", fullPath: "/" }]
        if (p === "/") return out
        var parts = p.split("/")
        var acc = ""
        for (var i = 0; i < parts.length; ++i) {
            if (parts[i] === "") continue
            acc += "/" + parts[i]
            out.push({ label: parts[i], fullPath: acc })
        }
        return out
    }

    readonly property var displayEntries: {
        var list = rawEntries || []
        var kw = (filterText || "").trim().toLowerCase()
        var out = []
        if (sftpReady && currentPath !== "/" && kw === "") {
            out.push({
                name: "..",
                isParentRow: true,
                isDir: true,
                isSymlink: false,
                size: 0,
                sizeText: "UP",
                modified: "",
                permissions: ""
            })
        }
        for (var i = 0; i < list.length; ++i) {
            var e = list[i]
            if (!showHiddenFiles && e.name && e.name.charAt(0) === ".")
                continue
            if (kw !== "" && (!e.name || e.name.toLowerCase().indexOf(kw) === -1))
                continue
            out.push(e)
        }
        return out
    }

    radius: AppleTheme.radiusMd
    color: AppleTheme.surfaceSubtle
    border.width: 1
    border.color: uploadDropArea.containsDrag ? AppleTheme.accent : AppleTheme.hairline
    clip: true

    onCurrentPathChanged: {
        selectedName = ""
        selectedEntry = null
        renameVisible = false
        pendingDeleteName = ""
        if (!editingPath)
            pathField.text = currentPath
    }

    function selectEntry(entry) {
        if (!entry || entry.isParentRow) {
            selectedName = ""
            selectedEntry = null
            return
        }
        selectedName = entry.name
        selectedEntry = entry
    }

    function openEntry(entry) {
        if (!serialApp || !sftpReady || !entry) return
        if (entry.isParentRow) {
            serialApp.sftpGoUp()
        } else if (entry.isDir || entry.isSymlink) {
            serialApp.sftpNavigate(entry.name)
        } else {
            serialApp.sftpDownload(entry.name, false)
        }
    }

    function beginRenameSelected() {
        if (!selectedEntry || selectedEntry.isParentRow || !sftpReady) return
        newDirVisible = false
        pendingDeleteName = ""
        renameVisible = true
        renameField.text = selectedEntry.name
        renameField.selectAll()
        renameField.forceActiveFocus()
    }

    function beginDeleteEntry(entry) {
        if (!entry || entry.isParentRow || !sftpReady) return
        newDirVisible = false
        renameVisible = false
        pendingDeleteName = entry.name
        pendingDeleteIsDir = !!entry.isDir
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 7
        spacing: 5

        // ── 1. Navigation Bar (Back · Forward · Up · Home · Refresh · Close) ─
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.maximumHeight: 24
            spacing: 3

            Rectangle {
                Layout.preferredWidth: 7
                Layout.preferredHeight: 7
                radius: 3.5
                color: sftpReady
                       ? (sftpBusy ? AppleTheme.warning : AppleTheme.success)
                       : (sftpBusy ? AppleTheme.warning : AppleTheme.textTertiary)
            }
            Label {
                text: "SFTP"
                font.pixelSize: 11
                font.bold: true
                color: AppleTheme.textPrimary
            }

            Item { Layout.preferredWidth: 4 }

            AppleButton {
                variant: "ghost"; pill: false; Layout.preferredWidth: 22; implicitHeight: 22; font.pixelSize: 11
                text: "←"; enabled: sftpReady && canGoBack && !sftpBusy
                ToolTip.visible: hovered; ToolTip.text: qsTr("Back")
                onClicked: if (serialApp) serialApp.sftpGoBack()
            }
            AppleButton {
                variant: "ghost"; pill: false; Layout.preferredWidth: 22; implicitHeight: 22; font.pixelSize: 11
                text: "→"; enabled: sftpReady && canGoForward && !sftpBusy
                ToolTip.visible: hovered; ToolTip.text: qsTr("Forward")
                onClicked: if (serialApp) serialApp.sftpGoForward()
            }
            AppleButton {
                variant: "ghost"; pill: false; Layout.preferredWidth: 22; implicitHeight: 22; font.pixelSize: 11
                text: "↑"; enabled: sftpReady && currentPath !== "/" && !sftpBusy
                ToolTip.visible: hovered; ToolTip.text: qsTr("Parent directory (..)")
                onClicked: if (serialApp) serialApp.sftpGoUp()
            }
            AppleButton {
                variant: "ghost"; pill: false; Layout.preferredWidth: 22; implicitHeight: 22; font.pixelSize: 11
                text: "⌂"; enabled: sftpReady && !sftpBusy
                ToolTip.visible: hovered; ToolTip.text: qsTr("Home directory")
                onClicked: if (serialApp) serialApp.sftpGoHome()
            }
            AppleButton {
                variant: "ghost"; pill: false; Layout.preferredWidth: 22; implicitHeight: 22; font.pixelSize: 11
                text: "↻"; enabled: !!serialApp && serialApp.connected
                ToolTip.visible: hovered; ToolTip.text: sftpReady ? qsTr("Refresh") : qsTr("Reconnect SFTP")
                onClicked: {
                    if (!serialApp) return
                    if (sftpReady) serialApp.sftpRefresh()
                    else serialApp.sftpReconnect()
                }
            }

            Item { Layout.fillWidth: true }

            AppleButton {
                variant: "ghost"; pill: false; Layout.preferredWidth: 22; implicitHeight: 22; font.pixelSize: 12
                text: "×"
                ToolTip.visible: hovered; ToolTip.text: qsTr("Hide SFTP browser")
                onClicked: sftpPane.closeRequested()
            }
        }

        // ── 2. Clickable Breadcrumb / Editable Path Bar ────────────────────
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.preferredHeight: 26
            Layout.maximumHeight: 26
            radius: AppleTheme.radiusSm
            color: editingPath ? AppleTheme.inputFocusBg : AppleTheme.inputBg
            border.width: editingPath ? 2 : 1
            border.color: editingPath ? AppleTheme.accent : AppleTheme.hairline

            // Breadcrumb Mode
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 6
                anchors.rightMargin: 4
                spacing: 2
                visible: !editingPath

                Flickable {
                    id: crumbFlick
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentWidth: crumbRow.implicitWidth
                    contentHeight: height
                    clip: true
                    flickableDirection: Flickable.HorizontalFlick
                    onContentWidthChanged: {
                        if (contentWidth > width)
                            contentX = contentWidth - width
                        else
                            contentX = 0
                    }

                    Row {
                        id: crumbRow
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 1

                        Repeater {
                            model: sftpPane.pathBreadcrumbs
                            delegate: Row {
                                spacing: 1
                                Label {
                                    visible: index > 1
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "›"
                                    font.pixelSize: 11
                                    color: AppleTheme.textTertiary
                                }
                                Rectangle {
                                    implicitWidth: crumbLbl.implicitWidth + 8
                                    height: 20
                                    radius: 4
                                    color: crumbMouse.containsMouse ? AppleTheme.surfaceHover : "transparent"
                                    Label {
                                        id: crumbLbl
                                        anchors.centerIn: parent
                                        text: modelData.label
                                        font.family: AppleTheme.fontMono
                                        font.pixelSize: 11
                                        font.bold: index === sftpPane.pathBreadcrumbs.length - 1
                                        color: index === sftpPane.pathBreadcrumbs.length - 1
                                               ? AppleTheme.textPrimary
                                               : AppleTheme.textSecondary
                                    }
                                    MouseArea {
                                        id: crumbMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: if (serialApp && sftpReady) serialApp.sftpNavigate(modelData.fullPath)
                                    }
                                }
                            }
                        }
                    }
                }

                AppleButton {
                    variant: "ghost"; pill: false; Layout.preferredWidth: 20; implicitHeight: 20; font.pixelSize: 10
                    text: "✎"; enabled: sftpReady
                    ToolTip.visible: hovered; ToolTip.text: qsTr("Type remote path manually")
                    onClicked: {
                        editingPath = true
                        pathField.text = currentPath
                        pathField.selectAll()
                        pathField.forceActiveFocus()
                    }
                }
            }

            // Direct Path Edit Mode
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 6
                anchors.rightMargin: 4
                spacing: 4
                visible: editingPath

                TextField {
                    id: pathField
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0
                    verticalAlignment: TextInput.AlignVCenter
                    font.family: AppleTheme.fontMono
                    font.pixelSize: 11
                    color: AppleTheme.textPrimary
                    selectByMouse: true
                    background: null
                    ContextMenu.menu: AppleTextContextMenu { editor: pathField }
                    onAccepted: {
                        editingPath = false
                        if (serialApp && text.trim() !== "")
                            serialApp.sftpNavigate(text.trim())
                    }
                    Keys.onEscapePressed: editingPath = false
                    onActiveFocusChanged: if (!activeFocus) editingPath = false
                }
                AppleButton {
                    variant: "tinted"; Layout.preferredWidth: 30; implicitHeight: 20; font.pixelSize: 10
                    text: qsTr("Go")
                    onClicked: {
                        editingPath = false
                        if (serialApp && pathField.text.trim() !== "")
                            serialApp.sftpNavigate(pathField.text.trim())
                    }
                }
            }
        }

        // ── 3. MobaXterm Action Toolbar (Upload · Download · +Dir · Rename · Del · .* · Filter) ─
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.maximumHeight: 24
            spacing: 3

            AppleButton {
                variant: "tinted"; Layout.preferredWidth: 26; implicitHeight: 22; font.pixelSize: 11
                text: "↑"; enabled: sftpReady && !sftpBusy
                ToolTip.visible: hovered; ToolTip.text: qsTr("Upload file (or drag from Explorer)")
                onClicked: if (serialApp) serialApp.sftpPickAndUpload()
            }
            AppleButton {
                variant: "secondary"; Layout.preferredWidth: 26; implicitHeight: 22; font.pixelSize: 11
                text: "↓"; enabled: sftpReady && !sftpBusy && !!selectedEntry
                ToolTip.visible: hovered; ToolTip.text: qsTr("Download selected (Shift+click: Save As…)")
                onClicked: {
                    if (!serialApp || !selectedEntry) return
                    if (Qt.application.keyboardModifiers & Qt.ShiftModifier)
                        serialApp.sftpDownloadAs(selectedEntry.name, !!selectedEntry.isDir)
                    else
                        serialApp.sftpDownload(selectedEntry.name, !!selectedEntry.isDir)
                }
            }
            AppleButton {
                variant: "secondary"; Layout.preferredWidth: 32; implicitHeight: 22; font.pixelSize: 10
                text: "+Dir"; active: newDirVisible; enabled: sftpReady && !sftpBusy
                ToolTip.visible: hovered; ToolTip.text: qsTr("Create new remote folder")
                onClicked: {
                    renameVisible = false
                    pendingDeleteName = ""
                    newDirVisible = !newDirVisible
                    if (newDirVisible) newDirField.forceActiveFocus()
                }
            }
            AppleButton {
                variant: "secondary"; Layout.preferredWidth: 24; implicitHeight: 22; font.pixelSize: 10
                text: "✎"; active: renameVisible; enabled: sftpReady && !sftpBusy && !!selectedEntry
                ToolTip.visible: hovered; ToolTip.text: qsTr("Rename selected item")
                onClicked: beginRenameSelected()
            }
            AppleButton {
                variant: "secondary"; Layout.preferredWidth: 24; implicitHeight: 22; font.pixelSize: 11
                text: "×"; enabled: sftpReady && !sftpBusy && !!selectedEntry
                ToolTip.visible: hovered; ToolTip.text: qsTr("Delete selected item")
                onClicked: beginDeleteEntry(selectedEntry)
            }
            AppleButton {
                variant: "ghost"; pill: false; Layout.preferredWidth: 24; implicitHeight: 22; font.pixelSize: 10
                text: ".*"; active: showHiddenFiles
                ToolTip.visible: hovered; ToolTip.text: showHiddenFiles ? qsTr("Hide hidden dotfiles") : qsTr("Show hidden dotfiles")
                onClicked: showHiddenFiles = !showHiddenFiles
            }

            AppleTextField {
                id: filterField
                Layout.fillWidth: true
                implicitHeight: 22
                font.pixelSize: 10
                placeholderText: qsTr("Filter...")
                text: filterText
                onTextChanged: filterText = text
            }
        }

        // ── Inline New Folder Bar ──────────────────────────────────────────
        RowLayout {
            visible: newDirVisible && sftpReady
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.maximumHeight: 26
            spacing: 4

            AppleTextField {
                id: newDirField
                Layout.fillWidth: true
                implicitHeight: 24
                font.pixelSize: 11
                placeholderText: qsTr("New folder name...")
                onAccepted: {
                    if (serialApp && text.trim() !== "") {
                        serialApp.sftpMakeDir(text.trim())
                        text = ""
                        newDirVisible = false
                    }
                }
                Keys.onEscapePressed: newDirVisible = false
            }
            AppleButton {
                variant: "primary"; Layout.preferredWidth: 48; implicitHeight: 24; font.pixelSize: 10; text: qsTr("Create")
                onClicked: {
                    if (serialApp && newDirField.text.trim() !== "") {
                        serialApp.sftpMakeDir(newDirField.text.trim())
                        newDirField.text = ""
                        newDirVisible = false
                    }
                }
            }
        }

        // ── Inline Rename Bar ──────────────────────────────────────────────
        RowLayout {
            visible: renameVisible && sftpReady && !!selectedEntry
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.maximumHeight: 26
            spacing: 4

            AppleTextField {
                id: renameField
                Layout.fillWidth: true
                implicitHeight: 24
                font.pixelSize: 11
                placeholderText: qsTr("New name...")
                onAccepted: {
                    if (serialApp && selectedEntry && text.trim() !== "" && text.trim() !== selectedEntry.name)
                        serialApp.sftpRename(selectedEntry.name, text.trim())
                    renameVisible = false
                }
                Keys.onEscapePressed: renameVisible = false
            }
            AppleButton {
                variant: "primary"; Layout.preferredWidth: 50; implicitHeight: 24; font.pixelSize: 10; text: qsTr("Rename")
                onClicked: {
                    if (serialApp && selectedEntry && renameField.text.trim() !== "" && renameField.text.trim() !== selectedEntry.name)
                        serialApp.sftpRename(selectedEntry.name, renameField.text.trim())
                    renameVisible = false
                }
            }
        }

        // ── Inline Safe Delete Confirmation Bar ────────────────────────────
        Rectangle {
            visible: pendingDeleteName !== "" && sftpReady
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.preferredHeight: 28
            Layout.maximumHeight: 28
            radius: AppleTheme.radiusSm
            color: AppleTheme.dangerTint
            border.width: 1
            border.color: AppleTheme.danger

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 4
                spacing: 4
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Delete") + " '" + pendingDeleteName + "'?"
                    font.pixelSize: 11
                    font.bold: true
                    color: AppleTheme.danger
                    elide: Text.ElideRight
                }
                AppleButton {
                    variant: "danger"; Layout.preferredWidth: 48; implicitHeight: 20; font.pixelSize: 10; text: qsTr("Delete")
                    onClicked: {
                        if (serialApp) serialApp.sftpDelete(pendingDeleteName, pendingDeleteIsDir)
                        pendingDeleteName = ""
                    }
                }
                AppleButton {
                    variant: "ghost"; pill: false; Layout.preferredWidth: 22; implicitHeight: 20; text: "×"
                    onClicked: pendingDeleteName = ""
                }
            }
        }

        // ── 4. Remote File List (Explorer Drop Upload + Native OS Drag-Out Download) ─
        Rectangle {
            id: fileListBox
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: AppleTheme.radiusSm
            color: AppleTheme.logBg
            border.width: uploadDropArea.containsDrag ? 2 : 1
            border.color: uploadDropArea.containsDrag ? AppleTheme.accent : AppleTheme.hairline
            clip: true

            ListView {
                id: fileListView
                anchors.fill: parent
                anchors.margins: 3
                model: sftpPane.displayEntries
                spacing: 1
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                delegate: Rectangle {
                    id: rowRect
                    readonly property var entry: modelData
                    readonly property bool isSelected: !entry.isParentRow && entry.name === sftpPane.selectedName
                    width: fileListView.width - 4
                    height: 27
                    radius: 5
                    color: isSelected
                           ? AppleTheme.accentTint
                           : (rowMouse.containsMouse ? AppleTheme.surfaceHover : "transparent")

                    MouseArea {
                        id: rowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        preventStealing: !entry.isParentRow && sftpReady
                        cursorShape: Qt.PointingHandCursor
                        property point pressPos: Qt.point(0, 0)
                        property bool dragStarted: false

                        onPressed: function(mouse) {
                            selectEntry(entry)
                            if (mouse.button === Qt.LeftButton) {
                                pressPos = Qt.point(mouse.x, mouse.y)
                                dragStarted = false
                            } else if (mouse.button === Qt.RightButton && !entry.isParentRow && sftpReady) {
                                ctxMenu.targetEntry = entry
                                ctxMenu.popup()
                            }
                        }

                        onPositionChanged: function(mouse) {
                            if (!(mouse.buttons & Qt.LeftButton) || dragStarted || entry.isParentRow || !sftpReady || sftpBusy)
                                return
                            var dx = mouse.x - pressPos.x
                            var dy = mouse.y - pressPos.y
                            if (dx * dx + dy * dy >= 64) {
                                dragStarted = true
                                if (serialApp)
                                    serialApp.sftpStartNativeDrag(entry.name, Number(entry.size) || 0, !!entry.isDir)
                            }
                        }

                        onDoubleClicked: function(mouse) {
                            if (mouse.button === Qt.LeftButton)
                                openEntry(entry)
                        }
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 6
                        anchors.rightMargin: 4
                        spacing: 5

                        Label {
                            text: entry.isParentRow ? "↩"
                                : (entry.isDir ? "📁" : (entry.isSymlink ? "🔗" : "📄"))
                            font.pixelSize: 12
                            Layout.preferredWidth: 16
                        }

                        Label {
                            Layout.fillWidth: true
                            text: entry.isSymlink && entry.linkTarget
                                  ? (entry.name + " → " + entry.linkTarget)
                                  : entry.name
                            font.family: AppleTheme.fontMono
                            font.pixelSize: 11
                            font.weight: (entry.isDir || isSelected) ? Font.DemiBold : Font.Normal
                            color: entry.isParentRow
                                   ? AppleTheme.textSecondary
                                   : (entry.isDir
                                      ? AppleTheme.accent
                                      : (entry.isSymlink ? AppleTheme.purple : AppleTheme.textPrimary))
                            elide: Text.ElideRight
                        }

                        Label {
                            text: entry.sizeText || ""
                            font.family: AppleTheme.fontMono
                            font.pixelSize: 10
                            color: AppleTheme.textTertiary
                        }

                        AppleButton {
                            visible: rowMouse.containsMouse && sftpReady && !entry.isParentRow
                            variant: "ghost"; pill: false; Layout.preferredWidth: 20; implicitHeight: 20; font.pixelSize: 11
                            text: "↓"
                            ToolTip.visible: hovered; ToolTip.text: "Download (or drag row to Desktop / Explorer)"
                            onClicked: {
                                if (!serialApp) return
                                if (Qt.application.keyboardModifiers & Qt.ShiftModifier)
                                    serialApp.sftpDownloadAs(entry.name, !!entry.isDir)
                                else
                                    serialApp.sftpDownload(entry.name, !!entry.isDir)
                            }
                        }
                    }
                }
            }

            // Right-Click MobaXterm Context Menu
            AppleMenu {
                id: ctxMenu
                property var targetEntry: null

                AppleMenuItem {
                    text: qsTr("Open Folder")
                    visible: !!ctxMenu.targetEntry && (ctxMenu.targetEntry.isDir || ctxMenu.targetEntry.isSymlink)
                    height: visible ? implicitHeight : 0
                    onTriggered: openEntry(ctxMenu.targetEntry)
                }
                AppleMenuItem {
                    text: qsTr("Download")
                    onTriggered: if (serialApp && ctxMenu.targetEntry) serialApp.sftpDownload(ctxMenu.targetEntry.name, !!ctxMenu.targetEntry.isDir)
                }
                AppleMenuItem {
                    text: qsTr("Download As…")
                    onTriggered: if (serialApp && ctxMenu.targetEntry) serialApp.sftpDownloadAs(ctxMenu.targetEntry.name, !!ctxMenu.targetEntry.isDir)
                }
                MenuSeparator {
                    topPadding: 4; bottomPadding: 4; leftPadding: 6; rightPadding: 6
                    contentItem: Rectangle { implicitHeight: 1; color: AppleTheme.hairline }
                }
                AppleMenuItem {
                    text: qsTr("Rename…")
                    onTriggered: { selectEntry(ctxMenu.targetEntry); beginRenameSelected() }
                }
                AppleMenuItem {
                    text: qsTr("Copy Remote Path")
                    onTriggered: if (serialApp && ctxMenu.targetEntry) serialApp.sftpCopyRemotePath(ctxMenu.targetEntry.name)
                }
                AppleMenuItem {
                    text: qsTr("New Folder…")
                    onTriggered: { newDirVisible = true; newDirField.forceActiveFocus() }
                }
                MenuSeparator {
                    topPadding: 4; bottomPadding: 4; leftPadding: 6; rightPadding: 6
                    contentItem: Rectangle { implicitHeight: 1; color: AppleTheme.hairline }
                }
                AppleMenuItem {
                    text: qsTr("Delete")
                    danger: true
                    onTriggered: beginDeleteEntry(ctxMenu.targetEntry)
                }
            }

            // Empty / Connecting Hint
            ColumnLayout {
                anchors.centerIn: parent
                width: parent.width - 24
                visible: fileListView.count === 0
                spacing: 6

                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    font.pixelSize: 11
                    color: AppleTheme.textTertiary
                    text: !serialApp || !serialApp.connected
                          ? qsTr("Connect SSH to browse remote files")
                          : (sftpBusy
                             ? (sftpPane.statusText || qsTr("Connecting SFTP..."))
                             : (sftpReady
                                ? (filterText !== "" ? qsTr("No matching files") : qsTr("Empty folder — drop files from Explorer to upload"))
                                : qsTr("Waiting for SSH login…")))
                }
                AppleButton {
                    visible: !!serialApp && serialApp.connected && !sftpReady && !sftpBusy
                    Layout.alignment: Qt.AlignHCenter
                    variant: "secondary"; implicitHeight: 24; font.pixelSize: 10
                    text: qsTr("Connect SFTP")
                    onClicked: if (serialApp) serialApp.sftpReconnect()
                }
            }

            // Windows Explorer Drag-and-Drop Upload Overlay
            DropArea {
                id: uploadDropArea
                anchors.fill: parent
                enabled: sftpReady
                onEntered: function(drag) {
                    if (drag.hasUrls) drag.accept(Qt.CopyAction)
                    else drag.accepted = false
                }
                onDropped: function(drop) {
                    if (!serialApp || !drop.hasUrls) return
                    var urls = []
                    for (var i = 0; i < drop.urls.length; ++i)
                        urls.push(String(drop.urls[i]))
                    if (urls.length > 0)
                        serialApp.sftpUploadUrls(urls)
                }
            }

            Rectangle {
                anchors.fill: parent
                visible: uploadDropArea.containsDrag
                color: AppleTheme.dark ? "#CC0A2540" : "#CCE8F2FF"
                radius: AppleTheme.radiusSm
                ColumnLayout {
                    anchors.centerIn: parent
                    spacing: 4
                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        text: qsTr("↑ Drop to Upload")
                        font.pixelSize: 13
                        font.bold: true
                        color: AppleTheme.accent
                    }
                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        text: sftpPane.currentPath
                        font.family: AppleTheme.fontMono
                        font.pixelSize: 11
                        color: AppleTheme.textSecondary
                    }
                }
            }
        }

        // ── 5. Minimal 22px Status Footer (Zero Drop-Box Clutter) ──────────
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.maximumHeight: 22
            spacing: 4

            Label {
                Layout.fillWidth: true
                text: sftpBusy && sftpPane.statusText !== ""
                      ? sftpPane.statusText
                      : (sftpReady
                         ? (rawEntries.length + " " + qsTr("items") + (sftpPane.statusText !== "" ? (" · " + sftpPane.statusText) : ""))
                         : (sftpPane.statusText || qsTr("SFTP Idle")))
                font.pixelSize: 10
                color: sftpBusy ? AppleTheme.accent : AppleTheme.textTertiary
                elide: Text.ElideRight
            }

            AppleButton {
                variant: "ghost"; pill: false; Layout.preferredWidth: 46; implicitHeight: 20; font.pixelSize: 10
                text: qsTr("Folder")
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Open default download folder") + ": " + (serialApp ? serialApp.sftpLocalDir : "")
                onClicked: if (serialApp) serialApp.sftpOpenLocalDir()
            }
            AppleButton {
                variant: "ghost"; pill: false; Layout.preferredWidth: 20; implicitHeight: 20; font.pixelSize: 10
                text: "…"
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Change default download folder (double-click / ↓ button)")
                onClicked: if (serialApp) serialApp.sftpPickLocalDir()
            }
        }
    }
}
