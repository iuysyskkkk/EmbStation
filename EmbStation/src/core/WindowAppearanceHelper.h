#ifndef WINDOWAPPEARANCEHELPER_H
#define WINDOWAPPEARANCEHELPER_H

#include <QColor>
#include <QObject>

class WindowAppearanceHelper : public QObject
{
    Q_OBJECT
public:
    explicit WindowAppearanceHelper(QObject *parent = nullptr);

    Q_INVOKABLE void applyTitleBarTheme(QObject *windowObj,
                                        bool dark,
                                        const QColor &captionColor = QColor(),
                                        const QColor &textColor = QColor()) const;
};

#endif // WINDOWAPPEARANCEHELPER_H
