import QtQuick
import QtQuick.Controls
import AppleTheme 1.0

Page {
    id: bleToolPage

    BleSessionStore {
        id: bleStore
    }

    background: Rectangle { color: AppleTheme.windowBg }

    StackView {
        id: stackView
        anchors.fill: parent
        initialItem: scannerComponent

        Component {
            id: scannerComponent
            BleScannerView {
                bleManager: bleStore
                onDeviceConnectRequested: function(deviceObj) {
                    bleStore.connectDevice(deviceObj)
                    stackView.push(sessionComponent)
                }
            }
        }

        Component {
            id: sessionComponent
            BleSessionView {
                bleManager: bleStore
                onBackRequested: {
                    bleStore.disconnectDevice()
                    stackView.pop()
                }
            }
        }
    }
}
