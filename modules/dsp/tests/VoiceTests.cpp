// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/dsp/adsr.h>
#include <hba/dsp/control.h>
#include <hba/dsp/member_notes.h>
#include <hba/dsp/note_stack.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/unison.h>
#include <hba/dsp/va_filter.h>
#include <hba/dsp/voice_allocator.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <set>
#include <span>
#include <tuple>

namespace {

constexpr double kRate = 192000.0;

template <typename Filter> double settleDc(Filter& f, double g, double k, double level) {
    double y = 0.0;
    for (int n = 0; n < 20000; ++n)
        y = f.process(level, g, k, 1.0);
    return y / level;
}

// Rings the filter with an impulse, then measures the steady oscillation's peak
// and frequency over the last half second.
template <typename Filter> std::pair<double, double> ring(Filter& f, double g, double k) {
    const int total = static_cast<int>(kRate);
    double peak = 0.0, prev = 0.0;
    int crossings = 0;
    bool finite = true;
    for (int n = 0; n < total; ++n) {
        const double y = f.process(n == 0 ? 0.5 : 0.0, g, k, 1.0);
        finite = finite && std::isfinite(y);
        if (n >= total / 2) {
            peak = std::max(peak, std::abs(y));
            if (prev < 0.0 && y >= 0.0)
                ++crossings;
        }
        prev = y;
    }
    REQUIRE(finite);
    return {peak, static_cast<double>(crossings) / 0.5};
}

} // namespace

TEST_CASE("unison: a stack of one is the bare voice and wider stacks keep its power", "[dsp][unison]") {
    const auto one = hba::dsp::unisonGains(1, 0.8);
    CHECK(one.centre == 1.0);
    CHECK(one.side == 0.0);
    for (int n = 2; n <= hba::dsp::kMaxUnison; ++n) {
        const auto g = hba::dsp::unisonGains(n, 0.8);
        CHECK(g.centre * g.centre + static_cast<double>(n - 1) * g.side * g.side == Catch::Approx(1.0));
        CHECK(g.side == Catch::Approx(0.8 * g.centre));
    }
}

TEST_CASE("unison: spread phases are fixed, in range and distinct", "[dsp][unison]") {
    std::array<double, hba::dsp::kMaxUnison> a{}, b{}, c{};
    hba::dsp::unisonSpreadPhases(0.0, a);
    hba::dsp::unisonSpreadPhases(0.0, b);
    hba::dsp::unisonSpreadPhases(0.5, c);
    CHECK(a == b);
    CHECK(a != c);
    CHECK(a[0] == 0.0);
    std::set<double> seen(a.begin(), a.end());
    CHECK(seen.size() == a.size());
    for (double p : c) {
        CHECK(p >= 0.0);
        CHECK(p < 1.0);
    }
}

TEST_CASE("unison: offset tables start at the centre and reach the widest voice", "[dsp][unison]") {
    for (const auto& table : {hba::dsp::kSzaboOffsets, hba::dsp::kSymmetricOffsets}) {
        CHECK(table[0] == 0.0);
        double widest = 0.0;
        for (double o : table)
            widest = std::max(widest, std::abs(o));
        CHECK(widest == Catch::Approx(1.0));
    }
}

TEST_CASE("va filters: unity gain at DC without resonance", "[dsp][vafilter]") {
    const double g = hba::dsp::SvfCoefs::prewarp(1000.0, kRate);
    hba::dsp::TptLadder ladder;
    CHECK(settleDc(ladder, g, 0.0, 0.01) == Catch::Approx(1.0).margin(1e-3));
    hba::dsp::TptKorg35 korg;
    CHECK(settleDc(korg, g, 0.0, 0.01) == Catch::Approx(1.0).margin(1e-3));
    // With feedback the ladder's DC gain falls to 1 / (1 + k), the Moog way.
    hba::dsp::TptLadder resonant;
    CHECK(settleDc(resonant, g, 2.0, 0.01) == Catch::Approx(1.0 / 3.0).margin(1e-3));
}

TEST_CASE("va filters: self-oscillation is bounded and sits at the cutoff", "[dsp][vafilter]") {
    const double cutoff = 440.0;
    const double g = hba::dsp::SvfCoefs::prewarp(cutoff, kRate);
    {
        hba::dsp::TptLadder f;
        const auto [peak, hz] = ring(f, g, 1.05 * hba::dsp::TptLadder::kSelfOscillation);
        CHECK(peak > 0.05);
        CHECK(peak < 2.0);
        CHECK(hz == Catch::Approx(cutoff).epsilon(0.05));
    }
    {
        hba::dsp::TptKorg35 f;
        const auto [peak, hz] = ring(f, g, 1.05 * hba::dsp::TptKorg35::kSelfOscillation);
        CHECK(peak > 0.05);
        CHECK(peak < 2.0);
        CHECK(hz == Catch::Approx(cutoff).epsilon(0.05));
    }
}

TEST_CASE("va filters: below self-oscillation an impulse dies away", "[dsp][vafilter]") {
    const double g = hba::dsp::SvfCoefs::prewarp(2000.0, kRate);
    hba::dsp::TptLadder ladder;
    hba::dsp::TptKorg35 korg;
    const auto [lp, lhz] = ring(ladder, g, 3.0);
    const auto [kp, khz] = ring(korg, g, 1.5);
    CHECK(lp < 1e-6);
    CHECK(kp < 1e-6);
}

TEST_CASE("NoteStack gives last-note priority", "[dsp][voice]") {
    hba::dsp::NoteStack s;
    CHECK(s.top() == -1);
    s.push(40);
    s.push(45);
    s.push(43);
    CHECK(s.top() == 43);
    CHECK(s.remove(43));
    CHECK(s.top() == 45);
    CHECK(s.remove(40));
    CHECK(s.top() == 45);
    CHECK_FALSE(s.remove(40));
    s.push(40);
    s.push(45); // re-pressing moves it to the top, no duplicate
    CHECK(s.size() == 2);
    CHECK(s.top() == 45);
    s.remove(45);
    CHECK(s.top() == 40);
    s.remove(40);
    CHECK(s.empty());
}

TEST_CASE("NoteStack holds every MIDI note at once and ignores notes outside the range", "[dsp][voice]") {
    hba::dsp::NoteStack s;
    for (int n = 0; n < 128; ++n)
        s.push(n);
    s.push(64); // re-press at capacity: moves, never overflows
    s.push(-1);
    s.push(128);
    CHECK(s.size() == 128);
    CHECK(s.top() == 64);
    s.clear();
    CHECK(s.empty());
}

namespace {

using hba::dsp::Adsr;
using hba::dsp::AdsrRates;
using hba::dsp::AdsrShape;

// One-pole rates for stage times in seconds: attack from silence to full, decay and release 60 dB along.
AdsrRates ratesFor(double rate, double attack, double decay, double release, const AdsrShape& shape) {
    const double dt = 1.0 / rate;
    const double attackSpan = std::log(shape.attackAim / (shape.attackAim - 1.0));
    const double stageSpan = std::log(1000.0);
    return {hba::dsp::onePoleCoef(attack / attackSpan, dt), hba::dsp::onePoleCoef(decay / stageSpan, dt),
            hba::dsp::onePoleCoef(0.015, dt), hba::dsp::onePoleCoef(release / stageSpan, dt)};
}

// Samples the attack takes from silence to full.
long attackSamples(double rate, double attack) {
    const AdsrShape shape{};
    const AdsrRates r = ratesFor(rate, attack, 0.1, 0.1, shape);
    Adsr env{shape};
    env.trigger();
    long n = 0;
    while (env.stage() == Adsr::Stage::attack) {
        env.tick(r, 0.5);
        ++n;
    }
    return n;
}

} // namespace

TEST_CASE("Adsr: attack rises to full on its curve, decay settles on the sustain level and release frees it",
          "[dsp][voice][adsr]") {
    constexpr double rate = 48000.0;
    const AdsrShape shape{.attackAim = 1.2, .snapToSustain = true, .freeLevel = 1.0e-5};
    const AdsrRates r = ratesFor(rate, 0.01, 0.2, 0.3, shape);
    Adsr env{shape};
    CHECK_FALSE(env.active());
    CHECK(env.tick(r, 0.6) == 0.0);

    env.trigger();
    double prev = 0.0;
    double worst = 0.0;
    long n = 0;
    while (env.stage() == Adsr::Stage::attack) {
        const double level = env.tick(r, 0.6);
        ++n;
        CHECK(level > prev);
        if (level < 1.0) {
            const double curve = shape.attackAim * (1.0 - std::pow(1.0 - r.attack, static_cast<double>(n)));
            worst = std::max(worst, std::abs(level - curve));
        }
        prev = level;
    }
    CHECK(worst < 1.0e-12);
    CHECK(env.level() == 1.0);
    CHECK(static_cast<double>(n) / rate == Catch::Approx(0.01).margin(1.0 / rate));

    while (env.stage() == Adsr::Stage::decay) {
        const double level = env.tick(r, 0.6);
        CHECK(level <= prev);
        CHECK(level >= 0.6);
        prev = level;
    }
    CHECK(env.stage() == Adsr::Stage::sustain);
    CHECK(env.level() == 0.6);
    for (int i = 0; i < 4800; ++i)
        env.tick(r, 0.6);
    CHECK(env.level() == 0.6);

    env.release();
    CHECK(env.releasing());
    long released = 0;
    while (env.active()) {
        env.tick(r, 0.6);
        ++released;
    }
    CHECK(env.level() == 0.0);
    // 60 dB per release time, so 0.6 falls past -100 dB in a little under two of them.
    const double expected = 0.3 * (std::log(0.6 / 1.0e-5) / std::log(1000.0));
    CHECK(static_cast<double>(released) / rate == Catch::Approx(expected).margin(2.0 / rate));
}

TEST_CASE("Adsr: without the snap the sustain stage closes the last of the decay at the follow rate",
          "[dsp][voice][adsr]") {
    const AdsrRates r{.attack = 1.0, .decay = 0.01, .follow = 0.5, .release = 0.01};
    Adsr snapping{AdsrShape{.attackAim = 1.2, .snapToSustain = true, .freeLevel = 1.0e-5}};
    Adsr following{AdsrShape{.attackAim = 1.2, .snapToSustain = false, .freeLevel = 1.0e-5}};
    snapping.trigger();
    following.trigger();
    while (following.stage() != Adsr::Stage::sustain) {
        snapping.tick(r, 0.25);
        following.tick(r, 0.25);
    }
    CHECK(snapping.level() == 0.25);
    const double gap = following.level() - 0.25;
    CHECK(gap > 0.0);
    CHECK(gap < Adsr::kSettle);
    following.tick(r, 0.25);
    CHECK(following.level() - 0.25 == Catch::Approx(0.5 * gap));

    // A sustain level that moves is followed, never stepped to.
    snapping.tick(r, 0.75);
    CHECK(snapping.level() == Catch::Approx(0.5));
}

TEST_CASE("Adsr: a retrigger climbs from where the note is, never from zero", "[dsp][voice][adsr]") {
    const AdsrShape shape{.attackAim = 1.25, .snapToSustain = true, .freeLevel = 1.0e-4};
    const AdsrRates r = ratesFor(48000.0, 0.005, 0.1, 0.5, shape);
    Adsr env{shape};
    env.trigger();
    for (int i = 0; i < 4800; ++i)
        env.tick(r, 0.8);
    env.release();
    for (int i = 0; i < 2400; ++i)
        env.tick(r, 0.8);
    const double before = env.level();
    REQUIRE(before > 0.1);
    env.trigger();
    const double after = env.tick(r, 0.8);
    CHECK(after > before);
    CHECK(after - before < 0.02);

    // Instant rates jump straight to full and the sustain level: the stage order is kept, not skipped.
    Adsr instant{shape};
    const AdsrRates now{};
    instant.trigger();
    CHECK(instant.tick(now, 0.3) == 1.0);
    CHECK(instant.stage() == Adsr::Stage::decay);
    CHECK(instant.tick(now, 0.3) == 0.3);
    CHECK(instant.stage() == Adsr::Stage::sustain);

    Adsr idle{shape};
    idle.release();
    CHECK_FALSE(idle.active());
}

TEST_CASE("Adsr: an attack takes the same time at any sample rate", "[dsp][voice][adsr]") {
    for (double attack : {0.002, 0.02, 0.4}) {
        CAPTURE(attack);
        CHECK(static_cast<double>(attackSamples(44100.0, attack)) / 44100.0 ==
              Catch::Approx(attack).margin(1.0 / 44100.0));
        CHECK(static_cast<double>(attackSamples(192000.0, attack)) / 192000.0 ==
              Catch::Approx(attack).margin(1.0 / 192000.0));
    }
}

TEST_CASE("chooseVoice: the voice playing the note, else the first free one, else the cheapest to steal",
          "[dsp][voice][allocator]") {
    struct Slot {
        bool on = false;
        int note = -1;
        double cost = 0.0;
    };
    const auto plays = [](int note) { return [note](const Slot& s) { return s.on && s.note == note; }; };
    const auto isFree = [](const Slot& s) { return !s.on; };
    const auto cost = [](const Slot& s) { return s.cost; };

    std::array<Slot, 4> voices{Slot{true, 60, 3.0}, Slot{false, 62, 0.0}, Slot{true, 64, 1.0}, Slot{false, -1, 0.0}};
    CHECK(hba::dsp::chooseVoice(voices, plays(64), isFree, cost) == 2);
    // A free voice that last played the note is free, not the same note.
    CHECK(hba::dsp::chooseVoice(voices, plays(62), isFree, cost) == 1);
    CHECK(hba::dsp::chooseVoice(voices, plays(67), isFree, cost) == 1);

    voices = {Slot{true, 60, 3.0}, Slot{true, 62, 1.0}, Slot{true, 64, 2.0}, Slot{true, 65, 1.0}};
    CHECK(hba::dsp::chooseVoice(voices, plays(67), isFree, cost) == 1);
    CHECK(hba::dsp::chooseVoice(voices, isFree, cost) == 1);
    // A part of the voices, as a span.
    CHECK(hba::dsp::chooseVoice(std::span(voices).first(1), isFree, cost) == 0);
    CHECK(hba::dsp::chooseVoice(std::span(voices).subspan(2), isFree, cost) == 1);
}

TEST_CASE("chooseVoice: a tuple cost ranks by its first element, then the next", "[dsp][voice][allocator]") {
    struct Slot {
        bool releasing = false;
        double level = 0.0;
        int age = 0;
    };
    // Releasing voices first, the quietest of them; else the oldest. Equal ranks go to the first.
    const auto cost = [](const Slot& s) {
        return std::tuple{!s.releasing, s.releasing ? s.level : 0.0, s.releasing ? 0 : s.age};
    };
    const auto never = [](const Slot&) { return false; };
    std::array<Slot, 4> voices{Slot{false, 1.0, 3}, Slot{true, 0.4, 9}, Slot{true, 0.2, 7}, Slot{true, 0.2, 1}};
    CHECK(hba::dsp::chooseVoice(voices, never, cost) == 2);
    voices = {Slot{false, 1.0, 5}, Slot{false, 0.4, 2}, Slot{false, 0.2, 2}, Slot{false, 0.2, 8}};
    CHECK(hba::dsp::chooseVoice(voices, never, cost) == 1);
}

TEST_CASE("A held note remembers its member channel, pressure and velocity across other notes", "[dsp][voice]") {
    hba::dsp::MemberNotes keys;
    CHECK(keys.top().note == -1);
    keys.push(64, 2, 0.4f);
    keys.push(64, 9, 0.7f);
    keys.push(67, 9, 0.6f);
    keys.setPressure(64, 0.8f);
    CHECK_FALSE(keys.release(67, 2));
    REQUIRE(keys.release(67, 9));
    CHECK(keys.top().channel == 9);
    CHECK(keys.top().velocity == 0.7f);
    CHECK(keys.top().pressure == 0.8f);
    keys.clearPressures();
    REQUIRE(keys.release(64, 9));
    CHECK(keys.top().channel == 2);
    CHECK(keys.top().velocity == 0.4f);
    CHECK(keys.top().pressure == 0.f);
    keys.clear();
    CHECK(keys.top().note == -1);
}

TEST_CASE("Last-note priority survives filling every member and releasing keys out of order", "[dsp][voice]") {
    hba::dsp::MemberNotes keys;
    for (int note = 0; note <= 127; ++note)
        for (int ch = 1; ch <= 16; ++ch)
            keys.push(note, ch, 0.5f);
    keys.push(-1, 2, 0.6f);
    keys.push(65, 17, 0.6f);
    keys.push(128, 1, 0.6f);
    CHECK(keys.top().note == 127);
    CHECK(keys.top().channel == 16);
    CHECK(keys.release(33, 4));
    CHECK_FALSE(keys.release(33, 4));
    keys.push(21, 5, 0.9f);
    REQUIRE(keys.top().note == 21);
    REQUIRE(keys.release(21, 5));
    CHECK(keys.top().note == 127);
    CHECK(keys.top().channel == 16);
}

TEST_CASE("A member-only pressure reset and note clear preserve other fingers on the same pitch", "[dsp][voice]") {
    hba::dsp::MemberNotes keys;
    keys.push(64, 2, 0.4f);
    keys.push(64, 3, 0.8f);
    keys.setPressure(64, 0.5f, 3);
    keys.setPressure(64, 0.8f, 2);
    CHECK(keys.top().pressure == 0.5f);
    keys.clearPressures(3);
    CHECK(keys.top().pressure == 0.f);
    keys.clearMidi(3);
    CHECK(keys.top().channel == 2);
    CHECK(keys.top().pressure == 0.8f);
}

TEST_CASE("Release velocity is retained until pedal up and cleared by the next strike") {
    hba::dsp::Adsr env;
    const hba::dsp::AdsrRates rates{1.0, 1.0, 1.0, 0.1};
    env.trigger();
    env.tick(rates, 1.0);
    env.setReleaseVelocity(1.0f);
    CHECK(env.tick(rates, 1.0) == 1.0);
    env.release();
    CHECK(env.tick(rates, 1.0) == Catch::Approx(0.6));
    env.trigger();
    env.tick(rates, 1.0);
    env.release();
    CHECK(env.tick(rates, 1.0) == Catch::Approx(0.9));
}

TEST_CASE("Overlapping zone and member pedals release only the unheld fingers", "[dsp][voice][mpe]") {
    hba::dsp::MemberPedals pedals;
    CHECK_FALSE(pedals.set(true, 16));
    CHECK(pedals.holds(16));
    CHECK_FALSE(pedals.holds(2));
    CHECK_FALSE(pedals.set(true));
    CHECK_FALSE(pedals.holds(hba::dsp::MemberNotes::kAudition));
    CHECK(pedals.holds(2));
    CHECK(pedals.set(false));
    CHECK(pedals.holds(16));
    CHECK_FALSE(pedals.holds(2));
    CHECK_FALSE(pedals.set(false, 2));
    CHECK(pedals.set(false, 16));
    CHECK_FALSE(pedals.holds(16));
    pedals.set(true);
    pedals.set(true, 2);
    CHECK(pedals.set(false, 2));
    CHECK(pedals.holds(2));
}

TEST_CASE("Key pressure on unison notes survives the other member resetting", "[dsp][voice][mpe]") {
    hba::dsp::KeyPressures pressure;
    pressure.set(60, 0.3f, 2);
    pressure.set(60, 0.8f, 16);
    CHECK(pressure.get(60, 2) == 0.3f);
    CHECK(pressure.get(60, 16) == 0.8f);
    pressure.clear(2);
    CHECK(pressure.get(60, 2) == 0.f);
    CHECK(pressure.get(60, 16) == 0.8f);
    pressure.set(60, 0.5f);
    CHECK(pressure.get(60, 16) == 0.5f);
    CHECK(pressure.get(60, 2) == 0.5f);
    pressure.clear();
    CHECK(pressure.get(60, 16) == 0.f);
}

TEST_CASE("An expressive chord keeps two unisons and freezes a pedalled finger on release", "[dsp][mpe]") {
    hba::dsp::ExpressiveChord chord;
    const auto& a = chord.fingers()[0];
    const auto& b = chord.fingers()[14];
    chord.bend(2, 2.25f);
    chord.noteOn(2, 60, 0.8f);
    chord.noteOn(16, 60, 0.4f);
    chord.pressure(2, 0.7f, 60);
    chord.slide(2, -0.9f);
    chord.sustain(1, true);
    chord.sustain(2, true);
    chord.noteOff(2, 60, 0.6f);
    chord.bend(2, 0);
    chord.slide(2, 0);
    chord.pressure(2, 0);
    chord.sustain(1, false);
    CHECK(a.active);
    CHECK_FALSE(a.down);
    CHECK(a.bend == 2.25f);
    CHECK(a.pressure == 0.7f);
    CHECK(a.slide == -0.9f);
    CHECK(a.lift == 0.6f);
    CHECK(b.pressure == 0);
    CHECK(b.bend == 0);
    chord.sustain(2, false);
    CHECK_FALSE(a.active);
    REQUIRE(chord.active());
    chord.panic(2);
    CHECK(b.down);
    chord.reset(16);
    CHECK(b.down);
    chord.panic(1);
    CHECK_FALSE(chord.active());
}
