#ifndef I18NMANAGER_H
#define I18NMANAGER_H

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QString>
#include <QTranslator>
#include <QVariantList>
#include <QVector>

class JsonTranslator : public QTranslator
{
    Q_OBJECT
public:
    explicit JsonTranslator(QObject *parent = nullptr);

    void clear();
    bool loadFromJsonBytes(const QByteArray &jsonBytes, bool merge = false, QString *outError = nullptr);
    bool loadFromFile(const QString &filePath, bool merge = false, QString *outError = nullptr);

    int entryCount() const { return m_global.size() + m_contextEntryCount; }
    bool isEmpty() const override;
    QString translate(const char *context, const char *sourceText,
                      const char *disambiguation = nullptr, int n = -1) const override;

private:
    QHash<QString, QString> m_global;
    QHash<QString, QHash<QString, QString>> m_contextual;
    int m_contextEntryCount = 0;
};

struct LanguagePackInfo {
    QString code;        // e.g. "en_US", "zh_CN"
    QString name;        // Native display name, e.g. "简体中文"
    QString englishName; // e.g. "Simplified Chinese"
    QString shortLabel;  // Compact pill label, e.g. "EN", "中"
    QString author;
    QString version;
    bool builtin = true;
    QStringList sourcePaths; // Built-in qrc path and/or external override file paths
};

class I18nManager : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY languageChanged)
    Q_PROPERTY(QString effectiveLanguage READ effectiveLanguage NOTIFY languageChanged)
    Q_PROPERTY(QString activeDisplayName READ activeDisplayName NOTIFY languageChanged)
    Q_PROPERTY(QString activeShortLabel READ activeShortLabel NOTIFY languageChanged)
    Q_PROPERTY(bool isChinese READ isChinese NOTIFY languageChanged)
    Q_PROPERTY(QVariantList availableLanguages READ availableLanguages NOTIFY availableLanguagesChanged)
    Q_PROPERTY(QString userPacksDir READ userPacksDir CONSTANT)

public:
    explicit I18nManager(QObject *parent = nullptr);
    ~I18nManager() override;

    void attachEngine(QQmlEngine *engine);

    QString language() const { return m_languagePref; }
    Q_INVOKABLE void setLanguage(const QString &code);

    QString effectiveLanguage() const { return m_effectiveLanguage; }
    QString activeDisplayName() const;
    QString activeShortLabel() const;
    bool isChinese() const { return m_effectiveLanguage.startsWith(QStringLiteral("zh"), Qt::CaseInsensitive); }

    QVariantList availableLanguages() const;
    QString userPacksDir() const;

    Q_INVOKABLE void toggleQuickLanguage();
    Q_INVOKABLE void reloadPacks();
    Q_INVOKABLE QString translateText(const QString &sourceText,
                                      const QString &context = QString()) const;

    static QString resolveSystemLanguage(const QStringList &knownCodes);
    static QString defaultUserPacksDir();

signals:
    void languageChanged();
    void availableLanguagesChanged();

private:
    void scanLanguagePacks();
    void registerPackFromFile(const QString &filePath, bool builtin);
    void applyCurrentLanguage(bool persist);
    QString resolveEffectiveCode(const QString &pref) const;

    QPointer<QQmlEngine> m_engine;
    JsonTranslator m_translator;
    bool m_translatorInstalled = false;

    QString m_languagePref = QStringLiteral("auto");
    QString m_effectiveLanguage = QStringLiteral("en_US");
    QVector<LanguagePackInfo> m_packs;
};

#endif // I18NMANAGER_H
