// SPDX-License-Identifier: AGPL-3.0-or-later
// The truth test: every note the engine sends is the note lg::playNote() makes of the compiled written note.
#include "lg/document.h"
#include "lg/engine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <vector>

using namespace lg;

namespace {

constexpr double kRate = 48000.0;

ModRoute route(ModSource source, ParamId dest, float amount, hba::dsp::MapCurve map = {}) {
    ModRoute r;
    r.source = source;
    r.dest = dest;
    r.amount = amount;
    r.map = map;
    return r;
}

Song preset(const char* file) {
    std::ifstream in(std::string(LG_PRESET_DIR) + "/" + file);
    std::stringstream text;
    text << in.rdbuf();
    auto song = parseSong(text.str());
    REQUIRE(song.has_value());
    return *song;
}

// A note as sent: absolute samples.
struct Sent {
    double on = 0.0;
    double off = 0.0;
    int channel = 0;
    int pitch = 0;
    int velocity = 0;
};

// A stretch of the timeline one item played, from the engine's telemetry.
struct Segment {
    ItemRef item;
    double anchor = 0.0;
    int fit = 0;
};

struct Recording {
    std::vector<Sent> notes;
    std::vector<Segment> segments;
    std::vector<EngineTelemetry> blocks; // telemetry after each block
    bool balanced = true;
    double stopBeat = 0.0;
};

struct Session {
    double bpm = 122.0;
    double launchBeat = -1.0; // launch section 1 at the first block from here
    double stopBeat = 44.0;
};

Recording record(Engine& engine, const EngineParams& params, const Session& session, int block,
                 Engine* leader = nullptr, const EngineParams* leaderParams = nullptr) {
    Recording rec;
    MidiOutBuffer out, leaderOut;
    const double bps = session.bpm / 60.0 / kRate; // beats per sample
    const auto stopSample = static_cast<std::int64_t>(std::ceil(session.stopBeat / bps));
    rec.stopBeat = static_cast<double>(stopSample) * bps;
    std::map<std::pair<int, int>, std::pair<double, int>> open;
    const auto take = [&](std::int64_t start) {
        for (int i = 0; i < out.count; ++i) {
            const auto& e = out.events[static_cast<std::size_t>(i)];
            const double at = static_cast<double>(start + e.sampleOffset);
            const int status = e.data[0] & 0xF0, channel = e.data[0] & 0x0F, pitch = e.data[1];
            const auto key = std::make_pair(channel, pitch);
            if (status == 0x90 && e.data[2] > 0) {
                if (open.count(key) != 0)
                    rec.balanced = false;
                open[key] = {at, e.data[2]};
            } else if (status == 0x80 || status == 0x90) {
                const auto it = open.find(key);
                if (it == open.end()) {
                    rec.balanced = false;
                    continue;
                }
                rec.notes.push_back({it->second.first, at, channel, pitch, it->second.second});
                open.erase(it);
            }
        }
    };
    bool launched = false;
    for (std::int64_t s = 0; s < stopSample;) {
        const int n = static_cast<int>(std::min<std::int64_t>(block, stopSample - s));
        const Transport t{session.bpm, static_cast<double>(s) * bps, true};
        if (!launched && session.launchBeat >= 0.0 && t.ppq >= session.launchBeat) {
            (leader != nullptr ? *leader : engine).command({CommandKind::launch, 1, 0});
            launched = true;
        }
        if (leader != nullptr) {
            leader->process(*leaderParams, t, leaderOut, nullptr, nullptr, n);
            engine.follow(leader->performance());
        }
        engine.process(params, t, out, nullptr, nullptr, n);
        take(s);
        const auto tele = engine.telemetry();
        rec.blocks.push_back(tele);
        const auto& p = tele.performance;
        if (rec.segments.empty() || rec.segments.back().item != p.item || rec.segments.back().anchor != p.anchor)
            rec.segments.push_back({p.item, p.anchor, p.fit});
        s += n;
    }
    // Stopping ends every note at the stop.
    engine.process(params, {session.bpm, rec.stopBeat, false}, out, nullptr, nullptr, block);
    take(stopSample);
    if (!open.empty())
        rec.balanced = false;
    return rec;
}

struct Predicted {
    Sent note;
    WrittenNote written;
    bool bridge = false;
};

// What playNote() makes of every written note of every segment, cut where the engine cuts: at a transition, at a
// repeat of the same pitch on the same channel, and at the stop.
std::vector<Predicted> predict(const Song& song, const CompiledSong& compiled, const Recording& rec, double bpm,
                               const std::array<float, kMacroCount>& macros, int outputRole = -1) {
    std::vector<Predicted> out;
    const double bps = bpm / 60.0 / kRate;
    const auto scan = [&](const CompiledPattern& pattern, double base, double from, double to, double passBeats,
                          bool bridge) {
        const float s0 = static_cast<float>((from - base) * 4.0), s1 = static_cast<float>((to - base) * 4.0);
        PlayContext c;
        c.passStart = base;
        c.passBeats = passBeats;
        c.bridge = bridge;
        c.bpm = bpm;
        c.macros = macros;
        for (int i = 0; i < pattern.count; ++i) {
            const auto& n = pattern.notes[static_cast<std::size_t>(i)];
            if (n.start < s0 - 1e-5f || n.start >= s1 - 1e-5f)
                continue;
            if (outputRole >= 0 && n.role != outputRole)
                continue;
            const auto w = writtenNote(pattern, i, base);
            const auto p = playNote(song.play, w, c);
            if (p.velocity <= 0 || !compiled.audible[n.role])
                continue;
            const int channel = outputRole >= 0 ? 0 : compiled.midiChannels[n.role];
            out.push_back({{p.on, p.off, channel, p.pitch, p.velocity}, w, bridge});
        }
    };
    for (std::size_t k = 0; k < rec.segments.size(); ++k) {
        const auto& seg = rec.segments[k];
        const double end = k + 1 < rec.segments.size() ? rec.segments[k + 1].anchor : rec.stopBeat;
        const auto& pattern = compiled.pattern(seg.item, seg.fit);
        const double len = pattern.bars * 4.0;
        if (seg.item.isBridge()) {
            scan(pattern, seg.anchor, seg.anchor, end, len, true);
            continue;
        }
        for (double pass = 0.0;; pass += 1.0) {
            const double base = seg.anchor + pass * len;
            if (base >= end)
                break;
            scan(pattern, base, base, std::min(end, base + len), len, false);
        }
    }
    for (std::size_t k = 1; k < rec.segments.size(); ++k) {
        const double t = rec.segments[k].anchor;
        for (auto& p : out)
            if (p.note.on < t && p.note.off > t)
                p.note.off = t;
    }
    std::erase_if(out, [&](const Predicted& p) { return p.note.on >= rec.stopBeat; });
    for (auto& p : out)
        p.note.off = std::min(p.note.off, rec.stopBeat);
    std::stable_sort(out.begin(), out.end(),
                     [](const Predicted& a, const Predicted& b) { return a.note.on < b.note.on; });
    for (std::size_t i = 0; i < out.size(); ++i)
        for (std::size_t j = i + 1; j < out.size(); ++j)
            if (out[j].note.channel == out[i].note.channel && out[j].note.pitch == out[i].note.pitch) {
                out[i].note.off = std::min(out[i].note.off, out[j].note.on);
                break;
            }
    for (auto& p : out) { // into samples
        p.note.on /= bps;
        p.note.off /= bps;
    }
    return out;
}

struct Comparison {
    int matched = 0, missing = 0, extra = 0, wrongVelocity = 0, wrongOff = 0;
};

Comparison compare(const std::vector<Predicted>& predicted, const std::vector<Sent>& sent) {
    Comparison c;
    std::vector<bool> used(sent.size(), false);
    for (const auto& p : predicted) {
        bool found = false;
        for (std::size_t i = 0; i < sent.size(); ++i) {
            const auto& s = sent[i];
            if (used[i] || s.channel != p.note.channel || s.pitch != p.note.pitch ||
                std::abs(s.on - p.note.on) > 1.0 + 1e-6)
                continue;
            used[i] = true;
            found = true;
            ++c.matched;
            if (s.velocity != p.note.velocity) {
                ++c.wrongVelocity;
                UNSCOPED_INFO("velocity " << s.velocity << " sent, " << p.note.velocity << " predicted at sample "
                                          << s.on);
            }
            if (std::abs(s.off - p.note.off) > 1.0 + 1e-6) {
                ++c.wrongOff;
                UNSCOPED_INFO("off at " << s.off << " sent, " << p.note.off << " predicted (on " << s.on << ", pitch "
                                        << s.pitch << ", channel " << s.channel << ")");
            }
            break;
        }
        if (!found) {
            ++c.missing;
            UNSCOPED_INFO("missing: pitch " << p.note.pitch << " on " << p.note.on << " channel " << p.note.channel);
        }
    }
    for (std::size_t i = 0; i < sent.size(); ++i)
        if (!used[i]) {
            ++c.extra;
            UNSCOPED_INFO("extra: pitch " << sent[i].pitch << " on " << sent[i].on << " channel " << sent[i].channel);
        }
    return c;
}

// Every kind of destination, moved by every kind of source.
Song routedSong() {
    Song song = preset("01-neon-pivot.json");
    auto& play = song.play;
    play.swing = 0.62f;
    play.strum = 40.0f;
    play.motion[0].shape = 0;  // Sine
    play.motion[0].mode = 0;   // Sync
    play.motion[0].length = 5; // 1 bar
    play.motion[1].shape = 1;  // Triangle
    play.motion[1].mode = 1;   // Retrig
    play.motion[1].length = 4; // 2 bars
    play.motion[1].swing = 0.6f;
    play.matrix[0] = route(ModSource::macro1, ParamId::chordsVelocity, 0.5f,
                           hba::dsp::maps::make({{0, 0}, {0.5f, 0.8f, 0.4f}, {1, 1}}));
    play.matrix[1] = route(ModSource::motion1, ParamId::chordsLength, 0.7f);
    play.matrix[2] = route(ModSource::motion1, ParamId::bassLength, 0.9f);
    play.matrix[3] = route(ModSource::motion2, ParamId::arpOctave, 0.7f);
    play.matrix[4] = route(ModSource::random, ParamId::melodyVelocity, 0.4f);
    play.matrix[5] = route(ModSource::phrase, ParamId::melodyLength, -0.5f);
    play.matrix[6] = route(ModSource::bridge, ParamId::arpVelocity, 0.8f);
    play.matrix[7] = route(ModSource::macro2, ParamId::motion1Speed, 0.5f);   // a modulator moved by a macro
    play.matrix[8] = route(ModSource::motion1, ParamId::motion2Depth, -0.3f); // and by the other modulator
    play.matrix[9] = route(ModSource::motion2, ParamId::swing, 0.2f);
    return song;
}

EngineParams routedParams() {
    EngineParams params;
    params.audition = false;
    params.beat = false;
    params.macros = {0.6f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    return params;
}

void publish(Engine& engine, const Song& song) {
    compileSong(song, engine.songBuffer().write(), 1);
    engine.songBuffer().publish();
    engine.playBuffer().write() = {song.play, 7};
    engine.playBuffer().publish();
}

} // namespace

TEST_CASE("Truth: every note the engine sends is playNote() of its written note, at any block size", "[engine]") {
    const Song song = routedSong();
    auto compiled = std::make_unique<CompiledSong>();
    compileSong(song, *compiled, 1);
    const auto params = routedParams();
    Session session;
    session.bpm = 122.0;
    session.launchBeat = 18.0; // pass 2 of A: the bridge plays bars 7-8 and lands B on bar 9
    session.stopBeat = 44.0;

    std::vector<Sent> first;
    for (const int block : {1, 37, 512}) {
        INFO("block " << block);
        auto engine = std::make_unique<Engine>();
        engine->prepare(kRate, block);
        publish(*engine, song);
        const auto rec = record(*engine, params, session, block);
        CHECK(rec.balanced);
        // Two passes of A, the bridge, then B.
        REQUIRE(rec.segments.size() == 3);
        CHECK(rec.segments[0].item == ItemRef::section(0));
        CHECK(rec.segments[1].item == ItemRef::bridge(0));
        CHECK(rec.segments[1].anchor == 24.0);
        CHECK(rec.segments[2].item == ItemRef::section(1));
        CHECK(rec.segments[2].anchor == 32.0);

        const auto predicted = predict(song, *compiled, rec, session.bpm, params.macros);
        const auto c = compare(predicted, rec.notes);
        CHECK(c.missing == 0);
        CHECK(c.extra == 0);
        CHECK(c.wrongVelocity == 0);
        CHECK(c.wrongOff == 0);
        CHECK(c.matched == static_cast<int>(predicted.size()));
        CHECK(c.matched > 200);

        // The routes really moved the notes: every destination shows in what was predicted.
        int swung = 0, strummed = 0, lifted = 0, chordVel = 0, bridgeArp = 0, melodyVel = 0, longer = 0;
        for (const auto& p : predicted) {
            const auto& w = p.written;
            const double bps = session.bpm / 60.0 / kRate;
            const double on = p.note.on * bps;
            swung += w.part != 0 && std::abs(on - w.onset) > 1e-6 ? 1 : 0;
            strummed += w.part == 0 && w.chordVoice > 0 && on > w.onset ? 1 : 0;
            lifted += w.part == 3 && p.note.pitch != w.pitch ? 1 : 0;
            chordVel += w.part == 0 && p.note.velocity != w.velocity ? 1 : 0;
            melodyVel += w.part == 2 && p.note.velocity != w.velocity ? 1 : 0;
            bridgeArp += w.part == 3 && p.bridge && p.note.velocity > w.velocity ? 1 : 0;
            longer += w.part == 1 && p.note.off * bps - on > (w.end - w.onset) * 1.2 ? 1 : 0;
        }
        CHECK(swung > 10);
        CHECK(strummed > 10);
        CHECK(lifted > 5);
        CHECK(chordVel > 10);
        CHECK(melodyVel > 5);
        CHECK(bridgeArp > 0);
        CHECK(longer > 0);

        // The same notes at every block size (within the sample the block edge rounds to).
        if (first.empty()) {
            first = rec.notes;
        } else {
            REQUIRE(rec.notes.size() == first.size());
        }

        // Telemetry: the pass and the sources at the block start, as readAt() has them.
        const auto& t = rec.blocks.back();
        CHECK(t.passStart == 32.0);
        CHECK(t.passBeats == 16.0);
        CHECK(t.source[static_cast<std::size_t>(ModSource::macro1)] == 0.6f);
        CHECK(t.playRevision == 7);
        PlayContext c0;
        c0.passStart = t.passStart;
        c0.passBeats = t.passBeats;
        c0.bpm = session.bpm;
        c0.macros = params.macros;
        const auto r = readAt(song.play, c0, t.beat, 0);
        CHECK(t.source[static_cast<std::size_t>(ModSource::phrase)] ==
              r.source[static_cast<std::size_t>(ModSource::phrase)]);
        CHECK(t.motionSend[1] == r.source[static_cast<std::size_t>(ModSource::motion2)]);
        CHECK(t.motionClock[1] == t.beat - 32.0); // Retrig: the pass's own clock
        CHECK(t.motionClock[0] == t.beat);
        CHECK(t.motionTime[0].quarters == motionTime(song.play, 0, &r).quarters);
        CHECK(t.played[static_cast<std::size_t>(ParamId::motion1Shape)] == 0.0f);
        CHECK(t.played[static_cast<std::size_t>(ParamId::strum)] > 0.0f);
        CHECK(t.route[0] != 0.0f);
    }
}

TEST_CASE("A follower plays its leader's macros, so its part is the leader's", "[engine]") {
    Song song = preset("01-neon-pivot.json");
    song.play.matrix[0] = route(ModSource::macro1, ParamId::bassVelocity, -0.6f);
    song.play.matrix[1] = route(ModSource::macro2, ParamId::bassOctave, 0.5f);
    auto compiled = std::make_unique<CompiledSong>();
    compileSong(song, *compiled, 1);
    Session session;
    session.stopBeat = 16.0;

    Engine leader, follower;
    leader.prepare(kRate, 256);
    follower.prepare(kRate, 256);
    publish(leader, song);
    publish(follower, song);
    EngineParams lead = routedParams();
    lead.macros = {0.75f, 1.0f, 0, 0, 0, 0, 0, 0};
    EngineParams follow = routedParams();
    follow.outputRole = static_cast<int>(Role::bass);
    follow.macros = {}; // its own host's macros: not what it plays while it follows
    const auto rec = record(follower, follow, session, 256, &leader, &lead);
    CHECK(rec.balanced);
    const auto predicted = predict(song, *compiled, rec, session.bpm, lead.macros, static_cast<int>(Role::bass));
    const auto c = compare(predicted, rec.notes);
    CHECK(c.matched > 10);
    CHECK(c.missing == 0);
    CHECK(c.extra == 0);
    CHECK(c.wrongVelocity == 0);
    for (const auto& p : predicted)
        CHECK(p.note.pitch == p.written.pitch + 12);

    // With no leader it plays its own.
    Engine alone;
    alone.prepare(kRate, 256);
    publish(alone, song);
    const auto own = record(alone, follow, session, 256);
    const auto c2 = compare(predict(song, *compiled, own, session.bpm, follow.macros, 1), own.notes);
    CHECK(c2.missing == 0);
    CHECK(c2.extra == 0);
    CHECK(c2.wrongVelocity == 0);
}

TEST_CASE("Notes waiting for a late onset are dropped at a jump, a stop and releaseAll", "[engine]") {
    Song song = preset("01-neon-pivot.json");
    song.play.swing = 0.75f;
    song.play.strum = 150.0f;
    Engine engine;
    engine.prepare(kRate, 512);
    publish(engine, song);
    EngineParams params = routedParams();
    MidiOutBuffer out;
    const double bpm = 60.0, bps = bpm / 60.0 / kRate;
    std::map<std::pair<int, int>, int> open;
    int ons = 0;
    const auto take = [&] {
        for (int i = 0; i < out.count; ++i) {
            const auto& e = out.events[static_cast<std::size_t>(i)];
            auto& n = open[{e.data[0] & 0x0F, e.data[1]}];
            if ((e.data[0] & 0xF0) == 0x90 && e.data[2] > 0) {
                CHECK(n == 0);
                n = 1;
                ++ons;
            } else {
                n = 0;
            }
        }
    };
    double ppq = 0.0;
    const auto block = [&](bool playing) {
        engine.process(params, {bpm, ppq, playing}, out, nullptr, nullptr, 512);
        take();
        if (playing)
            ppq += 512 * bps;
    };
    // Into a strummed chord, then jump back: what was waiting is not sent on the new timeline.
    while (ppq < 2.3)
        block(true);
    ppq = 0.0;
    block(true);
    while (ppq < 6.3)
        block(true);
    block(false);
    const int afterStop = ons;
    block(false);
    block(false);
    CHECK(ons == afterStop); // nothing waiting comes after the stop
    for (const auto& [key, n] : open)
        CHECK(n == 0);
    // releaseAll mid-chord: nothing left waiting either.
    ppq = 0.0;
    while (ppq < 2.3)
        block(true);
    engine.releaseAll(out);
    take();
    for (const auto& [key, n] : open)
        CHECK(n == 0);
    while (ppq < 4.3) // playing on from there starts afresh
        block(true);
    block(false);
    for (const auto& [key, n] : open)
        CHECK(n == 0);
}
