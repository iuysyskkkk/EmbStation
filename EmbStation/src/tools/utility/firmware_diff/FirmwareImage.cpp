#include "FirmwareImage.h"

#include "core/ProtocolUtils.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <algorithm>
#include <cstring>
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
    struct Crc32Table {
        quint32 t[256];
        Crc32Table()
        {
            for (quint32 i = 0; i < 256; ++i) {
                quint32 c = i;
                for (int bit = 0; bit < 8; ++bit)
                    c = (c & 1u) ? ((c >> 1) ^ 0xEDB88320u) : (c >> 1);
                t[i] = c;
            }
        }
    };
    static const Crc32Table kTable;

    const auto *p = reinterpret_cast<const unsigned char *>(data.constData());
    const qsizetype n = data.size();
    for (qsizetype i = 0; i < n; ++i)
        crc = kTable.t[(crc ^ p[i]) & 0xFFu] ^ (crc >> 8);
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
    } else {
        // Ensure no partial/unfinalized segments survive a failed parse
        clear();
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
            const quint64 addr64 = static_cast<quint64>(upperBase) + static_cast<quint64>(offset);
            if (addr64 + static_cast<quint64>(byteCount) > 0x100000000ULL) {
                res.error = QStringLiteral("Intel HEX line %1: address overflows 32-bit space").arg(lineNo);
                return res;
            }
            if (byteCount > 0)
                addChunk(static_cast<quint32>(addr64), rec.constData() + 4, byteCount);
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
        if (static_cast<quint64>(addr) + static_cast<quint64>(dataLen) > 0x100000000ULL) {
            res.error = QStringLiteral("S-Record line %1: address overflows 32-bit space").arg(lineNo);
            return res;
        }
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
    if (m_segments.isEmpty()) {
        m_minAddress = 0;
        m_maxAddress = 0;
        m_totalBytes = 0;
        m_crc32 = 0;
        m_sha256Hex.clear();
        return;
    }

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

void FirmwareImage::eraseRangeNoFinalize(quint32 startAddr, quint32 endAddrInclusive)
{
    if (m_segments.isEmpty() || startAddr > endAddrInclusive)
        return;

    const quint64 delStart = static_cast<quint64>(startAddr);
    const quint64 delEndExcl = static_cast<quint64>(endAddrInclusive) + 1ULL;

    QVector<Segment> updated;
    updated.reserve(m_segments.size() + 1);

    for (const Segment &seg : std::as_const(m_segments)) {
        if (seg.data.isEmpty())
            continue;
        const quint64 segStart = static_cast<quint64>(seg.baseAddress);
        const quint64 segEndExcl = seg.endAddress();

        if (segEndExcl <= delStart || segStart >= delEndExcl) {
            updated.push_back(seg);
            continue;
        }
        if (segStart < delStart) {
            Segment prefix;
            prefix.baseAddress = seg.baseAddress;
            prefix.data = seg.data.left(static_cast<int>(delStart - segStart));
            if (!prefix.data.isEmpty())
                updated.push_back(std::move(prefix));
        }
        if (segEndExcl > delEndExcl) {
            Segment suffix;
            suffix.baseAddress = static_cast<quint32>(delEndExcl);
            const int cutOffset = static_cast<int>(delEndExcl - segStart);
            suffix.data = seg.data.mid(cutOffset);
            if (!suffix.data.isEmpty())
                updated.push_back(std::move(suffix));
        }
    }

    m_segments = std::move(updated);
}

void FirmwareImage::removeRange(quint32 startAddr, quint32 endAddrInclusive)
{
    eraseRangeNoFinalize(startAddr, endAddrInclusive);
    finalizeSegments();
}

void FirmwareImage::setByte(quint32 address, quint8 value)
{
    const char ch = static_cast<char>(value);
    setBytes(address, QByteArray(&ch, 1));
}

void FirmwareImage::setBytes(quint32 address, const QByteArray &bytes)
{
    if (bytes.isEmpty())
        return;

    const quint64 maxLen64 = (0x100000000ULL - static_cast<quint64>(address));
    const int clampedLen = static_cast<int>(qMin<quint64>(static_cast<quint64>(bytes.size()), maxLen64));
    if (clampedLen <= 0)
        return;

    const quint32 endAddr = static_cast<quint32>(static_cast<quint64>(address) + static_cast<quint64>(clampedLen) - 1ULL);
    eraseRangeNoFinalize(address, endAddr);

    Segment seg;
    seg.baseAddress = address;
    seg.data = (clampedLen == bytes.size()) ? bytes : bytes.left(clampedLen);
    m_segments.push_back(std::move(seg));
    finalizeSegments();
}

void FirmwareImage::copyRangeFrom(const FirmwareImage &src, quint32 startAddr, quint32 endAddrInclusive)
{
    if (startAddr > endAddrInclusive)
        return;

    eraseRangeNoFinalize(startAddr, endAddrInclusive);

    const quint64 rngStart = static_cast<quint64>(startAddr);
    const quint64 rngEndExcl = static_cast<quint64>(endAddrInclusive) + 1ULL;

    for (const Segment &seg : src.m_segments) {
        if (seg.data.isEmpty())
            continue;
        const quint64 segStart = static_cast<quint64>(seg.baseAddress);
        const quint64 segEndExcl = seg.endAddress();
        if (segEndExcl <= rngStart || segStart >= rngEndExcl)
            continue;

        const quint64 ovStart = qMax(segStart, rngStart);
        const quint64 ovEndExcl = qMin(segEndExcl, rngEndExcl);
        if (ovEndExcl <= ovStart)
            continue;

        Segment copy;
        copy.baseAddress = static_cast<quint32>(ovStart);
        copy.data = seg.data.mid(static_cast<int>(ovStart - segStart), static_cast<int>(ovEndExcl - ovStart));
        m_segments.push_back(std::move(copy));
    }

    finalizeSegments();
}

void FirmwareImage::copyAllFrom(const FirmwareImage &src)
{
    m_segments = src.m_segments;
    finalizeSegments();
}

bool FirmwareImage::parseHexByteString(const QString &hexText, QByteArray *outBytes, QString *outError)
{
    if (!outBytes)
        return false;
    outBytes->clear();

    QString cleaned = hexText.trimmed();
    if (cleaned.isEmpty()) {
        if (outError)
            *outError = QStringLiteral("Hex bytes cannot be empty");
        return false;
    }

    // Support space/comma/semicolon-separated tokens (with optional 0x prefix) or continuous hex string
    QString compact;
    compact.reserve(cleaned.size());
    const QStringList tokens = cleaned.split(QRegularExpression(QStringLiteral("[\\s,;:-]+")), Qt::SkipEmptyParts);
    for (QString tok : tokens) {
        if (tok.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive))
            tok = tok.mid(2);
        if (tok.isEmpty())
            continue;
        if (tok.size() == 1 && tokens.size() > 1)
            tok.prepend(QLatin1Char('0'));
        compact.append(tok);
    }

    if (compact.isEmpty() || (compact.size() % 2) != 0) {
        if (outError)
            *outError = QStringLiteral("Hex input must contain an even number of hex digits (e.g. 'DE AD BE EF')");
        return false;
    }

    QByteArray parsed;
    parsed.reserve(compact.size() / 2);
    for (int i = 0; i < compact.size(); i += 2) {
        bool ok = false;
        const int v = compact.mid(i, 2).toInt(&ok, 16);
        if (!ok || v < 0 || v > 255) {
            if (outError)
                *outError = QStringLiteral("Invalid hex byte '%1'").arg(compact.mid(i, 2));
            return false;
        }
        parsed.append(static_cast<char>(v));
    }

    *outBytes = std::move(parsed);
    return true;
}

bool FirmwareImage::serializeToBin(QByteArray *outBytes, QString *outError,
                                   quint32 baseAddress, quint8 fillByte) const
{
    if (!outBytes)
        return false;
    outBytes->clear();

    if (m_segments.isEmpty()) {
        if (outError)
            *outError = QStringLiteral("Firmware image is empty");
        return false;
    }

    quint32 startAddr = m_minAddress;
    if (baseAddress < m_minAddress) {
        const quint64 spanWithBase = static_cast<quint64>(m_maxAddress) - static_cast<quint64>(baseAddress) + 1ULL;
        if (spanWithBase <= 64ULL * 1024ULL * 1024ULL)
            startAddr = baseAddress;
    }

    const quint64 span = static_cast<quint64>(m_maxAddress) - static_cast<quint64>(startAddr) + 1ULL;
    constexpr quint64 kMaxFlatBinBytes = 64ULL * 1024ULL * 1024ULL;
    if (span == 0 || span > kMaxFlatBinBytes) {
        if (outError) {
            *outError = QStringLiteral("Address span (%1 bytes) is too large for flat BIN export; save as Intel HEX or Motorola S19 instead.")
                            .arg(span);
        }
        return false;
    }

    QByteArray flat(static_cast<int>(span), static_cast<char>(fillByte));
    for (const Segment &seg : m_segments) {
        const quint64 off = static_cast<quint64>(seg.baseAddress) - static_cast<quint64>(startAddr);
        memcpy(flat.data() + off, seg.data.constData(), static_cast<size_t>(seg.data.size()));
    }
    *outBytes = std::move(flat);
    return true;
}

QByteArray FirmwareImage::serializeToIntelHex() const
{
    static const char kHex[] = "0123456789ABCDEF";
    auto appendHexByte = [](QByteArray &dst, quint8 b) {
        dst.append(kHex[(b >> 4) & 0x0F]);
        dst.append(kHex[b & 0x0F]);
    };

    QByteArray out;
    out.reserve(static_cast<int>(m_totalBytes * 3 + 256));

    quint32 currentUpper16 = 0xFFFFFFFFu;
    for (const Segment &seg : m_segments) {
        int pos = 0;
        while (pos < seg.data.size()) {
            const quint32 addr = seg.baseAddress + static_cast<quint32>(pos);
            const quint32 upper16 = (addr >> 16) & 0xFFFFu;
            const quint32 low16 = addr & 0xFFFFu;

            if (upper16 != currentUpper16) {
                currentUpper16 = upper16;
                const quint8 hi = static_cast<quint8>((upper16 >> 8) & 0xFFu);
                const quint8 lo = static_cast<quint8>(upper16 & 0xFFu);
                const quint8 sum = static_cast<quint8>(0x02u + 0x00u + 0x00u + 0x04u + hi + lo);
                const quint8 cksum = static_cast<quint8>((~sum + 1u) & 0xFFu);
                out.append(":02000004");
                appendHexByte(out, hi);
                appendHexByte(out, lo);
                appendHexByte(out, cksum);
                out.append("\r\n");
            }

            const int untilBoundary = static_cast<int>(0x10000u - low16);
            const int chunkLen = qMin(16, qMin(seg.data.size() - pos, untilBoundary));

            quint8 sum = static_cast<quint8>(chunkLen);
            const quint8 addrHi = static_cast<quint8>((low16 >> 8) & 0xFFu);
            const quint8 addrLo = static_cast<quint8>(low16 & 0xFFu);
            sum = static_cast<quint8>(sum + addrHi + addrLo + 0x00u);

            out.append(':');
            appendHexByte(out, static_cast<quint8>(chunkLen));
            appendHexByte(out, addrHi);
            appendHexByte(out, addrLo);
            appendHexByte(out, 0x00u);

            for (int i = 0; i < chunkLen; ++i) {
                const quint8 b = static_cast<quint8>(seg.data.at(pos + i));
                sum = static_cast<quint8>(sum + b);
                appendHexByte(out, b);
            }
            const quint8 cksum = static_cast<quint8>((~sum + 1u) & 0xFFu);
            appendHexByte(out, cksum);
            out.append("\r\n");

            pos += chunkLen;
        }
    }

    out.append(":00000001FF\r\n");
    return out;
}

QByteArray FirmwareImage::serializeToSrec() const
{
    static const char kHex[] = "0123456789ABCDEF";
    auto appendHexByte = [](QByteArray &dst, quint8 b) {
        dst.append(kHex[(b >> 4) & 0x0F]);
        dst.append(kHex[b & 0x0F]);
    };

    QByteArray out;
    out.reserve(static_cast<int>(m_totalBytes * 3 + 256));

    // S0 header ("EmbStation")
    {
        const QByteArray hdr("EmbStation");
        const quint8 count = static_cast<quint8>(2 + hdr.size() + 1);
        quint8 sum = count;
        out.append("S0");
        appendHexByte(out, count);
        appendHexByte(out, 0x00);
        appendHexByte(out, 0x00);
        for (char c : hdr) {
            const quint8 b = static_cast<quint8>(c);
            sum = static_cast<quint8>(sum + b);
            appendHexByte(out, b);
        }
        appendHexByte(out, static_cast<quint8>(~sum));
        out.append("\r\n");
    }

    // S3 32-bit address data records (16 bytes per line)
    for (const Segment &seg : m_segments) {
        int pos = 0;
        while (pos < seg.data.size()) {
            const quint32 addr = seg.baseAddress + static_cast<quint32>(pos);
            const int chunkLen = qMin(16, seg.data.size() - pos);
            const quint8 count = static_cast<quint8>(4 + chunkLen + 1);
            quint8 sum = count;

            out.append("S3");
            appendHexByte(out, count);
            for (int shift = 24; shift >= 0; shift -= 8) {
                const quint8 ab = static_cast<quint8>((addr >> shift) & 0xFFu);
                sum = static_cast<quint8>(sum + ab);
                appendHexByte(out, ab);
            }
            for (int i = 0; i < chunkLen; ++i) {
                const quint8 b = static_cast<quint8>(seg.data.at(pos + i));
                sum = static_cast<quint8>(sum + b);
                appendHexByte(out, b);
            }
            appendHexByte(out, static_cast<quint8>(~sum));
            out.append("\r\n");

            pos += chunkLen;
        }
    }

    // S7 32-bit termination record with minAddress as start address
    {
        const quint32 start = m_minAddress;
        const quint8 count = 5; // 4 addr bytes + 1 checksum
        quint8 sum = count;
        out.append("S7");
        appendHexByte(out, count);
        for (int shift = 24; shift >= 0; shift -= 8) {
            const quint8 ab = static_cast<quint8>((start >> shift) & 0xFFu);
            sum = static_cast<quint8>(sum + ab);
            appendHexByte(out, ab);
        }
        appendHexByte(out, static_cast<quint8>(~sum));
        out.append("\r\n");
    }

    return out;
}

bool FirmwareImage::serialize(Format fmt, QByteArray *outBytes, QString *outError,
                              quint32 binBaseAddress, quint8 fillByte) const
{
    if (!outBytes)
        return false;
    const Format effective = (fmt == Format::Auto) ? m_detectedFormat : fmt;
    switch (effective) {
    case Format::IntelHex:
        *outBytes = serializeToIntelHex();
        return true;
    case Format::MotorolaSrec:
        *outBytes = serializeToSrec();
        return true;
    case Format::Bin:
    case Format::Auto:
    default:
        return serializeToBin(outBytes, outError, binBaseAddress, fillByte);
    }
}
