#ifndef APPBOOTSTRAP_H
#define APPBOOTSTRAP_H

#include <QObject>
#include <QQmlApplicationEngine>

#include "ToolRegistry.h"
#include "mcp/McpServer.h"
#include "plugin/PluginManager.h"
#include "core/ClipboardHelper.h"
#include "core/ExportService.h"
#include "core/I18nManager.h"
#include "core/WindowAppearanceHelper.h"
#include "tools/ble/BleViewModel.h"
#include "tools/scope/ScopeViewModel.h"
#include "tools/serial/SerialViewModel.h"
#include "tools/ssh/SshViewModel.h"
#include "tools/utility/crypto/CryptoCalcViewModel.h"
#include "tools/utility/firmware_diff/FirmwareDiffViewModel.h"
#include "tools/utility/protocol/ProtocolCalcViewModel.h"

class AppBootstrap : public QObject
{
    Q_OBJECT
public:
    explicit AppBootstrap(QObject *parent = nullptr);

    void initialize(QQmlApplicationEngine &engine);
    void startBackgroundServices();

private:
    void registerTools();
    void bindToolStatuses();

    I18nManager m_i18nManager;
    ExportService m_exportService;
    ClipboardHelper m_clipboard;
    WindowAppearanceHelper m_windowAppearance;
    ToolRegistry m_toolRegistry;
    BleViewModel m_bleVm;
    SerialViewModel m_serialVm;
    SshViewModel m_sshVm;
    ScopeViewModel m_scopeVm;
    ProtocolCalcViewModel m_protocolCalcVm;
    FirmwareDiffViewModel m_fwDiffVm;
    CryptoCalcViewModel m_cryptoCalcVm;
    PluginManager m_pluginManager;
    McpServer m_mcpServer;
};

#endif // APPBOOTSTRAP_H
