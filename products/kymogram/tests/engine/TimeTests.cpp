// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Time, measured: Stretch and Beats keep the key's pitch at every Speed while Varispeed moves it like tape, a sound
// played once lasts its source over Speed, the grains sum to a steady level, automating Speed never clicks, Beats
// keeps each hit on its transient, and a slice plays whole, choked or faded as set.
#include "vn/engine.h"
#include "vn/sample.h"
#include "vn/stretch_law.h"

#include "support.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <numbers>
#include <vector>

namespace {

using namespace vn::test;

constexpr double kFs = 48000.0;
constexpr double kToneHz = 330.0;

// A player's sample of a steady sine, `seconds` long.
std::shared_ptr<vn::SampleData> toneSample(double seconds) {
    std::vector<float> tone(static_cast<std::size_t>(seconds * 44100.0));
    for (std::size_t i = 0; i < tone.size(); ++i)
        tone[i] =
            static_cast<float>(0.6 * std::sin(2.0 * std::numbers::pi * kToneHz * static_cast<double>(i) / 44100.0));
    return vn::buildUserSample(tone, 44100.0, "tone", nullptr);
}

// The tone's root key, and the pitch that key plays.
int rootKey(const vn::SampleData& s) {
    return static_cast<int>(std::lround(69.0 + 12.0 * std::log2(s.rootHz / 440.0)));
}
double rootPitch(const vn::SampleData& s) {
    return s.rootHz * std::exp2((static_cast<double>(rootKey(s)) - (69.0 + 12.0 * std::log2(s.rootHz / 440.0))) / 12.0);
}

vn::Params toneParams(vn::TimeMode mode, float speed) {
    auto p = dryParams();
    p[vn::ParamId::source] = static_cast<float>(vn::kUserSource);
    p[vn::ParamId::playMode] = static_cast<float>(vn::PlayMode::chromatic);
    p[vn::ParamId::start] = 0.0f;
    p[vn::ParamId::loopLength] = 1.0f;
    p[vn::ParamId::loopXfade] = 0.0f;
    p[vn::ParamId::dacClock] = 48000.0f;
    p[vn::ParamId::timeMode] = static_cast<float>(mode);
    p[vn::ParamId::timeSpeed] = speed;
    return p;
}

struct ToneRig {
    std::shared_ptr<vn::SampleData> sample;
    vn::Engine engine;
    explicit ToneRig(double seconds) : sample(toneSample(seconds)) {
        engine.prepare(kFs, kBlock);
        engine.setUserSample(sample, 1);
    }
};

int blocksFor(double seconds) { return static_cast<int>(std::ceil(seconds * kFs / kBlock)); }

double peakOf(const std::vector<float>& x, std::size_t from, std::size_t to) {
    double peak = 0.0;
    for (std::size_t i = from; i < std::min(to, x.size()); ++i)
        peak = std::max(peak, std::abs(static_cast<double>(x[i])));
    return peak;
}

// Seconds until the render last rises above a twentieth of its peak (-26 dB: past it only the filters ring).
double soundingSeconds(const std::vector<float>& x) {
    const double floor = 0.05 * peakOf(x, 0, x.size());
    std::size_t last = 0;
    for (std::size_t i = 0; i < x.size(); ++i)
        if (std::abs(static_cast<double>(x[i])) > floor)
            last = i;
    return static_cast<double>(last) / kFs;
}

// The largest step from one sample to the next, against the steepest a sine of this peak at `hz` takes: a click
// shows as a step far steeper than the tone.
double steepness(const std::vector<float>& x, std::size_t from, std::size_t to, double hz) {
    double worst = 0.0;
    for (std::size_t i = std::max<std::size_t>(from, 1); i < std::min(to, x.size()); ++i)
        worst = std::max(worst, std::abs(static_cast<double>(x[i]) - static_cast<double>(x[i - 1])));
    return worst / (peakOf(x, from, to) * 2.0 * std::numbers::pi * hz / kFs);
}

// The level's ripple in dB: the tone's loudest cycle against its quietest (each window a little over a cycle, so
// each holds one peak whatever its phase).
double rippleDb(const std::vector<float>& x, std::size_t from, std::size_t to) {
    const auto cycle = static_cast<std::size_t>(std::ceil(1.02 * kFs / kToneHz));
    double lo = 1.0e30, hi = 0.0;
    for (std::size_t a = from; a + cycle <= std::min(to, x.size()); a += cycle) {
        const double peak = peakOf(x, a, a + cycle);
        lo = std::min(lo, peak);
        hi = std::max(hi, peak);
    }
    return 20.0 * std::log10(hi / std::max(lo, 1.0e-30));
}

} // namespace

TEST_CASE("Each grain fades in over exactly the ticks the one before fades out, so the two always sum to one",
          "[time]") {
    for (double smooth : {0.0, 0.35, 1.0}) {
        const double len = 1000.0;
        const double fade = vn::stretch::fadeShare(smooth) * len;
        const double hop = len - fade;
        for (double t = hop; t < len; t += 7.3) {
            const double sum = vn::stretch::window(t, len, 0.0, fade) + vn::stretch::window(t - hop, len, fade, fade);
            INFO("smooth " << smooth << " at tick " << t);
            CHECK(sum == Catch::Approx(1.0).margin(1.0e-12));
        }
    }
}

TEST_CASE("Fit plays the whole source in the beats chosen at the host's tempo", "[time]") {
    const double eightBeatsAt170 = 8.0 * 60.0 / 170.0;
    CHECK(vn::stretch::fitSpeed(eightBeatsAt170, 4, 170.0) == Catch::Approx(1.0)); // 2 bars
    CHECK(vn::stretch::fitSpeed(eightBeatsAt170, 4, 85.0) == Catch::Approx(0.5));
    CHECK(vn::stretch::fitSpeed(eightBeatsAt170, 0, 85.0) == Catch::Approx(1.0)); // Off
}

TEST_CASE("Stretch and Beats keep the key's pitch at every speed; Varispeed moves it like tape", "[engine]") {
    for (const auto mode : {vn::TimeMode::stretch, vn::TimeMode::beats, vn::TimeMode::varispeed}) {
        for (const float speed : {0.5f, 1.5f}) {
            ToneRig rig(2.0);
            const auto p = toneParams(mode, speed);
            rig.engine.noteOn(rootKey(*rig.sample), 0.9f, 1);
            const auto r = render(rig.engine, p, blocksFor(1.0));
            const double expected =
                rootPitch(*rig.sample) * (mode == vn::TimeMode::varispeed ? static_cast<double>(speed) : 1.0);
            INFO("time " << static_cast<int>(mode) << " at speed " << speed);
            CHECK(pitchOf(r.left, 4800, kFs) == Catch::Approx(expected).epsilon(0.004));
        }
    }
}

TEST_CASE("A sound played once lasts its source over Speed, at the key's pitch under Stretch", "[engine]") {
    struct Case {
        vn::TimeMode mode;
        float speed;
    };
    for (const auto c : {Case{vn::TimeMode::stretch, 0.5f}, Case{vn::TimeMode::stretch, 2.0f},
                         Case{vn::TimeMode::varispeed, 0.5f}, Case{vn::TimeMode::beats, 0.5f}}) {
        ToneRig rig(0.5);
        auto p = toneParams(c.mode, c.speed);
        p[vn::ParamId::direction] = static_cast<float>(vn::Direction::oneShot);
        p[vn::ParamId::timeSmooth] = 1.0f; // Beats' tail holds to the end
        rig.engine.noteOn(rootKey(*rig.sample), 0.9f, 1);
        const auto r = render(rig.engine, p, blocksFor(1.4));
        const double source = static_cast<double>(rig.sample->length) / rig.sample->rate;
        INFO("time " << static_cast<int>(c.mode) << " at speed " << c.speed);
        CHECK(soundingSeconds(r.left) == Catch::Approx(source / static_cast<double>(c.speed)).epsilon(0.03));
        CHECK(rig.engine.telemetry().activeVoices == 0);
    }
}

TEST_CASE("Stretch's grains hold a steady tone's level, and Smooth steadies it further", "[engine]") {
    double ripple[2]{};
    for (int i = 0; i < 2; ++i) {
        ToneRig rig(2.0);
        auto p = toneParams(vn::TimeMode::stretch, 0.37f);
        p[vn::ParamId::timeSmooth] = i == 0 ? 0.0f : 1.0f;
        rig.engine.noteOn(rootKey(*rig.sample), 0.9f, 1);
        const auto r = render(rig.engine, p, blocksFor(1.0));
        ripple[i] = rippleDb(r.left, static_cast<std::size_t>(0.1 * kFs), r.left.size());
    }
    INFO("ripple at Smooth 0: " << ripple[0] << " dB, at 100%: " << ripple[1] << " dB");
    CHECK(ripple[1] < 1.0);
    CHECK(ripple[1] < ripple[0]);
}

TEST_CASE("Automating Speed every block never clicks, under Stretch or Varispeed", "[engine]") {
    for (const auto mode : {vn::TimeMode::stretch, vn::TimeMode::varispeed}) {
        ToneRig rig(3.0);
        auto p = toneParams(mode, 1.0f);
        p[vn::ParamId::timeSmooth] = 0.8f;
        rig.engine.noteOn(rootKey(*rig.sample), 0.9f, 1);
        std::vector<float> out;
        std::array<float, kBlock> l{}, r{};
        std::uint32_t rng = 0x5EEDu;
        for (int b = 0; b < blocksFor(1.0); ++b) {
            rng = rng * 1664525u + 1013904223u;
            p[vn::ParamId::timeSpeed] = 0.25f + 1.75f * static_cast<float>(rng >> 8) / 16777216.0f;
            rig.engine.process(p, {120.0, 0.0, false}, {}, l.data(), r.data(), kBlock);
            out.insert(out.end(), l.begin(), l.end());
        }
        // Varispeed's pitch reaches twice the tone's.
        const double hz = kToneHz * (mode == vn::TimeMode::varispeed ? 2.0 : 1.0);
        INFO("time " << static_cast<int>(mode));
        CHECK(steepness(out, static_cast<std::size_t>(0.02 * kFs), out.size(), hz) < 2.2);
    }
}

TEST_CASE("A sound played once fades into its end instead of stopping mid-wave", "[engine]") {
    // Cut off mid-wave, the last step is up to twice the tone's peak: about 23 times its steepest. The converter's
    // own stairs make the steady tone a little steeper than a pure sine, so the end is held to the steady part.
    for (const float fadeMs : {4.0f, 0.0f}) {
        ToneRig rig(0.5);
        auto p = toneParams(vn::TimeMode::varispeed, 1.0f);
        p[vn::ParamId::direction] = static_cast<float>(vn::Direction::oneShot);
        p[vn::ParamId::loopLength] = 0.5f; // ends mid-tone
        p[vn::ParamId::endFade] = fadeMs;
        rig.engine.noteOn(rootKey(*rig.sample), 0.9f, 1);
        const auto r = render(rig.engine, p, blocksFor(0.6));
        const double steady =
            steepness(r.left, static_cast<std::size_t>(0.05 * kFs), static_cast<std::size_t>(0.2 * kFs), kToneHz);
        INFO("End Fade " << fadeMs << " ms");
        CHECK(steepness(r.left, static_cast<std::size_t>(0.02 * kFs), r.left.size(), kToneHz) / steady <
              (fadeMs > 0.0f ? 1.3 : 2.5));
    }
}

TEST_CASE("Beats starts each hit on its transient, slowed to half speed, where the time map draws it", "[engine]") {
    vn::Engine engine;
    engine.prepare(kFs, kBlock);
    auto p = dryParams();
    p[vn::ParamId::source] = static_cast<float>(kJungleBreak);
    p[vn::ParamId::playMode] = static_cast<float>(vn::PlayMode::chromatic);
    p[vn::ParamId::start] = 0.0f;
    p[vn::ParamId::loopLength] = 1.0f;
    p[vn::ParamId::timeMode] = static_cast<float>(vn::TimeMode::beats);
    p[vn::ParamId::timeSpeed] = 0.5f;
    p[vn::ParamId::timeSmooth] = 0.0f;
    engine.noteOn(vn::kSliceBaseNote, 0.9f, 1);
    const auto r = render(engine, p, blocksFor(2.2));
    const auto heard = vn::detectSlices(r.left, kFs, 64);
    const auto& src = *vn::vault()[static_cast<std::size_t>(kJungleBreak)];
    REQUIRE(src.onsetCount > 4);
    std::vector<double> onsets;
    for (int i = 0; i < src.onsetCount; ++i)
        onsets.push_back(static_cast<double>(src.onsets[static_cast<std::size_t>(i)]) / src.rate);
    std::array<vn::stretch::PlannedGrain, 256> planned{};
    const int n = vn::stretch::plan(vn::TimeMode::beats, 2.0, src.seconds(), 0.5, 0.06, 0.0, false, onsets, planned);
    int checked = 0;
    for (int i = 1; i < n; ++i) {
        const auto& g = planned[static_cast<std::size_t>(i)];
        if (g.kind != vn::stretch::PlannedGrain::Kind::hit)
            continue;
        CHECK(g.outStart == Catch::Approx(g.srcStart / 0.5));
        double nearest = 1.0e9;
        for (int at : heard)
            nearest = std::min(nearest, std::abs(static_cast<double>(at) / kFs - g.outStart));
        INFO("hit " << i << " drawn at " << g.outStart << " s");
        CHECK(nearest < 0.012);
        ++checked;
    }
    CHECK(checked >= 4);
}

TEST_CASE("Every grain Stretch plays is one the time map draws, where it draws it", "[engine]") {
    for (const float speed : {0.5f, 1.5f}) {
        ToneRig rig(0.8);
        auto p = toneParams(vn::TimeMode::stretch, speed);
        p[vn::ParamId::timeGrain] = 60.0f;
        p[vn::ParamId::timeSmooth] = 0.7f;
        const auto& s = *rig.sample;
        rig.engine.noteOn(rootKey(s), 0.9f, 1);
        const double seconds = 0.9 * s.seconds() / speed;
        std::array<vn::stretch::PlannedGrain, 256> planned{};
        const int n =
            vn::stretch::plan(vn::TimeMode::stretch, seconds + 0.01, s.seconds(), speed, 0.06, 0.7, false, {}, planned);
        REQUIRE(n > 4);
        // A grain reads at the key's pitch; WSOLA may move its start by the search radius.
        const double slope = rootPitch(s) / s.rootHz;
        const double tol = vn::stretch::searchRadius(0.7, 1.0) + 0.002;
        int seen = 0;
        std::array<float, kBlock> l{}, r{};
        for (int b = 0; b < blocksFor(seconds); ++b) {
            rig.engine.process(p, {120.0, 0.0, false}, {}, l.data(), r.data(), kBlock);
            const double now = static_cast<double>((b + 1) * kBlock) / kFs;
            const auto& tel = rig.engine.telemetry();
            for (std::size_t gi = 0; gi < tel.grainAt.size(); ++gi) {
                if (tel.grainAt[gi] < 0.0f)
                    continue;
                const double at = static_cast<double>(tel.grainAt[gi]) * s.seconds();
                bool drawn = false;
                for (int i = 0; i < n && !drawn; ++i) {
                    const auto& g = planned[static_cast<std::size_t>(i)];
                    const double reading = g.srcStart + slope * (now - g.outStart);
                    drawn = now >= g.outStart - 0.002 && now <= g.outStart + g.outLength + 0.002 &&
                            std::abs(at - reading) <= tol;
                }
                INFO("speed " << speed << ", grain reading " << at << " s of source at " << now << " s");
                CHECK(drawn);
                ++seen;
            }
        }
        CHECK(seen > 10);
    }
}

TEST_CASE("A One Shot slice plays whole after its key is let go, and Choke cuts the slice before", "[engine]") {
    const auto sliceParams = [](bool choke) {
        auto p = dryParams();
        p[vn::ParamId::source] = static_cast<float>(kJungleBreak);
        p[vn::ParamId::playMode] = static_cast<float>(vn::PlayMode::slice);
        p[vn::ParamId::loopLength] = 1.0f;
        p[vn::ParamId::sliceTrigger] = static_cast<float>(vn::SliceTrigger::oneShot);
        p[vn::ParamId::sliceChoke] = choke ? 1.0f : 0.0f;
        p[vn::ParamId::ampRelease] = 5.0f;
        return p;
    };
    SECTION("One Shot ignores the key's release and ends with its slice") {
        vn::Engine engine;
        engine.prepare(kFs, kBlock);
        const auto p = sliceParams(false);
        (void)render(engine, p, 1);
        engine.noteOn(vn::kSliceBaseNote + 3, 0.9f, 1);
        (void)render(engine, p, 2);
        engine.noteOff(vn::kSliceBaseNote + 3, 1);
        (void)render(engine, p, 12); // 75 ms: well inside the 176 ms slice
        CHECK(engine.telemetry().activeVoices == 1);
        (void)render(engine, p, 40);
        CHECK(engine.telemetry().activeVoices == 0);
    }
    SECTION("A note at a block's first sample plays the block's Slice Keys and Choke") {
        // The host's MIDI at sample 0 arrives before the block renders: a new preset's first note must play it.
        vn::Engine engine;
        engine.prepare(kFs, kBlock);
        const auto p = sliceParams(true);
        engine.setNoteParams(p);
        engine.noteOn(vn::kSliceBaseNote, 0.9f, 1);
        engine.noteOn(vn::kSliceBaseNote + 3, 0.9f, 1);
        engine.noteOff(vn::kSliceBaseNote + 3, 1);
        (void)render(engine, p, 12);
        CHECK(engine.telemetry().activeVoices == 1);
        CHECK(engine.telemetry().leadSlice == 3);
    }
    SECTION("A One Shot slice whose time cannot move ends when its key is up") {
        // Freeze after the key is let go holds Stretch's head still, so the slice could never reach its end.
        vn::Engine engine;
        engine.prepare(kFs, kBlock);
        auto p = sliceParams(false);
        p[vn::ParamId::timeMode] = static_cast<float>(vn::TimeMode::stretch);
        p[vn::ParamId::timeSpeed] = 0.25f;
        (void)render(engine, p, 1);
        engine.noteOn(vn::kSliceBaseNote + 3, 0.9f, 1);
        (void)render(engine, p, 2);
        engine.noteOff(vn::kSliceBaseNote + 3, 1);
        (void)render(engine, p, 4);
        CHECK(engine.telemetry().activeVoices == 1);
        p[vn::ParamId::freeze] = 1.0f;
        (void)render(engine, p, 12);
        CHECK(engine.telemetry().activeVoices == 0);
    }
    SECTION("A One Shot slice turned into a scan table's oscillator ends when its key is up") {
        // Wavescan reads a scan table's frames round and round, so the hit has no end to reach.
        vn::Engine engine;
        engine.prepare(kFs, kBlock);
        auto p = sliceParams(false);
        p[vn::ParamId::source] = 0.0f;
        (void)render(engine, p, 1);
        engine.noteOn(vn::kSliceBaseNote, 0.9f, 1);
        (void)render(engine, p, 2);
        p[vn::ParamId::playMode] = static_cast<float>(vn::PlayMode::wavescan);
        (void)render(engine, p, 12);
        CHECK(engine.telemetry().activeVoices == 1); // its key is still down
        engine.noteOff(vn::kSliceBaseNote, 1);
        (void)render(engine, p, 12);
        CHECK(engine.telemetry().activeVoices == 0);

        p[vn::ParamId::playMode] = static_cast<float>(vn::PlayMode::slice);
        (void)render(engine, p, 1);
        engine.noteOn(vn::kSliceBaseNote, 0.9f, 1);
        (void)render(engine, p, 2);
        engine.noteOff(vn::kSliceBaseNote, 1);
        p[vn::ParamId::playMode] = static_cast<float>(vn::PlayMode::wavescan);
        (void)render(engine, p, 12);
        CHECK(engine.telemetry().activeVoices == 0);
    }
    SECTION("A One Shot slice with nothing loaded ends when its key is up") {
        vn::Engine engine;
        engine.prepare(kFs, kBlock);
        auto p = sliceParams(false);
        p[vn::ParamId::source] = static_cast<float>(vn::kUserSource);
        (void)render(engine, p, 1);
        engine.noteOn(vn::kSliceBaseNote, 0.9f, 1);
        (void)render(engine, p, 2);
        engine.noteOff(vn::kSliceBaseNote, 1);
        (void)render(engine, p, 12);
        CHECK(engine.telemetry().activeVoices == 0);
        CHECK_FALSE(engine.telemetry().active);
    }
    SECTION("Choke leaves only the newest slice sounding") {
        for (const bool choke : {false, true}) {
            vn::Engine engine;
            engine.prepare(kFs, kBlock);
            const auto p = sliceParams(choke);
            (void)render(engine, p, 1);
            engine.noteOn(vn::kSliceBaseNote, 0.9f, 1);
            (void)render(engine, p, 4);
            engine.noteOn(vn::kSliceBaseNote + 1, 0.9f, 1);
            (void)render(engine, p, 4); // 21 ms: past the 5 ms choke
            CHECK(engine.telemetry().activeVoices == (choke ? 1 : 2));
            CHECK(engine.telemetry().leadSlice == 1);
        }
    }
}

TEST_CASE("Freeze under Stretch holds the head at Start while the grains keep sounding", "[engine]") {
    ToneRig rig(2.0);
    auto p = toneParams(vn::TimeMode::stretch, 1.0f);
    p[vn::ParamId::freeze] = 1.0f;
    p[vn::ParamId::start] = 0.4f;
    rig.engine.noteOn(rootKey(*rig.sample), 0.9f, 1);
    const auto r = render(rig.engine, p, blocksFor(0.6));
    const float head = rig.engine.telemetry().voices[0].playhead;
    CHECK(head == Catch::Approx(0.4).margin(0.002));
    CHECK(pitchOf(r.left, 4800, kFs) == Catch::Approx(rootPitch(*rig.sample)).epsilon(0.004));
    CHECK(peakOf(r.left, r.left.size() - 4800, r.left.size()) > 0.05);
}

TEST_CASE("Step's seams and its return to the start are as smooth as Forward's", "[engine]") {
    std::vector<float> wave(24000);
    for (std::size_t i = 0; i < wave.size(); ++i)
        wave[i] = static_cast<float>(0.8 * std::sin(2.0 * std::numbers::pi * 110.3 * static_cast<double>(i) / kFs));
    const std::shared_ptr<const vn::SampleData> source = vn::buildUserSample(wave, kFs, "sine");
    struct Setting {
        vn::SampleEngine engine;
        vn::TimeMode time;
        float crossfade;
        bool zeroLock;
    };
    // The largest step from one sample to the next, over a render in which Step walks round the source.
    const auto largestStep = [&](vn::Direction direction, const Setting& with, float length) {
        auto p = toneParams(with.time, 1.0f);
        p[vn::ParamId::engine] = static_cast<float>(with.engine);
        p[vn::ParamId::loopLength] = length;
        p[vn::ParamId::loopXfade] = with.crossfade;
        p[vn::ParamId::zeroLock] = with.zeroLock ? 1.0f : 0.0f;
        p[vn::ParamId::direction] = static_cast<float>(direction);
        p[vn::ParamId::bits] = 24.0f;
        vn::Engine engine;
        engine.prepare(kFs, kBlock);
        engine.setUserSample(source, 1);
        (void)render(engine, p, 1);
        engine.noteOn(rootKey(*source), 0.9f, 1);
        int returns = 0;
        float start = 0.0f;
        std::vector<float> out;
        for (int b = 0; b < blocksFor(3.0); ++b) {
            const auto r = render(engine, p, 1);
            out.insert(out.end(), r.left.begin(), r.left.end());
            const float now = engine.telemetry().voices[0].windowStart;
            returns += now < start ? 1 : 0;
            start = now;
        }
        CHECK((returns > 0) == (direction == vn::Direction::step));
        double largest = 0.0;
        for (std::size_t i = 4800; i < out.size(); ++i)
            largest = std::max(largest, std::abs(static_cast<double>(out[i]) - static_cast<double>(out[i - 1])));
        return largest;
    };
    std::vector<Setting> settings;
    for (const auto time : {vn::TimeMode::varispeed, vn::TimeMode::stretch})
        for (const float crossfade : {0.5f, 1.0f})
            for (const bool zeroLock : {false, true})
                settings.push_back({vn::SampleEngine::classic, time, crossfade, zeroLock});
    for (const auto engine : {vn::SampleEngine::granular, vn::SampleEngine::additive})
        settings.push_back({engine, vn::TimeMode::varispeed, 0.0f, false});
    for (const auto& with : settings) {
        // A loop's length sets which parts of the wave its seam brings together.
        double forward = 0.0;
        for (const float length : {0.2f, 0.206f, 0.209f, 0.214f})
            forward = std::max(forward, largestStep(vn::Direction::forward, with, length));
        const double step = largestStep(vn::Direction::step, with, 0.2f);
        INFO("engine " << static_cast<int>(with.engine) << ", time " << static_cast<int>(with.time) << ", crossfade "
                       << with.crossfade << ", zero lock " << with.zeroLock << ": Forward " << forward << ", Step "
                       << step);
        CHECK(step < 1.2 * forward);
    }
}

TEST_CASE("The reported tail lasts until a One Shot slice let go has played to its end", "[engine][tail]") {
    const std::shared_ptr<const vn::SampleData> import = toneSample(3.0);
    for (const int source : {kStab, kJungleBreak, kDustyPad, vn::kUserSource}) {
        const auto& s = source == vn::kUserSource ? *import : *vn::vault()[static_cast<std::size_t>(source)];
        int longest = 0;
        for (int i = 1; i < s.sliceCount; ++i)
            if (s.sliceEnd(i) - s.sliceStart(i) > s.sliceEnd(longest) - s.sliceStart(longest))
                longest = i;
        for (const float speed : {1.0f, 0.25f})
            for (const auto time : {vn::TimeMode::varispeed, vn::TimeMode::stretch}) {
                auto p = dryParams();
                p[vn::ParamId::source] = static_cast<float>(source);
                p[vn::ParamId::playMode] = static_cast<float>(vn::PlayMode::slice);
                p[vn::ParamId::loopLength] = 1.0f;
                p[vn::ParamId::ampRelease] = 50.0f;
                p[vn::ParamId::timeMode] = static_cast<float>(time);
                p[vn::ParamId::timeSpeed] = speed;
                p[vn::ParamId::tune] = -5.0f;
                vn::Engine engine;
                engine.prepare(kFs, kBlock);
                engine.setUserSample(import, 1);
                const double gate = engine.tailSeconds(p, {});
                p[vn::ParamId::sliceTrigger] = static_cast<float>(vn::SliceTrigger::oneShot);
                (void)render(engine, p, 1);
                engine.noteOn(vn::kSliceBaseNote + longest, 0.9f, 1);
                (void)render(engine, p, 1);
                engine.noteOff(vn::kSliceBaseNote + longest, 1);
                const double tail = engine.tailSeconds(p, {});
                const auto sound = render(engine, p, blocksFor(20.0));
                const auto due = static_cast<std::size_t>(tail * kFs);
                std::size_t last = 0;
                for (std::size_t i = 0; i < sound.left.size(); ++i)
                    if (std::abs(sound.left[i]) > 1.0e-3f)
                        last = i;
                INFO("source " << source << ", speed " << speed << ", time " << static_cast<int>(time) << ": " << tail
                               << " s reported, " << static_cast<double>(last) / kFs << " s heard");
                CHECK(last > static_cast<std::size_t>(gate * kFs));
                CHECK(last <= due);
            }
    }

    SECTION("only while a slice plays on, and not where its time stands still") {
        vn::Engine engine;
        engine.prepare(kFs, kBlock);
        auto p = dryParams();
        p[vn::ParamId::source] = static_cast<float>(kDustyPad);
        const double plain = engine.tailSeconds(p, {});
        p[vn::ParamId::sliceTrigger] = static_cast<float>(vn::SliceTrigger::oneShot);
        for (const auto mode : {vn::PlayMode::chromatic, vn::PlayMode::wavescan, vn::PlayMode::loopSynth}) {
            p[vn::ParamId::playMode] = static_cast<float>(mode);
            CHECK(engine.tailSeconds(p, {}) == plain);
        }
        p[vn::ParamId::playMode] = static_cast<float>(vn::PlayMode::slice);
        CHECK(engine.tailSeconds(p, {}) > plain);
        // A route that can hold the slice still leaves the report bounded.
        vn::ModRoutes routes{};
        routes[0].source = vn::ModSource::mod1;
        routes[0].dest = *vn::Matrix::destFor(vn::ParamId::timeSpeed);
        routes[0].amount = -1.0f;
        CHECK(engine.tailSeconds(p, routes) > plain + 1.0);
        CHECK(engine.tailSeconds(p, routes) <= plain + 600.0);
        p[vn::ParamId::timeSpeed] = 0.0f;
        CHECK(engine.tailSeconds(p, {}) == plain);
    }
}

TEST_CASE("The reported tail covers a One Shot slice bent down, which plays slower", "[engine][tail]") {
    const std::shared_ptr<const vn::SampleData> import = toneSample(3.0);
    auto p = dryParams();
    p[vn::ParamId::source] = static_cast<float>(vn::kUserSource);
    p[vn::ParamId::playMode] = static_cast<float>(vn::PlayMode::slice);
    p[vn::ParamId::sliceTrigger] = static_cast<float>(vn::SliceTrigger::oneShot);
    p[vn::ParamId::loopLength] = 1.0f;
    p[vn::ParamId::ampRelease] = 50.0f;
    p[vn::ParamId::timeMode] = static_cast<float>(vn::TimeMode::varispeed);
    p[vn::ParamId::timeSpeed] = 0.5f;

    struct Bend {
        const char* how;
        float range; // the Bend control's choice
        vn::Expression expression;
        int channel;
        float member; // semitones, on an MPE member channel
    };
    const Bend bends[] = {
        {"the wheel at the bottom of 2 st", 0.0f, {.pitchBend = -1.0f}, 1, 0.0f},
        {"the wheel at the bottom of 12 st", 2.0f, {.pitchBend = -1.0f}, 1, 0.0f},
        {"a range the host set", 0.0f, {.pitchBend = -1.0f, .masterBendSt = -24.0f, .hasMasterBendSt = true}, 1, 0.0f},
        {"an MPE finger", 0.0f, {}, 2, -24.0f},
    };
    for (const auto& bend : bends) {
        p[vn::ParamId::bendRange] = bend.range;
        vn::Engine engine;
        engine.prepare(kFs, kBlock);
        engine.setUserSample(import, 1);
        const vn::Transport still{120.0, 0.0, false};
        (void)render(engine, p, 1, still, bend.expression);
        engine.setChannelPitchBend(2, bend.member);
        engine.noteOn(vn::kSliceBaseNote, 0.9f, bend.channel);
        (void)render(engine, p, 1, still, bend.expression);
        engine.noteOff(vn::kSliceBaseNote, bend.channel);
        const double tail = engine.tailSeconds(p, {});
        const auto sound = render(engine, p, blocksFor(60.0), still, bend.expression);
        std::size_t last = 0;
        for (std::size_t i = 0; i < sound.left.size(); ++i)
            if (std::abs(sound.left[i]) > 1.0e-3f)
                last = i;
        INFO(bend.how << ": " << tail << " s reported, " << static_cast<double>(last) / kFs << " s heard");
        REQUIRE(last > 0);
        CHECK(static_cast<double>(last) / kFs <= tail);
    }

    // Stretch keeps the time whatever the pitch does, so Bend's range adds nothing.
    p[vn::ParamId::timeMode] = static_cast<float>(vn::TimeMode::stretch);
    vn::Engine engine;
    engine.prepare(kFs, kBlock);
    engine.setUserSample(import, 1);
    p[vn::ParamId::bendRange] = 0.0f;
    const double narrow = engine.tailSeconds(p, {});
    p[vn::ParamId::bendRange] = 4.0f;
    CHECK(engine.tailSeconds(p, {}) == narrow);
}
