#ifndef BLEADVPARSER_H
#define BLEADVPARSER_H

#include <QBluetoothDeviceInfo>
#include <QByteArray>
#include <QString>
#include <QVariantList>
#include <QVector>

struct BleAdSection {
    quint8 type = 0;
    QByteArray data;
    bool fromScanResponse = false;
};

struct BleParsedAdvPacket {
    QString rawPacketHex;       // Standard [Len][Type][Data]... HEX string (nRF Connect RAW format)
    QVariantList adRecords;     // List of { typeHex, typeName, valueText, rawHex, lenByte }
    QString localName;
    QString manufacturerSummary;
    QString servicesSummary;
    QString advDataPreview;     // Compact single-line summary for collapsed device card
    QString txPowerText;
    QString flagsText;
    int serviceCount = 0;
    bool isIBeacon = false;
};

class BleAdvParser
{
public:
    static QString adTypeName(quint8 adType);
    static QString decodeFlags(quint8 flagsByte);
    static QString decodeAppearance(quint16 appearance);

    // Parse raw AD sections (from WinRT DataSections or raw BLE packet bytes)
    static BleParsedAdvPacket parseSections(const QVector<BleAdSection> &sections);

    // Parse raw contiguous BLE advertising payload ([Len][Type][Data]...)
    static QVector<BleAdSection> splitRawPacket(const QByteArray &rawBytes);

    // Fallback builder from Qt QBluetoothDeviceInfo (for non-WinRT kits)
    static QVector<BleAdSection> sectionsFromDeviceInfo(const QBluetoothDeviceInfo &info);
};

#endif // BLEADVPARSER_H
