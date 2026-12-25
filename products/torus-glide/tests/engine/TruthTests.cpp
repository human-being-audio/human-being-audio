// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Empirical truth tests: what tg/manifold.h says Torus Glide plays (the formulas its editor draws) against the
// engine's renders and the engine's own DSP objects, across modes and settings. Each states its tolerance and prints
// its worst measured case (run tg_engine_tests "[truth]" -s to see them).
#include "tg/engine.h"
#include "tg/manifold.h"
#include "tg/modulation.h"
#include "tg/modulators.h"
#include "tg/pad.h"

#include <hba/dsp/crossover.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/pitch.h>
#include <hba/dsp/probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <memory>
#include <numbers>
#include <string>
#include <vector>

namespace {

using Catch::Approx;
using tg::ParamId;
namespace manifold = tg::manifold;

constexpr double kSr = 48000.0;
constexpr double kTwoPi = 2.0 * std::numbers::pi;

double cents(double measured, double expected) { return 1200.0 * std::log2(measured / expected); }

// The settings the line tests measure in: each line one sine (Pure Sine, Detune 0), no drive, the filter open, no
// space, no sub, no gate, every voice centred, a 16-bar loop at 30 BPM (Spiral glides 9.4 cents a second), no routes.
tg::Params measuring(tg::Mode mode) {
    auto p = tg::Params::defaults();
    p.set(ParamId::mode, static_cast<float>(mode));
    p.set(ParamId::timbre, static_cast<float>(tg::TimbreKind::sine));
    p.set(ParamId::detune, 0.0f);
    p.set(ParamId::drive, 0.0f);
    p.set(ParamId::filterMode, static_cast<float>(tg::FilterMode::lp12));
    p.set(ParamId::filterHz, 18000.0f);
    p.set(ParamId::filterRes, 0.0f);
    p.set(ParamId::space, 0.0f);
    p.set(ParamId::subAnchor, 0.0f);
    p.set(ParamId::subWarmth, 0.0f);
    p.set(ParamId::subCutoff, 45.0f);
    p.set(ParamId::rissetGate, 0.0f);
    p.set(ParamId::width, 0.0f);
    p.set(ParamId::loopBars, 5.0f); // 16 bars
    p.set(ParamId::keySwitch, 0.0f);
    p.set(ParamId::mpeOut, 0.0f);
    p.set(ParamId::limiter, 0.0f);
    return p;
}

struct Render {
    std::vector<double> left, right;
    double startPpq = 0.0; // the host position at the first rendered sample (engine time)
    double bpm = 30.0;
    int latency = 0;
};

// A note held from ppq 0: warmed up `warmSeconds` (the glide and the envelope settle), then `seconds` recorded.
Render render(tg::Engine& engine, const tg::Params& params, int note, double bpm, double warmSeconds, double seconds) {
    constexpr int kBlock = 128;
    Render r;
    r.bpm = bpm;
    r.latency = engine.latencySamples();
    const double ppqPerSample = bpm / 60.0 / kSr;
    engine.noteOn(note, 0.9f);
    std::vector<float> l(kBlock), rr(kBlock);
    const int warm = static_cast<int>(warmSeconds * kSr);
    const int total = warm + static_cast<int>(seconds * kSr);
    for (int done = 0; done < total;) {
        const int n = std::min(kBlock, total - done);
        engine.process(params, {bpm, static_cast<double>(done) * ppqPerSample, true}, l.data(), rr.data(), n);
        if (done >= warm)
            for (int i = 0; i < n; ++i) {
                r.left.push_back(static_cast<double>(l[static_cast<std::size_t>(i)]));
                r.right.push_back(static_cast<double>(rr[static_cast<std::size_t>(i)]));
            }
        done += n;
    }
    r.startPpq = static_cast<double>(warm) * ppqPerSample;
    return r;
}

// A Hann window of n points (cached: the searches below read the same length many times).
const std::vector<double>& hann(int n) {
    static std::vector<double> window;
    if (static_cast<int>(window.size()) != n) {
        window.resize(static_cast<std::size_t>(n));
        for (int i = 0; i < n; ++i)
            window[static_cast<std::size_t>(i)] =
                0.5 - 0.5 * std::cos(kTwoPi * (static_cast<double>(i) + 0.5) / static_cast<double>(n));
    }
    return window;
}

// The same with the transport standing still at `ppq` (one sample per block, every block at the same position): the
// spiral holds its place, so a partial's level is measured without a glide smearing it.
Render renderStill(tg::Engine& engine, const tg::Params& params, int note, double ppq, double warmSeconds,
                   double seconds) {
    Render r;
    r.latency = engine.latencySamples();
    r.startPpq = ppq;
    engine.noteOn(note, 0.9f);
    float l = 0.0f, rr = 0.0f;
    const int warm = static_cast<int>(warmSeconds * kSr);
    const int total = warm + static_cast<int>(seconds * kSr);
    for (int i = 0; i < total; ++i) {
        engine.process(params, {30.0, ppq, true}, &l, &rr, 1);
        if (i >= warm) {
            r.left.push_back(static_cast<double>(l));
            r.right.push_back(static_cast<double>(rr));
        }
    }
    return r;
}

// The Hann-windowed DFT of x[start, start + n) at `hz`.
std::complex<double> dftAt(const std::vector<double>& x, int start, int n, double hz) {
    const auto& w = hann(n);
    const std::complex<double> step = std::polar(1.0, -kTwoPi * hz / kSr);
    std::complex<double> rot{1.0, 0.0}, sum{};
    for (int i = 0; i < n; ++i) {
        sum += w[static_cast<std::size_t>(i)] * x[static_cast<std::size_t>(start + i)] * rot;
        rot *= step;
    }
    return sum;
}
// A sine's amplitude from its windowed DFT.
double amplitudeAt(const std::vector<double>& x, int start, int n, double hz) {
    return 2.0 * std::abs(dftAt(x, start, n, hz)) / (0.5 * static_cast<double>(n));
}
// Where the spectrum peaks within +-range of `guess` (golden-section search to 1e-5 Hz).
double peakHz(const std::vector<double>& x, int start, int n, double guess, double range) {
    double a = guess - range, b = guess + range;
    const double g = 0.5 * (std::sqrt(5.0) - 1.0);
    double c = b - g * (b - a), d = a + g * (b - a);
    double fc = std::abs(dftAt(x, start, n, c)), fd = std::abs(dftAt(x, start, n, d));
    while (b - a > 1e-5) {
        if (fc > fd) {
            b = d;
            d = c;
            fd = fc;
            c = b - g * (b - a);
            fc = std::abs(dftAt(x, start, n, c));
        } else {
            a = c;
            c = d;
            fc = fd;
            d = a + g * (b - a);
            fd = std::abs(dftAt(x, start, n, d));
        }
    }
    return 0.5 * (a + b);
}

// The DC blocker at the output (16 Hz, one pole) at `hz`.
std::complex<double> dcBlocker(double hz) {
    const double r = std::exp(-kTwoPi * 16.0 / kSr);
    const std::complex<double> z1 = std::polar(1.0, -kTwoPi * hz / kSr);
    return (1.0 - z1) / (1.0 - r * z1);
}

struct Scenario {
    const char* name;
    tg::Params params;
    tg::SceneMatrix matrix;
    int note;
};

std::vector<Scenario> lineScenarios() {
    std::vector<Scenario> out;
    {
        auto p = measuring(tg::Mode::spiral);
        p.set(ParamId::bellCenter, 320.0f);
        p.set(ParamId::bellWidth, 0.8f);
        out.push_back({"Spiral octave, single bass, F2", p, tg::matrixForPack(0), 41});
    }
    {
        auto p = measuring(tg::Mode::spiral);
        p.set(ParamId::spiralRatio, 1.0f); // fifth
        p.set(ParamId::spiralStack, 1.0f); // power fifth
        p.set(ParamId::bellCenter, 600.0f);
        p.set(ParamId::bellWidth, 0.5f);
        out.push_back({"Spiral fifth ratio, power fifth, A2", p, tg::matrixForPack(0), 45});
    }
    {
        auto p = measuring(tg::Mode::spiral);
        p.set(ParamId::spiralDir, static_cast<float>(tg::SpiralDir::fall));
        p.set(ParamId::spiralRatio, 4.0f); // Bohlen-Pierce
        p.set(ParamId::spiralStack, 4.0f); // quartal dark
        p.set(ParamId::bellCenter, 1400.0f);
        p.set(ParamId::bellWidth, 1.0f);
        out.push_back({"Spiral fall, Bohlen-Pierce, quartal, C4", p, tg::matrixForPack(0), 60});
    }
    {
        auto p = measuring(tg::Mode::copedent);
        p.set(ParamId::voicingPack, 2.0f); // Neo-Riemann PLR
        p.set(ParamId::morph, 0.37f);
        p.set(ParamId::gravity, 0.6f);
        p.set(ParamId::gravityMode, static_cast<float>(tg::GravityMode::hybrid));
        p.set(ParamId::stagger, 0.5f);
        p.set(ParamId::rootKey, 0.0f);
        out.push_back({"Copedent PLR, morph 37%, hybrid gravity, C3", p, tg::matrixForPack(2), 48});
    }
    {
        auto p = measuring(tg::Mode::mobius);
        p.set(ParamId::voicingPack, 6.0f); // Mobius Dim7
        p.set(ParamId::morphAuto, 1.0f);
        p.set(ParamId::gravity, 0.3f);
        p.set(ParamId::bellCenter, 500.0f);
        p.set(ParamId::rootKey, 7.0f);
        out.push_back({"Mobius Dim7, Auto-Morph, G2", p, tg::matrixForPack(6), 43});
    }
    return out;
}

// A line another line sits close to (but not on) cannot be measured alone.
bool crowded(const std::array<manifold::Line, manifold::kMaxLines>& lines, int count, int index) {
    const auto& me = lines[static_cast<std::size_t>(index)];
    for (int j = 0; j < count; ++j) {
        if (j == index)
            continue;
        const auto& other = lines[static_cast<std::size_t>(j)];
        const double gap = std::abs(other.hz - me.hz);
        if (gap > 1e-6 && gap < std::max(6.0, 0.04 * me.hz))
            return true;
    }
    return false;
}
bool doubled(const std::array<manifold::Line, manifold::kMaxLines>& lines, int count, int index) {
    for (int j = 0; j < count; ++j)
        if (j != index &&
            std::abs(lines[static_cast<std::size_t>(j)].hz - lines[static_cast<std::size_t>(index)].hz) <= 1e-6)
            return true;
    return false;
}

} // namespace

TEST_CASE("Truth: every line linesAt reports sounds within a cent of its frequency", "[truth][lines]") {
    // Tolerance: 1 cent, each line measured over 0.5 s (a Hann window's peak, golden-section searched), at the window's
    // centre on the loop (latency taken out). Lines within -40 dB of the loudest, 25 Hz..8 kHz, not crowded.
    double worst = 0.0;
    int measured = 0;
    for (const auto& sc : lineScenarios()) {
        INFO(sc.name);
        auto engine = std::make_unique<tg::Engine>();
        engine->prepare(kSr, 128, 4);
        engine->setRoutes({});
        engine->setSceneMatrix(sc.matrix);
        const auto r = render(*engine, sc.params, sc.note, 30.0, 1.0, 3.0);
        const int window = static_cast<int>(0.5 * kSr);
        for (const int start : {0, static_cast<int>(kSr), static_cast<int>(2.4 * kSr)}) {
            const double centreEngine = static_cast<double>(start + window / 2 - r.latency);
            const double ppq = r.startPpq + centreEngine * r.bpm / 60.0 / kSr;
            const double cycles = ppq / manifold::loopBeats(sc.params);
            const auto at = manifold::positionAt(sc.params, static_cast<double>(sc.note), cycles);
            std::array<manifold::Line, manifold::kMaxLines> lines{};
            const int n = manifold::linesAt(sc.params, sc.matrix, at, kSr, lines);
            REQUIRE(n > 0);
            for (int i = 0; i < n; ++i) {
                const auto& line = lines[static_cast<std::size_t>(i)];
                if (line.gain < 0.01 || line.hz < 25.0 || line.hz > 8000.0 || crowded(lines, n, i))
                    continue;
                const double hz = peakHz(r.left, start, window, line.hz, std::max(3.0, line.hz * 0.01));
                const double err = cents(hz, line.hz);
                CAPTURE(line.hz, hz, line.voice, line.partial, line.gain);
                CHECK(std::abs(err) < 1.0);
                worst = std::max(worst, std::abs(err));
                ++measured;
            }
        }
    }
    std::printf("[truth] lines: %d measured, worst %.4f cents (tolerance 1 cent)\n", measured, worst);
    CHECK(measured > 60);
}

TEST_CASE("Truth: a held finger is reported where its loudest copy sounds, however long it glides",
          "[truth][mpe-input]") {
    // One finger, C4, held through eight loops, an octave each. Its reported pitch stays in the world's field, and the
    // sound is louder there than an octave either side of it.
    for (const auto mode : {tg::Mode::spiral, tg::Mode::mobius, tg::Mode::copedent}) {
        for (const auto dir : {tg::SpiralDir::rise, tg::SpiralDir::fall}) {
            auto p = measuring(mode);
            p.set(ParamId::spiralDir, static_cast<float>(dir));
            p.set(ParamId::morphAuto, 1.0f);
            p.set(ParamId::loopBars, 2.0f); // 2 bars
            auto engine = std::make_unique<tg::Engine>();
            engine->prepare(kSr, 128);
            engine->setRoutes({});
            engine->setSceneMatrix(tg::matrixForPack(0));
            engine->memberOn(2, 60, 1.0f);
            std::array<float, 128> l{}, r{};
            const double beats = 8.0 * manifold::loopBeats(p), step = 400.0 / 60.0 / kSr;
            for (int i = 0; i * step < beats; i += 128)
                engine->process(p, {400.0, i * step, true}, l.data(), r.data(), 128);
            std::vector<double> heard; // the transport standing still, so no glide smears a copy's level
            for (int i = 0; i < static_cast<int>(0.4 * kSr); ++i) {
                engine->process(p, {30.0, beats, true}, l.data(), r.data(), 1);
                heard.push_back(static_cast<double>(l[0]));
            }
            const double at = static_cast<double>(engine->telemetry().memberHeard[0]);
            const auto levelAt = [&](double midi) {
                return amplitudeAt(heard, static_cast<int>(0.2 * kSr), static_cast<int>(0.2 * kSr),
                                   hba::dsp::midiToHz(midi));
            };
            const double level = levelAt(at);
            CAPTURE(static_cast<int>(mode), static_cast<int>(dir), at, level);
            CHECK(at > 12.0);
            CHECK(at < 112.0);
            CHECK(level > 0.01);
            CHECK(level > levelAt(at - 12.0));
            CHECK(level > levelAt(at + 12.0));
        }
    }
}

TEST_CASE("Truth: Spiral's and Mobius' bells weigh the partials as linesAt says", "[truth][bell]") {
    // Tolerance: 0.1 dB, each line's amplitude relative to the loudest measured line, against its level times the
    // crossover's high side, the filter and the DC blocker at its frequency (manifold::crossoverResponse,
    // manifold::filterResponse). Lines within -30 dB of the loudest, 40 Hz..8 kHz, alone at their frequency. The
    // transport stands still so the spiral holds its place (a gliding partial's peak smears across a long window).
    double worst = 0.0;
    int measured = 0;
    for (const auto& sc : lineScenarios()) {
        if (manifold::modeOf(sc.params) == tg::Mode::copedent)
            continue;
        INFO(sc.name);
        auto engine = std::make_unique<tg::Engine>();
        engine->prepare(kSr, 128, 4);
        engine->setRoutes({});
        engine->setSceneMatrix(sc.matrix);
        const double ppq = 23.7; // anywhere on the loop
        const auto r = renderStill(*engine, sc.params, sc.note, ppq, 0.6, 1.0);
        const int window = static_cast<int>(0.5 * kSr);
        const int start = static_cast<int>(0.4 * kSr);
        const auto at =
            manifold::positionAt(sc.params, static_cast<double>(sc.note), ppq / manifold::loopBeats(sc.params));
        std::array<manifold::Line, manifold::kMaxLines> lines{};
        const int n = manifold::linesAt(sc.params, sc.matrix, at, kSr, lines);
        struct Pair {
            double expected, got;
        };
        std::vector<Pair> pairs;
        for (int i = 0; i < n; ++i) {
            const auto& line = lines[static_cast<std::size_t>(i)];
            if (line.gain < 0.0316 || line.hz < 40.0 || line.hz > 8000.0 || crowded(lines, n, i) ||
                doubled(lines, n, i))
                continue;
            const double chain = std::abs(manifold::crossoverResponse(sc.params, line.hz, kSr).high) *
                                 std::abs(manifold::filterResponse(sc.params, line.hz, kSr)) *
                                 std::abs(dcBlocker(line.hz));
            pairs.push_back({line.level * chain, amplitudeAt(r.left, start, window, line.hz)});
        }
        if (pairs.size() < 3)
            continue; // a fifth's bank and a fifth's chord voice land within 2 cents of each other: none alone
        double maxExpected = 0.0, maxGot = 0.0;
        for (const auto& p : pairs)
            if (p.expected > maxExpected) {
                maxExpected = p.expected;
                maxGot = p.got;
            }
        for (const auto& p : pairs) {
            const double err = 20.0 * std::log10((p.got / maxGot) / (p.expected / maxExpected));
            CAPTURE(p.expected / maxExpected, p.got / maxGot);
            CHECK(std::abs(err) < 0.1);
            worst = std::max(worst, std::abs(err));
            ++measured;
        }
        // bellGain is the bell the lines carry: Spiral's root voice (Mobius' every voice) weighs each line by it.
        for (int i = 0; i < n; ++i) {
            const auto& line = lines[static_cast<std::size_t>(i)];
            if (line.voice != 0 || line.level <= 0.0)
                continue;
            const double bell = manifold::bellGain(sc.params, line.hz, static_cast<double>(sc.note));
            const double chordNorm =
                1.0 /
                std::sqrt(static_cast<double>(tg::spiralChordForStack(sc.params.choice(ParamId::spiralStack)).count));
            const double norm =
                manifold::modeOf(sc.params) == tg::Mode::spiral
                    ? manifold::kSpiralBodyLevel * chordNorm *
                          manifold::spiralBank(static_cast<double>(sc.note), at.spiralPos,
                                               manifold::ratioSemitones(sc.params),
                                               std::log2(static_cast<double>(sc.params[ParamId::bellCenter])),
                                               static_cast<double>(sc.params[ParamId::bellWidth]))
                              .rmsNorm
                    : manifold::kMobiusBodyLevel;
            if (line.hz > manifold::kSpiralMinHz * 1.01)
                CHECK(bell * norm == Approx(line.level).epsilon(1e-6));
        }
    }
    std::printf("[truth] bell: %d partials, worst %.4f dB (tolerance 0.1 dB)\n", measured, worst);
    CHECK(measured >= 15);
}

TEST_CASE("Truth: the Risset gate's gain over the bar is rissetGate's shape", "[truth][gate]") {
    // One 440 Hz line (Copedent, every voice on the root), the gate at 100% and 55%, a 1-bar loop at 30 BPM. The
    // envelope read by quadrature demodulation over 25 ms (exactly 11 cycles), against rissetGate at that moment, both
    // relative to their largest. Tolerance: 0.01 of the largest (the window's smoothing is 0.002 at most at the
    // gate's fastest, 2 pulses a second).
    double worst = 0.0;
    for (const float amount : {1.0f, 0.55f}) {
        auto p = measuring(tg::Mode::copedent);
        p.set(ParamId::loopBars, 1.0f); // 1 bar: 8 s at 30 BPM
        p.set(ParamId::rissetGate, amount);
        p.set(ParamId::gravity, 0.0f);
        p.set(ParamId::subCutoff, 45.0f);
        tg::SceneMatrix unison{};
        auto engine = std::make_unique<tg::Engine>();
        engine->prepare(kSr, 128, 4);
        engine->setRoutes({});
        engine->setSceneMatrix(unison);
        const auto r = render(*engine, p, 69, 30.0, 0.5, 8.0);
        // The gate acts after the oversampled shaper: only the limiter's lookahead delays it.
        hba::dsp::Oversampler os;
        os.prepare(engine->oversamplingFactor());
        const int gateLatency = r.latency - os.latencySamples();
        const int win = 1200; // 11 cycles of 440 Hz
        std::vector<double> measured, expected;
        for (int start = 0; start + win < static_cast<int>(r.left.size()); start += win) {
            // The gate starts each bar afresh (its pulse train jumps at the wrap): skip a window the wrap falls in.
            const auto cyclesAt = [&](int sample) {
                return (r.startPpq + static_cast<double>(sample - gateLatency) * r.bpm / 60.0 / kSr) /
                       manifold::loopBeats(p);
            };
            if (std::floor(cyclesAt(start)) != std::floor(cyclesAt(start + win)))
                continue;
            std::complex<double> iq{};
            for (int i = 0; i < win; ++i) {
                const double t = static_cast<double>(start + i);
                iq += r.left[static_cast<std::size_t>(start + i)] * std::polar(1.0, -kTwoPi * 440.0 * t / kSr);
            }
            measured.push_back(std::abs(iq));
            const double centreEngine = static_cast<double>(start + win / 2 - gateLatency);
            const double ppq = r.startPpq + centreEngine * r.bpm / 60.0 / kSr;
            expected.push_back(manifold::rissetGate(p, ppq / manifold::loopBeats(p)));
        }
        const double mMax = *std::max_element(measured.begin(), measured.end());
        const double eMax = *std::max_element(expected.begin(), expected.end());
        for (std::size_t i = 0; i < measured.size(); ++i) {
            const double err = std::abs(measured[i] / mMax - expected[i] / eMax);
            CAPTURE(i, measured[i] / mMax, expected[i] / eMax);
            CHECK(err < 0.01);
            worst = std::max(worst, err);
        }
        // The gate's floor at full: 0.12 of open.
        if (amount == 1.0f)
            CHECK(*std::min_element(expected.begin(), expected.end()) / eMax == Approx(0.12).margin(0.01));
    }
    std::printf("[truth] gate: worst %.5f of the largest (tolerance 0.01)\n", worst);
}

TEST_CASE("Truth: each filter mode's response is filterResponse, at every rate", "[truth][filter]") {
    // The engine's own filter channel (tg::FilterChannel, as Engine runs it), driven small (its limiters at unity
    // slope) and measured from its impulse response (hba::dsp::probe), against manifold::filterResponse. Two
    // channels play opposite impulses and half their difference is kept: the ladder's noise, seeded alike in both,
    // cancels. Tolerance: 0.05 dB in magnitude
    // (where the response is above -60 dB) and 1 degree in phase (above -30 dB). Resonance up to 70%: VariSlope rings
    // on its own from about 72% and the Post-P1 ladder from 88% (their loops' gain passes 1), which no linear
    // response describes.
    double worstDb = 0.0, worstDeg = 0.0, longest = 0.0;
    int points = 0;
    constexpr double kImpulseLimit = 30.0;
    for (const double sr : {44100.0, 48000.0, 96000.0}) {
        const auto hilbertAtRate = hba::dsp::HilbertCoefs::make(sr);
        for (int mode = 0; mode < tg::kFilterModeCount; ++mode) {
            if (static_cast<tg::FilterMode>(mode) == tg::FilterMode::freqShift)
                continue;
            for (const double cutoff : {150.0, 1000.0, 6000.0, 15000.0}) {
                for (const double res : {0.0, 0.4, 0.7}) {
                    const auto c = manifold::filterCoefs(mode, cutoff, res, 0.4, sr);
                    tg::FilterChannel channel, twin;
                    channel.reset(0x5A170001u);
                    twin.reset(0x5A170001u);
                    // The ladder seeds -84 dBFS of noise: drive it at 0.01; the others at 0.001.
                    const double level = c.mode == tg::FilterMode::postPole1 ? 0.01 : 0.001;
                    const auto impulse = hba::dsp::probe::impulseResponse(
                        [&](double x) {
                            return (channel.process(c, x * level, 1.0, hilbertAtRate) -
                                    twin.process(c, -x * level, 1.0, hilbertAtRate)) /
                                   (2.0 * level);
                        },
                        sr, kImpulseLimit);
                    {
                        INFO("mode " << mode << " at " << sr << " Hz, cutoff " << cutoff << " Hz, res " << res
                                     << " still rings after " << kImpulseLimit
                                     << " s: raise kImpulseLimit, or measure this setting with sines");
                        REQUIRE(impulse.diedAway);
                    }
                    longest = std::max(longest, impulse.seconds());
                    for (double hz = 30.0; hz < 0.45 * sr; hz *= 1.9) {
                        const auto measured = impulse.responseAt(hz);
                        const auto drawn = manifold::filterResponse(c, hz, sr);
                        const double drawnDb = hba::dsp::probe::toDb(std::abs(drawn));
                        if (drawnDb < -60.0)
                            continue;
                        const double errDb = std::abs(hba::dsp::probe::toDb(std::abs(measured)) - drawnDb);
                        CAPTURE(sr, mode, cutoff, res, hz, drawnDb);
                        CHECK(errDb < 0.05);
                        worstDb = std::max(worstDb, errDb);
                        if (drawnDb > -30.0) {
                            double errDeg = std::abs(std::arg(measured / drawn)) * 180.0 / std::numbers::pi;
                            CHECK(errDeg < 1.0);
                            worstDeg = std::max(worstDeg, errDeg);
                        }
                        ++points;
                    }
                }
            }
        }
    }
    std::printf("[truth] filter: %d points, worst %.4f dB, %.4f deg (tolerance 0.05 dB, 1 deg); longest impulse "
                "%.2f s\n",
                points, worstDb, worstDeg, longest);
}

TEST_CASE("Truth: FreqShift moves a tone by filterShiftHz, the channels opposite ways", "[truth][filter]") {
    // Tolerance: 0.05 Hz (each output measured over 1 s). Resonance 0, so the shifter's feedback adds no copies. The
    // 60 Hz tone goes past 0 Hz one way at every shift.
    double worst = 0.0;
    const auto hilbert = hba::dsp::HilbertCoefs::make(kSr);
    for (const double cutoff : {200.0, 800.0, 3000.0, 12000.0}) {
        const auto c = manifold::filterCoefs(static_cast<int>(tg::FilterMode::freqShift), cutoff, 0.0, 0.0, kSr);
        for (const double tone : {60.0, 1500.0}) {
            for (const double sign : {1.0, -1.0}) {
                tg::FilterChannel channel;
                channel.reset(1u);
                std::vector<double> y;
                for (int i = 0; i < static_cast<int>(1.5 * kSr); ++i)
                    y.push_back(channel.process(c, 0.1 * std::sin(kTwoPi * tone * static_cast<double>(i) / kSr), sign,
                                                hilbert));
                const double expected = manifold::shiftedHz(tone, sign * manifold::filterShiftHz(cutoff));
                const double got = peakHz(y, static_cast<int>(0.5 * kSr), static_cast<int>(kSr), expected, 4.0);
                CAPTURE(cutoff, tone, sign, expected, got);
                CHECK(expected > 0.0);
                CHECK(std::abs(got - expected) < 0.05);
                worst = std::max(worst, std::abs(got - expected));
            }
        }
    }
    std::printf("[truth] freq shift: worst %.4f Hz (tolerance 0.05 Hz)\n", worst);
}

TEST_CASE("Truth: the crossover is crossoverResponse", "[truth][crossover]") {
    // The engine's LR4s at Sub X-Over against manifold::crossoverResponse. Tolerance 0.05 dB (above -60 dB), 1 degree.
    double worstDb = 0.0, worstDeg = 0.0;
    for (const float xover : {45.0f, 84.0f, 120.0f}) {
        auto p = tg::Params::defaults();
        p.set(ParamId::subCutoff, xover);
        const auto c = hba::dsp::butterworth(static_cast<double>(xover), kSr);
        for (double hz = 12.0; hz < 20000.0; hz *= 1.6) {
            hba::dsp::Lr4Lowpass lo;
            hba::dsp::Lr4Highpass hi;
            const auto mLo = hba::dsp::probe::responseAt([&](double x) { return lo.process(c, x); }, hz, kSr, 0.5);
            const auto mHi = hba::dsp::probe::responseAt([&](double x) { return hi.process(c, x); }, hz, kSr, 0.5);
            const auto drawn = manifold::crossoverResponse(p, hz, kSr);
            for (const auto& [m, d] : {std::pair{mLo, drawn.low}, std::pair{mHi, drawn.high}}) {
                const double dDb = hba::dsp::probe::toDb(std::abs(d));
                if (dDb < -60.0)
                    continue;
                const double errDb = std::abs(hba::dsp::probe::toDb(std::abs(m)) - dDb);
                const double errDeg = std::abs(std::arg(m / d)) * 180.0 / std::numbers::pi;
                CAPTURE(xover, hz, dDb);
                CHECK(errDb < 0.05);
                CHECK(errDeg < 1.0);
                worstDb = std::max(worstDb, errDb);
                worstDeg = std::max(worstDeg, errDeg);
            }
        }
    }
    std::printf("[truth] crossover: worst %.5f dB, %.4f deg (tolerance 0.05 dB, 1 deg)\n", worstDb, worstDeg);
}

TEST_CASE("Truth: the drive stage's static transfer is driveTransfer", "[truth][drive]") {
    // DC steps through the engine's shaper (manifold::driveSample on hba::dsp::MultiShaperAdaa2, as the engine calls it
    // per oversampled sample), settled, against manifold::driveTransfer: every model, drive 0..100%. Tolerance 1e-9.
    // Then through the whole oversampled stage (the engine's Oversampler round it): tolerance 1e-4 (the half-band
    // filters' DC gain and the stage's float buffer), away from Digital Wrap's and the folds' jumps, where a float's
    // rounding decides which side a level lands.
    double worst = 0.0, worstOs = 0.0;
    for (int model = 0; model < 11; ++model) {
        for (const float drive : {0.0f, 0.003f, 0.2f, 0.5f, 0.85f, 1.0f}) {
            auto p = tg::Params::defaults();
            p.set(ParamId::driveModel, static_cast<float>(model));
            p.set(ParamId::drive, drive);
            const auto stage = manifold::driveStage(model, static_cast<double>(drive));
            for (double x = -1.25; x <= 1.25; x += 0.05) {
                hba::dsp::MultiShaperAdaa2 shaper;
                shaper.reset();
                double y = 0.0;
                for (int i = 0; i < 6; ++i)
                    y = manifold::driveSample(shaper, stage, x);
                const double drawn = manifold::driveTransfer(p, x);
                CAPTURE(model, drive, x, y, drawn);
                CHECK(std::abs(y - drawn) < 1e-9);
                worst = std::max(worst, std::abs(y - drawn));

                hba::dsp::Oversampler os;
                os.prepare(4);
                os.reset();
                hba::dsp::MultiShaperAdaa2 osShaper;
                osShaper.reset();
                double out = 0.0;
                for (int i = 0; i < 400; ++i) {
                    std::array<float, 8> up{};
                    os.up(static_cast<float>(x), up.data());
                    for (int s = 0; s < 4; ++s)
                        up[static_cast<std::size_t>(s)] = static_cast<float>(manifold::driveSample(
                            osShaper, stage, static_cast<double>(up[static_cast<std::size_t>(s)])));
                    out = static_cast<double>(os.down(up.data()));
                }
                const bool jump =
                    std::abs(manifold::driveTransfer(p, x + 1e-5) - manifold::driveTransfer(p, x - 1e-5)) > 1e-2;
                if (!jump) {
                    CHECK(std::abs(out - drawn) < 1e-4);
                    worstOs = std::max(worstOs, std::abs(out - drawn));
                }
            }
        }
    }
    std::printf("[truth] drive: worst %.2e at the shaper, %.2e through the oversampled stage (tolerances 1e-9, 1e-4)\n",
                worst, worstOs);
}

TEST_CASE("Truth: telemetry reports every value as played, as the formulas compute them", "[truth][played]") {
    // A Spiral note with the default patch's routes, three macros up and the mod wheel and pressure moving it, Mod 1
    // on Bell Center at a dotted, swung, sped-up length, and the gate on. Checked at many block ends:
    // - each source and each route's send against the core's (exact to float rounding);
    // - every unsmoothed destination against applySums of the reported sources (relative 1e-5), the smoothed ones
    //   (Filter, Drive, Space, Bell Center) once still (1e-4);
    // - each modulator's phase against laneTimePhase of the time and clock it reports, and its send (1e-6);
    // - Spiral's bank (positions, bell weights, effective bell) against spiralBank (1e-5), the gate's gain against
    //   rissetGate (1e-6), and the loop against loopSeconds (Spiral moves one step in exactly that long).
    auto p = tg::Params::defaults();
    p.set(ParamId::mode, 0.0f);
    p.set(ParamId::rissetGate, 0.6f);
    p.set(ParamId::macro1, 0.4f);
    p.set(ParamId::macro3, 0.7f);
    p.set(ParamId::macro8, 1.0f);
    p.set(tg::modParam(0, tg::ModField::shape), static_cast<float>(tg::ModShape::sine));
    p.set(tg::modParam(0, tg::ModField::rate), 6.0f);  // 1/2
    p.set(tg::modParam(0, tg::ModField::feel), 1.0f);  // dotted
    p.set(tg::modParam(0, tg::ModField::speed), 1.4f); // plays x1.5
    p.set(tg::modParam(0, tg::ModField::swing), 0.62f);
    p.set(tg::modParam(0, tg::ModField::phase), 90.0f);
    auto routes = tg::defaultRoutes();
    routes[0] = tg::makeRoute(tg::ModSource::mod1, ParamId::bellCenter, 0.35f);
    routes[1] = {}; // Mod 2 runs but moves nothing, so the smoothed filter settles
    const auto curves = tg::defaultModCurves();

    auto engine = std::make_unique<tg::Engine>();
    engine->prepare(kSr, 256, 2);
    engine->setRoutes(routes);
    engine->setModCurves(curves);
    engine->noteOn(41, 0.8f);
    engine->setModWheel(0.3f);
    engine->setAftertouch(0.5f);
    constexpr double bpm = 140.0;
    std::vector<float> l(256), r(256);
    double ppq = 0.0;
    double worstPlayed = 0.0, worstPhase = 0.0;
    for (int b = 0; b < 400; ++b) {
        const int n = b % 3 == 0 ? 256 : 97 + b % 5;
        engine->process(p, {bpm, ppq, true}, l.data(), r.data(), n);
        ppq += static_cast<double>(n) * bpm / 60.0 / kSr;
        if (b < 40)
            continue;
        const auto& t = engine->telemetry();
        tg::ModSourceValues sources{};
        for (std::size_t s = 0; s < sources.size(); ++s)
            sources[s] = static_cast<double>(t.source[s]);
        CHECK(t.source[static_cast<std::size_t>(tg::ModSource::velocity)] == Approx(0.8f));
        CHECK(t.source[static_cast<std::size_t>(tg::ModSource::macro3)] == 0.7f);
        CHECK(t.source[static_cast<std::size_t>(tg::ModSource::wheel)] == 0.3f);
        std::array<float, tg::kModSlotCount> sends{};
        const auto sums = tg::modSums(routes, sources, sends);
        for (std::size_t s = 0; s < sends.size(); ++s)
            CHECK(t.route[s] == Approx(sends[s]).margin(1e-6));
        const auto expected = tg::applySums(p, sums);
        for (const auto& info : tg::kModDests) {
            if (info.scale == tg::ModScale::wrap || info.param == ParamId::morph ||
                (info.param >= ParamId::mod1Speed && info.param <= ParamId::mod4Speed))
                continue;
            const bool smoothed = info.param == ParamId::filterHz || info.param == ParamId::drive ||
                                  info.param == ParamId::space || info.param == ParamId::bellCenter;
            const double e = static_cast<double>(expected[info.param]);
            const double got = static_cast<double>(t.played[static_cast<std::size_t>(info.param)]);
            const double rel = std::abs(got - e) / std::max(1e-3, std::abs(e));
            CAPTURE(tg::spec(info.param).key, got, e);
            if (!smoothed) {
                CHECK(rel < 1e-5);
                worstPlayed = std::max(worstPlayed, rel);
            } else if (info.param != ParamId::bellCenter) { // the bell moves with Mod 1 all the time
                CHECK(rel < 1e-4);
            }
        }
        // Speed plays in its steps.
        CHECK(t.played[static_cast<std::size_t>(ParamId::mod1Speed)] == 1.5f);
        // The modulators: what they report they played is what their timing plays.
        for (int m = 0; m < tg::kModCount; ++m) {
            const auto mi = static_cast<std::size_t>(m);
            if (!p.flag(tg::modParam(m, tg::ModField::on)))
                continue;
            hba::dsp::LaneClock clock;
            clock.hostPpq = clock.notePpq = t.modClock[mi];
            clock.freeSec = clock.noteSec = t.modClock[mi];
            const double phase = hba::dsp::laneTimePhase(t.modTime[mi], clock);
            const double err = std::abs(phase - static_cast<double>(t.modPhase[mi]));
            CHECK(std::min(err, 1.0 - err) < 1e-6);
            worstPhase = std::max(worstPhase, std::min(err, 1.0 - err));
            CHECK(static_cast<double>(t.modValue[mi]) == Approx(tg::modSend(p, curves, m, clock)).margin(1e-6));
        }
        // Spiral's bank and the gate, as drawn.
        const auto played = [&t] {
            tg::Params out;
            out.values = t.played;
            return out;
        }();
        const auto bank = manifold::spiralBank(static_cast<double>(t.rootMidi), static_cast<double>(t.spiralPos),
                                               manifold::ratioSemitones(played),
                                               std::log2(static_cast<double>(played[ParamId::bellCenter])),
                                               static_cast<double>(played[ParamId::bellWidth]));
        for (std::size_t k = 0; k < bank.u.size(); ++k) {
            CHECK(t.spiralPartialU[k] == Approx(bank.u[k]).margin(1e-4));
            CHECK(t.spiralPartialGain[k] == Approx(bank.bell[k]).margin(1e-5));
        }
        CHECK(t.effectiveBellHz == Approx(std::exp2(bank.effBellLog2)).epsilon(1e-5));
        CHECK(static_cast<double>(t.gateLevel) ==
              Approx(manifold::rissetGate(played, static_cast<double>(t.barPhase))).margin(1e-5));
    }
    std::printf("[truth] played: worst %.2e relative (tolerance 1e-5), modulator phase worst %.2e (tolerance 1e-6)\n",
                worstPlayed, worstPhase);

    // The loop: Spiral's position moves exactly one step per loopSeconds.
    auto e2 = std::make_unique<tg::Engine>();
    e2->prepare(kSr, 256, 2);
    e2->setRoutes({});
    e2->noteOn(41, 0.8f);
    auto q = tg::Params::defaults();
    q.set(ParamId::loopBars, 1.0f);
    const auto samples = static_cast<int>(std::lround(manifold::loopSeconds(q, bpm) * kSr));
    e2->process(q, {bpm, 0.0, true}, l.data(), r.data(), 1);
    const float before = e2->telemetry().spiralPos;
    for (int done = 0; done < samples;) {
        const int n = std::min(256, samples - done);
        e2->process(q, {bpm, static_cast<double>(1 + done) * bpm / 60.0 / kSr, true}, l.data(), r.data(), n);
        done += n;
    }
    CHECK(e2->telemetry().spiralPos - before == Approx(1.0).margin(1e-4));
}

TEST_CASE("Truth: Copedent's and Mobius' voices settle where chordPitches puts them", "[truth][played]") {
    // The voices as played (after their ramps and 2.2 ms smoothing) once still, against chordPitches at the reported
    // morph position, Mobius' whole turns added. Tolerance 0.001 semitone.
    for (const auto mode : {tg::Mode::copedent, tg::Mode::mobius}) {
        auto p = tg::Params::defaults();
        p.set(ParamId::mode, static_cast<float>(mode));
        p.set(ParamId::voicingPack, mode == tg::Mode::mobius ? 6.0f : 2.0f);
        p.set(ParamId::morph, 0.55f);
        p.set(ParamId::morphAuto, 0.0f);
        p.set(ParamId::gravity, 0.7f);
        const auto matrix = tg::matrixForPack(p.choice(ParamId::voicingPack));
        auto engine = std::make_unique<tg::Engine>();
        engine->prepare(kSr, 256, 2);
        engine->setRoutes({});
        engine->setSceneMatrix(matrix);
        engine->noteOn(45, 0.9f);
        std::vector<float> l(256), r(256);
        for (int b = 0; b < 200; ++b)
            engine->process(p, {120.0, static_cast<double>(b) * 256.0 * 2.0 / kSr, true}, l.data(), r.data(), 256);
        const auto& t = engine->telemetry();
        tg::Params played;
        played.values = t.played;
        const auto eval =
            manifold::chordPitches(played, matrix, static_cast<double>(t.rootMidi), static_cast<double>(t.morphPos));
        for (int v = 0; v < tg::kVoiceCount; ++v)
            CHECK(t.voicePitches[static_cast<std::size_t>(v)] ==
                  Approx(eval.pitches[static_cast<std::size_t>(v)] + 12.0 * t.mobiusCycle).margin(1e-3));
    }
}
