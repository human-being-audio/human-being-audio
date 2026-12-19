// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Where the dub loop grows: Feedback is its strongest mode's gain with the dub filter passing at unity, and Dub
// Resonance's peak lifts it above that, so the loop can grow below 100%, from Feedback times the peak at 100%.
#include "rm/engine.h"
#include "rm/preset.h"
#include "rm/tape.h"

#include <hba/core/test/sweep.h>
#include <hba/dsp/random.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

constexpr double kSr = 48000.0;

rm::Preset loadPreset(const std::string& slug) {
    std::ifstream in(std::string(RM_PRESET_DIR) + "/" + slug + ".json");
    std::stringstream text;
    text << in.rdbuf();
    auto preset = rm::parsePreset(text.str());
    REQUIRE(preset.has_value());
    return *preset;
}

double dubPeak(const rm::Params& p) {
    return rm::dubPeakGain(p[rm::ParamId::dubCutoff], p[rm::ParamId::dubRes], p[rm::ParamId::dubHpf],
                           p.flag(rm::ParamId::subLock), p[rm::ParamId::subAnchor], kSr);
}

// The loop's output, both sides' power, after 50 ms of different noise on each side so its side mode rings too.
std::vector<float> ringAfterBurst(const rm::Params& p, double seconds, const rm::ModRoutes& routes = {},
                                  const rm::ModCurves& curves = rm::defaultModCurves()) {
    rm::Engine eng;
    eng.prepare(kSr, 256);
    eng.setRoutes(routes);
    eng.setModCurves(curves);
    const int n = static_cast<int>(seconds * kSr);
    std::vector<float> l(static_cast<std::size_t>(n)), r(static_cast<std::size_t>(n));
    hba::dsp::XorShift32 noiseL{21u}, noiseR{77u};
    for (int i = 0; i < static_cast<int>(0.05 * kSr); ++i) {
        l[static_cast<std::size_t>(i)] = static_cast<float>(0.05 * noiseL.nextBipolar());
        r[static_cast<std::size_t>(i)] = static_cast<float>(0.05 * noiseR.nextBipolar());
    }
    const rm::Transport tr{120.0, 0.0, false};
    for (int pos = 0; pos < n; pos += 256)
        eng.process(p, tr, l.data() + pos, r.data() + pos, std::min(256, n - pos));
    for (std::size_t i = 0; i < l.size(); ++i)
        l[i] = 0.5f * (l[i] * l[i] + r[i] * r[i]);
    return l;
}

double dbfs(const std::vector<float>& power, double fromS, double toS) {
    const auto from = static_cast<std::size_t>(fromS * kSr), to = static_cast<std::size_t>(toS * kSr);
    double sum = 0.0;
    for (std::size_t i = from; i < to; ++i)
        sum += static_cast<double>(power[i]);
    return 10.0 * std::log10(sum / static_cast<double>(to - from) + 1.0e-24);
}

// One head, flat tone, no motion; the dub filter with every part playing: a resonant low-pass, the Loop HPF and the
// Sub Anchor's lock.
rm::Params cleanLoop(rm::DubRouting routing, rm::HeadPattern pattern, float crossFeed, float res) {
    rm::Params p = rm::Params::defaults();
    p[rm::ParamId::mix] = 1.0f;
    p[rm::ParamId::limit] = 0.0f;
    p[rm::ParamId::shield] = 0.0f;
    p[rm::ParamId::duck] = 0.0f;
    p[rm::ParamId::wear] = 0.0f;
    p[rm::ParamId::wow] = 0.0f;
    p[rm::ParamId::flutter] = 0.0f;
    p[rm::ParamId::drive] = 0.0f;
    p[rm::ParamId::headBump] = 0.0f;
    p[rm::ParamId::gapLoss] = 0.0f;
    p[rm::ParamId::headSync] = 0.0f;
    p[rm::ParamId::head1Time] = 100.0f;
    p[rm::ParamId::headPattern] = static_cast<float>(pattern);
    p[rm::ParamId::routing] = static_cast<float>(routing);
    p[rm::ParamId::crossFeed] = crossFeed;
    p[rm::ParamId::dubCutoff] = 2200.0f;
    p[rm::ParamId::dubRes] = res;
    p[rm::ParamId::dubHpf] = 180.0f;
    p[rm::ParamId::subLock] = 1.0f;
    p[rm::ParamId::subAnchor] = 110.0f;
    p[rm::ParamId::width] = 1.0f;
    return p;
}

} // namespace

TEST_CASE("Spring Dub Chamber grows at 90% Feedback with its 30% Dub Resonance, and falls without it",
          "[engine][dub]") {
    const auto preset = loadPreset("spring-dub-chamber");
    REQUIRE(preset.params[rm::ParamId::dubRes] == 0.3f);
    struct Case {
        float feedback, res;
        bool grows;
    };
    // As designed, at 66%, the loop's strongest mode returns at 89% and falls. At 90% its resonance's +2.6 dB peak
    // puts it at 121%; with no resonance at 90%, and with the most at 488%.
    const auto c = GENERATE(from_range(hba::core::test::sweep(
        {Case{0.90f, 0.30f, true}, Case{0.66f, 0.30f, false}, Case{0.90f, 0.0f, false}, Case{0.90f, 0.90f, true}})));
    rm::Params p = preset.params;
    p[rm::ParamId::feedback] = c.feedback;
    p[rm::ParamId::dubRes] = c.res;
    const double loop = c.feedback * dubPeak(p);
    CHECK((loop > 1.0) == c.grows);

    const auto out = ringAfterBurst(p, 24.0, preset.routes, preset.curves);
    const double early = dbfs(out, 1.0, 3.0), late = dbfs(out, 20.0, 24.0);
    INFO("Feedback " << c.feedback << ", Dub Resonance " << c.res << ": strongest mode returns at " << loop
                     << ", the loop at " << early << " dBFS at 1-3 s and " << late << " dBFS at 20-24 s");
    if (c.grows)
        CHECK(late > early + 10.0);
    else
        CHECK(late < early - 20.0);

    // A host asks how long the tail is: a loop that grows has none it can cut. Without the macros, whose reach the
    // tail also covers.
    rm::Engine eng;
    eng.prepare(kSr, 256);
    CHECK(std::isinf(eng.tailSeconds(p, rm::ModRoutes{})) == c.grows);
}

namespace {

void checkDubLoopRouting(rm::DubRouting routing, float crossFeed, bool oneHead,
                         std::initializer_list<rm::HeadPattern> patternList) {
    const auto patterns =
        oneHead ? std::vector<rm::HeadPattern>{rm::HeadPattern::quarter} : hba::core::test::sweep(patternList);
    for (const rm::HeadPattern pattern : patterns) {
        for (const float res : hba::core::test::sweep({0.3f, 0.0f, 0.9f})) {
            rm::Params p = cleanLoop(routing, pattern, crossFeed, res);
            const double peak = dubPeak(p);
            // Several heads meet the resonance apart in phase and hold on past it: Kronecker's Golden pattern
            // until 1.45 times, and with no resonance and Golden or Cascade even at the most Feedback.
            const double holdsTo = oneHead ? 1.04 : 1.6;
            for (const double over : {0.96, holdsTo}) {
                const double fb = std::min(over / peak, 1.15);
                if (fb * peak >= 1.0 && fb * peak < holdsTo)
                    continue;
                p[rm::ParamId::feedback] = static_cast<float>(fb);
                const auto out = ringAfterBurst(p, 11.0);
                const double early = dbfs(out, 3.0, 4.0), late = dbfs(out, 10.0, 11.0);
                INFO("routing " << static_cast<int>(routing) << ", pattern " << static_cast<int>(pattern)
                                << ", Dub Resonance " << res << " (peak " << 20.0 * std::log10(peak)
                                << " dB): Feedback " << fb << " puts the strongest mode at " << fb * peak
                                << ", the loop at " << early << " dBFS at 3 s and " << late << " dBFS at 10 s");
                if (fb * peak < 1.0)
                    CHECK(late < early - 6.0);
                else // Growing, or already grown loud and held at the edge by the energy tank.
                    CHECK((late > early + 6.0 || late > -35.0));
            }
        }
    }
}

} // namespace

// Split across routings and pattern halves so ctest -j 4 runs the 11-second dub loop sweeps in parallel.
TEST_CASE("Single and ping-pong dub loops grow right past Feedback times the dub filter's peak", "[engine][dub]") {
    checkDubLoopRouting(rm::DubRouting::single, 0.2f, true, {rm::HeadPattern::quarter});
    checkDubLoopRouting(rm::DubRouting::pingPong, 0.35f, true, {rm::HeadPattern::quarter});
}
TEST_CASE("Multi-tap dub loop (golden, quarter, dotted) never grows before 100% and grows by half again",
          "[engine][dub]") {
    checkDubLoopRouting(rm::DubRouting::multiTap, 0.0f, false,
                        {rm::HeadPattern::golden, rm::HeadPattern::quarter, rm::HeadPattern::dotted});
}
TEST_CASE("Multi-tap dub loop (triplet, cascade, wide) never grows before 100% and grows by half again",
          "[engine][dub]") {
    checkDubLoopRouting(rm::DubRouting::multiTap, 0.0f, false,
                        {rm::HeadPattern::triplet, rm::HeadPattern::cascade, rm::HeadPattern::wide});
}
TEST_CASE("Kronecker dub loop (golden, quarter, dotted) never grows before 100% and grows by half again",
          "[engine][dub]") {
    checkDubLoopRouting(rm::DubRouting::kronecker, 0.35f, false,
                        {rm::HeadPattern::golden, rm::HeadPattern::quarter, rm::HeadPattern::dotted});
}
TEST_CASE("Kronecker dub loop (triplet, cascade, wide) never grows before 100% and grows by half again",
          "[engine][dub]") {
    checkDubLoopRouting(rm::DubRouting::kronecker, 0.35f, false,
                        {rm::HeadPattern::triplet, rm::HeadPattern::cascade, rm::HeadPattern::wide});
}
