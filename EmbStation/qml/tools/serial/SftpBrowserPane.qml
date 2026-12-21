import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import AppleTheme 1.0
import "qrc:/components"

// MobaXterm-style collapsible SFTP File Browser paired with the active SSH session.
// Supports Windows Explorer drag-and-drop upload (files & folders) and drag-to-local / 1-click download.
Rectangle {
    id: sftpPane

    property var serialApp: null
    property var draggingEntry: null
    property bool newDirVisible: false

    signal closeRequested()

    readonly property bool sftpReady: !!serialApp && serialApp.sftpConnected
    readonly property bool sftpBusy: !!serialApp && serialApp.sftpBusy
    readonly property string currentPath: serialApp ? serialApp.sftpCurrentPath : "/"
    readonly property var entries: serialApp ? serialApp.sftpEntries : []
    readonly property string localDir: serialApp ? serialApp.sftpLocalDir : ""
    readonly property string statusText: serialApp ? serialApp.sftpStatusText : ""

    radius: AppleTheme.radiusMd
    color: AppleTheme.surfaceSubtle
    border.width: 1
    border.color: uploadDropArea.containsDrag ? AppleTheme.accent : AppleTheme.hairline
    clip: true

    onCurrentPathChanged: {
        if (!pathField.activeFocus)
            pathField.text = currentPath
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 8
        spacing: 6

        // ── Header Toolbar ─────────────────────────────────────────────
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.maximumHeight: 26
            spacing: 4

            Rectangle {
                Layout.preferredWidth: 8
                Layout.preferredHeight: 8
                radius: 4
                color: sftpReady
                       ? (sftpBusy ? AppleTheme.warning : AppleTheme.success)
                       : (sftpBusy ? AppleTheme.warning : AppleTheme.textTertiary)
            }

            Label {
                text: "SFTP"
                font.pixelSize: 12
                font.bold: true
                color: AppleTheme.textPrimary
            }

            Item { Layout.fillWidth: true }

            AppleButton {
                variant: "ghost"
                pill: false
                Layout.preferredWidth: 24
                implicitHeight: 24
                text: "↑"
                enabled: sftpReady && !sftpBusy
                ToolTip.visible: hovered
                ToolTip.text: "Parent directory (..)"
                onClicked: if (serialApp) serialApp.sftpGoUp()
            }
            AppleButton {
                variant: "ghost"
                pill: false
                Layout.preferredWidth: 24
                implicitHeight: 24
                text: "↻"
                enabled: !!serialApp && serialApp.connected
                ToolTip.visible: hovered
                ToolTip.text: sftpReady ? "Refresh file list" : "Reconnect SFTP"
                onClicked: {
                    if (!serialApp) return
                    if (sftpReady) serialApp.sftpRefresh()
                    else serialApp.sftpReconnect()
                }
            }
            AppleButton {
                variant: "ghost"
                pill: false
                Layout.preferredWidth: 34
                implicitHeight: 24
                font.pixelSize: 10
                text: "+Dir"
                active: newDirVisible
                enabled: sftpReady && !sftpBusy
                ToolTip.visible: hovered
                ToolTip.text: "Create new remote folder"
                onClicked: {
                    newDirVisible = !newDirVisible
                    if (newDirVisible) newDirField.forceActiveFocus()
                }
            }
            AppleButton {
                variant: "tinted"
                Layout.preferredWidth: 54
                implicitHeight: 24
                font.pixelSize: 10
                text: "Upload"
                enabled: sftpReady && !sftpBusy
                ToolTip.visible: hovered
                ToolTip.text: "Pick a file to upload (or drag & drop files/folders from Explorer)"
                onClicked: if (serialApp) serialApp.sftpPickAndUpload()
            }
            AppleButton {
                variant: "ghost"
                pill: false
                Layout.preferredWidth: 22
                implicitHeight: 24
                text: "×"
                ToolTip.visible: hovered
                ToolTip.text: "Hide SFTP panel"
                onClicked: sftpPane.closeRequested()
            }
        }

        // ── Remote Path Navigation Bar ─────────────────────────────────
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.maximumHeight: 28
            spacing: 4

            AppleTextField {
                id: pathField
                Layout.fillWidth: true
                implicitHeight: 26
                text: sftpPane.currentPath
                enabled: sftpReady
                font.family: AppleTheme.fontMono
                font.pixelSize: 11
                placeholderText: "/path/to/dir"
                onAccepted: if (serialApp && text.trim() !== "") serialApp.sftpNavigate(text.trim())
            }
            AppleButton {
                variant: "secondary"
                Layout.preferredWidth: 34
                implicitHeight: 26
                font.pixelSize: 10
                text: "Go"
                enabled: sftpReady && !sftpBusy
                onClicked: if (serialApp && pathField.text.trim() !== "") serialApp.sftpNavigate(pathField.text.trim())
            }
        }

        // ── Inline New Folder Input ────────────────────────────────────
        RowLayout {
            visible: newDirVisible && sftpReady
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.maximumHeight: 28
            spacing: 4

            AppleTextField {
                id: newDirField
                Layout.fillWidth: true
                implicitHeight: 26
                placeholderText: "New folder name..."
                onAccepted: {
                    if (serialApp && text.trim() !== "") {
                        serialApp.sftpMakeDir(text.trim())
                        text = ""
                        newDirVisible = false
                    }
                }
            }
            AppleButton {
                variant: "primary"
                Layout.preferredWidth: 52
                implicitHeight: 26
                font.pixelSize: 10
                text: "Create"
                onClicked: {
                    if (serialApp && newDirField.text.trim() !== "") {
                        serialApp.sftpMakeDir(newDirField.text.trim())
                        newDirField.text = ""
                        newDirVisible = false
                    }
                }
            }
        }

        // ── Remote File List + Windows Explorer Drag-to-Upload DropArea ──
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
                model: sftpPane.entries
                spacing: 1
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                delegate: Rectangle {
                    id: rowRect
                    readonly property var entry: modelData
                    width: fileListView.width - 4
                    height: 28
                    radius: 5
                    color: rowDragMouse.containsMouse ? AppleTheme.surfaceHover : "transparent"

                    // Lightweight drag proxy for Drag-to-Download onto Local Drop Zone
                    Item {
                        id: dragProxy
                        width: rowRect.width
                        height: rowRect.height
                        Drag.active: rowDragMouse.drag.active
                        Drag.keys: ["embstation/sftp-entry"]
                        Drag.hotSpot.x: width / 2
                        Drag.hotSpot.y: height / 2
                        onXChanged: {}
                    }

                    MouseArea {
                        id: rowDragMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        drag.target: sftpReady ? dragProxy : null
                        drag.threshold: 8
                        onPressed: {
                            dragProxy.x = 0
                            dragProxy.y = 0
                        }
                        onPositionChanged: {
                            if (drag.active && sftpPane.draggingEntry !== entry)
                                sftpPane.draggingEntry = entry
                        }
                        onReleased: {
                            if (drag.active) {
                                dragProxy.Drag.drop()
                                dragProxy.x = 0
                                dragProxy.y = 0
                            }
                            sftpPane.draggingEntry = null
                        }
                        onDoubleClicked: {
                            if (!serialApp || !sftpReady) return
                            if (entry.isDir || entry.isSymlink)
                                serialApp.sftpNavigate(entry.name)
                            else
                                serialApp.sftpDownload(entry.name, false)
                        }
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 6
                        anchors.rightMargin: 4
                        spacing: 5

                        Label {
                            text: entry.isDir ? "📁" : (entry.isSymlink ? "🔗" : "📄")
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
                            font.weight: entry.isDir ? Font.DemiBold : Font.Normal
                            color: entry.isDir
                                   ? AppleTheme.accent
                                   : (entry.isSymlink ? AppleTheme.purple : AppleTheme.textPrimary)
                            elide: Text.ElideRight
                        }

                        Label {
                            text: entry.sizeText || ""
                            font.family: AppleTheme.fontMono
                            font.pixelSize: 10
                            color: AppleTheme.textTertiary
                        }

                        AppleButton {
                            visible: rowDragMouse.containsMouse && sftpReady
                            variant: "ghost"
                            pill: false
                            Layout.preferredWidth: 22
                            implicitHeight: 22
                            font.pixelSize: 11
                            text: "↓"
                            ToolTip.visible: hovered
                            ToolTip.text: "Download to local folder (Shift+click: Save As…)"
                            onClicked: {
                                if (!serialApp) return
                                if (Qt.application.keyboardModifiers & Qt.ShiftModifier)
                                    serialApp.sftpDownloadAs(entry.name, !!entry.isDir)
                                else
                                    serialApp.sftpDownload(entry.name, !!entry.isDir)
                            }
                        }

                        AppleButton {
                            visible: rowDragMouse.containsMouse && sftpReady
                            variant: "ghost"
                            pill: false
                            Layout.preferredWidth: 20
                            implicitHeight: 22
                            font.pixelSize: 11
                            text: "×"
                            ToolTip.visible: hovered
                            ToolTip.text: entry.isDir ? "Delete empty folder" : "Delete remote file"
                            onClicked: if (serialApp) serialApp.sftpDelete(entry.name, !!entry.isDir)
                        }
                    }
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
                          ? "Connect SSH to browse remote files"
                          : (sftpBusy
                             ? (sftpPane.statusText || "Connecting SFTP...")
                             : (sftpReady
                                ? "Folder is empty — drop files from Explorer to upload"
                                : "Waiting for SSH login to start SFTP…"))
                }
                AppleButton {
                    visible: !!serialApp && serialApp.connected && !sftpReady && !sftpBusy
                    Layout.alignment: Qt.AlignHCenter
                    variant: "secondary"
                    implicitHeight: 24
                    font.pixelSize: 10
                    text: "Connect SFTP"
                    onClicked: if (serialApp) serialApp.sftpReconnect()
                }
            }

            // External OS Drag-and-Drop Upload Overlay
            DropArea {
                id: uploadDropArea
                anchors.fill: parent
                enabled: sftpReady
                onEntered: function(drag) {
                    if (drag.hasUrls)
                        drag.accept(Qt.CopyAction)
                    else
                        drag.accepted = false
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
                        text: "↑ Drop to Upload"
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

        // ── Floating Drag Preview Badge (while dragging a remote item to download) ─
        Rectangle {
            visible: !!sftpPane.draggingEntry
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.maximumHeight: 24
            radius: 6
            color: AppleTheme.accentTint
            border.width: 1
            border.color: AppleTheme.accent
            Label {
                anchors.centerIn: parent
                text: sftpPane.draggingEntry
                      ? ("Dragging: " + sftpPane.draggingEntry.name + "  → drop below to download")
                      : ""
                font.pixelSize: 10
                font.bold: true
                color: AppleTheme.accent
            }
        }

        // ── Slim Local Download Target & Drag-to-Download Drop Zone ─────────
        Rectangle {
            id: localDropBox
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.preferredHeight: 30
            Layout.maximumHeight: 30
            radius: AppleTheme.radiusSm
            color: downloadDropArea.containsDrag ? AppleTheme.successTint : AppleTheme.cardBg
            border.width: downloadDropArea.containsDrag ? 2 : 1
            border.color: downloadDropArea.containsDrag ? AppleTheme.success : AppleTheme.hairline

            DropArea {
                id: downloadDropArea
                anchors.fill: parent
                keys: ["embstation/sftp-entry"]
                onDropped: {
                    if (serialApp && sftpPane.draggingEntry)
                        serialApp.sftpDownload(sftpPane.draggingEntry.name, !!sftpPane.draggingEntry.isDir)
                }
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 6
                anchors.rightMargin: 4
                spacing: 4

                Label {
                    Layout.fillWidth: true
                    text: downloadDropArea.containsDrag
                          ? "↓ Drop to Download"
                          : (sftpBusy && sftpPane.statusText !== ""
                             ? sftpPane.statusText
                             : ("↓ " + sftpPane.localDir))
                    font.family: (downloadDropArea.containsDrag || sftpBusy) ? AppleTheme.fontSans : AppleTheme.fontMono
                    font.pixelSize: 10
                    font.bold: downloadDropArea.containsDrag
                    color: downloadDropArea.containsDrag
                           ? AppleTheme.success
                           : (sftpBusy ? AppleTheme.accent : AppleTheme.textSecondary)
                    elide: Text.ElideMiddle
                }

                AppleButton {
                    variant: "ghost"
                    pill: false
                    Layout.preferredWidth: 34
                    implicitHeight: 20
                    font.pixelSize: 10
                    text: "Open"
                    ToolTip.visible: hovered
                    ToolTip.text: "Open local download folder"
                    onClicked: if (serialApp) serialApp.sftpOpenLocalDir()
                }
                AppleButton {
                    variant: "ghost"
                    pill: false
                    Layout.preferredWidth: 22
                    implicitHeight: 20
                    font.pixelSize: 10
                    text: "…"
                    ToolTip.visible: hovered
                    ToolTip.text: "Change local download folder"
                    onClicked: if (serialApp) serialApp.sftpPickLocalDir()
                }
            }
        }
    }
}
