#include "CryptoCalcViewModel.h"

#include "CryptoEngine.h"
#include "core/ProtocolUtils.h"

#include <QFile>
#include <QFileInfo>
#include <QUrl>

CryptoCalcViewModel::CryptoCalcViewModel(ExportService *exportService,
                                         ClipboardHelper *clipboard,
                                         QObject *parent)
    : QObject(parent)
    , m_exportService(exportService)
    , m_clipboard(clipboard)
{
    m_hashResults = CryptoEngine::computeAllHashes(QByteArray());
}

QString CryptoCalcViewModel::cipherFileName() const
{
    return m_cipherFilePath.isEmpty() ? QString() : QFileInfo(m_cipherFilePath).fileName();
}

QString CryptoCalcViewModel::hashedFileName() const
{
    return m_hashedFilePath.isEmpty() ? QString() : QFileInfo(m_hashedFilePath).fileName();
}

QString CryptoCalcViewModel::formatSizeWithHex(qint64 bytes)
{
    if (bytes <= 0)
        return QStringLiteral("0 B");
    return QStringLiteral("%1 B (0x%2)").arg(bytes).arg(QString::number(bytes, 16).toUpper());
}

QString CryptoCalcViewModel::cipherFileSizeText() const
{
    return m_cipherFilePath.isEmpty() ? QString() : formatSizeWithHex(m_cipherFileSize);
}

QString CryptoCalcViewModel::hashedFileSizeText() const
{
    return m_hashedFilePath.isEmpty() ? QString() : formatSizeWithHex(m_hashedFileSize);
}

QString CryptoCalcViewModel::normalizeLocalPath(const QString &pathOrUrl)
{
    const QString trimmed = pathOrUrl.trimmed();
    if (trimmed.isEmpty())
        return QString();
    if (trimmed.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive)) {
        const QUrl u(trimmed);
        if (u.isLocalFile())
            return u.toLocalFile();
    }
    return trimmed;
}

bool CryptoCalcViewModel::decodeField(const QString &text, bool asHex, QByteArray *out,
                                      QString *err, const QString &fieldName)
{
    if (!asHex) {
        *out = text.toUtf8();
        return true;
    }
    bool ok = false;
    *out = ProtocolUtils::parseHexPayload(text, &ok);
    if (!ok) {
        if (err)
            *err = QStringLiteral("Invalid HEX format in %1").arg(fieldName);
        return false;
    }
    return true;
}

QString CryptoCalcViewModel::describeRange(qint64 fileSize,
                                           bool useRange,
                                           const QString &startText,
                                           const QString &endOrLenText,
                                           bool useEndOffset) const
{
    if (fileSize <= 0)
        return QString();
    qint64 offset = 0;
    qint64 length = 0;
    QString err;
    if (!CryptoEngine::resolveByteRange(fileSize, useRange, startText, endOrLenText, useEndOffset,
                                        &offset, &length, &err)) {
        return err;
    }
    if (length == 0)
        return QStringLiteral("[0x%1, 0x%1) · 0 B").arg(offset, 0, 16).toUpper();
    return QStringLiteral("[0x%1 .. 0x%2] · %3 B / %4 B")
        .arg(QString::number(offset, 16).toUpper(),
             QString::number(offset + length - 1, 16).toUpper())
        .arg(length)
        .arg(fileSize);
}

void CryptoCalcViewModel::pickCipherFile()
{
    if (!m_exportService)
        return;
    const QString path = m_exportService->pickOpenFile(QStringLiteral("Select File for Cipher / MAC"),
                                                       QStringLiteral("ALL"));
    if (!path.isEmpty())
        setCipherFileUrl(path);
}

void CryptoCalcViewModel::setCipherFileUrl(const QString &pathOrUrl)
{
    const QString local = normalizeLocalPath(pathOrUrl);
    QFileInfo info(local);
    if (local.isEmpty() || !info.isFile())
        return;
    m_cipherFilePath = local;
    m_cipherFileSize = info.size();
    m_lastError.clear();
    m_statusMessage = QStringLiteral("Loaded %1 (%2)").arg(info.fileName(), formatSizeWithHex(m_cipherFileSize));
    emit cipherChanged();
    emit stateChanged();
}

void CryptoCalcViewModel::clearCipherFile()
{
    m_cipherFilePath.clear();
    m_cipherFileSize = 0;
    m_lastError.clear();
    m_statusMessage.clear();
    emit cipherChanged();
    emit stateChanged();
}

bool CryptoCalcViewModel::runCipher(bool encrypt,
                                    const QString &algorithm,
                                    const QString &mode,
                                    const QString &padding,
                                    const QString &inputText, bool inputAsHex,
                                    bool useRange, const QString &startText,
                                    const QString &endOrLenText, bool useEndOffset,
                                    const QString &keyText, bool keyAsHex,
                                    const QString &ivText, bool ivAsHex)
{
    m_lastError.clear();
    m_statusMessage.clear();

    auto failCipher = [this]() -> bool {
        m_lastCipherRaw.clear();
        m_cipherOutputBytes = 0;
        m_cipherOutputTruncated = false;
        m_cipherOutputHex.clear();
        m_cipherOutputBase64.clear();
        m_cipherOutputUtf8.clear();
        emit cipherChanged();
        emit stateChanged();
        return false;
    };

    QByteArray inputBytes;
    QByteArray keyBytes;
    QByteArray ivBytes;
    QString rangeDesc;

    if (!m_cipherFilePath.isEmpty()) {
        QFileInfo info(m_cipherFilePath);
        if (!info.isFile()) {
            m_lastError = QStringLiteral("File no longer exists: %1").arg(m_cipherFilePath);
            return failCipher();
        }
        m_cipherFileSize = info.size();
        qint64 offset = 0;
        qint64 length = 0;
        if (!CryptoEngine::resolveByteRange(m_cipherFileSize, useRange, startText, endOrLenText,
                                            useEndOffset, &offset, &length, &m_lastError)) {
            return failCipher();
        }
        if (!CryptoEngine::readFileSlice(m_cipherFilePath, offset, length, &inputBytes, &m_lastError)) {
            return failCipher();
        }
        rangeDesc = QStringLiteral(" [0x%1 +%2 B]")
                        .arg(QString::number(offset, 16).toUpper())
                        .arg(length);
    } else {
        if (!decodeField(inputText, inputAsHex, &inputBytes, &m_lastError, QStringLiteral("Input"))) {
            return failCipher();
        }
    }

    const QString alg = algorithm.trimmed().toUpper();
    const QString modeUpper = mode.trimmed().toUpper();
    const bool needsIv = (alg != QStringLiteral("AES-CMAC")
                          && alg != QStringLiteral("XXTEA")
                          && modeUpper != QStringLiteral("ECB"));

    if (!decodeField(keyText, keyAsHex, &keyBytes, &m_lastError, QStringLiteral("Key"))
        || (needsIv && !decodeField(ivText, ivAsHex, &ivBytes, &m_lastError, QStringLiteral("IV")))) {
        return failCipher();
    }

    CryptoEngine::Result res;

    if (alg == QStringLiteral("AES-128") || alg == QStringLiteral("AES-192") || alg == QStringLiteral("AES-256")) {
        const int expectedKeyBytes = (alg == QStringLiteral("AES-128")) ? 16 : (alg == QStringLiteral("AES-192") ? 24 : 32);
        if (keyBytes.size() != expectedKeyBytes) {
            m_lastError = QStringLiteral("%1 requires a %2-byte key (currently %3 bytes)").arg(alg).arg(expectedKeyBytes).arg(keyBytes.size());
            return failCipher();
        }
        res = CryptoEngine::aesCrypt(encrypt, inputBytes, keyBytes, ivBytes, mode, padding);
    } else if (alg == QStringLiteral("AES-CMAC")) {
        res = CryptoEngine::aesCmac(inputBytes, keyBytes);
    } else if (alg == QStringLiteral("SM4")) {
        res = CryptoEngine::sm4Crypt(encrypt, inputBytes, keyBytes, ivBytes, mode, padding);
    } else if (alg == QStringLiteral("XXTEA")) {
        res = CryptoEngine::xxteaCrypt(encrypt, inputBytes, keyBytes);
    } else {
        m_lastError = QStringLiteral("Unsupported algorithm: %1").arg(algorithm);
        return failCipher();
    }

    if (!res.ok) {
        m_lastError = res.error;
        return failCipher();
    }

    m_lastCipherRaw = res.data;
    m_cipherOutputBytes = res.data.size();

    // Keep UI responsive for large firmware outputs while preserving full binary for "Save to File"
    constexpr int kPreviewLimit = 16384;
    m_cipherOutputTruncated = (res.data.size() > kPreviewLimit);
    const QByteArray preview = m_cipherOutputTruncated ? res.data.left(kPreviewLimit) : res.data;

    m_cipherOutputHex = ProtocolUtils::formatHex(preview) + (m_cipherOutputTruncated ? QStringLiteral(" ... (preview truncated, click Save File)") : QString());
    m_cipherOutputBase64 = QString::fromLatin1(preview.toBase64()) + (m_cipherOutputTruncated ? QStringLiteral("...") : QString());
    m_cipherOutputUtf8 = ProtocolUtils::formatAscii(preview) + (m_cipherOutputTruncated ? QStringLiteral("...") : QString());

    m_statusMessage = QStringLiteral("%1 %2%3 → %4 bytes")
                          .arg(alg,
                               (alg == QStringLiteral("AES-CMAC")) ? QStringLiteral("MAC") : (encrypt ? QStringLiteral("Encrypt") : QStringLiteral("Decrypt")),
                               rangeDesc)
                          .arg(m_cipherOutputBytes);
    emit cipherChanged();
    emit stateChanged();
    return true;
}

void CryptoCalcViewModel::saveCipherOutputToFile()
{
    if (!m_exportService || m_lastCipherRaw.isEmpty())
        return;

    const QString base = m_cipherFilePath.isEmpty()
        ? QStringLiteral("cipher_output")
        : (QFileInfo(m_cipherFilePath).completeBaseName() + QStringLiteral("_out"));
    const QString outPath = m_exportService->pickSaveFile(QStringLiteral("Save Cipher Output Binary"),
                                                          base + QStringLiteral(".bin"),
                                                          QStringLiteral("BIN"));
    if (outPath.isEmpty())
        return;

    const QByteArray payload = m_lastCipherRaw;
    m_exportService->writeAsync(
        outPath,
        [payload]() { return payload; },
        [this, byteCount = payload.size()](bool ok, const QString &path, const QString &err) {
            if (!ok) {
                m_lastError = QStringLiteral("Failed to save output: %1").arg(err);
            } else {
                m_lastError.clear();
                m_statusMessage = QStringLiteral("Saved %1 bytes to %2").arg(byteCount).arg(QFileInfo(path).fileName());
            }
            emit stateChanged();
        },
        true /* binaryMode */);
}

QString CryptoCalcViewModel::generateRandomHex(int byteLength) const
{
    return ProtocolUtils::formatHex(CryptoEngine::randomBytes(qBound(1, byteLength, 64)));
}

void CryptoCalcViewModel::computeHashes(const QString &inputText, bool inputAsHex,
                                        bool useRange, const QString &startText,
                                        const QString &endOrLenText, bool useEndOffset,
                                        const QString &hmacKeyText, bool hmacKeyAsHex)
{
    m_lastError.clear();
    QByteArray keyBytes;
    if (!hmacKeyText.isEmpty() && !decodeField(hmacKeyText, hmacKeyAsHex, &keyBytes, &m_lastError, QStringLiteral("HMAC Key"))) {
        m_hashResults.clear();
        emit hashChanged();
        emit stateChanged();
        return;
    }

    if (!m_hashedFilePath.isEmpty()) {
        QFileInfo info(m_hashedFilePath);
        if (!info.isFile()) {
            m_lastError = QStringLiteral("File no longer exists: %1").arg(m_hashedFilePath);
            m_hashResults.clear();
            emit hashChanged();
            emit stateChanged();
            return;
        }
        m_hashedFileSize = info.size();
        qint64 offset = 0;
        qint64 length = 0;
        if (!CryptoEngine::resolveByteRange(m_hashedFileSize, useRange, startText, endOrLenText,
                                            useEndOffset, &offset, &length, &m_lastError)) {
            m_hashedRangeText = m_lastError;
            m_hashResults.clear();
            emit hashChanged();
            emit stateChanged();
            return;
        }

        m_hashResults = CryptoEngine::computeFileHashesRange(m_hashedFilePath, offset, length, keyBytes);
        if (!m_hashResults.value(QStringLiteral("ok")).toBool()) {
            m_lastError = m_hashResults.value(QStringLiteral("error")).toString();
            m_hashResults.clear();
        } else {
            m_hashedRangeText = describeRange(m_hashedFileSize, useRange, startText, endOrLenText, useEndOffset);
            m_statusMessage = QStringLiteral("Hashed %1 %2").arg(info.fileName(), m_hashedRangeText);
        }
        emit hashChanged();
        emit stateChanged();
        return;
    }

    m_statusMessage.clear();
    QByteArray dataBytes;
    if (!decodeField(inputText, inputAsHex, &dataBytes, &m_lastError, QStringLiteral("Input"))) {
        m_hashResults.clear();
        emit hashChanged();
        emit stateChanged();
        return;
    }

    m_hashedRangeText.clear();
    m_hashResults = CryptoEngine::computeAllHashes(dataBytes, keyBytes);
    emit hashChanged();
    emit stateChanged();
}

void CryptoCalcViewModel::pickAndHashFile(bool useRange, const QString &startText,
                                          const QString &endOrLenText, bool useEndOffset,
                                          const QString &hmacKeyText, bool hmacKeyAsHex)
{
    if (!m_exportService)
        return;
    const QString path = m_exportService->pickOpenFile(QStringLiteral("Select File to Compute Hash"),
                                                       QStringLiteral("ALL"));
    if (!path.isEmpty())
        hashFileUrl(path, useRange, startText, endOrLenText, useEndOffset, hmacKeyText, hmacKeyAsHex);
}

void CryptoCalcViewModel::hashFileUrl(const QString &pathOrUrl,
                                      bool useRange, const QString &startText,
                                      const QString &endOrLenText, bool useEndOffset,
                                      const QString &hmacKeyText, bool hmacKeyAsHex)
{
    const QString local = normalizeLocalPath(pathOrUrl);
    QFileInfo info(local);
    if (local.isEmpty() || !info.isFile())
        return;

    m_hashedFilePath = local;
    m_hashedFileSize = info.size();
    computeHashes(QString(), false, useRange, startText, endOrLenText, useEndOffset, hmacKeyText, hmacKeyAsHex);
}

void CryptoCalcViewModel::clearFileHash()
{
    m_hashedFilePath.clear();
    m_hashedFileSize = 0;
    m_hashedRangeText.clear();
    m_hashResults = CryptoEngine::computeAllHashes(QByteArray());
    m_statusMessage.clear();
    emit hashChanged();
    emit stateChanged();
}

QVariantMap CryptoCalcViewModel::convertEncoding(const QString &input, const QString &sourceFormat) const
{
    QVariantMap out;
    QByteArray bytes;
    const QString fmt = sourceFormat.trimmed().toUpper();

    if (fmt == QStringLiteral("HEX")) {
        bool ok = false;
        bytes = ProtocolUtils::parseHexPayload(input, &ok);
        if (!ok) {
            out.insert(QStringLiteral("ok"), false);
            out.insert(QStringLiteral("error"), QStringLiteral("Invalid HEX input"));
            return out;
        }
    } else if (fmt == QStringLiteral("BASE64")) {
        const auto dec = QByteArray::fromBase64Encoding(
            input.trimmed().toLatin1(),
            QByteArray::Base64Encoding | QByteArray::AbortOnBase64DecodingErrors);
        if (dec.decodingStatus != QByteArray::Base64DecodingStatus::Ok) {
            out.insert(QStringLiteral("ok"), false);
            out.insert(QStringLiteral("error"), QStringLiteral("Invalid Base64 input"));
            return out;
        }
        bytes = dec.decoded;
    } else if (fmt == QStringLiteral("BASE64URL")) {
        const auto dec = QByteArray::fromBase64Encoding(
            input.trimmed().toLatin1(),
            QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals | QByteArray::AbortOnBase64DecodingErrors);
        if (dec.decodingStatus != QByteArray::Base64DecodingStatus::Ok) {
            out.insert(QStringLiteral("ok"), false);
            out.insert(QStringLiteral("error"), QStringLiteral("Invalid Base64URL input"));
            return out;
        }
        bytes = dec.decoded;
    } else {
        bytes = input.toUtf8();
    }

    out.insert(QStringLiteral("ok"), true);
    out.insert(QStringLiteral("byteCount"), bytes.size());
    out.insert(QStringLiteral("hex"), ProtocolUtils::formatHex(bytes));
    out.insert(QStringLiteral("hexCompact"), QString::fromLatin1(bytes.toHex().toUpper()));
    out.insert(QStringLiteral("base64"), QString::fromLatin1(bytes.toBase64()));
    out.insert(QStringLiteral("base64Url"), QString::fromLatin1(bytes.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)));
    out.insert(QStringLiteral("utf8"), QString::fromUtf8(bytes));
    out.insert(QStringLiteral("ascii"), ProtocolUtils::formatAscii(bytes));
    return out;
}

void CryptoCalcViewModel::copyText(const QString &text)
{
    if (m_clipboard && !text.isEmpty()) {
        m_clipboard->copyText(text);
        m_lastError.clear();
        m_statusMessage = QStringLiteral("Copied to clipboard");
        emit stateChanged();
    }
}
