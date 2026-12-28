#include "FirmwareDiffModel.h"

#include <QStringList>
#include <algorithm>
#include <cstring>

namespace {
inline QString escapeHtmlChar(char c)
{
    if (c < 0x20 || c > 0x7E)
        return QStringLiteral(".");
    switch (c) {
    case '<': return QStringLiteral("&lt;");
    case '>': return QStringLiteral("&gt;");
    case '&': return QStringLiteral("&amp;");
    case '"': return QStringLiteral("&quot;");
    case ' ': return QStringLiteral("&#160;");
    default:  return QString(QLatin1Char(c));
    }
}

inline QString byteHex(quint8 b)
{
    static const char kHex[] = "0123456789ABCDEF";
    QChar buf[2] = { QLatin1Char(kHex[(b >> 4) & 0x0F]), QLatin1Char(kHex[b & 0x0F]) };
    return QString(buf, 2);
}

inline quint32 readU32(const quint8 *p, bool littleEndian)
{
    if (littleEndian) {
        return static_cast<quint32>(p[0])
             | (static_cast<quint32>(p[1]) << 8)
             | (static_cast<quint32>(p[2]) << 16)
             | (static_cast<quint32>(p[3]) << 24);
    }
    return (static_cast<quint32>(p[0]) << 24)
         | (static_cast<quint32>(p[1]) << 16)
         | (static_cast<quint32>(p[2]) << 8)
         | static_cast<quint32>(p[3]);
}

inline QString formatWordPlain(const quint8 *bytes, quint16 mask, int base, int groupSize, bool littleEndian)
{
    QString s;
    s.reserve(groupSize * 2);
    for (int k = 0; k < groupSize; ++k) {
        const int idx = littleEndian ? (base + groupSize - 1 - k) : (base + k);
        const quint16 bit = static_cast<quint16>(1u << idx);
        s.append((mask & bit) ? byteHex(bytes[idx]) : QStringLiteral("--"));
    }
    return s;
}
} // namespace

FirmwareDiffModel::FirmwareDiffModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int FirmwareDiffModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;
    return m_visibleIndices.size();
}

QHash<int, QByteArray> FirmwareDiffModel::roleNames() const
{
    return {
        { AddressRole, "address" },
        { AddressNumRole, "addressNum" },
        { RowKindRole, "rowKind" },
        { HasDiffRole, "hasDiff" },
        { LeftHexHtmlRole, "leftHexHtml" },
        { RightHexHtmlRole, "rightHexHtml" },
        { LeftAsciiHtmlRole, "leftAsciiHtml" },
        { RightAsciiHtmlRole, "rightAsciiHtml" },
        { DiffByteCountRole, "diffByteCount" }
    };
}

QString FirmwareDiffModel::kindToString(quint8 kind)
{
    switch (kind) {
    case KindModified:  return QStringLiteral("MODIFIED");
    case KindLeftOnly:  return QStringLiteral("LEFT_ONLY");
    case KindRightOnly: return QStringLiteral("RIGHT_ONLY");
    case KindMixed:     return QStringLiteral("MIXED");
    case KindSame:
    default:            return QStringLiteral("SAME");
    }
}

QVariant FirmwareDiffModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_visibleIndices.size())
        return {};

    const DiffRow &row = m_rows.at(m_visibleIndices.at(index.row()));
    switch (role) {
    case AddressRole:
        return QStringLiteral("%1").arg(row.address, 8, 16, QLatin1Char('0')).toUpper();
    case AddressNumRole:
        return row.address;
    case RowKindRole:
        return kindToString(row.kind);
    case HasDiffRole:
        return row.diffMask != 0;
    case LeftHexHtmlRole:
        return formatHexHtml(row, true);
    case RightHexHtmlRole:
        return formatHexHtml(row, false);
    case LeftAsciiHtmlRole:
        return formatAsciiHtml(row, true);
    case RightAsciiHtmlRole:
        return formatAsciiHtml(row, false);
    case DiffByteCountRole:
        return static_cast<int>(row.diffCount);
    default:
        return {};
    }
}

void FirmwareDiffModel::clear()
{
    beginResetModel();
    m_rows.clear();
    m_visibleIndices.clear();
    endResetModel();
    emit countChanged();
}

FirmwareDiffStats FirmwareDiffModel::computeDiff(const FirmwareImage &left, const FirmwareImage &right)
{
    FirmwareDiffStats stats;

    QVector<quint32> allRowAddrs;
    const quint64 estRows = (left.totalBytes() + right.totalBytes()) / 16ULL + 64ULL;
    allRowAddrs.reserve(static_cast<qsizetype>(qMin<quint64>(estRows, 8ULL * 1024ULL * 1024ULL)));
    left.collectAlignedRows(allRowAddrs);
    right.collectAlignedRows(allRowAddrs);
    std::sort(allRowAddrs.begin(), allRowAddrs.end());
    allRowAddrs.erase(std::unique(allRowAddrs.begin(), allRowAddrs.end()), allRowAddrs.end());

    QVector<DiffRow> built;
    built.reserve(allRowAddrs.size());

    // Monotonic two-pointer cursor over sorted non-overlapping segments (zero per-byte binary searches!)
    struct SegCursor {
        const QVector<FirmwareImage::Segment> &segs;
        int idx = 0;

        const quint8 *fullRow16(quint32 rowAddr)
        {
            while (idx < segs.size()) {
                const auto &s = segs.at(idx);
                const quint64 sEnd = s.endAddress();
                if (static_cast<quint64>(rowAddr) >= sEnd) {
                    ++idx;
                    continue;
                }
                if (rowAddr >= s.baseAddress && static_cast<quint64>(rowAddr) + 16ULL <= sEnd)
                    return reinterpret_cast<const quint8 *>(s.data.constData() + (rowAddr - s.baseAddress));
                break;
            }
            return nullptr;
        }

        bool byteAt(quint32 a, quint8 *out) const
        {
            for (int j = idx; j < segs.size(); ++j) {
                const auto &s = segs.at(j);
                if (a < s.baseAddress)
                    return false;
                const quint64 sEnd = s.endAddress();
                if (static_cast<quint64>(a) < sEnd) {
                    *out = static_cast<quint8>(s.data.at(static_cast<int>(a - s.baseAddress)));
                    return true;
                }
            }
            return false;
        }
    };

    SegCursor lCur{ left.segments(), 0 };
    SegCursor rCur{ right.segments(), 0 };
    bool inDiffBlock = false;

    for (const quint32 rowAddr : std::as_const(allRowAddrs)) {
        DiffRow dr;
        dr.address = rowAddr;

        const quint8 *lp16 = lCur.fullRow16(rowAddr);
        const quint8 *rp16 = rCur.fullRow16(rowAddr);

        if (lp16 && rp16) {
            std::memcpy(dr.leftBytes, lp16, 16);
            std::memcpy(dr.rightBytes, rp16, 16);
            dr.leftMask = 0xFFFFu;
            dr.rightMask = 0xFFFFu;
            stats.comparedBytes += 16;

            if (std::memcmp(lp16, rp16, 16) == 0) {
                stats.sameBytes += 16;
                dr.kind = KindSame;
                inDiffBlock = false;
                built.push_back(dr);
                continue;
            }

            for (int i = 0; i < 16; ++i) {
                if (lp16[i] == rp16[i]) {
                    ++stats.sameBytes;
                } else {
                    dr.diffMask |= static_cast<quint16>(1u << i);
                    ++dr.diffCount;
                    ++stats.modifiedBytes;
                }
            }
            dr.kind = KindModified;
            ++stats.diffRows;
            if (!inDiffBlock) {
                ++stats.diffBlocks;
                inDiffBlock = true;
            }
            built.push_back(dr);
            continue;
        }

        bool hasMod = false;
        bool hasLeftOnly = false;
        bool hasRightOnly = false;

        for (int i = 0; i < 16; ++i) {
            const quint64 a64 = static_cast<quint64>(rowAddr) + static_cast<quint64>(i);
            if (a64 > 0xFFFFFFFFULL)
                continue;
            const quint32 a = static_cast<quint32>(a64);
            quint8 lb = 0;
            quint8 rb = 0;
            const bool lp = lp16 ? (lb = lp16[i], true) : lCur.byteAt(a, &lb);
            const bool rp = rp16 ? (rb = rp16[i], true) : rCur.byteAt(a, &rb);
            const quint16 bit = static_cast<quint16>(1u << i);

            if (lp) {
                dr.leftMask |= bit;
                dr.leftBytes[i] = lb;
            }
            if (rp) {
                dr.rightMask |= bit;
                dr.rightBytes[i] = rb;
            }

            if (lp && rp) {
                ++stats.comparedBytes;
                if (lb == rb) {
                    ++stats.sameBytes;
                } else {
                    dr.diffMask |= bit;
                    ++dr.diffCount;
                    ++stats.modifiedBytes;
                    hasMod = true;
                }
            } else if (lp && !rp) {
                ++stats.comparedBytes;
                dr.diffMask |= bit;
                ++dr.diffCount;
                ++stats.leftOnlyBytes;
                hasLeftOnly = true;
            } else if (!lp && rp) {
                ++stats.comparedBytes;
                dr.diffMask |= bit;
                ++dr.diffCount;
                ++stats.rightOnlyBytes;
                hasRightOnly = true;
            }
        }

        if (dr.diffMask == 0) {
            dr.kind = KindSame;
            inDiffBlock = false;
        } else {
            ++stats.diffRows;
            const bool contiguousWithPrev = !built.isEmpty() && (dr.address == built.back().address + 16u);
            if (!inDiffBlock || !contiguousWithPrev) {
                ++stats.diffBlocks;
                inDiffBlock = true;
            }
            const int kinds = (hasMod ? 1 : 0) + (hasLeftOnly ? 1 : 0) + (hasRightOnly ? 1 : 0);
            if (kinds > 1)
                dr.kind = KindMixed;
            else if (hasMod)
                dr.kind = KindModified;
            else if (hasLeftOnly)
                dr.kind = KindLeftOnly;
            else
                dr.kind = KindRightOnly;
        }

        built.push_back(dr);
    }

    stats.totalRows = built.size();
    if (stats.comparedBytes > 0)
        stats.identicalPercent = (static_cast<double>(stats.sameBytes) * 100.0) / static_cast<double>(stats.comparedBytes);

    beginResetModel();
    m_rows = std::move(built);
    rebuildVisibleIndices();
    endResetModel();
    emit countChanged();

    return stats;
}

void FirmwareDiffModel::rebuildVisibleIndices()
{
    m_visibleIndices.clear();
    m_visibleIndices.reserve(m_rows.size());
    for (int i = 0; i < m_rows.size(); ++i) {
        if (!m_diffOnly || m_rows.at(i).diffMask != 0)
            m_visibleIndices.push_back(i);
    }
}

void FirmwareDiffModel::setDiffOnly(bool v)
{
    if (m_diffOnly == v)
        return;
    beginResetModel();
    m_diffOnly = v;
    rebuildVisibleIndices();
    endResetModel();
    emit diffOnlyChanged();
    emit countChanged();
}

void FirmwareDiffModel::setDarkTheme(bool dark)
{
    if (m_darkTheme == dark)
        return;
    m_darkTheme = dark;
    emit darkThemeChanged();
    if (!m_visibleIndices.isEmpty()) {
        emit dataChanged(index(0), index(m_visibleIndices.size() - 1),
                         { LeftHexHtmlRole, RightHexHtmlRole, LeftAsciiHtmlRole, RightAsciiHtmlRole });
    }
}

void FirmwareDiffModel::setGroupSize(int bytes)
{
    const int normalized = (bytes == 4) ? 4 : ((bytes == 2) ? 2 : 1);
    if (m_groupSize == normalized)
        return;
    m_groupSize = normalized;
    emit displayFormatChanged();
    if (!m_visibleIndices.isEmpty()) {
        emit dataChanged(index(0), index(m_visibleIndices.size() - 1),
                         { LeftHexHtmlRole, RightHexHtmlRole });
    }
}

void FirmwareDiffModel::setLittleEndian(bool le)
{
    if (m_littleEndian == le)
        return;
    m_littleEndian = le;
    emit displayFormatChanged();
    if (!m_visibleIndices.isEmpty()) {
        emit dataChanged(index(0), index(m_visibleIndices.size() - 1),
                         { LeftHexHtmlRole, RightHexHtmlRole });
    }
}

QString FirmwareDiffModel::hexColumnHeader() const
{
    if (m_groupSize == 4)
        return QStringLiteral("+00       +04        +08       +0C");
    if (m_groupSize == 2)
        return QStringLiteral("+00  +02  +04  +06   +08  +0A  +0C  +0E");
    return QStringLiteral("00 01 02 03 04 05 06 07  08 09 0A 0B 0C 0D 0E 0F");
}

int FirmwareDiffModel::nextDiffRow(int currentVisibleRow) const
{
    const int n = m_visibleIndices.size();
    if (n == 0)
        return -1;

    // Skip over current contiguous diff block, then find next diff row
    int i = (currentVisibleRow < 0) ? 0 : currentVisibleRow;
    if (currentVisibleRow >= 0 && currentVisibleRow < n) {
        const bool startInDiff = (m_rows.at(m_visibleIndices.at(currentVisibleRow)).diffMask != 0);
        if (m_diffOnly) {
            // In diffOnly mode, jump to next non-contiguous address block, or next row if none
            quint32 prevAddr = m_rows.at(m_visibleIndices.at(i)).address;
            for (int k = i + 1; k < n; ++k) {
                const quint32 curAddr = m_rows.at(m_visibleIndices.at(k)).address;
                if (curAddr != prevAddr + 16)
                    return k;
                prevAddr = curAddr;
            }
            return (i + 1 < n) ? (i + 1) : 0;
        }
        ++i;
        if (startInDiff) {
            quint32 prevAddr = m_rows.at(m_visibleIndices.at(currentVisibleRow)).address;
            while (i < n && m_rows.at(m_visibleIndices.at(i)).diffMask != 0
                   && m_rows.at(m_visibleIndices.at(i)).address == prevAddr + 16u) {
                prevAddr = m_rows.at(m_visibleIndices.at(i)).address;
                ++i;
            }
        }
    }

    for (; i < n; ++i) {
        if (m_rows.at(m_visibleIndices.at(i)).diffMask != 0)
            return i;
    }
    // Wrap around from top
    for (int k = 0; k < n; ++k) {
        if (m_rows.at(m_visibleIndices.at(k)).diffMask != 0)
            return k;
    }
    return -1;
}

int FirmwareDiffModel::prevDiffRow(int currentVisibleRow) const
{
    const int n = m_visibleIndices.size();
    if (n == 0)
        return -1;

    int i = (currentVisibleRow < 0 || currentVisibleRow >= n) ? (n - 1) : (currentVisibleRow - 1);
    if (m_diffOnly && currentVisibleRow >= 0 && currentVisibleRow < n) {
        if (i < 0)
            i = n - 1;
        for (int k = i; k >= 0; --k) {
            if (k == 0 || m_rows.at(m_visibleIndices.at(k)).address != m_rows.at(m_visibleIndices.at(k - 1)).address + 16)
                return k;
        }
        return n - 1;
    }

    // Walk backward to find a diff row, then walk to the start of that diff block
    while (i >= 0 && m_rows.at(m_visibleIndices.at(i)).diffMask == 0)
        --i;
    if (i < 0) {
        for (int k = n - 1; k >= 0; --k) {
            if (m_rows.at(m_visibleIndices.at(k)).diffMask != 0) {
                i = k;
                break;
            }
        }
    }
    if (i < 0)
        return -1;
    while (i > 0 && m_rows.at(m_visibleIndices.at(i - 1)).diffMask != 0)
        --i;
    return i;
}

int FirmwareDiffModel::findRowForAddress(quint32 address) const
{
    if (m_visibleIndices.isEmpty())
        return -1;
    const quint32 aligned = address & ~0xFu;
    auto it = std::lower_bound(m_visibleIndices.cbegin(), m_visibleIndices.cend(), aligned,
                               [this](int rowIdx, quint32 target) {
                                   return m_rows.at(rowIdx).address < target;
                               });
    if (it == m_visibleIndices.cend())
        return m_visibleIndices.size() - 1;
    return static_cast<int>(it - m_visibleIndices.cbegin());
}

bool FirmwareDiffModel::rowAddressBounds(int visibleRow, quint32 *outStartAddr, quint32 *outEndAddr) const
{
    if (visibleRow < 0 || visibleRow >= m_visibleIndices.size())
        return false;
    const DiffRow &r = m_rows.at(m_visibleIndices.at(visibleRow));
    if (outStartAddr)
        *outStartAddr = r.address;
    if (outEndAddr) {
        const quint64 end64 = static_cast<quint64>(r.address) + 15ULL;
        *outEndAddr = static_cast<quint32>(qMin<quint64>(end64, 0xFFFFFFFFULL));
    }
    return true;
}

bool FirmwareDiffModel::diffBlockBoundsForRow(int visibleRow, quint32 *outStartAddr, quint32 *outEndAddr) const
{
    if (visibleRow < 0 || visibleRow >= m_visibleIndices.size())
        return false;
    const int idx = m_visibleIndices.at(visibleRow);
    if (m_rows.at(idx).diffMask == 0)
        return false;

    int lo = idx;
    while (lo > 0
           && m_rows.at(lo - 1).diffMask != 0
           && static_cast<quint64>(m_rows.at(lo - 1).address) + 16ULL == static_cast<quint64>(m_rows.at(lo).address)) {
        --lo;
    }

    int hi = idx;
    while (hi + 1 < m_rows.size()
           && m_rows.at(hi + 1).diffMask != 0
           && static_cast<quint64>(m_rows.at(hi).address) + 16ULL == static_cast<quint64>(m_rows.at(hi + 1).address)) {
        ++hi;
    }

    if (outStartAddr)
        *outStartAddr = m_rows.at(lo).address;
    if (outEndAddr) {
        const quint64 end64 = static_cast<quint64>(m_rows.at(hi).address) + 15ULL;
        *outEndAddr = static_cast<quint32>(qMin<quint64>(end64, 0xFFFFFFFFULL));
    }
    return true;
}

QVariantMap FirmwareDiffModel::rowDetail(int visibleRow) const
{
    QVariantMap out;
    if (visibleRow < 0 || visibleRow >= m_visibleIndices.size())
        return out;

    const DiffRow &r = m_rows.at(m_visibleIndices.at(visibleRow));
    out.insert(QStringLiteral("address"), FirmwareImage::formatAddress(r.address));
    out.insert(QStringLiteral("kind"), kindToString(r.kind));
    out.insert(QStringLiteral("diffCount"), static_cast<int>(r.diffCount));
    out.insert(QStringLiteral("hasDiff"), r.diffMask != 0);

    quint32 firstDiffAddr = r.address;
    int firstDiffOffset = 0;
    if (r.diffMask != 0) {
        for (int i = 0; i < 16; ++i) {
            if ((r.diffMask & static_cast<quint16>(1u << i)) != 0) {
                firstDiffOffset = i;
                firstDiffAddr = r.address + static_cast<quint32>(i);
                break;
            }
        }
    }
    out.insert(QStringLiteral("firstDiffAddr"), FirmwareImage::formatAddress(firstDiffAddr));
    const quint16 firstBit = static_cast<quint16>(1u << firstDiffOffset);
    out.insert(QStringLiteral("leftFirstByte"),
               (r.leftMask & firstBit) ? byteHex(r.leftBytes[firstDiffOffset]) : QString());
    out.insert(QStringLiteral("rightFirstByte"),
               (r.rightMask & firstBit) ? byteHex(r.rightBytes[firstDiffOffset]) : QString());

    quint32 blkStart = 0;
    quint32 blkEnd = 0;
    if (diffBlockBoundsForRow(visibleRow, &blkStart, &blkEnd)) {
        out.insert(QStringLiteral("blockStartAddr"), FirmwareImage::formatAddress(blkStart));
        out.insert(QStringLiteral("blockEndAddr"), FirmwareImage::formatAddress(blkEnd));
    } else {
        out.insert(QStringLiteral("blockStartAddr"), QString());
        out.insert(QStringLiteral("blockEndAddr"), QString());
    }

    QStringList diffs;
    for (int base = 0; base < 16; base += m_groupSize) {
        quint16 groupBits = 0;
        for (int k = 0; k < m_groupSize; ++k)
            groupBits |= static_cast<quint16>(1u << (base + k));
        if ((r.diffMask & groupBits) == 0)
            continue;
        const QString a = FirmwareImage::formatAddress(r.address + static_cast<quint32>(base));
        const QString ls = formatWordPlain(r.leftBytes, r.leftMask, base, m_groupSize, m_littleEndian);
        const QString rs = formatWordPlain(r.rightBytes, r.rightMask, base, m_groupSize, m_littleEndian);
        diffs << QStringLiteral("%1: %2 → %3").arg(a, ls, rs);
    }
    out.insert(QStringLiteral("diffList"), diffs.isEmpty() ? QStringLiteral("Identical 16-byte row") : diffs.join(QStringLiteral("   ")));

    // First 32-bit word preview (respects selected LE / BE byte order)
    if ((r.leftMask & 0x000Fu) == 0x000Fu)
        out.insert(QStringLiteral("leftWord0"), QStringLiteral("0x") + QStringLiteral("%1").arg(readU32(r.leftBytes, m_littleEndian), 8, 16, QLatin1Char('0')).toUpper());
    else
        out.insert(QStringLiteral("leftWord0"), QStringLiteral("—"));

    if ((r.rightMask & 0x000Fu) == 0x000Fu)
        out.insert(QStringLiteral("rightWord0"), QStringLiteral("0x") + QStringLiteral("%1").arg(readU32(r.rightBytes, m_littleEndian), 8, 16, QLatin1Char('0')).toUpper());
    else
        out.insert(QStringLiteral("rightWord0"), QStringLiteral("—"));

    out.insert(QStringLiteral("endianLabel"), m_littleEndian ? QStringLiteral("LE") : QStringLiteral("BE"));

    return out;
}

QString FirmwareDiffModel::formatHexHtml(const DiffRow &row, bool isLeft) const
{
    const quint8 *bytes = isLeft ? row.leftBytes : row.rightBytes;
    const quint16 ownMask = isLeft ? row.leftMask : row.rightMask;
    const quint16 otherMask = isLeft ? row.rightMask : row.leftMask;

    // Fast path for identical rows (paired with Text.PlainText in QML — zero HTML/QTextDocument parsing!)
    if (row.diffMask == 0) {
        QString plain;
        plain.reserve(56);
        for (int base = 0; base < 16; base += m_groupSize) {
            if (base == 8)
                plain.append(m_groupSize == 4 ? QStringLiteral("   ") : QStringLiteral("  "));
            else if (base > 0)
                plain.append(m_groupSize == 4 ? QStringLiteral("  ") : QStringLiteral(" "));
            for (int k = 0; k < m_groupSize; ++k) {
                const int i = (m_groupSize > 1 && m_littleEndian)
                                  ? (base + m_groupSize - 1 - k)
                                  : (base + k);
                const quint16 bit = static_cast<quint16>(1u << i);
                if ((ownMask & bit) == 0)
                    plain.append(QStringLiteral("--"));
                else
                    plain.append(byteHex(bytes[i]));
            }
        }
        return plain;
    }

    const char *missingFg  = m_darkTheme ? "#55555E" : "#B0B0B8";
    const char *modFg      = m_darkTheme ? "#FF6961" : "#D70015";
    const char *modBg      = m_darkTheme ? "#4A1E21" : "#FFD9DD";
    const char *leftOnlyFg = m_darkTheme ? "#64D2FF" : "#0055B3";
    const char *leftOnlyBg = m_darkTheme ? "#163547" : "#D6EAFF";
    const char *rightOnlyFg = m_darkTheme ? "#30D158" : "#187A35";
    const char *rightOnlyBg = m_darkTheme ? "#163B22" : "#D5F5DF";

    QString out;
    out.reserve(384);
    for (int base = 0; base < 16; base += m_groupSize) {
        if (base == 8) {
            out.append(m_groupSize == 4 ? QStringLiteral("&#160;&#160;&#160;")
                                        : QStringLiteral("&#160;&#160;"));
        } else if (base > 0) {
            out.append(m_groupSize == 4 ? QStringLiteral("&#160;&#160;")
                                        : QStringLiteral("&#160;"));
        }

        // Only emit <span> tags on differing or missing bytes; normal bytes inherit QML Text.color
        for (int k = 0; k < m_groupSize; ++k) {
            const int i = (m_groupSize > 1 && m_littleEndian)
                              ? (base + m_groupSize - 1 - k)
                              : (base + k);
            const quint16 bit = static_cast<quint16>(1u << i);
            const bool ownPresent = (ownMask & bit) != 0;
            const bool otherPresent = (otherMask & bit) != 0;
            const bool isDiff = (row.diffMask & bit) != 0;

            if (!ownPresent) {
                out.append(QStringLiteral("<span style=\"color:%1;\">--</span>").arg(QLatin1String(missingFg)));
            } else if (!isDiff) {
                out.append(byteHex(bytes[i]));
            } else if (ownPresent && otherPresent) {
                out.append(QStringLiteral("<span style=\"color:%1;background-color:%2;font-weight:700;\">%3</span>")
                               .arg(QLatin1String(modFg), QLatin1String(modBg), byteHex(bytes[i])));
            } else if (isLeft) {
                out.append(QStringLiteral("<span style=\"color:%1;background-color:%2;font-weight:700;\">%3</span>")
                               .arg(QLatin1String(leftOnlyFg), QLatin1String(leftOnlyBg), byteHex(bytes[i])));
            } else {
                out.append(QStringLiteral("<span style=\"color:%1;background-color:%2;font-weight:700;\">%3</span>")
                               .arg(QLatin1String(rightOnlyFg), QLatin1String(rightOnlyBg), byteHex(bytes[i])));
            }
        }
    }
    return out;
}

QString FirmwareDiffModel::formatAsciiHtml(const DiffRow &row, bool isLeft) const
{
    const quint8 *bytes = isLeft ? row.leftBytes : row.rightBytes;
    const quint16 ownMask = isLeft ? row.leftMask : row.rightMask;
    const quint16 otherMask = isLeft ? row.rightMask : row.leftMask;

    // Fast path for identical rows (paired with Text.PlainText in QML — zero HTML parsing!)
    if (row.diffMask == 0) {
        QString plain;
        plain.reserve(16);
        for (int i = 0; i < 16; ++i) {
            const quint16 bit = static_cast<quint16>(1u << i);
            if ((ownMask & bit) == 0) {
                plain.append(QLatin1Char(' '));
            } else {
                const unsigned char c = bytes[i];
                plain.append((c >= 0x20 && c <= 0x7E) ? QLatin1Char(static_cast<char>(c)) : QLatin1Char('.'));
            }
        }
        return plain;
    }

    const char *modFg      = m_darkTheme ? "#FF6961" : "#D70015";
    const char *leftOnlyFg = m_darkTheme ? "#64D2FF" : "#0055B3";
    const char *rightOnlyFg = m_darkTheme ? "#30D158" : "#187A35";

    QString out;
    out.reserve(192);
    for (int i = 0; i < 16; ++i) {
        const quint16 bit = static_cast<quint16>(1u << i);
        const bool ownPresent = (ownMask & bit) != 0;
        const bool otherPresent = (otherMask & bit) != 0;
        const bool isDiff = (row.diffMask & bit) != 0;

        if (!ownPresent) {
            out.append(QStringLiteral("&#160;"));
        } else {
            const QString ch = escapeHtmlChar(static_cast<char>(bytes[i]));
            if (!isDiff) {
                out.append(ch);
            } else if (otherPresent) {
                out.append(QStringLiteral("<font color=\"%1\"><b>%2</b></font>").arg(QLatin1String(modFg), ch));
            } else if (isLeft) {
                out.append(QStringLiteral("<font color=\"%1\"><b>%2</b></font>").arg(QLatin1String(leftOnlyFg), ch));
            } else {
                out.append(QStringLiteral("<font color=\"%1\"><b>%2</b></font>").arg(QLatin1String(rightOnlyFg), ch));
            }
        }
    }
    return out;
}

FirmwareDiffModel::ReportSnapshot FirmwareDiffModel::takeReportSnapshot() const
{
    ReportSnapshot snap;
    snap.rows = m_rows;
    snap.rows.detach();
    snap.groupSize = m_groupSize;
    snap.littleEndian = m_littleEndian;
    return snap;
}

QByteArray FirmwareDiffModel::buildTextReport(const QString &leftLabel,
                                              const QString &rightLabel,
                                              const FirmwareDiffStats &stats) const
{
    return buildTextReportFromSnapshot(takeReportSnapshot(), leftLabel, rightLabel, stats);
}

QByteArray FirmwareDiffModel::buildTextReportFromSnapshot(const ReportSnapshot &snap,
                                                          const QString &leftLabel,
                                                          const QString &rightLabel,
                                                          const FirmwareDiffStats &stats)
{
    QByteArray out;
    out.reserve(4096 + static_cast<qsizetype>(stats.diffRows) * 140);
    const QString fmtTag = QStringLiteral("%1B %2").arg(snap.groupSize).arg(snap.littleEndian ? QStringLiteral("LE") : QStringLiteral("BE"));
    out.append("=== EmbStation (Embedded Workstation) MCU Firmware Diff Report ===\n");
    out.append(QStringLiteral("File A: %1\nFile B: %2\n").arg(leftLabel, rightLabel).toUtf8());
    out.append(QStringLiteral("Compared Bytes: %1 | Identical: %2 (%3%) | Modified: %4 | A-Only: %5 | B-Only: %6 | Diff Blocks: %7\n")
                   .arg(stats.comparedBytes)
                   .arg(stats.sameBytes)
                   .arg(QString::number(stats.identicalPercent, 'f', 2))
                   .arg(stats.modifiedBytes)
                   .arg(stats.leftOnlyBytes)
                   .arg(stats.rightOnlyBytes)
                   .arg(stats.diffBlocks)
                   .toUtf8());
    out.append(QStringLiteral("Display Format: %1\n").arg(fmtTag).toUtf8());
    out.append("--------------------------------------------------------------------------------------------------------\n");
    out.append(QStringLiteral("Address    | Kind       | File A (%1)                                     | File B (%1)\n").arg(fmtTag).toUtf8());
    out.append("--------------------------------------------------------------------------------------------------------\n");

    for (const DiffRow &r : snap.rows) {
        if (r.diffMask == 0)
            continue;
        QStringList lh;
        QStringList rh;
        for (int base = 0; base < 16; base += snap.groupSize) {
            lh << formatWordPlain(r.leftBytes, r.leftMask, base, snap.groupSize, snap.littleEndian);
            rh << formatWordPlain(r.rightBytes, r.rightMask, base, snap.groupSize, snap.littleEndian);
        }
        out.append(QStringLiteral("0x%1 | %2 | %3 | %4\n")
                       .arg(r.address, 8, 16, QLatin1Char('0')).toUpper()
                       .arg(kindToString(r.kind).leftJustified(10, QLatin1Char(' ')))
                       .arg(lh.join(QLatin1Char(' ')).leftJustified(47, QLatin1Char(' ')))
                       .arg(rh.join(QLatin1Char(' ')))
                       .toUtf8());
    }
    return out;
}

QByteArray FirmwareDiffModel::buildCsvReport() const
{
    return buildCsvReportFromSnapshot(takeReportSnapshot());
}

QByteArray FirmwareDiffModel::buildCsvReportFromSnapshot(const ReportSnapshot &snap)
{
    static constexpr char kHex[] = "0123456789ABCDEF";
    QByteArray out;
    out.reserve(65536);
    out.append("Address,Kind,FileA_Byte,FileB_Byte\n");
    for (const DiffRow &r : snap.rows) {
        if (r.diffMask == 0)
            continue;
        for (int i = 0; i < 16; ++i) {
            const quint16 bit = static_cast<quint16>(1u << i);
            if ((r.diffMask & bit) == 0)
                continue;
            const bool lp = (r.leftMask & bit) != 0;
            const bool rp = (r.rightMask & bit) != 0;
            const quint32 a = r.address + static_cast<quint32>(i);
            char addrBuf[11] = {
                '0', 'x',
                kHex[(a >> 28) & 0xFu], kHex[(a >> 24) & 0xFu],
                kHex[(a >> 20) & 0xFu], kHex[(a >> 16) & 0xFu],
                kHex[(a >> 12) & 0xFu], kHex[(a >> 8) & 0xFu],
                kHex[(a >> 4) & 0xFu],  kHex[a & 0xFu], ','
            };
            out.append(addrBuf, 11);
            if (lp && rp)
                out.append("MODIFIED,");
            else if (lp)
                out.append("LEFT_ONLY,");
            else
                out.append("RIGHT_ONLY,");
            if (lp) {
                const quint8 b = r.leftBytes[i];
                const char hb[4] = { '0', 'x', kHex[(b >> 4) & 0xFu], kHex[b & 0xFu] };
                out.append(hb, 4);
            }
            out.append(',');
            if (rp) {
                const quint8 b = r.rightBytes[i];
                const char hb[4] = { '0', 'x', kHex[(b >> 4) & 0xFu], kHex[b & 0xFu] };
                out.append(hb, 4);
            }
            out.append('\n');
        }
    }
    return out;
}
