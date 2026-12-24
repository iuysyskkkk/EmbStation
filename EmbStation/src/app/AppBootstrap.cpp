#include "AppBootstrap.h"
#include "tools/scope/WavePlotItem.h"
#include "transport/JLinkSessionHub.h"

#include <QCoreApplication>
#include <QQmlContext>
#include <QtQml>

AppBootstrap::AppBootstrap(QObject *parent)
    : QObject(parent)
    , m_i18nManager(this)
    , m_exportService(this)
    , m_clipboard(this)
    , m_windowAppearance(this)
    , m_toolRegistry(this)
    , m_bleVm(&m_exportService, &m_clipboard, this)
    , m_serialVm(&m_exportService, &m_clipboard, this)
    , m_sshVm(&m_exportService, &m_clipboard, this)
    , m_scopeVm(&m_exportService, &m_clipboard, this)
    , m_protocolCalcVm(&m_clipboard, this)
    , m_fwDiffVm(&m_exportService, &m_clipboard, this)
    , m_cryptoCalcVm(&m_exportService, &m_clipboard, this)
    , m_pluginManager(&m_toolRegistry, &m_exportService, &m_clipboard, m_scopeVm.dataSink(), this)
    , m_mcpServer(McpServer::Dependencies{
                      &m_toolRegistry,
                      &m_serialVm,
                      &m_bleVm,
                      &m_scopeVm,
                      m_scopeVm.dataStore(),
                      &m_fwDiffVm,
                      &m_clipboard,
                      &m_sshVm
                  },
                  this)
{
    registerTools();
    m_pluginManager.setWorkbenchBleHintProvider([this]() {
        return QVariantMap{
            { QStringLiteral("address"), m_bleVm.activeAddress() },
            { QStringLiteral("name"), m_bleVm.activeDeviceName() },
            { QStringLiteral("state"), m_bleVm.connectState() }
        };
    });
    m_pluginManager.scanPlugins();
    m_pluginManager.applySavedToolPreferences();
    bindToolStatuses();
    connect(&m_i18nManager, &I18nManager::languageChanged, &m_toolRegistry, &ToolRegistry::retranslate);
}

void AppBootstrap::registerTools()
{
    // Add new tools here — SidebarNav, shortcuts (Ctrl+1..9), tool caching,
    // and dual-pane Split View adapt automatically with zero shell changes.
    m_toolRegistry.registerTool({
        QStringLiteral("ble"),
        QStringLiteral("Bluetooth LE"),
        QStringLiteral("GATT Scanner & Inspector"),
        QStringLiteral("Connect"),
        QStringLiteral("BT"),
        QStringLiteral("qrc:/tools/ble/BleToolPage.qml"),
        QStringLiteral("Idle"),
        false
    });

    m_toolRegistry.registerTool({
        QStringLiteral("serial"),
        QStringLiteral("Serial / RTT"),
        QStringLiteral("UART, USB-CDC & Native J-Link RTT Viewer"),
        QStringLiteral("Connect"),
        QStringLiteral("COM"),
        QStringLiteral("qrc:/tools/serial/SerialToolPage.qml"),
        QStringLiteral("Closed"),
        false
    });

    m_toolRegistry.registerTool({
        QStringLiteral("ssh"),
        QStringLiteral("SSH Terminal"),
        QStringLiteral("Interactive SSH & SFTP File Browser"),
        QStringLiteral("Connect"),
        QStringLiteral("SSH"),
        QStringLiteral("qrc:/tools/ssh/SshToolPage.qml"),
        QStringLiteral("Idle"),
        false
    });

    m_toolRegistry.registerTool({
        QStringLiteral("wave-scope"),
        QStringLiteral("Wave Scope"),
        QStringLiteral("Multi-Source Real-Time Plotter"),
        QStringLiteral("Connect"),
        QStringLiteral("WAV"),
        QStringLiteral("qrc:/tools/scope/ScopeToolPage.qml"),
        QStringLiteral("Idle"),
        false
    });

    m_toolRegistry.registerTool({
        QStringLiteral("protocol-lab"),
        QStringLiteral("Protocol Lab"),
        QStringLiteral("CRC, Checksum & Endian Inspector"),
        QStringLiteral("Utilities"),
        QStringLiteral("HEX"),
        QStringLiteral("qrc:/tools/utility/protocol/ProtocolCalcPage.qml"),
        QStringLiteral("Ready"),
        false
    });

    m_toolRegistry.registerTool({
        QStringLiteral("firmware-diff"),
        QStringLiteral("Firmware Diff"),
        QStringLiteral("MCU BIN / HEX / S19 Comparator"),
        QStringLiteral("Utilities"),
        QStringLiteral("BIN"),
        QStringLiteral("qrc:/tools/utility/firmware_diff/FirmwareDiffPage.qml"),
        QStringLiteral("Drop files"),
        false
    });

    m_toolRegistry.registerTool({
        QStringLiteral("crypto-lab"),
        QStringLiteral("Crypto Lab"),
        QStringLiteral("AES, SM4, CMAC, Hash & HMAC"),
        QStringLiteral("Utilities"),
        QStringLiteral("KEY"),
        QStringLiteral("qrc:/tools/utility/crypto/CryptoCalcPage.qml"),
        QStringLiteral("Ready"),
        false
    });
}

void AppBootstrap::bindToolStatuses()
{
    auto syncBleStatus = [this]() {
        const QString st = m_bleVm.connectState();
        if (st == QStringLiteral("Ready") || st == QStringLiteral("Connected")) {
            const QString label = m_bleVm.activeDeviceName().isEmpty()
                ? m_bleVm.activeAddress()
                : m_bleVm.activeDeviceName();
            m_toolRegistry.updateToolStatus(QStringLiteral("ble"),
                                            QStringLiteral("%1 · MTU %2").arg(label).arg(m_bleVm.mtu()),
                                            true);
        } else if (m_bleVm.isScanning()) {
            m_toolRegistry.updateToolStatus(QStringLiteral("ble"), QStringLiteral("Scanning"), true);
        } else if (st != QStringLiteral("Disconnected")) {
            m_toolRegistry.updateToolStatus(QStringLiteral("ble"), st, false);
        } else {
            m_toolRegistry.updateToolStatus(QStringLiteral("ble"), QStringLiteral("Idle"), false);
        }
    };

    connect(&m_bleVm, &BleViewModel::scanStateChanged, this, syncBleStatus);
    connect(&m_bleVm, &BleViewModel::statePropsChanged, this, syncBleStatus);
    connect(&m_bleVm, &BleViewModel::mtuChanged, this, syncBleStatus);

    auto syncSerialStatus = [this]() {
        if (m_serialVm.connected()) {
            const QString phase = m_serialVm.connectionState();
            QString label;
            if (phase == QStringLiteral("Connecting"))
                label = QStringLiteral("Connecting...");
            else if (phase == QStringLiteral("Authenticating"))
                label = QStringLiteral("Auth...");
            else if (m_serialVm.activeBaudRate() > 0)
                label = QStringLiteral("%1 · %2").arg(m_serialVm.activePort()).arg(m_serialVm.activeBaudRate());
            else
                label = m_serialVm.activePort();
            m_toolRegistry.updateToolStatus(QStringLiteral("serial"), label, phase == QStringLiteral("Connected"));
        } else if (m_serialVm.waitingReconnect()) {
            m_toolRegistry.updateToolStatus(
                QStringLiteral("serial"),
                QStringLiteral("Waiting %1").arg(m_serialVm.reconnectPort()),
                false);
        } else {
            m_toolRegistry.updateToolStatus(QStringLiteral("serial"), QStringLiteral("Closed"), false);
        }
    };

    connect(&m_serialVm, &SerialViewModel::connectedChanged, this, syncSerialStatus);
    connect(&m_serialVm, &SerialViewModel::activePortChanged, this, syncSerialStatus);
    connect(&m_serialVm, &SerialViewModel::connectionStateChanged, this, syncSerialStatus);

    auto syncSshStatus = [this]() {
        if (m_sshVm.connected()) {
            const QString phase = m_sshVm.connectionState();
            QString label = m_sshVm.activeHostLabel();
            if (phase == QStringLiteral("Connecting"))
                label = QStringLiteral("Connecting...");
            else if (phase == QStringLiteral("Authenticating"))
                label = QStringLiteral("Auth...");
            m_toolRegistry.updateToolStatus(QStringLiteral("ssh"), label, phase == QStringLiteral("Connected"));
        } else {
            m_toolRegistry.updateToolStatus(QStringLiteral("ssh"), QStringLiteral("Idle"), false);
        }
    };

    connect(&m_sshVm, &SshViewModel::connectedChanged, this, syncSshStatus);
    connect(&m_sshVm, &SshViewModel::activeHostChanged, this, syncSshStatus);
    connect(&m_sshVm, &SshViewModel::connectionStateChanged, this, syncSshStatus);

    connect(&m_scopeVm, &ScopeViewModel::runtimeStateChanged, this, [this]() {
        if (m_scopeVm.connected()) {
            m_toolRegistry.updateToolStatus(QStringLiteral("wave-scope"), m_scopeVm.endpointSummary(), true);
        } else {
            m_toolRegistry.updateToolStatus(QStringLiteral("wave-scope"), QStringLiteral("Idle"), false);
        }
    });

    connect(&m_fwDiffVm, &FirmwareDiffViewModel::stateChanged, this, [this]() {
        if (m_fwDiffVm.hasComparison()) {
            const qint64 diffs = m_fwDiffVm.modifiedBytes() + m_fwDiffVm.leftOnlyBytes() + m_fwDiffVm.rightOnlyBytes();
            if (diffs == 0)
                m_toolRegistry.updateToolStatus(QStringLiteral("firmware-diff"), QStringLiteral("Identical"), true);
            else
                m_toolRegistry.updateToolStatus(QStringLiteral("firmware-diff"),
                                                QStringLiteral("%1 diff B").arg(diffs), true);
        } else if (m_fwDiffVm.fileALoaded() || m_fwDiffVm.fileBLoaded()) {
            m_toolRegistry.updateToolStatus(QStringLiteral("firmware-diff"), QStringLiteral("1 / 2 loaded"), false);
        } else {
            m_toolRegistry.updateToolStatus(QStringLiteral("firmware-diff"), QStringLiteral("Drop files"), false);
        }
    });
}

void AppBootstrap::initialize(QQmlApplicationEngine &engine)
{
    m_i18nManager.attachEngine(&engine);
    m_pluginManager.setQmlEngine(&engine);

    qmlRegisterSingletonType(QUrl(QStringLiteral("qrc:/theme/AppleTheme.qml")),
                             "AppleTheme", 1, 0, "AppleTheme");
    qmlRegisterType<WavePlotItem>("EmbScope", 1, 0, "WavePlot");

    // Register Apple UI Design System as `import EmbUI 1.0` for external disk QML plugins
    qmlRegisterType(QUrl(QStringLiteral("qrc:/components/AppleBadge.qml")),            "EmbUI", 1, 0, "AppleBadge");
    qmlRegisterType(QUrl(QStringLiteral("qrc:/components/AppleButton.qml")),           "EmbUI", 1, 0, "AppleButton");
    qmlRegisterType(QUrl(QStringLiteral("qrc:/components/AppleCard.qml")),             "EmbUI", 1, 0, "AppleCard");
    qmlRegisterType(QUrl(QStringLiteral("qrc:/components/AppleCheckBox.qml")),         "EmbUI", 1, 0, "AppleCheckBox");
    qmlRegisterType(QUrl(QStringLiteral("qrc:/components/AppleComboBox.qml")),         "EmbUI", 1, 0, "AppleComboBox");
    qmlRegisterType(QUrl(QStringLiteral("qrc:/components/AppleFloatingPanel.qml")),    "EmbUI", 1, 0, "AppleFloatingPanel");
    qmlRegisterType(QUrl(QStringLiteral("qrc:/components/AppleSegmentedControl.qml")), "EmbUI", 1, 0, "AppleSegmentedControl");
    qmlRegisterType(QUrl(QStringLiteral("qrc:/components/AppleSlider.qml")),           "EmbUI", 1, 0, "AppleSlider");
    qmlRegisterType(QUrl(QStringLiteral("qrc:/components/AppleSwitch.qml")),           "EmbUI", 1, 0, "AppleSwitch");
    qmlRegisterType(QUrl(QStringLiteral("qrc:/components/AppleTextField.qml")),        "EmbUI", 1, 0, "AppleTextField");

    QQmlContext *ctx = engine.rootContext();
    ctx->setContextProperty("i18n", &m_i18nManager);
    ctx->setContextProperty("toolRegistry", &m_toolRegistry);
    ctx->setContextProperty("pluginManager", &m_pluginManager);
    ctx->setContextProperty("mcpServer", &m_mcpServer);
    ctx->setContextProperty("jlinkHub", &JLinkSessionHub::instance());
    ctx->setContextProperty("clipboardHelper", &m_clipboard);
    ctx->setContextProperty("exportService", &m_exportService);
    ctx->setContextProperty("windowAppearance", &m_windowAppearance);
    ctx->setContextProperty("bleapp", &m_bleVm);
    ctx->setContextProperty("serialapp", &m_serialVm);
    ctx->setContextProperty("sshapp", &m_sshVm);
    ctx->setContextProperty("scopeapp", &m_scopeVm);
    ctx->setContextProperty("protocolCalc", &m_protocolCalcVm);
    ctx->setContextProperty("fwDiff", &m_fwDiffVm);
    ctx->setContextProperty("cryptoCalc", &m_cryptoCalcVm);
    ctx->setContextProperty("buildStamp", QString::fromLatin1(__DATE__ " " __TIME__));
    ctx->setContextProperty("qtVersion", QString::fromLatin1(qVersion()));
    ctx->setContextProperty("appVersion", QCoreApplication::applicationVersion());
}

void AppBootstrap::startBackgroundServices()
{
    if (m_mcpServer.autoStart())
        m_mcpServer.start();
}
