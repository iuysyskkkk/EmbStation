#ifndef PROTOCOLCALCVIEWMODEL_H
#define PROTOCOLCALCVIEWMODEL_H

#include <QObject>
#include <QString>
#include <QVariantMap>

class ClipboardHelper;

class ProtocolCalcViewModel : public QObject
{
    Q_OBJECT
public:
    explicit ProtocolCalcViewModel(ClipboardHelper *clipboard, QObject *parent = nullptr);

    Q_INVOKABLE QVariantMap analyze(const QString &input, bool asHex) const;
    Q_INVOKABLE QString asciiToHex(const QString &text) const;
    Q_INVOKABLE QString hexToAscii(const QString &hexText) const;
    Q_INVOKABLE void copyText(const QString &text) const;

private:
    ClipboardHelper *m_clipboard = nullptr;
};

#endif // PROTOCOLCALCVIEWMODEL_H
