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
    property real dataMaxF: 1.0
    property real dataMaxA: 1.0
    property real viewFMin: 0.0
    property real viewFMax: 1.0
    property real viewAMax: 1.0
    property bool hasCustomView: false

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

    function resetView() {
        viewFMin = 0.0
        viewFMax = Math.max(1e-6, dataMaxF)
        viewAMax = Math.max(1e-9, dataMaxA)
        hasCustomView = false
        fftCanvas.requestPaint()
    }

    function openForChannel(chIdx, chName) {
        var changed = (targetChannelIdx !== chIdx)
        targetChannelIdx = chIdx
        targetChannelName = chName || ""
        if (changed)
            hasCustomView = false
        recompute()
    }

    function recompute() {
        if (!scope || targetChannelIdx < 0) return
        fftData = scope.computeChannelFft(targetChannelIdx, visibleOnly, useHann, useRemoveDc)
        if (fftData && fftData.ok && fftData.freqs && fftData.freqs.length >= 2) {
            var freqs = fftData.freqs
            var amps = fftData.amps
            var mf = freqs[freqs.length - 1] || 1.0
            var ma = 0.0
            for (var i = 0; i < amps.length; ++i) {
                if (amps[i] > ma) ma = amps[i]
            }
            if (ma <= 0) ma = 1.0
            dataMaxF = mf
            dataMaxA = ma
            if (!hasCustomView || viewFMax <= viewFMin || viewFMin >= mf) {
                viewFMin = 0.0
                viewFMax = mf
                viewAMax = ma
                hasCustomView = false
            } else {
                viewFMin = Math.max(0.0, Math.min(viewFMin, mf * 0.99))
                viewFMax = Math.max(viewFMin + 1e-6, Math.min(viewFMax, mf))
            }
        }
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
                variant: "secondary"
                implicitHeight: 26
                font.pixelSize: 11
                text: qsTr("Fit")
                enabled: fftPanel.hasCustomView
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Reset frequency & amplitude zoom (or double-click chart)")
                onClicked: fftPanel.resetView()
            }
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

                readonly property real padL: 54
                readonly property real padR: 14
                readonly property real padT: 18
                readonly property real padB: 24

                onWidthChanged: requestPaint()
                onHeightChanged: requestPaint()

                onPaint: {
                    var ctx = getContext("2d")
                    ctx.clearRect(0, 0, width, height)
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
                    var f0 = fftPanel.viewFMin
                    var f1 = Math.max(f0 + 1e-6, fftPanel.viewFMax)
                    var fSpan = f1 - f0
                    var maxA = Math.max(1e-9, fftPanel.viewAMax)

                    ctx.strokeStyle = AppleTheme.hairline; ctx.lineWidth = 1
                    ctx.fillStyle = AppleTheme.textTertiary; ctx.font = "10px Consolas, monospace"
                    for (var gy = 0; gy <= 4; ++gy) {
                        var y = padT + ph * gy / 4
                        ctx.beginPath(); ctx.moveTo(padL, y); ctx.lineTo(padL + pw, y); ctx.stroke()
                        ctx.textAlign = "right"
                        ctx.fillText(fftPanel.formatNum(maxA * (1 - gy / 4)), padL - 6, y + 3)
                    }
                    var fDec = fSpan < 10 ? 2 : (fSpan < 100 ? 1 : 1)
                    for (var gx = 0; gx <= 5; ++gx) {
                        var x = padL + pw * gx / 5
                        ctx.beginPath(); ctx.moveTo(x, padT); ctx.lineTo(x, padT + ph); ctx.stroke()
                        ctx.textAlign = "center"
                        ctx.fillText((f0 + fSpan * gx / 5).toFixed(fDec) + "Hz", x, padT + ph + 15)
                    }

                    // Binary search visible bin range for crisp, fast zoomed rendering
                    var n = freqs.length
                    var lo = 0, hi = n - 1
                    while (lo < hi) {
                        var mid = (lo + hi) >> 1
                        if (freqs[mid] < f0) lo = mid + 1; else hi = mid
                    }
                    var iStart = Math.max(0, lo - 1)
                    lo = iStart; hi = n - 1
                    while (lo < hi) {
                        var mid2 = (lo + hi) >> 1
                        if (freqs[mid2] < f1) lo = mid2 + 1; else hi = mid2
                    }
                    var iEnd = Math.min(n - 1, lo + 1)

                    ctx.save()
                    ctx.beginPath()
                    ctx.rect(padL, padT, pw, ph)
                    ctx.clip()

                    ctx.beginPath(); ctx.strokeStyle = AppleTheme.accent; ctx.lineWidth = 1.6
                    for (var k = iStart; k <= iEnd; ++k) {
                        var px = padL + ((freqs[k] - f0) / fSpan) * pw
                        var py = padT + ph - (amps[k] / maxA) * ph
                        if (k === iStart) ctx.moveTo(px, py); else ctx.lineTo(px, py)
                    }
                    ctx.stroke()

                    if (fftPanel.hoverX >= padL && fftPanel.hoverX <= padL + pw) {
                        var targetF = f0 + ((fftPanel.hoverX - padL) / pw) * fSpan
                        // Binary search nearest FFT bin to hovered frequency
                        var bl = iStart, bh = iEnd
                        while (bl < bh) {
                            var bm = (bl + bh) >> 1
                            if (freqs[bm] < targetF) bl = bm + 1; else bh = bm
                        }
                        var idx = bl
                        if (idx > 0 && Math.abs(freqs[idx - 1] - targetF) < Math.abs(freqs[idx] - targetF))
                            idx = idx - 1
                        var hx = padL + ((freqs[idx] - f0) / fSpan) * pw
                        var hy = Math.max(padT, Math.min(padT + ph, padT + ph - (amps[idx] / maxA) * ph))
                        ctx.strokeStyle = AppleTheme.danger; ctx.lineWidth = 1
                        ctx.beginPath(); ctx.moveTo(hx, padT); ctx.lineTo(hx, padT + ph); ctx.stroke()
                        ctx.fillStyle = AppleTheme.danger; ctx.beginPath(); ctx.arc(hx, hy, 3.5, 0, Math.PI * 2); ctx.fill()
                        ctx.fillStyle = AppleTheme.textPrimary
                        ctx.textAlign = hx > padL + pw * 0.65 ? "right" : "left"
                        ctx.fillText(Number(freqs[idx]).toFixed(2) + " Hz | " + fftPanel.formatNum(amps[idx]),
                                     hx + (hx > padL + pw * 0.65 ? -8 : 8), padT + 12)
                    }
                    ctx.restore()
                }

                MouseArea {
                    id: fftMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton
                    cursorShape: dragging ? Qt.ClosedHandCursor : Qt.CrossCursor
                    property bool dragging: false
                    property real dragStartX: 0
                    property real dragStartFMin: 0
                    property real dragStartFMax: 1

                    onPressed: function(m) {
                        if (!fftPanel.fftData || !fftPanel.fftData.ok) return
                        dragging = true
                        dragStartX = m.x
                        dragStartFMin = fftPanel.viewFMin
                        dragStartFMax = fftPanel.viewFMax
                    }
                    onReleased: dragging = false
                    onCanceled: dragging = false
                    onPositionChanged: function(m) {
                        fftPanel.hoverX = m.x
                        if (dragging && fftPanel.fftData && fftPanel.fftData.ok) {
                            var pw = Math.max(10, fftCanvas.width - fftCanvas.padL - fftCanvas.padR)
                            var span = dragStartFMax - dragStartFMin
                            var df = -((m.x - dragStartX) / pw) * span
                            var nextMin = Math.max(0.0, Math.min(fftPanel.dataMaxF - span, dragStartFMin + df))
                            fftPanel.viewFMin = nextMin
                            fftPanel.viewFMax = nextMin + span
                            fftPanel.hasCustomView = (fftPanel.viewFMin > 1e-6 || fftPanel.viewFMax < fftPanel.dataMaxF - 1e-6
                                                      || Math.abs(fftPanel.viewAMax - fftPanel.dataMaxA) > fftPanel.dataMaxA * 1e-4)
                        }
                        fftCanvas.requestPaint()
                    }
                    onExited: {
                        if (!dragging) {
                            fftPanel.hoverX = -1
                            fftCanvas.requestPaint()
                        }
                    }
                    onDoubleClicked: fftPanel.resetView()
                    onWheel: function(w) {
                        w.accepted = true
                        if (!fftPanel.fftData || !fftPanel.fftData.ok) return
                        var factor = (w.angleDelta.y > 0) ? 0.78 : 1.28
                        if (w.modifiers & Qt.ShiftModifier) {
                            // Shift+Wheel: zoom amplitude Y-axis
                            var minA = Math.max(1e-9, fftPanel.dataMaxA * 0.005)
                            var maxA = fftPanel.dataMaxA * 4.0
                            fftPanel.viewAMax = Math.max(minA, Math.min(maxA, fftPanel.viewAMax * factor))
                            fftPanel.hasCustomView = true
                        } else {
                            // Wheel: zoom frequency X-axis anchored at cursor
                            var pw = Math.max(10, fftCanvas.width - fftCanvas.padL - fftCanvas.padR)
                            var ratio = Math.max(0.0, Math.min(1.0, (w.x - fftCanvas.padL) / pw))
                            var curSpan = Math.max(1e-6, fftPanel.viewFMax - fftPanel.viewFMin)
                            var anchorF = fftPanel.viewFMin + ratio * curSpan
                            var minSpan = Math.max((fftPanel.fftData.dfHz || 0.1) * 4.0, fftPanel.dataMaxF * 0.002)
                            var newSpan = Math.max(minSpan, Math.min(fftPanel.dataMaxF, curSpan * factor))
                            var nextMin = anchorF - ratio * newSpan
                            if (nextMin < 0.0) nextMin = 0.0
                            if (nextMin + newSpan > fftPanel.dataMaxF) nextMin = Math.max(0.0, fftPanel.dataMaxF - newSpan)
                            fftPanel.viewFMin = nextMin
                            fftPanel.viewFMax = Math.min(fftPanel.dataMaxF, nextMin + newSpan)
                            fftPanel.hasCustomView = (fftPanel.viewFMin > 1e-6 || fftPanel.viewFMax < fftPanel.dataMaxF - 1e-6
                                                      || Math.abs(fftPanel.viewAMax - fftPanel.dataMaxA) > fftPanel.dataMaxA * 1e-4)
                        }
                        fftCanvas.requestPaint()
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            font.pixelSize: 10
            color: AppleTheme.textTertiary
            horizontalAlignment: Text.AlignRight
            text: qsTr("Wheel: Zoom Freq  ·  Shift+Wheel: Zoom Amp  ·  Drag: Pan  ·  Double-Click: Fit")
        }
    }
}
