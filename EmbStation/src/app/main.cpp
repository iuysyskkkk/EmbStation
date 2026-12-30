#include <QColor>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QIcon>
#include <QPalette>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTextStream>
#include <QTimer>
#include <cstring>

#include "AppBootstrap.h"
#include "AppVersion.h"
#include "core/WindowAppearanceHelper.h"
#include "mcp/McpServer.h"
#include "plugin/PluginManager.h"

int main(int argc, char *argv[])
{
    bool verifyQmlOnly = false;
    QStringList verifyPluginDirs;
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
        if (std::strcmp(argv[i], "--verify-plugin") == 0 && i + 1 < argc)
            verifyPluginDirs.append(QString::fromLocal8Bit(argv[++i]));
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

    if (!verifyPluginDirs.isEmpty()) {
        QTextStream out(stdout);
        int failures = 0;
        for (const QString &dir : verifyPluginDirs) {
            ToolDescriptor desc;
            QString err;
            if (!PluginManager::parseManifest(dir, &desc, &err)) {
                ++failures;
                out << "FAIL MANIFEST: " << dir << " -> " << err << "\n";
                continue;
            }
            QQmlComponent comp(&engine, QUrl(desc.qmlSource));
            if (comp.status() != QQmlComponent::Ready) {
                ++failures;
                out << "FAIL QML: " << desc.id << " (" << desc.qmlSource << ")\n" << comp.errorString() << "\n";
                continue;
            }
            if (desc.backendType == QStringLiteral("c-abi")) {
                NativeToolBackend::CapabilityFlags caps;
                caps.bleClient    = desc.permissions.contains(QStringLiteral("ble.client"));
                caps.serialClient = desc.permissions.contains(QStringLiteral("serial.client"));
                caps.jlinkClient  = desc.permissions.contains(QStringLiteral("jlink.client"));
                caps.sshClient    = desc.permissions.contains(QStringLiteral("ssh.client"));
                auto backend = NativeToolBackend::load(
                    desc.backendPath, desc.id, nullptr, nullptr, caps, {}, &err);
                if (!backend) {
                    ++failures;
                    out << "FAIL DLL: " << desc.id << " (" << desc.backendPath << ") -> " << err << "\n";
                    continue;
                }
                const QString ping = backend->invoke(QStringLiteral("get_state"), QStringLiteral("{}"));
                out << "OK  PLUGIN: " << desc.id << " (QML + DLL, state=" << ping.left(96) << ")\n";
            } else {
                out << "OK  PLUGIN: " << desc.id << " (QML)\n";
            }
        }
        out.flush();
        return failures == 0 ? 0 : 1;
    }

    if (verifyQmlOnly) {
        const QStringList pages = {
            QStringLiteral("qrc:/main.qml"),
            QStringLiteral("qrc:/components/JLinkRttConfigBar.qml"),
            QStringLiteral("qrc:/tools/ble/BleToolPage.qml"),
            QStringLiteral("qrc:/tools/serial/SerialToolPage.qml"),
            QStringLiteral("qrc:/tools/serial/SftpBrowserPane.qml"),
            QStringLiteral("qrc:/tools/ssh/SshToolPage.qml"),
            QStringLiteral("qrc:/tools/scope/ScopeToolPage.qml"),
            QStringLiteral("qrc:/tools/scope/ScopeFftPanel.qml"),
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

    bootstrap.startBackgroundServices();
    const QUrl url(QStringLiteral("qrc:/main.qml"));
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreated,
                     &app, [&app, url](QObject *obj, const QUrl &objUrl) {
        if (!obj && url == objUrl) {
            QCoreApplication::exit(-1);
            return;
        }
        auto *win = qobject_cast<QQuickWindow *>(obj);
        if (!win)
            return;

        QPointer<QQuickWindow> winGuard(win);
        auto recoverSceneGraph = [winGuard]() {
            if (!winGuard || !winGuard->isVisible())
                return;
            winGuard->releaseResources();
            if (winGuard->isExposed())
                winGuard->update();
        };

        // Recover gracefully from overnight D3D11/RHI device loss, DPMS monitor-off, or WDDM TDR
        QObject::connect(win, &QQuickWindow::sceneGraphError, win,
                         [recoverSceneGraph](QQuickWindow::SceneGraphError, const QString &) {
                             QTimer::singleShot(150, recoverSceneGraph);
                         });
        QObject::connect(win, &QWindow::visibilityChanged, win, [winGuard](QWindow::Visibility vis) {
            if (vis != QWindow::Hidden && vis != QWindow::Minimized && winGuard && winGuard->isExposed())
                winGuard->update();
        });
        QObject::connect(win, &QWindow::activeChanged, win, [winGuard]() {
            if (winGuard && winGuard->isActive() && winGuard->isExposed())
                winGuard->update();
        });
        QObject::connect(&app, &QGuiApplication::applicationStateChanged, win,
                         [winGuard](Qt::ApplicationState state) {
                             if (state == Qt::ApplicationActive && winGuard && winGuard->isExposed())
                                 winGuard->update();
                         });
        if (auto *helper = WindowAppearanceHelper::activeInstance()) {
            QObject::connect(helper, &WindowAppearanceHelper::displayOrPowerResumed,
                             win, recoverSceneGraph);
        }
    }, Qt::QueuedConnection);
    engine.load(url);

    return app.exec();
}
