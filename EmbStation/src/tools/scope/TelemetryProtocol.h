#ifndef TELEMETRYPROTOCOL_H
#define TELEMETRYPROTOCOL_H

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVector>

struct TelemetrySample {
    double timestampSec = 0.0;
    QVector<double> values;
    QStringList channelNames; // Optional: populated when protocol includes named keys (e.g. "Id:1.2,Iq:3.4")
};

class TelemetryProtocolParser
{
public:
    enum class Protocol {
        AutoTextCsv,   // Line-based CSV or Key:Value ("1.2,3.4\n" or "Id:1.2,Iq:3.4\n")
        JustFloat,     // VOFA+ compatible little-endian float32[N] + tail 00 00 80 7F
        EmbFrame       // EmbStation framed binary: AA 55 | Type(1B) | Count(1B) | Payload | CRC16-Modbus(2B LE)
    };

    explicit TelemetryProtocolParser(Protocol proto = Protocol::AutoTextCsv);

    Protocol protocol() const { return m_protocol; }
    void setProtocol(Protocol proto);
    void reset();

    static Protocol parseProtocolName(const QString &name);
    static QString protocolToName(Protocol proto);
    static QString protocolSpecSummary(Protocol proto);

    // Feed arbitrary raw bytes from UART / USB-CDC / J-Link RTT TCP / UDP; returns newly decoded frames.
    QVector<TelemetrySample> feed(const QByteArray &chunk, double nowSec);

    // Build an EmbFrame binary packet (useful for unit tests, simulator, and firmware reference)
    static QByteArray encodeEmbFrameFloat32(const QVector<float> &values);
    static QByteArray encodeJustFloat(const QVector<float> &values);

    quint64 decodedFrames() const { return m_decodedFrames; }
    quint64 crcErrors() const { return m_crcErrors; }

private:
    void parseTextLines(double nowSec, QVector<TelemetrySample> &out);
    void parseJustFloat(double nowSec, QVector<TelemetrySample> &out);
    void parseEmbFrames(double nowSec, QVector<TelemetrySample> &out);

    Protocol m_protocol = Protocol::AutoTextCsv;
    QByteArray m_buffer;
    quint64 m_decodedFrames = 0;
    quint64 m_crcErrors = 0;
};

#endif // TELEMETRYPROTOCOL_H
