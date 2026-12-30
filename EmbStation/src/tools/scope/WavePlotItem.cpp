#include "WavePlotItem.h"

#include <QFontMetricsF>
#include <QHoverEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QQuickPaintedItem>
#include <QQuickWindow>
#include <QSGClipNode>
#include <QSGFlatColorMaterial>
#include <QSGGeometry>
#include <QSGGeometryNode>
#include <QSGNode>
#include <QSGSimpleRectNode>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <vector>

namespace {

QSGGeometryNode *createLineNode(unsigned int drawingMode, const QColor &color, float lineWidth = 1.0f)
{
    auto *node = new QSGGeometryNode();
    auto *geom = new QSGGeometry(QSGGeometry::defaultAttributes_Point2D(), 0);
    geom->setDrawingMode(drawingMode);
    geom->setLineWidth(lineWidth);
    node->setGeometry(geom);
    node->setFlag(QSGNode::OwnsGeometry);

    auto *mat = new QSGFlatColorMaterial();
    mat->setColor(color);
    node->setMaterial(mat);
    node->setFlag(QSGNode::OwnsMaterial);
    return node;
}

void setLineNodePoints(QSGGeometryNode *node, const std::vector<QPointF> &pts, const QColor &color)
{
    QSGGeometry *geom = node->geometry();
    const int count = static_cast<int>(pts.size());
    if (geom->vertexCount() != count)
        geom->allocate(count);
    auto *v = geom->vertexDataAsPoint2D();
    for (int i = 0; i < count; ++i)
        v[i].set(static_cast<float>(pts[i].x()), static_cast<float>(pts[i].y()));
    node->markDirty(QSGNode::DirtyGeometry);

    auto *mat = static_cast<QSGFlatColorMaterial *>(node->material());
    if (mat->color() != color) {
        mat->setColor(color);
        node->markDirty(QSGNode::DirtyMaterial);
    }
}

void appendDashedVLine(std::vector<QPointF> &out, double x, double yTop, double yBot,
                       double dashLen = 5.0, double gapLen = 4.0)
{
    const double step = dashLen + gapLen;
    for (double y = yTop; y < yBot; y += step) {
        out.emplace_back(x, y);
        out.emplace_back(x, qMin(yBot, y + dashLen));
    }
}

struct PlotRootNode : public QSGNode
{
    QSGSimpleRectNode *bgNode = nullptr;
    QSGGeometryNode *gridNode = nullptr;
    QSGGeometryNode *zeroNode = nullptr;
    QSGGeometryNode *borderNode = nullptr;
    QSGClipNode *waveClipNode = nullptr;
    QSGNode *curvesContainer = nullptr;
    QSGClipNode *plotClipNode = nullptr;
    QSGNode *markersContainer = nullptr;

    // Pooled GPU nodes — zero per-frame delete/new churn
    std::vector<QSGGeometryNode *> curveNodes;
    std::vector<QSGGeometryNode *> fillNodes;
    QSGGeometryNode *dropMarkerNode = nullptr;
    QSGGeometryNode *infoMarkerNode = nullptr;
    QSGGeometryNode *warnMarkerNode = nullptr;
    QSGGeometryNode *errMarkerNode = nullptr;

    QSGGeometryNode *playbackLimitNode = nullptr;
    QSGGeometryNode *anchorNode = nullptr;
    QSGGeometryNode *crosshairNode = nullptr;

    // Reusable scratch geometry buffers (zero per-frame heap allocs once warmed up)
    std::vector<QPointF> borderPts;
    std::vector<QPointF> gridPts;
    std::vector<QPointF> zeroPts;
    std::vector<QPointF> curvePts;
    std::vector<QPointF> fillPts;
    std::vector<QPointF> mDropPts;
    std::vector<QPointF> mInfoPts;
    std::vector<QPointF> mWarnPts;
    std::vector<QPointF> mErrPts;
    std::vector<QPointF> cursorPts;

    PlotRootNode()
    {
        bgNode = new QSGSimpleRectNode();
        appendChildNode(bgNode);

        gridNode = createLineNode(QSGGeometry::DrawLines, Qt::transparent, 1.0f);
        appendChildNode(gridNode);

        zeroNode = createLineNode(QSGGeometry::DrawLines, Qt::transparent, 1.2f);
        appendChildNode(zeroNode);

        borderNode = createLineNode(QSGGeometry::DrawLines, Qt::transparent, 1.0f);
        appendChildNode(borderNode);

        waveClipNode = new QSGClipNode();
        waveClipNode->setIsRectangular(true);
        curvesContainer = new QSGNode();
        waveClipNode->appendChildNode(curvesContainer);
        dropMarkerNode = createLineNode(QSGGeometry::DrawLines, QColor(255, 105, 97, 85), 1.0f);
        infoMarkerNode = createLineNode(QSGGeometry::DrawLines, QColor("#0071E3"), 1.1f);
        warnMarkerNode = createLineNode(QSGGeometry::DrawLines, QColor("#FF9F0A"), 1.1f);
        errMarkerNode = createLineNode(QSGGeometry::DrawLines, QColor("#FF453A"), 1.1f);
        waveClipNode->appendChildNode(dropMarkerNode);
        waveClipNode->appendChildNode(infoMarkerNode);
        waveClipNode->appendChildNode(warnMarkerNode);
        waveClipNode->appendChildNode(errMarkerNode);
        appendChildNode(waveClipNode);

        plotClipNode = new QSGClipNode();
        plotClipNode->setIsRectangular(true);
        markersContainer = new QSGNode();
        playbackLimitNode = createLineNode(QSGGeometry::DrawLines, QColor("#0071E3"), 1.6f);
        anchorNode = createLineNode(QSGGeometry::DrawLines, QColor("#FF9F0A"), 1.6f);
        crosshairNode = createLineNode(QSGGeometry::DrawLines, Qt::transparent, 1.0f);
        markersContainer->appendChildNode(playbackLimitNode);
        markersContainer->appendChildNode(anchorNode);
        markersContainer->appendChildNode(crosshairNode);
        plotClipNode->appendChildNode(markersContainer);
        appendChildNode(plotClipNode);
    }

    QSGGeometryNode *acquireCurveNode(size_t index, float lineWidth)
    {
        while (curveNodes.size() <= index) {
            auto *n = createLineNode(QSGGeometry::DrawLineStrip, Qt::transparent, lineWidth);
            curvesContainer->appendChildNode(n);
            curveNodes.push_back(n);
        }
        auto *n = curveNodes[index];
        if (n->geometry()->lineWidth() != lineWidth)
            n->geometry()->setLineWidth(lineWidth);
        return n;
    }

    QSGGeometryNode *acquireFillNode(size_t index)
    {
        while (fillNodes.size() <= index) {
            auto *n = createLineNode(QSGGeometry::DrawTriangles, Qt::transparent, 1.0f);
            curvesContainer->prependChildNode(n);
            fillNodes.push_back(n);
        }
        return fillNodes[index];
    }

    void hideUnusedPooledNodes(size_t usedCurves, size_t usedFills)
    {
        static const std::vector<QPointF> kEmpty;
        for (size_t i = usedCurves; i < curveNodes.size(); ++i) {
            if (curveNodes[i]->geometry()->vertexCount() != 0)
                setLineNodePoints(curveNodes[i], kEmpty, Qt::transparent);
        }
        for (size_t i = usedFills; i < fillNodes.size(); ++i) {
            if (fillNodes[i]->geometry()->vertexCount() != 0)
                setLineNodePoints(fillNodes[i], kEmpty, Qt::transparent);
        }
    }
};

} // namespace

// Ultra-lightweight transparent overlay that renders ONLY sparse text/badges/HUD
// (zero analog/logic curve rasterization — all waveforms run on the GPU scene graph)
class WavePlotOverlayItem : public QQuickPaintedItem
{
public:
    explicit WavePlotOverlayItem(WavePlotItem *owner)
        : QQuickPaintedItem(owner)
        , m_owner(owner)
    {
        setAcceptedMouseButtons(Qt::NoButton);
        setAcceptHoverEvents(false);
        setAntialiasing(true);
        setFillColor(Qt::transparent);
        setRenderTarget(QQuickPaintedItem::Image);
        setZ(1.0);
    }

    void paint(QPainter *painter) override
    {
        if (m_owner)
            m_owner->paintOverlay(painter);
    }

private:
    WavePlotItem *m_owner = nullptr;
};

WavePlotItem::WavePlotItem(QQuickItem *parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton);
    setAcceptHoverEvents(true);

    m_overlay = new WavePlotOverlayItem(this);

    // 60 FPS GPU curve update coalescing (paused automatically while window is hidden/screen-locked)
    m_repaintTimer.setSingleShot(true);
    m_repaintTimer.setInterval(16);
    connect(&m_repaintTimer, &QTimer::timeout, this, [this]() {
        m_repaintPending = false;
        if (canRenderNow()) {
            polish();
            update();
        }
    });

    // Sparse text/HUD overlay coalescing (25 FPS during live data, 60 FPS on interaction)
    m_overlayTimer.setSingleShot(true);
    m_overlayTimer.setInterval(40);
    connect(&m_overlayTimer, &QTimer::timeout, this, [this]() {
        m_overlayPending = false;
        if (canRenderNow() && m_overlay)
            m_overlay->update();
    });
}

bool WavePlotItem::canRenderNow() const
{
    if (!isVisible())
        return false;
    const QQuickWindow *win = window();
    return win && win->isVisible() && win->isExposed();
}

void WavePlotItem::updatePolish()
{
    if (!m_store || width() <= 1.0 || height() <= 1.0)
        return;

    // Resolve Auto-Y strictly on the GUI thread before Qt Quick render-thread sync,
    // eliminating any GUI/render data race on m_autoYStableMin/Max & m_lastResolvedYMin/Max.
    if (m_curvesDirty && !isLogicGroup()) {
        double yMin = -10.0;
        double yMax = 10.0;
        resolveYRange(m_store->xMin(), m_store->xMax(), &yMin, &yMax, true);
        const bool yChanged = !m_overlayHasPainted
                              || std::abs(yMin - m_overlayLastYMin) > 1e-9
                              || std::abs(yMax - m_overlayLastYMax) > 1e-9;
        m_lastResolvedYMin = yMin;
        m_lastResolvedYMax = yMax;
        m_yRangeResolved = true;
        if (yChanged && m_overlay && !m_overlayPending) {
            m_overlayPending = true;
            m_overlayTimer.setInterval(40);
            m_overlayTimer.start();
        }
    }
}

void WavePlotItem::scheduleRepaint(bool immediateOverlay, bool curvesChanged)
{
    if (curvesChanged)
        m_curvesDirty = true;
    m_crosshairDirty = true;

    // Never push GPU/QImage frames while minimized, hidden, or Windows screen-locked
    if (!canRenderNow())
        return;

    if (!m_repaintPending) {
        m_repaintPending = true;
        m_repaintTimer.start();
    }

    // Skip redundant 25 FPS full-canvas QImage overlay rasterization during live data when
    // an Analog pane has no X axis, no active crosshair, no markers, no visible buffer boundary,
    // and Y-axis hasn't changed.
    bool hasBufferBoundaryInView = false;
    if (m_store && !immediateOverlay && !m_showXAxis && !isLogicGroup()) {
        const double xMin = m_store->xMin();
        const double xMax = m_store->xMax();
        const auto &channels = m_store->channels();
        for (int c = 0; c < channels.size(); ++c) {
            const ScopeChannel &ch = channels.at(c);
            if (!ch.visible || ch.groupId != m_groupId)
                continue;
            const ScopeStreamBuffer *sb = m_store->stream(ch.streamId);
            if (sb && sb->count > 0) {
                const double t0 = m_store->streamTimestampAt(ch.streamId, 0);
                if (t0 > xMin && t0 < xMax) {
                    hasBufferBoundaryInView = true;
                    break;
                }
            }
        }
    }
    const bool needOverlay = immediateOverlay
                             || !m_overlayHasPainted
                             || m_showXAxis
                             || isLogicGroup()
                             || hasBufferBoundaryInView
                             || (m_store && (m_store->crosshairActive() || !m_store->markers().isEmpty()));
    if (!needOverlay)
        return;

    const int targetInterval = immediateOverlay ? 16 : 40;
    if (!m_overlayPending) {
        m_overlayPending = true;
        m_overlayTimer.setInterval(targetInterval);
        m_overlayTimer.start();
    } else if (immediateOverlay && m_overlayTimer.interval() > 16) {
        m_overlayTimer.setInterval(16);
        m_overlayTimer.start();
    }
}

void WavePlotItem::scheduleDataRepaint()
{
    scheduleRepaint(false, true);
}

void WavePlotItem::scheduleInteractiveRepaint()
{
    scheduleRepaint(true, true);
}

void WavePlotItem::scheduleCrosshairRepaint()
{
    scheduleRepaint(true, false);
}

void WavePlotItem::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    if (m_overlay)
        m_overlay->setSize(newGeometry.size());
    scheduleRepaint(true);
}

void WavePlotItem::itemChange(ItemChange change, const ItemChangeData &value)
{
    QQuickItem::itemChange(change, value);
    if (change == ItemSceneChange) {
        if (m_windowExposedConn)
            disconnect(m_windowExposedConn);
        if (QQuickWindow *win = value.window) {
            m_windowExposedConn = connect(win, &QWindow::visibilityChanged, this, [this](QWindow::Visibility vis) {
                if (vis != QWindow::Hidden && vis != QWindow::Minimized && isVisible())
                    scheduleRepaint(true, true);
            });
        }
    } else if (change == ItemVisibleHasChanged && value.boolValue) {
        scheduleRepaint(true);
    }
}

void WavePlotItem::setStore(QObject *storeObj)
{
    auto *next = qobject_cast<ScopeDataStore *>(storeObj);
    if (m_store == next)
        return;

    if (m_store)
        disconnect(m_store, nullptr, this, nullptr);

    m_store = next;
    if (m_store) {
        connect(m_store, &ScopeDataStore::dataUpdated, this, &WavePlotItem::scheduleDataRepaint);
        connect(m_store, &ScopeDataStore::structureChanged, this, [this]() {
            m_autoYInitialized = false;
            scheduleInteractiveRepaint();
        });
        connect(m_store, &ScopeDataStore::axesChanged, this, &WavePlotItem::scheduleInteractiveRepaint);
        connect(m_store, &ScopeDataStore::crosshairChanged, this, &WavePlotItem::scheduleCrosshairRepaint);
        connect(m_store, &ScopeDataStore::markersChanged, this, &WavePlotItem::scheduleInteractiveRepaint);
    }
    m_autoYInitialized = false;
    m_yRangeResolved = false;
    m_overlayHasPainted = false;
    emit storeChanged();
    scheduleRepaint(true);
}

void WavePlotItem::setGroupId(int id)
{
    if (m_groupId == id)
        return;
    m_groupId = id;
    m_autoYInitialized = false;
    m_yRangeResolved = false;
    emit groupIdChanged();
    scheduleRepaint(true);
}

void WavePlotItem::setDarkTheme(bool dark)
{
    if (m_darkTheme == dark)
        return;
    m_darkTheme = dark;
    emit darkThemeChanged();
    scheduleRepaint(true);
}

void WavePlotItem::setShowXAxis(bool show)
{
    if (m_showXAxis == show)
        return;
    m_showXAxis = show;
    emit showXAxisChanged();
    scheduleRepaint(true);
}

bool WavePlotItem::isLogicGroup() const
{
    if (!m_store)
        return false;
    const int gIdx = m_store->groupIndexById(m_groupId);
    if (gIdx >= 0 && m_store->groups().at(gIdx).kind == ScopeGroupKind::LogicTracks)
        return true;

    bool hasVisible = false;
    for (const ScopeChannel &ch : m_store->channels()) {
        if (!ch.visible || ch.groupId != m_groupId)
            continue;
        hasVisible = true;
        if (ch.kind == ScopeChannelKind::Analog)
            return false;
    }
    return hasVisible;
}

QRectF WavePlotItem::plotRect() const
{
    // Keep Analog & Logic left margins identical so cursors, grid lines & drop ticks align pixel-for-pixel vertically
    constexpr double leftMargin = 68.0;
    constexpr double rightMargin = 8.0;
    constexpr double topMargin = 5.0;
    const double bottomMargin = m_showXAxis ? 18.0 : 5.0;
    return QRectF(leftMargin, topMargin,
                  qMax(20.0, width() - leftMargin - rightMargin),
                  qMax(20.0, height() - topMargin - bottomMargin));
}

double WavePlotItem::niceStep(double range, int targetTicks)
{
    if (range <= 0.0 || !std::isfinite(range))
        return 1.0;
    const double raw = range / qMax(1, targetTicks);
    if (raw <= 0.0 || !std::isfinite(raw))
        return 1.0;
    const double exp10 = std::pow(10.0, std::floor(std::log10(raw)));
    if (exp10 <= 0.0 || !std::isfinite(exp10))
        return 1.0;
    const double norm = raw / exp10;
    double step = 1.0;
    if (norm < 1.5) step = 1.0;
    else if (norm < 3.5) step = 2.0;
    else if (norm < 7.5) step = 5.0;
    else step = 10.0;
    const double res = step * exp10;
    return (res > 0.0 && std::isfinite(res)) ? res : 1.0;
}

QString WavePlotItem::formatAxisValue(double v)
{
    if (std::abs(v) < 1e-9)
        return QStringLiteral("0");
    const double a = std::abs(v);
    if (a >= 10000.0 || a < 0.001)
        return QString::number(v, 'g', 4);
    if (a >= 100.0)
        return QString::number(v, 'f', 1);
    if (a >= 10.0)
        return QString::number(v, 'f', 2);
    return QString::number(v, 'f', 3);
}

void WavePlotItem::resolveYRange(double xMin, double xMax, double *outYMin, double *outYMax, bool allowSmoothUpdate) const
{
    if (!m_store) {
        *outYMin = -10.0;
        *outYMax = 10.0;
        return;
    }

    const int gIdx = m_store->groupIndexById(m_groupId);
    if (gIdx >= 0 && !m_store->groups().at(gIdx).autoY) {
        m_autoYInitialized = false;
        const double manualMin = m_store->groups().at(gIdx).yMin;
        const double manualMax = m_store->groups().at(gIdx).yMax;
        if (std::isfinite(manualMin) && std::isfinite(manualMax) && manualMax > manualMin) {
            *outYMin = manualMin;
            *outYMax = manualMax;
        } else {
            *outYMin = -10.0;
            *outYMax = 10.0;
        }
        return;
    }

    if (!allowSmoothUpdate && m_autoYInitialized) {
        *outYMin = m_autoYStableMin;
        *outYMax = m_autoYStableMax;
        return;
    }

    bool hasAny = false;
    double lo = 0.0;
    double hi = 0.0;

    const auto &channels = m_store->channels();
    for (int c = 0; c < channels.size(); ++c) {
        const ScopeChannel &ch = channels.at(c);
        if (!ch.visible || ch.groupId != m_groupId)
            continue;
        const ScopeStreamBuffer *sb = m_store->stream(ch.streamId);
        if (!sb || sb->count <= 0 || ch.buffer.size() < sb->capacity)
            continue;
        const int sCount = sb->count;
        const int cap = sb->capacity;
        const int oldest = (sCount < cap) ? 0 : sb->head;
        const int iStart = qMax(0, m_store->streamFindIndexForTimestamp(ch.streamId, xMin) - 1);
        const int iEnd = qMin(sCount - 1, m_store->streamFindIndexForTimestamp(ch.streamId, xMax) + 1);
        const int span = iEnd - iStart + 1;
        // Scan every sample up to 16k points to eliminate stride parity jitter on noisy signals
        const int stride = (span > 16000) ? qMax(1, span / 8000) : 1;
        const int alignedStart = qMax(0, (stride > 1) ? (iStart - (iStart % stride)) : iStart);

        const double *valData = ch.buffer.constData();
        const bool isAnalog = (ch.kind == ScopeChannelKind::Analog);
        const double chScale = ch.scale;
        const double chOffset = ch.offset;

        int phys = oldest + alignedStart;
        if (phys >= cap)
            phys -= cap;
        for (int i = alignedStart; i <= iEnd; i += stride) {
            const double raw = valData[phys];
            const double v = isAnalog ? (raw * chScale + chOffset) : raw;
            if (std::isfinite(v)) {
                if (!hasAny) {
                    lo = hi = v;
                    hasAny = true;
                } else {
                    if (v < lo) lo = v;
                    if (v > hi) hi = v;
                }
            }
            phys += stride;
            if (phys >= cap)
                phys %= cap;
        }
    }

    if (!hasAny) {
        m_autoYInitialized = false;
        *outYMin = -10.0;
        *outYMax = 10.0;
        return;
    }

    double dataSpan = hi - lo;
    if (!std::isfinite(dataSpan) || dataSpan < 0.0) {
        m_autoYInitialized = false;
        *outYMin = -10.0;
        *outYMax = 10.0;
        return;
    }
    if (dataSpan < 1e-6)
        dataSpan = qMax(1.0, std::abs(hi) * 0.2);

    // Target bounds with generous 18% headroom so minor noise spikes do not re-trigger scaling
    const double pad = dataSpan * 0.18;
    const double targetMin = lo - pad;
    const double targetMax = hi + pad;
    if (!std::isfinite(targetMin) || !std::isfinite(targetMax) || !(targetMax > targetMin)) {
        m_autoYInitialized = false;
        *outYMin = -10.0;
        *outYMax = 10.0;
        return;
    }

    if (!m_autoYInitialized || !std::isfinite(m_autoYStableMin) || !std::isfinite(m_autoYStableMax)) {
        m_autoYStableMin = targetMin;
        m_autoYStableMax = targetMax;
        m_autoYInitialized = true;
    } else if (allowSmoothUpdate) {
        const double curSpan = qMax(1e-9, m_autoYStableMax - m_autoYStableMin);
        const double guard = curSpan * 0.03;

        // 1. Expand immediately if waveform approaches/exceeds current viewport edges
        bool expanded = false;
        if (lo < m_autoYStableMin + guard) {
            m_autoYStableMin = qMin(m_autoYStableMin, targetMin);
            expanded = true;
        }
        if (hi > m_autoYStableMax - guard) {
            m_autoYStableMax = qMax(m_autoYStableMax, targetMax);
            expanded = true;
        }

        // 2. Deadband: if signal occupies >= 42% of the viewport and is well-centered, hold rock-steady!
        if (!expanded) {
            const double fillRatio = dataSpan / curSpan;
            const double topGap = (m_autoYStableMax - hi) / curSpan;
            const double botGap = (lo - m_autoYStableMin) / curSpan;
            const bool tooSmall = (fillRatio < 0.42);
            const bool offCenter = (topGap > 0.42 || botGap > 0.42);
            if (tooSmall || offCenter) {
                constexpr double alpha = 0.08;
                m_autoYStableMin += (targetMin - m_autoYStableMin) * alpha;
                m_autoYStableMax += (targetMax - m_autoYStableMax) * alpha;
                if (std::abs(m_autoYStableMin - targetMin) < dataSpan * 0.01)
                    m_autoYStableMin = targetMin;
                if (std::abs(m_autoYStableMax - targetMax) < dataSpan * 0.01)
                    m_autoYStableMax = targetMax;
            }
        }
    }

    *outYMin = m_autoYStableMin;
    *outYMax = m_autoYStableMax;
}

double WavePlotItem::pixelToX(double px, const QRectF &pr) const
{
    if (!m_store || pr.width() <= 0.0)
        return 0.0;
    const double ratio = (px - pr.left()) / pr.width();
    return m_store->xMin() + ratio * (m_store->xMax() - m_store->xMin());
}

double WavePlotItem::pixelToY(double py, const QRectF &pr, double yMin, double yMax) const
{
    if (pr.height() <= 0.0)
        return 0.0;
    const double ratio = (pr.bottom() - py) / pr.height();
    return yMin + ratio * (yMax - yMin);
}

// ══════════════════════════════════════════════════════════════════════════════
// GPU Scene Graph Renderer (Curves, Grid, Borders, Logic Tracks, Cursor Lines)
// ══════════════════════════════════════════════════════════════════════════════
QSGNode *WavePlotItem::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *)
{
    const bool isNewRoot = (oldNode == nullptr);
    auto *root = static_cast<PlotRootNode *>(oldNode);
    if (!root)
        root = new PlotRootNode();

    const bool rebuildCurves = isNewRoot || m_curvesDirty;
    m_curvesDirty = false;
    m_crosshairDirty = false;

    const QRectF bounds(0.0, 0.0, width(), height());
    const QColor bgColor = m_darkTheme ? QColor("#0F0F12") : QColor("#FAFAFC");
    const QColor gridColor = m_darkTheme ? QColor(255, 255, 255, 18) : QColor(0, 0, 0, 16);
    const QColor zeroLineColor = m_darkTheme ? QColor(255, 255, 255, 42) : QColor(0, 0, 0, 38);
    const QColor borderColor = m_darkTheme ? QColor("#2C2C2E") : QColor("#E5E5EA");
    static const std::vector<QPointF> kEmptyPts;

    if (!m_store || width() <= 1.0 || height() <= 1.0) {
        root->bgNode->setRect(bounds);
        root->bgNode->setColor(bgColor);
        setLineNodePoints(root->gridNode, kEmptyPts, gridColor);
        setLineNodePoints(root->zeroNode, kEmptyPts, zeroLineColor);
        setLineNodePoints(root->borderNode, kEmptyPts, borderColor);
        root->hideUnusedPooledNodes(0, 0);
        setLineNodePoints(root->dropMarkerNode, kEmptyPts, Qt::transparent);
        setLineNodePoints(root->infoMarkerNode, kEmptyPts, Qt::transparent);
        setLineNodePoints(root->warnMarkerNode, kEmptyPts, Qt::transparent);
        setLineNodePoints(root->errMarkerNode, kEmptyPts, Qt::transparent);
        setLineNodePoints(root->playbackLimitNode, kEmptyPts, Qt::transparent);
        setLineNodePoints(root->anchorNode, kEmptyPts, Qt::transparent);
        setLineNodePoints(root->crosshairNode, kEmptyPts, Qt::transparent);
        root->waveClipNode->setClipRect(QRectF());
        root->plotClipNode->setClipRect(QRectF());
        return root;
    }

    const QRectF pr = plotRect();
    const double xMin = m_store->xMin();
    const double xMax = m_store->xMax();
    const double xSpan = qMax(1e-6, xMax - xMin);
    const double invXSpanW = pr.width() / xSpan;
    const bool hasLimit = m_store->hasPlaybackLimit();
    const double limitX = hasLimit ? m_store->playbackLimitSec() : xMax;

    auto mapX = [&](double x) -> double {
        return pr.left() + (x - xMin) * invXSpanW;
    };

    if (rebuildCurves) {
        root->bgNode->setRect(bounds);
        root->bgNode->setColor(bgColor);

        const bool logicMode = isLogicGroup();

        // 1. Border (4 line segments)
        auto &borderPts = root->borderPts;
        borderPts.clear();
        borderPts.reserve(8);
        borderPts.emplace_back(pr.left(), pr.top());
        borderPts.emplace_back(pr.right(), pr.top());
        borderPts.emplace_back(pr.right(), pr.top());
        borderPts.emplace_back(pr.right(), pr.bottom());
        borderPts.emplace_back(pr.right(), pr.bottom());
        borderPts.emplace_back(pr.left(), pr.bottom());
        borderPts.emplace_back(pr.left(), pr.bottom());
        borderPts.emplace_back(pr.left(), pr.top());
        setLineNodePoints(root->borderNode, borderPts, borderColor);

        // 2. Grid lines (Vertical + Horizontal or Logic Track Dividers)
        auto &gridPts = root->gridPts;
        auto &zeroPts = root->zeroPts;
        gridPts.clear();
        zeroPts.clear();
        gridPts.reserve(48);

        const int targetXTicks = qBound(4, static_cast<int>(pr.width() / 95.0), 12);
        const double xStep = niceStep(xSpan, targetXTicks);
        const double xFirst = std::ceil(xMin / xStep) * xStep;
        if (xStep > 0.0 && std::isfinite(xStep) && std::isfinite(xFirst)) {
            double xv = xFirst;
            for (int tick = 0; tick < 128 && xv <= xMax + xStep * 0.001; ++tick) {
                const double px = mapX(xv);
                if (px >= pr.left() - 1.0 && px <= pr.right() + 1.0) {
                    gridPts.emplace_back(px, pr.top());
                    gridPts.emplace_back(px, pr.bottom());
                }
                const double next = xv + xStep;
                if (!(next > xv))
                    break;
                xv = next;
            }
        }

        // 3. Waveforms clip rect
        QRectF waveClip = pr;
        if (hasLimit)
            waveClip.setRight(qBound(pr.left(), mapX(limitX), pr.right()));
        root->waveClipNode->setClipRect(waveClip);
        root->plotClipNode->setClipRect(pr);

        const auto &channels = m_store->channels();
        size_t usedCurves = 0;
        size_t usedFills = 0;

        if (!logicMode) {
            // Read GUI-thread polished Y-range snapshot (zero render-thread mutation!)
            const double yMin = m_yRangeResolved ? m_lastResolvedYMin : -10.0;
            const double yMax = m_yRangeResolved ? m_lastResolvedYMax : 10.0;
            const double ySpan = qMax(1e-9, yMax - yMin);
            const double invYSpanH = pr.height() / ySpan;

            auto mapY = [&](double y) -> double {
                return pr.bottom() - (y - yMin) * invYSpanH;
            };

            const int targetYTicks = qBound(3, static_cast<int>(pr.height() / 36.0), 8);
            const double yStep = niceStep(ySpan, targetYTicks);
            const double yFirst = std::ceil(yMin / yStep) * yStep;
            if (yStep > 0.0 && std::isfinite(yStep) && std::isfinite(yFirst)) {
                double yv = yFirst;
                for (int tick = 0; tick < 128 && yv <= yMax + yStep * 0.001; ++tick) {
                    const double py = mapY(yv);
                    if (py >= pr.top() - 1.0 && py <= pr.bottom() + 1.0) {
                        const bool isZero = (std::abs(yv) < yStep * 1e-4);
                        if (isZero) {
                            zeroPts.emplace_back(pr.left(), py);
                            zeroPts.emplace_back(pr.right(), py);
                        } else {
                            gridPts.emplace_back(pr.left(), py);
                            gridPts.emplace_back(pr.right(), py);
                        }
                    }
                    const double next = yv + yStep;
                    if (!(next > yv))
                        break;
                    yv = next;
                }
            }

            // GPU Analog Waveforms (Direct ring-buffer pointer scan, zero QHash / modulo in inner loop)
            const int pixelCols = qMax(1, static_cast<int>(pr.width()));
            auto &pts = root->curvePts;

            for (int c = 0; c < channels.size(); ++c) {
                const ScopeChannel &ch = channels.at(c);
                if (!ch.visible || ch.groupId != m_groupId)
                    continue;

                const ScopeStreamBuffer *sb = m_store->stream(ch.streamId);
                if (!sb || sb->count <= 0 || ch.buffer.size() < sb->capacity)
                    continue;

                const int sCount = sb->count;
                const int cap = sb->capacity;
                const int oldest = (sCount < cap) ? 0 : sb->head;
                const double *tsData = sb->timestamps.constData();
                const double *valData = ch.buffer.constData();
                const bool isAnalog = (ch.kind == ScopeChannelKind::Analog);
                const double chScale = ch.scale;
                const double chOffset = ch.offset;

                const int iStart = qMax(0, m_store->streamFindIndexForTimestamp(ch.streamId, xMin) - 1);
                const int iEnd = qMin(sCount - 1, m_store->streamFindIndexForTimestamp(ch.streamId, xMax) + 1);
                const int visiblePoints = iEnd - iStart + 1;
                const bool decimate = (visiblePoints > pixelCols * 2);

                int phys = oldest + iStart;
                if (phys >= cap)
                    phys -= cap;

                pts.clear();
                if (!decimate) {
                    pts.reserve(static_cast<size_t>(visiblePoints) * (isAnalog ? 1 : 2));
                    for (int i = iStart; i <= iEnd; ++i) {
                        const double px = pr.left() + (tsData[phys] - xMin) * invXSpanW;
                        const double raw = valData[phys];
                        const double val = isAnalog ? (raw * chScale + chOffset) : raw;
                        const double py = pr.bottom() - (val - yMin) * invYSpanH;
                        if (!pts.empty() && !isAnalog)
                            pts.emplace_back(px, pts.back().y());
                        pts.emplace_back(px, py);
                        if (++phys == cap)
                            phys = 0;
                    }
                } else {
                    pts.reserve(static_cast<size_t>(pixelCols) * 4);
                    int curCol = -1;
                    double colMinY = 0.0;
                    double colMaxY = 0.0;
                    double colFirstY = 0.0;
                    double colLastY = 0.0;

                    auto flushCol = [&](int col) {
                        if (col < 0)
                            return;
                        const double xPx = pr.left() + static_cast<double>(col) + 0.5;
                        pts.emplace_back(xPx, colFirstY);
                        if (std::abs(colMaxY - colMinY) > 0.5) {
                            pts.emplace_back(xPx, colMinY);
                            pts.emplace_back(xPx, colMaxY);
                        }
                        pts.emplace_back(xPx, colLastY);
                    };

                    for (int i = iStart; i <= iEnd; ++i) {
                        const double px = pr.left() + (tsData[phys] - xMin) * invXSpanW;
                        const double raw = valData[phys];
                        const double val = isAnalog ? (raw * chScale + chOffset) : raw;
                        const double py = pr.bottom() - (val - yMin) * invYSpanH;
                        const int col = static_cast<int>(std::floor(px - pr.left()));
                        if (col != curCol) {
                            flushCol(curCol);
                            curCol = col;
                            colFirstY = colLastY = colMinY = colMaxY = py;
                        } else {
                            if (py < colMinY) colMinY = py;
                            if (py > colMaxY) colMaxY = py;
                            colLastY = py;
                        }
                        if (++phys == cap)
                            phys = 0;
                    }
                    flushCol(curCol);
                }

                if (pts.size() >= 2) {
                    auto *curveNode = root->acquireCurveNode(usedCurves++, 1.75f);
                    setLineNodePoints(curveNode, pts, ch.color);
                }
            }
        } else {
            // Logic / State Track Dividers + GPU Digital Step-Hold Waveforms
            QVector<int> trackChIndices;
            for (int c = 0; c < channels.size(); ++c) {
                if (channels.at(c).visible && channels.at(c).groupId == m_groupId)
                    trackChIndices.push_back(c);
            }

            const int nTracks = trackChIndices.size();
            if (nTracks > 0) {
                const double rowH = pr.height() / static_cast<double>(nTracks);
                const double liveEndX = m_store->hasAnySamples()
                                            ? qMin(qMin(xMax, limitX), m_store->latestTimeSec())
                                            : qMin(xMax, limitX);

                for (int r = 1; r < nTracks; ++r) {
                    const double yTop = pr.top() + r * rowH;
                    gridPts.emplace_back(pr.left(), yTop);
                    gridPts.emplace_back(pr.right(), yTop);
                }

                auto &stepPts = root->curvePts;
                auto &fillTris = root->fillPts;

                for (int r = 0; r < nTracks; ++r) {
                    const int c = trackChIndices.at(r);
                    const ScopeChannel &ch = channels.at(c);
                    if (ch.kind == ScopeChannelKind::State)
                        continue; // State rounded pills with text are rendered in overlay

                    const ScopeStreamBuffer *sb = m_store->stream(ch.streamId);
                    if (!sb || sb->count <= 0 || ch.buffer.size() < sb->capacity)
                        continue;

                    const int sCount = sb->count;
                    const int cap = sb->capacity;
                    const int oldest = (sCount < cap) ? 0 : sb->head;
                    const double *tsData = sb->timestamps.constData();
                    const double *valData = ch.buffer.constData();

                    const double yTop = pr.top() + r * rowH;
                    const double pad = qBound(3.0, rowH * 0.16, 8.0);
                    const double barH = qMin(qMax(6.0, rowH - 2.0 * pad), 26.0);
                    const double yMid = yTop + rowH * 0.5;
                    const double yHigh = yMid - barH * 0.5;
                    const double yLow = yMid + barH * 0.5;

                    int iStart = m_store->streamFindHoldIndexForTimestamp(ch.streamId, xMin);
                    if (iStart < 0)
                        iStart = 0;
                    const int iEnd = qMin(sCount - 1, m_store->streamFindIndexForTimestamp(ch.streamId, xMax));

                    stepPts.clear();
                    fillTris.clear();

                    int phys = oldest + iStart;
                    if (phys >= cap)
                        phys -= cap;
                    bool curHigh = (valData[phys] >= 0.5);
                    double prevT = qMax(xMin, tsData[phys]);
                    double prevX = qMax(pr.left(), mapX(prevT));
                    double prevY = curHigh ? yHigh : yLow;
                    stepPts.emplace_back(prevX, prevY);

                    auto addHighRect = [&](double x0, double x1) {
                        if (x1 <= x0)
                            return;
                        fillTris.emplace_back(x0, yHigh);
                        fillTris.emplace_back(x1, yHigh);
                        fillTris.emplace_back(x1, yLow);
                        fillTris.emplace_back(x0, yHigh);
                        fillTris.emplace_back(x1, yLow);
                        fillTris.emplace_back(x0, yLow);
                    };

                    int lastToggleCol = -999;
                    int togglesInCol = 0;

                    if (++phys == cap)
                        phys = 0;
                    for (int i = iStart + 1; i <= iEnd; ++i) {
                        const double ti = tsData[phys];
                        if (ti > xMax)
                            break;
                        const bool nextHigh = (valData[phys] >= 0.5);
                        if (++phys == cap)
                            phys = 0;
                        if (nextHigh != curHigh) {
                            const double nextX = pr.left() + (ti - xMin) * invXSpanW;
                            const int col = static_cast<int>(std::floor(nextX));
                            if (curHigh)
                                addHighRect(prevX, nextX);

                            if (col == lastToggleCol) {
                                ++togglesInCol;
                                if (togglesInCol <= 2) {
                                    stepPts.emplace_back(nextX, prevY);
                                    stepPts.emplace_back(nextX, nextHigh ? yHigh : yLow);
                                }
                            } else {
                                lastToggleCol = col;
                                togglesInCol = 1;
                                stepPts.emplace_back(nextX, prevY);
                                stepPts.emplace_back(nextX, nextHigh ? yHigh : yLow);
                            }

                            curHigh = nextHigh;
                            prevX = nextX;
                            prevY = curHigh ? yHigh : yLow;
                        }
                    }

                    const double endX = qMin(pr.right(), mapX(qMax(prevT, liveEndX)));
                    if (endX > prevX) {
                        if (curHigh)
                            addHighRect(prevX, endX);
                        stepPts.emplace_back(endX, prevY);
                    }

                    if (!fillTris.empty()) {
                        QColor highFill = ch.color;
                        highFill.setAlpha(m_darkTheme ? 48 : 34);
                        auto *fillNode = root->acquireFillNode(usedFills++);
                        setLineNodePoints(fillNode, fillTris, highFill);
                    }
                    if (stepPts.size() >= 2) {
                        auto *lineNode = root->acquireCurveNode(usedCurves++, 1.6f);
                        setLineNodePoints(lineNode, stepPts, ch.color);
                    }
                }
            }
        }

        root->hideUnusedPooledNodes(usedCurves, usedFills);
        setLineNodePoints(root->gridNode, gridPts, gridColor);
        setLineNodePoints(root->zeroNode, zeroPts, zeroLineColor);

        // 4. Event Marker Dashed Vertical Lines (Clipped to waveClip)
        const double markerMaxX = hasLimit ? qMin(xMax, limitX) : xMax;
        const auto &markers = m_store->markers();
        root->mDropPts.clear();
        root->mInfoPts.clear();
        root->mWarnPts.clear();
        root->mErrPts.clear();
        for (const ScopeEventMarker &m : markers) {
            if (m.timestampSec < xMin || m.timestampSec > markerMaxX)
                continue;
            const double px = mapX(m.timestampSec);
            if (m.level == 3)
                appendDashedVLine(root->mDropPts, px, pr.top(), pr.bottom(), 3.0, 4.0);
            else if (m.level == 2)
                appendDashedVLine(root->mErrPts, px, pr.top(), pr.bottom());
            else if (m.level == 1)
                appendDashedVLine(root->mWarnPts, px, pr.top(), pr.bottom());
            else
                appendDashedVLine(root->mInfoPts, px, pr.top(), pr.bottom());
        }
        setLineNodePoints(root->dropMarkerNode, root->mDropPts, QColor(255, 105, 97, 85));
        setLineNodePoints(root->infoMarkerNode, root->mInfoPts, QColor("#0071E3"));
        setLineNodePoints(root->warnMarkerNode, root->mWarnPts, QColor("#FF9F0A"));
        setLineNodePoints(root->errMarkerNode, root->mErrPts, QColor("#FF453A"));
    }

    // 5. Playback Limit Line, Reference Cursor A Line, Hover Crosshair Line (Lightweight hover-only path)
    auto &cPts = root->cursorPts;
    cPts.clear();
    if (hasLimit && limitX >= xMin && limitX <= xMax) {
        const double px = mapX(limitX);
        cPts.emplace_back(px, pr.top());
        cPts.emplace_back(px, pr.bottom());
    }
    setLineNodePoints(root->playbackLimitNode, cPts, QColor("#0071E3"));

    cPts.clear();
    if (m_store->hasAnySamples() && m_store->anchorActive()) {
        const double apx = mapX(m_store->anchorX());
        if (apx >= pr.left() && apx <= pr.right()) {
            cPts.emplace_back(apx, pr.top());
            cPts.emplace_back(apx, pr.bottom());
        }
    }
    setLineNodePoints(root->anchorNode, cPts, QColor("#FF9F0A"));

    cPts.clear();
    const QColor crossColor = m_darkTheme ? QColor(255, 255, 255, 110) : QColor(0, 113, 227, 130);
    if (m_store->hasAnySamples() && m_store->crosshairActive()) {
        const double px = mapX(m_store->crosshairX());
        if (px >= pr.left() && px <= pr.right())
            appendDashedVLine(cPts, px, pr.top(), pr.bottom(), 5.0, 4.0);
    }
    setLineNodePoints(root->crosshairNode, cPts, crossColor);

    return root;
}

// ══════════════════════════════════════════════════════════════════════════════
// Lightweight Overlay Painter (Axis Numbers, Labels, State Pills, Tags, HUD)
// ══════════════════════════════════════════════════════════════════════════════
void WavePlotItem::paintOverlay(QPainter *painter)
{
    if (!m_store || width() <= 1.0 || height() <= 1.0)
        return;

    const QRectF pr = plotRect();
    const QColor bgColor = m_darkTheme ? QColor("#0F0F12") : QColor("#FAFAFC");
    const QColor axisTextColor = m_darkTheme ? QColor("#8E8E93") : QColor("#6E6E73");
    const QColor borderColor = m_darkTheme ? QColor("#2C2C2E") : QColor("#E5E5EA");

    const double xMin = m_store->xMin();
    const double xMax = m_store->xMax();

    if (isLogicGroup()) {
        paintLogicOverlay(painter, pr, xMin, xMax, bgColor, axisTextColor, borderColor);
    } else {
        paintAnalogOverlay(painter, pr, xMin, xMax, bgColor, axisTextColor, borderColor);
    }
}

void WavePlotItem::paintAnalogOverlay(QPainter *painter, const QRectF &pr, double xMin, double xMax,
                                      const QColor &bgColor, const QColor &axisTextColor, const QColor &borderColor)
{
    const double xSpan = qMax(1e-6, xMax - xMin);

    double yMin = -10.0;
    double yMax = 10.0;
    if (m_yRangeResolved) {
        yMin = m_lastResolvedYMin;
        yMax = m_lastResolvedYMax;
    } else {
        resolveYRange(xMin, xMax, &yMin, &yMax, false);
        m_lastResolvedYMin = yMin;
        m_lastResolvedYMax = yMax;
    }
    const double ySpan = qMax(1e-9, yMax - yMin);
    m_overlayLastYMin = yMin;
    m_overlayLastYMax = yMax;
    m_overlayHasPainted = true;

    auto mapX = [&](double x) -> double {
        return pr.left() + ((x - xMin) / xSpan) * pr.width();
    };
    auto mapY = [&](double y) -> double {
        return pr.bottom() - ((y - yMin) / ySpan) * pr.height();
    };

    QFont axisFont(QStringLiteral("Consolas"));
    axisFont.setPixelSize(10);
    painter->setFont(axisFont);
    painter->setPen(axisTextColor);

    // Y Axis Labels
    const int targetYTicks = qBound(3, static_cast<int>(pr.height() / 36.0), 8);
    const double yStep = niceStep(ySpan, targetYTicks);
    const double yFirst = std::ceil(yMin / yStep) * yStep;
    if (yStep > 0.0 && std::isfinite(yStep) && std::isfinite(yFirst)) {
        double yv = yFirst;
        for (int tick = 0; tick < 128 && yv <= yMax + yStep * 0.001; ++tick) {
            const double py = mapY(yv);
            if (py >= pr.top() - 1.0 && py <= pr.bottom() + 1.0) {
                painter->drawText(QRectF(4, py - 8, pr.left() - 10, 16),
                                  Qt::AlignRight | Qt::AlignVCenter,
                                  formatAxisValue(yv));
            }
            const double next = yv + yStep;
            if (!(next > yv))
                break;
            yv = next;
        }
    }

    // X Axis Labels (skipped when sharing X axis in compact 1-column stack)
    if (m_showXAxis) {
        const int targetXTicks = qBound(4, static_cast<int>(pr.width() / 95.0), 12);
        const double xStep = niceStep(xSpan, targetXTicks);
        const double xFirst = std::ceil(xMin / xStep) * xStep;
        if (xStep > 0.0 && std::isfinite(xStep) && std::isfinite(xFirst)) {
            double xv = xFirst;
            for (int tick = 0; tick < 128 && xv <= xMax + xStep * 0.001; ++tick) {
                const double px = mapX(xv);
                if (px >= pr.left() - 1.0 && px <= pr.right() + 1.0) {
                    painter->drawText(QRectF(px - 34, pr.bottom() + 2, 68, 15),
                                      Qt::AlignHCenter | Qt::AlignTop,
                                      QStringLiteral("%1s").arg(formatAxisValue(xv)));
                }
                const double next = xv + xStep;
                if (!(next > xv))
                    break;
                xv = next;
            }
        }
    }

    int visibleInGroup = 0;
    bool hasGroupData = false;
    bool anyStreamWrapped = false;
    double groupEarliest = 0.0;
    for (const ScopeChannel &ch : m_store->channels()) {
        if (!ch.visible || ch.groupId != m_groupId)
            continue;
        ++visibleInGroup;
        const ScopeStreamBuffer *sb = m_store->stream(ch.streamId);
        if (sb && sb->count > 0) {
            const double t0 = m_store->streamTimestampAt(ch.streamId, 0);
            if (!hasGroupData || t0 < groupEarliest) {
                groupEarliest = t0;
                hasGroupData = true;
            }
            if (sb->count >= sb->capacity)
                anyStreamWrapped = true;
        }
    }

    const bool hasLimit = m_store->hasPlaybackLimit();
    const double limitX = hasLimit ? m_store->playbackLimitSec() : xMax;
    QRectF waveClip = pr;
    if (hasLimit)
        waveClip.setRight(qBound(pr.left(), mapX(limitX), pr.right()));

    painter->save();
    painter->setClipRect(waveClip);

    // Subtle shaded boundary when viewport extends left of this group's oldest buffered sample
    if (hasGroupData && groupEarliest > xMin && groupEarliest < xMax) {
        const double bx = mapX(groupEarliest);
        if (bx > pr.left() + 6.0 && bx < pr.right() - 2.0) {
            const QColor shade = m_darkTheme ? QColor(255, 255, 255, 11) : QColor(0, 0, 0, 9);
            painter->fillRect(QRectF(pr.left(), pr.top(), bx - pr.left(), pr.height()), shade);

            QPen bPen(m_darkTheme ? QColor(255, 255, 255, 58) : QColor(0, 0, 0, 52), 1.0, Qt::DashLine);
            painter->setPen(bPen);
            painter->drawLine(QPointF(bx, pr.top()), QPointF(bx, pr.bottom()));

            if (bx - pr.left() >= 82.0 && pr.height() >= 30.0) {
                QFont bFont(QStringLiteral("Segoe UI"));
                bFont.setPixelSize(9);
                bFont.setWeight(QFont::Medium);
                painter->setFont(bFont);
                const QString lbl = anyStreamWrapped ? QStringLiteral("History Start")
                                                     : QStringLiteral("Stream Start");
                const QFontMetricsF bfm(bFont);
                const double bw = bfm.horizontalAdvance(lbl) + 10.0;
                const double bh = 14.0;
                const QRectF bRect(qMax(pr.left() + 4.0, bx - bw - 5.0), pr.bottom() - bh - 4.0, bw, bh);
                painter->setBrush(m_darkTheme ? QColor(28, 28, 32, 185) : QColor(255, 255, 255, 200));
                painter->setPen(Qt::NoPen);
                painter->drawRoundedRect(bRect, 3.0, 3.0);
                painter->setPen(axisTextColor);
                painter->drawText(bRect, Qt::AlignCenter, lbl);
            }
        }
    }

    paintMarkerTags(painter, pr, xMin, hasLimit ? qMin(xMax, limitX) : xMax);
    painter->restore();

    painter->save();
    painter->setClipRect(pr);
    paintCrosshairHud(painter, pr, xMin, xMax, false, yMin, yMax, bgColor, axisTextColor, borderColor);
    painter->restore();

    if (visibleInGroup == 0) {
        QFont hintFont(QStringLiteral("Segoe UI"));
        hintFont.setPixelSize(12);
        painter->setFont(hintFont);
        painter->setPen(axisTextColor);
        painter->drawText(pr, Qt::AlignCenter,
                          QStringLiteral("Drag channels here to stack waveforms  ·  Ctrl+Wheel: X Zoom  ·  Shift+Wheel: Y Zoom"));
    }
}

void WavePlotItem::paintLogicOverlay(QPainter *painter, const QRectF &pr, double xMin, double xMax,
                                     const QColor &bgColor, const QColor &axisTextColor, const QColor &borderColor)
{
    const double xSpan = qMax(1e-6, xMax - xMin);
    auto mapX = [&](double x) -> double {
        return pr.left() + ((x - xMin) / xSpan) * pr.width();
    };

    QFont axisFont(QStringLiteral("Consolas"));
    axisFont.setPixelSize(10);
    painter->setFont(axisFont);
    painter->setPen(axisTextColor);

    if (m_showXAxis) {
        const int targetXTicks = qBound(4, static_cast<int>(pr.width() / 95.0), 12);
        const double xStep = niceStep(xSpan, targetXTicks);
        const double xFirst = std::ceil(xMin / xStep) * xStep;
        if (xStep > 0.0 && std::isfinite(xStep) && std::isfinite(xFirst)) {
            double xv = xFirst;
            for (int tick = 0; tick < 128 && xv <= xMax + xStep * 0.001; ++tick) {
                const double px = mapX(xv);
                if (px >= pr.left() - 1.0 && px <= pr.right() + 1.0) {
                    painter->drawText(QRectF(px - 34, pr.bottom() + 2, 68, 15),
                                      Qt::AlignHCenter | Qt::AlignTop,
                                      QStringLiteral("%1s").arg(formatAxisValue(xv)));
                }
                const double next = xv + xStep;
                if (!(next > xv))
                    break;
                xv = next;
            }
        }
    }

    QVector<int> trackChIndices;
    const auto &channels = m_store->channels();
    for (int c = 0; c < channels.size(); ++c) {
        if (channels.at(c).visible && channels.at(c).groupId == m_groupId)
            trackChIndices.push_back(c);
    }

    if (trackChIndices.isEmpty()) {
        QFont hintFont(QStringLiteral("Segoe UI"));
        hintFont.setPixelSize(12);
        painter->setFont(hintFont);
        painter->setPen(axisTextColor);
        painter->drawText(pr, Qt::AlignCenter, QStringLiteral("Logic / State Analyzer Group — Drop logic channels here"));
        return;
    }

    const int nTracks = trackChIndices.size();
    const double rowH = pr.height() / static_cast<double>(nTracks);
    const bool hasLimit = m_store->hasPlaybackLimit();
    const double limitX = hasLimit ? m_store->playbackLimitSec() : xMax;
    const double liveEndX = m_store->hasAnySamples() ? qMin(qMin(xMax, limitX), m_store->latestTimeSec()) : qMin(xMax, limitX);

    QFont labelFont(QStringLiteral("Segoe UI"));
    labelFont.setPixelSize(11);
    labelFont.setWeight(QFont::Medium);
    QFont stateFont(QStringLiteral("Consolas"));
    stateFont.setPixelSize(10);
    stateFont.setWeight(QFont::DemiBold);

    // Left track swatches & names
    for (int r = 0; r < nTracks; ++r) {
        const int c = trackChIndices.at(r);
        const ScopeChannel &ch = channels.at(c);
        const double yTop = pr.top() + r * rowH;

        painter->setBrush(ch.color);
        painter->setPen(Qt::NoPen);
        painter->drawEllipse(QPointF(10.0, yTop + rowH * 0.5), 3.5, 3.5);

        painter->setFont(labelFont);
        painter->setPen(m_darkTheme ? QColor("#F5F5F7") : QColor("#1D1D1F"));
        painter->drawText(QRectF(18.0, yTop, pr.left() - 24.0, rowH),
                          Qt::AlignLeft | Qt::AlignVCenter,
                          QFontMetricsF(labelFont).elidedText(ch.name, Qt::ElideRight, pr.left() - 24.0));
    }

    // State-mode rounded pills & marker tags (Clipped to waveClip)
    QRectF logicClip = pr;
    if (hasLimit)
        logicClip.setRight(qBound(pr.left(), mapX(limitX), pr.right()));
    painter->save();
    painter->setClipRect(logicClip);

    for (int r = 0; r < nTracks; ++r) {
        const int c = trackChIndices.at(r);
        const ScopeChannel &ch = channels.at(c);
        if (ch.kind != ScopeChannelKind::State)
            continue;

        const ScopeStreamBuffer *sb = m_store->stream(ch.streamId);
        if (!sb || sb->count <= 0 || ch.buffer.size() < sb->capacity)
            continue;

        const int sCount = sb->count;
        const int cap = sb->capacity;
        const int oldest = (sCount < cap) ? 0 : sb->head;
        const double *tsData = sb->timestamps.constData();
        const double *valData = ch.buffer.constData();

        const double yTop = pr.top() + r * rowH;
        const double pad = qBound(3.0, rowH * 0.16, 8.0);
        const double barH = qMin(qMax(6.0, rowH - 2.0 * pad), 26.0);
        const double yMid = yTop + rowH * 0.5;
        const double yHigh = yMid - barH * 0.5;
        const double yLow = yMid + barH * 0.5;

        int iStart = m_store->streamFindHoldIndexForTimestamp(ch.streamId, xMin);
        if (iStart < 0)
            iStart = 0;
        const int iEnd = qMin(sCount - 1, m_store->streamFindIndexForTimestamp(ch.streamId, xMax));

        int phys = oldest + iStart;
        if (phys >= cap)
            phys -= cap;
        painter->setFont(stateFont);
        int curState = static_cast<int>(std::llround(valData[phys]));
        double segStartT = qMax(xMin, tsData[phys]);

        auto drawStateSeg = [&](double t0, double t1, int stVal) {
            const double x0 = qMax(pr.left(), mapX(t0));
            const double x1 = qMin(pr.right(), mapX(t1));
            if (x1 - x0 < 1.0)
                return;
            QColor base = ScopeDataStore::defaultColorForChannel(qAbs(stVal) + c);
            QColor fill = base;
            fill.setAlpha(m_darkTheme ? 72 : 46);
            const QRectF pill(x0 + 0.5, yHigh, qMax(1.0, x1 - x0 - 1.0), yLow - yHigh);
            painter->setBrush(fill);
            painter->setPen(QPen(base, 1.2));
            painter->drawRoundedRect(pill, 4.0, 4.0);

            if (pill.width() >= 28.0) {
                const QString lbl = m_store->formatChannelValue(c, static_cast<double>(stVal));
                painter->setPen(m_darkTheme ? QColor("#F5F5F7") : QColor("#1D1D1F"));
                painter->drawText(pill.adjusted(4, 0, -4, 0), Qt::AlignCenter,
                                  QFontMetricsF(stateFont).elidedText(lbl, Qt::ElideRight, pill.width() - 8.0));
            }
        };

        if (++phys == cap)
            phys = 0;
        for (int i = iStart + 1; i <= iEnd; ++i) {
            const double ti = tsData[phys];
            if (ti > xMax)
                break;
            const int nextState = static_cast<int>(std::llround(valData[phys]));
            if (++phys == cap)
                phys = 0;
            if (nextState != curState) {
                drawStateSeg(segStartT, ti, curState);
                curState = nextState;
                segStartT = ti;
            }
        }
        const double endT = qMax(segStartT, liveEndX);
        if (endT > segStartT)
            drawStateSeg(segStartT, endT, curState);
        m_overlayHasPainted = true;
    }

    paintMarkerTags(painter, pr, xMin, hasLimit ? qMin(xMax, limitX) : xMax);
    painter->restore();

    painter->save();
    painter->setClipRect(QRectF(0.0, 0.0, width(), height()));
    paintCrosshairHud(painter, pr, xMin, xMax, true, 0.0, 1.0, bgColor, axisTextColor, borderColor);
    painter->restore();
}

void WavePlotItem::paintMarkerTags(QPainter *painter, const QRectF &pr, double xMin, double xMax)
{
    const auto &markers = m_store->markers();
    if (markers.isEmpty())
        return;

    const double xSpan = qMax(1e-6, xMax - xMin);
    auto mapX = [&](double x) -> double {
        return pr.left() + ((x - xMin) / xSpan) * pr.width();
    };

    QFont mFont(QStringLiteral("Segoe UI"));
    mFont.setPixelSize(10);
    mFont.setWeight(QFont::DemiBold);
    painter->setFont(mFont);
    QFontMetricsF fm(mFont);

    double lastTagRight = -1e9;
    int staggerRow = 0;

    for (const ScopeEventMarker &m : markers) {
        if (m.timestampSec < xMin || m.timestampSec > xMax)
            continue;
        const double px = mapX(m.timestampSec);

        // Level 3 (Drop): tiny non-intrusive top-edge triangle tick (never blocks waveform)
        if (m.level == 3) {
            QPolygonF tri;
            tri << QPointF(px - 3.5, pr.top())
                << QPointF(px + 3.5, pr.top())
                << QPointF(px, pr.top() + 5.0);
            painter->setBrush(QColor(255, 105, 97, 195));
            painter->setPen(Qt::NoPen);
            painter->drawPolygon(tri);
            continue;
        }

        if (m.label.isEmpty())
            continue;
        QColor mc = (m.level == 2) ? QColor("#FF453A")
                  : (m.level == 1 ? QColor("#FF9F0A") : QColor("#0071E3"));

        const double tagW = qMin(160.0, fm.horizontalAdvance(m.label) + 12.0);
        const double tagH = 16.0;
        if (px < lastTagRight + 4.0)
            staggerRow = (staggerRow + 1) % 3;
        else
            staggerRow = 0;

        double tagX = px + 3.0;
        if (tagX + tagW > pr.right() - 2.0)
            tagX = qMax(pr.left() + 2.0, px - tagW - 3.0);
        const double tagY = pr.top() + 3.0 + staggerRow * (tagH + 2.0);
        lastTagRight = tagX + tagW;

        QColor bg = mc;
        bg.setAlpha(m_darkTheme ? 215 : 225);
        painter->setBrush(bg);
        painter->setPen(Qt::NoPen);
        painter->drawRoundedRect(QRectF(tagX, tagY, tagW, tagH), 4.0, 4.0);

        painter->setPen(QColor("#FFFFFF"));
        painter->drawText(QRectF(tagX + 5.0, tagY, tagW - 10.0, tagH),
                          Qt::AlignLeft | Qt::AlignVCenter,
                          fm.elidedText(m.label, Qt::ElideRight, tagW - 10.0));
    }
}

void WavePlotItem::paintCrosshairHud(QPainter *painter, const QRectF &pr, double xMin, double xMax,
                                     bool logicMode, double yMin, double yMax,
                                     const QColor &bgColor, const QColor &axisTextColor, const QColor &borderColor)
{
    if (!m_store->hasAnySamples())
        return;

    const double xSpan = qMax(1e-6, xMax - xMin);
    const double ySpan = qMax(1e-9, yMax - yMin);

    // 1. Orange A reference cursor badge (vertical line is drawn on GPU)
    if (m_store->anchorActive()) {
        const double ax = m_store->anchorX();
        const double apx = pr.left() + ((ax - xMin) / xSpan) * pr.width();
        if (apx >= pr.left() && apx <= pr.right()) {
            const QColor aColor(QStringLiteral("#FF9F0A"));
            QFont aFont(QStringLiteral("Consolas"));
            aFont.setPixelSize(10);
            aFont.setBold(true);
            painter->setFont(aFont);
            const QRectF tagRect(apx + 3.0, pr.top() + 3.0, 16.0, 15.0);
            painter->setBrush(aColor);
            painter->setPen(Qt::NoPen);
            painter->drawRoundedRect(tagRect, 3.0, 3.0);
            painter->setPen(QColor("#1D1D1F"));
            painter->drawText(tagRect, Qt::AlignCenter, QStringLiteral("A"));
        }
    }

    if (!m_store->crosshairActive())
        return;

    const double cx = m_store->crosshairX();
    const double px = pr.left() + ((cx - xMin) / xSpan) * pr.width();
    if (px < pr.left() || px > pr.right())
        return;

    struct HudLine { QColor color; QString text; };
    QVector<HudLine> hudLines;

    const auto &channels = m_store->channels();
    for (int c = 0; c < channels.size(); ++c) {
        const ScopeChannel &ch = channels.at(c);
        if (!ch.visible || ch.groupId != m_groupId)
            continue;

        const int sCount = m_store->streamSampleCount(ch.streamId);
        if (sCount <= 0)
            continue;

        const int idx = (ch.kind == ScopeChannelKind::Analog)
                            ? m_store->streamFindIndexForTimestamp(ch.streamId, cx)
                            : m_store->streamFindHoldIndexForTimestamp(ch.streamId, cx);
        if (idx < 0 || idx >= sCount)
            continue;

        const double val = m_store->channelValueAt(c, idx);
        if (!logicMode) {
            const double py = pr.bottom() - ((val - yMin) / ySpan) * pr.height();
            painter->setBrush(ch.color);
            painter->setPen(QPen(bgColor, 1.5));
            painter->drawEllipse(QPointF(px, py), 3.8, 3.8);
        }

        hudLines.push_back({
            ch.color,
            QStringLiteral("%1: %2").arg(ch.name, m_store->formatChannelValue(c, val))
        });
    }

    if (hudLines.isEmpty())
        return;

    const bool compactHud = (height() < 90.0);
    QFont hudFont(QStringLiteral("Consolas"));
    hudFont.setPixelSize(compactHud ? 10 : 11);
    painter->setFont(hudFont);
    QFontMetricsF fm(hudFont);

    QString tHeader = QStringLiteral("t = %1 s").arg(cx, 0, 'f', 4);
    if (m_store->anchorActive()) {
        const double dtSec = cx - m_store->anchorX();
        const double dtMs = dtSec * 1000.0;
        const QString sign = dtMs >= 0.0 ? QStringLiteral("+") : QString();
        if (std::abs(dtSec) > 1e-6) {
            tHeader += QStringLiteral("  |  Δt = %1%2 ms (%3 Hz)")
                           .arg(sign)
                           .arg(dtMs, 0, 'f', 2)
                           .arg(1.0 / std::abs(dtSec), 0, 'f', 1);
        } else {
            tHeader += QStringLiteral("  |  Δt = 0.00 ms");
        }
    }
    double maxW = fm.horizontalAdvance(tHeader);
    for (const auto &hl : hudLines)
        maxW = qMax(maxW, fm.horizontalAdvance(hl.text) + 14.0);

    const double lineH = compactHud ? 14.0 : 16.0;
    const double padV = compactHud ? 4.0 : 6.0;
    const double boxW = maxW + 18.0;
    const double boxH = (hudLines.size() + 1) * lineH + padV * 2.0;
    double boxX = px + 12.0;
    if (boxX + boxW > pr.right() - 6.0)
        boxX = px - boxW - 12.0;
    boxX = qMax(pr.left() + 6.0, boxX);
    const double desiredY = pr.top() + (compactHud ? 3.0 : 8.0);
    const double boxY = qBound(2.0, desiredY, qMax(2.0, height() - boxH - 2.0));

    const QRectF hudRect(boxX, boxY, boxW, boxH);
    painter->setBrush(m_darkTheme ? QColor(28, 28, 32, 232) : QColor(255, 255, 255, 238));
    painter->setPen(QPen(borderColor, 1.0));
    painter->drawRoundedRect(hudRect, 8.0, 8.0);

    painter->setPen(axisTextColor);
    painter->drawText(QRectF(boxX + 9, boxY + padV, boxW - 18, lineH), Qt::AlignLeft | Qt::AlignVCenter, tHeader);

    for (int i = 0; i < hudLines.size(); ++i) {
        const double rowY = boxY + padV + (i + 1) * lineH;
        painter->setBrush(hudLines[i].color);
        painter->setPen(Qt::NoPen);
        painter->drawEllipse(QPointF(boxX + 13, rowY + lineH * 0.5), 3.2, 3.2);

        painter->setPen(m_darkTheme ? QColor("#F5F5F7") : QColor("#1D1D1F"));
        painter->drawText(QRectF(boxX + 22, rowY, boxW - 28, lineH),
                          Qt::AlignLeft | Qt::AlignVCenter,
                          hudLines[i].text);
    }
}

void WavePlotItem::wheelEvent(QWheelEvent *event)
{
    if (!m_store)
        return;

    const QPoint numDeg = event->angleDelta();
    const int delta = (numDeg.y() != 0) ? numDeg.y() : numDeg.x();
    if (delta == 0)
        return;

    const double factor = (delta > 0) ? 0.80 : 1.25;
    const QRectF pr = plotRect();
    const QPointF pos = event->position();
    const Qt::KeyboardModifiers mods = event->modifiers();

    const bool ctrl = mods.testFlag(Qt::ControlModifier);
    const bool shift = mods.testFlag(Qt::ShiftModifier);
    const bool logic = isLogicGroup();

    if ((ctrl && !shift) || logic) {
        const double anchorX = pixelToX(pos.x(), pr);
        m_store->zoomXAt(anchorX, factor);
        event->accept();
        return;
    }

    if (shift && !ctrl) {
        const double yMin = m_lastResolvedYMin;
        const double yMax = m_lastResolvedYMax;
        const double anchorY = pixelToY(pos.y(), pr, yMin, yMax);
        const double span = qMax(1e-6, yMax - yMin);
        const double newSpan = qBound(1e-4, span * factor, 1e9);
        const double ratio = qBound(0.0, (anchorY - yMin) / span, 1.0);
        const double nextMin = anchorY - ratio * newSpan;
        m_store->setGroupYRange(m_groupId, nextMin, nextMin + newSpan);
        event->accept();
        return;
    }

    const double anchorX = pixelToX(pos.x(), pr);
    m_store->zoomXAt(anchorX, factor);

    const double yMin = m_lastResolvedYMin;
    const double yMax = m_lastResolvedYMax;
    const double anchorY = pixelToY(pos.y(), pr, yMin, yMax);
    const double span = qMax(1e-6, yMax - yMin);
    const double newSpan = qBound(1e-4, span * factor, 1e9);
    const double ratio = qBound(0.0, (anchorY - yMin) / span, 1.0);
    const double nextMin = anchorY - ratio * newSpan;
    m_store->setGroupYRange(m_groupId, nextMin, nextMin + newSpan);
    event->accept();
}

void WavePlotItem::mousePressEvent(QMouseEvent *event)
{
    if (!m_store)
        return;
    const bool shift = event->modifiers().testFlag(Qt::ShiftModifier);
    if (event->button() == Qt::LeftButton) {
        if (shift && m_store->hasAnySamples()) {
            const QRectF pr = plotRect();
            const QPointF pos = event->position();
            if (pr.contains(pos)) {
                const double xSpan = qMax(1e-6, m_store->xMax() - m_store->xMin());
                if (m_store->anchorActive()) {
                    const double apx = pr.left() + ((m_store->anchorX() - m_store->xMin()) / xSpan) * pr.width();
                    if (std::abs(pos.x() - apx) <= 8.0) {
                        m_store->clearAnchor();
                        event->accept();
                        return;
                    }
                }
                m_store->setAnchor(true, pixelToX(pos.x(), pr));
                event->accept();
                return;
            }
        }
        m_dragging = true;
        m_lastDragPos = event->position();
        m_dragStartYMin = m_lastResolvedYMin;
        m_dragStartYMax = m_lastResolvedYMax;
        event->accept();
    } else if (event->button() == Qt::RightButton) {
        if (shift && m_store->anchorActive()) {
            m_store->clearAnchor();
        } else {
            m_autoYInitialized = false;
            m_store->setGroupAutoY(m_groupId, true);
        }
        event->accept();
    }
}

void WavePlotItem::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_store)
        return;
    const QRectF pr = plotRect();
    const QPointF pos = event->position();

    if (m_dragging) {
        const QPointF delta = pos - m_lastDragPos;
        m_lastDragPos = pos;

        const double xSpan = m_store->xMax() - m_store->xMin();
        if (pr.width() > 0.0 && std::abs(delta.x()) > 0.1) {
            const double dxSec = -(delta.x() / pr.width()) * xSpan;
            m_store->panX(dxSec);
        }

        if (!isLogicGroup()) {
            const double ySpan = m_lastResolvedYMax - m_lastResolvedYMin;
            if (pr.height() > 0.0 && std::abs(delta.y()) > 0.1) {
                const double dyVal = (delta.y() / pr.height()) * ySpan;
                m_store->setGroupYRange(m_groupId, m_lastResolvedYMin + dyVal, m_lastResolvedYMax + dyVal);
            }
        }
        event->accept();
    }
}

void WavePlotItem::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_dragging = false;
        event->accept();
    }
}

void WavePlotItem::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (!m_store)
        return;
    m_autoYInitialized = false;
    m_store->setGroupAutoY(m_groupId, true);
    m_store->setFollowLive(true);
    event->accept();
}

void WavePlotItem::hoverMoveEvent(QHoverEvent *event)
{
    if (!m_store)
        return;
    const QRectF pr = plotRect();
    const QPointF pos = event->position();
    if (pr.contains(pos))
        m_store->setCrosshair(true, pixelToX(pos.x(), pr));
    else
        m_store->setCrosshair(false, 0.0);
}

void WavePlotItem::hoverLeaveEvent(QHoverEvent *event)
{
    Q_UNUSED(event)
    if (m_store)
        m_store->setCrosshair(false, 0.0);
}
