#include "I18nManager.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QSettings>
#include <QStandardPaths>
#include <QVariantMap>

JsonTranslator::JsonTranslator(QObject *parent)
    : QTranslator(parent)
{
}

void JsonTranslator::clear()
{
    m_global.clear();
    m_contextual.clear();
    m_contextEntryCount = 0;
}

bool JsonTranslator::isEmpty() const
{
    return m_global.isEmpty() && m_contextual.isEmpty();
}

bool JsonTranslator::loadFromJsonBytes(const QByteArray &jsonBytes, bool merge, QString *outError)
{
    if (!merge)
        clear();

    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &parseErr);
    if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
        if (outError)
            *outError = QStringLiteral("Invalid language pack JSON: %1").arg(parseErr.errorString());
        return false;
    }

    const QJsonObject root = doc.object();
    const QJsonObject stringsObj = root.value(QStringLiteral("strings")).toObject();
    for (auto it = stringsObj.constBegin(); it != stringsObj.constEnd(); ++it) {
        if (it.value().isString())
            m_global.insert(it.key(), it.value().toString());
    }

    const QJsonObject ctxRoot = root.value(QStringLiteral("contextStrings")).toObject();
    for (auto ctxIt = ctxRoot.constBegin(); ctxIt != ctxRoot.constEnd(); ++ctxIt) {
        if (!ctxIt.value().isObject())
            continue;
        const QJsonObject ctxMap = ctxIt.value().toObject();
        QHash<QString, QString> &bucket = m_contextual[ctxIt.key()];
        for (auto sIt = ctxMap.constBegin(); sIt != ctxMap.constEnd(); ++sIt) {
            if (!sIt.value().isString())
                continue;
            if (!bucket.contains(sIt.key()))
                ++m_contextEntryCount;
            bucket.insert(sIt.key(), sIt.value().toString());
        }
    }

    return true;
}

bool JsonTranslator::loadFromFile(const QString &filePath, bool merge, QString *outError)
{
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) {
        if (outError)
            *outError = QStringLiteral("Cannot open language pack '%1': %2").arg(filePath, f.errorString());
        return false;
    }
    return loadFromJsonBytes(f.readAll(), merge, outError);
}

QString JsonTranslator::translate(const char *context, const char *sourceText,
                                  const char *disambiguation, int n) const
{
    Q_UNUSED(disambiguation)
    Q_UNUSED(n)
    if (!sourceText || sourceText[0] == '\0')
        return QString();

    const QString src = QString::fromUtf8(sourceText);
    if (context && context[0] != '\0') {
        const auto ctxIt = m_contextual.constFind(QString::fromUtf8(context));
        if (ctxIt != m_contextual.constEnd()) {
            const auto strIt = ctxIt.value().constFind(src);
            if (strIt != ctxIt.value().constEnd())
                return strIt.value();
        }
    }

    const auto globalIt = m_global.constFind(src);
    if (globalIt != m_global.constEnd())
        return globalIt.value();

    return QString();
}

// ── I18nManager ───────────────────────────────────────────────────────────────

I18nManager::I18nManager(QObject *parent)
    : QObject(parent)
    , m_translator(this)
{
    scanLanguagePacks();

    QSettings s;
    s.beginGroup(QStringLiteral("App"));
    m_languagePref = s.value(QStringLiteral("language"), QStringLiteral("auto")).toString().trimmed();
    if (m_languagePref.isEmpty())
        m_languagePref = QStringLiteral("auto");
    s.endGroup();

    applyCurrentLanguage(false);
}

I18nManager::~I18nManager()
{
    if (m_translatorInstalled) {
        QCoreApplication::removeTranslator(&m_translator);
        m_translatorInstalled = false;
    }
}

void I18nManager::attachEngine(QQmlEngine *engine)
{
    m_engine = engine;
    if (m_engine)
        m_engine->retranslate();
}

QString I18nManager::defaultUserPacksDir()
{
    QString genericBase = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if (genericBase.isEmpty())
        genericBase = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    return QDir(QDir(genericBase).filePath(QStringLiteral("EmbStation"))).filePath(QStringLiteral("i18n"));
}

QString I18nManager::userPacksDir() const
{
    return QDir::toNativeSeparators(defaultUserPacksDir());
}

QString I18nManager::resolveSystemLanguage(const QStringList &knownCodes)
{
    const QString sysName = QLocale::system().name(); // e.g. "zh_CN", "en_US"
    if (knownCodes.contains(sysName, Qt::CaseInsensitive)) {
        for (const QString &c : knownCodes) {
            if (c.compare(sysName, Qt::CaseInsensitive) == 0)
                return c;
        }
    }
    const QString langPrefix = sysName.section(QLatin1Char('_'), 0, 0).toLower();
    if (langPrefix == QStringLiteral("zh")) {
        for (const QString &c : knownCodes) {
            if (c.startsWith(QStringLiteral("zh"), Qt::CaseInsensitive))
                return c;
        }
    }
    for (const QString &c : knownCodes) {
        if (c.section(QLatin1Char('_'), 0, 0).compare(langPrefix, Qt::CaseInsensitive) == 0)
            return c;
    }
    return QStringLiteral("en_US");
}

void I18nManager::registerPackFromFile(const QString &filePath, bool builtin)
{
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject())
        return;

    const QJsonObject meta = doc.object().value(QStringLiteral("meta")).toObject();
    const QString code = meta.value(QStringLiteral("code")).toString(QFileInfo(filePath).completeBaseName()).trimmed();
    if (code.isEmpty())
        return;

    for (LanguagePackInfo &existing : m_packs) {
        if (existing.code.compare(code, Qt::CaseInsensitive) == 0) {
            if (!meta.value(QStringLiteral("name")).toString().isEmpty())
                existing.name = meta.value(QStringLiteral("name")).toString();
            if (!meta.value(QStringLiteral("englishName")).toString().isEmpty())
                existing.englishName = meta.value(QStringLiteral("englishName")).toString();
            if (!meta.value(QStringLiteral("shortLabel")).toString().isEmpty())
                existing.shortLabel = meta.value(QStringLiteral("shortLabel")).toString();
            if (!existing.sourcePaths.contains(filePath))
                existing.sourcePaths.append(filePath);
            return;
        }
    }

    LanguagePackInfo info;
    info.code = code;
    info.name = meta.value(QStringLiteral("name")).toString(code);
    info.englishName = meta.value(QStringLiteral("englishName")).toString(info.name);
    info.shortLabel = meta.value(QStringLiteral("shortLabel")).toString(code.left(2).toUpper());
    info.author = meta.value(QStringLiteral("author")).toString();
    info.version = meta.value(QStringLiteral("version")).toString(QStringLiteral("1.0"));
    info.builtin = builtin;
    info.sourcePaths.append(filePath);
    m_packs.push_back(std::move(info));
}

void I18nManager::scanLanguagePacks()
{
    m_packs.clear();

    // Always guarantee English baseline exists even if qrc is not linked (e.g. unit tests)
    LanguagePackInfo enDefault;
    enDefault.code = QStringLiteral("en_US");
    enDefault.name = QStringLiteral("English");
    enDefault.englishName = QStringLiteral("English");
    enDefault.shortLabel = QStringLiteral("EN");
    enDefault.version = QStringLiteral("1.0");
    enDefault.builtin = true;
    m_packs.push_back(std::move(enDefault));

    // 1. Built-in Qt resources (:/i18n/*.json)
    const QDir qrcDir(QStringLiteral(":/i18n"));
    if (qrcDir.exists()) {
        const QStringList qrcFiles = qrcDir.entryList({ QStringLiteral("*.json") }, QDir::Files, QDir::Name);
        for (const QString &fname : qrcFiles)
            registerPackFromFile(qrcDir.filePath(fname), true);
    }

    // 2. External drop-in directories (<appDir>/i18n and %LOCALAPPDATA%/EmbStation/i18n)
    QStringList externalDirs;
    const QString appDir = QCoreApplication::applicationDirPath();
    if (!appDir.isEmpty())
        externalDirs << QDir(appDir).filePath(QStringLiteral("i18n"));
    externalDirs << defaultUserPacksDir();

    for (const QString &dirPath : externalDirs) {
        const QDir d(dirPath);
        if (!d.exists())
            continue;
        const QStringList files = d.entryList({ QStringLiteral("*.json") }, QDir::Files, QDir::Name);
        for (const QString &fname : files)
            registerPackFromFile(d.filePath(fname), false);
    }

    emit availableLanguagesChanged();
}

QString I18nManager::resolveEffectiveCode(const QString &pref) const
{
    QStringList codes;
    codes.reserve(m_packs.size());
    for (const auto &p : m_packs)
        codes.append(p.code);

    if (pref.isEmpty() || pref.compare(QStringLiteral("auto"), Qt::CaseInsensitive) == 0)
        return resolveSystemLanguage(codes);

    for (const auto &p : m_packs) {
        if (p.code.compare(pref, Qt::CaseInsensitive) == 0)
            return p.code;
    }
    return QStringLiteral("en_US");
}

void I18nManager::applyCurrentLanguage(bool persist)
{
    const QString resolved = resolveEffectiveCode(m_languagePref);
    m_effectiveLanguage = resolved;

    if (m_translatorInstalled) {
        QCoreApplication::removeTranslator(&m_translator);
        m_translatorInstalled = false;
    }
    m_translator.clear();

    // Load all JSON layers for the active language (built-in + optional external override)
    for (const auto &p : m_packs) {
        if (p.code.compare(resolved, Qt::CaseInsensitive) != 0)
            continue;
        for (const QString &srcPath : p.sourcePaths)
            m_translator.loadFromFile(srcPath, true /* merge */);
        break;
    }

    if (!m_translator.isEmpty()) {
        QCoreApplication::installTranslator(&m_translator);
        m_translatorInstalled = true;
    }

    if (persist) {
        QSettings s;
        s.beginGroup(QStringLiteral("App"));
        s.setValue(QStringLiteral("language"), m_languagePref);
        s.endGroup();
    }

    if (m_engine)
        m_engine->retranslate();

    emit languageChanged();
}

void I18nManager::setLanguage(const QString &code)
{
    const QString normalized = code.trimmed().isEmpty() ? QStringLiteral("auto") : code.trimmed();
    if (m_languagePref.compare(normalized, Qt::CaseInsensitive) == 0
        && m_effectiveLanguage == resolveEffectiveCode(normalized)) {
        return;
    }
    m_languagePref = normalized;
    applyCurrentLanguage(true);
}

void I18nManager::toggleQuickLanguage()
{
    if (isChinese())
        setLanguage(QStringLiteral("en_US"));
    else
        setLanguage(QStringLiteral("zh_CN"));
}

void I18nManager::reloadPacks()
{
    scanLanguagePacks();
    applyCurrentLanguage(false);
}

QString I18nManager::activeDisplayName() const
{
    for (const auto &p : m_packs) {
        if (p.code.compare(m_effectiveLanguage, Qt::CaseInsensitive) == 0)
            return p.name;
    }
    return QStringLiteral("English");
}

QString I18nManager::activeShortLabel() const
{
    for (const auto &p : m_packs) {
        if (p.code.compare(m_effectiveLanguage, Qt::CaseInsensitive) == 0)
            return p.shortLabel;
    }
    return QStringLiteral("EN");
}

QVariantList I18nManager::availableLanguages() const
{
    QVariantList out;
    out.append(QVariantMap{
        { QStringLiteral("code"), QStringLiteral("auto") },
        { QStringLiteral("name"), QCoreApplication::translate("I18nManager", "System (Auto)") },
        { QStringLiteral("englishName"), QStringLiteral("System (Auto)") },
        { QStringLiteral("shortLabel"), QStringLiteral("AUTO") },
        { QStringLiteral("builtin"), true }
    });
    for (const auto &p : m_packs) {
        out.append(QVariantMap{
            { QStringLiteral("code"), p.code },
            { QStringLiteral("name"), p.name },
            { QStringLiteral("englishName"), p.englishName },
            { QStringLiteral("shortLabel"), p.shortLabel },
            { QStringLiteral("builtin"), p.builtin },
            { QStringLiteral("version"), p.version }
        });
    }
    return out;
}

QString I18nManager::translateText(const QString &sourceText, const QString &context) const
{
    if (sourceText.isEmpty())
        return sourceText;
    const QByteArray ctxBytes = context.isEmpty() ? QByteArray("EmbStation") : context.toUtf8();
    const QByteArray srcBytes = sourceText.toUtf8();
    return QCoreApplication::translate(ctxBytes.constData(), srcBytes.constData());
}
