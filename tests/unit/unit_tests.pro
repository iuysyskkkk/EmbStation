QT += core gui qml testlib bluetooth network serialport
DEFINES += EMBSTATION_MCP_CORE_ONLY

CONFIG += c++17 console testcase
CONFIG -= app_bundle

TARGET = tst_workbench

INCLUDEPATH += ../../EmbStation/src ../../sdk

SOURCES += \
    tst_workbench.cpp \
    ../../EmbStation/src/app/ToolRegistry.cpp \
    ../../EmbStation/src/app/mcp/McpServer.cpp \
    ../../EmbStation/src/app/plugin/PluginBleClient.cpp \
    ../../EmbStation/src/app/plugin/PluginTransportClients.cpp \
    ../../EmbStation/src/app/plugin/PluginManager.cpp \
    ../../EmbStation/src/tools/ble/WinRtBleAdvWatcher.cpp \
    ../../EmbStation/src/core/ClipboardHelper.cpp \
    ../../EmbStation/src/core/ExportService.cpp \
    ../../EmbStation/src/core/I18nManager.cpp \
    ../../EmbStation/src/core/ProtocolUtils.cpp \
    ../../EmbStation/src/transport/StreamTransports.cpp \
    ../../EmbStation/src/transport/JLinkSessionHub.cpp \
    ../../EmbStation/src/transport/UsbTransports.cpp \
    ../../EmbStation/src/transport/SshTransport.cpp \
    ../../EmbStation/src/transport/SftpClient.cpp \
    ../../EmbStation/src/transport/TerminalSessionStore.cpp \
    ../../EmbStation/src/tools/serial/SerialLogModel.cpp \
    ../../EmbStation/src/tools/scope/TelemetryProtocol.cpp \
    ../../EmbStation/src/tools/scope/PluggableCodecs.cpp \
    ../../EmbStation/src/tools/scope/TelemetrySource.cpp \
    ../../EmbStation/src/tools/scope/ScopeDataStore.cpp \
    ../../EmbStation/src/tools/scope/ScopeFft.cpp \
    ../../EmbStation/src/tools/ble/GattUuidRegistry.cpp \
    ../../EmbStation/src/tools/ble/BleAdvParser.cpp \
    ../../EmbStation/src/tools/ble/WinRtBlePairingManager.cpp \
    ../../EmbStation/src/tools/ble/WinRtBleLinkManager.cpp \
    ../../EmbStation/src/tools/utility/firmware_diff/FirmwareImage.cpp \
    ../../EmbStation/src/tools/utility/firmware_diff/FirmwareDiffModel.cpp \
    ../../EmbStation/src/tools/utility/crypto/CryptoEngine.cpp

HEADERS += \
    ../../EmbStation/src/app/ToolDescriptor.h \
    ../../EmbStation/src/app/ToolRegistry.h \
    ../../EmbStation/src/app/mcp/McpServer.h \
    ../../EmbStation/src/app/plugin/PluginBleClient.h \
    ../../EmbStation/src/app/plugin/PluginTransportClients.h \
    ../../EmbStation/src/app/plugin/PluginManager.h \
    ../../EmbStation/src/tools/ble/WinRtBleAdvWatcher.h \
    ../../EmbStation/src/core/ClipboardHelper.h \
    ../../EmbStation/src/core/ExportService.h \
    ../../EmbStation/src/core/I18nManager.h \
    ../../EmbStation/src/core/ProtocolUtils.h \
    ../../EmbStation/src/transport/ITransportSource.h \
    ../../EmbStation/src/transport/StreamTransports.h \
    ../../EmbStation/src/transport/JLinkSessionHub.h \
    ../../EmbStation/src/transport/UsbTransports.h \
    ../../EmbStation/src/transport/SshTransport.h \
    ../../EmbStation/src/transport/SftpClient.h \
    ../../EmbStation/src/transport/TerminalSessionStore.h \
    ../../EmbStation/src/tools/serial/SerialLogModel.h \
    ../../EmbStation/src/tools/scope/ScopeTypes.h \
    ../../EmbStation/src/tools/scope/TelemetryProtocol.h \
    ../../EmbStation/src/tools/scope/PluggableCodecs.h \
    ../../EmbStation/src/tools/scope/TelemetrySource.h \
    ../../EmbStation/src/tools/scope/ScopeDataStore.h \
    ../../EmbStation/src/tools/scope/ScopeFft.h \
    ../../EmbStation/src/tools/ble/GattUuidRegistry.h \
    ../../EmbStation/src/tools/ble/BleAdvParser.h \
    ../../EmbStation/src/tools/ble/WinRtBlePairingManager.h \
    ../../EmbStation/src/tools/ble/WinRtBleLinkManager.h \
    ../../EmbStation/src/tools/utility/firmware_diff/FirmwareImage.h \
    ../../EmbStation/src/tools/utility/firmware_diff/FirmwareDiffModel.h \
    ../../EmbStation/src/tools/utility/crypto/CryptoEngine.h

win32: LIBS += -lcomdlg32 -lole32 -lshell32 -luuid -lsetupapi -ladvapi32
win32-msvc*: LIBS += -lruntimeobject
