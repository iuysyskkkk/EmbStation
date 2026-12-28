#ifndef SCOPEVIEWMODEL_H
#define SCOPEVIEWMODEL_H

#include "ScopeDataStore.h"
#include "TelemetryProtocol.h"
#include "TelemetrySource.h"
#include "transport/JLinkSessionHub.h"
#include "transport/StreamTransports.h"
#include "transport/UsbTransports.h"
#include "core/ClipboardHelper.h"
#include "core/ExportService.h"

#include <QElapsedTimer>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <memory>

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
    Q_PROPERTY(QString feederPipeName READ feederPipeName WRITE setFeederPipeName NOTIFY sourceConfigChanged)
    Q_PROPERTY(int feederUdpPort READ feederUdpPort WRITE setFeederUdpPort NOTIFY sourceConfigChanged)
    // Native SEGGER J-Link RTT configuration
    Q_PROPERTY(QString rttDevice READ rttDevice WRITE setRttDevice NOTIFY sourceConfigChanged)
    Q_PROPERTY(QString rttInterface READ rttInterface WRITE setRttInterface NOTIFY sourceConfigChanged)
    Q_PROPERTY(int rttSpeedKhz READ rttSpeedKhz WRITE setRttSpeedKhz NOTIFY sourceConfigChanged)
    Q_PROPERTY(int rttUpChannel READ rttUpChannel WRITE setRttUpChannel NOTIFY sourceConfigChanged)
    Q_PROPERTY(int rttDownChannel READ rttDownChannel WRITE setRttDownChannel NOTIFY sourceConfigChanged)
    Q_PROPERTY(QString rttAddress READ rttAddress WRITE setRttAddress NOTIFY sourceConfigChanged)
    Q_PROPERTY(QString rttDllPath READ rttDllPath WRITE setRttDllPath NOTIFY sourceConfigChanged)
    Q_PROPERTY(bool rttDllDetected READ rttDllDetected NOTIFY sourceConfigChanged)
    // Native Windows USB HID configuration
    Q_PROPERTY(QStringList availableHidDevices READ availableHidDevices NOTIFY usbDevicesChanged)
    Q_PROPERTY(QStringList availableHidDevicesDisplay READ availableHidDevicesDisplay NOTIFY usbDevicesChanged)
    Q_PROPERTY(QString hidDevicePath READ hidDevicePath WRITE setHidDevicePath NOTIFY sourceConfigChanged)
    Q_PROPERTY(bool hidStripReportId READ hidStripReportId WRITE setHidStripReportId NOTIFY sourceConfigChanged)
    Q_PROPERTY(int hidTxReportId READ hidTxReportId WRITE setHidTxReportId NOTIFY sourceConfigChanged)
    // Native Windows USB Bulk (WinUSB) configuration
    Q_PROPERTY(QStringList availableWinUsbDevices READ availableWinUsbDevices NOTIFY usbDevicesChanged)
    Q_PROPERTY(QStringList availableWinUsbDevicesDisplay READ availableWinUsbDevicesDisplay NOTIFY usbDevicesChanged)
    Q_PROPERTY(QString winUsbDevicePath READ winUsbDevicePath WRITE setWinUsbDevicePath NOTIFY sourceConfigChanged)
    Q_PROPERTY(QString winUsbCustomGuid READ winUsbCustomGuid WRITE setWinUsbCustomGuid NOTIFY sourceConfigChanged)
    Q_PROPERTY(int winUsbInterfaceIndex READ winUsbInterfaceIndex WRITE setWinUsbInterfaceIndex NOTIFY sourceConfigChanged)
    Q_PROPERTY(QString winUsbInEpHex READ winUsbInEpHex WRITE setWinUsbInEpHex NOTIFY sourceConfigChanged)
    Q_PROPERTY(QString winUsbOutEpHex READ winUsbOutEpHex WRITE setWinUsbOutEpHex NOTIFY sourceConfigChanged)
    Q_PROPERTY(QStringList availableProtocols READ availableProtocols NOTIFY protocolsChanged)
    Q_PROPERTY(QVariantList externalCodecsList READ externalCodecsList NOTIFY protocolsChanged)
    Q_PROPERTY(QString protocolName READ protocolName WRITE setProtocolName NOTIFY sourceConfigChanged)
    Q_PROPERTY(QString protocolSpecHint READ protocolSpecHint NOTIFY sourceConfigChanged)

    // Live runtime state
    Q_PROPERTY(bool connected READ connected NOTIFY runtimeStateChanged)
    Q_PROPERTY(bool connecting READ connecting NOTIFY runtimeStateChanged)
    Q_PROPERTY(bool paused READ paused WRITE setPaused NOTIFY runtimeStateChanged)
    Q_PROPERTY(bool followLive READ followLive WRITE setFollowLive NOTIFY runtimeStateChanged)
    Q_PROPERTY(bool autoGroupMode READ autoGroupMode WRITE setAutoGroupMode NOTIFY runtimeStateChanged)
    Q_PROPERTY(bool autoSaveEnabled READ autoSaveEnabled WRITE setAutoSaveEnabled NOTIFY autoSaveChanged)
    Q_PROPERTY(QString autoSaveDir READ autoSaveDir WRITE setAutoSaveDir NOTIFY autoSaveChanged)
    Q_PROPERTY(QString autoSaveFilePath READ autoSaveFilePath NOTIFY autoSaveChanged)
    Q_PROPERTY(QString autoSaveFileName READ autoSaveFileName NOTIFY autoSaveChanged)
    Q_PROPERTY(QString autoSavePreviewName READ autoSavePreviewName NOTIFY sourceConfigChanged)
    Q_PROPERTY(QString endpointSummary READ endpointSummary NOTIFY runtimeStateChanged)
    Q_PROPERTY(int sampleCount READ sampleCount NOTIFY metricsChanged)
    Q_PROPERTY(int streamCount READ streamCount NOTIFY metricsChanged)
    Q_PROPERTY(int markerCount READ markerCount NOTIFY metricsChanged)
    Q_PROPERTY(double sampleRateHz READ sampleRateHz NOTIFY metricsChanged)
    Q_PROPERTY(quint64 totalFrames READ totalFrames NOTIFY metricsChanged)
    Q_PROPERTY(quint64 crcErrors READ crcErrors NOTIFY metricsChanged)
    Q_PROPERTY(quint64 droppedFrames READ droppedFrames NOTIFY metricsChanged)
    Q_PROPERTY(QString xWindowText READ xWindowText NOTIFY metricsChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY runtimeStateChanged)
    Q_PROPERTY(bool statusIsError READ statusIsError NOTIFY runtimeStateChanged)

    // Structure & Command views
    Q_PROPERTY(QVariantList groupsList READ groupsList NOTIFY structureViewChanged)
    Q_PROPERTY(QVariantList channelsList READ channelsList NOTIFY structureViewChanged)
    Q_PROPERTY(QVariantMap channelLatestTexts READ channelLatestTexts NOTIFY liveValuesChanged)
    Q_PROPERTY(QVariantList commandsList READ commandsList NOTIFY commandsViewChanged)

    // Offline Capture Replay state
    Q_PROPERTY(bool replayLoaded READ replayLoaded NOTIFY replayChanged)
    Q_PROPERTY(bool replayPlaying READ replayPlaying NOTIFY replayChanged)
    Q_PROPERTY(QString replayFileName READ replayFileName NOTIFY replayChanged)
    Q_PROPERTY(double replayStartSec READ replayStartSec NOTIFY replayChanged)
    Q_PROPERTY(double replayEndSec READ replayEndSec NOTIFY replayChanged)
    Q_PROPERTY(double replayPositionSec READ replayPositionSec NOTIFY replayChanged)
    Q_PROPERTY(double replaySpeed READ replaySpeed WRITE setReplaySpeed NOTIFY replayChanged)

public:
    explicit ScopeViewModel(ExportService *exportService,
                            ClipboardHelper *clipboard,
                            QObject *parent = nullptr);
    ~ScopeViewModel() override;

    QObject *store() { return &m_store; }
    ScopeDataStore *dataStore() { return &m_store; }
    IScopeDataSink *dataSink() { return &m_store; }
    CodecRegistry *codecRegistry() { return &m_codecRegistry; }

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

    QString feederPipeName() const { return m_feederPipeName; }
    void setFeederPipeName(const QString &name);
    int feederUdpPort() const { return m_feederUdpPort; }
    void setFeederUdpPort(int port);

    QString rttDevice() const { return m_rttDevice; }
    void setRttDevice(const QString &dev);
    QString rttInterface() const { return m_rttInterface; }
    void setRttInterface(const QString &iface);
    int rttSpeedKhz() const { return m_rttSpeedKhz; }
    void setRttSpeedKhz(int khz);
    int rttUpChannel() const { return m_rttUpChannel; }
    void setRttUpChannel(int ch);
    int rttDownChannel() const { return m_rttDownChannel; }
    void setRttDownChannel(int ch);
    QString rttAddress() const { return m_rttAddress; }
    void setRttAddress(const QString &addr);
    QString rttDllPath() const { return m_rttDllPath; }
    void setRttDllPath(const QString &path);
    bool rttDllDetected() const { return !m_rttDllPath.isEmpty(); }

    QStringList availableHidDevices() const { return m_hidPaths; }
    QStringList availableHidDevicesDisplay() const { return m_hidDisplays; }
    QString hidDevicePath() const { return m_hidDevicePath; }
    void setHidDevicePath(const QString &path);
    bool hidStripReportId() const { return m_hidStripReportId; }
    void setHidStripReportId(bool strip);
    int hidTxReportId() const { return m_hidTxReportId; }
    void setHidTxReportId(int id);

    QStringList availableWinUsbDevices() const { return m_winUsbPaths; }
    QStringList availableWinUsbDevicesDisplay() const { return m_winUsbDisplays; }
    QString winUsbDevicePath() const { return m_winUsbDevicePath; }
    void setWinUsbDevicePath(const QString &path);
    QString winUsbCustomGuid() const { return m_winUsbCustomGuid; }
    void setWinUsbCustomGuid(const QString &guid);
    int winUsbInterfaceIndex() const { return m_winUsbInterfaceIndex; }
    void setWinUsbInterfaceIndex(int idx);
    QString winUsbInEpHex() const { return m_winUsbInEpHex; }
    void setWinUsbInEpHex(const QString &hex);
    QString winUsbOutEpHex() const { return m_winUsbOutEpHex; }
    void setWinUsbOutEpHex(const QString &hex);

    QStringList availableProtocols() const { return m_codecRegistry.codecNames(); }
    QVariantList externalCodecsList() const;
    QString protocolName() const;
    void setProtocolName(const QString &name);
    QString protocolSpecHint() const;

    bool connected() const { return m_connected; }
    bool connecting() const { return m_connecting; }
    bool paused() const { return m_paused; }
    void setPaused(bool p);
    bool followLive() const { return m_store.followLive(); }
    void setFollowLive(bool follow);
    bool autoGroupMode() const { return m_autoGroupMode; }
    void setAutoGroupMode(bool enabled);
    bool autoSaveEnabled() const { return m_autoSaveEnabled; }
    void setAutoSaveEnabled(bool enabled);
    QString autoSaveDir() const { return m_autoSaveDir; }
    void setAutoSaveDir(const QString &dir);
    QString autoSaveFilePath() const { return m_autoSaveFilePath; }
    QString autoSaveFileName() const;
    QString autoSavePreviewName() const;
    Q_INVOKABLE void pickAutoSaveDir();
    Q_INVOKABLE void openAutoSaveFolder() const;
    QString endpointSummary() const;

    int sampleCount() const { return m_store.totalSampleCount(); }
    int streamCount() const { return m_store.streamCount(); }
    int markerCount() const { return m_store.markerCount(); }
    double sampleRateHz() const { return m_sampleRateHz; }
    quint64 totalFrames() const;
    quint64 crcErrors() const;
    quint64 droppedFrames() const;
    QString xWindowText() const;
    QString statusMessage() const { return m_statusMessage; }
    bool statusIsError() const { return m_statusIsError; }

    QVariantList groupsList() const;
    QVariantList channelsList() const;
    QVariantMap channelLatestTexts() const;
    QVariantList commandsList() const;

    bool replayLoaded() const { return m_replayLoaded; }
    bool replayPlaying() const { return m_replayPlaying; }
    QString replayFileName() const { return m_replayFileName; }
    double replayStartSec() const { return m_replayStartSec; }
    double replayEndSec() const { return m_replayEndSec; }
    double replayPositionSec() const { return m_replayPositionSec; }
    double replaySpeed() const { return m_replaySpeed; }
    void setReplaySpeed(double speed);

    // Transport & Acquisition controls
    Q_INVOKABLE void refreshSerialPorts();
    Q_INVOKABLE void refreshUsbHidDevices();
    Q_INVOKABLE void refreshWinUsbDevices();
    Q_INVOKABLE void pickJLinkDll();
    Q_INVOKABLE void applyTcpPreset(const QString &presetName);
    Q_INVOKABLE void toggleConnection();
    Q_INVOKABLE void connectSource();
    Q_INVOKABLE void disconnectSource();
    Q_INVOKABLE void requestSchemaSync();
    Q_INVOKABLE void copyFeederSnippet();
    Q_INVOKABLE void pickAndLoadExternalCodec();
    Q_INVOKABLE bool loadExternalCodecFromPath(const QString &filePath);
    Q_INVOKABLE bool removeExternalCodec(const QString &codecId);
    Q_INVOKABLE void clearWaveforms();
    Q_INVOKABLE void resetAllAxes();
    Q_INVOKABLE void zoomX(double factor);
    Q_INVOKABLE void setAllChannelsVisible(bool visible, const QString &nameFilter = QString());
    Q_INVOKABLE QVariantMap computeChannelFft(int channelIndex,
                                              bool visibleRangeOnly = true,
                                              bool hannWindow = true,
                                              bool removeDc = true) const;

    // Group & Channel drag-and-drop management
    Q_INVOKABLE int addGroup(const QString &name = QString(), bool asLogic = false);
    Q_INVOKABLE void renameGroup(int groupId, const QString &name);
    Q_INVOKABLE void removeGroup(int groupId);
    Q_INVOKABLE void moveGroup(int sourceGroupId, int targetGroupId);
    Q_INVOKABLE void setGroupLogicMode(int groupId, bool isLogic);
    Q_INVOKABLE void setGroupAutoY(int groupId, bool autoY);
    Q_INVOKABLE void setGroupCollapsed(int groupId, bool collapsed);
    Q_INVOKABLE void soloGroup(int groupId);

    Q_INVOKABLE void moveChannelToGroup(int channelIndex, int targetGroupId);
    Q_INVOKABLE int createGroupWithChannel(int channelIndex, const QString &name = QString());
    Q_INVOKABLE void setChannelVisible(int channelIndex, bool visible);
    Q_INVOKABLE void soloGroupChannel(int groupId, int channelIndex);
    Q_INVOKABLE void setChannelName(int channelIndex, const QString &name);
    Q_INVOKABLE void setChannelColor(int channelIndex, const QString &hexColor);
    Q_INVOKABLE void setChannelScaleOffset(int channelIndex, double scale, double offset);
    Q_INVOKABLE void applySmartMotorGrouping();
    Q_INVOKABLE void autoGroupByValueRange();

    // Custom commands
    Q_INVOKABLE void sendCommand(int index);
    Q_INVOKABLE bool sendRawCommand(const QString &text, bool asHex);
    Q_INVOKABLE void addCommand(const QString &name, const QString &tpl, bool asHex,
                                bool hasParam, double value, double minVal, double maxVal,
                                double step, int decimals);
    Q_INVOKABLE void updateCommand(int index, const QString &name, const QString &tpl, bool asHex,
                                   bool hasParam, double value, double minVal, double maxVal,
                                   double step, int decimals);
    Q_INVOKABLE void setCommandValue(int index, double value, bool sendImmediately = false);
    Q_INVOKABLE void removeCommand(int index);

    // JSON Profile, CSV Export & Lossless Capture Save/Replay
    Q_INVOKABLE void exportProfile();
    Q_INVOKABLE void importProfile();
    Q_INVOKABLE void importProfileFromUrl(const QString &pathOrUrl);
    Q_INVOKABLE void exportCsv();
    Q_INVOKABLE void saveCapture();
    Q_INVOKABLE void loadCapture();
    Q_INVOKABLE bool loadCaptureFromUrl(const QString &pathOrUrl);
    Q_INVOKABLE void toggleReplayPlay();
    Q_INVOKABLE void seekReplay(double posSec);
    Q_INVOKABLE void replayFullView();
    Q_INVOKABLE void closeReplay();

signals:
    void sourceConfigChanged();
    void protocolsChanged();
    void serialPortsChanged();
    void usbDevicesChanged();
    void runtimeStateChanged();
    void autoSaveChanged();
    void metricsChanged();
    void liveValuesChanged();
    void structureViewChanged();
    void commandsViewChanged();
    void replayChanged();

private slots:
    void onRawBytesReceived(const QByteArray &data);
    void loadSourceSettings();
    void saveSourceSettings() const;
    QString defaultAutoSaveDir() const;
    QString currentAutoSaveTag() const;
    void autoSaveCaptureIfNeeded(bool synchronous = false);
    void flushPendingRx();
    void onSourceConnectedChanged(bool isConn);
    void onSourceError(const QString &err);
    void onMetricsTimer();
    void onReplayTick();

private:
    ITelemetrySource *activeSource() const;
    QVariantMap currentTransportMeta() const;
    void applyTransportMeta(const QVariantMap &meta);
    void setStatus(const QString &msg, bool isError = false);
    static QByteArray buildCommandPayload(const QString &text, bool asHex, bool *ok, QString *err);

    void scanExternalCodecs();

    ExportService *m_exportService = nullptr;
    ClipboardHelper *m_clipboard = nullptr;

    ScopeDataStore m_store;
    CodecRegistry m_codecRegistry;
    std::shared_ptr<IProtocolCodec> m_activeCodec;
    QString m_pendingSavedProtocolId;
    struct ExternalCodecEntry {
        QString id;
        QString name;
        QString kind; // "JSON" or "C-ABI DLL"
        QString path;
    };
    QVector<ExternalCodecEntry> m_externalCodecs;

    SerialTelemetrySource m_serialSource;
    JLinkRttTelemetrySource m_jlinkRttSource;
    TcpTelemetrySource m_tcpSource;
    UsbHidTelemetrySource m_usbHidSource;
    WinUsbTelemetrySource m_winUsbSource;
    UdpTelemetrySource m_udpSource;
    LocalFeederTelemetrySource m_feederSource;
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
    QString m_feederPipeName = QStringLiteral("EmbStation.Scope");
    int m_feederUdpPort = 19520;

    QString m_rttDevice = QStringLiteral("STM32F407VG");
    QString m_rttInterface = QStringLiteral("SWD");
    int m_rttSpeedKhz = 4000;
    int m_rttUpChannel = 1;
    int m_rttDownChannel = 0;
    QString m_rttAddress;
    QString m_rttDllPath;

    QStringList m_hidPaths;
    QStringList m_hidDisplays;
    QString m_hidDevicePath;
    bool m_hidStripReportId = true;
    int m_hidTxReportId = 0;

    QStringList m_winUsbPaths;
    QStringList m_winUsbDisplays;
    QString m_winUsbDevicePath;
    QString m_winUsbCustomGuid;
    int m_winUsbInterfaceIndex = 0;
    QString m_winUsbInEpHex;
    QString m_winUsbOutEpHex;

    bool m_connected = false;
    bool m_connecting = false;
    bool m_paused = false;
    bool m_autoGroupMode = false;
    bool m_autoGroupPending = false;
    int m_autoGroupChannelCount = 0;
    bool m_autoSaveEnabled = true;
    QString m_autoSaveDir;
    QString m_autoSaveFilePath;
    bool m_captureDirty = false;
    QString m_statusMessage;
    bool m_statusIsError = false;

    QElapsedTimer m_clock;
    QByteArray m_rxPending;
    QTimer m_rxFlushTimer;
    QTimer m_metricsTimer;
    quint64 m_lastMetricsFrames = 0;
    double m_sampleRateHz = 0.0;
    mutable QVariantMap m_cachedLatestTexts;
    mutable bool m_latestTextsDirty = true;

    // Replay state
    bool m_replayLoaded = false;
    bool m_replayPlaying = false;
    QString m_replayFileName;
    double m_replayStartSec = 0.0;
    double m_replayEndSec = 0.0;
    double m_replayPositionSec = 0.0;
    double m_replaySpeed = 1.0;
    QTimer m_replayTimer;
    QElapsedTimer m_replayTickClock;
    QElapsedTimer m_replayValuesClock;
};

#endif // SCOPEVIEWMODEL_H
