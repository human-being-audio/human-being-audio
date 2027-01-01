// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include <hba/host/pending_wav.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "MidiExporter.h"
#include "PluginModel.h"
#include "PluginProcessor.h"
#include <hba/core/preset_json.h>
#include <hba/core/wav.h>
#include <hba/host/held_touch_probe.h>
#include <hba/host/recall_fixture.h>
#include <hba/host/render_quality_probe.h>
#include "tg/engine.h"
#include "tg/export.h"
#include "tg/manifold.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <set>
#include <utility>
#include <vector>

using Catch::Approx;

namespace {
// Every processor here is made on the heap, as a host makes one: the engine is large, and two on the stack would
// overflow the 1 MB stack Windows gives a test.
std::unique_ptr<tg::PluginProcessor> makeProcessor() { return std::make_unique<tg::PluginProcessor>(); }

int indexOfCategory(const tg::PluginProcessor& proc, std::string_view category) {
    const auto& entries = proc.presets.all();
    for (int i = 0; i < static_cast<int>(entries.size()); ++i)
        if (entries[static_cast<std::size_t>(i)].category == category)
            return i;
    return -1;
}
} // namespace

TEST_CASE("PluginProcessor renders every factory preset cleanly", "[plugin]") {
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    proc.prepareToPlay(48000.0, 256);

    const auto& list = proc.presets.all();
    REQUIRE(list.size() == 100);
    CHECK(proc.getNumPrograms() == 100);

    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    for (int idx = 0; idx < static_cast<int>(list.size()); ++idx) {
        CAPTURE(idx, list[static_cast<std::size_t>(idx)].name);
        proc.presets.load(idx);
        midi.clear();
        midi.addEvent(juce::MidiMessage::noteOn(1, 41, static_cast<juce::uint8>(115)), 0);
        audio.clear();
        double energy = 0.0;
        for (int b = 0; b < 12; ++b) {
            proc.processBlock(audio, midi);
            midi.clear();
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 256; ++i) {
                    const float s = audio.getSample(ch, i);
                    REQUIRE(std::isfinite(s));
                    energy += static_cast<double>(s * s);
                }
        }
        CHECK(energy > 0.01);
        midi.addEvent(juce::MidiMessage::allNotesOff(1), 0);
        proc.processBlock(audio, midi);
    }
}

TEST_CASE("A fresh instance's engine reads the factory preset the host and editor show", "[plugin][presets]") {
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    REQUIRE(proc.presets.currentIndex() == 0);
    const auto params = proc.currentParams();
    int changedFromDefault = 0;
    for (const auto& spec : tg::kParamSpecs) {
        CAPTURE(spec.key);
        auto* parameter = proc.state.getParameter(std::string(spec.key));
        REQUIRE(parameter != nullptr);
        const float shown = parameter->convertFrom0to1(parameter->getValue());
        CHECK(params.real(spec.id) == Approx(shown).epsilon(1e-4).margin(1e-4f));
        if (std::abs(shown - spec.def) > 1e-3f)
            ++changedFromDefault;
    }
    CHECK(changedFromDefault > 0);
    // The preset's own routes and macros, not the defaults.
    CHECK(proc.routes() == proc.presets.all()[0].routes);
    CHECK(proc.macroNames() == proc.presets.all()[0].macroNames);
}

TEST_CASE("Hosts see the table's order, its automatable ones first, the setup not automatable", "[plugin][host]") {
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    const auto& params = proc.getParameters();
    REQUIRE(params.size() == static_cast<int>(tg::kParamCount) + hba::core::kDepthSlots);
    int automatable = 0;
    for (int i = 0; i < static_cast<int>(tg::kParamCount); ++i) {
        const auto* param = dynamic_cast<const juce::RangedAudioParameter*>(params[i]);
        REQUIRE(param != nullptr);
        CAPTURE(i, param->getParameterID());
        CHECK(param->getParameterID().toStdString() == tg::kParamSpecs[static_cast<std::size_t>(i)].key);
        automatable += param->isAutomatable() ? 1 : 0;
        // Whole banks of eight first, the setup after them.
        CHECK(param->isAutomatable() == tg::kParamSpecs[static_cast<std::size_t>(i)].automatable);
    }
    CHECK(automatable == tg::kAutomatableCount);
    for (const char* setup : {"quality", "mpeOut", "mpeRange", "keySwitch"})
        CHECK(!proc.state.getParameter(setup)->isAutomatable());
    for (const char* speed : {"mod1Speed", "mod4Speed"})
        CHECK(proc.state.getParameter(speed)->isAutomatable());
}

TEST_CASE("No controller may move the voicing pack: each step loads a pack from the audio thread",
          "[plugin][midi-learn]") {
    auto proc = makeProcessor();
    auto& table = proc->midiLearn().table();
    const int pack = table.indexOf("voicingPack");
    REQUIRE(pack != hba::core::MidiLearn::kNone);
    CHECK_FALSE(table.learnableParam(pack));
    CHECK_FALSE(table.refusal(pack).empty());
    table.arm(pack);
    CHECK(table.armed() == hba::core::MidiLearn::kNone);
    CHECK_FALSE(table.assign(20, pack));
}

TEST_CASE("Torus Glide's Bypass parameter is the host bypass", "[plugin][host]") {
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    auto* bypass = proc.state.getParameter("bypass");
    REQUIRE(bypass != nullptr);
    CHECK(proc.getBypassParameter() == bypass);
}

TEST_CASE("Undo and A/B leave the host's bypass alone", "[plugin][host]") {
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    tg::PluginModel model(proc);
    auto* bypass = proc.getBypassParameter();
    REQUIRE(bypass != nullptr);

    // Bypass engaged by the host is no undo step of its own.
    bypass->setValueNotifyingHost(1.0f);
    model.begin(tg::ParamId::bypass);
    model.set(tg::ParamId::bypass, 1.0f);
    model.end(tg::ParamId::bypass);
    CHECK_FALSE(model.canUndo());

    // A sound edit, undone, leaves Bypass as the host set it; so does a switch to B and back.
    const float drive = model.get(tg::ParamId::drive);
    model.begin(tg::ParamId::drive);
    model.set(tg::ParamId::drive, drive > 0.5f ? 0.1f : 0.9f);
    model.end(tg::ParamId::drive);
    bypass->setValueNotifyingHost(0.0f);
    REQUIRE(model.canUndo());
    model.undo();
    CHECK(model.get(tg::ParamId::drive) == Approx(drive));
    CHECK(bypass->getValue() == 0.0f);
    bypass->setValueNotifyingHost(1.0f);
    model.toggleAB();
    model.toggleAB();
    CHECK(bypass->getValue() == 1.0f);
}

TEST_CASE("A host reads and types values the way the editor does", "[plugin][host]") {
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    auto* filter = proc.state.getParameter("filterHz");
    CHECK(filter->convertFrom0to1(filter->getValueForText("2.4k")) == Approx(2400.0f).epsilon(1e-4));
    CHECK(filter->getText(filter->convertTo0to1(2400.0f), 64).startsWith("2.40 kHz"));
    auto* space = proc.state.getParameter("space");
    CHECK(space->convertFrom0to1(space->getValueForText("40")) == Approx(0.40f).margin(1e-5f));
    CHECK(space->getText(space->convertTo0to1(0.4f), 64) == "40%");
    auto* release = proc.state.getParameter("releaseMs");
    CHECK(release->convertFrom0to1(release->getValueForText("1.5 s")) == Approx(1500.0f).epsilon(1e-4));
    auto* quality = proc.state.getParameter("quality");
    CHECK(quality->getText(quality->getValue(), 64) == juce::CharPointer_UTF8("4\xc3\x97"));
}

TEST_CASE("Session state recalls parameters, routes with their maps, macro names, curves and scenes",
          "[plugin][recall]") {
    auto aOwned = makeProcessor();
    auto& a = *aOwned;
    a.prepareToPlay(48000.0, 256);
    const int mobius = indexOfCategory(a, "M\xc3\xb6"
                                          "bius");
    REQUIRE(mobius >= 0);
    a.presets.load(mobius);

    auto mat = a.matrix.get();
    mat.offsets[1][2] = 19.0f;
    mat.isCustom = true;
    a.matrix.set(mat);
    const auto curve = hba::dsp::curves::make({{0.0f, -1.0f, 0.0f, hba::dsp::Segment::hold},
                                               {0.25f, 0.5f, 0.0f, hba::dsp::Segment::smooth},
                                               {0.75f, 1.0f, 0.3f, hba::dsp::Segment::line}});
    a.curves.set(2, curve);
    auto routes = a.routes();
    routes[30] = tg::makeRoute(tg::ModSource::padY, tg::ParamId::bellCenter, -0.4f,
                               hba::dsp::maps::make({{0.0f, -1.0f}, {0.5f, -0.2f, -0.4f}, {1.0f, 0.0f}}));
    a.setRoutes(routes);
    auto names = a.macroNames();
    names[3] = "Halo";
    a.setMacroNames(names);
    if (auto* p = a.state.getParameter("gravity"))
        p->setValueNotifyingHost(p->convertTo0to1(0.33f));

    juce::MemoryBlock saved;
    a.getStateInformation(saved);
    REQUIRE(saved.getSize() > 32);

    auto bOwned = makeProcessor();
    auto& b = *bOwned;
    b.prepareToPlay(48000.0, 256);
    b.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));

    CHECK(b.presets.currentName() == a.presets.currentName());
    CHECK(b.currentParams().choice(tg::ParamId::mode) == 2);
    CHECK(b.currentParams().real(tg::ParamId::gravity) == Approx(0.33f).margin(1e-5f));
    CHECK(b.matrix.get().isCustom);
    CHECK(b.matrix.get().offsets[1][2] == Approx(19.0f));
    CHECK(b.curves.get(2) == curve);
    CHECK(b.routes() == routes);
    CHECK(b.macroNames() == names);
    CHECK(!b.history.canUndo());
}

TEST_CASE("A session Torus Glide 1.0 saved plays as it did: its values, its lanes as routes, its scenes",
          "[plugin][recall]") {
    // factory/release/fixtures/torus-glide-1.0.0.vststate as a VST3 host kept it. The shared recall test
    // (modules/plugin-host/tests/RecallTests.cpp) checks the parameters earlier.json names; here the rest of it.
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    hba::host::openFixture(proc, hba::host::recallFixture("torus-glide-1.0.0.vststate"));

    const auto params = proc.currentParams();
    CHECK(params.real(tg::ParamId::drive) == Approx(0.56f));
    CHECK(params.real(tg::ParamId::filterRes) == Approx(0.28f));
    CHECK(params.real(tg::ParamId::attackMs) == Approx(8.0 * tg::kAttackTimeConstants).epsilon(1e-5));
    CHECK(params.real(tg::ParamId::releaseMs) == Approx(140.0 * tg::kReleaseTimeConstants).epsilon(1e-5));
    CHECK(params.real(tg::ParamId::glideMs) == Approx(24.0 * tg::kAttackTimeConstants).epsilon(1e-5));
    CHECK(params.choice(tg::ParamId::quality) == 1); // the session's own, which no preset carries
    CHECK(proc.presets.currentName() == "Sidewinder F Bass 4Bar");

    // Lane 1 moved Bell Center by 28 %, lane 2 the filter by 36 %, each along its own drawn curve.
    const auto routes = proc.routes();
    const auto from = [&](tg::ModSource source) {
        return std::count_if(routes.begin(), routes.end(), [&](const tg::ModRoute& r) { return r.source == source; });
    };
    CHECK(routes[0].source == tg::ModSource::mod1);
    CHECK(routes[0].dest == *tg::modDestFor(tg::ParamId::bellCenter));
    CHECK(routes[0].amount == Approx(0.28f));
    CHECK(routes[1].source == tg::ModSource::mod2);
    CHECK(routes[1].dest == *tg::modDestFor(tg::ParamId::filterHz));
    CHECK(routes[1].amount == Approx(0.36f));
    CHECK(from(tg::ModSource::mod1) == 1);
    CHECK(from(tg::ModSource::mod2) == 1);
    CHECK(params.choice(tg::modParam(0, tg::ModField::shape)) == static_cast<int>(tg::ModShape::custom));
    CHECK(proc.curves.get(1) ==
          *hba::core::readCurveJson(hba::core::Json::parse(R"([[0.0,-0.6,0.0,"smooth"],[0.5,0.9,0.0,"smooth"]])")));
    CHECK(proc.matrix.get().offsets[1][2] == Approx(14.0f));

    // What was converted is gone from the session, and the session it saves now reopens as it is.
    CHECK(!proc.state.state.getChildWithProperty("id", "lane1Target").isValid());
    CHECK(!proc.state.state.getChildWithName("TorusGlideCurves").isValid());
    juce::MemoryBlock saved;
    proc.getStateInformation(saved);
    auto againOwned = makeProcessor();
    auto& again = *againOwned;
    again.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK(again.currentParams().values == params.values);
    CHECK(again.routes() == routes);
    CHECK(again.curves.all() == proc.curves.all());
}

TEST_CASE("The dragged MIDI file keeps five unison voices on separate named tracks", "[plugin][mpe-export]") {
    tg::RenderRequest phrase;
    const auto bytes = tg::exportMpeSmf(phrase.params, phrase.routes, phrase.curves, phrase.matrix, 41, 120.0);
    juce::MemoryInputStream input(bytes.data(), bytes.size(), false);
    juce::MidiFile file;
    int format = -1;
    REQUIRE(file.readFrom(input, false, &format));
    REQUIRE(format == 1);
    REQUIRE(file.getNumTracks() == 6);
    CHECK(file.getTimeFormat() == 960);

    for (int index = 0; index < file.getNumTracks(); ++index) {
        CAPTURE(index);
        const auto& track = *file.getTrack(index);
        juce::String name;
        int tempos = 0, notes = 0, releases = 0, bends = 0;
        std::vector<std::pair<int, int>> controllers;
        for (const auto* event : track) {
            const auto& message = event->message;
            if (message.isTrackNameEvent())
                name = message.getTextFromTextMetaEvent();
            if (message.isTempoMetaEvent()) {
                ++tempos;
                CHECK(message.getTempoSecondsPerQuarterNote() == Approx(0.5));
            }
            if (message.isMetaEvent())
                continue;
            REQUIRE(message.getChannel() == index + 1);
            if (message.isController()) {
                CHECK(message.getTimeStamp() == 0.0);
                controllers.emplace_back(message.getControllerNumber(), message.getControllerValue());
            } else if (message.isNoteOn() || message.isNoteOff()) {
                CHECK(message.getNoteNumber() == 41);
                if (message.isNoteOn()) {
                    ++notes;
                    CHECK(message.getTimeStamp() == 0.0);
                } else {
                    ++releases;
                    CHECK(message.getTimeStamp() == 15356.0);
                }
            } else if (message.isPitchWheel()) {
                CHECK(message.getTimeStamp() == bends * 60.0);
                CHECK(message.getPitchWheelValue() == 8192 + 8 * bends);
                ++bends;
            }
        }
        REQUIRE(track.getEndTime() == 15360.0);
        if (index == 0) {
            CHECK(name == "MPE setup");
            CHECK(tempos == 1);
            CHECK(controllers == (std::vector<std::pair<int, int>>{{101, 0}, {100, 6}, {6, 5}}));
            CHECK(notes + releases + bends == 0);
        } else {
            CHECK(name == "Voice " + juce::String(index));
            CHECK(tempos == 0);
            CHECK(controllers == (std::vector<std::pair<int, int>>{{101, 0}, {100, 0}, {6, 48}, {38, 0}}));
            CHECK(notes == 1);
            CHECK(releases == 1);
            CHECK(bends == 256);
        }
    }
}

TEST_CASE("The dragged MIDI file moves its chords the way the engine does", "[plugin][mpe-export]") {
    const auto voiceOneBends = [](const tg::RenderRequest& r) {
        const auto bytes = tg::exportMpeSmf(r.params, r.routes, r.curves, r.matrix, r.note, r.bpm);
        juce::MemoryInputStream input(bytes.data(), bytes.size(), false);
        juce::MidiFile file;
        REQUIRE(file.readFrom(input, false));
        std::vector<int> bends;
        for (const auto* event : *file.getTrack(1))
            if (event->message.isPitchWheel())
                bends.push_back(event->message.getPitchWheelValue());
        REQUIRE(!bends.empty());
        return bends;
    };
    tg::RenderRequest r;
    r.routes = {};
    r.matrix = tg::matrixForPack(6); // Mobius Dim7: each scene a minor third above the last

    SECTION("Mobius without Auto-Morph holds the chord Morph places") {
        r.params.set(tg::ParamId::mode, 2.0f);
        r.params.set(tg::ParamId::morphAuto, 0.0f);
        CHECK(voiceOneBends(r).size() <= 2); // centring, then at most one bend to a fractional pitch
    }
    SECTION("Mobius Auto-Morph climbs, and descends with Fall") {
        r.params.set(tg::ParamId::mode, 2.0f);
        r.params.set(tg::ParamId::morphAuto, 1.0f);
        CHECK(voiceOneBends(r).back() > 8192);
        r.params.set(tg::ParamId::spiralDir, static_cast<float>(tg::SpiralDir::fall));
        CHECK(voiceOneBends(r).back() < 8192);
    }
    SECTION("A route aimed at the filter leaves Copedent's chord alone") {
        r.params.set(tg::ParamId::mode, 1.0f);
        r.params.set(tg::ParamId::morphAuto, 0.0f);
        r.params.set(tg::ParamId::morph, 0.5f);
        r.routes[0] = tg::makeRoute(tg::ModSource::mod1, tg::ParamId::filterHz, 1.0f);
        CHECK(voiceOneBends(r).size() <= 2);
    }
    SECTION("A route on Morph moves Copedent's chord through the scenes, as the engine plays it") {
        r.params.set(tg::ParamId::mode, 1.0f);
        r.params.set(tg::ParamId::morph, 0.0f);
        r.routes[0] = tg::makeRoute(tg::ModSource::mod1, tg::ParamId::morph, 1.0f, tg::unipolarMap());
        CHECK(voiceOneBends(r).size() > 8);
    }
}

// The modulators' feedback (a Motion modulator routed to its own settings) as the bounce plays it: the dragged MIDI's
// pitch, at every steady point of the loop, is the engine's. Mod 2 as a square drives Morph and, at -0.8, its own
// Depth; the engine settles that loop through the pre-roll, so the file must too, from its first point. Key Glide is
// off (the file leaves the pitches' smoothing out), and the point at each square edge, where the engine's 2.2 ms
// smoothing is mid-step, is skipped.
TEST_CASE("The dragged MIDI file plays a modulator's feedback as the engine does, from the first point",
          "[plugin][mpe-export]") {
    tg::RenderRequest r;
    r.bpm = 120.0;
    r.sampleRate = 48000.0;
    r.oversampling = 2;
    r.params.set(tg::ParamId::mode, 1.0f); // Copedent
    r.params.set(tg::ParamId::morphAuto, 0.0f);
    r.params.set(tg::ParamId::morph, 0.0f);
    r.params.set(tg::ParamId::glideMs, 0.0f);
    r.params.set(tg::ParamId::mod2Shape, 4.0f); // Square
    r.routes = {};
    r.routes[0] = tg::makeRoute(tg::ModSource::mod2, tg::ParamId::morph, 1.0f, tg::unipolarMap());
    r.routes[1] = tg::makeRoute(tg::ModSource::mod2, tg::ParamId::mod2Depth, -0.8f);

    // The file: each voice's pitch at every point it was sampled (the bend held between changes).
    const auto bytes = tg::exportMpeSmf(r.params, r.routes, r.curves, r.matrix, r.note, r.bpm, r.sampleRate);
    juce::MemoryInputStream input(bytes.data(), bytes.size(), false);
    juce::MidiFile file;
    REQUIRE(file.readFrom(input, false));
    const double range = tg::kMpeRanges[static_cast<std::size_t>(r.params.choice(tg::ParamId::mpeRange))];
    std::array<int, tg::kVoiceCount> base{};
    std::array<std::vector<std::pair<double, double>>, tg::kVoiceCount> bends; // (tick, semitones) per voice
    for (int v = 0; v < tg::kVoiceCount; ++v)
        for (const auto* event : *file.getTrack(v + 1)) {
            if (event->message.isNoteOn())
                base[static_cast<std::size_t>(v)] = event->message.getNoteNumber();
            else if (event->message.isPitchWheel())
                bends[static_cast<std::size_t>(v)].emplace_back(
                    event->message.getTimeStamp(), (event->message.getPitchWheelValue() - 8192) / 8191.0 * range);
        }
    const auto fileAt = [&](int v, double tick) {
        double st = 0.0;
        for (const auto& [t, value] : bends[static_cast<std::size_t>(v)])
            if (t <= tick + 1.0e-9)
                st = value;
        return base[static_cast<std::size_t>(v)] + st;
    };

    // The engine, driven as renderOfflineLoop drives it, read at each point the file samples (60 ticks at 960 PPQ).
    auto engine = std::make_unique<tg::Engine>();
    constexpr int kBlock = 32; // one control tick per block, so a point is read within a tick of where it falls
    engine->prepare(r.sampleRate, kBlock, r.oversampling);
    engine->setModCurves(r.curves);
    engine->setRoutes(r.routes);
    engine->setSceneMatrix(r.matrix);
    engine->noteOn(r.note, tg::kShownVelocity);
    std::vector<float> l(kBlock), rr(kBlock);
    const double secondsPerBeat = 60.0 / r.bpm;
    const double loopBeats = tg::manifold::loopBeats(r.params);
    double ppq = -4.0; // the bounce's pre-roll
    double worst = 0.0;
    int compared = 0;
    std::array<double, tg::kVoiceCount> previousEngine{}, previousFile{};
    bool first = true;
    for (double next = 0.0; next < loopBeats - 1.0e-9; next += 60.0 / 960.0) {
        while (ppq + static_cast<double>(kBlock) / r.sampleRate / secondsPerBeat <= next + 1.0e-12) {
            tg::Transport t{r.bpm, ppq, true};
            engine->process(r.params, t, l.data(), rr.data(), kBlock, nullptr);
            ppq += static_cast<double>(kBlock) / r.sampleRate / secondsPerBeat;
        }
        // A square edge lands within a tick of a point: skip the point where either side has just stepped.
        bool edge = false;
        std::array<double, tg::kVoiceCount> nowEngine{}, nowFile{};
        for (int v = 0; v < tg::kVoiceCount; ++v) {
            const auto vi = static_cast<std::size_t>(v);
            nowEngine[vi] = static_cast<double>(engine->telemetry().voicePitches[vi]);
            nowFile[vi] = fileAt(v, next * 960.0);
            if (!first && (std::abs(nowEngine[vi] - previousEngine[vi]) > 0.25 ||
                           std::abs(nowFile[vi] - previousFile[vi]) > 0.25))
                edge = true;
        }
        previousEngine = nowEngine;
        previousFile = nowFile;
        // The square steps at the loop's start too (host beat 0): the first point is an edge with nothing before it.
        if (first || edge) {
            first = false;
            continue;
        }
        for (int v = 0; v < tg::kVoiceCount; ++v)
            worst = std::max(worst,
                             std::abs(nowEngine[static_cast<std::size_t>(v)] - nowFile[static_cast<std::size_t>(v)]));
        ++compared;
    }
    std::printf("mpe-export feedback  %d points x 5 voices, worst %.4f st\n", compared, worst);
    CHECK(compared > 200);
    // A bend moves in steps of range/8191 and is sent only when it moves 4 of them (0.023 st at 48 st); the engine's
    // 2.2 ms pitch smoothing and a block's step add a little more.
    CHECK(worst < 0.06);
}

TEST_CASE("torus-glide renders a mono host block beyond the prepared size", "[plugin][oversized]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    auto layout = proc.getBusesLayout();
    layout.outputBuses.set(0, juce::AudioChannelSet::mono());
    REQUIRE(proc.setBusesLayout(layout));
    proc.prepareToPlay(48000, 64);
    juce::AudioBuffer<float> audio(1, 8192);
    audio.clear();
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 36, 0.95f), 4096);
    midi.addEvent(juce::MidiMessage::noteOff(1, 36), 7800);
    proc.processBlock(audio, midi);
    CHECK(audio.getMagnitude(4096, 4096) > 0.001f);
}

TEST_CASE("torus-glide renders its longest release inside the reported host tail", "[plugin][tail]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    constexpr int rate = 22050, block = 256;
    proc.setRateAndBufferSizeDetails(rate, block);
    proc.prepareToPlay(rate, block);
    proc.state.getParameter("releaseMs")->setValueNotifyingHost(1.0f);
    juce::AudioBuffer<float> audio(2, block);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 36, 0.95f), 0);
    for (int i = 0; i < 40; ++i) {
        audio.clear();
        proc.processBlock(audio, midi);
        midi.clear();
    }
    midi.addEvent(juce::MidiMessage::noteOff(1, 36), 0);
    const int end = static_cast<int>(std::ceil(proc.getTailLengthSeconds() * rate));
    REQUIRE(end < rate * 60);
    float peakAfter = 0.0f, peakBefore = 0.0f;
    for (int start = 0; start < end + 2 * block; start += block) {
        audio.clear();
        proc.processBlock(audio, midi);
        midi.clear();
        if (start == 0)
            peakBefore = audio.getMagnitude(0, block);
        const int from = std::clamp(end - start, 0, block);
        if (from < block)
            peakAfter = std::max(peakAfter, audio.getMagnitude(from, block - from));
    }
    REQUIRE(peakBefore > 0.01f);
    CHECK(peakAfter < 1.0e-6f);
}

TEST_CASE("The reported tail covers the longest release a route can reach", "[plugin][tail]") {
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    proc.state.getParameter("releaseMs")->setValueNotifyingHost(0.0f);
    auto routes = proc.routes();
    routes = {};
    proc.setRoutes(routes);
    const double unrouted = proc.getTailLengthSeconds();
    routes[0] = tg::makeRoute(tg::ModSource::macro1, tg::ParamId::releaseMs, 1.0f);
    proc.setRoutes(routes);
    // Two octaves of Release: four times as long.
    CHECK(proc.getTailLengthSeconds() - unrouted ==
          Approx(-std::log(tg::Engine::kSilentEnvelope) * 3.0 * tg::manifold::releaseTau(100.0)).epsilon(1e-6));
}

TEST_CASE("torus-glide keeps its MPE output flowing through a large host block", "[plugin][mpe]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    constexpr int block = 8192;
    proc.setRateAndBufferSizeDetails(48000.0, block);
    proc.prepareToPlay(48000.0, block);
    proc.state.getParameter("mpeOut")->setValueNotifyingHost(1.0f);
    auto* mode = proc.state.getParameter("mode");
    mode->setValueNotifyingHost(mode->convertTo0to1(0.0f));
    // A half-bar Spiral bends every voice at nearly every MPE update.
    auto* loopBars = proc.state.getParameter("loopBars");
    loopBars->setValueNotifyingHost(loopBars->convertTo0to1(0.0f));

    juce::AudioBuffer<float> audio(2, block);
    audio.clear();
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 41, 0.9f), 0);
    proc.processBlock(audio, midi);

    int noteOns = 0, lateBends = 0;
    for (const auto event : midi) {
        const auto message = event.getMessage();
        if (message.isNoteOn())
            ++noteOns;
        if (message.isPitchWheel() && event.samplePosition >= block * 3 / 4)
            ++lateBends;
    }
    CHECK(noteOns == tg::kVoiceCount);
    CHECK(lateBends >= tg::kVoiceCount);
}

TEST_CASE("Every note torus-glide sent by MPE Out gets its note-off, however the host cuts it short", "[plugin][mpe]") {
    juce::ScopedJuceInitialiser_GUI gui;
    constexpr int block = 256;
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    proc.prepareToPlay(48000.0, block);
    proc.state.getParameter("mpeOut")->setValueNotifyingHost(1.0f);
    juce::AudioBuffer<float> audio(2, block);
    juce::MidiBuffer midi;
    using Notes = std::set<std::pair<int, int>>;
    const auto take = [&midi](bool on) {
        Notes notes;
        for (const auto event : midi)
            if (const auto message = event.getMessage(); on ? message.isNoteOn() : message.isNoteOff())
                notes.emplace(message.getChannel(), message.getNoteNumber());
        midi.clear();
        return notes;
    };
    midi.addEvent(juce::MidiMessage::noteOn(1, 41, 0.9f), 0);
    proc.processBlock(audio, midi);
    const auto sent = take(true);
    REQUIRE(sent.size() == static_cast<std::size_t>(tg::kVoiceCount));

    SECTION("a reset") {
        proc.reset();
        proc.processBlock(audio, midi);
    }
    SECTION("prepared again") {
        proc.releaseResources();
        proc.prepareToPlay(44100.0, block);
        proc.processBlock(audio, midi);
    }
    SECTION("a new Quality") {
        auto* quality = proc.state.getParameter("quality");
        quality->setValueNotifyingHost(quality->getValue() < 0.5f ? 1.0f : 0.0f);
        proc.processBlock(audio, midi);
    }
    SECTION("reset while bypassed") {
        proc.reset();
        proc.processBlockBypassed(audio, midi);
    }
    SECTION("bypassed") { proc.processBlockBypassed(audio, midi); }
    CHECK(take(false) == sent);
    proc.processBlock(audio, midi);
    CHECK(take(false).empty()); // once only
}

TEST_CASE("The macros move the sound through their routes, from the host", "[plugin][macros]") {
    // A host turning a macro moves what the preset routes it to, as played (the engine's telemetry).
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    proc.prepareToPlay(48000.0, 256);
    proc.presets.load(0); // Sidewinder: Macro 1 opens the filter
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 41, 0.9f), 0);
    for (int b = 0; b < 20; ++b) {
        proc.processBlock(audio, midi);
        midi.clear();
    }
    int slot = -1;
    const auto routes = proc.routes();
    for (int i = 0; i < tg::kModSlotCount; ++i)
        if (routes[static_cast<std::size_t>(i)].source == tg::ModSource::macro1 &&
            routes[static_cast<std::size_t>(i)].dest == *tg::modDestFor(tg::ParamId::filterHz))
            slot = i;
    REQUIRE(slot >= 0);
    CHECK(proc.telemetry.read().route[static_cast<std::size_t>(slot)] == 0.0f);
    proc.state.getParameter("macro1")->setValueNotifyingHost(1.0f);
    for (int b = 0; b < 4; ++b)
        proc.processBlock(audio, midi);
    const auto after = proc.telemetry.read();
    CHECK(after.source[static_cast<std::size_t>(tg::ModSource::macro1)] == 1.0f);
    CHECK(after.route[static_cast<std::size_t>(slot)] == Approx(routes[static_cast<std::size_t>(slot)].amount));
}

TEST_CASE("A Torus Glide 1.0 session saved again by 2.1 to 2.2.3, its lanes kept beside Motion, opens as it was saved",
          "[plugin][recall]") {
    const auto fixture = hba::host::recallFixture("torus-glide-1.0.0.vststate");
    auto first = makeProcessor();
    hba::host::openFixture(*first, fixture);
    // A route the player added in 2.x, which converting the lanes again would replace.
    auto routes = first->routes();
    routes.back() = routes[0];
    routes.back().source = tg::ModSource::mod2;
    routes.back().amount = -0.4f;
    first->setRoutes(routes);
    const auto session = hba::host::savedWithLegacyLanes(*first, fixture);
    REQUIRE(session->getChildByAttribute("id", "lane1Target") != nullptr);

    auto reopened = makeProcessor();
    hba::host::openSession(*reopened, *session);
    const auto params = reopened->currentParams();
    // Already in today's units: not divided by 100 or turned into time constants a second time.
    CHECK(params.real(tg::ParamId::drive) == Approx(0.56f));
    CHECK(params.real(tg::ParamId::attackMs) == Approx(8.0 * tg::kAttackTimeConstants).epsilon(1e-5));
    CHECK(reopened->routes() == routes);
    CHECK(reopened->curves.get(1) == first->curves.get(1));
}

TEST_CASE("A session starts from the defaults: what it does not carry is not left from before", "[plugin][recall]") {
    auto aOwned = makeProcessor();
    auto& a = *aOwned;
    juce::MemoryBlock saved;
    a.getStateInformation(saved);
    // The session without macro 1, Mod 2's speed, the routes, the macros' names and the modulators' curves.
    auto xml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize()));
    REQUIRE(xml != nullptr);
    for (const char* id : {"macro1", "mod2Speed"})
        if (auto* param = xml->getChildByAttribute("id", id))
            xml->removeChildElement(param, true);
    xml->removeAttribute("modMatrix");
    xml->removeAttribute("macroNames");
    if (auto* curves = xml->getChildByName("TorusGlideModCurves"))
        xml->removeChildElement(curves, true);
    juce::MemoryBlock partial;
    juce::AudioProcessor::copyXmlToBinary(*xml, partial);

    auto bOwned = makeProcessor();
    auto& b = *bOwned;
    b.state.getParameter("macro1")->setValueNotifyingHost(0.7f);
    auto* speed = b.state.getParameter("mod2Speed");
    speed->setValueNotifyingHost(speed->convertTo0to1(3.0f));
    tg::ModRoutes routes{};
    routes[5] = tg::makeRoute(tg::ModSource::padX, tg::ParamId::space, 0.5f);
    b.setRoutes(routes);
    b.curves.set(0, hba::dsp::curves::square());
    b.setStateInformation(partial.getData(), static_cast<int>(partial.getSize()));

    CHECK(b.currentParams().real(tg::ParamId::macro1) == 0.0f);
    CHECK(b.currentParams().real(tg::ParamId::mod2Speed) == Approx(1.0f));
    CHECK(b.routes() == tg::defaultRoutes());
    CHECK(b.macroNames() == tg::defaultMacroNames());
    CHECK(b.curves.get(0) == tg::defaultModCurves()[0]);
    // What it carried, it restores.
    CHECK(b.currentParams().real(tg::ParamId::filterHz) == Approx(a.currentParams().real(tg::ParamId::filterHz)));
}

TEST_CASE("The meter covers the whole host block, however MIDI splits it", "[plugin][meter]") {
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    constexpr int block = 2048;
    proc.prepareToPlay(48000.0, block);
    juce::AudioBuffer<float> audio(2, block);
    juce::MidiBuffer midi;
    // The note starts at sample 300; a controller at sample 1900 splits off a short, quiet last slice.
    midi.addEvent(juce::MidiMessage::noteOn(1, 41, 0.9f), 300);
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 7, 100), 1900);
    audio.clear();
    proc.processBlock(audio, midi);
    const auto meter = proc.telemetry.read();
    CHECK(meter.peakL == Approx(audio.getMagnitude(0, 0, block)).epsilon(1e-6));
    CHECK(meter.peakR == Approx(audio.getMagnitude(1, 0, block)).epsilon(1e-6));
    double squares = 0.0;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < block; ++i)
            squares += 0.5 * static_cast<double>(audio.getSample(ch, i)) * static_cast<double>(audio.getSample(ch, i));
    CHECK(meter.rmsLevel == Approx(std::sqrt(squares / block)).epsilon(1e-3));
}

namespace {
// Frames of the editor until the resample is in `want` (or about twenty seconds pass), `each` before every one.
template <typename Each> bool resampleReaches(tg::PluginModel& model, tg::ui::ResampleState want, Each&& each) {
    for (int frame = 0; frame < 4000; ++frame) {
        each(frame);
        model.refreshVisuals();
        if (model.resampleState() == want)
            return true;
        juce::Thread::sleep(5);
    }
    return false;
}
} // namespace

TEST_CASE("Automation never cancels the resample; a change that holds makes it stale", "[plugin][export]") {
    using tg::ui::ResampleState;
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
                            .getChildFile("tg-resamples-" + juce::Uuid().toString());
    REQUIRE(folder.createDirectory());
    {
        auto procOwned = makeProcessor();
        auto& proc = *procOwned;
        proc.prepareToPlay(48000.0, 512);
        proc.resampler.setDirectory(folder);
        proc.state.getParameter("loopBars")->setValueNotifyingHost(0.0f); // half a bar: a short render
        tg::PluginModel model(proc);
        auto* drive = proc.state.getParameter("drive");

        // Drive automated every frame while the loop renders: the render still finishes.
        model.startResample();
        CHECK(resampleReaches(model, ResampleState::ready, [drive](int frame) {
            drive->setValueNotifyingHost(0.3f + 0.002f * static_cast<float>(frame % 50));
        }));
        // Once it holds still, what was rendered is not what is set: stale.
        drive->setValueNotifyingHost(0.9f);
        model.refreshVisuals();
        CHECK(model.resampleState() == ResampleState::ready); // not at once: it may still be moving
        juce::Thread::sleep(static_cast<int>(tg::PluginModel::kExportSettleMs) + 50);
        CHECK(resampleReaches(model, ResampleState::idle, [](int) {}));
    }
    folder.deleteRecursively();
}

TEST_CASE("A loop bounced at another tempo or sample rate is not dragged out, and keeps its note while others play",
          "[plugin][export]") {
    using tg::ui::ResampleState;
    struct Host final : juce::AudioPlayHead {
        double bpm = 172.0;
        juce::Optional<PositionInfo> getPosition() const override {
            PositionInfo info;
            info.setBpm(bpm);
            info.setPpqPosition(0.0);
            return info;
        }
    } host;
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
                            .getChildFile("tg-resamples-" + juce::Uuid().toString());
    REQUIRE(folder.createDirectory());
    {
        auto procOwned = makeProcessor();
        auto& proc = *procOwned;
        proc.setPlayHead(&host);
        double rate = 48000.0;
        const auto prepare = [&] {
            proc.setRateAndBufferSizeDetails(rate, 512);
            proc.prepareToPlay(rate, 512);
        };
        prepare();
        proc.resampler.setDirectory(folder);
        proc.state.getParameter("loopBars")->setValueNotifyingHost(0.0f); // half a bar
        tg::PluginModel model(proc);
        const auto play = [&](int note) {
            for (const auto& message :
                 {juce::MidiMessage::noteOn(1, note, 0.95f), juce::MidiMessage::noteOff(1, note)}) {
                juce::AudioBuffer<float> audio(2, 512);
                juce::MidiBuffer midi;
                midi.addEvent(message, 0);
                proc.processBlock(audio, midi);
            }
        };
        // The loop made now lasts half a bar at the host's tempo and rate.
        const auto offered = [&](int note) {
            play(note);
            model.startResample();
            REQUIRE(resampleReaches(model, ResampleState::ready, [](int) {}));
            const auto wav = hba::core::readWav(proc.resampler.file().getFullPathName().toStdString());
            REQUIRE(wav);
            CHECK(wav->sampleRate == static_cast<int>(rate));
            CHECK(std::abs(static_cast<double>(wav->interleaved.size() / 2) - 120.0 / host.bpm * rate) <= 1.0);
        };
        // Whether the loop is still on offer once what is set now has held for twice as long as makes one stale.
        const auto kept = [&](int note) {
            const double until = juce::Time::getMillisecondCounterHiRes() + 2.0 * tg::PluginModel::kExportSettleMs;
            while (juce::Time::getMillisecondCounterHiRes() < until) {
                play(note);
                model.refreshVisuals();
                juce::Thread::sleep(5);
            }
            return model.resampleState() == ResampleState::ready;
        };
        offered(41);
        CHECK(kept(53));
        CHECK(model.resampleNote() == 41);
        host.bpm = 120.0;
        CHECK_FALSE(kept(53));
        offered(53);
        rate = 96000.0;
        prepare();
        CHECK_FALSE(kept(53));
        offered(53);
        CHECK(kept(41));
        CHECK(model.resampleNote() == 53);
    }
    folder.deleteRecursively();
}

TEST_CASE("Dragging a loop whose file is gone bounces it again", "[plugin][export]") {
    using tg::ui::ResampleState;
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
                            .getChildFile("tg-resamples-" + juce::Uuid().toString());
    REQUIRE(folder.createDirectory());
    {
        auto proc = makeProcessor();
        proc->prepareToPlay(48000.0, 512);
        proc->resampler.setDirectory(folder);
        proc->state.getParameter("loopBars")->setValueNotifyingHost(0.0f); // half a bar
        tg::PluginModel model(*proc);
        model.startResample();
        REQUIRE(resampleReaches(model, ResampleState::ready, [](int) {}));
        REQUIRE(proc->resampler.file().deleteFile());
        {
            const hba::host::PendingWav pending(proc->resampler);
            model.dragResampledWav();
            CHECK(model.resampleState() == ResampleState::rendering);
        }
        REQUIRE(resampleReaches(model, ResampleState::ready, [](int) {}));
        CHECK(proc->resampler.file().existsAsFile());
    }
    folder.deleteRecursively();
}

TEST_CASE("A library print is drawn again when a route's second source changes", "[plugin][presets]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto owner = makeProcessor();
    auto& proc = *owner;
    tg::PluginModel model(proc);
    std::uint64_t before = 0, after = 0;
    std::function<std::array<float, 24>()> job;
    REQUIRE(model.presetPrint(0, before, job));
    auto& presets = const_cast<std::vector<tg::PresetData>&>(proc.presets.all()); // the processor's own, not const
    presets[0].routes[0].via = tg::ModSource::macro2;
    REQUIRE(model.presetPrint(0, after, job));
    CHECK(after != before);
}

TEST_CASE("Torus Glide bounces at its on-render Quality and plays live as before", "[plugin][render-quality]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    // The spiral never holds a pitch, so the copedent's unison scene: pure sines on the note and its octave, nothing
    // moving them, driven hard through Digital Wrap. Only the oversampled shaper makes partials, so what is off the
    // note's harmonics is the shaper folding. (The saw timbres fold at the host rate before the shaper, the same at
    // every step.)
    hba::host::BounceSetup setup;
    setup.note = 88;
    setup.patch = [](juce::AudioProcessor& p) {
        using hba::host::setParameter;
        setParameter(p, "mode", 1.0f);        // Copedent
        setParameter(p, "voicingPack", 1.0f); // Unison Bloom: its first scene is the root and four octaves above
        setParameter(p, "timbre", 1.0f);      // Pure Sine
        setParameter(p, "driveModel", 8.0f);  // Digital Wrap
        for (const auto* id : {"morph", "morphAuto", "gravity", "stagger", "detune", "width", "space", "subAnchor",
                               "glideMs", "filterRes", "mod1On", "mod2On", "mod3On", "mod4On"})
            setParameter(p, id, 0.0f);
        setParameter(p, "filterHz", 18000.0f);
        setParameter(p, "drive", 1.0f);
    };
    const double f0 = 440.0 * std::pow(2.0, (setup.note - 69) / 12.0);
    const auto make = [] { return std::make_unique<tg::PluginProcessor>(); };
    const auto found = hba::host::compareRenderQuality(make, setup, 2, f0);
    INFO("folded partials: live 2x " << found.liveFoldDb << " dB, bounced 8x " << found.bounceFoldDb << " dB");
    CHECK(found.finite);
    CHECK(found.liveUntouched);
    CHECK(found.asLiveBouncesLive);
    CHECK(found.bounceIsThatStep);
    CHECK(found.switchesBack);
    CHECK(found.bounceFoldDb < found.liveFoldDb - 10.0);

    const auto session = hba::host::checkRenderQualitySession(make, 2);
    CHECK(session.restored == 2);
    CHECK(session.oldSession == hba::core::kRenderAsLive);
}

TEST_CASE("MPE In recalls the lower zone and sends only the played lanes", "[plugin][mpe-input]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto owner = makeProcessor();
    auto& proc = *owner;
    proc.setRateAndBufferSizeDetails(48000, 2048);
    proc.prepareToPlay(48000, 2048);
    juce::MemoryBlock original;
    proc.getStateInformation(original);
    REQUIRE(proc.supportsMPE());
    REQUIRE_FALSE(proc.mpe.on());
    proc.mpe.set(true);
    proc.presets.load(14);
    REQUIRE(proc.mpe.on());
    proc.state.getParameter("mpeOut")->setValueNotifyingHost(1);
    proc.state.getParameter("mode")->setValueNotifyingHost(0);
    juce::MemoryBlock session;
    proc.getStateInformation(session);
    proc.mpe.set(false);
    proc.setStateInformation(session.getData(), static_cast<int>(session.getSize()));
    REQUIRE(proc.mpe.on());
    juce::AudioBuffer<float> buffer(2, 2048);
    juce::MidiBuffer midi;
    using M = juce::MidiMessage;
    midi.addEvent(M::pitchWheel(2, 10240), 0);
    midi.addEvent(M::noteOn(2, 41, 0.8f), 17);
    midi.addEvent(M::noteOn(3, 41, 0.8f), 17);
    midi.addEvent(M::channelPressureChange(3, 127), 32);
    midi.addEvent(M::controllerEvent(2, 74, 127), 100);
    midi.addEvent(M::pitchWheel(1, 16383), 128);
    proc.processBlock(buffer, midi);
    auto s = proc.telemetry.read();
    REQUIRE(s.memberPerformance);
    CHECK(s.voicePitches[0] - s.voicePitches[1] == Approx(12).margin(0.01));
    CHECK(s.voicePitches[1] > 42.8f);
    CHECK(s.memberPressure[0] == 0);
    CHECK(s.memberPressure[1] > 0.98f);
    CHECK(s.memberSlide[0] > 0.98f);
    CHECK(s.memberSlide[1] == 0);
    int strikes = 0;
    bool pressed = false, slid = false;
    for (auto event : midi) {
        const auto m = event.getMessage();
        if (m.isNoteOn()) {
            ++strikes;
            CHECK(event.samplePosition == 17);
        }
        if (m.isChannelPressure() && m.getChannel() == 3 && m.getChannelPressureValue() > 120)
            pressed = true;
        if (m.isControllerOfType(74) && m.getChannel() == 2 && m.getControllerValue() > 120)
            slid = true;
    }
    CHECK(strikes == 2);
    CHECK(pressed);
    CHECK(slid);
    midi.clear();
    midi.addEvent(M::allNotesOff(2), 0);
    midi.addEvent(M::controllerEvent(3, 121, 0), 0);
    proc.processBlock(buffer, midi);
    s = proc.telemetry.read();
    CHECK(s.memberChannels[0] == 0);
    CHECK(s.memberChannels[1] == 3);
    CHECK(s.memberPressure[1] < 0.001f);
    bool released = false;
    for (auto event : midi)
        if (event.getMessage().isNoteOff()) {
            CHECK(event.getMessage().getChannel() == 2);
            released = true;
        }
    CHECK(released);
    proc.setStateInformation(original.getData(), static_cast<int>(original.getSize()));
    CHECK_FALSE(proc.mpe.on());
}

TEST_CASE("A held touch chord plays through a host's reset and a new prepare, and ends when it is let go",
          "[plugin][touch]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto proc = std::make_unique<tg::PluginProcessor>();
    tg::PluginModel model(*proc);
    CHECK(hba::host::heldTouchFaults(*proc, [&](bool on) { model.setAudition(on); }) == "");
}

TEST_CASE("One pitch stays down until both ordinary MIDI channels release it", "[plugin][two-channels]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    REQUIRE_FALSE(proc->mpe.on());
    juce::AudioBuffer<float> audio(2, 256);
    const auto held = [&](const juce::MidiMessage& message) {
        juce::MidiBuffer midi;
        midi.addEvent(message, 0);
        audio.clear();
        proc->processBlock(audio, midi);
        return proc->telemetry.read().heldNoteCount == 1;
    };
    for (int first : {1, 16}) {
        CHECK(held(juce::MidiMessage::noteOn(1, 60, 0.8f)));
        CHECK(held(juce::MidiMessage::noteOn(16, 60, 0.8f)));
        CHECK(held(juce::MidiMessage::noteOff(first, 60)));
        CHECK_FALSE(held(juce::MidiMessage::noteOff(17 - first, 60)));
    }
    CHECK(held(juce::MidiMessage::noteOn(2, 60, 0.8f)));
    CHECK(held(juce::MidiMessage::noteOn(2, 60, 0.8f)));
    CHECK_FALSE(held(juce::MidiMessage::noteOff(2, 60)));
}
