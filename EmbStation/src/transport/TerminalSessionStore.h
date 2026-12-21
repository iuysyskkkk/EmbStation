#ifndef TERMINALSESSIONSTORE_H
#define TERMINALSESSIONSTORE_H

#include <QHash>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

// Unified persistent Saved & Recent Sessions manager across Serial, J-Link RTT, and SSH.
// Passwords (optional, SSH only) are stored protected via Windows DPAPI, never plaintext.
class TerminalSessionStore
{
public:
    explicit TerminalSessionStore(const QString &settingsGroup = QStringLiteral("TerminalSessions"));

    void load();
    void save() const;
    void clear();

    QVariantList sessions() const;
    int count() const { return m_entries.size(); }

    // Upserts a Serial / J-Link RTT / SSH session, keeping pinned flag & custom name if already saved.
    // Returns the deterministic session id.
    QString upsertSession(const QVariantMap &profile,
                          const QString &plainPassword = QString(),
                          bool updatePassword = false);

    bool togglePin(const QString &id);
    bool rename(const QString &id, const QString &newName);
    bool updateMeta(const QString &id, const QString &newName, const QString &newNote);
    bool remove(const QString &id);
    QString revealPassword(const QString &id) const;

    static QString makeSessionId(const QString &type, const QVariantMap &config);
    static QString makeDefaultName(const QString &type, const QVariantMap &config);
    static QString makeSubtitle(const QString &type, const QVariantMap &config, bool hasSavedPassword);

private:
    struct Entry {
        QString id;
        QString type; // "Serial", "J-Link RTT", "SSH"
        QString name;
        QString note;
        bool customName = false;
        bool pinned = false;
        qint64 lastUsedMs = 0;
        QVariantMap config;
        QString protectedPassword;
    };

    void sortAndTrim();

    QString m_settingsGroup;
    QVector<Entry> m_entries;
    static constexpr int kMaxSessions = 30;
};

#endif // TERMINALSESSIONSTORE_H
