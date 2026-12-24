import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import AppleTheme 1.0
import "qrc:/components"

AppleFloatingPanel {
    id: fftPanel

    property var scope
    property int targetChannelIdx: -1
    property string targetChannelName: ""
    property bool visibleOnly: true
    property bool useHann: true
    property bool useRemoveDc: true
    property var fftData: null
    property real hoverX: -1

    title: qsTr("FFT Spectrum")
    subtitle: targetChannelName
    minPanelWidth: 400
    minPanelHeight: 280
    defaultWidth: 640
    defaultHeight: 420
    defaultRightMargin: 44
    defaultBottomMargin: 44
    idleOpacity: 1.0

    function formatNum(v) {
        if (v === undefined || v === null || isNaN(v)) return "—"
        var a = Math.abs(v)
        if (a === 0) return "0"
        if (a >= 10000 || a < 0.001) return v.toExponential(3)
        return Number(v.toFixed(4)).toString()
    }

    function openForChannel(chIdx, chName) {
        targetChannelIdx = chIdx
        targetChannelName = chName || ""
        recompute()
    }

    function recompute() {
        if (!scope || targetChannelIdx < 0) return
        fftData = scope.computeChannelFft(targetChannelIdx, visibleOnly, useHann, useRemoveDc)
        fftCanvas.requestPaint()
    }

    Component.onCompleted: {
        if (targetChannelIdx >= 0)
            recompute()
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 10
        spacing: 6

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            AppleSegmentedControl {
                model: [qsTr("Visible X"), qsTr("Full Buffer")]
                currentIndex: fftPanel.visibleOnly ? 0 : 1
                onSelected: function(idx) {
                    fftPanel.visibleOnly = (idx === 0)
                    fftPanel.recompute()
                }
            }
            AppleCheckBox {
                text: "Hann"
                checked: fftPanel.useHann
                onToggled: { fftPanel.useHann = checked; fftPanel.recompute() }
            }
            AppleCheckBox {
                text: "−DC"
                checked: fftPanel.useRemoveDc
                onToggled: { fftPanel.useRemoveDc = checked; fftPanel.recompute() }
            }
            Item { Layout.fillWidth: true }
            AppleButton {
                variant: "primary"
                implicitHeight: 26
                font.pixelSize: 11
                text: qsTr("Recompute")
                onClicked: fftPanel.recompute()
            }
        }

        Flow {
            Layout.fillWidth: true
            spacing: 6
            visible: fftPanel.fftData && fftPanel.fftData.ok
            AppleBadge {
                tone: "neutral"
                text: (fftPanel.fftData && fftPanel.fftData.ok)
                      ? ("Fs " + Number(fftPanel.fftData.fsHz).toFixed(1) + " Hz · Δf "
                         + Number(fftPanel.fftData.dfHz).toFixed(3) + " Hz · N=" + fftPanel.fftData.sampleCount)
                      : ""
            }
            Repeater {
                model: (fftPanel.fftData && fftPanel.fftData.peaks) ? fftPanel.fftData.peaks : []
                delegate: AppleBadge {
                    tone: index === 0 ? "accent" : "neutral"
                    text: "#" + (index + 1) + " " + Number(modelData.freqHz).toFixed(2) + " Hz (" + fftPanel.formatNum(modelData.amp) + ")"
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: AppleTheme.radiusSm
            color: AppleTheme.surfaceSubtle
            border.width: 1
            border.color: AppleTheme.hairline

            Canvas {
                id: fftCanvas
                anchors.fill: parent
                anchors.margins: 4

                onPaint: {
                    var ctx = getContext("2d")
                    ctx.clearRect(0, 0, width, height)
                    var padL = 52, padR = 14, padT = 16, padB = 24
                    var pw = Math.max(10, width - padL - padR)
                    var ph = Math.max(10, height - padT - padB)
                    var d = fftPanel.fftData
                    if (!d || !d.ok || !d.freqs || d.freqs.length < 2) {
                        ctx.fillStyle = AppleTheme.textTertiary
                        ctx.font = "12px sans-serif"
                        ctx.textAlign = "center"
                        ctx.fillText((d && d.error) ? d.error : qsTr("Click Recompute to run FFT"), width / 2, height / 2)
                        return
                    }

                    var freqs = d.freqs, amps = d.amps
                    var maxF = freqs[freqs.length - 1] || 1
                    var maxA = 0
                    for (var i = 0; i < amps.length; ++i) if (amps[i] > maxA) maxA = amps[i]
                    if (maxA <= 0) maxA = 1

                    ctx.strokeStyle = AppleTheme.hairline; ctx.lineWidth = 1
                    ctx.fillStyle = AppleTheme.textTertiary; ctx.font = "10px Consolas, monospace"
                    for (var gy = 0; gy <= 4; ++gy) {
                        var y = padT + ph * gy / 4
                        ctx.beginPath(); ctx.moveTo(padL, y); ctx.lineTo(padL + pw, y); ctx.stroke()
                        ctx.textAlign = "right"
                        ctx.fillText(fftPanel.formatNum(maxA * (1 - gy / 4)), padL - 6, y + 3)
                    }
                    for (var gx = 0; gx <= 5; ++gx) {
                        var x = padL + pw * gx / 5
                        ctx.beginPath(); ctx.moveTo(x, padT); ctx.lineTo(x, padT + ph); ctx.stroke()
                        ctx.textAlign = "center"
                        ctx.fillText((maxF * gx / 5).toFixed(1) + "Hz", x, padT + ph + 15)
                    }

                    ctx.beginPath(); ctx.strokeStyle = AppleTheme.accent; ctx.lineWidth = 1.6
                    for (var k = 0; k < freqs.length; ++k) {
                        var px = padL + (freqs[k] / maxF) * pw
                        var py = padT + ph - (amps[k] / maxA) * ph
                        if (k === 0) ctx.moveTo(px, py); else ctx.lineTo(px, py)
                    }
                    ctx.stroke()

                    if (fftPanel.hoverX >= padL && fftPanel.hoverX <= padL + pw) {
                        var idx = Math.max(0, Math.min(freqs.length - 1, Math.round(((fftPanel.hoverX - padL) / pw) * (freqs.length - 1))))
                        var hx = padL + (freqs[idx] / maxF) * pw
                        var hy = padT + ph - (amps[idx] / maxA) * ph
                        ctx.strokeStyle = AppleTheme.danger; ctx.lineWidth = 1
                        ctx.beginPath(); ctx.moveTo(hx, padT); ctx.lineTo(hx, padT + ph); ctx.stroke()
                        ctx.fillStyle = AppleTheme.danger; ctx.beginPath(); ctx.arc(hx, hy, 3.5, 0, Math.PI * 2); ctx.fill()
                        ctx.fillStyle = AppleTheme.textPrimary
                        ctx.textAlign = hx > padL + pw * 0.65 ? "right" : "left"
                        ctx.fillText(Number(freqs[idx]).toFixed(2) + " Hz | " + fftPanel.formatNum(amps[idx]),
                                     hx + (hx > padL + pw * 0.65 ? -8 : 8), padT + 12)
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    hoverEnabled: true
                    onPositionChanged: function(m) { fftPanel.hoverX = m.x; fftCanvas.requestPaint() }
                    onExited: { fftPanel.hoverX = -1; fftCanvas.requestPaint() }
                }
            }
        }
    }
}
