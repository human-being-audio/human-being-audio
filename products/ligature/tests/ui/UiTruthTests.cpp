// SPDX-License-Identifier: AGPL-3.0-or-later
// The editor draws the MIDI that goes out. The engine's own truth test holds every note it sends to lg::playNote of
// the compiled note; this one holds the editor's side: the real engine plays through the harness model, and every
// note the score draws (the stage's rolls and the part pages read it) is checked against the note-ons the engine
// sent, by pitch, velocity and onset, to within one sample, with nothing missing and nothing extra.
#include "fake_model.h"
#include "score.h"
#include "theme.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

using namespace lg;
using namespace lg::ui;

namespace {

// Routes on every kind of destination, a macro up, swing and strum: everything that moves a note between the
// written and the sent.
void moveEverything(FakeModel& model) {
    model.edit([](Document& d) {
        d.beginModEdit();
        d.setModRoute(0, {ModSource::macro1, ParamId::melodyVelocity, -0.4f, {}});
        d.setModRoute(1, {ModSource::motion1, ParamId::arpLength, 0.6f, {}});
        d.setModRoute(2, {ModSource::random, ParamId::chordsVelocity, 0.3f, {}});
        d.setModRoute(3, {ModSource::phrase, ParamId::bassLength, -0.5f, {}});
        d.setModRoute(4, {ModSource::macro2, ParamId::melodyOctave, 0.5f, {}});
        d.setModRoute(5, {ModSource::motion2, ParamId::swing, 0.4f, {}});
        d.endModEdit();
        d.setParam(ParamId::swing, 0.6f, true);
        d.setParam(ParamId::strum, 35.0f, true);
        d.setParam(ParamId::motion2Mode, 1.0f, true); // Retrig: from the pass's own start
    });
    model.setParamLive(macroParam(0), 0.7f);
    model.setParamLive(macroParam(1), 1.0f);
}

} // namespace

TEST_CASE("The score draws every note exactly as the engine sends it", "[ui][truth]") {
    FakeModel model;
    REQUIRE(model.loadFile(LG_PRESET_DIR "/01-neon-pivot.json"));
    moveEverything(model);
    Context ctx(model);
    const ItemRef item = ItemRef::section(0);
    model.play(true);
    model.runFor(0.01);
    REQUIRE(model.telemetry().playing);
    REQUIRE(model.telemetry().performance.item == item);
    // Most of the first pass, so the drawn pass is the one that played.
    const double bpm = model.song().bpm;
    const double passBeats = static_cast<double>(itemBars(model.song(), item)) * 4.0;
    model.runFor((passBeats - 0.75) * 60.0 / bpm);
    const auto& t = model.telemetry();
    REQUIRE(t.playing);
    REQUIRE(t.performance.item == item);
    const double start = t.passStart;
    const double now = t.beat;
    const double sample = bpm / 60.0 / 48000.0;

    const auto& drawn = scoreOf(ctx).notes(ctx, item);
    const auto& sent = model.sent();
    REQUIRE(!drawn.empty());
    REQUIRE(sent.size() > 20);
    // Every note drawn to start before now went out where, how high and how hard it is drawn.
    int checked = 0;
    std::vector<bool> used(sent.size(), false);
    for (const auto& n : drawn) {
        const double on = start + static_cast<double>(n.on) / 4.0;
        if (n.velocity <= 0 || on >= now - sample)
            continue;
        bool found = false;
        for (std::size_t i = 0; i < sent.size() && !found; ++i) {
            if (used[i] || sent[i].pitch != n.pitch || std::abs(sent[i].beat - on) > 1.01 * sample)
                continue;
            CHECK(sent[i].velocity == n.velocity);
            used[i] = true;
            found = true;
        }
        INFO("drawn " << n.pitch << " at beat " << on << " velocity " << n.velocity);
        CHECK(found);
        ++checked;
    }
    // ... and nothing went out that is not drawn.
    for (std::size_t i = 0; i < sent.size(); ++i) {
        INFO("sent " << sent[i].pitch << " at beat " << sent[i].beat);
        CHECK(used[i]);
    }
    CHECK(checked == static_cast<int>(sent.size()));
    // ... and the pass really was moved: swing and strum moved onsets, the octave route moved the melody, the
    // velocity routes changed velocities, so the match above is not the written notes agreeing with themselves.
    int movedTime = 0, movedPitch = 0, movedVelocity = 0;
    for (const auto& n : drawn) {
        movedTime += n.on != n.writtenOn ? 1 : 0;
        movedPitch += n.pitch != n.writtenPitch ? 1 : 0;
        movedVelocity += n.velocity != 0 && n.velocity != n.writtenVelocity ? 1 : 0;
    }
    CHECK(checked > 40);
    CHECK(movedTime > 10);
    CHECK(movedPitch > 3);
    CHECK(movedVelocity > 10);
}

TEST_CASE("A note the routes silence is drawn silent and is not sent", "[ui][truth]") {
    FakeModel model;
    REQUIRE(model.loadFile(LG_PRESET_DIR "/01-neon-pivot.json"));
    model.edit([](Document& d) { d.setParam(ParamId::bassVelocity, 0.0f, true); });
    Context ctx(model);
    model.play(true);
    model.runFor(4.0);
    for (const auto& n : scoreOf(ctx).notes(ctx, ItemRef::section(0)))
        if (n.role == Role::bass)
            CHECK(n.velocity == 0);
    const int bassChannel = model.song().channelFor(Role::bass) - 1;
    for (const auto& s : model.sent())
        CHECK(s.channel != bassChannel);
}

TEST_CASE("A song value's gesture is one undo step, begun by its first real change", "[ui][undo]") {
    FakeModel model;
    REQUIRE(model.loadFile(LG_PRESET_DIR "/01-neon-pivot.json"));
    REQUIRE(!model.canUndo());
    const int octave = static_cast<int>(ParamId::chordsOctave);
    // A notch that cannot move the value (at its top already) records nothing.
    model.edit([](Document& d) { d.setParam(ParamId::chordsOctave, 2.0f, false); });
    const bool before = model.canUndo();
    model.beginNudge(octave);
    model.set(octave, 2.0f);
    model.end(octave);
    model.refreshVisuals();
    CHECK(model.canUndo() == before);
    // A drag through many values is one step: one undo takes it back to where it started.
    const int velocity = static_cast<int>(ParamId::bassVelocity);
    const float start = model.get(velocity);
    model.begin(velocity);
    for (int i = 1; i <= 20; ++i)
        model.set(velocity, start - 0.02f * static_cast<float>(i));
    model.end(velocity);
    model.refreshVisuals();
    CHECK(model.get(velocity) < start);
    model.undo();
    CHECK(model.get(velocity) == start);
}
