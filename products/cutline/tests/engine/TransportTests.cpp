// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The notes Cutline sends as a host plays a song: across a scene change and round a loop, whatever its buffer size.
#include "cl/engine.h"
#include "cl/groove_state.h"
#include "cl/hits.h"
#include "cl/preset.h"
#include "cl/resolve.h"

#include <hba/core/test/sweep.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using namespace cl;

namespace {

constexpr double kSr = 48000.0;
constexpr std::array<int, 5> kBuffers{1, 7, 64, 333, 1024};

struct Event {
    std::int64_t sample = 0;
    int note = 0;
    int velocity = 0; // 0 for a note-off
};

struct Song {
    double bpm = 172.0;
    double start = 0.0; // beats
    int buffer = 64;
    hba::dsp::SongLoop loop{}; // the host goes round it
    bool saysLoop = true;
    bool splitsAtLoop = false; // ends a block where the loop does, where another host lets it run on

    double beatsPerSample() const { return bpm / 60.0 / kSr; }
    std::int64_t sampleOf(double beat) const { return std::llround((beat - start) / beatsPerSample()); }
    double placeAt(std::int64_t sample) const {
        return loop.place(start + static_cast<double>(sample) * beatsPerSample());
    }
};

// Plays `samples` of the song, then stops it. `next` is given the sample a block starts on and how many the host has
// for it, and returns the block's parameters; it may shorten the block. No note may start twice or be left on.
std::vector<Event> play(Engine& engine, const Song& song, std::int64_t samples,
                        const std::function<Params(std::int64_t, int&)>& next) {
    std::vector<Event> events;
    std::array<bool, 128> on{};
    const auto take = [&](const MidiEventBuffer& midi, std::int64_t at) {
        for (int i = 0; i < midi.count; ++i) {
            const auto& ev = midi.events[static_cast<std::size_t>(i)];
            const auto note = static_cast<std::size_t>(ev.noteNumber());
            if (ev.isNoteOn()) {
                INFO("note " << note << " at sample " << at + ev.sampleOffset);
                REQUIRE_FALSE(on[note]);
            }
            if (ev.isNoteOn() || (ev.isNoteOff() && on[note]))
                events.push_back({at + ev.sampleOffset, ev.noteNumber(), ev.isNoteOn() ? ev.data[2] : 0});
            if (ev.isNoteOn() || ev.isNoteOff())
                on[note] = ev.isNoteOn();
        }
    };
    const auto midi = std::make_unique<MidiEventBuffer>();
    Params params;
    for (std::int64_t at = 0; at < samples;) {
        int count = static_cast<int>(std::min<std::int64_t>(song.buffer, samples - at));
        params = next(at, count);
        const double ppq = song.placeAt(at);
        if (song.splitsAtLoop && song.loop.from(ppq).on())
            count = std::clamp(static_cast<int>(std::ceil((song.loop.end - ppq) / song.beatsPerSample() - 1.0e-6)), 1,
                               count);
        Transport transport{song.bpm, ppq, true, count / kSr};
        if (song.saysLoop)
            transport.loop = song.loop;
        engine.process(params, transport, *midi, nullptr, nullptr, count);
        take(*midi, at);
        at += count;
    }
    engine.process(params, {song.bpm, song.placeAt(samples), false}, *midi, nullptr, nullptr, 64);
    take(*midi, samples);
    CHECK(std::none_of(on.begin(), on.end(), [](bool sounding) { return sounding; }));
    return events;
}

std::vector<Event> play(Engine& engine, const Song& song, std::int64_t samples, const Params& params) {
    return play(engine, song, samples, [&](std::int64_t, int&) { return params; });
}

// Every event of one is in the other, give or take the sample a block's edge rounds to.
void requireSame(std::vector<Event> expected, std::vector<Event> played, bool noteOnsOnly = false) {
    if (noteOnsOnly)
        for (auto* events : {&expected, &played})
            std::erase_if(*events, [](const Event& e) { return e.velocity == 0; });
    const auto order = [](const Event& a, const Event& b) {
        const bool offA = a.velocity == 0, offB = b.velocity == 0;
        return a.note != b.note ? a.note < b.note : offA != offB ? offA : a.sample < b.sample;
    };
    std::stable_sort(expected.begin(), expected.end(), order);
    std::stable_sort(played.begin(), played.end(), order);
    for (std::size_t i = 0; i < std::min(expected.size(), played.size()); ++i) {
        const Event &a = expected[i], &b = played[i];
        INFO("expected note " << a.note << " velocity " << a.velocity << " at " << a.sample << ", played " << b.note
                              << " velocity " << b.velocity << " at " << b.sample);
        REQUIRE((a.note == b.note && a.velocity == b.velocity && std::llabs(a.sample - b.sample) <= 1));
    }
    REQUIRE(played.size() == expected.size());
}

std::vector<Preset> factoryPresets(int sampledStep) {
    std::vector<std::filesystem::path> paths;
    for (const auto& entry : std::filesystem::directory_iterator(CL_PRESETS_DIR))
        if (entry.path().extension() == ".json")
            paths.push_back(entry.path());
    std::sort(paths.begin(), paths.end());
    std::vector<Preset> presets;
    for (std::size_t i = 0; i < paths.size(); i += static_cast<std::size_t>(hba::core::test::sweepStep(sampledStep))) {
        std::ifstream in(paths[i]);
        std::stringstream text;
        text << in.rdbuf();
        auto preset = parsePreset(text.str());
        REQUIRE(preset.has_value());
        presets.push_back(std::move(*preset));
    }
    return presets;
}

// What can play a scene: the preset as it is, each pad program and each slicer style on a held chord.
struct Source {
    const char* name;
    int mode = -1, style = -1, pad = -1;
};
constexpr std::array kSources{
    Source{"as set"},
    Source{"Repeat", 0, -1, 0},
    Source{"Roll", 0, -1, 1},
    Source{"Stab Chop", 1, 0},
    Source{"Break Arp", 1, 1},
    Source{"Bass / Stab", 1, 2},
    Source{"Strum", 1, 3},
    Source{"Clip Slice", 1, 4},
    Source{"Stab Chop, Repeat", 1, 0, 0},
    Source{"Slicer Roll", 1, 0, 1},
};

Params paramsOf(const Preset& preset, const Source& source) {
    Params p = preset.params;
    p[ParamId::audition] = 0.0f;
    if (source.mode >= 0)
        p[ParamId::engineMode] = static_cast<float>(source.mode);
    if (source.style >= 0)
        p[ParamId::slicerStyle] = static_cast<float>(source.style);
    if (source.pad >= 0) {
        p[ParamId::padHold] = 1.0f;
        p[ParamId::padProgram] = static_cast<float>(source.pad);
    }
    return p;
}

std::unique_ptr<Engine> engineFor(const Preset& preset) {
    auto engine = std::make_unique<Engine>();
    engine->prepare(kSr, 1024);
    engine->setGroove(GrooveState(preset.bank));
    engine->setRoutes(preset.routes);
    engine->setMotionCurves(preset.curves);
    int beat = 0;
    for (const int note : {48, 51, 55, 58})
        engine->inputNoteOn(note, 100, 0.9 * beat++); // spread, so Clip Slice has a phrase to replay
    return engine;
}

// The preset going from scene `from` to `from + 1`, asked for on the first block that starts at or after `request`
// (samples). Blocks are 64 samples up to `sameUntil`, then the song's buffer.
std::vector<Event> playSceneChange(const Preset& preset, Params p, int from, const Song& song, std::int64_t request,
                                   std::int64_t sameUntil, std::int64_t samples) {
    const auto engine = engineFor(preset);
    const auto midi = std::make_unique<MidiEventBuffer>();
    p[ParamId::scene] = static_cast<float>(from);
    engine->process(p, {song.bpm, song.start, false}, *midi, nullptr, nullptr,
                    64); // the scene is on before the song starts
    return play(*engine, song, samples, [&](std::int64_t at, int& count) {
        if (at < sameUntil)
            count = static_cast<int>(std::min<std::int64_t>(64, sameUntil - at));
        p[ParamId::scene] = static_cast<float>(at >= request ? from + 1 : from);
        return p;
    });
}

} // namespace

TEST_CASE("Every factory pattern changes scene with the same notes at every buffer size", "[engine][transport]") {
    const auto presets = factoryPresets(12);
    for (std::size_t i = 0; i < presets.size(); ++i) {
        const auto& preset = presets[i];
        for (int from = 0; from + 1 < kSceneCount; ++from) {
            for (const auto& source : kSources) {
                const Params p = paramsOf(preset, source);
                Song song{.start = 3.5};
                // For beat 4 at every Scene Quantize but Instant, and more than a buffer before it, so that each size
                // reaches it with another part of a block.
                const std::int64_t request = song.sampleOf(3.9);
                std::vector<Event> reference;
                for (const int buffer : {64, 7, 333, 1024, 1}) {
                    if (buffer == 1 && (source.style >= 0 || i % 5 != 0))
                        continue; // the slowest by far, and a slicer's block is split as Repeat's is
                    INFO(preset.name << ", scene " << from << " to " << from + 1 << ", " << source.name << ", buffer "
                                     << buffer);
                    song.buffer = buffer;
                    const auto events = playSceneChange(preset, p, from, song, request, request, song.sampleOf(4.3));
                    if (reference.empty())
                        reference = events;
                    else
                        requireSame(reference, events);
                }
            }
        }
    }
}

TEST_CASE("A scene change asked for inside a buffer plays as one asked for where the next buffer starts",
          "[engine][transport]") {
    for (const auto& preset : factoryPresets(12)) {
        for (const auto quantize : {Quantize::instant, Quantize::sixteenth, Quantize::quarter, Quantize::oneBar}) {
            for (const double asked : {3.985, 3.999, 4.004}) {
                for (const int buffer : {7, 333, 1024}) {
                    INFO(preset.name << ", quantize " << static_cast<int>(quantize) << ", at " << asked << ", buffer "
                                     << buffer);
                    Params p = paramsOf(preset, kSources[0]);
                    p[ParamId::sceneQuantize] = static_cast<float>(quantize);
                    Song song{.start = 3.8};
                    const std::int64_t heard = (song.sampleOf(asked) + buffer - 1) / buffer * buffer;
                    const auto samples = song.sampleOf(5.1);
                    song.buffer = 64;
                    const auto expected = playSceneChange(preset, p, 0, song, heard, heard, samples);
                    song.buffer = buffer;
                    requireSame(expected, playSceneChange(preset, p, 0, song, song.sampleOf(asked), 0, samples));
                }
            }
        }
    }
}

namespace {

struct TestRng {
    std::uint32_t state;
    int range(int lo, int hi) {
        state = state * 1664525u + 1013904223u;
        return lo + static_cast<int>((state >> 8) % static_cast<std::uint32_t>(hi - lo + 1));
    }
};

// Every kind of early and late hit: nudges, lane offsets, flams and ratchets, a different velocity on each step.
Pattern restlessPattern(std::uint32_t seed) {
    TestRng rng{seed * 2654435761u + 5u};
    Pattern p{};
    p.bars = 2;
    for (auto& lane : p.lanes) {
        lane.offsetMs = static_cast<std::int8_t>(rng.range(-20, 20));
        for (int step = 0; step < patternSteps(p); ++step) {
            if (rng.range(0, 2) == 0)
                continue;
            auto& s = lane.steps[static_cast<std::size_t>(step)];
            s.velocity = static_cast<std::uint8_t>(30 + 2 * step);
            s.layer = Layer::core;
            s.nudge = static_cast<std::int8_t>(rng.range(-24, 24));
            s.flam = rng.range(0, 3) == 0;
            s.ratchet = static_cast<std::uint8_t>(rng.range(0, 3) == 0 ? rng.range(2, 4) : 1);
        }
    }
    return p;
}

// Each step the loop holds, once a pass, at its own time: before the loop's end when it is early for the first beat,
// after it when it is late for the last. A step from before the loop is heard only on the song's way in.
std::vector<Event> expectedRound(const Pattern& pattern, const Params& p, const Song& song, std::int64_t samples) {
    const double rate = kSeqRateMultipliers[static_cast<std::size_t>(p.choice(ParamId::seqRate))];
    const double shift = static_cast<double>(p[ParamId::shiftMs]) * 1.0e-3 * song.bpm / 60.0;
    const HitTiming timing{p[ParamId::swing], p[ParamId::gateLen], song.bpm / 60000.0 * rate};
    std::vector<Event> hits;
    const int passes = static_cast<int>(static_cast<double>(samples) * song.beatsPerSample() / song.loop.length()) + 3;
    for (int pass = 0; pass < passes; ++pass)
        for (int bar = -1; bar * 4.0 / rate < song.loop.end; ++bar) {
            ResolvedBar resolved;
            resolveBar(pattern, ((bar % 2) + 2) % 2, {p[ParamId::density], p[ParamId::dynamics], false}, resolved);
            forEachHit(pattern, resolved, bar * 4.0, timing, [&](const Hit& h) {
                const double grid = (bar * 4.0 + h.step * 0.25) / rate;
                if (grid >= song.loop.end - 1.0e-9 || (pass > 0 && grid < song.loop.start - 1.0e-9) ||
                    (bar < 0 && h.beat < 0.0))
                    return;
                const double at = h.beat / rate + shift + pass * song.loop.length() - song.start;
                const auto sample = static_cast<std::int64_t>(std::floor(at / song.beatsPerSample() + 1.0e-6));
                if (at >= -1.0e-9 && sample < samples)
                    hits.push_back({sample, 36 + h.lane, h.velocity});
            });
        }
    std::sort(hits.begin(), hits.end(),
              [](const Event& a, const Event& b) { return a.note != b.note ? a.note < b.note : a.sample < b.sample; });
    // Two hits of a lane on one sample are one note, at the higher velocity.
    std::vector<Event> notes;
    for (const auto& hit : hits)
        if (!notes.empty() && notes.back().note == hit.note && notes.back().sample == hit.sample)
            notes.back().velocity = std::max(notes.back().velocity, hit.velocity);
        else
            notes.push_back(hit);
    return notes;
}

} // namespace

TEST_CASE("Round a host's loop every step it holds plays once a pass, early and late ones too",
          "[engine][transport][loop]") {
    struct Case {
        const char* name;
        double start, end;
    };
    for (const auto& [name, start, end] :
         {Case{"shorter than the pattern", 0.0, 2.0}, Case{"across a bar line", 3.0, 5.0},
          Case{"ending in the middle of a step", 1.0, 2.375}, Case{"one step long", 1.25, 1.5},
          Case{"the pattern's own length", 0.0, 8.0}}) {
        for (const std::uint32_t seed : hba::core::test::sweep({1u, 2u, 3u})) {
            const Pattern pattern = restlessPattern(seed);
            GrooveBank bank;
            bank.scenes[0] = pattern;
            const GrooveState groove(bank);
            for (const float shiftMs : {0.0f, 25.0f, -25.0f}) {
                for (const int rate : hba::core::test::sweep({0, 1, 2})) {
                    for (const int buffer : kBuffers) {
                        for (const bool splits : {false, true}) {
                            if (buffer == 1 && (splits || seed != 1u))
                                continue; // it always splits there, and is the slowest by far
                            INFO(name << ", seed " << seed << ", shift " << shiftMs << ", rate " << rate << ", buffer "
                                      << buffer << (splits ? ", split at the loop" : ""));
                            Params p;
                            p[ParamId::noteMap] = static_cast<float>(NoteMap::chromatic);
                            p[ParamId::shiftMs] = shiftMs;
                            p[ParamId::seqRate] = static_cast<float>(rate);
                            p[ParamId::swing] = 0.6f;
                            const Song song{170.0, std::max(start, end - 0.7), buffer, {start, end}, true, splits};
                            const auto samples = std::llround(1.7 / song.beatsPerSample());
                            Engine engine;
                            engine.prepare(kSr, 1024);
                            engine.setGroove(groove);
                            const auto expected = expectedRound(pattern, p, song, samples);
                            requireSame(expected, play(engine, song, samples, p), true);
                        }
                    }
                }
            }
        }
    }
}

TEST_CASE("Pads and the MIDI Slicer go round a host's loop the same at every buffer size",
          "[engine][transport][loop]") {
    const auto presets = factoryPresets(4);
    for (std::size_t i = 0; i < presets.size(); i += 8) {
        for (const auto& source : kSources) {
            for (const auto& loop : {hba::dsp::SongLoop{0.0, 1.0}, {2.0, 3.375}, {3.25, 3.5}}) {
                const Params p = paramsOf(presets[i], source);
                std::vector<Event> reference;
                for (const int buffer : {64, 1, 7, 333, 1024})
                    for (const bool splits : {true, false}) {
                        if (buffer == 1 && (splits || i % 40 != 0))
                            continue; // it always splits there, and is the slowest by far
                        INFO(presets[i].name << ", " << source.name << ", loop " << loop.start << " to " << loop.end
                                             << ", buffer " << buffer << (splits ? ", split at the loop" : ""));
                        const Song song{172.0, loop.start, buffer, loop, true, splits};
                        const auto samples = std::llround(2.5 * loop.length() / song.beatsPerSample());
                        const auto events = play(*engineFor(presets[i]), song, samples, p);
                        if (reference.empty())
                            reference = events;
                        else
                            requireSame(reference, events);
                    }
            }
        }
    }
}

TEST_CASE("A scene asked for in a loop with no bar line in it starts at the loop's next turn",
          "[engine][transport][loop]") {
    GrooveBank bank;
    for (int scene = 0; scene < 2; ++scene) {
        bank.scenes[static_cast<std::size_t>(scene)] = Pattern{};
        for (auto& step : bank.scenes[static_cast<std::size_t>(scene)].lanes[0].steps)
            step = {.velocity = static_cast<std::uint8_t>(80 + 20 * scene), .layer = Layer::core};
    }
    for (const int buffer : kBuffers) {
        CAPTURE(buffer);
        Engine engine;
        engine.prepare(kSr, 1024);
        engine.setGroove(GrooveState(bank));
        const Song song{120.0, 1.0, buffer, {1.0, 3.0}};
        const auto events = play(engine, song, 4 * 24000, [&](std::int64_t at, int&) {
            Params p;
            p[ParamId::noteMap] = static_cast<float>(NoteMap::chromatic);
            p[ParamId::sceneQuantize] = static_cast<float>(Quantize::oneBar);
            p[ParamId::swing] = 0.0f;
            p[ParamId::scene] = at >= 12000 ? 1.0f : 0.0f;
            return p;
        });
        std::vector<int> played;
        for (const auto& e : events)
            if (e.velocity > 0)
                played.push_back(e.velocity);
        REQUIRE(played.size() == 16);
        const int first = played.front(), second = played.back();
        CHECK(first < second);
        CHECK(std::count(played.begin(), played.begin() + 8, first) == 8);
        CHECK(std::count(played.begin() + 8, played.end(), second) == 8);
    }
}
