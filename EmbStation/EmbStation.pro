QT += quick quickcontrols2 bluetooth serialport network

TARGET = EmbStation
VERSION = 4.12.1
QMAKE_TARGET_PRODUCT = EmbStation
QMAKE_TARGET_DESCRIPTION = EmbStation Embedded Workstation
CONFIG += c++17

lessThan(QT_MAJOR_VERSION, 6) {
    error(This project requires Qt 6.x. Please select a Qt 6.9 MSVC 2022 64-bit kit for Windows BLE support.)
}

DEFINES += QT_DEPRECATED_WARNINGS

win32: LIBS += -ldwmapi -luser32 -lcomdlg32 -lole32 -lshell32 -luuid -lsetupapi -ladvapi32 -lwtsapi32
win32-msvc*: LIBS += -lruntimeobject

INCLUDEPATH += $$PWD/src $$PWD/../sdk

SOURCES += \
    src/app/main.cpp \
    src/app/AppBootstrap.cpp \
    src/app/ToolRegistry.cpp \
    src/app/mcp/McpServer.cpp \
    src/app/plugin/PluginBleClient.cpp \
    src/app/plugin/PluginTransportClients.cpp \
    src/app/plugin/PluginManager.cpp \
    src/core/ProtocolUtils.cpp \
    src/core/ExportService.cpp \
    src/core/I18nManager.cpp \
    src/core/ClipboardHelper.cpp \
    src/core/WindowAppearanceHelper.cpp \
    src/transport/StreamTransports.cpp \
    src/transport/JLinkSessionHub.cpp \
    src/transport/UsbTransports.cpp \
    src/transport/SshTransport.cpp \
    src/transport/SftpClient.cpp \
    src/transport/NativeFileDrag.cpp \
    src/transport/TerminalSessionStore.cpp \
    src/tools/ble/GattUuidRegistry.cpp \
    src/tools/ble/BleAdvParser.cpp \
    src/tools/ble/WinRtBleAdvWatcher.cpp \
    src/tools/ble/WinRtBlePairingManager.cpp \
    src/tools/ble/WinRtBleLinkManager.cpp \
    src/tools/ble/BleService.cpp \
    src/tools/ble/BleViewModel.cpp \
    src/tools/serial/SerialLogModel.cpp \
    src/tools/serial/SerialWorker.cpp \
    src/tools/serial/SerialViewModel.cpp \
    src/tools/ssh/SshViewModel.cpp \
    src/tools/scope/TelemetryProtocol.cpp \
    src/tools/scope/PluggableCodecs.cpp \
    src/tools/scope/TelemetrySource.cpp \
    src/tools/scope/ScopeDataStore.cpp \
    src/tools/scope/ScopeFft.cpp \
    src/tools/scope/WavePlotItem.cpp \
    src/tools/scope/ScopeViewModel.cpp \
    src/tools/utility/protocol/ProtocolCalcViewModel.cpp \
    src/tools/utility/firmware_diff/FirmwareImage.cpp \
    src/tools/utility/firmware_diff/FirmwareDiffModel.cpp \
    src/tools/utility/firmware_diff/FirmwareDiffViewModel.cpp \
    src/tools/utility/crypto/CryptoEngine.cpp \
    src/tools/utility/crypto/CryptoCalcViewModel.cpp

HEADERS += \
    src/app/AppVersion.h \
    src/app/AppBootstrap.h \
    src/app/ToolDescriptor.h \
    src/app/ToolRegistry.h \
    src/app/mcp/McpServer.h \
    src/app/plugin/PluginBleClient.h \
    src/app/plugin/PluginTransportClients.h \
    src/app/plugin/PluginManager.h \
    src/core/ProtocolUtils.h \
    src/core/AsyncFileWriter.h \
    src/core/ExportService.h \
    src/core/I18nManager.h \
    src/core/ClipboardHelper.h \
    src/core/WindowAppearanceHelper.h \
    src/transport/ITransportSource.h \
    src/transport/StreamTransports.h \
    src/transport/JLinkSessionHub.h \
    src/transport/UsbTransports.h \
    src/transport/SshTransport.h \
    src/transport/SftpClient.h \
    src/transport/NativeFileDrag.h \
    src/transport/TerminalSessionStore.h \
    src/tools/ble/GattUuidRegistry.h \
    src/tools/ble/BleAdvParser.h \
    src/tools/ble/WinRtBleAdvWatcher.h \
    src/tools/ble/WinRtBlePairingManager.h \
    src/tools/ble/WinRtBleLinkManager.h \
    src/tools/ble/BleService.h \
    src/tools/ble/BleViewModel.h \
    src/tools/serial/SerialLogModel.h \
    src/tools/serial/SerialWorker.h \
    src/tools/serial/SerialViewModel.h \
    src/tools/ssh/SshViewModel.h \
    src/tools/scope/ScopeTypes.h \
    src/tools/scope/TelemetryProtocol.h \
    src/tools/scope/PluggableCodecs.h \
    src/tools/scope/TelemetrySource.h \
    src/tools/scope/ScopeDataStore.h \
    src/tools/scope/ScopeFft.h \
    src/tools/scope/WavePlotItem.h \
    src/tools/scope/ScopeViewModel.h \
    src/tools/utility/protocol/ProtocolCalcViewModel.h \
    src/tools/utility/firmware_diff/FirmwareImage.h \
    src/tools/utility/firmware_diff/FirmwareDiffModel.h \
    src/tools/utility/firmware_diff/FirmwareDiffViewModel.h \
    src/tools/utility/crypto/CryptoEngine.h \
    src/tools/utility/crypto/CryptoCalcViewModel.h

RESOURCES += resources/qml.qrc

RC_ICONS += resources/icons/app.ico

QML_IMPORT_PATH =
QML_DESIGNER_IMPORT_PATH =

qnx: target.path = /tmp/$${TARGET}/bin
else: unix:!android: target.path = /opt/$${TARGET}/bin
!isEmpty(target.path): INSTALLS += target
