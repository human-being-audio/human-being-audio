// SPDX-License-Identifier: AGPL-3.0-or-later
#include "graph_curves.h"

#include "tf/feel.h"
#include "tf/filter_law.h"
#include "tf/fold_law.h"
#include "tf/sculpt_law.h"
#include "tf/sub_law.h"
#include "tf/tract_law.h"

#include <hba/ui/controls.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>

namespace tf::ui {

namespace {
using hba::ui::kUiPi;
constexpr float kTwoPi = 2.0f * kUiPi;

// Position i of n across a log axis from lo to hi.
double logAcross(double lo, double hi, std::size_t i, std::size_t n) {
    return lo * std::pow(hi / lo, static_cast<double>(i) / static_cast<double>(n - 1));
}

float clampDb(double db, float lo, float hi) {
    return static_cast<float>(std::clamp(db, static_cast<double>(lo), static_cast<double>(hi)));
}

// The x for which a rising f(x) reaches `target`, x in lo..hi (the end when f never gets there).
double rising(const std::function<double(double)>& f, double target, double lo, double hi) {
    if (target <= f(lo))
        return lo;
    if (target >= f(hi))
        return hi;
    for (int i = 0; i < 48; ++i) {
        const double mid = 0.5 * (lo + hi);
        (f(mid) < target ? lo : hi) = mid;
    }
    return 0.5 * (lo + hi);
}

// The vowels' loudness constants for a bank at `osRate`: 120 000 terms per vowel, so worked out once per
// rate and kept for the few rates in use (the interfaces run on one thread).
const std::array<double, kVowelCount>& vowelComp(double osRate) {
    struct Entry {
        double rate = -1.0;
        std::array<double, kVowelCount> comp{};
    };
    static std::array<Entry, 8> cache{};
    static std::size_t next = 0;
    for (const auto& e : cache) {
        if (e.rate == osRate)
            return e.comp;
    }
    auto& e = cache[next];
    next = (next + 1) % cache.size();
    e.comp = computeVowelCompDb(osRate);
    e.rate = osRate;
    return e.comp;
}

const std::array<double, kFseqCount>& fseqComp(double osRate) {
    struct Entry {
        double rate = -1.0;
        std::array<double, kFseqCount> comp{};
    };
    static std::array<Entry, 8> cache{};
    static std::size_t next = 0;
    for (const auto& e : cache) {
        if (e.rate == osRate)
            return e.comp;
    }
    auto& e = cache[next];
    next = (next + 1) % cache.size();
    e.comp = computeFseqCompDb(osRate);
    e.rate = osRate;
    return e.comp;
}

TractLaw tractLawFor(const TractSettings& s, const EngineRate& rate) {
    const double fo = rate.os();
    const auto targets = mixFormants(s.mode, s.vowelA, s.vowelB, static_cast<double>(s.morph),
                                     static_cast<double>(s.shift), static_cast<double>(s.q), vowelComp(fo),
                                     fseqComp(fo));
    return tractLaw(targets, static_cast<double>(s.amount), fo);
}

SculptLaw sculptLawFor(const SculptSettings& s, const EngineRate& rate) {
    return sculptLaw(s.mode, static_cast<double>(s.first), s.count, static_cast<double>(s.spread),
                     static_cast<double>(s.depth), static_cast<double>(s.resonance), static_cast<double>(s.width),
                     rate.f0, rate.os());
}

double filterCutoff(const FilterSettings& s, const EngineRate& rate) {
    return filterCutoffHz(static_cast<double>(s.reach), rate.f0, rate.os());
}
} // namespace

EngineRate engineRate(float hz, double sampleRate, int factor) {
    EngineRate r;
    r.f0 = hz > 0.0f ? static_cast<double>(hz) : static_cast<double>(kPictureF0);
    r.sampleRate = sampleRate > 0.0 ? sampleRate : 48000.0;
    r.factor = std::max(1, factor);
    return r;
}

// The engine's models (engine/src/voice_core.h), without their DC offsets so
// every model fills the same -1..1 band.
GraphCurve<kSparkPoints> voicePeriod(VoiceModel model, float ratio, float phaseDegrees, float pmIndex, float shape) {
    constexpr float kWarp = 0.85f;
    GraphCurve<kSparkPoints> values{};
    const float phase = phaseDegrees * kUiPi / 180.0f;
    const float shp = std::clamp(shape, 0.0f, 1.0f);
    const float width = 0.5f - 0.45f * shp;
    const float pdK = std::exp2(4.0f * shp);
    for (std::size_t i = 0; i < values.size(); ++i) {
        const float x = static_cast<float>(i) / static_cast<float>(values.size() - 1);
        const float rad = kTwoPi * x * ratio + phase + pmIndex * std::sin(kTwoPi * x);
        const float cycles = rad / kTwoPi;
        const float t = cycles - std::floor(cycles);
        switch (model) {
        case VoiceModel::sine: {
            const float s1 = std::sin(rad);
            values[i] = (1.0f - shp) * s1 + shp * std::sin(rad + kWarp * shp * s1);
            break;
        }
        case VoiceModel::saw:
            values[i] = 2.0f * (t + kWarp * shp / kTwoPi * std::sin(kTwoPi * t)) - 1.0f;
            break;
        case VoiceModel::pulse:
            values[i] = t < width ? 1.0f : -1.0f;
            break;
        case VoiceModel::pd:
            values[i] = (1.0f - t) * (1.0f - std::cos(kTwoPi * pdK * t)) - 1.0f;
            break;
        case VoiceModel::hyper: {
            const float s0 = 2.0f * t - 1.0f;
            const float sideMix = 0.42f + 0.46f * shp;
            const float spread = 0.08f + 0.35f * shp;
            float sum = s0;
            constexpr std::array<float, 4> kOff{-0.37f, -0.17f, 0.19f, 0.41f};
            for (const float o : kOff) {
                const float tk = (t + o * spread) - std::floor(t + o * spread);
                sum += 0.32f * sideMix * (2.0f * tk - 1.0f);
            }
            values[i] = std::clamp(sum / (1.0f + 0.75f * sideMix), -1.1f, 1.1f);
            break;
        }
        case VoiceModel::fsAll: {
            const float ang = kTwoPi * t;
            const float c = std::cos(ang);
            const float skirt = 0.65f + 3.2f * shp;
            const float k = 1.5f * std::exp2(3.5f * shp);
            const float env = 0.5f * (1.0f - c) * std::exp(-skirt * (1.0f + c));
            const float norm = 1.35f * std::sqrt(1.0f + 0.52f * skirt);
            const float raw = 0.38f * std::sin(ang) + 0.78f * norm * env * std::sin(kTwoPi * k * (t - 0.5f));
            values[i] = std::clamp(raw / (1.0f + 0.60f * shp), -1.15f, 1.15f);
            break;
        }
        case VoiceModel::fsOdd: {
            const bool hi = t >= 0.5f;
            const float t2 = hi ? (2.0f * t - 1.0f) : (2.0f * t);
            const float sgn = hi ? -1.0f : 1.0f;
            const float c2 = std::cos(kTwoPi * t2);
            const float skirt = 0.65f + 3.2f * shp;
            const float kHalf = 0.75f * std::exp2(3.5f * shp);
            const float env = 0.5f * (1.0f - c2) * std::exp(-skirt * (1.0f + c2));
            const float norm = 1.35f * std::sqrt(1.0f + 0.52f * skirt);
            const float raw =
                0.36f * std::sin(kTwoPi * t) + 0.80f * sgn * norm * env * std::sin(kTwoPi * kHalf * (t2 - 0.5f));
            values[i] = std::clamp(raw / (1.0f + 0.85f * shp), -1.15f, 1.15f);
            break;
        }
        case VoiceModel::fsRes: {
            const float ang = kTwoPi * t;
            const float c = std::cos(ang);
            const float skirt = 1.2f + 4.4f * shp;
            const float k1 = 2.0f * std::exp2(2.8f * shp);
            const float k2 = k1 * (1.6180339887f + 0.38f * shp);
            const float env = 0.5f * (1.0f - c) * std::exp(-skirt * (1.0f + c));
            const float norm = 1.05f * std::sqrt(1.0f + 0.48f * skirt);
            const float u = t - 0.5f;
            const float pkt = norm * env * (0.68f * std::sin(kTwoPi * k1 * u) + 0.52f * std::sin(kTwoPi * k2 * u));
            const float raw = 0.32f * std::sin(ang) + 0.86f * pkt;
            values[i] = std::clamp(raw / (1.0f + 0.62f * shp), -1.15f, 1.15f);
            break;
        }
        }
    }
    return values;
}

DualFilterLaw dualFilterLawFor(const FilterSettings& s, const EngineRate& rate) {
    DualFilterLaw law;
    const double cutA = filterCutoff(s, rate);
    const double cutB = filterCutoffHz(static_cast<double>(s.cutoff2), rate.f0, rate.os());
    law.set(s.routing, s.type, cutA, static_cast<double>(s.resonance), filterDriveGain(static_cast<double>(s.drive)),
            s.type2, cutB, static_cast<double>(s.res2), static_cast<double>(s.mix), rate.os(), rate.sampleRate);
    return law;
}

GraphCurve<kShapePoints> filterResponse(const FilterSettings& s, const EngineRate& rate) {
    const ParamSpec& range = spec(ParamId::reach);
    const auto law = dualFilterLawFor(s, rate);
    GraphCurve<kShapePoints> values{};
    for (std::size_t i = 0; i < values.size(); ++i) {
        const double hz = logAcross(range.min, range.max, i, values.size()) * rate.f0;
        values[i] = clampDb(law.responseADb(hz), kFilterFloorDb, kFilterCeilingDb);
    }
    return values;
}

GraphCurve<kShapePoints> filter2ResponseCurve(const FilterSettings& s, const EngineRate& rate) {
    const ParamSpec& range = spec(ParamId::reach);
    const auto law = dualFilterLawFor(s, rate);
    GraphCurve<kShapePoints> values{};
    for (std::size_t i = 0; i < values.size(); ++i) {
        const double hz = logAcross(range.min, range.max, i, values.size()) * rate.f0;
        values[i] = clampDb(law.responseBDb(hz), kFilterFloorDb, kFilterCeilingDb);
    }
    return values;
}

GraphCurve<kShapePoints> filterCompositeResponse(const FilterSettings& s, const EngineRate& rate) {
    const ParamSpec& range = spec(ParamId::reach);
    const auto law = dualFilterLawFor(s, rate);
    GraphCurve<kShapePoints> values{};
    for (std::size_t i = 0; i < values.size(); ++i) {
        const double hz = logAcross(range.min, range.max, i, values.size()) * rate.f0;
        values[i] = clampDb(law.compositeDb(hz), kFilterFloorDb, kFilterCeilingDb);
    }
    return values;
}

GraphCurve<kShapePoints> filterBoundResponse(float reach, const EngineRate& rate) {
    const ParamSpec& range = spec(ParamId::reach);
    const double cutoff = topCutoffHz(static_cast<double>(reach), rate.f0, rate.os());
    GraphCurve<kShapePoints> values{};
    for (std::size_t i = 0; i < values.size(); ++i) {
        const double hz = logAcross(range.min, range.max, i, values.size()) * rate.f0;
        values[i] = clampDb(filterResponseDb(FilterType::clean, hz, cutoff, 0.0, 1.0, rate.os(), rate.sampleRate),
                            kFilterFloorDb, kFilterCeilingDb);
    }
    return values;
}

float filterHandleHarmonic(const FilterSettings& s, const EngineRate& rate) {
    const double at = filterCutoff(s, rate) / rate.f0;
    return static_cast<float>(s.type == FilterType::notch ? static_cast<double>(kNotchHandleRatio) * at : at);
}

float filterHandleDb(const FilterSettings& s, const EngineRate& rate) {
    const double hz = static_cast<double>(filterHandleHarmonic(s, rate)) * rate.f0;
    // The filter's own level: no host Nyquist (the oversampled rate's own stands in for it).
    return static_cast<float>(filterResponseDb(s.type, hz, filterCutoff(s, rate), static_cast<double>(s.resonance),
                                               filterDriveGain(static_cast<double>(s.drive)), rate.os(), rate.os()));
}

float filterReachAt(FilterType type, float harmonic) {
    return type == FilterType::notch ? harmonic / kNotchHandleRatio : harmonic;
}

float filterResonanceFor(const FilterSettings& s, float db, const EngineRate& rate) {
    if (s.type == FilterType::clean || s.type == FilterType::allpass)
        return s.resonance;
    // The ladders and the Sallen-Key rise without bound towards self-oscillation; the SVF types up to Resonance 1.
    const double edge = filterSelfOscillationRes(s.type);
    const double top = edge < 1.0 ? edge * (1.0 - 1.0e-7) : 1.0;
    FilterSettings at = s;
    const auto level = [&at, &rate](double res) {
        at.resonance = static_cast<float>(res);
        return static_cast<double>(filterHandleDb(at, rate));
    };
    return static_cast<float>(rising(level, static_cast<double>(db), 0.0, top));
}

float filter2HandleHarmonic(const FilterSettings& s, const EngineRate& rate) {
    const double at = filterCutoffHz(static_cast<double>(s.cutoff2), rate.f0, rate.os()) / rate.f0;
    return static_cast<float>(s.type2 == Filter2Type::notch ? static_cast<double>(kNotchHandleRatio) * at : at);
}

float filter2HandleDb(const FilterSettings& s, const EngineRate& rate) {
    const double hz = static_cast<double>(filter2HandleHarmonic(s, rate)) * rate.f0;
    const double cutB = filterCutoffHz(static_cast<double>(s.cutoff2), rate.f0, rate.os());
    return static_cast<float>(filter2ResponseDb(s.type2, hz, cutB, static_cast<double>(s.res2), rate.os(), rate.os()));
}

float filter2CutoffAt(Filter2Type type, float harmonic) {
    return type == Filter2Type::notch ? harmonic / kNotchHandleRatio : harmonic;
}

float filter2ResonanceFor(const FilterSettings& s, float db, const EngineRate& rate) {
    if (s.type2 == Filter2Type::off || s.type2 == Filter2Type::allpass || s.type2 == Filter2Type::freqShift)
        return s.res2;
    const double edge = filter2SelfOscillationRes(s.type2);
    const double top = edge < 1.0 ? edge * (1.0 - 1.0e-7) : 1.0;
    FilterSettings at = s;
    const auto level = [&at, &rate](double res) {
        at.res2 = static_cast<float>(res);
        return static_cast<double>(filter2HandleDb(at, rate));
    };
    return static_cast<float>(rising(level, static_cast<double>(db), 0.0, top));
}

GraphCurve<kSculptPoints> sculptResponse(const SculptSettings& s, const EngineRate& rate) {
    GraphCurve<kSculptPoints> values{};
    const auto law = sculptLawFor(s, rate);
    for (std::size_t i = 0; i < values.size(); ++i) {
        const double hz = logAcross(1.0, static_cast<double>(kSculptTop), i, values.size()) * rate.f0;
        // From the host's Nyquist up the decimator has taken everything.
        values[i] = hz >= 0.5 * rate.sampleRate ? -kSculptRangeDb
                                                : clampDb(law.responseDbAt(hz), -kSculptRangeDb, kSculptRangeDb);
    }
    return values;
}

GraphCurve<kSculptPoints> sculptDisperseMs(const SculptSettings& s, const EngineRate& rate) {
    GraphCurve<kSculptPoints> values{};
    const auto law = sculptLawFor(s, rate);
    for (std::size_t i = 0; i < values.size(); ++i) {
        const double hz = logAcross(1.0, static_cast<double>(kSculptTop), i, values.size()) * rate.f0;
        values[i] = hz >= 0.5 * rate.sampleRate
                        ? 0.0f
                        : static_cast<float>(std::clamp(law.groupDelayMsAt(hz), 0.0, static_cast<double>(kDisperseTopMs)));
    }
    return values;
}

float sculptHandleDisperseMs(const SculptSettings& s, const EngineRate& rate) {
    const auto law = sculptLawFor(s, rate);
    return static_cast<float>(std::clamp(law.groupDelayMsAt(law.hz[0]), 0.0, static_cast<double>(kDisperseTopMs)));
}

GraphCurve<kSculptPoints> sculptAirResponse(float air, const EngineRate& rate) {
    GraphCurve<kSculptPoints> values{};
    const double amt = std::clamp(static_cast<double>(air), 0.0, 1.0);
    if (amt <= 1.0e-5)
        return values;
    const double fo = rate.os();
    const double airA = std::pow(10.0, (9.0 * amt) / 40.0);
    const double a4 = airA * airA * airA * airA;
    const double airCornerHz = std::clamp(32.0 * rate.f0, 2200.0, 5200.0);
    const double gShelf = std::tan(hba::dsp::kPi * std::min(airCornerHz, kMaxFilterRatio * fo) / fo) * std::sqrt(airA);
    for (std::size_t i = 0; i < values.size(); ++i) {
        const double hz = logAcross(1.0, static_cast<double>(kSculptTop), i, values.size()) * rate.f0;
        if (hz >= 0.5 * rate.sampleRate) {
            values[i] = 0.0f;
            continue;
        }
        const double w = std::tan(hba::dsp::kPi * std::min(hz, 0.499 * fo) / fo) / std::max(gShelf, 1.0e-7);
        const double w4 = w * w * w * w;
        const double mag2 = (1.0 + a4 * w4) / (1.0 + w4);
        values[i] = clampDb(10.0 * std::log10(std::max(mag2, 1.0e-12)), -kSculptRangeDb, kSculptRangeDb);
    }
    return values;
}

namespace {
// Where the band handle sits in Hz: the first band's centre (held at 0.45 fo), or the comb's pitch.
double sculptHandleHz(const SculptSettings& s, const SculptLaw& law, const EngineRate& rate) {
    if (s.mode == SculptMode::comb)
        return combPitchHz(static_cast<double>(s.first) * rate.f0 *
                               sculptStereoRatio(s.mode, static_cast<double>(s.width)),
                           rate.os());
    return law.hz[0];
}
} // namespace

float sculptHandleHarmonic(const SculptSettings& s, const EngineRate& rate) {
    return static_cast<float>(sculptHandleHz(s, sculptLawFor(s, rate), rate) / rate.f0);
}

float sculptHandleDb(const SculptSettings& s, const EngineRate& rate) {
    const auto law = sculptLawFor(s, rate);
    return static_cast<float>(law.responseDbAt(sculptHandleHz(s, law, rate)));
}

float sculptFirstAt(const SculptSettings& s, float harmonic) {
    return harmonic / static_cast<float>(sculptStereoRatio(s.mode, static_cast<double>(s.width)));
}

float sculptDepthFor(const SculptSettings& s, float db, const EngineRate& rate) {
    SculptSettings at = s;
    const auto level = [&at, &rate](double depth) {
        at.depth = static_cast<float>(depth);
        return static_cast<double>(sculptHandleDb(at, rate));
    };
    return static_cast<float>(rising(level, static_cast<double>(db), -1.0, 1.0));
}

GraphCurve<kShapePoints> formantResponse(const TractSettings& s, const EngineRate& rate) {
    const auto law = tractLawFor(s, rate);
    GraphCurve<kShapePoints> values{};
    for (std::size_t i = 0; i < values.size(); ++i) {
        const double hz = logAcross(kTractLowHz, kTractHighHz, i, values.size());
        values[i] = clampDb(law.responseDbAt(hz), kTractFloorDb, kTractCeilingDb);
    }
    return values;
}

float formantF1Hz(const TractSettings& s, const EngineRate& rate) {
    const auto band = tractLawFor(s, rate).band[0];
    return static_cast<float>(std::atan(band.g) * rate.os() / hba::dsp::kPi);
}

float formantF1Db(const TractSettings& s, const EngineRate& rate) {
    const auto law = tractLawFor(s, rate);
    return static_cast<float>(law.responseDbAt(std::atan(law.band[0].g) * rate.os() / hba::dsp::kPi));
}

GraphCurve<kShapePoints> foldTransfer(FoldType type, float drive, float asym, float extent) {
    const auto gain = static_cast<double>(feel::driveGain(drive));
    const double offset = 0.5 * static_cast<double>(asym);
    GraphCurve<kShapePoints> values{};
    for (std::size_t i = 0; i < values.size(); ++i) {
        const double x =
            static_cast<double>(extent) * (2.0 * static_cast<double>(i) / static_cast<double>(values.size() - 1) - 1.0);
        values[i] = static_cast<float>(std::clamp(foldTransferAt(type, gain, offset, x), -1.15, 1.15));
    }
    return values;
}

GraphCurve<kSparkPoints> foldOnSine(FoldType type, float drive, float asym, float warp, const EngineRate& rate) {
    // It runs the shaper over a whole cycle at the fold's rate (about 17 600 samples at F1): kept while
    // nothing it draws changes (the interfaces run on one thread).
    struct Key {
        FoldType type;
        float drive, asym, warp;
        double f0, sampleRate;
        int factor;
        bool operator==(const Key&) const = default;
    };
    static std::optional<Key> last;
    static GraphCurve<kSparkPoints> kept{};
    const Key key{type, drive, asym, warp, rate.f0, rate.sampleRate, rate.factor};
    if (last && *last == key)
        return kept;
    // One cycle, both ends drawn: the law's kSparkPoints - 1 phases and the first again at the end.
    const auto cycle =
        tf::foldOnSine(type, static_cast<double>(feel::driveGain(drive)), 0.5 * static_cast<double>(asym),
                       static_cast<double>(warp), rate.f0, foldRateHz(rate.sampleRate, rate.factor), kSparkPoints - 1);
    GraphCurve<kSparkPoints> values{};
    for (std::size_t i = 0; i < values.size(); ++i)
        values[i] = static_cast<float>(cycle[i % cycle.size()]);
    last = key;
    kept = values;
    return values;
}

float sideGainAt(float hz, float xover) {
    const float r4 = std::pow(hz / xover, 4.0f), hp = r4 / (1.0f + r4);
    return hp * hp;
}

float growlGainAt(float h, float split) {
    const float r4 = std::pow(h / split, 4.0f), q8 = std::pow(h / (1.1f * split), 8.0f);
    return r4 / (1.0f + r4) * q8 / (1.0f + q8);
}

float subGainAt(float h, float split) { return 1.0f / (1.0f + std::pow(h / split, 4.0f)); }

float splitHarmonic(float split, float f0) {
    return f0 > 0.0f ? static_cast<float>(subSplitHz(static_cast<double>(split), static_cast<double>(f0))) / f0 : split;
}

GraphCurve<kShapePoints> subAtOutputCycle(float warmth, float fitDegrees, float subSplit, const EngineRate& rate) {
    const auto sub = subAtOutput(static_cast<double>(warmth), static_cast<double>(fitDegrees), rate.f0,
                                 subSplitHz(static_cast<double>(subSplit), rate.f0), rate.sampleRate);
    GraphCurve<kShapePoints> values{};
    for (std::size_t i = 0; i < values.size(); ++i)
        values[i] = static_cast<float>(sub.at(static_cast<double>(i) / static_cast<double>(values.size() - 1)));
    return values;
}

} // namespace tf::ui
