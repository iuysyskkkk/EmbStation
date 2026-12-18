#ifndef TOOLDESCRIPTOR_H
#define TOOLDESCRIPTOR_H

#include <QString>

struct ToolDescriptor {
    QString id;           // unique tool identifier, e.g. "ble", "serial", "protocol-lab"
    QString name;         // display name in sidebar, e.g. "Bluetooth LE"
    QString description;  // short subtitle, e.g. "GATT Scanner & Inspector"
    QString category;     // sidebar section, e.g. "Connect", "Utilities", "Network"
    QString iconGlyph;    // clean symbol / monogram, e.g. "BT", "COM", "CRC"
    QString qmlSource;    // QRC URL of tool root page
    QString statusText;   // live status string shown in sidebar/header
    bool active = false;  // live connection/running indicator dot
};

#endif // TOOLDESCRIPTOR_H
