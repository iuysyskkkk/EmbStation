#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryFile>
#include <QUdpSocket>
#include <QtTest>

#include "app/ToolRegistry.h"
#include "app/mcp/McpServer.h"
#include "app/plugin/PluginBleClient.h"
#include "app/plugin/PluginManager.h"
#include "core/ClipboardHelper.h"
#include "core/ExportService.h"
#include "core/I18nManager.h"
#include "core/ProtocolUtils.h"
#include "tools/ble/BleAdvParser.h"
#include "tools/ble/GattUuidRegistry.h"
#include "tools/ble/WinRtBleLinkManager.h"
#include "tools/ble/WinRtBlePairingManager.h"
#include "tools/scope/PluggableCodecs.h"
#include "tools/scope/ScopeDataStore.h"
#include "tools/scope/TelemetryProtocol.h"
#include "tools/scope/TelemetrySource.h"
#include "transport/JLinkSessionHub.h"
#include "transport/SftpClient.h"
#include "transport/SshTransport.h"
#include "transport/StreamTransports.h"
#include "transport/TerminalSessionStore.h"
#include "transport/UsbTransports.h"
#include "embplot_c/embplot.h"
#include "tools/serial/SerialLogModel.h"
#include "tools/utility/crypto/CryptoEngine.h"
#include "tools/utility/firmware_diff/FirmwareDiffModel.h"
#include "tools/utility/firmware_diff/FirmwareImage.h"

class TestWorkbench : public QObject
{
    Q_OBJECT

private slots:
    void testParseHexPayload();
    void testChecksumsAndCrc();
    void testNewlinesAndFormatting();
    void testSerialLogModelRingBufferAndPause();
    void testSerialLogModelFilterAndSearch();
    void testGattUuidRegistry();
    void testToolRegistryExtensibility();
    void testExportServiceNamingRules();
    void testFirmwareParsersAndCrossFormatDiff();
    void testFirmwareDiffEditSyncAndSerialize();
    void testCryptoAesSm4CmacHash();
    void testCryptoFileByteRange();
    void testTelemetryProtocolsAndScopeStore();
    void testEmbPlotMultiStreamLogicAndSdk();
    void testDeclarativeJsonAndNativeDllCodecs();
    void testPluginManagerLifecycleAndScopeBridge();
    void testScopeAutoGroupByValueRange();
    void testBleAdvParserNrfConnectFormat();
    void testMcpServerProtocolAndSecurity();
    void testScopeCaptureSaveLoadAndCsvImport();
    void testScopeTransportsAndLogicLoopback();
    void testAnsiTerminalRenderingAndSearch();
    void testSshTransportAndSavedSessions();
    void testWinRtBlePairingHelpers();
    void testWinRtBleLinkManagerHelpers();
    void testPluginBleClientV2Helpers();
    void testI18nJsonLanguagePackAndLiveSwitch();
    void testSshConPtyBoundaryAndFloodPerformance();
};

void TestWorkbench::testParseHexPayload()
{
    bool ok = false;
    QCOMPARE(ProtocolUtils::parseHexPayload(QStringLiteral("01 03 00 00 00 02"), &ok),
             QByteArray::fromHex("010300000002"));
    QVERIFY(ok);

    QCOMPARE(ProtocolUtils::parseHexPayload(QStringLiteral("0xAA, 0xBB:CC-dd"), &ok),
             QByteArray::fromHex("AABBCCDD"));
    QVERIFY(ok);

    QCOMPARE(ProtocolUtils::parseHexPayload(QStringLiteral("A1 B"), &ok), QByteArray());
    QVERIFY(!ok);

    QCOMPARE(ProtocolUtils::parseHexPayload(QStringLiteral("GG 11"), &ok), QByteArray());
    QVERIFY(!ok);

    QCOMPARE(ProtocolUtils::parseHexPayload(QStringLiteral("   "), &ok), QByteArray());
    QVERIFY(ok);
}

void TestWorkbench::testChecksumsAndCrc()
{
    const QByteArray modbusReq = QByteArray::fromHex("010300000002");
    QCOMPARE(ProtocolUtils::crc16Modbus(modbusReq), quint16(0x0BC4));
    QCOMPARE(ProtocolUtils::appendChecksum(modbusReq, QStringLiteral("CRC16-Modbus")),
             QByteArray::fromHex("010300000002C40B"));
    QCOMPARE(ProtocolUtils::appendChecksum(modbusReq, QStringLiteral("CRC16-Modbus-BE")),
             QByteArray::fromHex("0103000000020BC4"));

    // Standard CRC16-CCITT (0x1021, init 0xFFFF) for "123456789" is 0x29B1
    QCOMPARE(ProtocolUtils::crc16Ccitt(QByteArray("123456789")), quint16(0x29B1));
    // Standard IEEE 802.3 CRC32 for "123456789" is 0xCBF43926
    QCOMPARE(ProtocolUtils::crc32Ieee(QByteArray("123456789")), quint32(0xCBF43926u));

    QCOMPARE(ProtocolUtils::appendChecksum(QByteArray::fromHex("010203"), QStringLiteral("Sum8")),
             QByteArray::fromHex("01020306"));
    QCOMPARE(ProtocolUtils::appendChecksum(QByteArray::fromHex("AA55"), QStringLiteral("XOR8")),
             QByteArray::fromHex("AA55FF"));
}

void TestWorkbench::testNewlinesAndFormatting()
{
    QCOMPARE(ProtocolUtils::applyNewline(QByteArray("AT"), QStringLiteral("CRLF")), QByteArray("AT\r\n"));
    QCOMPARE(ProtocolUtils::applyNewline(QByteArray("AT"), QStringLiteral("LF")), QByteArray("AT\n"));
    QCOMPARE(ProtocolUtils::applyNewline(QByteArray("AT"), QStringLiteral("CR")), QByteArray("AT\r"));
    QCOMPARE(ProtocolUtils::applyNewline(QByteArray("AT"), QStringLiteral("None")), QByteArray("AT"));

    QCOMPARE(ProtocolUtils::formatHex(QByteArray::fromHex("0A1Bff")), QStringLiteral("0A 1B FF"));
    QCOMPARE(ProtocolUtils::formatAscii(QByteArray("Hi\x01!")), QStringLiteral("Hi.!"));
    QCOMPARE(ProtocolUtils::formatByteRate(512.0), QStringLiteral("512 B/s"));
    QCOMPARE(ProtocolUtils::formatByteRate(2048.0), QStringLiteral("2.0 KB/s"));
    QCOMPARE(ProtocolUtils::makeCsvField(QStringLiteral("a,\"b\"")), QStringLiteral("\"a,\"\"b\"\"\""));
}

void TestWorkbench::testSerialLogModelRingBufferAndPause()
{
    SerialLogModel model;
    model.setMaxEntries(500);

    QVector<SerialLogEntry> batch;
    for (int i = 0; i < 600; ++i) {
        batch.push_back(SerialLogEntry{
            QStringLiteral("12:00:00.000"), QStringLiteral("RX"), QByteArray::number(i), {}, true
        });
    }
    model.appendEntries(batch);

    QCOMPARE(model.totalCount(), 500);
    QCOMPARE(model.count(), 500);
    QCOMPARE(model.droppedCount(), 100);

    model.setPaused(true);
    model.appendEntry(SerialLogEntry{ QStringLiteral("12:00:01.000"), QStringLiteral("TX"), QByteArray("PING"), {}, true });
    QCOMPARE(model.count(), 500);
    QCOMPARE(model.pausedNewCount(), 1);

    model.setPaused(false);
    QCOMPARE(model.pausedNewCount(), 0);
    QCOMPARE(model.count(), 500);
    QCOMPARE(model.droppedCount(), 101);
    QCOMPARE(model.data(model.index(499), SerialLogModel::TagRole).toString(), QStringLiteral("TX"));
}

void TestWorkbench::testSerialLogModelFilterAndSearch()
{
    SerialLogModel model;
    model.setViewMode(QStringLiteral("ASCII"));
    model.appendEntry(SerialLogEntry{ QStringLiteral("10:00:00.001"), QStringLiteral("RX"), QByteArray("BOOT OK"), {}, true });
    model.appendEntry(SerialLogEntry{ QStringLiteral("10:00:00.002"), QStringLiteral("TX"), QByteArray("AT+VER"), {}, true });
    model.appendEntry(SerialLogEntry{ QStringLiteral("10:00:00.003"), QStringLiteral("RX"), QByteArray("ver=2.0 OK"), {}, true });
    model.appendEntry(SerialLogEntry{ QStringLiteral("10:00:00.004"), QStringLiteral("ERR"), {}, QStringLiteral("Timeout"), false });

    model.setSearchKeyword(QStringLiteral("ok"));
    QCOMPARE(model.searchHitCount(), 2);
    QCOMPARE(model.currentHitRow(), 0);
    model.nextSearchHit();
    QCOMPARE(model.currentHitRow(), 2);
    model.prevSearchHit();
    QCOMPARE(model.currentHitRow(), 0);

    model.setFilterRx(false);
    QCOMPARE(model.count(), 2);

    model.setFilterRx(true);
    model.setViewMode(QStringLiteral("HEX"));
    QCOMPARE(model.data(model.index(1), SerialLogModel::DisplayTextRole).toString(),
             QStringLiteral("41 54 2B 56 45 52"));
}

void TestWorkbench::testGattUuidRegistry()
{
    const QBluetoothUuid batterySvc(quint16(0x180F));
    QCOMPARE(GattUuidRegistry::formatUuidShort(batterySvc), QStringLiteral("0x180F"));
    QCOMPARE(GattUuidRegistry::serviceName(batterySvc), QStringLiteral("Battery Service"));

    const QBluetoothUuid nusSvc(QStringLiteral("{6E400001-B5A3-F393-E0A9-E50E24DCCA9E}"));
    QCOMPARE(GattUuidRegistry::serviceName(nusSvc), QStringLiteral("Nordic UART Service (NUS)"));

    const QBluetoothUuid cccd(quint16(0x2902));
    QVERIFY(GattUuidRegistry::descriptorName(cccd).contains(QStringLiteral("CCCD")));

    QCOMPARE(GattUuidRegistry::companyName(0x0059), QStringLiteral("Nordic Semiconductor"));
    QCOMPARE(GattUuidRegistry::companyName(0x02E5), QStringLiteral("Espressif"));
}

void TestWorkbench::testToolRegistryExtensibility()
{
    ToolRegistry reg;
    QCOMPARE(reg.count(), 0);

    reg.registerTool({ QStringLiteral("ble"), QStringLiteral("Bluetooth LE"), QStringLiteral("GATT"),
                       QStringLiteral("Connect"), QStringLiteral("BT"), QStringLiteral("qrc:/a.qml"),
                       QStringLiteral("Idle"), false });
    reg.registerTool({ QStringLiteral("serial"), QStringLiteral("Serial Port"), QStringLiteral("UART"),
                       QStringLiteral("Connect"), QStringLiteral("COM"), QStringLiteral("qrc:/b.qml"),
                       QStringLiteral("Closed"), false });
    reg.registerTool({ QStringLiteral("mqtt"), QStringLiteral("MQTT Client"), QStringLiteral("Broker"),
                       QStringLiteral("Network"), QStringLiteral("MQ"), QStringLiteral("qrc:/c.qml"),
                       QStringLiteral("Offline"), false });

    QCOMPARE(reg.count(), 3);
    QCOMPARE(reg.indexOf(QStringLiteral("mqtt")), 2);
    QCOMPARE(reg.idAt(1), QStringLiteral("serial"));

    reg.updateToolStatus(QStringLiteral("serial"), QStringLiteral("COM5 · 115200"), true);
    const QVariantMap info = reg.toolInfo(QStringLiteral("serial"));
    QCOMPARE(info.value(QStringLiteral("statusText")).toString(), QStringLiteral("COM5 · 115200"));
    QCOMPARE(info.value(QStringLiteral("active")).toBool(), true);
}

void TestWorkbench::testExportServiceNamingRules()
{
    ExportService svc;
    svc.setFilePrefix(QStringLiteral("uart:dev/1"));
    svc.setDefaultFormat(QStringLiteral("TXT"));
    svc.setIncludePortInName(true);
    svc.setIncludeTimestamp(false);

    QCOMPARE(svc.buildSuggestedFileName(QString(), QStringLiteral("COM5_115200"), QString()),
             QStringLiteral("uart_dev_1_COM5_115200.txt"));

    svc.setIncludePortInName(false);
    QCOMPARE(svc.buildSuggestedFileName(QStringLiteral("ble_scan"), QStringLiteral("COM5"), QStringLiteral("CSV")),
             QStringLiteral("ble_scan.csv"));

    svc.setIncludeTimestamp(true);
    const QString withTs = svc.buildSuggestedFileName(QStringLiteral("log"), QString(), QStringLiteral("JSON"));
    QVERIFY(withTs.startsWith(QStringLiteral("log_")));
    QVERIFY(withTs.endsWith(QStringLiteral(".json")));

    QCOMPARE(svc.detectFormatFromPath(QStringLiteral("C:/tmp/out.csv"), QStringLiteral("TXT")), QStringLiteral("CSV"));
    QCOMPARE(svc.detectFormatFromPath(QStringLiteral("C:/tmp/out.json"), QStringLiteral("TXT")), QStringLiteral("JSON"));
    QCOMPARE(svc.detectFormatFromPath(QStringLiteral("C:/tmp/out.txt"), QStringLiteral("CSV")), QStringLiteral("TXT"));
    QCOMPARE(svc.detectFormatFromPath(QStringLiteral("C:/tmp/out.unknown"), QStringLiteral("TXT")), QStringLiteral("TXT"));
}

void TestWorkbench::testFirmwareParsersAndCrossFormatDiff()
{
    // Intel HEX at 0x08000000: 16 bytes 00..0F
    const QByteArray intelHex =
        ":020000040800F2\r\n"
        ":10000000000102030405060708090A0B0C0D0E0F78\r\n"
        ":00000001FF\r\n";

    // Identical raw BIN loaded at base 0x08000000
    QByteArray rawBin;
    for (int i = 0; i < 16; ++i)
        rawBin.append(static_cast<char>(i));

    // Motorola S3 at 0x08000000: byte[2] changed 02 -> FF, plus 4 extra bytes at 0x08000010 (AA BB CC DD)
    // Line 1: S3 + count(15 = 4 addr + 16 data + 1 cksum = 0x15) + addr 08000000 + data + cksum
    auto makeS3 = [](quint32 addr, const QByteArray &data) -> QByteArray {
        QByteArray rec;
        const quint8 count = static_cast<quint8>(4 + data.size() + 1);
        rec.append(static_cast<char>(count));
        rec.append(static_cast<char>((addr >> 24) & 0xFF));
        rec.append(static_cast<char>((addr >> 16) & 0xFF));
        rec.append(static_cast<char>((addr >> 8) & 0xFF));
        rec.append(static_cast<char>(addr & 0xFF));
        rec.append(data);
        quint8 sum = 0;
        for (char c : rec) sum = static_cast<quint8>(sum + static_cast<quint8>(c));
        rec.append(static_cast<char>(static_cast<quint8>(~sum)));
        return QByteArray("S3") + rec.toHex().toUpper() + "\n";
    };
    QByteArray modData = rawBin;
    modData[2] = static_cast<char>(0xFF);
    const QByteArray srec = makeS3(0x08000000u, modData)
                          + makeS3(0x08000010u, QByteArray::fromHex("AABBCCDD"));

    FirmwareImage imgHex;
    const auto rHex = imgHex.loadFromBytes(intelHex, FirmwareImage::Format::Auto, 0, QStringLiteral("fw.hex"));
    QVERIFY2(rHex.ok, qPrintable(rHex.error));
    QCOMPARE(imgHex.minAddress(), quint32(0x08000000u));
    QCOMPARE(imgHex.totalBytes(), quint64(16));

    FirmwareImage imgBin;
    const auto rBin = imgBin.loadFromBytes(rawBin, FirmwareImage::Format::Bin, 0x08000000u, QStringLiteral("fw.bin"));
    QVERIFY2(rBin.ok, qPrintable(rBin.error));

    FirmwareImage imgSrec;
    const auto rSrec = imgSrec.loadFromBytes(srec, FirmwareImage::Format::Auto, 0, QStringLiteral("fw.s19"));
    QVERIFY2(rSrec.ok, qPrintable(rSrec.error));
    QCOMPARE(imgSrec.totalBytes(), quint64(20));

    // Cross-format HEX vs BIN must be 100% identical at 0x08000000
    FirmwareDiffModel model;
    const FirmwareDiffStats sameStats = model.computeDiff(imgHex, imgBin);
    QCOMPARE(sameStats.diffRows, 0);
    QCOMPARE(sameStats.modifiedBytes, quint64(0));
    QCOMPARE(sameStats.sameBytes, quint64(16));

    // Cross-format HEX vs S19 must detect 1 modified byte + 4 right-only bytes
    const FirmwareDiffStats diffStats = model.computeDiff(imgHex, imgSrec);
    QCOMPARE(diffStats.totalRows, 2);
    QCOMPARE(diffStats.diffRows, 2);
    QCOMPARE(diffStats.modifiedBytes, quint64(1));
    QCOMPARE(diffStats.rightOnlyBytes, quint64(4));
    QCOMPARE(diffStats.sameBytes, quint64(15));
    QCOMPARE(model.findRowForAddress(0x08000010u), 1);

    // Test 1B / 2B / 4B display width + Little-Endian / Big-Endian formatting
    // Row 0 bytes [0..3]: left = 00 01 02 03, right = 00 01 FF 03
    QCOMPARE(model.groupSize(), 1);
    QCOMPARE(model.littleEndian(), true);
    QVERIFY(model.rowDetail(0).value(QStringLiteral("diffList")).toString().contains(QStringLiteral("0x08000002: 02 → FF")));
    QCOMPARE(model.rowDetail(0).value(QStringLiteral("leftWord0")).toString(), QStringLiteral("0x03020100"));
    QCOMPARE(model.rowDetail(0).value(QStringLiteral("rightWord0")).toString(), QStringLiteral("0x03FF0100"));

    // 2B LE
    model.setGroupSize(2);
    QVERIFY(model.rowDetail(0).value(QStringLiteral("diffList")).toString().contains(QStringLiteral("0x08000002: 0302 → 03FF")));
    QVERIFY(model.hexColumnHeader().contains(QStringLiteral("+02")));

    // 2B BE
    model.setLittleEndian(false);
    QVERIFY(model.rowDetail(0).value(QStringLiteral("diffList")).toString().contains(QStringLiteral("0x08000002: 0203 → FF03")));
    QCOMPARE(model.rowDetail(0).value(QStringLiteral("leftWord0")).toString(), QStringLiteral("0x00010203"));
    QCOMPARE(model.rowDetail(0).value(QStringLiteral("rightWord0")).toString(), QStringLiteral("0x0001FF03"));

    // 4B LE
    model.setGroupSize(4);
    model.setLittleEndian(true);
    QVERIFY(model.rowDetail(0).value(QStringLiteral("diffList")).toString().contains(QStringLiteral("0x08000000: 03020100 → 03FF0100")));
    QVERIFY(model.hexColumnHeader().contains(QStringLiteral("+04")));

    // 4B BE + text report verification
    model.setLittleEndian(false);
    QVERIFY(model.rowDetail(0).value(QStringLiteral("diffList")).toString().contains(QStringLiteral("0x08000000: 00010203 → 0001FF03")));
    const QString report4Be = QString::fromUtf8(model.buildTextReport(QStringLiteral("A"), QStringLiteral("B"), diffStats));
    QVERIFY(report4Be.contains(QStringLiteral("4B BE")));
    QVERIFY(report4Be.contains(QStringLiteral("00010203")));
    QVERIFY(report4Be.contains(QStringLiteral("0001FF03")));
}

void TestWorkbench::testCryptoAesSm4CmacHash()
{
    // 1. NIST FIPS-197 AES-128 ECB
    const QByteArray aesKey = QByteArray::fromHex("2B7E151628AED2A6ABF7158809CF4F3C");
    const QByteArray aesPt  = QByteArray::fromHex("6BC1BEE22E409F96E93D7E117393172A");
    const QByteArray aesCtExpected = QByteArray::fromHex("3AD77BB40D7A3660A89ECAF32466EF97");
    const auto aesEnc = CryptoEngine::aesCrypt(true, aesPt, aesKey, {}, QStringLiteral("ECB"), QStringLiteral("None"));
    QVERIFY2(aesEnc.ok, qPrintable(aesEnc.error));
    QCOMPARE(aesEnc.data, aesCtExpected);
    const auto aesDec = CryptoEngine::aesCrypt(false, aesEnc.data, aesKey, {}, QStringLiteral("ECB"), QStringLiteral("None"));
    QVERIFY2(aesDec.ok, qPrintable(aesDec.error));
    QCOMPARE(aesDec.data, aesPt);

    // 2. AES-128 CBC with PKCS#7 roundtrip + CTR roundtrip
    const QByteArray iv = QByteArray::fromHex("000102030405060708090A0B0C0D0E0F");
    const QByteArray msg("Hello STM32 & BLE!");
    const auto cbcEnc = CryptoEngine::aesCrypt(true, msg, aesKey, iv, QStringLiteral("CBC"), QStringLiteral("PKCS7"));
    QVERIFY2(cbcEnc.ok, qPrintable(cbcEnc.error));
    const auto cbcDec = CryptoEngine::aesCrypt(false, cbcEnc.data, aesKey, iv, QStringLiteral("CBC"), QStringLiteral("PKCS7"));
    QVERIFY2(cbcDec.ok, qPrintable(cbcDec.error));
    QCOMPARE(cbcDec.data, msg);

    const auto ctrEnc = CryptoEngine::aesCrypt(true, msg, aesKey, iv, QStringLiteral("CTR"), QStringLiteral("None"));
    QVERIFY(ctrEnc.ok);
    const auto ctrDec = CryptoEngine::aesCrypt(false, ctrEnc.data, aesKey, iv, QStringLiteral("CTR"), QStringLiteral("None"));
    QVERIFY(ctrDec.ok);
    QCOMPARE(ctrDec.data, msg);

    // 3. RFC 4493 AES-128-CMAC official vectors
    const auto cmacEmpty = CryptoEngine::aesCmac(QByteArray(), aesKey);
    QVERIFY(cmacEmpty.ok);
    QCOMPARE(cmacEmpty.data, QByteArray::fromHex("BB1D6929E95937287FA37D129B756746"));
    const auto cmac16 = CryptoEngine::aesCmac(aesPt, aesKey);
    QVERIFY(cmac16.ok);
    QCOMPARE(cmac16.data, QByteArray::fromHex("070A16B46B4D4144F79BDD9DD04A287C"));

    // 4. GB/T 32907-2016 SM4 official vector
    const QByteArray sm4Key = QByteArray::fromHex("0123456789ABCDEFFEDCBA9876543210");
    const QByteArray sm4Pt  = QByteArray::fromHex("0123456789ABCDEFFEDCBA9876543210");
    const QByteArray sm4CtExpected = QByteArray::fromHex("681EDF34D206965E86B3E94F536E4246");
    const auto sm4Enc = CryptoEngine::sm4Crypt(true, sm4Pt, sm4Key, {}, QStringLiteral("ECB"), QStringLiteral("None"));
    QVERIFY2(sm4Enc.ok, qPrintable(sm4Enc.error));
    QCOMPARE(sm4Enc.data, sm4CtExpected);
    const auto sm4Dec = CryptoEngine::sm4Crypt(false, sm4Enc.data, sm4Key, {}, QStringLiteral("ECB"), QStringLiteral("None"));
    QVERIFY2(sm4Dec.ok, qPrintable(sm4Dec.error));
    QCOMPARE(sm4Dec.data, sm4Pt);

    // 5. XXTEA roundtrip
    const QByteArray xxPt = QByteArray::fromHex("0102030405060708AABBCCDD");
    const auto xxEnc = CryptoEngine::xxteaCrypt(true, xxPt, sm4Key);
    QVERIFY(xxEnc.ok);
    const auto xxDec = CryptoEngine::xxteaCrypt(false, xxEnc.data, sm4Key);
    QVERIFY(xxDec.ok);
    QCOMPARE(xxDec.data, xxPt);

    // 6. SHA-256 & RFC 4231 HMAC-SHA256
    QCOMPARE(CryptoEngine::computeHash(QByteArray("abc"), QStringLiteral("SHA-256")).toHex().toUpper(),
             QByteArray("BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD"));
    QCOMPARE(CryptoEngine::computeHmac(QByteArray("what do ya want for nothing?"), QByteArray("Jefe"), QStringLiteral("SHA-256")).toHex().toUpper(),
             QByteArray("5BDCC146BF60754E6A042426089575C75A003F089D2739839DEC58B964EC3843"));
}

void TestWorkbench::testCryptoFileByteRange()
{
    QTemporaryFile tmp;
    QVERIFY(tmp.open());
    // 16-byte header + 16-byte NIST AES plaintext + 8-byte trailer = 40 bytes
    const QByteArray header(16, '\xAA');
    const QByteArray payload = QByteArray::fromHex("6BC1BEE22E409F96E93D7E117393172A");
    const QByteArray trailer(8, '\x55');
    tmp.write(header + payload + trailer);
    tmp.flush();

    // Test hex & decimal range resolution
    qint64 off = 0, len = 0;
    QString err;
    QVERIFY(CryptoEngine::resolveByteRange(40, true, QStringLiteral("0x10"), QStringLiteral("16"), false, &off, &len, &err));
    QCOMPARE(off, qint64(16));
    QCOMPARE(len, qint64(16));

    QVERIFY(CryptoEngine::resolveByteRange(40, true, QStringLiteral("0x10"), QStringLiteral("0x20"), true, &off, &len, &err));
    QCOMPARE(off, qint64(16));
    QCOMPARE(len, qint64(16));

    // File range hash must exactly match in-memory hash of payload slice
    const QVariantMap ranged = CryptoEngine::computeFileHashesRange(tmp.fileName(), off, len, QByteArray("k"));
    const QVariantMap direct = CryptoEngine::computeAllHashes(payload, QByteArray("k"));
    QVERIFY(ranged.value(QStringLiteral("ok")).toBool());
    QCOMPARE(ranged.value(QStringLiteral("byteCount")).toLongLong(), qint64(16));
    QCOMPARE(ranged.value(QStringLiteral("sha256")), direct.value(QStringLiteral("sha256")));
    QCOMPARE(ranged.value(QStringLiteral("hmac_sha256")), direct.value(QStringLiteral("hmac_sha256")));

    // File slice + AES-128 ECB must match NIST vector
    QByteArray slice;
    QVERIFY2(CryptoEngine::readFileSlice(tmp.fileName(), off, len, &slice, &err), qPrintable(err));
    const QByteArray aesKey = QByteArray::fromHex("2B7E151628AED2A6ABF7158809CF4F3C");
    const auto enc = CryptoEngine::aesCrypt(true, slice, aesKey, {}, QStringLiteral("ECB"), QStringLiteral("None"));
    QVERIFY(enc.ok);
    QCOMPARE(enc.data, QByteArray::fromHex("3AD77BB40D7A3660A89ECAF32466EF97"));
}

void TestWorkbench::testTelemetryProtocolsAndScopeStore()
{
    // 1. Named CSV / Key:Val codec -> ScopeDataStore sink
    ScopeDataStore csvStore;
    CsvTextCodec csvCodec;
    csvCodec.feed("Id:1.25,Iq:3.50,Speed:1500\n", 1.0, csvStore);
    QCOMPARE(csvCodec.decodedFrames(), quint64(1));
    QCOMPARE(csvStore.channels().size(), 3);
    QCOMPARE(csvStore.channels()[0].name, QStringLiteral("Id"));
    QCOMPARE(csvStore.channels()[1].name, QStringLiteral("Iq"));
    QCOMPARE(csvStore.channels()[2].name, QStringLiteral("Speed"));
    QVERIFY(qFuzzyCompare(csvStore.valueAt(2, 0), 1500.0));

    // 2. JustFloat split across two chunks
    ScopeDataStore jfStore;
    JustFloatCodec jfCodec;
    const QByteArray jf = JustFloatCodec::encodeJustFloat({ 1.5f, -2.25f });
    jfCodec.feed(jf.left(5), 2.0, jfStore);
    QCOMPARE(jfStore.sampleCount(), 0);
    jfCodec.feed(jf.mid(5), 2.01, jfStore);
    QCOMPARE(jfStore.sampleCount(), 1);
    QCOMPARE(jfStore.channels().size(), 2);
    QVERIFY(qFuzzyCompare(jfStore.valueAt(0, 0), 1.5));
    QVERIFY(qFuzzyCompare(jfStore.valueAt(1, 0), -2.25));

    // 3. ScopeDataStore drag-to-group, X zoom, and JSON profile round-trip
    const int gSpeed = csvStore.addGroup(QStringLiteral("Speed (RPM)"));
    csvStore.moveChannelToGroup(2, gSpeed);
    QCOMPARE(csvStore.channels()[2].groupId, gSpeed);

    csvStore.zoomXAt(1.0, 0.5);
    QVERIFY(qFuzzyCompare(csvStore.xWindowSec(), 5.0));

    QVariantMap meta;
    meta.insert(QStringLiteral("sourceType"), QStringLiteral("J-Link RTT / TCP"));
    meta.insert(QStringLiteral("tcpPort"), 19021);
    const QJsonObject profile = csvStore.toProfileJson(meta);

    ScopeDataStore restored;
    QVariantMap restoredMeta;
    QString err;
    QVERIFY2(restored.loadProfileJson(profile, &restoredMeta, &err), qPrintable(err));
    QCOMPARE(restored.groups().size(), 2);
    QCOMPARE(restored.channels().size(), 3);
    QCOMPARE(restored.channels()[2].groupId, gSpeed);
    QCOMPARE(restoredMeta.value(QStringLiteral("tcpPort")).toInt(), 19021);
}

void TestWorkbench::testEmbPlotMultiStreamLogicAndSdk()
{
    ScopeDataStore store;
    EmbPlotCodec codec;

    // 1. Feed via header-only C99 firmware SDK (sdk/embplot_c/embplot.h)
    QByteArray wire;
    auto writeCb = [](const uint8_t *data, size_t len, void *user) {
        auto *buf = static_cast<QByteArray *>(user);
        buf->append(reinterpret_cast<const char *>(data), static_cast<int>(len));
    };

    ep_ctx_t ep;
    ep_init(&ep, writeCb, &wire, 1 /* with_crc */);

    // Stream 0: periodic analog (2 channels)
    ep_send_schema(&ep, 0,
                   "{\"name\":\"FOC_Fast\",\"mode\":\"periodic\",\"fs\":1000,\"ch\":["
                   "{\"n\":\"Id\",\"kind\":\"analog\",\"t\":\"f32\",\"u\":\"A\",\"g\":\"Current\"},"
                   "{\"n\":\"Iq\",\"kind\":\"analog\",\"t\":\"f32\",\"u\":\"A\",\"g\":\"Current\"}]}");

    // Stream 1: event-driven logic bitfield (1B -> 3 logic channels) + 1B state enum
    ep_send_schema(&ep, 1,
                   "{\"name\":\"DIO_Logic\",\"mode\":\"event\",\"ch\":["
                   "{\"n\":\"Hall_A\",\"kind\":\"logic\",\"t\":\"u8\",\"byte\":0,\"bit\":0,\"g\":\"Logic\"},"
                   "{\"n\":\"Hall_B\",\"kind\":\"logic\",\"t\":\"u8\",\"byte\":0,\"bit\":1,\"g\":\"Logic\"},"
                   "{\"n\":\"PWM_EN\",\"kind\":\"logic\",\"t\":\"u8\",\"byte\":0,\"bit\":2,\"g\":\"Logic\"},"
                   "{\"n\":\"FSM\",\"kind\":\"state\",\"t\":\"u8\",\"byte\":1,\"g\":\"Logic\","
                   "\"map\":{\"0\":\"IDLE\",\"1\":\"RUN\",\"2\":\"FAULT\"}}]}");

    // Test 32-bit microsecond timestamp wrap-around across 0xFFFFFFFF -> 0x00000000!
    const uint32_t tBeforeWrap = 0xFFFFF000u; // 4096 us before wrap
    const float batch0[4] = { 1.5f, -2.5f, 1.75f, -2.25f }; // 2 samples, dt=1000us
    ep_send_uniform_f32(&ep, 0, batch0, 2, 2, 1, tBeforeWrap, 1000u);

    // Event logic packet right after wrap (+6096 us from tBeforeWrap -> wraps past 2^32)
    const uint32_t tAfterWrap = static_cast<uint32_t>(tBeforeWrap + 6096u);
    const uint8_t logicRec1[2] = { 0x05u /* Hall_A=1, Hall_B=0, PWM_EN=1 */, 1u /* RUN */ };
    ep_send_mixed_event_single(&ep, 1, tAfterWrap, logicRec1, 2);

    // Marker right at tAfterWrap + 1000 us
    ep_send_marker(&ep, static_cast<uint32_t>(tAfterWrap + 1000u), EP_LEVEL_FAULT, "OCP Fault");

    // Inject leading noise + a corrupted frame + a sequence gap to test resync & drop detection
    QByteArray corrupted = EmbPlotCodec::encodeUniformFloat32(0, { 9.0f, 9.0f }, 2, 1, true, tAfterWrap + 2000u, 0, false, 99, true);
    corrupted[corrupted.size() - 1] = static_cast<char>(corrupted.back() ^ 0xFF);
    QByteArray afterGap = EmbPlotCodec::encodeUniformFloat32(0, { 3.25f, 4.5f }, 2, 1, true, tAfterWrap + 3000u, 0, false, static_cast<uint16_t>(ep.seq + 3), true);

    codec.feed(QByteArray::fromHex("DEADBEEF") + wire + corrupted + afterGap, 0.0, store);

    // Verify CRC error & sequence drop detection
    QVERIFY(codec.crcErrors() >= 1);
    QCOMPARE(codec.droppedFrames(), quint64(3));

    // Verify multi-stream schema auto-grouping (Analog group + LogicTracks group)
    QCOMPARE(store.streamCount(), 2);
    QCOMPARE(store.groups().size(), 2);
    QCOMPARE(store.groups()[0].kind, ScopeGroupKind::AnalogPlot);
    QCOMPARE(store.groups()[1].kind, ScopeGroupKind::LogicTracks);
    QCOMPARE(store.channels().size(), 6);

    // Verify Stream 0 (3 analog samples) & unwrapped monotonic timestamps across 32-bit wrap
    QCOMPARE(store.streamSampleCount(0), 3);
    QVERIFY(qFuzzyCompare(store.streamTimestampAt(0, 0), 0.0));
    QVERIFY(qFuzzyCompare(store.streamTimestampAt(0, 1), 0.001));
    QVERIFY(std::abs(store.streamTimestampAt(0, 2) - 0.009096) < 1e-5);
    QVERIFY(qFuzzyCompare(store.channelValueAt(0, 2), 3.25));
    QVERIFY(qFuzzyCompare(store.channelValueAt(1, 2), 4.5));

    // Verify Stream 1 bitfield unpacking & state mapping
    QCOMPARE(store.streamSampleCount(1), 1);
    QVERIFY(qFuzzyCompare(store.channelValueAt(2, 0), 1.0)); // Hall_A
    QVERIFY(qFuzzyCompare(store.channelValueAt(3, 0), 0.0)); // Hall_B
    QVERIFY(qFuzzyCompare(store.channelValueAt(4, 0), 1.0)); // PWM_EN
    QVERIFY(qFuzzyCompare(store.channelValueAt(5, 0), 1.0)); // FSM == RUN
    QCOMPARE(store.channelLatestFormatted(2), QStringLiteral("HIGH"));
    QCOMPARE(store.channelLatestFormatted(3), QStringLiteral("LOW"));
    QCOMPARE(store.channelLatestFormatted(5), QStringLiteral("RUN"));

    // Verify Marker decoded (user OCP Fault marker level=2 + automatic subtle packet-drop marker level=3)
    QCOMPARE(store.markerCount(), 2);
    bool foundOcp = false;
    bool foundDrop = false;
    for (const auto &m : store.markers()) {
        if (m.label == QStringLiteral("OCP Fault") && m.level == uint8_t(2))
            foundOcp = true;
        if (m.level == uint8_t(3))
            foundDrop = true;
    }
    QVERIFY(foundOcp);
    QVERIFY(foundDrop);
}

void TestWorkbench::testDeclarativeJsonAndNativeDllCodecs()
{
    // 1. Declarative JSON codec (mixed endianness + bitfield logic + Sum8 checksum)
    const QByteArray jsonSpec = QByteArrayLiteral(
        "{"
        "\"id\":\"test.5aa5\",\"name\":\"Test 5AA5\",\"streamId\":0,\"fs\":1000,"
        "\"syncHex\":\"5A A5\",\"frameSize\":10,\"endian\":\"little\","
        "\"checksum\":{\"type\":\"sum8\",\"offset\":-1,\"start\":0,\"end\":-1},"
        "\"channels\":["
        "{\"name\":\"Speed\",\"kind\":\"analog\",\"type\":\"i16\",\"offset\":2,\"endian\":\"big\",\"scale\":0.1,\"group\":\"Motor\"},"
        "{\"name\":\"Curr\",\"kind\":\"analog\",\"type\":\"f32\",\"offset\":4,\"group\":\"Motor\"},"
        "{\"name\":\"EN\",\"kind\":\"logic\",\"type\":\"u8\",\"offset\":8,\"bit\":0,\"group\":\"Logic\"},"
        "{\"name\":\"FLT\",\"kind\":\"logic\",\"type\":\"u8\",\"offset\":8,\"bit\":1,\"group\":\"Logic\"}"
        "]}");

    QString err;
    auto jsonCodec = DeclarativeJsonCodec::loadFromJson(jsonSpec, QStringLiteral("mem.json"), &err);
    QVERIFY2(jsonCodec != nullptr, qPrintable(err));

    // Build valid 10-byte frame: [5A A5][i16 BE 15000 = 0x3A 0x98][f32 LE 3.5][dio 0x01][sum8]
    QByteArray frame;
    frame.append(static_cast<char>(0x5A));
    frame.append(static_cast<char>(0xA5));
    frame.append(static_cast<char>(0x3A));
    frame.append(static_cast<char>(0x98)); // 15000 BE -> *0.1 = 1500.0
    const float curr = 3.5f;
    char fbytes[4];
    std::memcpy(fbytes, &curr, 4);
    frame.append(fbytes, 4);
    frame.append(static_cast<char>(0x01)); // EN=1, FLT=0
    const quint8 sum = ProtocolUtils::checksumSum8(frame);
    frame.append(static_cast<char>(sum));

    QByteArray badFrame = frame;
    badFrame[9] = static_cast<char>(badFrame[9] ^ 0xFF);

    ScopeDataStore store;
    jsonCodec->feed(QByteArray::fromHex("FF00") + frame + badFrame, 1.0, store);
    QCOMPARE(jsonCodec->decodedFrames(), quint64(1));
    QVERIFY(jsonCodec->crcErrors() >= 1);
    QCOMPARE(store.channels().size(), 4);
    QVERIFY(qFuzzyCompare(store.channelValueAt(0, 0), 1500.0));
    QVERIFY(qFuzzyCompare(store.channelValueAt(1, 0), 3.5));
    QVERIFY(qFuzzyCompare(store.channelValueAt(2, 0), 1.0));
    QVERIFY(qFuzzyCompare(store.channelValueAt(3, 0), 0.0));

    // 2. Real Pure C-ABI DLL codec verification (when compiled test DLL path is provided via env)
    const QString dllPath = qEnvironmentVariable("EMBSTATION_TEST_CODEC_DLL");
    if (!dllPath.isEmpty() && QFileInfo::exists(dllPath)) {
        auto dllCodec = NativeDllCodec::loadFromFile(dllPath, &err);
        QVERIFY2(dllCodec != nullptr, qPrintable(err));
        QCOMPARE(dllCodec->id(), QStringLiteral("sample.native_c_7e"));

        // Build [7E][f32 12.25][f32 -4.75][7F]
        QByteArray pkt;
        pkt.append(static_cast<char>(0x7E));
        const float x = 12.25f, y = -4.75f;
        char bx[4], by[4];
        std::memcpy(bx, &x, 4);
        std::memcpy(by, &y, 4);
        pkt.append(bx, 4);
        pkt.append(by, 4);
        pkt.append(static_cast<char>(0x7F));

        ScopeDataStore dllStore;
        dllCodec->feed(QByteArray::fromHex("AA") + pkt, 2.5, dllStore);
        QCOMPARE(dllCodec->decodedFrames(), quint64(1));
        QCOMPARE(dllStore.channels().size(), 2);
        QCOMPARE(dllStore.channels()[0].name, QStringLiteral("Native_X"));
        QVERIFY(qFuzzyCompare(dllStore.channelValueAt(0, 0), 12.25));
        QVERIFY(qFuzzyCompare(dllStore.channelValueAt(1, 0), -4.75));
    }
}

void TestWorkbench::testPluginManagerLifecycleAndScopeBridge()
{
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());
    const QString uiDir = tmpDir.filePath(QStringLiteral("ui"));
    QVERIFY(QDir().mkpath(uiDir));

    QFile qmlFile(uiDir + QStringLiteral("/MainPage.qml"));
    QVERIFY(qmlFile.open(QIODevice::WriteOnly));
    qmlFile.write("import QtQuick\nItem {}\n");
    qmlFile.close();

    QFile manifestFile(tmpDir.filePath(QStringLiteral("manifest.json")));
    QVERIFY(manifestFile.open(QIODevice::WriteOnly));
    manifestFile.write(
        "{"
        "\"apiVersion\":1,"
        "\"id\":\"test.ext-tool\","
        "\"name\":\"Ext Tool\","
        "\"version\":\"1.2.3\","
        "\"category\":\"Plugins\","
        "\"entryQml\":\"ui/MainPage.qml\","
        "\"backend\":{\"type\":\"none\"},"
        "\"permissions\":[\"clipboard\",\"scope.sink\"]"
        "}");
    manifestFile.close();

    ToolRegistry reg;
    reg.registerTool({ QStringLiteral("serial"), QStringLiteral("Serial"), QStringLiteral("Desc"),
                       QStringLiteral("Connect"), QStringLiteral("COM"), QStringLiteral("qrc:/s.qml"),
                       QStringLiteral("Closed"), false });

    ExportService exp;
    ClipboardHelper clip;
    ScopeDataStore scopeStore;
    PluginManager pm(&reg, &exp, &clip, &scopeStore);

    QVERIFY(pm.installFromFolder(tmpDir.path(), false));
    QCOMPARE(reg.count(), 2);
    QCOMPARE(reg.totalCount(), 2);

    // Move plugin up in ordering & test visibility toggle
    pm.moveTool(QStringLiteral("test.ext-tool"), -1);
    QCOMPARE(reg.idAt(0), QStringLiteral("test.ext-tool"));

    pm.setToolEnabled(QStringLiteral("test.ext-tool"), false);
    QCOMPARE(reg.count(), 1);
    QCOMPARE(reg.totalCount(), 2);
    pm.setToolEnabled(QStringLiteral("test.ext-tool"), true);
    QCOMPARE(reg.count(), 2);

    // Test lazy PluginHostBridge + cross-tool Wave Scope injection
    auto *bridge = qobject_cast<PluginHostBridge *>(pm.hostBridge(QStringLiteral("test.ext-tool")));
    QVERIFY(bridge != nullptr);
    bridge->setStatus(QStringLiteral("Active 10Hz"), true);
    QCOMPARE(reg.toolInfo(QStringLiteral("test.ext-tool")).value(QStringLiteral("statusText")).toString(),
             QStringLiteral("Active 10Hz"));
    QVERIFY(bridge->configureScopeSchema(7, QStringLiteral(
        "{\"name\":\"ExtStream\",\"mode\":\"event\",\"ch\":[{\"n\":\"Sig\",\"kind\":\"logic\",\"t\":\"u8\",\"g\":\"Ext\"}]}")));
    QVERIFY(bridge->pushScopeSample(7, 0.5, QVariantList{ 1 }));
    QVERIFY(bridge->pushScopeMarker(0.5, 1, QStringLiteral("Ext Event")));
    QCOMPARE(scopeStore.streamSampleCount(7), 1);
    QCOMPARE(scopeStore.markerCount(), 1);

    // Hibernate & uninstall cleanly
    pm.hibernateTool(QStringLiteral("test.ext-tool"));
    QVERIFY(!reg.toolInfo(QStringLiteral("test.ext-tool")).value(QStringLiteral("loaded")).toBool());
    QVERIFY(pm.uninstallPlugin(QStringLiteral("test.ext-tool")));
    QCOMPARE(reg.totalCount(), 1);
}

void TestWorkbench::testScopeAutoGroupByValueRange()
{
    ScopeDataStore store;

    // 5 analog channels across 3 distinct numeric scales + 2 logic channels
    ScopeStreamSchema analogSchema;
    analogSchema.streamId = 0;
    analogSchema.streamName = QStringLiteral("Analog");
    auto makeSpec = [](const QString &name, const QString &unit, ScopeChannelKind kind) {
        ScopeChannelSpec c;
        c.name = name;
        c.unit = unit;
        c.groupName = QStringLiteral("Default");
        c.kind = kind;
        return c;
    };
    analogSchema.channels = {
        makeSpec(QStringLiteral("Id"), QStringLiteral("A"), ScopeChannelKind::Analog),
        makeSpec(QStringLiteral("Iq"), QStringLiteral("A"), ScopeChannelKind::Analog),
        makeSpec(QStringLiteral("Vbus"), QStringLiteral("V"), ScopeChannelKind::Analog),
        makeSpec(QStringLiteral("Temp"), QStringLiteral("C"), ScopeChannelKind::Analog),
        makeSpec(QStringLiteral("Speed"), QStringLiteral("RPM"), ScopeChannelKind::Analog),
    };
    store.configureStream(analogSchema);

    ScopeStreamSchema logicSchema;
    logicSchema.streamId = 1;
    logicSchema.streamName = QStringLiteral("Logic");
    logicSchema.isEventMode = true;
    logicSchema.channels = {
        makeSpec(QStringLiteral("PWM_EN"), QString(), ScopeChannelKind::Logic),
        makeSpec(QStringLiteral("FAULT"), QString(), ScopeChannelKind::Logic),
    };
    store.configureStream(logicSchema);

    // Feed representative samples with widely separated value scales
    ScopeSampleBatch analogBatch;
    analogBatch.streamId = 0;
    analogBatch.channelCount = 5;
    ScopeSampleBatch logicBatch;
    logicBatch.streamId = 1;
    logicBatch.channelCount = 2;

    for (int i = 0; i < 40; ++i) {
        const double t = i * 0.01;
        analogBatch.timestampsSec.push_back(t);
        analogBatch.values.push_back(0.4 + 0.1 * (i % 5));        // ~0.4 .. 0.8 A
        analogBatch.values.push_back(0.9 + 0.15 * (i % 4));       // ~0.9 .. 1.35 A
        analogBatch.values.push_back(24.0 + 0.2 * (i % 3));       // ~24.0 .. 24.4 V
        analogBatch.values.push_back(36.0 + 0.5 * (i % 4));       // ~36.0 .. 37.5 C
        analogBatch.values.push_back(1450.0 + 15.0 * (i % 5));    // ~1450 .. 1510 RPM
        ++analogBatch.frameCount;

        if (i % 4 == 0) {
            logicBatch.timestampsSec.push_back(t);
            logicBatch.values.push_back(double(i % 8 == 0 ? 1 : 0));
            logicBatch.values.push_back(0.0);
            ++logicBatch.frameCount;
        }
    }
    store.pushBatch(std::move(analogBatch));
    store.pushBatch(std::move(logicBatch));

    store.autoGroupByValueRange();

    // Expect 3 analog range clusters (~1, ~30, ~1500) + 1 Logic & State group = 4 groups
    QCOMPARE(store.groups().size(), 4);
    const auto &chs = store.channels();
    QCOMPARE(chs.size(), 7);
    QCOMPARE(chs[0].groupId, chs[1].groupId); // Id & Iq together
    QCOMPARE(chs[2].groupId, chs[3].groupId); // Vbus & Temp together
    QVERIFY(chs[0].groupId != chs[2].groupId);
    QVERIFY(chs[2].groupId != chs[4].groupId); // Speed separate
    QCOMPARE(chs[5].groupId, chs[6].groupId); // Logic channels together
    const int logicGrpIdx = store.groupIndexById(chs[5].groupId);
    QVERIFY(logicGrpIdx >= 0);
    QCOMPARE(store.groups()[logicGrpIdx].kind, ScopeGroupKind::LogicTracks);

    // Verify drag-to-new-group helper works cleanly
    const int newGrpId = store.createGroupWithChannel(4, QStringLiteral("Custom Speed"));
    QVERIFY(newGrpId >= 0);
    QCOMPARE(store.channels()[4].groupId, newGrpId);
    const int newGrpIdx = store.groupIndexById(newGrpId);
    QVERIFY(newGrpIdx >= 0);
    QCOMPARE(store.groups()[newGrpIdx].name, QStringLiteral("Custom Speed"));
    QCOMPARE(store.groups()[newGrpIdx].kind, ScopeGroupKind::AnalogPlot);
}

void TestWorkbench::testBleAdvParserNrfConnectFormat()
{
    QVector<BleAdSection> sections;
    // 0x01 Flags: LE General Discoverable (0x02) + BR/EDR Not Supported (0x04) = 0x06
    sections.push_back({ 0x01, QByteArray::fromHex("06") });
    // 0x09 Complete Local Name: "EmbSensor"
    sections.push_back({ 0x09, QByteArray("EmbSensor") });
    // 0x03 Complete List of 16-bit Service UUIDs: 0x180F (Battery) + 0x180D (Heart Rate)
    sections.push_back({ 0x03, QByteArray::fromHex("0F180D18") });
    // 0x0A Tx Power Level: +4 dBm
    sections.push_back({ 0x0A, QByteArray::fromHex("04") });
    // 0x16 Service Data - 16-bit UUID 0x180F: 0x5A (90%)
    sections.push_back({ 0x16, QByteArray::fromHex("0F185A") });
    // 0xFF Apple iBeacon (Company 0x004C, 0x02 0x15 + 16B UUID + Major 0x0001 + Minor 0x0002 + Tx -59 (0xC5))
    sections.push_back({ 0xFF, QByteArray::fromHex("4C000215E2C56DB5DFFB48D2B060D0F5A71096E000010002C5") });

    const BleParsedAdvPacket parsed = BleAdvParser::parseSections(sections);
    QCOMPARE(parsed.localName, QStringLiteral("EmbSensor"));
    QCOMPARE(parsed.adRecords.size(), 6);
    QCOMPARE(parsed.serviceCount, 2);
    QCOMPARE(parsed.txPowerText, QStringLiteral("4 dBm"));
    QVERIFY(parsed.isIBeacon);
    QVERIFY(parsed.flagsText.contains(QStringLiteral("LE General Discoverable")));
    QVERIFY(parsed.flagsText.contains(QStringLiteral("BR/EDR Not Supported")));
    QVERIFY(parsed.manufacturerSummary.contains(QStringLiteral("Apple")));
    QVERIFY(parsed.advDataPreview.contains(QStringLiteral("iBeacon Maj:1 Min:2")));
    QVERIFY(parsed.servicesSummary.contains(QStringLiteral("0x180F")));
    const QVariantMap svcRec = parsed.adRecords.at(2).toMap();
    QVERIFY(svcRec.value(QStringLiteral("valueText")).toString().contains(QStringLiteral("Battery")));
    const QVariantMap mfrRec = parsed.adRecords.at(5).toMap();
    QVERIFY(mfrRec.value(QStringLiteral("valueText")).toString().contains(QStringLiteral("iBeacon")));
    QVERIFY(mfrRec.value(QStringLiteral("valueText")).toString().contains(QStringLiteral("Tx=-59 dBm")));
    QVERIFY(parsed.rawPacketHex.startsWith(QStringLiteral("02 01 06")));

    // Round-trip splitRawPacket from reconstructed RAW bytes
    const QByteArray rawBytes = ProtocolUtils::parseHexPayload(parsed.rawPacketHex);
    const QVector<BleAdSection> roundTrip = BleAdvParser::splitRawPacket(rawBytes);
    QCOMPARE(roundTrip.size(), sections.size());
    for (int i = 0; i < sections.size(); ++i) {
        QCOMPARE(roundTrip[i].type, sections[i].type);
        QCOMPARE(roundTrip[i].data, sections[i].data);
    }
}

void TestWorkbench::testMcpServerProtocolAndSecurity()
{
    ToolRegistry reg;
    reg.registerTool({ QStringLiteral("serial"), QStringLiteral("Serial"), QStringLiteral("UART"),
                       QStringLiteral("Connect"), QStringLiteral("COM"), QStringLiteral("qrc:/s.qml"),
                       QStringLiteral("Closed"), false });

    ScopeDataStore store;
    ScopeStreamSchema schema;
    schema.streamId = 0;
    schema.streamName = QStringLiteral("TestStream");
    ScopeChannelSpec ch;
    ch.name = QStringLiteral("Vbus");
    ch.unit = QStringLiteral("V");
    schema.channels = { ch };
    store.configureStream(schema);
    ScopeSampleBatch batch;
    batch.streamId = 0;
    batch.channelCount = 1;
    batch.frameCount = 4;
    batch.timestampsSec = { 0.0, 0.1, 0.2, 0.3 };
    batch.values = { 24.0, 24.2, 23.8, 24.0 };
    store.pushBatch(std::move(batch));

    McpServer::Dependencies deps;
    deps.toolRegistry = &reg;
    deps.scopeStore = &store;
    McpServer server(deps);
    QVERIFY(server.start(0)); // Ephemeral localhost port
    const int port = server.listeningPort();
    QVERIFY(port > 0);

    auto httpReq = [port](const QByteArray &method, const QByteArray &path,
                          const QByteArray &body, const QString &token, int *outStatus) -> QByteArray {
        QTcpSocket client;
        client.connectToHost(QHostAddress::LocalHost, static_cast<quint16>(port));
        if (!client.waitForConnected(2000))
            return {};
        QByteArray req;
        req.append(method + " " + path + " HTTP/1.1\r\nHost: 127.0.0.1\r\n");
        if (!token.isEmpty())
            req.append("Authorization: Bearer " + token.toUtf8() + "\r\n");
        if (!body.isEmpty()) {
            req.append("Content-Type: application/json\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n");
        }
        req.append("Connection: close\r\n\r\n");
        req.append(body);
        client.write(req);
        client.flush();

        QByteArray resp;
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < 3000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            if (client.bytesAvailable() > 0)
                resp.append(client.readAll());
            if (client.state() == QAbstractSocket::UnconnectedState && client.bytesAvailable() == 0 && !resp.isEmpty())
                break;
        }
        const int sep = resp.indexOf("\r\n\r\n");
        if (sep < 0)
            return {};
        const QByteArray statusLine = resp.left(resp.indexOf("\r\n"));
        const QList<QByteArray> parts = statusLine.split(' ');
        if (outStatus)
            *outStatus = (parts.size() >= 2) ? parts.at(1).toInt() : 0;
        return resp.mid(sep + 4);
    };

    // 1. Health endpoint works without token
    int status = 0;
    const QByteArray healthBody = httpReq("GET", "/health", {}, {}, &status);
    QCOMPARE(status, 200);
    QCOMPARE(QJsonDocument::fromJson(healthBody).object().value(QStringLiteral("ok")).toBool(), true);

    // 2. Missing Bearer token is rejected with 401
    httpReq("POST", "/mcp", R"({"jsonrpc":"2.0","id":1,"method":"ping"})", {}, &status);
    QCOMPARE(status, 401);

    // 3. Authenticated initialize + tools/list
    const QString tok = server.authToken();
    const QByteArray initBody = httpReq("POST", "/mcp",
                                        R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})", tok, &status);
    QCOMPARE(status, 200);
    const QJsonObject initRes = QJsonDocument::fromJson(initBody).object().value(QStringLiteral("result")).toObject();
    QCOMPARE(initRes.value(QStringLiteral("serverInfo")).toObject().value(QStringLiteral("name")).toString(),
             QStringLiteral("EmbStation"));

    const QByteArray listBody = httpReq("POST", "/mcp",
                                        R"({"jsonrpc":"2.0","id":2,"method":"tools/list"})", tok, &status);
    QCOMPARE(status, 200);
    const QJsonArray tools = QJsonDocument::fromJson(listBody).object().value(QStringLiteral("result")).toObject()
                                 .value(QStringLiteral("tools")).toArray();
    QVERIFY(tools.size() >= 34);

    // 4. Call protocol_crc (read-only) -> exact CRC16-Modbus 0x0BC4
    const QByteArray crcBody = httpReq("POST", "/mcp",
                                       R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"protocol_crc","arguments":{"data":"01 03 00 00 00 02","as_hex":true}}})",
                                       tok, &status);
    QCOMPARE(status, 200);
    const QJsonObject crcCall = QJsonDocument::fromJson(crcBody).object().value(QStringLiteral("result")).toObject();
    QCOMPARE(crcCall.value(QStringLiteral("isError")).toBool(), false);
    const QString crcText = crcCall.value(QStringLiteral("content")).toArray().at(0).toObject().value(QStringLiteral("text")).toString();
    QVERIFY(crcText.contains(QStringLiteral("0x0BC4")));

    // 5. Call scope_get_stats & scope_push_marker
    const QByteArray statsBody = httpReq("POST", "/mcp",
                                         R"({"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"scope_get_stats","arguments":{"window_sec":5.0}}})",
                                         tok, &status);
    QCOMPARE(status, 200);
    QVERIFY(statsBody.contains("Vbus"));

    httpReq("POST", "/mcp",
            R"({"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"scope_push_marker","arguments":{"label":"AI Spike","level":"warn"}}})",
            tok, &status);
    QCOMPARE(status, 200);
    QCOMPARE(store.markerCount(), 1);
    QCOMPARE(store.markers().first().label, QStringLiteral("[AI] AI Spike"));

    // 6. Write tools blocked by default ReadOnly safety policy
    for (const char *blockedCall : {
             R"({"jsonrpc":"2.0","id":6,"method":"tools/call","params":{"name":"serial_send","arguments":{"data":"AT"}}})",
             R"({"jsonrpc":"2.0","id":61,"method":"tools/call","params":{"name":"rtt_open","arguments":{"device":"STM32F407VG"}}})",
             R"({"jsonrpc":"2.0","id":62,"method":"tools/call","params":{"name":"ble_bond","arguments":{"address":"AA:BB:CC:DD:EE:FF","action":"pair"}}})",
             R"({"jsonrpc":"2.0","id":63,"method":"tools/call","params":{"name":"ssh_send_command","arguments":{"command":"uname -a"}}})",
             R"({"jsonrpc":"2.0","id":64,"method":"tools/call","params":{"name":"scope_control","arguments":{"action":"clear"}}})"
         }) {
        const QByteArray sendBody = httpReq("POST", "/mcp", blockedCall, tok, &status);
        QCOMPARE(status, 200);
        const QJsonObject sendRes = QJsonDocument::fromJson(sendBody).object().value(QStringLiteral("result")).toObject();
        QCOMPARE(sendRes.value(QStringLiteral("isError")).toBool(), true);
        QVERIFY(sendBody.contains("Read-Only"));
    }

    // 6b. New read-only tools (rtt_list_channels + scope_save_capture)
    const QByteArray rttBody = httpReq("POST", "/mcp",
                                       R"({"jsonrpc":"2.0","id":65,"method":"tools/call","params":{"name":"rtt_list_channels","arguments":{}}})",
                                       tok, &status);
    QCOMPARE(status, 200);
    QCOMPARE(QJsonDocument::fromJson(rttBody).object().value(QStringLiteral("result")).toObject().value(QStringLiteral("isError")).toBool(), false);
    QVERIFY(rttBody.contains("sessionConnected"));

    QTemporaryDir capDir;
    QVERIFY(capDir.isValid());
    const QString capPath = QDir(capDir.path()).filePath(QStringLiteral("mcp_test.embcap"));
    const QByteArray saveCapReq = QJsonDocument(QJsonObject{
        { QStringLiteral("jsonrpc"), QStringLiteral("2.0") },
        { QStringLiteral("id"), 66 },
        { QStringLiteral("method"), QStringLiteral("tools/call") },
        { QStringLiteral("params"), QJsonObject{
            { QStringLiteral("name"), QStringLiteral("scope_save_capture") },
            { QStringLiteral("arguments"), QJsonObject{
                { QStringLiteral("path"), capPath },
                { QStringLiteral("format"), QStringLiteral("embcap") }
            } }
        } }
    }).toJson(QJsonDocument::Compact);
    const QByteArray capBody = httpReq("POST", "/mcp", saveCapReq, tok, &status);
    QCOMPARE(status, 200);
    QCOMPARE(QJsonDocument::fromJson(capBody).object().value(QStringLiteral("result")).toObject().value(QStringLiteral("isError")).toBool(), false);
    QVERIFY(QFileInfo::exists(capPath));

    // 7. Resource read
    const QByteArray resBody = httpReq("POST", "/mcp",
                                       R"({"jsonrpc":"2.0","id":7,"method":"resources/read","params":{"uri":"embstation://status"}})",
                                       tok, &status);
    QCOMPARE(status, 200);
    QVERIFY(resBody.contains("ReadOnly"));

    server.stop();

    // 8. Automatic port-conflict fallback when configured port is already occupied
    QTcpServer portBlocker;
    QVERIFY(portBlocker.listen(QHostAddress::LocalHost, 0));
    const int busyPort = static_cast<int>(portBlocker.serverPort());
    server.setPort(busyPort);
    QVERIFY2(server.start(), qPrintable(server.lastError()));
    QVERIFY(server.isRunning());
    QVERIFY(server.listeningPort() != busyPort);
    QVERIFY(server.listeningPort() > 0);
    QVERIFY(server.lastError().isEmpty());
    server.stop();
    portBlocker.close();
}

void TestWorkbench::testScopeCaptureSaveLoadAndCsvImport()
{
    ScopeDataStore src;

    // Stream 0: periodic analog stream (Vbus, Id)
    ScopeStreamSchema s0;
    s0.streamId = 0;
    s0.streamName = QStringLiteral("Power");
    ScopeChannelSpec chVbus;
    chVbus.name = QStringLiteral("Vbus");
    chVbus.unit = QStringLiteral("V");
    chVbus.groupName = QStringLiteral("Power");
    chVbus.kind = ScopeChannelKind::Analog;
    chVbus.scale = 1.0;
    chVbus.offset = 0.0;
    ScopeChannelSpec chId;
    chId.name = QStringLiteral("Id");
    chId.unit = QStringLiteral("A");
    chId.groupName = QStringLiteral("Power");
    chId.kind = ScopeChannelKind::Analog;
    s0.channels = { chVbus, chId };
    src.configureStream(s0);

    // Stream 1: event-mode logic + state stream (PWM_EN, FSM)
    ScopeStreamSchema s1;
    s1.streamId = 1;
    s1.streamName = QStringLiteral("Ctrl");
    s1.isEventMode = true;
    ScopeChannelSpec chPwm;
    chPwm.name = QStringLiteral("PWM_EN");
    chPwm.groupName = QStringLiteral("Control");
    chPwm.kind = ScopeChannelKind::Logic;
    ScopeChannelSpec chFsm;
    chFsm.name = QStringLiteral("FSM");
    chFsm.groupName = QStringLiteral("Control");
    chFsm.kind = ScopeChannelKind::State;
    chFsm.stateMap.insert(0, QStringLiteral("IDLE"));
    chFsm.stateMap.insert(1, QStringLiteral("RUN"));
    chFsm.stateMap.insert(2, QStringLiteral("FAULT"));
    s1.channels = { chPwm, chFsm };
    src.configureStream(s1);

    // Push multi-rate samples
    ScopeSampleBatch b0;
    b0.streamId = 0;
    b0.channelCount = 2;
    for (int i = 0; i < 10; ++i) {
        b0.timestampsSec.push_back(1.0 + i * 0.1);
        b0.values.push_back(24.0 + i * 0.25);
        b0.values.push_back(1.5 + i * 0.05);
        ++b0.frameCount;
    }
    src.pushBatch(std::move(b0));

    ScopeSampleBatch b1;
    b1.streamId = 1;
    b1.channelCount = 2;
    b1.timestampsSec = { 1.0, 1.35, 1.75 };
    b1.values = { 0.0, 0.0, 1.0, 1.0, 0.0, 2.0 };
    b1.frameCount = 3;
    src.pushBatch(std::move(b1));

    src.pushMarker(ScopeEventMarker{ 1.75, 2, QStringLiteral("Overcurrent Trip") });

    // 1. Lossless .embcap round-trip
    const QByteArray archive = src.buildCaptureArchive();
    QVERIFY(archive.startsWith("EMBCAP01"));

    ScopeDataStore dst;
    QString err;
    QVERIFY2(dst.loadCaptureArchive(archive, &err), qPrintable(err));
    QCOMPARE(dst.channels().size(), 4);
    QCOMPARE(dst.streamSampleCount(0), 10);
    QCOMPARE(dst.streamSampleCount(1), 3);
    QCOMPARE(dst.markerCount(), 1);
    QCOMPARE(dst.markers().first().label, QStringLiteral("Overcurrent Trip"));
    QCOMPARE(dst.earliestTimeSec(), 1.0);
    QVERIFY(qAbs(dst.latestTimeSec() - 1.9) < 1e-6);

    // Verify exact values & stateMap at mid-playback timestamps
    QVERIFY(qAbs(dst.channelValueAt(0, 4) - 25.0) < 1e-6);
    QCOMPARE(dst.channelFormattedAtTime(3, 1.50), QStringLiteral("RUN"));
    QCOMPARE(dst.channelFormattedAtTime(3, 1.80), QStringLiteral("FAULT"));
    QCOMPARE(dst.channelFormattedAtTime(2, 1.50), QStringLiteral("HIGH"));

    // Verify playback limit clipping state
    dst.setPlaybackLimit(true, 1.5);
    QVERIFY(dst.hasPlaybackLimit());
    QCOMPARE(dst.playbackLimitSec(), 1.5);
    dst.clearData();
    QVERIFY(!dst.hasPlaybackLimit());

    // 2. CSV export & import round-trip
    const QByteArray csv = src.buildCsvExport();
    QVERIFY(!csv.isEmpty());
    ScopeDataStore csvStore;
    QVERIFY2(csvStore.loadCsvCapture(csv, &err), qPrintable(err));
    QCOMPARE(csvStore.channels().size(), 4);
    QVERIFY(csvStore.streamSampleCount(0) >= 10);
    QCOMPARE(csvStore.channels().at(0).name, QStringLiteral("Vbus"));
    QVERIFY(qAbs(csvStore.channelValueAt(0, 0) - 24.0) < 1e-3);
}

void TestWorkbench::testScopeTransportsAndLogicLoopback()
{
    // Helper: build a real EmbPlot multi-stream payload (Analog Stream 0 + Logic/State Stream 1 + Marker)
    auto makeMultiStreamPayload = []() -> QByteArray {
        QByteArray wire;
        auto writeCb = [](const uint8_t *data, size_t len, void *user) {
            static_cast<QByteArray *>(user)->append(reinterpret_cast<const char *>(data), static_cast<int>(len));
        };
        ep_ctx_t ep;
        ep_init(&ep, writeCb, &wire, 1);
        ep_send_schema(&ep, 0,
                       "{\"name\":\"Power\",\"mode\":\"periodic\",\"fs\":500,\"ch\":["
                       "{\"n\":\"Vbus\",\"kind\":\"analog\",\"t\":\"f32\",\"u\":\"V\",\"g\":\"Power\"},"
                       "{\"n\":\"Ibus\",\"kind\":\"analog\",\"t\":\"f32\",\"u\":\"A\",\"g\":\"Power\"}]}");
        ep_send_schema(&ep, 1,
                       "{\"name\":\"Logic\",\"mode\":\"event\",\"ch\":["
                       "{\"n\":\"PWM_EN\",\"kind\":\"logic\",\"t\":\"u8\",\"byte\":0,\"bit\":0,\"g\":\"Logic\"},"
                       "{\"n\":\"FAULT\",\"kind\":\"logic\",\"t\":\"u8\",\"byte\":0,\"bit\":1,\"g\":\"Logic\"},"
                       "{\"n\":\"FSM\",\"kind\":\"state\",\"t\":\"u8\",\"byte\":1,\"g\":\"Logic\","
                       "\"map\":{\"0\":\"IDLE\",\"1\":\"RUN\",\"2\":\"TRIP\"}}]}");
        const float vals[4] = { 24.5f, 3.25f, 24.25f, 3.50f };
        ep_send_uniform_f32(&ep, 0, vals, 2, 2, 1, 10000u, 2000u);
        const uint8_t logicRec[2] = { 0x01u /* PWM_EN=1, FAULT=0 */, 1u /* RUN */ };
        ep_send_mixed_event_single(&ep, 1, 11000u, logicRec, 2);
        ep_send_marker(&ep, 11500u, EP_LEVEL_WARN, "Loopback Marker");
        return wire;
    };

    const QByteArray multiWire = makeMultiStreamPayload();

    // ── 1. TCP / RTT Bridge real socket loopback (with SEGGER ASCII welcome banner + fragmentation) ──
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        QByteArray serverReceivedTx;
        QTcpSocket *serverPeer = nullptr;

        QObject::connect(&server, &QTcpServer::newConnection, &server, [&]() {
            serverPeer = server.nextPendingConnection();
            QObject::connect(serverPeer, &QTcpSocket::readyRead, serverPeer, [&]() {
                serverReceivedTx.append(serverPeer->readAll());
            });
            // Prepend realistic SEGGER J-Link RTT ASCII banner before binary EmbPlot frames
            const QByteArray banner = "SEGGER J-Link V9.42 - Real time terminal output\r\nProcess: JLink.exe\r\n";
            serverPeer->write(banner);
            serverPeer->write(multiWire.left(37)); // fragmented chunk 1
            serverPeer->flush();
            QTimer::singleShot(15, serverPeer, [serverPeer, multiWire]() {
                serverPeer->write(multiWire.mid(37)); // chunk 2
                serverPeer->flush();
            });
        });

        ScopeDataStore store;
        EmbPlotCodec codec;
        TcpTelemetrySource tcpSrc;
        QObject::connect(&tcpSrc, &ITelemetrySource::bytesReceived, &tcpSrc, [&](const QByteArray &chunk) {
            codec.feed(chunk, 0.0, store);
        });

        QString err;
        QVariantMap p;
        p.insert(QStringLiteral("host"), QStringLiteral("127.0.0.1"));
        p.insert(QStringLiteral("port"), static_cast<int>(server.serverPort()));
        QVERIFY2(tcpSrc.open(p, &err), qPrintable(err));
        QTRY_VERIFY_WITH_TIMEOUT(tcpSrc.isConnected(), 2000);
        QTRY_COMPARE_WITH_TIMEOUT(store.streamSampleCount(0), 2, 2000);
        QTRY_COMPARE_WITH_TIMEOUT(store.streamSampleCount(1), 1, 2000);
        QCOMPARE(store.markerCount(), 1);
        QVERIFY(qAbs(store.channelValueAt(0, 0) - 24.5) < 1e-4);
        QCOMPARE(store.channelLatestFormatted(2), QStringLiteral("HIGH"));
        QCOMPARE(store.channelLatestFormatted(4), QStringLiteral("RUN"));

        // Verify bidirectional command TX back to TCP server
        const QByteArray syncTx = EmbPlotCodec::encodeSync(EmbPlotProto::SyncRequestSchema, 0xFF, 1, true);
        QVERIFY(tcpSrc.sendBytes(syncTx, &err));
        QTRY_VERIFY_WITH_TIMEOUT(serverReceivedTx.contains(syncTx), 2000);

        tcpSrc.close();
        server.close();
    }

    // ── 2. UDP real socket loopback (bidirectional) ──
    {
        QUdpSocket remotePeer;
        QVERIFY(remotePeer.bind(QHostAddress::LocalHost, 0));

        ScopeDataStore store;
        EmbPlotCodec codec;
        UdpTelemetrySource udpSrc;
        QObject::connect(&udpSrc, &ITelemetrySource::bytesReceived, &udpSrc, [&](const QByteArray &chunk) {
            codec.feed(chunk, 0.0, store);
        });

        // Find a free localhost UDP port by probing
        QUdpSocket probe;
        QVERIFY(probe.bind(QHostAddress::LocalHost, 0));
        const quint16 listenPort = probe.localPort();
        probe.close();

        QString err;
        QVariantMap p;
        p.insert(QStringLiteral("listenPort"), static_cast<int>(listenPort));
        p.insert(QStringLiteral("remoteHost"), QStringLiteral("127.0.0.1"));
        p.insert(QStringLiteral("remotePort"), static_cast<int>(remotePeer.localPort()));
        QVERIFY2(udpSrc.open(p, &err), qPrintable(err));
        QVERIFY(udpSrc.isConnected());

        // Push multi-stream EmbPlot datagram from remote UDP peer
        QVERIFY(remotePeer.writeDatagram(multiWire, QHostAddress::LocalHost, listenPort) == multiWire.size());
        QTRY_COMPARE_WITH_TIMEOUT(store.streamSampleCount(0), 2, 2000);
        QTRY_COMPARE_WITH_TIMEOUT(store.streamSampleCount(1), 1, 2000);
        QCOMPARE(store.channelLatestFormatted(4), QStringLiteral("RUN"));

        // Verify bidirectional UDP command TX
        QVERIFY(udpSrc.sendBytes(QByteArray("SPEED=2000\n"), &err));
        QTRY_VERIFY_WITH_TIMEOUT(remotePeer.hasPendingDatagrams(), 2000);
        QByteArray rx;
        rx.resize(static_cast<int>(remotePeer.pendingDatagramSize()));
        remotePeer.readDatagram(rx.data(), rx.size());
        QCOMPARE(rx, QByteArray("SPEED=2000\n"));

        udpSrc.close();
    }

    // ── 3. Local Feeder real Windows Named Pipe + Local UDP loopback ──
    {
        QUdpSocket probe;
        QVERIFY(probe.bind(QHostAddress::LocalHost, 0));
        const quint16 feederUdpPort = probe.localPort();
        probe.close();

        const QString pipeName = QStringLiteral("EmbStation.UnitTestPipe.%1").arg(QCoreApplication::applicationPid());
        ScopeDataStore store;
        EmbPlotCodec codec;
        LocalFeederTelemetrySource feederSrc;
        QObject::connect(&feederSrc, &ITelemetrySource::bytesReceived, &feederSrc, [&](const QByteArray &chunk) {
            codec.feed(chunk, 0.0, store);
        });

        QString err;
        QVariantMap p;
        p.insert(QStringLiteral("feederPipeName"), pipeName);
        p.insert(QStringLiteral("feederUdpPort"), static_cast<int>(feederUdpPort));
        QVERIFY2(feederSrc.open(p, &err), qPrintable(err));

        // Connect Named Pipe client and push Stream 0 + Stream 1 via Pipe
        QLocalSocket pipeClient;
        QByteArray pipeClientRx;
        QObject::connect(&pipeClient, &QLocalSocket::readyRead, &pipeClient, [&]() {
            pipeClientRx.append(pipeClient.readAll());
        });
        pipeClient.connectToServer(pipeName);
        QVERIFY(pipeClient.waitForConnected(2000));
        pipeClient.write(multiWire);
        pipeClient.flush();

        QTRY_COMPARE_WITH_TIMEOUT(store.streamSampleCount(0), 2, 2000);
        QTRY_COMPARE_WITH_TIMEOUT(store.streamSampleCount(1), 1, 2000);

        // Also push a follow-up UDP sample into the same Local Feeder!
        QUdpSocket udpFeederClient;
        const QByteArray extraFrame = EmbPlotCodec::encodeUniformFloat32(
            0, { 25.0f, 4.0f }, 2, 1, true, 14000u, 0, false, 99, true);
        QVERIFY(udpFeederClient.writeDatagram(extraFrame, QHostAddress::LocalHost, feederUdpPort) == extraFrame.size());
        QTRY_COMPARE_WITH_TIMEOUT(store.streamSampleCount(0), 3, 2000);
        QVERIFY(qAbs(store.channelValueAt(0, 2) - 25.0) < 1e-4);

        // Verify bidirectional command TX reaches Named Pipe client
        QVERIFY(feederSrc.sendBytes(QByteArray("PING\n"), &err));
        QTRY_VERIFY_WITH_TIMEOUT(pipeClientRx.contains("PING\n"), 2000);

        pipeClient.disconnectFromServer();
        feederSrc.close();
    }

    // ── 4. Native J-Link RTT, USB HID & WinUSB sanity & framing tests ──
    {
        const QString detectedDll = JLinkRttTelemetrySource::detectJLinkDllPath();
        if (!detectedDll.isEmpty())
            QVERIFY(QFileInfo::exists(detectedDll));

        JLinkRttTelemetrySource rttSrc;
        QString err;
        QVERIFY(!rttSrc.open(QVariantMap{}, &err)); // missing device rejected cleanly
        QVERIFY(!err.isEmpty());

        // USB HID report packet framing & Report ID stripping
        const QByteArray txPkt = UsbHidTelemetrySource::buildOutputReportPacket(QByteArray("ABC"), 8, 0x02);
        QCOMPARE(txPkt.size(), 8);
        QCOMPARE(static_cast<quint8>(txPkt[0]), quint8(0x02));
        QCOMPARE(txPkt.mid(1, 3), QByteArray("ABC"));
        QCOMPARE(txPkt.mid(4), QByteArray(4, '\0'));
        QCOMPARE(UsbHidTelemetrySource::extractInputPayload(txPkt, true), txPkt.mid(1));
        QCOMPARE(UsbHidTelemetrySource::extractInputPayload(txPkt, false), txPkt);

        // Live Windows enumeration runs cleanly even when no custom USB device is attached
        const auto hidDevs = UsbHidTelemetrySource::enumerateDevices(false);
        Q_UNUSED(hidDevs)
        const auto winUsbDevs = WinUsbTelemetrySource::enumerateDevices();
        Q_UNUSED(winUsbDevs)

        WinUsbTelemetrySource winUsbSrc;
        QVERIFY(!winUsbSrc.open(QVariantMap{}, &err));
        QVERIFY(!err.isEmpty());
    }

    // ── 5. JLinkSessionHub single-probe multi-channel multiplexing (Ch0 Console + Ch1 Wave Scope) ──
    {
        JLinkRttTelemetrySource consoleCh0;
        JLinkRttTelemetrySource scopeCh1;
        QByteArray consoleRx;
        ScopeDataStore scopeStore;
        EmbPlotCodec scopeCodec;

        QObject::connect(&consoleCh0, &ITelemetrySource::bytesReceived, &consoleCh0, [&](const QByteArray &b) {
            consoleRx.append(b);
        });
        QObject::connect(&scopeCh1, &ITelemetrySource::bytesReceived, &scopeCh1, [&](const QByteArray &b) {
            scopeCodec.feed(b, 0.0, scopeStore);
        });

        QString err;
        QVariantMap p0;
        p0.insert(QStringLiteral("device"), QStringLiteral("STM32F407VG"));
        p0.insert(QStringLiteral("upChannel"), 0);
        p0.insert(QStringLiteral("downChannel"), 0);
        p0.insert(QStringLiteral("dryRunLoopback"), true);

        QVariantMap p1 = p0;
        p1.insert(QStringLiteral("upChannel"), 1);

        QVERIFY2(consoleCh0.open(p0, &err), qPrintable(err));
        QVERIFY2(scopeCh1.open(p1, &err), qPrintable(err));
        QCOMPARE(JLinkSessionHub::instance().activeSubscriberCount(), 2);
        QTRY_VERIFY_WITH_TIMEOUT(consoleCh0.isConnected() && scopeCh1.isConnected(), 2000);

        // Route Ch0 text log & Ch1 EmbPlot binary multi-stream simultaneously over 1 shared hub!
        JLinkSessionHub::instance().dispatchUpChannelBytes(0, QByteArray("[RTT] Boot OK\r\n"));
        JLinkSessionHub::instance().dispatchUpChannelBytes(1, multiWire);

        QTRY_COMPARE_WITH_TIMEOUT(consoleRx, QByteArray("[RTT] Boot OK\r\n"), 2000);
        QTRY_COMPARE_WITH_TIMEOUT(scopeStore.streamSampleCount(0), 2, 2000);
        QTRY_COMPARE_WITH_TIMEOUT(scopeStore.streamSampleCount(1), 1, 2000);
        QCOMPARE(scopeStore.channelLatestFormatted(4), QStringLiteral("RUN"));

        // Live channel switch without disconnecting: move console from Up Ch0 -> Up Ch2
        consoleCh0.setChannels(2, 0);
        consoleRx.clear();
        JLinkSessionHub::instance().dispatchUpChannelBytes(0, QByteArray("IGNORED_CH0"));
        JLinkSessionHub::instance().dispatchUpChannelBytes(2, QByteArray("[RTT-Ch2] Live Switch OK\r\n"));
        QTRY_COMPARE_WITH_TIMEOUT(consoleRx, QByteArray("[RTT-Ch2] Live Switch OK\r\n"), 2000);

        // Verify RTT descriptor info exposure
        JLinkSessionHub::instance().setSimulatedRttChannelsInfo(
            { QVariantMap{{ QStringLiteral("index"), 0 }, { QStringLiteral("name"), QStringLiteral("Terminal") }, { QStringLiteral("size"), 1024 }} },
            { QVariantMap{{ QStringLiteral("index"), 0 }, { QStringLiteral("name"), QStringLiteral("Terminal") }, { QStringLiteral("size"), 16 }} });
        QCOMPARE(JLinkSessionHub::instance().upChannelsInfo().size(), 1);
        QCOMPARE(JLinkSessionHub::instance().downChannelsInfo().size(), 1);

        // Closing Ch0 console leaves Ch1 Wave Scope session active on the shared probe!
        consoleCh0.close();
        QCOMPARE(JLinkSessionHub::instance().activeSubscriberCount(), 1);
        QVERIFY(JLinkSessionHub::instance().isSessionConnected());

        // Closing the final subscriber cleanly shuts down the shared session
        scopeCh1.close();
        QCOMPARE(JLinkSessionHub::instance().activeSubscriberCount(), 0);
        QVERIFY(!JLinkSessionHub::instance().isSessionConnected());

        // 6. Dynamic J-Link device catalog (auto-loaded from installed JLink_x64.dll) & MRU history
        const int catalogCnt = JLinkSessionHub::instance().ensureCatalogLoaded();
        if (!JLinkSessionHub::detectJLinkDllPath().isEmpty()) {
            QVERIFY2(catalogCnt > 1000, "Expected live SEGGER JLink_x64.dll catalog to return >1000 MCUs");
            const QVariantList hits = JLinkSessionHub::instance().searchDevices(QStringLiteral("STM32F407VG"), 10);
            QVERIFY(!hits.isEmpty());
            QCOMPARE(hits.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("STM32F407VG"));
        }

        // MRU persistence & recall (clean up test sentinel afterwards)
        const QString testDev = QStringLiteral("__UnitTest_MCU_999__");
        JLinkSessionHub::instance().recordRecentConfig(testDev, QStringLiteral("JTAG"), 4000, 0, 0, QStringLiteral("0x9fec0"));
        const QVariantMap found = JLinkSessionHub::instance().findRecentConfig(testDev);
        QCOMPARE(found.value(QStringLiteral("device")).toString(), testDev);
        QCOMPARE(found.value(QStringLiteral("iface")).toString(), QStringLiteral("JTAG"));
        QCOMPARE(found.value(QStringLiteral("rttAddress")).toString(), QStringLiteral("0x9fec0"));
        JLinkSessionHub::instance().removeRecentConfig(testDev);
        QVERIFY(JLinkSessionHub::instance().findRecentConfig(testDev).isEmpty());
    }
}

void TestWorkbench::testAnsiTerminalRenderingAndSearch()
{
    // 1. Real Zephyr RTOS Shell RTT log with cursor-left + erase-display + SGR reset
    const QByteArray zephyrInf =
        "\x1b[7D\x1b[J[00:00:15.000,000] \x1b[0m<inf> cpu_load: CPU0 load: 32.5%\x1b[0m";
    QVERIFY(ProtocolUtils::hasAnsiEscape(zephyrInf));
    QCOMPARE(ProtocolUtils::formatTerminalPlainText(zephyrInf),
             QStringLiteral("[00:00:15.000,000] <inf> cpu_load: CPU0 load: 32.5%"));
    const QString styledInf = ProtocolUtils::formatTerminalStyledText(zephyrInf, true);
    QVERIFY(styledInf.contains(QStringLiteral("&lt;inf&gt;")));
    QVERIFY(!styledInf.contains(QStringLiteral(".[7D")));

    // 2. Zephyr prompt overwritten in-place by cursor-left 7 + erase-to-end + bold yellow warning
    const QByteArray zephyrWrn =
        "\x1b[1;32mrtt:~$ \x1b[m\x1b[7D\x1b[J[00:00:15.633,000] \x1b[1;33m<wrn> ICM45606_STREAM: Ignored 1 interrupt(s)\x1b[0m";
    QCOMPARE(ProtocolUtils::formatTerminalPlainText(zephyrWrn),
             QStringLiteral("[00:00:15.633,000] <wrn> ICM45606_STREAM: Ignored 1 interrupt(s)"));
    const QString styledWrnDark = ProtocolUtils::formatTerminalStyledText(zephyrWrn, true);
    QVERIFY(styledWrnDark.contains(QStringLiteral("#FFD60A")));
    QVERIFY(styledWrnDark.contains(QStringLiteral("<b>&lt;wrn&gt; ICM45606_STREAM: Ignored 1 interrupt(s)</b>")));
    QVERIFY(!styledWrnDark.contains(QStringLiteral("rtt:~$")));

    // Light theme uses high-contrast amber instead of bright yellow
    const QString styledWrnLight = ProtocolUtils::formatTerminalStyledText(zephyrWrn, false);
    QVERIFY(styledWrnLight.contains(QStringLiteral("#A85D00")));

    // 3. Standalone colored prompt & UTF-8 + carriage return overwrite
    const QByteArray prompt = "\x1b[1;32mrtt:~$ \x1b[m";
    QCOMPARE(ProtocolUtils::formatTerminalPlainText(prompt), QStringLiteral("rtt:~$ "));
    QVERIFY(ProtocolUtils::formatTerminalStyledText(prompt, true).contains(QStringLiteral("#30D158")));

    const QByteArray crProgress = "Sync 10%\r\x1b[36mSync 100%\x1b[0m";
    QCOMPARE(ProtocolUtils::formatTerminalPlainText(crProgress), QStringLiteral("Sync 100%"));
    QVERIFY(ProtocolUtils::formatTerminalStyledText(crProgress, true).contains(QStringLiteral("#64D2FF")));

    const QByteArray utf8Colored = QByteArray("\x1b[32m") + QStringLiteral("温度: 32.5°C").toUtf8() + QByteArray("\x1b[0m");
    QCOMPARE(ProtocolUtils::formatTerminalPlainText(utf8Colored), QStringLiteral("温度: 32.5°C"));

    // 4. SerialLogModel preserves lossless HEX while providing clean ANSI plain/styled text & search
    SerialLogModel model;
    model.setDarkTheme(true);
    model.setViewMode(QStringLiteral("ASCII"));
    model.appendEntry(SerialLogEntry{ QStringLiteral("18:00:38.505"), QStringLiteral("RX"), zephyrWrn, {}, true });
    model.appendEntry(SerialLogEntry{ QStringLiteral("18:00:38.536"), QStringLiteral("RX"), QByteArray("PLAIN OK"), {}, true });

    QCOMPARE(model.data(model.index(0), SerialLogModel::DisplayTextRole).toString(),
             QStringLiteral("[00:00:15.633,000] <wrn> ICM45606_STREAM: Ignored 1 interrupt(s)"));
    QVERIFY(model.data(model.index(0), SerialLogModel::StyledTextRole).toString().contains(QStringLiteral("#FFD60A")));
    // Plain lines without ESC skip StyledText overhead
    QCOMPARE(model.data(model.index(1), SerialLogModel::StyledTextRole).toString(), QString());
    // Lossless raw bytes remain intact in HEX role
    QVERIFY(model.data(model.index(0), SerialLogModel::HexTextRole).toString().startsWith(QStringLiteral("1B 5B 31 3B 33 32 6D")));

    // Search matches cleaned text in ASCII mode AND highlights matched characters in RichText
    model.setSearchKeyword(QStringLiteral("err"));
    QCOMPARE(model.searchHitCount(), 1);
    QCOMPARE(model.currentHitRow(), 0);
    const QString hitHtml = model.data(model.index(0), SerialLogModel::StyledTextRole).toString();
    QVERIFY(hitHtml.contains(QStringLiteral("background-color:#FF9F0A")));
    QVERIFY(hitHtml.contains(QStringLiteral(">err</span>")));
    QVERIFY(hitHtml.contains(QStringLiteral("color:#FFD60A")));

    // Clear search -> returns to lightweight StyledText without background-color span
    model.setSearchKeyword(QString());
    QVERIFY(!model.data(model.index(0), SerialLogModel::StyledTextRole).toString().contains(QStringLiteral("background-color")));

    // Theme toggle refreshes styled palette
    model.setDarkTheme(false);
    QVERIFY(model.data(model.index(0), SerialLogModel::StyledTextRole).toString().contains(QStringLiteral("#A85D00")));

    // HEX mode disables ANSI styled rendering when not searching, but highlights HEX search hits
    model.setViewMode(QStringLiteral("HEX"));
    QCOMPARE(model.data(model.index(0), SerialLogModel::StyledTextRole).toString(), QString());
    QVERIFY(model.data(model.index(0), SerialLogModel::DisplayTextRole).toString().startsWith(QStringLiteral("1B 5B 31 3B 33 32 6D")));
    model.setSearchKeyword(QStringLiteral("1B 5B"));
    QCOMPARE(model.searchHitCount(), 1);
    QVERIFY(model.data(model.index(0), SerialLogModel::StyledTextRole).toString().contains(QStringLiteral(">1B 5B</span>")));

    // 5. Pure ANSI prompt+erase sequence (e.g. "\x1b[1;32mrtt:~$ \x1b[m\x1b[7D\x1b[J") must NOT leak raw HEX in ASCII mode
    const QByteArray erasedPrompt = QByteArray::fromHex("1B5B313B33326D7274743A7E24201B5B6D1B5B37441B5B4A");
    SerialLogModel ansiModel;
    ansiModel.setViewMode(QStringLiteral("ASCII"));
    ansiModel.appendEntry(SerialLogEntry{ QStringLiteral("16:44:31.591"), QStringLiteral("RX"), erasedPrompt, {}, true });
    QCOMPARE(ansiModel.rowCount(), 0); // Hidden as empty terminal-erased line in ASCII mode
    QCOMPARE(SerialLogModel::formatPayload(
                 SerialLogEntry{ QStringLiteral("16:44:31.591"), QStringLiteral("RX"), erasedPrompt, {}, true },
                 QStringLiteral("ASCII")),
             QString());
    // Switching to HEX mode still preserves all 24 raw bytes losslessly
    ansiModel.setViewMode(QStringLiteral("HEX"));
    QCOMPARE(ansiModel.rowCount(), 1);
    QVERIFY(ansiModel.data(ansiModel.index(0), SerialLogModel::DisplayTextRole).toString().startsWith(QStringLiteral("1B 5B 31 3B 33 32 6D")));
}

void TestWorkbench::testSshTransportAndSavedSessions()
{
    // 1. OpenSSH client discovery & argument / command-line construction
    const QString sshExe = SshPtyTelemetrySource::detectSshExecutable();
#ifdef Q_OS_WIN
    QVERIFY2(!sshExe.isEmpty(), "Expected Windows OpenSSH ssh.exe to be detected");
#endif

    QVariantMap sshParams;
    sshParams.insert(QStringLiteral("host"), QStringLiteral("192.168.1.50"));
    sshParams.insert(QStringLiteral("port"), 2222);
    sshParams.insert(QStringLiteral("username"), QStringLiteral("root"));
    sshParams.insert(QStringLiteral("keyPath"), QStringLiteral("C:/Users/demo/.ssh/id_ed25519"));
    sshParams.insert(QStringLiteral("extraArgs"), QStringLiteral("-J jump@10.0.0.1"));

    const QStringList args = SshPtyTelemetrySource::buildSshArguments(sshParams);
    QVERIFY(args.contains(QStringLiteral("-tt")));
    QCOMPARE(args.at(args.indexOf(QStringLiteral("-p")) + 1), QStringLiteral("2222"));
    QVERIFY(args.contains(QStringLiteral("StrictHostKeyChecking=accept-new")));
    QVERIFY(args.contains(QStringLiteral("-i")));
    QVERIFY(args.contains(QStringLiteral("-J")));
    QCOMPARE(args.last(), QStringLiteral("root@192.168.1.50"));

    const QString cmdLine = SshPtyTelemetrySource::buildWindowsCommandLine(
        QStringLiteral("C:\\Program Files\\OpenSSH\\ssh.exe"), args);
    QVERIFY(cmdLine.startsWith(QStringLiteral("\"C:\\Program Files\\OpenSSH\\ssh.exe\" ")));

    // 2. Windows DPAPI secret protection round-trip (no plaintext exposure)
#ifdef Q_OS_WIN
    const QString secret = QStringLiteral("EmbStation#SSH_2026!中文");
    const QString cipher = SshPtyTelemetrySource::protectSecretBase64(secret);
    QVERIFY(cipher.startsWith(QStringLiteral("dpapi:")));
    QVERIFY(!cipher.contains(QStringLiteral("EmbStation")));
    QCOMPARE(SshPtyTelemetrySource::unprotectSecretBase64(cipher), secret);
    QCOMPARE(SshPtyTelemetrySource::unprotectSecretBase64(QStringLiteral("plain:invalid")), QString());
#endif

    // 3. Real Windows ConPTY open & clean teardown smoke test
    SshPtyTelemetrySource sshSrc;
    QString err;
    QVERIFY(!sshSrc.open(QVariantMap{}, &err));
    QVERIFY(!err.isEmpty());
#ifdef Q_OS_WIN
    if (!sshExe.isEmpty()) {
        // Reserve & release a localhost port so ssh connects and fails quickly without touching external networks
        QTcpServer probe;
        QVERIFY(probe.listen(QHostAddress::LocalHost, 0));
        const int closedPort = static_cast<int>(probe.serverPort());
        probe.close();

        QVariantMap smoke;
        smoke.insert(QStringLiteral("host"), QStringLiteral("127.0.0.1"));
        smoke.insert(QStringLiteral("port"), closedPort);
        smoke.insert(QStringLiteral("username"), QStringLiteral("embtest"));
        smoke.insert(QStringLiteral("sshPath"), sshExe);

        QByteArray sshRx;
        QString sshErrMsg;
        QObject::connect(&sshSrc, &ITelemetrySource::bytesReceived, &sshSrc, [&](const QByteArray &b) {
            sshRx.append(b);
        });
        QObject::connect(&sshSrc, &ITelemetrySource::errorOccurred, &sshSrc, [&](const QString &m) {
            sshErrMsg = m;
        });

        QVERIFY2(sshSrc.open(smoke, &err), qPrintable(err));
        QVERIFY(sshSrc.isConnected());
        QCOMPARE(sshSrc.endpointSummary(), QStringLiteral("SSH · embtest@127.0.0.1:%1").arg(closedPort));

        // Wait for real ConPTY output from ssh.exe (e.g. "Connection refused") and clean exit
        QTRY_VERIFY_WITH_TIMEOUT(!sshSrc.isConnected(), 6000);
        const QString plainOut = ProtocolUtils::formatTerminalPlainText(sshRx);
        QVERIFY2(!sshRx.isEmpty(), "Expected real ConPTY bytes from ssh.exe");
        QVERIFY2(plainOut.contains(QStringLiteral("Connection refused"), Qt::CaseInsensitive)
                     || plainOut.contains(QStringLiteral("banner exchange"), Qt::CaseInsensitive)
                     || plainOut.contains(QStringLiteral("127.0.0.1")),
                 qPrintable(QStringLiteral("Unexpected ConPTY output: ") + plainOut));
        QTRY_VERIFY_WITH_TIMEOUT(!sshErrMsg.isEmpty(), 2000);
        sshSrc.close();
        QVERIFY(!sshSrc.isConnected());
    }
#endif

    // 3b. ConPTY CUP (ESC[row;colH) multi-line normalization preserves all lines cleanly
    {
        int row = 1;
        const QByteArray rawConPty =
            "\x1b[2J\x1b[1;1HWelcome to Linux\x1b[2;1HLast login: Mon\x1b[3;1Hroot@board:~# ";
        const QByteArray norm = SshPtyTelemetrySource::normalizeConPtyChunk(rawConPty, &row);
        const QList<QByteArray> lines = norm.split('\n');
        QCOMPARE(lines.size(), 3);
        QCOMPARE(ProtocolUtils::formatTerminalPlainText(lines.at(0)), QStringLiteral("Welcome to Linux"));
        QCOMPARE(ProtocolUtils::formatTerminalPlainText(lines.at(1)), QStringLiteral("Last login: Mon"));
        QCOMPARE(ProtocolUtils::formatTerminalPlainText(lines.at(2)), QStringLiteral("root@board:~# "));
    }

    // 3c. Live in-place terminal line updates (direct console typing + backspace)
    {
        SerialLogModel liveModel;
        liveModel.setViewMode(QStringLiteral("ASCII"));
        liveModel.appendEntry(SerialLogEntry{ QStringLiteral("10:00:00.000"), QStringLiteral("RX"),
                                              QByteArray("root@board:~# "), {}, true });
        QCOMPARE(liveModel.rowCount(), 1);
        QVERIFY(liveModel.updateLastRawEntry(QStringLiteral("RX"), QByteArray("root@board:~# ls\b \ba")));
        QCOMPARE(liveModel.rowCount(), 1);
        QCOMPARE(liveModel.data(liveModel.index(0), SerialLogModel::DisplayTextRole).toString(),
                 QStringLiteral("root@board:~# la"));
    }

    // 3d. SFTP client discovery, quoting, argument construction & ls -la parser
    {
#ifdef Q_OS_WIN
        QVERIFY2(!SftpClient::detectSftpExecutable().isEmpty(), "Expected Windows OpenSSH sftp.exe");
#endif
        const QStringList sftpArgs = SftpClient::buildSftpArguments(sshParams);
        QCOMPARE(sftpArgs.at(sftpArgs.indexOf(QStringLiteral("-P")) + 1), QStringLiteral("2222"));
        QCOMPARE(sftpArgs.last(), QStringLiteral("root@192.168.1.50"));
        QCOMPARE(SftpClient::quoteSftpPath(QStringLiteral("C:\\Users\\my dir\\app.bin"), true),
                 QStringLiteral("\"C:/Users/my dir/app.bin\""));

        const QString sampleLs = QStringLiteral(
            "sftp> ls -la\n"
            "drwxr-xr-x    4 root     root         4096 Dec 21 10:00 .\n"
            "drwxr-xr-x   18 root     root         4096 Dec 21 09:00 ..\n"
            "-rw-r--r--    1 root     root        12345 Jan  5  2025 my config.yaml\n"
            "drwxr-xr-x    2 root     root         4096 Dec 21 10:01 logs\n"
            "lrwxrwxrwx    1 root     root           12 Dec 21 10:02 latest -> app.bin\n"
            "drwxr-xr-x    2 root     root         4096 Dec 21 09:50 bin\n");
        const QVariantList entries = SftpClient::parseLsOutput(sampleLs);
        QCOMPARE(entries.size(), 4);
        // Directories sorted first alphabetically: bin, logs
        QCOMPARE(entries.at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("bin"));
        QCOMPARE(entries.at(0).toMap().value(QStringLiteral("isDir")).toBool(), true);
        QCOMPARE(entries.at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("logs"));
        // Symlink preserves target
        QCOMPARE(entries.at(2).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("latest"));
        QCOMPARE(entries.at(2).toMap().value(QStringLiteral("isSymlink")).toBool(), true);
        QCOMPARE(entries.at(2).toMap().value(QStringLiteral("linkTarget")).toString(), QStringLiteral("app.bin"));
        // Filename with space preserved
        QCOMPARE(entries.at(3).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("my config.yaml"));
        QCOMPARE(entries.at(3).toMap().value(QStringLiteral("size")).toLongLong(), 12345LL);
    }

    // 4. Unified Saved / Recent Sessions store across Serial, J-Link RTT & SSH
    const QString testGroup = QStringLiteral("UnitTestTerminalSessions");
    TerminalSessionStore store(testGroup);
    store.clear();

    const QString serialId = store.upsertSession(QVariantMap{
        { QStringLiteral("type"), QStringLiteral("Serial") },
        { QStringLiteral("config"), QVariantMap{
            { QStringLiteral("portName"), QStringLiteral("COM7") },
            { QStringLiteral("description"), QStringLiteral("USB-SERIAL CH340 (wch.cn)") },
            { QStringLiteral("baudRate"), 921600 },
            { QStringLiteral("dataBits"), 8 },
            { QStringLiteral("stopBits"), 1 },
            { QStringLiteral("parity"), 0 },
            { QStringLiteral("flowControl"), 0 }
        } }
    });
    QCOMPARE(serialId, QStringLiteral("serial:COM7"));
    QCOMPARE(store.sessions().first().toMap().value(QStringLiteral("subtitle")).toString(),
             QStringLiteral("921600 bps · 8N1 · USB-SERIAL CH340 (wch.cn)"));

    // Re-upserting an offline Serial port with empty description must preserve its saved description
    store.upsertSession(QVariantMap{
        { QStringLiteral("type"), QStringLiteral("Serial") },
        { QStringLiteral("config"), QVariantMap{
            { QStringLiteral("portName"), QStringLiteral("COM7") },
            { QStringLiteral("description"), QString() },
            { QStringLiteral("baudRate"), 115200 },
            { QStringLiteral("dataBits"), 8 },
            { QStringLiteral("stopBits"), 1 },
            { QStringLiteral("parity"), 0 },
            { QStringLiteral("flowControl"), 0 }
        } }
    });
    QCOMPARE(store.sessions().first().toMap().value(QStringLiteral("subtitle")).toString(),
             QStringLiteral("115200 bps · 8N1 · USB-SERIAL CH340 (wch.cn)"));
    QCOMPARE(TerminalSessionStore::makeSubtitle(
                 QStringLiteral("Serial"),
                 QVariantMap{ { QStringLiteral("baudRate"), 115200 }, { QStringLiteral("dataBits"), 8 },
                              { QStringLiteral("stopBits"), 1 }, { QStringLiteral("parity"), 0 } },
                 false),
             QStringLiteral("115200 bps · 8N1"));

    const QString rttId = store.upsertSession(QVariantMap{
        { QStringLiteral("type"), QStringLiteral("J-Link RTT") },
        { QStringLiteral("config"), QVariantMap{
            { QStringLiteral("device"), QStringLiteral("HPM6264xEPx") },
            { QStringLiteral("iface"), QStringLiteral("JTAG") },
            { QStringLiteral("speedKhz"), 4000 },
            { QStringLiteral("upChannel"), 0 },
            { QStringLiteral("downChannel"), 0 },
            { QStringLiteral("rttAddress"), QStringLiteral("0x9fec0") }
        } }
    });
    QCOMPARE(rttId, QStringLiteral("rtt:HPM6264XEPX:JTAG:4000:U0D0:0X9FEC0"));

    // Same MCU with a different RTT address or channel must be preserved as a separate history entry
    const QString rttIdAlt = store.upsertSession(QVariantMap{
        { QStringLiteral("type"), QStringLiteral("J-Link RTT") },
        { QStringLiteral("config"), QVariantMap{
            { QStringLiteral("device"), QStringLiteral("HPM6264xEPx") },
            { QStringLiteral("iface"), QStringLiteral("JTAG") },
            { QStringLiteral("speedKhz"), 4000 },
            { QStringLiteral("upChannel"), 1 },
            { QStringLiteral("downChannel"), 0 },
            { QStringLiteral("rttAddress"), QStringLiteral("0x00081200") }
        } }
    });
    QCOMPARE(rttIdAlt, QStringLiteral("rtt:HPM6264XEPX:JTAG:4000:U1D0:0X00081200"));
    QVERIFY(rttIdAlt != rttId);
    QVERIFY(store.remove(rttIdAlt));

    const QString sshId = store.upsertSession(QVariantMap{
        { QStringLiteral("type"), QStringLiteral("SSH") },
        { QStringLiteral("alias"), QStringLiteral("Lab Linux Board") },
        { QStringLiteral("config"), QVariantMap{
            { QStringLiteral("host"), QStringLiteral("192.168.1.50") },
            { QStringLiteral("port"), 22 },
            { QStringLiteral("username"), QStringLiteral("root") },
            { QStringLiteral("rememberPassword"), true }
        } }
    }, QStringLiteral("S3cr3t!P@ss"), true);
    QCOMPARE(sshId, QStringLiteral("ssh:root@192.168.1.50:22"));
    QCOMPARE(store.count(), 3);

    // Pin Serial -> moves to top ahead of newer SSH / RTT entries
    QVERIFY(store.togglePin(serialId));
    const QVariantList list1 = store.sessions();
    QCOMPARE(list1.size(), 3);
    QCOMPARE(list1.first().toMap().value(QStringLiteral("id")).toString(), serialId);
    QCOMPARE(list1.first().toMap().value(QStringLiteral("pinned")).toBool(), true);

    // Verify persistence across reload & DPAPI password reveal without leaking plaintext in config
    TerminalSessionStore reloaded(testGroup);
    reloaded.load();
    QCOMPARE(reloaded.count(), 3);
#ifdef Q_OS_WIN
    QCOMPARE(reloaded.revealPassword(sshId), QStringLiteral("S3cr3t!P@ss"));
#endif
    for (const QVariant &v : reloaded.sessions()) {
        const QVariantMap m = v.toMap();
        if (m.value(QStringLiteral("id")).toString() == sshId) {
            QCOMPARE(m.value(QStringLiteral("name")).toString(), QStringLiteral("Lab Linux Board"));
            QVERIFY(!m.value(QStringLiteral("config")).toMap().contains(QStringLiteral("password")));
            QVERIFY(!m.value(QStringLiteral("config")).toMap().contains(QStringLiteral("protectedPassword")));
#ifdef Q_OS_WIN
            QCOMPARE(m.value(QStringLiteral("hasSavedPassword")).toBool(), true);
#endif
        }
    }

    // Rename & update note metadata + forget password on re-upsert
    QVERIFY(reloaded.updateMeta(rttId, QStringLiteral("HPM Motor Board"), QStringLiteral("Lab Bench A")));
    TerminalSessionStore reloaded2(testGroup);
    reloaded2.load();
    bool sawMeta = false;
    for (const QVariant &v : reloaded2.sessions()) {
        const QVariantMap m = v.toMap();
        if (m.value(QStringLiteral("id")).toString() == rttId) {
            QCOMPARE(m.value(QStringLiteral("name")).toString(), QStringLiteral("HPM Motor Board"));
            QCOMPARE(m.value(QStringLiteral("note")).toString(), QStringLiteral("Lab Bench A"));
            sawMeta = true;
        }
    }
    QVERIFY(sawMeta);

    reloaded.upsertSession(QVariantMap{
        { QStringLiteral("type"), QStringLiteral("SSH") },
        { QStringLiteral("config"), QVariantMap{
            { QStringLiteral("host"), QStringLiteral("192.168.1.50") },
            { QStringLiteral("port"), 22 },
            { QStringLiteral("username"), QStringLiteral("root") },
            { QStringLiteral("rememberPassword"), false }
        } }
    }, QString(), true);
    QCOMPARE(reloaded.revealPassword(sshId), QString());

    QVERIFY(reloaded.remove(rttId));
    QCOMPARE(reloaded.count(), 2);
    reloaded.clear();
}

void TestWorkbench::testWinRtBlePairingHelpers()
{
    quint64 mac = 0;
    QVERIFY(WinRtBlePairingManager::parseBleMac(QStringLiteral("6B:AF:FC:F1:9D:B7"), &mac));
    QCOMPARE(mac, quint64(0x6BAFFCF19DB7ULL));

    QVERIFY(WinRtBlePairingManager::parseBleMac(QStringLiteral("aa-bb-cc-dd-ee-ff"), &mac));
    QCOMPARE(mac, quint64(0xAABBCCDDEEFFULL));

    QVERIFY(!WinRtBlePairingManager::parseBleMac(QStringLiteral("6B:AF:FC:F1:9D"), &mac));
    QVERIFY(!WinRtBlePairingManager::parseBleMac(QStringLiteral("ZZ:AF:FC:F1:9D:B7"), &mac));

    QCOMPARE(WinRtBlePairingManager::extractMacFromWinRtDeviceId(
                 QStringLiteral("BluetoothLE#BluetoothLE00:1a:7d:da:71:13-6b:af:fc:f1:9d:b7")),
             QStringLiteral("6B:AF:FC:F1:9D:B7"));
    QCOMPARE(WinRtBlePairingManager::extractMacFromWinRtDeviceId(QStringLiteral("not-a-ble-id")),
             QString());

    QCOMPARE(WinRtBlePairingManager::normalizeProtectionLevelName(QStringLiteral("mitm")),
             QStringLiteral("EncryptionAndAuthentication"));
    QCOMPARE(WinRtBlePairingManager::normalizeProtectionLevelName(QStringLiteral("Encryption")),
             QStringLiteral("Encryption"));
    QCOMPARE(WinRtBlePairingManager::normalizeProtectionLevelName(QStringLiteral("Default")),
             QStringLiteral("Default"));

    WinRtBlePairingManager mgr;
#if defined(Q_OS_WIN) && defined(_MSC_VER)
    QVERIFY(mgr.isSupported());
#endif
}

void TestWorkbench::testWinRtBleLinkManagerHelpers()
{
    QCOMPARE(WinRtBleLinkManager::normalizePresetName(QStringLiteral("throughput")), QStringLiteral("Throughput"));
    QCOMPARE(WinRtBleLinkManager::normalizePresetName(QStringLiteral("ThroughputOptimized")), QStringLiteral("Throughput"));
    QCOMPARE(WinRtBleLinkManager::normalizePresetName(QStringLiteral("balanced")), QStringLiteral("Balanced"));
    QCOMPARE(WinRtBleLinkManager::normalizePresetName(QStringLiteral("lowpower")), QStringLiteral("Power"));
    QCOMPARE(WinRtBleLinkManager::normalizePresetName(QStringLiteral("auto")), QStringLiteral("Default"));

    QCOMPARE(WinRtBleLinkManager::rawIntervalToMs(6), 7.5);
    QCOMPARE(WinRtBleLinkManager::rawIntervalToMs(24), 30.0);
    QCOMPARE(WinRtBleLinkManager::rawTimeoutToMs(500), 5000);

    QCOMPARE(WinRtBleLinkManager::formatPhyLabel(false, true, false), QStringLiteral("2M"));
    QCOMPARE(WinRtBleLinkManager::formatPhyLabel(true, false, false), QStringLiteral("1M"));
    QCOMPARE(WinRtBleLinkManager::formatPhyLabel(false, false, true), QStringLiteral("Coded"));
    QCOMPARE(WinRtBleLinkManager::formatCompactPhy(QStringLiteral("2M"), QStringLiteral("2M")), QStringLiteral("2M"));
    QCOMPARE(WinRtBleLinkManager::formatCompactPhy(QStringLiteral("2M"), QStringLiteral("1M")), QStringLiteral("2M/1M"));
    QCOMPARE(WinRtBleLinkManager::formatCompactPhy(QStringLiteral("Unknown"), QStringLiteral("Unknown")), QString());

    WinRtBleLinkManager linkMgr;
#if defined(Q_OS_WIN) && defined(_MSC_VER)
    QVERIFY(linkMgr.isSupported());
    const QVariantMap profiles = linkMgr.presetProfiles();
    QVERIFY(profiles.contains(QStringLiteral("Throughput")));
    QVERIFY(profiles.contains(QStringLiteral("Balanced")));
    QVERIFY(profiles.contains(QStringLiteral("Power")));
    QVERIFY(profiles.value(QStringLiteral("Throughput")).toMap().value(QStringLiteral("minIntervalMs")).toDouble() >= 7.5);
#endif
}

void TestWorkbench::testPluginBleClientV2Helpers()
{
    bool ok = false;
    const QBluetoothUuid u16 = PluginBleClient::parseFlexibleUuid(QStringLiteral("FFE0"), &ok);
    QVERIFY(ok);
    QCOMPARE(u16, QBluetoothUuid(quint16(0xFFE0)));

    const QBluetoothUuid u16Pref = PluginBleClient::parseFlexibleUuid(QStringLiteral("0xFFE9"), &ok);
    QVERIFY(ok);
    QCOMPARE(u16Pref, QBluetoothUuid(quint16(0xFFE9)));

    const QBluetoothUuid u128 = PluginBleClient::parseFlexibleUuid(
        QStringLiteral("0000FFE4-0000-1000-8000-00805F9B34FB"), &ok);
    QVERIFY(ok);
    QCOMPARE(u128, QBluetoothUuid(quint16(0xFFE4)));

    QCOMPARE(PluginBleClient::chunkSizeForMtu(23), 20);
    QCOMPARE(PluginBleClient::chunkSizeForMtu(247), 244);
    QCOMPARE(PluginBleClient::chunkSizeForMtu(517), 244);

    PluginBleClient bleClient([]() {
        return QVariantMap{
            { QStringLiteral("address"), QStringLiteral("AA:BB:CC:DD:EE:FF") },
            { QStringLiteral("name"), QStringLiteral("ChargingDock_01") },
            { QStringLiteral("state"), QStringLiteral("Ready") }
        };
    });
    char buf[1024] = {};
    const int32_t n = bleClient.vtable()->get_state_json(&bleClient, buf, sizeof(buf));
    QVERIFY(n > 0);
    const QJsonObject st = QJsonDocument::fromJson(QByteArray(buf, n)).object();
    QCOMPARE(st.value(QStringLiteral("state")).toString(), QStringLiteral("Disconnected"));
    QCOMPARE(st.value(QStringLiteral("workbenchBleAddress")).toString(), QStringLiteral("AA:BB:CC:DD:EE:FF"));
    QCOMPARE(st.value(QStringLiteral("workbenchBleName")).toString(), QStringLiteral("ChargingDock_01"));

    // Verify v3 Serial, J-Link RTT, and SSH/SFTP host clients vtable & state snapshots
    PluginSerialClient serialClient;
    QVERIFY(serialClient.vtable()->list_ports_json != nullptr);
    char sbuf[1024] = {};
    const int32_t sn = serialClient.vtable()->get_state_json(&serialClient, sbuf, sizeof(sbuf));
    QVERIFY(sn > 0);
    QCOMPARE(QJsonDocument::fromJson(QByteArray(sbuf, sn)).object().value(QStringLiteral("state")).toString(),
             QStringLiteral("Closed"));

    PluginJLinkClient jlinkClient;
    QVERIFY(jlinkClient.vtable()->open_rtt != nullptr);
    char jbuf[1024] = {};
    const int32_t jn = jlinkClient.vtable()->get_state_json(&jlinkClient, jbuf, sizeof(jbuf));
    QVERIFY(jn > 0);
    QCOMPARE(QJsonDocument::fromJson(QByteArray(jbuf, jn)).object().value(QStringLiteral("connected")).toBool(), false);

    PluginSshClient sshClient;
    QVERIFY(sshClient.vtable()->connect_ssh != nullptr && sshClient.vtable()->connect_sftp != nullptr);
    char sshBuf[1024] = {};
    const int32_t shn = sshClient.vtable()->get_state_json(&sshClient, sshBuf, sizeof(sshBuf));
    QVERIFY(shn > 0);
    QCOMPARE(QJsonDocument::fromJson(QByteArray(sshBuf, shn)).object().value(QStringLiteral("sshState")).toString(),
             QStringLiteral("Disconnected"));
}

void TestWorkbench::testFirmwareDiffEditSyncAndSerialize()
{
    QByteArray rawA(48, '\x11');
    QByteArray rawB = rawA;
    // Block 1: rows 0..1 (0x08000000..0x0800001F) modified
    rawB[2] = '\xAA';
    rawB[18] = '\xBB';
    // Row 2 (0x08000020..0x0800002F) identical initially

    FirmwareImage imgA;
    FirmwareImage imgB;
    QVERIFY(imgA.loadFromBytes(rawA, FirmwareImage::Format::Bin, 0x08000000u).ok);
    QVERIFY(imgB.loadFromBytes(rawB, FirmwareImage::Format::Bin, 0x08000000u).ok);

    FirmwareDiffModel model;
    FirmwareDiffStats st = model.computeDiff(imgA, imgB);
    QCOMPARE(st.diffBlocks, 1);
    QCOMPARE(st.modifiedBytes, quint64(2));

    // Verify contiguous diff-block bounds cover both row 0 and row 1
    quint32 blkStart = 0;
    quint32 blkEnd = 0;
    QVERIFY(model.diffBlockBoundsForRow(0, &blkStart, &blkEnd));
    QCOMPARE(blkStart, quint32(0x08000000u));
    QCOMPARE(blkEnd, quint32(0x0800001Fu));

    // Sync diff block A -> B makes both images identical
    imgB.copyRangeFrom(imgA, blkStart, blkEnd);
    st = model.computeDiff(imgA, imgB);
    QCOMPARE(st.diffRows, 0);
    QCOMPARE(st.modifiedBytes, quint64(0));

    // Parse flexible hex patch string & apply multi-byte patch to File B
    QByteArray patchBytes;
    QString err;
    QVERIFY2(FirmwareImage::parseHexByteString(QStringLiteral("0xDE, AD BE EF"), &patchBytes, &err), qPrintable(err));
    QCOMPARE(patchBytes, QByteArray::fromHex("DEADBEEF"));
    imgB.setBytes(0x08000020u, patchBytes);
    quint8 b0 = 0, b3 = 0;
    QVERIFY(imgB.byteAt(0x08000020u, &b0) && b0 == 0xDE);
    QVERIFY(imgB.byteAt(0x08000023u, &b3) && b3 == 0xEF);
    st = model.computeDiff(imgA, imgB);
    QCOMPARE(st.modifiedBytes, quint64(4));

    // Round-trip serialization: BIN, Intel HEX, Motorola S19
    QByteArray outBin, outHex, outS19;
    QVERIFY2(imgB.serialize(FirmwareImage::Format::Bin, &outBin, &err, 0x08000000u), qPrintable(err));
    QCOMPARE(outBin.size(), 48);
    QCOMPARE(static_cast<quint8>(outBin[0x20]), quint8(0xDE));
    QCOMPARE(static_cast<quint8>(outBin[0x23]), quint8(0xEF));

    QVERIFY2(imgB.serialize(FirmwareImage::Format::IntelHex, &outHex, &err), qPrintable(err));
    FirmwareImage reloadedHex;
    const auto hexRes = reloadedHex.loadFromBytes(outHex, FirmwareImage::Format::Auto, 0);
    QVERIFY2(hexRes.ok, qPrintable(hexRes.error));
    QCOMPARE(reloadedHex.detectedFormat(), FirmwareImage::Format::IntelHex);
    QCOMPARE(reloadedHex.crc32(), imgB.crc32());
    QCOMPARE(reloadedHex.minAddress(), quint32(0x08000000u));
    QCOMPARE(reloadedHex.maxAddress(), quint32(0x0800002Fu));

    QVERIFY2(imgB.serialize(FirmwareImage::Format::MotorolaSrec, &outS19, &err), qPrintable(err));
    FirmwareImage reloadedS19;
    const auto s19Res = reloadedS19.loadFromBytes(outS19, FirmwareImage::Format::Auto, 0);
    QVERIFY2(s19Res.ok, qPrintable(s19Res.error));
    QCOMPARE(reloadedS19.detectedFormat(), FirmwareImage::Format::MotorolaSrec);
    QCOMPARE(reloadedS19.crc32(), imgB.crc32());
    QCOMPARE(reloadedS19.minAddress(), quint32(0x08000000u));
    QCOMPARE(reloadedS19.maxAddress(), quint32(0x0800002Fu));
}

void TestWorkbench::testI18nJsonLanguagePackAndLiveSwitch()
{
    // 1. Verify JsonTranslator loads real zh_CN.json pack cleanly and overrides isEmpty()
    const QString zhPath = QDir(QStringLiteral(QT_TESTCASE_BUILDDIR)).filePath(QStringLiteral("../EmbStation/resources/i18n/zh_CN.json"));
    JsonTranslator tr;
    QString err;
    QVERIFY2(tr.loadFromFile(zhPath, false, &err), qPrintable(err));
    QVERIFY(!tr.isEmpty());
    QVERIFY(tr.entryCount() >= 300);
    QCOMPARE(tr.translate("main", "Preferences"), QStringLiteral("偏好设置"));
    QCOMPARE(tr.translate("ToolRegistry", "Firmware Diff"), QStringLiteral("固件比对"));
    QCOMPARE(tr.translate("main", "__nonexistent_key__"), QString());

    // 2. Verify external merge + context-specific override precedence
    const QByteArray overrideJson = R"({
        "strings": { "Preferences": "自定义设置" },
        "contextStrings": { "SpecialCtx": { "Preferences": "上下文专属设置" } }
    })";
    QVERIFY2(tr.loadFromJsonBytes(overrideJson, true, &err), qPrintable(err));
    QCOMPARE(tr.translate("main", "Preferences"), QStringLiteral("自定义设置"));
    QCOMPARE(tr.translate("SpecialCtx", "Preferences"), QStringLiteral("上下文专属设置"));

    // 3. Verify ToolRegistry live retranslation when QTranslator is installed & removed
    JsonTranslator zhLive;
    QVERIFY2(zhLive.loadFromFile(zhPath, false, &err), qPrintable(err));

    ToolRegistry reg;
    reg.registerTool({ QStringLiteral("firmware-diff"), QStringLiteral("Firmware Diff"),
                       QStringLiteral("MCU BIN / HEX / S19 Comparator"), QStringLiteral("Utilities"),
                       QStringLiteral("BIN"), QStringLiteral("qrc:/fw.qml"),
                       QStringLiteral("Drop files"), false });

    QCOMPARE(reg.data(reg.index(0), ToolRegistry::NameRole).toString(), QStringLiteral("Firmware Diff"));
    QCOMPARE(reg.data(reg.index(0), ToolRegistry::CategoryRole).toString(), QStringLiteral("Utilities"));

    QVERIFY(QCoreApplication::installTranslator(&zhLive));
    reg.retranslate();
    QCOMPARE(reg.data(reg.index(0), ToolRegistry::NameRole).toString(), QStringLiteral("固件比对"));
    QCOMPARE(reg.data(reg.index(0), ToolRegistry::CategoryRole).toString(), QStringLiteral("实用工具"));
    QCOMPARE(reg.data(reg.index(0), ToolRegistry::StatusTextRole).toString(), QStringLiteral("拖入文件"));
    QCOMPARE(reg.toolInfo(QStringLiteral("firmware-diff")).value(QStringLiteral("name")).toString(),
             QStringLiteral("固件比对"));

    QCoreApplication::removeTranslator(&zhLive);
    reg.retranslate();
    QCOMPARE(reg.data(reg.index(0), ToolRegistry::NameRole).toString(), QStringLiteral("Firmware Diff"));
}

void TestWorkbench::testSshConPtyBoundaryAndFloodPerformance()
{
    // 1. ConPTY normalization across chunk boundaries (split CSI, leading row jump, blank lines, CNL)
    {
        int row = 1;
        QByteArray pendingEsc;
        bool hasContent = false;

        // Chunk 1 ends mid-CSI ("\x1b[2;") right after Line 1 text (no trailing \n)
        const QByteArray c1 = SshPtyTelemetrySource::normalizeConPtyChunk(
            QByteArray("Line1\x1b[2;"), &row, &pendingEsc, &hasContent);
        QCOMPARE(c1, QByteArray("Line1"));
        QCOMPARE(pendingEsc, QByteArray("\x1b[2;"));
        QVERIFY(hasContent);

        // Chunk 2 completes CSI ("1H") -> must emit '\n' even though output started empty!
        const QByteArray c2 = SshPtyTelemetrySource::normalizeConPtyChunk(
            QByteArray("1HLine2"), &row, &pendingEsc, &hasContent);
        QCOMPARE(c2, QByteArray("\nLine2"));
        QVERIFY(pendingEsc.isEmpty());
        QCOMPARE(row, 2);

        // Chunk 3 jumps directly from row 2 to row 4 -> preserves the blank line between Line2 and Line4
        const QByteArray c3 = SshPtyTelemetrySource::normalizeConPtyChunk(
            QByteArray("\x1b[4;1HLine4\x1b[2ELine6"), &row, &pendingEsc, &hasContent);
        QCOMPARE(c3, QByteArray("\n\nLine4\n\nLine6"));
        QCOMPARE(row, 6);
    }

    // 2. SerialLogModel preserves genuine blank lines while keeping ANSI control-only lines hidden
    {
        SerialLogModel m;
        m.setViewMode(QStringLiteral("ASCII"));
        QVector<SerialLogEntry> fileLines;
        fileLines.push_back(SerialLogEntry{ QStringLiteral("00:00:01.000"), QStringLiteral("RX"), QByteArray("int a = 1;"), {}, true });
        fileLines.push_back(SerialLogEntry{ QStringLiteral("00:00:01.000"), QStringLiteral("RX"), QByteArray(), {}, true }); // real blank line
        fileLines.push_back(SerialLogEntry{ QStringLiteral("00:00:01.000"), QStringLiteral("RX"), QByteArray("\x1b[?25h"), {}, true }); // control-only -> hidden
        fileLines.push_back(SerialLogEntry{ QStringLiteral("00:00:01.000"), QStringLiteral("RX"), QByteArray("int b = 2;"), {}, true });
        m.appendEntries(fileLines);

        QCOMPARE(m.count(), 3);
        QCOMPARE(m.data(m.index(0), SerialLogModel::DisplayTextRole).toString(), QStringLiteral("int a = 1;"));
        QCOMPARE(m.data(m.index(1), SerialLogModel::DisplayTextRole).toString(), QString());
        QCOMPARE(m.data(m.index(2), SerialLogModel::DisplayTextRole).toString(), QStringLiteral("int b = 2;"));
    }

    // 3. 50,000-line high-throughput flood stress test: ZERO model resets, pure O(batch) incremental eviction
    {
        SerialLogModel m;
        m.setViewMode(QStringLiteral("ASCII"));
        m.setMaxEntries(2000);
        m.setSearchKeyword(QStringLiteral("MATCH"));

        QSignalSpy resetSpy(&m, &QAbstractItemModel::modelReset);
        QSignalSpy removedSpy(&m, &QAbstractItemModel::rowsRemoved);

        QElapsedTimer timer;
        timer.start();

        constexpr int kBatches = 100;
        constexpr int kBatchSize = 500;
        for (int b = 0; b < kBatches; ++b) {
            QVector<SerialLogEntry> batch;
            batch.reserve(kBatchSize);
            for (int i = 0; i < kBatchSize; ++i) {
                const int seq = b * kBatchSize + i;
                const QByteArray payload = (seq % 100 == 0)
                    ? QByteArray("\x1b[32m[LOG] MATCH seq=") + QByteArray::number(seq) + QByteArray("\x1b[0m")
                    : QByteArray("regular output line #") + QByteArray::number(seq);
                batch.push_back(SerialLogEntry{ QStringLiteral("00:00:00.000"), QStringLiteral("RX"), payload, {}, true });
            }
            m.appendEntries(batch);
        }

        const qint64 elapsedMs = timer.elapsed();
        QCOMPARE(resetSpy.count(), 0); // Must NEVER trigger beginResetModel() on incremental overflow!
        QVERIFY(removedSpy.count() > 0);
        QCOMPARE(m.count(), 2000);
        QCOMPARE(m.droppedCount(), 48000);
        QCOMPARE(m.data(m.index(0), SerialLogModel::DisplayTextRole).toString(),
                 QStringLiteral("[LOG] MATCH seq=48000"));
        QCOMPARE(m.data(m.index(1999), SerialLogModel::DisplayTextRole).toString(),
                 QStringLiteral("regular output line #49999"));
        // 2000 rows from 48000..49999 -> 20 multiples of 100
        QCOMPARE(m.searchHitCount(), 20);
        QCOMPARE(m.currentHitRow(), 0);
        QVERIFY2(elapsedMs < 1500, qPrintable(QStringLiteral("50k flood took too long: %1 ms").arg(elapsedMs)));
    }
}

QTEST_MAIN(TestWorkbench)
#include "tst_workbench.moc"
