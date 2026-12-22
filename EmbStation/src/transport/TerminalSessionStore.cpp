#include "TerminalSessionStore.h"
#include "SshTransport.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <algorithm>

namespace {
QString normalizeType(const QString &raw)
{
    if (raw.compare(QStringLiteral("J-Link RTT"), Qt::CaseInsensitive) == 0
        || raw.compare(QStringLiteral("RTT"), Qt::CaseInsensitive) == 0) {
        return QStringLiteral("J-Link RTT");
    }
    if (raw.compare(QStringLiteral("SSH"), Qt::CaseInsensitive) == 0)
        return QStringLiteral("SSH");
    return QStringLiteral("Serial");
}

QString parityShort(int idx)
{
    switch (idx) {
    case 1: return QStringLiteral("E");
    case 2: return QStringLiteral("O");
    case 3: return QStringLiteral("S");
    case 4: return QStringLiteral("M");
    default: return QStringLiteral("N");
    }
}

QSettings openStoreSettings()
{
    const QString org = QCoreApplication::organizationName().isEmpty()
                            ? QStringLiteral("EmbStation")
                            : QCoreApplication::organizationName();
    const QString app = QCoreApplication::applicationName().isEmpty()
                            ? QStringLiteral("EmbStation")
                            : QCoreApplication::applicationName();
    return QSettings(org, app);
}
} // namespace

TerminalSessionStore::TerminalSessionStore(const QString &settingsGroup)
    : m_settingsGroup(settingsGroup.trimmed().isEmpty() ? QStringLiteral("TerminalSessions") : settingsGroup.trimmed())
{
}

QString TerminalSessionStore::makeSessionId(const QString &type, const QVariantMap &config)
{
    const QString t = normalizeType(type);
    if (t == QStringLiteral("SSH")) {
        const QString host = config.value(QStringLiteral("host")).toString().trimmed().toLower();
        const int port = qBound(1, config.value(QStringLiteral("port"), 22).toInt(), 65535);
        const QString user = config.value(QStringLiteral("username")).toString().trimmed();
        return QStringLiteral("ssh:%1@%2:%3").arg(user, host).arg(port);
    }
    if (t == QStringLiteral("J-Link RTT")) {
        const QString dev = config.value(QStringLiteral("device")).toString().trimmed().toUpper();
        const QString iface = config.value(QStringLiteral("iface"), QStringLiteral("SWD")).toString().trimmed().toUpper();
        const int spd = config.value(QStringLiteral("speedKhz"), 4000).toInt();
        const int up = config.value(QStringLiteral("upChannel"), 0).toInt();
        const int dn = config.value(QStringLiteral("downChannel"), 0).toInt();
        const QString addr = config.value(QStringLiteral("rttAddress")).toString().trimmed().toUpper();
        return QStringLiteral("rtt:%1:%2:%3:U%4D%5:%6")
            .arg(dev, iface)
            .arg(spd)
            .arg(up)
            .arg(dn)
            .arg(addr.isEmpty() ? QStringLiteral("AUTO") : addr);
    }
    const QString portName = config.value(QStringLiteral("portName")).toString().trimmed().toUpper();
    return QStringLiteral("serial:%1").arg(portName);
}

QString TerminalSessionStore::makeDefaultName(const QString &type, const QVariantMap &config)
{
    const QString t = normalizeType(type);
    if (t == QStringLiteral("SSH")) {
        const QString host = config.value(QStringLiteral("host")).toString().trimmed();
        const QString user = config.value(QStringLiteral("username")).toString().trimmed();
        return user.isEmpty() ? host : (user + QLatin1Char('@') + host);
    }
    if (t == QStringLiteral("J-Link RTT"))
        return config.value(QStringLiteral("device")).toString().trimmed();
    return config.value(QStringLiteral("portName")).toString().trimmed();
}

QString TerminalSessionStore::makeSubtitle(const QString &type, const QVariantMap &config, bool hasSavedPassword)
{
    const QString t = normalizeType(type);
    if (t == QStringLiteral("SSH")) {
        const QString host = config.value(QStringLiteral("host")).toString().trimmed();
        const int port = qBound(1, config.value(QStringLiteral("port"), 22).toInt(), 65535);
        const QString user = config.value(QStringLiteral("username")).toString().trimmed();
        const QString keyPath = config.value(QStringLiteral("keyPath")).toString().trimmed();
        QString endpoint = user.isEmpty() ? QStringLiteral("%1:%2").arg(host).arg(port)
                                          : QStringLiteral("%1@%2:%3").arg(user, host).arg(port);
        QStringList tags;
        if (!keyPath.isEmpty())
            tags << QStringLiteral("Key: %1").arg(QFileInfo(keyPath).fileName());
        if (hasSavedPassword)
            tags << QStringLiteral("Pwd");
        return tags.isEmpty() ? endpoint : (endpoint + QStringLiteral(" · ") + tags.join(QStringLiteral(" · ")));
    }
    if (t == QStringLiteral("J-Link RTT")) {
        const QString iface = config.value(QStringLiteral("iface"), QStringLiteral("SWD")).toString().trimmed();
        const int spd = config.value(QStringLiteral("speedKhz"), 4000).toInt();
        const int up = config.value(QStringLiteral("upChannel"), 0).toInt();
        const int dn = config.value(QStringLiteral("downChannel"), 0).toInt();
        const QString addr = config.value(QStringLiteral("rttAddress")).toString().trimmed();
        QString s = QStringLiteral("%1 %2kHz · U%3/D%4").arg(iface).arg(spd).arg(up).arg(dn);
        if (!addr.isEmpty())
            s += QStringLiteral(" · ") + addr;
        return s;
    }
    const int baud = config.value(QStringLiteral("baudRate"), 115200).toInt();
    const int db = config.value(QStringLiteral("dataBits"), 8).toInt();
    const int sb = config.value(QStringLiteral("stopBits"), 1).toInt();
    const int par = config.value(QStringLiteral("parity"), 0).toInt();
    const QString desc = config.value(QStringLiteral("description")).toString().trimmed();
    QString base = QStringLiteral("%1 bps · %2%3%4").arg(baud).arg(db).arg(parityShort(par)).arg(sb);
    if (!desc.isEmpty())
        base += QStringLiteral(" · ") + desc;
    return base;
}

void TerminalSessionStore::load()
{
    m_entries.clear();
    QSettings s = openStoreSettings();
    s.beginGroup(m_settingsGroup);
    const QByteArray raw = s.value(QStringLiteral("savedSessionsJson")).toString().toUtf8();
    s.endGroup();

    if (raw.isEmpty())
        return;

    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &err);
    if (err.error != QJsonParseError::NoError || !doc.isArray())
        return;

    const QJsonArray arr = doc.array();
    for (const QJsonValue &v : arr) {
        if (!v.isObject())
            continue;
        const QJsonObject obj = v.toObject();
        Entry e;
        e.type = normalizeType(obj.value(QStringLiteral("type")).toString());
        e.config = obj.value(QStringLiteral("config")).toObject().toVariantMap();
        e.id = obj.value(QStringLiteral("id")).toString().trimmed();
        if (e.id.isEmpty()
            || (e.type == QStringLiteral("J-Link RTT") && e.id.count(QLatin1Char(':')) < 5)) {
            e.id = makeSessionId(e.type, e.config);
        }
        e.name = obj.value(QStringLiteral("name")).toString().trimmed();
        if (e.name.isEmpty())
            e.name = makeDefaultName(e.type, e.config);
        e.note = obj.value(QStringLiteral("note")).toString().trimmed();
        e.customName = obj.value(QStringLiteral("customName")).toBool(false);
        e.pinned = obj.value(QStringLiteral("pinned")).toBool(false);
        e.lastUsedMs = static_cast<qint64>(obj.value(QStringLiteral("lastUsedMs")).toDouble(0));
        e.protectedPassword = obj.value(QStringLiteral("protectedPassword")).toString();
        if (!e.id.isEmpty())
            m_entries.push_back(std::move(e));
    }

    sortAndTrim();
}

void TerminalSessionStore::save() const
{
    QJsonArray arr;
    for (const Entry &e : m_entries) {
        QJsonObject obj;
        obj.insert(QStringLiteral("id"), e.id);
        obj.insert(QStringLiteral("type"), e.type);
        obj.insert(QStringLiteral("name"), e.name);
        if (!e.note.isEmpty())
            obj.insert(QStringLiteral("note"), e.note);
        obj.insert(QStringLiteral("customName"), e.customName);
        obj.insert(QStringLiteral("pinned"), e.pinned);
        obj.insert(QStringLiteral("lastUsedMs"), static_cast<double>(e.lastUsedMs));
        obj.insert(QStringLiteral("config"), QJsonObject::fromVariantMap(e.config));
        if (!e.protectedPassword.isEmpty())
            obj.insert(QStringLiteral("protectedPassword"), e.protectedPassword);
        arr.push_back(obj);
    }

    QSettings s = openStoreSettings();
    s.beginGroup(m_settingsGroup);
    s.setValue(QStringLiteral("savedSessionsJson"),
               QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact)));
    s.endGroup();
    s.sync();
}

void TerminalSessionStore::clear()
{
    m_entries.clear();
    QSettings s = openStoreSettings();
    s.beginGroup(m_settingsGroup);
    s.remove(QStringLiteral("savedSessionsJson"));
    s.endGroup();
    s.sync();
}

QVariantList TerminalSessionStore::sessions() const
{
    QVariantList out;
    out.reserve(m_entries.size());
    for (const Entry &e : m_entries) {
        QVariantMap item;
        item.insert(QStringLiteral("id"), e.id);
        item.insert(QStringLiteral("type"), e.type);
        item.insert(QStringLiteral("name"), e.name);
        item.insert(QStringLiteral("note"), e.note);
        item.insert(QStringLiteral("customName"), e.customName);
        item.insert(QStringLiteral("pinned"), e.pinned);
        item.insert(QStringLiteral("lastUsedMs"), e.lastUsedMs);
        item.insert(QStringLiteral("hasSavedPassword"), !e.protectedPassword.isEmpty());
        item.insert(QStringLiteral("subtitle"), makeSubtitle(e.type, e.config, !e.protectedPassword.isEmpty()));
        item.insert(QStringLiteral("config"), e.config);
        out.push_back(item);
    }
    return out;
}

QString TerminalSessionStore::upsertSession(const QVariantMap &profile,
                                            const QString &plainPassword,
                                            bool updatePassword)
{
    const QString type = normalizeType(profile.value(QStringLiteral("type")).toString());
    QVariantMap cfg = profile.value(QStringLiteral("config")).toMap();
    if (cfg.isEmpty())
        cfg = profile;
    // Strip any accidental plaintext password from config map
    cfg.remove(QStringLiteral("password"));
    cfg.remove(QStringLiteral("protectedPassword"));
    cfg.remove(QStringLiteral("type"));
    cfg.remove(QStringLiteral("id"));
    cfg.remove(QStringLiteral("name"));
    cfg.remove(QStringLiteral("alias"));
    cfg.remove(QStringLiteral("note"));
    cfg.remove(QStringLiteral("pinned"));

    QString id = profile.value(QStringLiteral("id")).toString().trimmed();
    if (id.isEmpty())
        id = makeSessionId(type, cfg);
    if (id.isEmpty() || id.endsWith(QLatin1Char(':')))
        return QString();

    const QString explicitAlias = profile.value(QStringLiteral("alias")).toString().trimmed();
    const QString explicitName = profile.value(QStringLiteral("name")).toString().trimmed();
    const QString requestedAlias = !explicitAlias.isEmpty() ? explicitAlias : explicitName;
    const QString defaultName = makeDefaultName(type, cfg);

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    int foundIdx = -1;
    for (int i = 0; i < m_entries.size(); ++i) {
        if (m_entries.at(i).id == id) {
            foundIdx = i;
            break;
        }
    }

    if (foundIdx >= 0) {
        Entry &e = m_entries[foundIdx];
        if (type == QStringLiteral("Serial")
            && cfg.value(QStringLiteral("description")).toString().trimmed().isEmpty()) {
            const QString prevDesc = e.config.value(QStringLiteral("description")).toString().trimmed();
            if (!prevDesc.isEmpty())
                cfg.insert(QStringLiteral("description"), prevDesc);
        }
        e.type = type;
        e.config = cfg;
        e.lastUsedMs = nowMs;
        if (!requestedAlias.isEmpty() && requestedAlias != defaultName) {
            e.name = requestedAlias;
            e.customName = true;
        } else if (!e.customName || e.name.isEmpty()) {
            e.name = defaultName;
        }
        if (profile.contains(QStringLiteral("note")))
            e.note = profile.value(QStringLiteral("note")).toString().trimmed();
        if (profile.contains(QStringLiteral("pinned")))
            e.pinned = profile.value(QStringLiteral("pinned")).toBool();
        if (updatePassword) {
            const bool remember = cfg.value(QStringLiteral("rememberPassword"), false).toBool();
            if (!remember) {
                e.protectedPassword.clear();
            } else if (!plainPassword.isEmpty()) {
                e.protectedPassword = SshPtyTelemetrySource::protectSecretBase64(plainPassword);
            }
        }
    } else {
        Entry e;
        e.id = id;
        e.type = type;
        e.config = cfg;
        e.lastUsedMs = nowMs;
        e.note = profile.value(QStringLiteral("note")).toString().trimmed();
        e.pinned = profile.value(QStringLiteral("pinned"), false).toBool();
        if (!requestedAlias.isEmpty() && requestedAlias != defaultName) {
            e.name = requestedAlias;
            e.customName = true;
        } else {
            e.name = defaultName;
            e.customName = false;
        }
        if (updatePassword && cfg.value(QStringLiteral("rememberPassword"), false).toBool() && !plainPassword.isEmpty()) {
            e.protectedPassword = SshPtyTelemetrySource::protectSecretBase64(plainPassword);
        }
        m_entries.push_back(std::move(e));
    }

    sortAndTrim();
    save();
    return id;
}

bool TerminalSessionStore::togglePin(const QString &id)
{
    for (Entry &e : m_entries) {
        if (e.id == id) {
            e.pinned = !e.pinned;
            sortAndTrim();
            save();
            return true;
        }
    }
    return false;
}

bool TerminalSessionStore::rename(const QString &id, const QString &newName)
{
    const QString trimmed = newName.trimmed();
    for (Entry &e : m_entries) {
        if (e.id == id) {
            if (trimmed.isEmpty()) {
                e.name = makeDefaultName(e.type, e.config);
                e.customName = false;
            } else {
                e.name = trimmed;
                e.customName = true;
            }
            save();
            return true;
        }
    }
    return false;
}

bool TerminalSessionStore::updateMeta(const QString &id, const QString &newName, const QString &newNote)
{
    const QString trimmedName = newName.trimmed();
    const QString trimmedNote = newNote.trimmed();
    for (Entry &e : m_entries) {
        if (e.id == id) {
            if (trimmedName.isEmpty()) {
                e.name = makeDefaultName(e.type, e.config);
                e.customName = false;
            } else {
                e.name = trimmedName;
                e.customName = true;
            }
            e.note = trimmedNote;
            save();
            return true;
        }
    }
    return false;
}

bool TerminalSessionStore::remove(const QString &id)
{
    for (int i = 0; i < m_entries.size(); ++i) {
        if (m_entries.at(i).id == id) {
            m_entries.removeAt(i);
            save();
            return true;
        }
    }
    return false;
}

QString TerminalSessionStore::revealPassword(const QString &id) const
{
    for (const Entry &e : m_entries) {
        if (e.id == id)
            return SshPtyTelemetrySource::unprotectSecretBase64(e.protectedPassword);
    }
    return QString();
}

void TerminalSessionStore::sortAndTrim()
{
    std::stable_sort(m_entries.begin(), m_entries.end(), [](const Entry &a, const Entry &b) {
        if (a.pinned != b.pinned)
            return a.pinned > b.pinned;
        return a.lastUsedMs > b.lastUsedMs;
    });

    while (m_entries.size() > kMaxSessions) {
        // Drop the oldest unpinned entry first
        int dropIdx = -1;
        for (int i = m_entries.size() - 1; i >= 0; --i) {
            if (!m_entries.at(i).pinned) {
                dropIdx = i;
                break;
            }
        }
        if (dropIdx < 0)
            dropIdx = m_entries.size() - 1;
        m_entries.removeAt(dropIdx);
    }
}
