#include "WavePlotItem.h"

#include <QFontMetricsF>
#include <QHoverEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

WavePlotItem::WavePlotItem(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton);
    setAcceptHoverEvents(true);
    setAntialiasing(true);
    setRenderTarget(QQuickPaintedItem::FramebufferObject);

    // 60 FPS repaint coalescing timer decouples UI redraw rate from high-frequency sampling
    m_repaintTimer.setSingleShot(true);
    m_repaintTimer.setInterval(16);
    connect(&m_repaintTimer, &QTimer::timeout, this, [this]() {
        m_repaintPending = false;
        update();
    });
}

void WavePlotItem::scheduleRepaint()
{
    if (!m_repaintPending) {
        m_repaintPending = true;
        m_repaintTimer.start();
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
        connect(m_store, &ScopeDataStore::dataUpdated, this, &WavePlotItem::scheduleRepaint);
        connect(m_store, &ScopeDataStore::structureChanged, this, &WavePlotItem::scheduleRepaint);
        connect(m_store, &ScopeDataStore::axesChanged, this, &WavePlotItem::scheduleRepaint);
        connect(m_store, &ScopeDataStore::crosshairChanged, this, &WavePlotItem::scheduleRepaint);
        connect(m_store, &ScopeDataStore::markersChanged, this, &WavePlotItem::scheduleRepaint);
    }
    emit storeChanged();
    scheduleRepaint();
}

void WavePlotItem::setGroupId(int id)
{
    if (m_groupId == id)
        return;
    m_groupId = id;
    emit groupIdChanged();
    scheduleRepaint();
}

void WavePlotItem::setDarkTheme(bool dark)
{
    if (m_darkTheme == dark)
        return;
    m_darkTheme = dark;
    emit darkThemeChanged();
    scheduleRepaint();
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
    const double leftMargin = isLogicGroup() ? 86.0 : 62.0;
    constexpr double rightMargin = 14.0;
    constexpr double topMargin = 10.0;
    constexpr double bottomMargin = 24.0;
    return QRectF(leftMargin, topMargin,
                  qMax(20.0, width() - leftMargin - rightMargin),
                  qMax(20.0, height() - topMargin - bottomMargin));
}

double WavePlotItem::niceStep(double range, int targetTicks)
{
    if (range <= 0.0 || !std::isfinite(range))
        return 1.0;
    const double raw = range / qMax(1, targetTicks);
    const double exp10 = std::pow(10.0, std::floor(std::log10(raw)));
    const double norm = raw / exp10;
    double step = 1.0;
    if (norm < 1.5) step = 1.0;
    else if (norm < 3.5) step = 2.0;
    else if (norm < 7.5) step = 5.0;
    else step = 10.0;
    return step * exp10;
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

void WavePlotItem::resolveYRange(double xMin, double xMax, double *outYMin, double *outYMax) const
{
    if (!m_store) {
        *outYMin = -10.0;
        *outYMax = 10.0;
        return;
    }

    const int gIdx = m_store->groupIndexById(m_groupId);
    if (gIdx >= 0 && !m_store->groups().at(gIdx).autoY) {
        *outYMin = m_store->groups().at(gIdx).yMin;
        *outYMax = m_store->groups().at(gIdx).yMax;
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
        const int sCount = m_store->streamSampleCount(ch.streamId);
        if (sCount <= 0)
            continue;
        const int iStart = qMax(0, m_store->streamFindIndexForTimestamp(ch.streamId, xMin) - 1);
        const int iEnd = qMin(sCount - 1, m_store->streamFindIndexForTimestamp(ch.streamId, xMax) + 1);
        const int span = iEnd - iStart + 1;
        const int stride = qMax(1, span / 2000);
        for (int i = iStart; i <= iEnd; i += stride) {
            const double v = m_store->channelValueAt(c, i);
            if (!std::isfinite(v))
                continue;
            if (!hasAny) {
                lo = hi = v;
                hasAny = true;
            } else {
                if (v < lo) lo = v;
                if (v > hi) hi = v;
            }
        }
    }

    if (!hasAny) {
        *outYMin = -10.0;
        *outYMax = 10.0;
        return;
    }

    double span = hi - lo;
    if (span < 1e-6)
        span = qMax(1.0, std::abs(hi) * 0.2);
    const double pad = span * 0.12;
    *outYMin = lo - pad;
    *outYMax = hi + pad;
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

void WavePlotItem::paint(QPainter *painter)
{
    const QRectF bounds(0, 0, width(), height());
    const QRectF pr = plotRect();

    const QColor bgColor = m_darkTheme ? QColor("#0F0F12") : QColor("#FAFAFC");
    const QColor gridColor = m_darkTheme ? QColor(255, 255, 255, 18) : QColor(0, 0, 0, 16);
    const QColor zeroLineColor = m_darkTheme ? QColor(255, 255, 255, 42) : QColor(0, 0, 0, 38);
    const QColor axisTextColor = m_darkTheme ? QColor("#8E8E93") : QColor("#6E6E73");
    const QColor borderColor = m_darkTheme ? QColor("#2C2C2E") : QColor("#E5E5EA");

    painter->fillRect(bounds, bgColor);

    if (!m_store)
        return;

    const double xMin = m_store->xMin();
    const double xMax = m_store->xMax();

    if (isLogicGroup()) {
        paintLogicTracks(painter, pr, xMin, xMax, bgColor, gridColor, axisTextColor, borderColor);
    } else {
        paintAnalogPlot(painter, pr, xMin, xMax, bgColor, gridColor, zeroLineColor, axisTextColor, borderColor);
    }
}

void WavePlotItem::paintAnalogPlot(QPainter *painter, const QRectF &pr, double xMin, double xMax,
                                   const QColor &bgColor, const QColor &gridColor, const QColor &zeroLineColor,
                                   const QColor &axisTextColor, const QColor &borderColor)
{
    const double xSpan = qMax(1e-6, xMax - xMin);

    double yMin = -10.0;
    double yMax = 10.0;
    resolveYRange(xMin, xMax, &yMin, &yMax);
    const double ySpan = qMax(1e-9, yMax - yMin);
    m_lastResolvedYMin = yMin;
    m_lastResolvedYMax = yMax;

    auto mapX = [&](double x) -> double {
        return pr.left() + ((x - xMin) / xSpan) * pr.width();
    };
    auto mapY = [&](double y) -> double {
        return pr.bottom() - ((y - yMin) / ySpan) * pr.height();
    };

    QFont axisFont(QStringLiteral("Consolas"));
    axisFont.setPixelSize(10);
    painter->setFont(axisFont);

    // ── Horizontal Grid + Y Axis Labels ──────────────────────────
    const int targetYTicks = qBound(3, static_cast<int>(pr.height() / 36.0), 8);
    const double yStep = niceStep(ySpan, targetYTicks);
    const double yFirst = std::ceil(yMin / yStep) * yStep;

    for (double yv = yFirst; yv <= yMax + yStep * 0.001; yv += yStep) {
        const double py = mapY(yv);
        if (py < pr.top() - 1.0 || py > pr.bottom() + 1.0)
            continue;
        const bool isZero = (std::abs(yv) < yStep * 1e-4);
        painter->setPen(QPen(isZero ? zeroLineColor : gridColor, isZero ? 1.2 : 1.0));
        painter->drawLine(QPointF(pr.left(), py), QPointF(pr.right(), py));

        painter->setPen(axisTextColor);
        painter->drawText(QRectF(4, py - 8, pr.left() - 10, 16),
                          Qt::AlignRight | Qt::AlignVCenter,
                          formatAxisValue(yv));
    }

    // ── Vertical Grid + X Axis Labels ────────────────────────────
    const int targetXTicks = qBound(4, static_cast<int>(pr.width() / 95.0), 12);
    const double xStep = niceStep(xSpan, targetXTicks);
    const double xFirst = std::ceil(xMin / xStep) * xStep;

    for (double xv = xFirst; xv <= xMax + xStep * 0.001; xv += xStep) {
        const double px = mapX(xv);
        if (px < pr.left() - 1.0 || px > pr.right() + 1.0)
            continue;
        painter->setPen(QPen(gridColor, 1.0));
        painter->drawLine(QPointF(px, pr.top()), QPointF(px, pr.bottom()));

        painter->setPen(axisTextColor);
        painter->drawText(QRectF(px - 34, pr.bottom() + 4, 68, 16),
                          Qt::AlignHCenter | Qt::AlignTop,
                          QStringLiteral("%1s").arg(formatAxisValue(xv)));
    }

    painter->setPen(QPen(borderColor, 1.0));
    painter->drawRect(pr);

    // ── Waveforms (Per-Stream Multi-Rate, Clipped, Min-Max Decimated) ──
    const bool hasLimit = m_store->hasPlaybackLimit();
    const double limitX = hasLimit ? m_store->playbackLimitSec() : xMax;
    QRectF waveClip = pr;
    if (hasLimit)
        waveClip.setRight(qBound(pr.left(), mapX(limitX), pr.right()));

    painter->save();
    painter->setClipRect(waveClip);
    painter->setRenderHint(QPainter::Antialiasing, true);

    const auto &channels = m_store->channels();
    int visibleInGroup = 0;
    const int pixelCols = qMax(1, static_cast<int>(pr.width()));

    for (int c = 0; c < channels.size(); ++c) {
        const ScopeChannel &ch = channels.at(c);
        if (!ch.visible || ch.groupId != m_groupId)
            continue;
        ++visibleInGroup;

        const int sCount = m_store->streamSampleCount(ch.streamId);
        if (sCount <= 0)
            continue;

        const int iStart = qMax(0, m_store->streamFindIndexForTimestamp(ch.streamId, xMin) - 1);
        const int iEnd = qMin(sCount - 1, m_store->streamFindIndexForTimestamp(ch.streamId, xMax) + 1);
        const int visiblePoints = iEnd - iStart + 1;
        const bool decimate = (visiblePoints > pixelCols * 2);

        QPen pen(ch.color, 1.75);
        pen.setJoinStyle(Qt::RoundJoin);
        pen.setCapStyle(Qt::RoundCap);
        painter->setPen(pen);

        QPainterPath path;
        bool started = false;

        if (!decimate) {
            for (int i = iStart; i <= iEnd; ++i) {
                const double px = mapX(m_store->streamTimestampAt(ch.streamId, i));
                const double py = mapY(m_store->channelValueAt(c, i));
                if (!started) {
                    path.moveTo(px, py);
                    started = true;
                } else {
                    if (ch.kind != ScopeChannelKind::Analog)
                        path.lineTo(px, path.currentPosition().y()); // Step-hold for mixed logic/state in analog pane
                    path.lineTo(px, py);
                }
            }
        } else {
            int curCol = -1;
            double colMinY = 0.0;
            double colMaxY = 0.0;
            double colFirstY = 0.0;
            double colLastY = 0.0;

            auto flushCol = [&](int col) {
                if (col < 0)
                    return;
                const double xPx = pr.left() + static_cast<double>(col) + 0.5;
                if (!started) {
                    path.moveTo(xPx, colFirstY);
                    started = true;
                } else {
                    path.lineTo(xPx, colFirstY);
                }
                if (std::abs(colMaxY - colMinY) > 0.5) {
                    path.lineTo(xPx, colMinY);
                    path.lineTo(xPx, colMaxY);
                }
                path.lineTo(xPx, colLastY);
            };

            for (int i = iStart; i <= iEnd; ++i) {
                const double px = mapX(m_store->streamTimestampAt(ch.streamId, i));
                const double py = mapY(m_store->channelValueAt(c, i));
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
            }
            flushCol(curCol);
        }

        if (started)
            painter->drawPath(path);
    }

    paintMarkers(painter, pr, xMin, hasLimit ? qMin(xMax, limitX) : xMax);
    painter->restore();

    painter->save();
    painter->setClipRect(pr);
    if (hasLimit && limitX >= xMin && limitX <= xMax) {
        const double px = mapX(limitX);
        painter->setPen(QPen(QColor(QStringLiteral("#0071E3")), 1.6));
        painter->drawLine(QPointF(px, pr.top()), QPointF(px, pr.bottom()));
    }
    paintCrosshair(painter, pr, xMin, xMax, false, yMin, yMax, bgColor, axisTextColor, borderColor);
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

void WavePlotItem::paintLogicTracks(QPainter *painter, const QRectF &pr, double xMin, double xMax,
                                    const QColor &bgColor, const QColor &gridColor,
                                    const QColor &axisTextColor, const QColor &borderColor)
{
    const double xSpan = qMax(1e-6, xMax - xMin);
    auto mapX = [&](double x) -> double {
        return pr.left() + ((x - xMin) / xSpan) * pr.width();
    };

    QFont axisFont(QStringLiteral("Consolas"));
    axisFont.setPixelSize(10);
    painter->setFont(axisFont);

    // ── Vertical Grid + X Axis Labels ────────────────────────────
    const int targetXTicks = qBound(4, static_cast<int>(pr.width() / 95.0), 12);
    const double xStep = niceStep(xSpan, targetXTicks);
    const double xFirst = std::ceil(xMin / xStep) * xStep;

    for (double xv = xFirst; xv <= xMax + xStep * 0.001; xv += xStep) {
        const double px = mapX(xv);
        if (px < pr.left() - 1.0 || px > pr.right() + 1.0)
            continue;
        painter->setPen(QPen(gridColor, 1.0));
        painter->drawLine(QPointF(px, pr.top()), QPointF(px, pr.bottom()));

        painter->setPen(axisTextColor);
        painter->drawText(QRectF(px - 34, pr.bottom() + 4, 68, 16),
                          Qt::AlignHCenter | Qt::AlignTop,
                          QStringLiteral("%1s").arg(formatAxisValue(xv)));
    }

    painter->setPen(QPen(borderColor, 1.0));
    painter->drawRect(pr);

    // Collect visible tracks in this group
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

    // Draw track labels in left margin and horizontal separators
    QFont labelFont(QStringLiteral("Segoe UI"));
    labelFont.setPixelSize(11);
    labelFont.setWeight(QFont::Medium);
    QFont stateFont(QStringLiteral("Consolas"));
    stateFont.setPixelSize(10);
    stateFont.setWeight(QFont::DemiBold);

    for (int r = 0; r < nTracks; ++r) {
        const int c = trackChIndices.at(r);
        const ScopeChannel &ch = channels.at(c);
        const double yTop = pr.top() + r * rowH;
        const double yBot = yTop + rowH;

        if (r > 0) {
            painter->setPen(QPen(gridColor, 1.0));
            painter->drawLine(QPointF(pr.left(), yTop), QPointF(pr.right(), yTop));
        }

        // Left track swatch + name
        painter->setBrush(ch.color);
        painter->setPen(Qt::NoPen);
        painter->drawEllipse(QPointF(10.0, yTop + rowH * 0.5), 3.5, 3.5);

        painter->setFont(labelFont);
        painter->setPen(m_darkTheme ? QColor("#F5F5F7") : QColor("#1D1D1F"));
        painter->drawText(QRectF(18.0, yTop, pr.left() - 24.0, rowH),
                          Qt::AlignLeft | Qt::AlignVCenter,
                          QFontMetricsF(labelFont).elidedText(ch.name, Qt::ElideRight, pr.left() - 24.0));
    }

    // ── Draw Logic / State Waveforms (Clipped) ───────────────────
    QRectF logicClip = pr;
    if (hasLimit)
        logicClip.setRight(qBound(pr.left(), mapX(limitX), pr.right()));
    painter->save();
    painter->setClipRect(logicClip);
    painter->setRenderHint(QPainter::Antialiasing, true);

    for (int r = 0; r < nTracks; ++r) {
        const int c = trackChIndices.at(r);
        const ScopeChannel &ch = channels.at(c);
        const int sCount = m_store->streamSampleCount(ch.streamId);
        if (sCount <= 0)
            continue;

        const double yTop = pr.top() + r * rowH;
        const double pad = qBound(3.0, rowH * 0.16, 8.0);
        const double yHigh = yTop + pad;
        const double yLow = yTop + rowH - pad;

        // Start from hold index <= xMin so transitions before the left edge still render across the viewport
        int iStart = m_store->streamFindHoldIndexForTimestamp(ch.streamId, xMin);
        if (iStart < 0)
            iStart = 0;
        const int iEnd = qMin(sCount - 1, m_store->streamFindIndexForTimestamp(ch.streamId, xMax));

        if (ch.kind == ScopeChannelKind::State) {
            // Render rounded state pills between state transitions
            painter->setFont(stateFont);
            int curState = static_cast<int>(std::llround(m_store->channelValueAt(c, iStart)));
            double segStartT = qMax(xMin, m_store->streamTimestampAt(ch.streamId, iStart));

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

            for (int i = iStart + 1; i <= iEnd; ++i) {
                const double ti = m_store->streamTimestampAt(ch.streamId, i);
                if (ti > xMax)
                    break;
                const int nextState = static_cast<int>(std::llround(m_store->channelValueAt(c, i)));
                if (nextState != curState) {
                    drawStateSeg(segStartT, ti, curState);
                    curState = nextState;
                    segStartT = ti;
                }
            }
            const double endT = qMax(segStartT, liveEndX);
            if (endT > segStartT)
                drawStateSeg(segStartT, endT, curState);
        } else {
            // Logic (1-bit digital step-hold waveform + translucent HIGH fill)
            QColor highFill = ch.color;
            highFill.setAlpha(m_darkTheme ? 48 : 34);
            QPen stepPen(ch.color, 1.6);
            stepPen.setJoinStyle(Qt::MiterJoin);

            QPainterPath path;
            bool curHigh = (m_store->channelValueAt(c, iStart) >= 0.5);
            double prevT = qMax(xMin, m_store->streamTimestampAt(ch.streamId, iStart));
            double prevX = qMax(pr.left(), mapX(prevT));
            double prevY = curHigh ? yHigh : yLow;
            path.moveTo(prevX, prevY);

            int lastToggleCol = -999;
            int togglesInCol = 0;

            for (int i = iStart + 1; i <= iEnd; ++i) {
                const double ti = m_store->streamTimestampAt(ch.streamId, i);
                if (ti > xMax)
                    break;
                const bool nextHigh = (m_store->channelValueAt(c, i) >= 0.5);
                const double nextX = mapX(ti);
                const int col = static_cast<int>(std::floor(nextX));

                if (nextHigh != curHigh) {
                    if (curHigh && nextX > prevX)
                        painter->fillRect(QRectF(prevX, yHigh, nextX - prevX, yLow - yHigh), highFill);

                    if (col == lastToggleCol) {
                        ++togglesInCol;
                        if (togglesInCol <= 2) {
                            path.lineTo(nextX, prevY);
                            path.lineTo(nextX, nextHigh ? yHigh : yLow);
                        }
                    } else {
                        lastToggleCol = col;
                        togglesInCol = 1;
                        path.lineTo(nextX, prevY);
                        path.lineTo(nextX, nextHigh ? yHigh : yLow);
                    }

                    curHigh = nextHigh;
                    prevX = nextX;
                    prevY = curHigh ? yHigh : yLow;
                }
            }

            const double endX = qMin(pr.right(), mapX(qMax(prevT, liveEndX)));
            if (endX > prevX) {
                if (curHigh)
                    painter->fillRect(QRectF(prevX, yHigh, endX - prevX, yLow - yHigh), highFill);
                path.lineTo(endX, prevY);
            }

            painter->setPen(stepPen);
            painter->setBrush(Qt::NoBrush);
            painter->drawPath(path);
        }
    }

    paintMarkers(painter, pr, xMin, hasLimit ? qMin(xMax, limitX) : xMax);
    painter->restore();

    painter->save();
    painter->setClipRect(pr);
    if (hasLimit && limitX >= xMin && limitX <= xMax) {
        const double px = mapX(limitX);
        painter->setPen(QPen(QColor(QStringLiteral("#0071E3")), 1.6));
        painter->drawLine(QPointF(px, pr.top()), QPointF(px, pr.bottom()));
    }
    paintCrosshair(painter, pr, xMin, xMax, true, 0.0, 1.0, bgColor, axisTextColor, borderColor);
    painter->restore();
}

void WavePlotItem::paintMarkers(QPainter *painter, const QRectF &pr, double xMin, double xMax)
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
        QColor mc = (m.level == 2) ? QColor("#FF453A")
                  : (m.level == 1 ? QColor("#FF9F0A") : QColor("#0071E3"));

        QPen linePen(mc, 1.1, Qt::DashLine);
        painter->setPen(linePen);
        painter->drawLine(QPointF(px, pr.top()), QPointF(px, pr.bottom()));

        if (!m.label.isEmpty()) {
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
}

void WavePlotItem::paintCrosshair(QPainter *painter, const QRectF &pr, double xMin, double xMax,
                                  bool logicMode, double yMin, double yMax,
                                  const QColor &bgColor, const QColor &axisTextColor, const QColor &borderColor)
{
    if (!m_store->hasAnySamples())
        return;

    const double xSpan = qMax(1e-6, xMax - xMin);
    const double ySpan = qMax(1e-9, yMax - yMin);

    // 1. Orange A reference cursor (Shift+Click to place/toggle, Shift+Right-Click to clear)
    if (m_store->anchorActive()) {
        const double ax = m_store->anchorX();
        const double apx = pr.left() + ((ax - xMin) / xSpan) * pr.width();
        if (apx >= pr.left() && apx <= pr.right()) {
            const QColor aColor(QStringLiteral("#FF9F0A"));
            painter->setPen(QPen(aColor, 1.6, Qt::SolidLine));
            painter->drawLine(QPointF(apx, pr.top()), QPointF(apx, pr.bottom()));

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

    const QColor crossColor = m_darkTheme ? QColor(255, 255, 255, 110) : QColor(0, 113, 227, 130);
    painter->setPen(QPen(crossColor, 1.0, Qt::DashLine));
    painter->drawLine(QPointF(px, pr.top()), QPointF(px, pr.bottom()));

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

    QFont hudFont(QStringLiteral("Consolas"));
    hudFont.setPixelSize(11);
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

    const double lineH = 16.0;
    const double boxW = maxW + 18.0;
    const double boxH = (hudLines.size() + 1) * lineH + 12.0;
    double boxX = px + 12.0;
    if (boxX + boxW > pr.right() - 6.0)
        boxX = px - boxW - 12.0;
    boxX = qMax(pr.left() + 6.0, boxX);
    const double boxY = pr.top() + 8.0;

    const QRectF hudRect(boxX, boxY, boxW, boxH);
    painter->setBrush(m_darkTheme ? QColor(28, 28, 32, 232) : QColor(255, 255, 255, 238));
    painter->setPen(QPen(borderColor, 1.0));
    painter->drawRoundedRect(hudRect, 8.0, 8.0);

    painter->setPen(axisTextColor);
    painter->drawText(QRectF(boxX + 9, boxY + 6, boxW - 18, lineH), Qt::AlignLeft | Qt::AlignVCenter, tHeader);

    for (int i = 0; i < hudLines.size(); ++i) {
        const double rowY = boxY + 6 + (i + 1) * lineH;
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
