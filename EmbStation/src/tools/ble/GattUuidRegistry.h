#ifndef GATTUUIDREGISTRY_H
#define GATTUUIDREGISTRY_H

#include <QBluetoothUuid>
#include <QString>

namespace GattUuidRegistry {

QString formatUuidShort(const QBluetoothUuid &uuid);
QString formatUuidFull(const QBluetoothUuid &uuid);
QString serviceName(const QBluetoothUuid &uuid, const QString &qtFallback = QString());
QString characteristicName(const QBluetoothUuid &uuid, const QString &qtFallback = QString());
QString descriptorName(const QBluetoothUuid &uuid, const QString &qtFallback = QString());
QString companyName(quint16 companyId);

} // namespace GattUuidRegistry

#endif // GATTUUIDREGISTRY_H
