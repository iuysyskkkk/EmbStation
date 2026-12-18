#include "ProtocolUtils.h"

namespace ProtocolUtils {

QByteArray parseHexPayload(const QString &text, bool *ok)
{
    if (ok)
        *ok = true;

    QString compact;
    compact.reserve(text.size());
    for (int i = 0; i < text.size(); ++i) {
        const QChar ch = text.at(i);
        if (ch == QLatin1Char('0') && i + 1 < text.size()
            && (text.at(i + 1) == QLatin1Char('x') || text.at(i + 1) == QLatin1Char('X'))) {
            const bool atTokenStart = (i == 0)
                || text.at(i - 1).isSpace()
                || text.at(i - 1) == QLatin1Char(',')
                || text.at(i - 1) == QLatin1Char(':')
                || text.at(i - 1) == QLatin1Char('-');
            if (atTokenStart) {
                ++i;
                continue;
            }
        }
        if (ch.isSpace() || ch == QLatin1Char(',') || ch == QLatin1Char(':') || ch == QLatin1Char('-'))
            continue;
        compact.append(ch);
    }

    if (compact.isEmpty())
        return QByteArray();

    if (compact.size() % 2 != 0) {
        if (ok)
            *ok = false;
        return QByteArray();
    }

    for (const QChar ch : compact) {
        const QChar upper = ch.toUpper();
        if (!ch.isDigit() && (upper < QLatin1Char('A') || upper > QLatin1Char('F'))) {
            if (ok)
                *ok = false;
            return QByteArray();
        }
    }

    return QByteArray::fromHex(compact.toLatin1());
}

QString formatHex(const QByteArray &bytes, int maxBytes)
{
    if (bytes.isEmpty())
        return QString();

    if (maxBytes > 0 && bytes.size() > maxBytes) {
        const QByteArray preview = bytes.left(maxBytes);
        return QString::fromLatin1(preview.toHex(' ').toUpper())
               + QStringLiteral(" ...(+%1B)").arg(bytes.size() - maxBytes);
    }

    return QString::fromLatin1(bytes.toHex(' ').toUpper());
}

QString formatAscii(const QByteArray &bytes)
{
    if (bytes.isEmpty())
        return QString();

    QString out;
    out.reserve(bytes.size());
    for (int i = 0; i < bytes.size(); ++i) {
        const unsigned char b = static_cast<unsigned char>(bytes.at(i));
        if (b == '\r')
            continue;
        if (b == '\n')
            out.append(QStringLiteral("\\n"));
        else if (b == '\t')
            out.append(QLatin1Char(' '));
        else if (b >= 32 && b <= 126)
            out.append(QLatin1Char(static_cast<char>(b)));
        else
            out.append(QLatin1Char('.'));
    }
    return out;
}

QByteArray applyNewline(QByteArray payload, const QString &newlineMode)
{
    const QString mode = newlineMode.trimmed().toUpper();
    if (mode == QStringLiteral("CR"))
        payload.append('\r');
    else if (mode == QStringLiteral("LF"))
        payload.append('\n');
    else if (mode == QStringLiteral("CRLF"))
        payload.append("\r\n");

    return payload;
}

quint16 crc16Modbus(const QByteArray &data)
{
    quint16 crc = 0xFFFF;
    for (int i = 0; i < data.size(); ++i) {
        crc ^= static_cast<quint8>(data.at(i));
        for (int bit = 0; bit < 8; ++bit) {
            if (crc & 0x0001)
                crc = static_cast<quint16>((crc >> 1) ^ 0xA001);
            else
                crc >>= 1;
        }
    }
    return crc;
}

quint16 crc16Ccitt(const QByteArray &data)
{
    quint16 crc = 0xFFFF;
    for (int i = 0; i < data.size(); ++i) {
        crc ^= static_cast<quint16>(static_cast<quint8>(data.at(i))) << 8;
        for (int bit = 0; bit < 8; ++bit) {
            if (crc & 0x8000)
                crc = static_cast<quint16>((crc << 1) ^ 0x1021);
            else
                crc = static_cast<quint16>(crc << 1);
        }
    }
    return crc;
}

quint32 crc32Ieee(const QByteArray &data)
{
    quint32 crc = 0xFFFFFFFFu;
    for (int i = 0; i < data.size(); ++i) {
        crc ^= static_cast<quint8>(data.at(i));
        for (int bit = 0; bit < 8; ++bit) {
            if (crc & 1u)
                crc = (crc >> 1) ^ 0xEDB88320u;
            else
                crc >>= 1;
        }
    }
    return ~crc;
}

quint8 checksumSum8(const QByteArray &data)
{
    quint8 sum = 0;
    for (char c : data)
        sum = static_cast<quint8>(sum + static_cast<quint8>(c));
    return sum;
}

quint8 checksumXor8(const QByteArray &data)
{
    quint8 x = 0;
    for (char c : data)
        x ^= static_cast<quint8>(c);
    return x;
}

QByteArray appendChecksum(QByteArray payload, const QString &checksumMode)
{
    const QString mode = checksumMode.trimmed().toUpper();
    if (mode.isEmpty() || mode == QStringLiteral("NONE") || payload.isEmpty())
        return payload;

    if (mode == QStringLiteral("CRC16-MODBUS") || mode == QStringLiteral("CRC16-MODBUS-LE")) {
        const quint16 crc = crc16Modbus(payload);
        payload.append(static_cast<char>(crc & 0xFF));
        payload.append(static_cast<char>((crc >> 8) & 0xFF));
    } else if (mode == QStringLiteral("CRC16-MODBUS-BE")) {
        const quint16 crc = crc16Modbus(payload);
        payload.append(static_cast<char>((crc >> 8) & 0xFF));
        payload.append(static_cast<char>(crc & 0xFF));
    } else if (mode == QStringLiteral("CRC16-CCITT")) {
        const quint16 crc = crc16Ccitt(payload);
        payload.append(static_cast<char>((crc >> 8) & 0xFF));
        payload.append(static_cast<char>(crc & 0xFF));
    } else if (mode == QStringLiteral("SUM8")) {
        payload.append(static_cast<char>(checksumSum8(payload)));
    } else if (mode == QStringLiteral("XOR8")) {
        payload.append(static_cast<char>(checksumXor8(payload)));
    }

    return payload;
}

QString makeCsvField(const QString &value)
{
    QString out = value;
    out.replace(QLatin1Char('"'), QStringLiteral("\"\""));
    return QStringLiteral("\"") + out + QStringLiteral("\"");
}

QString formatByteRate(double bytesPerSec)
{
    if (bytesPerSec < 1024.0)
        return QStringLiteral("%1 B/s").arg(static_cast<qint64>(bytesPerSec + 0.5));
    if (bytesPerSec < 1024.0 * 1024.0)
        return QStringLiteral("%1 KB/s").arg(bytesPerSec / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 MB/s").arg(bytesPerSec / (1024.0 * 1024.0), 0, 'f', 2);
}

} // namespace ProtocolUtils
