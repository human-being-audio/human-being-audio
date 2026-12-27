// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Hatflux Empirical DSP Truth Tests:
//   - Metal Matrix TPT SVF Bandpass matches ss::law::svfBandpassResponse within <= 0.05 dB
//   - Master High-Pass + 2.2 kHz Pivot Tilt matches ss::law::masterToneResponse within <= 0.05 dB
//   - The bronze plate's bands, stick bands, FM pairs and rivets sound where ss::law places them, within <= 0.05 dB
//   - ADAA1 Console Drive matches static transfer within <= 0.05 dB
//   - Physical Hi-Hat Choke: Closed Hat & Pedal Chick damp Open Hat cleanly within chokeMs
//   - 4-lane polymetric Micro-Groove Top-Loop, PhISEM stereo shaker, 0% CPU room sleep & real-time benchmark
#include "cymbal_plate.h"
#include "groove_runtime.h"
#include "tone_bus.h"

#include "ss/dsp_law.h"
#include "ss/engine.h"
#include "ss/groove.h"
#include "ss/preset.h"

#include <hba/core/test/sweep.h>
#include <hba/core/test/held_laws.h>
#include <hba/dsp/probe.h>
#include <hba/dsp/svf.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <complex>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

namespace {

template <typename ProcFn> double probeGainDb(ProcFn&& fn, double freqHz, double sampleRate) {
    const double w = 2.0 * std::numbers::pi_v<double> * freqHz / sampleRate;
    const double period = sampleRate / freqHz;
    const int settle = static_cast<int>(std::ceil(std::max(0.16 * sampleRate, 32.0 * period)));
    const int measure = static_cast<int>(std::lround(48.0 * period));
    const int total = settle + measure;
    constexpr double kAmp = 0.004;
    std::vector<double> in(static_cast<std::size_t>(total), 0.0);
    std::vector<double> out(static_cast<std::size_t>(total), 0.0);
    for (int i = 0; i < total; ++i)
        in[static_cast<std::size_t>(i)] = kAmp * std::sin(w * static_cast<double>(i));

    fn(in.data(), out.data(), total);

    std::complex<double> inBin{}, outBin{};
    for (int i = 0; i < measure; ++i) {
        const double t = static_cast<double>(settle + i);
        const double hann = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi_v<double> * static_cast<double>(i) /
                                                 static_cast<double>(measure));
        const std::complex<double> ph = std::polar(hann, -w * t);
        inBin += in[static_cast<std::size_t>(settle + i)] * ph;
        outBin += out[static_cast<std::size_t>(settle + i)] * ph;
    }
    const double mag = std::abs(inBin) > 0.0 ? std::abs(outBin / inBin) : 0.0;
    return hba::dsp::probe::toDb(mag);
}

// Every hit a groove plays over `steps` steps at 48 kHz, as {sample, hit}. `hostBpm` moves the song and `bpm` is what
// the engine was told at the block's start, two different figures while the tempo moves.
template <typename SwingFn>
std::vector<std::pair<int, ss::dsp::GrooveTrigger>> playGroove(const ss::GroovePattern& pattern, int steps, double bpm,
                                                               double hostBpm, SwingFn&& swing) {
    constexpr double kSr = 48000.0;
    constexpr int kBlock = 512;
    std::vector<std::pair<int, ss::dsp::GrooveTrigger>> hits;
    hits.reserve(static_cast<std::size_t>(steps) * 16); // the groove calls back in real time: no growing there
    ss::dsp::GrooveRuntime groove;
    groove.reset();
    const double songPerSample = hostBpm / 60.0 / kSr;
    // To the middle of the last step, which the fullest swing has started and a late block has not left.
    const int samples = static_cast<int>(std::lround((steps - 0.5) * 0.25 / songPerSample));
    for (int n = 0; n < samples; ++n) {
        const int blockStart = n - n % kBlock;
        const double ppq = blockStart * songPerSample + (n - blockStart) * bpm / 60.0 / kSr;
        groove.tickSample(kSr, bpm, ppq, true, true, pattern, 2, swing(blockStart / kSr), 0.0, {16, 16, 16, 16}, true,
                          [&](const ss::dsp::GrooveTrigger& hit) { hits.emplace_back(n, hit); });
    }
    return hits;
}

// The groove's own controls, and what the host does with the song around it.
struct Song {
    int rate = 2;
    double swing = 0.0;
    double human = 0.0;
    std::array<int, ss::kGrooveLanes> lens{16, 16, 16, 16};
    double bpm = 120.0;
    double from = 0.0;
    double loopStart = 0.0;
    double loopEnd = 0.0;
    bool reportsLoop = true;
};

struct Hit {
    int sample;
    double beat; // the song's position as it plays
    ss::dsp::GrooveTrigger trigger;
};

// What the groove plays at 48 kHz in a song that starts at `from` and goes round its loop, if it has one.
std::vector<Hit> playSong(const ss::GroovePattern& pattern, const Song& song, double seconds) {
    constexpr double kSr = 48000.0;
    std::vector<Hit> hits;
    hits.reserve(1u << 14); // the groove calls back in real time: no growing there
    ss::dsp::GrooveRuntime groove;
    groove.reset();
    if (song.reportsLoop) {
        groove.loopStart = song.loopStart;
        groove.loopEnd = song.loopEnd;
    }
    const double perSample = song.bpm / 60.0 / kSr;
    const auto loop = std::lround((song.loopEnd - song.loopStart) / perSample);
    const auto beforeLoop = std::lround((song.loopEnd - song.from) / perSample);
    const auto position = [&](long n) {
        return loop > 0 && n >= beforeLoop ? song.loopStart + static_cast<double>((n - beforeLoop) % loop) * perSample
                                           : song.from + static_cast<double>(n) * perSample;
    };
    for (int n = 0; n < static_cast<int>(seconds * kSr); ++n) {
        const double beat = position(n);
        groove.tickSample(kSr, song.bpm, beat, true, true, pattern, song.rate, song.swing, song.human, song.lens, true,
                          [&](const ss::dsp::GrooveTrigger& hit) { hits.push_back({n, beat, hit}); });
    }
    return hits;
}

ss::GroovePattern hatsAt(int timing) {
    ss::GroovePattern pattern{};
    for (auto& step : pattern.lanes[0]) {
        step.active = true;
        step.timing = static_cast<std::int8_t>(timing);
    }
    return pattern;
}

struct NoteOn {
    int tick;
    int note;
    int velocity;
};

// The note-ons of the file `hba::core::encodeSmf` writes: one track, every status byte written out.
std::vector<NoteOn> noteOns(const std::vector<std::uint8_t>& smf) {
    std::vector<NoteOn> notes;
    std::size_t at = 22; // past the header and the track's own
    int tick = 0;
    const auto number = [&] {
        int value = 0;
        while (smf.at(at) & 0x80u)
            value = (value << 7) | (smf.at(at++) & 0x7f);
        return (value << 7) | smf.at(at++);
    };
    while (at < smf.size()) {
        tick += number();
        const int status = smf.at(at++);
        if (status == 0xff) {
            ++at;
            const int length = number();
            at += static_cast<std::size_t>(length);
            continue;
        }
        if ((status & 0xf0) == 0x90)
            notes.push_back({tick, smf.at(at), smf.at(at + 1)});
        at += 2;
    }
    return notes;
}

} // namespace

TEST_CASE("ADAA1 Console Drive matches its static transfer within 0.05 dB", "[engine][truth][drive]") {
    for (double drive : {0.12, 0.45, 0.8, 1.0}) {
        // The dry share, and the saturated one with the drive's gain taken back.
        const double wet = drive * drive * 0.55 + drive * 0.45;
        const auto transfer = [&](double x) {
            return x * (1.0 - wet) +
                   ss::law::consoleTransfer(x * ss::law::consoleDriveGain(drive)) * wet / (1.0 + 0.72 * drive);
        };
        for (double level : {0.02, 0.2, 0.5, 1.0, 1.6}) {
            // A ramp slow enough to read as one level, and fast enough to go through the antiderivative.
            std::array<double, 64> in{}, out{};
            for (std::size_t i = 0; i < in.size(); ++i)
                in[i] = level * (1.0 + 1.0e-3 * static_cast<double>(i));
            ss::Engine::measureConsoleDriveBlock(drive, in.data(), out.data(), static_cast<int>(in.size()));
            for (std::size_t i = 1; i < in.size(); ++i) {
                CAPTURE(drive, level, i);
                REQUIRE(std::abs(hba::dsp::probe::toDb(out[i] / transfer(in[i]))) <= 0.05);
            }
        }
    }
}

TEST_CASE("The exported groove MIDI is the groove that plays", "[engine][groove]") {
    ss::GroovePattern pattern{};
    for (int s = 0; s < 16; ++s) {
        auto& step = pattern.lanes[0][static_cast<std::size_t>(s)];
        step.active = true;
        step.open = static_cast<std::uint8_t>(36 + s); // across the open hat's threshold
    }
    for (double swing : {0.0, 0.4, 1.0}) {
        const auto played = playGroove(pattern, 32, 120.0, 120.0, [&](double) { return swing; });
        const auto file =
            noteOns(ss::buildGrooveMidiBytes(pattern, {16, 16, 16, 16}, 2, static_cast<float>(swing), 0.0f, 120.0, 2));
        REQUIRE(played.size() == 32);
        REQUIRE(file.size() == played.size());
        for (std::size_t i = 0; i < file.size(); ++i) {
            CAPTURE(swing, i);
            const double fileSeconds = file[i].tick * 0.5 / 480.0;
            CHECK(fileSeconds == Catch::Approx(played[i].first / 48000.0).margin(0.0006)); // half a tick
            CHECK((file[i].note == 46) == !played[i].second.chokeOpen);
        }
    }
}

TEST_CASE("The groove's ratchets and micro-timing keep the song's tempo from 20 to 400 BPM", "[engine][groove]") {
    ss::GroovePattern pattern{};
    auto& first = pattern.lanes[0][0];
    first.active = true;
    first.ratchet = 2;
    first.timing = 10;
    for (double bpm : {20.0, 25.0, 120.0, 350.0, 400.0}) {
        CAPTURE(bpm);
        const double step = 15.0 / bpm; // seconds
        const auto played = playGroove(pattern, 16, bpm, bpm, [](double) { return 0.0; });
        REQUIRE(played.size() == 2);
        CHECK(played[0].first / 48000.0 == Catch::Approx(0.010).margin(0.0001));
        CHECK(played[1].first / 48000.0 == Catch::Approx(0.010 + 0.5 * step).margin(0.0001));

        const auto file = noteOns(ss::buildGrooveMidiBytes(pattern, {16, 16, 16, 16}, 2, 0.0f, 0.0f, bpm, 1));
        REQUIRE(file.size() == 2);
        const double tick = 60.0 / bpm / 480.0;
        for (std::size_t i = 0; i < file.size(); ++i)
            CHECK(file[i].tick * tick == Catch::Approx(played[i].first / 48000.0).margin(0.6 * tick));
    }
}

TEST_CASE("Each groove step plays once whatever moves the song position under it", "[engine][groove]") {
    const auto pattern = hatsAt(GENERATE(0, -20, 20));
    const auto steady = [](double) { return 0.3; };

    SECTION("Swing swept while the loop runs") {
        CHECK(playGroove(pattern, 128, 120.0, 120.0, [](double t) {
                  return 0.5 + 0.5 * std::sin(2.0 * std::numbers::pi_v<double> * 0.7 * t);
              }).size() == 128);
    }
    SECTION("a host that slows inside every block, which each block overruns") {
        CHECK(playGroove(pattern, 100, 30.0, 26.0, steady).size() == 100);
    }
    SECTION("a host loop still plays its steps on every pass") {
        ss::dsp::GrooveRuntime groove;
        groove.reset();
        int hits = 0;
        for (int n = 0; n < 4 * 48000; ++n) // one beat at 120 BPM, eight times
            groove.tickSample(48000.0, 120.0, (n % 24000) / 24000.0, true, true, pattern, 2, 0.3, 0.0, {16, 16, 16, 16},
                              true, [&](const ss::dsp::GrooveTrigger&) { ++hits; });
        CHECK(hits == (pattern.lanes[0][0].timing < 0 ? 33 : 32)); // the next pass's first, before this one's end
    }
}

TEST_CASE("A step set early plays early and one set late plays late, to the sample", "[engine][groove]") {
    for (double bpm : {60.0, 120.0, 174.0, 400.0}) {
        for (int rate : {2, 5}) {
            for (double swing : {0.0, 0.5}) {
                for (int timing : {-35, -30, -1, 0, 1, 30, 35}) {
                    CAPTURE(bpm, rate, swing, timing);
                    ss::GroovePattern pattern{};
                    for (std::size_t s : {5u, 8u, 9u, 14u}) {
                        pattern.lanes[0][s].active = true;
                        pattern.lanes[0][s].timing = static_cast<std::int8_t>(timing);
                    }
                    Song song;
                    song.rate = rate;
                    song.swing = swing;
                    song.bpm = bpm;
                    const double step = ss::kGrooveRateQuarters[static_cast<std::size_t>(rate)] * 60.0 / bpm;
                    const auto hits = playSong(pattern, song, 15.9 * step + 0.036);
                    REQUIRE(hits.size() == 4);
                    std::size_t i = 0;
                    for (int s : {5, 8, 9, 14}) {
                        const double place = s + (s % 2 ? swing * ss::kGrooveSwingDepth : 0.0);
                        CAPTURE(s);
                        // The first sample at or after its time.
                        CHECK(std::abs(hits[i++].sample - std::ceil(place * step * 48000.0 - 1.0e-6) - timing * 48.0) <=
                              1.0);
                    }
                }
            }
        }
    }
}

TEST_CASE("Humanize moves steps early as often as late, by up to 9.5 ms", "[engine][groove]") {
    Song song;
    song.human = 1.0;
    song.lens = {32, 32, 32, 32};
    const auto hits = playSong(hatsAt(0), song, 256 * 0.125 - 0.06);
    REQUIRE(hits.size() == 256);
    double sum = 0.0;
    double earliest = 0.0;
    double latest = 0.0;
    for (std::size_t i = 1; i < hits.size(); ++i) {
        const double ms = hits[i].sample / 48.0 - static_cast<double>(i) * 125.0;
        sum += ms;
        earliest = std::min(earliest, ms);
        latest = std::max(latest, ms);
    }
    CHECK(std::abs(sum / 255.0) < 1.0);
    CHECK(earliest == Catch::Approx(-9.5).margin(0.4));
    CHECK(latest == Catch::Approx(9.5).margin(0.4));
}

TEST_CASE("The exported groove plays every nudge, ratchet, chance and Humanize the groove does", "[engine][groove]") {
    ss::GroovePattern pattern{};
    for (std::size_t lane = 0; lane < pattern.lanes.size(); ++lane)
        for (std::size_t s = 0; s < 32; ++s) {
            auto& step = pattern.lanes[lane][s];
            step.active = (s + lane) % 3 != 0;
            step.vel = static_cast<std::uint8_t>(40 + (s * 7 + lane * 11) % 88);
            step.timing = static_cast<std::int8_t>(static_cast<int>(s * 13 + lane * 5) % 71 - 35);
            step.ratchet = static_cast<std::uint8_t>(1 + (s + lane) % 4);
            step.prob = static_cast<std::uint8_t>(s % 4 == 1 ? 55 : 100);
        }
    pattern.lanes[0][0] = {true, 100, 15, -30, 2, 100}; // due before the song starts

    for (double human : {0.0, 0.7}) {
        Song song;
        song.swing = 0.4;
        song.human = human;
        song.lens = {16, 12, 7, 5};
        song.loopStart = song.loopEnd = 8.0; // the clip's end, which nothing follows
        const auto played = playSong(pattern, song, 4.0);
        auto file = noteOns(ss::buildGrooveMidiBytes(pattern, song.lens, song.rate, static_cast<float>(song.swing),
                                                     static_cast<float>(human), song.bpm, 2));
        CAPTURE(human);
        std::erase_if(file, [](const NoteOn& n) { return n.tick >= 3840; });
        REQUIRE(played.size() > 100);
        REQUIRE(file.size() == played.size());
        for (int lane = 0; lane < ss::kGrooveLanes; ++lane) {
            std::vector<Hit> mine;
            std::vector<NoteOn> theirs;
            std::copy_if(played.begin(), played.end(), std::back_inserter(mine),
                         [&](const Hit& h) { return h.trigger.lane == lane; });
            std::copy_if(file.begin(), file.end(), std::back_inserter(theirs), [&](const NoteOn& n) {
                return n.note == ss::kGrooveLaneMidiNotes[static_cast<std::size_t>(lane)] ||
                       (lane == 0 && n.note == 46);
            });
            REQUIRE(theirs.size() == mine.size());
            // Hits less than a tick apart can change places in the file.
            const auto firstIn = [](double a, int av, double b, int bv) { return a != b ? a < b : av < bv; };
            std::sort(mine.begin(), mine.end(), [&](const Hit& a, const Hit& b) {
                return firstIn(std::round(a.sample / 25.0), static_cast<int>(a.trigger.vel * 127.0f),
                               std::round(b.sample / 25.0), static_cast<int>(b.trigger.vel * 127.0f));
            });
            std::sort(theirs.begin(), theirs.end(), [&](const NoteOn& a, const NoteOn& b) {
                return firstIn(a.tick * 2.0, a.velocity, b.tick * 2.0, b.velocity);
            });
            for (std::size_t i = 0; i < mine.size(); ++i) {
                CAPTURE(lane, i, theirs[i].tick, mine[i].sample);
                CHECK(std::abs(theirs[i].tick * 50.0 - mine[i].sample) <= 27.0); // half a tick
                CHECK(theirs[i].velocity == std::lround(mine[i].trigger.vel * 127.0f));
            }
        }
    }
}

TEST_CASE("A step due before the song starts plays as it starts", "[engine][groove]") {
    for (double from : {0.0, 4.0, 63.0}) {
        CAPTURE(from);
        Song song;
        song.from = from;
        const auto hits = playSong(hatsAt(-30), song, 0.45);
        REQUIRE(hits.size() == 4);
        CHECK(hits[0].sample == 0);
        for (int i = 1; i < 4; ++i)
            CHECK(std::abs(hits[static_cast<std::size_t>(i)].sample - (i * 6000 - 1440)) <= 1);
    }
}

TEST_CASE("The groove waits out a count-in, and beat 0 plays its first step once", "[engine][groove]") {
    ss::GroovePattern pattern{};
    pattern.lanes[0][0].active = true;
    pattern.lanes[1] = hatsAt(-30).lanes[0];
    Song song;
    for (double from : {-4.0, -1.5, -0.3}) {
        CAPTURE(from);
        song.from = from;
        std::array<std::vector<double>, 2> beats;
        for (const auto& hit : playSong(pattern, song, (0.45 - from) * 0.5))
            beats[static_cast<std::size_t>(hit.trigger.lane)].push_back(hit.beat);
        REQUIRE(beats[0].size() == 1);
        CHECK(beats[0][0] == Catch::Approx(0.0).margin(1.0e-4));
        // Steps set 30 ms early: the first has its lead here, where a song that starts on beat 0 has none.
        REQUIRE(beats[1].size() == 3);
        for (std::size_t i = 0; i < 3; ++i)
            CHECK(beats[1][i] == Catch::Approx(0.25 * static_cast<double>(i) - 0.06).margin(1.0e-4));
    }

    // Back to a count-in from the middle of a song, and stopped there with Latch on, which plays on from step 1.
    ss::dsp::GrooveRuntime groove;
    groove.reset();
    std::vector<double> beats;
    beats.reserve(64);
    const auto play = [&](double from, double to, bool playing) {
        for (int n = 0; n < static_cast<int>((to - from) * 24000.0); ++n) {
            const double beat = from + n / 24000.0;
            groove.tickSample(48000.0, 120.0, beat, playing, true, pattern, 2, 0.0, 0.0, {16, 16, 16, 16}, true,
                              [&](const ss::dsp::GrooveTrigger& hit) {
                                  if (hit.lane == 0)
                                      beats.push_back(beat);
                              });
        }
    };
    play(8.0, 9.0, true);
    CHECK(beats == std::vector{8.0});
    beats.clear();
    play(-4.0, -2.0, true);
    CHECK(beats.empty());
    CHECK(groove.activeDisplayStep[0] == -1);
    play(0.0, 1.0, false);
    CHECK(beats == std::vector{0.0});
}

TEST_CASE("A host's loop one step long plays that step on every pass", "[engine][groove]") {
    const int timing = GENERATE(0, -20, 20);
    Song song;
    for (int rate : {0, 1, 2, 3, 4, 5})
        for (double from : {0.0, 7.0}) // the loop's step
            for (bool reports : {true, false}) {
                CAPTURE(timing, rate, from, reports);
                const double step = ss::kGrooveRateQuarters[static_cast<std::size_t>(rate)];
                song.rate = rate;
                song.from = song.loopStart = from * step;
                song.loopEnd = (from + 1.0) * step;
                song.reportsLoop = reports;
                const double pass = step * 0.5; // seconds
                const auto hits = playSong(hatsAt(timing), song, 16.0 * pass - 0.025);
                REQUIRE(hits.size() == 16);
                for (std::size_t i = 1; i < 16; ++i) {
                    CAPTURE(i);
                    const double due = static_cast<double>(i) * pass + timing * 0.001;
                    CHECK(hits[i].sample / 48000.0 == Catch::Approx(due).margin(0.0001));
                }
            }
}

TEST_CASE("A groove played early keeps every step of a host's loop, once a pass", "[engine][groove]") {
    // One bar of a two-bar lane, so the step after the loop's end is not the one at its start.
    auto pattern = hatsAt(-30);
    for (std::size_t s = 0; s < 32; ++s)
        pattern.lanes[0][s].vel = static_cast<std::uint8_t>(60 + s);
    const auto step = [](const Hit& h) { return static_cast<int>(std::lround(h.trigger.vel * 127.0f)) - 60; };
    Song song;
    song.lens = {32, 32, 32, 32};
    song.loopEnd = 4.0;

    SECTION("which it says it plays") {
        const auto hits = playSong(pattern, song, 8.0 - 0.05);
        REQUIRE(hits.size() == 64);
        for (int i = 0; i < 64; ++i) {
            const auto& hit = hits[static_cast<std::size_t>(i)];
            CAPTURE(i);
            CHECK(step(hit) == i % 16);
            CHECK(std::abs(hit.sample - (i == 0 ? 0 : i * 6000 - 1440)) <= 1);
        }
    }
    SECTION("or doesn't: the step after the loop's end is then the one heard") {
        song.reportsLoop = false;
        const auto hits = playSong(pattern, song, 8.0 - 0.05);
        REQUIRE(hits.size() == 64);
        for (std::size_t i = 1; i < 64; ++i) {
            CAPTURE(i);
            CHECK(std::abs(hits[i].sample - (static_cast<int>(i) * 6000 - 1440)) <= 1);
        }
    }
    SECTION("faster than the steps' own lead") {
        song.rate = 5;
        song.bpm = 400.0;
        song.loopEnd = 2.0;
        const double each = 0.125 * 60.0 / 400.0 * 48000.0;
        const auto hits = playSong(pattern, song, 1.2 - 0.04);
        REQUIRE(hits.size() == 64);
        for (int i = 3; i < 64; ++i) {
            CAPTURE(i);
            CHECK(step(hits[static_cast<std::size_t>(i)]) == i % 16);
            CHECK(std::abs(hits[static_cast<std::size_t>(i)].sample - (i * each - 1440.0)) <= 1.0);
        }
    }
    SECTION("where every lane has its own length") {
        pattern.lanes[1] = pattern.lanes[2] = pattern.lanes[0];
        song.lens = {12, 7, 5, 16};
        for (double loopEnd : {2.0, 3.0, 4.0}) {
            CAPTURE(loopEnd);
            song.loopEnd = loopEnd;
            const int perPass = static_cast<int>(loopEnd * 4.0);
            std::array<int, 3> at{};
            for (const auto& hit : playSong(pattern, song, 3 * loopEnd * 0.5 - 0.05)) {
                const auto lane = static_cast<std::size_t>(hit.trigger.lane);
                CHECK(step(hit) == at[lane]++ % perPass % song.lens[lane]);
            }
            for (int count : at)
                CHECK(count == 3 * perPass);
        }
    }
}

TEST_CASE("The busiest groove loses no hit", "[engine][groove]") {
    const int timing = GENERATE(-35, 0, 35);
    CAPTURE(timing);
    ss::GroovePattern pattern{};
    for (auto& lane : pattern.lanes)
        lane = hatsAt(timing).lanes[0];
    for (auto& lane : pattern.lanes)
        for (auto& step : lane)
            step.ratchet = 4;
    Song song;
    song.rate = 5; // 1/32
    song.bpm = 300.0;
    song.human = 1.0;
    constexpr int kStep = 1200, kHeard = 40 * kStep; // samples
    const auto hits = playSong(pattern, song, kHeard / 48000.0);
    for (int lane = 0; lane < ss::kGrooveLanes; ++lane) {
        const auto& steps = pattern.lanes[static_cast<std::size_t>(lane)];
        long due = 0;
        for (int step = 0; step < 48; ++step) {
            const auto play = ss::grooveStepPlay(steps[static_cast<std::size_t>(step % 16)], lane, step, 1.0);
            const long first = std::max(0L, step * kStep + std::lround(play.offsetMs * 48.0));
            for (int hit = 0; hit < play.hits; ++hit)
                due += first + hit * kStep / 4 < kHeard ? 1 : 0;
        }
        CAPTURE(lane);
        CHECK(std::count_if(hits.begin(), hits.end(), [&](const Hit& hit) { return hit.trigger.lane == lane; }) == due);
    }
}

TEST_CASE("Metal Matrix Bandpass matches ss::law::svfBandpassResponse within 0.05 dB", "[engine][truth][bp]") {
    constexpr double kSr = 48000.0;
    constexpr std::array<double, 5> kFreqs{900.0, 2600.0, 5400.0, 7200.0, 11500.0};
    for (double q : {0.8, 2.2, 5.5}) {
        const double fc = 5400.0;
        for (double f : kFreqs) {
            const auto h = ss::law::svfBandpassResponse(fc, q, f, kSr);
            const double expectedDb = 20.0 * std::log10(std::max(std::abs(h), 1.0e-9));
            if (expectedDb < -50.0)
                continue;
            const double measuredDb = probeGainDb(
                [&](const double* in, double* out, int n) { ss::Engine::measureMetalBpBlock(fc, q, kSr, in, out, n); },
                f, kSr);
            INFO("q=" << q << " f=" << f << " expected=" << expectedDb << " measured=" << measuredDb);
            REQUIRE(std::abs(measuredDb - expectedDb) <= 0.05);
        }
    }
}

namespace {

// A plate struck once at full velocity whose envelopes then stand still.
ss::dsp::CymbalPlate heldPlate(const ss::law::PlateHit& hit, double fs, double panSpread) {
    ss::dsp::CymbalPlate plate;
    plate.reset(0x1357u);
    plate.strike(hit.alloy, hit.strike, 1.0, hit.hardness, hit.open, hit.brush);
    plate.prepareBlock(fs, hit.alloy, hit.pitchHz, hit.stretch, 5000.0, hit.open, hit.shimmer, 1.0, panSpread);
    plate.bandAtk.fill(1.0);
    plate.beatPh.fill(0.0);
    plate.bc.beatInc.fill(0.0);
    plate.bc.bandDecMul.fill(1.0);
    plate.bc.pingImpDecMul = 1.0;
    plate.bc.pingRingDecMul = 1.0;
    plate.sloshEnv = 0.0;
    plate.strikeEnergy = 0.0;
    return plate;
}

double levelAt(const std::vector<double>& x, double hz, double fs) {
    std::complex<double> sum{};
    for (std::size_t n = 0; n < x.size(); ++n)
        sum += x[n] * std::polar(1.0, -2.0 * std::numbers::pi_v<double> * hz * static_cast<double>(n) / fs);
    return std::abs(sum);
}

double inDb(double gain) { return 20.0 * std::log10(std::max(gain, 1.0e-12)); }

constexpr double kStickToBands = 0.22; // of what strikes the plate, beside its FM pairs
constexpr double kStickToStickBands = 1.35;

} // namespace

TEST_CASE("The plate rings where its picture draws it and as loud, within 0.05 dB", "[engine][truth][plate]") {
    using ss::PlateAlloy;
    using ss::law::PlateHit;
    const double fs = GENERATE(44100.0, 48000.0, 96000.0);
    const auto hit = GENERATE(PlateHit{PlateAlloy::b20Bronze, 340.0, 0.10, 0.42, 0.58, 0.60, 0.18, false},
                              PlateHit{PlateAlloy::b20Bronze, 420.0, 0.32, 0.45, 0.45, 0.80, 0.90, false},
                              PlateHit{PlateAlloy::b8Sheet, 520.0, -0.35, 0.90, 0.92, 0.30, 1.00, false},
                              PlateHit{PlateAlloy::titaniumDry, 1600.0, 0.65, 0.00, 0.50, 1.00, 0.70, false},
                              PlateHit{PlateAlloy::chinaTrash, 140.0, 0.00, 0.70, 0.10, 0.50, 0.60, false},
                              PlateHit{PlateAlloy::bellDome, 560.0, 0.10, 0.20, 0.05, 0.70, 0.80, false},
                              PlateHit{PlateAlloy::b20Bronze, 340.0, 0.10, 0.42, 0.58, 0.60, 0.80, true});
    constexpr double kPan = 0.34;
    CAPTURE(fs, static_cast<int>(hit.alloy), hit.pitchHz, hit.strike, hit.open, hit.brush);

    auto still = heldPlate(hit, fs, kPan);
    auto drive = ss::law::plateDriveAtHit(hit);
    for (int b = 0; b < ss::law::kPlateBands; ++b) {
        CAPTURE(b);
        const auto ub = static_cast<std::size_t>(b);
        CHECK(still.bandEnv[ub] == Catch::Approx(drive.band[ub]));
        CHECK(still.bandLevel(b) == Catch::Approx(drive.band[ub] * ss::law::plateBand(hit, b, fs).gain));
    }
    if (!hit.brush)
        CHECK(0.85 * 1.45 * still.pingImpEnv * still.pingRingEnv == Catch::Approx(drive.stick));

    // The plate plays its FM pairs either way, so what a tap adds is what it makes of any sound.
    for (auto& band : drive.band)
        band *= kStickToBands;
    drive.stick = hit.brush ? 0.0 : drive.stick * kStickToBands + kStickToStickBands * ss::law::plateStickRing(hit);
    auto tapped = still;
    const auto frames = static_cast<std::size_t>(0.12 * fs);
    std::vector<double> left(frames), right(frames);
    for (std::size_t n = 0; n < frames; ++n) {
        const auto a = tapped.tick(0.0, 1.0, n == 0 ? 1.0 : 0.0, kPan);
        const auto b = still.tick(0.0, 1.0, 0.0, kPan);
        left[n] = a.l - b.l;
        right[n] = a.r - b.r;
    }
    const auto check = [&](double hz) {
        for (int side = 0; side < 2; ++side) {
            const double drawn = inDb(std::abs(ss::law::plateResponse(hit, drive, side, kPan, hz, fs)));
            const double played = inDb(levelAt(side == 0 ? left : right, hz, fs));
            CAPTURE(hz, side, drawn, played);
            CHECK(std::abs(drawn - played) <= 0.05);
        }
    };
    for (int i = 0; i <= 48; ++i)
        check(100.0 * std::pow(195.0, i / 48.0));
    for (int b = 0; b < ss::law::kPlateBands; ++b)
        if (const auto band = ss::law::plateBand(hit, b, fs); band.hz > 0.0)
            check(band.hz);
    for (int b = 0; b < ss::law::kPlateStickBands; ++b)
        if (const auto band = ss::law::plateStickBand(hit, b, fs); band.hz > 0.0)
            check(band.hz);
}

TEST_CASE("Each band, FM pair and rivet of the plate peaks where the picture marks it", "[engine][truth][plate]") {
    using ss::PlateAlloy;
    constexpr double kFs = 48000.0;
    const auto alloy = GENERATE(PlateAlloy::b20Bronze, PlateAlloy::b8Sheet, PlateAlloy::titaniumDry,
                                PlateAlloy::chinaTrash, PlateAlloy::bellDome);
    const ss::law::PlateHit hit{alloy, 420.0, 0.20, 0.0, 0.50, 0.60, 0.90, false};
    CAPTURE(static_cast<int>(alloy));
    const auto frames = static_cast<std::size_t>(kFs);
    std::vector<double> out(frames);
    const auto peaksAt = [&](double hz, double beside, double byDb) {
        CAPTURE(hz);
        const double peak = inDb(levelAt(out, hz, kFs));
        CHECK(peak > inDb(levelAt(out, hz * (1.0 + beside), kFs)) + byDb);
        CHECK(peak > inDb(levelAt(out, hz / (1.0 + beside), kFs)) + byDb);
    };

    SECTION("bands") {
        for (int part = 0; part < ss::law::kPlateBands + ss::law::kPlateStickBands; ++part) {
            const int stick = part - ss::law::kPlateBands;
            const auto band = stick < 0 ? ss::law::plateBand(hit, part, kFs) : ss::law::plateStickBand(hit, stick, kFs);
            if (band.hz <= 0.0)
                continue;
            auto still = heldPlate(hit, kFs, 0.34);
            for (int b = 0; b < ss::law::kPlateBands; ++b)
                still.bc.bandWeight[static_cast<std::size_t>(b)] *= b == part ? 1.0 : 0.0;
            for (int p = 0; p < ss::law::kPlateStickBands; ++p)
                still.bc.pGain[static_cast<std::size_t>(p)] *= p == stick ? 1.0 : 0.0;
            auto tapped = still;
            for (std::size_t n = 0; n < frames; ++n)
                out[n] = tapped.tick(0.0, 1.0, n == 0 ? 1.0 : 0.0, 0.34).l - still.tick(0.0, 1.0, 0.0, 0.34).l;
            peaksAt(band.hz, 0.06, 0.0);
        }
    }
    SECTION("FM pairs") {
        auto held = heldPlate(hit, kFs, 0.34);
        held.betaEnv = 0.0;
        for (std::size_t n = 0; n < frames; ++n)
            out[n] = held.tick(0.0, 1.0, 0.0, 0.34).l *
                     (0.5 - 0.5 * std::cos(ss::law::kTwoPi * static_cast<double>(n) / kFs));
        for (int i = 0; i < ss::law::kPlateFmPairs; ++i)
            peaksAt(ss::law::plateFmPair(hit, i, kFs).carrierHz, 0.01, 12.0);
    }
    SECTION("rivets") {
        for (int m = 0; m < ss::law::kPlateRivets; ++m) {
            ss::dsp::CymbalPlate plate;
            plate.reset(0x1357u);
            plate.prepareBlock(kFs, alloy, 420.0, 0.0, 620.0, 0.9, 0.0, 1.0, 0.34);
            plate.rivetEnv = 1.0;
            plate.rivRe[static_cast<std::size_t>(m)] = 1.0;
            for (auto& x : out)
                x = plate.tick(0.01, 1.0, 0.0, 0.34).l;
            peaksAt(ss::law::plateRivetHz(m, kFs), 0.01, 3.0);
        }
    }
}

TEST_CASE("The plate's picture follows the hit that rings, its note and its tuning", "[engine][truth][plate]") {
    ss::Params p{};
    p[ss::ParamId::midiMap] = 1.0f; // Chromatic
    p[ss::ParamId::pitchTune] = 3.0f;
    p[ss::ParamId::plateStrike] = 0.30f;
    p[ss::ParamId::plateShimmer] = 0.0f;
    ss::Engine engine;
    engine.prepare(48000.0, 256);
    engine.syncParams(p);
    std::array<float, 256> l{}, r{};
    ss::Expression expr{};
    const auto play = [&] { engine.process(p, ss::Transport{}, expr, l.data(), r.data(), 256); };
    play();
    CHECK_FALSE(engine.telemetry().plateRings);
    engine.noteOn(67, 1.0f, 1);
    play();
    const auto low = engine.telemetry().plate;
    REQUIRE(engine.telemetry().plateRings);
    CHECK(low.strike == Catch::Approx(0.30));
    engine.noteOn(79, 1.0f, 1);
    expr.pitchBend = 1.0f;
    play();
    const auto& now = engine.telemetry();
    const double bend =
        static_cast<double>(ss::kBendSemitones[static_cast<std::size_t>(p.choice(ss::ParamId::bendRange))]);
    CHECK(now.plate.pitchHz == Catch::Approx(2.0 * low.pitchHz * std::exp2(bend / 12.0)));
    double loudest = 0.0;
    for (int b = 0; b < ss::law::kPlateBands; ++b)
        loudest = std::max(loudest, static_cast<double>(now.plateBands[static_cast<std::size_t>(b)]));
    CHECK(loudest > 0.2);
}

TEST_CASE("The metal's picture follows the newest hit: its velocity, clutch, note and tuning",
          "[engine][truth][matrix]") {
    ss::Params p{};
    p[ss::ParamId::midiMap] = 1.0f; // Chromatic
    p[ss::ParamId::pitchTune] = 3.0f;
    p[ss::ParamId::metalFreq] = 400.0f;
    p[ss::ParamId::metalBpFreq] = 6000.0f;
    p[ss::ParamId::velToBright] = 1.0f;
    p[ss::ParamId::velToOpen] = 0.0f;
    ss::Engine engine;
    engine.prepare(48000.0, 256);
    engine.syncParams(p);
    std::array<float, 256> l{}, r{};
    ss::Expression expr{};
    const auto play = [&] { engine.process(p, ss::Transport{}, expr, l.data(), r.data(), 256); };
    play();
    CHECK(engine.telemetry().effectiveBpHz == Catch::Approx(6000.0));
    CHECK(engine.telemetry().metalHz == Catch::Approx(400.0 * std::exp2(3.0 / 12.0)));

    engine.noteOn(67, 1.0f, 1);
    play();
    const double hard = engine.telemetry().effectiveBpHz, low = engine.telemetry().metalHz;
    engine.noteOn(79, 0.2f, 1);
    expr.pitchBend = 1.0f;
    play();
    const double soft = engine.telemetry().effectiveBpHz, high = engine.telemetry().metalHz;
    const double bend =
        static_cast<double>(ss::kBendSemitones[static_cast<std::size_t>(p.choice(ss::ParamId::bendRange))]);
    CHECK(high == Catch::Approx(2.0 * low * std::exp2(bend / 12.0)));
    // Full velocity opens the band by 32.5%, velocity 0.2 closes it by 19.5%, both through the same clutch.
    CHECK(soft / hard == Catch::Approx(0.805 / 1.325).epsilon(1.0e-3));
    CHECK(hard < 6000.0 * 1.325 * (0.78 + 0.32) + 1.0);
    CHECK(hard > 6000.0 * 1.325 * 0.78 - 1.0);
}

TEST_CASE("Master HPF + 2.2 kHz Tilt matches ss::law::masterToneResponse within 0.05 dB", "[engine][truth][tone]") {
    constexpr double kSr = 48000.0;
    constexpr std::array<double, 5> kFreqs{220.0, 600.0, 1800.0, 5200.0, 12000.0};
    for (double tilt : {-0.7, 0.0, 0.75}) {
        const double hpHz = 600.0;
        const double hpRes = 0.45;
        for (double f : kFreqs) {
            const auto h = ss::law::masterToneResponse(hpHz, hpRes, tilt, f, kSr);
            const double expectedDb = 20.0 * std::log10(std::max(std::abs(h), 1.0e-9));
            if (expectedDb < -50.0)
                continue;
            const double measuredDb =
                probeGainDb([&](const double* in, double* out,
                                int n) { ss::Engine::measureMasterToneBlock(hpHz, hpRes, tilt, kSr, in, out, n); },
                            f, kSr);
            INFO("tilt=" << tilt << " f=" << f << " expected=" << expectedDb << " measured=" << measuredDb);
            REQUIRE(std::abs(measuredDb - expectedDb) <= 0.05);
        }
    }
}

TEST_CASE("Physical Hi-Hat Choke damps ringing Open Hat rapidly when Closed Hat or Pedal Chick fires",
          "[engine][choke]") {
    constexpr double kSr = 48000.0;
    ss::Engine eng;
    eng.prepare(kSr, 256);
    ss::Params p;
    p[ss::ParamId::openDecay] = 2400.0f;
    p[ss::ParamId::plateDecay] = 2400.0f;
    p[ss::ParamId::chokeMs] = 8.0f;
    p[ss::ParamId::closedDecay] = 20.0f;
    p[ss::ParamId::roomMix] = 0.0f;
    eng.syncParams(p);

    ss::Transport tr{.bpm = 130.0, .ppq = 0.0, .playing = false};
    ss::Expression expr{};
    std::array<float, 256> l{}, r{};

    // Measure unchoked Open Hat tail at 250 ms
    eng.noteOn(46, 0.95f, 1); // Open Hat
    for (int b = 0; b < 46; ++b)
        eng.process(p, tr, expr, l.data(), r.data(), 256);
    const float openRingPeak = std::max(eng.telemetry().peakL, eng.telemetry().peakR);
    REQUIRE(openRingPeak > 0.04f);

    // Now strike Open Hat, let it ring 40 ms, then choke with Pedal Chick (44), wait 210 ms!
    eng.reset();
    eng.syncParams(p);
    eng.noteOn(46, 0.95f, 1);
    for (int b = 0; b < 8; ++b)
        eng.process(p, tr, expr, l.data(), r.data(), 256);
    eng.noteOn(44, 0.80f, 1); // Pedal Chick chokes Open Hat!
    for (int b = 0; b < 38; ++b)
        eng.process(p, tr, expr, l.data(), r.data(), 256);
    const float chokedPeak = std::max(eng.telemetry().peakL, eng.telemetry().peakR);
    REQUIRE(chokedPeak < openRingPeak * 0.22f);
}

TEST_CASE("One finger's hit chokes another finger's open hat, and never one on channel 1", "[engine][choke][mpe]") {
    // The open hat's level a quarter of a second after `closing` strikes on its channel, 0 for no closing hit.
    const auto tail = [](int openChannel, int closingNote, int closingChannel) {
        ss::Engine eng;
        eng.prepare(48000.0, 256);
        ss::Params p;
        p[ss::ParamId::openDecay] = 2400.0f;
        p[ss::ParamId::plateDecay] = 2400.0f;
        p[ss::ParamId::chokeMs] = 8.0f;
        p[ss::ParamId::closedDecay] = 20.0f;
        p[ss::ParamId::roomMix] = 0.0f;
        eng.syncParams(p);
        std::array<float, 256> l{}, r{};
        const auto run = [&](int blocks) {
            float peak = 0.0f;
            for (int b = 0; b < blocks; ++b) {
                eng.process(p, {.bpm = 130.0, .ppq = 0.0, .playing = false}, {}, l.data(), r.data(), 256);
                peak = 0.0f;
                for (float x : l)
                    peak = std::max(peak, std::fabs(x));
            }
            return peak;
        };
        eng.noteOn(46, 0.95f, openChannel);
        run(8);
        if (closingChannel)
            eng.noteOn(closingNote, 0.8f, closingChannel);
        return run(40);
    };
    for (int note : {42, 44}) {
        CAPTURE(note);
        CHECK(tail(2, note, 3) < tail(2, note, 0) * 0.22f);
        CHECK(tail(1, note, 1) < tail(1, note, 0) * 0.22f);
        CHECK(tail(1, note, 2) > tail(1, note, 0) * 0.7f);
        CHECK(tail(2, note, 1) > tail(2, note, 0) * 0.7f);
    }
}

TEST_CASE("4-lane polymetric Micro-Groove, PhISEM stereo shaker, extreme fuzz & 0% CPU room sleep",
          "[engine][groove][stability]") {
    constexpr double kSr = 48000.0;
    ss::Engine eng;
    eng.prepare(kSr, 256);

    ss::Params p;
    p[ss::ParamId::grooveMode] = static_cast<float>(ss::GrooveMode::latchLoop);
    p[ss::ParamId::grooveHatLen] = 16.0f;
    p[ss::ParamId::grooveShkLen] = 11.0f; // Polymetric 16 x 11!
    p[ss::ParamId::grooveCymLen] = 16.0f;
    p[ss::ParamId::grooveMetLen] = 7.0f;
    p[ss::ParamId::roomMix] = 0.45f;
    p[ss::ParamId::roomSize] = 0.50f;
    p[ss::ParamId::shakerLevel] = 0.72f;
    p[ss::ParamId::plateRivets] = 0.60f;
    eng.setGroove(ss::makeUkgGroovePattern());
    eng.syncParams(p);

    ss::Transport tr{.bpm = 136.0, .ppq = 0.0, .playing = true};
    ss::Expression expr{};
    std::array<float, 256> l{}, r{};

    bool sawPolymetric = false;
    double stereoDiffSq = 0.0;
    float maxPeak = 0.0f;
    for (int b = 0; b < 320; ++b) {
        tr.ppq = (static_cast<double>(b * 256) / kSr) * (136.0 / 60.0);
        eng.process(p, tr, expr, l.data(), r.data(), 256);
        const auto& t = eng.telemetry();
        if (t.stepPos[0] >= 0 && t.stepPos[1] >= 0 && t.stepPos[0] != t.stepPos[1])
            sawPolymetric = true;
        maxPeak = std::max(maxPeak, std::max(t.peakL, t.peakR));
        for (int i = 0; i < 256; ++i) {
            const float fl = l[static_cast<std::size_t>(i)];
            const float fr = r[static_cast<std::size_t>(i)];
            REQUIRE(std::isfinite(fl));
            REQUIRE(std::isfinite(fr));
            REQUIRE(std::abs(fl) <= 1.25f);
            REQUIRE(std::abs(fr) <= 1.25f);
            stereoDiffSq += static_cast<double>(fl - fr) * static_cast<double>(fl - fr);
        }
    }
    REQUIRE(sawPolymetric);
    REQUIRE(maxPeak > 0.05f);
    REQUIRE(stereoDiffSq > 1.0e-2);

    // Turn Groove Off & drain overhead room tail -> must sleep cleanly to silence!
    p[ss::ParamId::grooveMode] = 0.0f;
    p[ss::ParamId::openDecay] = 120.0f;
    p[ss::ParamId::plateDecay] = 120.0f;
    p[ss::ParamId::roomSize] = 0.25f;
    eng.allNotesOff();
    for (int b = 0; b < 500; ++b)
        eng.process(p, tr, expr, l.data(), r.data(), 256);
    float tailPeak = 0.0f;
    for (int i = 0; i < 256; ++i)
        tailPeak = std::max(
            tailPeak, std::max(std::abs(l[static_cast<std::size_t>(i)]), std::abs(r[static_cast<std::size_t>(i)])));
    REQUIRE(tailPeak < 1.0e-5f);
}

TEST_CASE("Hatflux reported tail covers routed decay and reports infinity in Latch mode", "[engine]") {
    ss::Engine eng;
    ss::Params p;
    p[ss::ParamId::grooveMode] = static_cast<float>(ss::GrooveMode::off);
    p[ss::ParamId::openDecay] = 200.0f;
    p[ss::ParamId::plateDecay] = 200.0f;
    p[ss::ParamId::shakerDecay] = 80.0f;
    p[ss::ParamId::roomMix] = 0.0f;
    p[ss::ParamId::roomSize] = 0.2f;

    const double baseTail = eng.tailSeconds(p, {});
    REQUIRE(std::isfinite(baseTail));

    const auto dDecay = ss::Matrix::destFor(ss::ParamId::plateDecay);
    const auto dRoom = ss::Matrix::destFor(ss::ParamId::roomMix);
    REQUIRE(dDecay.has_value());
    REQUIRE(dRoom.has_value());
    ss::ModRoutes routes{};
    routes[0] = ss::ModRoute{
        .source = ss::ModSource::macro1,
        .dest = *dDecay,
        .amount = 0.85f,
    };
    routes[1] = ss::ModRoute{
        .source = ss::ModSource::macro2,
        .dest = *dRoom,
        .amount = 0.60f,
    };
    const double routedTail = eng.tailSeconds(p, routes);
    REQUIRE(std::isfinite(routedTail));
    REQUIRE(routedTail > baseTail + 1.0);

    p[ss::ParamId::grooveMode] = static_cast<float>(ss::GrooveMode::latchLoop);
    REQUIRE(std::isinf(eng.tailSeconds(p, routes)));
}

TEMPLATE_TEST_CASE_SIG("Every factory hit is silent after its reported tail", "[engine][tail]",
                       ((std::size_t kSlice), kSlice), 0, 1, 2, 3) {
    std::vector<std::filesystem::path> presets;
    for (const auto& entry : std::filesystem::directory_iterator(SS_PRESET_DIR))
        if (entry.path().extension() == ".json")
            presets.push_back(entry.path());
    std::sort(presets.begin(), presets.end());
    REQUIRE(presets.size() > 100);

    constexpr double kSr = 48000.0;
    constexpr int kBlock = 256;
    for (const auto at : hba::core::test::sweepSlice(presets.size(), kSlice, 4, 17)) {
        std::ifstream file(presets[at]);
        const std::string json{std::istreambuf_iterator<char>(file), {}};
        const auto preset = ss::parsePreset(json);
        REQUIRE(preset);
        auto params = preset->params;
        params[ss::ParamId::grooveMode] = static_cast<float>(ss::GrooveMode::off);

        // The closed hat and the cowbell ring half open, where the clutch chatters; the crash rings longest. A closed
        // hat chokes an open one, so they are struck in that order.
        auto engine = std::make_unique<ss::Engine>();
        engine->prepare(kSr, kBlock);
        engine->setOversamplingOverride(1);
        engine->setModRoutes(preset->routes);
        engine->setModCurves(preset->curves);
        engine->syncParams(params);
        for (int note : {42, 56, 70, 49})
            engine->noteOn(note, 0.9f);

        std::array<float, kBlock> l{}, r{};
        const auto peakOver = [&](double seconds) {
            float peak = 0.0f;
            for (int n = 0; n < seconds * kSr; n += kBlock) {
                engine->process(params, {}, {}, l.data(), r.data(), kBlock);
                for (std::size_t i = 0; i < l.size(); ++i)
                    peak = std::max({peak, std::abs(l[i]), std::abs(r[i])});
            }
            return peak;
        };
        const float struck = peakOver(engine->tailSeconds(params, preset->routes));
        const float after = peakOver(0.5);
        INFO(presets[at].filename().string());
        REQUIRE(struck > 0.001f);
        CHECK(after < 1.0e-3f * struck);
    }
}

TEST_CASE("A hit frees its voice whichever of its layers are turned down", "[engine][tail]") {
    for (auto muted : {ss::ParamId::plateLevel, ss::ParamId::shakerLevel, ss::ParamId::metalLevel}) {
        ss::Engine engine;
        engine.prepare(48000.0, 256);
        ss::Params params;
        params[muted] = 0.0f;
        engine.syncParams(params);
        for (int note : {42, 44, 46, 49, 51, 70, 56})
            engine.noteOn(note, 0.9f);
        std::array<float, 256> l{}, r{};
        const double tail = engine.tailSeconds(params);
        for (int n = 0; n < tail * 48000.0; n += 256)
            engine.process(params, {}, {}, l.data(), r.data(), 256);
        CAPTURE(muted);
        CHECK(engine.telemetry().activeVoices == 0);
    }
}

TEST_CASE("A hit's tone does not depend on how many others ring", "[engine][oversampling]") {
    for (int factor : {1, 2, 4}) {
        const auto take = [factor](bool company) {
            ss::Engine engine;
            engine.prepare(48000.0, 256);
            engine.setOversamplingOverride(factor);
            ss::Params params;
            // Nothing after the voices may bend with level, so the second hit can only add itself.
            for (auto id : {ss::ParamId::roomMix, ss::ParamId::drive, ss::ParamId::crunch, ss::ParamId::transPunch,
                            ss::ParamId::limit, ss::ParamId::shakerLevel})
                params[id] = 0.0f;
            engine.syncParams(params);
            engine.noteOn(49, 0.9f);
            if (company)
                engine.noteOn(51, 0.01f);
            std::vector<float> audio;
            std::array<float, 256> l{}, r{};
            for (int b = 0; b < 60; ++b) {
                engine.process(params, {}, {}, l.data(), r.data(), 256);
                audio.insert(audio.end(), l.begin(), l.end());
            }
            return audio;
        };
        const auto alone = take(false), beside = take(true);
        double power = 0.0, moved = 0.0;
        for (std::size_t i = 0; i < alone.size(); ++i) {
            power += alone[i] * alone[i];
            moved += (beside[i] - alone[i]) * (beside[i] - alone[i]);
        }
        const double movedDb = 10.0 * std::log10(moved / power + 1.0e-20);
        CAPTURE(factor, movedDb);
        CHECK(movedDb < -26.0); // the soft hit itself
    }
}

TEST_CASE("The Overhead Room decays the same at every sample rate and never stops short", "[engine][room]") {
    // The level of a noise burst's room over each 100 ms after it.
    const auto decay = [](double sr) {
        auto room = std::make_unique<ss::dsp::OverheadRoom>();
        room->prepare(sr);
        room->reset();
        std::vector<double> levels(12, 0.0);
        std::uint32_t seed = 7;
        double held = 0.0;
        for (int n = 0; n < 1.2 * sr; ++n) {
            const double t = n / sr;
            // The same 48 kHz noise at every rate, held between its samples.
            if (static_cast<int>(t * 48000.0) != static_cast<int>((n - 1) / sr * 48000.0) || n == 0) {
                seed = seed * 1664525u + 1013904223u;
                held = t < 0.01 ? static_cast<double>(seed >> 8) / 8388608.0 - 1.0 : 0.0;
            }
            double l = held, r = held;
            room->process(l, r, 1.0, 1.0, sr);
            levels[static_cast<std::size_t>(t * 10.0)] += (l * l + r * r) / sr;
        }
        for (auto& level : levels)
            level = 10.0 * std::log10(level + 1.0e-30);
        return levels;
    };
    const auto reference = decay(48000.0);
    REQUIRE(reference.back() < reference.front() - 40.0);
    for (double sr : {96000.0, 192000.0}) {
        const auto levels = decay(sr);
        for (std::size_t i = 0; i < levels.size(); ++i) {
            CAPTURE(sr, i, levels[i], reference[i]);
            CHECK(std::abs(levels[i] - reference[i]) < 3.0);
        }
    }
}

TEST_CASE("Every noise layer is as loud at each sample rate", "[engine][truth][noise]") {
    using ss::ParamId;
    struct Layer {
        const char* name;
        int note;
        std::vector<std::pair<ParamId, float>> set;
    };
    std::vector<Layer> layers{
        {"air", 42, {{ParamId::airLevel, 1.0f}}},
        {"dark air", 42, {{ParamId::airLevel, 1.0f}, {ParamId::airColor, -1.0f}}},
        {"pedal chick", 44, {}},
        {"brush", 42, {{ParamId::stickLevel, 1.0f}, {ParamId::stickType, 2.0f}}},
        {"plate", 51, {{ParamId::plateLevel, 1.0f}}},
    };
    for (const auto* name : {"shaker 1", "shaker 2", "shaker 3", "shaker 4", "shaker 5", "shaker 6"})
        layers.push_back(
            {name, 70, {{ParamId::shakerLevel, 1.0f}, {ParamId::shakerModel, static_cast<float>(layers.size() - 5)}}});
    // The layer alone from 1 to 8 kHz, over ten hits a tenth of a second apart.
    const auto level = [](const Layer& layer, double sr) {
        ss::Params p;
        for (const auto silent : {ParamId::metalLevel, ParamId::plateLevel, ParamId::shakerLevel, ParamId::stickLevel,
                                  ParamId::airLevel, ParamId::drive, ParamId::crunch, ParamId::transPunch,
                                  ParamId::roomMix, ParamId::limit, ParamId::grooveMode})
            p[silent] = 0.0f;
        for (const auto& [id, value] : layer.set)
            p[id] = value;
        ss::Engine engine;
        engine.prepare(sr, 240);
        engine.syncParams(p);
        const auto low = hba::dsp::SvfCoefs::make(1000.0, 0.7071, sr),
                   high = hba::dsp::SvfCoefs::make(8000.0, 0.7071, sr);
        std::array<hba::dsp::SvfState, 4> band{};
        const int hit = static_cast<int>(0.1 * sr);
        double energy = 0.0;
        for (int at = 0; at < 10 * hit; at += 240) {
            if (at % hit < 240)
                engine.noteOn(layer.note, 0.9f);
            std::array<float, 240> l{}, r{};
            engine.process(p, {}, {}, l.data(), r.data(), 240);
            for (std::size_t i = 0; i < l.size(); ++i) {
                const double y = band[1].highpass(low, band[0].highpass(low, 0.5 * (l[i] + r[i])));
                const double x = band[3].lowpass(high, band[2].lowpass(high, y));
                energy += x * x / sr;
            }
        }
        return 10.0 * std::log10(energy + 1.0e-20);
    };
    for (const auto& layer : layers) {
        const double reference = level(layer, 48000.0);
        REQUIRE(reference > -90.0);
        for (const double sr : {44100.0, 96000.0, 192000.0}) {
            const double here = level(layer, sr);
            INFO(layer.name << ": " << reference << " dB at 48 kHz, " << here << " at " << sr);
            CHECK(std::abs(here - reference) < 2.0);
        }
    }
}

TEST_CASE("Hatflux 4-lane top-loop at 2x oversampling renders well faster than real time", "[engine][benchmark]") {
    ss::Engine eng;
    eng.prepare(48000.0, 256);
    ss::Params p;
    p[ss::ParamId::quality] = 1.0f; // 2x OS
    p[ss::ParamId::grooveMode] = static_cast<float>(ss::GrooveMode::latchLoop);
    p[ss::ParamId::plateShimmer] = 0.65f;
    p[ss::ParamId::plateRivets] = 0.45f;
    p[ss::ParamId::shakerLevel] = 0.65f;
    p[ss::ParamId::roomMix] = 0.35f;
    eng.setGroove(ss::makeDnbGroovePattern());
    eng.syncParams(p);

    ss::Transport tr{.bpm = 172.0, .ppq = 0.0, .playing = true};
    ss::Expression expr{};
    std::array<float, 256> l{}, r{};

    constexpr int kBlocks = 188; // ~1.0 s of dense 172 BPM DnB top-loop audio
    const auto t0 = std::chrono::steady_clock::now();
    for (int b = 0; b < kBlocks; ++b) {
        tr.ppq = (static_cast<double>(b * 256) / 48000.0) * (172.0 / 60.0);
        eng.process(p, tr, expr, l.data(), r.data(), 256);
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double elapsed = std::chrono::duration<double>(t1 - t0).count();
    const double audioSec = static_cast<double>(kBlocks * 256) / 48000.0;
    const double xRealtime = audioSec / std::max(1.0e-6, elapsed);
    INFO("4-lane 172 BPM top-loop @ 2x OS: " << xRealtime << "x real time (" << (elapsed * 1000.0) << " ms)");
    REQUIRE(xRealtime > 1.25);
}

TEST_CASE("MPE hit gestures change only their own hat, cymbal, shaker or metal voice", "[engine][mpe]") {
    enum class Gesture { none, pressure, bend, slide };
    for (int note : {46, 51, 70, 56}) {
        CAPTURE(note);
        const auto take = [note](int channel, Gesture gesture) {
            ss::Engine engine;
            engine.prepare(48000, 128);
            ss::Params p;
            p[ss::ParamId::roomMix] = 0.f;
            p[ss::ParamId::shakerDecay] = 310.f;
            p[ss::ParamId::plateDecay] = 1200.f;
            engine.syncParams(p);
            engine.noteOn(note, 0.85f, 2);
            std::array<float, 128> l{}, r{};
            std::vector<float> audio;
            for (int i = 0; i < 45; ++i) {
                if (i == 5) {
                    if (gesture == Gesture::pressure)
                        engine.setChannelPressure(channel, 1.f);
                    if (gesture == Gesture::bend)
                        engine.setChannelPitchBend(channel, 5.f);
                    if (gesture == Gesture::slide)
                        engine.setChannelSlide(channel, -0.85f);
                }
                engine.process(p, {}, {}, l.data(), r.data(), 128);
                if (i >= 15)
                    audio.insert(audio.end(), l.begin(), l.end());
            }
            return audio;
        };
        const auto dry = take(2, Gesture::none);
        for (auto gesture : {Gesture::pressure, Gesture::bend, Gesture::slide}) {
            CAPTURE(gesture);
            CHECK((take(16, gesture) == dry));
            const auto played = take(2, gesture);
            double ref = 0., changed = 0., sum = 0.;
            for (std::size_t i = 0; i < dry.size(); ++i) {
                ref += dry[i] * dry[i];
                changed += (played[i] - dry[i]) * (played[i] - dry[i]);
                sum += played[i] * played[i];
            }
            REQUIRE(ref > 1.e-6);
            CHECK(changed > 0.01 * ref);
            if (gesture == Gesture::pressure)
                CHECK(sum < ref * 0.25);
        }
    }
}

TEST_CASE("Hatflux live hands can play across a Top-Loop or Latch without borrowing its clock", "[engine][mpe]") {
    for (auto mode : {ss::GrooveMode::topLoop, ss::GrooveMode::latchLoop}) {
        CAPTURE(mode);
        const auto render = [mode](int member) {
            ss::Engine eng;
            eng.prepare(48000, 128);
            ss::Params params;
            params[ss::ParamId::grooveMode] = static_cast<float>(mode);
            eng.syncParams(params);
            ss::Transport tr{.bpm = 128., .ppq = 0., .playing = true};
            std::array<float, 128> l{}, r{};
            std::vector<float> audio;
            for (int b = 0; b < 100; ++b) {
                if (b == 4 && member)
                    eng.noteOn(51, 0.87f, 2);
                if (b == 14 && member > 0)
                    eng.setChannelPitchBend(member, 4.f);
                if (b == 25 && member > 0)
                    eng.allNotesOff(member);
                if (b == 36 && member)
                    eng.noteOff(51, 2);
                tr.ppq = b * 128. * 128. / (48000. * 60.);
                eng.process(params, tr, {}, l.data(), r.data(), 128);
                audio.insert(audio.end(), l.begin(), l.end());
            }
            return std::pair{audio, eng.telemetry().stepPos};
        };
        const auto loop = render(0);
        const auto hands = render(-1);
        CHECK((hands.first != loop.first));
        CHECK((hands.second == loop.second));
        CHECK((hands == render(3)));
        const auto caught = render(2);
        CHECK((caught.first != hands.first));
        CHECK((caught.second == loop.second));
    }
}

TEST_CASE("The Top-Loop runs while a key is down, however often the key was struck", "[engine][groove]") {
    // Whether the loop runs after these keys, each let go where it is below 0.
    const auto runsAfter = [](std::initializer_list<int> keys) {
        ss::Engine eng;
        eng.prepare(48000.0, 256);
        ss::Params p;
        p[ss::ParamId::grooveMode] = static_cast<float>(ss::GrooveMode::topLoop);
        for (const int key : keys) {
            if (key > 0)
                eng.noteOn(key, 0.9f);
            else
                eng.noteOff(-key);
        }
        std::array<float, 256> l{}, r{};
        eng.process(p, ss::Transport{}, {}, l.data(), r.data(), 256);
        return eng.telemetry().stepPos[0] >= 0;
    };
    CHECK(runsAfter({42, 42}));
    CHECK_FALSE(runsAfter({42, 42, -42})); // a repeated note-on is one key
    CHECK(runsAfter({42, -46}));           // the note-off of a key that is up lets go of nothing
    CHECK(runsAfter({42, 46, -42}));
    CHECK_FALSE(runsAfter({42, 46, -42, -46}));
}

TEST_CASE("All Notes Off lets go of the keyboard and leaves Touch Play sounding", "[engine][touch]") {
    for (const auto mode : {ss::GrooveMode::off, ss::GrooveMode::topLoop}) {
        CAPTURE(static_cast<int>(mode));
        ss::Params p;
        p[ss::ParamId::grooveMode] = static_cast<float>(mode);
        const auto play = [&p](ss::Engine& eng, int blocks) {
            std::array<float, 256> l{}, r{};
            std::vector<float> audio;
            for (int b = 0; b < blocks; ++b) {
                eng.process(p, ss::Transport{}, {}, l.data(), r.data(), 256);
                audio.insert(audio.end(), l.begin(), l.end());
            }
            return audio;
        };
        const auto peak = [](const std::vector<float>& x) {
            return std::ranges::max(x, {}, [](float v) { return std::abs(v); });
        };
        ss::Engine held, stopped;
        for (auto* eng : {&held, &stopped}) {
            eng->prepare(48000.0, 256);
            eng->setTouchPlayState(true, 0.5f, 0.6f);
            play(*eng, 20);
        }
        stopped.allNotesOff();
        const auto expected = play(held, 200);
        REQUIRE(std::abs(peak(expected)) > 0.05f);
        CHECK((play(stopped, 200) == expected));

        // The keys it let go of are up: nothing plays on once the press ends.
        stopped.noteOn(42, 0.9f);
        stopped.allNotesOff();
        stopped.setTouchPlayState(false, 0.5f, 0.6f);
        play(stopped, 1200);
        CHECK(std::abs(peak(play(stopped, 200))) < 1.0e-4f);
    }
}

TEST_CASE("Every way of letting a key go sends an Envelope Motion lane past its sustain point as a note-off does",
          "[engine][motion]") {
    constexpr int kBlock = 256;
    // The lane's phase every eighth of a second from `letGo` on, after `heldBlocks` blocks of a held key.
    const auto phases = [&](int heldBlocks, const auto& letGo) {
        ss::Engine eng;
        eng.prepare(48000.0, kBlock);
        ss::Params p;
        p[ss::ParamId::mod1On] = 1.0f;
        p[ss::ParamId::mod1Mode] = static_cast<float>(hba::dsp::LaneMode::oneShot);
        p[ss::ParamId::mod1Rate] = 6.0f; // half a bar: a second
        p[ss::ParamId::mod1Sustain] = 0.5f;
        std::array<float, kBlock> l{}, r{};
        ss::Transport tr{};
        tr.bpm = 120.0;
        tr.playing = true;
        const auto run = [&](int blocks) {
            for (int b = 0; b < blocks; ++b) {
                eng.process(p, tr, {}, l.data(), r.data(), kBlock);
                tr.ppq += 2.0 * kBlock / 48000.0;
            }
            return eng.telemetry().modPhases[0];
        };
        if (heldBlocks > 0) {
            eng.noteOn(42, 0.9f, 1);
            run(heldBlocks);
        }
        letGo(eng);
        std::array<float, 5> out{};
        for (auto& phase : out)
            phase = run(24);
        return out;
    };
    const auto allNotesOff = [](ss::Engine& e) { e.allNotesOff(); };
    for (const int heldBlocks : {20, 120}) { // on the way to the sustain point, and waiting at it
        CAPTURE(heldBlocks);
        const auto lifted = phases(heldBlocks, [](ss::Engine& e) { e.noteOff(42, 1); });
        REQUIRE(lifted[0] > 0.6f);
        REQUIRE(lifted.back() > 0.95f);
        CHECK(phases(heldBlocks, allNotesOff) == lifted);
        // A key let go under a Touch Play press is let go when the press ends.
        CHECK(phases(heldBlocks, [](ss::Engine& e) {
                  e.setTouchPlayState(true, 0.5f, 0.1f);
                  e.noteOff(42, 1);
                  e.setTouchPlayState(false, 0.5f, 0.1f);
              }) == lifted);
        // A second note-off for the same key is not a second release.
        CHECK(phases(heldBlocks, [](ss::Engine& e) {
                  e.noteOff(42, 1);
                  e.allNotesOff();
              }) == lifted);
    }
    // With nothing played there is nothing to release.
    CHECK(phases(0, allNotesOff) == phases(0, [](ss::Engine&) {}));
}

TEST_CASE("Holding a law's last answer changes no bit of the sound", "[engine][held-laws]") {
    hba::core::test::checkHoldingChangesNothing(ss::kParams, ss::fromNormalized, 6, {{"grooveMode", 0.0f}},
                                                {42, 46, 54, 54, 49, 44, 51, 61, 66, 66});
}
