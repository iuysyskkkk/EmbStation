#include <QColor>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QIcon>
#include <QPalette>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <cstring>

#include "AppBootstrap.h"
#include "mcp/McpServer.h"

int main(int argc, char *argv[])
{
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--mcp-stdio") == 0) {
            QCoreApplication app(argc, argv);
            QCoreApplication::setOrganizationName(QStringLiteral("EmbStation"));
            QCoreApplication::setOrganizationDomain(QStringLiteral("local.embstation"));
            QCoreApplication::setApplicationName(QStringLiteral("EmbStation"));
            QCoreApplication::setApplicationVersion(QStringLiteral("4.0.0"));
            return McpServer::runStdioBridge();
        }
    }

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
    QCoreApplication::setApplicationVersion(QStringLiteral("4.0.0"));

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
