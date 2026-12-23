#ifndef FIRMWAREIMAGE_H
#define FIRMWAREIMAGE_H

#include <QByteArray>
#include <QString>
#include <QVector>
#include <QtGlobal>

class FirmwareImage
{
public:
    enum class Format {
        Auto,
        Bin,
        IntelHex,
        MotorolaSrec
    };

    struct Segment {
        quint32 baseAddress = 0;
        QByteArray data;

        quint64 endAddress() const { return static_cast<quint64>(baseAddress) + static_cast<quint64>(data.size()); }
    };

    struct LoadResult {
        bool ok = false;
        QString error;
        Format detectedFormat = Format::Bin;
        QString formatName;
        int warningCount = 0;
    };

    FirmwareImage() = default;

    void clear();
    bool isEmpty() const { return m_segments.isEmpty(); }

    LoadResult loadFromFile(const QString &filePath, Format formatHint, quint32 binBaseAddress);
    LoadResult loadFromBytes(const QByteArray &raw, Format formatHint, quint32 binBaseAddress,
                             const QString &fileNameHint = QString());

    const QVector<Segment> &segments() const { return m_segments; }
    int segmentCount() const { return m_segments.size(); }
    quint32 minAddress() const { return m_minAddress; }
    quint32 maxAddress() const { return m_maxAddress; }
    quint64 totalBytes() const { return m_totalBytes; }
    quint32 crc32() const { return m_crc32; }
    QString sha256Hex() const { return m_sha256Hex; }
    QString formatName() const { return m_formatName; }
    Format detectedFormat() const { return m_detectedFormat; }
    QString filePath() const { return m_filePath; }
    qint64 fileSize() const { return m_fileSize; }

    // Fast lookup via binary search on sorted non-overlapping segments.
    bool byteAt(quint32 address, quint8 *outByte) const;
    // Collects all 16-byte-aligned row base addresses covered by this image.
    void collectAlignedRows(QVector<quint32> &outRows) const;

    // In-memory editing & cross-image synchronization
    void setByte(quint32 address, quint8 value);
    void setBytes(quint32 address, const QByteArray &bytes);
    void removeRange(quint32 startAddr, quint32 endAddrInclusive);
    void copyRangeFrom(const FirmwareImage &src, quint32 startAddr, quint32 endAddrInclusive);
    void copyAllFrom(const FirmwareImage &src);

    // Lossless serialization back to MCU firmware formats
    bool serialize(Format fmt, QByteArray *outBytes, QString *outError = nullptr,
                   quint32 binBaseAddress = 0, quint8 fillByte = 0xFF) const;
    bool serializeToBin(QByteArray *outBytes, QString *outError = nullptr,
                        quint32 baseAddress = 0, quint8 fillByte = 0xFF) const;
    QByteArray serializeToIntelHex() const;
    QByteArray serializeToSrec() const;

    static bool parseHexAddress(const QString &text, quint32 *outAddress);
    static bool parseHexByteString(const QString &hexText, QByteArray *outBytes, QString *outError = nullptr);
    static QString formatAddress(quint32 address);
    static Format parseFormatName(const QString &name);
    static QString formatToString(Format fmt);

private:
    LoadResult parseIntelHex(const QByteArray &raw);
    LoadResult parseMotorolaSrec(const QByteArray &raw);
    LoadResult parseBin(const QByteArray &raw, quint32 baseAddress);

    void addChunk(quint32 address, const char *bytes, int len);
    void eraseRangeNoFinalize(quint32 startAddr, quint32 endAddrInclusive);
    void finalizeSegments();

    static Format detectFormat(const QByteArray &raw, const QString &fileNameHint);

    QVector<Segment> m_segments;
    quint32 m_minAddress = 0;
    quint32 m_maxAddress = 0;
    quint64 m_totalBytes = 0;
    quint32 m_crc32 = 0;
    QString m_sha256Hex;
    QString m_formatName;
    Format m_detectedFormat = Format::Bin;
    QString m_filePath;
    qint64 m_fileSize = 0;
};

#endif // FIRMWAREIMAGE_H
