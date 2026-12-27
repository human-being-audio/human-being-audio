// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What Resolvent does to sound, measured. Each test renders through the engine the way the plug-in bounces
// (renderOffline: a fresh engine, its latency removed) and reads the result with a windowed DFT at the exact
// frequency it asks about, so a sine's amplitude reads as itself.
#include "cn/engine.h"

#include <hba/dsp/limiter.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>
#include <memory>
#include <random>
#include <vector>

using namespace cn;
using Catch::Approx;

namespace {

constexpr double kSr = 48000.0;
constexpr double kBpm = 120.0;
constexpr double kTwoPi = 6.283185307179586;

int frames(double seconds, double sr = kSr) { return static_cast<int>(std::lround(seconds * sr)); }

// Everything that changes the sound off, so a test turns on only what it measures.
Params neutral() {
    Params p = Params::defaults();
    p[ParamId::morph] = 0.0f;
    p[ParamId::glide] = 0.0f;
    p[ParamId::echo] = 0.0f;
    p[ParamId::tilt] = 0.0f;
    p[ParamId::width] = 1.0f;
    p[ParamId::mix] = 1.0f;
    p[ParamId::outputGain] = 0.0f;
    p[ParamId::limit] = 0.0f;
    p[ParamId::follow] = 0.0f;
    return p;
}

// A Notes target: the set's index in choices::notes and the root's pitch class.
Params toward(Params p, int notes, int root) {
    p[ParamId::target] = 0.0f;
    p[ParamId::notes] = static_cast<float>(notes);
    p[ParamId::root] = static_cast<float>(root);
    return p;
}
constexpr int kMinor = 3;
constexpr int kMajor = 2;
constexpr int kA = 9;

struct Stereo {
    std::vector<float> l, r;
};

Stereo silence(int n) {
    return {std::vector<float>(static_cast<std::size_t>(n)), std::vector<float>(static_cast<std::size_t>(n))};
}

void addSine(Stereo& s, double hz, double amp, int from = 0, int to = -1, double sr = kSr) {
    const int end = to < 0 ? static_cast<int>(s.l.size()) : to;
    for (int i = from; i < end; ++i) {
        const auto v = static_cast<float>(amp * std::sin(kTwoPi * hz * (i - from) / sr));
        s.l[static_cast<std::size_t>(i)] += v;
        s.r[static_cast<std::size_t>(i)] += v;
    }
}

// A Hann-shaped tone burst `len` long starting at `from`.
void addBurst(Stereo& s, double hz, double amp, int from, int len, double sr = kSr) {
    for (int i = 0; i < len; ++i) {
        const double w = 0.5 - 0.5 * std::cos(kTwoPi * i / len);
        const auto v = static_cast<float>(amp * w * std::sin(kTwoPi * hz * i / sr));
        s.l[static_cast<std::size_t>(from + i)] += v;
        s.r[static_cast<std::size_t>(from + i)] += v;
    }
}

void addNoise(Stereo& s, double amp, unsigned seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> u(-1.0f, 1.0f);
    for (std::size_t i = 0; i < s.l.size(); ++i) {
        s.l[i] += static_cast<float>(amp) * u(rng);
        s.r[i] += static_cast<float>(amp) * u(rng);
    }
}

Stereo render(const Params& p, const Stereo& in, double tailSeconds = 0.0, double sr = kSr, const Stereo* sc = nullptr,
              const std::vector<RenderNote>& notes = {}) {
    Stereo out;
    renderOffline(p, ModRoutes{}, defaultModCurves(), sr, kBpm, in.l, in.r, sc ? &sc->l : nullptr,
                  sc ? &sc->r : nullptr, notes, frames(tailSeconds, sr), out.l, out.r);
    return out;
}

// The amplitude of a sine at `hz` in x[start, start + len): a Hann-windowed DFT taken at that exact frequency.
double amplitudeAt(const std::vector<float>& x, int start, int len, double hz, double sr = kSr) {
    std::complex<double> sum{};
    double wsum = 0.0;
    for (int i = 0; i < len; ++i) {
        const double w = 0.5 - 0.5 * std::cos(kTwoPi * (i + 0.5) / len);
        const double ph = kTwoPi * hz * i / sr;
        sum += w * static_cast<double>(x[static_cast<std::size_t>(start + i)]) *
               std::complex<double>(std::cos(ph), -std::sin(ph));
        wsum += w;
    }
    return 2.0 * std::abs(sum) / wsum;
}

double db(double gain) { return 20.0 * std::log10(std::max(gain, 1.0e-12)); }

double rms(const std::vector<float>& x, int start, int len) {
    double e = 0.0;
    for (int i = start; i < start + len; ++i)
        e += static_cast<double>(x[static_cast<std::size_t>(i)]) * x[static_cast<std::size_t>(i)];
    return std::sqrt(e / std::max(len, 1));
}

double peak(const std::vector<float>& x, int start, int len) {
    float top = 0.0f;
    for (int i = std::max(start, 0); i < std::min(start + len, static_cast<int>(x.size())); ++i)
        top = std::max(top, std::abs(x[static_cast<std::size_t>(i)]));
    return static_cast<double>(top);
}

// Energy in [lowHz, highHz) of x[start, start + n) with a Hann window: the band's power, for comparing spectra.
double bandPower(const std::vector<float>& x, int start, int n, double lowHz, double highHz, double sr = kSr) {
    double total = 0.0;
    const int k0 = static_cast<int>(std::ceil(lowHz * n / sr));
    const int k1 = static_cast<int>(std::floor(highHz * n / sr));
    std::vector<double> w(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i)
        w[static_cast<std::size_t>(i)] =
            (0.5 - 0.5 * std::cos(kTwoPi * i / n)) * x[static_cast<std::size_t>(start + i)];
    for (int k = k0; k <= k1; ++k) {
        std::complex<double> s{};
        for (int i = 0; i < n; ++i)
            s += w[static_cast<std::size_t>(i)] * std::polar(1.0, -kTwoPi * k * i / n);
        total += std::norm(s);
    }
    return total;
}

} // namespace

TEST_CASE("At Morph 0 the engine is its latency and nothing else, at every rate", "[engine]") {
    for (const double sr : {44100.0, 48000.0, 96000.0}) {
        INFO("rate " << sr);
        const int n = frames(1.5, sr);
        Stereo in = silence(n);
        addNoise(in, 0.25, 7);
        addSine(in, 97.0, 0.3, 0, -1, sr);
        addSine(in, 1234.5, 0.2, 0, -1, sr);
        for (int i = frames(0.7, sr); i < frames(0.7, sr) + 8; ++i)
            in.l[static_cast<std::size_t>(i)] += 0.2f;
        Params p = toward(neutral(), kMinor, kA);
        const auto out = render(p, in, 0.0, sr);
        double worst = 0.0;
        for (int i = 0; i < n; ++i) {
            worst = std::max(worst, std::abs(static_cast<double>(out.l[static_cast<std::size_t>(i)]) -
                                             in.l[static_cast<std::size_t>(i)]));
            worst = std::max(worst, std::abs(static_cast<double>(out.r[static_cast<std::size_t>(i)]) -
                                             in.r[static_cast<std::size_t>(i)]));
        }
        CHECK(db(worst) < -110.0);
    }
}

TEST_CASE("The analysis window is the latency: 4096 at 48 kHz, doubling with the rate", "[engine]") {
    Engine e;
    for (const double sr : {44100.0, 48000.0, 96000.0, 192000.0}) {
        e.prepare(sr, 512);
        CHECK(e.fftSize() == law::fftSizeFor(sr));
        CHECK(e.latencySamples() >= e.fftSize());
        CHECK(e.latencySamples() <= e.fftSize() + frames(0.003, sr)); // and the limiter's lookahead
    }
}

TEST_CASE("A lone partial goes where the law shares it out, its energy kept", "[engine]") {
    // The Glide page's map draws sharesOf: here each share is heard at its own pitch with its part of the energy.
    Params p = toward(neutral(), kMinor, kA);
    p[ParamId::morph] = 1.0f;
    p[ParamId::reach] = 1.5f;
    law::Tones tones;
    law::targetTones(p, law::Held{}, 0.0, std::min(0.46 * kSr, 20000.0), tones);
    for (const double hz : {150.0, 233.0, 452.0, 700.0, 1900.0, 5100.0}) {
        INFO("partial at " << hz << " Hz");
        Stereo in = silence(frames(2.0));
        addSine(in, hz, 0.25);
        const auto out = render(p, in);
        const int at = frames(1.0);
        const int len = frames(0.8);
        const auto shares = law::sharesOf(hz, tones, 1.5);
        double heard = 0.0;
        for (int s = 0; s < shares.count; ++s) {
            const auto& sh = shares.share[static_cast<std::size_t>(s)];
            const double amp = amplitudeAt(out.l, at, len, static_cast<double>(sh.hz));
            INFO("energy " << sh.energy << " to " << sh.hz << " Hz heard at " << (amp * amp) / (0.25 * 0.25));
            CHECK((amp * amp) / (0.25 * 0.25) == Approx(static_cast<double>(sh.energy)).margin(0.03));
            heard += amp * amp;
        }
        CHECK(db(std::sqrt(heard) / 0.25) == Approx(0.0).margin(0.25));
    }
}

TEST_CASE("A chord off the key snaps onto it", "[engine]") {
    // C# E G# against A major's A C# E: the G# goes to A, the rest stay.
    Params p = toward(neutral(), kMajor, kA);
    p[ParamId::morph] = 1.0f;
    p[ParamId::reach] = 1.5f;
    Stereo in = silence(frames(2.0));
    const double cs = 277.18, e = 329.63, gs = 415.30, a = 440.0;
    for (const double hz : {cs, e, gs})
        addSine(in, hz, 0.15);
    const auto out = render(p, in);
    const int at = frames(1.0), len = frames(0.6);
    CHECK(db(amplitudeAt(out.l, at, len, cs) / 0.15) > -1.0);
    CHECK(db(amplitudeAt(out.l, at, len, e) / 0.15) > -1.0);
    CHECK(db(amplitudeAt(out.l, at, len, a) / 0.15) > -1.5);
    CHECK(db(amplitudeAt(out.l, at, len, gs) / 0.15) < -24.0);
}

TEST_CASE("What is not a partial stays: noise keeps its spectrum through a full move", "[engine]") {
    Params p = toward(neutral(), kMinor, kA);
    p[ParamId::morph] = 1.0f;
    Stereo in = silence(frames(2.0));
    addNoise(in, 0.3, 11);
    const auto out = render(p, in);
    const int at = frames(1.0), n = 8192;
    for (const auto& [lo, hi] : {std::pair{200.0, 400.0}, {800.0, 1600.0}, {3000.0, 6000.0}, {9000.0, 16000.0}}) {
        const double change = 10.0 * std::log10(bandPower(out.l, at, n, lo, hi) / bandPower(in.l, at, n, lo, hi));
        INFO(lo << "-" << hi << " Hz changed " << change << " dB");
        CHECK(std::abs(change) < 1.0);
    }
}

TEST_CASE("Moving a chord raises no floor between its tones", "[engine]") {
    Params p = toward(neutral(), kMinor, kA);
    p[ParamId::morph] = 1.0f;
    Stereo in = silence(frames(2.0));
    addNoise(in, 0.001, 3);
    for (const double hz : {262.0, 330.0, 392.0, 523.0})
        addSine(in, hz, 0.12);
    const auto out = render(p, in);
    const int at = frames(1.0), n = 8192;
    // 2.5-5 kHz holds only the noise, in and out.
    const double change =
        10.0 * std::log10(bandPower(out.l, at, n, 2500.0, 5000.0) / bandPower(in.l, at, n, 2500.0, 5000.0));
    INFO("floor changed " << change << " dB");
    CHECK(change < 1.5);
}

TEST_CASE("A hit's onset is not smeared ahead of itself", "[engine]") {
    // A kick-like hit after silence, with a held chord to move: what reaches the output before the hit is quiet.
    Params p = toward(neutral(), kMinor, kA);
    p[ParamId::morph] = 1.0f;
    Stereo in = silence(frames(2.0));
    const int hit = frames(1.0);
    for (int i = 0; i < frames(0.15); ++i) {
        const double t = i / kSr;
        const auto v = static_cast<float>(0.8 * std::exp(-t / 0.04) *
                                          std::sin(kTwoPi * (55.0 * t + 90.0 * 0.01 * (1.0 - std::exp(-t / 0.01)))));
        in.l[static_cast<std::size_t>(hit + i)] += v;
        in.r[static_cast<std::size_t>(hit + i)] += v;
    }
    addNoise(in, 0.0, 1);
    const auto out = render(p, in);
    const double before = peak(out.l, hit - frames(0.08), frames(0.075));
    const double after = peak(out.l, hit, frames(0.05));
    INFO("before " << db(before) << " dB, after " << db(after) << " dB");
    CHECK(db(before / after) < -40.0);
}

TEST_CASE("Below the guard nothing moves", "[engine]") {
    Params p = toward(neutral(), kMinor, kA);
    p[ParamId::morph] = 1.0f;
    Stereo in = silence(frames(2.5));
    addSine(in, 51.0, 0.3);  // A1 (55 Hz) is the nearest tone
    addSine(in, 452.0, 0.2); // and A4 (440 Hz) for this one
    const int at = frames(0.8), len = frames(1.5);

    p[ParamId::guard] = 1.0f;
    p[ParamId::guardHz] = 110.0f;
    const auto guarded = render(p, in);
    CHECK(db(amplitudeAt(guarded.l, at, len, 51.0) / 0.3) == Approx(0.0).margin(0.02));
    CHECK(db(amplitudeAt(guarded.l, at, len, 55.0) / 0.3) < -50.0);
    CHECK(db(amplitudeAt(guarded.l, at, len, 452.0) / 0.2) < -20.0);

    p[ParamId::guard] = 0.0f;
    const auto open = render(p, in);
    CHECK(db(amplitudeAt(open.l, at, len, 55.0) / 0.3) > -1.0);
    CHECK(db(amplitudeAt(open.l, at, len, 51.0) / 0.3) < -20.0);
}

TEST_CASE("A partial just above the guard takes nothing from below it", "[engine]") {
    // A bass under the split with a partial a few bins above it: the partial's lobe starts at the split, and no
    // tone under the split draws it down.
    Params p = toward(neutral(), kMinor, kA);
    p[ParamId::morph] = 1.0f;
    p[ParamId::guard] = 1.0f;
    p[ParamId::guardHz] = 110.0f;
    const int at = frames(0.8), len = frames(1.5);
    for (const double bass : {82.0, 98.0}) {
        INFO("bass at " << bass << " Hz, a partial at 128 Hz");
        REQUIRE_FALSE(law::aboveGuard(bass, 110.0, kSr));
        Stereo in = silence(frames(2.5));
        addSine(in, bass, 0.3);
        addSine(in, 128.0, 0.4);
        const auto out = render(p, in);
        CHECK(db(amplitudeAt(out.l, at, len, bass) / 0.3) == Approx(0.0).margin(0.3));
        CHECK(db(amplitudeAt(out.l, at, len, 110.0) / 0.4) < -30.0); // A2 is under the split: not a target
    }
}

// Stack on an A major target with Reach narrow enough that A4 goes only to A: its voices are C#5 and E5.
Params stacked(float stack) {
    Params p = toward(neutral(), kMajor, kA);
    p[ParamId::morph] = 1.0f;
    p[ParamId::reach] = 0.5f;
    p[ParamId::stack] = stack;
    p[ParamId::voicing] = 0.0f; // Triad
    p[ParamId::stackRegister] = 1.0f;
    p[ParamId::spread] = 0.0f;
    p[ParamId::bloom] = 0.0f;
    p[ParamId::strum] = 0.0f;
    p[ParamId::drift] = 0.0f;
    p[ParamId::shade] = 0.0f;
    return p;
}
constexpr double kA4 = 440.0, kCs5 = 554.365, kE5 = 659.255;

TEST_CASE("Stack sings a partial at its chord's third and fifth, and keeps its level", "[engine]") {
    Stereo in = silence(frames(2.0));
    addSine(in, kA4, 0.25);
    const int at = frames(1.0), len = frames(0.8);
    for (const float stack : {0.25f, 0.5f, 0.75f}) {
        INFO("Stack " << stack);
        const auto out = render(stacked(stack), in);
        const double partial = law::stackPartialWeight(stack), voice = law::stackVoiceWeight(stack);
        const double whole = partial * partial + 2.0 * voice * voice;
        CHECK(db(amplitudeAt(out.l, at, len, kA4) / 0.25) == Approx(db(partial / std::sqrt(whole))).margin(0.3));
        for (const double hz : {kCs5, kE5})
            CHECK(db(amplitudeAt(out.l, at, len, hz) / 0.25) == Approx(db(voice / std::sqrt(whole))).margin(0.3));
        CHECK(db(rms(out.l, at, len) / (0.25 / std::sqrt(2.0))) == Approx(0.0).margin(0.25));
    }
}

TEST_CASE("Init's Spread opens the stereo image over both halves on a bass and a break", "[engine][macro]") {
    for (const auto loop : {AuditionLoop::bass, AuditionLoop::breakbeat}) {
        Stereo in;
        constexpr double bpm = 172.0;
        Engine::renderAuditionStem(loop, kSr, bpm, frames(8.0 * 60.0 / bpm), in.l, in.r);
        const auto sideToMidDb = [&](float spread) {
            auto p = Params::defaults();
            p[ParamId::macro3] = spread;
            Stereo out;
            renderOffline(p, defaultRoutes(), defaultModCurves(), kSr, bpm, in.l, in.r, nullptr, nullptr, {}, 0, out.l,
                          out.r);
            double mid = 0.0;
            double side = 0.0;
            for (std::size_t i = 0; i < out.l.size(); ++i) {
                const double sum = out.l[i] + out.r[i];
                const double difference = out.l[i] - out.r[i];
                mid += sum * sum;
                side += difference * difference;
            }
            REQUIRE(mid > 0.0);
            return db(std::sqrt(side / mid));
        };
        const double start = sideToMidDb(0.0f);
        const double half = sideToMidDb(0.5f);
        const double end = sideToMidDb(1.0f);
        CAPTURE(loop, start, half, end);
        CHECK(half > start + 1.0);
        CHECK(end > half + 1.0);
    }
}

TEST_CASE("At full Stack only the voices sound, and Spread puts the first left and the second right", "[engine]") {
    Params p = stacked(1.0f);
    p[ParamId::spread] = 1.0f;
    Stereo in = silence(frames(2.0));
    addSine(in, kA4, 0.25);
    const auto out = render(p, in);
    const int at = frames(1.0), len = frames(0.8);
    // Each voice has half the energy, all of it on its side: 0.25 / sqrt(2) * sqrt(2).
    CHECK(db(amplitudeAt(out.l, at, len, kCs5) / 0.25) == Approx(0.0).margin(0.3));
    CHECK(db(amplitudeAt(out.r, at, len, kE5) / 0.25) == Approx(0.0).margin(0.3));
    CHECK(db(amplitudeAt(out.r, at, len, kCs5) / 0.25) < -40.0);
    CHECK(db(amplitudeAt(out.l, at, len, kE5) / 0.25) < -40.0);
    CHECK(db(amplitudeAt(out.l, at, len, kA4) / 0.25) < -40.0);
}

TEST_CASE("A voice rises from its partial as the Stack page draws Bloom, and Strum brings the next in later",
          "[engine]") {
    const double t0 = 0.3;
    Stereo in = silence(frames(3.0));
    addSine(in, kA4, 0.25, frames(t0));
    {
        Params p = stacked(1.0f);
        p[ParamId::bloom] = 600.0f;
        const auto out = render(p, in);
        // The first voice's pitch, read as the loudest frequency below where the two voices part.
        for (const double after : {0.3, 0.6, 1.2}) {
            const double drawn = kA4 * std::exp2(4.0 * law::bloomRisen(after, 0.6) / 12.0);
            const int len = 4096, start = frames(t0 + after) - len / 2;
            double best = 0.0, bestHz = 0.0;
            for (double hz = 445.0; hz < 0.5 * (drawn + kA4 * std::exp2(7.0 * law::bloomRisen(after, 0.6) / 12.0));
                 hz += 0.5) {
                const double a = amplitudeAt(out.l, start, len, hz);
                if (a > best) {
                    best = a;
                    bestHz = hz;
                }
            }
            INFO(after << " s in: heard " << bestHz << " Hz, drawn " << drawn << " Hz");
            CHECK(12.0 * std::log2(bestHz / drawn) == Approx(0.0).margin(0.35));
        }
    }
    {
        Params p = stacked(1.0f);
        p[ParamId::strum] = 300.0f;
        const auto out = render(p, in);
        const double full = amplitudeAt(out.l, frames(2.0), frames(0.6), kE5);
        CHECK(db(full / 0.25) == Approx(db(1.0 / std::sqrt(2.0))).margin(0.3));
        // The second voice waits for Strum (0.3 s), then comes in.
        CHECK(db(amplitudeAt(out.l, frames(t0 + 0.05), frames(0.12), kE5) / full) < -24.0);
        CHECK(db(amplitudeAt(out.l, frames(t0 + 0.6), frames(0.3), kE5) / full) == Approx(0.0).margin(1.0));
        // The first does not wait.
        CHECK(db(amplitudeAt(out.l, frames(t0 + 0.1), frames(0.12), kCs5) / 0.25) > -6.0);
    }
}

TEST_CASE("Echo repeats at its note value, each Feedback quieter than the last", "[engine]") {
    Params p = neutral();
    p[ParamId::echo] = 0.5f;
    p[ParamId::echoTime] = 6.0f; // 1/4: 0.5 s at 120 BPM
    p[ParamId::feedback] = 0.5f;
    p[ParamId::resolve] = 0.0f;
    p[ParamId::climb] = 0.0f;
    p[ParamId::echoTilt] = 0.0f;
    p[ParamId::pingPong] = 0.0f;
    p[ParamId::duck] = 0.0f;
    Stereo in = silence(frames(3.5));
    const int at = frames(0.1), len = frames(0.08);
    addBurst(in, 1000.0, 0.5, at, len);
    const auto out = render(p, in);
    const double dry = amplitudeAt(out.l, at, len, 1000.0);
    CHECK(dry / 0.5 == Approx(0.75).margin(0.005)); // a Hann burst read through a Hann window: sum w^2 / sum w
    for (int k = 1; k <= 5; ++k) {
        const int t = at + frames(0.5 * k);
        const double heard = db(amplitudeAt(out.l, t, len, 1000.0) / dry);
        const double drawn = db(0.5) + (k - 1) * db(0.5);
        INFO("repeat " << k << " heard " << heard << " dB, drawn " << drawn << " dB");
        CHECK(heard == Approx(drawn).margin(0.25));
        // Nothing sounds between the repeats.
        CHECK(db(rms(out.l, t - frames(0.2), frames(0.1)) / 0.5) < -70.0);
    }
}

TEST_CASE("Ping-pong puts the first repeat left and the next right", "[engine]") {
    Params p = neutral();
    p[ParamId::echo] = 1.0f;
    p[ParamId::echoTime] = 6.0f;
    p[ParamId::feedback] = 0.5f;
    p[ParamId::resolve] = 0.0f;
    p[ParamId::echoTilt] = 0.0f;
    p[ParamId::pingPong] = 1.0f;
    Stereo in = silence(frames(2.0));
    const int at = frames(0.1), len = frames(0.08);
    addBurst(in, 1000.0, 0.5, at, len);
    const auto out = render(p, in);
    const auto side = [&](int k) {
        const int t = at + frames(0.5 * k);
        return db(amplitudeAt(out.l, t, len, 1000.0)) - db(amplitudeAt(out.r, t, len, 1000.0));
    };
    CHECK(side(1) > 40.0);
    CHECK(side(2) < -40.0);
    CHECK(side(3) > 40.0);
}

TEST_CASE("Climb raises each repeat by its interval; Echo Tilt darkens each pass by the drawn slope", "[engine]") {
    Params p = neutral();
    p[ParamId::echo] = 1.0f;
    p[ParamId::echoTime] = 6.0f;
    p[ParamId::feedback] = 0.7f;
    p[ParamId::resolve] = 0.0f;
    p[ParamId::guard] = 0.0f;
    p[ParamId::duck] = 0.0f;
    p[ParamId::pingPong] = 0.0f;
    const int at = frames(0.1), len = frames(0.08);

    SECTION("Climb") {
        p[ParamId::climb] = 7.0f;
        p[ParamId::echoTilt] = 0.0f;
        Stereo in = silence(frames(2.0));
        addBurst(in, 400.0, 0.5, at, len);
        const auto out = render(p, in);
        const double fifth = std::exp2(7.0 / 12.0);
        for (int k = 1; k <= 2; ++k) {
            const int t = at + frames(0.5 * k);
            const double up = amplitudeAt(out.l, t, len, 400.0 * std::pow(fifth, k));
            const double stay = amplitudeAt(out.l, t, len, 400.0 * std::pow(fifth, k - 1));
            INFO("repeat " << k << ": climbed " << db(up) << " dB, stayed " << db(stay) << " dB");
            CHECK(db(up / stay) > 30.0);
        }
    }
    SECTION("Echo Tilt") {
        p[ParamId::climb] = 0.0f;
        p[ParamId::echoTilt] = -6.0f;
        for (const double hz : {100.0, 1000.0, 10000.0}) {
            Stereo in = silence(frames(2.0));
            addBurst(in, hz, 0.5, at, len);
            const auto out = render(p, in);
            const double dry = amplitudeAt(out.l, at, len, hz);
            for (int k = 1; k <= 2; ++k) {
                const double heard = db(amplitudeAt(out.l, at + frames(0.5 * k), len, hz) / dry);
                const double drawn = db(0.7) * (k - 1) + db(1.0) + k * law::echoTiltDb(hz, -6.0);
                INFO(hz << " Hz repeat " << k << " heard " << heard << " drawn " << drawn);
                CHECK(heard == Approx(drawn).margin(0.3));
            }
        }
    }
}

TEST_CASE("The tail ends where tailSeconds says, and Hold rings on", "[engine]") {
    Params p = neutral();
    p[ParamId::echo] = 1.0f;
    p[ParamId::echoTime] = 3.0f; // 1/8
    p[ParamId::feedback] = 0.6f;
    p[ParamId::resolve] = 0.0f;
    p[ParamId::echoTilt] = 0.0f;
    Engine e;
    e.prepare(kSr, 512);
    Transport tr{kBpm, 0.0, true};
    std::vector<float> l(64, 0.0f), r(64, 0.0f);
    e.process(p, tr, l.data(), r.data(), 64); // the engine learns the tempo
    const double tail = e.tailSeconds(p, ModRoutes{});
    REQUIRE(std::isfinite(tail));

    Stereo in = silence(frames(0.2));
    addBurst(in, 1000.0, 1.0, 0, frames(0.1));
    const auto out = render(p, in, tail + 0.5);
    const int end = frames(0.2 + tail);
    INFO("tail " << tail << " s");
    CHECK(db(peak(out.l, end, frames(0.5))) < -90.0);
    CHECK(db(peak(out.l, end - frames(1.0), frames(0.5))) > -120.0);

    Params held = p;
    held[ParamId::hold] = 1.0f;
    CHECK(std::isinf(e.tailSeconds(held, ModRoutes{})));
}

TEST_CASE("Hold keeps the partials sounding at their pitch once the input stops", "[engine]") {
    Params p = toward(neutral(), kMinor, kA);
    p[ParamId::morph] = 0.0f;
    Engine e;
    e.prepare(kSr, 512);
    Transport tr{kBpm, 0.0, true};
    const int total = frames(3.0), on = frames(1.0), cut = frames(1.5);
    Stereo s = silence(total);
    addSine(s, 523.25, 0.3, 0, cut);
    constexpr int kBlock = 256;
    for (int pos = 0; pos < total; pos += kBlock) {
        p[ParamId::hold] = pos >= on ? 1.0f : 0.0f;
        e.process(p, tr, s.l.data() + pos, s.r.data() + pos, std::min(kBlock, total - pos));
    }
    const double during = amplitudeAt(s.l, frames(0.8), frames(0.3), 523.25);
    const double after = amplitudeAt(s.l, frames(2.4), frames(0.3), 523.25);
    INFO("before hold " << db(during) << " dB, held " << db(after) << " dB");
    CHECK(db(after / during) == Approx(0.0).margin(1.5));
}

TEST_CASE("Hold takes over from the live partials without a dip, whatever their pitch", "[engine]") {
    // Between frames a partial turns by its pitch times a hop: 443 Hz by a fraction that would all but cancel the
    // live frames it crosses from, 468.75 Hz by whole turns.
    for (const double hz : {257.81, 304.69, 430.66, 440.0, 443.0, 445.31, 468.75, 1000.0}) {
        Params p = neutral();
        p[ParamId::guard] = 0.0f;
        Engine e;
        e.prepare(kSr, 64);
        const int total = frames(1.4), on = frames(0.8);
        Stereo s = silence(total);
        addSine(s, hz, 0.5);
        constexpr int kBlock = 64;
        for (int pos = 0; pos + kBlock <= total; pos += kBlock) {
            p[ParamId::hold] = pos >= on ? 1.0f : 0.0f;
            e.process(p, {kBpm, pos / kSr * 2.0, true}, s.l.data() + pos, s.r.data() + pos, kBlock);
        }
        const double before = rms(s.l, frames(0.6), frames(0.2));
        double lowest = 1.0e9;
        for (int at = on; at < on + frames(0.4); at += frames(0.005))
            lowest = std::min(lowest, rms(s.l, at, frames(0.01)) / before);
        INFO(hz << " Hz falls to " << db(lowest) << " dB");
        CHECK(db(lowest) > -0.5);
    }
}

TEST_CASE("Hold turned on over silence waits for something to hold", "[engine]") {
    // On from the first sample, as a recalled session or a bounce has it: the first frame with partials is held.
    Params p = toward(neutral(), kMinor, kA);
    p[ParamId::morph] = 0.0f;
    p[ParamId::hold] = 1.0f;
    Stereo in = silence(frames(3.0));
    addSine(in, 440.0, 0.3, frames(0.5), frames(1.5));
    const auto out = render(p, in);
    CHECK(db(amplitudeAt(out.l, frames(1.0), frames(0.3), 440.0) / 0.3) == Approx(0.0).margin(1.5));
    CHECK(db(amplitudeAt(out.l, frames(2.3), frames(0.3), 440.0) / 0.3) == Approx(0.0).margin(1.5));
}

TEST_CASE("A sidechain's partials are the target", "[engine]") {
    Params p = neutral();
    p[ParamId::target] = 2.0f;
    p[ParamId::morph] = 1.0f;
    p[ParamId::reach] = 3.0f;
    Stereo in = silence(frames(2.0));
    addSine(in, 452.0, 0.2);
    Stereo sc = silence(frames(2.0));
    addSine(sc, 500.0, 0.2);
    addNoise(sc, 0.002, 5);
    const auto out = render(p, in, 0.0, kSr, &sc);
    const int at = frames(1.0), len = frames(0.6);
    CHECK(db(amplitudeAt(out.l, at, len, 500.0) / 0.2) > -2.0);
    CHECK(db(amplitudeAt(out.l, at, len, 452.0) / 0.2) < -20.0);
}

TEST_CASE("Held notes set the target, and the chord stays once they are let go", "[engine]") {
    Params p = toward(neutral(), kMinor, kA); // A minor would keep the C
    p[ParamId::follow] = 1.0f;
    p[ParamId::morph] = 1.0f;
    p[ParamId::reach] = 2.0f;
    Stereo in = silence(frames(3.0));
    addSine(in, 270.0, 0.2); // C4 is 261.6, C#4 277.2
    const std::vector<RenderNote> notes{
        {61, frames(0.1), frames(1.0)}, {65, frames(0.1), frames(1.0)}, {68, frames(0.1), frames(1.0)}}; // C# F G#
    const auto out = render(p, in, 0.0, kSr, nullptr, notes);
    for (const double t : {0.7, 2.2}) {
        INFO("at " << t << " s");
        CHECK(db(amplitudeAt(out.l, frames(t), frames(0.4), 277.18) / 0.2) > -2.0);
        CHECK(db(amplitudeAt(out.l, frames(t), frames(0.4), 261.63) / 0.2) < -20.0);
    }
}

TEST_CASE("Key is the last note still held, whichever key or finger lets go, and stays once all have",
          "[engine][mpe]") {
    Engine e;
    e.prepare(kSr, 256);
    const auto p = neutral();
    // Key in semitones from middle C, once the engine has read it.
    auto key = [&] {
        for (int j = 0; j < 4; ++j) {
            std::array<float, 256> l{}, r{};
            e.process(p, {}, l.data(), r.data(), 256);
        }
        return 48.0 * static_cast<double>(e.telemetry().source[static_cast<std::size_t>(ModSource::key)]);
    };
    SECTION("keys") {
        e.noteOn(60);
        e.noteOn(84);
        REQUIRE(key() == Approx(24.0));
        e.noteOff(84);
        CHECK(key() == Approx(0.0).margin(1e-4));
        e.noteOn(72);
        e.noteOff(60);
        CHECK(key() == Approx(12.0));
        e.noteOff(72);
        CHECK(key() == Approx(12.0));
    }
    SECTION("one pitch held on two channels") {
        e.noteOn(72);
        e.noteOn(60);
        e.noteOn(72, 2);
        e.noteOff(72, 2);
        CHECK(key() == Approx(12.0));
        e.noteOff(72);
        CHECK(key() == Approx(0.0).margin(1e-4));
    }
    SECTION("fingers, and a key under them") {
        hba::dsp::ExpressiveChord chord;
        e.noteOn(48);
        chord.noteOn(3, 60, 0.8f);
        e.setFingers(chord);
        chord.noteOn(2, 84, 0.8f);
        e.setFingers(chord);
        REQUIRE(key() == Approx(24.0));
        chord.noteOff(2, 84, 0.5f);
        e.setFingers(chord);
        CHECK(key() == Approx(0.0).margin(1e-4));
        chord.noteOff(3, 60, 0.5f);
        e.setFingers(chord);
        CHECK(key() == Approx(-12.0));
    }
    SECTION("a key struck between two fingers") {
        hba::dsp::ExpressiveChord chord;
        chord.noteOn(2, 48, 0.8f);
        e.setFingers(chord);
        e.noteOn(60);
        chord.noteOn(3, 84, 0.8f);
        e.setFingers(chord);
        REQUIRE(key() == Approx(24.0));
        chord.noteOff(3, 84, 0.5f);
        e.setFingers(chord);
        CHECK(key() == Approx(0.0).margin(1e-4));
        e.noteOff(60);
        CHECK(key() == Approx(-12.0));
    }
    SECTION("a finger let go under a newer key leaves Key where it is") {
        hba::dsp::ExpressiveChord chord;
        chord.noteOn(2, 48, 0.8f);
        e.setFingers(chord);
        e.noteOn(72);
        chord.noteOff(2, 48, 0.5f);
        e.setFingers(chord);
        CHECK(key() == Approx(12.0));
        chord.noteOn(2, 55, 0.8f);
        e.setFingers(chord);
        e.noteOff(72);
        CHECK(key() == Approx(-5.0));
    }
}

TEST_CASE("Telemetry reads a full-scale sine at 0 dB, its partials and its arcs", "[engine]") {
    Params p = toward(neutral(), kMinor, kA);
    p[ParamId::morph] = 1.0f;
    Engine e;
    e.prepare(kSr, 512);
    Transport tr{kBpm, 0.0, true};
    const int total = frames(1.0);
    Stereo s = silence(total);
    addSine(s, 452.0, 1.0);
    e.process(p, tr, s.l.data(), s.r.data(), total);
    const auto& t = e.telemetry();
    float top = -200.0f;
    for (const float v : t.spectrumIn)
        top = std::max(top, v);
    CHECK(top == Approx(0.0f).margin(0.1f));
    law::Tones tones;
    law::targetTones(p, law::Held{}, 0.0, std::min(0.46 * kSr, 20000.0), tones);
    const auto shares = law::sharesOf(452.0, tones, static_cast<double>(p[ParamId::reach]));
    REQUIRE(t.arcCount == shares.count);
    for (int k = 0; k < t.arcCount; ++k) {
        const auto& arc = t.arc[static_cast<std::size_t>(k)];
        CHECK(arc.fromHz == Approx(452.0f).margin(1.0f));
        const auto match = std::find_if(shares.share.begin(), shares.share.begin() + shares.count,
                                        [&](const law::Share& sh) { return std::abs(sh.hz - arc.towardHz) < 0.5f; });
        REQUIRE(match != shares.share.begin() + shares.count);
        INFO("arc toward " << arc.towardHz << " at " << db(static_cast<double>(arc.level)) << " dB");
        CHECK(db(static_cast<double>(arc.level)) ==
              Approx(10.0 * std::log10(static_cast<double>(match->energy))).margin(0.3));
    }
    CHECK(t.tonalShare > 0.9f);
}

TEST_CASE("What is not a number never reaches the output", "[engine]") {
    Params p = toward(neutral(), kMinor, kA);
    p[ParamId::morph] = 1.0f;
    p[ParamId::echo] = 0.6f;
    Engine e;
    e.prepare(kSr, 512);
    Transport tr{kBpm, 0.0, true};
    Stereo s = silence(frames(0.5));
    addSine(s, 300.0, 0.5);
    s.l[100] = std::numeric_limits<float>::quiet_NaN();
    s.r[200] = std::numeric_limits<float>::infinity();
    e.process(p, tr, s.l.data(), s.r.data(), static_cast<int>(s.l.size()));
    for (std::size_t i = 0; i < s.l.size(); ++i) {
        REQUIRE(std::isfinite(s.l[i]));
        REQUIRE(std::isfinite(s.r[i]));
    }
}

TEST_CASE("The limiter holds the true peak, 4x oversampled, under Ceiling", "[engine]") {
    // A chord driven 12 dB over full scale, its partials moved and echoed, with inter-sample peaks between the
    // samples a sample-peak limiter would let through.
    Params p = toward(neutral(), kMinor, kA);
    p[ParamId::morph] = 1.0f;
    p[ParamId::echo] = 0.5f;
    p[ParamId::outputGain] = 12.0f;
    p[ParamId::limit] = 1.0f;
    for (const float ceilingDb : {-0.3f, -3.0f}) {
        p[ParamId::ceiling] = ceilingDb;
        Stereo in = silence(frames(1.5));
        for (const double hz : {220.0, 277.18, 329.63, 11025.0})
            addSine(in, hz, 0.25);
        const auto out = render(p, in, 0.5);
        std::vector<float> interleaved;
        interleaved.reserve(2 * out.l.size());
        for (std::size_t i = 0; i < out.l.size(); ++i) {
            interleaved.push_back(out.l[i]);
            interleaved.push_back(out.r[i]);
        }
        const double truePeakDb = db(hba::dsp::stereoTruePeak(interleaved));
        CHECK(truePeakDb <= ceilingDb + 0.1);
        CHECK(truePeakDb > ceilingDb - 1.5); // it limits; it does not just turn down
    }
}

// The power-weighted mean pitch of x[start, start + n) between lowHz and highHz, in semitones from refHz.
double centreSt(const std::vector<float>& x, int start, int n, double lowHz, double highHz, double refHz) {
    std::vector<double> w(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i)
        w[static_cast<std::size_t>(i)] =
            (0.5 - 0.5 * std::cos(kTwoPi * i / n)) * x[static_cast<std::size_t>(start + i)];
    double sum = 0.0, total = 0.0;
    for (int k = static_cast<int>(std::ceil(lowHz * n / kSr)); k <= static_cast<int>(highHz * n / kSr); ++k) {
        std::complex<double> s{};
        for (int i = 0; i < n; ++i)
            s += w[static_cast<std::size_t>(i)] * std::polar(1.0, -kTwoPi * k * i / n);
        const double hz = k * kSr / n;
        sum += std::norm(s) * 12.0 * std::log2(hz / refHz);
        total += std::norm(s);
    }
    return total > 0.0 ? sum / total : 0.0;
}

TEST_CASE("A Harmonics target on C1 holds a partial above its 160th harmonic where it is", "[engine]") {
    // C1's harmonics are 33 Hz apart: a partial among them has tones either side, all the way up.
    Params p = neutral();
    p[ParamId::target] = static_cast<float>(Target::harmonics);
    p[ParamId::root] = 0.0f;
    p[ParamId::octave] = 0.0f;
    p[ParamId::morph] = 1.0f;
    p[ParamId::reach] = 1.5f;
    p[ParamId::guard] = 0.0f;
    Stereo in = silence(frames(1.5));
    addSine(in, 6000.0, 0.25);
    const auto out = render(p, in);
    // The tones grow denser upward (they are evenly spaced in hertz), which leans the centre a little up.
    const double centre = centreSt(out.l, frames(0.8), 8192, 3500.0, 10000.0, 6000.0);
    INFO("centre " << centre << " st from 6 kHz");
    CHECK(std::abs(centre) < 0.4);
}

TEST_CASE("Env and Duck follow the sound as it is heard, the latency after it comes in", "[engine]") {
    Params p = neutral();
    Engine e;
    constexpr int block = 256;
    e.prepare(kSr, block);
    Transport tr{kBpm, 0.0, true};
    const int onset = frames(0.5);
    const int total = frames(1.0);
    Stereo s = silence(total);
    addSine(s, 300.0, 0.5, onset);
    int rose = -1;
    for (int at = 0; at < total && rose < 0; at += block) {
        const int n = std::min(block, total - at);
        e.process(p, tr, s.l.data() + at, s.r.data() + at, n);
        if (e.telemetry().source[static_cast<std::size_t>(ModSource::env)] > 0.1f)
            rose = at + n;
    }
    const int latency = e.telemetry().latency;
    INFO("Env rose by sample " << rose << "; the sound is heard from " << onset + latency);
    REQUIRE(rose > 0);
    CHECK(rose >= onset + latency);
    CHECK(rose <= onset + latency + frames(0.03));
}

TEST_CASE("A voice that changes places in a new voicing keeps sounding: Strum counts from when its partial started",
          "[engine]") {
    // Open sings A's fifth and octave (E5 first, A5 second); Triad its third and fifth (C#5 first, E5 second).
    // Switched mid-note, E5 goes on as the second voice: Strum, which lets the second voice in 300 ms after its
    // partial starts, has long passed, so there is no gap.
    Params p = stacked(1.0f);
    p[ParamId::voicing] = 1.0f; // Open
    p[ParamId::strum] = 300.0f;
    Engine e;
    constexpr int block = 256;
    e.prepare(kSr, block);
    Transport tr{kBpm, 0.0, true};
    const int total = frames(3.0), change = frames(1.5);
    Stereo s = silence(total);
    addSine(s, kA4, 0.25);
    for (int at = 0; at < total; at += block) {
        p[ParamId::voicing] = at < change ? 1.0f : 0.0f;
        e.process(p, tr, s.l.data() + at, s.r.data() + at, std::min(block, total - at));
    }
    const int heard = change + e.telemetry().latency;
    const double before = amplitudeAt(s.l, heard - frames(0.3), frames(0.2), kE5);
    const double after = amplitudeAt(s.l, heard + frames(0.05), frames(0.2), kE5);
    INFO("E5 before the switch " << db(before) << " dB, after it " << db(after) << " dB");
    CHECK(db(before) > -20.0);
    CHECK(db(after) > db(before) - 4.0);
}

TEST_CASE("A chord let go a few milliseconds apart stays whole; a note let go under a held one leaves", "[engine]") {
    Params p = toward(neutral(), kMinor, kA);
    p[ParamId::follow] = 1.0f;
    Engine e;
    constexpr int block = 64;
    e.prepare(kSr, block);
    Transport tr{kBpm, 0.0, true};
    std::vector<float> l(block, 0.0f), r(block, 0.0f);
    const auto run = [&](double seconds) {
        for (int at = 0; at < frames(seconds); at += block)
            e.process(p, tr, l.data(), r.data(), block);
        return e.telemetry().heldClasses;
    };
    constexpr unsigned kCs = 1u << 1, kF = 1u << 5, kGs = 1u << 8, kE = 1u << 4, kG = 1u << 7;
    for (const int n : {61, 65, 68})
        e.noteOn(n);
    CHECK(run(0.2) == (kCs | kF | kGs));
    for (const int n : {61, 65, 68}) {
        e.noteOff(n);
        run(0.03);
    }
    CHECK(run(0.5) == (kCs | kF | kGs));
    // Legato: C and E, then C let go and G played 50 ms later; the target is E and G.
    e.noteOn(60);
    e.noteOn(64);
    run(0.2);
    e.noteOff(60);
    run(0.05);
    e.noteOn(67);
    CHECK(run(0.2) == (kE | kG));
    // E let go while G stays down: the target is G once the moment for a chord's release has passed.
    e.noteOff(64);
    CHECK(run(0.2) == kG);
}

TEST_CASE("A Custom target plays the notes it holds, as a named set with the same notes does", "[engine]") {
    Stereo in = silence(frames(1.5));
    addSine(in, 270.0, 0.2);
    addSine(in, 415.0, 0.1);
    const Params minor = toward(neutral(), kMinor, kA);
    Params custom = toward(neutral(), choices::kCustomNotes, kA);
    custom[ParamId::customNotes] = static_cast<float>(law::kNoteSets[static_cast<std::size_t>(kMinor)]);
    const auto a = render(minor, in, 0.0);
    const auto b = render(custom, in, 0.0);
    CHECK(a.l == b.l);
    CHECK(a.r == b.r);
    // Every named set is its own choice again; anything else is Custom, and Custom always holds its root.
    for (std::size_t i = 0; i < law::kNoteSets.size(); ++i)
        CHECK(law::notesChoiceOf(law::kNoteSets[i]) == static_cast<int>(i));
    CHECK(law::notesChoiceOf(0b000000001011) == choices::kCustomNotes);
    CHECK(law::customSet(2.0f) == 0b11);
    CHECK(law::customSet(-5.0f) == 1);
}

TEST_CASE("Two MPE targets take their own partials with them and leave other tones alone", "[engine][mpe]") {
    const auto play = [](int gesture, int channel = 2, bool follow = true) {
        Engine engine;
        engine.prepare(kSr, 256);
        engine.setRoutes({});
        auto p = neutral();
        p[ParamId::morph] = 1;
        p[ParamId::follow] = follow ? 1.0f : 0.0f;
        p[ParamId::reach] = 1.1f;
        if (gesture < 0) {
            engine.noteOn(69);
            engine.noteOn(76);
        } else {
            hba::dsp::ExpressiveChord chord;
            chord.noteOn(2, 69, 0.8f);
            chord.noteOn(3, 76, 0.8f);
            if (gesture == 1)
                chord.bend(channel, 1);
            if (gesture == 2)
                chord.pressure(channel, 1);
            if (gesture == 3)
                chord.slide(channel, 1);
            engine.setFingers(chord);
        }
        auto s = silence(32768);
        for (double hz : {440.0, 659.255, 1760.0})
            addSine(s, hz, 0.065);
        for (int b = 0; b < 32768; b += 256)
            engine.process(p, {}, s.l.data() + b, s.r.data() + b, 256);
        return s.l;
    };
    const auto base = play(0);
    CHECK(play(-1) == base);
    const auto level = [](const auto& s, double hz) { return amplitudeAt(s, 16384, 16384, hz); };
    REQUIRE(level(base, 440) > 0.04);
    for (int gesture = 1; gesture <= 3; ++gesture) {
        CAPTURE(gesture);
        const auto s = play(gesture);
        CHECK(play(gesture, 4) == base);
        CHECK(play(gesture, 2, false) == play(0, 2, false));
        CHECK(level(s, 659.255) == Approx(level(base, 659.255)).margin(0.002));
        if (gesture == 1)
            CHECK(level(s, 466.164) > 0.04);
        if (gesture == 2)
            CHECK(level(s, 440) > 1.25 * level(base, 440));
        if (gesture == 3)
            CHECK(level(s, 1760) / level(s, 440) > 1.5 * level(base, 1760) / level(base, 440));
    }
}

TEST_CASE("MPE unisons can open apart, sustain independently and lift back to the saved scale", "[engine][mpe]") {
    Engine e;
    e.prepare(kSr, 256);
    auto p = neutral();
    p[ParamId::follow] = 1;
    p[ParamId::morph] = 1;
    hba::dsp::ExpressiveChord chord;
    chord.noteOn(2, 69, 0.9f);
    chord.noteOn(3, 69, 0.7f);
    auto advance = [&](int blocks) {
        e.setFingers(chord);
        for (int i = 0; i < blocks; ++i) {
            std::array<float, 256> l{}, r{};
            e.process(p, {}, l.data(), r.data(), 256);
        }
        return e.telemetry();
    };
    const auto unison = advance(40);
    chord.bend(3, 2.5f);
    const auto spread = advance(40);
    CHECK(spread.toneCount > unison.toneCount);
    for (int i = 1; i < spread.toneCount; ++i)
        CHECK(spread.tone[static_cast<std::size_t>(i - 1)].hz < spread.tone[static_cast<std::size_t>(i)].hz);
    chord.sustain(3, true);
    chord.noteOff(3, 69, 1);
    chord.noteOff(2, 69, 0);
    CHECK(advance(20).toneCount == spread.toneCount);
    chord.sustain(3, false);
    CHECK(advance(26).expressive);
    CHECK_FALSE(advance(72).expressive);
}

TEST_CASE("Harmonics belongs to the lowest finger and Sidechain keeps its own targets", "[engine][mpe]") {
    Engine e;
    e.prepare(kSr, 256);
    auto p = neutral();
    p[ParamId::target] = static_cast<float>(Target::harmonics);
    p[ParamId::follow] = 1;
    p[ParamId::morph] = 1;
    p[ParamId::guard] = 0;
    hba::dsp::ExpressiveChord chord;
    chord.noteOn(2, 69, 0.9f);
    chord.noteOn(16, 76, 0.7f);
    auto play = [&] {
        e.setFingers(chord);
        for (int j = 0; j < 24; ++j) {
            std::array<float, 256> l{}, r{};
            e.process(p, {}, l.data(), r.data(), 256);
        }
        return e.telemetry();
    };
    chord.bend(16, 2.0f);
    CHECK(play().tone[0].hz == Approx(440));
    chord.bend(2, -12);
    const auto bass = play();
    CHECK(bass.tone[0].hz == Approx(220));
    CHECK(bass.tone[1].hz == Approx(440));
    p[ParamId::target] = static_cast<float>(Target::sidechain);
    const auto noInput = play();
    CHECK_FALSE(noInput.expressive);
    CHECK(noInput.toneCount == 0);
}

TEST_CASE("Setting the target by hand lets go of the chord MIDI Notes kept; keys still down keep theirs", "[engine]") {
    Params p = toward(neutral(), kMajor, 0);
    p[ParamId::follow] = 1.0f;
    Engine e;
    constexpr int block = 64;
    e.prepare(kSr, block);
    Transport tr{kBpm, 0.0, true};
    std::vector<float> l(block, 0.0f), r(block, 0.0f);
    const auto run = [&](double seconds) {
        for (int at = 0; at < frames(seconds); at += block)
            e.process(p, tr, l.data(), r.data(), block);
        return e.telemetry();
    };
    constexpr unsigned kD = 1u << 2, kFs = 1u << 6, kA9 = 1u << 9;
    for (const int n : {62, 66, 69})
        e.noteOn(n);
    run(0.1);
    for (const int n : {62, 66, 69})
        e.noteOff(n);
    CHECK(run(0.2).classes == (kD | kFs | kA9)); // the chord stays
    p[ParamId::root] = 7.0f;                     // G major, set by hand
    const auto set = run(0.1);
    CHECK(set.lowestHeld == -1);
    CHECK(set.classes == law::noteClasses(kMajor, 7));
    // While a key is down, its note is the target whatever is set.
    e.noteOn(64);
    run(0.1);
    p[ParamId::root] = 2.0f;
    CHECK(run(0.1).classes == (1u << 4));
}

TEST_CASE("Env routed to Morph moves a note from its attack: the main frame reads Env as the sound comes in",
          "[engine]") {
    // A# against an A major chord, Morph 0.5 with Env sending it to 1 (a route reaches half the range): from the
    // first frame that holds the note it lands on A. Read with Env as it is heard, the attack would sit halfway.
    Params p = toward(neutral(), kMajor, kA);
    p[ParamId::morph] = 0.5f;
    p[ParamId::reach] = 3.0f;
    ModRoutes routes{};
    routes[0] = makeRoute(ModSource::env, ParamId::morph, 1.0f);
    const int onset = frames(0.5);
    Stereo in = silence(frames(1.2));
    addSine(in, 466.16, 0.5, onset);
    Stereo out;
    renderOffline(p, routes, defaultModCurves(), kSr, kBpm, in.l, in.r, nullptr, nullptr, {}, 0, out.l, out.r);
    const int start = onset + frames(0.015), len = frames(0.05);
    const double moved = amplitudeAt(out.l, start, len, 440.0);
    const double stayed = amplitudeAt(out.l, start, len, 466.16);
    INFO("the attack's first 65 ms: " << db(moved) << " dB on A, " << db(stayed) << " dB on A#");
    CHECK(db(moved) > db(stayed) + 6.0);
}

TEST_CASE("Tilt moves off 0 dB without a step: its filter was running, and its coefficients glide", "[engine]") {
    Params p = neutral();
    Engine e;
    constexpr int block = 256;
    e.prepare(kSr, block);
    Transport tr{kBpm, 0.0, true};
    const int total = frames(2.0);
    const int change = frames(1.0);
    Stereo s = silence(total);
    addSine(s, 200.0, 0.5);
    for (int at = 0; at < total; at += block) {
        p[ParamId::tilt] = at < change ? 0.0f : 12.0f;
        e.process(p, tr, s.l.data() + at, s.r.data() + at, std::min(block, total - at));
    }
    // A click is a jump in the slope: the second difference of a 200 Hz sine is tiny beside one.
    const auto bend = [&](int from, int to) {
        double most = 0.0;
        for (int i = from + 2; i < to; ++i)
            most = std::max(most, std::abs(static_cast<double>(s.l[static_cast<std::size_t>(i)]) -
                                           2.0 * s.l[static_cast<std::size_t>(i - 1)] +
                                           s.l[static_cast<std::size_t>(i - 2)]));
        return most;
    };
    const double steady = bend(frames(0.6), frames(0.95));
    const double moving = bend(change, change + frames(0.2));
    INFO("steady " << steady << ", as it moves " << moving);
    CHECK(moving < 1.5 * steady);
    CHECK(db(amplitudeAt(s.l, frames(1.5), frames(0.4), 200.0) / 0.5) < -3.0); // and it did tilt
}

TEST_CASE("A hand on the target lets go of the chord MIDI Notes kept, even onto the settings it already has",
          "[engine]") {
    // C major is set; C E G B is played and let go together, so it stays. The player takes B out: the hand's C major
    // is what is already set, so only Engine::letGoOfHeld says so.
    Params p = toward(neutral(), kMajor, 0);
    p[ParamId::follow] = 1.0f;
    Engine e;
    constexpr int block = 64;
    e.prepare(kSr, block);
    Transport tr{kBpm, 0.0, true};
    std::vector<float> l(block, 0.0f), r(block, 0.0f);
    const auto run = [&](double seconds) {
        for (int at = 0; at < frames(seconds); at += block)
            e.process(p, tr, l.data(), r.data(), block);
        return e.telemetry();
    };
    for (const int n : {60, 64, 67, 71})
        e.noteOn(n);
    run(0.1);
    for (const int n : {60, 64, 67, 71})
        e.noteOff(n);
    CHECK(run(0.2).classes == ((1u << 0) | (1u << 4) | (1u << 7) | (1u << 11))); // the chord stays
    e.letGoOfHeld();
    const auto set = run(0.1);
    CHECK(set.lowestHeld == -1);
    CHECK(set.classes == law::noteClasses(kMajor, 0));
    // A key still down keeps its note.
    e.noteOn(64);
    run(0.1);
    e.letGoOfHeld();
    CHECK(run(0.1).classes == (1u << 4));
}

TEST_CASE("Detune let go leaves each side's partials where Detune turned them; never detuned, the sides play alike",
          "[engine]") {
    // A mono A (on the A minor target, so it stays put) with Detune held for a second and then let go: the sides'
    // phases parted while it was held, and with no Detune each turns alike from where it is.
    Params p = toward(neutral(), kMinor, kA);
    p[ParamId::morph] = 1.0f;
    constexpr int block = 64;
    const int n = frames(2.5);
    Stereo in = silence(n);
    addSine(in, 440.0, 0.25);
    const auto play = [&](float heldCents) {
        Engine e;
        e.prepare(kSr, block);
        Transport tr{kBpm, 0.0, true};
        Stereo out = in;
        for (int at = 0; at < n; at += block) {
            p[ParamId::detune] = at < frames(1.0) ? heldCents : 0.0f;
            e.process(p, tr, out.l.data() + at, out.r.data() + at, std::min(block, n - at));
        }
        std::vector<float> apart(out.l.size());
        for (std::size_t i = 0; i < apart.size(); ++i)
            apart[i] = out.l[i] - out.r[i];
        const int from = frames(2.0);
        const int len = frames(0.4);
        return db(rms(apart, from, len) / rms(out.l, from, len));
    };
    CHECK(play(0.0f) < -100.0);
    CHECK(play(30.0f) > -40.0);
}

TEST_CASE("With more copies than arcs to show, telemetry shows the loudest", "[engine]") {
    // Twelve loud partials spread among sixty 40 dB quieter: far more copies than arcs, and each loud partial keeps
    // its arcs however late in the frame its copies are noted.
    Params p = toward(neutral(), kMinor, kA);
    p[ParamId::morph] = 1.0f;
    Engine e;
    e.prepare(kSr, 512);
    Transport tr{kBpm, 0.0, true};
    const int total = frames(1.0);
    Stereo s = silence(total);
    std::vector<double> loud;
    for (int k = 0; k < 72; ++k) {
        const double hz = 300.0 + 113.0 * k;
        const bool isLoud = k % 6 == 0;
        addSine(s, hz, isLoud ? 0.05 : 0.0005);
        if (isLoud)
            loud.push_back(hz);
    }
    e.process(p, tr, s.l.data(), s.r.data(), total);
    const auto& t = e.telemetry();
    REQUIRE(t.arcCount == static_cast<int>(t.arc.size()));
    for (const double hz : loud) {
        INFO("loud partial at " << hz << " Hz");
        CHECK(std::any_of(t.arc.begin(), t.arc.end(),
                          [hz](const auto& arc) { return std::abs(static_cast<double>(arc.fromHz) - hz) < 2.0; }));
    }
}

TEST_CASE("Target changes invalidate cached tones immediately across Notes, Harmonics, bend, guard and held notes",
          "[engine]") {
    constexpr int block = 64;
    Engine e;
    e.prepare(kSr, block);
    Transport tr{kBpm, 0.0, true};
    const auto runBlock = [&](const Params& p) {
        std::vector<float> l(block, 0.0f), r(block, 0.0f);
        for (int s = 0; s < 16; ++s) {
            for (int i = 0; i < block; ++i)
                l[static_cast<std::size_t>(i)] = r[static_cast<std::size_t>(i)] =
                    0.2f * static_cast<float>(std::sin(kTwoPi * 440.0 * (s * block + i) / kSr));
            e.process(p, tr, l.data(), r.data(), block);
        }
        return e.telemetry();
    };

    Params p = toward(neutral(), kMajor, kA);
    p[ParamId::morph] = 1.0f;
    const auto tMajor = runBlock(p);
    REQUIRE(tMajor.toneCount > 0);
    const int majorCount = tMajor.toneCount;

    // Switching root or scale must update the target tones on the next hop.
    p[ParamId::notes] = 0.0f; // Octaves (1 pitch class per octave)
    const auto tOctaves = runBlock(p);
    CHECK(tOctaves.toneCount < majorCount);

    // Switching to Custom Notes and toggling bits must update the target tones.
    p[ParamId::notes] = static_cast<float>(choices::kCustomNotes);
    p[ParamId::customNotes] = 0b000010010001; // root + M3 + P5
    const auto tCustom3 = runBlock(p);
    p[ParamId::customNotes] = 0b000000000001; // root only
    const auto tCustom1 = runBlock(p);
    CHECK(tCustom1.toneCount < tCustom3.toneCount);

    // Enabling low guard must drop tones below the guard frequency.
    p[ParamId::notes] = static_cast<float>(kMajor);
    p[ParamId::guard] = 0.0f;
    const auto tOpen = runBlock(p);
    p[ParamId::guard] = 1.0f;
    p[ParamId::guardHz] = 250.0f;
    const auto tGuarded = runBlock(p);
    CHECK(tGuarded.toneCount < tOpen.toneCount);
    CHECK(tGuarded.tone[0].hz >= 250.0f);

    // Pitch bend must shift cached tone frequencies.
    p[ParamId::guard] = 0.0f;
    const auto tUnbent = runBlock(p);
    e.pitchBend(2.0f);
    const auto tBent = runBlock(p);
    CHECK(tBent.tone[0].hz == Approx(tUnbent.tone[0].hz * std::exp2(2.0 / 12.0)).margin(0.5));
    e.pitchBend(0.0f);

    // Switching to Harmonics and changing odd/octave must update tones.
    p[ParamId::target] = 1.0f; // Harmonics
    p[ParamId::guard] = 0.0f;
    p[ParamId::odd] = 0.0f;
    const auto tHarmAll = runBlock(p);
    p[ParamId::odd] = 1.0f;
    const auto tHarmOdd = runBlock(p);
    CHECK(tHarmOdd.toneCount < tHarmAll.toneCount);
}

TEST_CASE("Mid-stream Formant, Texture and Echo transitions stay finite and match a fresh state", "[engine]") {
    constexpr int block = 64;
    const int total = frames(2.0);
    Stereo in = silence(total);
    addSine(in, 440.0, 0.25);
    addSine(in, 470.0, 0.20); // close peak
    addNoise(in, 0.08, 99);
    // Stereo difference + transient burst
    addBurst(in, 1500.0, 0.35, frames(0.6), frames(0.04));
    for (int i = 0; i < total; ++i)
        in.r[static_cast<std::size_t>(i)] *= 0.6f;

    Params p = toward(neutral(), kMinor, kA);
    p[ParamId::morph] = 1.0f;
    p[ParamId::guard] = 1.0f;
    p[ParamId::guardHz] = 110.0f;
    p[ParamId::echo] = 0.45f;
    p[ParamId::feedback] = 0.4f;

    Engine e;
    e.prepare(kSr, block);
    Transport tr{kBpm, 0.0, true};
    Stereo out = in;
    for (int at = 0; at < total; at += block) {
        // Flip Formant from 0 -> 1 and Texture from 0 -> 1 mid-stream to exercise deferred floor + merge paths.
        p[ParamId::formant] = at >= frames(0.5) ? 1.0f : 0.0f;
        p[ParamId::texture] = at >= frames(0.8) ? 1.0f : 0.0f;
        p[ParamId::hold] = at >= frames(1.2) && at < frames(1.5) ? 1.0f : 0.0f;
        e.process(p, tr, out.l.data() + at, out.r.data() + at, std::min(block, total - at));
    }
    for (int i = 0; i < total; ++i) {
        REQUIRE(std::isfinite(out.l[static_cast<std::size_t>(i)]));
        REQUIRE(std::isfinite(out.r[static_cast<std::size_t>(i)]));
    }
    CHECK(rms(out.l, frames(0.9), frames(0.3)) > 0.05);
    CHECK(rms(out.r, frames(0.9), frames(0.3)) > 0.03);
}

TEST_CASE("Default MIDI Notes off keeps the preset target when MIDI notes pass through", "[engine][midi]") {
    Params p = Params::defaults();
    REQUIRE_FALSE(p.flag(ParamId::follow));
    p[ParamId::target] = 0.0f;
    p[ParamId::root] = 0.0f;
    p[ParamId::notes] = static_cast<float>(kMajor);

    Engine e;
    e.prepare(kSr, 256);
    e.noteOn(61);
    Stereo buf = silence(2048);
    addSine(buf, 440.0, 0.25);
    Transport tr{kBpm, 0.0, true};
    for (int at = 0; at < 2048; at += 256)
        e.process(p, tr, buf.l.data() + at, buf.r.data() + at, 256);
    CHECK(e.telemetry().heldClasses == 0u);
    CHECK((e.telemetry().classes & (1u << 1)) == 0u);
}
