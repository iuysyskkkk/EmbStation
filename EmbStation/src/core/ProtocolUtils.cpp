#include "ProtocolUtils.h"

#include <QVarLengthArray>
#include <QVector>

namespace ProtocolUtils {

namespace {

struct TermStyle {
    // fgMode: 0 = default, 1 = standard/bright 16-color index (0..15), 2 = custom RGB (rgb24)
    quint8 fgMode = 0;
    quint8 fgIndex = 0;
    quint32 fgRgb = 0;
    bool bold = false;
    bool dim = false;
    bool underline = false;

    bool operator==(const TermStyle &o) const
    {
        return fgMode == o.fgMode
            && fgIndex == o.fgIndex
            && fgRgb == o.fgRgb
            && bold == o.bold
            && dim == o.dim
            && underline == o.underline;
    }
    bool operator!=(const TermStyle &o) const { return !(*this == o); }
    bool isDefault() const { return fgMode == 0 && !bold && !dim && !underline; }
};

struct TermCell {
    QChar ch;
    TermStyle style;
};

static QString xterm256ToHex(int idx, bool darkTheme)
{
    static const char *const kDark16[16] = {
        "#8E8E93", "#FF453A", "#30D158", "#FFD60A",
        "#2997FF", "#BF5AF2", "#64D2FF", "#E5E5EA",
        "#A1A1A6", "#FF6961", "#4CD964", "#FFE640",
        "#5AC8FA", "#DA8FFF", "#70D7FF", "#FFFFFF"
    };
    static const char *const kLight16[16] = {
        "#1D1D1F", "#D70015", "#1F8A3B", "#A85D00",
        "#0071E3", "#8944AB", "#007A8C", "#6E6E73",
        "#86868B", "#FF3B30", "#248A3D", "#C97000",
        "#0A84FF", "#AF52DE", "#0097A7", "#3A3A3C"
    };

    if (idx < 0)
        return QString();
    if (idx < 16)
        return QString::fromLatin1(darkTheme ? kDark16[idx] : kLight16[idx]);

    int r = 0, g = 0, b = 0;
    if (idx < 232) {
        const int c = idx - 16;
        static const int kCube[6] = { 0, 95, 135, 175, 215, 255 };
        r = kCube[(c / 36) % 6];
        g = kCube[(c / 6) % 6];
        b = kCube[c % 6];
    } else if (idx <= 255) {
        const int v = 8 + (idx - 232) * 10;
        r = g = b = v;
    }
    return QStringLiteral("#%1%2%3")
        .arg(r, 2, 16, QLatin1Char('0'))
        .arg(g, 2, 16, QLatin1Char('0'))
        .arg(b, 2, 16, QLatin1Char('0'))
        .toUpper();
}

static QString resolveStyleColorHex(const TermStyle &st, bool darkTheme)
{
    if (st.fgMode == 1)
        return xterm256ToHex(st.fgIndex, darkTheme);
    if (st.fgMode == 2) {
        const int r = static_cast<int>((st.fgRgb >> 16) & 0xFF);
        const int g = static_cast<int>((st.fgRgb >> 8) & 0xFF);
        const int b = static_cast<int>(st.fgRgb & 0xFF);
        return QStringLiteral("#%1%2%3")
            .arg(r, 2, 16, QLatin1Char('0'))
            .arg(g, 2, 16, QLatin1Char('0'))
            .arg(b, 2, 16, QLatin1Char('0'))
            .toUpper();
    }
    if (st.dim)
        return darkTheme ? QStringLiteral("#8E8E93") : QStringLiteral("#86868B");
    return QString();
}

template <typename ParamVec>
static void applySgrParams(const ParamVec &params, TermStyle &style)
{
    if (params.isEmpty()) {
        style = TermStyle{};
        return;
    }

    for (int i = 0; i < params.size(); ++i) {
        const int p = params.at(i);
        if (p == 0) {
            style = TermStyle{};
        } else if (p == 1) {
            style.bold = true;
        } else if (p == 2) {
            style.dim = true;
        } else if (p == 4) {
            style.underline = true;
        } else if (p == 22) {
            style.bold = false;
            style.dim = false;
        } else if (p == 24) {
            style.underline = false;
        } else if (p >= 30 && p <= 37) {
            style.fgMode = 1;
            style.fgIndex = static_cast<quint8>(p - 30);
        } else if (p == 39) {
            style.fgMode = 0;
            style.fgIndex = 0;
            style.fgRgb = 0;
        } else if (p >= 90 && p <= 97) {
            style.fgMode = 1;
            style.fgIndex = static_cast<quint8>(8 + (p - 90));
        } else if (p == 38 || p == 48) {
            // Extended color: 38;5;n (256-color) or 38;2;r;g;b (truecolor).
            // 48;... is background — skip its payload cleanly.
            const bool isFg = (p == 38);
            if (i + 1 < params.size() && params.at(i + 1) == 5 && i + 2 < params.size()) {
                const int colorIdx = qBound(0, params.at(i + 2), 255);
                if (isFg) {
                    if (colorIdx < 16) {
                        style.fgMode = 1;
                        style.fgIndex = static_cast<quint8>(colorIdx);
                    } else {
                        int r = 0, g = 0, b = 0;
                        if (colorIdx < 232) {
                            const int c = colorIdx - 16;
                            static const int kCube[6] = { 0, 95, 135, 175, 215, 255 };
                            r = kCube[(c / 36) % 6];
                            g = kCube[(c / 6) % 6];
                            b = kCube[c % 6];
                        } else {
                            r = g = b = 8 + (colorIdx - 232) * 10;
                        }
                        style.fgMode = 2;
                        style.fgRgb = (static_cast<quint32>(r) << 16)
                                    | (static_cast<quint32>(g) << 8)
                                    | static_cast<quint32>(b);
                    }
                }
                i += 2;
            } else if (i + 1 < params.size() && params.at(i + 1) == 2 && i + 4 < params.size()) {
                if (isFg) {
                    const quint32 r = static_cast<quint32>(qBound(0, params.at(i + 2), 255));
                    const quint32 g = static_cast<quint32>(qBound(0, params.at(i + 3), 255));
                    const quint32 b = static_cast<quint32>(qBound(0, params.at(i + 4), 255));
                    style.fgMode = 2;
                    style.fgRgb = (r << 16) | (g << 8) | b;
                }
                i += 4;
            }
        }
        // Standard BG codes (40..49, 100..107) and unknown codes are ignored cleanly.
    }
}

static QVector<TermCell> renderTerminalCells(const QByteArray &bytes)
{
    QVector<TermCell> cells;
    if (bytes.isEmpty())
        return cells;
    cells.reserve(bytes.size());

    TermStyle curStyle;
    int lineStart = 0;
    int cursor = 0;

    auto putChar = [&](QChar ch) {
        if (cursor < cells.size()) {
            cells[cursor] = TermCell{ ch, curStyle };
        } else {
            while (cells.size() < cursor)
                cells.push_back(TermCell{ QLatin1Char(' '), TermStyle{} });
            cells.push_back(TermCell{ ch, curStyle });
        }
        ++cursor;
    };

    const int len = bytes.size();
    for (int i = 0; i < len; ++i) {
        const unsigned char b = static_cast<unsigned char>(bytes.at(i));

        if (b == 0x1B) {
            if (i + 1 >= len)
                break;
            const unsigned char next = static_cast<unsigned char>(bytes.at(i + 1));

            // CSI sequence: ESC '[' <params 0x30..0x3F>* <intermediates 0x20..0x2F>* <final 0x40..0x7E>
            if (next == '[') {
                int j = i + 2;
                int paramStart = j;
                while (j < len) {
                    const unsigned char c = static_cast<unsigned char>(bytes.at(j));
                    if (c >= 0x40 && c <= 0x7E)
                        break;
                    ++j;
                }
                if (j >= len) {
                    // Truncated CSI at end of chunk — drop cleanly
                    i = len - 1;
                    break;
                }

                const char finalByte = static_cast<char>(bytes.at(j));
                // Parse semicolon-separated numeric parameters without heap allocation (up to 16 params on stack)
                QVarLengthArray<int, 16> params;
                bool hasDigit = false;
                bool privateSeq = false;
                int val = 0;
                for (int k = paramStart; k < j; ++k) {
                    const unsigned char c = static_cast<unsigned char>(bytes.at(k));
                    if (c >= '0' && c <= '9') {
                        val = val * 10 + (c - '0');
                        hasDigit = true;
                    } else if (c == ';') {
                        params.push_back(hasDigit ? val : 0);
                        val = 0;
                        hasDigit = false;
                    } else if (c == '?' || c == '>' || c == '=') {
                        privateSeq = true;
                    }
                }
                if (hasDigit || !params.isEmpty())
                    params.push_back(hasDigit ? val : 0);

                if (!privateSeq) {
                    switch (finalByte) {
                    case 'm':
                        applySgrParams(params, curStyle);
                        break;
                    case 'D': { // CUB: Cursor Backward
                        const int n = (!params.isEmpty() && params.at(0) > 0) ? params.at(0) : 1;
                        cursor = qMax(lineStart, cursor - n);
                        break;
                    }
                    case 'C': { // CUF: Cursor Forward
                        const int n = (!params.isEmpty() && params.at(0) > 0) ? params.at(0) : 1;
                        cursor += n;
                        break;
                    }
                    case 'G': { // CHA: Cursor Horizontal Absolute (1-based)
                        const int col = (!params.isEmpty() && params.at(0) > 0) ? (params.at(0) - 1) : 0;
                        // Avoid padding 100+ phantom spaces on ConPTY wrapped continuation lines
                        cursor = (cells.size() > lineStart) ? (lineStart + col) : lineStart;
                        break;
                    }
                    case 'H': // CUP: Cursor Position (single-line scope: never pad phantom leading spaces on empty ConPTY lines)
                    case 'f': {
                        const int col = (params.size() >= 2 && params.at(1) > 0) ? (params.at(1) - 1) : 0;
                        cursor = (cells.size() > lineStart) ? (lineStart + col) : lineStart;
                        break;
                    }
                    case 'P': { // DCH: Delete Character(s) at cursor
                        const int n = qMax(1, params.isEmpty() ? 1 : params.at(0));
                        if (cursor < cells.size()) {
                            const int count = qMin(n, cells.size() - cursor);
                            cells.remove(cursor, count);
                        }
                        break;
                    }
                    case 'X': { // ECH: Erase Character(s) at cursor
                        const int n = qMax(1, params.isEmpty() ? 1 : params.at(0));
                        const int end = qMin(cells.size(), cursor + n);
                        for (int p = cursor; p < end; ++p)
                            cells[p] = TermCell{ QLatin1Char(' '), TermStyle{} };
                        break;
                    }
                    case 'K': // EL: Erase in Line
                    case 'J': { // ED: Erase in Display (single-line scope)
                        const int mode = params.isEmpty() ? 0 : params.at(0);
                        if (mode == 0) {
                            if (cursor < cells.size())
                                cells.resize(cursor);
                        } else if (mode == 1) {
                            const int end = qMin(cursor, cells.size());
                            for (int p = lineStart; p < end; ++p)
                                cells[p] = TermCell{ QLatin1Char(' '), TermStyle{} };
                        } else if (mode == 2 || mode == 3) {
                            cells.resize(lineStart);
                            cursor = lineStart;
                        }
                        break;
                    }
                    default:
                        break;
                    }
                }

                i = j;
                continue;
            }

            // OSC sequence: ESC ']' ... (BEL or ST)
            if (next == ']') {
                int j = i + 2;
                while (j < len) {
                    const unsigned char c = static_cast<unsigned char>(bytes.at(j));
                    if (c == 0x07) {
                        break;
                    }
                    if (c == 0x1B && j + 1 < len && bytes.at(j + 1) == '\\') {
                        ++j;
                        break;
                    }
                    ++j;
                }
                i = qMin(j, len - 1);
                continue;
            }

            // Other 2-byte ESC sequence (e.g. ESC c, ESC 7, ESC 8)
            ++i;
            continue;
        }

        if (b == '\r') {
            cursor = lineStart;
            continue;
        }
        if (b == '\b') {
            if (cursor > lineStart)
                --cursor;
            continue;
        }
        if (b == '\n') {
            // Preserve embedded newlines if more bytes follow; ignore trailing newlines
            if (i + 1 < len) {
                cursor = cells.size();
                cells.push_back(TermCell{ QLatin1Char('\n'), TermStyle{} });
                lineStart = cells.size();
                cursor = lineStart;
            }
            continue;
        }
        if (b == '\t') {
            const int col = cursor - lineStart;
            const int spaces = 4 - (col % 4);
            for (int s = 0; s < spaces; ++s)
                putChar(QLatin1Char(' '));
            continue;
        }
        if (b >= 32 && b <= 126) {
            putChar(QLatin1Char(static_cast<char>(b)));
            continue;
        }
        if (b >= 0x80) {
            // Decode valid UTF-8 multibyte sequences; fall back to '.' for raw binary bytes
            uint32_t cp = 0;
            int extra = 0;
            if ((b & 0xE0) == 0xC0 && i + 1 < len) {
                const unsigned char b1 = static_cast<unsigned char>(bytes.at(i + 1));
                if ((b1 & 0xC0) == 0x80) {
                    cp = ((b & 0x1Fu) << 6) | (b1 & 0x3Fu);
                    if (cp >= 0x80)
                        extra = 1;
                }
            } else if ((b & 0xF0) == 0xE0 && i + 2 < len) {
                const unsigned char b1 = static_cast<unsigned char>(bytes.at(i + 1));
                const unsigned char b2 = static_cast<unsigned char>(bytes.at(i + 2));
                if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80) {
                    cp = ((b & 0x0Fu) << 12) | ((b1 & 0x3Fu) << 6) | (b2 & 0x3Fu);
                    if (cp >= 0x800 && !(cp >= 0xD800 && cp <= 0xDFFF))
                        extra = 2;
                }
            } else if ((b & 0xF8) == 0xF0 && i + 3 < len) {
                const unsigned char b1 = static_cast<unsigned char>(bytes.at(i + 1));
                const unsigned char b2 = static_cast<unsigned char>(bytes.at(i + 2));
                const unsigned char b3 = static_cast<unsigned char>(bytes.at(i + 3));
                if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80 && (b3 & 0xC0) == 0x80) {
                    cp = ((b & 0x07u) << 18) | ((b1 & 0x3Fu) << 12) | ((b2 & 0x3Fu) << 6) | (b3 & 0x3Fu);
                    if (cp >= 0x10000 && cp <= 0x10FFFF)
                        extra = 3;
                }
            }
            if (extra > 0) {
                if (cp <= 0xFFFF) {
                    putChar(QChar(static_cast<ushort>(cp)));
                } else {
                    const uint32_t adj = cp - 0x10000;
                    putChar(QChar(static_cast<ushort>(0xD800 + (adj >> 10))));
                    putChar(QChar(static_cast<ushort>(0xDC00 + (adj & 0x3FF))));
                }
                i += extra;
            } else {
                putChar(QLatin1Char('.'));
            }
            continue;
        }

        // Other non-printable control bytes (0x00..0x1F, 0x7F)
        if (b != 0x07) // Ignore BEL
            putChar(QLatin1Char('.'));
    }

    return cells;
}

static void appendHtmlEscaped(QString &out, QChar ch, bool prevWasSpace)
{
    if (ch == QLatin1Char('&'))
        out.append(QStringLiteral("&amp;"));
    else if (ch == QLatin1Char('<'))
        out.append(QStringLiteral("&lt;"));
    else if (ch == QLatin1Char('>'))
        out.append(QStringLiteral("&gt;"));
    else if (ch == QLatin1Char('\n'))
        out.append(QStringLiteral("<br/>"));
    else if (ch == QLatin1Char(' ') && prevWasSpace)
        out.append(QChar(0x00A0));
    else
        out.append(ch);
}

} // namespace

QByteArray parseHexPayload(const QString &text, bool *ok)
{
    if (ok)
        *ok = true;

    QString compact;
    compact.reserve(text.size());
    for (int i = 0; i < text.size(); ++i) {
        const QChar ch = text.at(i);
        if (ch == QLatin1Char('0') && i + 1 < text.size()
            && (text.at(i + 1) == QLatin1Char('x') || text.at(i + 1) == QLatin1Char('X'))) {
            const bool atTokenStart = (i == 0)
                || text.at(i - 1).isSpace()
                || text.at(i - 1) == QLatin1Char(',')
                || text.at(i - 1) == QLatin1Char(':')
                || text.at(i - 1) == QLatin1Char('-');
            if (atTokenStart) {
                ++i;
                continue;
            }
        }
        if (ch.isSpace() || ch == QLatin1Char(',') || ch == QLatin1Char(':') || ch == QLatin1Char('-'))
            continue;
        compact.append(ch);
    }

    if (compact.isEmpty())
        return QByteArray();

    if (compact.size() % 2 != 0) {
        if (ok)
            *ok = false;
        return QByteArray();
    }

    for (const QChar ch : compact) {
        const QChar upper = ch.toUpper();
        if (!ch.isDigit() && (upper < QLatin1Char('A') || upper > QLatin1Char('F'))) {
            if (ok)
                *ok = false;
            return QByteArray();
        }
    }

    return QByteArray::fromHex(compact.toLatin1());
}

QString formatHex(const QByteArray &bytes, int maxBytes)
{
    if (bytes.isEmpty())
        return QString();

    static constexpr char kHexDigits[] = "0123456789ABCDEF";
    const int total = bytes.size();
    const int count = (maxBytes > 0 && total > maxBytes) ? maxBytes : total;
    const bool truncated = (count < total);

    QString out;
    out.reserve(count * 3 + (truncated ? 18 : 0));
    const auto *raw = reinterpret_cast<const unsigned char *>(bytes.constData());
    for (int i = 0; i < count; ++i) {
        if (i > 0)
            out.append(QLatin1Char(' '));
        const unsigned char b = raw[i];
        out.append(QLatin1Char(kHexDigits[(b >> 4) & 0xFu]));
        out.append(QLatin1Char(kHexDigits[b & 0xFu]));
    }
    if (truncated)
        out.append(QStringLiteral(" ...(+%1B)").arg(total - count));
    return out;
}

QString formatAscii(const QByteArray &bytes)
{
    if (bytes.isEmpty())
        return QString();

    QString out;
    out.reserve(bytes.size());
    for (int i = 0; i < bytes.size(); ++i) {
        const unsigned char b = static_cast<unsigned char>(bytes.at(i));
        if (b == '\r')
            continue;
        if (b == '\n')
            out.append(QStringLiteral("\\n"));
        else if (b == '\t')
            out.append(QLatin1Char(' '));
        else if (b >= 32 && b <= 126)
            out.append(QLatin1Char(static_cast<char>(b)));
        else
            out.append(QLatin1Char('.'));
    }
    return out;
}

bool hasAnsiEscape(const QByteArray &bytes)
{
    return bytes.contains('\x1B');
}

QString formatTerminalPlainText(const QByteArray &bytes)
{
    if (bytes.isEmpty())
        return QString();

    // Fast path: plain printable ASCII/UTF-8 with no ESC / CR / BS / TAB / control bytes
    // skips the 16 B/char TermCell grid allocation completely.
    bool needsCellRender = false;
    const auto *p = reinterpret_cast<const unsigned char *>(bytes.constData());
    const int n = bytes.size();
    for (int i = 0; i < n; ++i) {
        if (p[i] < 0x20 || p[i] == 0x7F) {
            needsCellRender = true;
            break;
        }
    }
    if (!needsCellRender)
        return QString::fromUtf8(bytes);

    const QVector<TermCell> cells = renderTerminalCells(bytes);
    if (cells.isEmpty())
        return QString();

    QString out;
    out.reserve(cells.size());
    for (const TermCell &cell : cells)
        out.append(cell.ch);
    return out;
}

QString formatTerminalStyledText(const QByteArray &bytes, bool darkTheme)
{
    if (bytes.isEmpty())
        return QString();

    const QVector<TermCell> cells = renderTerminalCells(bytes);
    if (cells.isEmpty())
        return QString();

    QString out;
    out.reserve(cells.size() + 64);

    int i = 0;
    const int n = cells.size();
    bool prevWasSpace = true; // Preserve leading spaces cleanly in HTML/StyledText

    while (i < n) {
        const TermStyle runStyle = cells.at(i).style;
        int j = i + 1;
        while (j < n && cells.at(j).style == runStyle)
            ++j;

        const QString colorHex = resolveStyleColorHex(runStyle, darkTheme);
        if (!colorHex.isEmpty()) {
            out.append(QStringLiteral("<font color=\""));
            out.append(colorHex);
            out.append(QStringLiteral("\">"));
        }
        if (runStyle.bold)
            out.append(QStringLiteral("<b>"));
        if (runStyle.underline)
            out.append(QStringLiteral("<u>"));

        for (int k = i; k < j; ++k) {
            const QChar ch = cells.at(k).ch;
            appendHtmlEscaped(out, ch, prevWasSpace);
            prevWasSpace = (ch == QLatin1Char(' ') || ch == QLatin1Char('\n'));
        }

        if (runStyle.underline)
            out.append(QStringLiteral("</u>"));
        if (runStyle.bold)
            out.append(QStringLiteral("</b>"));
        if (!colorHex.isEmpty())
            out.append(QStringLiteral("</font>"));

        i = j;
    }

    return out;
}

QString formatPlainHighlightedHtml(const QString &plainText,
                                   const QRegularExpression &regex,
                                   const QString &matchBgHex,
                                   const QString &matchFgHex)
{
    if (plainText.isEmpty())
        return QString();

    const int n = plainText.size();
    QVector<bool> isMatch(n, false);
    if (regex.isValid() && !regex.pattern().isEmpty()) {
        auto it = regex.globalMatch(plainText);
        while (it.hasNext()) {
            const QRegularExpressionMatch m = it.next();
            const int start = m.capturedStart();
            const int len = m.capturedLength();
            if (start >= 0 && len > 0) {
                const int end = qMin(n, start + len);
                for (int p = start; p < end; ++p)
                    isMatch[p] = true;
            }
        }
    }

    QString out;
    out.reserve(n + 64);
    bool prevWasSpace = true;
    int i = 0;
    while (i < n) {
        const bool hit = isMatch.at(i);
        int j = i + 1;
        while (j < n && isMatch.at(j) == hit)
            ++j;

        if (hit) {
            out.append(QStringLiteral("<span style=\"background-color:%1;color:%2;font-weight:bold;\">")
                           .arg(matchBgHex, matchFgHex));
        }
        for (int k = i; k < j; ++k) {
            const QChar ch = plainText.at(k);
            appendHtmlEscaped(out, ch, prevWasSpace);
            prevWasSpace = (ch == QLatin1Char(' ') || ch == QLatin1Char('\n'));
        }
        if (hit)
            out.append(QStringLiteral("</span>"));

        i = j;
    }
    return out;
}

QString formatTerminalHighlightedHtml(const QByteArray &bytes,
                                      bool darkTheme,
                                      const QRegularExpression &regex,
                                      const QString &matchBgHex,
                                      const QString &matchFgHex)
{
    if (bytes.isEmpty())
        return QString();

    const QVector<TermCell> cells = renderTerminalCells(bytes);
    if (cells.isEmpty())
        return QString();

    const int n = cells.size();
    QString plain;
    plain.reserve(n);
    for (const TermCell &cell : cells)
        plain.append(cell.ch);

    QVector<bool> isMatch(n, false);
    if (regex.isValid() && !regex.pattern().isEmpty()) {
        auto it = regex.globalMatch(plain);
        while (it.hasNext()) {
            const QRegularExpressionMatch m = it.next();
            const int start = m.capturedStart();
            const int len = m.capturedLength();
            if (start >= 0 && len > 0) {
                const int end = qMin(n, start + len);
                for (int p = start; p < end; ++p)
                    isMatch[p] = true;
            }
        }
    }

    QString out;
    out.reserve(n + 96);
    bool prevWasSpace = true;
    int i = 0;
    while (i < n) {
        const bool hit = isMatch.at(i);
        const TermStyle runStyle = cells.at(i).style;
        int j = i + 1;
        while (j < n && isMatch.at(j) == hit && (hit || cells.at(j).style == runStyle))
            ++j;

        if (hit) {
            out.append(QStringLiteral("<span style=\"background-color:%1;color:%2;font-weight:bold;\">")
                           .arg(matchBgHex, matchFgHex));
            for (int k = i; k < j; ++k) {
                const QChar ch = cells.at(k).ch;
                appendHtmlEscaped(out, ch, prevWasSpace);
                prevWasSpace = (ch == QLatin1Char(' ') || ch == QLatin1Char('\n'));
            }
            out.append(QStringLiteral("</span>"));
        } else {
            const QString colorHex = resolveStyleColorHex(runStyle, darkTheme);
            const bool needSpan = !colorHex.isEmpty() || runStyle.bold || runStyle.underline;
            if (needSpan) {
                out.append(QStringLiteral("<span style=\""));
                if (!colorHex.isEmpty())
                    out.append(QStringLiteral("color:%1;").arg(colorHex));
                if (runStyle.bold)
                    out.append(QStringLiteral("font-weight:bold;"));
                if (runStyle.underline)
                    out.append(QStringLiteral("text-decoration:underline;"));
                out.append(QStringLiteral("\">"));
            }
            for (int k = i; k < j; ++k) {
                const QChar ch = cells.at(k).ch;
                appendHtmlEscaped(out, ch, prevWasSpace);
                prevWasSpace = (ch == QLatin1Char(' ') || ch == QLatin1Char('\n'));
            }
            if (needSpan)
                out.append(QStringLiteral("</span>"));
        }

        i = j;
    }

    return out;
}

QByteArray applyNewline(QByteArray payload, const QString &newlineMode)
{
    const QString mode = newlineMode.trimmed().toUpper();
    if (mode == QStringLiteral("CR"))
        payload.append('\r');
    else if (mode == QStringLiteral("LF"))
        payload.append('\n');
    else if (mode == QStringLiteral("CRLF"))
        payload.append("\r\n");

    return payload;
}

quint16 crc16Modbus(const char *data, int len)
{
    quint16 crc = 0xFFFF;
    if (!data || len <= 0)
        return crc;
    for (int i = 0; i < len; ++i) {
        crc ^= static_cast<quint8>(data[i]);
        for (int bit = 0; bit < 8; ++bit) {
            if (crc & 0x0001)
                crc = static_cast<quint16>((crc >> 1) ^ 0xA001);
            else
                crc >>= 1;
        }
    }
    return crc;
}

quint16 crc16Modbus(const QByteArray &data)
{
    return crc16Modbus(data.constData(), data.size());
}

quint16 crc16Ccitt(const QByteArray &data)
{
    quint16 crc = 0xFFFF;
    for (int i = 0; i < data.size(); ++i) {
        crc ^= static_cast<quint16>(static_cast<quint8>(data.at(i))) << 8;
        for (int bit = 0; bit < 8; ++bit) {
            if (crc & 0x8000)
                crc = static_cast<quint16>((crc << 1) ^ 0x1021);
            else
                crc = static_cast<quint16>(crc << 1);
        }
    }
    return crc;
}

quint32 crc32Ieee(const QByteArray &data)
{
    quint32 crc = 0xFFFFFFFFu;
    for (int i = 0; i < data.size(); ++i) {
        crc ^= static_cast<quint8>(data.at(i));
        for (int bit = 0; bit < 8; ++bit) {
            if (crc & 1u)
                crc = (crc >> 1) ^ 0xEDB88320u;
            else
                crc >>= 1;
        }
    }
    return ~crc;
}

quint8 checksumSum8(const QByteArray &data)
{
    quint8 sum = 0;
    for (char c : data)
        sum = static_cast<quint8>(sum + static_cast<quint8>(c));
    return sum;
}

quint8 checksumXor8(const QByteArray &data)
{
    quint8 x = 0;
    for (char c : data)
        x ^= static_cast<quint8>(c);
    return x;
}

QByteArray appendChecksum(QByteArray payload, const QString &checksumMode)
{
    const QString mode = checksumMode.trimmed().toUpper();
    if (mode.isEmpty() || mode == QStringLiteral("NONE") || payload.isEmpty())
        return payload;

    if (mode == QStringLiteral("CRC16-MODBUS") || mode == QStringLiteral("CRC16-MODBUS-LE")) {
        const quint16 crc = crc16Modbus(payload);
        payload.append(static_cast<char>(crc & 0xFF));
        payload.append(static_cast<char>((crc >> 8) & 0xFF));
    } else if (mode == QStringLiteral("CRC16-MODBUS-BE")) {
        const quint16 crc = crc16Modbus(payload);
        payload.append(static_cast<char>((crc >> 8) & 0xFF));
        payload.append(static_cast<char>(crc & 0xFF));
    } else if (mode == QStringLiteral("CRC16-CCITT")) {
        const quint16 crc = crc16Ccitt(payload);
        payload.append(static_cast<char>((crc >> 8) & 0xFF));
        payload.append(static_cast<char>(crc & 0xFF));
    } else if (mode == QStringLiteral("SUM8")) {
        payload.append(static_cast<char>(checksumSum8(payload)));
    } else if (mode == QStringLiteral("XOR8")) {
        payload.append(static_cast<char>(checksumXor8(payload)));
    }

    return payload;
}

QString makeCsvField(const QString &value)
{
    QString out = value;
    out.replace(QLatin1Char('"'), QStringLiteral("\"\""));
    return QStringLiteral("\"") + out + QStringLiteral("\"");
}

QString formatByteRate(double bytesPerSec)
{
    if (bytesPerSec < 1024.0)
        return QStringLiteral("%1 B/s").arg(static_cast<qint64>(bytesPerSec + 0.5));
    if (bytesPerSec < 1024.0 * 1024.0)
        return QStringLiteral("%1 KB/s").arg(bytesPerSec / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 MB/s").arg(bytesPerSec / (1024.0 * 1024.0), 0, 'f', 2);
}

} // namespace ProtocolUtils
