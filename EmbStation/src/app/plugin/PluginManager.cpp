#include "PluginManager.h"

#include "tools/scope/PluggableCodecs.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>
#include <cstring>

// ═════════════════════════════════════════════════════════════════════════════
// 1. PluginHostBridge
// ═════════════════════════════════════════════════════════════════════════════
PluginHostBridge::PluginHostBridge(const ToolDescriptor &desc,
                                   ToolRegistry *registry,
                                   ExportService *exportService,
                                   ClipboardHelper *clipboard,
                                   IScopeDataSink *scopeSink,
                                   QObject *parent)
    : QObject(parent)
    , m_pluginId(desc.id)
    , m_pluginDir(desc.pluginDir)
    , m_permissions(desc.permissions)
    , m_registry(registry)
    , m_exportService(exportService)
    , m_clipboard(clipboard)
    , m_scopeSink(scopeSink)
{
}

void PluginHostBridge::setStatus(const QString &statusText, bool active)
{
    if (m_registry)
        m_registry->updateToolStatus(m_pluginId, statusText, active);
}

void PluginHostBridge::copyText(const QString &text)
{
    if (!hasPermission(QStringLiteral("clipboard")) && !m_permissions.isEmpty())
        return;
    if (m_clipboard)
        m_clipboard->copyText(text);
}

void PluginHostBridge::exportText(const QString &suggestedName, const QString &content, const QString &formatHint)
{
    if (!hasPermission(QStringLiteral("filesystem.export"))
        && !hasPermission(QStringLiteral("export"))
        && !m_permissions.isEmpty())
        return;
    if (!m_exportService)
        return;
    const QString outPath = m_exportService->pickSaveFile(
        QStringLiteral("Export from %1").arg(m_pluginId), suggestedName, formatHint);
    if (outPath.isEmpty())
        return;
    const QByteArray bytes = content.toUtf8();
    m_exportService->writeAsync(
        outPath,
        [bytes]() { return bytes; },
        [this](bool ok, const QString &path, const QString &err) {
            emit toastRequested(ok ? QStringLiteral("Exported: %1").arg(QFileInfo(path).fileName())
                                   : QStringLiteral("Export failed: %1").arg(err), !ok);
        });
}

QString PluginHostBridge::pickOpenFile(const QString &title, const QString &formatHint, const QString &initialDir)
{
    if (!m_exportService)
        return QString();
    return m_exportService->pickOpenFile(title.isEmpty() ? QStringLiteral("Open File") : title,
                                         formatHint, initialDir);
}

QString PluginHostBridge::pickDirectory(const QString &title, const QString &initialDir)
{
    if (!m_exportService)
        return QString();
    return m_exportService->pickDirectory(title.isEmpty() ? QStringLiteral("Select Folder") : title,
                                          initialDir);
}

void PluginHostBridge::openTool(const QString &toolId, bool asSplit)
{
    if (!toolId.trimmed().isEmpty())
        emit openToolRequested(toolId.trimmed(), asSplit);
}

QVariant PluginHostBridge::getSetting(const QString &key, const QVariant &defaultVal) const
{
    QSettings s;
    s.beginGroup(QStringLiteral("Plugins/%1").arg(m_pluginId));
    return s.value(key, defaultVal);
}

void PluginHostBridge::setSetting(const QString &key, const QVariant &value)
{
    QSettings s;
    s.beginGroup(QStringLiteral("Plugins/%1").arg(m_pluginId));
    s.setValue(key, value);
}

bool PluginHostBridge::configureScopeSchema(int streamId, const QString &schemaJson)
{
    if (!m_scopeSink || !hasPermission(QStringLiteral("scope.sink")))
        return false;
    ScopeStreamSchema schema;
    if (!parseScopeSchemaJson(static_cast<uint8_t>(qBound(0, streamId, 255)), schemaJson.toUtf8(), &schema))
        return false;
    m_scopeSink->configureStream(schema);
    return true;
}

bool PluginHostBridge::pushScopeSample(int streamId, double timestampSec, const QVariantList &values)
{
    if (!m_scopeSink || !hasPermission(QStringLiteral("scope.sink")) || values.isEmpty())
        return false;
    ScopeSampleBatch batch;
    batch.streamId = static_cast<uint8_t>(qBound(0, streamId, 255));
    batch.frameCount = 1;
    batch.channelCount = static_cast<uint16_t>(qMin(values.size(), 64));
    batch.timestampsSec.push_back(timestampSec);
    batch.values.reserve(batch.channelCount);
    for (int i = 0; i < batch.channelCount; ++i)
        batch.values.push_back(values.at(i).toDouble());
    m_scopeSink->pushBatch(std::move(batch));
    return true;
}

bool PluginHostBridge::pushScopeMarker(double timestampSec, int level, const QString &label)
{
    if (!m_scopeSink || !hasPermission(QStringLiteral("scope.sink")))
        return false;
    ScopeEventMarker m;
    m.timestampSec = timestampSec;
    m.level = static_cast<uint8_t>(qBound(0, level, 2));
    m.label = label;
    m_scopeSink->pushMarker(m);
    return true;
}

// ═════════════════════════════════════════════════════════════════════════════
// 2. NativeToolBackend (Pure C-ABI DLL)
// ═════════════════════════════════════════════════════════════════════════════
std::unique_ptr<NativeToolBackend> NativeToolBackend::load(const QString &dllPath,
                                                           const QString &expectedId,
                                                           PluginHostBridge *hostBridge,
                                                           IScopeDataSink *scopeSink,
                                                           const CapabilityFlags &caps,
                                                           PluginBleClient::WorkbenchBleHintProvider bleHintProvider,
                                                           QString *errorOut)
{
    auto backend = std::make_unique<NativeToolBackend>();
    backend->m_hostBridge = hostBridge;
    backend->m_scopeSink = caps.scopeSink ? scopeSink : nullptr;
    backend->m_lib = std::make_unique<QLibrary>(dllPath);

    if (!backend->m_lib->load()) {
        if (errorOut) *errorOut = QStringLiteral("Failed to load backend DLL '%1': %2").arg(dllPath, backend->m_lib->errorString());
        return nullptr;
    }

    auto getPlugin = reinterpret_cast<emb_get_tool_plugin_fn>(backend->m_lib->resolve("embstation_get_tool_plugin"));
    if (!getPlugin) {
        if (errorOut) *errorOut = QStringLiteral("DLL missing export 'embstation_get_tool_plugin'");
        backend->m_lib->unload();
        return nullptr;
    }

    const emb_tool_plugin_t *plugin = getPlugin();
    if (!plugin
        || plugin->api_version != EMB_PLUGIN_CORE_API_VERSION
        || !plugin->create || !plugin->destroy) {
        if (errorOut) *errorOut = QStringLiteral("Incompatible plugin Core ABI (expected v%1)")
                                      .arg(EMB_PLUGIN_CORE_API_VERSION);
        backend->m_lib->unload();
        return nullptr;
    }

    if (plugin->id && !expectedId.isEmpty() && QString::fromUtf8(plugin->id) != expectedId) {
        if (errorOut) *errorOut = QStringLiteral("Plugin DLL id '%1' does not match manifest id '%2'")
                                      .arg(QString::fromUtf8(plugin->id), expectedId);
        backend->m_lib->unload();
        return nullptr;
    }

    backend->m_caps = caps;
    backend->m_bleHintProvider = std::move(bleHintProvider);
    backend->m_plugin = plugin;

    backend->m_scopeVtable.version               = EMB_SCOPE_API_VERSION;
    backend->m_scopeVtable.struct_size           = sizeof(emb_scope_v1_t);
    backend->m_scopeVtable.configure_schema_json = &NativeToolBackend::cbScopeSchema;
    backend->m_scopeVtable.push_batch            = &NativeToolBackend::cbScopePushBatch;
    backend->m_scopeVtable.push_marker           = &NativeToolBackend::cbScopeMarker;
    backend->m_scopeVtable.report_error          = &NativeToolBackend::cbScopeError;

    backend->m_hostVtable.struct_size     = sizeof(emb_tool_host_vtable_t);
    backend->m_hostVtable.set_status      = &NativeToolBackend::cbSetStatus;
    backend->m_hostVtable.emit_ui_event   = &NativeToolBackend::cbEmitUiEvent;
    backend->m_hostVtable.log_message     = &NativeToolBackend::cbLogMessage;
    backend->m_hostVtable.query_interface = &NativeToolBackend::cbQueryInterface;

    backend->m_handle = plugin->create(&backend->m_hostVtable, backend.get());
    if (!backend->m_handle) {
        if (errorOut) *errorOut = QStringLiteral("Backend plugin create() returned null");
        backend->m_sshClient.reset();
        backend->m_jlinkClient.reset();
        backend->m_serialClient.reset();
        backend->m_bleClient.reset();
        backend->m_lib->unload();
        return nullptr;
    }

    return backend;
}

NativeToolBackend::~NativeToolBackend()
{
    if (m_bleClient)    m_bleClient->clearCallbacks();
    if (m_serialClient) m_serialClient->clearCallbacks();
    if (m_jlinkClient)  m_jlinkClient->clearCallbacks();
    if (m_sshClient)    m_sshClient->clearCallbacks();
    if (m_plugin && m_handle && m_plugin->destroy) {
        m_plugin->destroy(m_handle);
        m_handle = nullptr;
    }
    m_sshClient.reset();
    m_jlinkClient.reset();
    m_serialClient.reset();
    m_bleClient.reset();
    if (m_lib && m_lib->isLoaded())
        m_lib->unload();
}

QString NativeToolBackend::invoke(const QString &method, const QString &argsJson)
{
    if (!m_plugin || !m_handle || !m_plugin->invoke)
        return QStringLiteral("{\"error\":\"invoke not implemented\"}");

    const QByteArray mUtf8 = method.toUtf8();
    const QByteArray aUtf8 = argsJson.toUtf8();
    constexpr int kBaseBufBytes = 64 * 1024;
    if (m_invokeBuf.size() < kBaseBufBytes)
        m_invokeBuf.resize(kBaseBufBytes);
    m_invokeBuf[0] = '\0';

    int32_t written = m_plugin->invoke(
        m_handle, mUtf8.constData(), aUtf8.constData(), m_invokeBuf.data(), static_cast<size_t>(m_invokeBuf.size()));
    if (written < 0)
        return QStringLiteral("{\"error\":\"invoke failed\",\"code\":%1}").arg(written);
    if (written > m_invokeBuf.size() && written <= 32 * 1024 * 1024) {
        m_invokeBuf.resize(written + 16);
        m_invokeBuf[0] = '\0';
        written = m_plugin->invoke(
            m_handle, mUtf8.constData(), aUtf8.constData(), m_invokeBuf.data(), static_cast<size_t>(m_invokeBuf.size()));
        if (written < 0) {
            if (m_invokeBuf.size() > 1024 * 1024) {
                m_invokeBuf.resize(kBaseBufBytes);
                m_invokeBuf.squeeze();
            }
            return QStringLiteral("{\"error\":\"invoke failed\",\"code\":%1}").arg(written);
        }
    }
    const QString result = QString::fromUtf8(m_invokeBuf.constData(), qMin<int>(written, m_invokeBuf.size()));
    // Release transient multi-MB growth after a large one-off payload (e.g. log dump)
    if (m_invokeBuf.size() > 1024 * 1024) {
        m_invokeBuf.resize(kBaseBufBytes);
        m_invokeBuf.squeeze();
    }
    return result;
}

void NativeToolBackend::notifyActivated()
{
    if (m_plugin && m_handle && m_plugin->on_activated)
        m_plugin->on_activated(m_handle);
}

void NativeToolBackend::notifyDeactivated()
{
    if (m_plugin && m_handle && m_plugin->on_deactivated)
        m_plugin->on_deactivated(m_handle);
}

void NativeToolBackend::cbSetStatus(void *ctx, const char *statusUtf8, int isActive)
{
    auto *self = static_cast<NativeToolBackend *>(ctx);
    if (!self || !self->m_hostBridge)
        return;
    const QString text = statusUtf8 ? QString::fromUtf8(statusUtf8) : QString();
    QMetaObject::invokeMethod(self->m_hostBridge, [b = self->m_hostBridge, text, act = (isActive != 0)]() {
        b->setStatus(text, act);
    }, Qt::QueuedConnection);
}

void NativeToolBackend::cbEmitUiEvent(void *ctx, const char *topicUtf8, const char *payloadJsonUtf8)
{
    auto *self = static_cast<NativeToolBackend *>(ctx);
    if (!self)
        return;
    const QString topic = topicUtf8 ? QString::fromUtf8(topicUtf8) : QString();
    const QString payload = payloadJsonUtf8 ? QString::fromUtf8(payloadJsonUtf8) : QString();
    QMetaObject::invokeMethod(self, [self, topic, payload]() {
        emit self->eventReceived(topic, payload);
    }, Qt::QueuedConnection);
}

void NativeToolBackend::cbLogMessage(void *ctx, uint8_t level, const char *msgUtf8)
{
    auto *self = static_cast<NativeToolBackend *>(ctx);
    if (!self || !self->m_hostBridge || !msgUtf8)
        return;
    const QString msg = QString::fromUtf8(msgUtf8);
    QMetaObject::invokeMethod(self->m_hostBridge, [b = self->m_hostBridge, msg, isErr = (level >= 2)]() {
        emit b->toastRequested(msg, isErr);
    }, Qt::QueuedConnection);
}

const void *NativeToolBackend::cbQueryInterface(void *ctx,
                                                const char *interfaceName,
                                                uint32_t version,
                                                void **outIfaceCtx)
{
    if (outIfaceCtx)
        *outIfaceCtx = nullptr;
    auto *self = static_cast<NativeToolBackend *>(ctx);
    if (!self || !interfaceName)
        return nullptr;

    if (std::strcmp(interfaceName, EMB_SCOPE_INTERFACE_NAME) == 0 && version == EMB_SCOPE_API_VERSION) {
        if (!self->m_scopeSink)
            return nullptr;
        if (outIfaceCtx) *outIfaceCtx = self;
        return &self->m_scopeVtable;
    }
    if (std::strcmp(interfaceName, EMB_BLE_INTERFACE_NAME) == 0 && version == EMB_BLE_API_VERSION) {
        if (!self->m_caps.bleClient)
            return nullptr;
        if (!self->m_bleClient)
            self->m_bleClient = std::make_unique<PluginBleClient>(self->m_bleHintProvider);
        if (outIfaceCtx) *outIfaceCtx = self->m_bleClient.get();
        return self->m_bleClient->vtable();
    }
    if (std::strcmp(interfaceName, EMB_SERIAL_INTERFACE_NAME) == 0 && version == EMB_SERIAL_API_VERSION) {
        if (!self->m_caps.serialClient)
            return nullptr;
        if (!self->m_serialClient)
            self->m_serialClient = std::make_unique<PluginSerialClient>();
        if (outIfaceCtx) *outIfaceCtx = self->m_serialClient.get();
        return self->m_serialClient->vtable();
    }
    if (std::strcmp(interfaceName, EMB_JLINK_INTERFACE_NAME) == 0 && version == EMB_JLINK_API_VERSION) {
        if (!self->m_caps.jlinkClient)
            return nullptr;
        if (!self->m_jlinkClient)
            self->m_jlinkClient = std::make_unique<PluginJLinkClient>();
        if (outIfaceCtx) *outIfaceCtx = self->m_jlinkClient.get();
        return self->m_jlinkClient->vtable();
    }
    if (std::strcmp(interfaceName, EMB_SSH_INTERFACE_NAME) == 0 && version == EMB_SSH_API_VERSION) {
        if (!self->m_caps.sshClient)
            return nullptr;
        if (!self->m_sshClient)
            self->m_sshClient = std::make_unique<PluginSshClient>();
        if (outIfaceCtx) *outIfaceCtx = self->m_sshClient.get();
        return self->m_sshClient->vtable();
    }
    return nullptr;
}

void NativeToolBackend::cbScopeSchema(void *ctx, uint8_t streamId, const char *jsonUtf8)
{
    auto *self = static_cast<NativeToolBackend *>(ctx);
    if (!self || !self->m_scopeSink || !jsonUtf8)
        return;
    ScopeStreamSchema schema;
    if (parseScopeSchemaJson(streamId, QByteArray(jsonUtf8), &schema)) {
        QMetaObject::invokeMethod(self, [sink = self->m_scopeSink, schema]() {
            sink->configureStream(schema);
        }, Qt::QueuedConnection);
    }
}

void NativeToolBackend::cbScopePushBatch(void *ctx, uint8_t streamId,
                                         const double *timestampsSec, const double *valuesRowMajor,
                                         uint32_t frameCount, uint16_t channelCount)
{
    auto *self = static_cast<NativeToolBackend *>(ctx);
    if (!self || !self->m_scopeSink || !timestampsSec || !valuesRowMajor || frameCount == 0 || channelCount == 0)
        return;

    ScopeSampleBatch batch;
    batch.streamId = streamId;
    batch.frameCount = frameCount;
    batch.channelCount = channelCount;
    batch.timestampsSec.resize(static_cast<int>(frameCount));
    std::memcpy(batch.timestampsSec.data(), timestampsSec, sizeof(double) * frameCount);

    const size_t total = static_cast<size_t>(frameCount) * static_cast<size_t>(channelCount);
    batch.values.resize(static_cast<int>(total));
    std::memcpy(batch.values.data(), valuesRowMajor, sizeof(double) * total);

    QMetaObject::invokeMethod(self, [sink = self->m_scopeSink, batch = std::move(batch)]() mutable {
        sink->pushBatch(std::move(batch));
    }, Qt::QueuedConnection);
}

void NativeToolBackend::cbScopeMarker(void *ctx, double timestampSec, uint8_t level, const char *labelUtf8)
{
    auto *self = static_cast<NativeToolBackend *>(ctx);
    if (!self || !self->m_scopeSink)
        return;
    ScopeEventMarker m{ timestampSec, qMin<uint8_t>(level, static_cast<uint8_t>(2)), labelUtf8 ? QString::fromUtf8(labelUtf8) : QString() };
    QMetaObject::invokeMethod(self, [sink = self->m_scopeSink, m]() {
        sink->pushMarker(m);
    }, Qt::QueuedConnection);
}

void NativeToolBackend::cbScopeError(void *ctx, uint32_t crcErrors, uint32_t droppedFrames)
{
    auto *self = static_cast<NativeToolBackend *>(ctx);
    if (!self || !self->m_scopeSink)
        return;
    QMetaObject::invokeMethod(self, [sink = self->m_scopeSink, crcErrors, droppedFrames]() {
        if (crcErrors > 0) sink->reportCrcError(crcErrors);
        if (droppedFrames > 0) sink->reportDrop(0, droppedFrames);
    }, Qt::QueuedConnection);
}

// ═════════════════════════════════════════════════════════════════════════════
// 3. PluginManager
// ═════════════════════════════════════════════════════════════════════════════
PluginManager::PluginManager(ToolRegistry *registry,
                             ExportService *exportService,
                             ClipboardHelper *clipboard,
                             IScopeDataSink *scopeSink,
                             QObject *parent)
    : QObject(parent)
    , m_registry(registry)
    , m_exportService(exportService)
    , m_clipboard(clipboard)
    , m_scopeSink(scopeSink)
{
}

PluginManager::~PluginManager()
{
    m_instances.clear();
}

QString PluginManager::userPluginsDir() const
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return QDir(base).filePath(QStringLiteral("plugins"));
}

QString PluginManager::portablePluginsDir() const
{
    return QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("plugins"));
}

bool PluginManager::parseManifest(const QString &pluginDir, ToolDescriptor *outDesc, QString *errorOut)
{
    if (!outDesc)
        return false;

    const QDir dir(pluginDir);
    if (!dir.exists()) {
        if (errorOut) *errorOut = QStringLiteral("Plugin directory does not exist: %1").arg(pluginDir);
        return false;
    }

    const QString manifestPath = dir.filePath(QStringLiteral("manifest.json"));
    QFile f(manifestPath);
    if (!f.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = QStringLiteral("Missing manifest.json in %1").arg(pluginDir);
        return false;
    }

    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) *errorOut = QStringLiteral("Invalid manifest.json: %1").arg(err.errorString());
        return false;
    }

    const QJsonObject root = doc.object();
    const int apiVer = root.value(QStringLiteral("apiVersion")).toInt(0);
    if (apiVer != static_cast<int>(EMB_PLUGIN_CORE_API_VERSION)) {
        if (errorOut) *errorOut = QStringLiteral("Unsupported plugin Core apiVersion %1 (expected %2)")
                                      .arg(apiVer).arg(EMB_PLUGIN_CORE_API_VERSION);
        return false;
    }

    const QString id = root.value(QStringLiteral("id")).toString().trimmed();
    const QString name = root.value(QStringLiteral("name")).toString().trimmed();
    const QString entryRel = root.value(QStringLiteral("entryQml")).toString().trimmed();
    if (id.isEmpty() || name.isEmpty() || entryRel.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("manifest.json requires non-empty 'id', 'name', and 'entryQml'");
        return false;
    }

    const QString entryAbs = dir.filePath(entryRel);
    if (!QFileInfo::exists(entryAbs)) {
        if (errorOut) *errorOut = QStringLiteral("Plugin entryQml not found: %1").arg(entryAbs);
        return false;
    }

    ToolDescriptor desc;
    desc.id = id;
    desc.name = name;
    desc.description = root.value(QStringLiteral("description")).toString();
    desc.category = root.value(QStringLiteral("category")).toString(QStringLiteral("Plugins"));
    desc.iconGlyph = root.value(QStringLiteral("iconGlyph")).toString(name.left(3).toUpper());
    desc.qmlSource = QUrl::fromLocalFile(QFileInfo(entryAbs).canonicalFilePath()).toString();
    desc.statusText = QStringLiteral("Ready");
    desc.active = false;
    desc.builtin = false;
    desc.enabled = true;
    desc.loaded = false;
    desc.version = root.value(QStringLiteral("version")).toString(QStringLiteral("1.0.0"));
    desc.author = root.value(QStringLiteral("author")).toString(QStringLiteral("External"));
    desc.pluginDir = QFileInfo(pluginDir).canonicalFilePath();
    desc.backendType = QStringLiteral("none");

    if (root.value(QStringLiteral("backend")).isObject()) {
        const QJsonObject bo = root.value(QStringLiteral("backend")).toObject();
        desc.backendType = bo.value(QStringLiteral("type")).toString(QStringLiteral("none")).trimmed().toLower();
        const QString relPath = bo.value(QStringLiteral("path")).toString().trimmed();
        if (!relPath.isEmpty())
            desc.backendPath = dir.filePath(relPath);
    }

    const QJsonArray perms = root.value(QStringLiteral("permissions")).toArray();
    for (const QJsonValue &pv : perms) {
        const QString p = pv.toString().trimmed();
        if (!p.isEmpty())
            desc.permissions << p;
    }

    *outDesc = std::move(desc);
    return true;
}

void PluginManager::scanPlugins()
{
    if (!m_registry)
        return;

    auto scanRoot = [this](const QString &rootPath) {
        QDir root(rootPath);
        if (!root.exists())
            return;
        const QFileInfoList entries = root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QFileInfo &fi : entries) {
            if (fi.fileName().compare(QStringLiteral("codecs"), Qt::CaseInsensitive) == 0)
                continue;
            ToolDescriptor desc;
            if (parseManifest(fi.absoluteFilePath(), &desc))
                m_registry->registerTool(desc);
        }
    };

    scanRoot(portablePluginsDir());
    scanRoot(userPluginsDir());

    // Also scan user-mounted development plugin folders persisted in QSettings
    QSettings s;
    const QStringList mountedDirs = s.value(QStringLiteral("Plugins/MountedDirs")).toStringList();
    for (const QString &dirPath : mountedDirs) {
        ToolDescriptor desc;
        if (parseManifest(dirPath, &desc))
            m_registry->registerTool(desc);
    }
}

void PluginManager::applySavedToolPreferences()
{
    if (!m_registry)
        return;
    QSettings s;
    const QStringList toolOrder = s.value(QStringLiteral("Plugins/ToolOrder")).toStringList();
    if (!toolOrder.isEmpty())
        m_registry->applyToolOrder(toolOrder);
    const QStringList disabledIds = s.value(QStringLiteral("Plugins/DisabledTools")).toStringList();
    for (const QString &id : disabledIds)
        m_registry->setToolEnabled(id, false);
}

void PluginManager::saveToolPreferences() const
{
    if (!m_registry)
        return;
    QStringList disabledIds;
    QStringList toolOrder;
    for (const ToolDescriptor &t : m_registry->descriptors()) {
        toolOrder << t.id;
        if (!t.enabled)
            disabledIds << t.id;
    }
    QSettings s;
    s.setValue(QStringLiteral("Plugins/ToolOrder"), toolOrder);
    s.setValue(QStringLiteral("Plugins/DisabledTools"), disabledIds);
}

PluginManager::PluginInstance *PluginManager::ensureInstance(const QString &toolId)
{
    auto it = m_instances.find(toolId);
    if (it != m_instances.end())
        return it.value().get();

    const ToolDescriptor *desc = m_registry ? m_registry->findDescriptor(toolId) : nullptr;
    if (!desc || desc->builtin)
        return nullptr;

    auto inst = std::make_shared<PluginInstance>();
    inst->bridge = std::make_unique<PluginHostBridge>(
        *desc, m_registry, m_exportService, m_clipboard, m_scopeSink);

    if (desc->backendType == QStringLiteral("c-abi") && !desc->backendPath.isEmpty()) {
        QString err;
        NativeToolBackend::CapabilityFlags caps;
        caps.scopeSink    = desc->permissions.contains(QStringLiteral("scope.sink"));
        caps.bleClient    = desc->permissions.contains(QStringLiteral("ble.client"));
        caps.serialClient = desc->permissions.contains(QStringLiteral("serial.client"));
        caps.jlinkClient  = desc->permissions.contains(QStringLiteral("jlink.client"));
        caps.sshClient    = desc->permissions.contains(QStringLiteral("ssh.client"));
        inst->backend = NativeToolBackend::load(
            desc->backendPath, desc->id, inst->bridge.get(), m_scopeSink, caps,
            m_bleHintProvider, &err);
        if (!inst->backend) {
            setLastMessage(QStringLiteral("Plugin '%1' backend failed: %2").arg(desc->name, err), true);
        }
    }

    PluginInstance *raw = inst.get();
    m_instances.insert(toolId, std::move(inst));
    if (m_registry)
        m_registry->setToolLoaded(toolId, true);
    return raw;
}

void PluginManager::destroyInstance(const QString &toolId)
{
    auto it = m_instances.find(toolId);
    if (it != m_instances.end()) {
        m_instances.erase(it);
    }
    if (m_registry)
        m_registry->setToolLoaded(toolId, false);
}

QObject *PluginManager::hostBridge(const QString &toolId)
{
    PluginInstance *inst = ensureInstance(toolId);
    return inst ? inst->bridge.get() : nullptr;
}

QObject *PluginManager::backendFor(const QString &toolId)
{
    PluginInstance *inst = ensureInstance(toolId);
    return (inst && inst->backend) ? inst->backend.get() : nullptr;
}

void PluginManager::onToolActivated(const QString &toolId)
{
    if (m_registry)
        m_registry->setToolLoaded(toolId, true);
    auto it = m_instances.find(toolId);
    if (it != m_instances.end() && it.value()->backend)
        it.value()->backend->notifyActivated();
}

void PluginManager::onToolDeactivated(const QString &toolId)
{
    auto it = m_instances.find(toolId);
    if (it != m_instances.end() && it.value()->backend)
        it.value()->backend->notifyDeactivated();
}

void PluginManager::hibernateTool(const QString &toolId)
{
    destroyInstance(toolId);
    emit toolHibernated(toolId);
    if (m_qmlEngine)
        m_qmlEngine->trimComponentCache();
    setLastMessage(QStringLiteral("Hibernated '%1' and released component memory").arg(toolId), false);
}

void PluginManager::setToolEnabled(const QString &toolId, bool enabled)
{
    if (!m_registry)
        return;
    if (!m_registry->setToolEnabled(toolId, enabled)) {
        if (!enabled)
            setLastMessage(QStringLiteral("At least one tool must remain enabled"), true);
        return;
    }
    if (!enabled)
        hibernateTool(toolId);
    saveToolPreferences();
}

void PluginManager::moveTool(const QString &toolId, int delta)
{
    if (!m_registry)
        return;
    if (m_registry->moveTool(toolId, delta))
        saveToolPreferences();
}

bool PluginManager::copyDirRecursively(const QString &srcDir, const QString &dstDir, QString *errorOut)
{
    QDir src(srcDir);
    if (!src.exists()) {
        if (errorOut) *errorOut = QStringLiteral("Source folder does not exist");
        return false;
    }
    QDir().mkpath(dstDir);
    const QFileInfoList entries = src.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo &fi : entries) {
        const QString dstPath = QDir(dstDir).filePath(fi.fileName());
        if (fi.isDir()) {
            if (!copyDirRecursively(fi.absoluteFilePath(), dstPath, errorOut))
                return false;
        } else {
            if (QFile::exists(dstPath))
                QFile::remove(dstPath);
            if (!QFile::copy(fi.absoluteFilePath(), dstPath)) {
                if (errorOut) *errorOut = QStringLiteral("Failed to copy %1").arg(fi.fileName());
                return false;
            }
        }
    }
    return true;
}

bool PluginManager::installFromFolder(const QString &folderPath, bool copyToUserDir)
{
    ToolDescriptor desc;
    QString err;
    if (!parseManifest(folderPath, &desc, &err)) {
        setLastMessage(err, true);
        return false;
    }

    QString targetDir = desc.pluginDir;
    if (copyToUserDir) {
        QString safeId = desc.id;
        safeId.replace(QLatin1Char('/'), QLatin1Char('_')).replace(QLatin1Char('\\'), QLatin1Char('_'));
        targetDir = QDir(userPluginsDir()).filePath(safeId);
        if (QDir(targetDir).exists())
            QDir(targetDir).removeRecursively();
        if (!copyDirRecursively(folderPath, targetDir, &err)) {
            setLastMessage(err, true);
            return false;
        }
        if (!parseManifest(targetDir, &desc, &err)) {
            setLastMessage(err, true);
            return false;
        }
    } else {
        QSettings s;
        QStringList mounted = s.value(QStringLiteral("Plugins/MountedDirs")).toStringList();
        if (!mounted.contains(targetDir)) {
            mounted << targetDir;
            s.setValue(QStringLiteral("Plugins/MountedDirs"), mounted);
        }
    }

    destroyInstance(desc.id);
    if (m_registry)
        m_registry->registerTool(desc);

    setLastMessage(QStringLiteral("Loaded plugin '%1' v%2 (%3)")
                       .arg(desc.name, desc.version, copyToUserDir ? QStringLiteral("Installed") : QStringLiteral("Mounted")),
                   false);
    return true;
}

void PluginManager::pickAndMountPluginFolder(bool copyToUserDir)
{
    if (!m_exportService)
        return;
    const QString title = copyToUserDir
                              ? QStringLiteral("Install External Plugin Folder (contains manifest.json)")
                              : QStringLiteral("Mount Plugin Folder (Dev Hot-Reload Mode)");
    const QString dir = m_exportService->pickDirectory(title);
    if (!dir.isEmpty())
        installFromFolder(dir, copyToUserDir);
}

bool PluginManager::uninstallPlugin(const QString &toolId)
{
    if (!m_registry)
        return false;
    const ToolDescriptor *desc = m_registry->findDescriptor(toolId);
    if (!desc || desc->builtin) {
        setLastMessage(QStringLiteral("Built-in tools cannot be uninstalled (disable them instead)"), true);
        return false;
    }

    const QString pluginDir = desc->pluginDir;
    const QString pluginName = desc->name;

    destroyInstance(toolId);
    emit toolHibernated(toolId);
    m_registry->unregisterTool(toolId);
    if (m_qmlEngine)
        m_qmlEngine->trimComponentCache();

    // Remove from mounted list if mounted, or delete directory if inside userPluginsDir
    QSettings s;
    QStringList mounted = s.value(QStringLiteral("Plugins/MountedDirs")).toStringList();
    if (mounted.removeAll(pluginDir) > 0)
        s.setValue(QStringLiteral("Plugins/MountedDirs"), mounted);

    const QString normUserRoot = QFileInfo(userPluginsDir()).absoluteFilePath();
    if (!pluginDir.isEmpty() && pluginDir.startsWith(normUserRoot, Qt::CaseInsensitive))
        QDir(pluginDir).removeRecursively();

    saveToolPreferences();
    setLastMessage(QStringLiteral("Removed plugin '%1'").arg(pluginName), false);
    return true;
}

void PluginManager::reloadPlugin(const QString &toolId)
{
    if (!m_registry)
        return;
    const ToolDescriptor *desc = m_registry->findDescriptor(toolId);
    if (!desc || desc->builtin)
        return;

    const QString dir = desc->pluginDir;
    destroyInstance(toolId);
    if (m_qmlEngine)
        m_qmlEngine->clearComponentCache();

    ToolDescriptor refreshed;
    QString err;
    if (parseManifest(dir, &refreshed, &err)) {
        m_registry->registerTool(refreshed);
        emit pluginReloadRequested(toolId);
        setLastMessage(QStringLiteral("Hot-reloaded plugin '%1'").arg(refreshed.name), false);
    } else {
        setLastMessage(QStringLiteral("Reload failed: %1").arg(err), true);
    }
}

void PluginManager::rescanPlugins()
{
    scanPlugins();
    setLastMessage(QStringLiteral("Rescanned plugin directories"), false);
}

void PluginManager::setLastMessage(const QString &msg, bool isError)
{
    m_lastMessage = msg;
    m_lastMessageIsError = isError;
    emit lastMessageChanged();
}
