// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "hl/filter_law.h"
#include "hl/modulation.h"
#include "hl/params.h"
#include "hl/preset.h"
#include "hl/shaper_law.h"
#include "hl/wavetables.h"

#include <hba/dsp/stft.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <complex>
#include <functional>
#include <limits>
#include <vector>

TEST_CASE("Parameter table invariants and formatting round-trip", "[core]") {
    int featured = 0;
    for (std::size_t i = 0; i < hl::kParamCount; ++i) {
        const auto& s = hl::kParams[i];
        REQUIRE(static_cast<std::size_t>(s.id) == i);
        REQUIRE(!s.key.empty());
        REQUIRE(!s.name.empty());
        REQUIRE(hl::findParam(s.key) == s.id);
        if (s.featured)
            ++featured;

        const float normDef = hl::toNormalized(s, s.def);
        REQUIRE(normDef >= -1.0e-5f);
        REQUIRE(normDef <= 1.00001f);
        const float back = hl::fromNormalized(s, normDef);
        CHECK(back == Catch::Approx(s.def).margin(std::max(1.0e-3f, 1.0e-3f * std::abs(s.max - s.min))));

        const std::string text = hl::formatValue(s, s.def);
        REQUIRE(!text.empty());
        const auto parsed = hl::parseValue(s, text);
        REQUIRE(parsed.has_value());
    }
    CHECK(featured == hl::kFeaturedCount);
    CHECK(hl::kAutomatableCount == 141);
}

namespace {
// What every preset carries before its matrix: the schema and the bank.
const std::string kPresetHead = R"({"schemaVersion":2,"params":{"oscABank":"Original"},)";
} // namespace

TEST_CASE("An unreadable via source cannot turn a preset route up to full strength", "[core][preset]") {
    std::string error;
    CHECK_FALSE(hl::parsePreset(
        kPresetHead + R"("modMatrix":[{"source":"Velocity","dest":"filt1Cutoff","amount":-1,"via":"Unknown"}]})",
        &error));
    CHECK(error.find("route 1") != std::string::npos);
}

TEST_CASE("Preset imports report the bad slot and reject an oversized matrix", "[core][preset]") {
    const std::string route = R"({"source":"Velocity","dest":"filt1Cutoff","amount":-1})";
    std::string list = kPresetHead + R"("modMatrix":[)" + route;
    for (const auto* bad : {R"({"source":"Velocity","dest":"typo","amount":-1})",
                            R"({"source":"Velocity","dest":"filt1Cutoff","amount":-1,"map":"invalid"})",
                            R"({"source":"Velocity","dest":"filt1Cutoff"})", "null"}) {
        CAPTURE(bad);
        std::string error;
        CHECK_FALSE(hl::parsePreset(list + "," + bad + "]}", &error));
        CHECK(error.find("route 2") != std::string::npos);
    }
    for (int i = 1; i < hl::kModSlotCount; ++i)
        list += "," + route;
    const auto full = hl::parsePreset(list + "]}");
    REQUIRE(full);
    CHECK(full->routes.back().source == hl::ModSource::vel);
    CHECK_FALSE(hl::parsePreset(list + "," + route + "]}"));
    CHECK_FALSE(hl::parsePreset(kPresetHead + R"("modMatrix":{}})"));
}

TEST_CASE("A preset names its schema and its bank, or is refused", "[core][preset]") {
    const auto contrast =
        hl::parsePreset(R"({"schemaVersion":2,"params":{"oscABank":"Contrast","oscATable":"Liquid Metal"}})");
    REQUIRE(contrast);
    CHECK(contrast->params.wavetableIndex() == 31);

    std::string why;
    CHECK_FALSE(hl::parsePreset(R"({"schemaVersion":2,"params":{}})", &why));
    CHECK(why == "preset requires a known Osc A bank");
    CHECK_FALSE(hl::parsePreset(R"({"schemaVersion":2,"params":{"oscABank":"Missing"}})"));
    CHECK_FALSE(hl::parsePreset(R"({"schemaVersion":1,"params":{"oscATable":"Liquid Metal"}})", &why));
    CHECK(why == "Nitride requires a version 2 preset with an Osc A bank");
    CHECK_FALSE(hl::parsePreset(R"({"params":{"oscABank":"Original"}})"));
    CHECK_FALSE(hl::parsePreset(R"({"schemaVersion":3,"params":{"oscABank":"Original"}})", &why));
    CHECK(why == "preset requires a newer version of Nitride");
    CHECK_FALSE(hl::parsePreset(R"({"schemaVersion":"2","params":{"oscABank":"Original"}})"));
    CHECK_FALSE(hl::parsePreset(R"({"schemaVersion":4294967298,"params":{"oscABank":"Original"}})"));

    // What Nitride writes is what it reads: one version, and the bank whichever it is.
    for (const float bank : {0.0f, 1.0f}) {
        hl::Preset preset;
        preset.params[hl::ParamId::oscABank] = bank;
        const std::string json = hl::serializePreset(preset);
        CHECK(json.find("\"schemaVersion\": 2") != std::string::npos);
        CHECK(json.find("\"oscABank\"") != std::string::npos);
        const auto back = hl::parsePreset(json);
        REQUIRE(back);
        CHECK(back->params[hl::ParamId::oscABank] == bank);
    }
}

TEST_CASE("Echo and Phaser Feedback end where the engine stops them, and a preset past the end loads at it",
          "[core][preset]") {
    const auto past = hl::parsePreset(
        R"({"schemaVersion":2,"params":{"oscABank":"Original","echoFeedback":0.92,"phaserFeedback":-0.85}})");
    REQUIRE(past);
    CHECK(past->params[hl::ParamId::echoFeedback] == 0.90f);
    CHECK(past->params[hl::ParamId::phaserFeedback] == -0.82f);
    CHECK(hl::clampValue(hl::spec(hl::ParamId::phaserFeedback), 0.85f) == 0.82f);
}

TEST_CASE("Preset JSON serialization round-trips parameters, macros, routes, and curves", "[core]") {
    hl::Preset p;
    p.name = "Silver Prism";
    p.category = "Keys";
    p.params[hl::ParamId::oscATable] = 2.0f;
    p.params[hl::ParamId::oscABank] = 1.0f;
    p.params[hl::ParamId::oscAPos] = 0.64f;
    p.params[hl::ParamId::oscBFmAmt] = 0.42f;
    p.params[hl::ParamId::filt1Cutoff] = 1850.0f;
    p.params[hl::ParamId::filt2Model] = 5.0f;
    p.macroNames[0] = "Shimmer";
    p.macroNames[7] = "Space";

    const auto dst = hl::findModDest("filt1Cutoff");
    REQUIRE(dst.has_value());
    p.routes[0] = hl::ModRoute{hl::ModSource::macro1, *dst, 0.55f, {}, hl::ModSource::wheel};
    p.routes[0].map.count = 3;
    p.routes[0].map.points[0] = {0.0f, 0.0f, 0.0f, hba::dsp::Segment::smooth};
    p.routes[0].map.points[1] = {0.5f, 0.72f, 0.0f, hba::dsp::Segment::smooth};
    p.routes[0].map.points[2] = {1.0f, 1.0f, 0.0f, hba::dsp::Segment::smooth};

    const std::string json = hl::serializePreset(p);
    std::string err;
    const auto back = hl::parsePreset(json, &err);
    INFO(err);
    REQUIRE(back.has_value());
    CHECK(back->params.wavetableIndex() == 18);
    CHECK(back->name == p.name);
    CHECK(back->category == p.category);
    CHECK(back->params[hl::ParamId::oscATable] == Catch::Approx(2.0f));
    CHECK(back->params[hl::ParamId::oscAPos] == Catch::Approx(0.64f).margin(1e-3f));
    CHECK(back->params[hl::ParamId::filt1Cutoff] == Catch::Approx(1850.0f).margin(1.0f));
    CHECK(back->macroNames[0] == "Shimmer");
    CHECK(back->routes[0].source == hl::ModSource::macro1);
    CHECK(back->routes[0].via == hl::ModSource::wheel);
    CHECK(back->routes[0].amount == Catch::Approx(0.55f).margin(1e-3f));
    CHECK(back->routes[0].map.count == 3);
}

TEST_CASE("All 32 wavetables are finite, zero-mean, bounded, and octave mip-limited", "[core]") {
    const auto& bank = hl::wavetableBank();
    REQUIRE(bank.tables.size() == 32);
    for (int ti = 0; ti < hl::kWavetableCount; ++ti) {
        for (int fi = 0; fi < hl::kWtFrames; ++fi) {
            const auto& mip0 =
                bank.tables[static_cast<std::size_t>(ti)].frames[static_cast<std::size_t>(fi)].mips[0].data;
            double sum = 0.0;
            double sumSq = 0.0;
            for (int n = 0; n < hl::kWtSamples; ++n) {
                const double v = mip0[static_cast<std::size_t>(n)];
                REQUIRE(std::isfinite(v));
                REQUIRE(std::abs(v) <= 1.26);
                sum += v;
                sumSq += v * v;
            }
            CHECK(std::abs(sum / static_cast<double>(hl::kWtSamples)) < 0.02);
            const double rms = std::sqrt(sumSq / static_cast<double>(hl::kWtSamples));
            CHECK(rms > 0.20);
            CHECK(rms < 0.72);
        }
    }
}

TEST_CASE("Contrast tables have distinct spectra and a moving scan", "[core]") {
    const auto& tables = hl::wavetableBank().tables;
    const auto distance = [](const hl::WavetableFrame& a, const hl::WavetableFrame& b) {
        double power = 0;
        for (std::size_t n = 0; n < hl::kWtSamples; ++n) {
            const double delta = a.mips[0].data[n] - b.mips[0].data[n];
            power += delta * delta;
        }
        return std::sqrt(power / hl::kWtSamples);
    };
    for (std::size_t i = hl::kTablesPerBank; i < tables.size(); ++i) {
        const auto& frames = tables[i].frames;
        CAPTURE(i);
        CHECK(distance(frames.front(), frames.back()) > 0.1);
        for (std::size_t j = 0; j < i; ++j) {
            CAPTURE(j);
            CHECK(distance(frames[hl::kWtFrames / 2], tables[j].frames[hl::kWtFrames / 2]) > 0.05);
        }
    }
}

TEST_CASE("Reading a table plays each of its harmonics within 0.05 dB", "[core][truth]") {
    // The four-point read is a lowpass over the table's own samples: with 256 of them the 96th harmonic came out
    // 2.3 dB down. Each harmonic the first mip holds is read back here at a phase step inside that mip's range and
    // compared with the table's own.
    constexpr int kRead = 8192;
    constexpr int kCycles = 23;
    const double step = static_cast<double>(kCycles) / kRead;
    REQUIRE(hl::wavetableMipForInc(step) == 0);
    const auto bin = [](const std::vector<double>& x, int cycles) {
        const std::complex<double> turn = std::polar(1.0, -6.283185307179586 * cycles / static_cast<double>(x.size()));
        std::complex<double> phasor{1.0, 0.0}, sum{};
        for (const double v : x) {
            sum += v * phasor;
            phasor *= turn;
        }
        return std::abs(sum) / (0.5 * static_cast<double>(x.size()));
    };
    const auto& bank = hl::wavetableBank();
    double worstDb = 0.0;
    for (int table = 0; table < hl::kWavetableCount; ++table) {
        for (const int frame : {0, hl::kWtFrames - 1}) {
            const auto& data =
                bank.tables[static_cast<std::size_t>(table)].frames[static_cast<std::size_t>(frame)].mips[0].data;
            const std::vector<double> own(data.begin(), data.end());
            std::vector<double> read(kRead);
            for (int n = 0; n < kRead; ++n) {
                const double phase = static_cast<double>(n) * step;
                read[static_cast<std::size_t>(n)] = hl::readWavetableWrapped(
                    bank, table, static_cast<double>(frame) / (hl::kWtFrames - 1), phase - std::floor(phase), 0);
            }
            std::array<double, 129> level{};
            double top = 0.0;
            for (int h = 1; h <= 128; ++h) {
                level[static_cast<std::size_t>(h)] = bin(own, h);
                top = std::max(top, level[static_cast<std::size_t>(h)]);
            }
            for (int h = 1; h <= 128; ++h) {
                if (level[static_cast<std::size_t>(h)] < 1.0e-3 * top)
                    continue;
                const double db = 20.0 * std::log10(bin(read, h * kCycles) / level[static_cast<std::size_t>(h)]);
                worstDb = std::max(worstDb, std::abs(db));
            }
        }
    }
    CAPTURE(worstDb);
    CHECK(worstDb < 0.05);
}

TEST_CASE("Every mip removes harmonics above its octave limit", "[core]") {
    const hba::dsp::RealFft<hl::kWtSamples> fft;
    for (const auto& table : hl::wavetableBank().tables) {
        for (const auto& frame : table.frames) {
            for (std::size_t m = 1; m < frame.mips.size(); ++m) {
                auto real = frame.mips[m].data;
                std::array<float, hl::kWtSamples> imag{};
                fft.transformComplex(real.data(), imag.data(), false);
                const std::size_t nyquist = hl::kWtSamples / 2;
                double residual = std::abs(real[0]);
                for (std::size_t k = (nyquist >> m) + 1; k <= nyquist; ++k)
                    residual += std::abs(real[k]) + std::abs(imag[k]);
                CHECK(residual / hl::kWtSamples < 1.0e-5);
            }
        }
    }
}

TEST_CASE("Osc B's Saw and Pulse read their shape at the phase their feedback bends", "[core]") {
    for (double fb : {0.25, 0.6, 1.0}) {
        for (double phase = 0.01; phase < 1.0; phase += 0.0371) {
            CAPTURE(fb, phase);
            const double bent = hl::oscBEdgeFeedbackPhase(phase, fb);
            hl::OscBMemory memory;
            CHECK(hl::oscBSample(memory, hl::OscBShape::saw, phase, 0.0, fb) ==
                  Catch::Approx(2.0 * bent - 1.0).margin(1.0e-12));
            CHECK(hl::oscBSample(memory, hl::OscBShape::pulse, phase, 0.0, fb) == (bent < 0.5 ? 0.88 : -0.88));
        }
    }
}

namespace {

// Osc A's pitch under full FM, in cents of the note, averaged over Osc B's whole cycles between two times.
double fmPitchCents(hl::OscBShape shape, double inc, double sampleRate, double fromSec, double toSec,
                    const std::function<double(double)>& feedbackAt) {
    const auto& settled = hl::oscBSettled();
    hl::OscBState state;
    double phase = 0.0, sum = 0.0, firstSum = 0.0, lastSum = 0.0, firstAt = -1.0, lastAt = -1.0;
    if (fromSec == 0.0)
        firstAt = 0.0;
    const int last = static_cast<int>(toSec * sampleRate);
    for (int n = 0; n < last; ++n) {
        phase = hl::wrapPhase01(phase + inc);
        const double fm = hl::tickOscB(state, settled, shape, phase, inc, feedbackAt(n / sampleRate)).fm;
        if (phase < inc) {
            const double past = phase / inc;
            lastSum = sum + (1.0 - past) * fm;
            lastAt = n + 1.0 - past;
            if (firstAt < 0.0 && n >= fromSec * sampleRate) {
                firstSum = lastSum;
                firstAt = lastAt;
            }
        }
        sum += fm;
    }
    REQUIRE(lastAt > firstAt);
    return 1200.0 * std::log2(hl::linearFmFactor(1.0, (lastSum - firstSum) / (lastAt - firstAt)));
}

} // namespace

TEST_CASE("Osc B's feedback leaves Osc A's pitch alone, from the first 50 ms of a note", "[core][truth]") {
    for (int s = 0; s < static_cast<int>(hl::OscBShape::count); ++s) {
        const auto shape = static_cast<hl::OscBShape>(s);
        for (const double sampleRate : {44100.0, 48000.0, 96000.0, 192000.0}) {
            for (const double hz : {65.406, 261.626, 1046.502, 2093.005}) {
                for (const double ratio : {1.0, 2.0, 4.0}) {
                    for (const double feedback : {0.05, 0.3, 0.6, 0.8, 1.0}) {
                        const double inc = hz * ratio / sampleRate;
                        const auto held = [feedback](double) { return feedback; };
                        CAPTURE(s, sampleRate, hz, ratio, feedback);
                        CHECK(std::abs(fmPitchCents(shape, inc, sampleRate, 0.0, 0.05, held)) < 10.0);
                        CHECK(std::abs(fmPitchCents(shape, inc, sampleRate, 0.3, 0.6, held)) < 5.0);
                    }
                }
            }
        }
    }
}

TEST_CASE("Turning Osc B's feedback up does not bend Osc A", "[core][truth]") {
    for (int s = 0; s < static_cast<int>(hl::OscBShape::count); ++s) {
        for (const double hz : {65.406, 261.626, 1046.502}) {
            const auto turned = [](double sec) { return std::min(1.0, sec / 0.5); };
            CAPTURE(s, hz);
            // The mean is held from the start of each cycle, so it trails a turn by half of one: most on a low note.
            CHECK(std::abs(fmPitchCents(static_cast<hl::OscBShape>(s), hz / 96000.0, 96000.0, 0.0, 0.5, turned)) <
                  20.0);
        }
    }
}

TEST_CASE("Without feedback Osc B modulates with exactly what it plays", "[core]") {
    const auto& settled = hl::oscBSettled();
    for (int s = 0; s < static_cast<int>(hl::OscBShape::count); ++s) {
        const auto shape = static_cast<hl::OscBShape>(s);
        hl::OscBState state;
        hl::OscBMemory memory;
        double phase = 0.0;
        for (int n = 0; n < 4000; ++n) {
            phase = hl::wrapPhase01(phase + 0.0137);
            const auto played = hl::tickOscB(state, settled, shape, phase, 0.0137, 0.0);
            const double plain = hl::oscBSample(memory, shape, phase, 0.0137, 0.0);
            REQUIRE(played.heard == plain);
            REQUIRE(played.fm == plain);
        }
    }
}

TEST_CASE("The oscillator picture moves Osc A's phase by the running sum of Osc B, 3.5 times the amount",
          "[core][truth]") {
    constexpr double kTwoPi = 6.28318530717958647692;
    constexpr int kN = 128;
    constexpr int kStride = hl::kOscPictureSteps / kN;
    const auto& bank = hl::wavetableBank();
    const double incA = 1.0 / hl::kOscPictureSteps;
    for (const double ratio : {1.0, 2.0, 3.0, 0.5}) {
        for (const double fm : {0.0, 0.25, 1.0}) {
            std::array<float, kN> wave{};
            hl::sampleOscDisplayWave(wave, 1, 0.3, hl::OscModMode::clean, 0.0, hl::OscBShape::sine, fm, 0.0, ratio);
            const double theta = kTwoPi * ratio * incA;
            double worst = 0.0;
            for (int i = 0; i < kN; ++i) {
                // The sum of sin(k theta) over the n samples played so far, in closed form.
                const double n = static_cast<double>(i * kStride + 1);
                const double sum =
                    (std::cos(0.5 * theta) - std::cos((n + 0.5) * theta)) / (2.0 * std::sin(0.5 * theta));
                const double phase = n * incA + hl::kLinearFmIndex * fm * incA * sum;
                const double want = hl::readWavetable(bank, 1, 0.3, phase, hl::oscAMipForFm(incA, fm));
                worst = std::max(worst, std::abs(static_cast<double>(wave[static_cast<std::size_t>(i)]) - want));
            }
            CAPTURE(ratio, fm);
            CHECK(worst < 1.0e-4);
        }
    }
    // As a continuous law that sum is the integral of Osc B: a swing of 3.5 * amount / (pi * ratio) cycles.
    const double theta = kTwoPi * 2.0 * incA;
    const double swing = hl::kLinearFmIndex * incA * (std::cos(0.5 * theta) + 1.0) / (2.0 * std::sin(0.5 * theta));
    CHECK(swing == Catch::Approx(hl::kLinearFmIndex / (3.14159265358979323846 * 2.0)).epsilon(1.0e-4));
}

TEST_CASE("Shaper first antiderivatives match raw nonlinearities numerically", "[core]") {
    constexpr double h = 1.0e-5;
    for (int m = 0; m < static_cast<int>(hl::DriveMode::count); ++m) {
        const auto mode = static_cast<hl::DriveMode>(m);
        for (double u : {-1.8, -1.1, -0.75, -0.25, 0.0, 0.25, 0.75, 1.1, 1.8}) {
            const double deriv = (hl::shaperF1(mode, u + h) - hl::shaperF1(mode, u - h)) / (2.0 * h);
            const double exact = hl::shaperRaw(mode, u);
            CHECK(deriv == Catch::Approx(exact).margin(1.0e-4));
        }
    }
}

TEST_CASE("AdaaShaper handles live DriveMode switches at tiny du and non-finite inputs without spikes", "[core]") {
    hl::AdaaShaper sh;
    sh.reset();
    // Prime in Quartic at x = 0.65, then switch across every mode with tiny du = 1e-5 where a stale F1 would explode!
    double x = 0.65;
    const double y0 = sh.process(hl::DriveMode::quartic, 0.85, x);
    REQUIRE(std::isfinite(y0));
    for (hl::DriveMode m : {hl::DriveMode::cubic, hl::DriveMode::waveWrap, hl::DriveMode::sineClip,
                            hl::DriveMode::quartic, hl::DriveMode::clean, hl::DriveMode::waveWrap}) {
        x += 1.0e-5;
        const double y = sh.process(m, 0.85, x);
        REQUIRE(std::isfinite(y));
        CHECK(std::abs(y) < 1.5);
    }
    CHECK(sh.process(hl::DriveMode::quartic, 0.9, std::numeric_limits<double>::quiet_NaN()) == 0.0);
    CHECK(std::isfinite(sh.process(hl::DriveMode::quartic, 0.9, 1.0e6)));
}

TEST_CASE("Choice parser accepts ergonomic ASCII fallbacks for Unicode symbols", "[core]") {
    const auto q2 = hl::parseValue(hl::spec(hl::ParamId::quality), "2x");
    const auto q4 = hl::parseValue(hl::spec(hl::ParamId::quality), "4X");
    REQUIRE(q2.has_value());
    REQUIRE(q4.has_value());
    CHECK(*q2 == Catch::Approx(1.0f));
    CHECK(*q4 == Catch::Approx(2.0f));

    const auto b12 = hl::parseValue(hl::spec(hl::ParamId::bendRange), "12");
    const auto b12st = hl::parseValue(hl::spec(hl::ParamId::bendRange), "+-12 st");
    const auto b48 = hl::parseValue(hl::spec(hl::ParamId::bendRange), "48 st");
    REQUIRE(b12.has_value());
    REQUIRE(b12st.has_value());
    REQUIRE(b48.has_value());
    CHECK(*b12 == Catch::Approx(2.0f));
    CHECK(*b12st == Catch::Approx(2.0f));
    CHECK(*b48 == Catch::Approx(4.0f));

    const auto rHalf = hl::parseValue(hl::spec(hl::ParamId::mod1Ratio), "/2");
    const auto r2x = hl::parseValue(hl::spec(hl::ParamId::mod1Ratio), "2x");
    REQUIRE(rHalf.has_value());
    REQUIRE(r2x.has_value());
    CHECK(*rHalf == Catch::Approx(2.0f));
    CHECK(*r2x == Catch::Approx(4.0f));
}
