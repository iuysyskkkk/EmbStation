#ifndef TELEMETRYSOURCE_H
#define TELEMETRYSOURCE_H

#include "TelemetryProtocol.h"
#include "transport/ITransportSource.h"
#include "transport/JLinkSessionHub.h"
#include "transport/StreamTransports.h"
#include "transport/UsbTransports.h"

#include <QTimer>

// Built-in Multi-Stream Motor FOC + Logic/FSM Simulator (Wave Scope specific)
// In EmbPlot mode emits Stream 0 (250 Hz analog FOC batch) + Stream 1 (event-driven Hall/PWM/FSM logic) + Markers.
class MotorSimTelemetrySource : public ITelemetrySource
{
    Q_OBJECT
public:
    explicit MotorSimTelemetrySource(QObject *parent = nullptr);
    ~MotorSimTelemetrySource() override;

    QString sourceType() const override { return QStringLiteral("Motor FOC Sim"); }
    bool isConnected() const override { return m_running; }
    QString endpointSummary() const override;
    bool open(const QVariantMap &params, QString *errorOut) override;
    void close() override;
    bool sendBytes(const QByteArray &data, QString *errorOut) override;

    void setProtocolId(const QString &protoId) { m_protocolId = protoId; }

private slots:
    void onTick();

private:
    void emitEmbPlotSchemas();
    uint8_t computeHallBits(double elecAngleRad, bool pwmOn) const;
    uint8_t computeFsmState() const;

    QTimer m_timer;
    bool m_running = false;
    QString m_protocolId = QStringLiteral("embplot");
    uint16_t m_seq = 0;
    double m_t = 0.0;
    double m_elecAngle = 0.0;
    double m_targetRpm = 1500.0;
    double m_actualRpm = 0.0;
    double m_kp = 0.08;
    double m_loadTorque = 1.2;
    double m_tempC = 38.0;
    uint8_t m_lastDioBits = 0xFF;
    uint8_t m_lastFsmState = 0xFF;
};

#endif // TELEMETRYSOURCE_H
