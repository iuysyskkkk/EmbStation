#include "McpServer.h"
#include "app/AppVersion.h"

#include "app/ToolRegistry.h"
#include "core/ClipboardHelper.h"
#include "core/ProtocolUtils.h"
#include "tools/scope/ScopeDataStore.h"
#include "tools/scope/ScopeFft.h"
#include "tools/serial/SerialLogModel.h"
#include "tools/utility/crypto/CryptoEngine.h"
#include "tools/utility/firmware_diff/FirmwareDiffModel.h"
#include "tools/utility/firmware_diff/FirmwareImage.h"
#include "transport/JLinkSessionHub.h"
#ifndef EMBSTATION_MCP_CORE_ONLY
#include "tools/ble/BleViewModel.h"
#include "tools/scope/ScopeViewModel.h"
#include "tools/serial/SerialViewModel.h"
#include "tools/ssh/SshViewModel.h"
#include "tools/utility/firmware_diff/FirmwareDiffViewModel.h"
#endif

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonDocument>
#include <QPointer>
#include <QRandomGenerator>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>

namespace {
constexpr const char *kMcpProtocolVersion = "2025-03-26";
constexpr int kMaxAuditEntries = 100;

QJsonObject makeToolSchema(const QString &name,
                           const QString &description,
                           const QJsonObject &properties,
                           const QStringList &required = {})
{
    QJsonObject schema;
    schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    schema.insert(QStringLiteral("properties"), properties);
    if (!required.isEmpty()) {
        QJsonArray reqArr;
        for (const QString &r : required)
            reqArr.append(r);
        schema.insert(QStringLiteral("required"), reqArr);
    }
    QJsonObject tool;
    tool.insert(QStringLiteral("name"), name);
    tool.insert(QStringLiteral("description"), description);
    tool.insert(QStringLiteral("inputSchema"), schema);
    return tool;
}

QJsonObject prop(const QString &type, const QString &description)
{
    QJsonObject o;
    o.insert(QStringLiteral("type"), type);
    o.insert(QStringLiteral("description"), description);
    return o;
}

QJsonObject jsonError(const QJsonValue &id, int code, const QString &message)
{
    QJsonObject err;
    err.insert(QStringLiteral("code"), code);
    err.insert(QStringLiteral("message"), message);
    QJsonObject resp;
    resp.insert(QStringLiteral("jsonrpc"), QStringLiteral("2.0"));
    resp.insert(QStringLiteral("id"), id);
    resp.insert(QStringLiteral("error"), err);
    return resp;
}

QJsonObject jsonResult(const QJsonValue &id, const QJsonObject &result)
{
    QJsonObject resp;
    resp.insert(QStringLiteral("jsonrpc"), QStringLiteral("2.0"));
    resp.insert(QStringLiteral("id"), id);
    resp.insert(QStringLiteral("result"), result);
    return resp;
}

QString hexUpper(quint32 v, int width)
{
    return QStringLiteral("0x") + QStringLiteral("%1").arg(v, width, 16, QLatin1Char('0')).toUpper();
}
} // namespace

McpServer::McpServer(const Dependencies &deps, QObject *parent)
    : QObject(parent)
    , m_deps(deps)
    , m_server(this)
    , m_authToken(generateRandomToken())
{
    connect(&m_server, &QTcpServer::newConnection, this, &McpServer::onNewConnection);
    loadConfig();

#ifndef EMBSTATION_MCP_CORE_ONLY
    if (!m_deps.scopeStore && m_deps.scopeVm)
        m_deps.scopeStore = m_deps.scopeVm->dataStore();

    if (m_deps.bleVm) {
        connect(m_deps.bleVm, &BleViewModel::deviceDiscovered, this, [this](const QVariant &info) {
            if (!isRunning())
                return;
            const QVariantMap map = info.toMap();
            const QString addr = map.value(QStringLiteral("address")).toString().toUpper();
            if (!addr.isEmpty() && (m_bleDevices.contains(addr) || m_bleDevices.size() < 1024))
                m_bleDevices.insert(addr, map);
        });
        connect(m_deps.bleVm, &BleViewModel::scanStateChanged, this, [this](bool scanning) {
            if (scanning || !isRunning())
                m_bleDevices.clear();
        });
        connect(m_deps.bleVm, &BleViewModel::gattReset, this, [this]() {
            m_bleGattNodes.clear();
            m_bleNodeValues.clear();
        });
        connect(m_deps.bleVm, &BleViewModel::gattNodeDiscovered, this, [this](const QVariant &node) {
            if (isRunning() && m_bleGattNodes.size() < 2048)
                m_bleGattNodes.append(node);
        });
        connect(m_deps.bleVm, &BleViewModel::nodeValueUpdated, this,
                [this](const QString &nodeKey, const QString &displayUuid,
                       const QString &hexValue, const QString &asciiValue, const QString &timestamp) {
                    if (!isRunning())
                        return;
                    QVariantMap val;
                    val.insert(QStringLiteral("nodeKey"), nodeKey);
                    val.insert(QStringLiteral("uuid"), displayUuid);
                    val.insert(QStringLiteral("hex"), hexValue);
                    val.insert(QStringLiteral("ascii"), asciiValue);
                    val.insert(QStringLiteral("timestamp"), timestamp);
                    if (!nodeKey.isEmpty() && (m_bleNodeValues.contains(nodeKey) || m_bleNodeValues.size() < 2048))
                        m_bleNodeValues.insert(nodeKey, val);
                });
    }
#endif
}

McpServer::~McpServer()
{
    stop();
}

QString McpServer::generateRandomToken()
{
    QByteArray raw(16, '\0');
    auto *rng = QRandomGenerator::global();
    for (int i = 0; i < raw.size(); i += 4) {
        const quint32 v = rng->generate();
        raw[i]     = static_cast<char>((v >> 24) & 0xFFu);
        raw[i + 1] = static_cast<char>((v >> 16) & 0xFFu);
        raw[i + 2] = static_cast<char>((v >> 8) & 0xFFu);
        raw[i + 3] = static_cast<char>(v & 0xFFu);
    }
    return QString::fromLatin1(raw.toHex());
}

QString McpServer::discoveryFilePath()
{
    QString genericBase = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if (genericBase.isEmpty())
        genericBase = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    const QString dir = QDir(genericBase).filePath(QStringLiteral("EmbStation"));
    QDir().mkpath(dir);
    return QDir(dir).filePath(QStringLiteral("mcp.json"));
}

void McpServer::loadConfig()
{
    QSettings s;
    s.beginGroup(QStringLiteral("McpServer"));
    m_autoStart = s.value(QStringLiteral("autoStart"), true).toBool();
    const int savedPort = s.value(QStringLiteral("port"), 27182).toInt();
    if (savedPort >= 1024 && savedPort <= 65535)
        m_desiredPort = savedPort;
    s.endGroup();
    // Always start in Read-Only safety mode on launch regardless of previous session
    m_allowHardwareWrite = false;
}

void McpServer::saveConfig() const
{
    QSettings s;
    s.beginGroup(QStringLiteral("McpServer"));
    s.setValue(QStringLiteral("autoStart"), m_autoStart);
    s.setValue(QStringLiteral("port"), m_desiredPort);
    s.endGroup();
}

void McpServer::setAutoStart(bool enabled)
{
    if (m_autoStart == enabled)
        return;
    m_autoStart = enabled;
    saveConfig();
    emit configChanged();
}

void McpServer::setPort(int port)
{
    const int clamped = qBound(1024, port, 65535);
    if (m_desiredPort == clamped)
        return;
    m_desiredPort = clamped;
    saveConfig();
    emit configChanged();
    if (isRunning()) {
        stop();
        start();
    }
}

void McpServer::setAllowHardwareWrite(bool allow)
{
    if (m_allowHardwareWrite == allow)
        return;
    m_allowHardwareWrite = allow;
    emit configChanged();
    emit stateChanged();
    if (isRunning())
        writeDiscoveryFile();
}

QString McpServer::endpointUrl() const
{
    const int p = isRunning() ? listeningPort() : m_desiredPort;
    return QStringLiteral("http://127.0.0.1:%1/mcp").arg(p);
}

QString McpServer::statusText() const
{
    if (!isRunning())
        return QStringLiteral("AI · OFF");
    return m_allowHardwareWrite ? QStringLiteral("AI · R/W") : QStringLiteral("AI · RO");
}

bool McpServer::start(int overridePort)
{
    if (isRunning())
        return true;

    bool bound = false;
    bool usedFallback = false;
    const quint16 requestedPort = (overridePort >= 0)
                                      ? static_cast<quint16>(overridePort)
                                      : static_cast<quint16>(m_desiredPort);

    if (m_server.listen(QHostAddress::LocalHost, requestedPort)) {
        bound = true;
    } else if (overridePort < 0) {
        // Auto-fallback to the next free localhost port (e.g. 27183..27202 or OS ephemeral)
        // when 27182 is already held by another EmbStation instance or Windows port reservation.
        const int maxTry = qMin(65535, static_cast<int>(requestedPort) + 20);
        for (int candidate = static_cast<int>(requestedPort) + 1; candidate <= maxTry; ++candidate) {
            if (m_server.listen(QHostAddress::LocalHost, static_cast<quint16>(candidate))) {
                bound = true;
                usedFallback = true;
                break;
            }
        }
        if (!bound && m_server.listen(QHostAddress::LocalHost, 0)) {
            bound = true;
            usedFallback = true;
        }
    }

    if (!bound) {
        m_lastError = QStringLiteral("Failed to listen on 127.0.0.1:%1 — %2")
                          .arg(requestedPort)
                          .arg(m_server.errorString());
        emit stateChanged();
        return false;
    }

    m_lastError.clear();
    if (overridePort < 0)
        writeDiscoveryFile();
    const QString modeText = m_allowHardwareWrite ? QStringLiteral("ReadWrite") : QStringLiteral("ReadOnly");
    appendAudit(QStringLiteral("mcp_server"), QStringLiteral("OK"),
                usedFallback
                    ? QStringLiteral("Port %1 busy; auto-switched to %2 (%3)")
                          .arg(requestedPort)
                          .arg(endpointUrl(), modeText)
                    : QStringLiteral("Listening on %1 (%2)").arg(endpointUrl(), modeText));
    emit stateChanged();
    return true;
}

void McpServer::stop()
{
    const bool wasRunning = isRunning();
    for (auto it = m_clients.begin(); it != m_clients.end(); ++it) {
        if (it.key()) {
            it.key()->disconnect(this);
            it.key()->close();
            it.key()->deleteLater();
        }
    }
    m_clients.clear();

    if (m_server.isListening())
        m_server.close();
    removeDiscoveryFile();
    if (wasRunning) {
        appendAudit(QStringLiteral("mcp_server"), QStringLiteral("OK"), QStringLiteral("Stopped"));
        emit stateChanged();
    }
}

void McpServer::toggle()
{
    if (isRunning())
        stop();
    else
        start();
}

void McpServer::regenerateToken()
{
    m_authToken = generateRandomToken();
    if (isRunning())
        writeDiscoveryFile();
    emit stateChanged();
}

void McpServer::clearAuditLogs()
{
    m_auditLogs.clear();
    emit auditChanged();
}

QString McpServer::buildHttpConfigJson() const
{
    QJsonObject headers;
    headers.insert(QStringLiteral("Authorization"), QStringLiteral("Bearer ") + m_authToken);
    QJsonObject server;
    server.insert(QStringLiteral("url"), endpointUrl());
    server.insert(QStringLiteral("headers"), headers);
    QJsonObject servers;
    servers.insert(QStringLiteral("embstation"), server);
    QJsonObject root;
    root.insert(QStringLiteral("mcpServers"), servers);
    return QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented));
}

QString McpServer::buildStdioConfigJson() const
{
    QJsonObject server;
    server.insert(QStringLiteral("command"), QDir::fromNativeSeparators(QCoreApplication::applicationFilePath()));
    server.insert(QStringLiteral("args"), QJsonArray{ QStringLiteral("--mcp-stdio") });
    QJsonObject servers;
    servers.insert(QStringLiteral("embstation"), server);
    QJsonObject root;
    root.insert(QStringLiteral("mcpServers"), servers);
    return QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented));
}

void McpServer::copyHttpConfig() const
{
    if (m_deps.clipboard)
        m_deps.clipboard->copyText(buildHttpConfigJson());
}

void McpServer::copyStdioConfig() const
{
    if (m_deps.clipboard)
        m_deps.clipboard->copyText(buildStdioConfigJson());
}

void McpServer::writeDiscoveryFile() const
{
    QJsonObject obj;
    obj.insert(QStringLiteral("url"), endpointUrl());
    obj.insert(QStringLiteral("port"), listeningPort());
    obj.insert(QStringLiteral("token"), m_authToken);
    obj.insert(QStringLiteral("permissionMode"), m_allowHardwareWrite ? QStringLiteral("ReadWrite") : QStringLiteral("ReadOnly"));
    obj.insert(QStringLiteral("pid"), static_cast<qint64>(QCoreApplication::applicationPid()));
    obj.insert(QStringLiteral("updatedAt"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));

    QFile f(discoveryFilePath());
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
        f.close();
    }
}

void McpServer::removeDiscoveryFile() const
{
    const QString path = discoveryFilePath();
    if (QFile::exists(path))
        QFile::remove(path);
}

void McpServer::appendAudit(const QString &toolName, const QString &status, const QString &summary)
{
    QVariantMap entry;
    entry.insert(QStringLiteral("time"), QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz")));
    entry.insert(QStringLiteral("tool"), toolName);
    entry.insert(QStringLiteral("status"), status);
    entry.insert(QStringLiteral("summary"), summary);
    m_auditLogs.prepend(entry);
    while (m_auditLogs.size() > kMaxAuditEntries)
        m_auditLogs.removeLast();
    emit auditChanged();
}

void McpServer::onNewConnection()
{
    constexpr int kMaxConcurrentClients = 16;
    while (QTcpSocket *sock = m_server.nextPendingConnection()) {
        // Strict localhost check + concurrent client cap
        if (!sock->peerAddress().isLoopback() || m_clients.size() >= kMaxConcurrentClients) {
            sock->close();
            sock->deleteLater();
            continue;
        }
        m_clients.insert(sock, HttpClientState{});
        connect(sock, &QTcpSocket::readyRead, this, &McpServer::onSocketReadyRead);
        connect(sock, &QTcpSocket::disconnected, this, &McpServer::onSocketDisconnected);

        // Enforce 15 s idle/request timeout so stalled local clients cannot leak sockets or buffers
        QPointer<QTcpSocket> sockGuard(sock);
        QTimer::singleShot(15000, sock, [this, sockGuard]() {
            if (sockGuard && m_clients.contains(sockGuard.data())) {
                m_clients[sockGuard.data()].buffer.clear();
                sockGuard->disconnectFromHost();
            }
        });
    }
}

void McpServer::onSocketDisconnected()
{
    auto *sock = qobject_cast<QTcpSocket *>(sender());
    if (!sock)
        return;
    m_clients.remove(sock);
    sock->deleteLater();
}

void McpServer::onSocketReadyRead()
{
    auto *sock = qobject_cast<QTcpSocket *>(sender());
    if (!sock || !m_clients.contains(sock))
        return;

    QByteArray &buf = m_clients[sock].buffer;
    buf.append(sock->readAll());

    // Cap single request at 2 MB to protect memory
    if (buf.size() > 2 * 1024 * 1024) {
        buf.clear();
        sendHttpResponse(sock, 413, "Payload Too Large", R"({"error":"Request too large"})");
        return;
    }

    const int headerEnd = buf.indexOf("\r\n\r\n");
    if (headerEnd < 0)
        return;

    const QByteArray headerBlock = buf.left(headerEnd);
    int contentLength = 0;
    const QList<QByteArray> headerLines = headerBlock.split('\n');
    for (int i = 1; i < headerLines.size(); ++i) {
        const QByteArray line = headerLines.at(i).trimmed();
        const int colon = line.indexOf(':');
        if (colon <= 0)
            continue;
        const QByteArray key = line.left(colon).trimmed().toLower();
        if (key == "content-length") {
            contentLength = line.mid(colon + 1).trimmed().toInt();
            break;
        }
    }

    const int totalNeeded = headerEnd + 4 + qMax(0, contentLength);
    if (buf.size() < totalNeeded)
        return;

    const QByteArray fullReq = buf.left(totalNeeded);
    buf.clear();
    handleHttpRequest(sock, fullReq);
}

void McpServer::sendHttpResponse(QTcpSocket *socket,
                                 int statusCode,
                                 const QByteArray &statusText,
                                 const QByteArray &body,
                                 const QByteArray &contentType)
{
    if (!socket)
        return;
    QByteArray resp;
    resp.append("HTTP/1.1 ");
    resp.append(QByteArray::number(statusCode));
    resp.append(' ');
    resp.append(statusText);
    resp.append("\r\nContent-Type: ");
    resp.append(contentType);
    resp.append("\r\nContent-Length: ");
    resp.append(QByteArray::number(body.size()));
    resp.append("\r\nAccess-Control-Allow-Origin: http://127.0.0.1");
    resp.append("\r\nAccess-Control-Allow-Headers: Content-Type, Authorization, Mcp-Session-Id");
    resp.append("\r\nAccess-Control-Allow-Methods: GET, POST, OPTIONS");
    resp.append("\r\nConnection: close\r\n\r\n");
    resp.append(body);
    socket->write(resp);
    socket->disconnectFromHost();
}

void McpServer::handleHttpRequest(QTcpSocket *socket, const QByteArray &rawRequest)
{
    const int headerEnd = rawRequest.indexOf("\r\n\r\n");
    const QByteArray headerBlock = rawRequest.left(headerEnd);
    const QByteArray body = rawRequest.mid(headerEnd + 4);
    const QList<QByteArray> lines = headerBlock.split('\n');
    if (lines.isEmpty()) {
        sendHttpResponse(socket, 400, "Bad Request", R"({"error":"Empty request"})");
        return;
    }

    const QList<QByteArray> reqParts = lines.first().trimmed().split(' ');
    if (reqParts.size() < 2) {
        sendHttpResponse(socket, 400, "Bad Request", R"({"error":"Malformed request line"})");
        return;
    }
    const QByteArray method = reqParts.at(0).toUpper();
    const QByteArray path = reqParts.at(1);

    QHash<QByteArray, QByteArray> headers;
    for (int i = 1; i < lines.size(); ++i) {
        const QByteArray line = lines.at(i).trimmed();
        const int colon = line.indexOf(':');
        if (colon > 0)
            headers.insert(line.left(colon).trimmed().toLower(), line.mid(colon + 1).trimmed());
    }

    if (method == "OPTIONS") {
        sendHttpResponse(socket, 204, "No Content", {});
        return;
    }

    if (method == "GET" && path == "/health") {
        QJsonObject h;
        h.insert(QStringLiteral("ok"), true);
        h.insert(QStringLiteral("name"), QStringLiteral("EmbStation"));
        h.insert(QStringLiteral("protocolVersion"), QLatin1String(kMcpProtocolVersion));
        h.insert(QStringLiteral("permissionMode"), m_allowHardwareWrite ? QStringLiteral("ReadWrite") : QStringLiteral("ReadOnly"));
        h.insert(QStringLiteral("port"), listeningPort());
        sendHttpResponse(socket, 200, "OK", QJsonDocument(h).toJson(QJsonDocument::Compact));
        return;
    }

    if (method != "POST" || (path != "/mcp" && path != "/")) {
        sendHttpResponse(socket, 404, "Not Found", R"({"error":"Use POST /mcp or GET /health"})");
        return;
    }

    // Verify Bearer token
    const QByteArray auth = headers.value("authorization");
    const QByteArray expected = QByteArray("Bearer ") + m_authToken.toUtf8();
    if (auth != expected) {
        appendAudit(QStringLiteral("auth"), QStringLiteral("BLOCKED"), QStringLiteral("Invalid or missing Bearer token"));
        sendHttpResponse(socket, 401, "Unauthorized",
                         R"({"jsonrpc":"2.0","error":{"code":-32001,"message":"Unauthorized: missing or invalid Bearer token"}})");
        return;
    }

    QJsonParseError perr{};
    const QJsonDocument doc = QJsonDocument::fromJson(body, &perr);
    if (perr.error != QJsonParseError::NoError || !doc.isObject()) {
        sendHttpResponse(socket, 400, "Bad Request",
                         QJsonDocument(jsonError(QJsonValue::Null, -32700, QStringLiteral("Parse error: %1").arg(perr.errorString())))
                             .toJson(QJsonDocument::Compact));
        return;
    }

    bool isNotif = false;
    const QJsonObject rpcResp = handleJsonRpc(doc.object(), &isNotif);
    if (isNotif) {
        sendHttpResponse(socket, 202, "Accepted", {});
        return;
    }
    sendHttpResponse(socket, 200, "OK", QJsonDocument(rpcResp).toJson(QJsonDocument::Compact));
}

QJsonObject McpServer::handleJsonRpc(const QJsonObject &req, bool *isNotification)
{
    const QString method = req.value(QStringLiteral("method")).toString();
    const bool hasId = req.contains(QStringLiteral("id"));
    const QJsonValue id = req.value(QStringLiteral("id"));
    const QJsonObject params = req.value(QStringLiteral("params")).toObject();

    if (isNotification)
        *isNotification = (!hasId || method.startsWith(QStringLiteral("notifications/")));

    if (method.startsWith(QStringLiteral("notifications/")))
        return {};

    if (method == QStringLiteral("initialize")) {
        QJsonObject serverInfo;
        serverInfo.insert(QStringLiteral("name"), QStringLiteral("EmbStation"));
        serverInfo.insert(QStringLiteral("version"), QCoreApplication::applicationVersion().isEmpty()
                                                         ? QLatin1String(EmbStation::kAppVersion)
                                                         : QCoreApplication::applicationVersion());
        QJsonObject caps;
        caps.insert(QStringLiteral("tools"), QJsonObject{ { QStringLiteral("listChanged"), false } });
        caps.insert(QStringLiteral("resources"), QJsonObject{ { QStringLiteral("subscribe"), false },
                                                              { QStringLiteral("listChanged"), false } });
        QJsonObject res;
        res.insert(QStringLiteral("protocolVersion"), QLatin1String(kMcpProtocolVersion));
        res.insert(QStringLiteral("serverInfo"), serverInfo);
        res.insert(QStringLiteral("capabilities"), caps);
        appendAudit(QStringLiteral("initialize"), QStringLiteral("OK"), QStringLiteral("MCP client connected"));
        return jsonResult(id, res);
    }

    if (method == QStringLiteral("ping"))
        return jsonResult(id, QJsonObject{});

    if (method == QStringLiteral("tools/list")) {
        static const QJsonArray kCachedSchemas = buildToolSchemas();
        QJsonObject res;
        res.insert(QStringLiteral("tools"), kCachedSchemas);
        return jsonResult(id, res);
    }

    if (method == QStringLiteral("tools/call")) {
        const QString toolName = params.value(QStringLiteral("name")).toString();
        const QJsonObject args = params.value(QStringLiteral("arguments")).toObject();
        ++m_callCount;

        if (isWriteTool(toolName) && !m_allowHardwareWrite) {
            const QString msg = QStringLiteral("Blocked by EmbStation Read-Only safety policy. Switch AI MCP to 'Read + Hardware Write' in the EmbStation top bar to allow '%1'.").arg(toolName);
            appendAudit(toolName, QStringLiteral("BLOCKED"), QStringLiteral("Read-Only policy rejected write action"));
            QJsonObject errObj;
            errObj.insert(QStringLiteral("error"), msg);
            QJsonObject callRes;
            callRes.insert(QStringLiteral("isError"), true);
            callRes.insert(QStringLiteral("content"), QJsonArray{
                QJsonObject{
                    { QStringLiteral("type"), QStringLiteral("text") },
                    { QStringLiteral("text"), QString::fromUtf8(QJsonDocument(errObj).toJson(QJsonDocument::Compact)) }
                }
            });
            return jsonResult(id, callRes);
        }

        bool isErr = false;
        const QJsonObject payload = executeToolCall(toolName, args, &isErr);
        const QString text = QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact));
        appendAudit(toolName, isErr ? QStringLiteral("ERROR") : QStringLiteral("OK"), text.left(120));

        QJsonObject callRes;
        callRes.insert(QStringLiteral("isError"), isErr);
        callRes.insert(QStringLiteral("content"), QJsonArray{
            QJsonObject{
                { QStringLiteral("type"), QStringLiteral("text") },
                { QStringLiteral("text"), text }
            }
        });
        return jsonResult(id, callRes);
    }

    if (method == QStringLiteral("resources/list")) {
        QJsonObject res;
        res.insert(QStringLiteral("resources"), buildResourceSchemas());
        return jsonResult(id, res);
    }

    if (method == QStringLiteral("resources/read")) {
        const QString uri = params.value(QStringLiteral("uri")).toString();
        bool isErr = false;
        const QJsonObject payload = readResource(uri, &isErr);
        if (isErr)
            return jsonError(id, -32602, payload.value(QStringLiteral("error")).toString());

        QJsonObject item;
        item.insert(QStringLiteral("uri"), uri);
        item.insert(QStringLiteral("mimeType"), QStringLiteral("application/json"));
        item.insert(QStringLiteral("text"), QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Indented)));
        return jsonResult(id, QJsonObject{ { QStringLiteral("contents"), QJsonArray{ item } } });
    }

    return jsonError(id, -32601, QStringLiteral("Method not found: %1").arg(method));
}

bool McpServer::isWriteTool(const QString &name) const
{
    static const QSet<QString> kWriteTools = {
        QStringLiteral("serial_open"),
        QStringLiteral("serial_close"),
        QStringLiteral("serial_send"),
        QStringLiteral("rtt_open"),
        QStringLiteral("rtt_set_channels"),
        QStringLiteral("ble_connect"),
        QStringLiteral("ble_disconnect"),
        QStringLiteral("ble_write_char"),
        QStringLiteral("ble_subscribe"),
        QStringLiteral("ble_bond"),
        QStringLiteral("ssh_send_command"),
        QStringLiteral("scope_send_command"),
        QStringLiteral("scope_control")
    };
    return kWriteTools.contains(name);
}

QJsonArray McpServer::buildToolSchemas() const
{
    QJsonArray arr;
    arr.append(makeToolSchema(QStringLiteral("app_status"),
                              QStringLiteral("Get overall EmbStation workbench status (registered tools, serial, BLE, wave scope, permissions)."),
                              QJsonObject{}));
    arr.append(makeToolSchema(QStringLiteral("app_switch_tool"),
                              QStringLiteral("Switch active tool or open a tool in side-by-side Split View."),
                              QJsonObject{
                                  { QStringLiteral("tool_id"), prop(QStringLiteral("string"), QStringLiteral("Tool ID: ble, serial, ssh, wave-scope, protocol-lab, firmware-diff, crypto-lab, or plugin ID")) },
                                  { QStringLiteral("as_split"), prop(QStringLiteral("boolean"), QStringLiteral("If true, pin as secondary split pane")) }
                              },
                              { QStringLiteral("tool_id") }));

    // Serial
    arr.append(makeToolSchema(QStringLiteral("serial_list_ports"),
                              QStringLiteral("Refresh and list available Windows COM / USB-CDC serial ports."),
                              QJsonObject{}));
    arr.append(makeToolSchema(QStringLiteral("serial_open"),
                              QStringLiteral("[WRITE] Open a serial port."),
                              QJsonObject{
                                  { QStringLiteral("port"), prop(QStringLiteral("string"), QStringLiteral("COM port name, e.g. COM3")) },
                                  { QStringLiteral("baud_rate"), prop(QStringLiteral("integer"), QStringLiteral("Baud rate, default 115200")) },
                                  { QStringLiteral("data_bits"), prop(QStringLiteral("integer"), QStringLiteral("Data bits (5..8), default 8")) },
                                  { QStringLiteral("stop_bits"), prop(QStringLiteral("integer"), QStringLiteral("Stop bits (1 or 2), default 1")) },
                                  { QStringLiteral("parity"), prop(QStringLiteral("integer"), QStringLiteral("0=None, 2=Even, 3=Odd")) }
                              },
                              { QStringLiteral("port") }));
    arr.append(makeToolSchema(QStringLiteral("serial_close"),
                              QStringLiteral("[WRITE] Close the active serial port."),
                              QJsonObject{}));
    arr.append(makeToolSchema(QStringLiteral("serial_send"),
                              QStringLiteral("[WRITE] Send HEX or ASCII payload over the open serial port with optional newline and checksum."),
                              QJsonObject{
                                  { QStringLiteral("data"), prop(QStringLiteral("string"), QStringLiteral("Text or HEX string (e.g. '01 03 00 00 00 02')")) },
                                  { QStringLiteral("as_hex"), prop(QStringLiteral("boolean"), QStringLiteral("True to parse data as HEX bytes, false for UTF-8 text")) },
                                  { QStringLiteral("newline"), prop(QStringLiteral("string"), QStringLiteral("None, CRLF, LF, or CR")) },
                                  { QStringLiteral("checksum"), prop(QStringLiteral("string"), QStringLiteral("None, CRC16-Modbus, CRC16-Modbus-BE, CRC16-CCITT, Sum8, XOR8")) }
                              },
                              { QStringLiteral("data") }));
    arr.append(makeToolSchema(QStringLiteral("serial_read_logs"),
                              QStringLiteral("Read recent RX/TX/INFO/ERR serial console log entries (tail-capped for compact AI context)."),
                              QJsonObject{
                                  { QStringLiteral("limit"), prop(QStringLiteral("integer"), QStringLiteral("Max rows to return (1..200, default 40)")) },
                                  { QStringLiteral("tag"), prop(QStringLiteral("string"), QStringLiteral("Optional filter: RX, TX, ERR, INFO")) }
                              }));

    // J-Link RTT
    arr.append(makeToolSchema(QStringLiteral("rtt_list_channels"),
                              QStringLiteral("Inspect active SEGGER J-Link RTT session status and Up/Down channel descriptors."),
                              QJsonObject{}));
    arr.append(makeToolSchema(QStringLiteral("rtt_open"),
                              QStringLiteral("[WRITE] Open native SEGGER J-Link RTT console session via shared JLinkSessionHub."),
                              QJsonObject{
                                  { QStringLiteral("device"), prop(QStringLiteral("string"), QStringLiteral("Target MCU name, e.g. STM32F407VG")) },
                                  { QStringLiteral("iface"), prop(QStringLiteral("string"), QStringLiteral("SWD or JTAG (default SWD)")) },
                                  { QStringLiteral("speed_khz"), prop(QStringLiteral("integer"), QStringLiteral("Clock speed in kHz (default 4000)")) },
                                  { QStringLiteral("up_channel"), prop(QStringLiteral("integer"), QStringLiteral("RTT Up channel index (0..15, default 0)")) },
                                  { QStringLiteral("down_channel"), prop(QStringLiteral("integer"), QStringLiteral("RTT Down channel index (0..15, default 0)")) },
                                  { QStringLiteral("rtt_address"), prop(QStringLiteral("string"), QStringLiteral("Optional RTT Control Block hex address")) }
                              },
                              { QStringLiteral("device") }));
    arr.append(makeToolSchema(QStringLiteral("rtt_set_channels"),
                              QStringLiteral("[WRITE] Live-switch active J-Link RTT Up/Down channel indices without reconnecting."),
                              QJsonObject{
                                  { QStringLiteral("up_channel"), prop(QStringLiteral("integer"), QStringLiteral("Up channel index (0..15)")) },
                                  { QStringLiteral("down_channel"), prop(QStringLiteral("integer"), QStringLiteral("Down channel index (0..15)")) }
                              },
                              { QStringLiteral("up_channel"), QStringLiteral("down_channel") }));

    // BLE
    arr.append(makeToolSchema(QStringLiteral("ble_scan_start"),
                              QStringLiteral("Start native WinRT Active BLE scan (captures ADV_IND + SCAN_RSP + 0xFF vendor data)."),
                              QJsonObject{}));
    arr.append(makeToolSchema(QStringLiteral("ble_scan_stop"),
                              QStringLiteral("Stop ongoing BLE scan."),
                              QJsonObject{}));
    arr.append(makeToolSchema(QStringLiteral("ble_get_devices"),
                              QStringLiteral("List discovered BLE devices with merged ADV + SCAN_RSP records, RAW hex, RSSI, and vendor info."),
                              QJsonObject{
                                  { QStringLiteral("name_filter"), prop(QStringLiteral("string"), QStringLiteral("Optional substring match on name, MAC, or manufacturer")) },
                                  { QStringLiteral("rssi_min"), prop(QStringLiteral("integer"), QStringLiteral("Minimum RSSI in dBm, default -100")) },
                                  { QStringLiteral("limit"), prop(QStringLiteral("integer"), QStringLiteral("Max devices sorted by strongest RSSI (default 30)")) }
                              }));
    arr.append(makeToolSchema(QStringLiteral("ble_get_gatt"),
                              QStringLiteral("Inspect discovered GATT services, characteristics, descriptors, and cached read values for the connected BLE device."),
                              QJsonObject{}));
    arr.append(makeToolSchema(QStringLiteral("ble_connect"),
                              QStringLiteral("[WRITE] Connect to a BLE peripheral by MAC address."),
                              QJsonObject{
                                  { QStringLiteral("address"), prop(QStringLiteral("string"), QStringLiteral("BLE MAC address, e.g. 63:A1:20:08:44:31")) }
                              },
                              { QStringLiteral("address") }));
    arr.append(makeToolSchema(QStringLiteral("ble_disconnect"),
                              QStringLiteral("[WRITE] Disconnect the currently active BLE peripheral."),
                              QJsonObject{}));
    arr.append(makeToolSchema(QStringLiteral("ble_read_char"),
                              QStringLiteral("Trigger a GATT Characteristic or Descriptor read using its nodeKey from ble_get_gatt."),
                              QJsonObject{
                                  { QStringLiteral("node_key"), prop(QStringLiteral("string"), QStringLiteral("nodeKey from ble_get_gatt")) },
                                  { QStringLiteral("node_type"), prop(QStringLiteral("string"), QStringLiteral("Characteristic or Descriptor (default Characteristic)")) }
                              },
                              { QStringLiteral("node_key") }));
    arr.append(makeToolSchema(QStringLiteral("ble_write_char"),
                              QStringLiteral("[WRITE] Write HEX or UTF-8 payload to a BLE GATT Characteristic or Descriptor."),
                              QJsonObject{
                                  { QStringLiteral("node_key"), prop(QStringLiteral("string"), QStringLiteral("nodeKey from ble_get_gatt")) },
                                  { QStringLiteral("data"), prop(QStringLiteral("string"), QStringLiteral("Payload to write")) },
                                  { QStringLiteral("format"), prop(QStringLiteral("string"), QStringLiteral("HEX or UTF-8 (default HEX)")) },
                                  { QStringLiteral("with_response"), prop(QStringLiteral("boolean"), QStringLiteral("Use WriteWithResponse (default true)")) },
                                  { QStringLiteral("node_type"), prop(QStringLiteral("string"), QStringLiteral("Characteristic or Descriptor (default Characteristic)")) }
                              },
                              { QStringLiteral("node_key"), QStringLiteral("data") }));
    arr.append(makeToolSchema(QStringLiteral("ble_subscribe"),
                              QStringLiteral("[WRITE] Subscribe or unsubscribe Notify/Indicate on a GATT Characteristic."),
                              QJsonObject{
                                  { QStringLiteral("node_key"), prop(QStringLiteral("string"), QStringLiteral("nodeKey from ble_get_gatt")) },
                                  { QStringLiteral("mode"), prop(QStringLiteral("string"), QStringLiteral("notify, indicate, or off (default notify)")) }
                              },
                              { QStringLiteral("node_key") }));
    arr.append(makeToolSchema(QStringLiteral("ble_get_link_info"),
                              QStringLiteral("Inspect BLE Link-Layer parameters (MTU, Connection Interval, Latency, Timeout, TX/RX PHY, LESC) and Windows bonded devices."),
                              QJsonObject{}));
    arr.append(makeToolSchema(QStringLiteral("ble_bond"),
                              QStringLiteral("[WRITE] Bond (SMP pair) or unbond (delete Windows bond) a BLE peripheral."),
                              QJsonObject{
                                  { QStringLiteral("address"), prop(QStringLiteral("string"), QStringLiteral("BLE MAC address (omit to target active device)")) },
                                  { QStringLiteral("action"), prop(QStringLiteral("string"), QStringLiteral("bond or unbond (default bond)")) },
                                  { QStringLiteral("level"), prop(QStringLiteral("string"), QStringLiteral("Default, Encryption, or EncryptionAndAuthentication")) }
                              }));
    arr.append(makeToolSchema(QStringLiteral("ble_refresh_gatt"),
                              QStringLiteral("Force uncached GATT service rediscovery on the connected BLE device."),
                              QJsonObject{}));

    // SSH / SFTP
    arr.append(makeToolSchema(QStringLiteral("ssh_status"),
                              QStringLiteral("Get standalone SSH terminal connection state, active host, and SFTP browser status."),
                              QJsonObject{}));
    arr.append(makeToolSchema(QStringLiteral("ssh_read_logs"),
                              QStringLiteral("Read recent SSH terminal output lines (tail-capped for compact AI context)."),
                              QJsonObject{
                                  { QStringLiteral("limit"), prop(QStringLiteral("integer"), QStringLiteral("Max rows to return (1..200, default 50)")) }
                              }));
    arr.append(makeToolSchema(QStringLiteral("ssh_send_command"),
                              QStringLiteral("[WRITE] Send a command or raw text to the connected SSH terminal PTY."),
                              QJsonObject{
                                  { QStringLiteral("command"), prop(QStringLiteral("string"), QStringLiteral("Command text to send")) },
                                  { QStringLiteral("append_newline"), prop(QStringLiteral("boolean"), QStringLiteral("Append LF newline (default true)")) }
                              },
                              { QStringLiteral("command") }));
    arr.append(makeToolSchema(QStringLiteral("sftp_list_dir"),
                              QStringLiteral("List cached remote directory entries from the connected SFTP session (optionally navigate to a path)."),
                              QJsonObject{
                                  { QStringLiteral("path"), prop(QStringLiteral("string"), QStringLiteral("Optional remote directory path to navigate to before listing")) }
                              }));

    // Wave Scope
    arr.append(makeToolSchema(QStringLiteral("scope_get_channels"),
                              QStringLiteral("List Wave Scope plot groups, channels (analog/logic/state), units, and latest values."),
                              QJsonObject{}));
    arr.append(makeToolSchema(QStringLiteral("scope_get_stats"),
                              QStringLiteral("Compute AI-friendly per-channel statistics (count, min, max, mean, rms, span, latest) over the recent time window."),
                              QJsonObject{
                                  { QStringLiteral("window_sec"), prop(QStringLiteral("number"), QStringLiteral("Recent window duration in seconds (default 5.0)")) }
                              }));
    arr.append(makeToolSchema(QStringLiteral("scope_push_marker"),
                              QStringLiteral("Annotate the live Wave Scope timeline with an event marker (info/warn/fault)."),
                              QJsonObject{
                                  { QStringLiteral("label"), prop(QStringLiteral("string"), QStringLiteral("Short annotation text shown on the waveform")) },
                                  { QStringLiteral("level"), prop(QStringLiteral("string"), QStringLiteral("info, warn, or fault (default info)")) }
                              },
                              { QStringLiteral("label") }));
    arr.append(makeToolSchema(QStringLiteral("scope_auto_group"),
                              QStringLiteral("Automatically group Wave Scope channels by numeric value range."),
                              QJsonObject{}));
    arr.append(makeToolSchema(QStringLiteral("scope_send_command"),
                              QStringLiteral("[WRITE] Send a raw command or trigger a configured Wave Scope command."),
                              QJsonObject{
                                  { QStringLiteral("data"), prop(QStringLiteral("string"), QStringLiteral("Command text or HEX bytes")) },
                                  { QStringLiteral("as_hex"), prop(QStringLiteral("boolean"), QStringLiteral("Interpret data as HEX (default false)")) }
                              },
                              { QStringLiteral("data") }));
    arr.append(makeToolSchema(QStringLiteral("scope_control"),
                              QStringLiteral("[WRITE] Control Wave Scope acquisition: start, stop, pause, resume, clear, or switch source_type."),
                              QJsonObject{
                                  { QStringLiteral("action"), prop(QStringLiteral("string"), QStringLiteral("start, stop, pause, resume, or clear")) },
                                  { QStringLiteral("source_type"), prop(QStringLiteral("string"), QStringLiteral("Optional source type before start (e.g. 'Motor FOC Sim', 'Serial (COM / CDC)', 'J-Link RTT (Native)')")) }
                              },
                              { QStringLiteral("action") }));
    arr.append(makeToolSchema(QStringLiteral("scope_get_fft"),
                              QStringLiteral("Compute Radix-2 FFT spectrum peak frequency, harmonics, and summary for an analog Wave Scope channel."),
                              QJsonObject{
                                  { QStringLiteral("channel_index"), prop(QStringLiteral("integer"), QStringLiteral("Channel index from scope_get_channels (default 0)")) },
                                  { QStringLiteral("channel_name"), prop(QStringLiteral("string"), QStringLiteral("Optional channel name (overrides channel_index if matched)")) },
                                  { QStringLiteral("visible_only"), prop(QStringLiteral("boolean"), QStringLiteral("Use visible X window only (default false = full buffer)")) },
                                  { QStringLiteral("hann_window"), prop(QStringLiteral("boolean"), QStringLiteral("Apply Hann window (default true)")) },
                                  { QStringLiteral("remove_dc"), prop(QStringLiteral("boolean"), QStringLiteral("Remove DC offset (default true)")) }
                              }));
    arr.append(makeToolSchema(QStringLiteral("scope_save_capture"),
                              QStringLiteral("Save current Wave Scope waveforms to a lossless .embcap or .csv file."),
                              QJsonObject{
                                  { QStringLiteral("path"), prop(QStringLiteral("string"), QStringLiteral("Absolute output file path (.embcap or .csv)")) }
                              },
                              { QStringLiteral("path") }));

    // Diff / Protocol / Crypto
    arr.append(makeToolSchema(QStringLiteral("diff_compare_files"),
                              QStringLiteral("Compare two MCU firmware files (BIN/HEX/S19) at matching flash addresses with 1B/2B/4B and LE/BE formatting."),
                              QJsonObject{
                                  { QStringLiteral("file_a"), prop(QStringLiteral("string"), QStringLiteral("Absolute path to Firmware File A")) },
                                  { QStringLiteral("file_b"), prop(QStringLiteral("string"), QStringLiteral("Absolute path to Firmware File B")) },
                                  { QStringLiteral("base_a"), prop(QStringLiteral("string"), QStringLiteral("Hex base address for BIN file A (default 0x00000000)")) },
                                  { QStringLiteral("base_b"), prop(QStringLiteral("string"), QStringLiteral("Hex base address for BIN file B (default 0x00000000)")) },
                                  { QStringLiteral("width"), prop(QStringLiteral("integer"), QStringLiteral("Word width: 1, 2, or 4 (default 1)")) },
                                  { QStringLiteral("endian"), prop(QStringLiteral("string"), QStringLiteral("le or be (default le)")) },
                                  { QStringLiteral("max_diffs"), prop(QStringLiteral("integer"), QStringLiteral("Max diff rows to detail (default 25)")) }
                              },
                              { QStringLiteral("file_a"), QStringLiteral("file_b") }));
    arr.append(makeToolSchema(QStringLiteral("protocol_crc"),
                              QStringLiteral("Compute CRC16-Modbus, CRC16-CCITT, CRC32-IEEE, Sum8, and XOR8 for HEX or UTF-8 input."),
                              QJsonObject{
                                  { QStringLiteral("data"), prop(QStringLiteral("string"), QStringLiteral("HEX bytes (e.g. '01 03 00 00 00 02') or UTF-8 string")) },
                                  { QStringLiteral("as_hex"), prop(QStringLiteral("boolean"), QStringLiteral("True for HEX input (default true), false for UTF-8")) }
                              },
                              { QStringLiteral("data") }));
    arr.append(makeToolSchema(QStringLiteral("crypto_hash"),
                              QStringLiteral("Compute MD5, SHA1, SHA256, SHA512, SHA3-256, and BLAKE2b-256 digests for HEX or UTF-8 input."),
                              QJsonObject{
                                  { QStringLiteral("data"), prop(QStringLiteral("string"), QStringLiteral("Input payload")) },
                                  { QStringLiteral("as_hex"), prop(QStringLiteral("boolean"), QStringLiteral("True for HEX input, false for UTF-8 (default false)")) }
                              },
                              { QStringLiteral("data") }));

    return arr;
}

QJsonArray McpServer::buildResourceSchemas() const
{
    auto mk = [](const QString &uri, const QString &name, const QString &desc) {
        QJsonObject r;
        r.insert(QStringLiteral("uri"), uri);
        r.insert(QStringLiteral("name"), name);
        r.insert(QStringLiteral("description"), desc);
        r.insert(QStringLiteral("mimeType"), QStringLiteral("application/json"));
        return r;
    };
    return QJsonArray{
        mk(QStringLiteral("embstation://status"), QStringLiteral("Workbench Status"),
           QStringLiteral("Live snapshot of EmbStation tools, connections, and safety mode")),
        mk(QStringLiteral("embstation://scope/summary"), QStringLiteral("Wave Scope Summary"),
           QStringLiteral("Active channels and recent statistics from Wave Scope")),
        mk(QStringLiteral("embstation://ble/devices"), QStringLiteral("BLE Scan Cache"),
           QStringLiteral("Discovered BLE devices with merged ADV + SCAN_RSP records"))
    };
}

QJsonObject McpServer::readResource(const QString &uri, bool *isError) const
{
    if (isError) *isError = false;
    if (uri == QStringLiteral("embstation://status"))
        return toolAppStatus();
    if (uri == QStringLiteral("embstation://scope/summary"))
        return toolScopeGetStats(QJsonObject{ { QStringLiteral("window_sec"), 5.0 } });
    if (uri == QStringLiteral("embstation://ble/devices"))
        return toolBleGetDevices(QJsonObject{ { QStringLiteral("limit"), 40 } });

    if (isError) *isError = true;
    return QJsonObject{ { QStringLiteral("error"), QStringLiteral("Unknown resource URI: %1").arg(uri) } };
}

QJsonObject McpServer::executeToolCall(const QString &name, const QJsonObject &args, bool *isError)
{
    if (isError) *isError = false;

    if (name == QStringLiteral("app_status"))         return toolAppStatus();
    if (name == QStringLiteral("app_switch_tool"))    return toolAppSwitch(args, isError);
    if (name == QStringLiteral("serial_list_ports"))  return toolSerialListPorts();
    if (name == QStringLiteral("serial_open"))        return toolSerialOpen(args, isError);
    if (name == QStringLiteral("serial_close"))       return toolSerialClose();
    if (name == QStringLiteral("serial_send"))        return toolSerialSend(args, isError);
    if (name == QStringLiteral("serial_read_logs"))   return toolSerialReadLogs(args);
    if (name == QStringLiteral("rtt_open"))           return toolRttOpen(args, isError);
    if (name == QStringLiteral("rtt_set_channels"))   return toolRttSetChannels(args, isError);
    if (name == QStringLiteral("rtt_list_channels"))  return toolRttListChannels();
    if (name == QStringLiteral("ble_scan_start"))     return toolBleScanStart();
    if (name == QStringLiteral("ble_scan_stop"))      return toolBleScanStop();
    if (name == QStringLiteral("ble_get_devices"))    return toolBleGetDevices(args);
    if (name == QStringLiteral("ble_get_gatt"))       return toolBleGetGatt();
    if (name == QStringLiteral("ble_connect"))        return toolBleConnect(args, isError);
    if (name == QStringLiteral("ble_disconnect"))     return toolBleDisconnect();
    if (name == QStringLiteral("ble_read_char"))      return toolBleReadChar(args, isError);
    if (name == QStringLiteral("ble_write_char"))     return toolBleWriteChar(args, isError);
    if (name == QStringLiteral("ble_subscribe"))      return toolBleSubscribe(args, isError);
    if (name == QStringLiteral("ble_get_link_info"))  return toolBleGetLinkInfo();
    if (name == QStringLiteral("ble_bond"))           return toolBleBond(args, isError);
    if (name == QStringLiteral("ble_refresh_gatt"))   return toolBleRefreshGatt();
    if (name == QStringLiteral("ssh_status"))         return toolSshStatus();
    if (name == QStringLiteral("ssh_read_logs"))      return toolSshReadLogs(args);
    if (name == QStringLiteral("ssh_send_command"))   return toolSshSendCommand(args, isError);
    if (name == QStringLiteral("sftp_list_dir"))      return toolSftpListDir(args, isError);
    if (name == QStringLiteral("scope_get_channels")) return toolScopeGetChannels();
    if (name == QStringLiteral("scope_get_stats"))    return toolScopeGetStats(args);
    if (name == QStringLiteral("scope_push_marker"))  return toolScopePushMarker(args, isError);
    if (name == QStringLiteral("scope_auto_group"))   return toolScopeAutoGroup();
    if (name == QStringLiteral("scope_send_command")) return toolScopeSendCommand(args, isError);
    if (name == QStringLiteral("scope_control"))      return toolScopeControl(args, isError);
    if (name == QStringLiteral("scope_get_fft"))      return toolScopeGetFft(args, isError);
    if (name == QStringLiteral("scope_save_capture")) return toolScopeSaveCapture(args, isError);
    if (name == QStringLiteral("diff_compare_files")) return toolDiffCompareFiles(args, isError);
    if (name == QStringLiteral("protocol_crc"))       return toolProtocolCrc(args, isError);
    if (name == QStringLiteral("crypto_hash"))        return toolCryptoHash(args, isError);

    if (isError) *isError = true;
    return QJsonObject{ { QStringLiteral("error"), QStringLiteral("Unknown tool: %1").arg(name) } };
}

QJsonObject McpServer::toolAppStatus() const
{
    QJsonObject o;
    o.insert(QStringLiteral("permissionMode"), m_allowHardwareWrite ? QStringLiteral("ReadWrite") : QStringLiteral("ReadOnly"));
    o.insert(QStringLiteral("endpoint"), endpointUrl());

    if (m_deps.toolRegistry) {
        QJsonArray tools;
        for (const QVariant &v : m_deps.toolRegistry->allTools()) {
            const QVariantMap tm = v.toMap();
            tools.append(QJsonObject{
                { QStringLiteral("id"), tm.value(QStringLiteral("toolId")).toString() },
                { QStringLiteral("name"), tm.value(QStringLiteral("name")).toString() },
                { QStringLiteral("status"), tm.value(QStringLiteral("statusText")).toString() },
                { QStringLiteral("active"), tm.value(QStringLiteral("active")).toBool() },
                { QStringLiteral("enabled"), tm.value(QStringLiteral("enabled")).toBool() }
            });
        }
        o.insert(QStringLiteral("tools"), tools);
    }

#ifndef EMBSTATION_MCP_CORE_ONLY
    if (m_deps.serialVm) {
        o.insert(QStringLiteral("serial"), QJsonObject{
            { QStringLiteral("connected"), m_deps.serialVm->connected() },
            { QStringLiteral("port"), m_deps.serialVm->activePort() },
            { QStringLiteral("baudRate"), m_deps.serialVm->activeBaudRate() },
            { QStringLiteral("rxBytes"), static_cast<qint64>(m_deps.serialVm->rxBytes()) },
            { QStringLiteral("txBytes"), static_cast<qint64>(m_deps.serialVm->txBytes()) }
        });
    }

    if (m_deps.bleVm) {
        o.insert(QStringLiteral("ble"), QJsonObject{
            { QStringLiteral("scanning"), m_deps.bleVm->isScanning() },
            { QStringLiteral("connectState"), m_deps.bleVm->connectState() },
            { QStringLiteral("activeAddress"), m_deps.bleVm->activeAddress() },
            { QStringLiteral("activeDeviceName"), m_deps.bleVm->activeDeviceName() },
            { QStringLiteral("mtu"), m_deps.bleVm->mtu() },
            { QStringLiteral("discoveredCount"), m_bleDevices.size() }
        });
    }

    if (m_deps.scopeVm) {
        o.insert(QStringLiteral("scope"), QJsonObject{
            { QStringLiteral("connected"), m_deps.scopeVm->connected() },
            { QStringLiteral("sourceType"), m_deps.scopeVm->sourceType() },
            { QStringLiteral("protocol"), m_deps.scopeVm->protocolName() },
            { QStringLiteral("sampleCount"), m_deps.scopeVm->sampleCount() },
            { QStringLiteral("sampleRateHz"), m_deps.scopeVm->sampleRateHz() },
            { QStringLiteral("streamCount"), m_deps.scopeVm->streamCount() },
            { QStringLiteral("markerCount"), m_deps.scopeVm->markerCount() }
        });
    }

    if (m_deps.sshVm) {
        o.insert(QStringLiteral("ssh"), QJsonObject{
            { QStringLiteral("connected"), m_deps.sshVm->connected() },
            { QStringLiteral("state"), m_deps.sshVm->connectionState() },
            { QStringLiteral("host"), m_deps.sshVm->activeHostLabel() },
            { QStringLiteral("sftpConnected"), m_deps.sshVm->sftpConnected() },
            { QStringLiteral("sftpCurrentPath"), m_deps.sshVm->sftpCurrentPath() }
        });
    }
#else
    if (m_deps.scopeStore) {
        o.insert(QStringLiteral("scope"), QJsonObject{
            { QStringLiteral("sampleCount"), m_deps.scopeStore->totalSampleCount() },
            { QStringLiteral("streamCount"), m_deps.scopeStore->streamCount() },
            { QStringLiteral("markerCount"), m_deps.scopeStore->markerCount() }
        });
    }
#endif

    return o;
}

QJsonObject McpServer::toolAppSwitch(const QJsonObject &args, bool *isError)
{
    const QString id = args.value(QStringLiteral("tool_id")).toString().trimmed();
    const bool asSplit = args.value(QStringLiteral("as_split")).toBool(false);
    if (id.isEmpty()) {
        if (isError) *isError = true;
        return QJsonObject{ { QStringLiteral("error"), QStringLiteral("tool_id is required") } };
    }
    emit switchToolRequested(id, asSplit);
    return QJsonObject{ { QStringLiteral("ok"), true }, { QStringLiteral("tool_id"), id }, { QStringLiteral("as_split"), asSplit } };
}

QJsonObject McpServer::toolSerialListPorts()
{
#ifndef EMBSTATION_MCP_CORE_ONLY
    if (!m_deps.serialVm)
        return QJsonObject{ { QStringLiteral("ports"), QJsonArray{} } };
    m_deps.serialVm->refreshPorts();
    QJsonArray arr;
    const QStringList ports = m_deps.serialVm->availablePorts();
    const QStringList disp = m_deps.serialVm->availablePortsDisplay();
    for (int i = 0; i < ports.size(); ++i) {
        arr.append(QJsonObject{
            { QStringLiteral("port"), ports.at(i) },
            { QStringLiteral("display"), (i < disp.size()) ? disp.at(i) : ports.at(i) }
        });
    }
    return QJsonObject{
        { QStringLiteral("connected"), m_deps.serialVm->connected() },
        { QStringLiteral("activePort"), m_deps.serialVm->activePort() },
        { QStringLiteral("ports"), arr }
    };
#else
    return QJsonObject{ { QStringLiteral("ports"), QJsonArray{} } };
#endif
}

QJsonObject McpServer::toolSerialOpen(const QJsonObject &args, bool *isError)
{
#ifndef EMBSTATION_MCP_CORE_ONLY
    if (!m_deps.serialVm) {
        if (isError) *isError = true;
        return QJsonObject{ { QStringLiteral("error"), QStringLiteral("Serial subsystem unavailable") } };
    }
    const QString port = args.value(QStringLiteral("port")).toString().trimmed();
    const int baud = args.value(QStringLiteral("baud_rate")).toInt(115200);
    const int dataBits = args.value(QStringLiteral("data_bits")).toInt(8);
    const int stopBits = args.value(QStringLiteral("stop_bits")).toInt(1);
    const int parity = args.value(QStringLiteral("parity")).toInt(0);
    const bool ok = m_deps.serialVm->openPort(port, baud, dataBits, stopBits, parity, 0);
    if (!ok && isError)
        *isError = true;
    return QJsonObject{
        { QStringLiteral("ok"), ok },
        { QStringLiteral("port"), port },
        { QStringLiteral("baud_rate"), baud },
        { QStringLiteral("error"), ok ? QString() : m_deps.serialVm->lastError() }
    };
#else
    Q_UNUSED(args)
    if (isError) *isError = true;
    return QJsonObject{ { QStringLiteral("error"), QStringLiteral("Serial subsystem unavailable") } };
#endif
}

QJsonObject McpServer::toolSerialClose()
{
#ifndef EMBSTATION_MCP_CORE_ONLY
    if (m_deps.serialVm)
        m_deps.serialVm->closePort();
#endif
    return QJsonObject{ { QStringLiteral("ok"), true } };
}

QJsonObject McpServer::toolSerialSend(const QJsonObject &args, bool *isError)
{
#ifndef EMBSTATION_MCP_CORE_ONLY
    if (!m_deps.serialVm) {
        if (isError) *isError = true;
        return QJsonObject{ { QStringLiteral("error"), QStringLiteral("Serial subsystem unavailable") } };
    }
    const QString data = args.value(QStringLiteral("data")).toString();
    const bool asHex = args.value(QStringLiteral("as_hex")).toBool(false);
    const QString newline = args.value(QStringLiteral("newline")).toString(QStringLiteral("None"));
    const QString checksum = args.value(QStringLiteral("checksum")).toString(QStringLiteral("None"));
    const bool ok = m_deps.serialVm->sendText(data, asHex, newline, checksum);
    if (!ok && isError)
        *isError = true;
    return QJsonObject{
        { QStringLiteral("ok"), ok },
        { QStringLiteral("error"), ok ? QString() : m_deps.serialVm->lastError() }
    };
#else
    Q_UNUSED(args)
    if (isError) *isError = true;
    return QJsonObject{ { QStringLiteral("error"), QStringLiteral("Serial subsystem unavailable") } };
#endif
}

QJsonObject McpServer::toolSerialReadLogs(const QJsonObject &args) const
{
#ifndef EMBSTATION_MCP_CORE_ONLY
    if (!m_deps.serialVm || !m_deps.serialVm->logModel())
        return QJsonObject{ { QStringLiteral("entries"), QJsonArray{} } };

    auto *model = m_deps.serialVm->logModel();
    const int limit = qBound(1, args.value(QStringLiteral("limit")).toInt(40), 200);
    const QString tagFilter = args.value(QStringLiteral("tag")).toString().trimmed().toUpper();
    const int total = model->rowCount();

    QJsonArray rows;
    for (int i = qMax(0, total - limit * 3); i < total; ++i) {
        const QModelIndex idx = model->index(i, 0);
        const QString tag = model->data(idx, SerialLogModel::TagRole).toString();
        if (!tagFilter.isEmpty() && tag.compare(tagFilter, Qt::CaseInsensitive) != 0)
            continue;
        QJsonObject row;
        row.insert(QStringLiteral("timestamp"), model->data(idx, SerialLogModel::TimestampRole).toString());
        row.insert(QStringLiteral("tag"), tag);
        row.insert(QStringLiteral("hex"), model->data(idx, SerialLogModel::HexTextRole).toString());
        row.insert(QStringLiteral("ascii"), model->data(idx, SerialLogModel::AsciiTextRole).toString());
        row.insert(QStringLiteral("bytes"), model->data(idx, SerialLogModel::ByteLengthRole).toInt());
        rows.append(row);
    }
    while (rows.size() > limit)
        rows.removeFirst();

    return QJsonObject{
        { QStringLiteral("totalVisibleRows"), total },
        { QStringLiteral("returned"), rows.size() },
        { QStringLiteral("entries"), rows }
    };
#else
    Q_UNUSED(args)
    return QJsonObject{ { QStringLiteral("entries"), QJsonArray{} } };
#endif
}

QJsonObject McpServer::toolRttOpen(const QJsonObject &args, bool *isError)
{
#ifndef EMBSTATION_MCP_CORE_ONLY
    if (!m_deps.serialVm) {
        if (isError) *isError = true;
        return QJsonObject{ { QStringLiteral("error"), QStringLiteral("Serial/RTT subsystem unavailable") } };
    }
    const QString device = args.value(QStringLiteral("device")).toString().trimmed();
    const QString iface = args.value(QStringLiteral("iface")).toString(QStringLiteral("SWD")).trimmed();
    const int speedKhz = args.value(QStringLiteral("speed_khz")).toInt(4000);
    const int upCh = args.value(QStringLiteral("up_channel")).toInt(0);
    const int downCh = args.value(QStringLiteral("down_channel")).toInt(0);
    const QString rttAddr = args.value(QStringLiteral("rtt_address")).toString().trimmed();
    if (device.isEmpty()) {
        if (isError) *isError = true;
        return QJsonObject{ { QStringLiteral("error"), QStringLiteral("device is required") } };
    }
    const bool ok = m_deps.serialVm->openJLinkRtt(device, iface, speedKhz, upCh, downCh, rttAddr);
    if (!ok && isError)
        *isError = true;
    return QJsonObject{
        { QStringLiteral("ok"), ok },
        { QStringLiteral("device"), device },
        { QStringLiteral("iface"), iface },
        { QStringLiteral("speedKhz"), speedKhz },
        { QStringLiteral("upChannel"), upCh },
        { QStringLiteral("downChannel"), downCh },
        { QStringLiteral("error"), ok ? QString() : m_deps.serialVm->lastError() }
    };
#else
    Q_UNUSED(args)
    if (isError) *isError = true;
    return QJsonObject{ { QStringLiteral("error"), QStringLiteral("RTT subsystem unavailable") } };
#endif
}

QJsonObject McpServer::toolRttSetChannels(const QJsonObject &args, bool *isError)
{
#ifndef EMBSTATION_MCP_CORE_ONLY
    if (!m_deps.serialVm) {
        if (isError) *isError = true;
        return QJsonObject{ { QStringLiteral("error"), QStringLiteral("Serial/RTT subsystem unavailable") } };
    }
    const int upCh = qBound(0, args.value(QStringLiteral("up_channel")).toInt(0), 15);
    const int downCh = qBound(0, args.value(QStringLiteral("down_channel")).toInt(0), 15);
    m_deps.serialVm->setRttChannels(upCh, downCh);
    return QJsonObject{ { QStringLiteral("ok"), true }, { QStringLiteral("upChannel"), upCh }, { QStringLiteral("downChannel"), downCh } };
#else
    Q_UNUSED(args)
    if (isError) *isError = true;
    return QJsonObject{ { QStringLiteral("error"), QStringLiteral("RTT subsystem unavailable") } };
#endif
}

QJsonObject McpServer::toolRttListChannels() const
{
    auto &hub = JLinkSessionHub::instance();
    QJsonArray upArr, downArr;
    for (const QVariant &v : hub.upChannelsInfo())
        upArr.append(QJsonObject::fromVariantMap(v.toMap()));
    for (const QVariant &v : hub.downChannelsInfo())
        downArr.append(QJsonObject::fromVariantMap(v.toMap()));
    return QJsonObject{
        { QStringLiteral("sessionConnected"), hub.isSessionConnected() },
        { QStringLiteral("device"), hub.activeDevice() },
        { QStringLiteral("interface"), hub.activeInterface() },
        { QStringLiteral("speedKhz"), hub.activeSpeedKhz() },
        { QStringLiteral("rttAddress"), hub.activeRttAddress() },
        { QStringLiteral("summary"), hub.rttSummaryText() },
        { QStringLiteral("upChannels"), upArr },
        { QStringLiteral("downChannels"), downArr }
    };
}

QJsonObject McpServer::toolBleScanStart()
{
#ifndef EMBSTATION_MCP_CORE_ONLY
    if (m_deps.bleVm)
        m_deps.bleVm->startScan();
    return QJsonObject{ { QStringLiteral("ok"), true }, { QStringLiteral("scanning"), m_deps.bleVm ? m_deps.bleVm->isScanning() : false } };
#else
    return QJsonObject{ { QStringLiteral("ok"), false }, { QStringLiteral("scanning"), false } };
#endif
}

QJsonObject McpServer::toolBleScanStop()
{
#ifndef EMBSTATION_MCP_CORE_ONLY
    if (m_deps.bleVm)
        m_deps.bleVm->stopScan();
#endif
    return QJsonObject{ { QStringLiteral("ok"), true }, { QStringLiteral("scanning"), false } };
}

QJsonObject McpServer::toolBleGetDevices(const QJsonObject &args) const
{
    const QString filter = args.value(QStringLiteral("name_filter")).toString().trimmed().toLower();
    const int rssiMin = args.value(QStringLiteral("rssi_min")).toInt(-100);
    const int limit = qBound(1, args.value(QStringLiteral("limit")).toInt(30), 200);

    QVector<QVariantMap> list;
    list.reserve(m_bleDevices.size());
    for (auto it = m_bleDevices.cbegin(); it != m_bleDevices.cend(); ++it) {
        const QVariantMap &m = it.value();
        const int rssi = m.value(QStringLiteral("rssi"), -100).toInt();
        if (rssi < 0 && rssi < rssiMin)
            continue;
        if (!filter.isEmpty()) {
            const QString hay = (m.value(QStringLiteral("name")).toString()
                                 + QLatin1Char(' ') + m.value(QStringLiteral("address")).toString()
                                 + QLatin1Char(' ') + m.value(QStringLiteral("manufacturer")).toString()
                                 + QLatin1Char(' ') + m.value(QStringLiteral("advDataHex")).toString()).toLower();
            if (!hay.contains(filter))
                continue;
        }
        list.push_back(m);
    }

    std::sort(list.begin(), list.end(), [](const QVariantMap &a, const QVariantMap &b) {
        const int ra = a.value(QStringLiteral("rssi"), -100).toInt();
        const int rb = b.value(QStringLiteral("rssi"), -100).toInt();
        const int ea = (ra < 0) ? ra : -999;
        const int eb = (rb < 0) ? rb : -999;
        return ea > eb;
    });

    QJsonArray out;
    const int count = qMin(limit, list.size());
    for (int i = 0; i < count; ++i)
        out.append(QJsonObject::fromVariantMap(list.at(i)));

    bool isScan = false;
#ifndef EMBSTATION_MCP_CORE_ONLY
    if (m_deps.bleVm)
        isScan = m_deps.bleVm->isScanning();
#endif
    return QJsonObject{
        { QStringLiteral("scanning"), isScan },
        { QStringLiteral("totalCached"), m_bleDevices.size() },
        { QStringLiteral("returned"), out.size() },
        { QStringLiteral("devices"), out }
    };
}

QJsonObject McpServer::toolBleGetGatt() const
{
    QJsonArray nodes;
    for (const QVariant &v : m_bleGattNodes)
        nodes.append(QJsonObject::fromVariantMap(v.toMap()));
    QJsonObject values;
    for (auto it = m_bleNodeValues.cbegin(); it != m_bleNodeValues.cend(); ++it)
        values.insert(it.key(), QJsonObject::fromVariantMap(it.value()));

    QString st = QStringLiteral("Disconnected");
    QString addr;
    int mtu = 23;
#ifndef EMBSTATION_MCP_CORE_ONLY
    if (m_deps.bleVm) {
        st = m_deps.bleVm->connectState();
        addr = m_deps.bleVm->activeAddress();
        mtu = m_deps.bleVm->mtu();
    }
#endif
    return QJsonObject{
        { QStringLiteral("connectState"), st },
        { QStringLiteral("activeAddress"), addr },
        { QStringLiteral("mtu"), mtu },
        { QStringLiteral("nodes"), nodes },
        { QStringLiteral("latestValues"), values }
    };
}

QJsonObject McpServer::toolBleConnect(const QJsonObject &args, bool *isError)
{
#ifndef EMBSTATION_MCP_CORE_ONLY
    const QString addr = args.value(QStringLiteral("address")).toString().trimmed();
    if (!m_deps.bleVm || addr.isEmpty()) {
        if (isError) *isError = true;
        return QJsonObject{ { QStringLiteral("error"), QStringLiteral("Valid BLE address is required") } };
    }
    m_deps.bleVm->connectToDevice(addr);
    return QJsonObject{ { QStringLiteral("ok"), true }, { QStringLiteral("address"), addr } };
#else
    Q_UNUSED(args)
    if (isError) *isError = true;
    return QJsonObject{ { QStringLiteral("error"), QStringLiteral("BLE subsystem unavailable") } };
#endif
}

QJsonObject McpServer::toolBleDisconnect()
{
#ifndef EMBSTATION_MCP_CORE_ONLY
    if (m_deps.bleVm)
        m_deps.bleVm->disconnectCurrentDevice();
#endif
    return QJsonObject{ { QStringLiteral("ok"), true } };
}

QJsonObject McpServer::toolBleReadChar(const QJsonObject &args, bool *isError)
{
#ifndef EMBSTATION_MCP_CORE_ONLY
    const QString key = args.value(QStringLiteral("node_key")).toString().trimmed();
    const QString type = args.value(QStringLiteral("node_type")).toString(QStringLiteral("Characteristic"));
    if (!m_deps.bleVm || key.isEmpty()) {
        if (isError) *isError = true;
        return QJsonObject{ { QStringLiteral("error"), QStringLiteral("node_key is required") } };
    }
    m_deps.bleVm->readNode(type, key);
    return QJsonObject{ { QStringLiteral("ok"), true }, { QStringLiteral("node_key"), key } };
#else
    Q_UNUSED(args)
    if (isError) *isError = true;
    return QJsonObject{ { QStringLiteral("error"), QStringLiteral("BLE subsystem unavailable") } };
#endif
}

QJsonObject McpServer::toolBleWriteChar(const QJsonObject &args, bool *isError)
{
#ifndef EMBSTATION_MCP_CORE_ONLY
    const QString key = args.value(QStringLiteral("node_key")).toString().trimmed();
    const QString data = args.value(QStringLiteral("data")).toString();
    const QString fmt = args.value(QStringLiteral("format")).toString(QStringLiteral("HEX"));
    const bool withResp = args.value(QStringLiteral("with_response")).toBool(true);
    const QString type = args.value(QStringLiteral("node_type")).toString(QStringLiteral("Characteristic"));
    if (!m_deps.bleVm || key.isEmpty()) {
        if (isError) *isError = true;
        return QJsonObject{ { QStringLiteral("error"), QStringLiteral("node_key is required") } };
    }
    m_deps.bleVm->writeNode(type, key, data, withResp, fmt);
    return QJsonObject{ { QStringLiteral("ok"), true }, { QStringLiteral("node_key"), key } };
#else
    Q_UNUSED(args)
    if (isError) *isError = true;
    return QJsonObject{ { QStringLiteral("error"), QStringLiteral("BLE subsystem unavailable") } };
#endif
}

QJsonObject McpServer::toolBleSubscribe(const QJsonObject &args, bool *isError)
{
#ifndef EMBSTATION_MCP_CORE_ONLY
    const QString key = args.value(QStringLiteral("node_key")).toString().trimmed();
    const QString mode = args.value(QStringLiteral("mode")).toString(QStringLiteral("notify")).trimmed().toLower();
    if (!m_deps.bleVm || key.isEmpty()) {
        if (isError) *isError = true;
        return QJsonObject{ { QStringLiteral("error"), QStringLiteral("node_key is required") } };
    }
    if (mode == QStringLiteral("off") || mode == QStringLiteral("none") || mode == QStringLiteral("unsubscribe")) {
        m_deps.bleVm->unsubscribeNode(key);
        return QJsonObject{ { QStringLiteral("ok"), true }, { QStringLiteral("node_key"), key }, { QStringLiteral("mode"), QStringLiteral("off") } };
    }
    const bool indicate = (mode == QStringLiteral("indicate"));
    m_deps.bleVm->subscribeNode(key, indicate);
    return QJsonObject{
        { QStringLiteral("ok"), true },
        { QStringLiteral("node_key"), key },
        { QStringLiteral("mode"), indicate ? QStringLiteral("indicate") : QStringLiteral("notify") }
    };
#else
    Q_UNUSED(args)
    if (isError) *isError = true;
    return QJsonObject{ { QStringLiteral("error"), QStringLiteral("BLE subsystem unavailable") } };
#endif
}

QJsonObject McpServer::toolBleGetLinkInfo() const
{
#ifndef EMBSTATION_MCP_CORE_ONLY
    if (!m_deps.bleVm)
        return QJsonObject{ { QStringLiteral("available"), false } };
    QJsonArray bondedArr;
    for (const QVariant &v : m_deps.bleVm->bondedDevices())
        bondedArr.append(QJsonObject::fromVariantMap(v.toMap()));
    return QJsonObject{
        { QStringLiteral("connectState"), m_deps.bleVm->connectState() },
        { QStringLiteral("activeAddress"), m_deps.bleVm->activeAddress() },
        { QStringLiteral("activeDeviceName"), m_deps.bleVm->activeDeviceName() },
        { QStringLiteral("mtu"), m_deps.bleVm->mtu() },
        { QStringLiteral("hasLinkParams"), m_deps.bleVm->hasLinkParams() },
        { QStringLiteral("connIntervalMs"), m_deps.bleVm->connIntervalMs() },
        { QStringLiteral("connLatency"), m_deps.bleVm->connLatency() },
        { QStringLiteral("supervisionTimeoutMs"), m_deps.bleVm->supervisionTimeoutMs() },
        { QStringLiteral("txPhy"), m_deps.bleVm->txPhy() },
        { QStringLiteral("rxPhy"), m_deps.bleVm->rxPhy() },
        { QStringLiteral("activeBonded"), m_deps.bleVm->activeBonded() },
        { QStringLiteral("bondProtection"), m_deps.bleVm->activeBondProtection() },
        { QStringLiteral("lescUsed"), m_deps.bleVm->wasSecureConnectionUsed() },
        { QStringLiteral("bondedDevices"), bondedArr }
    };
#else
    return QJsonObject{ { QStringLiteral("available"), false }, { QStringLiteral("bondedDevices"), QJsonArray{} } };
#endif
}

QJsonObject McpServer::toolBleBond(const QJsonObject &args, bool *isError)
{
#ifndef EMBSTATION_MCP_CORE_ONLY
    if (!m_deps.bleVm) {
        if (isError) *isError = true;
        return QJsonObject{ { QStringLiteral("error"), QStringLiteral("BLE subsystem unavailable") } };
    }
    const QString addr = args.value(QStringLiteral("address")).toString().trimmed();
    const QString action = args.value(QStringLiteral("action")).toString(QStringLiteral("bond")).trimmed().toLower();
    const QString level = args.value(QStringLiteral("level")).toString(QStringLiteral("Default")).trimmed();
    if (action == QStringLiteral("unbond") || action == QStringLiteral("unpair") || action == QStringLiteral("delete")) {
        m_deps.bleVm->unpairDevice(addr);
        return QJsonObject{ { QStringLiteral("ok"), true }, { QStringLiteral("action"), QStringLiteral("unbond") }, { QStringLiteral("address"), addr } };
    }
    m_deps.bleVm->pairDevice(addr, level, true);
    return QJsonObject{ { QStringLiteral("ok"), true }, { QStringLiteral("action"), QStringLiteral("bond") }, { QStringLiteral("address"), addr }, { QStringLiteral("level"), level } };
#else
    Q_UNUSED(args)
    if (isError) *isError = true;
    return QJsonObject{ { QStringLiteral("error"), QStringLiteral("BLE subsystem unavailable") } };
#endif
}

QJsonObject McpServer::toolBleRefreshGatt()
{
#ifndef EMBSTATION_MCP_CORE_ONLY
    if (m_deps.bleVm) {
        m_deps.bleVm->refreshGattCache();
        return QJsonObject{ { QStringLiteral("ok"), true } };
    }
#endif
    return QJsonObject{ { QStringLiteral("ok"), false } };
}

QJsonObject McpServer::toolSshStatus() const
{
#ifndef EMBSTATION_MCP_CORE_ONLY
    if (!m_deps.sshVm)
        return QJsonObject{ { QStringLiteral("available"), false } };
    QJsonArray savedArr;
    for (const QVariant &v : m_deps.sshVm->savedSessions()) {
        QVariantMap m = v.toMap();
        m.remove(QStringLiteral("protectedPassword"));
        savedArr.append(QJsonObject::fromVariantMap(m));
    }
    return QJsonObject{
        { QStringLiteral("available"), m_deps.sshVm->sshAvailable() },
        { QStringLiteral("connected"), m_deps.sshVm->connected() },
        { QStringLiteral("state"), m_deps.sshVm->connectionState() },
        { QStringLiteral("host"), m_deps.sshVm->activeHostLabel() },
        { QStringLiteral("sftpConnected"), m_deps.sshVm->sftpConnected() },
        { QStringLiteral("sftpCurrentPath"), m_deps.sshVm->sftpCurrentPath() },
        { QStringLiteral("rxBytes"), static_cast<qint64>(m_deps.sshVm->rxBytes()) },
        { QStringLiteral("txBytes"), static_cast<qint64>(m_deps.sshVm->txBytes()) },
        { QStringLiteral("savedHostsCount"), savedArr.size() }
    };
#else
    return QJsonObject{ { QStringLiteral("available"), false }, { QStringLiteral("connected"), false } };
#endif
}

QJsonObject McpServer::toolSshReadLogs(const QJsonObject &args) const
{
#ifndef EMBSTATION_MCP_CORE_ONLY
    if (!m_deps.sshVm || !m_deps.sshVm->logModel())
        return QJsonObject{ { QStringLiteral("entries"), QJsonArray{} } };
    auto *model = m_deps.sshVm->logModel();
    const int limit = qBound(1, args.value(QStringLiteral("limit")).toInt(50), 200);
    const int total = model->rowCount();
    QJsonArray rows;
    for (int i = qMax(0, total - limit); i < total; ++i) {
        const QModelIndex idx = model->index(i, 0);
        rows.append(QJsonObject{
            { QStringLiteral("timestamp"), model->data(idx, SerialLogModel::TimestampRole).toString() },
            { QStringLiteral("tag"), model->data(idx, SerialLogModel::TagRole).toString() },
            { QStringLiteral("text"), model->data(idx, SerialLogModel::AsciiTextRole).toString() }
        });
    }
    return QJsonObject{
        { QStringLiteral("totalRows"), total },
        { QStringLiteral("returned"), rows.size() },
        { QStringLiteral("entries"), rows }
    };
#else
    Q_UNUSED(args)
    return QJsonObject{ { QStringLiteral("entries"), QJsonArray{} } };
#endif
}

QJsonObject McpServer::toolSshSendCommand(const QJsonObject &args, bool *isError)
{
#ifndef EMBSTATION_MCP_CORE_ONLY
    if (!m_deps.sshVm || !m_deps.sshVm->connected()) {
        if (isError) *isError = true;
        return QJsonObject{ { QStringLiteral("error"), QStringLiteral("SSH session is not connected") } };
    }
    QString cmd = args.value(QStringLiteral("command")).toString();
    const bool appendNl = args.value(QStringLiteral("append_newline")).toBool(true);
    if (cmd.isEmpty()) {
        if (isError) *isError = true;
        return QJsonObject{ { QStringLiteral("error"), QStringLiteral("command is required") } };
    }
    if (appendNl && !cmd.endsWith(QLatin1Char('\n')) && !cmd.endsWith(QLatin1Char('\r')))
        cmd += QLatin1Char('\n');
    const bool ok = m_deps.sshVm->sendRawTerminalInput(cmd);
    if (!ok && isError)
        *isError = true;
    return QJsonObject{ { QStringLiteral("ok"), ok } };
#else
    Q_UNUSED(args)
    if (isError) *isError = true;
    return QJsonObject{ { QStringLiteral("error"), QStringLiteral("SSH subsystem unavailable") } };
#endif
}

QJsonObject McpServer::toolSftpListDir(const QJsonObject &args, bool *isError)
{
#ifndef EMBSTATION_MCP_CORE_ONLY
    if (!m_deps.sshVm || !m_deps.sshVm->sftpConnected()) {
        if (isError) *isError = true;
        return QJsonObject{ { QStringLiteral("error"), QStringLiteral("SFTP browser is not connected") } };
    }
    const QString reqPath = args.value(QStringLiteral("path")).toString().trimmed();
    if (!reqPath.isEmpty() && reqPath != m_deps.sshVm->sftpCurrentPath())
        m_deps.sshVm->sftpNavigate(reqPath);
    QJsonArray entries;
    for (const QVariant &v : m_deps.sshVm->sftpEntries())
        entries.append(QJsonObject::fromVariantMap(v.toMap()));
    return QJsonObject{
        { QStringLiteral("currentPath"), m_deps.sshVm->sftpCurrentPath() },
        { QStringLiteral("busy"), m_deps.sshVm->sftpBusy() },
        { QStringLiteral("entries"), entries }
    };
#else
    Q_UNUSED(args)
    if (isError) *isError = true;
    return QJsonObject{ { QStringLiteral("error"), QStringLiteral("SFTP subsystem unavailable") } };
#endif
}

QJsonObject McpServer::toolScopeGetChannels() const
{
    QJsonArray groups;
    QJsonArray chs;
    bool conn = false;
    QString src;
#ifndef EMBSTATION_MCP_CORE_ONLY
    if (m_deps.scopeVm) {
        conn = m_deps.scopeVm->connected();
        src = m_deps.scopeVm->sourceType();
        for (const QVariant &v : m_deps.scopeVm->groupsList())
            groups.append(QJsonObject::fromVariantMap(v.toMap()));
        for (const QVariant &v : m_deps.scopeVm->channelsList())
            chs.append(QJsonObject::fromVariantMap(v.toMap()));
    } else
#endif
    if (m_deps.scopeStore) {
        for (const ScopeGroup &g : m_deps.scopeStore->groups()) {
            groups.append(QJsonObject{ { QStringLiteral("id"), g.id }, { QStringLiteral("name"), g.name } });
        }
        for (const ScopeChannel &c : m_deps.scopeStore->channels()) {
            chs.append(QJsonObject{
                { QStringLiteral("index"), c.index },
                { QStringLiteral("name"), c.name },
                { QStringLiteral("unit"), c.unit },
                { QStringLiteral("groupId"), c.groupId },
                { QStringLiteral("latest"), c.latestValue }
            });
        }
    }

    return QJsonObject{
        { QStringLiteral("connected"), conn },
        { QStringLiteral("sourceType"), src },
        { QStringLiteral("groups"), groups },
        { QStringLiteral("channels"), chs }
    };
}

QJsonObject McpServer::toolScopeGetStats(const QJsonObject &args) const
{
    const ScopeDataStore *store = m_deps.scopeStore;
#ifndef EMBSTATION_MCP_CORE_ONLY
    if (!store && m_deps.scopeVm)
        store = m_deps.scopeVm->dataStore();
#endif
    if (!store)
        return QJsonObject{ { QStringLiteral("channels"), QJsonArray{} } };

    const double windowSec = qBound(0.05, args.value(QStringLiteral("window_sec")).toDouble(5.0), 3600.0);
    const double latestT = store->latestTimeSec();
    const double startT = latestT - windowSec;

    QJsonArray chStats;
    const auto &channels = store->channels();
    for (int c = 0; c < channels.size(); ++c) {
        const ScopeChannel &ch = channels.at(c);
        const int n = store->streamSampleCount(ch.streamId);
        int i0 = 0;
        if (n > 0)
            i0 = qMax(0, store->streamFindIndexForTimestamp(ch.streamId, startT));

        int cnt = 0;
        double minV = 0.0, maxV = 0.0, sum = 0.0, sumSq = 0.0;
        for (int i = i0; i < n; ++i) {
            const double v = store->channelValueAt(c, i);
            if (!std::isfinite(v))
                continue;
            if (cnt == 0) {
                minV = maxV = v;
            } else {
                minV = qMin(minV, v);
                maxV = qMax(maxV, v);
            }
            sum += v;
            sumSq += v * v;
            ++cnt;
        }

        QJsonObject s;
        s.insert(QStringLiteral("index"), ch.index);
        s.insert(QStringLiteral("name"), ch.name);
        s.insert(QStringLiteral("unit"), ch.unit);
        s.insert(QStringLiteral("kind"), ch.kind == ScopeChannelKind::Logic ? QStringLiteral("logic")
                                       : (ch.kind == ScopeChannelKind::State ? QStringLiteral("state")
                                                                             : QStringLiteral("analog")));
        s.insert(QStringLiteral("latestText"), store->channelLatestFormatted(c));
        s.insert(QStringLiteral("latest"), ch.latestValue);
        s.insert(QStringLiteral("windowSamples"), cnt);
        if (cnt > 0) {
            s.insert(QStringLiteral("min"), minV);
            s.insert(QStringLiteral("max"), maxV);
            s.insert(QStringLiteral("span"), maxV - minV);
            s.insert(QStringLiteral("mean"), sum / cnt);
            s.insert(QStringLiteral("rms"), std::sqrt(sumSq / cnt));
        }
        chStats.append(s);
    }

    return QJsonObject{
        { QStringLiteral("latestTimeSec"), latestT },
        { QStringLiteral("windowSec"), windowSec },
        { QStringLiteral("totalSamples"), store->totalSampleCount() },
        { QStringLiteral("markerCount"), store->markerCount() },
        { QStringLiteral("channels"), chStats }
    };
}

QJsonObject McpServer::toolScopePushMarker(const QJsonObject &args, bool *isError)
{
    ScopeDataStore *store = m_deps.scopeStore;
#ifndef EMBSTATION_MCP_CORE_ONLY
    if (!store && m_deps.scopeVm)
        store = m_deps.scopeVm->dataStore();
#endif
    const QString label = args.value(QStringLiteral("label")).toString().trimmed();
    if (!store || label.isEmpty()) {
        if (isError) *isError = true;
        return QJsonObject{ { QStringLiteral("error"), QStringLiteral("label is required") } };
    }
    const QString lvlStr = args.value(QStringLiteral("level")).toString(QStringLiteral("info")).toLower();
    uint8_t lvl = 0;
    if (lvlStr == QStringLiteral("warn") || lvlStr == QStringLiteral("warning")) lvl = 1;
    else if (lvlStr == QStringLiteral("fault") || lvlStr == QStringLiteral("error")) lvl = 2;

    ScopeEventMarker m;
    m.timestampSec = store->hasAnySamples() ? store->latestTimeSec() : 0.0;
    m.level = lvl;
    m.label = QStringLiteral("[AI] ") + label;
    store->pushMarker(m);

    return QJsonObject{
        { QStringLiteral("ok"), true },
        { QStringLiteral("timestampSec"), m.timestampSec },
        { QStringLiteral("label"), m.label }
    };
}

QJsonObject McpServer::toolScopeAutoGroup()
{
    int grpCount = 0;
#ifndef EMBSTATION_MCP_CORE_ONLY
    if (m_deps.scopeVm) {
        m_deps.scopeVm->autoGroupByValueRange();
        grpCount = m_deps.scopeVm->groupsList().size();
    } else
#endif
    if (m_deps.scopeStore) {
        m_deps.scopeStore->autoGroupByValueRange();
        grpCount = m_deps.scopeStore->groups().size();
    }
    return QJsonObject{ { QStringLiteral("ok"), true }, { QStringLiteral("groups"), grpCount } };
}

QJsonObject McpServer::toolScopeSendCommand(const QJsonObject &args, bool *isError)
{
#ifndef EMBSTATION_MCP_CORE_ONLY
    const QString data = args.value(QStringLiteral("data")).toString();
    const bool asHex = args.value(QStringLiteral("as_hex")).toBool(false);
    if (!m_deps.scopeVm || data.isEmpty()) {
        if (isError) *isError = true;
        return QJsonObject{ { QStringLiteral("error"), QStringLiteral("data is required") } };
    }
    const bool ok = m_deps.scopeVm->sendRawCommand(data, asHex);
    if (!ok) {
        if (isError) *isError = true;
        return QJsonObject{
            { QStringLiteral("ok"), false },
            { QStringLiteral("error"), m_deps.scopeVm->statusMessage().isEmpty()
                                           ? QStringLiteral("Failed to send command")
                                           : m_deps.scopeVm->statusMessage() }
        };
    }
    return QJsonObject{ { QStringLiteral("ok"), true } };
#else
    Q_UNUSED(args)
    if (isError) *isError = true;
    return QJsonObject{ { QStringLiteral("error"), QStringLiteral("Scope command subsystem unavailable") } };
#endif
}

QJsonObject McpServer::toolScopeControl(const QJsonObject &args, bool *isError)
{
#ifndef EMBSTATION_MCP_CORE_ONLY
    if (!m_deps.scopeVm) {
        if (isError) *isError = true;
        return QJsonObject{ { QStringLiteral("error"), QStringLiteral("Wave Scope subsystem unavailable") } };
    }
    const QString srcType = args.value(QStringLiteral("source_type")).toString().trimmed();
    if (!srcType.isEmpty())
        m_deps.scopeVm->setSourceType(srcType);

    const QString action = args.value(QStringLiteral("action")).toString().trimmed().toLower();
    if (action == QStringLiteral("start") || action == QStringLiteral("connect")) {
        m_deps.scopeVm->connectSource();
    } else if (action == QStringLiteral("stop") || action == QStringLiteral("disconnect")) {
        m_deps.scopeVm->disconnectSource();
    } else if (action == QStringLiteral("pause")) {
        m_deps.scopeVm->setPaused(true);
    } else if (action == QStringLiteral("resume")) {
        m_deps.scopeVm->setPaused(false);
    } else if (action == QStringLiteral("clear")) {
        m_deps.scopeVm->clearWaveforms();
    } else {
        if (isError) *isError = true;
        return QJsonObject{ { QStringLiteral("error"), QStringLiteral("Unsupported action: %1 (use start/stop/pause/resume/clear)").arg(action) } };
    }
    return QJsonObject{
        { QStringLiteral("ok"), true },
        { QStringLiteral("action"), action },
        { QStringLiteral("sourceType"), m_deps.scopeVm->sourceType() },
        { QStringLiteral("connected"), m_deps.scopeVm->connected() },
        { QStringLiteral("paused"), m_deps.scopeVm->paused() }
    };
#else
    Q_UNUSED(args)
    if (isError) *isError = true;
    return QJsonObject{ { QStringLiteral("error"), QStringLiteral("Wave Scope subsystem unavailable") } };
#endif
}

QJsonObject McpServer::toolScopeGetFft(const QJsonObject &args, bool *isError) const
{
    const ScopeDataStore *store = m_deps.scopeStore;
#ifndef EMBSTATION_MCP_CORE_ONLY
    if (!store && m_deps.scopeVm)
        store = m_deps.scopeVm->dataStore();
#endif
    if (!store || store->channels().isEmpty()) {
        if (isError) *isError = true;
        return QJsonObject{ { QStringLiteral("error"), QStringLiteral("No Wave Scope channels available") } };
    }

    int chIdx = args.value(QStringLiteral("channel_index")).toInt(0);
    const QString chName = args.value(QStringLiteral("channel_name")).toString().trimmed();
    if (!chName.isEmpty()) {
        const auto &chs = store->channels();
        for (int i = 0; i < chs.size(); ++i) {
            if (chs.at(i).name.compare(chName, Qt::CaseInsensitive) == 0) {
                chIdx = i;
                break;
            }
        }
    }
    const bool visibleOnly = args.value(QStringLiteral("visible_only")).toBool(false);
    const bool hann = args.value(QStringLiteral("hann_window")).toBool(true);
    const bool removeDc = args.value(QStringLiteral("remove_dc")).toBool(true);

    QVariantMap res = ScopeFft::compute(*store, chIdx, visibleOnly, hann, removeDc);
    if (!res.value(QStringLiteral("ok")).toBool()) {
        if (isError) *isError = true;
        return QJsonObject::fromVariantMap(res);
    }
    // Keep MCP payload compact: omit dense per-bin arrays and return concise summary + top peaks
    res.remove(QStringLiteral("freqs"));
    res.remove(QStringLiteral("amps"));
    res.remove(QStringLiteral("magsDb"));
    res.remove(QStringLiteral("magsLin"));
    return QJsonObject::fromVariantMap(res);
}

QJsonObject McpServer::toolScopeSaveCapture(const QJsonObject &args, bool *isError) const
{
    const ScopeDataStore *store = m_deps.scopeStore;
#ifndef EMBSTATION_MCP_CORE_ONLY
    if (!store && m_deps.scopeVm)
        store = m_deps.scopeVm->dataStore();
#endif
    const QString outPath = args.value(QStringLiteral("path")).toString().trimmed();
    if (!store || store->totalSampleCount() == 0) {
        if (isError) *isError = true;
        return QJsonObject{ { QStringLiteral("error"), QStringLiteral("No captured waveform samples to save") } };
    }
    if (outPath.isEmpty()) {
        if (isError) *isError = true;
        return QJsonObject{ { QStringLiteral("error"), QStringLiteral("path is required") } };
    }

    const bool asCsv = outPath.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive);
    const QByteArray payload = asCsv ? store->buildCsvExport() : store->buildCaptureArchive();
    QDir().mkpath(QFileInfo(outPath).absolutePath());
    QFile f(outPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (isError) *isError = true;
        return QJsonObject{ { QStringLiteral("error"), f.errorString() } };
    }
    f.write(payload);
    f.close();
    return QJsonObject{
        { QStringLiteral("ok"), true },
        { QStringLiteral("path"), QDir::toNativeSeparators(outPath) },
        { QStringLiteral("format"), asCsv ? QStringLiteral("CSV") : QStringLiteral("EMBCAP") },
        { QStringLiteral("bytes"), payload.size() },
        { QStringLiteral("samples"), store->totalSampleCount() }
    };
}

QJsonObject McpServer::toolDiffCompareFiles(const QJsonObject &args, bool *isError) const
{
    const QString fileA = args.value(QStringLiteral("file_a")).toString().trimmed();
    const QString fileB = args.value(QStringLiteral("file_b")).toString().trimmed();
    const QString baseAStr = args.value(QStringLiteral("base_a")).toString(QStringLiteral("0x00000000"));
    const QString baseBStr = args.value(QStringLiteral("base_b")).toString(QStringLiteral("0x00000000"));
    const int width = args.value(QStringLiteral("width")).toInt(1);
    const bool le = args.value(QStringLiteral("endian")).toString(QStringLiteral("le")).toLower() != QStringLiteral("be");
    const int maxDiffs = qBound(1, args.value(QStringLiteral("max_diffs")).toInt(25), 200);

    quint32 baseA = 0, baseB = 0;
    if (!FirmwareImage::parseHexAddress(baseAStr, &baseA) || !FirmwareImage::parseHexAddress(baseBStr, &baseB)) {
        if (isError) *isError = true;
        return QJsonObject{ { QStringLiteral("error"), QStringLiteral("Invalid hex base address") } };
    }

    FirmwareImage imgA, imgB;
    const auto rA = imgA.loadFromFile(fileA, FirmwareImage::Format::Auto, baseA);
    if (!rA.ok) {
        if (isError) *isError = true;
        return QJsonObject{ { QStringLiteral("error"), QStringLiteral("File A: %1").arg(rA.error) } };
    }
    const auto rB = imgB.loadFromFile(fileB, FirmwareImage::Format::Auto, baseB);
    if (!rB.ok) {
        if (isError) *isError = true;
        return QJsonObject{ { QStringLiteral("error"), QStringLiteral("File B: %1").arg(rB.error) } };
    }

    FirmwareDiffModel model;
    model.setGroupSize(width);
    model.setLittleEndian(le);
    model.setDiffOnly(true);
    const FirmwareDiffStats st = model.computeDiff(imgA, imgB);

    QJsonArray diffRows;
    const int n = qMin(maxDiffs, model.rowCount());
    for (int i = 0; i < n; ++i)
        diffRows.append(QJsonObject::fromVariantMap(model.rowDetail(i)));

    return QJsonObject{
        { QStringLiteral("fileAFormat"), imgA.formatName() },
        { QStringLiteral("fileBFormat"), imgB.formatName() },
        { QStringLiteral("comparedBytes"), static_cast<qint64>(st.comparedBytes) },
        { QStringLiteral("sameBytes"), static_cast<qint64>(st.sameBytes) },
        { QStringLiteral("modifiedBytes"), static_cast<qint64>(st.modifiedBytes) },
        { QStringLiteral("leftOnlyBytes"), static_cast<qint64>(st.leftOnlyBytes) },
        { QStringLiteral("rightOnlyBytes"), static_cast<qint64>(st.rightOnlyBytes) },
        { QStringLiteral("diffBlocks"), st.diffBlocks },
        { QStringLiteral("identicalPercent"), st.identicalPercent },
        { QStringLiteral("width"), model.groupSize() },
        { QStringLiteral("endian"), le ? QStringLiteral("LE") : QStringLiteral("BE") },
        { QStringLiteral("diffs"), diffRows }
    };
}

QJsonObject McpServer::toolProtocolCrc(const QJsonObject &args, bool *isError) const
{
    const QString dataStr = args.value(QStringLiteral("data")).toString();
    const bool asHex = args.value(QStringLiteral("as_hex")).toBool(true);
    QByteArray bytes;
    if (asHex) {
        bool ok = false;
        bytes = ProtocolUtils::parseHexPayload(dataStr, &ok);
        if (!ok) {
            if (isError) *isError = true;
            return QJsonObject{ { QStringLiteral("error"), QStringLiteral("Invalid HEX string") } };
        }
    } else {
        bytes = dataStr.toUtf8();
    }

    return QJsonObject{
        { QStringLiteral("byteLength"), bytes.size() },
        { QStringLiteral("hex"), ProtocolUtils::formatHex(bytes) },
        { QStringLiteral("crc16Modbus"), hexUpper(ProtocolUtils::crc16Modbus(bytes), 4) },
        { QStringLiteral("crc16Ccitt"), hexUpper(ProtocolUtils::crc16Ccitt(bytes), 4) },
        { QStringLiteral("crc32Ieee"), hexUpper(ProtocolUtils::crc32Ieee(bytes), 8) },
        { QStringLiteral("sum8"), hexUpper(ProtocolUtils::checksumSum8(bytes), 2) },
        { QStringLiteral("xor8"), hexUpper(ProtocolUtils::checksumXor8(bytes), 2) }
    };
}

QJsonObject McpServer::toolCryptoHash(const QJsonObject &args, bool *isError) const
{
    const QString dataStr = args.value(QStringLiteral("data")).toString();
    const bool asHex = args.value(QStringLiteral("as_hex")).toBool(false);
    QByteArray bytes;
    if (asHex) {
        bool ok = false;
        bytes = ProtocolUtils::parseHexPayload(dataStr, &ok);
        if (!ok) {
            if (isError) *isError = true;
            return QJsonObject{ { QStringLiteral("error"), QStringLiteral("Invalid HEX string") } };
        }
    } else {
        bytes = dataStr.toUtf8();
    }
    return QJsonObject::fromVariantMap(CryptoEngine::computeAllHashes(bytes));
}

int McpServer::runStdioBridge()
{
    std::ios::sync_with_stdio(false);
    std::string line;
    while (std::getline(std::cin, line)) {
        const QByteArray payload = QByteArray::fromStdString(line).trimmed();
        if (payload.isEmpty())
            continue;

        // Read discovery file freshly each request so token/port restarts are picked up automatically
        QFile f(discoveryFilePath());
        QJsonObject disc;
        if (f.open(QIODevice::ReadOnly)) {
            disc = QJsonDocument::fromJson(f.readAll()).object();
            f.close();
        }

        const int port = disc.value(QStringLiteral("port")).toInt(0);
        const QString token = disc.value(QStringLiteral("token")).toString();

        auto writeOut = [](const QByteArray &jsonLine) {
            std::cout << jsonLine.constData() << "\n" << std::flush;
        };

        const QJsonObject reqObj = QJsonDocument::fromJson(payload).object();
        const bool isNotif = !reqObj.contains(QStringLiteral("id"))
                             || reqObj.value(QStringLiteral("method")).toString().startsWith(QStringLiteral("notifications/"));

        if (port <= 0 || token.isEmpty()) {
            if (!isNotif) {
                writeOut(QJsonDocument(jsonError(
                    reqObj.value(QStringLiteral("id")), -32000,
                    QStringLiteral("EmbStation AI MCP server is not running. Launch EmbStation.exe and turn ON 'AI MCP' in the top bar.")))
                             .toJson(QJsonDocument::Compact));
            }
            continue;
        }

        QTcpSocket sock;
        sock.connectToHost(QHostAddress::LocalHost, static_cast<quint16>(port));
        if (!sock.waitForConnected(2000)) {
            if (!isNotif) {
                writeOut(QJsonDocument(jsonError(
                    reqObj.value(QStringLiteral("id")), -32000,
                    QStringLiteral("Cannot connect to EmbStation MCP at 127.0.0.1:%1. Ensure EmbStation is running with AI MCP enabled.").arg(port)))
                             .toJson(QJsonDocument::Compact));
            }
            continue;
        }

        QByteArray req;
        req.append("POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\nAuthorization: Bearer ");
        req.append(token.toUtf8());
        req.append("\r\nContent-Length: ");
        req.append(QByteArray::number(payload.size()));
        req.append("\r\nConnection: close\r\n\r\n");
        req.append(payload);

        sock.write(req);
        sock.waitForBytesWritten(2000);

        QByteArray rawResp;
        while (sock.waitForReadyRead(10000))
            rawResp.append(sock.readAll());
        rawResp.append(sock.readAll());

        if (isNotif)
            continue;

        const int sep = rawResp.indexOf("\r\n\r\n");
        const QByteArray respBody = (sep >= 0) ? rawResp.mid(sep + 4).trimmed() : QByteArray();
        if (!respBody.isEmpty()) {
            writeOut(respBody);
        } else {
            writeOut(QJsonDocument(jsonError(reqObj.value(QStringLiteral("id")), -32002,
                                             QStringLiteral("Empty response from EmbStation MCP server")))
                         .toJson(QJsonDocument::Compact));
        }
    }
    return 0;
}
