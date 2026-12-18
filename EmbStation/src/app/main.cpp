#include <QColor>
#include <QGuiApplication>
#include <QIcon>
#include <QPalette>
#include <QQmlApplicationEngine>
#include <QQuickStyle>

#include "AppBootstrap.h"

int main(int argc, char *argv[])
{
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QGuiApplication app(argc, argv);
    app.setWindowIcon(QIcon(QStringLiteral(":/icons/app.png")));

    QPalette pal = app.palette();
    pal.setColor(QPalette::Highlight, QColor(QStringLiteral("#0071E3")));
    pal.setColor(QPalette::HighlightedText, QColor(QStringLiteral("#FFFFFF")));
    app.setPalette(pal);

    QCoreApplication::setOrganizationName(QStringLiteral("EmbStation"));
    QCoreApplication::setOrganizationDomain(QStringLiteral("local.embstation"));
    QCoreApplication::setApplicationName(QStringLiteral("EmbStation"));
    QCoreApplication::setApplicationVersion(QStringLiteral("3.0.0"));

    QQmlApplicationEngine engine;
    AppBootstrap bootstrap;
    bootstrap.initialize(engine);

    const QUrl url(QStringLiteral("qrc:/main.qml"));
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreated,
                     &app, [url](QObject *obj, const QUrl &objUrl) {
        if (!obj && url == objUrl)
            QCoreApplication::exit(-1);
    }, Qt::QueuedConnection);
    engine.load(url);

    return app.exec();
}
