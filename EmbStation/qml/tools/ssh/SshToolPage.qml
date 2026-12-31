import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore
import AppleTheme 1.0
import "qrc:/components"
import "qrc:/tools/serial"

Page {
    id: sshPage

    readonly property bool connected: typeof sshapp !== "undefined" && sshapp && sshapp.connected
    readonly property var logModel: typeof sshapp !== "undefined" && sshapp ? sshapp.logModel : null
    readonly property string connPhase: (typeof sshapp !== "undefined" && sshapp) ? sshapp.connectionState : "Idle"
    readonly property bool sshWaitingPwd: typeof sshapp !== "undefined" && sshapp && sshapp.sshAwaitingPassword

    property bool autoScrollLog: true
    property bool programmaticScroll: false
    property real lastLogContentY: 0
    property string actionMessage: ""
    property bool actionIsError: false
    property string selectedTerminalText: ""
    property int multiSelAnchor: -1
    property int multiSelEnd: -1
    property bool multiSelActive: false
    property int selClearTick: 0
    readonly property int multiSelMin: (multiSelActive && multiSelAnchor >= 0 && multiSelEnd >= 0)
                                       ? Math.min(multiSelAnchor, multiSelEnd) : -1
    readonly property int multiSelMax: (multiSelActive && multiSelAnchor >= 0 && multiSelEnd >= 0)
                                       ? Math.max(multiSelAnchor, multiSelEnd) : -1
    readonly property int multiSelCount: (multiSelActive && multiSelMin >= 0)
                                         ? (multiSelMax - multiSelMin + 1) : 0
    property bool showSshPassword: false
    property bool sftpDrawerOpen: false
    property real sftpDrawerWidth: 292
    property bool cursorBlinkOn: true
    property string editingSessionId: ""

    function clearMultiSelection() {
        multiSelActive = false
        multiSelAnchor = -1
        multiSelEnd = -1
        selClearTick += 1
    }

    function copyMultiSelection() {
        if (!multiSelActive || multiSelMin < 0 || !logModel || !sshapp)
            return false
        var text = logModel.copyRangeText(multiSelMin, multiSelMax, true)
        var count = multiSelCount
        clearMultiSelection()
        if (text && text.length > 0) {
            sshapp.copyToClipboard(text)
            setToast("Copied " + count + (count === 1 ? " line" : " lines"), false)
            focusTerminal()
            return true
        }
        focusTerminal()
        return false
    }

    Shortcut {
        sequence: StandardKey.Find
        enabled: sshPage.visible
        onActivated: {
            searchField.forceActiveFocus()
            searchField.selectAll()
        }
    }

    Shortcut {
        sequence: StandardKey.Copy
        enabled: sshPage.visible && sshPage.multiSelActive
                 && !searchField.activeFocus && !terminalKeySink.activeFocus
        onActivated: sshPage.copyMultiSelection()
    }

    Shortcut {
        sequence: "Escape"
        enabled: sshPage.visible && sshPage.multiSelActive && !terminalKeySink.activeFocus
        onActivated: {
            sshPage.clearMultiSelection()
            focusTerminal()
        }
    }

    Settings {
        id: sshUiSettings
        category: "SshTools"
        property string lastSshHost: ""
        property string lastSshPort: "22"
        property string lastSshUser: "root"
        property string lastSshKeyPath: ""
        property string lastSshAlias: ""
        property bool lastSshRememberPwd: false
        property bool lastShowTimestamp: false
        property bool lastScrollOnSend: true
    }

    TextMetrics {
        id: monoMetrics
        font.family: AppleTheme.fontMono
        font.pixelSize: AppleTheme.logFontSize
        text: "MMMMMMMMMM"
    }

    Timer {
        id: ptyResizeTimer
        interval: 80
        repeat: false
        onTriggered: syncPtyDimensions()
    }

    function syncPtyDimensions(predictConnectedSftp) {
        if (!sshapp || !logListView || logListView.width < 120 || logListView.height < 60)
            return
        var charW = monoMetrics.advanceWidth > 0 ? (monoMetrics.advanceWidth / 10.0) : Math.max(6.5, AppleTheme.logFontSize * 0.6)
        var rowH = Math.max(AppleTheme.logFontSize + 2, monoMetrics.height)
        var tsExtra = (logModel && logModel.showTimestamp) ? (charW * 13 + 8) : 0
        var viewW = logListView.width
        if (predictConnectedSftp && !sftpDrawerOpen && sshPage.width >= 760) {
            var expectedDrawer = Math.min(Math.max(220, sftpDrawerWidth), Math.max(240, sshPage.width * 0.45))
            viewW = Math.max(120, viewW - expectedDrawer - 8)
        }
        var usableW = Math.max(120, viewW - 20 - tsExtra)
        var cols = Math.max(240, Math.min(512, Math.floor(usableW / charW)))
        var rows = Math.max(12, Math.min(120, Math.floor(logListView.height / rowH)))
        sshapp.resizeTerminal(cols, rows)
    }

    Timer {
        id: cursorBlinkTimer
        interval: 530
        repeat: true
        running: sshPage.visible && connected && terminalKeySink.activeFocus && Qt.application.state === Qt.ApplicationActive
        onTriggered: cursorBlinkOn = !cursorBlinkOn
        onRunningChanged: cursorBlinkOn = true
    }

    Timer {
        id: toastAutoHideTimer
        interval: 3500
        onTriggered: {
            if (!actionIsError)
                actionMessage = ""
        }
    }

    function setToast(msg, isErr) {
        actionMessage = msg
        actionIsError = !!isErr
        if (msg !== "" && !isErr)
            toastAutoHideTimer.restart()
        else
            toastAutoHideTimer.stop()
    }

    function focusTerminal() {
        Qt.callLater(function() {
            if (terminalKeySink)
                terminalKeySink.forceActiveFocus()
        })
    }

    function scrollToBottom(force) {
        if ((!force && !autoScrollLog) || !logListView || logListView.count <= 0) return
        programmaticScroll = true
        logListView.positionViewAtEnd()
        lastLogContentY = logListView.contentY
        programmaticScroll = false
    }

    function jumpToLatestOnSend() {
        if (!sshUiSettings.lastScrollOnSend) return
        autoScrollLog = true
        Qt.callLater(function() { scrollToBottom(true) })
    }

    function pasteClipboardToTerminal() {
        if (!sshapp || !connected) return
        var clip = sshapp.readClipboardText()
        if (clip && clip !== "") {
            clip = clip.replace(/\r\n/g, "\r").replace(/\n/g, "\r")
            sshapp.sendRawTerminalInput(clip)
            jumpToLatestOnSend()
        }
    }

    function forwardDirectTerminalKey(event) {
        if (!sshapp || !connected) return false
        var key = event.key
        var mods = event.modifiers

        // Ctrl+Shift+C: copy visible terminal output
        if ((mods & Qt.ControlModifier) && (mods & Qt.ShiftModifier) && key === Qt.Key_C) {
            if (logModel) {
                sshapp.copyToClipboard(logModel.allVisibleText(2000))
                setToast("Copied terminal output", false)
            }
            return true
        }
        // Ctrl+V or Shift+Insert: paste clipboard text into SSH PTY
        if (((mods & Qt.ControlModifier) && key === Qt.Key_V)
            || ((mods & Qt.ShiftModifier) && key === Qt.Key_Insert)) {
            pasteClipboardToTerminal()
            return true
        }
        // Ctrl+F: focus terminal search box (aligned with Serial/RTT console)
        if ((mods & Qt.ControlModifier) && !(mods & Qt.ShiftModifier) && !(mods & Qt.AltModifier) && key === Qt.Key_F) {
            searchField.forceActiveFocus()
            searchField.selectAll()
            return true
        }
        // Ctrl+C with active multi-line or single-line selection copies instead of sending SIGINT
        if ((mods & Qt.ControlModifier) && !(mods & Qt.ShiftModifier) && !(mods & Qt.AltModifier)
            && key === Qt.Key_C) {
            if (sshPage.multiSelActive) {
                sshPage.copyMultiSelection()
                return true
            }
            if (sshPage.selectedTerminalText !== "") {
                sshapp.copyToClipboard(sshPage.selectedTerminalText)
                sshPage.selectedTerminalText = ""
                sshPage.selClearTick += 1
                setToast("Copied selection", false)
                return true
            }
        }
        // Standard Ctrl+A..Z control characters (Ctrl+C, Ctrl+D, Ctrl+L, Ctrl+Z, Ctrl+R, etc.)
        if ((mods & Qt.ControlModifier) && !(mods & Qt.AltModifier) && key >= Qt.Key_A && key <= Qt.Key_Z) {
            sshapp.sendControlChar(key - Qt.Key_A + 1)
            jumpToLatestOnSend()
            return true
        }

        if (key === Qt.Key_Return || key === Qt.Key_Enter) {
            sshapp.sendRawTerminalInput("\r")
            jumpToLatestOnSend()
            return true
        }
        if (key === Qt.Key_Backspace) {
            // Let active IME composition consume Backspace if composing; otherwise send DEL to remote PTY
            if (terminalKeySink.preeditText && terminalKeySink.preeditText.length > 0)
                return false
            sshapp.sendControlChar(127)
            jumpToLatestOnSend()
            return true
        }
        if (key === Qt.Key_Tab || key === Qt.Key_Backtab) {
            sshapp.sendControlChar(9)
            jumpToLatestOnSend()
            return true
        }
        if (key === Qt.Key_Escape) {
            if (sshPage.multiSelActive) {
                sshPage.clearMultiSelection()
                return true
            }
            sshapp.sendControlChar(27)
            jumpToLatestOnSend()
            return true
        }
        if (key === Qt.Key_Up)       { sshapp.sendRawTerminalInput("\x1b[A"); jumpToLatestOnSend(); return true }
        if (key === Qt.Key_Down)     { sshapp.sendRawTerminalInput("\x1b[B"); jumpToLatestOnSend(); return true }
        if (key === Qt.Key_Right)    { sshapp.sendRawTerminalInput("\x1b[C"); jumpToLatestOnSend(); return true }
        if (key === Qt.Key_Left)     { sshapp.sendRawTerminalInput("\x1b[D"); jumpToLatestOnSend(); return true }
        if (key === Qt.Key_Home)     { sshapp.sendRawTerminalInput("\x1b[H"); jumpToLatestOnSend(); return true }
        if (key === Qt.Key_End)      { sshapp.sendRawTerminalInput("\x1b[F"); jumpToLatestOnSend(); return true }
        if (key === Qt.Key_Delete)   { sshapp.sendRawTerminalInput("\x1b[3~"); jumpToLatestOnSend(); return true }
        if (key === Qt.Key_PageUp)   { sshapp.sendRawTerminalInput("\x1b[5~"); jumpToLatestOnSend(); return true }
        if (key === Qt.Key_PageDown) { sshapp.sendRawTerminalInput("\x1b[6~"); jumpToLatestOnSend(); return true }

        // Printable text & Windows IME commits are handled cleanly by terminalKeySink.onTextEdited
        return false
    }

    function applySavedHost(session, autoConnect) {
        if (!session || !sshapp) return
        if (connected) {
            if (!autoConnect) {
                setToast("Disconnect first to switch SSH host", true)
                return
            }
            sshapp.closeSsh()
        }
        var cfg = session.config || {}
        sshHostField.text = cfg.host || ""
        sshPortField.text = String(cfg.port || 22)
        sshUserField.text = cfg.username || ""
        sshKeyField.text = cfg.keyPath || ""
        sshAliasField.text = session.customName ? (session.name || "") : ""
        sshRememberPwdCheck.checked = !!cfg.rememberPassword
        sshPasswordField.text = session.hasSavedPassword ? sshapp.revealSessionPassword(session.id) : ""

        sshUiSettings.lastSshHost = sshHostField.text
        sshUiSettings.lastSshPort = sshPortField.text
        sshUiSettings.lastSshUser = sshUserField.text
        sshUiSettings.lastSshKeyPath = sshKeyField.text
        sshUiSettings.lastSshAlias = sshAliasField.text
        sshUiSettings.lastSshRememberPwd = sshRememberPwdCheck.checked

        if (autoConnect) {
            connConfigPopup.close()
            toggleSshConnect()
        } else {
            setToast("Loaded " + (session.name || cfg.host), false)
        }
    }

    function saveCurrentHostProfile() {
        if (!sshapp) return
        var host = sshHostField.text.trim()
        if (host === "") { setToast("Enter SSH Host / IP first", true); return }
        var port = Math.max(1, Math.min(65535, Number(sshPortField.text) || 22))
        sshapp.saveSessionProfile({
            type: "SSH",
            alias: sshAliasField.text.trim(),
            pinned: true,
            config: {
                host: host,
                port: port,
                username: sshUserField.text.trim(),
                keyPath: sshKeyField.text.trim(),
                rememberPassword: sshRememberPwdCheck.checked
            }
        }, sshPasswordField.text, !sshRememberPwdCheck.checked || sshPasswordField.text !== "")
        setToast("Saved & pinned " + host, false)
    }

    function toggleSshConnect() {
        if (!sshapp) return
        if (connected) {
            sshapp.closeSsh()
            return
        }
        var host = sshHostField.text.trim()
        var port = Math.max(1, Math.min(65535, Number(sshPortField.text) || 22))
        var user = sshUserField.text.trim()
        var pwd = sshPasswordField.text
        var keyPath = sshKeyField.text.trim()
        var alias = sshAliasField.text.trim()
        var remember = sshRememberPwdCheck.checked
        if (host === "") {
            setToast("Enter SSH Host / IP", true)
            connConfigPopup.open()
            return
        }
        sshUiSettings.lastSshHost = host
        sshUiSettings.lastSshPort = String(port)
        sshUiSettings.lastSshUser = user
        sshUiSettings.lastSshKeyPath = keyPath
        sshUiSettings.lastSshAlias = alias
        sshUiSettings.lastSshRememberPwd = remember

        syncPtyDimensions(true)
        var ok = sshapp.openSsh(host, port, user, pwd, keyPath, remember, alias)
        if (!ok) {
            setToast(sshapp.lastError || "SSH open failed", true)
        } else {
            setToast("", false)
            focusTerminal()
        }
    }

    function triggerDirectExport() {
        if (!exportService || !sshapp) return
        var fmt = exportService.defaultFormat || "TXT"
        var tag = connected && sshapp.activeHostLabel !== "" ? sshapp.activeHostLabel : "ssh"
        var suggested = exportService.buildSuggestedFileName("ssh", tag, fmt)
        var target = exportService.pickSaveFile("Export SSH Log", suggested, fmt)
        if (target === "") return
        var finalFmt = exportService.detectFormatFromPath(target, fmt)
        sshapp.exportLogAsync(finalFmt, target)
    }

    function triggerCaptureStart() {
        if (!exportService || !sshapp) return
        var tag = connected && sshapp.activeHostLabel !== "" ? sshapp.activeHostLabel : "ssh"
        var suggested = exportService.buildSuggestedFileName("ssh_capture", tag, "LOG")
        var target = exportService.pickSaveFile("Stream Capture SSH To File", suggested, "LOG")
        if (target !== "") {
            sshapp.startCapture(target)
            setToast("Streaming capture to " + target, false)
        }
    }

    readonly property string compactHostSummary: {
        var aliasTxt = (sshAliasField.text || "").trim()
        if (connected && sshapp && sshapp.activeHostLabel !== "")
            return aliasTxt !== "" ? (aliasTxt + " · " + sshapp.activeHostLabel) : sshapp.activeHostLabel
        var h = (sshHostField.text || sshUiSettings.lastSshHost || "").trim()
        if (h === "") return qsTr("Configure SSH Host")
        var u = (sshUserField.text || sshUiSettings.lastSshUser || "").trim()
        var pt = (sshPortField.text || sshUiSettings.lastSshPort || "22").trim()
        var ep = (u !== "" ? (u + "@") : "") + h + ":" + pt
        return aliasTxt !== "" ? (aliasTxt + " · " + ep) : ep
    }

    Component.onCompleted: {
        if (logModel) {
            logModel.showTimestamp = sshUiSettings.lastShowTimestamp
            logModel.darkTheme = AppleTheme.dark
        }
        sshHostField.text = sshUiSettings.lastSshHost || ""
        sshPortField.text = sshUiSettings.lastSshPort || "22"
        sshUserField.text = sshUiSettings.lastSshUser || "root"
        sshKeyField.text = sshUiSettings.lastSshKeyPath || ""
        sshAliasField.text = sshUiSettings.lastSshAlias || ""
        sshRememberPwdCheck.checked = sshUiSettings.lastSshRememberPwd
        if (sshRememberPwdCheck.checked && sshapp && sshHostField.text.trim() !== "") {
            var wantHost = sshHostField.text.trim().toLowerCase()
            var wantPort = Number(sshPortField.text) || 22
            var wantUser = sshUserField.text.trim()
            var sessions = sshapp.savedSessions || []
            for (var i = 0; i < sessions.length; ++i) {
                var s = sessions[i]
                var cfg = s.config || {}
                if (s.hasSavedPassword
                    && String(cfg.host || "").trim().toLowerCase() === wantHost
                    && (Number(cfg.port) || 22) === wantPort
                    && String(cfg.username || "").trim() === wantUser) {
                    sshPasswordField.text = sshapp.revealSessionPassword(s.id) || ""
                    break
                }
            }
        }
        ptyResizeTimer.restart()
    }

    Connections {
        target: AppleTheme
        function onDarkChanged() {
            if (logModel) logModel.darkTheme = AppleTheme.dark
        }
        function onLogFontSizeChanged() {
            ptyResizeTimer.restart()
        }
    }

    Connections {
        target: sshapp ? sshapp : null
        function onExportFinished(ok, path, error) {
            setToast(ok ? ("Exported to " + path) : ("Export failed: " + error), !ok)
        }
        function onSshPromptChanged() {
            if (sshapp && sshapp.sshAwaitingPassword)
                focusTerminal()
        }
        function onConnectionStateChanged() {
            if (!sshapp) return
            if (sshapp.connectionState === "Connected") {
                if (sshPage.width >= 760)
                    sftpDrawerOpen = true
                focusTerminal()
            } else if (sshapp.connectionState === "Authenticating") {
                focusTerminal()
            } else if (sshapp.connectionState === "Idle") {
                sftpDrawerOpen = false
            }
        }
        function onSftpNotice(ok, message, localPath) {
            setToast(message, !ok)
        }
    }

    onVisibleChanged: {
        if (visible && autoScrollLog && logModel && !logModel.paused && logModel.count > 0)
            Qt.callLater(scrollToBottom)
    }

    Connections {
        target: logModel
        function onCountChanged() {
            if (sshPage.visible && autoScrollLog && logModel && !logModel.paused && logModel.count > 0)
                Qt.callLater(scrollToBottom)
        }
        function onModelReset() {
            sshPage.clearMultiSelection()
        }
        function onRowsRemoved(parent, first, last) {
            if (!sshPage.multiSelActive || first !== 0) return
            var removed = last - first + 1
            sshPage.multiSelAnchor -= removed
            sshPage.multiSelEnd -= removed
            if (sshPage.multiSelAnchor < 0 && sshPage.multiSelEnd < 0) {
                sshPage.clearMultiSelection()
            } else {
                sshPage.multiSelAnchor = Math.max(0, sshPage.multiSelAnchor)
                sshPage.multiSelEnd = Math.max(0, sshPage.multiSelEnd)
            }
        }
        function onSearchNavigated() {
            if (logModel && logModel.currentHitRow >= 0) {
                autoScrollLog = false
                programmaticScroll = true
                logListView.positionViewAtIndex(logModel.currentHitRow, ListView.Center)
                lastLogContentY = logListView.contentY
                programmaticScroll = false
            }
        }
    }

    background: Rectangle { color: AppleTheme.windowBg }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: AppleTheme.pageMargin
        spacing: AppleTheme.sectionGap

        AppleCard {
            Layout.fillWidth: true
            Layout.fillHeight: true

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: AppleTheme.cardPadding
                spacing: AppleTheme.sectionGap

                // ── Single Compact Top Bar: Host Pill + Connect + SFTP + Search + Time ──
                Flow {
                    Layout.fillWidth: true
                    spacing: 5

                    Row {
                        spacing: 5

                        AppleButton {
                            id: connConfigBtn
                            variant: (connected && connPhase === "Connected") ? "tinted" : "secondary"
                            implicitHeight: AppleTheme.controlHeight
                            font.pixelSize: 11
                            text: {
                                var prefix = "⚙ "
                                if (connected) {
                                    if (connPhase === "Connecting") prefix = "◌ Connecting · "
                                    else if (connPhase === "Authenticating") prefix = "🔑 Auth · "
                                    else prefix = "● "
                                }
                                return prefix + sshPage.compactHostSummary + " ▾"
                            }
                            ToolTip.visible: hovered && !connConfigPopup.visible
                            ToolTip.text: qsTr("Configure SSH Host & Saved Hosts")
                            onClicked: connConfigPopup.open()

                            Popup {
                                id: connConfigPopup
                                x: 0
                                y: parent.height + 6
                                width: Math.min(580, Math.max(450, sshPage.width - 28))
                                padding: 12
                                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
                                onClosed: {
                                    if (connected)
                                        focusTerminal()
                                }

                                background: Rectangle {
                                    radius: AppleTheme.radiusMd
                                    color: AppleTheme.cardBg
                                    border.width: 1
                                    border.color: AppleTheme.border
                                }

                                contentItem: ColumnLayout {
                                    spacing: 10

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: false
                                        spacing: 8

                                        Label {
                                            text: qsTr("SSH Connection")
                                            font.pixelSize: 13
                                            font.bold: true
                                            color: AppleTheme.textPrimary
                                        }
                                        AppleBadge {
                                            tone: (sshapp && sshapp.sshAvailable) ? "success" : "danger"
                                            text: (sshapp && sshapp.sshAvailable) ? "OpenSSH ✓" : "No ssh.exe"
                                            ToolTip.visible: sshPathMouse.containsMouse
                                            ToolTip.text: (sshapp && sshapp.sshAvailable)
                                                          ? sshapp.sshExecutablePath
                                                          : "Install Windows OpenSSH Client"
                                            MouseArea { id: sshPathMouse; anchors.fill: parent; hoverEnabled: true }
                                        }
                                        Item { Layout.fillWidth: true }
                                        AppleButton {
                                            variant: "ghost"
                                            pill: false
                                            implicitWidth: 24
                                            implicitHeight: 24
                                            text: "×"
                                            onClicked: connConfigPopup.close()
                                        }
                                    }

                                    Rectangle { Layout.fillWidth: true; height: 1; color: AppleTheme.hairline }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: false
                                        spacing: 8

                                        RowLayout {
                                            Layout.fillWidth: true
                                            Layout.fillHeight: false
                                            spacing: 6

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 3

                                                Label {
                                                    text: qsTr("Host / IP")
                                                    font.pixelSize: 10
                                                    color: AppleTheme.textSecondary
                                                }

                                                AppleTextField {
                                                    id: sshHostField
                                                    Layout.fillWidth: true
                                                    enabled: !connected
                                                    placeholderText: "e.g. 192.168.92.199"
                                                    onTextEdited: sshAliasField.text = ""
                                                    onAccepted: { toggleSshConnect(); connConfigPopup.close() }
                                                }
                                            }

                                            ColumnLayout {
                                                Layout.preferredWidth: 68
                                                spacing: 3

                                                Label {
                                                    text: qsTr("Port")
                                                    font.pixelSize: 10
                                                    color: AppleTheme.textSecondary
                                                }

                                                AppleTextField {
                                                    id: sshPortField
                                                    Layout.fillWidth: true
                                                    enabled: !connected
                                                    text: "22"
                                                    validator: IntValidator { bottom: 1; top: 65535 }
                                                    horizontalAlignment: Text.AlignHCenter
                                                    placeholderText: "22"
                                                }
                                            }

                                            ColumnLayout {
                                                Layout.preferredWidth: 124
                                                spacing: 3

                                                Label {
                                                    text: qsTr("Username")
                                                    font.pixelSize: 10
                                                    color: AppleTheme.textSecondary
                                                }

                                                AppleTextField {
                                                    id: sshUserField
                                                    Layout.fillWidth: true
                                                    enabled: !connected
                                                    placeholderText: "root"
                                                    onAccepted: { toggleSshConnect(); connConfigPopup.close() }
                                                }
                                            }
                                        }

                                        RowLayout {
                                            Layout.fillWidth: true
                                            Layout.fillHeight: false
                                            spacing: 6

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 3

                                                Label {
                                                    text: qsTr("Password (Optional)")
                                                    font.pixelSize: 10
                                                    color: AppleTheme.textSecondary
                                                }

                                                RowLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 4

                                                    AppleTextField {
                                                        id: sshPasswordField
                                                        Layout.fillWidth: true
                                                        enabled: !connected
                                                        echoMode: showSshPassword ? TextInput.Normal : TextInput.Password
                                                        placeholderText: qsTr("Leave blank to type in terminal")
                                                        onAccepted: { toggleSshConnect(); connConfigPopup.close() }
                                                    }
                                                    AppleButton {
                                                        variant: "ghost"
                                                        pill: false
                                                        Layout.preferredWidth: 42
                                                        implicitHeight: AppleTheme.controlHeight
                                                        text: showSshPassword ? qsTr("Hide") : qsTr("Show")
                                                        font.pixelSize: 10
                                                        onClicked: showSshPassword = !showSshPassword
                                                    }
                                                    AppleCheckBox {
                                                        id: sshRememberPwdCheck
                                                        enabled: !connected
                                                        text: qsTr("Remember")
                                                        ToolTip.visible: hovered
                                                        ToolTip.text: qsTr("Encrypted with Windows DPAPI for your current user")
                                                    }
                                                }
                                            }

                                            ColumnLayout {
                                                Layout.preferredWidth: 124
                                                spacing: 3

                                                Label {
                                                    text: qsTr("Alias (Optional)")
                                                    font.pixelSize: 10
                                                    color: AppleTheme.textSecondary
                                                }

                                                AppleTextField {
                                                    id: sshAliasField
                                                    Layout.fillWidth: true
                                                    enabled: !connected
                                                    placeholderText: "e.g. Dev Board #1"
                                                }
                                            }
                                        }

                                        RowLayout {
                                            Layout.fillWidth: true
                                            Layout.fillHeight: false
                                            spacing: 6

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 3

                                                Label {
                                                    text: qsTr("Private Key (Optional)")
                                                    font.pixelSize: 10
                                                    color: AppleTheme.textSecondary
                                                }

                                                AppleTextField {
                                                    id: sshKeyField
                                                    Layout.fillWidth: true
                                                    enabled: !connected
                                                    placeholderText: "e.g. ~/.ssh/id_ed25519"
                                                }
                                            }

                                            AppleButton {
                                                Layout.alignment: Qt.AlignBottom
                                                variant: "secondary"
                                                Layout.preferredWidth: 68
                                                enabled: !connected
                                                text: qsTr("Key…")
                                                onClicked: {
                                                    if (!sshapp) return
                                                    var k = sshapp.pickSshKeyFile()
                                                    if (k !== "") sshKeyField.text = k
                                                }
                                            }
                                        }
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: false
                                        spacing: 6

                                        Label {
                                            Layout.fillWidth: true
                                            text: connected
                                                  ? qsTr("Connected — disconnect first to change host")
                                                  : qsTr("Auto-saved to Recent SSH Hosts upon connect")
                                            font.pixelSize: 11
                                            color: AppleTheme.textTertiary
                                            elide: Text.ElideRight
                                        }
                                        AppleButton {
                                            visible: !connected
                                            variant: "secondary"
                                            Layout.preferredWidth: 72
                                            text: qsTr("★ Save")
                                            onClicked: saveCurrentHostProfile()
                                        }
                                        AppleButton {
                                            variant: connected ? "danger" : "primary"
                                            Layout.preferredWidth: 96
                                            text: connected ? (connPhase === "Connecting" ? qsTr("Cancel") : qsTr("Disconnect")) : qsTr("Connect")
                                            onClicked: {
                                                var wasConn = connected
                                                toggleSshConnect()
                                                if (wasConn || sshHostField.text.trim() !== "")
                                                    connConfigPopup.close()
                                            }
                                        }
                                    }

                                    Rectangle { Layout.fillWidth: true; height: 1; color: AppleTheme.hairline }

                                    // ── Saved & Recent SSH Hosts ────────────────────────────────
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: false
                                        spacing: 6

                                        RowLayout {
                                            Layout.fillWidth: true
                                            Layout.fillHeight: false
                                            spacing: 6
                                            Label {
                                                text: qsTr("Saved & Recent SSH Hosts") + " (" + (sshapp ? sshapp.savedSessions.length : 0) + ")"
                                                font.pixelSize: 11
                                                font.bold: true
                                                color: AppleTheme.textSecondary
                                            }
                                            Item { Layout.fillWidth: true }
                                            Label {
                                                text: qsTr("Click ✎ to add alias / note")
                                                font.pixelSize: 10
                                                color: AppleTheme.textTertiary
                                            }
                                        }

                                        // Inline Alias & Note Editor for any saved SSH host
                                        Rectangle {
                                            visible: editingSessionId !== ""
                                            Layout.fillWidth: true
                                            Layout.fillHeight: false
                                            Layout.preferredHeight: 36
                                            Layout.maximumHeight: 36
                                            radius: AppleTheme.radiusSm
                                            color: AppleTheme.accentTint
                                            border.width: 1
                                            border.color: AppleTheme.accent

                                            RowLayout {
                                                anchors.fill: parent
                                                anchors.leftMargin: 6
                                                anchors.rightMargin: 6
                                                spacing: 5

                                                AppleTextField {
                                                    id: editHostNameField
                                                    Layout.preferredWidth: 148
                                                    implicitHeight: 26
                                                    font.pixelSize: 11
                                                    placeholderText: "Alias (e.g. RK3588 主板)"
                                                    onAccepted: {
                                                        if (sshapp && editingSessionId !== "")
                                                            sshapp.updateSessionMeta(editingSessionId, editHostNameField.text, editHostNoteField.text)
                                                        editingSessionId = ""
                                                    }
                                                    Keys.onEscapePressed: editingSessionId = ""
                                                }
                                                AppleTextField {
                                                    id: editHostNoteField
                                                    Layout.fillWidth: true
                                                    implicitHeight: 26
                                                    font.pixelSize: 11
                                                    placeholderText: "Note / Tag (e.g. 测试台A · 编译机)"
                                                    onAccepted: {
                                                        if (sshapp && editingSessionId !== "")
                                                            sshapp.updateSessionMeta(editingSessionId, editHostNameField.text, editHostNoteField.text)
                                                        editingSessionId = ""
                                                    }
                                                    Keys.onEscapePressed: editingSessionId = ""
                                                }
                                                AppleButton {
                                                    variant: "primary"
                                                    Layout.preferredWidth: 50
                                                    implicitHeight: 26
                                                    font.pixelSize: 10
                                                    text: "Save"
                                                    onClicked: {
                                                        if (sshapp && editingSessionId !== "")
                                                            sshapp.updateSessionMeta(editingSessionId, editHostNameField.text, editHostNoteField.text)
                                                        editingSessionId = ""
                                                    }
                                                }
                                                AppleButton {
                                                    variant: "ghost"
                                                    pill: false
                                                    Layout.preferredWidth: 22
                                                    implicitHeight: 26
                                                    text: "×"
                                                    onClicked: editingSessionId = ""
                                                }
                                            }
                                        }

                                        Rectangle {
                                            Layout.fillWidth: true
                                            Layout.preferredHeight: (!sshapp || sshapp.savedSessions.length === 0)
                                                                    ? 40
                                                                    : Math.min(220, sshapp.savedSessions.length * 42 + 6)
                                            radius: AppleTheme.radiusSm
                                            color: AppleTheme.surfaceSubtle
                                            border.width: 1
                                            border.color: AppleTheme.hairline

                                            Label {
                                                anchors.centerIn: parent
                                                visible: !sshapp || sshapp.savedSessions.length === 0
                                                text: qsTr("No saved SSH hosts yet — enter a host above and click Connect.")
                                                font.pixelSize: 11
                                                color: AppleTheme.textTertiary
                                            }

                                            ListView {
                                                id: savedHostsList
                                                anchors.fill: parent
                                                anchors.margins: 3
                                                visible: !!sshapp && sshapp.savedSessions.length > 0
                                                clip: true
                                                model: sshapp ? sshapp.savedSessions : []
                                                spacing: 2
                                                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                                                delegate: Rectangle {
                                                    readonly property var sess: modelData
                                                    width: savedHostsList.width - 4
                                                    height: 38
                                                    radius: 6
                                                    color: editingSessionId === sess.id
                                                           ? AppleTheme.accentTint
                                                           : (hostRowMouse.containsMouse ? AppleTheme.surfaceHover : "transparent")

                                                    MouseArea {
                                                        id: hostRowMouse
                                                        anchors.fill: parent
                                                        hoverEnabled: true
                                                        cursorShape: Qt.PointingHandCursor
                                                        onClicked: applySavedHost(sess, false)
                                                        onDoubleClicked: applySavedHost(sess, true)
                                                    }

                                                    RowLayout {
                                                        anchors.fill: parent
                                                        anchors.leftMargin: 8
                                                        anchors.rightMargin: 6
                                                        spacing: 6

                                                        Rectangle {
                                                            Layout.preferredWidth: 34
                                                            Layout.preferredHeight: 18
                                                            radius: 4
                                                            color: AppleTheme.purpleTint
                                                            Label {
                                                                anchors.centerIn: parent
                                                                text: "SSH"
                                                                font.family: AppleTheme.fontMono
                                                                font.pixelSize: 9
                                                                font.bold: true
                                                                color: AppleTheme.purple
                                                            }
                                                        }

                                                        ColumnLayout {
                                                            Layout.fillWidth: true
                                                            spacing: 1
                                                            RowLayout {
                                                                Layout.fillWidth: true
                                                                spacing: 5
                                                                Label {
                                                                    text: sess.name || sess.id
                                                                    font.pixelSize: 12
                                                                    font.weight: Font.DemiBold
                                                                    color: AppleTheme.textPrimary
                                                                    elide: Text.ElideRight
                                                                    Layout.maximumWidth: 210
                                                                }
                                                                Rectangle {
                                                                    visible: !!sess.note && sess.note !== ""
                                                                    implicitWidth: Math.min(130, noteLbl.implicitWidth + 10)
                                                                    implicitHeight: 16
                                                                    radius: 8
                                                                    color: AppleTheme.accentTint
                                                                    Label {
                                                                        id: noteLbl
                                                                        anchors.centerIn: parent
                                                                        width: Math.min(implicitWidth, 120)
                                                                        text: sess.note || ""
                                                                        font.pixelSize: 9
                                                                        font.bold: true
                                                                        color: AppleTheme.accent
                                                                        elide: Text.ElideRight
                                                                    }
                                                                }
                                                                Item { Layout.fillWidth: true }
                                                            }
                                                            Label {
                                                                Layout.fillWidth: true
                                                                text: sess.subtitle || ""
                                                                font.family: AppleTheme.fontMono
                                                                font.pixelSize: 10
                                                                color: AppleTheme.textTertiary
                                                                elide: Text.ElideRight
                                                            }
                                                        }

                                                        AppleButton {
                                                            variant: "ghost"
                                                            pill: false
                                                            Layout.preferredWidth: 24
                                                            implicitHeight: 24
                                                            text: "✎"
                                                            font.pixelSize: 11
                                                            ToolTip.visible: hovered
                                                            ToolTip.text: "Edit alias & note"
                                                            onClicked: {
                                                                editingSessionId = sess.id
                                                                editHostNameField.text = sess.customName ? (sess.name || "") : ""
                                                                editHostNoteField.text = sess.note || ""
                                                                editHostNameField.forceActiveFocus()
                                                            }
                                                        }

                                                        AppleButton {
                                                            variant: "ghost"
                                                            pill: false
                                                            Layout.preferredWidth: 24
                                                            implicitHeight: 24
                                                            text: sess.pinned ? "★" : "☆"
                                                            font.pixelSize: 12
                                                            ToolTip.visible: hovered
                                                            ToolTip.text: sess.pinned ? "Unpin" : "Pin to top"
                                                            onClicked: if (sshapp) sshapp.togglePinSession(sess.id)
                                                        }

                                                        AppleButton {
                                                            variant: "tinted"
                                                            Layout.preferredWidth: 64
                                                            implicitHeight: 24
                                                            font.pixelSize: 10
                                                            text: qsTr("Connect")
                                                            onClicked: applySavedHost(sess, true)
                                                        }

                                                        AppleButton {
                                                            variant: "ghost"
                                                            pill: false
                                                            Layout.preferredWidth: 22
                                                            implicitHeight: 24
                                                            text: "×"
                                                            ToolTip.visible: hovered
                                                            ToolTip.text: "Remove"
                                                            onClicked: {
                                                                if (editingSessionId === sess.id) editingSessionId = ""
                                                                if (sshapp) sshapp.deleteSession(sess.id)
                                                            }
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        AppleButton {
                            variant: connected ? "danger" : "primary"
                            implicitHeight: AppleTheme.controlHeight
                            implicitWidth: connected ? 82 : 74
                            font.pixelSize: 11
                            text: connected ? (connPhase === "Connecting" ? qsTr("Cancel") : qsTr("Disconnect")) : qsTr("Connect")
                            onClicked: toggleSshConnect()
                        }

                        AppleButton {
                            variant: sftpDrawerOpen ? "tinted" : "secondary"
                            implicitHeight: AppleTheme.controlHeight
                            font.pixelSize: 11
                            text: (sshapp && sshapp.sftpConnected ? "● " : "") + "SFTP"
                            ToolTip.visible: hovered
                            ToolTip.text: sftpDrawerOpen
                                          ? qsTr("Hide SFTP file browser")
                                          : qsTr("Show SFTP file browser (drag & drop upload / download)")
                            onClicked: {
                                sftpDrawerOpen = !sftpDrawerOpen
                                if (sftpDrawerOpen && sshapp && connPhase === "Connected" && !sshapp.sftpConnected && !sshapp.sftpBusy)
                                    sshapp.sftpReconnect()
                            }
                        }

                        Rectangle {
                            width: 1; height: 18
                            anchors.verticalCenter: parent.verticalCenter
                            color: AppleTheme.hairline
                        }
                    }

                    // Search & Timestamp
                    Row {
                        spacing: 5
                        height: AppleTheme.controlHeight

                        Rectangle {
                            width: 196
                            height: AppleTheme.controlHeight
                            radius: AppleTheme.radiusSm
                            color: searchField.activeFocus ? AppleTheme.inputFocusBg : AppleTheme.inputBg
                            border.width: searchField.activeFocus ? 2 : 1
                            border.color: searchField.activeFocus ? AppleTheme.accent : AppleTheme.hairline

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                anchors.rightMargin: 6
                                spacing: 4

                                TextField {
                                    id: searchField
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0
                                    verticalAlignment: TextInput.AlignVCenter
                                    placeholderText: qsTr("Search terminal...")
                                    placeholderTextColor: AppleTheme.textTertiary
                                    color: AppleTheme.textPrimary
                                    font.family: AppleTheme.fontSans
                                    font.pixelSize: 12
                                    selectByMouse: true
                                    background: null
                                    ContextMenu.menu: AppleTextContextMenu { editor: searchField }
                                    onTextChanged: if (logModel) logModel.searchKeyword = text
                                    Keys.onPressed: function(event) {
                                        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                                            if (logModel) {
                                                if (event.modifiers & Qt.ShiftModifier) logModel.prevSearchHit()
                                                else logModel.nextSearchHit()
                                            }
                                            event.accepted = true
                                        } else if (event.key === Qt.Key_Escape) {
                                            text = ""
                                            focusTerminal()
                                            event.accepted = true
                                        }
                                    }
                                }

                                Item {
                                    visible: searchField.text !== ""
                                    Layout.preferredWidth: 16
                                    Layout.preferredHeight: 16
                                    Layout.alignment: Qt.AlignVCenter
                                    Label {
                                        anchors.centerIn: parent
                                        text: "×"
                                        font.pixelSize: 13
                                        color: clearSearchMouse.containsMouse ? AppleTheme.textPrimary : AppleTheme.textTertiary
                                    }
                                    MouseArea {
                                        id: clearSearchMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: { searchField.text = ""; focusTerminal() }
                                    }
                                }
                            }
                        }

                        Row {
                            visible: searchField.text.length > 0
                            spacing: 4
                            height: AppleTheme.controlHeight

                            Label {
                                height: AppleTheme.controlHeight
                                verticalAlignment: Text.AlignVCenter
                                text: (logModel && logModel.searchHitCount > 0)
                                      ? ((logModel.searchCurrentIndex + 1) + "/" + logModel.searchHitCount)
                                      : "0/0"
                                font.family: AppleTheme.fontMono
                                font.pixelSize: 11
                                color: (logModel && logModel.searchHitCount > 0) ? AppleTheme.textSecondary : AppleTheme.danger
                            }
                            AppleButton {
                                variant: "ghost"; pill: false; implicitWidth: 24; text: "▲"
                                enabled: logModel && logModel.searchHitCount > 0
                                onClicked: logModel.prevSearchHit()
                            }
                            AppleButton {
                                variant: "ghost"; pill: false; implicitWidth: 24; text: "▼"
                                enabled: logModel && logModel.searchHitCount > 0
                                onClicked: logModel.nextSearchHit()
                            }
                            AppleButton {
                                variant: "secondary"; pill: false; implicitWidth: 30; text: "Aa"
                                active: logModel && logModel.searchCaseSensitive
                                ToolTip.visible: hovered
                                ToolTip.text: "Match Case"
                                onClicked: if (logModel) logModel.searchCaseSensitive = !logModel.searchCaseSensitive
                            }
                            AppleButton {
                                variant: "secondary"; pill: false; implicitWidth: 44; text: "Word"
                                active: logModel && logModel.searchWholeWord
                                ToolTip.visible: hovered
                                ToolTip.text: "Match Whole Word"
                                onClicked: if (logModel) logModel.searchWholeWord = !logModel.searchWholeWord
                            }
                        }

                        AppleCheckBox {
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Time")
                            checked: logModel ? logModel.showTimestamp : false
                            onToggled: {
                                if (logModel) {
                                    logModel.showTimestamp = checked
                                    sshUiSettings.lastShowTimestamp = checked
                                }
                                ptyResizeTimer.restart()
                                focusTerminal()
                            }
                        }

                        AppleCheckBox {
                            id: sshScrollOnSendCheck
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("TX → Latest")
                            checked: sshUiSettings.lastScrollOnSend
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Automatically jump to the latest terminal output when sending input")
                            onToggled: {
                                sshUiSettings.lastScrollOnSend = checked
                                focusTerminal()
                            }
                        }

                        Rectangle {
                            width: 1; height: 16
                            anchors.verticalCenter: parent.verticalCenter
                            color: AppleTheme.hairline
                        }

                        AppleButton {
                            variant: "secondary"
                            implicitHeight: AppleTheme.controlHeight
                            font.pixelSize: 11
                            text: qsTr("Clear")
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Clear terminal scrollback")
                            onClicked: {
                                if (sshapp) sshapp.clearLog()
                                autoScrollLog = true
                                focusTerminal()
                            }
                        }

                        AppleButton {
                            id: saveMenuBtn
                            variant: (sshapp && sshapp.capturing) ? "danger" : "secondary"
                            implicitHeight: AppleTheme.controlHeight
                            font.pixelSize: 11
                            text: (sshapp && sshapp.capturing)
                                  ? qsTr("● Stop")
                                  : ((sshapp && sshapp.exporting)
                                     ? qsTr("Exporting...")
                                     : ((sshapp && sshapp.autoSaveFilePath !== "") ? qsTr("Log ● ▾") : qsTr("Log ▾")))
                            enabled: !sshapp || !sshapp.exporting
                            ToolTip.visible: hovered && !savePopup.visible
                            ToolTip.text: qsTr("Session log auto-save, copy & export")
                            onClicked: {
                                if (sshapp && sshapp.capturing) {
                                    sshapp.stopCapture()
                                    setToast("Capture stopped", false)
                                } else {
                                    savePopup.open()
                                }
                            }

                            Popup {
                                id: savePopup
                                x: parent.width - width
                                y: parent.height + 6
                                width: 256
                                padding: 6
                                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
                                onClosed: if (connected) focusTerminal()
                                background: Rectangle {
                                    radius: AppleTheme.radiusMd
                                    color: AppleTheme.cardBg
                                    border.width: 1
                                    border.color: AppleTheme.border
                                }
                                contentItem: ColumnLayout {
                                    spacing: 4

                                    Rectangle {
                                        Layout.fillWidth: true; height: 32; radius: 6
                                        color: autoSaveItemMouse.containsMouse ? AppleTheme.surfaceHover : "transparent"
                                        RowLayout {
                                            anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10
                                            Label { text: qsTr("Auto-Save Logs"); font.pixelSize: 12; font.bold: true; color: AppleTheme.textPrimary; Layout.fillWidth: true }
                                            Rectangle {
                                                implicitWidth: 34; implicitHeight: 18; radius: 9
                                                color: (sshapp && sshapp.autoSaveEnabled) ? AppleTheme.successTint : AppleTheme.surfaceSubtle
                                                border.width: 1
                                                border.color: (sshapp && sshapp.autoSaveEnabled) ? AppleTheme.success : AppleTheme.hairline
                                                Label {
                                                    anchors.centerIn: parent
                                                    text: (sshapp && sshapp.autoSaveEnabled) ? "ON" : "OFF"
                                                    font.family: AppleTheme.fontMono; font.pixelSize: 9; font.bold: true
                                                    color: (sshapp && sshapp.autoSaveEnabled) ? AppleTheme.success : AppleTheme.textTertiary
                                                }
                                            }
                                        }
                                        MouseArea {
                                            id: autoSaveItemMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                            onClicked: if (sshapp) sshapp.autoSaveEnabled = !sshapp.autoSaveEnabled
                                        }
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Layout.leftMargin: 10
                                        Layout.rightMargin: 10
                                        spacing: 2

                                        Label {
                                            visible: sshapp && sshapp.autoSaveFilePath !== ""
                                            Layout.fillWidth: true
                                            text: {
                                                var p = sshapp ? sshapp.autoSaveFilePath : ""
                                                var idx = Math.max(p.lastIndexOf("\\"), p.lastIndexOf("/"))
                                                return qsTr("File: ") + (idx >= 0 ? p.substring(idx + 1) : p)
                                            }
                                            font.family: AppleTheme.fontMono
                                            font.pixelSize: 10
                                            color: AppleTheme.textSecondary
                                            elide: Text.ElideMiddle
                                            ToolTip.visible: sshFileHover.hovered && sshapp && sshapp.autoSaveFilePath !== ""
                                            ToolTip.text: sshapp ? sshapp.autoSaveFilePath : ""
                                            HoverHandler { id: sshFileHover }
                                        }

                                        Label {
                                            Layout.fillWidth: true
                                            text: qsTr("Folder: ") + (sshapp ? sshapp.autoSaveDir : "")
                                            font.family: AppleTheme.fontMono
                                            font.pixelSize: 10
                                            color: AppleTheme.textTertiary
                                            elide: Text.ElideMiddle
                                        }
                                    }

                                    Rectangle {
                                        Layout.fillWidth: true; height: 30; radius: 6
                                        color: copyAllMouse.containsMouse ? AppleTheme.surfaceHover : "transparent"
                                        Label { anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10; text: qsTr("Copy All Output"); font.pixelSize: 12; color: AppleTheme.textPrimary }
                                        MouseArea {
                                            id: copyAllMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                savePopup.close()
                                                if (logModel && sshapp) {
                                                    sshapp.copyToClipboard(logModel.allVisibleText(2000))
                                                    setToast("Copied terminal output", false)
                                                }
                                            }
                                        }
                                    }
                                    Rectangle {
                                        Layout.fillWidth: true; height: 30; radius: 6
                                        color: openDirMouse.containsMouse ? AppleTheme.surfaceHover : "transparent"
                                        Label { anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10; text: qsTr("Open Log Folder…"); font.pixelSize: 12; color: AppleTheme.textPrimary }
                                        MouseArea { id: openDirMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { savePopup.close(); if (sshapp) sshapp.openAutoSaveFolder() } }
                                    }
                                    Rectangle {
                                        Layout.fillWidth: true; height: 30; radius: 6
                                        color: chgDirMouse.containsMouse ? AppleTheme.surfaceHover : "transparent"
                                        Label { anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10; text: qsTr("Change Log Folder…"); font.pixelSize: 12; color: AppleTheme.textPrimary }
                                        MouseArea { id: chgDirMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { savePopup.close(); if (sshapp) sshapp.pickAutoSaveDir() } }
                                    }
                                    Rectangle { Layout.fillWidth: true; height: 1; color: AppleTheme.hairline }
                                    Rectangle {
                                        Layout.fillWidth: true; height: 30; radius: 6
                                        color: expMouse.containsMouse ? AppleTheme.surfaceHover : "transparent"
                                        Label { anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10; text: qsTr("Export Snapshot…"); font.pixelSize: 12; color: AppleTheme.textPrimary }
                                        MouseArea { id: expMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { savePopup.close(); triggerDirectExport() } }
                                    }
                                    Rectangle {
                                        Layout.fillWidth: true; height: 30; radius: 6
                                        color: capMouse.containsMouse ? AppleTheme.surfaceHover : "transparent"
                                        Label { anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10; text: qsTr("Stream Capture to File…"); font.pixelSize: 12; color: AppleTheme.textPrimary }
                                        MouseArea { id: capMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { savePopup.close(); triggerCaptureStart() } }
                                    }
                                }
                            }
                        }
                    }
                }

                // ── Main Workspace: Collapsible SFTP File Browser + True Direct-Input SSH Terminal ──
                RowLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 0

                    // Lazy-loaded SFTP drawer: avoids instantiating 780 lines of SFTP QML until opened
                    Loader {
                        id: sftpDrawer
                        active: sftpDrawerOpen
                        visible: active
                        Layout.preferredWidth: Math.min(Math.max(220, sftpDrawerWidth), Math.max(240, sshPage.width * 0.45))
                        Layout.fillHeight: true
                        sourceComponent: Component {
                            SftpBrowserPane {
                                serialApp: typeof sshapp !== "undefined" ? sshapp : null
                                onCloseRequested: {
                                    sftpDrawerOpen = false
                                    focusTerminal()
                                }
                            }
                        }
                    }

                    Item {
                        visible: sftpDrawer.visible
                        Layout.preferredWidth: 8
                        Layout.fillHeight: true
                        Rectangle {
                            anchors.centerIn: parent
                            width: 2
                            height: 36
                            radius: 1
                            color: sftpSplitMouse.containsMouse || sftpSplitMouse.pressed ? AppleTheme.accent : AppleTheme.hairline
                        }
                        MouseArea {
                            id: sftpSplitMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.SplitHCursor
                            property real startX: 0
                            property real startW: 292
                            onPressed: function(mouse) {
                                startX = mapToItem(sshPage, mouse.x, 0).x
                                startW = sftpDrawer.width
                            }
                            onPositionChanged: function(mouse) {
                                if (!pressed) return
                                var curX = mapToItem(sshPage, mouse.x, 0).x
                                sftpDrawerWidth = Math.max(220, Math.min(480, startW + (curX - startX)))
                            }
                        }
                    }

                    // True Direct-Input Terminal Canvas (NO bottom input box — click anywhere & type!)
                    Rectangle {
                        id: consoleViewport
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        radius: AppleTheme.radiusMd
                        color: AppleTheme.logBg
                        border.width: (terminalKeySink.activeFocus && connected) || consoleUploadDrop.containsDrag ? 1 : 0
                        border.color: consoleUploadDrop.containsDrag
                                      ? AppleTheme.accent
                                      : (sshWaitingPwd ? AppleTheme.warning : AppleTheme.purple)

                        // Dedicated invisible TextInput reliably captures all keyboard + Windows IME input
                        TextInput {
                            id: terminalKeySink
                            objectName: "sshTerminalKeySink"
                            x: 0; y: 0
                            width: 1; height: 1
                            opacity: 0
                            focus: true
                            activeFocusOnTab: true
                            inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                            onTextEdited: {
                                if (text.length > 0 && connected && sshapp) {
                                    sshapp.sendRawTerminalInput(text)
                                    jumpToLatestOnSend()
                                }
                                text = ""
                            }
                            Keys.onPressed: function(event) {
                                if (forwardDirectTerminalKey(event))
                                    event.accepted = true
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            cursorShape: connected ? Qt.IBeamCursor : Qt.ArrowCursor
                            onPressed: function(mouse) {
                                terminalKeySink.forceActiveFocus()
                                if (mouse.button === Qt.RightButton && connected)
                                    pasteClipboardToTerminal()
                            }
                        }

                        ListView {
                            id: logListView
                            readonly property bool atBottom: contentHeight <= height + 4
                                                             || ((contentY - originY) + height >= contentHeight - 16)
                            anchors.fill: parent
                            anchors.margins: 6
                            clip: true
                            interactive: false
                            cacheBuffer: 160
                            model: logModel
                            spacing: 0
                            boundsBehavior: Flickable.StopAtBounds
                            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                            onWidthChanged: ptyResizeTimer.restart()
                            onHeightChanged: ptyResizeTimer.restart()

                            // Deterministic wheel scrolling (both up & down) with immediate auto-scroll unlock
                            WheelHandler {
                                target: null
                                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                                onWheel: function(event) {
                                    var dy = (event.pixelDelta && event.pixelDelta.y !== 0)
                                             ? event.pixelDelta.y
                                             : (event.angleDelta.y * 0.55)
                                    if (dy === 0) return
                                    var minY = logListView.originY
                                    var maxY = minY + Math.max(0, logListView.contentHeight - logListView.height)
                                    var nextY = Math.max(minY, Math.min(maxY, logListView.contentY - dy))
                                    if (dy > 0) {
                                        autoScrollLog = false
                                    } else if (nextY >= maxY - 4) {
                                        autoScrollLog = true
                                    }
                                    programmaticScroll = true
                                    logListView.contentY = nextY
                                    lastLogContentY = nextY
                                    programmaticScroll = false
                                    event.accepted = true
                                }
                            }

                            onContentYChanged: {
                                if (programmaticScroll) {
                                    lastLogContentY = contentY
                                    return
                                }
                                if (contentHeight > height + 4) {
                                    if (contentY < lastLogContentY - 1 && !atBottom)
                                        autoScrollLog = false
                                    else if (atBottom && contentY > lastLogContentY + 1)
                                        autoScrollLog = true
                                }
                                lastLogContentY = contentY
                            }

                            delegate: Rectangle {
                                readonly property bool isActiveTerminalRow: (index === logListView.count - 1)
                                                                           && model.tag === "RX"
                                                                           && connected
                                                                           && terminalKeySink.activeFocus
                                readonly property bool isMultiSelected: sshPage.multiSelActive
                                                                        && index >= sshPage.multiSelMin
                                                                        && index <= sshPage.multiSelMax
                                width: logListView.width - 4
                                height: Math.max(AppleTheme.logFontSize + 2, lineRow.implicitHeight)
                                radius: 2
                                color: isMultiSelected
                                       ? AppleTheme.logSelectionBg
                                       : (model.isCurrentHit
                                          ? AppleTheme.searchCurrentBg
                                          : (model.isSearchHit
                                             ? AppleTheme.searchHitBg
                                             : (rMouse.containsMouse ? AppleTheme.surfaceHover : "transparent")))

                                Rectangle {
                                    visible: isMultiSelected
                                    anchors.left: parent.left
                                    anchors.top: parent.top
                                    anchors.bottom: parent.bottom
                                    width: 2
                                    color: AppleTheme.accent
                                }

                                MouseArea {
                                    id: rMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                                    cursorShape: connected ? Qt.IBeamCursor : Qt.ArrowCursor
                                    onPressed: function(mouse) {
                                        if (mouse.button === Qt.RightButton) {
                                            if (sshPage.multiSelActive) {
                                                sshPage.copyMultiSelection()
                                                return
                                            }
                                            if (sshPage.selectedTerminalText !== "" && sshapp) {
                                                sshapp.copyToClipboard(sshPage.selectedTerminalText)
                                                sshPage.selectedTerminalText = ""
                                                sshPage.selClearTick += 1
                                                setToast("Copied selection", false)
                                            } else if (connected) {
                                                pasteClipboardToTerminal()
                                            }
                                            terminalKeySink.forceActiveFocus()
                                            return
                                        }
                                        sshPage.selectedTerminalText = ""
                                        terminalKeySink.forceActiveFocus()
                                    }
                                    onDoubleClicked: {
                                        if (sshapp) {
                                            sshPage.clearMultiSelection()
                                            sshapp.copyToClipboard(model.displayText || model.formattedLine)
                                            setToast("Copied line", false)
                                        }
                                    }
                                }

                                RowLayout {
                                    id: lineRow
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    anchors.leftMargin: 4
                                    anchors.rightMargin: 4
                                    spacing: 5

                                    Label {
                                        visible: logModel && logModel.showTimestamp
                                        text: model.timestamp
                                        font.family: AppleTheme.fontMono
                                        font.pixelSize: Math.max(10, AppleTheme.logFontSize - 1)
                                        color: AppleTheme.textTertiary
                                        Layout.alignment: Qt.AlignTop
                                    }

                                    Rectangle {
                                        visible: model.tag === "ERR" || model.tag === "INFO"
                                        implicitWidth: 30
                                        implicitHeight: 13
                                        radius: 3
                                        Layout.alignment: Qt.AlignTop
                                        Layout.topMargin: 1
                                        color: model.tag === "ERR" ? AppleTheme.dangerTint : AppleTheme.purpleTint
                                        Text {
                                            anchors.centerIn: parent
                                            text: model.tag
                                            font.family: AppleTheme.fontMono
                                            font.pixelSize: 9
                                            font.bold: true
                                            color: model.tag === "ERR" ? AppleTheme.danger : AppleTheme.purple
                                        }
                                    }

                                    TextEdit {
                                        id: rowText
                                        Layout.fillWidth: true
                                        readOnly: true
                                        selectByMouse: true
                                        persistentSelection: true
                                        padding: 0
                                        selectedTextColor: sshPage.multiSelActive ? color : AppleTheme.textPrimary
                                        selectionColor: sshPage.multiSelActive ? "transparent" : AppleTheme.logSelectionBg
                                        readonly property string rowStyled: model.styledText
                                        readonly property bool useRich: model.isSearchHit && rowStyled !== ""
                                        readonly property bool useStyled: !useRich && rowStyled !== ""
                                        text: (useRich || useStyled) ? rowStyled : model.displayText
                                        textFormat: (useRich || useStyled) ? TextEdit.RichText : TextEdit.PlainText
                                        font.family: AppleTheme.fontMono
                                        font.pixelSize: AppleTheme.logFontSize
                                        color: model.tag === "ERR"
                                               ? AppleTheme.danger
                                               : (model.tag === "INFO" ? AppleTheme.textSecondary : AppleTheme.textPrimary)
                                        wrapMode: TextEdit.WrapAnywhere

                                        // Lightweight GPU rectangle cursor overlay (zero HTML re-parse / QTextDocument relayout on blink!)
                                        Rectangle {
                                            readonly property rect endRect: isActiveTerminalRow
                                                                            ? rowText.positionToRectangle(rowText.length)
                                                                            : Qt.rect(0, 0, 0, 0)
                                            visible: isActiveTerminalRow && cursorBlinkOn
                                            x: endRect.x
                                            y: endRect.y + 1
                                            width: Math.max(7, Math.round(AppleTheme.logFontSize * 0.56))
                                            height: Math.max(AppleTheme.logFontSize, endRect.height - 2)
                                            radius: 1
                                            color: "#BF5AF2"
                                        }

                                        readonly property int clearTick: sshPage.selClearTick
                                        onClearTickChanged: if (selectedText.length > 0) deselect()

                                        onSelectedTextChanged: {
                                            if (sshPage.multiSelActive) {
                                                if (selectedText.length > 0) deselect()
                                                return
                                            }
                                            if (selectedText && selectedText.length > 0)
                                                sshPage.selectedTerminalText = selectedText
                                        }

                                        Keys.onPressed: function(event) {
                                            if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_C) {
                                                if (sshPage.multiSelActive) {
                                                    sshPage.copyMultiSelection()
                                                    event.accepted = true
                                                    return
                                                }
                                                var sel = rowText.selectedText || sshPage.selectedTerminalText
                                                if (sel && sel.length > 0 && sshapp) {
                                                    sshapp.copyToClipboard(sel)
                                                    rowText.deselect()
                                                    sshPage.selectedTerminalText = ""
                                                    setToast("Copied selection", false)
                                                    terminalKeySink.forceActiveFocus()
                                                    event.accepted = true
                                                    return
                                                }
                                            }
                                            if (event.key === Qt.Key_Escape && sshPage.multiSelActive) {
                                                sshPage.clearMultiSelection()
                                                terminalKeySink.forceActiveFocus()
                                                event.accepted = true
                                                return
                                            }
                                            if (connected) {
                                                terminalKeySink.forceActiveFocus()
                                                if (forwardDirectTerminalKey(event))
                                                    event.accepted = true
                                            }
                                        }

                                        TapHandler {
                                            acceptedButtons: Qt.LeftButton
                                            onTapped: {
                                                if (rowText.selectedText.length === 0 && !sshPage.multiSelActive) {
                                                    sshPage.selectedTerminalText = ""
                                                    terminalKeySink.forceActiveFocus()
                                                }
                                            }
                                            onDoubleTapped: {
                                                if (sshapp) {
                                                    sshPage.clearMultiSelection()
                                                    sshapp.copyToClipboard(model.displayText || model.formattedLine)
                                                    rowText.deselect()
                                                    sshPage.selectedTerminalText = ""
                                                    setToast("Copied line", false)
                                                    terminalKeySink.forceActiveFocus()
                                                }
                                            }
                                        }

                                        TapHandler {
                                            acceptedButtons: Qt.RightButton
                                            onTapped: {
                                                if (sshPage.multiSelActive) {
                                                    sshPage.copyMultiSelection()
                                                    return
                                                }
                                                var sel = rowText.selectedText || sshPage.selectedTerminalText
                                                if (sel && sel.length > 0 && sshapp) {
                                                    sshapp.copyToClipboard(sel)
                                                    rowText.deselect()
                                                    sshPage.selectedTerminalText = ""
                                                    setToast("Copied selection", false)
                                                } else if (connected) {
                                                    pasteClipboardToTerminal()
                                                }
                                                terminalKeySink.forceActiveFocus()
                                            }
                                        }
                                    }
                                }
                            }

                            Label {
                                anchors.centerIn: parent
                                visible: logListView.count === 0
                                text: connected
                                      ? (qsTr("Connected to") + " " + sshapp.activeHostLabel + " — " + qsTr("click here and start typing."))
                                      : qsTr("Configure an SSH host above and click Connect (supports direct terminal typing + SFTP drag & drop).")
                                font.family: AppleTheme.fontSans
                                font.pixelSize: 13
                                color: AppleTheme.textTertiary
                            }
                        }

                        // Above-ListView passive pointer overlay for cross-row drag & Shift+Click multi-line selection
                        Item {
                            id: sshRowSelectOverlay
                            anchors.fill: logListView
                            anchors.rightMargin: 14
                            z: 10

                            Timer {
                                id: sshEdgeScrollTimer
                                interval: 35
                                repeat: true
                                property int dir: 0
                                onTriggered: {
                                    if (!sshRowSelectHandler.active || !sshRowSelectHandler.dragSelecting || dir === 0) {
                                        stop()
                                        return
                                    }
                                    var minY = logListView.originY
                                    var maxY = minY + Math.max(0, logListView.contentHeight - logListView.height)
                                    var nextY = Math.max(minY, Math.min(maxY, logListView.contentY + dir * 20))
                                    programmaticScroll = true
                                    logListView.contentY = nextY
                                    lastLogContentY = nextY
                                    programmaticScroll = false
                                    var probeY = dir < 0 ? 4 : Math.max(4, logListView.height - 6)
                                    var row = logListView.indexAt(16, probeY + logListView.contentY)
                                    if (row >= 0)
                                        sshPage.multiSelEnd = row
                                }
                            }

                            PointHandler {
                                id: sshRowSelectHandler
                                acceptedButtons: Qt.LeftButton
                                target: null
                                property int pressRow: -1
                                property bool dragSelecting: false

                                onActiveChanged: {
                                    if (active) {
                                        var hitX = Math.max(8, Math.min(logListView.width - 18, point.position.x))
                                        var row = logListView.indexAt(hitX, point.position.y + logListView.contentY)
                                        if (row < 0) {
                                            pressRow = -1
                                            dragSelecting = false
                                            sshPage.clearMultiSelection()
                                            return
                                        }
                                        var shiftDown = (typeof windowAppearance !== "undefined" && windowAppearance)
                                                        ? windowAppearance.isShiftPressed() : false
                                        if (shiftDown && sshPage.multiSelAnchor >= 0) {
                                            sshPage.multiSelEnd = row
                                            sshPage.multiSelActive = true
                                            pressRow = sshPage.multiSelAnchor
                                            dragSelecting = true
                                            sshPage.selectedTerminalText = ""
                                            sshPage.selClearTick += 1
                                            autoScrollLog = false
                                        } else {
                                            pressRow = row
                                            dragSelecting = false
                                            sshPage.multiSelActive = false
                                            sshPage.multiSelAnchor = row
                                            sshPage.multiSelEnd = row
                                        }
                                    } else {
                                        dragSelecting = false
                                        pressRow = -1
                                        sshEdgeScrollTimer.stop()
                                    }
                                }

                                onPointChanged: {
                                    if (!active || pressRow < 0)
                                        return
                                    var py = point.position.y
                                    var clampedY = Math.max(2, Math.min(logListView.height - 2, py))
                                    var hitX = Math.max(8, Math.min(logListView.width - 18, point.position.x))
                                    var row = logListView.indexAt(hitX, clampedY + logListView.contentY)
                                    if (row >= 0 && (dragSelecting || row !== pressRow)) {
                                        if (!dragSelecting) {
                                            dragSelecting = true
                                            sshPage.multiSelActive = true
                                            sshPage.multiSelAnchor = pressRow
                                            sshPage.selectedTerminalText = ""
                                            sshPage.selClearTick += 1
                                            autoScrollLog = false
                                        }
                                        sshPage.multiSelEnd = row
                                    }
                                    if (dragSelecting && (py < 16 || py > logListView.height - 16)) {
                                        sshEdgeScrollTimer.dir = py < 16 ? -1 : 1
                                        if (!sshEdgeScrollTimer.running)
                                            sshEdgeScrollTimer.start()
                                    } else {
                                        sshEdgeScrollTimer.stop()
                                    }
                                }
                            }
                        }

                        // Subtle live input indicator at top-right of terminal
                        Rectangle {
                            z: 20
                            visible: connected
                            anchors.top: parent.top
                            anchors.right: parent.right
                            anchors.topMargin: 6
                            anchors.rightMargin: 12
                            implicitWidth: termFocusLbl.implicitWidth + 14
                            height: 20
                            radius: 10
                            color: terminalKeySink.activeFocus
                                   ? (sshWaitingPwd ? AppleTheme.warningTint : AppleTheme.purpleTint)
                                   : AppleTheme.surfaceSubtle
                            border.width: 1
                            border.color: terminalKeySink.activeFocus
                                          ? (sshWaitingPwd ? AppleTheme.warning : AppleTheme.purple)
                                          : AppleTheme.hairline
                            Label {
                                id: termFocusLbl
                                anchors.centerIn: parent
                                text: terminalKeySink.activeFocus
                                      ? (sshWaitingPwd ? qsTr("🔑 Type password directly + Enter") : qsTr("⌨ Terminal Focused · Right-Click Paste"))
                                      : qsTr("Click terminal to type")
                                font.pixelSize: 10
                                font.bold: terminalKeySink.activeFocus
                                color: terminalKeySink.activeFocus
                                       ? (sshWaitingPwd ? AppleTheme.warning : AppleTheme.purple)
                                       : AppleTheme.textTertiary
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: terminalKeySink.forceActiveFocus()
                            }
                        }

                        // Floating multi-line selection pill (positioned below focus indicator)
                        Rectangle {
                            z: 20
                            visible: sshPage.multiSelActive && sshPage.multiSelCount > 0
                            anchors.top: parent.top
                            anchors.right: parent.right
                            anchors.topMargin: connected ? 30 : 8
                            anchors.rightMargin: 12
                            implicitWidth: sshSelPillRow.implicitWidth + 16
                            height: 24
                            radius: 12
                            color: AppleTheme.cardBg
                            border.width: 1
                            border.color: AppleTheme.accent

                            RowLayout {
                                id: sshSelPillRow
                                anchors.centerIn: parent
                                spacing: 6

                                Label {
                                    text: sshPage.multiSelCount + (sshPage.multiSelCount === 1 ? qsTr(" line") : qsTr(" lines"))
                                    font.family: AppleTheme.fontMono
                                    font.pixelSize: 10
                                    font.bold: true
                                    color: AppleTheme.accent
                                }
                                Label {
                                    text: qsTr("Copy")
                                    font.pixelSize: 10
                                    font.bold: true
                                    color: sshCopySelMouse.containsMouse ? AppleTheme.accent : AppleTheme.textPrimary
                                    MouseArea {
                                        id: sshCopySelMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: sshPage.copyMultiSelection()
                                    }
                                }
                                Label {
                                    text: "×"
                                    font.pixelSize: 12
                                    color: sshClearSelMouse.containsMouse ? AppleTheme.textPrimary : AppleTheme.textTertiary
                                    MouseArea {
                                        id: sshClearSelMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            sshPage.clearMultiSelection()
                                            focusTerminal()
                                        }
                                    }
                                }
                            }
                        }

                        // Drop files from Explorer straight onto SSH terminal to upload via SFTP
                        DropArea {
                            id: consoleUploadDrop
                            anchors.fill: parent
                            enabled: !!sshapp && sshapp.sftpConnected
                            onEntered: function(drag) {
                                if (drag.hasUrls) drag.accept(Qt.CopyAction)
                                else drag.accepted = false
                            }
                            onDropped: function(drop) {
                                if (!sshapp || !drop.hasUrls) return
                                var urls = []
                                for (var i = 0; i < drop.urls.length; ++i)
                                    urls.push(String(drop.urls[i]))
                                if (urls.length > 0)
                                    sshapp.sftpUploadUrls(urls)
                            }
                        }

                        Rectangle {
                            anchors.fill: parent
                            visible: consoleUploadDrop.containsDrag
                            radius: AppleTheme.radiusMd
                            color: AppleTheme.dark ? "#CC0A2540" : "#CCE8F2FF"
                            Label {
                                anchors.centerIn: parent
                                text: qsTr("↑ Drop files / folders to upload to") + " " + (sshapp ? sshapp.sftpCurrentPath : "/")
                                font.pixelSize: 14
                                font.bold: true
                                color: AppleTheme.accent
                            }
                        }

                        // Floating status / error toast pill (0px permanent layout overhead)
                        Rectangle {
                            readonly property string toastMsg: (sshapp && sshapp.lastError !== "") ? sshapp.lastError : actionMessage
                            readonly property bool toastErr: (sshapp && sshapp.lastError !== "") || actionIsError
                            visible: toastMsg !== ""
                            anchors.left: parent.left
                            anchors.bottom: parent.bottom
                            anchors.leftMargin: 12
                            anchors.bottomMargin: 10
                            implicitWidth: Math.min(parent.width - 120, toastLbl.implicitWidth + 24)
                            height: 26
                            radius: 13
                            color: toastErr ? AppleTheme.dangerTint : AppleTheme.cardBg
                            border.width: 1
                            border.color: toastErr ? AppleTheme.danger : AppleTheme.border
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 8
                                spacing: 6
                                Label {
                                    id: toastLbl
                                    Layout.fillWidth: true
                                    text: parent.parent.toastMsg
                                    font.pixelSize: 11
                                    color: parent.parent.toastErr ? AppleTheme.danger : AppleTheme.textPrimary
                                    elide: Text.ElideRight
                                }
                                Label {
                                    text: "×"
                                    font.pixelSize: 12
                                    color: AppleTheme.textTertiary
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            actionMessage = ""
                                            if (sshapp) sshapp.clearLastError()
                                        }
                                    }
                                }
                            }
                        }

                        AppleButton {
                            z: 20
                            visible: !autoScrollLog && logListView.count > 0 && !logListView.atBottom
                                     && !(logModel && logModel.paused)
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            anchors.rightMargin: 16
                            anchors.bottomMargin: 10
                            variant: "secondary"
                            text: qsTr("↓ Latest")
                            onClicked: {
                                autoScrollLog = true
                                scrollToBottom()
                                focusTerminal()
                            }
                        }
                    }
                }
            }
        }
    }
}
