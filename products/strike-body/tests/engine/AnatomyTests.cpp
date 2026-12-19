// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Empirical truth tests for the hit's anatomy: what sb::anatomy's formulas say each layer does, against
// measurements of the engine's own renders, across the factory presets and edge settings. Each test prints what it
// measured (run sb_engine_tests "[anatomy]" -s to see it).
#include "sb/anatomy.h"
#include "sb/anatomy_render.h"
#include "sb/engine.h"
#include "sb/formulas.h"
#include "sb/performance.h"
#include "sb/preset.h"

#include <hba/core/test/sweep.h>
#include <hba/dsp/biquad.h>
#include <hba/dsp/control.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <numbers>
#include <cmath>
#include <complex>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#ifndef SB_PRESET_DIR
#define SB_PRESET_DIR ""
#endif

namespace {

constexpr double kSr = 48000.0;

struct Named {
    std::string name;
    sb::Params params;
};

std::vector<Named> factoryPresets() {
    std::vector<Named> out;
    for (const auto& entry : std::filesystem::directory_iterator(SB_PRESET_DIR)) {
        if (entry.path().extension() != ".json")
            continue;
        std::ifstream in(entry.path());
        std::stringstream text;
        text << in.rdbuf();
        if (const auto p = sb::parsePresetJson(text.str()))
            out.push_back({p->name, p->params});
    }
    std::sort(out.begin(), out.end(), [](const Named& a, const Named& b) { return a.name < b.name; });
    return out;
}

// A layer solo through a bare bus (no drive, disperser, scoop, room, limiter or mono below), a Main hit at full
// force, from its first sample: what the formulas describe, nothing after it.
enum class Readout { mid, stereoRms };

std::vector<double> renderSolo(sb::Params p, sb::LayerSolo solo, double seconds, double sr = kSr,
                               Readout readout = Readout::mid) {
    for (const auto id : {sb::ParamId::drive, sb::ParamId::disperserAmt, sb::ParamId::scoopAmt, sb::ParamId::roomAmt,
                          sb::ParamId::limiter, sb::ParamId::subMono, sb::ParamId::humanize, sb::ParamId::smack})
        p.set(id, 0.0f);
    p.set(sb::ParamId::outputDb, -12.0f);
    p.set(sb::ParamId::layerSolo, static_cast<float>(solo));
    auto engine = std::make_unique<sb::Engine>();
    engine->prepare(sr, 256, 2);
    const int latency = engine->latencySamples();
    const int frames = static_cast<int>(seconds * sr) + latency;
    std::vector<float> l(static_cast<std::size_t>(frames)), r(l.size());
    engine->process(p, nullptr, nullptr, 0);
    engine->trigger(sb::Articulation::main, 1.0f, 1.0f, 60);
    for (int pos = 0; pos < frames; pos += 256)
        engine->process(p, l.data() + pos, r.data() + pos, std::min(256, frames - pos));
    std::vector<double> signal;
    for (std::size_t i = static_cast<std::size_t>(latency); i < l.size(); ++i) {
        const double left = l[i], right = r[i];
        signal.push_back(readout == Readout::mid ? 0.5 * (left + right)
                                                 : std::sqrt(0.5 * (left * left + right * right)));
    }
    return signal;
}

// Many hits of one layer solo through the bare bus, each with its own noise: Humanize gives every hit its own seed
// (and moves the body's and shell's pitch and every decay a little, which these measurements do not read). Each hit
// is `spacing` seconds from its first sample; the next follows when it is done.
std::vector<std::vector<double>> renderHits(sb::Params p, sb::LayerSolo solo, int hits, double spacing) {
    for (const auto id : {sb::ParamId::drive, sb::ParamId::disperserAmt, sb::ParamId::scoopAmt, sb::ParamId::roomAmt,
                          sb::ParamId::limiter, sb::ParamId::subMono, sb::ParamId::smack})
        p.set(id, 0.0f);
    p.set(sb::ParamId::humanize, 1.0f);
    p.set(sb::ParamId::outputDb, -12.0f);
    p.set(sb::ParamId::layerSolo, static_cast<float>(solo));
    auto engine = std::make_unique<sb::Engine>();
    engine->prepare(kSr, 256, 2);
    const int latency = engine->latencySamples();
    const int frames = static_cast<int>(spacing * kSr);
    std::vector<float> l(static_cast<std::size_t>(frames + latency)), r(l.size());
    engine->process(p, nullptr, nullptr, 0);
    std::vector<std::vector<double>> out;
    for (int h = 0; h < hits; ++h) {
        engine->trigger(sb::Articulation::main, 1.0f, 1.0f, 60);
        for (int pos = 0; pos < frames; pos += 256)
            engine->process(p, l.data() + pos, r.data() + pos, std::min(256, frames - pos));
        // The hit from its first sample (latency late) to the next.
        std::vector<double> mid;
        for (int i = latency; i < frames; ++i)
            mid.push_back(0.5 * (static_cast<double>(l[static_cast<std::size_t>(i)]) + r[static_cast<std::size_t>(i)]));
        out.push_back(std::move(mid));
    }
    return out;
}

double cents(double a, double b) { return 1200.0 * std::log2(a / b); }

struct Stats {
    double worst = 0.0;
    double sum = 0.0;
    int n = 0;
    void add(double e) {
        worst = std::max(worst, std::abs(e));
        sum += std::abs(e);
        ++n;
    }
    double mean() const { return n > 0 ? sum / n : 0.0; }
};

// The magnitude spectrum of a Hann-windowed stretch, zero-padded to `size` (a power of two), by a direct radix-2 FFT.
std::vector<double> spectrum(const std::vector<double>& x, std::size_t from, std::size_t length, std::size_t size) {
    std::vector<std::complex<double>> a(size);
    for (std::size_t n = 0; n < length && from + n < x.size(); ++n) {
        const double w = std::sin(std::numbers::pi * (static_cast<double>(n) + 0.5) / static_cast<double>(length));
        a[n] = x[from + n] * w * w;
    }
    for (std::size_t i = 1, j = 0; i < size; ++i) {
        std::size_t bit = size >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(a[i], a[j]);
    }
    for (std::size_t len = 2; len <= size; len <<= 1) {
        const std::complex<double> wl = std::polar(1.0, -2.0 * std::numbers::pi / static_cast<double>(len));
        for (std::size_t i = 0; i < size; i += len) {
            std::complex<double> w(1.0);
            for (std::size_t k = 0; k < len / 2; ++k) {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
    std::vector<double> mag(size / 2);
    for (std::size_t k = 0; k < mag.size(); ++k)
        mag[k] = std::abs(a[k]);
    return mag;
}

// The time (s) where an envelope, measured from its peak on, last stands above `dbBelow` under that peak.
double timeBelow(const std::vector<double>& env, double dt, double dbBelow) {
    const auto peakAt = std::max_element(env.begin(), env.end());
    const double threshold = *peakAt * std::pow(10.0, dbBelow / 20.0);
    std::size_t last = static_cast<std::size_t>(peakAt - env.begin());
    for (std::size_t i = last; i < env.size(); ++i)
        if (env[i] > threshold)
            last = i;
    // Interpolate between the last sample above and the next (in dB).
    if (last + 1 < env.size() && env[last + 1] > 0.0) {
        const double a = 20.0 * std::log10(env[last] / *peakAt), b = 20.0 * std::log10(env[last + 1] / *peakAt);
        return (static_cast<double>(last) + (dbBelow - a) / (b - a)) * dt;
    }
    return static_cast<double>(last) * dt;
}

// Where the formula's level first falls to `dbBelow` (searched from its peak).
double formulaTimeBelow(const std::function<double(double)>& levelDb, double dbBelow, double limit) {
    double lo = 0.0, hi = limit;
    // The peak first.
    double peakT = 0.0, peak = -1e9;
    for (int i = 0; i <= 2000; ++i) {
        const double t = limit * i / 2000.0;
        if (levelDb(t) > peak) {
            peak = levelDb(t);
            peakT = t;
        }
    }
    lo = peakT;
    for (int i = 0; i < 80; ++i) {
        const double mid = 0.5 * (lo + hi);
        (levelDb(mid) - peak > dbBelow ? lo : hi) = mid;
    }
    return 0.5 * (lo + hi);
}

} // namespace

// Whether the tests run on CI (GitHub sets CI). Windows' C runtime deprecates getenv, so _dupenv_s there.
static bool onCi() {
#if defined(_WIN32)
    char* value = nullptr;
    std::size_t size = 0;
    const bool set = _dupenv_s(&value, &size, "CI") == 0 && value != nullptr;
    std::free(value);
    return set;
#else
    return std::getenv("CI") != nullptr;
#endif
}
// The render's time budget: 150 ms for an interactive picture on a developer's machine. CI's shared runners (two
// cores, other jobs) hold a 4x looser bound, which still catches a real regression without flaking; the
// RealtimeSanitizer suite leaves this test out ([timing]), since its instrumentation makes the clock meaningless.
static double renderBudgetMs() { return onCi() ? 600.0 : 150.0; }

TEST_CASE("The body's pitch is what bodyPitchHz says, wherever it sounds", "[engine][anatomy]") {
    // A pure sine (FM off, though the prediction carries FM as the engine plays it), so its zero crossings are its
    // phase. Against it: the same sine at the formula's pitch (its phase summed per sample as the
    // engine sums it) and level, through the output's DC blocker, the one filter the bus keeps for a solo layer (its
    // offset settling after a sine that starts off zero bends the first crossings by up to 30 cents; it is no
    // change of pitch). Whole periods spanning 2 ms or more, from 1 ms after the hit, within 40 dB of the body's
    // peak.
    constexpr double kTolerance = 1.0; // cents
    auto presets = factoryPresets();
    auto edge = sb::Params::defaults();
    edge.set(sb::ParamId::pitchDrop, 36.0f);
    edge.set(sb::ParamId::pitchCurve, 1.0f);
    edge.set(sb::ParamId::pitchTime, 3.0f);
    presets.push_back({"edge: 36 st drop, curve 100%, 3 ms", edge});
    edge.set(sb::ParamId::pitchCurve, 0.0f);
    edge.set(sb::ParamId::pitchTime, 1000.0f);
    edge.set(sb::ParamId::bodyHz, 32.0f);
    presets.push_back({"edge: 32 Hz, curve 0, 1 s drop", edge});
    // Full Punch's pitch moves (drop +6 st, curve +25%, time x0.65), set as it plays them: Punch itself also brings
    // in Drive and Scoop, which no Punch-free bus can hold off.
    edge.set(sb::ParamId::bodyHz, 360.0f);
    edge.set(sb::ParamId::punch, 1.0f);
    {
        const auto punched = sb::playedParams(edge);
        for (const auto id : {sb::ParamId::pitchDrop, sb::ParamId::pitchCurve, sb::ParamId::pitchTime})
            edge.set(id, punched[id]);
        edge.set(sb::ParamId::punch, 0.0f);
    }
    presets.push_back({"edge: 360 Hz, full Punch's pitch moves", edge});
    const auto crossings = [](const std::vector<double>& v) {
        std::vector<double> t;
        for (std::size_t n = 1; n < v.size(); ++n)
            if ((v[n - 1] < 0.0) != (v[n] < 0.0))
                t.push_back(static_cast<double>(n - 1) + v[n - 1] / (v[n - 1] - v[n]));
        return t;
    };
    Stats all;
    for (auto& [name, set] : presets) {
        set.set(sb::ParamId::bodyWave, 0.0f);
        set.set(sb::ParamId::bodyFm, 0.0f);
        set.set(sb::ParamId::bodyFmRatio, 1.0f);
        set.set(sb::ParamId::punch, 0.0f);
        const sb::Params played = sb::playedParams(set);
        const auto x = renderSolo(set, sb::LayerSolo::body, 0.6);
        std::vector<double> predicted;
        hba::dsp::DcBlocker dc;
        dc.prepare(sb::kDcBlockHz, kSr);
        double phase = static_cast<double>(set.real(sb::ParamId::bodyPhase)) / 360.0, fmPhase = 0.0;
        // Body FM as the engine plays it: index 2.8 x FM, 0.15 + 0.85 of it riding the drop, under the envelope.
        const double fm = played[sb::ParamId::bodyFm], ratio = played[sb::ParamId::bodyFmRatio];
        const double base = sb::anatomy::bodyPitchHz(played, 1.0e9), drop = played[sb::ParamId::pitchDrop];
        const double tau = sb::perf::t60TauSeconds(played[sb::ParamId::bodyDecay]);
        for (std::size_t n = 0; n < x.size(); ++n) {
            const double t = static_cast<double>(n) / kSr;
            const double hz = sb::anatomy::bodyPitchHz(played, t);
            const double shaped = drop > 0.0 ? 12.0 * std::log2(hz / base) / drop : 0.0;
            const double index =
                fm * 2.8 * (0.15 + 0.85 * shaped) * std::exp(-t / std::max(sb::kBodyTauFloorSeconds, tau));
            const double level = std::pow(10.0, sb::anatomy::bodyLevelDb(played, t) / 20.0);
            predicted.push_back(dc.process(
                std::sin(2.0 * std::numbers::pi * phase + index * std::sin(2.0 * std::numbers::pi * fmPhase)) * level));
            phase += hz / kSr;
            fmPhase += hz * ratio / kSr;
        }
        const auto measured = crossings(x), expected = crossings(predicted);
        Stats s;
        const std::size_t n = std::min(measured.size(), expected.size());
        for (std::size_t k = 0; k + 2 < n; ++k) {
            // Whole periods spanning at least 2 ms: high up a period is a few samples, where a crossing's last
            // thousandth of a sample would read as cents.
            std::size_t m = k + 2;
            while (m + 2 < n && measured[m] - measured[k] < 0.002 * kSr)
                m += 2;
            // From 1 ms on (the 0.2 ms attack and the oversampler's onset behind it).
            const double tMid = 0.5 * (measured[k] + measured[m]) / kSr;
            if (sb::anatomy::bodyLevelDb(played, tMid) < -40.0 || measured[k] < 0.001 * kSr)
                continue;
            s.add(cents((expected[m] - expected[k]), (measured[m] - measured[k])));
        }
        INFO(name << ": " << s.n << " periods, worst " << s.worst << " cents");
        CHECK(s.n > 10);
        CHECK(s.worst < kTolerance);
        all.worst = std::max(all.worst, s.worst);
        all.sum += s.sum;
        all.n += s.n;
        std::printf("pitch  %-40s %5d periods  worst %.4f  mean %.4f cents\n", name.c_str(), s.n, s.worst, s.mean());
    }
    std::printf("pitch  ALL worst %.4f cents, mean %.4f (tolerance %.1f)\n", all.worst, all.mean(), kTolerance);
}

TEST_CASE("Drop Curve shapes the drop, and Drop Time stays where it has fallen 60 dB", "[engine][anatomy]") {
    // A pure sine body (FM off) from a sine's zero (Start Phase 0, so the DC blocker has almost nothing to settle),
    // 24 st over 360 Hz, Drop Time 80 ms, its level held up by a long decay. Its pitch measured period by period
    // from its rising zero crossings, as dB of the drop (20 log10 of the offset over the drop); where that first
    // falls through -20 dB and through -60 dB, against dropShape's 1000^-(u^p): T (1/3)^(1/p), and T itself.
    constexpr double kNote = 360.0, kDrop = 24.0, kTime = 0.080;
    struct Measured {
        double t20 = 0.0, t60 = 0.0, atFifth = 0.0; // s, s, and the offset (st) a fifth of Drop Time in
    };
    const auto measure = [&](double curve) {
        auto set = sb::Params::defaults();
        set.set(sb::ParamId::bodyWave, 0.0f);
        set.set(sb::ParamId::bodyFm, 0.0f);
        set.set(sb::ParamId::bodyFmRatio, 1.0f);
        set.set(sb::ParamId::bodyPhase, 0.0f);
        set.set(sb::ParamId::punch, 0.0f);
        set.set(sb::ParamId::bodyHz, static_cast<float>(kNote));
        set.set(sb::ParamId::pitchDrop, static_cast<float>(kDrop));
        set.set(sb::ParamId::pitchTime, static_cast<float>(kTime * 1000.0));
        set.set(sb::ParamId::pitchCurve, static_cast<float>(curve));
        set.set(sb::ParamId::bodyDecay, 8000.0f);
        const auto x = renderSolo(set, sb::LayerSolo::body, 2.0 * kTime);
        std::vector<double> up; // rising zero crossings (samples)
        for (std::size_t n = 1; n < x.size(); ++n)
            if (x[n - 1] < 0.0 && x[n] >= 0.0)
                up.push_back(static_cast<double>(n - 1) + x[n - 1] / (x[n - 1] - x[n]));
        // Each period's middle (s) and its pitch as dB of the drop.
        std::vector<std::pair<double, double>> track;
        for (std::size_t k = 0; k + 1 < up.size(); ++k) {
            const double offset = 12.0 * std::log2(kSr / (up[k + 1] - up[k]) / kNote);
            if (offset <= 0.0)
                break; // past the drop, into the measurement's floor
            track.emplace_back(0.5 * (up[k] + up[k + 1]) / kSr, 20.0 * std::log10(offset / kDrop));
        }
        const auto through = [&track](double db) {
            for (std::size_t k = 1; k < track.size(); ++k)
                if (track[k].second <= db) {
                    const auto [t0, d0] = track[k - 1];
                    const auto [t1, d1] = track[k];
                    return t0 + (t1 - t0) * (db - d0) / (d1 - d0);
                }
            return -1.0;
        };
        const auto offsetAt = [&track](double t) {
            for (std::size_t k = 1; k < track.size(); ++k)
                if (track[k].first >= t) {
                    const auto [t0, d0] = track[k - 1];
                    const auto [t1, d1] = track[k];
                    return kDrop * std::pow(10.0, (d0 + (d1 - d0) * (t - t0) / (t1 - t0)) / 20.0);
                }
            return -1.0;
        };
        return Measured{through(-20.0), through(-60.0), offsetAt(0.2 * kTime)};
    };
    std::vector<Measured> all;
    for (const double curve : {0.15, 0.5, 0.85}) {
        const double p = sb::perf::dropShapeExponent(curve);
        const Measured m = measure(curve);
        const double t20 = kTime * std::pow(1.0 / 3.0, 1.0 / p);
        const double fifth = sb::pitchOffsetSt(0.2 * kTime, kDrop, kTime, p);
        std::printf("drop   curve %3.0f%% (t^%.3f): -20 dB at %6.2f ms (formula %6.2f), -60 dB at %6.2f ms (Drop Time "
                    "%.0f), %5.2f st a fifth in (formula %5.2f)\n",
                    curve * 100.0, p, m.t20 * 1000.0, t20 * 1000.0, m.t60 * 1000.0, kTime * 1000.0, m.atFifth, fifth);
        INFO("curve " << curve);
        CHECK(m.t20 == Catch::Approx(t20).epsilon(0.01));
        CHECK(m.t60 == Catch::Approx(kTime).epsilon(0.005));
        CHECK(m.atFifth == Catch::Approx(fifth).epsilon(0.01));
        all.push_back(m);
    }
    // The curve moves the drop: a fifth of the way in, the low curve is still most of the drop up while the high
    // one is nearly down, and their -20 dB points are tens of milliseconds apart.
    CHECK(all.front().atFifth - all.back().atFifth > 10.0);
    CHECK(all.front().t20 - all.back().t20 > 0.020);
}

TEST_CASE("The shell's modes ring where shellModes says", "[engine][anatomy]") {
    // A long Hann window from 150 ms (the strike's tension bend has settled), zero-padded 4x, parabolic peaks; the
    // modes measured within 40 dB of the loudest, each searched within +-3% (or half way to a neighbour).
    constexpr double kTolerance = 1.0; // cents
    auto presets = factoryPresets();
    auto edge = sb::Params::defaults();
    edge.set(sb::ParamId::shellModel, 3.0f); // Metallic Bar: modes up past the ceiling
    edge.set(sb::ParamId::shellTune, 24.0f);
    edge.set(sb::ParamId::shellStretch, 1.0f);
    edge.set(sb::ParamId::metal, 1.0f);
    presets.push_back({"edge: Metallic Bar +24 st, stretch 100%, Metal", edge});
    edge = sb::Params::defaults();
    edge.set(sb::ParamId::bodyHz, 32.0f);
    edge.set(sb::ParamId::shellTune, -24.0f);
    edge.set(sb::ParamId::shellStretch, -0.5f);
    edge.set(sb::ParamId::shellDecay, 10000.0f);
    presets.push_back({"edge: root at its 45 Hz floor, stretch -50%", edge});
    Stats all;
    for (const auto& [name, set] : presets) {
        const sb::Params played = sb::playedParams(set);
        const auto modes = sb::anatomy::shellModes(played, kSr);
        // As long as the fundamental rings (0.6..2 s), so modes a few Hz apart still resolve.
        const double windowSeconds = std::clamp(3.0 * modes[0].tauSeconds, 0.6, 2.0);
        const auto x = renderSolo(set, sb::LayerSolo::shell, 0.15 + windowSeconds);
        const std::size_t from = static_cast<std::size_t>(0.15 * kSr),
                          length = static_cast<std::size_t>(windowSeconds * kSr);
        constexpr std::size_t kSize = 1u << 18;
        const auto mag = spectrum(x, from, length, kSize);
        const double binHz = kSr / kSize;
        struct Found {
            double formulaHz, measuredHz, level;
        };
        std::vector<Found> found;
        for (std::size_t k = 0; k < modes.size(); ++k) {
            const auto& m = modes[k];
            if (m.weightDb <= -90.0 || m.hz > 0.4 * kSr)
                continue;
            double half = 0.03 * m.hz;
            for (std::size_t j = 0; j < modes.size(); ++j)
                if (j != k && modes[j].weightDb > -90.0 && std::abs(modes[j].hz - m.hz) > 1e-9)
                    half = std::min(half, 0.5 * std::abs(modes[j].hz - m.hz));
            // A neighbour closer than 4 Hann main lobes leaks into the peak: not resolvable at this length.
            if (half < 4.0 / windowSeconds)
                continue;
            const auto lo = static_cast<std::size_t>((m.hz - half) / binHz),
                       hi = static_cast<std::size_t>((m.hz + half) / binHz);
            std::size_t best = lo;
            for (std::size_t b = lo; b <= hi && b + 1 < mag.size(); ++b)
                if (mag[b] > mag[best])
                    best = b;
            if (best <= lo || best >= hi)
                continue; // no peak inside: not separable here
            const double a = std::log(mag[best - 1]), b = std::log(mag[best]), c = std::log(mag[best + 1]);
            const double offset = 0.5 * (a - c) / (a - 2.0 * b + c);
            found.push_back({m.hz, (static_cast<double>(best) + offset) * binHz, mag[best]});
        }
        double loudest = 0.0;
        for (const auto& f : found)
            loudest = std::max(loudest, f.level);
        Stats s;
        for (const auto& f : found)
            if (f.level > loudest * 0.01)
                s.add(cents(f.measuredHz, f.formulaHz));
        INFO(name << ": " << s.n << " modes, worst " << s.worst << " cents");
        CHECK(s.n >= 3);
        CHECK(s.worst < kTolerance);
        all.worst = std::max(all.worst, s.worst);
        all.sum += s.sum;
        all.n += s.n;
        std::printf("modes  %-40s %3d modes  worst %.4f  mean %.4f cents\n", name.c_str(), s.n, s.worst, s.mean());
    }
    std::printf("modes  ALL worst %.4f cents, mean %.4f (tolerance %.1f)\n", all.worst, all.mean(), kTolerance);
}

TEST_CASE("Each layer falls 60 dB when the formulas say", "[engine][anatomy]") {
    // Body: the pure sine's peak per half cycle. Shell: the fundamental mode's level (a narrow Goertzel window
    // stepped through the hit), its slope between -10 and -50 dB as a time constant. Wire: its RMS per 5 ms (Buzz
    // off: its coupling to the head is not in the formula), with the click off. Click: its RMS per 0.5 ms alone.
    constexpr double kBodyTolerance = 0.01, kShellTolerance = 0.02, kWireTolerance = 0.03, kClickTolerance = 0.05;
    Stats body, shell, wire;
    const auto presets = factoryPresets();
    for (std::size_t idx = 0; idx < presets.size(); idx += static_cast<std::size_t>(hba::core::test::sweepStep(5))) {
        const auto& [name, set0] = presets[idx];
        sb::Params set = set0;
        set.set(sb::ParamId::bodyWave, 0.0f);
        set.set(sb::ParamId::bodyFm, 0.0f);
        set.set(sb::ParamId::wireBuzz, 0.0f);
        set.set(sb::ParamId::clickAmt, 0.0f);
        const sb::Params played = sb::playedParams(set);

        {
            const double t60 = sb::perf::t60TauSeconds(played[sb::ParamId::bodyDecay]) * sb::kLn1000;
            const auto x = renderSolo(set, sb::LayerSolo::body, std::min(12.0, t60 * 1.3 + 0.05));
            // Its peak over each period (a pure sine: the envelope at the period's peak).
            std::vector<double> env;
            const std::size_t hop = 64;
            const auto period = static_cast<std::size_t>(kSr / static_cast<double>(played[sb::ParamId::bodyHz])) + 1;
            for (std::size_t i = 0; i + period < x.size(); i += hop) {
                double m = 0.0;
                for (std::size_t j = i; j < i + period; ++j)
                    m = std::max(m, std::abs(x[j]));
                env.push_back(m);
            }
            const double measured = timeBelow(env, hop / kSr, -60.0);
            const double formula =
                formulaTimeBelow([&](double t) { return sb::anatomy::bodyLevelDb(played, t); }, -60.0, t60 * 2.0);
            body.add(measured / formula - 1.0);
            INFO(name << " body: measured " << measured << " s, formula " << formula);
            CHECK(std::abs(measured / formula - 1.0) < kBodyTolerance);
        }
        {
            const auto modes = sb::anatomy::shellModes(played, kSr);
            const double hz = modes[0].hz, tau = modes[0].tauSeconds;
            const auto x = renderSolo(set, sb::LayerSolo::shell, std::min(12.0, tau * 7.0 + 0.1));
            // The fundamental's amplitude through a window of 40 periods, every 10 ms.
            const auto win = static_cast<std::size_t>(40.0 * kSr / hz);
            std::vector<double> t, db;
            // From 150 ms: the strike's tension bend (which moves the mode off `hz`) has settled.
            for (std::size_t i = static_cast<std::size_t>(0.15 * kSr); i + win < x.size();
                 i += static_cast<std::size_t>(0.01 * kSr)) {
                std::complex<double> acc;
                for (std::size_t n = 0; n < win; ++n) {
                    const double w =
                        std::sin(std::numbers::pi * (static_cast<double>(n) + 0.5) / static_cast<double>(win));
                    acc += x[i + n] * w * w *
                           std::polar(1.0, -2.0 * std::numbers::pi * hz * static_cast<double>(i + n) / kSr);
                }
                t.push_back((static_cast<double>(i) + 0.5 * static_cast<double>(win)) / kSr);
                db.push_back(20.0 * std::log10(std::abs(acc) + 1e-30));
            }
            // Least squares over -10..-50 dB under its first level.
            double sx = 0, sy = 0, sxx = 0, sxy = 0;
            int n = 0;
            for (std::size_t i = 0; i < t.size(); ++i)
                if (db[i] < db[0] - 10.0 && db[i] > db[0] - 50.0) {
                    sx += t[i];
                    sy += db[i];
                    sxx += t[i] * t[i];
                    sxy += t[i] * db[i];
                    ++n;
                }
            const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx); // dB per second
            const double measuredTau = -20.0 / std::log(10.0) / slope;
            shell.add(measuredTau / tau - 1.0);
            INFO(name << " shell fundamental: measured tau " << measuredTau << " s, formula " << tau << " (" << n
                      << " points)");
            CHECK(n >= 5);
            CHECK(std::abs(measuredTau / tau - 1.0) < kShellTolerance);
        }
        {
            const double t60 = sb::perf::t60TauSeconds(played[sb::ParamId::wireDecay]) * sb::kLn1000;
            // The hit grid averages channel powers. A mono fold changes level as the stereo field opens.
            const auto x =
                renderSolo(set, sb::LayerSolo::wire, std::min(12.0, t60 * 1.3 + 0.05), kSr, Readout::stereoRms);
            const auto hop = static_cast<std::size_t>(0.005 * kSr);
            std::vector<double> env;
            for (std::size_t i = 0; i + hop < x.size(); i += hop) {
                double e = 0.0;
                for (std::size_t j = i; j < i + hop; ++j)
                    e += x[j] * x[j];
                env.push_back(std::sqrt(e / static_cast<double>(hop)));
            }
            // Its noise wanders: the level smoothed over 25 ms before reading the crossing.
            std::vector<double> smooth(env.size());
            for (std::size_t i = 0; i < env.size(); ++i) {
                double e = 0.0;
                int c = 0;
                for (std::size_t j = i >= 2 ? i - 2 : 0; j <= std::min(env.size() - 1, i + 2); ++j, ++c)
                    e += env[j] * env[j];
                smooth[i] = std::sqrt(e / c);
            }
            const double measured = timeBelow(smooth, hop / kSr, -60.0);
            const double formula =
                formulaTimeBelow([&](double tt) { return sb::anatomy::wireLevelDb(played, tt); }, -60.0, t60 * 2.0);
            wire.add(measured / formula - 1.0);
            INFO(name << " wire: measured " << measured << " s, formula " << formula);
            CHECK(std::abs(measured / formula - 1.0) < kWireTolerance);
        }
    }
    // The click alone, as heard: its expected level (each sample's energy averaged over 256 hits, each with its own
    // noise; one hit's noise wanders its tail by several dB), its first 200 Hz taken off (the bus's DC blocker turns
    // the click's DC into a recovery below 30 Hz that would hold the -60 dB point back by up to 14 ms and varies
    // with each hit's noise; a 200 Hz high-pass's own recovery is gone within 3 ms). Its -60 dB point read from a
    // line fitted to its decay between -50 and -70 dB.
    Stats click;
    for (const float tone : hba::core::test::sweep({800.0f, 2400.0f, 6000.0f, 12000.0f})) {
        auto set = sb::Params::defaults();
        set.set(sb::ParamId::wireLevel, 0.0f);
        set.set(sb::ParamId::clickTone, tone);
        constexpr int kHits = 256;
        const auto hits = renderHits(set, sb::LayerSolo::wire, kHits, 0.06);
        std::vector<double> energy(hits[0].size());
        const auto hp = hba::dsp::BiquadCoefs::highpass(200.0, 0.7071, kSr);
        for (const auto& x : hits) {
            hba::dsp::BiquadState st;
            for (std::size_t i = 0; i < x.size(); ++i) {
                const double y = st.process(hp, x[i]);
                energy[i] += y * y / kHits;
            }
        }
        const auto peakAt = static_cast<std::size_t>(std::max_element(energy.begin(), energy.end()) - energy.begin());
        double sx = 0, sy = 0, sxx = 0, sxy = 0;
        int n = 0;
        bool reached = false;
        for (std::size_t i = peakAt; i < energy.size(); ++i) {
            const double db = 10.0 * std::log10(std::max(energy[i] / energy[peakAt], 1e-30));
            reached = reached || db < -50.0;
            if (!reached)
                continue;
            if (db < -70.0)
                break;
            const double t = static_cast<double>(i) / kSr;
            sx += t;
            sy += db;
            sxx += t * t;
            sxy += t * db;
            ++n;
        }
        const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx), offset = (sy - slope * sx) / n;
        const double measured = (-60.0 - offset) / slope;
        const double formula = sb::anatomy::clickSeconds(sb::playedParams(set));
        click.add(measured / formula - 1.0);
        INFO("click at " << tone << " Hz: measured " << measured << " s, formula " << formula << " (" << n
                         << " samples)");
        CHECK(n > 20);
        CHECK(std::abs(measured / formula - 1.0) < kClickTolerance);
        std::printf("T60    click tone %5.0f  measured %.3f ms  formula %.3f ms  %+.2f%%\n", static_cast<double>(tone),
                    measured * 1000.0, formula * 1000.0, (measured / formula - 1.0) * 100.0);
    }
    std::printf("T60    body worst %.2f%% mean %.2f%% (tolerance %.0f%%)\n", body.worst * 100, body.mean() * 100,
                kBodyTolerance * 100);
    std::printf("T60    shell fundamental tau worst %.4f%% mean %.4f%% (tolerance %.0f%%)\n", shell.worst * 100,
                shell.mean() * 100, kShellTolerance * 100);
    std::printf("T60    wire worst %.2f%% mean %.2f%% (tolerance %.0f%%)\n", wire.worst * 100, wire.mean() * 100,
                kWireTolerance * 100);
    std::printf("T60    click worst %.2f%% mean %.2f%% (tolerance %.0f%%)\n", click.worst * 100, click.mean() * 100,
                kClickTolerance * 100);
}

TEST_CASE("The wire's average spectrum falls 6 dB at the band's edges; the click centres where clickHz says",
          "[engine][anatomy]") {
    // Wire alone (click, buzz and duck off): its average spectrum over 32 hits, each with its own noise (Hann frames
    // of 4096, half overlapped, over each hit's first 0.8 s, every frame normalised to its own power so the decay
    // does not weigh them), smoothed over a sixth of an octave; its -6 dB edges re its peak. One hit's noise is not
    // enough: Snare Wire's band flattens onto its high-pass 1.8 dB under the -6 dB line, where a few tenths of a dB of
    // wander move the upper edge by half an octave (three noises measured 2238, 3328 and 2801 Hz for a 2491 Hz edge).
    constexpr double kEdgeTolerance = 0.1; // octaves
    Stats edges;
    for (int colour = 0; colour < 3; ++colour) {
        for (const float tone : hba::core::test::sweep({1200.0f, 4000.0f, 9000.0f})) {
            auto set = sb::Params::defaults();
            set.set(sb::ParamId::wireColor, static_cast<float>(colour));
            set.set(sb::ParamId::wireTone, tone);
            set.set(sb::ParamId::clickAmt, 0.0f);
            set.set(sb::ParamId::wireBuzz, 0.0f);
            set.set(sb::ParamId::wireDuck, 0.0f);
            const auto hits = renderHits(set, sb::LayerSolo::wire, 32, 1.2);
            constexpr std::size_t kFrame = 4096;
            std::vector<double> psd(kFrame / 2);
            int frames = 0;
            for (const auto& x : hits)
                for (std::size_t from = 0; from + kFrame < static_cast<std::size_t>(0.8 * kSr);
                     from += kFrame / 2, ++frames) {
                    const auto mag = spectrum(x, from, kFrame, kFrame);
                    double total = 0.0;
                    for (const double m : mag)
                        total += m * m;
                    for (std::size_t k = 0; k < psd.size(); ++k)
                        psd[k] += mag[k] * mag[k] / total;
                }
            const double binHz = kSr / kFrame;
            std::vector<double> smooth(psd.size());
            for (std::size_t k = 1; k < psd.size(); ++k) {
                const double f = static_cast<double>(k) * binHz;
                const auto lo = static_cast<std::size_t>(std::max(1.0, f * std::pow(2.0, -1.0 / 12.0) / binHz));
                const auto hi =
                    std::min(psd.size() - 1, static_cast<std::size_t>(f * std::pow(2.0, 1.0 / 12.0) / binHz) + 1);
                double e = 0.0;
                for (std::size_t j = lo; j <= hi; ++j)
                    e += psd[j];
                smooth[k] = e / static_cast<double>(hi - lo + 1);
            }
            const auto top = static_cast<std::size_t>(0.45 * kSr / binHz),
                       bottom = static_cast<std::size_t>(40.0 / binHz);
            std::size_t peakBin = bottom;
            for (std::size_t k = bottom; k < top; ++k)
                if (smooth[k] > smooth[peakBin])
                    peakBin = k;
            const double threshold = smooth[peakBin] * std::pow(10.0, -0.6);
            std::size_t lo = peakBin, hi = peakBin;
            while (lo > bottom && smooth[lo] > threshold)
                --lo;
            while (hi < top && smooth[hi] > threshold)
                ++hi;
            const auto [fLo, fHi] = sb::anatomy::wireBandHz(sb::playedParams(set), kSr);
            const double mLo = static_cast<double>(lo) * binHz, mHi = static_cast<double>(hi) * binHz;
            const double eLo = std::log2(mLo / fLo);
            // An edge past 0.45 x the rate (the measured range) only has to be past it in both.
            const double eHi =
                fHi >= 0.45 * kSr ? (hi >= top ? 0.0 : std::log2(mHi / (0.45 * kSr))) : std::log2(mHi / fHi);
            edges.add(eLo);
            edges.add(eHi);
            INFO("colour " << colour << " tone " << tone << ": measured " << mLo << ".." << mHi << " Hz, formula "
                           << fLo << ".." << fHi << " (" << frames << " frames)");
            CHECK(std::abs(eLo) < kEdgeTolerance);
            CHECK(std::abs(eHi) < kEdgeTolerance);
            std::printf("band   colour %d tone %5.0f  formula %6.0f..%6.0f Hz  low %+.3f oct  high %+.3f oct\n", colour,
                        static_cast<double>(tone), fLo, fHi, eLo, eHi);
        }
    }
    std::printf("band   ALL worst %.3f oct, mean %.3f (tolerance %.2f)\n", edges.worst, edges.mean(), kEdgeTolerance);

    // The click's centre: the centre of its energy in log frequency over Click Tone +-1 octave (to 20 kHz), each
    // bin weighed by its power, as clickHz weighs it. Its energy spectrum averaged over 256 hits, each with its own
    // noise (a whole hit, 60 ms, rectangular: all of it). Its band's top is broad (0.7 dB down a quarter octave
    // either side), so its peak is no centre: one noise moved it by up to 490 cents.
    constexpr double kCentreTolerance = 10.0; // cents
    Stats centre;
    for (const float tone : hba::core::test::sweep({800.0f, 1800.0f, 4800.0f, 9000.0f, 12000.0f})) {
        auto set = sb::Params::defaults();
        set.set(sb::ParamId::wireLevel, 0.0f);
        set.set(sb::ParamId::clickTone, tone);
        constexpr int kHits = 256;
        const auto hits = renderHits(set, sb::LayerSolo::wire, kHits, 0.06);
        constexpr std::size_t kSize = 4096;
        std::vector<double> power(kSize / 2);
        for (const auto& x : hits) {
            std::vector<std::complex<double>> a(kSize);
            for (std::size_t n = 0; n < x.size() && n < kSize; ++n)
                a[n] = x[n];
            for (std::size_t i = 1, j = 0; i < kSize; ++i) {
                std::size_t bit = kSize >> 1;
                for (; j & bit; bit >>= 1)
                    j ^= bit;
                j ^= bit;
                if (i < j)
                    std::swap(a[i], a[j]);
            }
            for (std::size_t len = 2; len <= kSize; len <<= 1) {
                const std::complex<double> wl = std::polar(1.0, -2.0 * std::numbers::pi / static_cast<double>(len));
                for (std::size_t i = 0; i < kSize; i += len) {
                    std::complex<double> w(1.0);
                    for (std::size_t k = 0; k < len / 2; ++k) {
                        const auto u = a[i + k], v = a[i + k + len / 2] * w;
                        a[i + k] = u + v;
                        a[i + k + len / 2] = u - v;
                        w *= wl;
                    }
                }
            }
            for (std::size_t k = 0; k < power.size(); ++k)
                power[k] += std::norm(a[k]);
        }
        const double binHz = kSr / kSize;
        double num = 0.0, den = 0.0;
        for (std::size_t k = 1; k < power.size(); ++k) {
            const double f = static_cast<double>(k) * binHz;
            if (f < 0.5 * tone || f > std::min(2.0 * tone, 20000.0))
                continue;
            num += power[k] * std::log2(f / tone);
            den += power[k];
        }
        const double measured = tone * std::pow(2.0, num / den);
        const double formula = sb::anatomy::clickHz(sb::playedParams(set));
        centre.add(cents(measured, formula));
        INFO("click " << tone << " Hz: measured centre " << measured << " Hz, formula " << formula);
        CHECK(std::abs(cents(measured, formula)) < kCentreTolerance);
        std::printf("click  tone %5.0f  measured %7.1f Hz  formula %7.1f Hz  %+.2f cents\n", static_cast<double>(tone),
                    measured, formula, cents(measured, formula));
    }
    std::printf("click  ALL worst %.2f cents, mean %.2f (tolerance %.0f)\n", centre.worst, centre.mean(),
                kCentreTolerance);
}

TEST_CASE("The anatomy measures what it says", "[engine][anatomy]") {
    // A sine of known level lands in its row at that level; white noise fills each row by its width; and over a whole
    // hit, every layer's cells hold the energy its render has.
    std::array<float, sb::Anatomy::kColumns * sb::Anatomy::kRows> power{};
    std::array<float, sb::Anatomy::kColumns> strongest{};
    const double seconds = 1.0;
    for (const double hz : {35.0, 55.0, 185.0, 440.0, 1300.0, 5000.0, 12000.0}) {
        std::vector<float> l(static_cast<std::size_t>(1.1 * kSr));
        for (std::size_t n = 0; n < l.size(); ++n)
            l[n] = static_cast<float>(0.5 * std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(n) / kSr));
        sb::measureAnatomyGrid(l, l, kSr, seconds, power, &strongest);
        const double x = std::log(hz / 30.0) / std::log(20000.0 / 30.0) * 96;
        const int row = static_cast<int>(std::floor(x));
        // Within a tenth of a row of an edge, the line may share it with that neighbour.
        const int other = x - row < 0.1 ? row - 1 : x - row > 0.9 ? row + 1 : row;
        for (int c = 64; c < 120; c += 11) {
            double total = 0.0;
            for (int r = 0; r < sb::Anatomy::kRows; ++r)
                total += power[static_cast<std::size_t>(c * sb::Anatomy::kRows + r)];
            double inRow = power[static_cast<std::size_t>(c * sb::Anatomy::kRows + row)];
            if (other != row)
                inRow += power[static_cast<std::size_t>(c * sb::Anatomy::kRows + other)];
            CAPTURE(hz, c);
            CHECK(10.0 * std::log10(inRow / 0.125) == Catch::Approx(0.0).margin(0.1)); // 0.5 amplitude: 0.125 power
            CHECK(inRow / total > 0.99);                                               // a line, one row wide
            if (hz < 4000.0)
                CHECK(cents(strongest[static_cast<std::size_t>(c)], hz) == Catch::Approx(0.0).margin(1.0));
        }
    }
    // White noise: each row's power is the noise's density times the row's width (2 sigma^2 / sr per Hz). Averaged
    // over 16 noises and the late columns: a row then reads within a few tenths of a dB of its expectation.
    {
        constexpr int kNoises = 16;
        std::array<double, sb::Anatomy::kRows> mean{};
        std::uint32_t s1 = 1, s2 = 7;
        std::vector<float> l(static_cast<std::size_t>(1.1 * kSr)), r(l.size());
        for (int trial = 0; trial < kNoises; ++trial) {
            for (std::size_t n = 0; n < l.size(); ++n) {
                s1 = s1 * 1664525u + 1013904223u;
                s2 = s2 * 1664525u + 1013904223u;
                l[n] = static_cast<float>(static_cast<double>(s1) / 4294967296.0 - 0.5);
                r[n] = static_cast<float>(static_cast<double>(s2) / 4294967296.0 - 0.5);
            }
            sb::measureAnatomyGrid(l, r, kSr, seconds, power, nullptr);
            for (int row = 0; row < sb::Anatomy::kRows; ++row)
                for (int c = 64; c < 128; ++c)
                    mean[static_cast<std::size_t>(row)] +=
                        power[static_cast<std::size_t>(c * sb::Anatomy::kRows + row)] / (64.0 * kNoises);
        }
        const double variance = 1.0 / 12.0, ratio = std::pow(20000.0 / 30.0, 1.0 / 96.0);
        Stats rows;
        for (int row = 0; row < sb::Anatomy::kRows; ++row) {
            const double width = sb::Anatomy::rowHz(row) * (ratio - 1.0) / std::sqrt(ratio);
            const double db = 10.0 * std::log10(mean[static_cast<std::size_t>(row)] / (2.0 * variance / kSr * width));
            rows.add(db);
            CAPTURE(row);
            CHECK(std::abs(db) < 1.0);
        }
        std::printf(
            "cells  white noise, every row: worst %.2f dB, mean %.2f dB off its density x width (tolerance 1.0)\n",
            rows.worst, rows.mean());
    }
}

namespace {

void checkAnatomyLayerEnergyQuarter(std::size_t quarter) {
    std::array<float, sb::Anatomy::kColumns * sb::Anatomy::kRows> power{};
    Stats energy;
    const auto presets = factoryPresets();
    const std::size_t begin = quarter * presets.size() / 4;
    const std::size_t end = (quarter + 1) * presets.size() / 4;
    for (std::size_t idx = begin; idx < end; idx += static_cast<std::size_t>(hba::core::test::sweepStep(5))) {
        const auto& [name, set] = presets[idx];
        const auto renders = sb::renderAnatomyLayers(set, sb::defaultRoutes(), sb::defaultModCurves(), kSr);
        for (int layer = 0; layer < sb::Anatomy::layerCount; ++layer) {
            const auto i = static_cast<std::size_t>(layer);
            sb::measureAnatomyGrid(renders.left[i], renders.right[i], kSr, renders.seconds, power, nullptr);
            double cells = 0.0;
            for (int c = 0; c < sb::Anatomy::kColumns; ++c) {
                const double u0 = static_cast<double>(c) / sb::Anatomy::kColumns,
                             u1 = static_cast<double>(c + 1) / sb::Anatomy::kColumns;
                const double span = renders.seconds * (u1 * u1 - u0 * u0);
                for (int r = 0; r < sb::Anatomy::kRows; ++r)
                    cells += power[static_cast<std::size_t>(c * sb::Anatomy::kRows + r)] * span;
            }
            double direct = 0.0;
            const auto n = std::min(renders.left[i].size(), static_cast<std::size_t>(renders.seconds * kSr));
            for (std::size_t k = 0; k < n; ++k)
                direct += 0.5 * (static_cast<double>(renders.left[i][k]) * renders.left[i][k] +
                                 static_cast<double>(renders.right[i][k]) * renders.right[i][k]);
            direct /= kSr;
            const double db = 10.0 * std::log10(cells / direct);
            energy.add(db);
            INFO(name << " layer " << layer << ": cells " << cells << ", render " << direct);
            CHECK(std::abs(db) < 1.0);
        }
    }
    std::printf("cells  layer energy vs render (%zu/4): worst %.2f dB, mean %.2f dB (tolerance 1.0)\n", quarter + 1,
                energy.worst, energy.mean());
}

void checkAnatomyKeyQuarter(std::size_t quarter) {
    const auto presets = factoryPresets();
    const std::size_t begin = quarter * presets.size() / 4;
    const std::size_t end = (quarter + 1) * presets.size() / 4;
    for (std::size_t idx = begin; idx < end; idx += static_cast<std::size_t>(hba::core::test::sweepStep(5))) {
        const auto& [name, set] = presets[idx];
        INFO(name);
        const auto a = sb::renderAnatomy(set, sb::defaultRoutes(), sb::defaultModCurves(), kSr);
        CHECK(a->key == sb::anatomyKey(set, sb::defaultRoutes(), sb::defaultModCurves(), kSr));
        CHECK(a->seconds >= 0.1f);
        CHECK(a->seconds <= 2.0f);
        // The sum's loudest cell is 0 dB; the onset is normalised to the sum's peak.
        float loudest = -1e9f, onsetPeak = 0.0f;
        for (float v : a->db[sb::Anatomy::sum])
            loudest = std::max(loudest, v);
        for (float v : a->onset[sb::Anatomy::sum])
            onsetPeak = std::max(onsetPeak, std::abs(v));
        CHECK(loudest == 0.0f);
        CHECK(onsetPeak == Catch::Approx(1.0f));
    }
}

} // namespace

TEST_CASE("The anatomy's cells hold each layer's render energy across factory presets (1/4)", "[engine][anatomy]") {
    checkAnatomyLayerEnergyQuarter(0);
}
TEST_CASE("The anatomy's cells hold each layer's render energy across factory presets (2/4)", "[engine][anatomy]") {
    checkAnatomyLayerEnergyQuarter(1);
}
TEST_CASE("The anatomy's cells hold each layer's render energy across factory presets (3/4)", "[engine][anatomy]") {
    checkAnatomyLayerEnergyQuarter(2);
}
TEST_CASE("The anatomy's cells hold each layer's render energy across factory presets (4/4)", "[engine][anatomy]") {
    checkAnatomyLayerEnergyQuarter(3);
}

TEST_CASE("The strike's low rows have no holes: a frame spreads what it cannot resolve", "[engine][anatomy]") {
    // In the first 20 ms the frames are short and their bins far wider than a low row. Noise and transients there
    // must fill the rows they cannot tell apart, not pile into a few: inside the sum's -40 dB envelope (columns
    // from the second to 20 ms, rows 30..300 Hz), no cell sits more than 25 dB under the mean (in dB) of its 8
    // neighbours.
    constexpr double kTolerance = 25.0; // dB under the neighbours' mean
    std::vector<Named> hits{{"default", sb::Params::defaults()}};
    for (const auto& n : factoryPresets())
        if (n.name.find("Neuro Crack") != std::string::npos)
            hits.push_back(n);
    REQUIRE(hits.size() == 2);
    for (const auto& [name, set] : hits) {
        const auto a = sb::renderAnatomy(set, sb::defaultRoutes(), sb::defaultModCurves(), kSr);
        double worst = -1e9;
        int checked = 0;
        for (int c = 1; c + 1 < sb::Anatomy::kColumns && a->columnSeconds(c) <= 0.020f; ++c)
            for (int r = 1; r + 1 < sb::Anatomy::kRows && sb::Anatomy::rowHz(r) <= 300.0f; ++r) {
                double mean = 0.0;
                for (int dc = -1; dc <= 1; ++dc)
                    for (int dr = -1; dr <= 1; ++dr)
                        if (dc != 0 || dr != 0)
                            mean += a->at(sb::Anatomy::sum, c + dc, r + dr) / 8.0;
                if (mean < -40.0)
                    continue;
                ++checked;
                const double under = mean - a->at(sb::Anatomy::sum, c, r);
                worst = std::max(worst, under);
                CAPTURE(name, c, r, a->columnSeconds(c), sb::Anatomy::rowHz(r), mean);
                CHECK(under < kTolerance);
            }
        CHECK(checked > 50);
        std::printf("holes  %-24s %4d cells  worst %.1f dB under its neighbours (tolerance %.0f)\n", name.c_str(),
                    checked, worst, kTolerance);
    }
}

TEST_CASE("An anatomy is keyed by what it was rendered from, its sum normalised (1/4)", "[engine][anatomy]") {
    checkAnatomyKeyQuarter(0);
    auto changed = sb::Params::defaults();
    changed.set(sb::ParamId::drive, 0.5f);
    CHECK(sb::anatomyKey(changed, {}, sb::defaultModCurves(), kSr) !=
          sb::anatomyKey(sb::Params::defaults(), {}, sb::defaultModCurves(), kSr));
}
TEST_CASE("An anatomy is keyed by what it was rendered from, its sum normalised (2/4)", "[engine][anatomy]") {
    checkAnatomyKeyQuarter(1);
}
TEST_CASE("An anatomy is keyed by what it was rendered from, its sum normalised (3/4)", "[engine][anatomy]") {
    checkAnatomyKeyQuarter(2);
}
TEST_CASE("An anatomy is keyed by what it was rendered from, its sum normalised (4/4)", "[engine][anatomy]") {
    checkAnatomyKeyQuarter(3);
}

TEST_CASE("An anatomy renders within its interactive budget", "[engine][anatomy][timing]") {
    double worst = 0.0;
    std::string worstName;
    for (const auto& [name, set] : factoryPresets()) {
        const auto t0 = std::chrono::steady_clock::now();
        const auto a = sb::renderAnatomy(set, sb::defaultRoutes(), sb::defaultModCurves(), kSr);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        if (ms > worst) {
            worst = ms;
            worstName = name;
        }
        CHECK(a != nullptr);
    }
    std::printf("time   worst %.1f ms (%s) for a hit at 48 kHz, budget %.0f ms\n", worst, worstName.c_str(),
                renderBudgetMs());
    CHECK(worst < renderBudgetMs());
}
