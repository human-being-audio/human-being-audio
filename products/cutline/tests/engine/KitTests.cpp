// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Cutline's kit as it sounds: every engine's controls move the sound, the pitch and decay are where kit.h (and so the
// hit picture) says, the random kits are usable and level, and the bus and the hit's own sources do what they say.
#include "cl/drum_kit.h"
#include "cl/engine.h"
#include "cl/kit_render.h"
#include "cl/modulation.h"
#include "cl/preset.h"
#include "cl/render.h"

#include <hba/core/test/sweep.h>
#include <hba/dsp/probe.h>
#include <hba/dsp/svf.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace cl;

namespace {

constexpr double kSr = 48000.0;

std::vector<float> mono(const HitRender& h) {
    std::vector<float> m(h.left.size());
    for (std::size_t i = 0; i < m.size(); ++i)
        m[i] = 0.5f * (h.left[i] + h.right[i]);
    return m;
}

double db(double x) { return 20.0 * std::log10(std::max(x, 1.0e-12)); }

double rms(const std::vector<float>& x, std::size_t from, std::size_t to) {
    to = std::min(to, x.size());
    double s = 0.0;
    for (std::size_t i = from; i < to; ++i)
        s += static_cast<double>(x[i]) * x[i];
    return to > from ? std::sqrt(s / static_cast<double>(to - from)) : 0.0;
}

// The hit as a picture an ear would compare: third-octave bands of its mid and side, in 5 ms frames over the attack
// (the first 50 ms) and 20 ms frames after (dB), band by band.
struct Picture {
    std::vector<double> cells; // band-major: band * frames + frame
    std::size_t frames = 0;
};
Picture bandFrames(const HitRender& h) {
    std::vector<std::size_t> edges{0};
    while (edges.back() < h.left.size())
        edges.push_back(edges.back() + static_cast<std::size_t>(
                                           (static_cast<double>(edges.back()) < 0.05 * kSr ? 0.005 : 0.02) * kSr));
    edges.back() = h.left.size();
    Picture out;
    out.frames = edges.size() - 1;
    for (int side = 0; side < 2; ++side) {
        std::vector<float> x(h.left.size());
        for (std::size_t i = 0; i < x.size(); ++i)
            x[i] = 0.5f * (h.left[i] + (side == 0 ? h.right[i] : -h.right[i]));
        for (double hz = 40.0; hz < 17000.0; hz *= 1.2599210498948732) {
            const auto c = hba::dsp::SvfCoefs::make(hz, 4.3, kSr);
            hba::dsp::SvfState s{};
            std::vector<float> band(x.size());
            for (std::size_t i = 0; i < x.size(); ++i)
                band[i] = static_cast<float>(s.bandpass(c, static_cast<double>(x[i])));
            for (std::size_t f = 0; f < out.frames; ++f)
                out.cells.push_back(db(rms(band, edges[f], edges[f + 1])));
        }
    }
    return out;
}

// How far apart two hits sound: the mean absolute difference of their cells (dB) over the cells either plays within
// 50 dB of the loudest (each floored there, so silence on both sides counts for nothing), and the frame that changes
// most (a click is one frame, and plainly heard).
struct Distance {
    double mean = 0.0;
    double frame = 0.0;
};
Distance distance(const HitRender& a, const HitRender& b) {
    const auto pa = bandFrames(a), pb = bandFrames(b);
    const auto& fa = pa.cells;
    const auto& fb = pb.cells;
    const double top = std::max(*std::max_element(fa.begin(), fa.end()), *std::max_element(fb.begin(), fb.end()));
    const double floor = top - 50.0;
    double sum = 0.0;
    int n = 0;
    std::vector<double> frameSum(pa.frames, 0.0);
    std::vector<int> frameN(pa.frames, 0);
    for (std::size_t i = 0; i < fa.size(); ++i) {
        if (fa[i] < floor && fb[i] < floor)
            continue;
        const double d = std::abs(std::max(fa[i], floor) - std::max(fb[i], floor));
        sum += d;
        ++n;
        frameSum[i % pa.frames] += d;
        ++frameN[i % pa.frames];
    }
    Distance out;
    out.mean = n > 0 ? sum / static_cast<double>(n) : 0.0;
    for (std::size_t f = 0; f < pa.frames; ++f)
        if (frameN[f] > 0)
            out.frame = std::max(out.frame, frameSum[f] / static_cast<double>(frameN[f]));
    return out;
}
double distanceDb(const HitRender& a, const HitRender& b) { return distance(a, b).mean; }

HitRender hitStereo(const kit::Voice& v, double seconds = 0.6) { return renderHit(v, 1.0, kSr, seconds); }

std::vector<float> hit(const kit::Voice& v, double seconds = 0.6) { return mono(renderHit(v, 1.0, kSr, seconds)); }

// The share of a hit's energy below `hz`.
double shareBelow(const std::vector<float>& x, double hz) {
    const auto c = hba::dsp::SvfCoefs::make(hz, 0.7071, kSr);
    hba::dsp::SvfState a{}, b{};
    double low = 0.0, all = 0.0;
    for (float v : x) {
        const double l = b.lowpass(c, a.lowpass(c, static_cast<double>(v)));
        low += l * l;
        all += static_cast<double>(v) * v;
    }
    return all > 0.0 ? low / all : 0.0;
}

// The frequency of the strongest periodic content over [from, from + span) seconds, from its zero crossings.
double crossingHz(const std::vector<float>& x, double from, double span) {
    const auto a = static_cast<std::size_t>(from * kSr), b = static_cast<std::size_t>((from + span) * kSr);
    double first = -1.0, last = -1.0;
    int count = 0;
    for (std::size_t i = a + 1; i < b && i < x.size(); ++i) {
        if (x[i - 1] < 0.0f && x[i] >= 0.0f) {
            const double t = static_cast<double>(i - 1) + x[i - 1] / (x[i - 1] - x[i]);
            if (first < 0.0)
                first = t;
            else
                ++count;
            last = t;
        }
    }
    return count > 0 ? static_cast<double>(count) * kSr / (last - first) : 0.0;
}

kit::Voice pureOscillator(double hz) {
    kit::Voice v;
    v.engine = kit::Engine::oscillator;
    v.pitchHz = hz;
    v.decayMs = 500.0;
    v.character = 0.0;
    v.toneA = 0.0;
    v.toneB = 0.0;
    v.sweepSt = 0.0;
    v.filter = false;
    return v;
}

} // namespace

TEST_CASE("Every voice of the default kit sounds, within full scale", "[kit]") {
    for (int lane = 0; lane < kit::kVoiceCount; ++lane) {
        const auto& v = kit::kDefaultKit[static_cast<std::size_t>(lane)];
        const auto level = hitLevel(v);
        INFO("lane " << lane << ": peak " << level.peakDb << " dBFS, loudest 100 ms " << level.loudestDb << " dBFS");
        CHECK(level.peakDb < -0.5f);
        CHECK(level.loudestDb > -40.0f);
    }
}

TEST_CASE("Every control of every engine moves the sound", "[kit]") {
    struct Move {
        kit::Field field;
        double low, high;
    };
    const std::array<Move, 7> moves{{{kit::Field::pitch, 0.5, 2.0},
                                     {kit::Field::decay, 0.25, 4.0},
                                     {kit::Field::character, 0.0, 1.0},
                                     {kit::Field::toneA, 0.0, 1.0},
                                     {kit::Field::toneB, 0.0, 1.0},
                                     {kit::Field::sweep, 0.0, 1.0},
                                     {kit::Field::sweepTime, 0.0, 1.0}}};
    const std::array<int, kit::kEngineCount> laneOf{0, 6, 1, 4, 3}; // a default voice of each engine
    for (int e = 0; e < kit::kEngineCount; ++e) {
        const kit::Voice base = kit::kDefaultKit[static_cast<std::size_t>(laneOf[static_cast<std::size_t>(e)])];
        REQUIRE(static_cast<int>(base.engine) == e);
        for (const Move& m : moves) {
            kit::Voice a = base, b = base;
            switch (m.field) {
            case kit::Field::pitch:
                a.pitchHz *= m.low;
                b.pitchHz *= m.high;
                break;
            case kit::Field::decay:
                a.decayMs *= m.low;
                b.decayMs *= m.high;
                break;
            case kit::Field::character:
                a.character = m.low;
                b.character = m.high;
                break;
            case kit::Field::toneA:
                a.toneA = m.low;
                b.toneA = m.high;
                break;
            case kit::Field::toneB:
                a.toneB = m.low;
                b.toneB = m.high;
                break;
            case kit::Field::sweep: // a sweep of zero against two octaves, over a slow sweep time
                a.sweepSt = 0.0;
                b.sweepSt = 24.0;
                a.sweepMs = b.sweepMs = 40.0;
                break;
            case kit::Field::sweepTime: // a fast sweep against a slow one, of an octave and a half
                a.sweepSt = b.sweepSt = 18.0;
                a.sweepMs = 2.0;
                b.sweepMs = 120.0;
                break;
            default:
                break;
            }
            const Distance d = distance(hitStereo(a), hitStereo(b));
            INFO(std::string(kit::kEngineNames[static_cast<std::size_t>(e)])
                 << ", field " << static_cast<int>(m.field) << ": the hits differ by " << d.mean << " dB on average, "
                 << d.frame << " dB in the frame that changes most");
            CHECK((d.mean > 1.5 || d.frame > 6.0));
        }
    }
}

TEST_CASE("A hit plays the pitch kit.h draws, falling as the sweep says", "[kit][truth]") {
    // Steady: a pure oscillator voice at 80 Hz.
    const auto steady = hit(pureOscillator(80.0));
    CHECK(crossingHz(steady, 0.05, 0.2) == Catch::Approx(80.0).epsilon(0.005));

    // Swept: two octaves falling with a 40 ms time constant, each window's crossings against the pitch drawn
    // averaged over the same window (the phase it advances).
    kit::Voice swept = pureOscillator(60.0);
    swept.sweepSt = 24.0;
    swept.sweepMs = 40.0;
    const auto x = hit(swept);
    for (double t : {0.010, 0.030, 0.060, 0.120}) {
        const double span = std::max(0.008, 3.0 / kit::pitchAt(swept, t));
        double phase = 0.0;
        for (int i = 0; i < 1000; ++i)
            phase += kit::pitchAt(swept, t + span * (i + 0.5) / 1000.0) * span / 1000.0;
        const double drawn = phase / span;
        const double heard = crossingHz(x, t, span);
        INFO("from " << t * 1000.0 << " ms over " << span * 1000.0 << " ms: drawn " << drawn << " Hz, heard " << heard
                     << " Hz");
        CHECK(heard == Catch::Approx(drawn).epsilon(0.04));
    }
}

TEST_CASE("A hit falls 60 dB over its Decay, as kit.h draws it", "[kit][truth]") {
    for (double decayMs : {120.0, 450.0, 1500.0}) {
        kit::Voice v = pureOscillator(200.0);
        v.decayMs = decayMs;
        const auto x = hit(v, decayMs * 0.0013 + 0.05);
        const double window = 2.0 / 200.0; // two periods
        const auto level = [&](double s) {
            const auto i = static_cast<std::size_t>(s * kSr);
            return db(rms(x, i, i + static_cast<std::size_t>(window * kSr)) * std::sqrt(2.0));
        };
        const double from = 0.002, to = decayMs * 0.001;
        const double heard = level(to) - level(from);
        const double drawn = db(kit::envelopeAt(v, to + window / 2) / kit::envelopeAt(v, from + window / 2));
        INFO("Decay " << decayMs << " ms: heard " << heard << " dB, drawn " << drawn << " dB");
        CHECK(heard == Catch::Approx(drawn).margin(1.0));
    }
}

TEST_CASE("Random kits are usable: every voice sounds like its lane, at its lane's level", "[kit][random]") {
    const auto& targets = laneLoudestDb();
    for (std::uint32_t seed = 1; seed <= 48; ++seed) {
        const auto kit = randomKit(seed);
        for (int lane = 0; lane < kit::kVoiceCount; ++lane) {
            const auto& v = kit[static_cast<std::size_t>(lane)];
            const auto level = hitLevel(v);
            INFO("seed " << seed << ", lane " << lane << ": loudest " << level.loudestDb << " dBFS (the lane's "
                         << targets[static_cast<std::size_t>(lane)] << "), peak " << level.peakDb);
            REQUIRE(std::isfinite(level.peakDb));
            CHECK(level.peakDb <= -0.9f);
            // Within a dB of the lane's level, unless the peak cap held it down (a spiky voice) or Level ran out.
            const bool capped = level.peakDb > -1.6f || v.levelDb >= kit::kLevelMaxDb - 0.01;
            if (!capped)
                CHECK(std::abs(level.loudestDb - targets[static_cast<std::size_t>(lane)]) < 1.0f);
            else
                CHECK(level.loudestDb < targets[static_cast<std::size_t>(lane)] + 1.0f);
            const auto x = hit(v, 1.0);
            if (lane == 0) {
                INFO("a kick keeps most of its energy below 250 Hz: " << shareBelow(x, 250.0));
                CHECK(shareBelow(x, 250.0) > 0.5);
            }
            if (lane == 4 || lane == 5) {
                INFO("a hat keeps little below 1 kHz: " << shareBelow(x, 1000.0));
                CHECK(shareBelow(x, 1000.0) < 0.2);
            }
        }
    }
}

TEST_CASE("The same seed draws the same kit, and voices regenerate on their own", "[kit][random]") {
    const auto a = randomKit(77), b = randomKit(77), c = randomKit(78);
    for (int lane = 0; lane < kit::kVoiceCount; ++lane) {
        CHECK(a[static_cast<std::size_t>(lane)].pitchHz == b[static_cast<std::size_t>(lane)].pitchHz);
        CHECK(a[static_cast<std::size_t>(lane)].levelDb == b[static_cast<std::size_t>(lane)].levelDb);
    }
    int differ = 0;
    for (int lane = 0; lane < kit::kVoiceCount; ++lane)
        differ += a[static_cast<std::size_t>(lane)].pitchHz != c[static_cast<std::size_t>(lane)].pitchHz ? 1 : 0;
    CHECK(differ >= 7);
    CHECK(randomVoice(1, 5).pitchHz != randomVoice(1, 6).pitchHz);
}

TEST_CASE("The closed hat chokes the open hat", "[kit][bus]") {
    DrumKit kit;
    kit.prepare(kSr);
    std::vector<float> l(4800), r(4800);
    kit.trigger(DrumKit::kOpenHat, kit::kDefaultKit[5], 1.0);
    kit.render({}, 1.0, l.data(), r.data(), 480);
    kit.trigger(DrumKit::kClosedHat, kit::kDefaultKit[4], 1.0);
    // Both hats' voices: the closed hat's is gone within its 60 ms; the open hat's, choked, well before its 450.
    kit.render({}, 1.0, l.data(), r.data(), 4800);
    CHECK_FALSE(kit.active());
}

TEST_CASE("Pump ducks every voice but the kick on the kick's hit", "[kit][bus]") {
    const auto render = [](bool kick, bool snare) {
        DrumKit kit;
        kit.prepare(kSr);
        BusSettings bus;
        bus.pump = 1.0;
        bus.glue = 0.0;
        std::vector<float> l(9600), r(9600);
        if (kick)
            kit.trigger(0, kit::kDefaultKit[0], 1.0);
        if (snare)
            kit.trigger(1, kit::kDefaultKit[1], 1.0);
        kit.render(bus, 1.0, l.data(), r.data(), 9600);
        return l;
    };
    const auto both = render(true, true), kickOnly = render(true, false), snareOnly = render(false, true);
    std::vector<float> ducked(both.size());
    for (std::size_t i = 0; i < both.size(); ++i)
        ducked[i] = both[i] - kickOnly[i];
    const auto from = static_cast<std::size_t>(0.002 * kSr), to = static_cast<std::size_t>(0.030 * kSr);
    const double drop = db(rms(ducked, from, to)) - db(rms(snareOnly, from, to));
    INFO("the snare under the kick's duck: " << drop << " dB");
    CHECK(drop < -12.0);
}

TEST_CASE("The bus filter closes on the voices sent to it, and only on them", "[kit][bus]") {
    const auto render = [](double cutoff, int lane) {
        DrumKit kit;
        kit.prepare(kSr);
        BusSettings bus;
        bus.glue = 0.0;
        bus.cutoffHz = cutoff;
        std::vector<float> l(9600), r(9600);
        kit.trigger(lane, kit::kDefaultKit[static_cast<std::size_t>(lane)], 1.0);
        kit.render(bus, 1.0, l.data(), r.data(), 9600);
        return db(rms(l, 0, l.size()));
    };
    INFO("closed hat, LP 24 at 20 kHz against 300 Hz");
    CHECK(render(300.0, 4) < render(20000.0, 4) - 20.0);
    INFO("the kick is not sent to the filter");
    CHECK(render(300.0, 0) == Catch::Approx(render(20000.0, 0)).margin(0.01));
}

TEST_CASE("The bus plays a quiet sine as the Bus page draws it, at 48 and 96 kHz", "[kit][bus][truth]") {
    // A sine voice (Oscillator, no wave, FM, click or sweep) through the bus as set, against the same voice through a
    // flat bus with the filter not taken: the gain at its pitch is what busGainDb (the picture) says, within 0.5 dB
    // where the picture shows it above -30 dB.
    const auto sine = [](double hz, bool filtered) {
        kit::Voice v;
        v.engine = kit::Engine::oscillator;
        v.pitchHz = hz;
        v.decayMs = 4000.0;
        v.levelDb = -24.0;
        v.character = v.toneA = v.toneB = 0.0;
        v.sweepSt = 0.0;
        v.filter = filtered;
        return v;
    };
    const auto played = [](const BusSettings& bus, const kit::Voice& v, double rate) {
        DrumKit kit;
        kit.prepare(rate);
        const auto n = static_cast<std::size_t>(0.75 * rate);
        std::vector<float> l(n), r(n);
        kit.trigger(6, v, 1.0);
        kit.render(bus, 1.0, l.data(), r.data(), static_cast<int>(n));
        const std::size_t from = n / 3, count = n - from;
        return std::abs(hba::dsp::probe::spectrumAt(l.data() + from, count, v.pitchHz, rate));
    };
    BusSettings flat;
    flat.glue = 0.0;
    std::vector<BusSettings> cases;
    for (int f = 0; f < kit::kBusFilterCount; ++f) {
        BusSettings b = flat;
        b.filter = static_cast<kit::BusFilter>(f);
        b.cutoffHz = 900.0;
        b.resonance = 0.35;
        cases.push_back(b);
    }
    BusSettings shelves = flat;
    shelves.cutoffHz = 20000.0;
    shelves.lowHz = 120.0;
    shelves.lowDb = 6.0;
    shelves.highHz = 5000.0;
    shelves.highDb = -8.0;
    cases.push_back(shelves);
    BusSettings driven = flat;
    driven.drive = 0.6;
    cases.push_back(driven);
    for (const double rate : {kSr, 96000.0})
        for (const BusSettings& bus : cases)
            for (const double hz : {60.0, 150.0, 400.0, 900.0, 2200.0, 6000.0}) {
                const double drawn = busGainDb(bus, hz, rate, true);
                if (drawn < -30.0)
                    continue;
                const double heard = db(played(bus, sine(hz, true), rate) / played(flat, sine(hz, false), rate));
                INFO("filter " << static_cast<int>(bus.filter) << ", drive " << bus.drive << " at " << hz << " Hz, "
                               << rate << " Hz: drawn " << drawn << " dB, heard " << heard << " dB");
                CHECK(heard == Catch::Approx(drawn).margin(0.5));
            }
}

TEST_CASE("Drive keeps the kit's loudness: a hit at the reference level keeps its level", "[kit][bus]") {
    for (const double drive : {0.25, 0.5, 1.0}) {
        const double g = kit::driveGain(drive), m = kit::driveMakeup(drive);
        INFO("Drive " << drive);
        CHECK(std::tanh(g * kit::kDriveReference) * m == Catch::Approx(kit::kDriveReference).epsilon(1.0e-9));
        CHECK(g * m >= 1.0); // quieter hits come up, never down
    }
}

TEST_CASE("Every voice plays at the same level at 48 and 96 kHz", "[kit][rate]") {
    // Energy below 16 kHz, so what only the higher rate can carry is left out.
    const auto heard = [](const kit::Voice& v, double rate) {
        const HitRender h = renderHit(v, 1.0, rate, 0.8);
        const auto c = hba::dsp::SvfCoefs::make(16000.0, 0.7071, rate);
        hba::dsp::SvfState a, b;
        double e = 0.0;
        for (std::size_t i = 0; i < h.left.size(); ++i) {
            const double x = b.lowpass(c, a.lowpass(c, 0.5 * (h.left[i] + h.right[i])));
            e += x * x;
        }
        return 10.0 * std::log10(std::max(e / rate, 1.0e-24));
    };
    std::vector<kit::Voice> voices(kit::kDefaultKit.begin(), kit::kDefaultKit.end());
    kit::Voice clicked = pureOscillator(60.0);
    clicked.toneB = 1.0; // all click
    voices.push_back(clicked);
    kit::Voice snapped = kit::kDefaultKit[1];
    snapped.toneB = 1.0; // all snap
    voices.push_back(snapped);
    for (std::size_t i = 0; i < voices.size(); ++i) {
        const double at48 = heard(voices[i], 48000.0), at96 = heard(voices[i], 96000.0);
        INFO("voice " << i << " (" << kit::kEngineNames[static_cast<std::size_t>(voices[i].engine)] << "): 48 kHz "
                      << at48 << " dB, 96 kHz " << at96 << " dB");
        CHECK(at96 == Catch::Approx(at48).margin(1.0));
    }
}

TEST_CASE("The first hit after the kit is prepared plays at its level", "[kit][bus]") {
    DrumKit kit;
    kit.prepare(kSr);
    BusSettings bus;
    std::vector<float> l(24000), r(24000);
    const auto peak = [&] {
        std::fill(l.begin(), l.end(), 0.0f);
        std::fill(r.begin(), r.end(), 0.0f);
        kit::Voice kick = kit::kDefaultKit[0];
        kick.toneB = 0.0; // no click: its noise is drawn afresh for every hit
        kit.trigger(0, kick, 1.0);
        kit.render(bus, 0.5, l.data(), r.data(), static_cast<int>(l.size()));
        return db(
            *std::max_element(l.begin(), l.begin() + 480, [](float a, float b) { return std::abs(a) < std::abs(b); }));
    };
    const double first = peak();
    for (int i = 0; i < 4; ++i) { // two seconds of silence, so the second hit starts as the first did
        std::vector<float> sl(24000), sr(24000);
        kit.render(bus, 0.5, sl.data(), sr.data(), 24000);
    }
    const double second = peak();
    INFO("the first 10 ms peak: first hit " << first << " dB, a later one " << second << " dB");
    CHECK(first == Catch::Approx(second).margin(0.1));
}

TEST_CASE("A short clap plays every burst and its tail", "[kit]") {
    kit::Voice v = kit::kDefaultKit[3];
    v.decayMs = 40.0;
    v.character = 1.0; // the widest spacing
    v.toneA = 1.0;     // six bursts
    const double tail = kit::clapTailStart(v);
    const auto x = hit(v, kit::tailSeconds(v) + 0.05);
    const auto at = [&](double s, double len) {
        const auto i = static_cast<std::size_t>(s * kSr);
        return db(rms(x, i, i + static_cast<std::size_t>(len * kSr)));
    };
    const double burst = at(0.0, 0.004);
    INFO("the first burst " << burst << " dB, the last " << at(tail, 0.004) << " dB, the tail at +20 ms "
                            << at(tail + 0.02, 0.005) << " dB");
    CHECK(at(tail, 0.004) > burst - 6.0);
    CHECK(at(tail + 0.02, 0.005) > burst - 30.0);
}

TEST_CASE("A ringing bus filter fades out when its voices stop, not on a sample", "[kit][bus]") {
    DrumKit kit;
    kit.prepare(kSr);
    BusSettings bus;
    bus.glue = 0.0;
    bus.cutoffHz = 400.0;
    bus.resonance = 1.0; // self-oscillating
    kit::Voice v = kit::kDefaultKit[4];
    v.decayMs = 20.0;
    std::vector<float> l(96000), r(96000);
    kit.trigger(4, v, 1.0);
    kit.render(bus, 1.0, l.data(), r.data(), static_cast<int>(l.size()));
    std::size_t last = 0;
    for (std::size_t i = 0; i < l.size(); ++i)
        if (l[i] != 0.0f)
            last = i;
    REQUIRE(last > 0);
    REQUIRE(last + 1 < l.size()); // it does stop
    const double ring =
        db(rms(l, last - static_cast<std::size_t>(0.2 * kSr), last - static_cast<std::size_t>(0.1 * kSr)));
    const double end = db(std::abs(l[last]));
    INFO("the ring " << ring << " dB, its last sample " << end << " dB");
    CHECK(end < ring - 50.0);
}

TEST_CASE("A route from Velocity, Random or the mod wheel moves the hit it plays", "[kit][modulation]") {
    Params p;
    ModRoutes routes{};
    routes[0].source = ModSource::velocity;
    routes[0].dest = destOf(voiceParam(1, kit::Field::decay));
    routes[0].amount = 0.6f;
    routes[1].source = ModSource::random;
    routes[1].dest = destOf(voiceParam(2, kit::Field::pitch));
    routes[1].amount = 0.5f;
    routes[2].source = ModSource::modWheel;
    routes[2].dest = destOf(voiceParam(3, kit::Field::character));
    routes[2].amount = 1.0f;
    ModSourceValues sources{};
    const auto soft = voiceAtHit(p, routes, sources, 1, 0.1, 0.0), hard = voiceAtHit(p, routes, sources, 1, 1.0, 0.0);
    CHECK(hard.decayMs > soft.decayMs * 1.5);
    CHECK(voiceAtHit(p, routes, sources, 2, 1.0, -1.0).pitchHz < voiceAtHit(p, routes, sources, 2, 1.0, 1.0).pitchHz);
    CHECK(voiceAtHit(p, routes, sources, 0, 1.0, 1.0).pitchHz == readVoice(p, 0).pitchHz);
    sources[static_cast<std::size_t>(ModSource::modWheel)] = 1.0;
    CHECK(voiceAtHit(p, routes, sources, 3, 1.0, 0.0).character > readVoice(p, 3).character + 0.3);

    // End to end: the mod wheel played into the engine moves the clap it strikes.
    const auto strike = [&](int wheel) {
        Engine engine;
        engine.prepare(kSr, 512);
        engine.setRoutes(routes);
        engine.inputModWheel(wheel);
        engine.strikeLane(3, 127);
        MidiEventBuffer midi;
        HitRender out;
        out.left.resize(9600);
        out.right.resize(9600);
        Params q;
        q[ParamId::audition] = 1.0f;
        for (int at = 0; at < 9600; at += 480)
            engine.process(q, {120.0, 0.0, false}, midi, out.left.data() + at, out.right.data() + at, 480);
        return out;
    };
    CHECK(distanceDb(strike(0), strike(127)) > 1.0);
}

// The genre bank: every drum preset plays a kit of its own (tools/build_presets.py), each trimmed so the bank plays at
// one loudness. Rendered at rest for eight bars at 172 BPM, every one's loudest 100 ms is within 1.25 dB of the bank's
// median, and its peaks leave 3 dB of headroom.
TEST_CASE("Every factory kit plays at the bank's loudness, with headroom", "[kit][presets]") {
    struct Heard {
        std::string name;
        double loudestDb = 0.0;
        double peakDb = 0.0;
    };
    std::vector<std::filesystem::path> paths;
    for (const auto& entry : std::filesystem::directory_iterator(CL_PRESETS_DIR))
        if (entry.path().extension() == ".json")
            paths.push_back(entry.path());
    std::sort(paths.begin(), paths.end());
    std::vector<Heard> heard;
    for (std::size_t idx = 0; idx < paths.size(); idx += static_cast<std::size_t>(hba::core::test::sweepStep(4))) {
        std::ifstream in(paths[idx]);
        std::stringstream text;
        text << in.rdbuf();
        const auto preset = parsePreset(text.str());
        REQUIRE(preset.has_value());
        if (preset->category == "MIDI Slicer" || preset->category == "Strike Body")
            continue; // the slicer plays its own synth; Strike Body's presets drive Strike Body, on the default kit
        INFO(preset->name);
        bool ownKit = false;
        for (int lane = 0; lane < kit::kVoiceCount; ++lane)
            ownKit = ownKit || preset->params[voiceParam(lane, kit::Field::pitch)] !=
                                   spec(voiceParam(lane, kit::Field::pitch)).def;
        CHECK(ownKit);
        RenderRequest request;
        request.params = preset->params;
        request.routes = preset->routes;
        request.curves = preset->curves;
        request.bank = preset->bank;
        const std::vector<float> audio = renderAudio(request, 32.0);
        constexpr std::size_t kWindow = 4800; // 100 ms
        double loudest = 0.0, peak = 0.0;
        const std::size_t frames = audio.size() / 2;
        for (std::size_t at = 0; at + kWindow <= frames; at += kWindow / 2) {
            double sum = 0.0;
            for (std::size_t i = at; i < at + kWindow; ++i) {
                const double mono = 0.5 * (static_cast<double>(audio[2 * i]) + static_cast<double>(audio[2 * i + 1]));
                sum += mono * mono;
            }
            loudest = std::max(loudest, std::sqrt(sum / static_cast<double>(kWindow)));
        }
        for (const float x : audio)
            peak = std::max(peak, static_cast<double>(std::abs(x)));
        heard.push_back(
            {preset->name, 20.0 * std::log10(std::max(loudest, 1.0e-9)), 20.0 * std::log10(std::max(peak, 1.0e-9))});
    }
    if (hba::core::test::sweepsSampled()) {
        REQUIRE(!heard.empty());
        for (const Heard& h : heard) {
            INFO(h.name << ": peak " << h.peakDb << " dB");
            CHECK(h.peakDb <= -3.0);
        }
        return;
    }
    REQUIRE(heard.size() >= 40);
    std::vector<double> levels;
    for (const Heard& h : heard)
        levels.push_back(h.loudestDb);
    std::nth_element(levels.begin(), levels.begin() + static_cast<std::ptrdiff_t>(levels.size() / 2), levels.end());
    const double median = levels[levels.size() / 2];
    for (const Heard& h : heard) {
        INFO(h.name << ": loudest 100 ms " << h.loudestDb << " dB against the median " << median << ", peak "
                    << h.peakDb << " dB");
        CHECK(std::abs(h.loudestDb - median) <= 1.25);
        CHECK(h.peakDb <= -3.0);
    }
}

TEST_CASE("DrumKit routes lanes to dry stereo aux buses while keeping Main bus Pump and fallback", "[kit][multiout]") {
    constexpr int kFrames = 2400;
    const auto makeAux = [](std::array<std::vector<float>, kit::kVoiceCount>& l,
                            std::array<std::vector<float>, kit::kVoiceCount>& r) {
        std::array<StereoOut, kit::kVoiceCount> out{};
        for (int b = 0; b < kit::kVoiceCount; ++b) {
            l[static_cast<std::size_t>(b)].assign(kFrames, 0.0f);
            r[static_cast<std::size_t>(b)].assign(kFrames, 0.0f);
            out[static_cast<std::size_t>(b)] = {l[static_cast<std::size_t>(b)].data(),
                                                r[static_cast<std::size_t>(b)].data()};
        }
        return out;
    };

    // Kick routed to aux 1 (dry), closed hat routed to aux 5 (dry), snare stays on Main with LP 24 at 300 Hz and Pump.
    BusSettings bus;
    bus.glue = 0.0;
    bus.cutoffHz = 300.0;
    bus.pump = 1.0;

    DrumKit multi;
    multi.prepare(kSr);
    std::vector<float> mainL(kFrames, 0.0f), mainR(kFrames, 0.0f);
    std::array<std::vector<float>, kit::kVoiceCount> auxL, auxR;
    const auto aux = makeAux(auxL, auxR);
    multi.trigger(0, kit::kDefaultKit[0], 1.0, 1);
    multi.trigger(1, kit::kDefaultKit[1], 1.0, 0);
    multi.trigger(4, kit::kDefaultKit[4], 1.0, 5);
    multi.render(bus, 0.5, mainL.data(), mainR.data(), kFrames, &aux);

    // Aux 1 has kick, aux 5 has hat, all other aux buses are silent.
    CHECK(rms(auxL[0], 0, kFrames) > 0.01);
    CHECK(rms(auxL[4], 0, kFrames) > 0.01);
    for (int b : {1, 2, 3, 5, 6, 7}) {
        CHECK(rms(auxL[static_cast<std::size_t>(b)], 0, kFrames) == 0.0);
        CHECK(rms(auxR[static_cast<std::size_t>(b)], 0, kFrames) == 0.0);
    }

    // Aux 5 (closed hat) bypasses the shared Main bus (filter, drive, glue, EQ): exact sample match against a dry
    // hat played on Main with a flat bus (same trigger order so noise seeds match).
    DrumKit auxHatOnly, dryHat;
    auxHatOnly.prepare(kSr);
    dryHat.prepare(kSr);
    std::vector<float> auxHatMainL(kFrames, 0.0f), auxHatMainR(kFrames, 0.0f);
    std::array<std::vector<float>, kit::kVoiceCount> ahL, ahR;
    const auto ahAux = makeAux(ahL, ahR);
    BusSettings heavy = bus;
    heavy.drive = 0.8;
    heavy.glue = 0.9;
    heavy.lowDb = 9.0;
    heavy.highDb = -9.0;
    auxHatOnly.trigger(4, kit::kDefaultKit[4], 1.0, 5);
    auxHatOnly.render(heavy, 0.5, auxHatMainL.data(), auxHatMainR.data(), kFrames, &ahAux);

    std::vector<float> flatL(kFrames, 0.0f), flatR(kFrames, 0.0f);
    BusSettings flat;
    flat.glue = 0.0;
    auto hatNoFilter = kit::kDefaultKit[4];
    hatNoFilter.filter = false;
    dryHat.trigger(4, hatNoFilter, 1.0, 0);
    dryHat.render(flat, 0.5, flatL.data(), flatR.data(), kFrames);
    double maxDiff = 0.0;
    for (int i = 0; i < kFrames; ++i) {
        maxDiff = std::max(maxDiff, static_cast<double>(std::abs(ahL[4][static_cast<std::size_t>(i)] -
                                                                 flatL[static_cast<std::size_t>(i)])));
        maxDiff = std::max(maxDiff, static_cast<double>(std::abs(ahR[4][static_cast<std::size_t>(i)] -
                                                                 flatR[static_cast<std::size_t>(i)])));
    }
    CHECK(rms(auxHatMainL, 0, kFrames) == 0.0);
    CHECK(maxDiff < 1.0e-6);

    // Kick on aux 1 still ducks the snare on Main via Pump.
    DrumKit noKick;
    noKick.prepare(kSr);
    std::vector<float> snareOnlyL(kFrames, 0.0f), snareOnlyR(kFrames, 0.0f);
    noKick.trigger(1, kit::kDefaultKit[1], 1.0, 0);
    noKick.render(bus, 0.5, snareOnlyL.data(), snareOnlyR.data(), kFrames);
    const auto from = static_cast<std::size_t>(0.002 * kSr), to = static_cast<std::size_t>(0.030 * kSr);
    CHECK(db(rms(mainL, from, to)) < db(rms(snareOnlyL, from, to)) - 12.0);

    // A voice routed to a null (disabled) aux bus falls back cleanly to Main.
    DrumKit fallback;
    fallback.prepare(kSr);
    std::vector<float> fbL(kFrames, 0.0f), fbR(kFrames, 0.0f);
    std::array<StereoOut, kit::kVoiceCount> none{};
    fallback.trigger(0, kit::kDefaultKit[0], 1.0, 3);
    fallback.render(flat, 0.5, fbL.data(), fbR.data(), kFrames, &none);
    CHECK(rms(fbL, 0, kFrames) > 0.01);

    // Multiple lanes routed to the same aux bus sum cleanly.
    DrumKit summed;
    summed.prepare(kSr);
    std::vector<float> sMainL(kFrames, 0.0f), sMainR(kFrames, 0.0f);
    std::array<std::vector<float>, kit::kVoiceCount> sAuxL, sAuxR;
    const auto sAux = makeAux(sAuxL, sAuxR);
    summed.trigger(0, kit::kDefaultKit[0], 1.0, 2);
    summed.trigger(4, kit::kDefaultKit[4], 1.0, 2);
    summed.render(flat, 0.5, sMainL.data(), sMainR.data(), kFrames, &sAux);
    CHECK(rms(sMainL, 0, kFrames) == 0.0);
    CHECK(rms(sAuxL[1], 0, kFrames) > 0.01);
}

TEST_CASE("Engine::process routes drum lanes to their configured aux stereo outputs", "[kit][multiout]") {
    Engine engine;
    engine.prepare(kSr, 512);
    Params params;
    params[ParamId::audition] = 1.0f;
    params[ParamId::auditionGain] = 0.0f;
    params[voiceOutputParam(0)] = 1.0f; // Kick -> Kick aux
    params[voiceOutputParam(1)] = 2.0f; // Snare -> Snare aux
    engine.strikeLane(0, 127);
    engine.strikeLane(1, 127);

    constexpr int kBlock = 512;
    std::vector<float> mainL(kBlock, 1.0f), mainR(kBlock, 1.0f); // sentinel confirms clear
    std::array<std::vector<float>, kDrumLaneCount> auxL, auxR;
    AuxOutputs aux{};
    for (int b = 0; b < kDrumLaneCount; ++b) {
        auxL[static_cast<std::size_t>(b)].assign(kBlock, 1.0f);
        auxR[static_cast<std::size_t>(b)].assign(kBlock, 1.0f);
        aux[static_cast<std::size_t>(b)] = {auxL[static_cast<std::size_t>(b)].data(),
                                            auxR[static_cast<std::size_t>(b)].data()};
    }
    MidiEventBuffer midi;
    engine.process(params, {120.0, 0.0, false}, midi, mainL.data(), mainR.data(), kBlock, aux);

    CHECK(rms(mainL, 0, kBlock) == 0.0);
    CHECK(rms(mainR, 0, kBlock) == 0.0);
    CHECK(rms(auxL[0], 0, kBlock) > 0.01);
    CHECK(rms(auxL[1], 0, kBlock) > 0.01);
    for (int b = 2; b < kDrumLaneCount; ++b) {
        CHECK(rms(auxL[static_cast<std::size_t>(b)], 0, kBlock) == 0.0);
        CHECK(rms(auxR[static_cast<std::size_t>(b)], 0, kBlock) == 0.0);
    }
}
