#ifndef CRYPTOCALCVIEWMODEL_H
#define CRYPTOCALCVIEWMODEL_H

#include "core/ClipboardHelper.h"
#include "core/ExportService.h"

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QVariantMap>

class CryptoCalcViewModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString lastError READ lastError NOTIFY stateChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY stateChanged)

    // Symmetric cipher state (supports text/HEX OR file + byte range)
    Q_PROPERTY(QString cipherFilePath READ cipherFilePath NOTIFY cipherChanged)
    Q_PROPERTY(QString cipherFileName READ cipherFileName NOTIFY cipherChanged)
    Q_PROPERTY(qint64 cipherFileSize READ cipherFileSize NOTIFY cipherChanged)
    Q_PROPERTY(QString cipherFileSizeText READ cipherFileSizeText NOTIFY cipherChanged)
    Q_PROPERTY(QString cipherOutputHex READ cipherOutputHex NOTIFY cipherChanged)
    Q_PROPERTY(QString cipherOutputBase64 READ cipherOutputBase64 NOTIFY cipherChanged)
    Q_PROPERTY(QString cipherOutputUtf8 READ cipherOutputUtf8 NOTIFY cipherChanged)
    Q_PROPERTY(int cipherOutputBytes READ cipherOutputBytes NOTIFY cipherChanged)
    Q_PROPERTY(bool cipherOutputTruncated READ cipherOutputTruncated NOTIFY cipherChanged)

    // Hash & HMAC state (supports text/HEX OR file + byte range)
    Q_PROPERTY(QVariantMap hashResults READ hashResults NOTIFY hashChanged)
    Q_PROPERTY(QString hashedFilePath READ hashedFilePath NOTIFY hashChanged)
    Q_PROPERTY(QString hashedFileName READ hashedFileName NOTIFY hashChanged)
    Q_PROPERTY(qint64 hashedFileSize READ hashedFileSize NOTIFY hashChanged)
    Q_PROPERTY(QString hashedFileSizeText READ hashedFileSizeText NOTIFY hashChanged)
    Q_PROPERTY(QString hashedRangeText READ hashedRangeText NOTIFY hashChanged)

public:
    explicit CryptoCalcViewModel(ExportService *exportService,
                                 ClipboardHelper *clipboard,
                                 QObject *parent = nullptr);

    QString lastError() const { return m_lastError; }
    QString statusMessage() const { return m_statusMessage; }

    QString cipherFilePath() const { return m_cipherFilePath; }
    QString cipherFileName() const;
    qint64 cipherFileSize() const { return m_cipherFileSize; }
    QString cipherFileSizeText() const;
    QString cipherOutputHex() const { return m_cipherOutputHex; }
    QString cipherOutputBase64() const { return m_cipherOutputBase64; }
    QString cipherOutputUtf8() const { return m_cipherOutputUtf8; }
    int cipherOutputBytes() const { return m_cipherOutputBytes; }
    bool cipherOutputTruncated() const { return m_cipherOutputTruncated; }

    QVariantMap hashResults() const { return m_hashResults; }
    QString hashedFilePath() const { return m_hashedFilePath; }
    QString hashedFileName() const;
    qint64 hashedFileSize() const { return m_hashedFileSize; }
    QString hashedFileSizeText() const;
    QString hashedRangeText() const { return m_hashedRangeText; }

    // Symmetric cipher / MAC (text/HEX or file + byte range)
    Q_INVOKABLE void pickCipherFile();
    Q_INVOKABLE void setCipherFileUrl(const QString &pathOrUrl);
    Q_INVOKABLE void clearCipherFile();
    Q_INVOKABLE bool runCipher(bool encrypt,
                               const QString &algorithm,
                               const QString &mode,
                               const QString &padding,
                               const QString &inputText, bool inputAsHex,
                               bool useRange, const QString &startText,
                               const QString &endOrLenText, bool useEndOffset,
                               const QString &keyText, bool keyAsHex,
                               const QString &ivText, bool ivAsHex);
    Q_INVOKABLE void saveCipherOutputToFile();
    Q_INVOKABLE QString generateRandomHex(int byteLength) const;

    // Hash & HMAC (text/HEX or file + byte range)
    Q_INVOKABLE void computeHashes(const QString &inputText, bool inputAsHex,
                                   bool useRange, const QString &startText,
                                   const QString &endOrLenText, bool useEndOffset,
                                   const QString &hmacKeyText, bool hmacKeyAsHex);
    Q_INVOKABLE void pickAndHashFile(bool useRange, const QString &startText,
                                     const QString &endOrLenText, bool useEndOffset,
                                     const QString &hmacKeyText, bool hmacKeyAsHex);
    Q_INVOKABLE void hashFileUrl(const QString &pathOrUrl,
                                 bool useRange, const QString &startText,
                                 const QString &endOrLenText, bool useEndOffset,
                                 const QString &hmacKeyText, bool hmacKeyAsHex);
    Q_INVOKABLE void clearFileHash();

    // Live helper to preview resolved byte range in UI
    Q_INVOKABLE QString describeRange(qint64 fileSize,
                                      bool useRange,
                                      const QString &startText,
                                      const QString &endOrLenText,
                                      bool useEndOffset) const;

    // Base64 / Base64URL / HEX / UTF-8 encoder-decoder
    Q_INVOKABLE QVariantMap convertEncoding(const QString &input, const QString &sourceFormat) const;

    Q_INVOKABLE void copyText(const QString &text);

signals:
    void stateChanged();
    void cipherChanged();
    void hashChanged();

private:
    static bool decodeField(const QString &text, bool asHex, QByteArray *out, QString *err, const QString &fieldName);
    static QString normalizeLocalPath(const QString &pathOrUrl);
    static QString formatSizeWithHex(qint64 bytes);

    ExportService *m_exportService = nullptr;
    ClipboardHelper *m_clipboard = nullptr;

    QString m_lastError;
    QString m_statusMessage;

    QString m_cipherFilePath;
    qint64 m_cipherFileSize = 0;
    QByteArray m_lastCipherRaw;
    QString m_cipherOutputHex;
    QString m_cipherOutputBase64;
    QString m_cipherOutputUtf8;
    int m_cipherOutputBytes = 0;
    bool m_cipherOutputTruncated = false;

    QVariantMap m_hashResults;
    QString m_hashedFilePath;
    qint64 m_hashedFileSize = 0;
    QString m_hashedRangeText;
};

#endif // CRYPTOCALCVIEWMODEL_H
