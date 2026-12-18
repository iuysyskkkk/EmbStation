#include "FirmwareImage.h"

#include "core/ProtocolUtils.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <algorithm>
#include <map>

namespace {
int hexNibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

bool parseHexByte(const char *p, quint8 *out)
{
    const int hi = hexNibble(p[0]);
    const int lo = hexNibble(p[1]);
    if (hi < 0 || lo < 0)
        return false;
    *out = static_cast<quint8>((hi << 4) | lo);
    return true;
}

bool parseHexBytes(const char *p, int byteCount, QByteArray &out)
{
    out.resize(byteCount);
    for (int i = 0; i < byteCount; ++i) {
        quint8 b = 0;
        if (!parseHexByte(p + i * 2, &b))
            return false;
        out[i] = static_cast<char>(b);
    }
    return true;
}

quint32 crc32Update(quint32 crc, const QByteArray &data)
{
    for (unsigned char b : data) {
        crc ^= static_cast<quint32>(b);
        for (int bit = 0; bit < 8; ++bit) {
            if (crc & 1u)
                crc = (crc >> 1) ^ 0xEDB88320u;
            else
                crc >>= 1;
        }
    }
    return crc;
}
} // namespace

void FirmwareImage::clear()
{
    m_segments.clear();
    m_minAddress = 0;
    m_maxAddress = 0;
    m_totalBytes = 0;
    m_crc32 = 0;
    m_sha256Hex.clear();
    m_formatName.clear();
    m_detectedFormat = Format::Bin;
    m_filePath.clear();
    m_fileSize = 0;
}

bool FirmwareImage::parseHexAddress(const QString &text, quint32 *outAddress)
{
    QString s = text.trimmed();
    if (s.isEmpty()) {
        if (outAddress) *outAddress = 0;
        return true;
    }
    if (s.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive))
        s = s.mid(2);
    s.remove(QLatin1Char('_'));
    s.remove(QLatin1Char(' '));
    if (s.isEmpty() || s.size() > 8)
        return false;
    bool ok = false;
    const quint32 val = s.toUInt(&ok, 16);
    if (ok && outAddress)
        *outAddress = val;
    return ok;
}

QString FirmwareImage::formatAddress(quint32 address)
{
    return QStringLiteral("0x") + QStringLiteral("%1").arg(address, 8, 16, QLatin1Char('0')).toUpper();
}

FirmwareImage::Format FirmwareImage::parseFormatName(const QString &name)
{
    const QString u = name.trimmed().toUpper();
    if (u == QStringLiteral("BIN") || u == QStringLiteral("BINARY"))
        return Format::Bin;
    if (u == QStringLiteral("HEX") || u == QStringLiteral("IHEX") || u == QStringLiteral("INTEL HEX"))
        return Format::IntelHex;
    if (u == QStringLiteral("S19") || u == QStringLiteral("SREC") || u == QStringLiteral("MOT")
        || u == QStringLiteral("MOTOROLA S19"))
        return Format::MotorolaSrec;
    return Format::Auto;
}

QString FirmwareImage::formatToString(Format fmt)
{
    switch (fmt) {
    case Format::Bin: return QStringLiteral("BIN");
    case Format::IntelHex: return QStringLiteral("Intel HEX");
    case Format::MotorolaSrec: return QStringLiteral("Motorola S19");
    case Format::Auto: return QStringLiteral("Auto");
    }
    return QStringLiteral("BIN");
}

FirmwareImage::Format FirmwareImage::detectFormat(const QByteArray &raw, const QString &fileNameHint)
{
    const QString ext = QFileInfo(fileNameHint).suffix().toLower();
    if (ext == QStringLiteral("hex") || ext == QStringLiteral("ihex") || ext == QStringLiteral("ihx"))
        return Format::IntelHex;
    if (ext == QStringLiteral("s19") || ext == QStringLiteral("s28") || ext == QStringLiteral("s37")
        || ext == QStringLiteral("srec") || ext == QStringLiteral("mot") || ext == QStringLiteral("sx"))
        return Format::MotorolaSrec;
    if (ext == QStringLiteral("bin"))
        return Format::Bin;

    // Peek first non-whitespace line for format signature
    int pos = 0;
    const int n = raw.size();
    while (pos < n && (raw[pos] == ' ' || raw[pos] == '\t' || raw[pos] == '\r' || raw[pos] == '\n'))
        ++pos;

    if (pos < n && raw[pos] == ':' && pos + 11 <= n) {
        quint8 dummy = 0;
        if (parseHexByte(raw.constData() + pos + 1, &dummy))
            return Format::IntelHex;
    }
    if (pos + 4 <= n && (raw[pos] == 'S' || raw[pos] == 's') && raw[pos + 1] >= '0' && raw[pos + 1] <= '9') {
        quint8 dummy = 0;
        if (parseHexByte(raw.constData() + pos + 2, &dummy))
            return Format::MotorolaSrec;
    }
    return Format::Bin;
}

FirmwareImage::LoadResult FirmwareImage::loadFromFile(const QString &filePath, Format formatHint, quint32 binBaseAddress)
{
    clear();
    LoadResult res;

    QFile file(filePath);
    if (!file.exists()) {
        res.error = QStringLiteral("File does not exist: %1").arg(filePath);
        return res;
    }
    constexpr qint64 kMaxFileSize = 64 * 1024 * 1024; // 64 MB safety cap
    if (file.size() > kMaxFileSize) {
        res.error = QStringLiteral("File exceeds 64 MB limit (%1 MB)").arg(file.size() / (1024 * 1024));
        return res;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        res.error = QStringLiteral("Failed to open file: %1").arg(file.errorString());
        return res;
    }

    const QByteArray raw = file.readAll();
    file.close();

    res = loadFromBytes(raw, formatHint, binBaseAddress, filePath);
    m_filePath = filePath;
    m_fileSize = raw.size();
    return res;
}

FirmwareImage::LoadResult FirmwareImage::loadFromBytes(const QByteArray &raw,
                                                       Format formatHint,
                                                       quint32 binBaseAddress,
                                                       const QString &fileNameHint)
{
    clear();
    m_filePath = fileNameHint;
    m_fileSize = raw.size();

    const Format fmt = (formatHint == Format::Auto) ? detectFormat(raw, fileNameHint) : formatHint;
    LoadResult res;
    switch (fmt) {
    case Format::IntelHex:
        res = parseIntelHex(raw);
        break;
    case Format::MotorolaSrec:
        res = parseMotorolaSrec(raw);
        break;
    case Format::Bin:
    case Format::Auto:
        res = parseBin(raw, binBaseAddress);
        break;
    }

    if (res.ok) {
        m_detectedFormat = fmt;
        m_formatName = formatToString(fmt);
        res.detectedFormat = fmt;
        res.formatName = m_formatName;
    }
    return res;
}

FirmwareImage::LoadResult FirmwareImage::parseBin(const QByteArray &raw, quint32 baseAddress)
{
    LoadResult res;
    if (raw.isEmpty()) {
        res.error = QStringLiteral("Binary file is empty");
        return res;
    }
    if (static_cast<quint64>(baseAddress) + static_cast<quint64>(raw.size()) > 0x100000000ULL) {
        res.error = QStringLiteral("Binary image overflows 32-bit address space at base %1")
                        .arg(formatAddress(baseAddress));
        return res;
    }
    Segment seg;
    seg.baseAddress = baseAddress;
    seg.data = raw;
    m_segments.push_back(std::move(seg));
    finalizeSegments();
    res.ok = true;
    return res;
}

FirmwareImage::LoadResult FirmwareImage::parseIntelHex(const QByteArray &raw)
{
    LoadResult res;
    quint32 upperBase = 0; // from type 02 (seg<<4) or type 04 (ela<<16)
    bool sawEof = false;
    int lineNo = 0;

    int pos = 0;
    const int totalLen = raw.size();
    while (pos < totalLen) {
        int end = raw.indexOf('\n', pos);
        if (end < 0)
            end = totalLen;
        QByteArray line = raw.mid(pos, end - pos).trimmed();
        pos = end + 1;
        ++lineNo;

        if (line.isEmpty())
            continue;
        if (line[0] != ':') {
            res.error = QStringLiteral("Intel HEX line %1: missing leading ':'").arg(lineNo);
            return res;
        }
        const int hexChars = line.size() - 1;
        if (hexChars < 10 || (hexChars % 2) != 0) {
            res.error = QStringLiteral("Intel HEX line %1: malformed record length").arg(lineNo);
            return res;
        }

        QByteArray rec;
        if (!parseHexBytes(line.constData() + 1, hexChars / 2, rec)) {
            res.error = QStringLiteral("Intel HEX line %1: invalid hex characters").arg(lineNo);
            return res;
        }

        const quint8 byteCount = static_cast<quint8>(rec[0]);
        if (rec.size() != byteCount + 5) {
            res.error = QStringLiteral("Intel HEX line %1: byte count mismatch (expected %2, got %3)")
                            .arg(lineNo).arg(byteCount + 5).arg(rec.size());
            return res;
        }

        quint8 sum = 0;
        for (int i = 0; i < rec.size(); ++i)
            sum = static_cast<quint8>(sum + static_cast<quint8>(rec[i]));
        if (sum != 0) {
            res.error = QStringLiteral("Intel HEX line %1: checksum mismatch").arg(lineNo);
            return res;
        }

        const quint16 offset = (static_cast<quint16>(static_cast<quint8>(rec[1])) << 8)
                             | static_cast<quint16>(static_cast<quint8>(rec[2]));
        const quint8 recType = static_cast<quint8>(rec[3]);

        switch (recType) {
        case 0x00: { // Data
            const quint32 addr = upperBase + offset;
            if (byteCount > 0)
                addChunk(addr, rec.constData() + 4, byteCount);
            break;
        }
        case 0x01: // EOF
            sawEof = true;
            break;
        case 0x02: { // Extended Segment Address
            if (byteCount != 2) {
                res.error = QStringLiteral("Intel HEX line %1: invalid ESA length").arg(lineNo);
                return res;
            }
            const quint32 seg = (static_cast<quint32>(static_cast<quint8>(rec[4])) << 8)
                              | static_cast<quint32>(static_cast<quint8>(rec[5]));
            upperBase = seg << 4;
            break;
        }
        case 0x04: { // Extended Linear Address
            if (byteCount != 2) {
                res.error = QStringLiteral("Intel HEX line %1: invalid ELA length").arg(lineNo);
                return res;
            }
            const quint32 ela = (static_cast<quint32>(static_cast<quint8>(rec[4])) << 8)
                              | static_cast<quint32>(static_cast<quint8>(rec[5]));
            upperBase = ela << 16;
            break;
        }
        case 0x03: // Start Segment Address
        case 0x05: // Start Linear Address
            break;
        default:
            ++res.warningCount;
            break;
        }

        if (sawEof)
            break;
    }

    if (m_segments.isEmpty()) {
        res.error = QStringLiteral("Intel HEX contains no data records");
        return res;
    }

    finalizeSegments();
    res.ok = true;
    return res;
}

FirmwareImage::LoadResult FirmwareImage::parseMotorolaSrec(const QByteArray &raw)
{
    LoadResult res;
    int lineNo = 0;
    int pos = 0;
    const int totalLen = raw.size();

    while (pos < totalLen) {
        int end = raw.indexOf('\n', pos);
        if (end < 0)
            end = totalLen;
        QByteArray line = raw.mid(pos, end - pos).trimmed();
        pos = end + 1;
        ++lineNo;

        if (line.isEmpty())
            continue;
        if (line.size() < 10 || (line[0] != 'S' && line[0] != 's')) {
            res.error = QStringLiteral("S-Record line %1: missing leading 'S'").arg(lineNo);
            return res;
        }

        const char typeChar = line[1];
        if (typeChar < '0' || typeChar > '9') {
            res.error = QStringLiteral("S-Record line %1: invalid record type S%2").arg(lineNo).arg(typeChar);
            return res;
        }

        const int hexChars = line.size() - 2;
        if ((hexChars % 2) != 0) {
            res.error = QStringLiteral("S-Record line %1: odd hex length").arg(lineNo);
            return res;
        }

        QByteArray rec;
        if (!parseHexBytes(line.constData() + 2, hexChars / 2, rec)) {
            res.error = QStringLiteral("S-Record line %1: invalid hex characters").arg(lineNo);
            return res;
        }

        const quint8 count = static_cast<quint8>(rec[0]);
        if (rec.size() != count + 1) {
            res.error = QStringLiteral("S-Record line %1: byte count mismatch").arg(lineNo);
            return res;
        }

        quint8 sum = 0;
        for (int i = 0; i < rec.size() - 1; ++i)
            sum = static_cast<quint8>(sum + static_cast<quint8>(rec[i]));
        const quint8 expectedCksum = static_cast<quint8>(~sum);
        if (static_cast<quint8>(rec.back()) != expectedCksum) {
            res.error = QStringLiteral("S-Record line %1: checksum mismatch").arg(lineNo);
            return res;
        }

        int addrBytes = 0;
        if (typeChar == '1') addrBytes = 2;
        else if (typeChar == '2') addrBytes = 3;
        else if (typeChar == '3') addrBytes = 4;
        else continue; // S0 header, S5/S6 count, S7/S8/S9 start address

        if (count < addrBytes + 1) {
            res.error = QStringLiteral("S-Record line %1: record too short for address").arg(lineNo);
            return res;
        }

        quint32 addr = 0;
        for (int i = 0; i < addrBytes; ++i)
            addr = (addr << 8) | static_cast<quint8>(rec[1 + i]);

        const int dataLen = count - addrBytes - 1;
        if (dataLen > 0)
            addChunk(addr, rec.constData() + 1 + addrBytes, dataLen);
    }

    if (m_segments.isEmpty()) {
        res.error = QStringLiteral("S-Record file contains no S1/S2/S3 data records");
        return res;
    }

    finalizeSegments();
    res.ok = true;
    return res;
}

void FirmwareImage::addChunk(quint32 address, const char *bytes, int len)
{
    if (len <= 0)
        return;

    // Fast path: append directly to last segment if contiguous
    if (!m_segments.isEmpty()) {
        Segment &last = m_segments.last();
        if (last.endAddress() == static_cast<quint64>(address)) {
            last.data.append(bytes, len);
            return;
        }
    }

    Segment seg;
    seg.baseAddress = address;
    seg.data = QByteArray(bytes, len);
    m_segments.push_back(std::move(seg));
}

void FirmwareImage::finalizeSegments()
{
    if (m_segments.isEmpty())
        return;

    // Sort segments by baseAddress and merge contiguous/overlapping chunks
    std::stable_sort(m_segments.begin(), m_segments.end(), [](const Segment &a, const Segment &b) {
        return a.baseAddress < b.baseAddress;
    });

    QVector<Segment> merged;
    merged.reserve(m_segments.size());

    for (const Segment &seg : std::as_const(m_segments)) {
        if (seg.data.isEmpty())
            continue;
        if (merged.isEmpty()) {
            merged.push_back(seg);
            continue;
        }
        Segment &prev = merged.last();
        const quint64 prevEnd = prev.endAddress();
        const quint64 curStart = seg.baseAddress;
        if (curStart == prevEnd) {
            prev.data.append(seg.data);
        } else if (curStart < prevEnd) {
            // Overlapping records (later record overwrites earlier bytes)
            const quint64 offset = curStart - prev.baseAddress;
            const quint64 neededSize = offset + static_cast<quint64>(seg.data.size());
            if (neededSize > static_cast<quint64>(prev.data.size()))
                prev.data.resize(static_cast<int>(neededSize));
            memcpy(prev.data.data() + offset, seg.data.constData(), static_cast<size_t>(seg.data.size()));
        } else {
            merged.push_back(seg);
        }
    }

    m_segments = std::move(merged);

    m_minAddress = m_segments.first().baseAddress;
    const Segment &last = m_segments.last();
    m_maxAddress = static_cast<quint32>(last.endAddress() - 1);
    m_totalBytes = 0;

    quint32 crc = 0xFFFFFFFFu;
    QCryptographicHash sha(QCryptographicHash::Sha256);
    for (const Segment &seg : std::as_const(m_segments)) {
        m_totalBytes += static_cast<quint64>(seg.data.size());
        crc = crc32Update(crc, seg.data);
        sha.addData(seg.data);
    }
    m_crc32 = crc ^ 0xFFFFFFFFu;
    m_sha256Hex = QString::fromLatin1(sha.result().toHex().toUpper());
}

bool FirmwareImage::byteAt(quint32 address, quint8 *outByte) const
{
    if (m_segments.isEmpty())
        return false;

    // Binary search for the last segment with baseAddress <= address
    auto it = std::upper_bound(m_segments.cbegin(), m_segments.cend(), address,
                               [](quint32 addr, const Segment &seg) {
                                   return addr < seg.baseAddress;
                               });
    if (it == m_segments.cbegin())
        return false;
    --it;
    const quint64 offset = static_cast<quint64>(address) - static_cast<quint64>(it->baseAddress);
    if (offset < static_cast<quint64>(it->data.size())) {
        if (outByte)
            *outByte = static_cast<quint8>(it->data.at(static_cast<int>(offset)));
        return true;
    }
    return false;
}

void FirmwareImage::collectAlignedRows(QVector<quint32> &outRows) const
{
    for (const Segment &seg : m_segments) {
        if (seg.data.isEmpty())
            continue;
        const quint32 startRow = seg.baseAddress & ~0xFu;
        const quint64 endAddr = seg.endAddress() - 1;
        const quint32 endRow = static_cast<quint32>(endAddr & ~0xFULL);
        for (quint64 r = startRow; r <= endRow; r += 16)
            outRows.push_back(static_cast<quint32>(r));
    }
}
