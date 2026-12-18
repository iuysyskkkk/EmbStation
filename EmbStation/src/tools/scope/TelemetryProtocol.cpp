#include "TelemetryProtocol.h"

#include "core/ProtocolUtils.h"

#include <cmath>
#include <cstring>

namespace {
constexpr int kMaxBufferSize = 256 * 1024;

inline float readFloatLE(const char *p)
{
    quint32 u = static_cast<quint8>(p[0])
              | (static_cast<quint32>(static_cast<quint8>(p[1])) << 8)
              | (static_cast<quint32>(static_cast<quint8>(p[2])) << 16)
              | (static_cast<quint32>(static_cast<quint8>(p[3])) << 24);
    float f = 0.0f;
    std::memcpy(&f, &u, sizeof(float));
    return f;
}

inline qint16 readInt16LE(const char *p)
{
    const quint16 u = static_cast<quint8>(p[0]) | (static_cast<quint16>(static_cast<quint8>(p[1])) << 8);
    return static_cast<qint16>(u);
}

inline qint32 readInt32LE(const char *p)
{
    const quint32 u = static_cast<quint8>(p[0])
                    | (static_cast<quint32>(static_cast<quint8>(p[1])) << 8)
                    | (static_cast<quint32>(static_cast<quint8>(p[2])) << 16)
                    | (static_cast<quint32>(static_cast<quint8>(p[3])) << 24);
    return static_cast<qint32>(u);
}
} // namespace

TelemetryProtocolParser::TelemetryProtocolParser(Protocol proto)
    : m_protocol(proto)
{
}

void TelemetryProtocolParser::setProtocol(Protocol proto)
{
    if (m_protocol != proto) {
        m_protocol = proto;
        reset();
    }
}

void TelemetryProtocolParser::reset()
{
    m_buffer.clear();
    m_decodedFrames = 0;
    m_crcErrors = 0;
}

TelemetryProtocolParser::Protocol TelemetryProtocolParser::parseProtocolName(const QString &name)
{
    const QString u = name.trimmed().toUpper();
    if (u.contains(QStringLiteral("JUSTFLOAT")) || u.contains(QStringLiteral("FLOAT")))
        return Protocol::JustFloat;
    if (u.contains(QStringLiteral("EMBFRAME")) || u.contains(QStringLiteral("CRC")) || u.contains(QStringLiteral("BINARY")))
        return Protocol::EmbFrame;
    return Protocol::AutoTextCsv;
}

QString TelemetryProtocolParser::protocolToName(Protocol proto)
{
    switch (proto) {
    case Protocol::JustFloat:   return QStringLiteral("JustFloat");
    case Protocol::EmbFrame:    return QStringLiteral("EmbFrame (CRC16)");
    case Protocol::AutoTextCsv:
    default:                    return QStringLiteral("CSV / Key:Val");
    }
}

QString TelemetryProtocolParser::protocolSpecSummary(Protocol proto)
{
    switch (proto) {
    case Protocol::JustFloat:
        return QStringLiteral("JustFloat: float32[N] LE + tail [00 00 80 7F] (VOFA+ compatible)");
    case Protocol::EmbFrame:
        return QStringLiteral("EmbFrame: [AA 55] [Type: 01=f32,02=i16,03=i32] [Count: 1..32] [Payload LE] [CRC16-Modbus LE]");
    case Protocol::AutoTextCsv:
    default:
        return QStringLiteral("Text Line: \"1.25, 3.40, 1500\\n\" or \"Id:1.25, Iq:3.40, Speed:1500\\n\"");
    }
}

QVector<TelemetrySample> TelemetryProtocolParser::feed(const QByteArray &chunk, double nowSec)
{
    QVector<TelemetrySample> out;
    if (chunk.isEmpty())
        return out;

    m_buffer.append(chunk);
    if (m_buffer.size() > kMaxBufferSize)
        m_buffer.remove(0, m_buffer.size() - kMaxBufferSize);

    switch (m_protocol) {
    case Protocol::AutoTextCsv:
        parseTextLines(nowSec, out);
        break;
    case Protocol::JustFloat:
        parseJustFloat(nowSec, out);
        break;
    case Protocol::EmbFrame:
        parseEmbFrames(nowSec, out);
        break;
    }

    // Spread timestamps evenly across a burst so sub-millisecond frames don't collapse onto one X
    if (out.size() > 1) {
        const double step = 0.0005; // 0.5 ms synthetic spacing within a single read burst
        const double start = nowSec - step * static_cast<double>(out.size() - 1);
        for (int i = 0; i < out.size(); ++i)
            out[i].timestampSec = start + step * static_cast<double>(i);
    }

    return out;
}

void TelemetryProtocolParser::parseTextLines(double nowSec, QVector<TelemetrySample> &out)
{
    int searchFrom = 0;
    while (true) {
        const int nl = m_buffer.indexOf('\n', searchFrom);
        if (nl < 0)
            break;

        const QByteArray rawLine = m_buffer.mid(searchFrom, nl - searchFrom).trimmed();
        searchFrom = nl + 1;
        if (rawLine.isEmpty())
            continue;

        QString line = QString::fromUtf8(rawLine);
        // Handle VOFA+ FireWater optional prefix "tag:1.0,2.0,3.0"
        // Distinguish "Id:1.2,Iq:3.4" (each token has ':') vs "motor:1.2,3.4" (only first token has ':' followed by comma list)
        const QStringList tokens = line.split(QLatin1Char(','), Qt::SkipEmptyParts);
        TelemetrySample sample;
        sample.timestampSec = nowSec;
        bool hasAnyNames = false;

        for (int i = 0; i < tokens.size(); ++i) {
            QString tok = tokens.at(i).trimmed();
            if (tok.isEmpty())
                continue;

            QString name;
            QString valStr = tok;
            const int sepIdx = tok.indexOf(QLatin1Char(':'));
            const int eqIdx = tok.indexOf(QLatin1Char('='));
            const int keySep = (sepIdx >= 0 && eqIdx >= 0) ? qMin(sepIdx, eqIdx) : qMax(sepIdx, eqIdx);

            if (keySep > 0) {
                const QString maybeKey = tok.left(keySep).trimmed();
                const QString maybeVal = tok.mid(keySep + 1).trimmed();
                bool okVal = false;
                const double v = maybeVal.toDouble(&okVal);
                if (okVal && std::isfinite(v)) {
                    // If only token 0 has ':' and there are more plain numeric tokens, check if it's FireWater prefix "d:1,2,3"
                    if (i == 0 && tokens.size() > 1 && !tokens.at(1).contains(QLatin1Char(':')) && !tokens.at(1).contains(QLatin1Char('='))) {
                        // FireWater prefix ignored as channel name unless single-channel
                        sample.values.push_back(v);
                        sample.channelNames.push_back(QString());
                    } else {
                        name = maybeKey;
                        hasAnyNames = true;
                        sample.values.push_back(v);
                        sample.channelNames.push_back(name);
                    }
                    continue;
                }
            }

            // Also support whitespace/tab-separated numeric lines if no commas
            if (tokens.size() == 1 && (tok.contains(QLatin1Char(' ')) || tok.contains(QLatin1Char('\t')))) {
                const QStringList wsTokens = tok.split(QLatin1Char(' '), Qt::SkipEmptyParts);
                for (const QString &wt : wsTokens) {
                    bool okNum = false;
                    const double v = wt.trimmed().toDouble(&okNum);
                    if (okNum && std::isfinite(v))
                        sample.values.push_back(v);
                }
                break;
            }

            bool okNum = false;
            const double v = valStr.toDouble(&okNum);
            if (okNum && std::isfinite(v)) {
                sample.values.push_back(v);
                sample.channelNames.push_back(QString());
            }
        }

        if (!hasAnyNames)
            sample.channelNames.clear();

        if (!sample.values.isEmpty()) {
            ++m_decodedFrames;
            out.push_back(std::move(sample));
        }
    }

    if (searchFrom > 0)
        m_buffer.remove(0, searchFrom);
}

void TelemetryProtocolParser::parseJustFloat(double nowSec, QVector<TelemetrySample> &out)
{
    static const QByteArray kTail = QByteArray::fromHex("0000807F");
    int pos = 0;
    while (true) {
        const int tailIdx = m_buffer.indexOf(kTail, pos);
        if (tailIdx < 0)
            break;

        const int frameBytes = tailIdx - pos;
        if (frameBytes > 0 && (frameBytes % 4) == 0 && frameBytes <= 32 * 4) {
            const int chCount = frameBytes / 4;
            TelemetrySample sample;
            sample.timestampSec = nowSec;
            sample.values.reserve(chCount);
            bool allFinite = true;
            for (int c = 0; c < chCount; ++c) {
                const float f = readFloatLE(m_buffer.constData() + pos + c * 4);
                if (!std::isfinite(f)) {
                    allFinite = false;
                    break;
                }
                sample.values.push_back(static_cast<double>(f));
            }
            if (allFinite && !sample.values.isEmpty()) {
                ++m_decodedFrames;
                out.push_back(std::move(sample));
            }
        }
        pos = tailIdx + 4;
    }

    if (pos > 0)
        m_buffer.remove(0, pos);
}

void TelemetryProtocolParser::parseEmbFrames(double nowSec, QVector<TelemetrySample> &out)
{
    // Frame format: [0xAA][0x55][type:1B][count:1B][payload:count*elemSize][crc16_modbus_LE:2B]
    // type: 0x01 = float32 (4B), 0x02 = int16 (2B), 0x03 = int32 (4B)
    int pos = 0;
    const int n = m_buffer.size();
    while (pos + 6 <= n) {
        if (static_cast<quint8>(m_buffer[pos]) != 0xAAu || static_cast<quint8>(m_buffer[pos + 1]) != 0x55u) {
            ++pos;
            continue;
        }

        const quint8 type = static_cast<quint8>(m_buffer[pos + 2]);
        const quint8 count = static_cast<quint8>(m_buffer[pos + 3]);
        int elemSize = 0;
        if (type == 0x01u || type == 0x03u)
            elemSize = 4;
        else if (type == 0x02u)
            elemSize = 2;

        if (elemSize == 0 || count == 0 || count > 32) {
            // Invalid header, advance 1 byte to resync
            ++pos;
            continue;
        }

        const int frameLen = 4 + count * elemSize + 2;
        if (pos + frameLen > n)
            break; // Wait for more bytes

        const QByteArray body = m_buffer.mid(pos, 4 + count * elemSize);
        const quint16 expectedCrc = ProtocolUtils::crc16Modbus(body);
        const quint16 actualCrc = static_cast<quint8>(m_buffer[pos + frameLen - 2])
                                | (static_cast<quint16>(static_cast<quint8>(m_buffer[pos + frameLen - 1])) << 8);
        if (expectedCrc != actualCrc) {
            ++m_crcErrors;
            ++pos; // Resync on next byte
            continue;
        }

        TelemetrySample sample;
        sample.timestampSec = nowSec;
        sample.values.reserve(count);
        const char *payload = m_buffer.constData() + pos + 4;
        bool valid = true;
        for (int c = 0; c < count; ++c) {
            double v = 0.0;
            if (type == 0x01u)
                v = static_cast<double>(readFloatLE(payload + c * 4));
            else if (type == 0x02u)
                v = static_cast<double>(readInt16LE(payload + c * 2));
            else
                v = static_cast<double>(readInt32LE(payload + c * 4));

            if (!std::isfinite(v)) {
                valid = false;
                break;
            }
            sample.values.push_back(v);
        }

        if (valid) {
            ++m_decodedFrames;
            out.push_back(std::move(sample));
        }
        pos += frameLen;
    }

    if (pos > 0)
        m_buffer.remove(0, pos);
}

QByteArray TelemetryProtocolParser::encodeEmbFrameFloat32(const QVector<float> &values)
{
    QByteArray frame;
    const int count = qMin(values.size(), 32);
    frame.reserve(4 + count * 4 + 2);
    frame.append(static_cast<char>(0xAA));
    frame.append(static_cast<char>(0x55));
    frame.append(static_cast<char>(0x01));
    frame.append(static_cast<char>(count));
    for (int i = 0; i < count; ++i) {
        quint32 u = 0;
        std::memcpy(&u, &values[i], sizeof(float));
        frame.append(static_cast<char>(u & 0xFFu));
        frame.append(static_cast<char>((u >> 8) & 0xFFu));
        frame.append(static_cast<char>((u >> 16) & 0xFFu));
        frame.append(static_cast<char>((u >> 24) & 0xFFu));
    }
    const quint16 crc = ProtocolUtils::crc16Modbus(frame);
    frame.append(static_cast<char>(crc & 0xFFu));
    frame.append(static_cast<char>((crc >> 8) & 0xFFu));
    return frame;
}

QByteArray TelemetryProtocolParser::encodeJustFloat(const QVector<float> &values)
{
    QByteArray frame;
    frame.reserve(values.size() * 4 + 4);
    for (float f : values) {
        quint32 u = 0;
        std::memcpy(&u, &f, sizeof(float));
        frame.append(static_cast<char>(u & 0xFFu));
        frame.append(static_cast<char>((u >> 8) & 0xFFu));
        frame.append(static_cast<char>((u >> 16) & 0xFFu));
        frame.append(static_cast<char>((u >> 24) & 0xFFu));
    }
    frame.append(static_cast<char>(0x00));
    frame.append(static_cast<char>(0x00));
    frame.append(static_cast<char>(0x80));
    frame.append(static_cast<char>(0x7F));
    return frame;
}
