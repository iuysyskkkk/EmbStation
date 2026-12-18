#ifndef SCOPEVIEWMODEL_H
#define SCOPEVIEWMODEL_H

#include "ScopeDataStore.h"
#include "TelemetryProtocol.h"
#include "TelemetrySource.h"
#include "core/ClipboardHelper.h"
#include "core/ExportService.h"

#include <QElapsedTimer>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

class ScopeViewModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QObject *store READ store CONSTANT)

    // Source & port configuration
    Q_PROPERTY(QString sourceType READ sourceType WRITE setSourceType NOTIFY sourceConfigChanged)
    Q_PROPERTY(QStringList availableSerialPorts READ availableSerialPorts NOTIFY serialPortsChanged)
    Q_PROPERTY(QStringList availableSerialPortsDisplay READ availableSerialPortsDisplay NOTIFY serialPortsChanged)
    Q_PROPERTY(QString serialPortName READ serialPortName WRITE setSerialPortName NOTIFY sourceConfigChanged)
    Q_PROPERTY(int serialBaudRate READ serialBaudRate WRITE setSerialBaudRate NOTIFY sourceConfigChanged)
    Q_PROPERTY(QString tcpHost READ tcpHost WRITE setTcpHost NOTIFY sourceConfigChanged)
    Q_PROPERTY(int tcpPort READ tcpPort WRITE setTcpPort NOTIFY sourceConfigChanged)
    Q_PROPERTY(int udpListenPort READ udpListenPort WRITE setUdpListenPort NOTIFY sourceConfigChanged)
    Q_PROPERTY(QString udpRemoteHost READ udpRemoteHost WRITE setUdpRemoteHost NOTIFY sourceConfigChanged)
    Q_PROPERTY(int udpRemotePort READ udpRemotePort WRITE setUdpRemotePort NOTIFY sourceConfigChanged)
    Q_PROPERTY(QString protocolName READ protocolName WRITE setProtocolName NOTIFY sourceConfigChanged)
    Q_PROPERTY(QString protocolSpecHint READ protocolSpecHint NOTIFY sourceConfigChanged)

    // Live runtime state
    Q_PROPERTY(bool connected READ connected NOTIFY runtimeStateChanged)
    Q_PROPERTY(bool paused READ paused WRITE setPaused NOTIFY runtimeStateChanged)
    Q_PROPERTY(bool followLive READ followLive WRITE setFollowLive NOTIFY runtimeStateChanged)
    Q_PROPERTY(QString endpointSummary READ endpointSummary NOTIFY runtimeStateChanged)
    Q_PROPERTY(int sampleCount READ sampleCount NOTIFY metricsChanged)
    Q_PROPERTY(double sampleRateHz READ sampleRateHz NOTIFY metricsChanged)
    Q_PROPERTY(quint64 totalFrames READ totalFrames NOTIFY metricsChanged)
    Q_PROPERTY(quint64 crcErrors READ crcErrors NOTIFY metricsChanged)
    Q_PROPERTY(QString xWindowText READ xWindowText NOTIFY metricsChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY runtimeStateChanged)
    Q_PROPERTY(bool statusIsError READ statusIsError NOTIFY runtimeStateChanged)

    // Structure & Command views
    Q_PROPERTY(QVariantList groupsList READ groupsList NOTIFY structureViewChanged)
    Q_PROPERTY(QVariantList channelsList READ channelsList NOTIFY structureViewChanged)
    Q_PROPERTY(QVariantList commandsList READ commandsList NOTIFY commandsViewChanged)

public:
    explicit ScopeViewModel(ExportService *exportService,
                            ClipboardHelper *clipboard,
                            QObject *parent = nullptr);
    ~ScopeViewModel() override;

    QObject *store() { return &m_store; }

    QString sourceType() const { return m_sourceType; }
    void setSourceType(const QString &type);

    QStringList availableSerialPorts() const { return m_serialPorts; }
    QStringList availableSerialPortsDisplay() const { return m_serialPortsDisplay; }

    QString serialPortName() const { return m_serialPortName; }
    void setSerialPortName(const QString &name);
    int serialBaudRate() const { return m_serialBaudRate; }
    void setSerialBaudRate(int baud);

    QString tcpHost() const { return m_tcpHost; }
    void setTcpHost(const QString &host);
    int tcpPort() const { return m_tcpPort; }
    void setTcpPort(int port);

    int udpListenPort() const { return m_udpListenPort; }
    void setUdpListenPort(int port);
    QString udpRemoteHost() const { return m_udpRemoteHost; }
    void setUdpRemoteHost(const QString &host);
    int udpRemotePort() const { return m_udpRemotePort; }
    void setUdpRemotePort(int port);

    QString protocolName() const { return TelemetryProtocolParser::protocolToName(m_parser.protocol()); }
    void setProtocolName(const QString &name);
    QString protocolSpecHint() const { return TelemetryProtocolParser::protocolSpecSummary(m_parser.protocol()); }

    bool connected() const { return m_connected; }
    bool paused() const { return m_paused; }
    void setPaused(bool p);
    bool followLive() const { return m_store.followLive(); }
    void setFollowLive(bool follow);
    QString endpointSummary() const;

    int sampleCount() const { return m_store.sampleCount(); }
    double sampleRateHz() const { return m_sampleRateHz; }
    quint64 totalFrames() const { return m_parser.decodedFrames(); }
    quint64 crcErrors() const { return m_parser.crcErrors(); }
    QString xWindowText() const;
    QString statusMessage() const { return m_statusMessage; }
    bool statusIsError() const { return m_statusIsError; }

    QVariantList groupsList() const;
    QVariantList channelsList() const;
    QVariantList commandsList() const;

    // Transport & Acquisition controls
    Q_INVOKABLE void refreshSerialPorts();
    Q_INVOKABLE void applyTcpPreset(const QString &presetName);
    Q_INVOKABLE void toggleConnection();
    Q_INVOKABLE void connectSource();
    Q_INVOKABLE void disconnectSource();
    Q_INVOKABLE void clearWaveforms();
    Q_INVOKABLE void resetAllAxes();
    Q_INVOKABLE void zoomX(double factor);

    // Group & Channel drag-and-drop management
    Q_INVOKABLE int addGroup(const QString &name = QString());
    Q_INVOKABLE void renameGroup(int groupId, const QString &name);
    Q_INVOKABLE void removeGroup(int groupId);
    Q_INVOKABLE void setGroupAutoY(int groupId, bool autoY);
    Q_INVOKABLE void setGroupCollapsed(int groupId, bool collapsed);

    Q_INVOKABLE void moveChannelToGroup(int channelIndex, int targetGroupId);
    Q_INVOKABLE void setChannelVisible(int channelIndex, bool visible);
    Q_INVOKABLE void setChannelName(int channelIndex, const QString &name);
    Q_INVOKABLE void setChannelColor(int channelIndex, const QString &hexColor);
    Q_INVOKABLE void setChannelScaleOffset(int channelIndex, double scale, double offset);
    Q_INVOKABLE void applySmartMotorGrouping();

    // Custom commands
    Q_INVOKABLE void sendCommand(int index);
    Q_INVOKABLE void sendRawCommand(const QString &text, bool asHex);
    Q_INVOKABLE void addCommand(const QString &name, const QString &tpl, bool asHex,
                                bool hasParam, double value, double minVal, double maxVal,
                                double step, int decimals);
    Q_INVOKABLE void updateCommand(int index, const QString &name, const QString &tpl, bool asHex,
                                   bool hasParam, double value, double minVal, double maxVal,
                                   double step, int decimals);
    Q_INVOKABLE void setCommandValue(int index, double value, bool sendImmediately = false);
    Q_INVOKABLE void removeCommand(int index);

    // JSON Profile & CSV Export
    Q_INVOKABLE void exportProfile();
    Q_INVOKABLE void importProfile();
    Q_INVOKABLE void importProfileFromUrl(const QString &pathOrUrl);
    Q_INVOKABLE void exportCsv();

signals:
    void sourceConfigChanged();
    void serialPortsChanged();
    void runtimeStateChanged();
    void metricsChanged();
    void structureViewChanged();
    void commandsViewChanged();

private slots:
    void onRawBytesReceived(const QByteArray &data);
    void onSourceConnectedChanged(bool isConn);
    void onSourceError(const QString &err);
    void onMetricsTimer();

private:
    ITelemetrySource *activeSource() const;
    QVariantMap currentTransportMeta() const;
    void applyTransportMeta(const QVariantMap &meta);
    void setStatus(const QString &msg, bool isError = false);
    static QByteArray buildCommandPayload(const QString &text, bool asHex, bool *ok, QString *err);

    ExportService *m_exportService = nullptr;
    ClipboardHelper *m_clipboard = nullptr;

    ScopeDataStore m_store;
    TelemetryProtocolParser m_parser;

    SerialTelemetrySource m_serialSource;
    TcpTelemetrySource m_tcpSource;
    UdpTelemetrySource m_udpSource;
    MotorSimTelemetrySource m_simSource;

    QString m_sourceType = QStringLiteral("Motor FOC Sim");
    QStringList m_serialPorts;
    QStringList m_serialPortsDisplay;
    QString m_serialPortName;
    int m_serialBaudRate = 115200;
    QString m_tcpHost = QStringLiteral("127.0.0.1");
    int m_tcpPort = 19021;
    int m_udpListenPort = 9000;
    QString m_udpRemoteHost = QStringLiteral("127.0.0.1");
    int m_udpRemotePort = 9001;

    bool m_connected = false;
    bool m_paused = false;
    QString m_statusMessage;
    bool m_statusIsError = false;

    QElapsedTimer m_clock;
    QTimer m_metricsTimer;
    quint64 m_lastMetricsFrames = 0;
    double m_sampleRateHz = 0.0;
};

#endif // SCOPEVIEWMODEL_H
