import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import AppleTheme 1.0

// Reusable SEGGER J-Link RTT configuration bar shared between Serial / RTT and Wave Scope.
// Single unified MCU input with inline real-time filtering over 14,000+ J-Link MCUs + MRU history.
ColumnLayout {
    id: rttBar
    spacing: 8

    property bool controlsEnabled: true
    property bool channelsEnabled: true
    property bool sessionConnected: false
    property bool allowSharedReuse: false
    readonly property bool usingSharedSession: allowSharedReuse
                                               && typeof jlinkHub !== "undefined" && jlinkHub
                                               && jlinkHub.sessionConnected
    property string device: ""
    property string iface: "SWD"
    property int speedKhz: 4000
    property int upChannel: 0
    property int downChannel: 0
    property bool showDownChannel: true
    property string rttAddress: ""
    property bool dllDetected: false
    property string dllPath: ""

    signal deviceEdited(string value)
    signal ifaceEdited(string value)
    signal speedKhzEdited(int value)
    signal upChannelEdited(int value)
    signal downChannelEdited(int value)
    signal rttAddressEdited(string value)
    signal locateDllClicked()

    readonly property string currentDeviceText: devField.text
    readonly property string currentIfaceText: ifaceCombo.currentText
    readonly property int currentSpeedKhz: Number(spdField.text) || 4000
    readonly property int currentUpChannel: upChCombo.currentIndex
    readonly property int currentDownChannel: downChCombo.currentIndex
    readonly property string currentRttAddressText: addrField.text

    property bool suppressSuggest: false

    function applyRecentItem(cfg) {
        if (!cfg || !cfg.device)
            return
        suppressSuggest = true
        devField.text = cfg.device
        rttBar.deviceEdited(cfg.device)
        if (cfg.iface) {
            ifaceCombo.currentIndex = (cfg.iface === "JTAG") ? 1 : 0
            rttBar.ifaceEdited(cfg.iface)
        }
        if (cfg.speedKhz && Number(cfg.speedKhz) >= 10) {
            spdField.text = String(cfg.speedKhz)
            rttBar.speedKhzEdited(Number(cfg.speedKhz))
        }
        if (cfg.rttAddress !== undefined) {
            addrField.text = String(cfg.rttAddress)
            rttBar.rttAddressEdited(String(cfg.rttAddress))
        }
        suggestPopup.close()
        suppressSuggest = false
    }

    function applyDeviceName(devName) {
        suppressSuggest = true
        devField.text = devName
        rttBar.deviceEdited(devName)
        if (typeof jlinkHub !== "undefined" && jlinkHub) {
            var recent = jlinkHub.findRecentConfig(devName)
            if (recent && recent.device)
                applyRecentItem(recent)
        }
        suggestPopup.close()
        suppressSuggest = false
    }

    function openSuggestions(forceAll) {
        if (!rttBar.controlsEnabled)
            return
        if (typeof jlinkHub !== "undefined" && jlinkHub)
            jlinkHub.ensureCatalogLoaded(rttBar.dllPath)
        suggestPopup.refreshList(forceAll ? "" : devField.text)
        if (!suggestPopup.visible)
            suggestPopup.open()
    }

    // Compact Shared Session Badge (when another tool like Serial/RTT already opened the J-Link probe)
    RowLayout {
        visible: rttBar.usingSharedSession
        Layout.fillWidth: true
        spacing: 6

        AppleBadge {
            height: AppleTheme.controlHeight
            tone: "success"
            showDot: true
            text: {
                if (typeof jlinkHub === "undefined" || !jlinkHub)
                    return "Shared J-Link"
                var addr = jlinkHub.activeRttAddress || ""
                return "Shared · " + (jlinkHub.activeDevice || rttBar.device || "J-Link")
                       + " (" + (jlinkHub.activeInterface || "SWD") + " " + (jlinkHub.activeSpeedKhz || 4000) + "k"
                       + (addr !== "" ? (" · " + addr) : "") + ")"
            }
            ToolTip.visible: sharedBadgeMouse.containsMouse
            ToolTip.text: (typeof jlinkHub !== "undefined" && jlinkHub)
                          ? ("Reusing active J-Link probe: " + jlinkHub.activeDevice
                             + " (" + jlinkHub.activeInterface + " " + jlinkHub.activeSpeedKhz + " kHz"
                             + (jlinkHub.activeRttAddress ? (" · " + jlinkHub.activeRttAddress) : "") + ")")
                          : "Reusing active J-Link probe"
            MouseArea {
                id: sharedBadgeMouse
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.NoButton
            }
        }
        Item { Layout.fillWidth: true }
    }

    // Row 1: Target MCU, Interface, Clock Speed, J-Link DLL
    RowLayout {
        visible: !rttBar.usingSharedSession
        Layout.fillWidth: true
        spacing: 6

        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 165
            spacing: 3

            Label {
                text: qsTr("MCU Target")
                font.pixelSize: 10
                color: AppleTheme.textSecondary
            }

            // ── Unified Autocomplete MCU Input (History + Live SEGGER DB Filter) ─
            AppleTextField {
                id: devField
                Layout.fillWidth: true
                rightPadding: devField.text.length > 0 ? 40 : 24
                enabled: rttBar.controlsEnabled
                font.family: AppleTheme.fontMono
                text: rttBar.device
                placeholderText: qsTr("Type MCU to search (e.g. STM32F407VG)")
                ToolTip.visible: hovered && !suggestPopup.visible
                ToolTip.text: qsTr("Type any MCU name/vendor to filter SEGGER J-Link database, or click to pick from Recent targets.")

        onActiveFocusChanged: {
            if (activeFocus) {
                rttBar.openSuggestions(false)
            } else {
                closeTimer.restart()
            }
        }

        onTextChanged: {
            if (activeFocus && !rttBar.suppressSuggest) {
                rttBar.deviceEdited(text)
                rttBar.openSuggestions(false)
            }
        }

        Keys.onDownPressed: {
            if (!suggestPopup.visible) {
                rttBar.openSuggestions(false)
                return
            }
            if (suggestPopup.items.length > 0) {
                suggestPopup.highlightedIdx = (suggestPopup.highlightedIdx + 1) % suggestPopup.items.length
                suggestList.positionViewAtIndex(suggestPopup.highlightedIdx, ListView.Contain)
            }
        }

        Keys.onUpPressed: {
            if (suggestPopup.visible && suggestPopup.items.length > 0) {
                suggestPopup.highlightedIdx = (suggestPopup.highlightedIdx - 1 + suggestPopup.items.length) % suggestPopup.items.length
                suggestList.positionViewAtIndex(suggestPopup.highlightedIdx, ListView.Contain)
            }
        }

        Keys.onReturnPressed: {
            if (suggestPopup.visible && suggestPopup.highlightedIdx >= 0
                && suggestPopup.highlightedIdx < suggestPopup.items.length) {
                suggestPopup.activateItem(suggestPopup.items[suggestPopup.highlightedIdx])
            } else {
                suggestPopup.close()
            }
        }

        Keys.onEscapePressed: suggestPopup.close()

        // Built-in clear '×' button inside right edge (1-click clear & show all recent)
        Text {
            visible: devField.text.length > 0 && devField.enabled
            anchors.right: chevronIcon.left
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            text: "×"
            font.pixelSize: 13
            color: clearArea.containsMouse ? AppleTheme.textPrimary : AppleTheme.textTertiary

            MouseArea {
                id: clearArea
                anchors.fill: parent
                anchors.margins: -4
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onPressed: function(mouse) {
                    mouse.accepted = true
                    devField.forceActiveFocus()
                    devField.text = ""
                    rttBar.deviceEdited("")
                    rttBar.openSuggestions(true)
                }
            }
        }

        // Subtle built-in chevron inside right edge of field (clicking toggles dropdown)
        Text {
            id: chevronIcon
            anchors.right: parent.right
            anchors.rightMargin: 9
            anchors.verticalCenter: parent.verticalCenter
            text: suggestPopup.visible ? "▴" : "▾"
            font.pixelSize: 10
            color: devField.activeFocus ? AppleTheme.accent : AppleTheme.textTertiary

            MouseArea {
                anchors.fill: parent
                anchors.margins: -6
                cursorShape: Qt.PointingHandCursor
                onPressed: function(mouse) {
                    mouse.accepted = true
                    if (suggestPopup.visible) {
                        suggestPopup.close()
                    } else {
                        devField.forceActiveFocus()
                        rttBar.openSuggestions(false)
                    }
                }
            }
        }

        Timer {
            id: closeTimer
            interval: 140
            onTriggered: {
                if (!devField.activeFocus && !suggestPopup.hoveredInside)
                    suggestPopup.close()
            }
        }

        // Inline Non-Modal Autocomplete Dropdown (Recent History + Live J-Link Catalog)
        Popup {
            id: suggestPopup
            y: devField.height + 4
            x: 0
            width: 390
            padding: 6
            modal: false
            focus: false
            closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent

            property var items: []
            property int highlightedIdx: 0
            property bool hoveredInside: false

            function activateItem(entry) {
                if (!entry) return
                if (entry.isRecent && entry.recentCfg)
                    rttBar.applyRecentItem(entry.recentCfg)
                else
                    rttBar.applyDeviceName(entry.name)
            }

            function refreshList(queryText) {
                var q = (queryText || "").trim().toLowerCase()
                var out = []
                var seen = {}

                // 1. Recent targets first (filtered by query if typing)
                var recents = (typeof jlinkHub !== "undefined" && jlinkHub) ? jlinkHub.recentConfigs : []
                for (var i = 0; i < recents.length; ++i) {
                    var rc = recents[i]
                    var dName = (rc.device || "").trim()
                    if (!dName) continue
                    if (q === "" || dName.toLowerCase().indexOf(q) !== -1) {
                        var sub = (rc.iface || "SWD") + " · " + (rc.speedKhz || 4000) + " kHz"
                                  + (rc.rttAddress ? (" · " + rc.rttAddress) : " · Auto Addr")
                        out.push({
                            name: dName,
                            subtitle: sub,
                            memText: "",
                            isRecent: true,
                            recentCfg: rc
                        })
                        seen[dName.toLowerCase()] = true
                    }
                }

                // 2. Live SEGGER JLink_x64.dll catalog matches (14,000+ MCUs)
                if (typeof jlinkHub !== "undefined" && jlinkHub) {
                    var matches = jlinkHub.searchDevices(q, q === "" ? 30 : 80)
                    for (var j = 0; j < matches.length; ++j) {
                        var m = matches[j]
                        var key = (m.name || "").toLowerCase()
                        if (seen[key]) continue
                        seen[key] = true
                        var mem = (m.flashText && m.flashText !== "-")
                                  ? (m.flashText + " / " + (m.ramText || "-"))
                                  : (m.ramText && m.ramText !== "-" ? ("RAM " + m.ramText) : "")
                        out.push({
                            name: m.name,
                            subtitle: m.manufacturer || "",
                            memText: mem,
                            isRecent: false,
                            recentCfg: null
                        })
                    }
                }

                // 3. If current text already exact-matched 1 MCU, still append other Recent chips below for 1-click switching
                if (q !== "" && out.length <= 2) {
                    for (var k = 0; k < recents.length; ++k) {
                        var rc2 = recents[k]
                        var dName2 = (rc2.device || "").trim()
                        if (!dName2 || seen[dName2.toLowerCase()]) continue
                        seen[dName2.toLowerCase()] = true
                        var sub2 = (rc2.iface || "SWD") + " · " + (rc2.speedKhz || 4000) + " kHz"
                                   + (rc2.rttAddress ? (" · " + rc2.rttAddress) : " · Auto Addr")
                        out.push({
                            name: dName2,
                            subtitle: sub2,
                            memText: "",
                            isRecent: true,
                            recentCfg: rc2
                        })
                    }
                }

                items = out
                highlightedIdx = out.length > 0 ? 0 : -1
            }

            background: Rectangle {
                color: AppleTheme.cardBg
                border.color: AppleTheme.border
                border.width: 1
                radius: AppleTheme.radiusMd
            }

            contentItem: ColumnLayout {
                spacing: 4

                RowLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: 6
                    Layout.rightMargin: 6
                    Label {
                        text: {
                            var total = (typeof jlinkHub !== "undefined" && jlinkHub) ? jlinkHub.catalogCount : 0
                            if (devField.text.trim() === "")
                                return total > 0 ? ("Recent & J-Link DB (" + total + " MCUs)") : "Recent Targets"
                            return "Matches (" + suggestPopup.items.length + (total > 0 ? (" / " + total + " MCUs)") : ")")
                        }
                        font.family: AppleTheme.fontSans
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                        color: AppleTheme.textTertiary
                    }
                    Item { Layout.fillWidth: true }
                    Label {
                        text: "↑↓ · Enter"
                        font.family: AppleTheme.fontMono
                        font.pixelSize: 10
                        color: AppleTheme.textTertiary
                    }
                }

                Rectangle { Layout.fillWidth: true; height: 1; color: AppleTheme.hairline }

                ListView {
                    id: suggestList
                    Layout.fillWidth: true
                    implicitHeight: Math.min(Math.max(contentHeight, 34), 280)
                    clip: true
                    spacing: 2
                    model: suggestPopup.items
                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                    delegate: Rectangle {
                        id: sugRow
                        width: suggestList.width
                        height: 34
                        radius: 7
                        readonly property bool isHl: index === suggestPopup.highlightedIdx || rowArea.containsMouse
                        color: isHl ? AppleTheme.accentTint : "transparent"

                        MouseArea {
                            id: rowArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onEntered: {
                                suggestPopup.hoveredInside = true
                                suggestPopup.highlightedIdx = index
                            }
                            onExited: suggestPopup.hoveredInside = false
                            onPressed: function(mouse) {
                                mouse.accepted = true
                                suggestPopup.activateItem(modelData)
                            }
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 6
                            spacing: 6

                            AppleBadge {
                                visible: !!modelData.isRecent
                                tone: "accent"
                                text: qsTr("Recent")
                            }

                            Label {
                                text: modelData.name || ""
                                font.family: AppleTheme.fontMono
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                                color: sugRow.isHl ? AppleTheme.accent : AppleTheme.textPrimary
                                elide: Text.ElideRight
                                Layout.maximumWidth: 165
                            }

                            Label {
                                text: modelData.subtitle || ""
                                font.family: modelData.isRecent ? AppleTheme.fontMono : AppleTheme.fontSans
                                font.pixelSize: 10
                                color: AppleTheme.textSecondary
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }

                            Label {
                                visible: !modelData.isRecent && (modelData.memText || "") !== ""
                                text: modelData.memText || ""
                                font.family: AppleTheme.fontMono
                                font.pixelSize: 10
                                color: AppleTheme.textTertiary
                            }

                            AppleButton {
                                visible: !!modelData.isRecent
                                variant: "ghost"
                                pill: false
                                implicitWidth: 20
                                implicitHeight: 20
                                text: "×"
                                onClicked: {
                                    if (typeof jlinkHub !== "undefined" && jlinkHub) {
                                        jlinkHub.removeRecentConfig(modelData.name)
                                        suggestPopup.refreshList(devField.text)
                                    }
                                }
                            }
                        }
                    }
                }

                Label {
                    visible: suggestPopup.items.length === 0
                    Layout.fillWidth: true
                    Layout.margins: 8
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("No matching J-Link device")
                    font.pixelSize: 11
                    color: AppleTheme.textTertiary
                }
            }
        }
            }
        }

        ColumnLayout {
            Layout.preferredWidth: 76
            spacing: 3

            Label {
                text: qsTr("Interface")
                font.pixelSize: 10
                color: AppleTheme.textSecondary
            }

            AppleComboBox {
                id: ifaceCombo
                Layout.fillWidth: true
                enabled: rttBar.controlsEnabled
                model: ["SWD", "JTAG"]
                currentIndex: rttBar.iface === "JTAG" ? 1 : 0
                onActivated: rttBar.ifaceEdited(currentText)
            }
        }

        ColumnLayout {
            Layout.preferredWidth: 78
            spacing: 3

            Label {
                text: qsTr("Speed (kHz)")
                font.pixelSize: 10
                color: AppleTheme.textSecondary
            }

            AppleTextField {
                id: spdField
                Layout.fillWidth: true
                enabled: rttBar.controlsEnabled
                font.family: AppleTheme.fontMono
                text: String(rttBar.speedKhz)
                validator: IntValidator { bottom: 10; top: 50000 }
                ToolTip.visible: hovered
                ToolTip.text: qsTr("SWD/JTAG clock speed (kHz)")
                onTextChanged: {
                    if (activeFocus) {
                        var v = Number(text)
                        if (v >= 10 && v <= 50000)
                            rttBar.speedKhzEdited(v)
                    }
                }
                onEditingFinished: rttBar.speedKhzEdited(Number(text) || 4000)
            }
        }

        ColumnLayout {
            Layout.preferredWidth: 68
            spacing: 3

            Label {
                text: "J-Link DLL"
                font.pixelSize: 10
                color: AppleTheme.textSecondary
            }

            AppleButton {
                Layout.fillWidth: true
                variant: rttBar.dllDetected ? "secondary" : "tinted"
                implicitHeight: AppleTheme.controlHeight
                font.pixelSize: 11
                enabled: rttBar.controlsEnabled
                text: rttBar.dllDetected ? "DLL ✓" : "DLL…"
                ToolTip.visible: hovered
                ToolTip.text: rttBar.dllPath !== ""
                              ? ("SEGGER DLL: " + rttBar.dllPath + " (click to change)")
                              : "Locate SEGGER JLink_x64.dll"
                onClicked: rttBar.locateDllClicked()
            }
        }
    }

    Connections {
        target: rttBar
        function onDeviceChanged() {
            if (!devField.activeFocus && devField.text !== rttBar.device) {
                rttBar.suppressSuggest = true
                devField.text = rttBar.device
                rttBar.suppressSuggest = false
            }
        }
        function onSpeedKhzChanged() {
            var s = String(rttBar.speedKhz)
            if (!spdField.activeFocus && spdField.text !== s)
                spdField.text = s
        }
        function onRttAddressChanged() {
            if (!addrField.activeFocus && addrField.text !== rttBar.rttAddress)
                addrField.text = rttBar.rttAddress
        }
        function onIfaceChanged() {
            var idx = (rttBar.iface === "JTAG") ? 1 : 0
            if (ifaceCombo.currentIndex !== idx)
                ifaceCombo.currentIndex = idx
        }
        function onUpChannelChanged() {
            var idx = Math.max(0, Math.min(upChCombo.count - 1, rttBar.upChannel))
            if (upChCombo.currentIndex !== idx)
                upChCombo.currentIndex = idx
        }
        function onDownChannelChanged() {
            var idx = Math.max(0, Math.min(downChCombo.count - 1, rttBar.downChannel))
            if (downChCombo.currentIndex !== idx)
                downChCombo.currentIndex = idx
        }
    }

    readonly property var defaultChModel: ["0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15"]
    readonly property var liveUpInfo: (typeof jlinkHub !== "undefined" && jlinkHub) ? jlinkHub.upChannelsInfo : []
    readonly property var liveDownInfo: (typeof jlinkHub !== "undefined" && jlinkHub) ? jlinkHub.downChannelsInfo : []

    readonly property var upChannelModel: {
        if (!liveUpInfo || liveUpInfo.length === 0)
            return defaultChModel
        var out = []
        for (var i = 0; i < liveUpInfo.length; ++i)
            out.push(liveUpInfo[i].label || String(i))
        return out
    }

    readonly property var downChannelModel: {
        if (!liveDownInfo || liveDownInfo.length === 0)
            return defaultChModel
        var out = []
        for (var i = 0; i < liveDownInfo.length; ++i)
            out.push(liveDownInfo[i].label || String(i))
        return out
    }

    // Row 2: RTT Up/Down Channels, RTT Control Block Address & Live Channel Inspector
    RowLayout {
        Layout.fillWidth: true
        spacing: 6

        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 112
            spacing: 3

            Label {
                text: rttBar.showDownChannel ? qsTr("Up Channel") : qsTr("RTT Channel")
                font.pixelSize: 10
                color: AppleTheme.textSecondary
            }

            AppleComboBox {
                id: upChCombo
                Layout.fillWidth: true
                popupMinWidth: 210
                enabled: rttBar.channelsEnabled
                model: rttBar.upChannelModel
                currentIndex: Math.max(0, Math.min(model.length - 1, rttBar.upChannel))
                ToolTip.visible: hovered
                ToolTip.text: {
                    if (rttBar.liveUpInfo && rttBar.upChannel >= 0 && rttBar.upChannel < rttBar.liveUpInfo.length) {
                        var c = rttBar.liveUpInfo[rttBar.upChannel]
                        return "Up Ch" + c.index + (c.name ? (" · " + c.name) : "")
                               + " · " + c.size + " B · " + c.mode + " (live switchable)"
                    }
                    return "SEGGER RTT Up Channel (live switchable while connected)"
                }
                onActivated: rttBar.upChannelEdited(currentIndex)
            }
        }

        ColumnLayout {
            visible: rttBar.showDownChannel
            Layout.fillWidth: true
            Layout.minimumWidth: 112
            spacing: 3

            Label {
                text: qsTr("Down Channel")
                font.pixelSize: 10
                color: AppleTheme.textSecondary
            }

            AppleComboBox {
                id: downChCombo
                Layout.fillWidth: true
                popupMinWidth: 210
                enabled: rttBar.channelsEnabled
                model: rttBar.downChannelModel
                currentIndex: Math.max(0, Math.min(model.length - 1, rttBar.downChannel))
                ToolTip.visible: hovered
                ToolTip.text: {
                    if (rttBar.liveDownInfo && rttBar.downChannel >= 0 && rttBar.downChannel < rttBar.liveDownInfo.length) {
                        var c = rttBar.liveDownInfo[rttBar.downChannel]
                        return "Down Ch" + c.index + (c.name ? (" · " + c.name) : "")
                               + " · " + c.size + " B · " + c.mode + " (live switchable)"
                    }
                    return "SEGGER RTT Down Channel (live switchable while connected)"
                }
                onActivated: rttBar.downChannelEdited(currentIndex)
            }
        }

        ColumnLayout {
            visible: !rttBar.usingSharedSession
            Layout.preferredWidth: 132
            spacing: 3

            Label {
                text: qsTr("RTT Address")
                font.pixelSize: 10
                color: AppleTheme.textSecondary
            }

            AppleTextField {
                id: addrField
                Layout.fillWidth: true
                enabled: rttBar.controlsEnabled
                font.family: AppleTheme.fontMono
                text: rttBar.rttAddress
                placeholderText: "Auto / 0x..."
                ToolTip.visible: hovered
                ToolTip.text: "Optional: blank = Auto RAM search, or 0x9fec0, or range 0x20000000 0x20000"
                onTextChanged: {
                    if (activeFocus)
                        rttBar.rttAddressEdited(text)
                }
                onEditingFinished: rttBar.rttAddressEdited(text)
            }
        }

        // Live RTT Control Block Info button (shows all discovered Up/Down buffers & modes)
        ColumnLayout {
            visible: rttBar.sessionConnected || (typeof jlinkHub !== "undefined" && jlinkHub && jlinkHub.sessionConnected)
            spacing: 3

            Label {
                text: "Probe RTT"
                font.pixelSize: 10
                color: AppleTheme.textSecondary
            }

            AppleButton {
                variant: (rttBar.liveUpInfo && rttBar.liveUpInfo.length > 0) ? "tinted" : "secondary"
                implicitHeight: AppleTheme.controlHeight
                font.pixelSize: 11
                text: (rttBar.liveUpInfo && rttBar.liveUpInfo.length > 0)
                      ? ("RTT " + rttBar.liveUpInfo.length + "U/" + rttBar.liveDownInfo.length + "D")
                      : "RTT Info"
                ToolTip.visible: hovered
                ToolTip.text: (typeof jlinkHub !== "undefined" && jlinkHub && jlinkHub.rttSummaryText !== "")
                              ? (jlinkHub.rttSummaryText + " — Click for details")
                              : "Inspect or refresh RTT Control Block channels"
                onClicked: {
                    if (typeof jlinkHub !== "undefined" && jlinkHub)
                        jlinkHub.refreshRttChannels()
                    rttInfoPopup.open()
                }

                Popup {
                    id: rttInfoPopup
                    y: parent.height + 6
                    x: Math.min(0, parent.width - width)
                    width: 380
                    padding: 12
                    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

                    background: Rectangle {
                        color: AppleTheme.cardBg
                        border.color: AppleTheme.border
                        border.width: 1
                        radius: AppleTheme.radiusMd
                    }

                    contentItem: ColumnLayout {
                        spacing: 8

                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                text: qsTr("SEGGER RTT Channels")
                                font.family: AppleTheme.fontDisplay
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                                color: AppleTheme.textPrimary
                            }
                            Item { Layout.fillWidth: true }
                            AppleButton {
                                variant: "secondary"
                                implicitHeight: 24
                                font.pixelSize: 11
                                text: qsTr("Refresh")
                                onClicked: if (typeof jlinkHub !== "undefined" && jlinkHub) jlinkHub.refreshRttChannels()
                            }
                        }

                        Label {
                            visible: rttBar.liveUpInfo.length === 0 && rttBar.liveDownInfo.length === 0
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            font.pixelSize: 11
                            color: AppleTheme.textTertiary
                            text: "RTT Control Block not found yet. Verify target is running or check RTT Address."
                        }

                        Label {
                            visible: rttBar.liveUpInfo.length > 0
                            text: "UP CHANNELS (Target → PC)  ·  Click to switch"
                            font.pixelSize: 10
                            font.weight: Font.DemiBold
                            color: AppleTheme.textSecondary
                        }

                        Repeater {
                            model: rttBar.liveUpInfo
                            delegate: Rectangle {
                                Layout.fillWidth: true
                                height: 28
                                radius: 6
                                readonly property bool isCur: modelData.index === rttBar.upChannel
                                color: isCur ? AppleTheme.accentTint : (upRowMouse.containsMouse ? AppleTheme.surfaceHover : AppleTheme.surfaceSubtle)

                                MouseArea {
                                    id: upRowMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        rttBar.upChannelEdited(modelData.index)
                                        rttInfoPopup.close()
                                    }
                                }

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 8
                                    anchors.rightMargin: 8
                                    spacing: 6
                                    Label {
                                        text: "Ch " + modelData.index
                                        font.family: AppleTheme.fontMono
                                        font.pixelSize: 11
                                        font.weight: Font.DemiBold
                                        color: isCur ? AppleTheme.accent : AppleTheme.textPrimary
                                        Layout.preferredWidth: 38
                                    }
                                    Label {
                                        text: modelData.name || "(unnamed)"
                                        font.family: AppleTheme.fontMono
                                        font.pixelSize: 11
                                        color: AppleTheme.textPrimary
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                    }
                                    Label {
                                        text: modelData.size + " B"
                                        font.family: AppleTheme.fontMono
                                        font.pixelSize: 10
                                        color: AppleTheme.textSecondary
                                    }
                                    Label {
                                        text: modelData.mode || ""
                                        font.family: AppleTheme.fontMono
                                        font.pixelSize: 10
                                        color: AppleTheme.textTertiary
                                    }
                                }
                            }
                        }

                        Label {
                            visible: rttBar.liveDownInfo.length > 0
                            text: "DOWN CHANNELS (PC → Target)" + (rttBar.showDownChannel ? "  ·  Click to switch" : "")
                            font.pixelSize: 10
                            font.weight: Font.DemiBold
                            color: AppleTheme.textSecondary
                        }

                        Repeater {
                            model: rttBar.liveDownInfo
                            delegate: Rectangle {
                                Layout.fillWidth: true
                                height: 28
                                radius: 6
                                readonly property bool isCur: rttBar.showDownChannel && modelData.index === rttBar.downChannel
                                color: isCur ? AppleTheme.accentTint : (dnRowMouse.containsMouse ? AppleTheme.surfaceHover : AppleTheme.surfaceSubtle)

                                MouseArea {
                                    id: dnRowMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: rttBar.showDownChannel ? Qt.PointingHandCursor : Qt.ArrowCursor
                                    onClicked: {
                                        if (rttBar.showDownChannel) {
                                            rttBar.downChannelEdited(modelData.index)
                                            rttInfoPopup.close()
                                        }
                                    }
                                }

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 8
                                    anchors.rightMargin: 8
                                    spacing: 6
                                    Label {
                                        text: "Ch " + modelData.index
                                        font.family: AppleTheme.fontMono
                                        font.pixelSize: 11
                                        font.weight: Font.DemiBold
                                        color: isCur ? AppleTheme.accent : AppleTheme.textPrimary
                                        Layout.preferredWidth: 38
                                    }
                                    Label {
                                        text: modelData.name || "(unnamed)"
                                        font.family: AppleTheme.fontMono
                                        font.pixelSize: 11
                                        color: AppleTheme.textPrimary
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                    }
                                    Label {
                                        text: modelData.size + " B"
                                        font.family: AppleTheme.fontMono
                                        font.pixelSize: 10
                                        color: AppleTheme.textSecondary
                                    }
                                    Label {
                                        text: modelData.mode || ""
                                        font.family: AppleTheme.fontMono
                                        font.pixelSize: 10
                                        color: AppleTheme.textTertiary
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // Row 3: Opt-in J-Link Auto-Reconnect toggle (default OFF so disconnect releases probe immediately)
    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        AppleCheckBox {
            text: qsTr("Auto-Reconnect J-Link on disconnect")
            checked: typeof jlinkHub !== "undefined" && jlinkHub && jlinkHub.autoReconnect
            onToggled: if (typeof jlinkHub !== "undefined" && jlinkHub) jlinkHub.autoReconnect = checked
        }

        Label {
            Layout.fillWidth: true
            text: (typeof jlinkHub !== "undefined" && jlinkHub && jlinkHub.autoReconnect)
                  ? qsTr("Retries RTT attach for ~6s on bus hiccup")
                  : qsTr("Releases probe immediately on disconnect (no debugger preemption)")
            font.pixelSize: 10
            color: AppleTheme.textTertiary
            elide: Text.ElideRight
        }
    }
}
