#include "BleAdvParser.h"

#include "GattUuidRegistry.h"
#include "core/ProtocolUtils.h"

#include <QBluetoothUuid>
#include <QStringList>
#include <QVariantMap>

namespace {
inline quint16 readU16LE(const char *p)
{
    return static_cast<quint16>(static_cast<quint8>(p[0]))
         | (static_cast<quint16>(static_cast<quint8>(p[1])) << 8);
}

inline quint16 readU16BE(const char *p)
{
    return (static_cast<quint16>(static_cast<quint8>(p[0])) << 8)
         | static_cast<quint16>(static_cast<quint8>(p[1]));
}

inline quint32 readU32LE(const char *p)
{
    return static_cast<quint32>(static_cast<quint8>(p[0]))
         | (static_cast<quint32>(static_cast<quint8>(p[1])) << 8)
         | (static_cast<quint32>(static_cast<quint8>(p[2])) << 16)
         | (static_cast<quint32>(static_cast<quint8>(p[3])) << 24);
}

QString format128BitUuidLE(const char *p)
{
    // BLE over-the-air 128-bit UUID is Little-Endian; reverse to canonical big-endian UUID string
    QByteArray be(16, '\0');
    for (int i = 0; i < 16; ++i)
        be[i] = p[15 - i];
    const QString hex = QString::fromLatin1(be.toHex().toUpper());
    return QStringLiteral("%1-%2-%3-%4-%5")
        .arg(hex.mid(0, 8), hex.mid(8, 4), hex.mid(12, 4), hex.mid(16, 4), hex.mid(20, 12));
}

QString hexPrefix(quint32 val, int width)
{
    return QStringLiteral("0x") + QStringLiteral("%1").arg(val, width, 16, QLatin1Char('0')).toUpper();
}

QString format128BitUuidBE(const char *p)
{
    const QString hex = QString::fromLatin1(QByteArray(p, 16).toHex().toUpper());
    return QStringLiteral("%1-%2-%3-%4-%5")
        .arg(hex.mid(0, 8), hex.mid(8, 4), hex.mid(12, 4), hex.mid(16, 4), hex.mid(20, 12));
}
} // namespace

QString BleAdvParser::adTypeName(quint8 adType)
{
    switch (adType) {
    case 0x01: return QStringLiteral("Flags");
    case 0x02: return QStringLiteral("Incomplete List of 16-bit Service UUIDs");
    case 0x03: return QStringLiteral("Complete List of 16-bit Service UUIDs");
    case 0x04: return QStringLiteral("Incomplete List of 32-bit Service UUIDs");
    case 0x05: return QStringLiteral("Complete List of 32-bit Service UUIDs");
    case 0x06: return QStringLiteral("Incomplete List of 128-bit Service UUIDs");
    case 0x07: return QStringLiteral("Complete List of 128-bit Service UUIDs");
    case 0x08: return QStringLiteral("Shortened Local Name");
    case 0x09: return QStringLiteral("Complete Local Name");
    case 0x0A: return QStringLiteral("Tx Power Level");
    case 0x0D: return QStringLiteral("Class of Device");
    case 0x12: return QStringLiteral("Peripheral Connection Interval Range");
    case 0x14: return QStringLiteral("List of 16-bit Service Solicitation UUIDs");
    case 0x15: return QStringLiteral("List of 128-bit Service Solicitation UUIDs");
    case 0x16: return QStringLiteral("Service Data - 16-bit UUID");
    case 0x17: return QStringLiteral("Public Target Address");
    case 0x18: return QStringLiteral("Random Target Address");
    case 0x19: return QStringLiteral("Appearance");
    case 0x1A: return QStringLiteral("Advertising Interval");
    case 0x1B: return QStringLiteral("LE Bluetooth Device Address");
    case 0x1C: return QStringLiteral("LE Role");
    case 0x20: return QStringLiteral("Service Data - 32-bit UUID");
    case 0x21: return QStringLiteral("Service Data - 128-bit UUID");
    case 0x24: return QStringLiteral("URI");
    case 0x2A: return QStringLiteral("Broadcast Name");
    case 0xFF: return QStringLiteral("Manufacturer Specific Data");
    default:   return QStringLiteral("AD Type %1").arg(hexPrefix(adType, 2));
    }
}

QString BleAdvParser::decodeFlags(quint8 f)
{
    QStringList parts;
    if (f & 0x01u) parts << QStringLiteral("LE Limited Discoverable");
    if (f & 0x02u) parts << QStringLiteral("LE General Discoverable");
    if (f & 0x04u) parts << QStringLiteral("BR/EDR Not Supported");
    if (f & 0x08u) parts << QStringLiteral("LE+BR/EDR (Controller)");
    if (f & 0x10u) parts << QStringLiteral("LE+BR/EDR (Host)");
    if (parts.isEmpty())
        return hexPrefix(f, 2);
    return parts.join(QStringLiteral(", "));
}

QString BleAdvParser::decodeAppearance(quint16 a)
{
    const QString hex = hexPrefix(a, 4);
    switch (a) {
    case 0x0040: return QStringLiteral("Phone (%1)").arg(hex);
    case 0x0080: return QStringLiteral("Computer (%1)").arg(hex);
    case 0x00C0:
    case 0x00C1: return QStringLiteral("Watch (%1)").arg(hex);
    case 0x0200: return QStringLiteral("Generic Tag (%1)").arg(hex);
    case 0x0340: return QStringLiteral("Heart Rate Sensor (%1)").arg(hex);
    case 0x03C0: return QStringLiteral("HID (%1)").arg(hex);
    case 0x03C1: return QStringLiteral("Keyboard (%1)").arg(hex);
    case 0x03C2: return QStringLiteral("Mouse (%1)").arg(hex);
    case 0x03C4: return QStringLiteral("Gamepad (%1)").arg(hex);
    case 0x0940:
    case 0x0941: return QStringLiteral("Audio / Earbuds (%1)").arg(hex);
    default:     return hex;
    }
}

QVector<BleAdSection> BleAdvParser::splitRawPacket(const QByteArray &rawBytes)
{
    QVector<BleAdSection> out;
    int pos = 0;
    const int n = rawBytes.size();
    while (pos < n) {
        const quint8 len = static_cast<quint8>(rawBytes[pos]);
        if (len == 0)
            break;
        if (pos + 1 + len > n)
            break;
        BleAdSection sec;
        sec.type = static_cast<quint8>(rawBytes[pos + 1]);
        sec.data = rawBytes.mid(pos + 2, len - 1);
        out.push_back(std::move(sec));
        pos += 1 + len;
    }
    return out;
}

QVector<BleAdSection> BleAdvParser::sectionsFromDeviceInfo(const QBluetoothDeviceInfo &info)
{
    QVector<BleAdSection> sections;

    if (!info.name().trimmed().isEmpty()) {
        BleAdSection nameSec;
        nameSec.type = 0x09;
        nameSec.data = info.name().trimmed().toUtf8();
        sections.push_back(std::move(nameSec));
    }

    const auto svcs = info.serviceUuids();
    QByteArray uuid16Bytes;
    QByteArray uuid128Bytes;
    for (const QBluetoothUuid &u : svcs) {
        bool ok16 = false;
        const quint16 u16 = u.toUInt16(&ok16);
        if (ok16) {
            uuid16Bytes.append(static_cast<char>(u16 & 0xFFu));
            uuid16Bytes.append(static_cast<char>((u16 >> 8) & 0xFFu));
        } else {
            const QByteArray be = u.toRfc4122();
            if (be.size() == 16) {
                for (int i = 15; i >= 0; --i)
                    uuid128Bytes.append(be.at(i));
            }
        }
    }
    if (!uuid16Bytes.isEmpty())
        sections.push_back({ 0x03, uuid16Bytes });
    if (!uuid128Bytes.isEmpty())
        sections.push_back({ 0x07, uuid128Bytes });

    const auto svcData = info.serviceData();
    for (auto it = svcData.cbegin(); it != svcData.cend(); ++it) {
        bool ok16 = false;
        const quint16 u16 = it.key().toUInt16(&ok16);
        if (ok16) {
            QByteArray payload;
            payload.append(static_cast<char>(u16 & 0xFFu));
            payload.append(static_cast<char>((u16 >> 8) & 0xFFu));
            payload.append(it.value());
            sections.push_back({ 0x16, payload });
        }
    }

    const auto manuData = info.manufacturerData();
    for (auto it = manuData.cbegin(); it != manuData.cend(); ++it) {
        QByteArray payload;
        const quint16 cid = it.key();
        payload.append(static_cast<char>(cid & 0xFFu));
        payload.append(static_cast<char>((cid >> 8) & 0xFFu));
        payload.append(it.value());
        sections.push_back({ 0xFF, payload });
    }

    return sections;
}

BleParsedAdvPacket BleAdvParser::parseSections(const QVector<BleAdSection> &sections)
{
    BleParsedAdvPacket result;
    QByteArray fullRaw;
    QStringList manuList;
    QStringList svcSummaryList;
    QStringList previewParts;

    for (const BleAdSection &sec : sections) {
        const int lenByte = qMin(255, sec.data.size() + 1);
        fullRaw.append(static_cast<char>(lenByte));
        fullRaw.append(static_cast<char>(sec.type));
        fullRaw.append(sec.data);

        const QString typeHex = hexPrefix(sec.type, 2);
        const QString typeName = adTypeName(sec.type);
        const QString rawHex = ProtocolUtils::formatHex(sec.data);
        QString valueText = rawHex.isEmpty() ? QStringLiteral("(empty)") : (QStringLiteral("0x") + QString(rawHex).remove(QLatin1Char(' ')));

        switch (sec.type) {
        case 0x01: // Flags
            if (!sec.data.isEmpty()) {
                const quint8 f = static_cast<quint8>(sec.data[0]);
                valueText = QStringLiteral("%1 (%2)").arg(hexPrefix(f, 2), decodeFlags(f));
                result.flagsText = decodeFlags(f);
            }
            break;

        case 0x02:
        case 0x03: { // 16-bit Service UUIDs
            QStringList items;
            for (int i = 0; i + 2 <= sec.data.size(); i += 2) {
                const quint16 u16 = readU16LE(sec.data.constData() + i);
                const QString shortHex = hexPrefix(u16, 4);
                const QString sName = GattUuidRegistry::serviceName(QBluetoothUuid(u16));
                if (!svcSummaryList.contains(shortHex))
                    svcSummaryList << shortHex;
                items << (sName.startsWith(QStringLiteral("Custom")) ? shortHex : QStringLiteral("%1 (%2)").arg(sName, shortHex));
                ++result.serviceCount;
            }
            if (!items.isEmpty())
                valueText = items.join(QStringLiteral(", "));
            break;
        }

        case 0x04:
        case 0x05: { // 32-bit Service UUIDs
            QStringList items;
            for (int i = 0; i + 4 <= sec.data.size(); i += 4) {
                const quint32 u32 = readU32LE(sec.data.constData() + i);
                const QString s = hexPrefix(u32, 8);
                if (!svcSummaryList.contains(s))
                    svcSummaryList << s;
                items << s;
                ++result.serviceCount;
            }
            if (!items.isEmpty())
                valueText = items.join(QStringLiteral(", "));
            break;
        }

        case 0x06:
        case 0x07: { // 128-bit Service UUIDs
            QStringList items;
            for (int i = 0; i + 16 <= sec.data.size(); i += 16) {
                const QString uStr = format128BitUuidLE(sec.data.constData() + i);
                const QBluetoothUuid bu(uStr);
                const QString sName = GattUuidRegistry::serviceName(bu);
                const QString shortLabel = sName.startsWith(QStringLiteral("Custom"))
                                               ? uStr.left(8)
                                               : sName;
                if (!svcSummaryList.contains(shortLabel))
                    svcSummaryList << shortLabel;
                items << (sName.startsWith(QStringLiteral("Custom")) ? uStr : QStringLiteral("%1 (%2)").arg(sName, uStr));
                ++result.serviceCount;
            }
            if (!items.isEmpty())
                valueText = items.join(QStringLiteral(", "));
            break;
        }

        case 0x08:
        case 0x09: // Local Name
            valueText = QString::fromUtf8(sec.data);
            if (sec.type == 0x09 || result.localName.isEmpty())
                result.localName = valueText;
            break;

        case 0x0A: // Tx Power
            if (!sec.data.isEmpty()) {
                const int tx = static_cast<int8_t>(sec.data[0]);
                valueText = QStringLiteral("%1 dBm").arg(tx);
                result.txPowerText = valueText;
            }
            break;

        case 0x16: // Service Data 16-bit
            if (sec.data.size() >= 2) {
                const quint16 u16 = readU16LE(sec.data.constData());
                const QString shortHex = hexPrefix(u16, 4);
                const QString dataHex = ProtocolUtils::formatHex(sec.data.mid(2));
                valueText = QStringLiteral("UUID %1: %2").arg(shortHex, dataHex.isEmpty() ? QStringLiteral("(none)") : dataHex);
                previewParts << QStringLiteral("SvcData(%1): %2").arg(shortHex, dataHex);
            }
            break;

        case 0x19: // Appearance
            if (sec.data.size() >= 2)
                valueText = decodeAppearance(readU16LE(sec.data.constData()));
            break;

        case 0xFF: // Manufacturer Specific Data
            if (sec.data.size() >= 2) {
                const quint16 cid = readU16LE(sec.data.constData());
                const QString cname = GattUuidRegistry::companyName(cid);
                const QByteArray body = sec.data.mid(2);
                const QString cidHex = hexPrefix(cid, 4);
                const QString bodyHex = ProtocolUtils::formatHex(body);
                if (!manuList.contains(cname))
                    manuList << cname;

                // Detect Apple iBeacon: Company 0x004C + 0x02 0x15 + 16B UUID + 2B Major + 2B Minor + 1B TxPower
                if (cid == 0x004Cu && body.size() >= 23
                    && static_cast<quint8>(body[0]) == 0x02u
                    && static_cast<quint8>(body[1]) == 0x15u) {
                    result.isIBeacon = true;
                    const QString ibUuid = format128BitUuidBE(body.constData() + 2);
                    const quint16 major = readU16BE(body.constData() + 18);
                    const quint16 minor = readU16BE(body.constData() + 20);
                    const int txRef = static_cast<int8_t>(body[22]);
                    valueText = QStringLiteral("%1 (%2) · iBeacon UUID=%3 Major=%4 Minor=%5 Tx=%6 dBm")
                                    .arg(cname, cidHex, ibUuid).arg(major).arg(minor).arg(txRef);
                    previewParts << QStringLiteral("iBeacon Maj:%1 Min:%2").arg(major).arg(minor);
                } else {
                    const QString header = (cname == cidHex)
                                               ? QStringLiteral("Company %1").arg(cidHex)
                                               : QStringLiteral("%1 (%2)").arg(cname, cidHex);
                    // Extract optional printable ASCII hint if payload has a readable string (e.g. "robot-304")
                    QString asciiRun;
                    QString bestAscii;
                    for (char ch : body) {
                        const unsigned char uc = static_cast<unsigned char>(ch);
                        if (uc >= 0x20u && uc <= 0x7Eu) {
                            asciiRun.append(QLatin1Char(ch));
                        } else {
                            if (asciiRun.size() > bestAscii.size())
                                bestAscii = asciiRun;
                            asciiRun.clear();
                        }
                    }
                    if (asciiRun.size() > bestAscii.size())
                        bestAscii = asciiRun;
                    const QString asciiHint = bestAscii.trimmed().size() >= 4
                                                  ? QStringLiteral("  (\"%1\")").arg(bestAscii.trimmed())
                                                  : QString();
                    valueText = QStringLiteral("%1: %2%3")
                                    .arg(header, bodyHex.isEmpty() ? QStringLiteral("(none)") : bodyHex, asciiHint);
                    previewParts << QStringLiteral("Mfr(%1): %2").arg(cidHex, bodyHex);
                }
            }
            break;

        default:
            break;
        }

        QVariantMap rec;
        rec.insert(QStringLiteral("type"), static_cast<int>(sec.type));
        rec.insert(QStringLiteral("typeHex"), typeHex);
        rec.insert(QStringLiteral("typeName"), typeName);
        rec.insert(QStringLiteral("valueText"), valueText);
        rec.insert(QStringLiteral("rawHex"), rawHex);
        rec.insert(QStringLiteral("lenByte"), lenByte);
        rec.insert(QStringLiteral("fromScanResponse"), sec.fromScanResponse);
        result.adRecords.append(rec);
    }

    result.rawPacketHex = ProtocolUtils::formatHex(fullRaw);
    result.manufacturerSummary = manuList.join(QStringLiteral(", "));
    result.servicesSummary = svcSummaryList.join(QStringLiteral(", "));
    if (!previewParts.isEmpty())
        result.advDataPreview = previewParts.join(QStringLiteral(" · "));
    else if (!result.rawPacketHex.isEmpty())
        result.advDataPreview = result.rawPacketHex;

    return result;
}
