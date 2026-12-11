// SPDX-License-Identifier: AGPL-3.0-or-later
// Truth tests for the deck's pictures. Each picture draws a law in core (tf/*_law.h); here the engine's own
// classes are measured (hba/dsp/probe.h) against what the picture draws, over the settings and the
// frequencies it shows, at 48 kHz x 2 and x 4 and at 96 kHz x 2: the Filter and Sculpt pages from one impulse
// response a setting, the rest from a sine a point. The pictures are small-signal responses, so the filters
// are driven quietly enough that every saturator in them sits at its unit slope. Each case prints its worst
// error.
#include "helpers.h"

#include "fold.h"
#include "harmonic.h"
#include "vocal_tract.h"
#include "voice_core.h"

#include "tf/filter_law.h"
#include "tf/fold_law.h"
#include "tf/sculpt_law.h"
#include "tf/sub_law.h"
#include "tf/vocal_tract_law.h"

#include <hba/dsp/probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <string>
#include <vector>

using namespace tf;
using namespace tf::test;
namespace probe = hba::dsp::probe;

namespace {

struct Rate {
    double host;
    int factor;
    double os() const { return host * static_cast<double>(factor); }
};
constexpr std::array<Rate, 3> kRates{{{48000.0, 2}, {48000.0, 4}, {96000.0, 2}}};

// F1, the note the pictures assume before any note has played.
constexpr double kF1 = 43.653528929125486;

// The response of `process` at `hz` in dB, settled for `settle` seconds, over 16 whole cycles.
template <class Process> double measuredDb(Process&& process, double hz, double fs, double settle) {
    return probe::toDb(std::abs(probe::responseAt(process, hz, fs, settle, 16)));
}

// What a stage plays of one sample at 1, until it has died away. A linear stage's response at any frequency is
// this record's spectrum there, so one run measures every point a setting is checked at, where a sine apiece
// settles and measures once for each.
struct Impulse {
    std::vector<double> samples;
    double fs = 0.0;
    // False when the stage was still ringing at the limit: the record is cut short and its spectrum is not the
    // stage's response.
    bool diedAway = false;

    double seconds() const { return static_cast<double>(samples.size()) / fs; }
    double dbAt(double hz) const {
        return probe::toDb(std::abs(probe::spectrumAt(samples.data(), samples.size(), hz, fs)));
    }
};

// Died away is 50 ms in a row under 1e-14 of the peak: a comb at 20 Hz is silent that long between two echoes.
template <class Process> Impulse impulseResponse(Process&& process, double fs, double limitSeconds) {
    Impulse out;
    out.fs = fs;
    const auto quietFor = static_cast<std::size_t>(0.05 * fs);
    const auto most = static_cast<std::size_t>(limitSeconds * fs);
    double peak = 0.0;
    std::size_t quiet = 0;
    while (out.samples.size() < most && quiet < quietFor) {
        const double y = process(out.samples.empty() ? 1.0 : 0.0);
        peak = std::max(peak, std::abs(y));
        quiet = std::abs(y) > 1.0e-14 * peak ? 0 : quiet + 1;
        out.samples.push_back(y);
    }
    out.diedAway = quiet >= quietFor;
    return out;
}

// The harmonics of f0 a deck picture spans (`lo` to `hi`), log-spaced, `n` of them.
std::vector<double> harmonicsAcross(double lo, double hi, int n) {
    std::vector<double> out;
    for (int i = 0; i < n; ++i)
        out.push_back(lo * std::pow(hi / lo, static_cast<double>(i) / static_cast<double>(n - 1)));
    return out;
}

// The worst error a sweep found, and where.
struct Worst {
    double db = 0.0;
    std::string where;
    void take(double err, const std::string& at) {
        if (std::abs(err) > std::abs(db)) {
            db = err;
            where = at;
        }
    }
};

} // namespace

// Every type at a low, middle and high cutoff (Reach 4, 32 and 200 at F1, and Reach 256 at A3, which the
// 0.45 fo clamp holds at 48 kHz x 2), resonance at 0, the middle and just under self-oscillation (1 for the
// SVF types), Drive at 0 and +12 dB, from 2 to 256 harmonics and around the cutoff, up to the host's Nyquist.
TEST_CASE("the Filter page draws what each type plays", "[truth][filter]") {
    Worst worst;
    int checked = 0;
    constexpr double kImpulseLimit = 30.0;
    double longest = 0.0;
    for (const Rate rate : kRates) {
        const double fo = rate.os();
        const auto filterRate = hba::dsp::FilterRate::make(fo);
        for (int t = 0; t < static_cast<int>(choices::filterType.size()); ++t) {
            const auto type = static_cast<FilterType>(t);
            const double edge = filterSelfOscillationRes(type);
            std::vector<double> resonances{0.0, 0.5, edge < 1.0 ? edge - 0.05 : 0.95};
            if (type == FilterType::clean)
                resonances = {0.5};
            for (const auto& [baseHz, f0] : std::array<std::pair<double, double>, 4>{
                     {{180.0, kF1}, {1400.0, kF1}, {8800.0, kF1}, {18000.0, 220.0}}}) {
                const double cutoff = filterCutoffHz(baseHz, 0.4, f0, fo);
                const double g = hba::dsp::SvfCoefs::prewarp(cutoff, fo);
                for (const double res : resonances) {
                    for (const double driveSetting : {0.0, 0.5}) {
                        if (driveSetting > 0.0 && res != resonances[resonances.size() / 2])
                            continue;
                        const double drive = filterDriveGain(driveSetting);
                        const auto fc = dsp::filterControls(cutoff, g, res, drive, type, type, filterRate);
                        DualFilterLaw law;
                        law.set(FilterRouting::serial, type, cutoff, res, drive, Filter2Type::off, cutoff, 0.0, 0.0, fo,
                                rate.host);
                        // Quiet enough that every saturator sits at its unit slope, even on a +30 dB peak.
                        constexpr double kLevel = 1.0e-5;
                        // Post-P1 seeds its loop with -84 dBFS of noise: a twin playing silence takes it out.
                        dsp::VoiceFilter played, silent;
                        if (isSharedFilter(type))
                            played.prepare(fo);
                        const auto impulse = impulseResponse(
                            [&](double x) {
                                const double y = played.process(type, type, 1.0, fc, kLevel * x);
                                const double n =
                                    type == FilterType::postPole1 ? silent.process(type, type, 1.0, fc, 0.0) : 0.0;
                                return (y - n) / kLevel;
                            },
                            fo, kImpulseLimit);
                        {
                            INFO(choices::filterType[static_cast<std::size_t>(t)]
                                 << " fs " << rate.host << " x" << rate.factor << " cutoff " << cutoff << " Hz res "
                                 << res << " still rings after " << kImpulseLimit
                                 << " s: raise kImpulseLimit, or measure this setting with sines");
                            REQUIRE(impulse.diedAway);
                        }
                        longest = std::max(longest, impulse.seconds());
                        std::vector<double> points;
                        for (const double h : harmonicsAcross(2.0, 256.0, 11))
                            points.push_back(h * kF1);
                        for (const double r : {0.5, 0.9, 1.0, 1.1, 2.0})
                            points.push_back(r * cutoff);
                        for (const double hz : points) {
                            if (hz >= 0.49 * rate.host)
                                continue;
                            const double drawn = law.responseADb(hz);
                            if (drawn < -100.0)
                                continue; // a notch's null, or a far stopband the picture floors
                            const double measured = impulse.dbAt(hz);
                            char at[160];
                            std::snprintf(at, sizeof at,
                                          "%s fs %.0f x%d cutoff %.1f Hz res %.2f drive %.0f dB at %.1f Hz",
                                          std::string(choices::filterType[static_cast<std::size_t>(t)]).c_str(),
                                          rate.host, rate.factor, cutoff, res, 20.0 * std::log10(drive), hz);
                            CAPTURE(at, measured, drawn);
                            CHECK(measured == Catch::Approx(drawn).margin(0.05));
                            worst.take(measured - drawn, at);
                            ++checked;
                        }
                    }
                }
            }
        }
    }
    std::printf("[truth] Filter RESPONSE: worst %+.4f dB over %d points (%s); longest impulse %.2f s\n", worst.db,
                checked, worst.where.c_str(), longest);
}

// In the Pre position a Clean low-pass at 4 x Reach runs after the fold; the page draws it as a ghost.
TEST_CASE("the Filter page's Pre ghost is the Clean low-pass that bounds the fold", "[truth][filter]") {
    Worst worst;
    for (const Rate rate : kRates) {
        const double fo = rate.os();
        for (const double baseHz : {180.0, 1400.0, 5600.0}) {
            const double cutoff = topCutoffHz(baseHz, 0.4, kF1, fo);
            const auto c = dsp::reachCoefs(hba::dsp::SvfCoefs::prewarp(cutoff, fo));
            for (const double h : harmonicsAcross(2.0, 256.0, 12)) {
                const double hz = h * kF1;
                if (hz >= 0.49 * rate.host)
                    continue;
                const double drawn = filterResponseDb(FilterType::clean, hz, cutoff, 0.0, 1.0, fo, rate.host);
                if (drawn < -100.0)
                    continue;
                dsp::ReachFilter top;
                const double measured = measuredDb([&](double x) { return top.process(c, x); }, hz, fo, 0.2);
                CAPTURE(rate.host, rate.factor, baseHz, hz, measured, drawn);
                CHECK(measured == Catch::Approx(drawn).margin(0.05));
                worst.take(measured - drawn, "cutoff " + std::to_string(baseHz) + " at " + std::to_string(hz));
            }
        }
    }
    std::printf("[truth] Filter Pre ghost: worst %+.4f dB (%s)\n", worst.db, worst.where.c_str());
}

TEST_CASE("the response at the cutoff rises with resonance up to self-oscillation", "[truth][filter]") {
    const double fo = 192000.0, host = 48000.0, cutoff = filterCutoffHz(1400.0, 0.0, kF1, fo);
    for (int t = 0; t < static_cast<int>(choices::filterType.size()); ++t) {
        const auto type = static_cast<FilterType>(t);
        if (type == FilterType::clean || type == FilterType::allpass || type == FilterType::vowel ||
            type == FilterType::stagger5 || type == FilterType::combPos || type == FilterType::combNeg)
            continue;
        const double at = type == FilterType::notch ? 0.9 * cutoff : cutoff;
        const double edge = filterSelfOscillationRes(type);
        double last = -1.0e9;
        for (int i = 0; i <= 50; ++i) {
            const double res = edge * static_cast<double>(i) / 50.0 * (i == 50 ? 0.99 : 1.0);
            const double db = filterResponseDb(type, at, cutoff, res, 1.0, fo, host);
            CAPTURE(t, res, db, last);
            CHECK(db >= last - 1.0e-6);
            last = db;
        }
    }
    // The ladders reach self-oscillation at k = 4, the Sallen-Key at k = 2.
    CHECK(ladderFeedback(filterSelfOscillationRes(FilterType::ladder)) == Catch::Approx(4.0));
    CHECK(postPole1Feedback(filterSelfOscillationRes(FilterType::postPole1)) == Catch::Approx(4.0));
    CHECK(korg35Feedback(filterSelfOscillationRes(FilterType::ms20)) == Catch::Approx(2.0));
    CHECK(filterSelfOscillationRes(FilterType::postPole1) == Catch::Approx(0.8957).margin(1.0e-4));
}

TEST_CASE("the Dual-Filter routings (Serial, Parallel, Split) match DualFilterLaw", "[truth][filter]") {
    Worst worst;
    int checked = 0;
    const double fo = 192000.0, host = 48000.0;
    const auto rate = hba::dsp::FilterRate::make(fo);
    const double cutA = filterCutoffHz(780.0, 0.0, kF1, fo);
    const double cutB = filterCutoffHz(2280.0, 0.0, kF1, fo);
    const double gA = hba::dsp::SvfCoefs::prewarp(cutA, fo);
    for (const auto routing : {FilterRouting::serial, FilterRouting::parallel, FilterRouting::split}) {
        for (const auto f2 : {Filter2Type::lp24, Filter2Type::notch, Filter2Type::bp24, Filter2Type::combPos}) {
            const double resA = 0.45, resB = 0.50, mix = 0.55;
            const auto fc = dsp::filterControls(cutA, gA, resA, 1.0, FilterType::ladder, FilterType::ladder, rate);
            hba::dsp::FilterCoefs f2c{};
            f2c.set({filter2TypeToSharedModel(f2), cutB, resB, 0.5, true}, rate);
            const double splitG = hba::dsp::SvfCoefs::prewarp(splitCrossoverHz(mix), fo);
            const double splitCoef = splitG / (1.0 + splitG);
            DualFilterLaw law;
            law.set(routing, FilterType::ladder, cutA, resA, 1.0, f2, cutB, resB, mix, fo, host);
            constexpr double kLevel = 1.0e-5;
            for (const double h : harmonicsAcross(2.0, 200.0, 12)) {
                const double hz = h * kF1;
                if (hz >= 0.49 * host)
                    continue;
                const double drawn = law.compositeDb(hz);
                if (drawn < -100.0)
                    continue;
                dsp::VoiceFilter filtA;
                dsp::Filter2Channel filtB;
                filtB.prepare(fo);
                double splitState = 0.0;
                const double measured = measuredDb(
                    [&](double x) {
                        const double in = kLevel * x;
                        double y = 0.0;
                        if (routing == FilterRouting::serial) {
                            const double y1 = filtA.process(FilterType::ladder, FilterType::ladder, 1.0, fc, in);
                            const double y2 = filtB.process(f2, f2, 1.0, f2c, f2c, y1);
                            y = (1.0 - mix) * y1 + mix * y2;
                        } else if (routing == FilterRouting::parallel) {
                            const double y1 = filtA.process(FilterType::ladder, FilterType::ladder, 1.0, fc, in);
                            const double y2 = filtB.process(f2, f2, 1.0, f2c, f2c, in);
                            y = (1.0 - mix) * y1 + mix * y2;
                        } else {
                            const double v = (in - splitState) * splitCoef;
                            const double lp = v + splitState;
                            splitState = lp + v;
                            y = filtA.process(FilterType::ladder, FilterType::ladder, 1.0, fc, lp) +
                                filtB.process(f2, f2, 1.0, f2c, f2c, in - lp);
                        }
                        return y / kLevel;
                    },
                    hz, fo, 0.35);
                CAPTURE(static_cast<int>(routing), static_cast<int>(f2), hz, measured, drawn);
                CHECK(measured == Catch::Approx(drawn).margin(0.05));
                worst.take(measured - drawn, "dual at " + std::to_string(hz));
                ++checked;
            }
        }
    }
    std::printf("[truth] Dual-Filter COMPOSITE: worst %+.4f dB over %d points (%s)\n", worst.db, checked,
                worst.where.c_str());
}

namespace {

// Channel A of the bank set up the way the engine's control tick sets it (Engine::Impl::updateSculptTargets:
// dsp::sculptBand and dsp::combDelaySamples for channel A), snapped to its targets.
void setSculpt(dsp::SculptCoefs& c, SculptMode mode, double first, int count, double spread, double depth, double res,
               double width, double f0, double fo) {
    const double ratio = sculptStereoRatio(mode, width);
    const double k = mode == SculptMode::disperse ? disperseDamping(res, depth) : sculptDamping(res);
    const double db = sculptBellDb(depth);
    c.setSpecial(count, depth, res, dsp::combDelaySamples(first, f0, ratio, false, fo), 0);
    for (int i = 0; i < kSculptMaxBands; ++i) {
        const double harmonic = sculptBandHarmonic(mode, first, spread, depth, i);
        const auto band = dsp::sculptBand(i, harmonic, count, f0, ratio, false, fo);
        c.setTarget(i, band.g, k, sculptBellMix(band.on ? db : 0.0, k), 0);
    }
}

struct SculptCase {
    double first;
    int count;
    double spread;
    double width;
};

} // namespace

// Bell, Phaser and Comb at depth +-1 and +-0.5, resonance 0 and 1, three layouts of the bank (three bands an
// octave apart from the 3rd harmonic; six bands a fifth apart from the 12th, with Width at 1; four bands two
// octaves apart from the 40th, whose last lies past 0.45 fo, so Bell switches it off and the Phaser holds it
// there), over the harmonics the page shows (1 to 64), at every band's centre and half a
// bandwidth either side of it.
TEST_CASE("the Sculpt page draws what the bank plays", "[truth][sculpt]") {
    Worst worst;
    int checked = 0;
    constexpr std::array<SculptCase, 3> kCases{{{3.0, 3, 2.0, 0.64}, {12.0, 6, 1.5, 1.0}, {40.0, 4, 4.0, 0.3}}};
    constexpr double kImpulseLimit = 60.0;
    double longest = 0.0;
    for (const Rate rate : kRates) {
        const double fo = rate.os();
        for (int m = 0; m < static_cast<int>(choices::sculptMode.size()); ++m) {
            const auto mode = static_cast<SculptMode>(m);
            for (const double depth : {-1.0, -0.5, 0.5, 1.0}) {
                for (const double res : {0.0, 1.0}) {
                    for (const auto& sc : kCases) {
                        dsp::SculptCoefs coefs;
                        setSculpt(coefs, mode, sc.first, sc.count, sc.spread, depth, res, sc.width, kF1, fo);
                        const auto law = sculptLaw(mode, sc.first, sc.count, sc.spread, depth, res, sc.width, kF1, fo);
                        std::vector<double> points;
                        for (const double h : harmonicsAcross(1.0, 64.0, 9))
                            points.push_back(h * kF1);
                        for (int i = 0; i < sc.count; ++i) {
                            const double centre = law.hz[static_cast<std::size_t>(i)];
                            for (const double off : {-0.5, 0.0, 0.5})
                                points.push_back(centre * (1.0 + off * law.k));
                        }
                        // The comb and the phaser saturate in their loops: drive them quietly. At full resonance the
                        // phaser's loop rings longest, about 12 s before it has died away.
                        constexpr double kLevel = 1.0e-4;
                        dsp::SculptChannel channel;
                        channel.prepare(fo);
                        const auto impulse =
                            impulseResponse([&](double x) { return channel.process(coefs, kLevel * x, mode) / kLevel; },
                                            fo, kImpulseLimit);
                        {
                            INFO(choices::sculptMode[static_cast<std::size_t>(m)]
                                 << " fs " << rate.host << " x" << rate.factor << " first " << sc.first << " bands "
                                 << sc.count << " depth " << depth << " res " << res << " still rings after "
                                 << kImpulseLimit << " s: raise kImpulseLimit, or measure this setting with sines");
                            REQUIRE(impulse.diedAway);
                        }
                        longest = std::max(longest, impulse.seconds());
                        for (const double hz : points) {
                            if (hz >= 0.49 * rate.host)
                                continue;
                            const double measured = impulse.dbAt(hz);
                            const double drawn = law.responseDbAt(hz);
                            char at[160];
                            std::snprintf(at, sizeof at,
                                          "%s fs %.0f x%d first %.0f bands %d depth %+.1f res %.0f at %.1f Hz",
                                          std::string(choices::sculptMode[static_cast<std::size_t>(m)]).c_str(),
                                          rate.host, rate.factor, sc.first, sc.count, depth, res, hz);
                            CAPTURE(at, measured, drawn);
                            CHECK(measured == Catch::Approx(drawn).margin(0.05));
                            worst.take(measured - drawn, at);
                            ++checked;
                        }
                    }
                }
            }
        }
    }
    std::printf("[truth] Sculpt BANDS: worst %+.4f dB over %d points (%s); longest impulse %.2f s\n", worst.db, checked,
                worst.where.c_str(), longest);
}

TEST_CASE("the Comb picture is finite at every depth", "[truth][sculpt]") {
    for (const double depth : {-1.0, -0.73, -0.2, -1.0e-3, 0.0, 0.4, 1.0}) {
        for (const double res : {0.0, 0.5, 1.0}) {
            const auto law = sculptLaw(SculptMode::comb, 6.0, 3, 2.0, depth, res, 0.64, kF1, 192000.0);
            for (const double h : harmonicsAcross(1.0, 64.0, 200)) {
                const double db = law.responseDbAt(h * kF1);
                CAPTURE(depth, res, h, db);
                CHECK(std::isfinite(db));
            }
        }
    }
}

TEST_CASE("the Disperse group delay stays unwrapped and monotonic across depths", "[truth][sculpt]") {
    // Single-band analytic check: two cascaded 2nd-order allpass sections at resonance f0 give ~4 Q / (2 pi f0) * 2.
    const auto single = sculptLaw(SculptMode::disperse, 6.0, 1, 1.35, 1.0, 0.5, 0.0, kF1, 192000.0);
    const double expectedMs = 1000.0 * (4.0 / (hba::dsp::kPi * single.hz[0] * single.k));
    CHECK(single.groupDelayMsAt(single.hz[0]) == Catch::Approx(expectedMs).margin(0.15));

    // Low fundamental, max stages and max resonance push cumulative group delay past 50 ms without phase-wrap collapse.
    const auto heavy = sculptLaw(SculptMode::disperse, 2.0, 6, 1.4, -1.0, 1.0, 0.0, 16.35, 192000.0);
    double peakHeavy = 0.0;
    for (const double h : harmonicsAcross(1.0, 64.0, 160)) {
        const double ms = heavy.groupDelayMsAt(h * 16.35);
        CHECK(std::isfinite(ms));
        CHECK(ms >= 0.0);
        peakHeavy = std::max(peakHeavy, ms);
    }
    CHECK(peakHeavy > 50.0);

    // Near-zero depth (half-wet fade = 0.5) stays strictly positive, finite, and grows monotonically with |depth|.
    const auto light = sculptLaw(SculptMode::disperse, 6.0, 4, 1.35, 0.025, 0.5, 0.0, kF1, 192000.0);
    const auto mid = sculptLaw(SculptMode::disperse, 6.0, 4, 1.35, 0.05, 0.5, 0.0, kF1, 192000.0);
    const auto full = sculptLaw(SculptMode::disperse, 6.0, 4, 1.35, 1.0, 0.5, 0.0, kF1, 192000.0);
    double peakLight = 0.0, peakMid = 0.0, peakFull = 0.0;
    for (const double h : harmonicsAcross(1.0, 64.0, 120)) {
        const double l = light.groupDelayMsAt(h * kF1);
        const double m = mid.groupDelayMsAt(h * kF1);
        const double f = full.groupDelayMsAt(h * kF1);
        CHECK(std::isfinite(l));
        CHECK(l >= 0.0);
        peakLight = std::max(peakLight, l);
        peakMid = std::max(peakMid, m);
        peakFull = std::max(peakFull, f);
    }
    CHECK(peakLight < peakMid);
    CHECK(peakMid < peakFull);
}

// All three vocal-tract models (10-section physical Kelly-Lochbaum Tube, 4-stage cascaded all-pole Formant,
// and 6-pole polar Cavity) across rates, (X, Y) vowel field coordinates, Size, Focus, and Amount: measured
// sine response matches VocalTractLaw to within 0.05 dB, and Tube sub-bass stays locked flat at 0 dB.
TEST_CASE("the Tract page draws what Tube, Formant, and Cavity play", "[truth][tract]") {
    Worst worst;
    int checked = 0;
    const auto sweep = [&](const Rate rate, VocalTractMode mode, double x, double y, double sizeSt, double focus,
                           double amount) {
        const double fo = rate.os();
        const auto law = VocalTractLaw::make(mode, x, y, sizeSt, focus, amount, fo);
        dsp::VocalTractChannel channel;
        channel.prepare(fo);
        channel.update(mode, mode, x, y, sizeSt, focus, 0, true);
        std::vector<double> points;
        for (int i = 0; i < 12; ++i)
            points.push_back(40.0 * std::pow(250.0, static_cast<double>(i) / 11.0));
        for (const double hz : points) {
            if (hz >= 0.45 * rate.host)
                continue;
            channel.reset();
            const double measured =
                measuredDb([&](double in) { return channel.process(mode, mode, 1.0, amount, in); }, hz, fo, 0.25);
            const double drawn = law.responseDbAt(hz);
            if (drawn < -100.0)
                continue;
            char at[160];
            std::snprintf(at, sizeof at, "%s fs %.0f x%d xy (%.2f,%.2f) size %+.0f focus %.2f amt %.2f at %.1f Hz",
                          std::string(choices::tractMode[static_cast<std::size_t>(mode)]).c_str(), rate.host,
                          rate.factor, x, y, sizeSt, focus, amount, hz);
            CAPTURE(at, measured, drawn);
            CHECK(measured == Catch::Approx(drawn).margin(0.05));
            worst.take(measured - drawn, at);
            ++checked;
        }
    };
    for (const auto mode : {VocalTractMode::tube, VocalTractMode::formant, VocalTractMode::cavity}) {
        for (const auto& [x, y] :
             std::array<std::pair<double, double>, 5>{{{0.0, 0.0}, {0.0, 1.0}, {1.0, 0.0}, {1.0, 1.0}, {0.42, 0.65}}})
            sweep(kRates[1], mode, x, y, -2.0, 0.55, 1.0);
        for (const Rate rate : kRates)
            for (const double amount : {0.0, 0.5, 1.0})
                sweep(rate, mode, 0.35, 0.60, 0.0, 0.50, amount);
    }
    // Physical Kelly-Lochbaum tube DC lock: sub-bass stays flat (within +/-0.5 dB at 40 Hz, exact 0 dB at DC)
    // across the entire 2D X/Y vocal space.
    for (const double x : {0.0, 0.25, 0.5, 0.75, 1.0}) {
        for (const double y : {0.0, 0.5, 1.0}) {
            const auto law = VocalTractLaw::make(VocalTractMode::tube, x, y, 0.0, 0.6, 1.0, 192000.0);
            CAPTURE(x, y);
            CHECK(law.responseDbAt(0.0) == Catch::Approx(0.0).margin(1e-4));
            CHECK(std::abs(law.responseDbAt(40.0)) < 0.6);
        }
    }
    std::printf("[truth] Tract TUBE/FORMANT/CAVITY: worst %+.4f dB over %d points (%s)\n", worst.db, checked,
                worst.where.c_str());
}

// ON A SINE: one cycle of a unit sine at f0 through the engine's Folder (its ADAA2 shaper and DC blocker) at
// the fold's own rate, against the picture's cycle, in the waveform's own units (full scale 1): at 48 Hz (a
// whole number of samples a cycle, Warp 0.8), at E1 (41.2 Hz, not a whole number, Warp 1) and at 20 Hz, where
// the picture runs its blocker at 32768 samples a cycle rather than the fold's 38400 (Warp 0.3). The engine's
// output is read at each point's own phase, between the samples around it. Within 0.01: ADAA2 smooths each
// corner over a sample or two at about 768 kHz, which the static picture leaves out (0.0056 at most, at the
// Rectifier's corner at full Drive and Warp).
TEST_CASE("the Fold page's sine is what the fold plays", "[truth][fold]") {
    double worst = 0.0;
    int skipped = 0;
    std::string where;
    constexpr std::size_t kPoints = 160;
    for (const Rate rate : kRates) {
        const double foldRate = foldRateHz(rate.host, rate.factor);
        for (const auto& [f0, warp] :
             std::array<std::pair<double, double>, 3>{{{48.0, 0.8}, {41.2034, 1.0}, {20.0, 0.3}}}) {
            const double period = foldRate / f0;
            for (int t = 0; t < static_cast<int>(choices::foldType.size()); ++t) {
                const auto type = static_cast<FoldType>(t);
                for (const float drive : {0.2f, 0.6f, 1.0f}) {
                    for (const float asym : {0.0f, 0.5f}) {
                        const double gain = static_cast<double>(feel::driveGain(drive)),
                                     offset = 0.5 * static_cast<double>(asym);
                        dsp::Folder folder;
                        folder.prepare(foldRate);
                        const auto at = [&](long n) {
                            return std::sin(hba::dsp::kTwoPi * static_cast<double>(n) / period);
                        };
                        // A quarter of a second settles the DC blocker (16 ms); then one cycle and a little.
                        const auto settle = static_cast<long>(0.25 * foldRate);
                        for (long n = 0; n < settle; ++n)
                            (void)folder.process(at(n), gain, offset, warp, type, type, 1.0);
                        std::vector<double> played(static_cast<std::size_t>(std::ceil(period)) + 8);
                        for (std::size_t n = 0; n < played.size(); ++n)
                            played[n] =
                                folder.process(at(settle + static_cast<long>(n)), gain, offset, warp, type, type, 1.0);
                        const auto drawn = foldOnSine(type, gain, offset, warp, f0, foldRate, kPoints);
                        // Where the input is at phase k / kPoints, in samples after `settle`; the output trails it
                        // by one sample.
                        const double startPhase = std::fmod(static_cast<double>(settle) / period, 1.0);
                        // Wrap jumps from one edge to the other inside a sample, and ADAA2 spreads the jump over
                        // the samples beside it: a point within two samples of a jump (the output moving more
                        // than 0.25 across them, where a continuous type moves under 0.1) is not compared.
                        double err = 0.0;
                        int jumps = 0;
                        for (std::size_t k = 0; k < kPoints; ++k) {
                            const double phase = std::fmod(
                                static_cast<double>(k) / static_cast<double>(kPoints) - startPhase + 1.0, 1.0);
                            const double m = phase * period + 1.0;
                            const auto j = static_cast<std::size_t>(m);
                            const double frac = m - static_cast<double>(j);
                            const double before = j >= 2 ? played[j - 2] : played[j];
                            const double after = played[j + 3];
                            if (std::abs(after - before) > 0.25) {
                                ++jumps;
                                continue;
                            }
                            const double engine = played[j] + frac * (played[j + 1] - played[j]);
                            err = std::max(err, std::abs(engine - drawn[k]));
                        }
                        char text[140];
                        std::snprintf(text, sizeof text, "%s fs %.0f x%d f0 %.2f drive %.1f asym %.1f warp %.1f",
                                      std::string(choices::foldType[static_cast<std::size_t>(t)]).c_str(), rate.host,
                                      rate.factor, f0, static_cast<double>(drive), static_cast<double>(asym), warp);
                        CAPTURE(text, err, jumps);
                        CHECK(err <= 0.01);
                        CHECK(jumps <= (type == FoldType::wrap ? 16 : 0));
                        if (err > worst) {
                            worst = err;
                            where = text;
                        }
                        skipped += jumps;
                    }
                }
            }
        }
    }
    std::printf("[truth] Fold ON A SINE: worst %.5f (%s); %d points beside Wrap's jumps left out\n", worst,
                where.c_str(), skipped);
}

// FIT: the sub at the output (growl off) against the master, harmonic by harmonic: Warmth's 2nd and 3rd
// through the sub's LR4 low-pass at the split, the whole run ahead by Fit. Levels within 0.05 dB; phases
// within 1 degree, for the decimator's and the clipper trip's own phase at 40-200 Hz, which the picture
// leaves out (0.64 degrees at most).
TEST_CASE("the Sub page's FIT is the sub the output plays", "[truth][sub]") {
    double worstDb = 0.0, worstDeg = 0.0;
    for (const Rate rate : kRates) {
        for (const int note : {29, 36}) {
            for (const float warmth : {0.0f, 0.5f, 1.0f}) {
                for (const float fit : {0.0f, 120.0f}) {
                    Setup s;
                    s.params = staticPatch();
                    s.params[ParamId::phaseReset] = 1.0f;
                    s.params[ParamId::subFuse] = 1.0f;
                    s.params[ParamId::growlLevel] = 0.0f; // the output is the bypassed sub alone
                    s.params[ParamId::subLevel] = 0.5f;
                    s.params[ParamId::subWarmth] = warmth;
                    s.params[ParamId::fit] = fit;
                    s.sampleRate = rate.host;
                    s.oversampling = rate.factor;
                    const double fs = rate.host, f0 = noteHz(note);
                    const auto out = render(s, {NoteEvent{0, note, true}}, frames(1.0, fs));
                    // The master in output time: sin(w (n + 1/factor - latency)) (the Fit test in HarmonicTests).
                    const double w = hba::dsp::kTwoPi * f0 / fs;
                    const double master = w * (1.0 / rate.factor - out.latency);
                    const auto from = static_cast<std::size_t>(0.5 * fs);
                    const double cycles = std::floor(static_cast<double>(out.left.size() - from) * f0 / fs);
                    const auto count = static_cast<std::size_t>(std::floor(cycles * fs / f0));
                    std::array<std::complex<double>, 3> measured{};
                    for (int n = 1; n <= 3; ++n) {
                        std::complex<double> acc{};
                        for (std::size_t i = from; i < from + count; ++i)
                            acc += out.left[i] * std::polar(1.0, -n * w * static_cast<double>(i));
                        // sin(n w i + phi) correlates to e^{j phi} / 2j.
                        measured[static_cast<std::size_t>(n - 1)] = acc * std::complex<double>{0.0, 2.0} /
                                                                    static_cast<double>(count) *
                                                                    std::polar(1.0, -n * master);
                    }
                    const double split = subSplitHz(static_cast<double>(s.params[ParamId::subSplit]), f0);
                    const auto law = subAtOutput(warmth, fit, f0, split, fs);
                    const auto& h1 = law.harmonic[0];
                    for (int n = 1; n <= 3; ++n) {
                        const auto& h = law.harmonic[static_cast<std::size_t>(n - 1)];
                        if (n > 1 && warmth <= 0.0f)
                            continue;
                        const auto m = measured[static_cast<std::size_t>(n - 1)] / std::abs(measured[0]);
                        const double levelDb = probe::toDb(std::abs(m)) - probe::toDb(h.level / h1.level);
                        const double degrees =
                            std::remainder(std::arg(m) - h.phase, hba::dsp::kTwoPi) * 180.0 / hba::dsp::kPi;
                        CAPTURE(rate.host, rate.factor, note, warmth, fit, n, levelDb, degrees);
                        CHECK(std::abs(levelDb) <= 0.05);
                        CHECK(std::abs(degrees) <= 1.0);
                        worstDb = std::max(worstDb, std::abs(levelDb));
                        worstDeg = std::max(worstDeg, std::abs(degrees));
                    }
                }
            }
        }
    }
    std::printf("[truth] Sub FIT: worst %.4f dB, %.3f deg over harmonics 1-3\n", worstDb, worstDeg);
}
