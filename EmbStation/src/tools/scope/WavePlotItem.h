#ifndef WAVEPLOTITEM_H
#define WAVEPLOTITEM_H

#include "ScopeDataStore.h"

#include <QQuickPaintedItem>
#include <QTimer>

class WavePlotItem : public QQuickPaintedItem
{
    Q_OBJECT
    Q_PROPERTY(QObject *store READ store WRITE setStore NOTIFY storeChanged)
    Q_PROPERTY(int groupId READ groupId WRITE setGroupId NOTIFY groupIdChanged)
    Q_PROPERTY(bool darkTheme READ darkTheme WRITE setDarkTheme NOTIFY darkThemeChanged)

public:
    explicit WavePlotItem(QQuickItem *parent = nullptr);

    QObject *store() const { return m_store; }
    void setStore(QObject *storeObj);

    int groupId() const { return m_groupId; }
    void setGroupId(int id);

    bool darkTheme() const { return m_darkTheme; }
    void setDarkTheme(bool dark);

    void paint(QPainter *painter) override;

signals:
    void storeChanged();
    void groupIdChanged();
    void darkThemeChanged();

protected:
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *event) override;

private:
    void scheduleRepaint();
    bool isLogicGroup() const;
    QRectF plotRect() const;
    void resolveYRange(double xMin, double xMax, double *outYMin, double *outYMax) const;
    void paintAnalogPlot(QPainter *painter, const QRectF &pr, double xMin, double xMax,
                         const QColor &bgColor, const QColor &gridColor, const QColor &zeroLineColor,
                         const QColor &axisTextColor, const QColor &borderColor);
    void paintLogicTracks(QPainter *painter, const QRectF &pr, double xMin, double xMax,
                          const QColor &bgColor, const QColor &gridColor,
                          const QColor &axisTextColor, const QColor &borderColor);
    void paintMarkers(QPainter *painter, const QRectF &pr, double xMin, double xMax);
    void paintCrosshair(QPainter *painter, const QRectF &pr, double xMin, double xMax,
                        bool logicMode, double yMin, double yMax,
                        const QColor &bgColor, const QColor &axisTextColor, const QColor &borderColor);

    double pixelToX(double px, const QRectF &pr) const;
    double pixelToY(double py, const QRectF &pr, double yMin, double yMax) const;
    static double niceStep(double range, int targetTicks);
    static QString formatAxisValue(double v);

    ScopeDataStore *m_store = nullptr;
    int m_groupId = 1;
    bool m_darkTheme = false;

    QTimer m_repaintTimer;
    bool m_repaintPending = false;

    bool m_dragging = false;
    QPointF m_lastDragPos;
    double m_dragStartYMin = -10.0;
    double m_dragStartYMax = 10.0;
    double m_lastResolvedYMin = -10.0;
    double m_lastResolvedYMax = 10.0;
};

#endif // WAVEPLOTITEM_H
