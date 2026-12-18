#include <QTemporaryFile>
#include <QtTest>

#include "app/ToolRegistry.h"
#include "core/ExportService.h"
#include "core/ProtocolUtils.h"
#include "tools/ble/GattUuidRegistry.h"
#include "tools/scope/ScopeDataStore.h"
#include "tools/scope/TelemetryProtocol.h"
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
    void testCryptoAesSm4CmacHash();
    void testCryptoFileByteRange();
    void testTelemetryProtocolsAndScopeStore();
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
    // 1. Named CSV / Key:Val protocol
    TelemetryProtocolParser pCsv(TelemetryProtocolParser::Protocol::AutoTextCsv);
    const auto sCsv = pCsv.feed("Id:1.25,Iq:3.50,Speed:1500\n", 1.0);
    QCOMPARE(sCsv.size(), 1);
    QCOMPARE(sCsv.first().values.size(), 3);
    QCOMPARE(sCsv.first().channelNames, QStringList({ "Id", "Iq", "Speed" }));
    QVERIFY(qFuzzyCompare(sCsv.first().values[2], 1500.0));

    // 2. JustFloat split across two chunks
    TelemetryProtocolParser pJf(TelemetryProtocolParser::Protocol::JustFloat);
    const QByteArray jf = TelemetryProtocolParser::encodeJustFloat({ 1.5f, -2.25f });
    QVERIFY(pJf.feed(jf.left(5), 2.0).isEmpty());
    const auto sJf = pJf.feed(jf.mid(5), 2.01);
    QCOMPARE(sJf.size(), 1);
    QCOMPARE(sJf.first().values.size(), 2);
    QVERIFY(qFuzzyCompare(sJf.first().values[0], 1.5));
    QVERIFY(qFuzzyCompare(sJf.first().values[1], -2.25));

    // 3. EmbFrame (AA 55 + CRC16) with leading noise + corrupted frame
    TelemetryProtocolParser pEmb(TelemetryProtocolParser::Protocol::EmbFrame);
    QByteArray good = TelemetryProtocolParser::encodeEmbFrameFloat32({ 12.5f, 24.0f });
    QByteArray bad = good;
    bad[bad.size() - 1] = static_cast<char>(bad.back() ^ 0xFF);
    const auto sEmb = pEmb.feed(QByteArray::fromHex("DEADBEEF") + good + bad, 3.0);
    QCOMPARE(sEmb.size(), 1);
    QCOMPARE(sEmb.first().values.size(), 2);
    QVERIFY(qFuzzyCompare(sEmb.first().values[0], 12.5));
    QVERIFY(qFuzzyCompare(sEmb.first().values[1], 24.0));
    QVERIFY(pEmb.crcErrors() >= 1);

    // 4. ScopeDataStore drag-to-group, X zoom, and JSON profile round-trip
    ScopeDataStore store;
    store.appendSamples(sCsv);
    QCOMPARE(store.channels().size(), 3);
    QCOMPARE(store.channels()[0].name, QStringLiteral("Id"));

    const int gSpeed = store.addGroup(QStringLiteral("Speed (RPM)"));
    store.moveChannelToGroup(2, gSpeed);
    QCOMPARE(store.channels()[2].groupId, gSpeed);

    store.zoomXAt(1.0, 0.5);
    QVERIFY(qFuzzyCompare(store.xWindowSec(), 5.0));

    QVariantMap meta;
    meta.insert(QStringLiteral("sourceType"), QStringLiteral("J-Link RTT / TCP"));
    meta.insert(QStringLiteral("tcpPort"), 19021);
    const QJsonObject profile = store.toProfileJson(meta);

    ScopeDataStore restored;
    QVariantMap restoredMeta;
    QString err;
    QVERIFY2(restored.loadProfileJson(profile, &restoredMeta, &err), qPrintable(err));
    QCOMPARE(restored.groups().size(), 2);
    QCOMPARE(restored.channels().size(), 3);
    QCOMPARE(restored.channels()[2].groupId, gSpeed);
    QCOMPARE(restoredMeta.value(QStringLiteral("tcpPort")).toInt(), 19021);
}

QTEST_MAIN(TestWorkbench)
#include "tst_workbench.moc"
