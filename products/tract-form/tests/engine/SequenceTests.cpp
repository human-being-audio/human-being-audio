// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tf/engine.h"
#include "tf/preset.h"

#include <hba/dsp/pitch.h>
#include <hba/dsp/probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <set>
#include <sstream>
#include <vector>

namespace {
using namespace tf;
using P = ParamId;
constexpr double sr = 48000.;

TEST_CASE("The Fseq clock follows host seeks, note starts, lengths and offsets", "[engine][fseq]") {
    Engine engine;
    engine.prepare(sr, 128);
    Params p;
    p[P::sequence] = 1.f;
    std::array<float, 128> l{}, r{};
    auto at = [&](double ppq) {
        engine.process(p, {120., ppq, true}, {}, l.data(), r.data(), 1);
        return engine.telemetry().seqPhase;
    };
    for (int i = 0; i <= 5; ++i) {
        p[P::seqLength] = static_cast<float>(i);
        const auto beats = .5 * static_cast<double>(1 << i);
        CHECK(at(3.25 * beats) == Catch::Approx(.25f));
        CHECK(at(-.25 * beats) == Catch::Approx(.75f));
    }
    p[P::seqPhase] = .25f;
    p[P::seqLength] = 0.f;
    CHECK(at(.125) == Catch::Approx(.5f));
    p[P::seqMode] = static_cast<float>(SequenceMode::retrig);
    engine.noteOn(40, .8f);
    CHECK(at(81.) == Catch::Approx(.25f));
    for (int k = 0; k < 125; ++k)
        engine.process(p, {120., 0., true}, {}, l.data(), r.data(), 120);
    CHECK(at(0.) == Catch::Approx(.500083f).margin(.00001f));
    engine.noteOn(44, .8f);
    CHECK(at(0.) == Catch::Approx(.25f));
}

TEST_CASE("A one-shot Fseq holds the final articulation after the end of the phrase", "[engine][fseq]") {
    Engine engine;
    engine.prepare(sr, 128);
    Params p;
    p[P::sequence] = 1.f;
    p[P::seqLength] = 0.f;
    p[P::seqMode] = static_cast<float>(SequenceMode::once);
    auto seq = defaultFseq();
    seq[0].count = 2;
    seq[0].points[0] = {0.f, -.9f, 0.f, hba::dsp::Segment::line};
    seq[0].points[1] = {.75f, .8f, 0.f, hba::dsp::Segment::line};
    engine.setFseq(seq);
    engine.noteOn(36, 1.f);
    std::array<float, 128> l{}, r{};
    engine.process(p, {}, {}, l.data(), r.data(), 1);
    CHECK(engine.telemetry().played.jaw == Catch::Approx(.05f));
    for (int i = 0; i < 110; ++i)
        engine.process(p, {}, {}, l.data(), r.data(), 128);
    CHECK(engine.telemetry().played.jaw == Catch::Approx(.90f));
    CHECK(engine.telemetry().seqPhase == 1.f);
}

TEST_CASE("A sidechain phrase records without MIDI and transfers no input signal to the output", "[engine][fseq]") {
    Engine engine;
    engine.prepare(sr, 128);
    Params p;
    p[P::follow] = 1.f;
    p[P::seqLength] = 0.f;
    p[P::seqMode] = static_cast<float>(SequenceMode::once);
    std::array<float, 128> l{}, r{};
    auto render = [&](int b) {
        for (int i = 0; i < 128; ++i) {
            const double angle = kTwoPi * static_cast<double>(b * 128 + i) / sr;
            l[static_cast<std::size_t>(i)] = static_cast<float>(.5 * std::sin((b < 48 ? 300. : 740.) * angle));
            r[static_cast<std::size_t>(i)] = static_cast<float>(.45 * std::sin((b < 48 ? 2300. : 1200.) * angle));
        }
        engine.process(p, {}, {}, l.data(), r.data(), 128, {.scL = l.data(), .scR = r.data()});
    };
    for (int b = 0; b < 95; ++b) {
        render(b);
        REQUIRE(engine.telemetry().sidechain);
        REQUIRE(engine.telemetry().peakL == 0.f);
        REQUIRE(engine.telemetry().peakR == 0.f);
    }
    const auto& c = engine.telemetry().capture;
    REQUIRE(c.ready());
    CHECK(c.frames[24].jaw + .3f < c.frames[56].jaw);
    CHECK(c.frames[24].tongue > c.frames[56].tongue + .3f);
    engine.noteOn(36, 1.f);
    for (int b = 95; b < 110; ++b)
        render(b);
    REQUIRE(engine.telemetry().peakL > .01f);
    CHECK(engine.telemetry().played.jaw == Catch::Approx(engine.telemetry().live.jaw));
    engine.process(p, {}, {}, l.data(), r.data(), 128);
    CHECK_FALSE(engine.telemetry().sidechain);
    CHECK(engine.telemetry().played.level == 0.f);
    CHECK(c.filled == 0);
}

TEST_CASE("A complete take survives the next partial phrase and a stopped, silent sidechain", "[engine][fseq]") {
    Engine e;
    e.prepare(sr, 128);
    Params p;
    p[P::seqLength] = 0.f;
    std::array<float, 128> l{}, r{};
    auto play = [&](int block, double hz, bool playing) {
        for (std::size_t n = 0; n < l.size(); ++n) {
            const double time = (static_cast<double>(block * 128) + static_cast<double>(n)) / sr;
            l[n] = static_cast<float>(.25 * std::sin(kTwoPi * hz * time));
        }
        e.process(p, {120., 2. * block * 128 / sr, playing}, {}, l.data(), r.data(), 128, {.scL = l.data()});
    };
    for (int b = 0; b < 94; ++b)
        play(b, 310., true);
    const auto& capture = e.telemetry().capture;
    REQUIRE(capture.ready());
    REQUIRE(capture.audible());
    const auto first = capture.curves();
    for (int b = 94; b < 140; ++b)
        play(b, 760., true);
    REQUIRE(capture.curves() == first);
    for (int b = 140; b < 350; ++b)
        play(b, 0., false);
    CHECK(e.telemetry().live.level == 0.f);
    CHECK(capture.curves() == first);
    for (int b = 350; b < 500; ++b)
        play(b, 760., true);
    REQUIRE(capture.ready());
    CHECK(capture.frames[20].jaw > .65f);
    p[P::seqLength] = 1.f;
    play(500, 760., true);
    CHECK_FALSE(capture.ready());
}

TEST_CASE("A transport seek cannot splice two unrelated halves into one captured phrase", "[engine][fseq]") {
    Engine e;
    e.prepare(sr, 6000);
    Params p;
    p[P::seqLength] = 0.f;
    std::array<float, 6000> l{}, r{};
    auto play = [&](double ppq) {
        for (std::size_t i = 0; i < l.size(); ++i)
            l[i] = static_cast<float>(.22 * std::sin(kTwoPi * 390. * static_cast<double>(i) / sr));
        e.process(p, {120., ppq, true}, {}, l.data(), r.data(), 6000, {.scL = l.data()});
    };
    play(0.);
    play(8.25);
    REQUIRE_FALSE(e.telemetry().capture.ready());
    play(8.5);
    CHECK(e.telemetry().capture.ready());
}

TEST_CASE("A tempo ramp does not interrupt the phrase the sidechain is recording", "[engine][fseq]") {
    Engine e;
    e.prepare(sr, 4096);
    Params p;
    p[P::seqLength] = 2.f; // two beats
    std::array<float, 4096> l{}, r{};
    double ppq = 0., bpm = 120.;
    for (int block = 0; block < 16; ++block) {
        for (std::size_t i = 0; i < l.size(); ++i)
            l[i] = static_cast<float>(.22 * std::sin(kTwoPi * 390. * static_cast<double>(i) / sr));
        e.process(p, {bpm, ppq, true, 4., 0., 4096. / sr}, {}, l.data(), r.data(), 4096, {.scL = l.data()});
        const double next = bpm + 10. * 4096. / sr;
        ppq += .5 * (bpm + next) * 4096. / (60. * sr);
        bpm = next;
    }
    REQUIRE(ppq > 2.);
    CHECK(e.telemetry().capture.ready());
}

TEST_CASE("A tempo halved inside a block does not interrupt the phrase the sidechain is recording", "[engine][fseq]") {
    Engine e;
    e.prepare(sr, 4096);
    Params p;
    p[P::seqLength] = 2.f; // two beats
    std::array<float, 4096> l{}, r{};
    double ppq = 0., bpm = 174.;
    for (int block = 0; block < 14; ++block) {
        for (std::size_t i = 0; i < l.size(); ++i)
            l[i] = static_cast<float>(.22 * std::sin(kTwoPi * 390. * static_cast<double>(i) / sr));
        e.process(p, {bpm, ppq, true, 4., 0., 4096. / sr}, {}, l.data(), r.data(), 4096, {.scL = l.data()});
        const double next = block < 4 ? 174. : 87.;
        ppq += next * 4096. / (60. * sr);
        bpm = next;
    }
    REQUIRE(ppq > 2.);
    REQUIRE(ppq < 3.);
    CHECK(e.telemetry().capture.ready());
}

TEST_CASE("Even a 400 BPM eighth note captures every articulation frame at low host rates", "[engine][fseq]") {
    constexpr int rate = 24000, count = 1800;
    Engine e;
    e.prepare(rate, count);
    Params p;
    p[P::seqLength] = 0.f;
    std::array<float, count> l{}, r{};
    for (int i = 0; i < count; ++i)
        l[static_cast<std::size_t>(i)] = static_cast<float>(.3 * std::sin(kTwoPi * 310. * i / rate));
    e.process(p, {400., 0., true}, {}, l.data(), r.data(), count, {.scL = l.data()});
    REQUIRE(e.telemetry().capture.ready());
}

void checkOpening(const std::vector<float>& mono) {
    // Five periods of the held F at each of Mouthprint's first two vowels.
    const auto f0 = hba::dsp::midiToHz(41);
    const auto n = static_cast<std::size_t>(std::lround(5. * sr / f0));
    const auto peak = [&](double seconds, int first, int last) {
        const auto* x = mono.data() + static_cast<std::size_t>(seconds * sr) - n / 2;
        double best = 0.;
        int harmonic = 0;
        for (int h = first; h <= last; ++h) {
            const double amplitude =
                2. * std::abs(hba::dsp::probe::spectrumAt(x, n, f0 * h, sr)) / static_cast<double>(n);
            if (amplitude > best) {
                harmonic = h;
                best = amplitude;
            }
        }
        INFO("Time " << seconds << ", band " << first << ".." << last);
        CHECK(best > .012);
        return harmonic;
    };
    const auto f1Open = peak(.12, 3, 9), f1Closed = peak(.27, 3, 9);
    const auto f2Open = peak(.12, 10, 28), f2Closed = peak(.27, 10, 28);
    CAPTURE(f0, f1Open, f1Closed, f2Open, f2Closed);
    CHECK(f1Open >= f1Closed + 3);
    CHECK(f2Closed >= f2Open + 7);
    CHECK(peak(.12, 1, 2) == 1);
    CHECK(peak(.27, 1, 2) == 1);
}

TEST_CASE("The factory bank recalls all four Fseq lanes and eight macros, and the first note speaks",
          "[engine][presets]") {
    const std::string root = std::string(TF_PRESET_DIR) + "/";
    std::ifstream order(root + "programs.txt");
    REQUIRE(order.good());
    std::set<std::string> names;
    constexpr int block = 128;
    std::array<int, 5> modes{};
    std::set<std::array<int, kPatternSteps>> scores;
    Engine e;
    e.prepare(sr, block);
    for (std::string file; order >> file;) {
        CAPTURE(file);
        std::ifstream stream(root + file);
        REQUIRE(stream.good());
        std::ostringstream json;
        json << stream.rdbuf();
        std::string error;
        const auto patch = parsePreset(json.str(), &error);
        INFO(error);
        REQUIRE(patch);
        CHECK(names.insert(patch->name).second);
        const int mode = patch->params.choice(P::patternMode);
        ++modes[static_cast<std::size_t>(mode)];
        if (mode != 0) {
            std::array<int, kPatternSteps> score{};
            for (int i = 0; i < kPatternSteps; ++i)
                score[static_cast<std::size_t>(i)] =
                    static_cast<float>(i) >= patch->params[P::patternLength] || patch->params[stepVelocity(i)] == 0.f
                        ? -50
                        : static_cast<int>(patch->params[stepPitch(i)]);
            CHECK(scores.insert(score).second);
        }
        const auto saved = parsePreset(serializePreset(*patch));
        REQUIRE(saved);
        CHECK_FALSE(patch->genre.empty());
        CHECK(patch->bpm >= 20);
        CHECK(saved->searchTerms() == patch->searchTerms());
        CHECK(saved->params == patch->params);
        CHECK(saved->sequence == patch->sequence);
        CHECK(saved->routes == patch->routes);
        CHECK(saved->macroNames == patch->macroNames);
        for (int i = 0; i < kMacroCount; ++i) {
            const auto& routes = patch->routes;
            CHECK(std::any_of(routes.begin(), routes.end(),
                              [i](const ModRoute& r) { return r.active() && r.source == macroSource(i); }));
        }
        e.reset();
        e.setRoutes(patch->routes);
        e.setModCurves(patch->curves);
        e.setFseq(patch->sequence);
        Transport tr{172., 0., true};
        e.prepareInput(patch->params, tr);
        e.noteOn(41, .90f);
        std::array<float, block> l{}, r{};
        std::vector<float> mono;
        float peak = 0.f;
        bool finite = true;
        for (int b = 0; b < 150; ++b) {
            tr.ppq = b * block * tr.bpm / (60. * sr);
            e.process(patch->params, tr, {}, l.data(), r.data(), block);
            for (std::size_t i = 0; i < l.size(); ++i) {
                finite &= std::isfinite(l[i]) && std::isfinite(r[i]);
                peak = std::max({peak, std::abs(l[i]), std::abs(r[i])});
                if (patch->name == FactoryOrder::opening)
                    mono.push_back(.5f * (l[i] + r[i]));
            }
        }
        CHECK(finite);
        CHECK(peak > .01f);
        CHECK(peak < 1.f);
        if (!mono.empty())
            checkOpening(mono);
    }
    CHECK(names.contains(std::string(FactoryOrder::opening)));
    CHECK(names.size() >= 100);
    CHECK(modes[0] >= 50);
    CHECK(modes[1] >= 30);
    for (std::size_t i = 2; i < modes.size(); ++i)
        CHECK(modes[i] >= 3);
}
} // namespace
