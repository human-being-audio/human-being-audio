// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The motor, varispeed, reverse heads, loop shift, smear, spring, kick and throw, each measured, and what a control
// moved while the echoes play adds above them.
#include "rm/engine.h"
#include "rm/tape.h"
#include "space.h"
#include "tape_head.h"

#include <hba/core/test/click.h>
#include <hba/core/test/sweep.h>
#include <hba/dsp/svf.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <numeric>
#include <vector>

namespace {

constexpr double kSr = 48000.0;
constexpr double kPi = 3.14159265358979323846;

// Wet only, one head, flat tone, no motion: what the loop does is all that is heard.
rm::Params cleanEcho(double headMs) {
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
    p[rm::ParamId::head1Time] = static_cast<float>(headMs);
    p[rm::ParamId::headPattern] = static_cast<float>(rm::HeadPattern::quarter);
    p[rm::ParamId::head1Level] = 1.0f;
    p[rm::ParamId::head2Level] = 0.0f;
    p[rm::ParamId::head3Level] = 0.0f;
    p[rm::ParamId::head4Level] = 0.0f;
    p[rm::ParamId::routing] = static_cast<float>(rm::DubRouting::single);
    p[rm::ParamId::crossFeed] = 0.0f;
    p[rm::ParamId::feedback] = 0.0f;
    p[rm::ParamId::dubCutoff] = 16000.0f;
    p[rm::ParamId::dubRes] = 0.0f;
    p[rm::ParamId::dubHpf] = 20.0f;
    p[rm::ParamId::subLock] = 0.0f;
    p[rm::ParamId::width] = 1.0f;
    return p;
}

struct Render {
    std::vector<float> l, r;
    std::vector<float> mono() const {
        std::vector<float> m(l.size());
        for (std::size_t i = 0; i < l.size(); ++i)
            m[i] = 0.5f * (l[i] + r[i]);
        return m;
    }
};

using Source = std::function<float(int)>;

Render render(rm::Engine& eng, const rm::Params& p, int n, const Source& in,
              const std::function<void(int, rm::Params&)>& atBlock = {}, int block = 256) {
    Render out{std::vector<float>(static_cast<std::size_t>(n)), std::vector<float>(static_cast<std::size_t>(n))};
    for (int i = 0; i < n; ++i)
        out.l[static_cast<std::size_t>(i)] = out.r[static_cast<std::size_t>(i)] = in(i);
    rm::Params q = p;
    const rm::Transport tr{120.0, 0.0, false};
    for (int pos = 0; pos < n; pos += block) {
        if (atBlock)
            atBlock(pos, q);
        const int len = std::min(block, n - pos);
        eng.process(q, tr, out.l.data() + pos, out.r.data() + pos, len);
    }
    return out;
}

double rms(const std::vector<float>& x, int start, int end) {
    start = std::clamp(start, 0, static_cast<int>(x.size()));
    end = std::clamp(end, start + 1, static_cast<int>(x.size()));
    double sum = 0.0;
    for (int i = start; i < end; ++i)
        sum += static_cast<double>(x[static_cast<std::size_t>(i)]) * x[static_cast<std::size_t>(i)];
    return std::sqrt(sum / static_cast<double>(end - start));
}

double peak(const std::vector<float>& x, int start, int end) {
    double m = 0.0;
    for (int i = std::max(0, start); i < std::min(end, static_cast<int>(x.size())); ++i)
        m = std::max(m, std::abs(static_cast<double>(x[static_cast<std::size_t>(i)])));
    return m;
}

int ms(double milliseconds) { return static_cast<int>(std::lround(milliseconds * 0.001 * kSr)); }

// Energy-weighted centre of a span, in samples.
double centroid(const std::vector<float>& x, int start, int end) {
    double sum = 0.0, weighted = 0.0;
    for (int i = start; i < end; ++i) {
        const double e = static_cast<double>(x[static_cast<std::size_t>(i)]) * x[static_cast<std::size_t>(i)];
        sum += e;
        weighted += e * static_cast<double>(i);
    }
    return sum > 0.0 ? weighted / sum : static_cast<double>(start);
}

// Frequency from upward zero crossings over a span.
double frequency(const std::vector<float>& x, int start, int end) {
    int first = -1, last = -1, count = 0;
    for (int i = start + 1; i < end; ++i) {
        if (x[static_cast<std::size_t>(i - 1)] < 0.0f && x[static_cast<std::size_t>(i)] >= 0.0f) {
            if (first < 0)
                first = i;
            last = i;
            ++count;
        }
    }
    return count > 1 ? (count - 1) * kSr / static_cast<double>(last - first) : 0.0;
}

// What the echoes of a steady 110 Hz sine play above 5.5 kHz while `from` turns into `to` over `seconds`, in dBFS.
double moveDb(const rm::Params& from, const rm::Params& to, double seconds) {
    rm::Engine eng;
    eng.prepare(kSr, 64);
    const auto move = [&](int pos, rm::Params& q) {
        const double t = (pos - ms(900.0)) / kSr;
        const auto moved = static_cast<float>(t < 0.0 ? 0.0 : std::min(1.0, t / std::max(seconds, 1.0e-9)));
        for (std::size_t i = 0; i < q.values.size(); ++i)
            q.values[i] = from.values[i] + moved * (to.values[i] - from.values[i]);
    };
    const auto sine = [](int i) {
        const double fadeIn = std::min(1.0, i / (0.05 * kSr));
        return static_cast<float>(0.25 * fadeIn * std::sin(2.0 * kPi * 110.0 * i / kSr));
    };
    const Render out = render(eng, from, ms(1400.0 + 1000.0 * seconds), sine, move, 64);
    const auto start = static_cast<std::size_t>(ms(850.0));
    return std::max(hba::core::test::peakAboveDb(out.l, kSr, start), hba::core::test::peakAboveDb(out.r, kSr, start));
}

float burst(int i, double hz, int length, int fade) {
    if (i < 0 || i >= length)
        return 0.0f;
    double env = 1.0;
    if (i < fade)
        env = 0.5 - 0.5 * std::cos(kPi * i / fade);
    else if (i > length - fade)
        env = 0.5 - 0.5 * std::cos(kPi * (length - i) / fade);
    return static_cast<float>(0.25 * env * std::sin(2.0 * kPi * hz * i / kSr));
}

} // namespace

TEST_CASE("The motor reaches a new echo time at Motor Inertia's 90% time without overshoot", "[engine][space]") {
    rm::Engine eng;
    eng.prepare(kSr, 256);
    rm::Params p = cleanEcho(200.0);
    p[rm::ParamId::inertia] = 300.0f;
    render(eng, p, ms(400.0), [](int) { return 0.0f; });
    CHECK(eng.telemetry().tapeMs == Catch::Approx(200.0).margin(0.01));

    p[rm::ParamId::head1Time] = 400.0f;
    constexpr int kBlock = 32;
    double crossed = -1.0, prev = 0.0, prevPitch = 0.0, worstPitchStep = 0.0, most = 0.0;
    bool monotonic = true;
    for (int pos = 0; pos < ms(1500.0); pos += kBlock) {
        std::array<float, kBlock> l{}, r{};
        eng.process(p, {120.0, 0.0, false}, l.data(), r.data(), kBlock);
        const auto& t = eng.telemetry();
        const double u = std::log(t.tapeMs / 200.0) / std::log(2.0);
        if (u + 1.0e-9 < prev)
            monotonic = false;
        prev = u;
        most = std::max(most, u);
        if (crossed < 0.0 && u >= 0.9)
            crossed = (pos + kBlock) / kSr;
        if (pos > 0)
            worstPitchStep = std::max(worstPitchStep, std::abs(static_cast<double>(t.tapePitch) - prevPitch));
        prevPitch = t.tapePitch;
    }
    INFO("90% after " << crossed << " s, most " << most << ", worst pitch step " << worstPitchStep << " st");
    CHECK(crossed == Catch::Approx(0.30).margin(0.012));
    CHECK(monotonic);
    CHECK(most <= 1.0005);
    // A longer echo time is the tape slowing under the head: the pitch dips and never jumps.
    CHECK(worstPitchStep < 0.6);
}

TEST_CASE("Varispeed +12 st plays every echo at half its time", "[engine][space]") {
    rm::Engine eng;
    eng.prepare(kSr, 256);
    rm::Params p = cleanEcho(400.0);
    p[rm::ParamId::varispeed] = 12.0f;
    const auto out = render(eng, p, ms(600.0), [](int i) { return i == 0 ? 0.5f : 0.0f; }).mono();
    int at = 0;
    for (int i = 0; i < static_cast<int>(out.size()); ++i)
        if (std::abs(out[static_cast<std::size_t>(i)]) > std::abs(out[static_cast<std::size_t>(at)]))
            at = i;
    CHECK(std::abs(at - (ms(200.0) + eng.latencySamples())) <= 2);
    CHECK(eng.telemetry().tapeMs == Catch::Approx(200.0).margin(0.01));
}

TEST_CASE("Reverse plays a rising sweep back falling, at about the same level", "[engine][space]") {
    // Each 10 ms window's frequency against the last, across the windows that sound: mostly up or mostly down.
    const auto sweep = [](bool reverse) {
        rm::Engine eng;
        eng.prepare(kSr, 256);
        rm::Params p = cleanEcho(500.0);
        p[rm::ParamId::reverse] = reverse ? 1.0f : 0.0f;
        const int len = ms(300.0);
        double phase = 0.0;
        const auto out = render(eng, p, ms(1600.0), [&](int i) {
                             if (i >= len)
                                 return 0.0f;
                             const double hz = 300.0 * std::pow(10.0, static_cast<double>(i) / len);
                             phase += 2.0 * kPi * hz / kSr;
                             const double env = std::min({1.0, i / 240.0, (len - i) / 240.0});
                             return static_cast<float>(0.25 * env * std::sin(phase));
                         }).mono();
        const int win = ms(10.0);
        double loudest = 0.0;
        for (int w = 0; w + win < static_cast<int>(out.size()); w += win)
            loudest = std::max(loudest, rms(out, w, w + win));
        int up = 0, down = 0;
        double last = 0.0;
        for (int w = ms(200.0); w + win < static_cast<int>(out.size()); w += win) {
            if (rms(out, w, w + win) < 0.2 * loudest) {
                last = 0.0;
                continue;
            }
            const double f = frequency(out, w, w + win);
            if (last > 0.0 && f > 0.0)
                (f > last ? up : down) += 1;
            last = f;
        }
        return std::tuple{up, down, rms(out, ms(200.0), ms(1600.0))};
    };
    const auto [fwdUp, fwdDown, fwdLevel] = sweep(false);
    const auto [revUp, revDown, revLevel] = sweep(true);
    INFO("forward " << fwdUp << " up / " << fwdDown << " down; reverse " << revUp << " up / " << revDown << " down");
    CHECK(fwdUp > 4 * fwdDown);
    CHECK(revDown > 4 * revUp);
    CHECK(20.0 * std::log10(revLevel / fwdLevel) == Catch::Approx(0.0).margin(2.5));
}

TEST_CASE("Loop Shift +12 st puts the second repeat an octave above the first, still on the grid", "[engine][space]") {
    rm::Engine eng;
    eng.prepare(kSr, 256);
    rm::Params p = cleanEcho(300.0);
    p[rm::ParamId::feedback] = 0.7f;
    p[rm::ParamId::shift] = 12.0f;
    const int len = ms(120.0);
    const auto out = render(eng, p, ms(900.0), [len](int i) { return burst(i, 600.0, len, ms(5.0)); }).l;
    const int lat = eng.latencySamples();
    const double first = frequency(out, lat + ms(320.0), lat + ms(400.0));
    const double second = frequency(out, lat + ms(630.0), lat + ms(700.0));
    INFO("first repeat " << first << " Hz, second " << second << " Hz");
    CHECK(first == Catch::Approx(600.0).epsilon(0.01));
    CHECK(second == Catch::Approx(1200.0).epsilon(0.02));
    const double c1 = centroid(out, lat + ms(250.0), lat + ms(500.0));
    const double c2 = centroid(out, lat + ms(550.0), lat + ms(800.0));
    INFO("repeats " << (c2 - c1) / kSr * 1000.0 << " ms apart");
    CHECK((c2 - c1) / kSr * 1000.0 == Catch::Approx(300.0).margin(4.0));
}

TEST_CASE("Loop Shift turns through zero without a click", "[engine][space]") {
    rm::Params from = cleanEcho(120.0);
    from[rm::ParamId::feedback] = 0.7f;
    rm::Params to = from;
    double seconds = 0.0;
    SECTION("stepped a semitone either side") {
        from[rm::ParamId::shift] = -1.0f;
        to[rm::ParamId::shift] = 1.0f;
    }
    SECTION("drawn across, within what keeps the repeats themselves below 5.5 kHz") {
        from[rm::ParamId::shift] = 3.0f;
        to[rm::ParamId::shift] = -3.0f;
        seconds = 0.2;
    }
    CHECK(moveDb(from, to, seconds) < -65.0);
}

TEST_CASE("The tone, spring, dub filter and anchor controls move without a click", "[engine][space]") {
    rm::Params p = cleanEcho(120.0);
    p[rm::ParamId::feedback] = 0.7f;
    p[rm::ParamId::spring] = 0.5f;
    p[rm::ParamId::subLock] = 1.0f;
    p[rm::ParamId::head2Level] = 0.65f;
    p[rm::ParamId::routing] = static_cast<float>(rm::DubRouting::kronecker);
    struct Control {
        rm::ParamId id;
        double limitDb; // between what a step in it plays and what its glide does
    };
    using enum rm::ParamId;
    for (const auto& [id, limitDb] : {Control{tilt, -45.0}, Control{headBump, -80.0}, Control{gapLoss, -75.0},
                                      Control{springDecay, -45.0}, Control{dubCutoff, -70.0}, Control{dubRes, -90.0},
                                      Control{dubHpf, -75.0}, Control{subAnchor, -65.0}, Control{crossFeed, -50.0}}) {
        rm::Params low = p, high = p;
        low[id] = rm::spec(id).min;
        high[id] = rm::spec(id).max;
        const double up = moveDb(low, high, 0.0), down = moveDb(high, low, 0.0);
        INFO(rm::spec(id).key << " up " << up << " dB, down " << down << " dB");
        CHECK(std::max(up, down) < limitDb);
    }
}

TEST_CASE("Freeze takes hold and lets go without a click", "[engine][space]") {
    rm::Params open = cleanEcho(120.0);
    open[rm::ParamId::feedback] = 0.3f;
    rm::Params frozen = open;
    frozen[rm::ParamId::freeze] = 1.0f;
    CHECK(moveDb(open, frozen, 0.0) < -65.0);
    CHECK(moveDb(frozen, open, 0.0) < -65.0);
}

TEST_CASE("A tape frozen, gated or choked from the start, or while its audio is cleared, takes nothing in",
          "[engine][space]") {
    const auto tone = [](int i) { return static_cast<float>(0.25 * std::cos(2.0 * kPi * 110.0 * i / kSr)); };
    const auto id = GENERATE(rm::ParamId::freeze, rm::ParamId::sendThrow, rm::ParamId::midiMode);
    const bool cleared = GENERATE(false, true);
    CAPTURE(rm::spec(id).key, cleared);
    rm::Engine eng;
    eng.prepare(kSr, 256);
    rm::Params p = cleanEcho(120.0);
    if (cleared) {
        render(eng, p, ms(400.0), tone);
        eng.clearAudio();
    }
    if (id == rm::ParamId::midiMode) {
        p[id] = static_cast<float>(rm::MidiMode::choke);
        eng.noteOn(60);
        CHECK(peak(render(eng, p, ms(50.0), tone).l, 0, ms(50.0)) < 1.0e-6);
        eng.noteOff(60);
        // The tape head stays faintly magnetised by what it was choked on, 55 dB down.
        CHECK(peak(render(eng, p, ms(300.0), [](int) { return 0.0f; }).l, 0, ms(300.0)) < 3.0e-3);
        return;
    }
    p[id] = 1.0f;
    CHECK(peak(render(eng, p, ms(400.0), tone).l, 0, ms(400.0)) < 1.0e-6);
}

TEST_CASE("Env falls by 63% in its Release however loud the input, and Duck goes on hearing one past full scale",
          "[engine][space]") {
    rm::Engine eng;
    eng.prepare(kSr, 48);
    eng.setRoutes({});
    rm::Params p = cleanEcho(120.0);
    p[rm::ParamId::duck] = 0.5f;
    p[rm::ParamId::envRelease] = 260.0f;
    for (const float sens : {6.0f, 18.0f}) {
        CAPTURE(sens);
        p[rm::ParamId::envSens] = sens;
        const auto env = [&eng] { return eng.telemetry().source[static_cast<std::size_t>(rm::ModSource::env)]; };
        render(eng, p, ms(3000.0), [](int) { return 1.0f; });
        CHECK(env() > 0.999f);
        CHECK(eng.telemetry().envLevel == Catch::Approx(1.0).margin(1.0e-3));
        CHECK(eng.telemetry().duckGain == Catch::Approx(1.0 / (1.0 + 4.5 * 0.5 * 2.0)).epsilon(5.0e-3));
        int fell = 0;
        while (env() > std::exp(-1.0)) {
            REQUIRE(fell < 2000);
            render(eng, p, ms(1.0), [](int) { return 0.0f; }, {}, 48);
            ++fell;
        }
        CHECK(std::abs(fell - 260) < 4);
        CHECK(eng.telemetry().envLevel < 0.37f);
    }
}

TEST_CASE("Smear blurs each repeat toward a wash at the same level", "[engine][space]") {
    // How long the third repeat of a click takes to go from 10% to 90% of its energy.
    const auto spread = [](float smear) {
        rm::Engine eng;
        eng.prepare(kSr, 256);
        rm::Params p = cleanEcho(250.0);
        p[rm::ParamId::feedback] = 0.7f;
        p[rm::ParamId::smear] = smear;
        const auto out = render(eng, p, ms(1000.0), [](int i) { return i == 0 ? 0.5f : 0.0f; }).l;
        const int at = eng.latencySamples() + ms(740.0);
        std::vector<double> cumulative;
        double sum = 0.0;
        for (int i = at; i < at + ms(250.0); ++i) {
            sum += static_cast<double>(out[static_cast<std::size_t>(i)]) * out[static_cast<std::size_t>(i)];
            cumulative.push_back(sum);
        }
        const auto when = [&](double share) {
            return static_cast<double>(std::lower_bound(cumulative.begin(), cumulative.end(), share * sum) -
                                       cumulative.begin());
        };
        return (when(0.9) - when(0.1)) / kSr * 1000.0;
    };
    // The level of the whole tail of a noise burst, after the first repeat.
    const auto tail = [](float smear) {
        rm::Engine eng;
        eng.prepare(kSr, 256);
        rm::Params p = cleanEcho(250.0);
        p[rm::ParamId::feedback] = 0.7f;
        p[rm::ParamId::smear] = smear;
        hba::dsp::XorShift32 noise{11u};
        const auto out = render(eng, p, ms(3000.0), [&](int i) {
                             return i < ms(60.0) ? static_cast<float>(0.3 * noise.nextBipolar()) : 0.0f;
                         }).mono();
        return rms(out, eng.latencySamples() + ms(490.0), static_cast<int>(out.size()));
    };
    const double drySpread = spread(0.0f), wetSpread = spread(1.0f);
    const double level = 20.0 * std::log10(tail(1.0f) / tail(0.0f));
    INFO("third repeat spreads over " << drySpread << " ms dry, " << wetSpread << " ms smeared; tail level " << level
                                      << " dB");
    CHECK(wetSpread > 5.0 * drySpread);
    CHECK(wetSpread > 60.0);
    // Smeared repeats overlap and interfere in the loop, so the tail's level depends a little on the material.
    CHECK(level == Catch::Approx(0.0).margin(3.0));

    // The smear stage keeps the energy it is given, at every setting.
    for (const double amount : {1.0, 0.6, 0.3}) {
        rm::detail::Diffuser diffuser;
        diffuser.prepare(kSr, rm::kSmearStageMsL);
        diffuser.settle(amount);
        hba::dsp::XorShift32 noise{3u};
        double in = 0.0, out = 0.0;
        for (int i = 0; i < ms(3000.0); ++i) {
            const double x = i < ms(60.0) ? 0.3 * noise.nextBipolar() : 0.0;
            const double y = diffuser.process(x, amount);
            in += x * x;
            out += y * y;
        }
        INFO("smear " << amount);
        CHECK(10.0 * std::log10(out / in) == Catch::Approx(0.0).margin(0.02));
    }
}

TEST_CASE("Smear is an allpass at every setting: no frequency returns louder", "[engine][space]") {
    // A comb in the loop grows at its peaks: Feedback 70% with a +3 dB peak is a loop gain of 99%.
    for (const double amount : {0.05, 0.2, 0.35, 0.5, 0.75, 1.0}) {
        double worst = -100.0;
        for (double hz = 40.0; hz < 18000.0; hz *= 1.091) {
            rm::detail::Diffuser diffuser;
            diffuser.prepare(kSr, rm::kSmearStageMsR);
            diffuser.settle(amount);
            // Amplitude by quadrature over whole periods, so no part-cycle can read as gain.
            const int settle = ms(1500.0);
            const int n = settle + static_cast<int>(std::lround(std::round(0.25 * hz) / hz * kSr));
            double c = 0.0, q = 0.0;
            for (int i = 0; i < n; ++i) {
                const double ph = 2.0 * kPi * hz * i / kSr;
                const double y = diffuser.process(std::sin(ph), amount);
                if (i >= settle) {
                    c += y * std::sin(ph);
                    q += y * std::cos(ph);
                }
            }
            const double amp = 2.0 * std::hypot(c, q) / static_cast<double>(n - settle);
            worst = std::max(worst, 20.0 * std::log10(amp));
        }
        INFO("smear " << amount << ": loudest frequency " << worst << " dB");
        CHECK(worst < 0.01);
    }
}

TEST_CASE("Neither Smear nor Spring lifts the loop past Feedback", "[engine][space]") {
    // A burst at Feedback 80% must fall away, whatever is in the loop and around it.
    const auto fall = [](float smear, float spring) {
        rm::Engine eng;
        eng.prepare(kSr, 256);
        rm::Params p = cleanEcho(250.0);
        p[rm::ParamId::feedback] = 0.8f;
        p[rm::ParamId::smear] = smear;
        p[rm::ParamId::spring] = spring;
        p[rm::ParamId::springDecay] = 8000.0f;
        hba::dsp::XorShift32 noise{9u};
        const auto out = render(eng, p, ms(16000.0), [&](int i) {
                             return i < ms(50.0) ? static_cast<float>(0.05 * noise.nextBipolar()) : 0.0f;
                         }).mono();
        const auto db = [&](double from, double to) { return 20.0 * std::log10(rms(out, ms(from), ms(to)) + 1.0e-12); };
        return db(1000.0, 2000.0) - db(14000.0, 15000.0);
    };
    for (const auto& [smear, spring] : {std::pair{0.5f, 0.0f}, std::pair{0.85f, 0.0f}, std::pair{0.0f, 0.5f},
                                        std::pair{0.0f, 1.0f}, std::pair{1.0f, 1.0f}}) {
        INFO("smear " << smear << ", spring " << spring);
        CHECK(fall(smear, spring) > 40.0);
    }
}

TEST_CASE("The spring rings for Spring Decay and drips: its highs arrive before its lows", "[engine][space]") {
    for (const double decay : {1.0, 2.0, 4.0}) {
        rm::detail::SpringTank tank;
        tank.prepare(kSr);
        tank.setDecay(decay);
        const int n = ms(decay * 1600.0);
        std::vector<float> y(static_cast<std::size_t>(n));
        hba::dsp::SvfState mid;
        const auto midC = hba::dsp::SvfCoefs::make(700.0, 1.5, kSr);
        std::vector<double> edc(static_cast<std::size_t>(n));
        for (int i = 0; i < n; ++i) {
            double l = 0.0, r = 0.0;
            tank.process(i == 0 ? 1.0 : 0.0, 0.0, l, r);
            y[static_cast<std::size_t>(i)] = static_cast<float>(l + r);
            edc[static_cast<std::size_t>(i)] = mid.bandpass(midC, l + r);
        }
        // Schroeder's backward integral of the mids, fitted from -5 to -35 dB.
        double acc = 0.0;
        for (int i = n - 1; i >= 0; --i) {
            acc += edc[static_cast<std::size_t>(i)] * edc[static_cast<std::size_t>(i)];
            edc[static_cast<std::size_t>(i)] = acc;
        }
        int a = 0, b = 0;
        for (int i = 0; i < n; ++i) {
            const double db = 10.0 * std::log10(edc[static_cast<std::size_t>(i)] / edc[0]);
            if (a == 0 && db < -5.0)
                a = i;
            if (b == 0 && db < -35.0)
                b = i;
        }
        REQUIRE(b > a);
        const double t60 = 60.0 / 30.0 * (b - a) / kSr;
        INFO("Spring Decay " << decay << " s measures " << t60 << " s");
        CHECK(t60 == Catch::Approx(decay).epsilon(0.12));

        if (decay == 2.0) {
            hba::dsp::SvfState lo, hi;
            const auto loC = hba::dsp::SvfCoefs::make(400.0, 4.0, kSr);
            const auto hiC = hba::dsp::SvfCoefs::make(3000.0, 4.0, kSr);
            std::vector<float> low(static_cast<std::size_t>(ms(60.0))), high(low.size());
            for (std::size_t i = 0; i < low.size(); ++i) {
                low[i] = static_cast<float>(lo.bandpass(loC, y[i]));
                high[i] = static_cast<float>(hi.bandpass(hiC, y[i]));
            }
            const double lowAt = centroid(low, 0, static_cast<int>(low.size())) / kSr * 1000.0;
            const double highAt = centroid(high, 0, static_cast<int>(high.size())) / kSr * 1000.0;
            INFO("400 Hz arrives at " << lowAt << " ms, 3 kHz at " << highAt << " ms");
            CHECK(lowAt - highAt > 6.0);
        }
    }
}

TEST_CASE("Kick knocks the spring once as it turns on and the crash rings out", "[engine][space]") {
    const bool cleared = GENERATE(false, true); // as the plug-in clears the engine when a bypass ends
    rm::Engine eng;
    eng.prepare(kSr, 256);
    rm::Params p = cleanEcho(250.0);
    p[rm::ParamId::feedback] = 0.2f;
    p[rm::ParamId::springDecay] = 1500.0f;
    const auto out = render(
                         eng, p, ms(6000.0), [](int) { return 0.0f; },
                         [&](int pos, rm::Params& q) {
                             q[rm::ParamId::kick] = pos >= ms(100.0) && pos < ms(2000.0) ? 1.0f : 0.0f;
                             if (cleared && pos >= ms(1600.0) && pos < ms(1600.0) + 256)
                                 eng.clearAudio();
                         })
                         .mono();
    const double before = peak(out, 0, ms(100.0));
    const double crash = peak(out, ms(100.0), ms(400.0));
    const double held = rms(out, ms(1700.0), ms(1990.0));
    const double struck = rms(out, ms(100.0), ms(390.0));
    const double after = peak(out, ms(5000.0), ms(6000.0));
    INFO("crash " << 20.0 * std::log10(crash) << " dBFS, held " << 20.0 * std::log10(held / struck) << " dB, rung out "
                  << 20.0 * std::log10(after / crash) << " dB");
    CHECK(before < 1.0e-6);
    CHECK(crash > 0.03);
    CHECK(held < struck * (cleared ? 1.0e-3 : 0.1)); // holding Kick does not knock again
    CHECK(after < crash * 1.0e-3);
}

TEST_CASE("Hiss and a kicked spring are as loud at every sample rate", "[engine][space]") {
    struct Levels {
        double hiss, crash;
    };
    const auto levels = [](double sr) {
        const auto play = [&](const rm::Params& p, const std::function<void(int, rm::Params&)>& atBlock) {
            rm::Engine eng;
            eng.prepare(sr, 256);
            const auto out = render(eng, p, static_cast<int>(4.0 * sr), [](int) { return 0.0f; }, atBlock).mono();
            return 20.0 * std::log10(rms(out, static_cast<int>(sr), static_cast<int>(4.0 * sr)));
        };
        rm::Params worn = cleanEcho(250.0);
        worn[rm::ParamId::wear] = 1.0f;
        rm::Params sprung = cleanEcho(250.0);
        sprung[rm::ParamId::springDecay] = 500.0f;
        // One knock after another, as each is a burst of its own noise.
        const auto knock = [&](int pos, rm::Params& q) {
            q[rm::ParamId::kick] = std::fmod(pos / sr, 0.2) < 0.1 ? 1.0f : 0.0f;
        };
        return Levels{play(worn, {}), play(sprung, knock)};
    };
    const Levels at48 = levels(48000.0);
    for (const double sr : {44100.0, 96000.0, 192000.0}) {
        const Levels at = levels(sr);
        INFO(sr << " Hz: hiss " << at.hiss << " dBFS and crash " << at.crash << ", at 48 kHz " << at48.hiss << " and "
                << at48.crash);
        CHECK(std::abs(at.hiss - at48.hiss) < 0.5);
        CHECK(std::abs(at.crash - at48.crash) < 1.0);
    }
}

TEST_CASE("Throw opens a gated echo input and accents an open one by 6 dB", "[engine][space]") {
    const auto echoLevel = [](bool gated, bool thrown) {
        rm::Engine eng;
        eng.prepare(kSr, 256);
        rm::Params p = cleanEcho(200.0);
        p[rm::ParamId::sendThrow] = gated ? 1.0f : 0.0f;
        p[rm::ParamId::dubThrow] = thrown ? 1.0f : 0.0f;
        const auto out = render(eng, p, ms(800.0), [](int i) {
                             return static_cast<float>(0.02 * std::sin(2.0 * kPi * 700.0 * i / kSr));
                         }).mono();
        return rms(out, ms(400.0), ms(800.0));
    };
    CHECK(echoLevel(true, false) < 1.0e-6);
    CHECK(echoLevel(true, true) > 1.0e-3);
    const double accent = 20.0 * std::log10(echoLevel(false, true) / echoLevel(false, false));
    INFO("Throw accents the echoes by " << accent << " dB");
    CHECK(accent == Catch::Approx(6.0).margin(1.0));
}

TEST_CASE("Spring, smear, shift and reverse at full stay bounded at 115% feedback", "[engine][space]") {
    rm::Engine eng;
    eng.prepare(kSr, 256);
    rm::Params p = rm::Params::defaults();
    p[rm::ParamId::feedback] = 1.15f;
    p[rm::ParamId::spring] = 1.0f;
    p[rm::ParamId::springDecay] = 8000.0f;
    p[rm::ParamId::smear] = 1.0f;
    p[rm::ParamId::shift] = 7.0f;
    p[rm::ParamId::reverse] = 1.0f;
    p[rm::ParamId::varispeed] = -12.0f;
    p[rm::ParamId::mix] = 1.0f;
    p[rm::ParamId::limit] = 0.0f;
    hba::dsp::XorShift32 noise{7u};
    const auto out = render(eng, p, ms(12000.0), [&](int i) {
        return i < ms(500.0) ? static_cast<float>(0.5 * noise.nextBipolar()) : 0.0f;
    });
    double most = 0.0;
    bool finite = true;
    for (std::size_t i = 0; i < out.l.size(); ++i) {
        finite = finite && std::isfinite(out.l[i]) && std::isfinite(out.r[i]);
        most = std::max(most, static_cast<double>(std::max(std::abs(out.l[i]), std::abs(out.r[i]))));
    }
    INFO("loudest " << 20.0 * std::log10(most) << " dBFS");
    CHECK(finite);
    CHECK(most < 4.0);
}

TEST_CASE("tailSeconds covers the spring's ring and the reverse heads' longer reach", "[engine][space]") {
    rm::Engine eng;
    eng.prepare(kSr, 256);
    const rm::ModRoutes none{};
    rm::Params p = cleanEcho(500.0);
    p[rm::ParamId::feedback] = 0.5f;
    const double plain = eng.tailSeconds(p, none);
    rm::Params sprung = p;
    sprung[rm::ParamId::spring] = 0.5f;
    sprung[rm::ParamId::springDecay] = 4000.0f;
    CHECK(eng.tailSeconds(sprung, none) >= plain + 5.9);
    rm::Params reversed = p;
    reversed[rm::ParamId::reverse] = 1.0f;
    CHECK(eng.tailSeconds(reversed, none) > plain + 0.4);
}

TEST_CASE("A quiet repeat comes back at exactly Feedback, at every drive and formulation", "[engine][space][truth]") {
    for (int form = 0; form < 4; ++form) {
        for (const float drive : {0.0f, 0.38f, 1.0f}) {
            rm::Engine eng;
            eng.prepare(kSr, 256);
            rm::Params p = cleanEcho(250.0);
            p[rm::ParamId::feedback] = 0.5f;
            p[rm::ParamId::drive] = drive;
            p[rm::ParamId::formulation] = static_cast<float>(form);
            const auto out = render(eng, p, ms(1300.0), [](int i) {
                                 return 0.125f * burst(i, 1000.0, ms(120.0), ms(5.0)); // -30 dBFS
                             }).l;
            const int lat = eng.latencySamples();
            const auto level = [&](int repeat) {
                const int at = lat + ms(250.0 * repeat);
                return rms(out, at + ms(30.0), at + ms(90.0));
            };
            for (int repeat = 2; repeat <= 4; ++repeat) {
                const double db = 20.0 * std::log10(level(repeat) / level(repeat - 1));
                INFO("formulation " << form << ", drive " << drive << ": repeat " << repeat << " at " << db << " dB");
                CHECK(db == Catch::Approx(20.0 * std::log10(0.5)).margin(0.5));
            }
        }
    }
}

TEST_CASE("The loop rings as long as the Echo Field draws, in every routing, and without resonance blooms only above "
          "100%",
          "[engine][space]") {
    struct Case {
        rm::DubRouting routing;
        rm::HeadPattern pattern;
        float crossFeed;
    };
    const auto measure = [](const Case& c, float fb, double untilMs) {
        rm::Engine eng;
        eng.prepare(kSr, 256);
        rm::Params p = cleanEcho(250.0);
        p[rm::ParamId::routing] = static_cast<float>(c.routing);
        p[rm::ParamId::headPattern] = static_cast<float>(c.pattern);
        p[rm::ParamId::crossFeed] = c.crossFeed;
        p[rm::ParamId::feedback] = fb;
        // Different noise each side, so the side mode rings too: Kronecker's strongest mode can be either.
        const int n = ms(untilMs);
        std::vector<float> l(static_cast<std::size_t>(n)), r(static_cast<std::size_t>(n));
        hba::dsp::XorShift32 noiseL{21u}, noiseR{77u};
        for (int i = 0; i < ms(50.0); ++i) {
            l[static_cast<std::size_t>(i)] = static_cast<float>(0.05 * noiseL.nextBipolar());
            r[static_cast<std::size_t>(i)] = static_cast<float>(0.05 * noiseR.nextBipolar());
        }
        const rm::Transport tr{120.0, 0.0, false};
        for (int pos = 0; pos < n; pos += 256)
            eng.process(p, tr, l.data() + pos, r.data() + pos, std::min(256, n - pos));
        for (std::size_t i = 0; i < l.size(); ++i)
            l[i] = std::sqrt(0.5f * (l[i] * l[i] + r[i] * r[i]));
        return l;
    };
    const auto level = [](const std::vector<float>& x, double fromMs, double toMs) {
        return 20.0 * std::log10(rms(x, ms(fromMs), ms(toMs)) + 1.0e-12);
    };
    std::vector<Case> cases{
        Case{rm::DubRouting::single, rm::HeadPattern::quarter, 0.0f},
        Case{rm::DubRouting::multiTap, rm::HeadPattern::quarter, 0.0f},
    };
    for (const Case c : hba::core::test::sweep({Case{rm::DubRouting::kronecker, rm::HeadPattern::quarter, 0.35f},
                                                Case{rm::DubRouting::kronecker, rm::HeadPattern::cascade, 0.7f},
                                                Case{rm::DubRouting::kronecker, rm::HeadPattern::wide, 0.35f}}))
        cases.push_back(c);
    for (const Case c : cases) {
        rm::Params p = cleanEcho(250.0);
        p[rm::ParamId::headPattern] = static_cast<float>(c.pattern);
        const auto mode = rm::loopMode(c.routing, c.crossFeed, c.pattern);
        const double drawn = rm::loopT60Seconds(rm::headDelayTimesMs(p, 120.0), mode.taps, 0.6);
        const auto out = measure(c, 0.6f, 9000.0);
        const double dbPerSec = (level(out, 2000.0, 3000.0) - level(out, 7000.0, 8000.0)) / 5.0;
        const double measured = 60.0 / dbPerSec;
        INFO("routing " << static_cast<int>(c.routing) << " pattern " << static_cast<int>(c.pattern) << " cross-feed "
                        << c.crossFeed << ": rings " << measured << " s, drawn " << drawn << " s, strongest mode gain "
                        << mode.gain);
        CHECK(measured == Catch::Approx(drawn).epsilon(0.15));

        // Just under unity the strongest mode still falls: with no Dub Resonance nothing blooms below 100%.
        const auto edge = measure(c, 0.97f, 30000.0);
        CHECK(level(edge, 26000.0, 28000.0) < level(edge, 2000.0, 4000.0) - 6.0);
    }
}

TEST_CASE("Heads pressed against the tape's end still fall below 100% Feedback", "[engine][space]") {
    // Quarter at 2 s on tape slowed an octave: the heads sit at 4000, 4140, 4140 and 4140 ms, off the pattern's
    // spacing, where the three that coincide add in a way the pattern's scan never sees.
    rm::Engine eng;
    eng.prepare(kSr, 256);
    rm::Params p = cleanEcho(2000.0);
    p[rm::ParamId::varispeed] = -12.0f;
    p[rm::ParamId::routing] = static_cast<float>(rm::DubRouting::kronecker);
    p[rm::ParamId::crossFeed] = 1.0f;
    p[rm::ParamId::feedback] = 0.85f;
    const int n = static_cast<int>(40.0 * kSr);
    std::vector<float> l(static_cast<std::size_t>(n)), r(static_cast<std::size_t>(n));
    hba::dsp::XorShift32 noiseL{5u}, noiseR{9u};
    for (int i = 0; i < static_cast<int>(0.05 * kSr); ++i) {
        l[static_cast<std::size_t>(i)] = static_cast<float>(0.05 * noiseL.nextBipolar());
        r[static_cast<std::size_t>(i)] = static_cast<float>(0.05 * noiseR.nextBipolar());
    }
    const rm::Transport tr{120.0, 0.0, false};
    for (int pos = 0; pos < n; pos += 256)
        eng.process(p, tr, l.data() + pos, r.data() + pos, std::min(256, n - pos));
    for (std::size_t i = 0; i < l.size(); ++i)
        l[i] = std::sqrt(0.5f * (l[i] * l[i] + r[i] * r[i]));
    const auto level = [&](double fromS, double toS) {
        return 20.0 * std::log10(rms(l, static_cast<int>(fromS * kSr), static_cast<int>(toS * kSr)) + 1.0e-12);
    };
    // Seven passes apart: at most 85% each, at least 9.9 dB down.
    INFO("6-10 s at " << level(6.0, 10.0) << " dB, 34-38 s at " << level(34.0, 38.0) << " dB");
    CHECK(level(34.0, 38.0) < level(6.0, 10.0) - 6.0);
}

TEST_CASE("The B-H picture's field scale is the head circuit's own", "[engine][space]") {
    for (const double sr : {44100.0, 48000.0, 96000.0}) {
        rm::detail::BiasedTapeHead head;
        head.prepare(sr);
        INFO(sr << " Hz: the head measures " << head.fieldPerInput() << " per unit input at 1 kHz");
        CHECK(head.fieldPerInput() == Catch::Approx(rm::kHeadFieldPerInput).epsilon(0.01));
    }
}
