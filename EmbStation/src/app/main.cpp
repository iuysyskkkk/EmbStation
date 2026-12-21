#include <QColor>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QIcon>
#include <QPalette>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickStyle>
#include <QTextStream>
#include <cstring>

#include "AppBootstrap.h"
#include "AppVersion.h"
#include "mcp/McpServer.h"

int main(int argc, char *argv[])
{
    bool verifyQmlOnly = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--mcp-stdio") == 0) {
            QCoreApplication app(argc, argv);
            QCoreApplication::setOrganizationName(QStringLiteral("EmbStation"));
            QCoreApplication::setOrganizationDomain(QStringLiteral("local.embstation"));
            QCoreApplication::setApplicationName(QStringLiteral("EmbStation"));
            QCoreApplication::setApplicationVersion(QLatin1String(EmbStation::kAppVersion));
            return McpServer::runStdioBridge();
        }
        if (std::strcmp(argv[i], "--verify-qml") == 0)
            verifyQmlOnly = true;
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
    QCoreApplication::setApplicationVersion(QLatin1String(EmbStation::kAppVersion));

    QQmlApplicationEngine engine;
    AppBootstrap bootstrap;
    bootstrap.initialize(engine);

    if (verifyQmlOnly) {
        const QStringList pages = {
            QStringLiteral("qrc:/main.qml"),
            QStringLiteral("qrc:/components/JLinkRttConfigBar.qml"),
            QStringLiteral("qrc:/tools/ble/BleToolPage.qml"),
            QStringLiteral("qrc:/tools/serial/SerialToolPage.qml"),
            QStringLiteral("qrc:/tools/serial/SftpBrowserPane.qml"),
            QStringLiteral("qrc:/tools/ssh/SshToolPage.qml"),
            QStringLiteral("qrc:/tools/scope/ScopeToolPage.qml"),
            QStringLiteral("qrc:/tools/utility/protocol/ProtocolCalcPage.qml"),
            QStringLiteral("qrc:/tools/utility/firmware_diff/FirmwareDiffPage.qml"),
            QStringLiteral("qrc:/tools/utility/crypto/CryptoCalcPage.qml")
        };
        QTextStream out(stdout);
        int failures = 0;
        for (const QString &p : pages) {
            QQmlComponent comp(&engine, QUrl(p));
            if (comp.status() != QQmlComponent::Ready) {
                ++failures;
                out << "FAIL: " << p << "\n" << comp.errorString() << "\n";
            } else {
                out << "OK  : " << p << "\n";
            }
        }
        out.flush();
        return failures == 0 ? 0 : 1;
    }

    const QUrl url(QStringLiteral("qrc:/main.qml"));
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreated,
                     &app, [url](QObject *obj, const QUrl &objUrl) {
        if (!obj && url == objUrl)
            QCoreApplication::exit(-1);
    }, Qt::QueuedConnection);
    engine.load(url);

    return app.exec();
}
