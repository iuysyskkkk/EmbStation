#ifndef PROTOCOLUTILS_H
#define PROTOCOLUTILS_H

#include <QByteArray>
#include <QRegularExpression>
#include <QString>

namespace ProtocolUtils {

QByteArray parseHexPayload(const QString &text, bool *ok = nullptr);
QString formatHex(const QByteArray &bytes, int maxBytes = -1);
QString formatAscii(const QByteArray &bytes);
bool hasAnsiEscape(const QByteArray &bytes);
QString formatTerminalPlainText(const QByteArray &bytes);
QString formatTerminalStyledText(const QByteArray &bytes, bool darkTheme = true);
QString formatTerminalHighlightedHtml(const QByteArray &bytes,
                                      bool darkTheme,
                                      const QRegularExpression &regex,
                                      const QString &matchBgHex,
                                      const QString &matchFgHex);
QString formatPlainHighlightedHtml(const QString &plainText,
                                   const QRegularExpression &regex,
                                   const QString &matchBgHex,
                                   const QString &matchFgHex);
QByteArray applyNewline(QByteArray payload, const QString &newlineMode);

quint16 crc16Modbus(const char *data, int len);
quint16 crc16Modbus(const QByteArray &data);
quint16 crc16Ccitt(const QByteArray &data);
quint32 crc32Ieee(const QByteArray &data);
quint8 checksumSum8(const QByteArray &data);
quint8 checksumXor8(const QByteArray &data);

QByteArray appendChecksum(QByteArray payload, const QString &checksumMode);
QString makeCsvField(const QString &value);
QString formatByteRate(double bytesPerSec);

} // namespace ProtocolUtils

#endif // PROTOCOLUTILS_H
