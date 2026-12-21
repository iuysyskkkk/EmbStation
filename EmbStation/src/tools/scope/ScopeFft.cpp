#include "ScopeFft.h"
#include "ScopeDataStore.h"

#include <QVariantList>
#include <algorithm>
#include <cmath>
#include <complex>
#include <numeric>
#include <vector>

namespace ScopeFft {

QVariantMap compute(const ScopeDataStore &store,
                    int channelIndex,
                    bool visibleRangeOnly,
                    bool hannWindow,
                    bool removeDc)
{
    QVariantMap out;
    const auto &chs = store.channels();
    if (channelIndex < 0 || channelIndex >= chs.size()) {
        out.insert(QStringLiteral("ok"), false);
        out.insert(QStringLiteral("error"), QStringLiteral("Invalid channel index"));
        return out;
    }

    const ScopeChannel &ch = chs.at(channelIndex);
    const int total = store.streamSampleCount(ch.streamId);
    if (total < 16) {
        out.insert(QStringLiteral("ok"), false);
        out.insert(QStringLiteral("error"), QStringLiteral("Need at least 16 samples for FFT"));
        return out;
    }

    int startIdx = 0;
    int endIdx = total;
    if (visibleRangeOnly) {
        startIdx = store.streamFindIndexForTimestamp(ch.streamId, store.xMin());
        endIdx = store.streamFindIndexForTimestamp(ch.streamId, store.xMax());
        if (startIdx < 0) startIdx = 0;
        if (endIdx <= startIdx || endIdx > total) endIdx = total;
    }

    std::vector<double> ts;
    std::vector<double> vals;
    const int span = qMin(endIdx - startIdx, 65536);
    ts.reserve(static_cast<size_t>(span));
    vals.reserve(static_cast<size_t>(span));
    for (int i = startIdx; i < startIdx + span; ++i) {
        const double t = store.channelTimestampAt(channelIndex, i);
        const double v = store.channelValueAt(channelIndex, i);
        if (std::isfinite(t) && std::isfinite(v)) {
            ts.push_back(t);
            vals.push_back(v);
        }
    }

    if (vals.size() < 16) {
        out.insert(QStringLiteral("ok"), false);
        out.insert(QStringLiteral("error"), QStringLiteral("Need at least 16 finite samples in selected range"));
        return out;
    }

    std::vector<double> dts;
    dts.reserve(ts.size() - 1);
    for (size_t i = 1; i < ts.size(); ++i) {
        const double dt = ts[i] - ts[i - 1];
        if (dt > 0.0 && std::isfinite(dt))
            dts.push_back(dt);
    }
    if (dts.empty()) {
        out.insert(QStringLiteral("ok"), false);
        out.insert(QStringLiteral("error"), QStringLiteral("Timestamps are not advancing"));
        return out;
    }
    std::nth_element(dts.begin(), dts.begin() + dts.size() / 2, dts.end());
    const double medDt = dts[dts.size() / 2];
    if (medDt <= 1e-12) {
        out.insert(QStringLiteral("ok"), false);
        out.insert(QStringLiteral("error"), QStringLiteral("Invalid sampling interval"));
        return out;
    }

    const size_t N = vals.size();
    const double mean = removeDc ? (std::accumulate(vals.begin(), vals.end(), 0.0) / static_cast<double>(N)) : 0.0;
    size_t nFft = 1;
    while (nFft < N) nFft <<= 1;

    constexpr double kPi = 3.14159265358979323846;
    std::vector<std::complex<double>> buf(nFft, std::complex<double>(0.0, 0.0));
    double winSum = 0.0;
    for (size_t i = 0; i < N; ++i) {
        double w = 1.0;
        if (hannWindow && N > 1)
            w = 0.5 * (1.0 - std::cos(2.0 * kPi * static_cast<double>(i) / static_cast<double>(N - 1)));
        winSum += w;
        buf[i] = std::complex<double>((vals[i] - mean) * w, 0.0);
    }

    // Iterative Cooley-Tukey Radix-2 FFT
    for (size_t i = 1, j = 0; i < nFft; ++i) {
        size_t bit = nFft >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(buf[i], buf[j]);
    }
    for (size_t len = 2; len <= nFft; len <<= 1) {
        const double ang = -2.0 * kPi / static_cast<double>(len);
        const std::complex<double> wlen(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < nFft; i += len) {
            std::complex<double> w(1.0, 0.0);
            const size_t halfLen = len >> 1;
            for (size_t j = 0; j < halfLen; ++j) {
                const auto u = buf[i + j];
                const auto v = buf[i + j + halfLen] * w;
                buf[i + j] = u + v;
                buf[i + j + halfLen] = u - v;
                w *= wlen;
            }
        }
    }

    const double fs = 1.0 / medDt;
    const double df = fs / static_cast<double>(nFft);
    const size_t half = nFft / 2 + 1;
    const double scale = (winSum > 0.0) ? (2.0 / winSum) : (2.0 / static_cast<double>(N));

    std::vector<double> fullFreqs(half);
    std::vector<double> fullAmps(half);
    for (size_t k = 0; k < half; ++k) {
        fullFreqs[k] = static_cast<double>(k) * df;
        double mag = std::abs(buf[k]) * scale;
        if (k == 0 || k == half - 1) mag *= 0.5;
        fullAmps[k] = mag;
    }

    struct Cand { size_t k; double amp; };
    std::vector<Cand> cands;
    for (size_t k = 1; k + 1 < half; ++k) {
        if (fullAmps[k] > fullAmps[k - 1] && fullAmps[k] >= fullAmps[k + 1])
            cands.push_back({k, fullAmps[k]});
    }
    std::sort(cands.begin(), cands.end(), [](const Cand &a, const Cand &b) { return a.amp > b.amp; });

    QVariantList peaks;
    for (size_t i = 0; i < std::min<size_t>(5, cands.size()); ++i) {
        QVariantMap pk;
        pk.insert(QStringLiteral("freqHz"), fullFreqs[cands[i].k]);
        pk.insert(QStringLiteral("amp"), cands[i].amp);
        peaks.push_back(pk);
    }

    constexpr size_t kMaxBins = 800;
    QVariantList outFreqs;
    QVariantList outAmps;
    if (half <= kMaxBins) {
        outFreqs.reserve(static_cast<int>(half));
        outAmps.reserve(static_cast<int>(half));
        for (size_t k = 0; k < half; ++k) {
            outFreqs.push_back(fullFreqs[k]);
            outAmps.push_back(fullAmps[k]);
        }
    } else {
        outFreqs.reserve(static_cast<int>(kMaxBins));
        outAmps.reserve(static_cast<int>(kMaxBins));
        for (size_t b = 0; b < kMaxBins; ++b) {
            const size_t k0 = (b * half) / kMaxBins;
            const size_t k1 = std::min(half, std::max(k0 + 1, ((b + 1) * half) / kMaxBins));
            size_t bestK = k0;
            for (size_t k = k0 + 1; k < k1; ++k) {
                if (fullAmps[k] > fullAmps[bestK]) bestK = k;
            }
            outFreqs.push_back(fullFreqs[bestK]);
            outAmps.push_back(fullAmps[bestK]);
        }
    }

    out.insert(QStringLiteral("ok"), true);
    out.insert(QStringLiteral("channelName"), ch.name);
    out.insert(QStringLiteral("sampleCount"), static_cast<int>(N));
    out.insert(QStringLiteral("fftSize"), static_cast<int>(nFft));
    out.insert(QStringLiteral("fsHz"), fs);
    out.insert(QStringLiteral("dfHz"), df);
    out.insert(QStringLiteral("peaks"), peaks);
    out.insert(QStringLiteral("freqs"), outFreqs);
    out.insert(QStringLiteral("amps"), outAmps);
    return out;
}

} // namespace ScopeFft
