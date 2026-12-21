#ifndef TOOLDESCRIPTOR_H
#define TOOLDESCRIPTOR_H

#include <QString>
#include "app/AppVersion.h"
#include <QStringList>

struct ToolDescriptor {
    QString id;           // unique tool identifier, e.g. "ble", "serial", "sample.bitfield-inspector"
    QString name;         // display name in sidebar, e.g. "Bluetooth LE"
    QString description;  // short subtitle, e.g. "GATT Scanner & Inspector"
    QString category;     // sidebar section, e.g. "Connect", "Utilities", "Plugins"
    QString iconGlyph;    // clean symbol / monogram, e.g. "BT", "COM", "BIT"
    QString qmlSource;    // QRC or file:/// URL of tool root page
    QString statusText;   // live status string shown in sidebar/header
    bool active = false;  // live connection/running indicator dot

    // V4 Plugin & Visibility metadata (defaults keep existing built-in brace-init 100% compatible)
    bool builtin = true;
    bool enabled = true;
    bool loaded = false;
    QString version = QLatin1String(EmbStation::kAppVersion);
    QString author = QStringLiteral("EmbStation");
    QString pluginDir;
    QString backendType = QStringLiteral("builtin"); // "builtin", "none", "c-abi"
    QString backendPath;
    QStringList permissions;
};

#endif // TOOLDESCRIPTOR_H
