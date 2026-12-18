#include "TelemetrySource.h"

#include <QRegularExpression>
#include <cmath>

namespace {
constexpr double kTwoPi = 6.28318530717958647692;
}

// ── Built-in Multi-Stream Motor FOC + Logic/FSM Simulator ─────────────
MotorSimTelemetrySource::MotorSimTelemetrySource(QObject *parent)
    : ITelemetrySource(parent)
{
    m_timer.setInterval(20); // 50 Hz timer emitting 5 samples/tick = 250 Hz FOC stream
    connect(&m_timer, &QTimer::timeout, this, &MotorSimTelemetrySource::onTick);
}

MotorSimTelemetrySource::~MotorSimTelemetrySource()
{
    close();
}

QString MotorSimTelemetrySource::endpointSummary() const
{
    return (m_protocolId == QStringLiteral("embplot"))
               ? QStringLiteral("Motor FOC Sim · 2 Streams (Analog + Logic)")
               : QStringLiteral("Motor FOC Sim · 250 Hz");
}

void MotorSimTelemetrySource::emitEmbPlotSchemas()
{
    static const QByteArray kAnalogSchema = QByteArrayLiteral(
        "{\"name\":\"FOC_Fast\",\"mode\":\"periodic\",\"fs\":250,\"ch\":["
        "{\"n\":\"Id\",\"kind\":\"analog\",\"t\":\"f32\",\"u\":\"A\",\"g\":\"Current (A)\",\"c\":\"#0071E3\"},"
        "{\"n\":\"Iq\",\"kind\":\"analog\",\"t\":\"f32\",\"u\":\"A\",\"g\":\"Current (A)\",\"c\":\"#30D158\"},"
        "{\"n\":\"Target_RPM\",\"kind\":\"analog\",\"t\":\"f32\",\"u\":\"rpm\",\"g\":\"Speed (RPM)\",\"c\":\"#FF9F0A\"},"
        "{\"n\":\"Speed_RPM\",\"kind\":\"analog\",\"t\":\"f32\",\"u\":\"rpm\",\"g\":\"Speed (RPM)\",\"c\":\"#BF5AF2\"},"
        "{\"n\":\"Vbus_V\",\"kind\":\"analog\",\"t\":\"f32\",\"u\":\"V\",\"g\":\"Bus & Temp\",\"c\":\"#64D2FF\"},"
        "{\"n\":\"Temp_C\",\"kind\":\"analog\",\"t\":\"f32\",\"u\":\"C\",\"g\":\"Bus & Temp\",\"c\":\"#FF453A\"}"
        "]}");

    static const QByteArray kLogicSchema = QByteArrayLiteral(
        "{\"name\":\"Motor_Logic\",\"mode\":\"event\",\"ch\":["
        "{\"n\":\"Hall_A\",\"kind\":\"logic\",\"t\":\"u8\",\"byte\":0,\"bit\":0,\"g\":\"Logic & FSM\",\"c\":\"#0071E3\"},"
        "{\"n\":\"Hall_B\",\"kind\":\"logic\",\"t\":\"u8\",\"byte\":0,\"bit\":1,\"g\":\"Logic & FSM\",\"c\":\"#30D158\"},"
        "{\"n\":\"Hall_C\",\"kind\":\"logic\",\"t\":\"u8\",\"byte\":0,\"bit\":2,\"g\":\"Logic & FSM\",\"c\":\"#FF9F0A\"},"
        "{\"n\":\"PWM_EN\",\"kind\":\"logic\",\"t\":\"u8\",\"byte\":0,\"bit\":3,\"g\":\"Logic & FSM\",\"c\":\"#FF375F\"},"
        "{\"n\":\"FSM\",\"kind\":\"state\",\"t\":\"u8\",\"byte\":1,\"g\":\"Logic & FSM\",\"c\":\"#5E5CE6\","
        "\"map\":{\"0\":\"IDLE\",\"1\":\"ACCEL\",\"2\":\"RUN\",\"3\":\"BRAKE\"}}"
        "]}");

    QByteArray initFrames;
    initFrames.append(EmbPlotCodec::encodeSchema(0, kAnalogSchema, m_seq++, true));
    initFrames.append(EmbPlotCodec::encodeSchema(1, kLogicSchema, m_seq++, true));
    initFrames.append(EmbPlotCodec::encodeMarker(QStringLiteral("FOC Start (1500 RPM)"), 0, true, 0, false, m_seq++, true));
    emit bytesReceived(initFrames);
}

uint8_t MotorSimTelemetrySource::computeHallBits(double elecAngleRad, bool pwmOn) const
{
    double deg = std::fmod(elecAngleRad * 180.0 / 3.14159265358979323846, 360.0);
    if (deg < 0.0)
        deg += 360.0;
    uint8_t bits = 0;
    if (deg < 180.0) bits |= (1u << 0);
    if (deg >= 120.0 && deg < 300.0) bits |= (1u << 1);
    if (deg >= 240.0 || deg < 60.0) bits |= (1u << 2);
    if (pwmOn) bits |= (1u << 3);
    return bits;
}

uint8_t MotorSimTelemetrySource::computeFsmState() const
{
    if (std::abs(m_targetRpm) < 1.0 && std::abs(m_actualRpm) < 25.0)
        return 0; // IDLE
    if (std::abs(m_targetRpm) < 1.0 && std::abs(m_actualRpm) >= 25.0)
        return 3; // BRAKE
    if (std::abs(m_targetRpm - m_actualRpm) > 80.0)
        return 1; // ACCEL
    return 2;     // RUN
}

bool MotorSimTelemetrySource::open(const QVariantMap &params, QString *errorOut)
{
    Q_UNUSED(errorOut)
    const QString protoHint = params.value(QStringLiteral("protocol")).toString().trimmed().toLower();
    if (protoHint.contains(QStringLiteral("csv")) || protoHint.contains(QStringLiteral("text")))
        m_protocolId = QStringLiteral("csv");
    else if (protoHint.contains(QStringLiteral("float")))
        m_protocolId = QStringLiteral("justfloat");
    else
        m_protocolId = QStringLiteral("embplot");

    m_seq = 0;
    m_t = 0.0;
    m_elecAngle = 0.0;
    m_actualRpm = 0.0;
    m_targetRpm = 1500.0;
    m_kp = 0.08;
    m_loadTorque = 1.2;
    m_tempC = 38.0;
    m_lastDioBits = 0xFF;
    m_lastFsmState = 0xFF;
    m_running = true;
    emit connectedChanged(true);

    if (m_protocolId == QStringLiteral("embplot"))
        emitEmbPlotSchemas();

    m_timer.start();
    return true;
}

void MotorSimTelemetrySource::close()
{
    if (m_running) {
        m_timer.stop();
        m_running = false;
        emit connectedChanged(false);
    }
}

bool MotorSimTelemetrySource::sendBytes(const QByteArray &data, QString *errorOut)
{
    if (!m_running) {
        if (errorOut) *errorOut = QStringLiteral("Simulator is not running");
        return false;
    }
    const QString cmd = QString::fromUtf8(data).trimmed();
    static const QRegularExpression kSpeedRe(QStringLiteral("SPEED\\s*[=:]\\s*(-?[0-9]+(?:\\.[0-9]+)?)"),
                                             QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression kKpRe(QStringLiteral("KP\\s*[=:]\\s*([0-9]+(?:\\.[0-9]+)?)"),
                                          QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression kLoadRe(QStringLiteral("LOAD\\s*[=:]\\s*([0-9]+(?:\\.[0-9]+)?)"),
                                            QRegularExpression::CaseInsensitiveOption);

    QString markerText;
    uint8_t markerLevel = 0;

    auto m = kSpeedRe.match(cmd);
    if (m.hasMatch()) {
        m_targetRpm = qBound(-6000.0, m.captured(1).toDouble(), 6000.0);
        markerText = QStringLiteral("Target -> %1 RPM").arg(m_targetRpm, 0, 'f', 0);
    }
    m = kKpRe.match(cmd);
    if (m.hasMatch()) {
        m_kp = qBound(0.01, m.captured(1).toDouble(), 1.0);
        markerText = QStringLiteral("Kp -> %1").arg(m_kp, 0, 'f', 3);
    }
    m = kLoadRe.match(cmd);
    if (m.hasMatch()) {
        m_loadTorque = qBound(0.0, m.captured(1).toDouble(), 10.0);
        markerText = QStringLiteral("Load -> %1 Nm").arg(m_loadTorque, 0, 'f', 2);
    }
    if (cmd.compare(QStringLiteral("STOP"), Qt::CaseInsensitive) == 0) {
        m_targetRpm = 0.0;
        markerText = QStringLiteral("Motor STOP");
        markerLevel = 1;
    }

    if (!markerText.isEmpty() && m_protocolId == QStringLiteral("embplot")) {
        const uint64_t tsUs = static_cast<uint64_t>(m_t * 1e6);
        emit bytesReceived(EmbPlotCodec::encodeMarker(markerText, markerLevel, true, tsUs, false, m_seq++, true));
    }
    return true;
}

void MotorSimTelemetrySource::onTick()
{
    QByteArray batch;
    constexpr int kSamplesPerTick = 5;
    constexpr double kDt = 0.004;
    constexpr uint32_t kDtUs = 4000;

    QVector<float> embUniformVals;
    QVector<uint64_t> logicTimestamps;
    QVector<QByteArray> logicRecords;
    const uint64_t t0Us = static_cast<uint64_t>((m_t + kDt) * 1e6);

    if (m_protocolId == QStringLiteral("embplot"))
        embUniformVals.reserve(kSamplesPerTick * 6);

    for (int s = 0; s < kSamplesPerTick; ++s) {
        m_t += kDt;
        const double err = m_targetRpm - m_actualRpm;
        const double iq = qBound(-25.0, err * m_kp * 0.25 + m_loadTorque * 2.2 + 0.35 * std::sin(m_t * 18.0), 25.0);
        const double id = 0.15 * std::cos(m_t * 24.0) + 0.04 * std::sin(m_t * 63.0);
        m_actualRpm += (iq - m_loadTorque * 2.15) * 42.0 * kDt;
        const double vbus = 24.0 - std::abs(iq) * 0.045 + 0.06 * std::sin(m_t * 31.0);
        m_tempC = 38.0 + std::abs(iq) * 0.65 + 0.2 * std::sin(m_t * 1.5);
        m_elecAngle = std::fmod(m_elecAngle + (m_actualRpm / 600.0) * kTwoPi * kDt, kTwoPi);

        if (m_protocolId == QStringLiteral("csv")) {
            batch.append(QStringLiteral("Id:%1,Iq:%2,Target_RPM:%3,Speed_RPM:%4,Vbus_V:%5,Temp_C:%6\n")
                             .arg(id, 0, 'f', 3)
                             .arg(iq, 0, 'f', 3)
                             .arg(m_targetRpm, 0, 'f', 1)
                             .arg(m_actualRpm, 0, 'f', 1)
                             .arg(vbus, 0, 'f', 2)
                             .arg(m_tempC, 0, 'f', 2)
                             .toLatin1());
        } else if (m_protocolId == QStringLiteral("justfloat")) {
            batch.append(JustFloatCodec::encodeJustFloat({
                static_cast<float>(id), static_cast<float>(iq),
                static_cast<float>(m_targetRpm), static_cast<float>(m_actualRpm),
                static_cast<float>(vbus), static_cast<float>(m_tempC)
            }));
        } else {
            embUniformVals.push_back(static_cast<float>(id));
            embUniformVals.push_back(static_cast<float>(iq));
            embUniformVals.push_back(static_cast<float>(m_targetRpm));
            embUniformVals.push_back(static_cast<float>(m_actualRpm));
            embUniformVals.push_back(static_cast<float>(vbus));
            embUniformVals.push_back(static_cast<float>(m_tempC));

            const uint8_t fsm = computeFsmState();
            const uint8_t dio = computeHallBits(m_elecAngle, fsm != 0);
            if (dio != m_lastDioBits || fsm != m_lastFsmState) {
                m_lastDioBits = dio;
                m_lastFsmState = fsm;
                logicTimestamps.push_back(static_cast<uint64_t>(m_t * 1e6));
                QByteArray rec(2, '\0');
                rec[0] = static_cast<char>(dio);
                rec[1] = static_cast<char>(fsm);
                logicRecords.push_back(rec);
            }
        }
    }

    if (m_protocolId == QStringLiteral("embplot")) {
        batch.append(EmbPlotCodec::encodeUniformFloat32(
            0, embUniformVals, 6, kSamplesPerTick, true, t0Us, kDtUs, false, m_seq++, true));
        if (!logicRecords.isEmpty()) {
            batch.append(EmbPlotCodec::encodeMixedEvent(
                1, logicTimestamps, logicRecords, 2, false, m_seq++, true));
        }
    }

    emit bytesReceived(batch);
}
