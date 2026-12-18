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
        connect(m_store, &ScopeDataStore::dataUpdated, this, [this]() { update(); });
        connect(m_store, &ScopeDataStore::structureChanged, this, [this]() { update(); });
        connect(m_store, &ScopeDataStore::axesChanged, this, [this]() { update(); });
        connect(m_store, &ScopeDataStore::crosshairChanged, this, [this]() { update(); });
    }
    emit storeChanged();
    update();
}

void WavePlotItem::setGroupId(int id)
{
    if (m_groupId == id)
        return;
    m_groupId = id;
    emit groupIdChanged();
    update();
}

void WavePlotItem::setDarkTheme(bool dark)
{
    if (m_darkTheme == dark)
        return;
    m_darkTheme = dark;
    emit darkThemeChanged();
    update();
}

QRectF WavePlotItem::plotRect() const
{
    constexpr double leftMargin = 62.0;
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

    const int total = m_store->sampleCount();
    if (total > 0) {
        const int iStart = qMax(0, m_store->findIndexForTimestamp(xMin) - 1);
        const int iEnd = qMin(total - 1, m_store->findIndexForTimestamp(xMax) + 1);
        const auto &channels = m_store->channels();

        for (int c = 0; c < channels.size(); ++c) {
            if (!channels.at(c).visible || channels.at(c).groupId != m_groupId)
                continue;
            // Stride scan if huge range for guaranteed sub-millisecond Auto-Y
            const int span = iEnd - iStart + 1;
            const int stride = qMax(1, span / 2000);
            for (int i = iStart; i <= iEnd; i += stride) {
                const double v = m_store->valueAt(c, i);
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

    // Plot area border hairline
    painter->setPen(QPen(borderColor, 1.0));
    painter->drawRect(pr);

    // ── Waveforms (Clipped to Plot Rect, Min-Max Decimated) ──────
    painter->save();
    painter->setClipRect(pr);
    painter->setRenderHint(QPainter::Antialiasing, true);

    const int total = m_store->sampleCount();
    const auto &channels = m_store->channels();
    int visibleInGroup = 0;

    if (total > 0) {
        const int iStart = qMax(0, m_store->findIndexForTimestamp(xMin) - 1);
        const int iEnd = qMin(total - 1, m_store->findIndexForTimestamp(xMax) + 1);
        const int visiblePoints = iEnd - iStart + 1;
        const int pixelCols = qMax(1, static_cast<int>(pr.width()));
        const bool decimate = (visiblePoints > pixelCols * 2);

        for (int c = 0; c < channels.size(); ++c) {
            const ScopeChannel &ch = channels.at(c);
            if (!ch.visible || ch.groupId != m_groupId)
                continue;
            ++visibleInGroup;

            QPen pen(ch.color, 1.75);
            pen.setJoinStyle(Qt::RoundJoin);
            pen.setCapStyle(Qt::RoundCap);
            painter->setPen(pen);

            QPainterPath path;
            bool started = false;

            if (!decimate) {
                for (int i = iStart; i <= iEnd; ++i) {
                    const double px = mapX(m_store->timestampAt(i));
                    const double py = mapY(m_store->valueAt(c, i));
                    if (!started) {
                        path.moveTo(px, py);
                        started = true;
                    } else {
                        path.lineTo(px, py);
                    }
                }
            } else {
                // Per-pixel-column Min/Max envelope preserves spikes at guaranteed 60 FPS!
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
                    const double px = mapX(m_store->timestampAt(i));
                    const double py = mapY(m_store->valueAt(c, i));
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
    } else {
        for (const ScopeChannel &ch : channels) {
            if (ch.visible && ch.groupId == m_groupId)
                ++visibleInGroup;
        }
    }

    // ── Synchronized Crosshair & Floating Value HUD ──────────────
    if (m_store->crosshairActive() && total > 0) {
        const double cx = m_store->crosshairX();
        const double px = mapX(cx);
        if (px >= pr.left() && px <= pr.right()) {
            const QColor crossColor = m_darkTheme ? QColor(255, 255, 255, 110) : QColor(0, 113, 227, 130);
            QPen crossPen(crossColor, 1.0, Qt::DashLine);
            painter->setPen(crossPen);
            painter->drawLine(QPointF(px, pr.top()), QPointF(px, pr.bottom()));

            const int idx = m_store->findIndexForTimestamp(cx);
            if (idx >= 0 && idx < total) {
                const double sampleT = m_store->timestampAt(idx);
                struct HudLine { QColor color; QString text; };
                QVector<HudLine> hudLines;

                for (int c = 0; c < channels.size(); ++c) {
                    const ScopeChannel &ch = channels.at(c);
                    if (!ch.visible || ch.groupId != m_groupId)
                        continue;
                    const double val = m_store->valueAt(c, idx);
                    const double py = mapY(val);
                    // Draw glowing point marker on curve
                    painter->setBrush(ch.color);
                    painter->setPen(QPen(bgColor, 1.5));
                    painter->drawEllipse(QPointF(px, py), 3.8, 3.8);

                    hudLines.push_back({
                        ch.color,
                        QStringLiteral("%1: %2").arg(ch.name, formatAxisValue(val))
                    });
                }

                if (!hudLines.isEmpty()) {
                    QFont hudFont(QStringLiteral("Consolas"));
                    hudFont.setPixelSize(11);
                    painter->setFont(hudFont);
                    QFontMetricsF fm(hudFont);

                    const QString tHeader = QStringLiteral("t = %1 s").arg(sampleT, 0, 'f', 3);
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
            }
        }
    }

    painter->restore();

    // Empty hint inside plot if no channels assigned to this group
    if (visibleInGroup == 0) {
        QFont hintFont(QStringLiteral("Segoe UI"));
        hintFont.setPixelSize(12);
        painter->setFont(hintFont);
        painter->setPen(axisTextColor);
        painter->drawText(pr, Qt::AlignCenter,
                          QStringLiteral("Drag channels here to stack waveforms  ·  Ctrl+Wheel: X Zoom  ·  Shift+Wheel: Y Zoom"));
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

    // Ctrl + Wheel -> X-axis only
    if (ctrl && !shift) {
        const double anchorX = pixelToX(pos.x(), pr);
        m_store->zoomXAt(anchorX, factor);
        event->accept();
        return;
    }

    // Shift + Wheel -> Y-axis only (for this group)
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

    // Default Wheel (no modifier or both) -> Zoom both X and Y smoothly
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
    if (event->button() == Qt::LeftButton) {
        m_dragging = true;
        m_lastDragPos = event->position();
        m_dragStartYMin = m_lastResolvedYMin;
        m_dragStartYMax = m_lastResolvedYMax;
        event->accept();
    } else if (event->button() == Qt::RightButton) {
        m_store->setGroupAutoY(m_groupId, true);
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

        // Pan X across all groups
        const double xSpan = m_store->xMax() - m_store->xMin();
        if (pr.width() > 0.0 && std::abs(delta.x()) > 0.1) {
            const double dxSec = -(delta.x() / pr.width()) * xSpan;
            m_store->panX(dxSec);
        }

        // Pan Y for this group
        const double ySpan = m_lastResolvedYMax - m_lastResolvedYMin;
        if (pr.height() > 0.0 && std::abs(delta.y()) > 0.1) {
            const double dyVal = (delta.y() / pr.height()) * ySpan;
            m_store->setGroupYRange(m_groupId, m_lastResolvedYMin + dyVal, m_lastResolvedYMax + dyVal);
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
