#include "ProtocolCalcViewModel.h"
#include "core/ClipboardHelper.h"
#include "core/ProtocolUtils.h"

#include <QtEndian>
#include <cstring>

ProtocolCalcViewModel::ProtocolCalcViewModel(ClipboardHelper *clipboard, QObject *parent)
    : QObject(parent)
    , m_clipboard(clipboard)
{
}

QVariantMap ProtocolCalcViewModel::analyze(const QString &input, bool asHex) const
{
    QVariantMap r;
    bool ok = true;
    const QByteArray bytes = asHex
        ? ProtocolUtils::parseHexPayload(input, &ok)
        : input.toUtf8();

    r.insert(QStringLiteral("valid"), ok);
    r.insert(QStringLiteral("byteLength"), ok ? bytes.size() : 0);
    if (!ok || bytes.isEmpty()) {
        r.insert(QStringLiteral("hex"), QString());
        r.insert(QStringLiteral("ascii"), QString());
        r.insert(QStringLiteral("crc16ModbusLe"), QStringLiteral("—"));
        r.insert(QStringLiteral("crc16ModbusBe"), QStringLiteral("—"));
        r.insert(QStringLiteral("crc16Ccitt"), QStringLiteral("—"));
        r.insert(QStringLiteral("crc32"), QStringLiteral("—"));
        r.insert(QStringLiteral("sum8"), QStringLiteral("—"));
        r.insert(QStringLiteral("xor8"), QStringLiteral("—"));
        r.insert(QStringLiteral("frameModbusLe"), QString());
        r.insert(QStringLiteral("uint16Le"), QStringLiteral("—"));
        r.insert(QStringLiteral("uint16Be"), QStringLiteral("—"));
        r.insert(QStringLiteral("int32Le"), QStringLiteral("—"));
        r.insert(QStringLiteral("int32Be"), QStringLiteral("—"));
        r.insert(QStringLiteral("float32Le"), QStringLiteral("—"));
        r.insert(QStringLiteral("float32Be"), QStringLiteral("—"));
        return r;
    }

    const quint16 modbus = ProtocolUtils::crc16Modbus(bytes);
    const quint16 ccitt = ProtocolUtils::crc16Ccitt(bytes);
    const quint32 crc32 = ProtocolUtils::crc32Ieee(bytes);
    const quint8 sum8 = ProtocolUtils::checksumSum8(bytes);
    const quint8 xor8 = ProtocolUtils::checksumXor8(bytes);

    QByteArray modbusLeBytes;
    modbusLeBytes.append(static_cast<char>(modbus & 0xFF));
    modbusLeBytes.append(static_cast<char>((modbus >> 8) & 0xFF));

    QByteArray modbusBeBytes;
    modbusBeBytes.append(static_cast<char>((modbus >> 8) & 0xFF));
    modbusBeBytes.append(static_cast<char>(modbus & 0xFF));

    r.insert(QStringLiteral("hex"), ProtocolUtils::formatHex(bytes));
    r.insert(QStringLiteral("ascii"), ProtocolUtils::formatAscii(bytes));
    r.insert(QStringLiteral("crc16ModbusLe"), ProtocolUtils::formatHex(modbusLeBytes));
    r.insert(QStringLiteral("crc16ModbusBe"), ProtocolUtils::formatHex(modbusBeBytes));
    r.insert(QStringLiteral("crc16Ccitt"),
             QStringLiteral("0x") + QStringLiteral("%1").arg(ccitt, 4, 16, QLatin1Char('0')).toUpper());
    r.insert(QStringLiteral("crc32"),
             QStringLiteral("0x") + QStringLiteral("%1").arg(crc32, 8, 16, QLatin1Char('0')).toUpper());
    r.insert(QStringLiteral("sum8"),
             QStringLiteral("0x") + QStringLiteral("%1").arg(sum8, 2, 16, QLatin1Char('0')).toUpper());
    r.insert(QStringLiteral("xor8"),
             QStringLiteral("0x") + QStringLiteral("%1").arg(xor8, 2, 16, QLatin1Char('0')).toUpper());
    r.insert(QStringLiteral("frameModbusLe"),
             ProtocolUtils::formatHex(ProtocolUtils::appendChecksum(bytes, QStringLiteral("CRC16-Modbus"))));

    if (bytes.size() >= 2) {
        const quint16 u16le = qFromLittleEndian<quint16>(reinterpret_cast<const uchar*>(bytes.constData()));
        const quint16 u16be = qFromBigEndian<quint16>(reinterpret_cast<const uchar*>(bytes.constData()));
        r.insert(QStringLiteral("uint16Le"), QString::number(u16le));
        r.insert(QStringLiteral("uint16Be"), QString::number(u16be));
    } else {
        r.insert(QStringLiteral("uint16Le"), QStringLiteral("—"));
        r.insert(QStringLiteral("uint16Be"), QStringLiteral("—"));
    }

    if (bytes.size() >= 4) {
        const qint32 i32le = qFromLittleEndian<qint32>(reinterpret_cast<const uchar*>(bytes.constData()));
        const qint32 i32be = qFromBigEndian<qint32>(reinterpret_cast<const uchar*>(bytes.constData()));
        const quint32 fBitsLe = qFromLittleEndian<quint32>(reinterpret_cast<const uchar*>(bytes.constData()));
        const quint32 fBitsBe = qFromBigEndian<quint32>(reinterpret_cast<const uchar*>(bytes.constData()));
        float fLe = 0.0f;
        float fBe = 0.0f;
        std::memcpy(&fLe, &fBitsLe, sizeof(float));
        std::memcpy(&fBe, &fBitsBe, sizeof(float));
        r.insert(QStringLiteral("int32Le"), QString::number(i32le));
        r.insert(QStringLiteral("int32Be"), QString::number(i32be));
        r.insert(QStringLiteral("float32Le"), QString::number(static_cast<double>(fLe), 'g', 7));
        r.insert(QStringLiteral("float32Be"), QString::number(static_cast<double>(fBe), 'g', 7));
    } else {
        r.insert(QStringLiteral("int32Le"), QStringLiteral("—"));
        r.insert(QStringLiteral("int32Be"), QStringLiteral("—"));
        r.insert(QStringLiteral("float32Le"), QStringLiteral("—"));
        r.insert(QStringLiteral("float32Be"), QStringLiteral("—"));
    }

    return r;
}

QString ProtocolCalcViewModel::asciiToHex(const QString &text) const
{
    return ProtocolUtils::formatHex(text.toUtf8());
}

QString ProtocolCalcViewModel::hexToAscii(const QString &hexText) const
{
    bool ok = true;
    const QByteArray bytes = ProtocolUtils::parseHexPayload(hexText, &ok);
    return ok ? ProtocolUtils::formatAscii(bytes) : QString();
}

void ProtocolCalcViewModel::copyText(const QString &text) const
{
    if (m_clipboard)
        m_clipboard->copyText(text);
}
