#ifndef CRYPTOENGINE_H
#define CRYPTOENGINE_H

#include <QByteArray>
#include <QString>
#include <QVariantMap>

class CryptoEngine
{
public:
    struct Result {
        bool ok = false;
        QByteArray data;
        QString error;
    };

    // Hash & HMAC (QtCore native — zero external dependencies)
    static QByteArray computeHash(const QByteArray &data, const QString &algorithm, bool *ok = nullptr);
    static QVariantMap computeAllHashes(const QByteArray &data, const QByteArray &hmacKey = QByteArray());
    static QVariantMap computeFileHashes(const QString &filePath, const QByteArray &hmacKey = QByteArray());
    static QVariantMap computeFileHashesRange(const QString &filePath,
                                              qint64 offset,
                                              qint64 length, // -1 = to EOF
                                              const QByteArray &hmacKey = QByteArray());
    static QByteArray computeHmac(const QByteArray &data, const QByteArray &key,
                                  const QString &hashAlgorithm, bool *ok = nullptr);

    // File range helpers (supports hex "0x..." or decimal values)
    static bool parseSizeOrOffset(const QString &text, qint64 *outValue);
    static bool resolveByteRange(qint64 fileSize,
                                 bool useRange,
                                 const QString &startText,
                                 const QString &endOrLenText,
                                 bool useEndOffset,
                                 qint64 *outOffset,
                                 qint64 *outLength,
                                 QString *outError);
    static bool readFileSlice(const QString &filePath,
                              qint64 offset,
                              qint64 length,
                              QByteArray *outData,
                              QString *outError,
                              qint64 maxBytes = 32 * 1024 * 1024);

    // AES-128 / AES-192 / AES-256 (ECB, CBC, CTR) + PKCS7 / Zero / None padding
    static Result aesCrypt(bool encrypt,
                           const QByteArray &input,
                           const QByteArray &key,
                           const QByteArray &iv,
                           const QString &mode,
                           const QString &padding);

    // AES-CMAC (RFC 4493) for 128/192/256-bit keys (BLE SMP, LoRaWAN, UDS)
    static Result aesCmac(const QByteArray &message, const QByteArray &key);

    // SM4 (GB/T 32907-2016, 128-bit block cipher: ECB / CBC)
    static Result sm4Crypt(bool encrypt,
                           const QByteArray &input,
                           const QByteArray &key,
                           const QByteArray &iv,
                           const QString &mode,
                           const QString &padding);

    // XXTEA (128-bit key, lightweight embedded cipher)
    static Result xxteaCrypt(bool encrypt, const QByteArray &input, const QByteArray &key);

    // Random bytes helper for Key / IV generation
    static QByteArray randomBytes(int length);
};

#endif // CRYPTOENGINE_H
