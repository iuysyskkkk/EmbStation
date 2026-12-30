#ifndef WINDOWAPPEARANCEHELPER_H
#define WINDOWAPPEARANCEHELPER_H

#include <QColor>
#include <QObject>

class WindowAppearanceHelper : public QObject
{
    Q_OBJECT
public:
    explicit WindowAppearanceHelper(QObject *parent = nullptr);
    ~WindowAppearanceHelper() override;

    static WindowAppearanceHelper *activeInstance();

    Q_INVOKABLE void applyTitleBarTheme(QObject *windowObj,
                                        bool dark,
                                        const QColor &captionColor = QColor(),
                                        const QColor &textColor = QColor());
    Q_INVOKABLE bool isShiftPressed() const;

signals:
    void displayOrPowerResumed();
    void deviceTopologyChanged();

private:
    void installNativeEventFilter();
    void scheduleDisplayResume();
    void scheduleDeviceTopologyChanged();

    void *m_nativeFilter = nullptr;
    void *m_registeredWtsHwnd = nullptr;
    bool m_resumePending = false;
    bool m_deviceChangePending = false;
};

#endif // WINDOWAPPEARANCEHELPER_H
