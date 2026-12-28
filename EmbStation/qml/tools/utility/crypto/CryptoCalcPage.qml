import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore
import AppleTheme 1.0
import "qrc:/components"

Page {
    id: cryptoPage

    property alias activeTab: cryptoUiSettings.activeTab // 0=Symmetric, 1=Hash/HMAC, 2=Encoding

    Settings {
        id: cryptoUiSettings
        category: "CryptoTools"
        property int activeTab: 0
    }
    property var encodingResult: ({ ok: true, byteCount: 0, hex: "", hexCompact: "", base64: "", base64Url: "", utf8: "", ascii: "" })

    background: Rectangle { color: AppleTheme.windowBg }

    Timer {
        id: hashDebounceTimer
        interval: 220
        repeat: false
        onTriggered: refreshHashes()
    }

    function scheduleRefreshHashes() {
        hashDebounceTimer.restart()
    }

    function refreshHashes() {
        hashDebounceTimer.stop()
        if (!cryptoCalc) return
        cryptoCalc.computeHashes(
            hashInput.text, hashInputHex.checked,
            hashRangeSeg.currentIndex === 1,
            hashStartField.text, hashEndOrLenField.text,
            hashEndModeSeg.currentIndex === 1,
            hmacKeyField.text, hmacKeyHex.checked
        )
    }

    function refreshEncoding() {
        if (!cryptoCalc) return
        encodingResult = cryptoCalc.convertEncoding(encInput.text, encSrcFormat.currentText)
    }

    function expectedHashMatches(hashMap) {
        var exp = verifyHashField.text.trim().replace(/\s+/g, "").toUpperCase()
        if (exp === "" || !hashMap) return 0 // 0=none, 1=match, -1=mismatch
        var keys = ["md5", "sha1", "sha256", "sha512", "sha3_256", "blake2b_256",
                    "hmac_md5", "hmac_sha1", "hmac_sha256", "hmac_sha512"]
        for (var i = 0; i < keys.length; ++i) {
            var v = (hashMap[keys[i]] || "").toUpperCase()
            if (v !== "" && v === exp)
                return 1
        }
        return -1
    }

    Component.onCompleted: {
        refreshHashes()
        refreshEncoding()
    }

    ScrollView {
        anchors.fill: parent
        contentWidth: availableWidth
        clip: true

        ColumnLayout {
            width: parent.width
            anchors.margins: AppleTheme.pageMargin
            spacing: AppleTheme.sectionGap

            // ── Top Workspace Switcher ────────────────────────
            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: AppleTheme.pageMargin
                Layout.rightMargin: AppleTheme.pageMargin
                spacing: 8

                AppleSegmentedControl {
                    id: tabSeg
                    model: [qsTr("Symmetric Cipher"), qsTr("Hash & HMAC"), qsTr("Base64 & Encoding")]
                    currentIndex: cryptoPage.activeTab
                    onCurrentIndexChanged: cryptoPage.activeTab = currentIndex
                }

                Item { Layout.fillWidth: true }

                Label {
                    visible: cryptoCalc && (cryptoCalc.lastError !== "" || cryptoCalc.statusMessage !== "")
                    text: (cryptoCalc && cryptoCalc.lastError !== "") ? cryptoCalc.lastError : (cryptoCalc ? cryptoCalc.statusMessage : "")
                    font.pixelSize: 12
                    color: (cryptoCalc && cryptoCalc.lastError !== "") ? AppleTheme.danger : AppleTheme.textSecondary
                    elide: Text.ElideRight
                    Layout.maximumWidth: 460
                }
            }

            // ══════════════════════════════════════════════════
            // TAB 0: SYMMETRIC CIPHER (AES / CMAC / SM4 / XXTEA)
            // ══════════════════════════════════════════════════
            ColumnLayout {
                visible: cryptoPage.activeTab === 0
                Layout.fillWidth: true
                Layout.leftMargin: AppleTheme.pageMargin
                Layout.rightMargin: AppleTheme.pageMargin
                spacing: AppleTheme.sectionGap

                AppleCard {
                    Layout.fillWidth: true
                    implicitHeight: cipherConfigCol.implicitHeight + 24
                    border.color: cipherFileDrop.containsDrag ? AppleTheme.accent : AppleTheme.hairline
                    border.width: cipherFileDrop.containsDrag ? 2 : 1
                    color: cipherFileDrop.containsDrag ? AppleTheme.accentTint : AppleTheme.cardBg

                    DropArea {
                        id: cipherFileDrop
                        anchors.fill: parent
                        keys: ["text/uri-list"]
                        onDropped: function(drop) {
                            if (drop.hasUrls && drop.urls.length > 0 && cryptoCalc)
                                cryptoCalc.setCipherFileUrl(String(drop.urls[0]))
                        }
                    }

                    ColumnLayout {
                        id: cipherConfigCol
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 10

                        // Algorithm / Mode / Padding Bar
                        Flow {
                            Layout.fillWidth: true
                            spacing: 10

                            Row {
                                spacing: 6
                                Label { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Algorithm"); font.pixelSize: 12; color: AppleTheme.textSecondary }
                                AppleComboBox {
                                    id: algCombo
                                    width: 126
                                    model: ["AES-128", "AES-192", "AES-256", "AES-CMAC", "SM4", "XXTEA"]
                                    onCurrentTextChanged: {
                                        if (currentText === "SM4" && modeCombo.currentIndex === 2)
                                            modeCombo.currentIndex = 0
                                    }
                                }
                            }

                            Row {
                                visible: algCombo.currentText !== "AES-CMAC" && algCombo.currentText !== "XXTEA"
                                spacing: 6
                                Label { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Mode"); font.pixelSize: 12; color: AppleTheme.textSecondary }
                                AppleComboBox {
                                    id: modeCombo
                                    width: 86
                                    model: algCombo.currentText === "SM4" ? ["ECB", "CBC"] : ["ECB", "CBC", "CTR"]
                                }
                            }

                            Row {
                                visible: algCombo.currentText !== "AES-CMAC" && algCombo.currentText !== "XXTEA" && modeCombo.currentText !== "CTR"
                                spacing: 6
                                Label { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Padding"); font.pixelSize: 12; color: AppleTheme.textSecondary }
                                AppleComboBox {
                                    id: padCombo
                                    width: 96
                                    model: ["PKCS7", "Zero", "None"]
                                }
                            }
                        }

                        // Key Input Row
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Label {
                                Layout.preferredWidth: 58
                                text: qsTr("Key")
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                                color: AppleTheme.textSecondary
                            }
                            AppleTextField {
                                id: keyField
                                Layout.fillWidth: true
                                font.family: AppleTheme.fontMono
                                text: "2B 7E 15 16 28 AE D2 A6 AB F7 15 88 09 CF 4F 3C"
                                placeholderText: qsTr("Enter 16 / 24 / 32 byte key...")
                            }
                            AppleCheckBox { id: keyHexCheck; text: "HEX"; checked: true }
                            AppleButton {
                                variant: "secondary"
                                implicitHeight: 28
                                text: qsTr("Random")
                                onClicked: {
                                    if (!cryptoCalc) return
                                    var len = algCombo.currentText === "AES-256" ? 32 : (algCombo.currentText === "AES-192" ? 24 : 16)
                                    keyHexCheck.checked = true
                                    keyField.text = cryptoCalc.generateRandomHex(len)
                                }
                            }
                        }

                        // IV / Nonce Row (CBC / CTR)
                        RowLayout {
                            visible: (algCombo.currentText !== "AES-CMAC" && algCombo.currentText !== "XXTEA")
                                     && (modeCombo.currentText === "CBC" || modeCombo.currentText === "CTR")
                            Layout.fillWidth: true
                            spacing: 8

                            Label {
                                Layout.preferredWidth: 58
                                text: modeCombo.currentText === "CTR" ? "Nonce" : "IV"
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                                color: AppleTheme.textSecondary
                            }
                            AppleTextField {
                                id: ivField
                                Layout.fillWidth: true
                                font.family: AppleTheme.fontMono
                                text: "00 01 02 03 04 05 06 07 08 09 0A 0B 0C 0D 0E 0F"
                                placeholderText: "16-byte IV / Nonce..."
                            }
                            AppleCheckBox { id: ivHexCheck; text: "HEX"; checked: true }
                            AppleButton {
                                variant: "secondary"
                                implicitHeight: 28
                                text: qsTr("Zero")
                                onClicked: { ivHexCheck.checked = true; ivField.text = "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00" }
                            }
                            AppleButton {
                                variant: "secondary"
                                implicitHeight: 28
                                text: qsTr("Random")
                                onClicked: { ivHexCheck.checked = true; ivField.text = cryptoCalc.generateRandomHex(16) }
                            }
                        }

                        // Input Header (Text/HEX OR Choose/Drag File)
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Label {
                                text: (cryptoCalc && cryptoCalc.cipherFileName !== "")
                                      ? (qsTr("File") + ": " + cryptoCalc.cipherFileName + "  (" + cryptoCalc.cipherFileSizeText + ")")
                                      : qsTr("Input Data (or drag & drop a file here)")
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                                color: (cryptoCalc && cryptoCalc.cipherFileName !== "") ? AppleTheme.accent : AppleTheme.textSecondary
                                Layout.fillWidth: true
                                elide: Text.ElideMiddle
                            }

                            AppleCheckBox {
                                id: cipherInputHex
                                visible: !cryptoCalc || cryptoCalc.cipherFileName === ""
                                text: qsTr("HEX Input")
                                checked: true
                            }

                            AppleButton {
                                variant: "secondary"
                                implicitHeight: 28
                                text: qsTr("Choose File...")
                                onClicked: if (cryptoCalc) cryptoCalc.pickCipherFile()
                            }

                            AppleButton {
                                visible: cryptoCalc && cryptoCalc.cipherFileName !== ""
                                variant: "secondary"
                                implicitHeight: 28
                                text: qsTr("Back to Text")
                                onClicked: if (cryptoCalc) cryptoCalc.clearCipherFile()
                            }
                        }

                        // File Range Controls (shown when a file is selected for Cipher / MAC)
                        Rectangle {
                            visible: cryptoCalc && cryptoCalc.cipherFileName !== ""
                            Layout.fillWidth: true
                            implicitHeight: cipherRangeFlow.implicitHeight + 16
                            radius: AppleTheme.radiusMd
                            color: AppleTheme.surfaceSubtle

                            Flow {
                                id: cipherRangeFlow
                                anchors.fill: parent
                                anchors.margins: 8
                                spacing: 8

                                AppleSegmentedControl {
                                    id: cipherRangeSeg
                                    model: [qsTr("Full File"), qsTr("Byte Range")]
                                    currentIndex: 0
                                }

                                Row {
                                    visible: cipherRangeSeg.currentIndex === 1
                                    spacing: 6
                                    Label { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Start"); font.pixelSize: 11; color: AppleTheme.textSecondary }
                                    AppleTextField {
                                        id: cipherStartField
                                        width: 108
                                        implicitHeight: 28
                                        font.family: AppleTheme.fontMono
                                        font.pixelSize: 11
                                        text: "0x0"
                                        placeholderText: "0x0 or dec"
                                    }
                                }

                                AppleSegmentedControl {
                                    id: cipherEndModeSeg
                                    visible: cipherRangeSeg.currentIndex === 1
                                    model: [qsTr("Length"), qsTr("End (excl)")]
                                    currentIndex: 0
                                }

                                AppleTextField {
                                    id: cipherEndOrLenField
                                    visible: cipherRangeSeg.currentIndex === 1
                                    width: 118
                                    implicitHeight: 28
                                    font.family: AppleTheme.fontMono
                                    font.pixelSize: 11
                                    text: ""
                                    placeholderText: cipherEndModeSeg.currentIndex === 1 ? "EOF (0x... / dec)" : "All (0x... / dec)"
                                }

                                AppleBadge {
                                    tone: "accent"
                                    text: cryptoCalc
                                          ? cryptoCalc.describeRange(cryptoCalc.cipherFileSize,
                                                                     cipherRangeSeg.currentIndex === 1,
                                                                     cipherStartField.text,
                                                                     cipherEndOrLenField.text,
                                                                     cipherEndModeSeg.currentIndex === 1)
                                          : ""
                                }
                            }
                        }

                        // Text/HEX Input Box (hidden when File Mode is active)
                        Rectangle {
                            visible: !cryptoCalc || cryptoCalc.cipherFileName === ""
                            Layout.fillWidth: true
                            Layout.preferredHeight: 84
                            radius: AppleTheme.radiusMd
                            color: AppleTheme.inputBg
                            border.color: cipherInputArea.activeFocus ? AppleTheme.accent : AppleTheme.border
                            border.width: cipherInputArea.activeFocus ? 1.5 : 1

                            ScrollView {
                                anchors.fill: parent
                                anchors.margins: 8
                                clip: true
                                TextArea {
                                    id: cipherInputArea
                                    text: "6B C1 BE E2 2E 40 9F 96 E9 3D 7E 11 73 93 17 2A"
                                    placeholderText: cipherInputHex.checked ? "HEX bytes, e.g. 01 02 03 04..." : "UTF-8 plaintext..."
                                    placeholderTextColor: AppleTheme.textTertiary
                                    color: AppleTheme.textPrimary
                                    font.family: AppleTheme.fontMono
                                    font.pixelSize: 12
                                    wrapMode: TextEdit.Wrap
                                    background: null
                                    selectionColor: AppleTheme.accent
                                    selectedTextColor: AppleTheme.accentOnFill
                                    ContextMenu.menu: AppleTextContextMenu { editor: cipherInputArea }
                                }
                            }
                        }

                        // Action Buttons
                        Flow {
                            Layout.fillWidth: true
                            spacing: 8

                            AppleButton {
                                variant: "primary"
                                text: algCombo.currentText === "AES-CMAC" ? qsTr("Compute CMAC") : qsTr("Encrypt")
                                onClicked: if (cryptoCalc) cryptoCalc.runCipher(
                                    true, algCombo.currentText, modeCombo.currentText, padCombo.currentText,
                                    cipherInputArea.text, cipherInputHex.checked,
                                    cipherRangeSeg.currentIndex === 1, cipherStartField.text,
                                    cipherEndOrLenField.text, cipherEndModeSeg.currentIndex === 1,
                                    keyField.text, keyHexCheck.checked,
                                    ivField.text, ivHexCheck.checked
                                )
                            }
                            AppleButton {
                                visible: algCombo.currentText !== "AES-CMAC"
                                variant: "tinted"
                                text: qsTr("Decrypt")
                                onClicked: if (cryptoCalc) cryptoCalc.runCipher(
                                    false, algCombo.currentText, modeCombo.currentText, padCombo.currentText,
                                    cipherInputArea.text, cipherInputHex.checked,
                                    cipherRangeSeg.currentIndex === 1, cipherStartField.text,
                                    cipherEndOrLenField.text, cipherEndModeSeg.currentIndex === 1,
                                    keyField.text, keyHexCheck.checked,
                                    ivField.text, ivHexCheck.checked
                                )
                            }
                            AppleButton {
                                variant: "secondary"
                                text: qsTr("Output → Input")
                                enabled: cryptoCalc && cryptoCalc.cipherOutputHex !== "" && !cryptoCalc.cipherOutputTruncated
                                onClicked: {
                                    cryptoCalc.clearCipherFile()
                                    cipherInputHex.checked = true
                                    cipherInputArea.text = cryptoCalc.cipherOutputHex
                                }
                            }
                            AppleButton {
                                variant: "secondary"
                                text: qsTr("Save File...")
                                enabled: cryptoCalc && cryptoCalc.cipherOutputBytes > 0
                                onClicked: if (cryptoCalc) cryptoCalc.saveCipherOutputToFile()
                            }
                            AppleBadge {
                                visible: cryptoCalc && cryptoCalc.cipherOutputBytes > 0
                                tone: "neutral"
                                text: (cryptoCalc ? cryptoCalc.cipherOutputBytes : 0) + " " + qsTr("bytes")
                            }
                        }
                    }
                }

                // Output Result Card
                AppleCard {
                    Layout.fillWidth: true
                    implicitHeight: cipherOutCol.implicitHeight + 24

                    ColumnLayout {
                        id: cipherOutCol
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 10

                        Label {
                            text: qsTr("RESULT")
                            font.pixelSize: 10
                            font.weight: Font.DemiBold
                            font.letterSpacing: 0.8
                            color: AppleTheme.textTertiary
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Label { Layout.preferredWidth: 64; text: "HEX"; font.pixelSize: 12; color: AppleTheme.textSecondary }
                            AppleTextField {
                                Layout.fillWidth: true
                                readOnly: true
                                font.family: AppleTheme.fontMono
                                text: cryptoCalc ? cryptoCalc.cipherOutputHex : ""
                            }
                            AppleButton {
                                variant: "secondary"
                                implicitHeight: 28
                                text: qsTr("Copy")
                                enabled: cryptoCalc && cryptoCalc.cipherOutputHex !== "" && !cryptoCalc.cipherOutputTruncated
                                ToolTip.visible: hovered && cryptoCalc && cryptoCalc.cipherOutputTruncated
                                ToolTip.text: qsTr("Output > 16 KB (preview truncated) — use Save File...")
                                onClicked: if (cryptoCalc) cryptoCalc.copyText(cryptoCalc.cipherOutputHex)
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Label { Layout.preferredWidth: 64; text: "Base64"; font.pixelSize: 12; color: AppleTheme.textSecondary }
                            AppleTextField {
                                Layout.fillWidth: true
                                readOnly: true
                                font.family: AppleTheme.fontMono
                                text: cryptoCalc ? cryptoCalc.cipherOutputBase64 : ""
                            }
                            AppleButton {
                                variant: "secondary"
                                implicitHeight: 28
                                text: qsTr("Copy")
                                enabled: cryptoCalc && cryptoCalc.cipherOutputBase64 !== "" && !cryptoCalc.cipherOutputTruncated
                                ToolTip.visible: hovered && cryptoCalc && cryptoCalc.cipherOutputTruncated
                                ToolTip.text: qsTr("Output > 16 KB (preview truncated) — use Save File...")
                                onClicked: if (cryptoCalc) cryptoCalc.copyText(cryptoCalc.cipherOutputBase64)
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Label { Layout.preferredWidth: 64; text: "ASCII"; font.pixelSize: 12; color: AppleTheme.textSecondary }
                            AppleTextField {
                                Layout.fillWidth: true
                                readOnly: true
                                font.family: AppleTheme.fontMono
                                text: cryptoCalc ? cryptoCalc.cipherOutputUtf8 : ""
                            }
                            AppleButton {
                                variant: "secondary"
                                implicitHeight: 28
                                text: qsTr("Copy")
                                enabled: cryptoCalc && cryptoCalc.cipherOutputUtf8 !== "" && !cryptoCalc.cipherOutputTruncated
                                ToolTip.visible: hovered && cryptoCalc && cryptoCalc.cipherOutputTruncated
                                ToolTip.text: qsTr("Output > 16 KB (preview truncated) — use Save File...")
                                onClicked: if (cryptoCalc) cryptoCalc.copyText(cryptoCalc.cipherOutputUtf8)
                            }
                        }
                    }
                }
            }

            // ══════════════════════════════════════════════════
            // TAB 1: HASH & HMAC (TEXT / HEX / FILE + BYTE RANGE)
            // ══════════════════════════════════════════════════
            ColumnLayout {
                visible: cryptoPage.activeTab === 1
                Layout.fillWidth: true
                Layout.leftMargin: AppleTheme.pageMargin
                Layout.rightMargin: AppleTheme.pageMargin
                spacing: AppleTheme.sectionGap

                AppleCard {
                    Layout.fillWidth: true
                    implicitHeight: hashInCol.implicitHeight + 24
                    border.color: hashFileDrop.containsDrag ? AppleTheme.accent : AppleTheme.hairline
                    border.width: hashFileDrop.containsDrag ? 2 : 1
                    color: hashFileDrop.containsDrag ? AppleTheme.accentTint : AppleTheme.cardBg

                    DropArea {
                        id: hashFileDrop
                        anchors.fill: parent
                        keys: ["text/uri-list"]
                        onDropped: function(drop) {
                            if (drop.hasUrls && drop.urls.length > 0 && cryptoCalc) {
                                cryptoCalc.hashFileUrl(
                                    String(drop.urls[0]),
                                    hashRangeSeg.currentIndex === 1,
                                    hashStartField.text, hashEndOrLenField.text,
                                    hashEndModeSeg.currentIndex === 1,
                                    hmacKeyField.text, hmacKeyHex.checked
                                )
                            }
                        }
                    }

                    ColumnLayout {
                        id: hashInCol
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Label {
                                text: (cryptoCalc && cryptoCalc.hashedFileName !== "")
                                      ? (qsTr("File") + ": " + cryptoCalc.hashedFileName + "  (" + cryptoCalc.hashedFileSizeText + ")")
                                      : qsTr("Input Data (or drag & drop any file here)")
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                                color: (cryptoCalc && cryptoCalc.hashedFileName !== "") ? AppleTheme.accent : AppleTheme.textSecondary
                                Layout.fillWidth: true
                                elide: Text.ElideMiddle
                            }

                            AppleCheckBox {
                                id: hashInputHex
                                visible: !cryptoCalc || cryptoCalc.hashedFileName === ""
                                text: "HEX"
                                onToggled: refreshHashes()
                            }

                            AppleButton {
                                variant: "secondary"
                                implicitHeight: 28
                                text: qsTr("Choose File...")
                                onClicked: if (cryptoCalc) cryptoCalc.pickAndHashFile(
                                    hashRangeSeg.currentIndex === 1,
                                    hashStartField.text, hashEndOrLenField.text,
                                    hashEndModeSeg.currentIndex === 1,
                                    hmacKeyField.text, hmacKeyHex.checked
                                )
                            }

                            AppleButton {
                                visible: cryptoCalc && cryptoCalc.hashedFileName !== ""
                                variant: "secondary"
                                implicitHeight: 28
                                text: qsTr("Back to Text")
                                onClicked: { if (cryptoCalc) cryptoCalc.clearFileHash(); refreshHashes() }
                            }
                        }

                        // File Range Controls for Hash & HMAC
                        Rectangle {
                            visible: cryptoCalc && cryptoCalc.hashedFileName !== ""
                            Layout.fillWidth: true
                            implicitHeight: hashRangeFlow.implicitHeight + 16
                            radius: AppleTheme.radiusMd
                            color: AppleTheme.surfaceSubtle

                            Flow {
                                id: hashRangeFlow
                                anchors.fill: parent
                                anchors.margins: 8
                                spacing: 8

                                AppleSegmentedControl {
                                    id: hashRangeSeg
                                    model: [qsTr("Full File"), qsTr("Byte Range")]
                                    currentIndex: 0
                                    onCurrentIndexChanged: refreshHashes()
                                }

                                Row {
                                    visible: hashRangeSeg.currentIndex === 1
                                    spacing: 6
                                    Label { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Start"); font.pixelSize: 11; color: AppleTheme.textSecondary }
                                    AppleTextField {
                                        id: hashStartField
                                        width: 108
                                        implicitHeight: 28
                                        font.family: AppleTheme.fontMono
                                        font.pixelSize: 11
                                        text: "0x0"
                                        placeholderText: "0x0 or dec"
                                        onEditingFinished: refreshHashes()
                                    }
                                }

                                AppleSegmentedControl {
                                    id: hashEndModeSeg
                                    visible: hashRangeSeg.currentIndex === 1
                                    model: [qsTr("Length"), qsTr("End (excl)")]
                                    currentIndex: 0
                                    onCurrentIndexChanged: refreshHashes()
                                }

                                AppleTextField {
                                    id: hashEndOrLenField
                                    visible: hashRangeSeg.currentIndex === 1
                                    width: 118
                                    implicitHeight: 28
                                    font.family: AppleTheme.fontMono
                                    font.pixelSize: 11
                                    text: ""
                                    placeholderText: hashEndModeSeg.currentIndex === 1 ? "EOF (0x... / dec)" : "All (0x... / dec)"
                                    onEditingFinished: refreshHashes()
                                }

                                AppleButton {
                                    visible: hashRangeSeg.currentIndex === 1
                                    variant: "primary"
                                    implicitHeight: 28
                                    text: qsTr("Compute")
                                    onClicked: refreshHashes()
                                }

                                AppleBadge {
                                    tone: "accent"
                                    text: cryptoCalc
                                          ? cryptoCalc.describeRange(cryptoCalc.hashedFileSize,
                                                                     hashRangeSeg.currentIndex === 1,
                                                                     hashStartField.text,
                                                                     hashEndOrLenField.text,
                                                                     hashEndModeSeg.currentIndex === 1)
                                          : ""
                                }
                            }
                        }

                        Rectangle {
                            visible: !cryptoCalc || cryptoCalc.hashedFileName === ""
                            Layout.fillWidth: true
                            Layout.preferredHeight: 74
                            radius: AppleTheme.radiusMd
                            color: AppleTheme.inputBg
                            border.color: hashInput.activeFocus ? AppleTheme.accent : AppleTheme.border
                            border.width: hashInput.activeFocus ? 1.5 : 1

                            ScrollView {
                                anchors.fill: parent
                                anchors.margins: 8
                                clip: true
                                TextArea {
                                    id: hashInput
                                    text: "EmbStation"
                                    placeholderText: hashInputHex.checked ? "HEX bytes..." : "Type text or drag & drop a firmware file..."
                                    placeholderTextColor: AppleTheme.textTertiary
                                    color: AppleTheme.textPrimary
                                    font.family: AppleTheme.fontMono
                                    font.pixelSize: 12
                                    wrapMode: TextEdit.Wrap
                                    background: null
                                    ContextMenu.menu: AppleTextContextMenu { editor: hashInput }
                                    onTextChanged: scheduleRefreshHashes()
                                }
                            }
                        }

                        // Optional HMAC Key + Expected Hash Verifier
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Label { Layout.preferredWidth: 74; text: qsTr("HMAC Key"); font.pixelSize: 12; color: AppleTheme.textSecondary }
                            AppleTextField {
                                id: hmacKeyField
                                Layout.fillWidth: true
                                font.family: AppleTheme.fontMono
                                placeholderText: qsTr("Optional secret key for HMAC-MD5 / SHA1 / SHA256 / SHA512...")
                                onTextChanged: scheduleRefreshHashes()
                            }
                            AppleCheckBox { id: hmacKeyHex; text: "HEX"; onToggled: refreshHashes() }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Label { Layout.preferredWidth: 74; text: qsTr("Verify Hash"); font.pixelSize: 12; color: AppleTheme.textSecondary }
                            AppleTextField {
                                id: verifyHashField
                                Layout.fillWidth: true
                                font.family: AppleTheme.fontMono
                                placeholderText: qsTr("Paste expected digest to verify match...")
                            }
                            AppleBadge {
                                readonly property int matchState: expectedHashMatches(cryptoCalc ? cryptoCalc.hashResults : null)
                                visible: matchState !== 0
                                tone: matchState === 1 ? "success" : "danger"
                                text: matchState === 1 ? qsTr("✓ MATCH") : qsTr("✕ MISMATCH")
                            }
                        }
                    }
                }

                // Digest Results Card
                AppleCard {
                    Layout.fillWidth: true
                    implicitHeight: digestCol.implicitHeight + 24

                    ColumnLayout {
                        id: digestCol
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 8

                        Repeater {
                            model: [
                                { label: "MD5", key: "md5" },
                                { label: "SHA-1", key: "sha1" },
                                { label: "SHA-256", key: "sha256" },
                                { label: "SHA-512", key: "sha512" },
                                { label: "SHA3-256", key: "sha3_256" },
                                { label: "BLAKE2b-256", key: "blake2b_256" },
                                { label: "HMAC-MD5", key: "hmac_md5" },
                                { label: "HMAC-SHA1", key: "hmac_sha1" },
                                { label: "HMAC-SHA256", key: "hmac_sha256" },
                                { label: "HMAC-SHA512", key: "hmac_sha512" }
                            ]

                            delegate: RowLayout {
                                readonly property string val: (cryptoCalc && cryptoCalc.hashResults && cryptoCalc.hashResults[modelData.key])
                                                              ? String(cryptoCalc.hashResults[modelData.key]) : ""
                                visible: !modelData.key.startsWith("hmac_") || val !== ""
                                Layout.fillWidth: true
                                spacing: 8

                                Label {
                                    Layout.preferredWidth: 96
                                    text: modelData.label
                                    font.pixelSize: 11
                                    font.weight: Font.DemiBold
                                    color: modelData.key.startsWith("hmac_") ? AppleTheme.accent : AppleTheme.textSecondary
                                }
                                AppleTextField {
                                    Layout.fillWidth: true
                                    implicitHeight: 28
                                    readOnly: true
                                    font.family: AppleTheme.fontMono
                                    font.pixelSize: 11
                                    text: val
                                }
                                AppleButton {
                                    variant: "secondary"
                                    implicitHeight: 26
                                    text: qsTr("Copy")
                                    enabled: val !== ""
                                    onClicked: if (cryptoCalc) cryptoCalc.copyText(val)
                                }
                            }
                        }
                    }
                }
            }

            // ══════════════════════════════════════════════════
            // TAB 2: BASE64 / BASE64URL / HEX / UTF-8 CONVERTER
            // ══════════════════════════════════════════════════
            ColumnLayout {
                visible: cryptoPage.activeTab === 2
                Layout.fillWidth: true
                Layout.leftMargin: AppleTheme.pageMargin
                Layout.rightMargin: AppleTheme.pageMargin
                spacing: AppleTheme.sectionGap

                AppleCard {
                    Layout.fillWidth: true
                    implicitHeight: encCol.implicitHeight + 24

                    ColumnLayout {
                        id: encCol
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Label { text: qsTr("Source Format"); font.pixelSize: 12; color: AppleTheme.textSecondary }
                            AppleComboBox {
                                id: encSrcFormat
                                Layout.preferredWidth: 120
                                model: ["UTF-8", "HEX", "Base64", "Base64URL"]
                                onCurrentTextChanged: refreshEncoding()
                            }
                            Item { Layout.fillWidth: true }
                            AppleBadge {
                                tone: encodingResult.ok ? "neutral" : "danger"
                                text: encodingResult.ok ? ((encodingResult.byteCount || 0) + " " + qsTr("bytes")) : (encodingResult.error || qsTr("Invalid"))
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 80
                            radius: AppleTheme.radiusMd
                            color: AppleTheme.inputBg
                            border.color: encInput.activeFocus ? AppleTheme.accent : AppleTheme.border
                            border.width: encInput.activeFocus ? 1.5 : 1

                            ScrollView {
                                anchors.fill: parent
                                anchors.margins: 8
                                clip: true
                                TextArea {
                                    id: encInput
                                    text: "Hello MCU!"
                                    color: AppleTheme.textPrimary
                                    font.family: AppleTheme.fontMono
                                    font.pixelSize: 12
                                    wrapMode: TextEdit.Wrap
                                    background: null
                                    ContextMenu.menu: AppleTextContextMenu { editor: encInput }
                                    onTextChanged: refreshEncoding()
                                }
                            }
                        }

                        Repeater {
                            model: [
                                { label: "HEX (Spaced)", key: "hex" },
                                { label: "HEX (Compact)", key: "hexCompact" },
                                { label: "Base64", key: "base64" },
                                { label: "Base64URL", key: "base64Url" },
                                { label: "UTF-8", key: "utf8" }
                            ]
                            delegate: RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Label { Layout.preferredWidth: 100; text: modelData.label; font.pixelSize: 11; color: AppleTheme.textSecondary }
                                AppleTextField {
                                    Layout.fillWidth: true
                                    implicitHeight: 28
                                    readOnly: true
                                    font.family: AppleTheme.fontMono
                                    font.pixelSize: 11
                                    text: (encodingResult && encodingResult[modelData.key]) ? String(encodingResult[modelData.key]) : ""
                                }
                                AppleButton {
                                    variant: "secondary"
                                    implicitHeight: 26
                                    text: qsTr("Copy")
                                    enabled: !!(encodingResult && encodingResult[modelData.key])
                                    onClicked: if (cryptoCalc) cryptoCalc.copyText(String(encodingResult[modelData.key]))
                                }
                            }
                        }
                    }
                }
            }

            Item { Layout.preferredHeight: 12 }
        }
    }
}
