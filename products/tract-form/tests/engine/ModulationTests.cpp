// The modulation matrix through the engine: six modulators and the
// expression and macro sources reach every continuous parameter through one path, the one tf::modulated
// describes for the interface. One table-driven test covers every destination; the rest check what is
// particular to the modulators: their clocks, following, drawn curves, reporting, and the sub.
#include "helpers.h"

#include "tf/modulation.h"
#include "tf/render.h"

#include <hba/core/test/sweep.h>
#include <hba/dsp/control.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <future>
#include <optional>
#include <string>
#include <vector>

using namespace tf;
using namespace tf::test;
using analysis::Signal;
using hba::core::test::sweepStep;

namespace {

std::vector<NoteEvent> held(int note) { return {NoteEvent{0, note, true}}; }

// No movement but what a test routes: every modulator off, no routes, Motion at 1.
Setup still(Params p = playedDefaults()) {
    Setup s;
    for (int i = 0; i < kModCount; ++i)
        p[modParam(i, ModField::on)] = 0.0f;
    p[ParamId::motion] = 1.0f;
    s.params = p;
    s.routes = {};
    return s;
}

// Modulator `mod` on, playing `shape` at rate index `rate` (into kModRateQuarters), phase 0, its own clock.
void setMod(Params& p, int mod, ModShape shape, int rate, float depth) {
    p[modParam(mod, ModField::on)] = 1.0f;
    p[modParam(mod, ModField::shape)] = static_cast<float>(shape);
    p[modParam(mod, ModField::rate)] = static_cast<float>(rate);
    p[modParam(mod, ModField::phase)] = 0.0f;
    p[modParam(mod, ModField::depth)] = depth;
    p[modParam(mod, ModField::follow)] = 0.0f;
}

ModRoute route(ModSource source, ParamId dest, float amount = 1.0f) { return {source, *modDestFor(dest), amount}; }

constexpr int kRateBar = 5;  // 1 bar
constexpr int kRateHalf = 6; // 1/2
constexpr int kRateSixteenth = 9; // 1/16
constexpr double kBpm = 174.0;
double quartersToSeconds(double q) { return q * 60.0 / kBpm; }

std::size_t at(double seconds, double fs) { return static_cast<std::size_t>(seconds * fs); }

// Phase (radians) of the component at `hz` in x[from, to), whole periods.
double phaseAt(const Signal& x, double hz, double fs, std::size_t from, std::size_t to) {
    const double w = 2.0 * hba::dsp::kPi * hz / fs;
    const double periods = std::floor(static_cast<double>(to - from) * w / (2.0 * hba::dsp::kPi));
    to = from + static_cast<std::size_t>(std::floor(periods * 2.0 * hba::dsp::kPi / w));
    std::complex<double> acc{0, 0};
    for (std::size_t n = from; n < to; ++n)
        acc += x[n] * std::polar(1.0, -w * static_cast<double>(n));
    return std::arg(acc) + hba::dsp::kPi / 2;
}

// Side energy re mid energy (dB) over x[from, to).
double sideReMidDb(const Rendered& r, std::size_t from, std::size_t to) {
    return analysis::rmsDb(slice(side(r), from, to)) - analysis::rmsDb(slice(mid(r), from, to));
}

// The 50 ms Hann-weighted RMS range (dB), from 0.5 s, of the output low-passed at the split.
double subRange(const Setup& s, int note = 29) {
    const double fs = s.sampleRate;
    const auto out = render(s, held(note), frames(2.5, fs));
    const Signal sub = analysis::lr4Lowpass(mid(out), splitHz(s.params, note), fs);
    const Signal w = analysis::windowedRmsDb(sub, static_cast<std::size_t>(0.5 * fs), sub.size(), fs);
    return *std::max_element(w.begin(), w.end()) - *std::min_element(w.begin(), w.end());
}

} // namespace

namespace {
// A patch in which every destination can be heard: every modulator an Envelope that loops (so its
// phase, depth, sustain and speed all count) on a gentle route of its own, Punch, a ladder filter, a stack of
// three, notches, a decaying amp envelope, two tied notes at velocity 0.7 that glide, and a release. Swing
// delays the tempo clocks (Sync and Retrig), not an Envelope's, so a swing's row retriggers its modulator.
struct TablePatch {
    Setup setup;
    std::vector<NoteEvent> events;
    long long frames = 0;
};

TablePatch tablePatch(std::optional<ParamId> dest = std::nullopt) {
    TablePatch t;
    Setup& s = t.setup;
    s = still();
    s.oversampling = 2;
    auto& p = s.params;
    p[ParamId::punchAmt] = 4.0f;
    p[ParamId::filterType] = static_cast<float>(FilterType::ladder);
    p[ParamId::filter2Type] = static_cast<float>(Filter2Type::lp24);
    p[ParamId::stack] = 2.0f;
    p[ParamId::sculptDepth] = -0.6f;
    p[ParamId::ampDecay] = 60.0f;
    p[ParamId::ampSustain] = 0.6f;
    p[ParamId::ampRelease] = 40.0f;
    p[ParamId::ampVelocity] = 0.5f;
    p[ParamId::drive] = 0.6f;
    p[ParamId::coupling] = 0.5f;
    p[ParamId::aPm] = 0.3f;
    p[ParamId::bPm] = -0.3f;
    const ParamId gentle[] = {ParamId::morphX, ParamId::beat,      ParamId::drive,
                              ParamId::width,  ParamId::subWarmth, ParamId::tractShift};
    for (int i = 0; i < kModCount; ++i) {
        setMod(p, i, ModShape::adsr, kRateSixteenth, 0.5f);
        p[modParam(i, ModField::mode)] = static_cast<float>(ModMode::oneShot);
        p[modParam(i, ModField::sustain)] = 0.6f;
        p[modParam(i, ModField::loop)] = 1.0f;
        s.routes[static_cast<std::size_t>(i)] = route(modulatorSource(i), gentle[i], 0.3f);
        if (dest == modParam(i, ModField::swing))
            p[modParam(i, ModField::mode)] = static_cast<float>(ModMode::retrig);
    }
    const double fs = s.sampleRate;
    t.events = {{0, 29, true, 0.0f, false, 0.7f},
                {frames(0.12, fs), 31, true, 0.0f, false, 0.7f},
                {frames(0.2, fs), 29, false},
                {frames(0.24, fs), 31, false}};
    t.frames = frames(0.32, fs);
    return t;
}

struct DestResult {
    std::string key;
    bool macroAudible = false, modAudible = false, finite = true, blockIndependent = true;
    double peak = 0.0;
    float lowest = 0.0f, highest = 0.0f; // the destination as played, over every render
};
} // namespace

TEST_CASE("every destination is moved, audibly and within range, by a modulator and by a macro", "[engine][lanes]") {
    // For each destination, a route at -1 and at +1 from Macro 1 (at full) and from Modulator 1, against the
    // same patch without it: the output changes for at least one sign of each, stays finite and under the
    // ceiling, the destination as played stays in its range, and the result does not depend on the block
    // size. One path applies every route, so this covers the matrix.
    const TablePatch plain = tablePatch();
    const auto plainReference = render(plain.setup, plain.events, plain.frames);
    REQUIRE(allFinite(plainReference.left));
    std::vector<std::future<DestResult>> jobs;
    for (int d = 0; d < kModDestCount; ++d) {
        jobs.push_back(std::async(std::launch::async, [d, &plain, &plainReference] {
            const auto& info = kModDests[static_cast<std::size_t>(d)];
            // A swing's row plays its own patch, against its own reference.
            const TablePatch base = tablePatch(info.param);
            const bool own = base.setup.params.values != plain.setup.params.values;
            const Rendered ownReference = own ? render(base.setup, base.events, base.frames) : Rendered{};
            const Rendered& reference = own ? ownReference : plainReference;
            DestResult r;
            r.key = std::string(spec(info.param).key);
            const auto id = static_cast<std::size_t>(info.param);
            r.lowest = 1e9f;
            r.highest = -1e9f;
            for (const ModSource source : {ModSource::macro1, ModSource::mod1}) {
                for (const float amount : {-1.0f, 1.0f}) {
                    Setup s = base.setup;
                    s.params[ParamId::macro1] = 1.0f;
                    s.routes[kModCount] = {source, static_cast<ModDest>(d), amount};
                    const auto out = render(s, base.events, base.frames);
                    r.finite = r.finite && allFinite(out.left) && allFinite(out.right);
                    r.peak = std::max({r.peak, maxAbs(out.left), maxAbs(out.right)});
                    const bool audible =
                        maxAbsDiff(out.left, reference.left) > 1e-4 || maxAbsDiff(out.right, reference.right) > 1e-4;
                    (source == ModSource::macro1 ? r.macroAudible : r.modAudible) |= audible;
                    r.lowest = std::min(r.lowest, out.effectiveMin[id]);
                    r.highest = std::max(r.highest, out.effectiveMax[id]);
                    if (source == ModSource::mod1 && amount > 0.0f) {
                        Setup odd = s;
                        odd.block = 37;
                        const auto again = render(odd, base.events, base.frames);
                        r.blockIndependent =
                            maxAbsDiff(again.left, out.left) == 0.0 && maxAbsDiff(again.right, out.right) == 0.0;
                    }
                }
            }
            return r;
        }));
    }
    int moved = 0;
    for (std::size_t d = 0; d < jobs.size(); ++d) {
        const auto r = jobs[d].get();
        const auto& s = spec(kModDests[d].param);
        CAPTURE(r.key, r.peak, r.lowest, r.highest);
        CHECK(r.finite);
        CHECK(r.macroAudible);
        CHECK(r.modAudible);
        CHECK(r.peak <= 1.0);
        CHECK(r.lowest >= s.min);
        CHECK(r.highest <= s.max);
        CHECK(r.blockIndependent);
        moved += r.macroAudible && r.modAudible ? 1 : 0;
    }
    std::printf("[modulation] %d of %d destinations moved audibly by a modulator and by a macro\n", moved,
                kModDestCount);
}

TEST_CASE("the sub stays steady whatever the modulators move in the growl", "[engine][lanes][spec]") {
    // Every modulator of the default patch at full depth, all routed to one destination, for every
    // destination but those that are the sub's own or move the whole note (its level, envelope, pitch and
    // the output ceiling): the low-passed output's 50 ms RMS holds within 0.15 dB.
    const ParamId exempt[] = {ParamId::fit,        ParamId::subSplit,    ParamId::subWarmth, ParamId::subLevel,
                              ParamId::subFuse,    ParamId::ampAttack,   ParamId::ampDecay,  ParamId::ampSustain,
                              ParamId::ampRelease, ParamId::ampVelocity, ParamId::punchAmt,  ParamId::punchMs,
                              ParamId::ceiling};
    std::vector<std::pair<std::string, std::future<double>>> jobs;
    int eligible = 0;
    for (const auto& info : kModDests) {
        if (std::find(std::begin(exempt), std::end(exempt), info.param) != std::end(exempt))
            continue;
        if (eligible++ % sweepStep(4) != 0)
            continue;
        jobs.emplace_back(std::string(spec(info.param).key), std::async(std::launch::async, [info] {
                              Setup s;
                              s.oversampling = 2;
                              s.params[ParamId::subFuse] = 1.0f;
                              s.params[ParamId::ampSustain] = 1.0f;
                              s.params[ParamId::motion] = 1.0f;
                              s.routes = {};
                              for (int i = 0; i < kModCount; ++i) {
                                  s.params[modParam(i, ModField::on)] = 1.0f;
                                  s.params[modParam(i, ModField::depth)] = 1.0f;
                                  s.routes[static_cast<std::size_t>(i)] = route(modulatorSource(i), info.param);
                              }
                              return subRange(s);
                          }));
    }
    double worst = 0.0;
    std::string worstKey;
    for (auto& [key, job] : jobs) {
        const double range = job.get();
        CAPTURE(key, range);
        CHECK(range < 0.15);
        if (range > worst) {
            worst = range;
            worstKey = key;
        }
    }
    std::printf("[modulation] sub stability, all six modulators on one destination: worst %.3f dB (%s), %zu "
                "destinations\n",
                worst, worstKey.c_str(), jobs.size());
}

TEST_CASE("a modulator turning Fit rotates the sub without changing its level", "[engine][lanes]") {
    // One modulator at full depth on Fit, a sine over one bar: the sub's phase swings +-180 degrees (a
    // frequency shift of about +-1 Hz at F1), its level stays put. The 50 ms Hann RMS of the
    // low-passed output must hold; and with the growl off the sub's own amplitude (the peak of each 50 ms)
    // moves under 0.1 dB.
    Setup s = still();
    s.params[ParamId::subFuse] = 1.0f;
    s.params[ParamId::subLevel] = 0.5f;
    s.params[ParamId::subSplit] = 2.75f;
    s.oversampling = 2;
    setMod(s.params, 0, ModShape::sine, kRateBar, 1.0f);
    s.routes[0] = route(ModSource::mod1, ParamId::fit);
    const double range = subRange(s);
    s.params[ParamId::growlLevel] = 0.0f;
    const auto o = render(s, held(29), frames(2.5, s.sampleRate));
    const auto window = static_cast<std::size_t>(0.05 * s.sampleRate);
    double lo = 1e9, hi = -1e9;
    for (auto a = static_cast<std::size_t>(0.5 * s.sampleRate); a + window <= o.left.size(); a += window / 2) {
        const double peak = analysis::toDb(maxAbs(slice(o.left, a, a + window)));
        lo = std::min(lo, peak);
        hi = std::max(hi, peak);
    }
    std::printf("[modulation] sub stability, one modulator on fit over a bar: range %.3f dB; the sub's own peak "
                "%.3f dB\n",
                range, hi - lo);
    CHECK(range < 0.20);
    CHECK(hi - lo < 0.1);
}

TEST_CASE("the default patch's movement is deterministic and its modulators move it", "[engine][lanes]") {
    constexpr std::size_t kFrames = 96000;
    Setup a;
    const auto first = render(a, held(29), kFrames);
    const auto second = render(a, held(29), kFrames);
    REQUIRE(allFinite(first.left));
    REQUIRE(allFinite(first.right));
    CHECK(hashOutput(first) == hashOutput(second));

    Setup b;
    b.params[ParamId::motion] = 0.0f;
    const auto still = render(b, held(29), kFrames);
    CHECK(maxAbsDiff(first.left, still.left) > 1e-2);
}

TEST_CASE("a modulator following another at x2 toggles twice per leader cycle", "[engine][lanes]") {
    // Modulator 1: a square at 1/2 that moves nothing itself. Modulator 2 follows it at x2 and drives
    // Width from 0 to 1 (base 0.5, route -1): the side toggles four times (two cycles) per leader cycle.
    Setup s = still();
    s.params[ParamId::width] = 0.5f;
    s.oversampling = 2;
    setMod(s.params, 0, ModShape::square, kRateHalf, 1.0f);
    setMod(s.params, 1, ModShape::sine, 0, 1.0f);   // its own shape and rate are ignored
    s.params[modParam(1, ModField::follow)] = 1.0f; // Mod 1
    s.params[modParam(1, ModField::ratio)] = 4.0f;  // x2
    s.routes[0] = route(ModSource::mod2, ParamId::width, -1.0f);
    REQUIRE(modLengthQuarters(s.params, 1) == 1.0);
    const double fs = s.sampleRate;
    const double leader = quartersToSeconds(2.0);
    const auto out = render(s, held(29), frames(0.2 + 2.0 * leader, fs));
    const double begin = 0.2 + leader / 8.0;
    int changes = 0;
    int last = -1;
    for (double t = begin; t + 0.01 < begin + leader; t += 0.01) {
        const int state = sideReMidDb(out, at(t, fs), at(t + 0.01, fs)) < -40.0 ? 0 : 1;
        if (last >= 0 && state != last)
            ++changes;
        last = state;
    }
    std::printf("[modulation] follower at x2 on width: %d changes in one leader cycle\n", changes);
    CHECK(changes == 4);
}

TEST_CASE("a two-level hold curve plays two levels, switching at its points", "[engine][lanes]") {
    // Modulator 1 Custom at one bar on Fit (growl off: the output is the sub), the curve holding +0.5 from
    // 0 to 0.3 of the cycle and -0.25 after: the sub sits at +90 then -45 degrees.
    Setup s = still();
    s.params[ParamId::subFuse] = 1.0f;
    s.params[ParamId::growlLevel] = 0.0f;
    s.oversampling = 2;
    setMod(s.params, 0, ModShape::custom, kRateBar, 1.0f);
    s.routes[0] = route(ModSource::mod1, ParamId::fit);
    s.curves[0] = curves::make({{0.0f, 0.5f, 0.0f, Segment::hold}, {0.3f, -0.25f, 0.0f, Segment::hold}});
    const int note = 29;
    const double fs = s.sampleRate, f0 = noteHz(note);
    const double bar = quartersToSeconds(4.0);
    const auto out = render(s, held(note), frames(2.0 * bar, fs));
    const double w = 2.0 * hba::dsp::kPi * f0 / fs;
    const double master = w * (1.0 / s.oversampling - out.latency);
    const double window = 2.0 / f0;
    std::vector<double> times, degrees;
    for (double t = bar; t + window < 2.0 * bar; t += 0.005) {
        times.push_back(t + 0.5 * window);
        degrees.push_back(
            std::remainder(phaseAt(out.left, f0, fs, at(t, fs), at(t + window, fs)) - master, 2.0 * hba::dsp::kPi) *
            180.0 / hba::dsp::kPi);
    }
    const double guard = window + 0.04;
    const double switches[] = {bar, bar + 0.3 * bar, 2.0 * bar};
    double worstHigh = 0.0, worstLow = 0.0;
    int highCount = 0, lowCount = 0;
    for (std::size_t i = 0; i < times.size(); ++i) {
        bool near = false;
        for (double sw : switches)
            near = near || std::abs(times[i] - sw) < guard;
        if (near)
            continue;
        if (times[i] < bar + 0.3 * bar) {
            worstHigh = std::max(worstHigh, std::abs(degrees[i] - 90.0));
            ++highCount;
        } else {
            worstLow = std::max(worstLow, std::abs(degrees[i] + 45.0));
            ++lowCount;
        }
    }
    double crossing = 0.0;
    for (std::size_t i = 1; i < times.size(); ++i)
        if (times[i] > bar + 0.1 * bar && degrees[i - 1] >= 22.5 && degrees[i] < 22.5) {
            crossing = times[i];
            break;
        }
    const double expected = bar + 0.3 * bar;
    std::printf("[modulation] hold curve on fit: +90 held within %.2f deg (%d readings), -45 within %.2f deg (%d); "
                "switch at %+.1f ms re the curve's point\n",
                worstHigh, highCount, worstLow, lowCount, 1e3 * (crossing - expected));
    CHECK(highCount > 10);
    CHECK(lowCount > 10);
    CHECK(worstHigh <= 1.0);
    CHECK(worstLow <= 1.0);
    // One control period plus the smoothing (10 ms to halfway is 7 ms) and half the reading window.
    CHECK(std::abs(crossing - expected) <= 8.0 / fs + 0.010 + 0.5 * window);
}

TEST_CASE("changing a curve mid-render moves only as fast as the modulator smoothing", "[engine][lanes]") {
    // Modulator 1 Custom on Width, holding +1, swapped between blocks for a curve holding -1. The reported
    // (smoothed) send moves by at most what a one-pole of 10 ms allows in a block, and the output's largest
    // sample step stays that of the same render without the swap.
    Setup s = still();
    s.oversampling = 2;
    s.block = 64;
    setMod(s.params, 0, ModShape::custom, kRateBar, 1.0f);
    s.routes[0] = route(ModSource::mod1, ParamId::width);
    const Curve up = curves::make({{0.0f, 1.0f, 0.0f, Segment::hold}});
    const Curve down = curves::make({{0.0f, -1.0f, 0.0f, Segment::hold}});
    const double fs = s.sampleRate;
    const auto run = [&](bool swap) {
        Engine e;
        e.prepare(fs, s.block, s.oversampling);
        Setup setup = s;
        setup.curves[0] = up;
        Rendered all;
        const long long blocks = frames(0.8, fs) / s.block;
        for (long long b = 0; b < blocks; ++b) {
            if (swap && b == blocks / 2)
                setup.curves[0] = down;
            const auto r = render(e, setup, b == 0 ? held(29) : std::vector<NoteEvent>{}, s.block, b * s.block);
            all.left.insert(all.left.end(), r.left.begin(), r.left.end());
            all.modValues.push_back(r.modValues.back());
        }
        return all;
    };
    const auto swapped = run(true), steady = run(false);
    const double perBlock = 1.0 - std::exp(-static_cast<double>(s.block) / (0.010 * fs));
    double worst = 0.0;
    for (std::size_t i = 1; i < swapped.modValues.size(); ++i)
        worst = std::max(worst, static_cast<double>(std::abs(swapped.modValues[i][0] - swapped.modValues[i - 1][0])));
    const auto maxStep = [&](const Signal& x) {
        double m = 0.0;
        for (std::size_t i = static_cast<std::size_t>(0.2 * fs); i + 1 < x.size(); ++i)
            m = std::max(m, std::abs(x[i + 1] - x[i]));
        return m;
    };
    std::printf("[modulation] curve swap +1 -> -1: modulator moved at most %.3f per block (one-pole bound %.3f); "
                "output step %.4f (%.4f without the swap)\n",
                worst, 2.0 * perBlock, maxStep(swapped.left), maxStep(steady.left));
    CHECK(worst <= 2.0 * perBlock * 1.01);
    CHECK(maxStep(swapped.left) <= 1.1 * maxStep(steady.left));
}

TEST_CASE("renderOffline plays RenderRequest's curves and routes", "[engine][lanes]") {
    // Modulator 1 Custom on Width at depth 1 from width 0.5: a curve holding -1 collapses the side, the
    // default curve (a sine) does not, and without the route nothing moves.
    RenderRequest request;
    request.params = still().params;
    request.params[ParamId::width] = 0.5f;
    setMod(request.params, 0, ModShape::custom, kRateBar, 1.0f);
    request.routes = {};
    request.routes[0] = route(ModSource::mod1, ParamId::width);
    request.oversampling = 2;
    request.bars = 1.0;
    request.tailSeconds = 0.0;
    const auto sideDb = [](const std::vector<float>& audio) {
        const auto st = analysis::deinterleave(audio);
        Signal m(st.left.size()), d(st.left.size());
        for (std::size_t i = 0; i < m.size(); ++i) {
            m[i] = 0.5 * (st.left[i] + st.right[i]);
            d[i] = 0.5 * (st.left[i] - st.right[i]);
        }
        const auto from = static_cast<std::size_t>(0.3 * 48000.0);
        return analysis::rmsDb(slice(d, from, d.size())) - analysis::rmsDb(slice(m, from, m.size()));
    };
    const double sine = sideDb(renderOffline(request));
    request.curves[0] = curves::make({{0.0f, -1.0f, 0.0f, Segment::hold}});
    const double held = sideDb(renderOffline(request));
    request.routes = {};
    const double unrouted = sideDb(renderOffline(request));
    std::printf("[modulation] renderOffline: side %.1f dB re mid with the default curve, %.1f holding -1, %.1f "
                "unrouted\n",
                sine, held, unrouted);
    CHECK(held <= -80.0);
    CHECK(sine >= -30.0);
    CHECK(unrouted >= -30.0);
}

TEST_CASE("a route's map bends what it sends, and the interface sees what the engine plays", "[engine][lanes]") {
    // Macro 1 on Morph through its second half only, and Modulator 1 (a drawn curve holding -0.6) on Width
    // through a V, which reads the bipolar modulator's distance from zero: the engine's sends and played
    // values are what tf::modSums and tf::modulated give the interface.
    Setup s = still();
    s.oversampling = 2;
    s.params[ParamId::morphX] = 0.25f;
    s.params[ParamId::width] = 0.3f;
    setMod(s.params, 0, ModShape::custom, kRateBar, 1.0f);
    s.curves[0] = curves::make({{0.0f, -0.6f, 0.0f, Segment::hold}});
    s.routes[0] = route(ModSource::macro1, ParamId::morphX);
    s.routes[0].map = maps::make({{0.5f, 0.0f}, {1.0f, 1.0f}});
    s.routes[1] = route(ModSource::mod1, ParamId::width, 0.5f);
    s.routes[1].map = maps::make({{0.0f, 1.0f}, {0.5f, 0.0f}, {1.0f, 1.0f}});
    const auto morph = static_cast<std::size_t>(ParamId::morphX);
    const auto width = static_cast<std::size_t>(ParamId::width);
    for (const float macro : {0.0f, 0.4f, 0.75f, 1.0f}) {
        CAPTURE(macro);
        s.params[macroParam(0)] = macro;
        Engine e;
        e.prepare(s.sampleRate, s.block, s.oversampling);
        render(e, s, held(29), frames(0.3, s.sampleRate));
        const auto& m = e.modulation();
        ModSourceValues sources{};
        for (std::size_t i = 0; i < sources.size(); ++i)
            sources[i] = static_cast<double>(m.source[i]);
        std::array<float, kModSlotCount> sends{};
        modSums(s.routes, sources, sends);
        const auto played = modulated(s.params, s.routes, sources);
        CHECK(m.source[static_cast<std::size_t>(ModSource::mod1)] == Catch::Approx(-0.6f).margin(1e-4));
        CHECK(m.route[0] == Catch::Approx(sends[0]).margin(1e-6));
        CHECK(m.route[1] == Catch::Approx(sends[1]).margin(1e-6));
        CHECK(m.route[1] == Catch::Approx(0.3f).margin(1e-4)); // |-0.6| x 0.5
        CHECK(m.effective[morph] == Catch::Approx(played[ParamId::morphX]).margin(1e-4));
        CHECK(m.effective[width] == Catch::Approx(played[ParamId::width]).margin(1e-4));
        if (macro <= 0.5f) { // below half, nothing
            CHECK(m.route[0] == 0.0f);
            CHECK(m.effective[morph] == Catch::Approx(0.25f).margin(1e-5));
        }
        if (macro == 1.0f) { // at the top, all of Morph's reach (0.5)
            CHECK(m.route[0] == Catch::Approx(1.0f).margin(1e-4));
            CHECK(m.effective[morph] == Catch::Approx(0.75f).margin(1e-4));
        }
    }
}

TEST_CASE("splitting at every sample preserves the sound and last modulation tick", "[engine][lanes]") {
    auto s = still();
    setMod(s.params, 0, ModShape::sine, kRateSixteenth, 1.0f);
    s.params[modParam(1, ModField::follow)] = 1.0f;
    s.routes[0] = route(ModSource::mod1, ParamId::cutoff);
    s.routes[1] = route(ModSource::mod1, modParam(1, ModField::speed), 0.7f);
    Engine whole, split;
    for (auto* engine : {&whole, &split}) {
        engine->prepare(48000.0, 127, 4);
        engine->setRoutes(s.routes);
    }
    std::array<float, 127> l{}, r{};
    int step = 0;
    for (int n : {23, 1, 64, 127, 3, 1, 2, 9, 64, 127, 63}) {
        CAPTURE(step, n);
        if (step == 2) {
            whole.noteOn(29);
            split.noteOn(29);
        }
        s.params[ParamId::cutoff] = step % 2 ? 1400.0f : 310.0f;
        s.params[modParam(0, ModField::phase)] = step % 2 ? 350.0f : 10.0f;
        whole.process(s.params, {}, l.data(), r.data(), n);
        for (int i = 0; i < n; ++i) {
            float a = 0.0f, b = 0.0f;
            split.process(s.params, {}, &a, &b, 1);
            REQUIRE(a == l[static_cast<std::size_t>(i)]);
            REQUIRE(b == r[static_cast<std::size_t>(i)]);
        }
        const auto& a = whole.modulation();
        const auto& b = split.modulation();
        CHECK(a.modPhase == b.modPhase);
        CHECK(a.modClock == b.modClock);
        CHECK(a.modValue == b.modValue);
        CHECK(a.modTime[1].speed == b.modTime[1].speed);
        CHECK(a.source == b.source);
        CHECK(a.route == b.route);
        CHECK(a.effective == b.effective);
        ++step;
    }
}

TEST_CASE("the interface sees the same modulation asleep and awake", "[engine][lanes]") {
    // Two engines, the same transport: one plays a note, the other never does. Each block both report the
    // modulators' smoothed sends and phases, and every parameter as played.
    Setup s;
    s.oversampling = 2;
    s.params[modParam(1, ModField::follow)] = 1.0f; // modulator 2 follows modulator 1 at x2
    s.params[modParam(1, ModField::ratio)] = 4.0f;
    Engine awake, asleep;
    awake.prepare(s.sampleRate, s.block, s.oversampling);
    asleep.prepare(s.sampleRate, s.block, s.oversampling);
    double worstValue = 0.0, worstPhase = 0.0, worstPlayed = 0.0;
    for (int b = 0; b < 400; ++b) {
        render(awake, s, b == 0 ? held(29) : std::vector<NoteEvent>{}, s.block, b * s.block);
        render(asleep, s, {}, s.block, b * s.block);
        if (b < 20)
            continue;
        const auto& m = awake.modulation();
        const auto& n = asleep.modulation();
        for (std::size_t i = 0; i < kModCount; ++i) {
            worstValue = std::max(worstValue, static_cast<double>(std::abs(m.modValue[i] - n.modValue[i])));
            const double dp = std::abs(m.modPhase[i] - n.modPhase[i]);
            worstPhase = std::max(worstPhase, std::min(dp, 1.0 - dp));
        }
        for (const auto id : {ParamId::aPhase, ParamId::morphX, ParamId::drive, ParamId::beat}) {
            const auto i = static_cast<std::size_t>(id);
            worstPlayed = std::max(worstPlayed, static_cast<double>(std::abs(m.effective[i] - n.effective[i])) /
                                                    static_cast<double>(spec(id).max - spec(id).min));
        }
    }
    std::printf("[modulation] asleep vs awake: values differ by at most %.2g, phases by %.2g, played values by "
                "%.2g of their range\n",
                worstValue, worstPhase, worstPlayed);
    CHECK(worstValue <= 1e-6);
    CHECK(worstPhase <= 1e-6);
    CHECK(worstPlayed <= 1e-5);
}

TEST_CASE("modulator phases follow a leader at its ratio", "[engine][lanes]") {
    Setup s;
    s.params[modParam(0, ModField::rate)] = 8.0f;   // 1/8 = 0.5 quarters
    s.params[modParam(3, ModField::follow)] = 1.0f; // modulator 4 follows modulator 1 (1/8) at x1/2
    s.params[modParam(3, ModField::ratio)] = 2.0f;
    Engine e;
    e.prepare(s.sampleRate, s.block, s.oversampling);
    render(e, s, {}, 4800);
    const double ppq = e.modPpq();
    CHECK(e.modulation().modPhase[3] ==
          Catch::Approx(lanePhase(ppq, 1.0, s.params[modParam(3, ModField::phase)])).margin(1e-6));
}

TEST_CASE("Free and Free R Hz modulators are BPM-independent and stay phase-locked across linked followers",
          "[engine][lanes]") {
    // Modulator 1 runs Free at 2.0 Hz (square); modulator 2 follows it at x2 (4.0 Hz) with +90 degrees;
    // modulator 3 runs Free R at 1.25 Hz.
    Setup fastBpm = still();
    fastBpm.bpm = 174.0;
    fastBpm.oversampling = 2;
    fastBpm.params[ParamId::width] = 0.5f;
    setMod(fastBpm.params, 0, ModShape::square, kRateBar, 0.5f);
    fastBpm.params[modParam(0, ModField::mode)] = static_cast<float>(ModMode::freeRun);
    fastBpm.params[modParam(0, ModField::hz)] = 2.0f;
    setMod(fastBpm.params, 1, ModShape::sine, kRateBar, -1.0f);
    fastBpm.params[modParam(1, ModField::follow)] = 1.0f;
    fastBpm.params[modParam(1, ModField::ratio)] = 4.0f;
    fastBpm.params[modParam(1, ModField::phase)] = 90.0f;
    fastBpm.params[modParam(1, ModField::mode)] = static_cast<float>(ModMode::sync); // inherits the Free clock
    setMod(fastBpm.params, 2, ModShape::rampUp, kRateBar, 0.4f);
    fastBpm.params[modParam(2, ModField::mode)] = static_cast<float>(ModMode::freeRetrig);
    fastBpm.params[modParam(2, ModField::hz)] = 1.25f;
    fastBpm.routes[0] = route(ModSource::mod1, ParamId::morphX);
    fastBpm.routes[1] = route(ModSource::mod2, ParamId::width);
    fastBpm.routes[2] = route(ModSource::mod3, ParamId::drive);

    REQUIRE(modUsesFreeClock(fastBpm.params, 0));
    REQUIRE(modUsesFreeClock(fastBpm.params, 1));
    REQUIRE(modUsesFreeClock(fastBpm.params, 2));
    CHECK(modRateHz(fastBpm.params, 0) == Catch::Approx(2.0));
    CHECK(modRateHz(fastBpm.params, 1) == Catch::Approx(4.0));
    CHECK(modRateHz(fastBpm.params, 2) == Catch::Approx(1.25));

    // Exact BPM independence: 90 BPM and 174 BPM produce bit-identical audio and phases.
    Setup slowBpm = fastBpm;
    slowBpm.bpm = 90.0;
    const auto rFast = render(fastBpm, held(29), frames(1.5, fastBpm.sampleRate));
    const auto rSlow = render(slowBpm, held(29), frames(1.5, slowBpm.sampleRate));
    CHECK(maxAbsDiff(rFast.left, rSlow.left) == 0.0);
    CHECK(maxAbsDiff(rFast.right, rSlow.right) == 0.0);

    // Block-size independence across 7, 64 and 512 samples, and exact leader/follower phase lock.
    for (int blk : {7, 64, 512}) {
        Setup sb = fastBpm;
        sb.block = blk;
        Engine e;
        e.prepare(sb.sampleRate, sb.block, sb.oversampling);
        render(e, sb, held(29), 48000);
        const double fSec = e.freeSeconds();
        const double nSec = e.noteSeconds();
        CHECK(e.modulation().modPhase[0] == Catch::Approx(lanePhaseHz(fSec, 2.0, 0.0)).margin(1e-6));
        CHECK(e.modulation().modPhase[1] == Catch::Approx(lanePhaseHz(fSec, 4.0, 90.0)).margin(1e-6));
        CHECK(e.modulation().modPhase[2] == Catch::Approx(lanePhaseHz(nSec, 1.25, 0.0)).margin(1e-6));
    }

    // Free R resets on a new note while Free keeps running.
    Engine e;
    e.prepare(fastBpm.sampleRate, 64, 2);
    render(e, fastBpm, held(29), 24000);
    const double freeBefore = e.freeSeconds();
    CHECK(freeBefore == Catch::Approx(0.5).margin(0.01));
    render(e, fastBpm, {NoteEvent{0, 29, false}, NoteEvent{4800, 31, true}}, 9600, 24000);
    CHECK(e.freeSeconds() > freeBefore + 0.15);
    CHECK(e.noteSeconds() < 0.15);
}

TEST_CASE("Random holds one level per note, repeats for the same notes and differs between them", "[engine][lanes]") {
    Setup s = still();
    s.routes[0] = route(ModSource::random, ParamId::morphX);
    const auto level = [&s](const std::vector<NoteEvent>& events) {
        Engine e;
        e.prepare(s.sampleRate, s.block, s.oversampling);
        render(e, s, events, 12000);
        return e.modulation().source[static_cast<std::size_t>(ModSource::random)];
    };
    const float first = level(held(29));
    CHECK(first == level(held(29)));
    CHECK(std::abs(first) <= 1.0f);
    const float other = level({{0, 29, true}, {4000, 29, false}, {6000, 33, true}});
    CHECK(other != first);
}

TEST_CASE("an Envelope's start point moved across 360 degrees starts where it says", "[engine][lanes]") {
    // Phases move the short way round, so 350 -> 10 degrees passes 360 unwrapped; Envelope must read it
    // as 10 degrees into the cycle, not clamp it to the end.
    Setup s = still();
    setMod(s.params, 0, ModShape::rampUp, 0, 1.0f); // 32 bars: the note barely moves it
    s.params[modParam(0, ModField::mode)] = static_cast<float>(ModMode::oneShot);
    s.params[modParam(0, ModField::phase)] = 350.0f;
    Engine e;
    e.prepare(s.sampleRate, s.block, s.oversampling);
    render(e, s, held(29), 4800);
    CHECK(e.modulation().modPhase[0] == Catch::Approx(350.0 / 360.0).margin(0.01)); // plus 0.1 s of 44
    s.params[modParam(0, ModField::phase)] = 10.0f;
    render(e, s, {}, 9600, 4800);
    CHECK(e.modulation().modPhase[0] == Catch::Approx(10.0 / 360.0).margin(0.01));
}
