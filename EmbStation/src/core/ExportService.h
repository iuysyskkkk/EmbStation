#ifndef EXPORTSERVICE_H
#define EXPORTSERVICE_H

#include <QByteArray>
#include <QObject>
#include <QString>
#include <functional>

class ExportService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString defaultDir READ defaultDir WRITE setDefaultDir NOTIFY configChanged)
    Q_PROPERTY(QString defaultFormat READ defaultFormat WRITE setDefaultFormat NOTIFY configChanged)
    Q_PROPERTY(QString filePrefix READ filePrefix WRITE setFilePrefix NOTIFY configChanged)
    Q_PROPERTY(bool includePortInName READ includePortInName WRITE setIncludePortInName NOTIFY configChanged)
    Q_PROPERTY(bool includeTimestamp READ includeTimestamp WRITE setIncludeTimestamp NOTIFY configChanged)

public:
    explicit ExportService(QObject *parent = nullptr);

    QString defaultDir() const { return m_defaultDir; }
    void setDefaultDir(const QString &dir);

    QString defaultFormat() const { return m_defaultFormat; }
    void setDefaultFormat(const QString &fmt);

    QString filePrefix() const { return m_filePrefix; }
    void setFilePrefix(const QString &prefix);

    bool includePortInName() const { return m_includePortInName; }
    void setIncludePortInName(bool v);

    bool includeTimestamp() const { return m_includeTimestamp; }
    void setIncludeTimestamp(bool v);

    Q_INVOKABLE QString buildSuggestedFileName(const QString &prefixOverride = QString(),
                                               const QString &contextTag = QString(),
                                               const QString &formatOverride = QString()) const;
    Q_INVOKABLE QString pickSaveFile(const QString &title,
                                     const QString &suggestedName,
                                     const QString &formatHint = QStringLiteral("TXT"),
                                     const QString &initialDir = QString());
    Q_INVOKABLE QString pickOpenFile(const QString &title,
                                     const QString &formatHint = QStringLiteral("JSON"),
                                     const QString &initialDir = QString());
    Q_INVOKABLE QString pickDirectory(const QString &title,
                                      const QString &initialDir = QString()) const;
    Q_INVOKABLE QString detectFormatFromPath(const QString &filePath,
                                             const QString &fallbackFormat = QStringLiteral("TXT")) const;

    static QString resolveFilePath(const QString &targetPath,
                                   const QString &defaultPrefix,
                                   const QString &defaultSuffix);

    using ContentBuilder = std::function<QByteArray()>;
    using CompletionCallback = std::function<void(bool ok, const QString &path, const QString &error)>;

    void writeAsync(const QString &filePath,
                    ContentBuilder builder,
                    CompletionCallback onDone,
                    bool binaryMode = false);

signals:
    void configChanged();

private:
    void loadSettings();
    void saveSettings() const;
    static QString sanitizeFileToken(const QString &raw);

    QString m_defaultDir;
    QString m_defaultFormat = QStringLiteral("TXT");
    QString m_filePrefix = QStringLiteral("serial");
    bool m_includePortInName = true;
    bool m_includeTimestamp = true;
};

#endif // EXPORTSERVICE_H
