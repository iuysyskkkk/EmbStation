#ifndef WINRTBLEPAIRINGMANAGER_H
#define WINRTBLEPAIRINGMANAGER_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <memory>

class WinRtBlePairingManager : public QObject
{
    Q_OBJECT

public:
    explicit WinRtBlePairingManager(QObject *parent = nullptr);
    ~WinRtBlePairingManager() override;

    bool isSupported() const;

    static bool parseBleMac(const QString &address, quint64 *outAddr);
    static QString extractMacFromWinRtDeviceId(const QString &deviceId);
    static QString normalizeProtectionLevelName(const QString &level);

    void refreshBondedAddressesAsync();
    void queryPairingStatus(const QString &address, const QString &addressType = QString());
    void pairDevice(const QString &address,
                    const QString &addressType = QString(),
                    const QString &protectionLevel = QStringLiteral("Default"),
                    bool autoAcceptJustWorks = true);
    void unpairDevice(const QString &address, const QString &addressType = QString());
    void respondToPairingPrompt(int requestId, bool accept, const QString &pin = QString());
    void cancelPendingPrompt();

signals:
    void bondedAddressesUpdated(const QStringList &addresses);
    void bondedDevicesUpdated(const QVariantList &devices);
    void pairingStatusChanged(const QString &address,
                              bool paired,
                              bool canPair,
                              const QString &protectionLevel);
    void pairingBusyChanged(const QString &address, bool busy, const QString &action);
    void pairingPromptRequested(int requestId,
                                const QString &address,
                                const QString &pairingKind,
                                const QString &pin);
    void pairingCompleted(const QString &address,
                          bool ok,
                          const QString &status,
                          const QString &protectionLevel,
                          const QString &message);
    void unpairingCompleted(const QString &address,
                            bool ok,
                            const QString &status,
                            const QString &message);
    void pairingLog(const QString &operation, const QString &status, const QString &message);

private:
    struct SharedState;
    std::shared_ptr<SharedState> m_state;
};

#endif // WINRTBLEPAIRINGMANAGER_H
