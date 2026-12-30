#ifndef WAVEPLOTITEM_H
#define WAVEPLOTITEM_H

#include "ScopeDataStore.h"

#include <QQuickItem>
#include <QTimer>

class WavePlotOverlayItem;

class WavePlotItem : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(QObject *store READ store WRITE setStore NOTIFY storeChanged)
    Q_PROPERTY(int groupId READ groupId WRITE setGroupId NOTIFY groupIdChanged)
    Q_PROPERTY(bool darkTheme READ darkTheme WRITE setDarkTheme NOTIFY darkThemeChanged)
    Q_PROPERTY(bool showXAxis READ showXAxis WRITE setShowXAxis NOTIFY showXAxisChanged)

public:
    explicit WavePlotItem(QQuickItem *parent = nullptr);

    QObject *store() const { return m_store; }
    void setStore(QObject *storeObj);

    int groupId() const { return m_groupId; }
    void setGroupId(int id);

    bool darkTheme() const { return m_darkTheme; }
    void setDarkTheme(bool dark);

    bool showXAxis() const { return m_showXAxis; }
    void setShowXAxis(bool show);

    // Invoked by child WavePlotOverlayItem to render sparse text/badges/HUD only
    void paintOverlay(QPainter *painter);

signals:
    void storeChanged();
    void groupIdChanged();
    void darkThemeChanged();
    void showXAxisChanged();

protected:
    void updatePolish() override;
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *data) override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void itemChange(ItemChange change, const ItemChangeData &value) override;

    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *event) override;

private:
    void scheduleRepaint(bool immediateOverlay = false, bool curvesChanged = true);
    void scheduleDataRepaint();
    void scheduleInteractiveRepaint();
    void scheduleCrosshairRepaint();
    bool canRenderNow() const;
    bool isLogicGroup() const;
    QRectF plotRect() const;
    void resolveYRange(double xMin, double xMax, double *outYMin, double *outYMax, bool allowSmoothUpdate = false) const;

    void paintAnalogOverlay(QPainter *painter, const QRectF &pr, double xMin, double xMax,
                            const QColor &bgColor, const QColor &axisTextColor, const QColor &borderColor);
    void paintLogicOverlay(QPainter *painter, const QRectF &pr, double xMin, double xMax,
                           const QColor &bgColor, const QColor &axisTextColor, const QColor &borderColor);
    void paintMarkerTags(QPainter *painter, const QRectF &pr, double xMin, double xMax);
    void paintCrosshairHud(QPainter *painter, const QRectF &pr, double xMin, double xMax,
                           bool logicMode, double yMin, double yMax,
                           const QColor &bgColor, const QColor &axisTextColor, const QColor &borderColor);

    double pixelToX(double px, const QRectF &pr) const;
    double pixelToY(double py, const QRectF &pr, double yMin, double yMax) const;
    static double niceStep(double range, int targetTicks);
    static QString formatAxisValue(double v);

    ScopeDataStore *m_store = nullptr;
    int m_groupId = 1;
    bool m_darkTheme = false;
    bool m_showXAxis = true;

    WavePlotOverlayItem *m_overlay = nullptr;

    QTimer m_repaintTimer;
    bool m_repaintPending = false;
    QTimer m_overlayTimer;
    bool m_overlayPending = false;
    bool m_curvesDirty = true;
    bool m_crosshairDirty = true;

    bool m_dragging = false;
    QPointF m_lastDragPos;
    double m_dragStartYMin = -10.0;
    double m_dragStartYMax = 10.0;
    mutable double m_lastResolvedYMin = -10.0;
    mutable double m_lastResolvedYMax = 10.0;
    mutable bool m_autoYInitialized = false;
    mutable double m_autoYStableMin = -10.0;
    mutable double m_autoYStableMax = 10.0;
    mutable bool m_yRangeResolved = false;

    // Last overlay snapshot to skip redundant 25 FPS full-canvas QImage repaints when unchanged
    double m_overlayLastYMin = 0.0;
    double m_overlayLastYMax = 0.0;
    bool m_overlayHasPainted = false;
    QMetaObject::Connection m_windowExposedConn;
};

#endif // WAVEPLOTITEM_H
