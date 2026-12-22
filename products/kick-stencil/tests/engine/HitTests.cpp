// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Truth tests for the hit picture (dt/hit.h, dt/hit_render.h): the lines the stage draws from dt/kick.h against
// what the engine renders, across the factory presets. Each prints what it measured (run
// dt_engine_tests "[hit]" -s to see it).
#include "dt/hit_render.h"
#include "dt/kick.h"
#include "dt/preset.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace dt;

namespace {

constexpr double kSr = 48000.0;

std::vector<Preset> factoryPresets() {
    std::vector<Preset> out;
    for (const auto& entry : std::filesystem::directory_iterator(DT_PRESET_DIR)) {
        if (entry.path().extension() != ".json")
            continue;
        std::ifstream in(entry.path());
        std::stringstream text;
        text << in.rdbuf();
        if (auto p = parsePreset(text.str()))
            out.push_back(std::move(*p));
    }
    std::sort(out.begin(), out.end(), [](const Preset& a, const Preset& b) { return a.name < b.name; });
    return out;
}

// The hit as the engine builds it (base, sweep, length, slot) from its first block.
HitReport hitOf(const Params& params, const Patch& patch) {
    Engine engine;
    engine.prepare(kSr, 256, 4);
    engine.setPatch(patch);
    engine.triggerSlot(params.choice(ParamId::activeSlot), 1.0f);
    std::vector<float> l(256), r(256);
    engine.process(Engine::previewParameters(params), Transport{}, l.data(), r.data(), 256);
    return engine.telemetry().hit;
}

double slotLevel(const Params& p, const Patch& patch) {
    const int slot = p.choice(ParamId::activeSlot);
    const auto& a = patch.pattern.slots[static_cast<std::size_t>(slot)];
    const auto& b = patch.pattern.slots[static_cast<std::size_t>((slot + 1) % kKitSlots)];
    const double morph = static_cast<double>(p[ParamId::slotMorph]);
    return static_cast<double>(a.levelScale) + (static_cast<double>(b.levelScale) - a.levelScale) * morph;
}

// The last time a signal's RMS over 1 ms windows stands within -60 dB of its loudest window.
double measuredEnd(const std::vector<float>& l, const std::vector<float>& r) {
    const std::size_t hop = static_cast<std::size_t>(kSr * 0.001);
    std::vector<double> rms;
    for (std::size_t i = 0; i + hop <= l.size(); i += hop) {
        double e = 0.0;
        for (std::size_t j = i; j < i + hop; ++j)
            e += 0.5 * (static_cast<double>(l[j]) * l[j] + static_cast<double>(r[j]) * r[j]);
        rms.push_back(std::sqrt(e / static_cast<double>(hop)));
    }
    const double peak = *std::max_element(rms.begin(), rms.end());
    std::size_t last = 0;
    for (std::size_t i = 0; i < rms.size(); ++i)
        if (rms[i] >= peak * kick::kMinus60)
            last = i;
    return static_cast<double>(last + 1) * 0.001;
}

} // namespace

// The render's time budget: 150 ms for an interactive picture on a developer's machine. CI's shared runners (two
// cores, other jobs) hold a 4x looser bound, which still catches a real regression without flaking; the
// RealtimeSanitizer suite leaves this test out ([timing]), since its instrumentation makes the clock meaningless.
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
static double renderBudgetMs() { return onCi() ? 600.0 : 150.0; }

TEST_CASE("The hit picture's layers add up to the sum, except where the ceiling holds it", "[engine][hit]") {
    // The impact never reaches the shaper and the chain after it is linear but the ceiling, so the core alone and
    // the impact alone add to the sum to rounding wherever the sum stays under the ceiling's knee.
    double worstClean = -200.0, worstHeld = -200.0;
    std::string heldName;
    for (const auto& preset : factoryPresets()) {
        const auto renders = renderHitLayers(preset.params, preset.patch(), nullptr, kSr);
        const auto c =
            kick::ceiling(static_cast<double>(preset.params[ParamId::ceilingDb]), preset.params.flag(ParamId::limitOn));
        float peak = 0.0f;
        for (const auto* layer : {&renders.left, &renders.right})
            for (const auto& v : *layer)
                for (float x : v)
                    peak = std::max(peak, std::abs(x));
        double error = 0.0, total = 0.0;
        for (const auto* s : {&renders.left, &renders.right})
            for (std::size_t i = 0; i < (*s)[HitPicture::sum].size(); ++i) {
                const double x = (*s)[HitPicture::sum][i];
                const double d = x - (*s)[HitPicture::core][i] - (*s)[HitPicture::impact][i];
                error += d * d;
                total += x * x;
            }
        const double residual = 10.0 * std::log10(std::max(1.0e-20, error / total));
        const bool held = static_cast<double>(peak) >= c.knee;
        // With the output 18 dB down the ceiling never holds: the layers add to the sum to rounding.
        Params quiet = preset.params;
        quiet[ParamId::outputDb] = quiet[ParamId::outputDb] - 18.0f;
        const auto under = renderHitLayers(quiet, preset.patch(), nullptr, kSr);
        double underError = 0.0, underTotal = 0.0;
        for (const auto* q : {&under.left, &under.right})
            for (std::size_t i = 0; i < (*q)[HitPicture::sum].size(); ++i) {
                const double x = (*q)[HitPicture::sum][i];
                const double d = x - (*q)[HitPicture::core][i] - (*q)[HitPicture::impact][i];
                underError += d * d;
                underTotal += x * x;
            }
        const double underResidual = 10.0 * std::log10(std::max(1.0e-20, underError / underTotal));
        worstClean = std::max(worstClean, underResidual);
        {
            INFO(preset.name << " 18 dB down");
            CHECK(underResidual < -100.0);
        }
        std::printf("layers %-36s residual %7.1f dB (%6.1f dB with the output 18 dB down)  peak %.3f  knee %.3f%s\n",
                    preset.name.c_str(), residual, underResidual, static_cast<double>(peak), c.knee,
                    held ? "  (ceiling holding)" : "");
        if (held && residual > worstHeld) {
            worstHeld = residual;
            heldName = preset.name;
        }
    }
    std::printf("layers ALL: 18 dB down worst %.1f dB; as set (the ceiling holding) worst %.1f dB (%s)\n", worstClean,
                worstHeld, heldName.c_str());
}

TEST_CASE("The drawn sweep is what the core plays, preset by preset", "[engine][hit]") {
    // The stage's sweep line is kick::glidedPitchHz. Against it, each factory preset's sub alone (Body, Click band,
    // Drive, the rotator, the disperser and the ceiling out of the way: a pure sine under the envelope), its zero
    // crossings against the drawn frequency's phase summed per sample: whole periods spanning 2 ms or more, from 2 ms
    // after the hit to 90% of it, within 40 dB of the envelope's peak. Twin-T is left out: its sub carries its
    // resonator, which is no sine.
    constexpr double kTolerance = 2.0; // cents
    double worst = 0.0, sum = 0.0;
    int n = 0;
    for (auto preset : factoryPresets()) {
        auto& p = preset.params;
        if (static_cast<CoreTopology>(p.choice(ParamId::coreTopology)) == CoreTopology::twinT)
            continue;
        p[ParamId::bodyLevel] = 0.0f;
        p[ParamId::drive] = 0.0f;
        p[ParamId::phaseRotate] = 0.0f;
        p[ParamId::disperseAmt] = 0.0f;
        p[ParamId::limitOn] = 0.0f;
        p[ParamId::outputDb] = -12.0f;
        const Patch patch = preset.patch();
        const auto renders = renderHitLayers(p, patch, nullptr, kSr);
        const auto& x = renders.left[HitPicture::core];
        const auto hit = hitOf(p, patch);
        const hba::dsp::PreparedEnvelope pitch{patch.pitchCurve}, amp{patch.ampCurve};
        const int last = std::clamp(patch.pitchCurve.count, 1, hba::dsp::kMaxEnvNodes) - 1;
        const double endY = static_cast<double>(patch.pitchCurve.nodes[static_cast<std::size_t>(last)].y);
        const double length = static_cast<double>(hit.lengthMs) * 0.001;
        const auto core = static_cast<CoreTopology>(p.choice(ParamId::coreTopology));
        const double startPhase = static_cast<double>(p[ParamId::startPhase]) * kick::kPi / 180.0;
        const double level = slotLevel(p, patch), tension = static_cast<double>(p[ParamId::tension]);
        const auto envelope = [&](double t) {
            return kick::envelope(amp, t, length, startPhase, static_cast<double>(p[ParamId::envAttack]),
                                  static_cast<double>(p[ParamId::envPunch]), static_cast<double>(p[ParamId::envTail]));
        };
        double envPeak = 0.0;
        for (int i = 0; i < 1000; ++i)
            envPeak = std::max(envPeak, envelope(length * i / 1000.0));
        // The drawn frequency's cycles by the end of each sample, as the engine sums them.
        std::vector<double> cycles{startPhase / kick::kTwoPi};
        for (int i = 0; static_cast<double>(i) / kSr < length; ++i) {
            const double t = static_cast<double>(i) / kSr;
            const double u0 = t / length, u1 = std::min(1.0, (t + 1.0 / kSr) / length);
            const double glide =
                kick::glidedPitchHz(pitch, u0, hit.baseHz, endY, hit.sweepOctaves, core, tension, envelope(t) * level) /
                kick::pitchHz(pitch, u0, hit.baseHz, endY, hit.sweepOctaves);
            cycles.push_back(cycles.back() +
                             kick::pitchCycles(pitch, u0, u1, hit.baseHz, endY, hit.sweepOctaves) * length * glide);
        }
        // Where the drawn phase crosses whole half-cycles, and where the sub does.
        std::vector<double> expected, measured;
        for (std::size_t i = 1; i < cycles.size(); ++i)
            for (double k = std::ceil(cycles[i - 1] * 2.0); k <= cycles[i] * 2.0 && k > cycles[i - 1] * 2.0; k += 1.0)
                expected.push_back(static_cast<double>(i - 1) +
                                   (k * 0.5 - cycles[i - 1]) / (cycles[i] - cycles[i - 1]));
        for (std::size_t i = 1; i < x.size(); ++i)
            if ((x[i - 1] < 0.0f) != (x[i] < 0.0f))
                measured.push_back(static_cast<double>(i - 1) + x[i - 1] / (x[i - 1] - x[i]));
        // The engine's crossings sit a constant delay later (its oversampler's fraction of a sample): pair them by
        // the drawn crossing nearest each measured one after 2 ms.
        double presetWorst = 0.0, presetSum = 0.0;
        int presetN = 0;
        std::size_t e = 0;
        std::vector<std::pair<double, double>> pairs;
        for (const double m : measured) {
            while (e + 1 < expected.size() && std::abs(expected[e + 1] - m) < std::abs(expected[e] - m))
                ++e;
            if (e < expected.size() && std::abs(expected[e] - m) < 0.25 * kSr / hit.baseHz)
                pairs.push_back({expected[e], m});
        }
        for (std::size_t k = 0; k + 2 < pairs.size(); ++k) {
            std::size_t j = k + 2;
            while (j + 2 < pairs.size() && pairs[j].second - pairs[k].second < 0.002 * kSr)
                j += 2;
            const double t0 = pairs[k].second / kSr, t1 = pairs[j].second / kSr;
            if (t0 < 0.002 || t1 > 0.9 * length || envelope(0.5 * (t0 + t1)) < envPeak * 0.01)
                continue;
            const double cents =
                std::abs(1200.0 * std::log2((pairs[j].first - pairs[k].first) / (pairs[j].second - pairs[k].second)));
            presetWorst = std::max(presetWorst, cents);
            presetSum += cents;
            ++presetN;
        }
        INFO(preset.name << ": " << presetN << " periods, worst " << presetWorst << " cents");
        CHECK(presetN >= 5); // a 50 Hz kick of 140 ms is seven periods
        CHECK(presetWorst < kTolerance);
        std::printf("sweep  %-36s %4d periods  worst %.3f  mean %.4f cents\n", preset.name.c_str(), presetN,
                    presetWorst, presetN > 0 ? presetSum / presetN : 0.0);
        worst = std::max(worst, presetWorst);
        sum += presetSum;
        n += presetN;
    }
    std::printf("sweep  ALL worst %.3f cents, mean %.4f (tolerance %.1f)\n", worst, sum / n, kTolerance);
}

TEST_CASE("Where the grid resolves the sweep, its strongest partial is the drawn one", "[engine][hit]") {
    // The stage draws the fundamental as kick::glidedPitchHz (the sweep and its Berger glide for the level). Against
    // it: the strongest partial the hit grid measures in the core alone (Drive at 0, so it is the fundamental and not
    // a shaper's harmonic), per column where the core is within 30 dB of its loudest. A grid column's frame spans
    // 1.5 x the time since the hit (to 170 ms below 300 Hz): where the sweep moves less than 50 cents across a
    // column's frame, the grid resolves it, and reads it averaged over the frame, weighted by its power; so the drawn
    // frequency is seen the same way, averaged over that frame (Hann, at the band's rate) and weighted by the
    // envelope's power. Faster than that (the first 20..40 ms of a hit) the grid smears the sweep over several rows
    // and the strongest of them is no reading of the pitch: the zero-crossing test in TruthTests.cpp ("The pitch the
    // engine plays is the sweep with its Berger glide") holds the drawn sweep there, to 3.6 degrees of phase.
    constexpr double kWorstCents = 60.0, kMeanCents = 12.0;
    double worst = 0.0, sum = 0.0;
    int n = 0;
    for (auto preset : factoryPresets()) {
        preset.params[ParamId::drive] = 0.0f;
        const Patch patch = preset.patch();
        const auto picture = renderHit(preset.params, patch, nullptr, kSr, 0);
        const auto hit = hitOf(preset.params, patch);
        const hba::dsp::PreparedEnvelope pitch{patch.pitchCurve}, amp{patch.ampCurve};
        const int last = std::clamp(patch.pitchCurve.count, 1, hba::dsp::kMaxEnvNodes) - 1;
        const double endY = static_cast<double>(patch.pitchCurve.nodes[static_cast<std::size_t>(last)].y);
        const double length = static_cast<double>(hit.lengthMs) * 0.001;
        const auto core = static_cast<CoreTopology>(preset.params.choice(ParamId::coreTopology));
        const double startPhase = static_cast<double>(preset.params[ParamId::startPhase]) * kick::kPi / 180.0;
        const double level = slotLevel(preset.params, patch);
        const auto& p = preset.params;
        const auto envelope = [&](double t) {
            return kick::envelope(amp, t, length, startPhase, static_cast<double>(p[ParamId::envAttack]),
                                  static_cast<double>(p[ParamId::envPunch]), static_cast<double>(p[ParamId::envTail]));
        };
        const auto drawn = [&](double t) {
            return kick::glidedPitchHz(pitch, std::min(1.0, t / length), hit.baseHz, endY, hit.sweepOctaves, core,
                                       static_cast<double>(p[ParamId::tension]), envelope(t) * level);
        };
        // The drawn frequency as a grid column at `t` sees it (hba/dsp/hit_grid.h's bands and frames), and how far it
        // moves (cents) across that frame.
        double spread = 0.0;
        const auto seen = [&](double t) {
            const double f = drawn(t);
            const double rate =
                f < 300.0 ? kSr / static_cast<double>(std::lround(kSr / 6000.0)) : (f < 3000.0 ? kSr / 2.0 : kSr);
            const double maxWindow = f < 300.0 ? 0.1707 : (f < 3000.0 ? 0.0427 : 0.0107);
            int frame =
                std::clamp(static_cast<int>(std::lround(1.5 * t * rate)), 32, static_cast<int>(maxWindow * rate));
            frame &= ~1;
            const long start = std::lround(t * rate) - frame / 2;
            // Where the frame's power lies in frequency, row by row: the strongest row, and the power-weighted
            // frequency over it and its neighbours, as hba::dsp::hit::measure reports a column's strongest partial.
            std::array<double, HitPicture::kRows> power{}, weighted{};
            double lo = 1.0e9, hi = 0.0;
            for (int k = 0; k < frame; ++k) {
                const double time = static_cast<double>(start + k) / rate;
                if (time < 0.0 || time >= length)
                    continue;
                const double w = std::pow(std::sin(kick::kPi * (k + 0.5) / frame), 2.0) * envelope(time);
                const double hz = drawn(time);
                const int row = static_cast<int>(std::floor(std::log(hz / hba::dsp::hit::kLowHz) /
                                                            std::log(hba::dsp::hit::kHighHz / hba::dsp::hit::kLowHz) *
                                                            HitPicture::kRows));
                if (row < 0 || row >= HitPicture::kRows)
                    continue;
                power[static_cast<std::size_t>(row)] += w * w;
                weighted[static_cast<std::size_t>(row)] += w * w * hz;
                lo = std::min(lo, hz);
                hi = std::max(hi, hz);
            }
            spread = hi > 0.0 ? 1200.0 * std::log2(hi / lo) : 0.0;
            // A frame that reaches past the hit's end reads its cut-off as well: not a reading of the pitch.
            if (static_cast<double>(start + frame) / rate > length)
                spread = 1.0e9;
            const auto best = static_cast<int>(std::max_element(power.begin(), power.end()) - power.begin());
            double num = 0.0, den = 0.0;
            for (int r = std::max(0, best - 1); r <= std::min(HitPicture::kRows - 1, best + 1); ++r) {
                num += weighted[static_cast<std::size_t>(r)];
                den += power[static_cast<std::size_t>(r)];
            }
            return den > 0.0 ? num / den : f;
        };
        std::array<double, HitPicture::kColumns> column{};
        for (int c = 0; c < HitPicture::kColumns; ++c)
            for (int r = 0; r < HitPicture::kRows; ++r)
                column[static_cast<std::size_t>(c)] += std::pow(10.0, picture->at(HitPicture::core, c, r) / 10.0);
        const double loudest = *std::max_element(column.begin(), column.end());
        double presetWorst = 0.0, presetSum = 0.0;
        int presetN = 0;
        for (int c = 0; c < HitPicture::kColumns; ++c) {
            const double t = picture->columnSeconds(c);
            const double measured = picture->coreHz[static_cast<std::size_t>(c)];
            if (t < 0.004 || t > length * 0.9 || measured <= 0.0 ||
                column[static_cast<std::size_t>(c)] < loudest * 1.0e-3)
                continue;
            const double expected = seen(t);
            if (spread > 150.0)
                continue;
            const double cents = std::abs(1200.0 * std::log2(measured / expected));
            presetWorst = std::max(presetWorst, cents);
            presetSum += cents;
            ++presetN;
        }
        INFO(preset.name << ": " << presetN << " columns, worst " << presetWorst << " cents");
        CHECK(presetWorst < kWorstCents);
        if (presetN > 0)
            std::printf("grid   %-36s %3d columns  worst %5.1f  mean %5.2f cents\n", preset.name.c_str(), presetN,
                        presetWorst, presetN > 0 ? presetSum / presetN : 0.0);
        worst = std::max(worst, presetWorst);
        sum += presetSum;
        n += presetN;
    }
    std::printf(
        "grid   ALL %d columns where the grid resolves the sweep: worst %.1f cents, mean %.2f (tolerances %.0f, "
        "%.0f)\n",
        n, worst, n > 0 ? sum / n : 0.0, kWorstCents, kMeanCents);
    CHECK(n >= 50);
    CHECK(sum / n < kMeanCents);
}

TEST_CASE("Each layer of the hit falls 60 dB when the formulas say", "[engine][hit]") {
    // Each line the stage draws ends where its part falls 60 dB, measured as RMS over 1 ms windows against the
    // formula's power over the same windows: the fundamental (the sub alone) against the envelope that shapes it
    // (kick::envelope), the impact against its parts' levels added
    // (kick::impactRms). No click sample. Also printed, as set: the whole core (its body's partials and cavity, and
    // an asymmetric shaper's DC blocker settling after the hit, ring on past the envelope).
    constexpr double kCoreToleranceSec = 0.0035, kImpactTolerance = 0.12; // 1 ms windows
    const auto windowEnd = [](const std::function<double(double)>& rms, double span) {
        std::vector<double> w;
        for (double t = 0.0; t < span; t += 0.001) {
            double e = 0.0;
            for (int k = 0; k < 20; ++k) {
                const double v = rms(t + 0.001 * (k + 0.5) / 20.0);
                e += v * v / 20.0;
            }
            w.push_back(std::sqrt(e));
        }
        const double peak = *std::max_element(w.begin(), w.end());
        std::size_t last = 0;
        for (std::size_t i = 0; i < w.size(); ++i)
            if (w[i] >= peak * kick::kMinus60)
                last = i;
        return static_cast<double>(last + 1) * 0.001;
    };
    double worstCore = 0.0, worstImpact = 0.0;
    for (const auto& preset : factoryPresets()) {
        const Patch patch = preset.patch();
        // The formulas' parts alone: the sub (Body, the cavity and Drive at 0) under the envelope, and the impact,
        // with the disperser (whose mix dips the level by a few dB near its tune) out of the way.
        Params flat = preset.params;
        flat[ParamId::drive] = 0.0f;
        flat[ParamId::bodyLevel] = 0.0f;
        flat[ParamId::cavityQ] = 0.0f;
        flat[ParamId::disperseAmt] = 0.0f;
        const auto renders = renderHitLayers(flat, patch, nullptr, kSr);
        const auto asSet = renderHitLayers(preset.params, patch, nullptr, kSr);
        const auto hit = hitOf(preset.params, patch);
        const auto& p = preset.params;
        const double length = static_cast<double>(hit.lengthMs) * 0.001;
        const hba::dsp::PreparedEnvelope amp{patch.ampCurve};
        const double startPhase = static_cast<double>(p[ParamId::startPhase]) * kick::kPi / 180.0;
        const auto envelope = [&](double t) {
            return t >= length ? 0.0
                               : kick::envelope(amp, t, length, startPhase, static_cast<double>(p[ParamId::envAttack]),
                                                static_cast<double>(p[ParamId::envPunch]),
                                                static_cast<double>(p[ParamId::envTail]));
        };
        const double coreFormula = windowEnd(envelope, length + 0.01);
        const double coreMeasured = measuredEnd(renders.left[HitPicture::core], renders.right[HitPicture::core]);
        const double coreAsSet = measuredEnd(asSet.left[HitPicture::core], asSet.right[HitPicture::core]);
        const auto spec = kick::impactSpec(
            static_cast<BeaterType>(p.choice(ParamId::beaterType)), static_cast<double>(p[ParamId::beaterHard]),
            static_cast<double>(p[ParamId::beaterTone]), static_cast<double>(p[ParamId::fmDepth]),
            static_cast<double>(p[ParamId::fmDecayMs]), static_cast<NoiseMode>(p.choice(ParamId::noiseMode)),
            static_cast<double>(p[ParamId::noiseLevel]), static_cast<double>(p[ParamId::noiseHz]),
            static_cast<double>(p[ParamId::noiseQ]), static_cast<double>(p[ParamId::noiseDecayMs]), length, kSr);
        const double impactFormula = windowEnd([&](double t) { return kick::impactRms(spec, t); }, length + 0.01);
        const double impactMeasured = measuredEnd(renders.left[HitPicture::impact], renders.right[HitPicture::impact]);
        std::printf("ends   %-36s sub %6.1f / %6.1f ms (whole core as set %6.1f)   impact %6.1f / %6.1f ms (measured "
                    "/ formula)\n",
                    preset.name.c_str(), coreMeasured * 1000.0, coreFormula * 1000.0, coreAsSet * 1000.0,
                    impactMeasured * 1000.0, impactFormula * 1000.0);
        INFO(preset.name);
        // Twin-T's sub carries its resonator (0.3 of it), whose level against the envelope changes as it rings: its
        // end is printed, not held.
        const bool twinT = static_cast<CoreTopology>(p.choice(ParamId::coreTopology)) == CoreTopology::twinT;
        if (!twinT) {
            CHECK(std::abs(coreMeasured - coreFormula) <= kCoreToleranceSec);
            worstCore = std::max(worstCore, std::abs(coreMeasured - coreFormula));
        }
        CHECK(std::abs(impactMeasured / impactFormula - 1.0) < kImpactTolerance);
        worstImpact = std::max(worstImpact, std::abs(impactMeasured / impactFormula - 1.0));
    }
    std::printf("ends   ALL sub (but Twin-T) worst %.1f ms (tolerance %.0f), impact worst %.1f%% (tolerance %.0f%%)\n",
                worstCore * 1000.0, kCoreToleranceSec * 1000.0, worstImpact * 100.0, kImpactTolerance * 100.0);
}

TEST_CASE("A hit picture is keyed by what it was rendered from, its sum normalised", "[engine][hit]") {
    for (const auto& preset : factoryPresets()) {
        INFO(preset.name);
        const Patch patch = preset.patch();
        const auto key = hitKey(preset.params, patch, kSr, 0);
        const auto picture = renderHit(preset.params, patch, nullptr, kSr, key);
        CHECK(picture->key == key);
        CHECK(picture->seconds >= 0.1f);
        CHECK(picture->seconds <= 2.0f);
        const auto& sum = picture->db[HitPicture::sum];
        CHECK(*std::max_element(sum.begin(), sum.end()) == 0.0f);
    }
    Params changed = Params::defaults();
    changed[ParamId::tuneHz] = 60.0f;
    CHECK(hitKey(changed, Patch{}, kSr, 0) != hitKey(Params::defaults(), Patch{}, kSr, 0));
    CHECK(hitKey(Params::defaults(), Patch{}, kSr, 1) != hitKey(Params::defaults(), Patch{}, kSr, 0));
    Patch scaled;
    scaled.routes[0].via = ModSource::macro2;
    CHECK(hitKey(Params::defaults(), scaled, kSr, 0) != hitKey(Params::defaults(), Patch{}, kSr, 0));
}

TEST_CASE("A hit picture renders within its interactive budget", "[engine][hit][timing]") {
    double worst = 0.0;
    std::string worstName;
    for (const auto& preset : factoryPresets()) {
        const Patch patch = preset.patch();
        const auto key = hitKey(preset.params, patch, kSr, 0);
        const auto t0 = std::chrono::steady_clock::now();
        const auto picture = renderHit(preset.params, patch, nullptr, kSr, key);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        if (ms > worst) {
            worst = ms;
            worstName = preset.name;
        }
        CHECK(picture != nullptr);
    }
    std::printf("time   worst %.1f ms (%s) for a hit at 48 kHz, budget %.0f ms\n", worst, worstName.c_str(),
                renderBudgetMs());
    CHECK(worst < renderBudgetMs());
}
