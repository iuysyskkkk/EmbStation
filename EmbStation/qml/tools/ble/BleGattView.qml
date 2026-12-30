import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import AppleTheme 1.0
import "qrc:/components"

Item {
    id: gattView

    property var bleManager
    property var serviceExpanded: ({})
    property var characteristicExpanded: ({})
    property string searchFilter: ""

    function hasToken(propertyText, token) {
        if (!propertyText) return false
        var parts = ("" + propertyText).toUpperCase().split(",")
        for (var i = 0; i < parts.length; ++i) {
            if (parts[i].trim() === token) return true
        }
        return false
    }

    function hasChildren(index) {
        if (!bleManager || !bleManager.gattNodes || index < 0) return false
        var item = bleManager.gattNodes.get(index)
        if (item.level === 0) {
            for (var i = 0; i < bleManager.gattNodes.count; ++i) {
                var ch = bleManager.gattNodes.get(i)
                if (ch.level === 1 && ch.parentServiceUuid === item.uuid) return true
            }
        } else if (item.level === 1) {
            for (var j = 0; j < bleManager.gattNodes.count; ++j) {
                var ds = bleManager.gattNodes.get(j)
                if (ds.level === 2 && ds.parentCharacteristicUuid === item.uuid) return true
            }
        }
        return false
    }

    function matchesSearch(item) {
        var kw = searchFilter.trim().toLowerCase()
        if (kw === "") return true
        return (item.title || "").toLowerCase().indexOf(kw) !== -1
               || (item.displayUuid || "").toLowerCase().indexOf(kw) !== -1
               || (item.fullUuid || "").toLowerCase().indexOf(kw) !== -1
               || (item.properties || "").toLowerCase().indexOf(kw) !== -1
    }

    function serviceHasMatchingChild(serviceUuid) {
        if (!bleManager || !bleManager.gattNodes) return false
        for (var i = 0; i < bleManager.gattNodes.count; ++i) {
            var n = bleManager.gattNodes.get(i)
            if (n.parentServiceUuid === serviceUuid && matchesSearch(n)) return true
        }
        return false
    }

    function rowVisible(index) {
        if (!bleManager || !bleManager.gattNodes || index < 0) return false
        var item = bleManager.gattNodes.get(index)
        if (searchFilter.trim() !== "") {
            if (item.level === 0) return matchesSearch(item) || serviceHasMatchingChild(item.uuid)
            return matchesSearch(item)
        }
        if (item.level === 0) return true
        if (item.level === 1) return !!serviceExpanded[item.parentServiceUuid || ""]
        if (item.level === 2)
            return !!serviceExpanded[item.parentServiceUuid || ""]
                   && !!characteristicExpanded[item.parentCharacteristicUuid || ""]
        return true
    }

    function toggleExpand(index) {
        if (!bleManager || !bleManager.gattNodes || index < 0 || !hasChildren(index)) return
        var item = bleManager.gattNodes.get(index)
        if (item.level === 0) {
            serviceExpanded[item.uuid] = !serviceExpanded[item.uuid]
            serviceExpanded = Object.assign({}, serviceExpanded)
        } else if (item.level === 1) {
            characteristicExpanded[item.uuid] = !characteristicExpanded[item.uuid]
            characteristicExpanded = Object.assign({}, characteristicExpanded)
        }
    }

    function expandAll() {
        if (!bleManager || !bleManager.gattNodes) return
        var sMap = {}, cMap = {}
        for (var i = 0; i < bleManager.gattNodes.count; ++i) {
            var n = bleManager.gattNodes.get(i)
            if (n.level === 0) sMap[n.uuid] = true
            else if (n.level === 1) cMap[n.uuid] = true
        }
        serviceExpanded = sMap
        characteristicExpanded = cMap
    }

    function collapseAll() { serviceExpanded = ({}); characteristicExpanded = ({}) }

    function canRead(p) { return hasToken(p, "R") }
    function canWriteChar(p) { return hasToken(p, "W") || hasToken(p, "WWR") }
    function canWriteReq(p) { return hasToken(p, "W") }
    function canWriteCmd(p) { return hasToken(p, "WWR") }
    function canWriteDesc(p) { return hasToken(p, "W") }
    function canNotify(p) { return hasToken(p, "N") }
    function canIndicate(p) { return hasToken(p, "I") }

    function readNode(nodeType, uuid, properties, title) {
        if (!bleManager) return
        bleManager.selectGattNode(nodeType, uuid, properties, title)
        if (nodeType === "Descriptor") bleManager.readDescriptor()
        else bleManager.readSelected()
    }

    function openWriteDialog(nodeType, uuid, properties, title) {
        if (!bleManager) return
        bleManager.selectGattNode(nodeType, uuid, properties, title)
        writePayloadArea.text = ""
        writePopup.open()
        writePayloadArea.forceActiveFocus()
    }

    function toggleNotify(indicate, uuid, nodeType, properties, title) {
        if (!bleManager) return
        bleManager.selectGattNode(nodeType, uuid, properties, title)
        var targetMode = indicate ? "Indicate" : "Notify"
        if (bleManager.isSubscribed(uuid) && bleManager.subscriptionMode(uuid) === targetMode)
            bleManager.unsubscribe()
        else
            bleManager.subscribeNotify(indicate)
    }

    component PropActionPill: Button {
        id: pillBtn
        property bool active: false
        property string tipText: ""

        implicitHeight: 24
        implicitWidth: Math.max(28, pillLbl.implicitWidth + 14)
        padding: 0
        hoverEnabled: true

        ToolTip.visible: pillBtn.hovered
        ToolTip.text: pillBtn.tipText
        ToolTip.delay: 250

        background: Rectangle {
            radius: 12
            color: pillBtn.active
                   ? AppleTheme.accent
                   : (pillBtn.down
                      ? AppleTheme.surfaceDown
                      : (pillBtn.hovered ? AppleTheme.accentTint : AppleTheme.surfaceSubtle))
            Behavior on color { ColorAnimation { duration: 120 } }
        }
        contentItem: Text {
            id: pillLbl
            text: pillBtn.text
            font.family: AppleTheme.fontMono
            font.pixelSize: 11
            font.bold: true
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            color: pillBtn.active
                   ? AppleTheme.accentOnFill
                   : (pillBtn.hovered ? AppleTheme.accent : AppleTheme.textPrimary)
        }
    }

    onVisibleChanged: {
        if (!visible && writePopup.opened)
            writePopup.close()
    }

    // ── Apple Write Modal ────────────────────────────────────
    Popup {
        id: writePopup
        popupType: Popup.Item
        modal: true
        focus: true
        anchors.centerIn: parent
        width: Math.min(gattView.width * 0.92, 520)
        padding: 22

        readonly property bool isHexFormat: bleManager && bleManager.dataFormat === "HEX"
        readonly property bool payloadValid: !isHexFormat || !bleapp || bleapp.validateHex(writePayloadArea.text)
        readonly property int byteCount: bleapp && bleManager ? bleapp.payloadByteCount(writePayloadArea.text, bleManager.dataFormat) : 0

        Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, AppleTheme.dark ? 0.55 : 0.25) }

        background: Rectangle {
            color: AppleTheme.cardBg
            border.color: AppleTheme.hairline
            border.width: 1
            radius: 18
        }

        contentItem: ColumnLayout {
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                Label {
                    text: (bleManager && bleManager.selectedNodeType === "Descriptor") ? qsTr("Write Descriptor") : qsTr("Write Characteristic")
                    font.family: AppleTheme.fontDisplay
                    font.pixelSize: 17
                    font.weight: Font.DemiBold
                    color: AppleTheme.textPrimary
                }
                Label {
                    text: bleManager ? ("· " + bleManager.selectedNodeTitle) : ""
                    font.pixelSize: 12
                    color: AppleTheme.textSecondary
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                AppleButton {
                    id: writeHistBtn
                    text: qsTr("Recent") + " (" + (bleManager ? bleManager.writeHistory.length : 0) + ")"
                    enabled: bleManager && bleManager.writeHistory.length > 0
                    onClicked: writeHistMenu.open()
                    AppleMenu {
                        id: writeHistMenu
                        y: writeHistBtn.height + 4
                        Repeater {
                            model: bleManager ? bleManager.writeHistory : []
                            AppleMenuItem {
                                text: modelData.label
                                onTriggered: {
                                    if (bleManager) bleManager.dataFormat = modelData.format
                                    writePayloadArea.text = modelData.payload
                                }
                            }
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 96
                radius: AppleTheme.radiusMd
                color: writePayloadArea.activeFocus ? AppleTheme.inputFocusBg : AppleTheme.inputBg
                border.width: (!writePopup.payloadValid || writePayloadArea.activeFocus) ? 2 : 0
                border.color: !writePopup.payloadValid ? AppleTheme.danger : AppleTheme.accent

                ScrollView {
                    anchors.fill: parent
                    anchors.margins: 6
                    clip: true
                    TextArea {
                        id: writePayloadArea
                        placeholderText: writePopup.isHexFormat ? qsTr("HEX bytes, e.g. 01 A2 FF") : qsTr("Enter text payload...")
                        placeholderTextColor: AppleTheme.textTertiary
                        color: AppleTheme.textPrimary
                        font.family: AppleTheme.fontMono
                        font.pixelSize: AppleTheme.logFontSize
                        wrapMode: TextEdit.Wrap
                        selectByMouse: true
                        background: null
                        ContextMenu.menu: AppleTextContextMenu { editor: writePayloadArea }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                AppleSegmentedControl {
                    model: ["HEX", "ASCII", "UTF-8"]
                    currentIndex: bleManager && bleManager.dataFormat === "ASCII" ? 1 : (bleManager && bleManager.dataFormat === "UTF-8" ? 2 : 0)
                    onSelected: function(idx, txt) { if (bleManager) bleManager.dataFormat = txt }
                }

                Label {
                    text: writePopup.payloadValid ? (Math.max(0, writePopup.byteCount) + " B") : qsTr("Invalid HEX")
                    font.family: AppleTheme.fontMono
                    font.pixelSize: 11
                    font.bold: !writePopup.payloadValid
                    color: writePopup.payloadValid ? AppleTheme.textSecondary : AppleTheme.danger
                }

                Item { Layout.fillWidth: true }

                AppleButton { variant: "secondary"; text: qsTr("Cancel"); onClicked: writePopup.close() }
                AppleButton {
                    visible: bleManager && bleManager.selectedNodeType !== "Descriptor"
                             && gattView.canWriteCmd(bleManager ? bleManager.selectedNodeProperties : "")
                    variant: "tinted"
                    text: qsTr("Write Cmd")
                    enabled: writePopup.payloadValid
                    onClicked: { if (bleManager) bleManager.writeSelected(writePayloadArea.text, false); writePopup.close() }
                }
                AppleButton {
                    visible: bleManager && bleManager.selectedNodeType !== "Descriptor"
                             && (!gattView.canWriteCmd(bleManager ? bleManager.selectedNodeProperties : "")
                                 || gattView.canWriteReq(bleManager ? bleManager.selectedNodeProperties : ""))
                    variant: "primary"
                    text: qsTr("Write")
                    enabled: writePopup.payloadValid && gattView.canWriteChar(bleManager ? bleManager.selectedNodeProperties : "")
                    onClicked: {
                        var useResp = gattView.canWriteReq(bleManager ? bleManager.selectedNodeProperties : "")
                        if (bleManager) bleManager.writeSelected(writePayloadArea.text, useResp)
                        writePopup.close()
                    }
                }
                AppleButton {
                    visible: bleManager && bleManager.selectedNodeType === "Descriptor"
                    variant: "primary"
                    text: qsTr("Write")
                    enabled: writePopup.payloadValid && gattView.canWriteDesc(bleManager ? bleManager.selectedNodeProperties : "")
                    onClicked: { if (bleManager) bleManager.writeDescriptor(writePayloadArea.text); writePopup.close() }
                }
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Label {
                text: qsTr("GATT Services")
                font.family: AppleTheme.fontDisplay
                font.pixelSize: 15
                font.weight: Font.DemiBold
                color: AppleTheme.textPrimary
            }

            AppleTextField {
                Layout.fillWidth: true
                placeholderText: qsTr("Filter services, characteristics, or UUID...")
                text: searchFilter
                onTextChanged: searchFilter = text
            }

            AppleButton { variant: "secondary"; text: qsTr("Expand All"); onClicked: expandAll() }
            AppleButton { variant: "ghost"; text: qsTr("Collapse"); onClicked: collapseAll() }
        }

        ListView {
            id: gattListView
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: bleManager ? bleManager.gattNodes : null
            spacing: 0
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            delegate: Item {
                width: gattListView.width - 8
                visible: isRowVisible
                height: isRowVisible ? (42 + (showValue ? 30 : 0)) : 0

                property bool isRowVisible: gattView.rowVisible(index)
                property bool expandable: gattView.hasChildren(index)
                property bool expanded: level === 0 ? !!gattView.serviceExpanded[uuid] : (level === 1 ? !!gattView.characteristicExpanded[uuid] : false)
                property var readbackObj: bleManager ? bleManager.readbackEntryFor(uuid) : null
                property bool showValue: (level === 1 || level === 2) && readbackObj !== null && readbackObj.hex !== ""
                property bool subscribed: bleManager ? bleManager.isSubscribed(uuid) : false
                property string subMode: bleManager ? bleManager.subscriptionMode(uuid) : ""

                ColumnLayout {
                    anchors.fill: parent
                    anchors.topMargin: 3
                    anchors.bottomMargin: 3
                    spacing: 2

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 36
                        radius: AppleTheme.radiusSm
                        color: (bleManager && bleManager.selectedNodeUuid === uuid)
                               ? AppleTheme.accentTint
                               : (nodeHover.containsMouse ? AppleTheme.surfaceHover
                               : (level === 0 ? AppleTheme.surfaceSubtle : "transparent"))

                        MouseArea {
                            id: nodeHover
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: {
                                gattView.toggleExpand(index)
                                if (bleManager) bleManager.selectGattNode(nodeType, uuid, properties, title)
                            }
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 8 + (level * 18)
                            anchors.rightMargin: 8
                            spacing: 8

                            Label {
                                visible: expandable
                                text: expanded ? "▾" : "▸"
                                Layout.preferredWidth: 14
                                font.pixelSize: 12
                                color: AppleTheme.textSecondary
                            }
                            Item { visible: !expandable; Layout.preferredWidth: 14; height: 14 }

                            Label {
                                text: title
                                font.family: AppleTheme.fontSans
                                font.pixelSize: 13
                                font.weight: level === 0 ? Font.DemiBold : Font.Medium
                                color: AppleTheme.textPrimary
                                elide: Text.ElideRight
                            }

                            Label {
                                text: displayUuid ? displayUuid : uuid
                                font.family: AppleTheme.fontMono
                                font.pixelSize: 11
                                color: AppleTheme.textSecondary
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }

                            AppleButton {
                                visible: nodeHover.containsMouse
                                variant: "ghost"
                                implicitHeight: 22
                                font.pixelSize: 10
                                text: qsTr("Copy UUID")
                                onClicked: if (bleManager) bleManager.copyText(fullUuid || displayUuid || uuid)
                            }

                            // Clickable capability pills (replaces redundant static badge + arrow icons)
                            PropActionPill {
                                visible: level === 1 && gattView.canRead(properties)
                                text: "R"
                                tipText: qsTr("Read Characteristic")
                                onClicked: gattView.readNode(nodeType, uuid, properties, title)
                            }
                            PropActionPill {
                                visible: level === 1 && gattView.canWriteReq(properties)
                                text: "W"
                                tipText: qsTr("Write Characteristic (With Response)")
                                onClicked: gattView.openWriteDialog(nodeType, uuid, properties, title)
                            }
                            PropActionPill {
                                visible: level === 1 && gattView.canWriteCmd(properties)
                                text: "WWR"
                                tipText: qsTr("Write Without Response")
                                onClicked: gattView.openWriteDialog(nodeType, uuid, properties, title)
                            }
                            PropActionPill {
                                visible: level === 1 && gattView.canNotify(properties)
                                text: "N"
                                tipText: subscribed && subMode === "Notify" ? qsTr("Disable Notify") : qsTr("Enable Notify")
                                active: subscribed && subMode === "Notify"
                                onClicked: gattView.toggleNotify(false, uuid, nodeType, properties, title)
                            }
                            PropActionPill {
                                visible: level === 1 && gattView.canIndicate(properties)
                                text: "I"
                                tipText: subscribed && subMode === "Indicate" ? qsTr("Disable Indicate") : qsTr("Enable Indicate")
                                active: subscribed && subMode === "Indicate"
                                onClicked: gattView.toggleNotify(true, uuid, nodeType, properties, title)
                            }
                            PropActionPill {
                                visible: level === 2 && gattView.canRead(properties)
                                text: "R"
                                tipText: qsTr("Read Descriptor")
                                onClicked: gattView.readNode(nodeType, uuid, properties, title)
                            }
                            PropActionPill {
                                visible: level === 2 && gattView.canWriteDesc(properties)
                                text: "W"
                                tipText: qsTr("Write Descriptor")
                                onClicked: gattView.openWriteDialog(nodeType, uuid, properties, title)
                            }
                        }
                    }

                    Rectangle {
                        visible: showValue
                        Layout.fillWidth: true
                        Layout.preferredHeight: 26
                        Layout.leftMargin: 26 + (level * 18)
                        Layout.rightMargin: 8
                        radius: 6
                        color: AppleTheme.logBg

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 6
                            spacing: 8

                            Label { text: readbackObj ? readbackObj.timestamp : ""; font.family: AppleTheme.fontMono; font.pixelSize: 10; color: AppleTheme.textTertiary }
                            Label { text: readbackObj ? readbackObj.hex : ""; font.family: AppleTheme.fontMono; font.pixelSize: 11; font.bold: true; color: AppleTheme.accent; elide: Text.ElideRight; Layout.fillWidth: true }
                            Label {
                                visible: readbackObj && readbackObj.ascii !== "" && !/^\.+$/.test(readbackObj.ascii)
                                text: readbackObj ? ("\"" + readbackObj.ascii + "\"") : ""
                                font.family: AppleTheme.fontMono
                                font.pixelSize: 11
                                color: AppleTheme.success
                                elide: Text.ElideRight
                                Layout.maximumWidth: 160
                            }
                            AppleButton {
                                variant: "ghost"
                                implicitHeight: 20
                                font.pixelSize: 10
                                text: qsTr("Copy")
                                onClicked: if (bleManager && readbackObj) bleManager.copyText(readbackObj.hex)
                            }
                        }
                    }
                }
            }

            Label {
                anchors.centerIn: parent
                visible: gattListView.count === 0
                text: {
                    var st = bleManager ? bleManager.connectState : "Disconnected"
                    if (st === "Discovering" || st === "Connected") return qsTr("Discovering GATT services...")
                    if (st === "Connecting") return qsTr("Connecting...")
                    if (st === "Reconnecting") return qsTr("Reconnecting...")
                    if (st === "Ready") return qsTr("No GATT services exposed by this peripheral.")
                    return qsTr("Disconnected — click Reconnect to inspect GATT services.")
                }
                font.pixelSize: 13
                color: AppleTheme.textTertiary
            }
        }
    }
}
