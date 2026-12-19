// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// For tests: the dry audition. An instrument's sound is made in its voices, and what runs after they are summed
// (space, chorus and phasing, bus drive, multiband dynamics, the limiter) only places it in a mix. So a factory sound
// is played twice with the same notes, as designed and stopped at the voice sum, and the dry take is measured
// against the designed one. Nothing here is Tract Form's: it needs no JUCE, so when a second product auditions its
// bank it moves to hba_core_testing as hba/core/test/dry_audition.h, where an engine-only build can still reach it.
#pragma once

#include <hba/core/mutate.h>
#include <hba/dsp/bark_bands.h>
#include <hba/dsp/stft.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <memory>
#include <span>
#include <sstream>
#include <string>
#include <vector>

namespace hba::core::test {

// Quieter than this in RMS is silence, as Mutate's probe reads it.
inline constexpr float kDrySilentDb = -80.0f;

struct StereoTake {
    std::span<const float> left, right;
};

using BarkShares = std::array<double, hba::dsp::kBarkCount>;

// A take's long-term spectrum in Zwicker's 24 critical bands, both channels: each band's share of the take's power,
// from Hann-windowed 4096-point frames on a half-frame hop. Level drops out, so two takes compare by balance alone.
inline BarkShares barkShares(StereoTake take, double sampleRate) {
    constexpr int n = 4096;
    constexpr int bins = n / 2 + 1;
    BarkShares bands{};
    const std::size_t frames = std::min(take.left.size(), take.right.size());
    if (frames == 0 || !(sampleRate > 0.0))
        return bands;
    std::array<int, bins> bandOf{};
    for (int k = 0; k < bins; ++k) {
        const double hz = static_cast<double>(k) * sampleRate / n;
        bandOf[static_cast<std::size_t>(k)] = -1;
        for (int b = 0; b < hba::dsp::kBarkCount; ++b)
            if (hz >= hba::dsp::kBarkEdgesHz[static_cast<std::size_t>(b)] &&
                hz < hba::dsp::kBarkEdgesHz[static_cast<std::size_t>(b) + 1])
                bandOf[static_cast<std::size_t>(k)] = b;
    }
    auto fft = std::make_unique<hba::dsp::RealFft<n>>();
    fft->prepare(n);
    std::vector<float> window(n), inL(n), inR(n), reL(bins), imL(bins), reR(bins), imR(bins), scratchRe(n),
        scratchIm(n);
    constexpr double twoPi = 6.283185307179586;
    for (int i = 0; i < n; ++i)
        window[static_cast<std::size_t>(i)] = static_cast<float>(0.5 - 0.5 * std::cos(twoPi * i / n));
    for (std::size_t start = 0; start == 0 || start + n <= frames; start += n / 2) {
        for (std::size_t i = 0; i < n; ++i) {
            const bool inside = start + i < frames;
            inL[i] = inside ? take.left[start + i] * window[i] : 0.0f;
            inR[i] = inside ? take.right[start + i] * window[i] : 0.0f;
        }
        fft->forwardStereo(inL.data(), inR.data(), reL.data(), imL.data(), reR.data(), imR.data(), scratchRe.data(),
                           scratchIm.data());
        for (std::size_t k = 0; k < bins; ++k)
            if (const int b = bandOf[k]; b >= 0)
                bands[static_cast<std::size_t>(b)] +=
                    static_cast<double>(reL[k]) * reL[k] + static_cast<double>(imL[k]) * imL[k] +
                    static_cast<double>(reR[k]) * reR[k] + static_cast<double>(imR[k]) * imR[k];
    }
    double total = 0.0;
    for (const double p : bands)
        total += p;
    if (total > 0.0)
        for (double& p : bands)
            p /= total;
    return bands;
}

// How far the dry take's balance is from the designed one: the RMS, in dB, of each band's change in share, over the
// bands within 30 dB of the designed take's loudest. Further down a band holds a thousandth of the power and its
// change is masked, yet it can swing 20 dB: what a limiter's clipping folds under a shaker. 0 is the same balance of
// lows, mids and highs; a band twice as strong against the rest of the sound counts 3 dB.
inline float barkDistanceDb(const BarkShares& designed, const BarkShares& dry) {
    const double loudest = *std::max_element(designed.begin(), designed.end());
    if (!(loudest > 0.0))
        return 0.0f;
    double sum = 0.0;
    int counted = 0;
    for (std::size_t b = 0; b < designed.size(); ++b) {
        if (designed[b] < loudest * 1.0e-3)
            continue;
        const double change = 10.0 * std::log10(std::max(dry[b], 1.0e-30) / designed[b]);
        sum += change * change;
        ++counted;
    }
    return counted > 0 ? static_cast<float>(std::sqrt(sum / counted)) : 0.0f;
}

struct DryAudition {
    std::string sound;
    std::string detail; // what the product adds to its row (how it was played, its output level)
    hba::core::Level designed, dry;
    float limiterGrDb = 0.0f; // the most the designed take's limiter took
    float barkDistanceDb = 0.0f;

    float rmsChangeDb() const { return dry.rmsDb - designed.rmsDb; }
    // measureLevel reads a take with a NaN or an infinity in it as NaN.
    bool finite() const { return std::isfinite(dry.rmsDb) && std::isfinite(designed.rmsDb); }
    bool sounds() const { return dry.rmsDb > kDrySilentDb; }
    bool belowFullScale() const { return dry.peakDb < 0.0f; }
};

inline DryAudition auditionDry(std::string sound, StereoTake designed, StereoTake dry, float designedLimiterGrDb,
                               double sampleRate) {
    DryAudition row;
    row.sound = std::move(sound);
    row.designed = hba::core::measureLevel(designed.left, designed.right, sampleRate);
    row.dry = hba::core::measureLevel(dry.left, dry.right, sampleRate);
    row.limiterGrDb = designedLimiterGrDb;
    if (row.finite())
        row.barkDistanceDb = barkDistanceDb(barkShares(designed, sampleRate), barkShares(dry, sampleRate));
    return row;
}

// A measure across the bank: its least, its median, the value nine sounds in ten stay within, and its most.
struct Spread {
    float least = 0.0f, median = 0.0f, ninetieth = 0.0f, most = 0.0f;
};

inline Spread spreadOf(std::vector<float> values) {
    Spread spread;
    if (values.empty())
        return spread;
    std::sort(values.begin(), values.end());
    const auto rank = [&](double q) {
        const auto i = static_cast<std::size_t>(std::ceil(q * static_cast<double>(values.size()))) - 1;
        return values[std::min(i, values.size() - 1)];
    };
    spread.least = values.front();
    spread.median = rank(0.5);
    spread.ninetieth = rank(0.9);
    spread.most = values.back();
    return spread;
}

// The bank as tab-separated rows, a header first.
inline std::string dryAuditionTable(std::span<const DryAudition> rows) {
    std::ostringstream out;
    out.setf(std::ios::fixed);
    out.precision(2);
    out << "sound\tdry peak dBFS\tdry RMS dBFS\tdesigned RMS dBFS\tRMS change dB\tdesigned limiter GR dB\t"
           "Bark distance dB\tdetail\n";
    for (const auto& row : rows)
        out << row.sound << '\t' << row.dry.peakDb << '\t' << row.dry.rmsDb << '\t' << row.designed.rmsDb << '\t'
            << row.rmsChangeDb() << '\t' << row.limiterGrDb << '\t' << row.barkDistanceDb << '\t' << row.detail << '\n';
    return out.str();
}

} // namespace hba::core::test
