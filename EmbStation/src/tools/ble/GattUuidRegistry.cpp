#include "GattUuidRegistry.h"

#include <QHash>

namespace GattUuidRegistry {

namespace {

QString normalizedFullUuid(const QBluetoothUuid &uuid)
{
    return uuid.toString(QUuid::WithoutBraces).toUpper();
}

const QHash<quint16, QString> &standardServices()
{
    static const QHash<quint16, QString> map = {
        { 0x1800, QStringLiteral("Generic Access") },
        { 0x1801, QStringLiteral("Generic Attribute") },
        { 0x1802, QStringLiteral("Immediate Alert") },
        { 0x1803, QStringLiteral("Link Loss") },
        { 0x1804, QStringLiteral("Tx Power") },
        { 0x1805, QStringLiteral("Current Time") },
        { 0x1806, QStringLiteral("Reference Time Update") },
        { 0x1807, QStringLiteral("Next DST Change") },
        { 0x1808, QStringLiteral("Glucose") },
        { 0x1809, QStringLiteral("Health Thermometer") },
        { 0x180A, QStringLiteral("Device Information") },
        { 0x180D, QStringLiteral("Heart Rate") },
        { 0x180E, QStringLiteral("Phone Alert Status") },
        { 0x180F, QStringLiteral("Battery Service") },
        { 0x1810, QStringLiteral("Blood Pressure") },
        { 0x1811, QStringLiteral("Alert Notification") },
        { 0x1812, QStringLiteral("Human Interface Device") },
        { 0x1813, QStringLiteral("Scan Parameters") },
        { 0x1814, QStringLiteral("Running Speed & Cadence") },
        { 0x1815, QStringLiteral("Automation IO") },
        { 0x1816, QStringLiteral("Cycling Speed & Cadence") },
        { 0x1818, QStringLiteral("Cycling Power") },
        { 0x1819, QStringLiteral("Location & Navigation") },
        { 0x181A, QStringLiteral("Environmental Sensing") },
        { 0x181B, QStringLiteral("Body Composition") },
        { 0x181C, QStringLiteral("User Data") },
        { 0x181D, QStringLiteral("Weight Scale") },
        { 0x181E, QStringLiteral("Bond Management") },
        { 0x181F, QStringLiteral("Continuous Glucose") },
        { 0x1822, QStringLiteral("Pulse Oximeter") },
        { 0x1826, QStringLiteral("Fitness Machine") },
        { 0x1827, QStringLiteral("Mesh Provisioning") },
        { 0x1828, QStringLiteral("Mesh Proxy") },
        { 0xFE59, QStringLiteral("Nordic Secure DFU") },
        { 0xFE95, QStringLiteral("Xiaomi Mi Service") },
        { 0xFEAA, QStringLiteral("Google Eddystone") },
        { 0xFEE7, QStringLiteral("Tencent WeChat BLE") },
        { 0xFFE0, QStringLiteral("UART / Serial Service (FFE0)") },
        { 0xFFF0, QStringLiteral("Vendor Data Service (FFF0)") },
        { 0xFFFF, QStringLiteral("Espressif BluFi Service") }
    };
    return map;
}

const QHash<QString, QString> &vendorServices()
{
    static const QHash<QString, QString> map = {
        { QStringLiteral("6E400001-B5A3-F393-E0A9-E50E24DCCA9E"), QStringLiteral("Nordic UART Service (NUS)") },
        { QStringLiteral("00001530-1212-EFDE-1523-785FEABCD123"), QStringLiteral("Nordic Legacy DFU") },
        { QStringLiteral("7905F431-B5CE-4E99-A40F-4B1E122D00D0"), QStringLiteral("Apple Notification Center (ANCS)") },
        { QStringLiteral("89D3502B-0F36-433A-8EF4-C502AD55F8DC"), QStringLiteral("Apple Media Service (AMS)") },
        { QStringLiteral("F000FFC0-0451-4000-B000-000000000000"), QStringLiteral("TI OAD Service") }
    };
    return map;
}

const QHash<quint16, QString> &standardCharacteristics()
{
    static const QHash<quint16, QString> map = {
        { 0x2A00, QStringLiteral("Device Name") },
        { 0x2A01, QStringLiteral("Appearance") },
        { 0x2A02, QStringLiteral("Peripheral Privacy Flag") },
        { 0x2A03, QStringLiteral("Reconnection Address") },
        { 0x2A04, QStringLiteral("Peripheral Preferred Conn Params") },
        { 0x2A05, QStringLiteral("Service Changed") },
        { 0x2A06, QStringLiteral("Alert Level") },
        { 0x2A07, QStringLiteral("Tx Power Level") },
        { 0x2A19, QStringLiteral("Battery Level") },
        { 0x2A1C, QStringLiteral("Temperature Measurement") },
        { 0x2A23, QStringLiteral("System ID") },
        { 0x2A24, QStringLiteral("Model Number String") },
        { 0x2A25, QStringLiteral("Serial Number String") },
        { 0x2A26, QStringLiteral("Firmware Revision String") },
        { 0x2A27, QStringLiteral("Hardware Revision String") },
        { 0x2A28, QStringLiteral("Software Revision String") },
        { 0x2A29, QStringLiteral("Manufacturer Name String") },
        { 0x2A2A, QStringLiteral("IEEE 11073 Regulatory Cert") },
        { 0x2A2B, QStringLiteral("Current Time") },
        { 0x2A37, QStringLiteral("Heart Rate Measurement") },
        { 0x2A38, QStringLiteral("Body Sensor Location") },
        { 0x2A39, QStringLiteral("Heart Rate Control Point") },
        { 0x2A4A, QStringLiteral("HID Information") },
        { 0x2A4B, QStringLiteral("Report Map") },
        { 0x2A4C, QStringLiteral("HID Control Point") },
        { 0x2A4D, QStringLiteral("HID Report") },
        { 0x2A4E, QStringLiteral("Protocol Mode") },
        { 0x2A50, QStringLiteral("PnP ID") },
        { 0x2A6E, QStringLiteral("Temperature") },
        { 0x2A6F, QStringLiteral("Humidity") },
        { 0x2A6D, QStringLiteral("Pressure") },
        { 0x2AA6, QStringLiteral("Central Address Resolution") },
        { 0x2B29, QStringLiteral("Client Supported Features") },
        { 0x2B2A, QStringLiteral("Database Hash") },
        { 0x2B3A, QStringLiteral("Server Supported Features") },
        { 0xFF01, QStringLiteral("BluFi Write (Phone -> Device)") },
        { 0xFF02, QStringLiteral("BluFi Notify (Device -> Phone)") },
        { 0xFFE1, QStringLiteral("UART Data (FFE1)") },
        { 0xFFE2, QStringLiteral("UART Control (FFE2)") }
    };
    return map;
}

const QHash<QString, QString> &vendorCharacteristics()
{
    static const QHash<QString, QString> map = {
        { QStringLiteral("6E400002-B5A3-F393-E0A9-E50E24DCCA9E"), QStringLiteral("NUS RX (Write to Device)") },
        { QStringLiteral("6E400003-B5A3-F393-E0A9-E50E24DCCA9E"), QStringLiteral("NUS TX (Notify from Device)") },
        { QStringLiteral("8EC90001-F315-4F60-9FB8-838830DAEA50"), QStringLiteral("Nordic DFU Control Point") },
        { QStringLiteral("8EC90002-F315-4F60-9FB8-838830DAEA50"), QStringLiteral("Nordic DFU Packet") },
        { QStringLiteral("8EC90003-F315-4F60-9FB8-838830DAEA50"), QStringLiteral("Nordic Buttonless DFU") },
        { QStringLiteral("9FBF120D-6301-42D9-8C58-25E699A21DBD"), QStringLiteral("ANCS Notification Source") },
        { QStringLiteral("69D1D8F3-45E1-49A8-9821-9BBDFDAAD9D9"), QStringLiteral("ANCS Control Point") },
        { QStringLiteral("22EAC6E9-24D6-4BB5-BE44-B36ACE7C7BFB"), QStringLiteral("ANCS Data Source") }
    };
    return map;
}

const QHash<quint16, QString> &standardDescriptors()
{
    static const QHash<quint16, QString> map = {
        { 0x2900, QStringLiteral("Characteristic Extended Properties") },
        { 0x2901, QStringLiteral("Characteristic User Description") },
        { 0x2902, QStringLiteral("Client Characteristic Configuration (CCCD)") },
        { 0x2903, QStringLiteral("Server Characteristic Configuration") },
        { 0x2904, QStringLiteral("Characteristic Presentation Format") },
        { 0x2905, QStringLiteral("Characteristic Aggregate Format") },
        { 0x2906, QStringLiteral("Valid Range") },
        { 0x2907, QStringLiteral("External Report Reference") },
        { 0x2908, QStringLiteral("Report Reference") },
        { 0x290B, QStringLiteral("Environmental Sensing Configuration") },
        { 0x290C, QStringLiteral("Environmental Sensing Measurement") },
        { 0x290D, QStringLiteral("Environmental Sensing Trigger Setting") }
    };
    return map;
}

const QHash<quint16, QString> &companies()
{
    static const QHash<quint16, QString> map = {
        { 0x0001, QStringLiteral("Nokia") },
        { 0x0002, QStringLiteral("Intel") },
        { 0x0006, QStringLiteral("Microsoft") },
        { 0x000A, QStringLiteral("Qualcomm") },
        { 0x000D, QStringLiteral("Texas Instruments") },
        { 0x000F, QStringLiteral("Broadcom") },
        { 0x001D, QStringLiteral("Qualcomm") },
        { 0x0030, QStringLiteral("STMicroelectronics") },
        { 0x0046, QStringLiteral("MediaTek") },
        { 0x004C, QStringLiteral("Apple") },
        { 0x0059, QStringLiteral("Nordic Semiconductor") },
        { 0x005D, QStringLiteral("Realtek") },
        { 0x0075, QStringLiteral("Samsung") },
        { 0x0087, QStringLiteral("Garmin") },
        { 0x00D2, QStringLiteral("Dialog Semiconductor") },
        { 0x00E0, QStringLiteral("Google") },
        { 0x010F, QStringLiteral("HiSilicon") },
        { 0x0131, QStringLiteral("Cypress / Infineon") },
        { 0x0157, QStringLiteral("Huami / Zepp") },
        { 0x0171, QStringLiteral("Amazon") },
        { 0x027D, QStringLiteral("Huawei") },
        { 0x02E5, QStringLiteral("Espressif") },
        { 0x02FF, QStringLiteral("Silicon Labs") },
        { 0x038F, QStringLiteral("Xiaomi") },
        { 0x0499, QStringLiteral("Ruuvi Innovations") },
        { 0x0590, QStringLiteral("Pur3 / Espruino") },
        { 0x0822, QStringLiteral("Shenzhen Goodix") }
    };
    return map;
}

} // namespace

QString formatUuidShort(const QBluetoothUuid &uuid)
{
    bool ok = false;
    const quint16 u16 = uuid.toUInt16(&ok);
    if (ok)
        return QStringLiteral("0x") + QStringLiteral("%1").arg(u16, 4, 16, QLatin1Char('0')).toUpper();

    bool ok32 = false;
    const quint32 u32 = uuid.toUInt32(&ok32);
    if (ok32)
        return QStringLiteral("0x") + QStringLiteral("%1").arg(u32, 8, 16, QLatin1Char('0')).toUpper();

    return normalizedFullUuid(uuid);
}

QString formatUuidFull(const QBluetoothUuid &uuid)
{
    return normalizedFullUuid(uuid);
}

QString serviceName(const QBluetoothUuid &uuid, const QString &qtFallback)
{
    bool ok = false;
    const quint16 u16 = uuid.toUInt16(&ok);
    if (ok && standardServices().contains(u16))
        return standardServices().value(u16);

    const QString full = normalizedFullUuid(uuid);
    if (vendorServices().contains(full))
        return vendorServices().value(full);

    if (!qtFallback.trimmed().isEmpty())
        return qtFallback.trimmed();

    return QStringLiteral("Unknown Service");
}

QString characteristicName(const QBluetoothUuid &uuid, const QString &qtFallback)
{
    bool ok = false;
    const quint16 u16 = uuid.toUInt16(&ok);
    if (ok && standardCharacteristics().contains(u16))
        return standardCharacteristics().value(u16);

    const QString full = normalizedFullUuid(uuid);
    if (vendorCharacteristics().contains(full))
        return vendorCharacteristics().value(full);

    if (!qtFallback.trimmed().isEmpty())
        return qtFallback.trimmed();

    return QStringLiteral("Unknown Characteristic");
}

QString descriptorName(const QBluetoothUuid &uuid, const QString &qtFallback)
{
    bool ok = false;
    const quint16 u16 = uuid.toUInt16(&ok);
    if (ok && standardDescriptors().contains(u16))
        return standardDescriptors().value(u16);

    if (!qtFallback.trimmed().isEmpty())
        return qtFallback.trimmed();

    return QStringLiteral("Custom Descriptor");
}

QString companyName(quint16 companyId)
{
    if (companies().contains(companyId))
        return companies().value(companyId);
    return QStringLiteral("0x") + QStringLiteral("%1").arg(companyId, 4, 16, QLatin1Char('0')).toUpper();
}

} // namespace GattUuidRegistry
