// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The pictures measured against the engine: what the Glide map, the Echo repeats, the Output tilt and the spectrum
// draw is what renderOffline plays, read with a windowed DFT at the exact frequency each claim is about.
#include "cn/engine.h"
#include "pictures.h"

#include <hba/dsp/pitch.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <complex>
#include <string>
#include <vector>

using namespace cn;
using namespace cn::ui;
using Catch::Approx;

namespace {

constexpr double kSr = 48000.0;
constexpr double kBpm = 120.0;
constexpr double kTwoPi = 6.283185307179586;

int frames(double seconds) { return static_cast<int>(std::lround(seconds * kSr)); }

Params neutral() {
    Params p = Params::defaults();
    p[ParamId::morph] = 0.0f;
    p[ParamId::glide] = 0.0f;
    p[ParamId::echo] = 0.0f;
    p[ParamId::tilt] = 0.0f;
    p[ParamId::limit] = 0.0f;
    p[ParamId::follow] = 0.0f;
    return p;
}

struct Stereo {
    std::vector<float> l, r;
};

Stereo silence(int n) {
    return {std::vector<float>(static_cast<std::size_t>(n)), std::vector<float>(static_cast<std::size_t>(n))};
}

void addSine(Stereo& s, double hz, double amp) {
    for (std::size_t i = 0; i < s.l.size(); ++i) {
        const auto v = static_cast<float>(amp * std::sin(kTwoPi * hz * static_cast<double>(i) / kSr));
        s.l[i] += v;
        s.r[i] += v;
    }
}

void addBurst(Stereo& s, double hz, double amp, int from, int len) {
    for (int i = 0; i < len; ++i) {
        const double w = 0.5 - 0.5 * std::cos(kTwoPi * i / len);
        const auto v = static_cast<float>(amp * w * std::sin(kTwoPi * hz * i / kSr));
        s.l[static_cast<std::size_t>(from + i)] += v;
        s.r[static_cast<std::size_t>(from + i)] += v;
    }
}

Stereo render(const Params& p, const Stereo& in) {
    Stereo out;
    renderOffline(p, ModRoutes{}, defaultModCurves(), kSr, kBpm, in.l, in.r, nullptr, nullptr, {}, 0, out.l, out.r);
    return out;
}

double amplitudeAt(const std::vector<float>& x, int start, int len, double hz) {
    std::complex<double> sum{};
    double wsum = 0.0;
    for (int i = 0; i < len; ++i) {
        const double w = 0.5 - 0.5 * std::cos(kTwoPi * (i + 0.5) / len);
        const double ph = kTwoPi * hz * i / kSr;
        sum += w * static_cast<double>(x[static_cast<std::size_t>(start + i)]) *
               std::complex<double>(std::cos(ph), -std::sin(ph));
        wsum += w;
    }
    return 2.0 * std::abs(sum) / wsum;
}

double db(double g) { return 20.0 * std::log10(std::max(g, 1.0e-12)); }

int mapIndexNear(double midi) {
    int best = 0;
    for (int i = 0; i < kMapPoints; ++i)
        if (std::abs(static_cast<double>(mapPitch(i)) - midi) < std::abs(static_cast<double>(mapPitch(best)) - midi))
            best = i;
    return best;
}

} // namespace

TEST_CASE("The Glide map draws where the engine plays each pitch, with its share of the energy", "[ui][truth]") {
    // A key at a narrow Reach, a dense Harmonics target at a wide one (more tones in reach than a few, so every
    // share counts), and the guard on with pitches either side of its split.
    struct Case {
        const char* name;
        Params p;
        std::vector<double> midis;
        bool whole = true; // every share is heard; else the guard takes what Shift moves under it
    };
    std::vector<Case> cases;
    {
        Params p = neutral();
        p[ParamId::notes] = 3.0f; // Minor
        p[ParamId::root] = 9.0f;  // A
        p[ParamId::morph] = 0.6f;
        p[ParamId::reach] = 1.5f;
        p[ParamId::shift] = 2.0f;
        p[ParamId::stretch] = 0.2f;
        cases.push_back({"A minor, Reach 1.5", p, {52.6, 58.4, 69.3, 77.8}});
    }
    {
        Params p = neutral();
        p[ParamId::target] = static_cast<float>(Target::harmonics);
        p[ParamId::root] = 0.0f; // C
        p[ParamId::morph] = 1.0f;
        p[ParamId::reach] = 3.0f;
        cases.push_back({"Harmonics of C, Reach 3", p, {71.3, 83.7}});
    }
    {
        Params p = neutral();
        p[ParamId::notes] = 3.0f;
        p[ParamId::root] = 9.0f;
        p[ParamId::morph] = 1.0f;
        p[ParamId::reach] = 1.5f;
        p[ParamId::guard] = 1.0f;
        p[ParamId::guardHz] = 110.0f;
        cases.push_back({"Guard at 110 Hz", p, {39.6, 43.4, 49.0}});
        // Shift an octave down: between D3 and E3 lands well under the split and is lost; between D4 and E4, and
        // between G4 and A4, stays well above it.
        p[ParamId::shift] = -12.0f;
        cases.push_back({"Shift under the guard", p, {50.5, 62.5, 67.5}, false});
    }
    for (const auto& c : cases) {
        const auto pics = Pictured::compute(c.p, law::Held{}, 0.0, kSr, kBpm, nullptr);
        for (const double midi : c.midis) {
            const int i = mapIndexNear(midi);
            const double hz = hba::dsp::midiToHz(static_cast<double>(mapPitch(i)));
            INFO(c.name << ": input " << mapPitch(i) << " (" << hz << " Hz)");
            Stereo in = silence(frames(2.0));
            addSine(in, hz, 0.25);
            const auto out = render(c.p, in);
            const auto& col = pics.map[static_cast<std::size_t>(i)];
            REQUIRE(col.count >= 1);
            double drawn = 0.0;
            for (int s = 0; s < col.count; ++s) {
                const double drawnHz = hba::dsp::midiToHz(static_cast<double>(col.pitch[static_cast<std::size_t>(s)]));
                const double heard = std::pow(amplitudeAt(out.l, frames(1.0), frames(0.6), drawnHz) / 0.25, 2.0);
                INFO("drawn at " << drawnHz << " Hz with " << col.share[static_cast<std::size_t>(s)] << ", heard "
                                 << heard);
                CHECK(heard == Approx(static_cast<double>(col.share[static_cast<std::size_t>(s)])).margin(0.06));
                drawn += static_cast<double>(col.share[static_cast<std::size_t>(s)]);
            }
            if (c.whole)
                CHECK(drawn == Approx(1.0).margin(1.0e-3));
        }
    }
}

TEST_CASE("The Glide map's text names the largest shares, the largest first", "[ui]") {
    Params p = neutral();
    p[ParamId::notes] = 21.0f; // Chromatic
    p[ParamId::reach] = 1.5f;
    p[ParamId::morph] = 1.0f;
    const auto pics = Pictured::compute(p, law::Held{}, 0.0, kSr, kBpm, nullptr);
    const auto& col = pics.map[static_cast<std::size_t>(mapIndexNear(60.0))];
    REQUIRE(col.count > 3);
    const std::string text = playsText(pics, 60.0f);
    INFO(text);
    CHECK(text.starts_with("C4 plays C4 49%, "));
    CHECK(text.find("B3 20%") != std::string::npos);
    CHECK(text.find("C#4 20%") != std::string::npos);
}

TEST_CASE("At rest the map is the diagonal", "[ui][truth]") {
    Params p = neutral();
    const auto pics = Pictured::compute(p, law::Held{}, 0.0, kSr, kBpm, nullptr);
    for (int i = 0; i < kMapPoints; ++i) {
        const auto& col = pics.map[static_cast<std::size_t>(i)];
        for (int s = 0; s < col.count; ++s)
            CHECK(col.pitch[static_cast<std::size_t>(s)] == Approx(mapPitch(i)).margin(1.0e-3f));
    }
}

TEST_CASE("The Echo page draws each repeat's time, side and level as the engine plays them", "[ui][truth]") {
    for (const float ping : {0.0f, 0.5f, 1.0f}) {
        INFO("ping-pong " << ping);
        Params p = neutral();
        p[ParamId::guard] = 0.0f;
        p[ParamId::echo] = 0.7f;
        p[ParamId::echoTime] = 6.0f; // 1/4
        p[ParamId::feedback] = 0.6f;
        p[ParamId::resolve] = 0.0f;
        p[ParamId::echoTilt] = -6.0f;
        p[ParamId::pingPong] = ping;
        const auto pics = Pictured::compute(p, law::Held{}, 0.0, kSr, kBpm, nullptr);
        REQUIRE(pics.repeatCount >= 3);
        CHECK(pics.repeats[0].seconds == Approx(0.5));
        // The Echo and Feedback handles sit on the first and second bars, which they move.
        CHECK(pics.repeats[0].louderDb == Approx(hba::dsp::gainToDb(0.7 * firstRepeatGain(ping))).margin(1.0e-6));
        CHECK(pics.repeats[1].louderDb ==
              Approx(hba::dsp::gainToDb(0.7 * 0.6 * secondRepeatGain(ping))).margin(1.0e-6));
        const int at = frames(0.05), len = frames(0.2);
        for (const auto [hz, louder] : {std::pair{70.0, true}, std::pair{12000.0, false}}) {
            Stereo in = silence(frames(2.4));
            addBurst(in, hz, 0.5, at, len);
            const auto out = render(p, in);
            const double dry = amplitudeAt(out.l, at, len, hz);
            for (int k = 1; k <= 3; ++k) {
                const auto& r = pics.repeats[static_cast<std::size_t>(k - 1)];
                const int t = at + frames(r.seconds);
                const double heardL = db(amplitudeAt(out.l, t, len, hz) / dry);
                const double heardR = db(amplitudeAt(out.r, t, len, hz) / dry);
                const double drawnL = louder ? r.leftDb : r.leftDb + (r.quieterDb - r.louderDb);
                const double drawnR = louder ? r.rightDb : r.rightDb + (r.quieterDb - r.louderDb);
                INFO(hz << " Hz repeat " << k << ": L " << heardL << " / " << drawnL << ", R " << heardR << " / "
                        << drawnR);
                if (drawnL > -60.0)
                    CHECK(heardL == Approx(drawnL).margin(0.3));
                else
                    CHECK(heardL < -50.0);
                if (drawnR > -60.0)
                    CHECK(heardR == Approx(drawnR).margin(0.3));
                else
                    CHECK(heardR < -50.0);
            }
        }
    }
}

TEST_CASE("The Echo page draws every repeat down to its floor, at any Feedback", "[ui]") {
    for (const float feedback : {0.3f, 0.7f, 0.75f, 0.9f})
        for (const float ping : {0.0f, 0.5f, 1.0f}) {
            Params p = neutral();
            p[ParamId::echo] = 1.0f;
            p[ParamId::feedback] = feedback;
            p[ParamId::echoTilt] = 0.0f;
            p[ParamId::pingPong] = ping;
            const auto pics = Pictured::compute(p, law::Held{}, 0.0, kSr, kBpm, nullptr);
            REQUIRE(pics.repeatCount >= 1);
            const double last = pics.repeats[static_cast<std::size_t>(pics.repeatCount - 1)].louderDb;
            INFO("Feedback " << feedback << ", Ping-Pong " << ping << ": " << pics.repeatCount
                             << " repeats, the last at " << last << " dB");
            CHECK(last >= static_cast<double>(kRepeatFloorDb));
            CHECK(last + db(static_cast<double>(feedback)) < static_cast<double>(kRepeatFloorDb));
        }
}

TEST_CASE("The Echo page draws each repeat's pitch where the main move, Resolve and Climb take it", "[ui][truth]") {
    // An A target in octaves at a wide Reach: each pass pulls the root's partial halfway to its nearest A, then
    // climbs a major third. The second repeat is a tritone up, not the two thirds Climb alone would make. With
    // Shift, the echo is fed the shifted partial, and every repeat starts from there.
    for (const float shift : {0.0f, 5.0f}) {
        INFO("Shift " << shift);
        Params p = neutral();
        p[ParamId::guard] = 0.0f;
        p[ParamId::notes] = 0.0f; // Octaves
        p[ParamId::root] = 9.0f;  // A
        p[ParamId::reach] = 4.0f;
        p[ParamId::shift] = shift;
        p[ParamId::echo] = 0.7f;
        p[ParamId::echoTime] = 6.0f; // 1/4
        p[ParamId::feedback] = 0.6f;
        p[ParamId::resolve] = 0.5f;
        p[ParamId::climb] = 4.0f;
        p[ParamId::echoTilt] = 0.0f;
        p[ParamId::pingPong] = 0.0f;
        const auto pics = Pictured::compute(p, law::Held{}, 0.0, kSr, kBpm, nullptr);
        REQUIRE(pics.repeatCount >= 2);
        CHECK(law::semitonesBetween(pics.stackBaseHz, pics.echoInHz) == Approx(shift).margin(0.05));
        if (shift == 0.0f) {
            CHECK(pics.repeats[0].pitchSt == Approx(4.0).margin(0.05));
            CHECK(pics.repeats[1].pitchSt == Approx(6.0).margin(0.1));
        }
        const int at = frames(0.05), len = frames(0.2);
        Stereo in = silence(frames(1.6));
        addBurst(in, pics.stackBaseHz, 0.5, at, len);
        const auto out = render(p, in);
        for (int k = 1; k <= 2; ++k) {
            const auto& r = pics.repeats[static_cast<std::size_t>(k - 1)];
            const int t = at + frames(r.seconds);
            const double drawn = amplitudeAt(out.l, t, len, pics.echoInHz * std::exp2(r.pitchSt / 12.0));
            const double climbOnly = amplitudeAt(out.l, t, len, pics.stackBaseHz * std::exp2(4.0 * k / 12.0));
            INFO("repeat " << k << " drawn at +" << r.pitchSt << " st from what the echo is fed: " << db(drawn)
                           << " dB; at +" << 4 * k << " st from the root: " << db(climbOnly) << " dB");
            if (k == 1 && shift == 0.0f)
                CHECK(db(drawn) > -40.0);
            else
                CHECK(db(drawn) > db(climbOnly) + 6.0);
        }
    }
}

TEST_CASE("The Output page's tilt is the tilt the engine plays", "[ui][truth]") {
    Params p = neutral();
    p[ParamId::tilt] = 6.0f;
    const auto pics = Pictured::compute(p, law::Held{}, 0.0, kSr, kBpm, nullptr);
    Stereo in = silence(frames(1.0));
    std::vector<double> hzs;
    for (int i = 0; i < kCurvePoints; i += 23)
        hzs.push_back(static_cast<double>(gridHz(i)));
    for (const double hz : hzs)
        addSine(in, hz, 0.05);
    const auto out = render(p, in);
    for (std::size_t j = 0; j < hzs.size(); ++j) {
        const int i = static_cast<int>(j) * 23;
        const double heard = db(amplitudeAt(out.l, frames(0.4), frames(0.5), hzs[j]) / 0.05);
        INFO(hzs[j] << " Hz heard " << heard << " drawn " << pics.tiltDb[static_cast<std::size_t>(i)]);
        CHECK(heard == Approx(static_cast<double>(pics.tiltDb[static_cast<std::size_t>(i)])).margin(0.1));
    }
}

TEST_CASE("A full-scale sine reads 0 dB in the drawn spectra, at its own frequency", "[ui][truth]") {
    Engine e;
    e.prepare(kSr, 512);
    Transport tr{kBpm, 0.0, true};
    Stereo s = silence(frames(0.5));
    addSine(s, 1000.0, 1.0);
    e.process(neutral(), tr, s.l.data(), s.r.data(), static_cast<int>(s.l.size()));
    const auto& t = e.telemetry();
    // The drawn curve's top near the sine, read across a band either side.
    float top = -200.0f;
    for (float hz = 900.0f; hz <= 1100.0f; hz += 0.02f)
        top = std::max(top, binsAt(t.spectrumOut, hz));
    CHECK(top == Approx(0.0f).margin(0.1f));
    CHECK(binsAt(t.spectrumOut, 4000.0f) < -60.0f);
}
