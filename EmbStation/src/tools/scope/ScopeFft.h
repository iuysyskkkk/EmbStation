#pragma once

#include <QVariantMap>

class ScopeDataStore;

namespace ScopeFft {

// Computes a Radix-2 single-sided amplitude spectrum for an analog channel in ScopeDataStore.
// Returns a QVariantMap with keys: ok, error (on failure), channelName, sampleCount, fftSize,
// fsHz, dfHz, peaks (top 5 {freqHz, amp}), freqs, amps.
QVariantMap compute(const ScopeDataStore &store,
                    int channelIndex,
                    bool visibleRangeOnly = true,
                    bool hannWindow = true,
                    bool removeDc = true);

} // namespace ScopeFft
