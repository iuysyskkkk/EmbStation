#ifndef PLUGINMANAGER_H
#define PLUGINMANAGER_H

#include "app/ToolRegistry.h"
#include "app/plugin/PluginBleClient.h"
#include "app/plugin/PluginTransportClients.h"
#include "core/ClipboardHelper.h"
#include "core/ExportService.h"
#include "tools/scope/ScopeTypes.h"
#include "plugin_c/emb_plugin_core.h"
#include "plugin_c/emb_scope_api.h"

#include <QHash>
#include <QLibrary>
#include <QObject>
#include <QQmlEngine>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVariantList>
#include <memory>

// ── 1. Scoped Host Services Bridge (injected as `toolHost` into external plugin QML) ──
class PluginHostBridge : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString pluginId READ pluginId CONSTANT)
    Q_PROPERTY(QString pluginDir READ pluginDir CONSTANT)

public:
    PluginHostBridge(const ToolDescriptor &desc,
                     ToolRegistry *registry,
                     ExportService *exportService,
                     ClipboardHelper *clipboard,
                     IScopeDataSink *scopeSink,
                     QObject *parent = nullptr);

    QString pluginId() const { return m_pluginId; }
    QString pluginDir() const { return m_pluginDir; }
    bool hasPermission(const QString &perm) const { return m_permissions.contains(perm); }

    Q_INVOKABLE void setStatus(const QString &statusText, bool active);
    Q_INVOKABLE void copyText(const QString &text);
    Q_INVOKABLE void exportText(const QString &suggestedName, const QString &content,
                                const QString &formatHint = QStringLiteral("TXT"));
    Q_INVOKABLE QString pickOpenFile(const QString &title = QString(),
                                     const QString &formatHint = QStringLiteral("ALL"),
                                     const QString &initialDir = QString());
    Q_INVOKABLE QString pickDirectory(const QString &title = QString(),
                                      const QString &initialDir = QString());
    Q_INVOKABLE void openTool(const QString &toolId, bool asSplit = false);
    Q_INVOKABLE QVariant getSetting(const QString &key, const QVariant &defaultVal = QVariant()) const;
    Q_INVOKABLE void setSetting(const QString &key, const QVariant &value);

    // Direct Wave Scope data injection (requires "scope.sink" permission)
    Q_INVOKABLE bool configureScopeSchema(int streamId, const QString &schemaJson);
    Q_INVOKABLE bool pushScopeSample(int streamId, double timestampSec, const QVariantList &values);
    Q_INVOKABLE bool pushScopeMarker(double timestampSec, int level, const QString &label);

signals:
    void toastRequested(const QString &message, bool isError);
    void openToolRequested(const QString &toolId, bool asSplit);

private:
    QString m_pluginId;
    QString m_pluginDir;
    QStringList m_permissions;
    ToolRegistry *m_registry = nullptr;
    ExportService *m_exportService = nullptr;
    ClipboardHelper *m_clipboard = nullptr;
    IScopeDataSink *m_scopeSink = nullptr;
};

// ── 2. Pure C-ABI Tool Backend Wrapper (loaded lazily via LoadLibraryW / QLibrary) ────
class NativeToolBackend : public QObject
{
    Q_OBJECT
public:
    struct CapabilityFlags {
        bool scopeSink    = false;
        bool bleClient    = false;
        bool serialClient = false;
        bool jlinkClient  = false;
        bool sshClient    = false;
    };

    static std::unique_ptr<NativeToolBackend> load(const QString &dllPath,
                                                   const QString &expectedId,
                                                   PluginHostBridge *hostBridge,
                                                   IScopeDataSink *scopeSink,
                                                   const CapabilityFlags &caps,
                                                   PluginBleClient::WorkbenchBleHintProvider bleHintProvider = {},
                                                   QString *errorOut = nullptr);
    ~NativeToolBackend() override;

    Q_INVOKABLE QString invoke(const QString &method, const QString &argsJson = QString());
    void notifyActivated();
    void notifyDeactivated();

signals:
    void eventReceived(const QString &topic, const QString &payloadJson);

private:
    static void cbSetStatus(void *ctx, const char *statusUtf8, int isActive);
    static void cbEmitUiEvent(void *ctx, const char *topicUtf8, const char *payloadJsonUtf8);
    static void cbLogMessage(void *ctx, uint8_t level, const char *msgUtf8);
    static const void *cbQueryInterface(void *ctx,
                                        const char *interfaceName,
                                        uint32_t version,
                                        void **outIfaceCtx);

    static void cbScopeSchema(void *ctx, uint8_t streamId, const char *jsonUtf8);
    static void cbScopePushBatch(void *ctx, uint8_t streamId,
                                 const double *timestampsSec, const double *valuesRowMajor,
                                 uint32_t frameCount, uint16_t channelCount);
    static void cbScopeMarker(void *ctx, double timestampSec, uint8_t level, const char *labelUtf8);
    static void cbScopeError(void *ctx, uint32_t crcErrors, uint32_t droppedFrames);

    std::unique_ptr<QLibrary> m_lib;
    const emb_tool_plugin_t *m_plugin = nullptr;
    emb_tool_handle_t m_handle = nullptr;
    emb_tool_host_vtable_t m_hostVtable{};
    emb_scope_v1_t m_scopeVtable{};

    CapabilityFlags m_caps;
    PluginBleClient::WorkbenchBleHintProvider m_bleHintProvider;
    PluginHostBridge *m_hostBridge = nullptr;
    IScopeDataSink *m_scopeSink = nullptr;
    std::unique_ptr<PluginBleClient> m_bleClient;
    std::unique_ptr<PluginSerialClient> m_serialClient;
    std::unique_ptr<PluginJLinkClient> m_jlinkClient;
    std::unique_ptr<PluginSshClient> m_sshClient;
    QByteArray m_invokeBuf;
};

// ── 3. PluginManager (manifest scanner, lazy lifecycle, install/uninstall/hibernate) ──
class PluginManager : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString lastMessage READ lastMessage NOTIFY lastMessageChanged)
    Q_PROPERTY(bool lastMessageIsError READ lastMessageIsError NOTIFY lastMessageChanged)
    Q_PROPERTY(QString userPluginsDir READ userPluginsDir CONSTANT)

public:
    PluginManager(ToolRegistry *registry,
                  ExportService *exportService,
                  ClipboardHelper *clipboard,
                  IScopeDataSink *scopeSink,
                  QObject *parent = nullptr);
    ~PluginManager() override;

    void setQmlEngine(QQmlEngine *engine) { m_qmlEngine = engine; }
    void setWorkbenchBleHintProvider(PluginBleClient::WorkbenchBleHintProvider provider)
    {
        m_bleHintProvider = std::move(provider);
    }

    QString lastMessage() const { return m_lastMessage; }
    bool lastMessageIsError() const { return m_lastMessageIsError; }
    QString userPluginsDir() const;
    QString portablePluginsDir() const;

    // Fast startup discovery: reads manifest.json only (< 5ms), never loads QML or DLLs
    void scanPlugins();
    void applySavedToolPreferences();

    // Parse a plugin directory's manifest.json without instantiating it
    static bool parseManifest(const QString &pluginDir, ToolDescriptor *outDesc, QString *errorOut = nullptr);

    // Lazy instantiation & hibernation
    Q_INVOKABLE QObject *hostBridge(const QString &toolId);
    Q_INVOKABLE QObject *backendFor(const QString &toolId);
    Q_INVOKABLE void onToolActivated(const QString &toolId);
    Q_INVOKABLE void onToolDeactivated(const QString &toolId);
    Q_INVOKABLE void hibernateTool(const QString &toolId);

    // Management actions for Sidebar '+' dialog
    Q_INVOKABLE void setToolEnabled(const QString &toolId, bool enabled);
    Q_INVOKABLE void moveTool(const QString &toolId, int delta);
    Q_INVOKABLE bool installFromFolder(const QString &folderPath, bool copyToUserDir = false);
    Q_INVOKABLE void pickAndMountPluginFolder(bool copyToUserDir = false);
    Q_INVOKABLE bool uninstallPlugin(const QString &toolId);
    Q_INVOKABLE void reloadPlugin(const QString &toolId);
    Q_INVOKABLE void rescanPlugins();

signals:
    void lastMessageChanged();
    void pluginReloadRequested(const QString &toolId);
    void toolHibernated(const QString &toolId);

private:
    struct PluginInstance {
        std::unique_ptr<PluginHostBridge> bridge;
        std::unique_ptr<NativeToolBackend> backend;
    };

    PluginInstance *ensureInstance(const QString &toolId);
    void destroyInstance(const QString &toolId);
    void saveToolPreferences() const;
    void setLastMessage(const QString &msg, bool isError = false);
    static bool copyDirRecursively(const QString &srcDir, const QString &dstDir, QString *errorOut);

    ToolRegistry *m_registry = nullptr;
    ExportService *m_exportService = nullptr;
    ClipboardHelper *m_clipboard = nullptr;
    IScopeDataSink *m_scopeSink = nullptr;
    QQmlEngine *m_qmlEngine = nullptr;
    PluginBleClient::WorkbenchBleHintProvider m_bleHintProvider;

    QHash<QString, std::shared_ptr<PluginInstance>> m_instances;
    QString m_lastMessage;
    bool m_lastMessageIsError = false;
};

#endif // PLUGINMANAGER_H
