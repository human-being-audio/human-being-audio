// The modulators' musical time through the engine: a cycle in straight note values stretched by a feel
// (dotted, triplet), read at a speed in musical steps, with swing on the tempo clocks. What the engine plays
// is what it reports (ModulationState::modTime and modClock), and both are the shared formulas the editor
// draws with (hba/dsp/lane_math.h, "Musical time" and "A lane's time, resolved").
#include "helpers.h"

#include "engine_impl.h"
#include "tf/modulation.h"
#include "tf/modulators.h"
#include "tf/preset.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace tf;
using namespace tf::test;
using hba::dsp::LaneClock;
using hba::dsp::LaneTime;

namespace {

constexpr double kFs = 48000.0;
// The engine evaluates the modulators once a control period, at the period's end. Blocks one period long
// each run exactly one evaluation, so after every block the reported state is for the block's last frame.
constexpr int kOs = 4;
constexpr int kPeriod = detail::kControlPeriodOs / kOs;
// The phases are reported as floats.
constexpr double kPhaseTolerance = 1e-6;
constexpr double kClockTolerance = 1e-9; // quarter notes or seconds

// The distance between two phases round the cycle.
double phaseDistance(double a, double b) {
    const double d = std::abs(a - b);
    const double wrapped = d - std::floor(d);
    return std::min(wrapped, 1.0 - wrapped);
}

// A lane clock that reads `value` in the clock `mode` reads (the others at zero), with the note held.
LaneClock clockFor(ModMode mode, double value) {
    LaneClock clock;
    switch (mode) {
    case ModMode::sync:
        clock.hostPpq = value;
        break;
    case ModMode::retrig:
    case ModMode::oneShot:
        clock.notePpq = value;
        break;
    case ModMode::freeRun:
        clock.freeSec = value;
        break;
    case ModMode::freeRetrig:
        clock.noteSec = value;
        break;
    }
    return clock;
}

bool sameTime(const LaneTime& a, const LaneTime& b) {
    const auto near = [](double x, double y) { return std::abs(x - y) <= 1e-12 * std::max(1.0, std::abs(y)); };
    return a.mode == b.mode && near(a.quarters, b.quarters) && near(a.gridQuarters, b.gridQuarters) &&
           near(a.hz, b.hz) && a.speed == b.speed && a.feel == b.feel && near(a.swing, b.swing) &&
           near(a.phaseDeg, b.phaseDeg) && near(a.sustain, b.sustain) && a.loop == b.loop;
}

struct Lane {
    ModMode mode = ModMode::sync;
    int rate = 5; // into kModRateQuarters: 1 bar
    int feel = 0;
    float speed = 1.0f;
    float swing = 0.5f;
    float phase = 0.0f;
    int follow = 0; // 0 own, 1..6 a modulator
    int ratio = 3;  // into kLaneRatios: x1
    float hz = 0.5f;
    float sustain = 1.0f;
    bool loop = false;
};

void setLane(Params& p, int mod, const Lane& lane) {
    p[modParam(mod, ModField::on)] = 1.0f;
    p[modParam(mod, ModField::shape)] = static_cast<float>(ModShape::sine);
    p[modParam(mod, ModField::depth)] = 0.5f;
    p[modParam(mod, ModField::mode)] = static_cast<float>(lane.mode);
    p[modParam(mod, ModField::rate)] = static_cast<float>(lane.rate);
    p[modParam(mod, ModField::feel)] = static_cast<float>(lane.feel);
    p[modParam(mod, ModField::speed)] = lane.speed;
    p[modParam(mod, ModField::swing)] = lane.swing;
    p[modParam(mod, ModField::phase)] = lane.phase;
    p[modParam(mod, ModField::follow)] = static_cast<float>(lane.follow);
    p[modParam(mod, ModField::ratio)] = static_cast<float>(lane.ratio);
    p[modParam(mod, ModField::hz)] = lane.hz;
    p[modParam(mod, ModField::sustain)] = lane.sustain;
    p[modParam(mod, ModField::loop)] = lane.loop ? 1.0f : 0.0f;
}

// A transport and a held note (or none), driven one control period per block.
struct Run {
    Params params = playedDefaults();
    ModRoutes routes = playedRoutes();
    double bpm = 174.0;
    double ppqStart = 0.0;
    long long noteAt = -1; // the frame a note starts and is held from (a multiple of kPeriod), or none
    long long frames = 0;
    int oversampling = kOs;
    int block = kPeriod;
};

// Calls `check(frame, state)` after every block, `frame` being the frame the state was evaluated at.
template <typename Check> void drive(const Run& run, Check&& check) {
    Engine engine;
    engine.prepare(kFs, run.block, run.oversampling);
    engine.setRoutes(run.routes);
    Transport transport;
    transport.bpm = run.bpm;
    transport.playing = true;
    const double qps = run.bpm / 60.0 / kFs;
    std::vector<float> l(static_cast<std::size_t>(run.block)), r(l.size());
    for (long long pos = 0; pos < run.frames; pos += run.block) {
        if (pos == run.noteAt)
            engine.noteOn(29, 1.0f);
        transport.ppq = run.ppqStart + static_cast<double>(pos) * qps;
        engine.process(run.params, transport, l.data(), r.data(), run.block);
        check(pos + run.block, engine.modulation());
    }
}

// The clock `mode` reads at `frame`, from the transport and the note alone.
double expectedClock(const Run& run, ModMode mode, long long frame) {
    const double qps = run.bpm / 60.0 / kFs;
    const auto sinceNote = static_cast<double>(frame - run.noteAt);
    switch (mode) {
    case ModMode::sync:
        return run.ppqStart + static_cast<double>(frame) * qps;
    case ModMode::retrig:
    case ModMode::oneShot:
        return sinceNote * qps;
    case ModMode::freeRun:
        return static_cast<double>(frame) / kFs;
    case ModMode::freeRetrig:
        return sinceNote / kFs;
    }
    return 0.0;
}

struct Worst {
    double clock = 0.0, phaseFromParams = 0.0, phaseFromReport = 0.0;
    int timeMismatches = 0;
    long long periods = 0;
};

// Every period from the note on: each modulator reports the time its parameters give and the clock the
// transport and the note give, and its phase is that time's phase at that clock.
Worst checkRun(const Run& run) {
    Worst worst;
    drive(run, [&](long long frame, const ModulationState& state) {
        if (frame <= run.noteAt)
            return;
        ++worst.periods;
        for (int m = 0; m < kModCount; ++m) {
            const auto i = static_cast<std::size_t>(m);
            const LaneTime set = modTime(run.params, m);
            const LaneTime& played = state.modTime[i];
            worst.timeMismatches += sameTime(played, set) ? 0 : 1;
            const double clock = expectedClock(run, set.mode, frame);
            worst.clock = std::max(worst.clock, std::abs(state.modClock[i] - clock));
            const double phase = state.modPhase[i];
            worst.phaseFromParams =
                std::max(worst.phaseFromParams, phaseDistance(phase, laneTimePhase(set, clockFor(set.mode, clock))));
            worst.phaseFromReport =
                std::max(worst.phaseFromReport,
                         phaseDistance(phase, laneTimePhase(played, clockFor(played.mode, state.modClock[i]))));
        }
    });
    return worst;
}

} // namespace

TEST_CASE("each modulator reports the time it plays, and its phase is that time's phase", "[engine][lanes][timing]") {
    // Lengths from 32 bars to a 32nd, straight, dotted and triplet, speeds on and between the steps, swing,
    // phase offsets, every mode, and followers, through a transport that does not start at zero and a note
    // that does not start with it.
    Run a;
    a.ppqStart = 3.37;
    a.noteAt = 4800;
    a.frames = 4800 + 48000;
    setLane(a.params, 0, {});
    setLane(a.params, 1, {.rate = 8, .feel = 2, .speed = 1.3f, .swing = 0.6f, .phase = 45.0f}); // 1/8T, x1.5
    setLane(a.params, 2,
            {.mode = ModMode::retrig, .rate = 7, .feel = 1, .speed = 0.75f, .swing = 2.0f / 3.0f, .phase = 90.0f});
    setLane(a.params, 3, {.mode = ModMode::retrig, .rate = 9, .speed = 2.4f, .swing = 0.75f, .phase = 200.0f});
    setLane(a.params, 4,
            {.mode = ModMode::oneShot,
             .rate = 6,
             .feel = 2,
             .speed = 3.0f,
             .swing = 0.55f,
             .phase = 30.0f,
             .sustain = 0.6f,
             .loop = true});
    // Follows modulator 2 at x2, at its own speed and swing.
    setLane(a.params, 5, {.speed = 0.5f, .swing = 0.7f, .phase = 315.0f, .follow = 2, .ratio = 4});

    Run b;
    b.bpm = 128.0;
    b.noteAt = 0;
    b.frames = 48000;
    setLane(b.params, 0, {.mode = ModMode::freeRun, .speed = 1.5f, .phase = 10.0f, .hz = 1.7f});
    setLane(b.params, 1, {.mode = ModMode::freeRetrig, .speed = 0.34f, .phase = 120.0f, .hz = 0.8f});
    setLane(b.params, 2, {.rate = 0, .feel = 1, .speed = 0.25f, .phase = 300.0f}); // 32 bars dotted, /4
    setLane(b.params, 3, {.rate = 10, .feel = 2, .speed = 4.0f, .swing = 0.75f});  // 1/32T, x4
    // Follows modulator 4 at /3 and retriggers: a follower keeps its own mode when the leader does not restart.
    setLane(b.params, 4, {.mode = ModMode::retrig, .speed = 1.3f, .swing = 0.6f, .follow = 4, .ratio = 1});
    setLane(b.params, 5, {.mode = ModMode::oneShot, .feel = 1, .phase = 0.0f});

    // The settings land where they should: the steps, the feels and the follower.
    CHECK(modTime(a.params, 1).quarters == Catch::Approx(0.5 * 2.0 / 3.0 / 1.5));
    CHECK(modTime(a.params, 1).gridQuarters == 0.5);
    CHECK(modTime(a.params, 2).speed == Catch::Approx(2.0 / 3.0));
    CHECK(modTime(a.params, 3).speed == 2.0);
    CHECK(modTime(a.params, 5).quarters == Catch::Approx(0.5 * 2.0 / 3.0 / 1.5 / 2.0 / 0.5));
    CHECK(modTime(b.params, 1).hz == Catch::Approx(0.8 / 3.0));
    CHECK(modTime(b.params, 2).quarters == Catch::Approx(128.0 * 1.5 * 4.0));
    CHECK(modTime(b.params, 4).mode == ModMode::retrig);

    for (const Run* run : {&a, &b}) {
        const Worst worst = checkRun(*run);
        std::printf("[timing] %lld periods x 6 modulators at %.0f BPM: clock within %.2g, phase within %.2g of the "
                    "parameters' time and %.2g of the reported time\n",
                    worst.periods, run->bpm, worst.clock, worst.phaseFromParams, worst.phaseFromReport);
        CHECK(worst.periods > 10000);
        CHECK(worst.timeMismatches == 0);
        CHECK(worst.clock <= kClockTolerance);
        CHECK(worst.phaseFromParams <= kPhaseTolerance);
        CHECK(worst.phaseFromReport <= kPhaseTolerance);
    }
}

TEST_CASE("a one-bar modulator at every speed step is at its phase offset every 12 bars", "[engine][lanes][timing]") {
    // Every step divides 12 bars into whole cycles (x1.5 in 18, /3 in 4, ...), so the shape stays on the grid
    // whatever the speed. 175.78125 BPM is a quarter note every 2^14 frames at 48 kHz, so bar 12 is a frame
    // exactly; the engine sleeps (no note) and keeps its modulators running on the transport.
    constexpr double kBpm = 175.78125;
    constexpr long long kTwelveBars = 48LL * 16384LL;
    REQUIRE(kBpm / 60.0 / kFs == std::ldexp(1.0, -14));
    const auto& speeds = hba::dsp::kLaneSpeeds;
    double worst = 0.0;
    for (std::size_t first = 0; first < speeds.size(); first += kModCount) {
        Run run;
        run.bpm = kBpm;
        run.routes = {};
        run.oversampling = 2;
        run.block = 4096; // a multiple of the period: the last evaluation in a block is at its end
        run.frames = 3 * kTwelveBars;
        std::array<double, kModCount> offset{};
        for (int m = 0; m < kModCount; ++m) {
            const std::size_t step = std::min(first + static_cast<std::size_t>(m), speeds.size() - 1);
            offset[static_cast<std::size_t>(m)] = 60.0 * m;
            setLane(run.params, m, {.speed = static_cast<float>(speeds[step]), .phase = static_cast<float>(60.0 * m)});
            REQUIRE(modTime(run.params, m).speed == speeds[step]);
        }
        int checked = 0;
        drive(run, [&](long long frame, const ModulationState& state) {
            if (frame % kTwelveBars != 0)
                return;
            ++checked;
            for (std::size_t m = 0; m < kModCount; ++m) {
                const double d = phaseDistance(state.modPhase[m], offset[m] / 360.0);
                CAPTURE(frame / kTwelveBars, m, state.modTime[m].speed, state.modPhase[m]);
                CHECK(d <= kPhaseTolerance);
                worst = std::max(worst, d);
            }
        });
        CHECK(checked == 3);
    }
    std::printf("[timing] a bar at every speed step, every 12 bars for 36: %.2g from its phase offset\n", worst);
}

TEST_CASE("a route to a modulator's speed plays the step it lands nearest", "[engine][lanes][timing]") {
    // Macro 1 at full: +0.5 of two octaves is x2; 0.3 (x1.52) plays x1.5; 0.14 (x1.21) plays x1; -0.5 is /2;
    // -1 is /4, the end of the range. A route to swing moves it by half its range (12.5 %) per unit.
    Run run;
    run.params[ParamId::macro1] = 1.0f;
    run.routes = {};
    run.frames = 9600;
    const std::array<float, 5> amounts{0.5f, 0.3f, 0.14f, -0.5f, -1.0f};
    const std::array<double, 5> played{2.0, 1.5, 1.0, 0.5, 0.25};
    for (int m = 0; m < 5; ++m) {
        setLane(run.params, m, {.rate = 5 + m, .phase = 20.0f * static_cast<float>(m)});
        run.routes[static_cast<std::size_t>(m)] = {ModSource::macro1, *modDestFor(modParam(m, ModField::speed)),
                                                   amounts[static_cast<std::size_t>(m)]};
    }
    setLane(run.params, 5, {.rate = 9});
    run.routes[5] = {ModSource::macro1, *modDestFor(modParam(5, ModField::swing)), 1.0f};

    // The same modulators with the speeds and swing set where the routes take them.
    Params moved = run.params;
    for (int m = 0; m < 5; ++m)
        moved[modParam(m, ModField::speed)] = static_cast<float>(played[static_cast<std::size_t>(m)]);
    moved[modParam(5, ModField::swing)] = 0.625f;

    long long periods = 0;
    double worstPhase = 0.0;
    int mismatches = 0, unmoved = 0;
    ModulationState last{};
    drive(run, [&](long long frame, const ModulationState& state) {
        last = state;
        // The first period plays the speeds as set; the routes move what the next one plays.
        if (frame <= kPeriod)
            return;
        ++periods;
        for (int m = 0; m < kModCount; ++m) {
            const auto i = static_cast<std::size_t>(m);
            const LaneTime time = modTime(moved, m);
            mismatches += sameTime(state.modTime[i], time) ? 0 : 1;
            const double clock = expectedClock(run, time.mode, frame);
            worstPhase =
                std::max(worstPhase, phaseDistance(state.modPhase[i], laneTimePhase(time, clockFor(time.mode, clock))));
        }
        // The speed as the routes move it, which the step it plays is the nearest to.
        unmoved += state.effective[static_cast<std::size_t>(ParamId::mod1Speed)] == 2.0f ? 0 : 1;
    });
    for (int m = 0; m < 5; ++m) {
        CAPTURE(m);
        CHECK(last.modTime[static_cast<std::size_t>(m)].speed == played[static_cast<std::size_t>(m)]);
        CHECK(last.modTime[static_cast<std::size_t>(m)].quarters ==
              Catch::Approx(kModRateQuarters[static_cast<std::size_t>(5 + m)] / played[static_cast<std::size_t>(m)]));
    }
    CHECK(last.modTime[5].swing == 0.625);
    std::printf("[timing] routed speeds and swing: %lld periods, phase within %.2g of the stepped time\n", periods,
                worstPhase);
    CHECK(periods > 1000);
    CHECK(mismatches == 0);
    CHECK(unmoved == 0);
    CHECK(worstPhase <= kPhaseTolerance);
}

TEST_CASE("swing moves a gate's second sixteenth late by the swing and leaves the eighths in place",
          "[engine][lanes][timing]") {
    // Modulator 1 plays a drawn gate on a sixteenth (high for its first half), so its send rises at every
    // sixteenth. At 40 BPM a pair of sixteenths is 36000 frames and the second one starts at swing x 36000:
    // 18000 straight, 21600 at 60 %, 24000 at 2/3 and 27000 at 75 %. At 16x the engine evaluates the
    // modulators every frame; the send is smoothed (10 ms), so the rises are read where it crosses zero, each
    // from a settled low, and compared with the straight render's: the same smoothing delays every one alike.
    constexpr double kBpm = 40.0;
    constexpr double kPair = 36000.0; // frames
    constexpr int kPairs = 4;
    constexpr int kOs16 = 16;
    REQUIRE(detail::kControlPeriodOs / kOs16 == 1);
    const auto rises = [&](float swing) {
        Params params = playedDefaults();
        for (int m = 0; m < kModCount; ++m)
            params[modParam(m, ModField::on)] = 0.0f;
        params[ParamId::motion] = 1.0f;
        setLane(params, 0, {.rate = 9, .swing = swing});
        params[modParam(0, ModField::shape)] = static_cast<float>(ModShape::custom);
        params[modParam(0, ModField::depth)] = 1.0f;
        Engine engine;
        engine.prepare(kFs, 1, kOs16);
        engine.setRoutes({});
        ModCurves curves = defaultModCurves();
        curves[0] = curves::make({{0.0f, 1.0f, 0.0f, Segment::hold}, {0.5f, -1.0f, 0.0f, Segment::hold}});
        engine.setModCurves(curves);
        Transport transport;
        transport.bpm = kBpm;
        transport.playing = true;
        const double qps = kBpm / 60.0 / kFs;
        std::array<float, 1> l{}, r{};
        // One frame per block, no note (the engine sleeps and runs its modulators on the transport).
        std::vector<double> send;
        const auto frames = static_cast<long long>(kPair) * kPairs + 64;
        for (long long pos = 0; pos < frames; ++pos) {
            transport.ppq = static_cast<double>(pos) * qps;
            engine.process(params, transport, l.data(), r.data(), 1);
            send.push_back(static_cast<double>(engine.modulation().modValue[0]));
        }
        std::vector<double> out; // frames at which the send crosses zero going up, interpolated
        for (std::size_t n = 1; n < send.size(); ++n)
            if (send[n - 1] < 0.0 && send[n] >= 0.0)
                out.push_back(static_cast<double>(n) + send[n - 1] / (send[n - 1] - send[n]));
        return out;
    };
    const auto straight = rises(0.5f);
    // The send starts high (the first rise is frame 0), so the rises are each pair's second sixteenth and
    // then the next pair's start, and so on: 18000, 36000, 54000... frames plus the smoothing's delay.
    REQUIRE(straight.size() == 2 * kPairs - 1);
    for (std::size_t k = 1; k < straight.size(); ++k)
        CHECK(straight[k] - straight[k - 1] == Catch::Approx(kPair / 2.0).margin(1.5));
    for (const float swing : {0.6f, 2.0f / 3.0f, 0.75f}) {
        const auto swung = rises(swing);
        REQUIRE(swung.size() == straight.size());
        double worstEighth = 0.0, worstSixteenth = 0.0;
        for (std::size_t k = 0; k < swung.size(); ++k) {
            const bool second = k % 2 == 0; // a second sixteenth, or else an eighth
            const double late = second ? (static_cast<double>(swing) - 0.5) * kPair : 0.0;
            const double error = std::abs(swung[k] - straight[k] - late);
            (second ? worstSixteenth : worstEighth) = std::max(second ? worstSixteenth : worstEighth, error);
        }
        std::printf("[timing] swing %.0f %%: second sixteenths %.0f frames late to within %.2f, eighths in place to "
                    "within %.2f frames\n",
                    100.0 * swing, (static_cast<double>(swing) - 0.5) * kPair, worstSixteenth, worstEighth);
        CAPTURE(swing);
        CHECK(worstSixteenth <= 1.5);
        CHECK(worstEighth <= 1.5);
    }
}

namespace {
std::string readFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}
} // namespace

TEST_CASE("the factory bank's triplet modulators play the lengths they played before feel", "[engine][timing]") {
    // The old rate list's triplets (1/4T, 1/8T, 1/16T) are now the straight length with the Triplet feel.
    struct Triplet {
        const char* file;
        int mod;
        double quarters;
    };
    const std::array<Triplet, 5> triplets{{{"chrome-rasp.json", 3, 1.0 / 3.0},
                                           {"coil-spit.json", 0, 1.0 / 3.0},
                                           {"gear-train.json", 2, 1.0 / 3.0},
                                           {"mutter.json", 1, 1.0 / 3.0},
                                           {"shear-pin.json", 0, 1.0 / 6.0}}};
    for (const auto& t : triplets) {
        CAPTURE(t.file, t.mod);
        const auto preset = parsePreset(readFile(std::filesystem::path(TF_PRESETS_DIR) / t.file));
        REQUIRE(preset.has_value());
        const LaneTime time = modTime(preset->params, t.mod);
        CHECK(preset->params.choice(modParam(t.mod, ModField::feel)) == static_cast<int>(hba::dsp::LaneFeel::triplet));
        CHECK(time.feel == static_cast<int>(hba::dsp::LaneFeel::triplet));
        CHECK(time.quarters == Catch::Approx(t.quarters).epsilon(1e-12));
    }
    // Every other modulator of the bank is set straight (a follower of a triplet plays its leader's feel), and
    // every one plays at x1 without swing, as every one did.
    int straight = 0;
    for (const auto& entry : std::filesystem::directory_iterator(TF_PRESETS_DIR)) {
        if (entry.path().extension() != ".json")
            continue;
        const auto preset = parsePreset(readFile(entry.path()));
        REQUIRE(preset.has_value());
        for (int m = 0; m < kModCount; ++m) {
            const bool triplet = std::any_of(triplets.begin(), triplets.end(), [&](const Triplet& t) {
                return entry.path().filename() == t.file && t.mod == m;
            });
            const LaneTime time = modTime(preset->params, m);
            CAPTURE(entry.path().filename().string(), m);
            CHECK(time.speed == 1.0);
            CHECK(time.swing == 0.5);
            if (!triplet) {
                CHECK(preset->params.choice(modParam(m, ModField::feel)) == 0);
                ++straight;
            }
        }
    }
    CHECK(straight > 300);
}
