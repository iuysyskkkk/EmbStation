#include "CryptoEngine.h"

#include <QCryptographicHash>
#include <QFile>
#include <QMessageAuthenticationCode>
#include <QRandomGenerator>
#include <array>
#include <cstring>

namespace {

inline quint8 rotl8(quint8 v, int shift)
{
    return static_cast<quint8>((v << shift) | (v >> (8 - shift)));
}

inline quint32 rotl32(quint32 v, int shift)
{
    return (v << shift) | (v >> (32 - shift));
}

inline quint32 loadBE32(const quint8 *p)
{
    return (static_cast<quint32>(p[0]) << 24)
         | (static_cast<quint32>(p[1]) << 16)
         | (static_cast<quint32>(p[2]) << 8)
         | static_cast<quint32>(p[3]);
}

inline void storeBE32(quint8 *p, quint32 v)
{
    p[0] = static_cast<quint8>((v >> 24) & 0xFFu);
    p[1] = static_cast<quint8>((v >> 16) & 0xFFu);
    p[2] = static_cast<quint8>((v >> 8) & 0xFFu);
    p[3] = static_cast<quint8>(v & 0xFFu);
}

inline quint32 loadLE32(const quint8 *p)
{
    return static_cast<quint32>(p[0])
         | (static_cast<quint32>(p[1]) << 8)
         | (static_cast<quint32>(p[2]) << 16)
         | (static_cast<quint32>(p[3]) << 24);
}

inline void storeLE32(quint8 *p, quint32 v)
{
    p[0] = static_cast<quint8>(v & 0xFFu);
    p[1] = static_cast<quint8>((v >> 8) & 0xFFu);
    p[2] = static_cast<quint8>((v >> 16) & 0xFFu);
    p[3] = static_cast<quint8>((v >> 24) & 0xFFu);
}

// Generic GF(2^8) multiplication modulo irreducible polynomial poly (without x^8 term)
quint8 gfMul(quint8 a, quint8 b, quint8 poly)
{
    quint8 result = 0;
    for (int i = 0; i < 8; ++i) {
        if (b & 1u)
            result ^= a;
        const bool hiBit = (a & 0x80u) != 0;
        a <<= 1;
        if (hiBit)
            a ^= poly;
        b >>= 1;
    }
    return result;
}

quint8 gfInv(quint8 x, quint8 poly)
{
    if (x == 0)
        return 0;
    // x^254 = x^-1 in GF(2^8)
    quint8 acc = 1;
    quint8 base = x;
    int exp = 254;
    while (exp > 0) {
        if (exp & 1)
            acc = gfMul(acc, base, poly);
        base = gfMul(base, base, poly);
        exp >>= 1;
    }
    return acc;
}

// ── Padding helpers (16-byte block ciphers) ─────────────────────────
QByteArray applyPadding(const QByteArray &in, const QString &padding, bool *ok, QString *err)
{
    const QString pad = padding.trimmed().toUpper();
    if (pad == QStringLiteral("NONE")) {
        if ((in.size() % 16) != 0) {
            if (ok) *ok = false;
            if (err) *err = QStringLiteral("Input length (%1 B) must be a multiple of 16 bytes for No Padding").arg(in.size());
            return {};
        }
        if (ok) *ok = true;
        return in;
    }
    if (pad == QStringLiteral("ZERO")) {
        QByteArray out = in;
        const int rem = out.size() % 16;
        if (rem != 0 || out.isEmpty())
            out.append(16 - rem, '\0');
        if (ok) *ok = true;
        return out;
    }
    // PKCS#7 default
    QByteArray out = in;
    const int padLen = 16 - (out.size() % 16);
    out.append(padLen, static_cast<char>(padLen));
    if (ok) *ok = true;
    return out;
}

QByteArray removePadding(const QByteArray &in, const QString &padding, bool *ok, QString *err)
{
    const QString pad = padding.trimmed().toUpper();
    if (pad == QStringLiteral("NONE")) {
        if (ok) *ok = true;
        return in;
    }
    if (pad == QStringLiteral("ZERO")) {
        int end = in.size();
        while (end > 0 && in.at(end - 1) == '\0')
            --end;
        if (ok) *ok = true;
        return in.left(end);
    }
    // PKCS#7 validation
    if (in.isEmpty() || (in.size() % 16) != 0) {
        if (ok) *ok = false;
        if (err) *err = QStringLiteral("Invalid ciphertext length for PKCS#7 unpadding");
        return {};
    }
    const quint8 padLen = static_cast<quint8>(in.back());
    if (padLen == 0 || padLen > 16 || padLen > in.size()) {
        if (ok) *ok = false;
        if (err) *err = QStringLiteral("Invalid PKCS#7 padding (check Key, IV, or Mode)");
        return {};
    }
    for (int i = 0; i < padLen; ++i) {
        if (static_cast<quint8>(in.at(in.size() - 1 - i)) != padLen) {
            if (ok) *ok = false;
            if (err) *err = QStringLiteral("Invalid PKCS#7 padding bytes (check Key, IV, or Mode)");
            return {};
        }
    }
    if (ok) *ok = true;
    return in.left(in.size() - padLen);
}

// ── AES (FIPS-197) — Algebraic S-box initialization ────────────────
struct AesTables {
    std::array<quint8, 256> sbox{};
    std::array<quint8, 256> invSbox{};
    std::array<quint8, 16> rcon{};
    std::array<quint8, 256> mul2{};
    std::array<quint8, 256> mul3{};
    std::array<quint8, 256> mul9{};
    std::array<quint8, 256> mul11{};
    std::array<quint8, 256> mul13{};
    std::array<quint8, 256> mul14{};

    AesTables()
    {
        for (int i = 0; i < 256; ++i) {
            const quint8 u = static_cast<quint8>(i);
            const quint8 b = gfInv(u, 0x1Bu);
            const quint8 s = static_cast<quint8>(b ^ rotl8(b, 1) ^ rotl8(b, 2) ^ rotl8(b, 3) ^ rotl8(b, 4) ^ 0x63u);
            sbox[i] = s;
            invSbox[s] = u;
            mul2[i]  = gfMul(u, 2,  0x1Bu);
            mul3[i]  = gfMul(u, 3,  0x1Bu);
            mul9[i]  = gfMul(u, 9,  0x1Bu);
            mul11[i] = gfMul(u, 11, 0x1Bu);
            mul13[i] = gfMul(u, 13, 0x1Bu);
            mul14[i] = gfMul(u, 14, 0x1Bu);
        }
        rcon[0] = 0x00;
        quint8 rc = 0x01;
        for (int i = 1; i < 16; ++i) {
            rcon[i] = rc;
            rc = gfMul(rc, 0x02u, 0x1Bu);
        }
    }
};

const AesTables &aesTables()
{
    static const AesTables tables;
    return tables;
}

struct AesContext {
    int nr = 10;
    std::array<quint32, 60> rk{};

    bool init(const QByteArray &key)
    {
        const int nk = key.size() / 4;
        if (key.size() != 16 && key.size() != 24 && key.size() != 32)
            return false;
        nr = nk + 6;
        const auto &tbl = aesTables();
        const auto *kb = reinterpret_cast<const quint8 *>(key.constData());
        for (int i = 0; i < nk; ++i)
            rk[i] = loadBE32(kb + i * 4);

        const int totalWords = 4 * (nr + 1);
        for (int i = nk; i < totalWords; ++i) {
            quint32 temp = rk[i - 1];
            if ((i % nk) == 0) {
                temp = rotl32(temp, 8);
                temp = (static_cast<quint32>(tbl.sbox[(temp >> 24) & 0xFFu]) << 24)
                     | (static_cast<quint32>(tbl.sbox[(temp >> 16) & 0xFFu]) << 16)
                     | (static_cast<quint32>(tbl.sbox[(temp >> 8) & 0xFFu]) << 8)
                     | static_cast<quint32>(tbl.sbox[temp & 0xFFu]);
                temp ^= static_cast<quint32>(tbl.rcon[i / nk]) << 24;
            } else if (nk > 6 && (i % nk) == 4) {
                temp = (static_cast<quint32>(tbl.sbox[(temp >> 24) & 0xFFu]) << 24)
                     | (static_cast<quint32>(tbl.sbox[(temp >> 16) & 0xFFu]) << 16)
                     | (static_cast<quint32>(tbl.sbox[(temp >> 8) & 0xFFu]) << 8)
                     | static_cast<quint32>(tbl.sbox[temp & 0xFFu]);
            }
            rk[i] = rk[i - nk] ^ temp;
        }
        return true;
    }

    void addRoundKey(quint8 state[16], int round) const
    {
        for (int c = 0; c < 4; ++c) {
            const quint32 w = rk[round * 4 + c];
            state[c * 4 + 0] ^= static_cast<quint8>((w >> 24) & 0xFFu);
            state[c * 4 + 1] ^= static_cast<quint8>((w >> 16) & 0xFFu);
            state[c * 4 + 2] ^= static_cast<quint8>((w >> 8) & 0xFFu);
            state[c * 4 + 3] ^= static_cast<quint8>(w & 0xFFu);
        }
    }

    void encryptBlock(const quint8 in[16], quint8 out[16]) const
    {
        const auto &tbl = aesTables();
        const auto &sbox = tbl.sbox;
        const auto &m2 = tbl.mul2;
        const auto &m3 = tbl.mul3;
        quint8 s[16];
        std::memcpy(s, in, 16);
        addRoundKey(s, 0);

        for (int r = 1; r <= nr; ++r) {
            for (int i = 0; i < 16; ++i)
                s[i] = sbox[s[i]];

            // ShiftRows (column-major state)
            quint8 t = s[1]; s[1] = s[5]; s[5] = s[9]; s[9] = s[13]; s[13] = t;
            t = s[2]; s[2] = s[10]; s[10] = t; t = s[6]; s[6] = s[14]; s[14] = t;
            t = s[15]; s[15] = s[11]; s[11] = s[7]; s[7] = s[3]; s[3] = t;

            if (r < nr) {
                // Table-driven MixColumns (~15x faster than scalar gfMul loop)
                for (int c = 0; c < 4; ++c) {
                    const int i = c * 4;
                    const quint8 a0 = s[i], a1 = s[i + 1], a2 = s[i + 2], a3 = s[i + 3];
                    s[i + 0] = m2[a0] ^ m3[a1] ^ a2 ^ a3;
                    s[i + 1] = a0 ^ m2[a1] ^ m3[a2] ^ a3;
                    s[i + 2] = a0 ^ a1 ^ m2[a2] ^ m3[a3];
                    s[i + 3] = m3[a0] ^ a1 ^ a2 ^ m2[a3];
                }
            }
            addRoundKey(s, r);
        }
        std::memcpy(out, s, 16);
    }

    void decryptBlock(const quint8 in[16], quint8 out[16]) const
    {
        const auto &tbl = aesTables();
        const auto &invSbox = tbl.invSbox;
        const auto &m9 = tbl.mul9;
        const auto &m11 = tbl.mul11;
        const auto &m13 = tbl.mul13;
        const auto &m14 = tbl.mul14;
        quint8 s[16];
        std::memcpy(s, in, 16);
        addRoundKey(s, nr);

        for (int r = nr - 1; r >= 0; --r) {
            // InvShiftRows
            quint8 t = s[13]; s[13] = s[9]; s[9] = s[5]; s[5] = s[1]; s[1] = t;
            t = s[2]; s[2] = s[10]; s[10] = t; t = s[6]; s[6] = s[14]; s[14] = t;
            t = s[3]; s[3] = s[7]; s[7] = s[11]; s[11] = s[15]; s[15] = t;

            for (int i = 0; i < 16; ++i)
                s[i] = invSbox[s[i]];

            addRoundKey(s, r);

            if (r > 0) {
                for (int c = 0; c < 4; ++c) {
                    const int i = c * 4;
                    const quint8 a0 = s[i], a1 = s[i + 1], a2 = s[i + 2], a3 = s[i + 3];
                    s[i + 0] = m14[a0] ^ m11[a1] ^ m13[a2] ^ m9[a3];
                    s[i + 1] = m9[a0] ^ m14[a1] ^ m11[a2] ^ m13[a3];
                    s[i + 2] = m13[a0] ^ m9[a1] ^ m14[a2] ^ m11[a3];
                    s[i + 3] = m11[a0] ^ m13[a1] ^ m9[a2] ^ m14[a3];
                }
            }
        }
        std::memcpy(out, s, 16);
    }
};

// ── SM4 (GB/T 32907-2016) — Algebraic S-box & CK generation ────────
struct Sm4Tables {
    std::array<quint8, 256> sbox{};
    std::array<quint32, 32> ck{};

    static quint8 sm4Affine(quint8 u)
    {
        // GB/T 32907-2016 SM4 S-box affine map A(u) over GF(2)^8 (constant 0xD3)
        // Row 0 = 0xA7 rotated LEFT per row: y_i = parity(rotl8(0xA7, i) & u) ^ c_i
        quint8 y = 0;
        for (int i = 0; i < 8; ++i) {
            const quint8 row = rotl8(0xA7u, i);
            quint8 prod = static_cast<quint8>(row & u);
            prod ^= (prod >> 4);
            prod ^= (prod >> 2);
            prod ^= (prod >> 1);
            if (prod & 1u)
                y |= static_cast<quint8>(1u << i);
        }
        return static_cast<quint8>(y ^ 0xD3u);
    }

    Sm4Tables()
    {
        // Irreducible polynomial for SM4 GF(2^8): x^8 + x^7 + x^6 + x^5 + x^4 + x^2 + 1 = 0x1F5 -> low byte 0xF5
        for (int i = 0; i < 256; ++i) {
            const quint8 t1 = sm4Affine(static_cast<quint8>(i));
            const quint8 inv = gfInv(t1, 0xF5u);
            sbox[i] = sm4Affine(inv);
        }
        // System parameters CK_i: each byte j of CK_i is ((4*i + j) * 7) mod 256
        for (int i = 0; i < 32; ++i) {
            const quint8 b0 = static_cast<quint8>(((4 * i + 0) * 7) & 0xFF);
            const quint8 b1 = static_cast<quint8>(((4 * i + 1) * 7) & 0xFF);
            const quint8 b2 = static_cast<quint8>(((4 * i + 2) * 7) & 0xFF);
            const quint8 b3 = static_cast<quint8>(((4 * i + 3) * 7) & 0xFF);
            ck[i] = (static_cast<quint32>(b0) << 24)
                  | (static_cast<quint32>(b1) << 16)
                  | (static_cast<quint32>(b2) << 8)
                  | static_cast<quint32>(b3);
        }
    }
};

const Sm4Tables &sm4Tables()
{
    static const Sm4Tables tables;
    return tables;
}

struct Sm4Context {
    std::array<quint32, 32> rk{};

    static quint32 tau(quint32 a)
    {
        const auto &sb = sm4Tables().sbox;
        return (static_cast<quint32>(sb[(a >> 24) & 0xFFu]) << 24)
             | (static_cast<quint32>(sb[(a >> 16) & 0xFFu]) << 16)
             | (static_cast<quint32>(sb[(a >> 8) & 0xFFu]) << 8)
             | static_cast<quint32>(sb[a & 0xFFu]);
    }

    static quint32 lCipher(quint32 b)
    {
        return b ^ rotl32(b, 2) ^ rotl32(b, 10) ^ rotl32(b, 18) ^ rotl32(b, 24);
    }

    static quint32 lKey(quint32 b)
    {
        return b ^ rotl32(b, 13) ^ rotl32(b, 23);
    }

    bool init(const QByteArray &key)
    {
        if (key.size() != 16)
            return false;
        static constexpr quint32 kFk[4] = { 0xA3B1BAC6u, 0x56AA3350u, 0x677D9197u, 0xB27022DCu };
        const auto *kb = reinterpret_cast<const quint8 *>(key.constData());
        quint32 k[36];
        for (int i = 0; i < 4; ++i)
            k[i] = loadBE32(kb + i * 4) ^ kFk[i];

        const auto &ck = sm4Tables().ck;
        for (int i = 0; i < 32; ++i) {
            k[i + 4] = k[i] ^ lKey(tau(k[i + 1] ^ k[i + 2] ^ k[i + 3] ^ ck[i]));
            rk[i] = k[i + 4];
        }
        return true;
    }

    void cryptBlock(const quint8 in[16], quint8 out[16], bool encrypt) const
    {
        quint32 x[36];
        for (int i = 0; i < 4; ++i)
            x[i] = loadBE32(in + i * 4);
        for (int i = 0; i < 32; ++i) {
            const quint32 roundKey = encrypt ? rk[i] : rk[31 - i];
            x[i + 4] = x[i] ^ lCipher(tau(x[i + 1] ^ x[i + 2] ^ x[i + 3] ^ roundKey));
        }
        storeBE32(out + 0, x[35]);
        storeBE32(out + 4, x[34]);
        storeBE32(out + 8, x[33]);
        storeBE32(out + 12, x[32]);
    }
};

void incrementCounterBE(quint8 ctr[16])
{
    for (int i = 15; i >= 0; --i) {
        if (++ctr[i] != 0)
            break;
    }
}

void cmacLeftShift(const quint8 in[16], quint8 out[16])
{
    quint8 carry = 0;
    for (int i = 15; i >= 0; --i) {
        const quint8 nextCarry = (in[i] & 0x80u) ? 1u : 0u;
        out[i] = static_cast<quint8>((in[i] << 1) | carry);
        carry = nextCarry;
    }
}

bool mapHashAlgorithm(const QString &name, QCryptographicHash::Algorithm *out)
{
    const QString u = name.trimmed().toUpper();
    if (u == QStringLiteral("MD5")) { *out = QCryptographicHash::Md5; return true; }
    if (u == QStringLiteral("SHA-1") || u == QStringLiteral("SHA1")) { *out = QCryptographicHash::Sha1; return true; }
    if (u == QStringLiteral("SHA-224") || u == QStringLiteral("SHA224")) { *out = QCryptographicHash::Sha224; return true; }
    if (u == QStringLiteral("SHA-256") || u == QStringLiteral("SHA256")) { *out = QCryptographicHash::Sha256; return true; }
    if (u == QStringLiteral("SHA-384") || u == QStringLiteral("SHA384")) { *out = QCryptographicHash::Sha384; return true; }
    if (u == QStringLiteral("SHA-512") || u == QStringLiteral("SHA512")) { *out = QCryptographicHash::Sha512; return true; }
    if (u == QStringLiteral("SHA3-256")) { *out = QCryptographicHash::Sha3_256; return true; }
    if (u == QStringLiteral("SHA3-512")) { *out = QCryptographicHash::Sha3_512; return true; }
    if (u == QStringLiteral("BLAKE2B-256")) { *out = QCryptographicHash::Blake2b_256; return true; }
    if (u == QStringLiteral("BLAKE2B-512")) { *out = QCryptographicHash::Blake2b_512; return true; }
    return false;
}

} // namespace

QByteArray CryptoEngine::computeHash(const QByteArray &data, const QString &algorithm, bool *ok)
{
    QCryptographicHash::Algorithm alg;
    if (!mapHashAlgorithm(algorithm, &alg)) {
        if (ok) *ok = false;
        return {};
    }
    if (ok) *ok = true;
    return QCryptographicHash::hash(data, alg);
}

QByteArray CryptoEngine::computeHmac(const QByteArray &data, const QByteArray &key,
                                     const QString &hashAlgorithm, bool *ok)
{
    QCryptographicHash::Algorithm alg;
    if (!mapHashAlgorithm(hashAlgorithm, &alg)) {
        if (ok) *ok = false;
        return {};
    }
    if (ok) *ok = true;
    return QMessageAuthenticationCode::hash(data, key, alg);
}

QVariantMap CryptoEngine::computeAllHashes(const QByteArray &data, const QByteArray &hmacKey)
{
    QVariantMap out;
    auto hex = [](const QByteArray &b) { return QString::fromLatin1(b.toHex().toUpper()); };

    out.insert(QStringLiteral("md5"), hex(QCryptographicHash::hash(data, QCryptographicHash::Md5)));
    out.insert(QStringLiteral("sha1"), hex(QCryptographicHash::hash(data, QCryptographicHash::Sha1)));
    out.insert(QStringLiteral("sha256"), hex(QCryptographicHash::hash(data, QCryptographicHash::Sha256)));
    out.insert(QStringLiteral("sha512"), hex(QCryptographicHash::hash(data, QCryptographicHash::Sha512)));
    out.insert(QStringLiteral("sha3_256"), hex(QCryptographicHash::hash(data, QCryptographicHash::Sha3_256)));
    out.insert(QStringLiteral("blake2b_256"), hex(QCryptographicHash::hash(data, QCryptographicHash::Blake2b_256)));

    if (!hmacKey.isEmpty()) {
        out.insert(QStringLiteral("hmac_md5"), hex(QMessageAuthenticationCode::hash(data, hmacKey, QCryptographicHash::Md5)));
        out.insert(QStringLiteral("hmac_sha1"), hex(QMessageAuthenticationCode::hash(data, hmacKey, QCryptographicHash::Sha1)));
        out.insert(QStringLiteral("hmac_sha256"), hex(QMessageAuthenticationCode::hash(data, hmacKey, QCryptographicHash::Sha256)));
        out.insert(QStringLiteral("hmac_sha512"), hex(QMessageAuthenticationCode::hash(data, hmacKey, QCryptographicHash::Sha512)));
    } else {
        out.insert(QStringLiteral("hmac_md5"), QString());
        out.insert(QStringLiteral("hmac_sha1"), QString());
        out.insert(QStringLiteral("hmac_sha256"), QString());
        out.insert(QStringLiteral("hmac_sha512"), QString());
    }
    out.insert(QStringLiteral("byteCount"), data.size());
    out.insert(QStringLiteral("ok"), true);
    return out;
}

bool CryptoEngine::parseSizeOrOffset(const QString &text, qint64 *outValue)
{
    QString s = text.trimmed();
    s.remove(QLatin1Char('_'));
    s.remove(QLatin1Char(' '));
    s.remove(QLatin1Char(','));
    if (s.isEmpty())
        return false;

    bool ok = false;
    qint64 val = 0;
    if (s.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive))
        val = s.mid(2).toLongLong(&ok, 16);
    else
        val = s.toLongLong(&ok, 10);

    if (!ok || val < 0)
        return false;
    if (outValue)
        *outValue = val;
    return true;
}

bool CryptoEngine::resolveByteRange(qint64 fileSize,
                                    bool useRange,
                                    const QString &startText,
                                    const QString &endOrLenText,
                                    bool useEndOffset,
                                    qint64 *outOffset,
                                    qint64 *outLength,
                                    QString *outError)
{
    if (!useRange) {
        if (outOffset) *outOffset = 0;
        if (outLength) *outLength = fileSize;
        return true;
    }

    qint64 start = 0;
    if (!startText.trimmed().isEmpty()) {
        if (!parseSizeOrOffset(startText, &start)) {
            if (outError) *outError = QStringLiteral("Invalid start offset: %1 (use decimal or 0xHEX)").arg(startText);
            return false;
        }
    }
    if (start > fileSize) {
        if (outError) *outError = QStringLiteral("Start offset (0x%1) exceeds file size (%2 B)")
                                      .arg(start, 0, 16).toUpper().arg(fileSize);
        return false;
    }

    qint64 len = fileSize - start;
    if (!endOrLenText.trimmed().isEmpty()) {
        qint64 second = 0;
        if (!parseSizeOrOffset(endOrLenText, &second)) {
            if (outError) *outError = QStringLiteral("Invalid %1: %2 (use decimal or 0xHEX)")
                                          .arg(useEndOffset ? QStringLiteral("end offset") : QStringLiteral("length"),
                                               endOrLenText);
            return false;
        }
        if (useEndOffset) {
            if (second < start) {
                if (outError) *outError = QStringLiteral("End offset must be >= start offset");
                return false;
            }
            if (second > fileSize)
                second = fileSize;
            len = second - start;
        } else {
            len = qMin(second, fileSize - start);
        }
    }

    if (outOffset) *outOffset = start;
    if (outLength) *outLength = len;
    return true;
}

bool CryptoEngine::readFileSlice(const QString &filePath,
                                 qint64 offset,
                                 qint64 length,
                                 QByteArray *outData,
                                 QString *outError,
                                 qint64 maxBytes)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (outError) *outError = QStringLiteral("Cannot open file: %1").arg(file.errorString());
        return false;
    }
    const qint64 fsize = file.size();
    if (offset < 0 || offset > fsize) {
        if (outError) *outError = QStringLiteral("Offset out of range");
        return false;
    }
    const qint64 avail = fsize - offset;
    const qint64 toRead = (length < 0) ? avail : qMin(length, avail);
    if (toRead > maxBytes) {
        if (outError) *outError = QStringLiteral("Selected range (%1 B) exceeds %2 MB cipher limit")
                                      .arg(toRead).arg(maxBytes / (1024 * 1024));
        return false;
    }
    if (!file.seek(offset)) {
        if (outError) *outError = QStringLiteral("Failed to seek to offset %1").arg(offset);
        return false;
    }
    QByteArray data = file.read(toRead);
    file.close();
    if (data.size() != toRead) {
        if (outError) *outError = QStringLiteral("Short read (%1 / %2 bytes)").arg(data.size()).arg(toRead);
        return false;
    }
    if (outData)
        *outData = std::move(data);
    return true;
}

QVariantMap CryptoEngine::computeFileHashes(const QString &filePath, const QByteArray &hmacKey)
{
    return computeFileHashesRange(filePath, 0, -1, hmacKey);
}

QVariantMap CryptoEngine::computeFileHashesRange(const QString &filePath,
                                                 qint64 offset,
                                                 qint64 length,
                                                 const QByteArray &hmacKey)
{
    QVariantMap out;
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        out.insert(QStringLiteral("ok"), false);
        out.insert(QStringLiteral("error"), QStringLiteral("Cannot open file: %1").arg(file.errorString()));
        return out;
    }

    const qint64 fsize = file.size();
    if (offset < 0 || offset > fsize) {
        out.insert(QStringLiteral("ok"), false);
        out.insert(QStringLiteral("error"), QStringLiteral("Start offset exceeds file size (%1 B)").arg(fsize));
        return out;
    }
    if (offset > 0 && !file.seek(offset)) {
        out.insert(QStringLiteral("ok"), false);
        out.insert(QStringLiteral("error"), QStringLiteral("Failed to seek file to offset %1").arg(offset));
        return out;
    }

    qint64 remaining = (length < 0) ? (fsize - offset) : qMin(length, fsize - offset);

    QCryptographicHash md5(QCryptographicHash::Md5);
    QCryptographicHash sha1(QCryptographicHash::Sha1);
    QCryptographicHash sha256(QCryptographicHash::Sha256);
    QCryptographicHash sha512(QCryptographicHash::Sha512);
    QCryptographicHash sha3(QCryptographicHash::Sha3_256);
    QCryptographicHash blake2(QCryptographicHash::Blake2b_256);

    QMessageAuthenticationCode hMd5(QCryptographicHash::Md5, hmacKey);
    QMessageAuthenticationCode hSha1(QCryptographicHash::Sha1, hmacKey);
    QMessageAuthenticationCode hSha256(QCryptographicHash::Sha256, hmacKey);
    QMessageAuthenticationCode hSha512(QCryptographicHash::Sha512, hmacKey);

    qint64 total = 0;
    QByteArray buf;
    buf.resize(65536);
    while (remaining > 0 && !file.atEnd()) {
        const qint64 want = qMin<qint64>(buf.size(), remaining);
        const qint64 n = file.read(buf.data(), want);
        if (n <= 0)
            break;
        const QByteArrayView view(buf.constData(), static_cast<qsizetype>(n));
        md5.addData(view);
        sha1.addData(view);
        sha256.addData(view);
        sha512.addData(view);
        sha3.addData(view);
        blake2.addData(view);
        if (!hmacKey.isEmpty()) {
            hMd5.addData(view);
            hSha1.addData(view);
            hSha256.addData(view);
            hSha512.addData(view);
        }
        total += n;
        remaining -= n;
    }
    file.close();

    auto hex = [](const QByteArray &b) { return QString::fromLatin1(b.toHex().toUpper()); };
    out.insert(QStringLiteral("md5"), hex(md5.result()));
    out.insert(QStringLiteral("sha1"), hex(sha1.result()));
    out.insert(QStringLiteral("sha256"), hex(sha256.result()));
    out.insert(QStringLiteral("sha512"), hex(sha512.result()));
    out.insert(QStringLiteral("sha3_256"), hex(sha3.result()));
    out.insert(QStringLiteral("blake2b_256"), hex(blake2.result()));
    out.insert(QStringLiteral("hmac_md5"), hmacKey.isEmpty() ? QString() : hex(hMd5.result()));
    out.insert(QStringLiteral("hmac_sha1"), hmacKey.isEmpty() ? QString() : hex(hSha1.result()));
    out.insert(QStringLiteral("hmac_sha256"), hmacKey.isEmpty() ? QString() : hex(hSha256.result()));
    out.insert(QStringLiteral("hmac_sha512"), hmacKey.isEmpty() ? QString() : hex(hSha512.result()));
    out.insert(QStringLiteral("byteCount"), total);
    out.insert(QStringLiteral("fileSize"), fsize);
    out.insert(QStringLiteral("offset"), offset);
    out.insert(QStringLiteral("ok"), true);
    return out;
}

CryptoEngine::Result CryptoEngine::aesCrypt(bool encrypt,
                                            const QByteArray &input,
                                            const QByteArray &key,
                                            const QByteArray &iv,
                                            const QString &mode,
                                            const QString &padding)
{
    Result res;
    AesContext ctx;
    if (!ctx.init(key)) {
        res.error = QStringLiteral("AES key must be 16, 24, or 32 bytes (got %1)").arg(key.size());
        return res;
    }

    const QString m = mode.trimmed().toUpper();
    if ((m == QStringLiteral("CBC") || m == QStringLiteral("CTR")) && iv.size() != 16) {
        res.error = QStringLiteral("%1 mode requires a 16-byte IV / Nonce (got %2)").arg(m).arg(iv.size());
        return res;
    }

    if (m == QStringLiteral("CTR")) {
        // Stream mode — encrypt and decrypt are identical, no padding required
        QByteArray out(input.size(), '\0');
        quint8 counter[16];
        std::memcpy(counter, iv.constData(), 16);
        quint8 keystream[16];
        for (int offset = 0; offset < input.size(); offset += 16) {
            ctx.encryptBlock(counter, keystream);
            incrementCounterBE(counter);
            const int chunk = qMin(16, input.size() - offset);
            for (int i = 0; i < chunk; ++i)
                out[offset + i] = static_cast<char>(static_cast<quint8>(input[offset + i]) ^ keystream[i]);
        }
        res.ok = true;
        res.data = std::move(out);
        return res;
    }

    QByteArray work = input;
    if (encrypt) {
        bool padOk = false;
        work = applyPadding(input, padding, &padOk, &res.error);
        if (!padOk)
            return res;
    } else if (work.isEmpty() || (work.size() % 16) != 0) {
        res.error = QStringLiteral("Ciphertext length (%1 B) must be a non-empty multiple of 16 bytes").arg(work.size());
        return res;
    }

    QByteArray out(work.size(), '\0');
    if (m == QStringLiteral("ECB")) {
        for (int offset = 0; offset < work.size(); offset += 16) {
            const auto *src = reinterpret_cast<const quint8 *>(work.constData() + offset);
            auto *dst = reinterpret_cast<quint8 *>(out.data() + offset);
            if (encrypt)
                ctx.encryptBlock(src, dst);
            else
                ctx.decryptBlock(src, dst);
        }
    } else if (m == QStringLiteral("CBC")) {
        quint8 prev[16];
        std::memcpy(prev, iv.constData(), 16);
        for (int offset = 0; offset < work.size(); offset += 16) {
            const auto *src = reinterpret_cast<const quint8 *>(work.constData() + offset);
            auto *dst = reinterpret_cast<quint8 *>(out.data() + offset);
            if (encrypt) {
                quint8 xored[16];
                for (int i = 0; i < 16; ++i)
                    xored[i] = src[i] ^ prev[i];
                ctx.encryptBlock(xored, dst);
                std::memcpy(prev, dst, 16);
            } else {
                quint8 dec[16];
                ctx.decryptBlock(src, dec);
                for (int i = 0; i < 16; ++i)
                    dst[i] = dec[i] ^ prev[i];
                std::memcpy(prev, src, 16);
            }
        }
    } else {
        res.error = QStringLiteral("Unsupported AES mode: %1").arg(mode);
        return res;
    }

    if (!encrypt) {
        bool unpadOk = false;
        out = removePadding(out, padding, &unpadOk, &res.error);
        if (!unpadOk)
            return res;
    }

    res.ok = true;
    res.data = std::move(out);
    return res;
}

CryptoEngine::Result CryptoEngine::aesCmac(const QByteArray &message, const QByteArray &key)
{
    Result res;
    AesContext ctx;
    if (!ctx.init(key)) {
        res.error = QStringLiteral("AES-CMAC key must be 16, 24, or 32 bytes (got %1)").arg(key.size());
        return res;
    }

    quint8 zero[16] = {};
    quint8 L[16] = {};
    ctx.encryptBlock(zero, L);

    quint8 K1[16] = {};
    cmacLeftShift(L, K1);
    if (L[0] & 0x80u)
        K1[15] ^= 0x87u;

    quint8 K2[16] = {};
    cmacLeftShift(K1, K2);
    if (K1[0] & 0x80u)
        K2[15] ^= 0x87u;

    const int nBlocks = message.isEmpty() ? 1 : ((message.size() + 15) / 16);
    const bool lastComplete = !message.isEmpty() && ((message.size() % 16) == 0);

    quint8 mLast[16] = {};
    const int lastOffset = (nBlocks - 1) * 16;
    if (lastComplete) {
        for (int i = 0; i < 16; ++i)
            mLast[i] = static_cast<quint8>(message[lastOffset + i]) ^ K1[i];
    } else {
        const int rem = message.size() - lastOffset;
        for (int i = 0; i < rem; ++i)
            mLast[i] = static_cast<quint8>(message[lastOffset + i]);
        mLast[rem] = 0x80u;
        for (int i = 0; i < 16; ++i)
            mLast[i] ^= K2[i];
    }

    quint8 X[16] = {};
    quint8 Y[16] = {};
    for (int blk = 0; blk < nBlocks - 1; ++blk) {
        const int off = blk * 16;
        for (int i = 0; i < 16; ++i)
            Y[i] = X[i] ^ static_cast<quint8>(message[off + i]);
        ctx.encryptBlock(Y, X);
    }

    for (int i = 0; i < 16; ++i)
        Y[i] = X[i] ^ mLast[i];

    QByteArray tag(16, '\0');
    ctx.encryptBlock(Y, reinterpret_cast<quint8 *>(tag.data()));
    res.ok = true;
    res.data = std::move(tag);
    return res;
}

CryptoEngine::Result CryptoEngine::sm4Crypt(bool encrypt,
                                            const QByteArray &input,
                                            const QByteArray &key,
                                            const QByteArray &iv,
                                            const QString &mode,
                                            const QString &padding)
{
    Result res;
    Sm4Context ctx;
    if (!ctx.init(key)) {
        res.error = QStringLiteral("SM4 requires a 16-byte (128-bit) key (got %1)").arg(key.size());
        return res;
    }

    const QString m = mode.trimmed().toUpper();
    if (m == QStringLiteral("CBC") && iv.size() != 16) {
        res.error = QStringLiteral("SM4-CBC requires a 16-byte IV (got %1)").arg(iv.size());
        return res;
    }

    QByteArray work = input;
    if (encrypt) {
        bool padOk = false;
        work = applyPadding(input, padding, &padOk, &res.error);
        if (!padOk)
            return res;
    } else if (work.isEmpty() || (work.size() % 16) != 0) {
        res.error = QStringLiteral("SM4 ciphertext length (%1 B) must be a non-empty multiple of 16 bytes").arg(work.size());
        return res;
    }

    QByteArray out(work.size(), '\0');
    if (m == QStringLiteral("ECB")) {
        for (int offset = 0; offset < work.size(); offset += 16) {
            ctx.cryptBlock(reinterpret_cast<const quint8 *>(work.constData() + offset),
                           reinterpret_cast<quint8 *>(out.data() + offset), encrypt);
        }
    } else if (m == QStringLiteral("CBC")) {
        quint8 prev[16];
        std::memcpy(prev, iv.constData(), 16);
        for (int offset = 0; offset < work.size(); offset += 16) {
            const auto *src = reinterpret_cast<const quint8 *>(work.constData() + offset);
            auto *dst = reinterpret_cast<quint8 *>(out.data() + offset);
            if (encrypt) {
                quint8 xored[16];
                for (int i = 0; i < 16; ++i)
                    xored[i] = src[i] ^ prev[i];
                ctx.cryptBlock(xored, dst, true);
                std::memcpy(prev, dst, 16);
            } else {
                quint8 dec[16];
                ctx.cryptBlock(src, dec, false);
                for (int i = 0; i < 16; ++i)
                    dst[i] = dec[i] ^ prev[i];
                std::memcpy(prev, src, 16);
            }
        }
    } else {
        res.error = QStringLiteral("SM4 supports ECB and CBC modes (got %1)").arg(mode);
        return res;
    }

    if (!encrypt) {
        bool unpadOk = false;
        out = removePadding(out, padding, &unpadOk, &res.error);
        if (!unpadOk)
            return res;
    }

    res.ok = true;
    res.data = std::move(out);
    return res;
}

CryptoEngine::Result CryptoEngine::xxteaCrypt(bool encrypt, const QByteArray &input, const QByteArray &key)
{
    Result res;
    if (key.size() != 16) {
        res.error = QStringLiteral("XXTEA requires a 16-byte (128-bit) key (got %1)").arg(key.size());
        return res;
    }
    if (input.size() < 8 || (input.size() % 4) != 0) {
        res.error = QStringLiteral("XXTEA input must be >= 8 bytes and a multiple of 4 bytes (got %1)").arg(input.size());
        return res;
    }

    const int n = input.size() / 4;
    QVector<quint32> v(n);
    for (int i = 0; i < n; ++i)
        v[i] = loadLE32(reinterpret_cast<const quint8 *>(input.constData() + i * 4));

    quint32 k[4];
    for (int i = 0; i < 4; ++i)
        k[i] = loadLE32(reinterpret_cast<const quint8 *>(key.constData() + i * 4));

    constexpr quint32 kDelta = 0x9E3779B9u;
    int rounds = 6 + 52 / n;

    auto mx = [&](quint32 z, quint32 y, quint32 sum, int p, int e) -> quint32 {
        return (((z >> 5) ^ (y << 2)) + ((y >> 3) ^ (z << 4))) ^ ((sum ^ y) + (k[(p & 3) ^ e] ^ z));
    };

    if (encrypt) {
        quint32 sum = 0;
        quint32 z = v[n - 1];
        while (rounds-- > 0) {
            sum += kDelta;
            const int e = static_cast<int>((sum >> 2) & 3u);
            for (int p = 0; p < n - 1; ++p) {
                const quint32 y = v[p + 1];
                z = (v[p] += mx(z, y, sum, p, e));
            }
            const quint32 y = v[0];
            z = (v[n - 1] += mx(z, y, sum, n - 1, e));
        }
    } else {
        quint32 sum = static_cast<quint32>(rounds) * kDelta;
        quint32 y = v[0];
        while (rounds-- > 0) {
            const int e = static_cast<int>((sum >> 2) & 3u);
            for (int p = n - 1; p > 0; --p) {
                const quint32 z = v[p - 1];
                y = (v[p] -= mx(z, y, sum, p, e));
            }
            const quint32 z = v[n - 1];
            y = (v[0] -= mx(z, y, sum, 0, e));
            sum -= kDelta;
        }
    }

    QByteArray out(n * 4, '\0');
    for (int i = 0; i < n; ++i)
        storeLE32(reinterpret_cast<quint8 *>(out.data() + i * 4), v[i]);

    res.ok = true;
    res.data = std::move(out);
    return res;
}

QByteArray CryptoEngine::randomBytes(int length)
{
    QByteArray out(length, '\0');
    for (int i = 0; i < length; ++i)
        out[i] = static_cast<char>(QRandomGenerator::global()->bounded(256));
    return out;
}
