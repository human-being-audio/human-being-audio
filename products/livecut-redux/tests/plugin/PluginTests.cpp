// SPDX-License-Identifier: GPL-3.0-or-later
// The plug-in as a host and the editor see it: its parameters through JUCE, its text, presets, session state,
// undo, Play's gate, the MIDI sources, the latency it reports and the telemetry it publishes.
#include "OfflineRender.h"
#include "PluginModel.h"
#include "PluginProcessor.h"
#include <hba/host/editor_scale.h>
#include <hba/host/mutate_probe.h>
#include "engine/AllocationCounter.h"

#include <hba/host/parameters.h>
#include <lc/modulation.h>
#include <lc/preset.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <vector>

namespace {
using P = lc::ParamId;

std::unique_ptr<LivecutAudioProcessor> makeProcessor() { return std::make_unique<LivecutAudioProcessor>(); }

juce::RangedAudioParameter* hostParam(LivecutAudioProcessor& processor, P id) {
    return processor.getParameterState().getParameter(hba::host::toJuce(lc::spec(id).key));
}

void setParam(LivecutAudioProcessor& processor, P id, float real) {
    auto* p = hostParam(processor, id);
    REQUIRE(p != nullptr);
    p->setValueNotifyingHost(p->convertTo0to1(real));
}

float value(LivecutAudioProcessor& processor, P id) {
    return processor.getParameterState().getRawParameterValue(hba::host::toJuce(lc::spec(id).key))->load();
}

// Every parameter at its default, the routes empty: the engine's own behaviour, as a test needs it.
void useDefaults(LivecutAudioProcessor& processor) {
    lc::PresetData plain;
    plain.name = "Plain";
    plain.routes = {};
    processor.presets.apply(plain);
}

// Cuts that can't pass for the input: each at half gain, pitched between a fifth down and a major sixth up.
void useAudibleCuts(LivecutAudioProcessor& processor) {
    setParam(processor, P::ampMin, 0.5f);
    setParam(processor, P::ampMax, 0.5f);
    setParam(processor, P::pitchMin, -700.0f);
    setParam(processor, P::pitchMax, 900.0f);
}

struct Head final : juce::AudioPlayHead {
    juce::Optional<PositionInfo> getPosition() const override { return info; }
    void at(double ppq, double bpm = 120.0, bool playing = true) {
        info.setIsPlaying(playing);
        info.setBpm(bpm);
        info.setTimeSignature(TimeSignature{4, 4});
        info.setPpqPosition(ppq);
        info.setPpqPositionOfLastBarStart(std::floor(ppq / 4.0) * 4.0);
        info.setBarCount(static_cast<std::int64_t>(std::floor(ppq / 4.0)));
    }
    PositionInfo info;
};

// A host running at `bpm` from bar 0: blocks of `block` frames of a test tone.
struct Session {
    explicit Session(int block = 256, double rate = 48000.0, double tempo = 120.0)
        : processor(makeProcessor()), blockSize(block), sampleRate(rate), bpm(tempo) {}

    void prepare() {
        processor->setPlayHead(&head);
        processor->prepareToPlay(sampleRate, blockSize);
    }
    float input(std::int64_t at, int channel) const {
        return 0.3f * std::sin(0.031f * static_cast<float>(at) + static_cast<float>(channel));
    }
    // Plays `frames`, the MIDI in `midi` sent with the first block. Returns the output.
    std::vector<float> play(std::int64_t frames, juce::MidiBuffer midi = {}, bool running = true) {
        std::vector<float> out;
        juce::AudioBuffer<float> buffer(2, blockSize);
        for (std::int64_t done = 0; done < frames; done += blockSize) {
            for (int s = 0; s < blockSize; ++s)
                for (int c = 0; c < 2; ++c)
                    buffer.setSample(c, s, input(frame + s, c));
            head.at(ppq, bpm, running);
            processor->processBlock(buffer, midi);
            midi.clear();
            for (int s = 0; s < blockSize; ++s)
                out.push_back(buffer.getSample(0, s));
            frame += blockSize;
            if (running)
                ppq += blockSize * bpm / 60.0 / sampleRate;
        }
        return out;
    }
    double framesPerBeat() const { return 60.0 / bpm * sampleRate; }

    std::unique_ptr<LivecutAudioProcessor> processor;
    Head head;
    int blockSize;
    double sampleRate, bpm;
    double ppq = 0.0;
    std::int64_t frame = 0;
};

juce::MidiBuffer message(const juce::MidiMessage& m) {
    juce::MidiBuffer midi;
    midi.addEvent(m, 0);
    return midi;
}

lc::ModRoute mappedRoute() {
    hba::dsp::MapCurve map;
    map.count = 3;
    map.points[0] = {0.0f, 0.0f, 0.0f, hba::dsp::Segment::line};
    map.points[1] = {0.4f, 0.8f, 0.3f, hba::dsp::Segment::line};
    map.points[2] = {1.0f, 1.0f, 0.0f, hba::dsp::Segment::line};
    return lc::makeRoute(lc::ModSource::macro3, P::stutter, 0.6f, map);
}
} // namespace

TEST_CASE("A host sees musical controls, the eight macros first", "[plugin][parameters]") {
    const auto wrapper = GENERATE(juce::AudioProcessor::wrapperType_VST3, juce::AudioProcessor::wrapperType_AAX);
    juce::AudioProcessor::setTypeOfNextNewPlugin(wrapper);
    const juce::ScopeGuard reset{
        [] { juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined); }};
    auto processor = makeProcessor();
    std::set<juce::String> names;
    const auto& parameters = processor->getParameters();
    REQUIRE(parameters.size() == static_cast<int>(lc::kParamCount) + hba::core::kDepthSlots);
    int automatable = 0;
    for (int i = 0; i < static_cast<int>(lc::kParamCount); ++i) {
        auto* p = dynamic_cast<juce::RangedAudioParameter*>(parameters[i]);
        REQUIRE(p != nullptr);
        if (wrapper == juce::AudioProcessor::wrapperType_AAX) {
            const auto name = p->getName(31);
            INFO(name);
            CHECK(names.insert(name).second);
        } else {
            CHECK(p->getName(128).toStdString() == lc::kParamSpecs[static_cast<std::size_t>(i)].name);
        }
        INFO(p->getParameterID());
        CHECK(p->getParameterID() == hba::host::toJuce(lc::kParamSpecs[static_cast<std::size_t>(i)].key));
        CHECK(p->isAutomatable() == lc::kParamSpecs[static_cast<std::size_t>(i)].automatable);
        automatable += p->isAutomatable() ? 1 : 0;
    }
    CHECK(automatable == lc::kAutomatableCount);
    for (int k = 0; k < lc::kMacroCount; ++k) {
        CHECK(lc::modSourceInfo(lc::macroSource(k)).name == "Macro " + std::to_string(k + 1));
        CHECK(lc::macroParam(k) == static_cast<P>(k));
    }
}

TEST_CASE("Every parameter's text reads back as its value through the host", "[plugin][parameters]") {
    auto processor = makeProcessor();
    for (std::size_t i = 0; i < lc::kParamCount; ++i) {
        const auto& s = lc::kParamSpecs[i];
        auto* p = hostParam(*processor, s.id);
        REQUIRE(p != nullptr);
        for (const float norm : {0.0f, 0.13f, 0.5f, 0.77f, 1.0f}) {
            const auto real = p->convertFrom0to1(norm);
            const auto text = p->getText(p->convertTo0to1(real), 64);
            INFO(s.key << " at " << real << " reads \"" << text << "\"");
            CHECK(text.toStdString() == lc::formatValue(s, real));
        }
    }
    // Typed in the shared forms.
    auto* cutoff = hostParam(*processor, P::filterCutoff);
    CHECK(cutoff->convertFrom0to1(cutoff->getValueForText("2.4k")) == Catch::Approx(2400.0f));
    auto* output = hostParam(*processor, P::output);
    CHECK(output->convertFrom0to1(output->getValueForText("-3 dB")) == Catch::Approx(-3.0f));
}

TEST_CASE("A value set through the host is the value that plays", "[plugin][parameters]") {
    // Float's log and pow round trip through the host's 0..1 must not move a preset's value.
    auto processor = makeProcessor();
    for (const auto& [id, real] : std::vector<std::pair<P, float>>{{P::impactDecay, 80.0f},
                                                                   {P::shiftHz, 185.0f},
                                                                   {P::shiftHz, 100.0f},
                                                                   {P::filterCutoff, 4200.0f},
                                                                   {P::declick, 2.5f},
                                                                   {P::panMin, -0.2f},
                                                                   {P::rateMin, 4200.0f}}) {
        setParam(*processor, id, real);
        INFO(lc::spec(id).key);
        CHECK(value(*processor, id) == real);
        CHECK(processor->currentParams()[id] == real);
    }
}

TEST_CASE("Every factory preset parses, loads and plays", "[plugin][presets]") {
    const juce::ScopedJuceInitialiser_GUI gui; // a program change applies Studio and Spectral on the message thread
    auto processor = makeProcessor();
    const auto& bank = processor->presets.all();
    REQUIRE(bank.size() == 100);
    CHECK(processor->getNumPrograms() == 100);
    processor->setNonRealtime(true);
    processor->prepareToPlay(48000.0, 256);
    Head head;
    processor->setPlayHead(&head);
    juce::MidiBuffer midi;
    int studio = 0, spectral = 0;
    // The host's programs keep presets/programs.txt's order, which a rename does not move; the browser sorts by name.
    std::set<std::string> programmed;
    for (int i = 0; i < processor->getNumPrograms(); ++i) {
        const auto name = processor->getProgramName(i).toStdString();
        INFO(name);
        const auto found = std::ranges::find(bank, name, &lc::PresetData::name);
        REQUIRE(found != bank.end());
        const auto& preset = *found;
        programmed.insert(name);
        // Stopped, so the preset's Mode and Spectral apply as it loads.
        juce::AudioBuffer<float> stopped(2, 256);
        stopped.clear();
        head.at(0.0, 140.0, false);
        processor->processBlock(stopped, midi);
        processor->setCurrentProgram(i);
        CHECK(processor->activeMode() == static_cast<livecut::ProcessingMode>(preset.params.choice(P::mode)));
        CHECK(processor->activeSpectral() == preset.params.flag(P::spectral));
        studio += processor->activeMode() == livecut::ProcessingMode::studio ? 1 : 0;
        spectral += processor->activeSpectral() ? 1 : 0;
        CHECK(processor->presets.currentName() == preset.name);
        for (const auto& s : lc::kParamSpecs)
            if (lc::presetCarries(s.id))
                CHECK(processor->currentParams()[s.id] == preset.params[s.id]);
        constexpr std::array<float, lc::kMacroCount> phraseMacros{.50f, .72f, .59f, .79f};
        for (int k = 0; k < lc::kMacroCount; ++k) {
            const auto expected = preset.name == "Phrase Player" ? phraseMacros[static_cast<std::size_t>(k)] : 0.f;
            if (preset.name != "Phrase Player" && preset.params.choice(P::gesture) != 0 && k < 4) {
                CHECK(processor->currentParams()[lc::macroParam(k)] > 0.f);
                continue;
            }
            CHECK(preset.params[lc::macroParam(k)] == expected);
        }
        juce::AudioBuffer<float> buffer(2, 256);
        for (int s = 0; s < 256; ++s) {
            buffer.setSample(0, s, 0.4f * std::sin(0.08f * static_cast<float>(s)));
            buffer.setSample(1, s, -0.4f * std::sin(0.08f * static_cast<float>(s)));
        }
        head.at(static_cast<double>(i) * 0.25, 140.0);
        processor->processBlock(buffer, midi);
        for (int c = 0; c < 2; ++c)
            for (int s = 0; s < 256; ++s)
                REQUIRE(std::isfinite(buffer.getSample(c, s)));
    }
    CHECK(programmed.size() == bank.size());
    CHECK(studio == 1);
    CHECK(spectral == 1);
    CHECK(bank.front().category == "Manual");
    CHECK(std::ranges::count_if(bank, [](const auto& patch) { return patch.params.choice(P::play) == 1; }) == 32);
    CHECK(std::ranges::count_if(bank, [](const auto& patch) { return patch.params.flag(P::padMode); }) == 39);
    CHECK(std::ranges::count_if(bank, [](const auto& patch) { return patch.params.choice(P::gesture) != 0; }) == 17);
    CHECK(bank[0].name == "First Response");
    CHECK(bank[1].name == "Cut Breaks");
    CHECK(bank[2].name == "Phrase Player");
    for (std::size_t i = 1; i < bank.size(); ++i)
        CHECK_FALSE((bank[i].params.flag(P::padMode) && bank[i - 1].params.flag(P::padMode)));
}

TEST_CASE("An import asks the reader the player's folder is listed with, so another product's preset is never taken",
          "[plugin][presets]") {
    auto processor = makeProcessor();
    const auto& reads = processor->programs.bank().reads;
    REQUIRE(reads);
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
                            .getChildFile("lc-import-" + juce::String(juce::Random::getSystemRandom().nextInt64()));
    REQUIRE(folder.createDirectory());
    const auto path = [&](const char* name) {
        return hba::host::utf8Path(folder.getChildFile(name).getFullPathName().toStdString());
    };
    // A Pole Field preset says version 2, no newer than Livecut Redux's own, but its format is Pole Field's.
    REQUIRE(hba::product::presetVersion >= 2);
    REQUIRE(folder.getChildFile("acid-hollow.json")
                .replaceWithText(R"({"format": "pole-field-preset", "version": 2, "name": "Acid Hollow", )"
                                 R"("category": "Neuro", "params": {"drive": 0.46}})"));
    const auto foreign = hba::host::readPresetImport(path("acid-hollow.json"), hba::product::presetVersion, reads);
    CHECK(foreign.result.status == hba::host::PresetFileStatus::notPreset);
    CHECK(foreign.text.empty());
    // One of its own, as it saves them, is taken.
    REQUIRE(
        folder.getChildFile("mine.json").replaceWithText(lc::serialisePresetJson(processor->presets.all().front())));
    CHECK(hba::host::readPresetImport(path("mine.json"), hba::product::presetVersion, reads).result.ok());
    folder.deleteRecursively();
}

TEST_CASE("A new instance plays the First Response preset it shows", "[plugin][presets]") {
    auto processor = makeProcessor();
    CHECK(processor->presets.currentName() == "First Response");
    const auto index = processor->presets.indexOf("First Response");
    REQUIRE(index >= 0);
    const auto& preset = processor->presets.all()[static_cast<std::size_t>(index)];
    for (const auto& s : lc::kParamSpecs)
        if (lc::presetCarries(s.id))
            CHECK(processor->currentParams()[s.id] == preset.params[s.id]);
}

TEST_CASE("Session state round-trips every parameter, the routes with their maps, the curves and the names",
          "[plugin][state]") {
    auto original = makeProcessor();
    for (const auto& s : lc::kParamSpecs) {
        auto* p = hostParam(*original, s.id);
        p->setValueNotifyingHost(p->convertTo0to1(p->convertFrom0to1(0.63f)));
    }
    lc::ModRoutes routes{};
    routes[0] = mappedRoute();
    routes[5] = lc::makeRoute(lc::ModSource::mod1, P::filterCutoff, -0.4f);
    routes[15] = lc::makeRoute(lc::ModSource::wheel, P::mix, 0.25f);
    original->setRoutes(routes);
    auto curves = lc::defaultModCurves();
    curves[1].count = 3;
    curves[1].points[0] = {0.0f, 0.0f, 0.0f, hba::dsp::Segment::line};
    curves[1].points[1] = {0.25f, 0.9f, 0.5f, hba::dsp::Segment::line};
    curves[1].points[2] = {0.75f, 0.1f, 0.0f, hba::dsp::Segment::line};
    original->curves.setAll(curves);
    lc::MacroNames names{};
    names[0] = "Chop";
    names[7] = "Wash";
    original->setMacroNames(names);
    original->presets.setCurrentName("My Cut");

    juce::MemoryBlock state;
    original->getStateInformation(state);
    auto restored = makeProcessor();
    restored->setStateInformation(state.getData(), static_cast<int>(state.getSize()));

    for (const auto& s : lc::kParamSpecs) {
        INFO(s.key);
        CHECK(hostParam(*restored, s.id)->getValue() ==
              Catch::Approx(hostParam(*original, s.id)->getValue()).margin(1e-6));
    }
    CHECK(restored->routes() == routes);
    CHECK(restored->routes()[0].map.count == 3);
    CHECK(restored->curves.all() == curves);
    CHECK(restored->macroNames() == names);
    CHECK(restored->presets.currentName() == "My Cut");
}

TEST_CASE("A restored session starts from the defaults", "[plugin][state]") {
    // A session carrying one parameter and nothing else, loaded into an instance with routes, names and edits.
    auto source = makeProcessor();
    juce::MemoryBlock state;
    source->getStateInformation(state);
    auto xml = juce::AudioProcessor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize()));
    REQUIRE(xml != nullptr);
    for (auto* child = xml->getFirstChildElement(); child != nullptr;) {
        auto* next = child->getNextElement();
        if (child->hasTagName("PARAM") && child->getStringAttribute("id") != "seed")
            xml->removeChildElement(child, true);
        child = next;
    }
    xml->removeAttribute("modMatrix");
    xml->removeAttribute("macroNames");
    if (auto* curves = xml->getChildByName("LivecutModCurves"))
        xml->removeChildElement(curves, true);
    juce::AudioProcessor::copyXmlToBinary(*xml, state);

    auto processor = makeProcessor();
    lc::ModRoutes routes{};
    routes[2] = mappedRoute();
    processor->setRoutes(routes);
    lc::MacroNames names{};
    names[1] = "Busy";
    processor->setMacroNames(names);
    auto curves = lc::defaultModCurves();
    curves[0].points[1].y = -0.5f;
    processor->curves.setAll(curves);
    REQUIRE(processor->curves.all() != lc::defaultModCurves());
    setParam(*processor, P::stutter, 0.1f);
    setParam(*processor, P::mix, 0.3f);
    processor->setStateInformation(state.getData(), static_cast<int>(state.getSize()));

    CHECK(value(*processor, P::seed) == value(*source, P::seed));
    for (const auto& s : lc::kParamSpecs)
        if (s.id != P::seed) {
            INFO(s.key);
            CHECK(value(*processor, s.id) == s.def);
        }
    CHECK(processor->routes() == lc::ModRoutes{});
    CHECK(processor->macroNames() == lc::defaultMacroNames());
    CHECK(processor->curves.all() == lc::defaultModCurves());
}

// A session Livecut Redux 2.0.4's own code saved (tests/fixtures/2.0.4).
juce::MemoryBlock savedBy204(const char* name) {
    juce::MemoryBlock state;
    REQUIRE(juce::File(LC_LEGACY_FIXTURE_DIR).getChildFile(name).loadFileAsData(state));
    return state;
}

// Every parameter at its default but those listed.
void checkOnly(LivecutAudioProcessor& processor, const std::map<P, float>& expected) {
    for (const auto& s : lc::kParamSpecs) {
        INFO(s.key);
        const auto found = expected.find(s.id);
        CHECK(value(processor, s.id) == Catch::Approx(found != expected.end() ? found->second : s.def).margin(1e-4));
    }
}

TEST_CASE("A Classic session 2.0.4 saved opens as it played", "[plugin][state][legacy]") {
    // What this instance last held does not stay.
    auto processor = makeProcessor();
    setParam(*processor, P::stutter, 0.1f);
    const auto state = savedBy204("session-classic.bin");
    processor->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    CHECK(processor->getPresets().currentName() == "Old Groove");
    checkOnly(*processor, {{P::procedure, static_cast<float>(lc::Procedure::flip)}, // GrainCut maps to Flip
                           {P::grid, 3.0f},                                         // 16
                           {P::seed, 5.0f},
                           {P::declick, 2.5f},
                           {P::ampMin, 0.74f},
                           {P::ampMax, 0.89f},
                           {P::warpSlices, 0.42f},
                           {P::warpAccel, 0.8f},
                           {P::swing, 0.58f}, // 58%
                           {P::driveOn, 1.0f},
                           {P::driveMode, 1.0f}, // Wavefold
                           {P::driveDb, 12.5f},
                           {P::grainSize, 80.0f},
                           {P::interval2, 5.0f},
                           {P::effectOrder, 2.0f},
                           {P::subAnchor, 95.0f},
                           {P::limiter, 1.0f}});
    CHECK(processor->routes() == lc::defaultRoutes());

    // Saved again, it is this version's session and opens as itself.
    juce::MemoryBlock resaved;
    processor->getStateInformation(resaved);
    auto reopened = makeProcessor();
    reopened->setStateInformation(resaved.getData(), static_cast<int>(resaved.getSize()));
    for (const auto& s : lc::kParamSpecs) {
        INFO(s.key);
        CHECK(value(*reopened, s.id) == value(*processor, s.id));
    }
}

TEST_CASE("A Pad session 2.0.4 saved plays its program, held as the pad was", "[plugin][state][legacy]") {
    // Glitch at X 0.7, Y 0.3 with Hold on: the pad cut while held, so the session plays Held, latched.
    auto processor = makeProcessor();
    const auto state = savedBy204("session-pad.bin");
    processor->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    CHECK(processor->getPresets().currentName() == "Pad Glitch Latch");
    checkOnly(*processor, {{P::procedure, 2.0f}, // SQPusher
                           {P::seed, 305.0f},
                           {P::grid, 6.0f}, // 32
                           {P::phraseMax, 2.0f},
                           {P::activity, 0.755f},
                           {P::crusher, 1.0f},
                           {P::bitsMin, 11.4f},
                           {P::bitsMax, 11.4f},
                           {P::pitchMin, -480.0f},
                           {P::mix, 0.8f},
                           {P::subAnchor, 110.0f},
                           {P::limiter, 1.0f},
                           {P::quantize, 1.0f}, // Bar
                           {P::straight, 1.0f},
                           {P::play, 1.0f}, // Held
                           {P::latch, 1.0f}});
}

TEST_CASE("A route edit and a preset load are one undo step each; undo, redo and A/B restore routes",
          "[plugin][history]") {
    auto processor = makeProcessor();
    livecut::PluginModel model(*processor);
    CHECK_FALSE(model.canUndo());
    // A factory preset's macros use the first slots and leave the last three free (lc::kFreeSlotsInFactoryPresets).
    constexpr int a = lc::kModSlotCount - 2, b = lc::kModSlotCount - 1;
    const auto initial = processor->routes();
    REQUIRE(initial[a] == lc::ModRoute{});
    REQUIRE(initial[b] == lc::ModRoute{});

    // A matrix edit that changes nothing leaves no step.
    model.beginMatrixEdit();
    model.setModRoute(b, lc::ModRoute{});
    model.endMatrixEdit();
    CHECK_FALSE(model.canUndo());

    // A matrix edit of two slots is one step.
    model.beginMatrixEdit();
    model.setModRoute(a, mappedRoute());
    model.setModRoute(b, lc::makeRoute(lc::ModSource::mod2, P::declick, 0.5f));
    model.endMatrixEdit();
    CHECK(model.modRoute(a) == mappedRoute());
    REQUIRE(model.canUndo());
    model.undo();
    CHECK(model.modRoute(a) == lc::ModRoute{});
    CHECK(model.modRoute(b) == lc::ModRoute{});
    CHECK(processor->routes() == initial);
    CHECK_FALSE(model.canUndo());
    model.redo();
    CHECK(model.modRoute(a) == mappedRoute());
    CHECK(processor->routes()[a] == mappedRoute());

    // A/B: B starts as A; a route set in B leaves A's.
    model.toggleAB();
    CHECK(model.isSlotB());
    model.beginMatrixEdit();
    model.setModRoute(a, lc::ModRoute{});
    model.endMatrixEdit();
    CHECK(processor->routes()[a] == lc::ModRoute{});
    model.toggleAB();
    CHECK(processor->routes()[a] == mappedRoute());

    // A preset load: one step, everything the preset carries.
    auto fresh = makeProcessor();
    livecut::PluginModel loader(*fresh);
    const auto before = fresh->currentParams();
    fresh->setRoutes([] {
        lc::ModRoutes r{};
        r[b] = mappedRoute();
        return r;
    }());
    loader.refreshVisuals();
    const auto index = fresh->presets.indexOf("Spectral Smear Pad");
    REQUIRE(index >= 0);
    loader.loadPreset(index);
    CHECK(fresh->presets.currentName() == "Spectral Smear Pad");
    CHECK(fresh->routes()[b] == lc::ModRoute{}); // the preset's own routes, not the ones set before
    CHECK(fresh->routes()[0].source != lc::ModSource::off);
    REQUIRE(loader.canUndo());
    loader.undo();
    CHECK_FALSE(loader.canUndo());
    CHECK(fresh->presets.currentName() == "First Response");
    CHECK(fresh->routes()[b] == mappedRoute());
    CHECK(fresh->currentParams() == before);
}

TEST_CASE("Gestures are one undo step; a burst of nudges one; Cut and Latch none; a new seed one",
          "[plugin][history]") {
    auto processor = makeProcessor();
    livecut::PluginModel model(*processor);
    const auto start = model.get(P::mix);
    for (int i = 0; i < 5; ++i) {
        model.beginNudge(P::mix);
        model.set(P::mix, start - 0.05f * static_cast<float>(i + 1));
        model.end(P::mix);
    }
    model.undo();
    CHECK(model.get(P::mix) == Catch::Approx(start));
    CHECK_FALSE(model.canUndo());

    for (const float v : {0.2f, 0.4f}) {
        model.begin(P::mix);
        model.set(P::mix, v);
        model.end(P::mix);
    }
    model.undo();
    CHECK(model.get(P::mix) == Catch::Approx(0.2f));
    model.undo();
    CHECK_FALSE(model.canUndo());

    // The performer's hand: no step, and undo and A/B leave it be.
    for (const auto id : {P::held, P::latch}) {
        model.begin(id);
        model.set(id, 1.0f);
        model.end(id);
    }
    CHECK_FALSE(model.canUndo());
    model.begin(P::stutter);
    model.set(P::stutter, 0.1f);
    model.end(P::stutter);
    setParam(*processor, P::latch, 0.0f);
    model.undo();
    CHECK(value(*processor, P::latch) == 0.0f);
    CHECK(value(*processor, P::held) == 1.0f);

    // A burst that comes back where it began leaves no step, and the nudge after it starts a new one.
    const auto mix = model.get(P::mix);
    model.begin(P::mix);
    model.set(P::mix, 0.3f);
    model.end(P::mix);
    const auto rest = model.get(P::output);
    for (const float v : {rest + 1.0f, rest, rest + 2.0f}) {
        model.beginNudge(P::output);
        model.set(P::output, v);
        model.end(P::output);
    }
    model.undo();
    CHECK(model.get(P::output) == rest);
    CHECK(model.get(P::mix) == Catch::Approx(0.3f)); // the step before is still its own
    model.undo();
    CHECK(model.get(P::mix) == mix);

    const auto seed = model.get(P::seed);
    model.reseed();
    CHECK(model.get(P::seed) != seed);
    CHECK(model.get(P::seed) >= 1.0f);
    CHECK(model.get(P::seed) <= 999.0f);
    CHECK(model.get(P::seed) == std::round(model.get(P::seed)));
    model.undo();
    CHECK(model.get(P::seed) == seed);
}

TEST_CASE("Play Held cuts while a MIDI note or the Cut button holds it, from the grid", "[plugin][play]") {
    const auto quantize = GENERATE(0, 1); // Beat, Bar
    const auto byButton = GENERATE(false, true);
    CAPTURE(quantize, byButton);
    Session session(128);
    useDefaults(*session.processor);
    setParam(*session.processor, P::play, static_cast<float>(lc::Play::held));
    setParam(*session.processor, P::midiNotes, 1.0f);
    setParam(*session.processor, P::quantize, static_cast<float>(quantize));
    session.prepare();
    auto& processor = *session.processor;
    const auto beat = static_cast<std::int64_t>(session.framesPerBeat());

    // Nothing holds Cut: the input passes, exactly.
    auto start = session.frame;
    auto out = session.play(beat + beat / 3);
    for (std::size_t i = 0; i < out.size(); ++i)
        REQUIRE(out[i] == session.input(start + static_cast<std::int64_t>(i), 0));
    CHECK_FALSE(processor.getCutter().isCutting());
    CHECK(processor.telemetry.read().status == lc::CutStatus::released);

    // Held: cutting starts on the next unit (an eighth of a bar at the default grid).
    const auto press = [&](bool down) {
        if (byButton) {
            processor.setCutHeld(down);
            return juce::MidiBuffer{};
        }
        return message(down ? juce::MidiMessage::noteOn(1, 60, 0.8f) : juce::MidiMessage::noteOff(1, 60));
    };
    session.play(beat, press(true));
    CHECK(processor.getCutter().isCutting());
    CHECK(processor.telemetry.read().engaged);

    // Let go: it fades back to the input from the next beat (or bar), then passes it exactly.
    const auto releasedAt = session.frame;
    session.play(session.blockSize, press(false));
    const auto boundary = quantize == 0 ? beat : 4 * beat;
    const auto next = (releasedAt / boundary + 1) * boundary;
    session.play(next - session.frame + 512);
    start = session.frame;
    out = session.play(beat);
    for (std::size_t i = 0; i < out.size(); ++i)
        REQUIRE(out[i] == session.input(start + static_cast<std::int64_t>(i), 0));
    CHECK_FALSE(processor.telemetry.read().engaged);
}

TEST_CASE("Play Held with Latch holds after the note lets go", "[plugin][play]") {
    Session session(128);
    useDefaults(*session.processor);
    setParam(*session.processor, P::play, static_cast<float>(lc::Play::held));
    setParam(*session.processor, P::midiNotes, 1.0f);
    setParam(*session.processor, P::latch, 1.0f);
    session.prepare();
    const auto beat = static_cast<std::int64_t>(session.framesPerBeat());
    session.play(beat / 2, message(juce::MidiMessage::noteOn(1, 40, 1.0f)));
    session.play(beat, message(juce::MidiMessage::noteOff(1, 40)));
    session.play(6 * beat);
    CHECK(session.processor->getCutter().isCutting());
    CHECK(session.processor->telemetry.read().engaged);
    // Unlatched, it lets go at the next beat: from there (and the fade) the input passes, exactly.
    const bool panic = GENERATE(false, true);
    if (panic) {
        session.play(beat / 4, message(juce::MidiMessage::allSoundOff(1)));
        CHECK(session.processor->getCutter().isCutting());
    } else
        setParam(*session.processor, P::latch, 0.0f);
    session.play(2 * beat - session.frame % beat + 512);
    const auto start = session.frame;
    const auto out = session.play(beat);
    for (std::size_t i = 0; i < out.size(); ++i)
        REQUIRE(out[i] == session.input(start + static_cast<std::int64_t>(i), 0));
    CHECK_FALSE(session.processor->telemetry.read().engaged);
}

TEST_CASE("A latched Cut survives a loop wrap, a seek and a stop, and cuts again from the next unit",
          "[plugin][play]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Session session(240);
    useDefaults(*session.processor);
    setParam(*session.processor, P::play, static_cast<float>(lc::Play::held));
    setParam(*session.processor, P::midiNotes, 1.0f);
    setParam(*session.processor, P::latch, 1.0f);
    session.prepare();
    auto& processor = *session.processor;
    const auto beat = static_cast<std::int64_t>(session.framesPerBeat());
    session.head.info.setIsLooping(true);
    session.head.info.setLoopPoints(juce::AudioPlayHead::LoopPoints{0.25, 8.25});
    session.play(beat / 2, message(juce::MidiMessage::noteOn(1, 40, 1.0f)));
    session.play(beat, message(juce::MidiMessage::noteOff(1, 40)));
    REQUIRE(processor.getCutter().isCutting());

    // Each lands a quarter beat before a unit (half a beat): nothing cuts until it, then the latch cuts on.
    const auto cutsFromTheNextUnit = [&] {
        session.play(beat / 4);
        CHECK_FALSE(processor.getCutter().isCutting());
        session.play(session.blockSize);
        CHECK(processor.getCutter().isCutting());
        session.play(beat);
        CHECK(processor.getCutter().isCutting());
        CHECK(processor.telemetry.read().engaged);
        CHECK(processor.getCutter().error() == livecut::engine::Cutter::Error::none);
    };
    SECTION("The host's loop wraps") {
        session.play(static_cast<std::int64_t>((8.25 - session.ppq) * session.framesPerBeat()));
        REQUIRE(session.ppq == Catch::Approx(8.25));
        session.ppq = 0.25;
        cutsFromTheNextUnit();
    }
    SECTION("The host seeks") {
        session.head.info.setIsLooping(false);
        session.ppq = 37.25;
        cutsFromTheNextUnit();
    }
    SECTION("The host stops and plays again") {
        session.head.info.setIsLooping(false);
        session.play(beat / 4);
        REQUIRE(session.ppq == Catch::Approx(1.75));
        const bool panic = GENERATE(false, true);
        session.play(beat, panic ? message(juce::MidiMessage::allNotesOff(1)) : juce::MidiBuffer{}, false);
        const bool changeMode = GENERATE(false, true);
        if (changeMode) {
            setParam(processor, P::mode, 1.f);
            processor.applyRequestedMode();
            REQUIRE(processor.activeMode() == livecut::ProcessingMode::studio);
            session.play(processor.getLatencySamples());
        }
        if (panic) {
            session.play(beat);
            CHECK_FALSE(processor.getCutter().isCutting());
            CHECK_FALSE(processor.telemetry.read().engaged);
        } else
            cutsFromTheNextUnit();
    }
}

TEST_CASE("A latched pad survives a loop wrap, a seek and a stop, and its next press turns it off", "[plugin][play]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Session session(240);
    useDefaults(*session.processor);
    setParam(*session.processor, P::padMode, 1.0f);
    setParam(*session.processor, P::midiNotes, 1.0f);
    setParam(*session.processor, P::padTrigger, 1.0f);
    const bool always = GENERATE(false, true); // between pads: the Auto pad, or nothing
    setParam(*session.processor, P::play, static_cast<float>(always ? lc::Play::always : lc::Play::held));
    session.prepare();
    auto& processor = *session.processor;
    const auto beat = static_cast<std::int64_t>(session.framesPerBeat());
    const auto pad = [&] { return processor.telemetry.read().activePad; };
    const auto tap = [&] {
        session.play(beat / 4, message(juce::MidiMessage::noteOn(1, 38, 1.0f)));
        session.play(beat / 4, message(juce::MidiMessage::noteOff(1, 38)));
    };
    session.head.info.setIsLooping(true);
    session.head.info.setLoopPoints(juce::AudioPlayHead::LoopPoints{0.0, 8.0});
    session.play(beat);
    const int between = always ? 0 : -1;
    REQUIRE(pad() == between);
    tap();
    session.play(beat);
    REQUIRE(pad() == 2);

    SECTION("The host's loop wraps") {
        session.play(static_cast<std::int64_t>((8.0 - session.ppq) * session.framesPerBeat()));
        REQUIRE(session.ppq == Catch::Approx(8.0));
        session.ppq = 0.0;
    }
    SECTION("The host seeks") {
        session.head.info.setIsLooping(false);
        session.ppq = 37.25;
    }
    SECTION("The host stops and plays again") {
        session.head.info.setIsLooping(false);
        session.play(beat, {}, false);
    }
    SECTION("The host changes Mode while stopped") {
        session.head.info.setIsLooping(false);
        session.play(beat, {}, false);
        setParam(processor, P::mode, 1.f);
        processor.applyRequestedMode();
        REQUIRE(processor.activeMode() == livecut::ProcessingMode::studio);
    }
    session.play(beat + processor.getLatencySamples());
    CHECK(pad() == 2);
    tap();
    session.play(beat + processor.getLatencySamples());
    CHECK(pad() == between);
}

TEST_CASE("All Notes Off lets a latched pad go, played or stopped", "[plugin][play]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Session session(240);
    useDefaults(*session.processor);
    setParam(*session.processor, P::padMode, 1.0f);
    setParam(*session.processor, P::midiNotes, 1.0f);
    setParam(*session.processor, P::padTrigger, 1.0f);
    setParam(*session.processor, P::play, static_cast<float>(lc::Play::held));
    const auto [stopped, changeMode] = GENERATE(std::pair{false, false}, std::pair{true, false}, std::pair{true, true});
    setParam(*session.processor, P::mode, changeMode ? 1.f : 0.f);
    session.prepare();
    const auto beat = static_cast<std::int64_t>(session.framesPerBeat());
    const auto pad = [&] { return session.processor->telemetry.read().activePad; };
    session.play(beat / 4, message(juce::MidiMessage::noteOn(1, 38, 1.0f)));
    session.play(beat + session.processor->getLatencySamples(), message(juce::MidiMessage::noteOff(1, 38)));
    REQUIRE(pad() == 2);
    if (stopped)
        session.play(beat, {}, false);
    session.play(beat / 4, message(juce::MidiMessage::allNotesOff(1)), !stopped);
    if (changeMode) {
        setParam(*session.processor, P::mode, 0.f);
        session.processor->applyRequestedMode();
        REQUIRE(session.processor->activeMode() == livecut::ProcessingMode::live);
    }
    session.play(beat);
    CHECK(pad() == -1);
}

TEST_CASE("Play switched from Always to Held mid-cut lets go like a lifted finger: cuts on to the beat, then a fade",
          "[plugin][play]") {
    Session always(240), switched(240);
    for (auto* session : {&always, &switched}) {
        useDefaults(*session->processor);
        useAudibleCuts(*session->processor);
        session->prepare();
    }
    const auto beat = static_cast<std::int64_t>(always.framesPerBeat());
    for (auto* session : {&always, &switched})
        session->play(beat * 13 / 10);
    REQUIRE(switched.processor->getCutter().isCutting());
    setParam(*switched.processor, P::play, static_cast<float>(lc::Play::held));
    const auto start = switched.frame;
    const auto cuts = always.play(beat);
    const auto out = switched.play(beat);
    const auto in = [&](std::size_t i) { return switched.input(start + static_cast<std::int64_t>(i), 0); };
    const auto boundary = static_cast<std::size_t>(2 * beat - start);
    const auto fade = static_cast<std::size_t>(std::llround(0.005 * switched.sampleRate));

    // Until the beat: the cuts Always plays, whole.
    std::size_t cutting = 0;
    for (std::size_t i = 0; i < boundary; ++i) {
        REQUIRE(out[i] == Catch::Approx(cuts[i]).margin(1e-6));
        cutting += std::abs(out[i] - in(i)) > 1e-3f ? 1 : 0;
    }
    CHECK(cutting > boundary / 2);
    // From the beat: 5 ms from the cuts down to the input.
    for (std::size_t i = boundary; i < boundary + fade; ++i) {
        const auto gain = 1.0f - static_cast<float>(i - boundary + 1) / static_cast<float>(fade);
        REQUIRE(out[i] == Catch::Approx(in(i) + gain * (cuts[i] - in(i))).margin(1e-5));
    }
    // Then the input, exactly.
    for (std::size_t i = boundary + fade; i < out.size(); ++i)
        REQUIRE(out[i] == in(i));
    CHECK_FALSE(switched.processor->telemetry.read().engaged);
}

TEST_CASE("The same touches play the same output at any host buffer size", "[plugin][play]") {
    // Cut is read once a host buffer: the touches fall on multiples of 4096 frames, where every size's buffers start.
    constexpr std::int64_t k = 4096;
    const std::vector<int> blocks{1, 64, 512, 4096};
    std::vector<std::vector<float>> outputs;
    for (const int block : blocks) {
        CAPTURE(block);
        Session session(block);
        useDefaults(*session.processor);
        useAudibleCuts(*session.processor);
        setParam(*session.processor, P::play, static_cast<float>(lc::Play::held));
        setParam(*session.processor, P::midiNotes, 1.0f);
        session.prepare();
        auto& processor = *session.processor;
        std::vector<float> out;
        const auto run = [&](std::int64_t frames, juce::MidiBuffer midi = {}) {
            const auto played = session.play(frames, midi);
            out.insert(out.end(), played.begin(), played.end());
        };
        run(k);
        run(3 * k, message(juce::MidiMessage::noteOn(1, 60, 0.8f)));
        run(2 * k, message(juce::MidiMessage::noteOff(1, 60)));
        processor.setCutHeld(true);
        run(3 * k);
        processor.setCutHeld(false);
        run(4 * k);
        std::size_t cut = 0;
        for (std::size_t i = 0; i < out.size(); ++i)
            cut += std::abs(out[i] - session.input(static_cast<std::int64_t>(i), 0)) > 1e-3f ? 1 : 0;
        REQUIRE(cut > static_cast<std::size_t>(k));
        outputs.push_back(out);
    }
    for (std::size_t n = 1; n < outputs.size(); ++n) {
        INFO("blocks of " << blocks[n] << " against blocks of 1");
        CHECK(outputs[n] == outputs.front());
    }
}

TEST_CASE("A press while the host is stopped stays dry; playing with it held cuts from the grid without a fault",
          "[plugin][play]") {
    Session session(240);
    useDefaults(*session.processor);
    useAudibleCuts(*session.processor);
    setParam(*session.processor, P::play, static_cast<float>(lc::Play::held));
    setParam(*session.processor, P::midiNotes, 1.0f);
    session.prepare();
    auto& processor = *session.processor;
    const auto beat = static_cast<std::int64_t>(session.framesPerBeat());
    session.ppq = 4.3;
    auto start = session.frame;
    auto out = session.play(beat, message(juce::MidiMessage::noteOn(1, 60, 0.8f)), false);
    for (std::size_t i = 0; i < out.size(); ++i)
        REQUIRE(out[i] == session.input(start + static_cast<std::int64_t>(i), 0));
    CHECK_FALSE(processor.getCutter().isCutting());

    // Played from 4.3, the input passes to the next unit, 4.5, and is cut from there.
    start = session.frame;
    out = session.play(beat);
    std::size_t first = out.size();
    for (std::size_t i = 0; i < out.size() && first == out.size(); ++i)
        if (out[i] != session.input(start + static_cast<std::int64_t>(i), 0))
            first = i;
    CHECK(first == static_cast<std::size_t>(beat / 5));
    CHECK(processor.getCutter().isCutting());
    CHECK(processor.getCutter().error() == livecut::engine::Cutter::Error::none);
    CHECK(processor.telemetry.read().status == lc::CutStatus::cutting);
}

TEST_CASE("Held's gate closes the wet signal first, so Studio and the spectral engine pass the input, delayed",
          "[plugin][play][latency]") {
    const auto [studio, spectral] = GENERATE(std::pair{true, false}, std::pair{false, true}, std::pair{true, true});
    CAPTURE(studio, spectral);
    Session session(256);
    useDefaults(*session.processor);
    useAudibleCuts(*session.processor);
    setParam(*session.processor, P::play, static_cast<float>(lc::Play::held));
    setParam(*session.processor, P::midiNotes, 1.0f);
    setParam(*session.processor, P::mode, studio ? 1.0f : 0.0f);
    setParam(*session.processor, P::spectral, spectral ? 1.0f : 0.0f);
    session.processor->setNonRealtime(true);
    session.prepare();
    auto& processor = *session.processor;
    const auto latency = processor.getLatencySamples();
    REQUIRE(latency == (studio ? 24000 : 0) + processor.spectralAddedLatencySamples());
    REQUIRE(latency > 0);
    const auto delayed = [&](std::int64_t at) { return at < latency ? 0.0f : session.input(at - latency, 0); };
    const auto beat = static_cast<std::int64_t>(session.framesPerBeat());
    // Studio's delay is exact. The spectral engine resynthesises what the gate let through: the input to within
    // rounding, once its own delay has passed again (it primes in silence).
    const auto from = static_cast<std::size_t>(spectral ? latency + processor.spectralAddedLatencySamples() : 0);
    const auto rounding = spectral ? 1e-6f : 0.0f;
    auto out = session.play(latency + 4 * beat);
    for (std::size_t i = from; i < out.size(); ++i)
        REQUIRE(std::abs(out[i] - delayed(static_cast<std::int64_t>(i))) <= rounding);

    // Held, it cuts: the gate, not the path, kept the input.
    const auto start = session.frame;
    out = session.play(latency + 4 * beat, message(juce::MidiMessage::noteOn(1, 60, 0.8f)));
    std::size_t cut = 0;
    for (std::size_t i = 0; i < out.size(); ++i)
        cut += std::abs(out[i] - delayed(start + static_cast<std::int64_t>(i))) > 1e-3f ? 1 : 0;
    CHECK(cut > static_cast<std::size_t>(beat));
}

TEST_CASE("In Studio a press lands half a second late, like the input it cuts", "[plugin][play][latency]") {
    // The host starts a quarter beat before a unit: pressed at once, Live cuts from that unit, Studio half a second
    // after it.
    const auto studio = GENERATE(false, true);
    CAPTURE(studio);
    Session session(240);
    useDefaults(*session.processor);
    useAudibleCuts(*session.processor);
    setParam(*session.processor, P::play, static_cast<float>(lc::Play::held));
    setParam(*session.processor, P::midiNotes, 1.0f);
    setParam(*session.processor, P::mode, studio ? 1.0f : 0.0f);
    session.prepare();
    const auto latency = studio ? 24000 : 0;
    REQUIRE(session.processor->getLatencySamples() == latency);
    const auto beat = static_cast<std::int64_t>(session.framesPerBeat());
    session.ppq = 0.25;
    const auto out = session.play(latency + 2 * beat, message(juce::MidiMessage::noteOn(1, 60, 0.8f)));
    const auto delayed = [&](std::size_t i) {
        return i < static_cast<std::size_t>(latency) ? 0.0f : session.input(static_cast<std::int64_t>(i) - latency, 0);
    };
    std::size_t first = out.size();
    for (std::size_t i = 0; i < out.size() && first == out.size(); ++i)
        if (out[i] != delayed(i))
            first = i;
    CHECK(first == static_cast<std::size_t>(latency + beat / 4));
}

TEST_CASE("Play Held never allocates: presses, releases, Latch and Quantize changed in the audio callback",
          "[plugin][play][memory]") {
    Session session(256);
    useDefaults(*session.processor);
    setParam(*session.processor, P::play, static_cast<float>(lc::Play::held));
    setParam(*session.processor, P::midiNotes, 1.0f);
    session.prepare();
    auto& processor = *session.processor;
    juce::AudioBuffer<float> buffer(2, session.blockSize);
    juce::MidiBuffer midi;
    // The touches, each before the callback it lands in.
    const std::map<int, std::function<void()>> touches{
        {10, [&] { midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.8f), 17); }},
        {60, [&] { midi.addEvent(juce::MidiMessage::noteOff(1, 60), 3); }},
        {120, [&] { processor.setCutHeld(true); }},
        {150, [&] { setParam(processor, P::latch, 1.0f); }},
        {170, [&] { processor.setCutHeld(false); }},
        {220, [&] { setParam(processor, P::quantize, 1.0f); }},
        {260, [&] { setParam(processor, P::latch, 0.0f); }},
        {380,
         [&] {
             setParam(processor, P::quantize, 0.0f);
             midi.addEvent(juce::MidiMessage::noteOn(1, 64, 0.8f), 0);
         }},
        {420, [&] { midi.addEvent(juce::MidiMessage::noteOff(1, 64), 100); }},
    };
    std::size_t allocations = 0;
    bool cut = false, released = false;
    for (int block = 0; block < 500; ++block) {
        if (const auto touch = touches.find(block); touch != touches.end())
            touch->second();
        for (int s = 0; s < session.blockSize; ++s)
            for (int c = 0; c < 2; ++c)
                buffer.setSample(c, s, session.input(session.frame + s, c));
        session.head.at(session.ppq);
        {
            const livecut::engine::testing::AllocationCounter counter;
            processor.processBlock(buffer, midi);
            allocations += counter.count();
        }
        midi.clear();
        session.frame += session.blockSize;
        session.ppq += session.blockSize / session.framesPerBeat();
        cut |= processor.getCutter().isCutting();
        released |= cut && processor.telemetry.read().status == lc::CutStatus::released;
    }
    CHECK(allocations == 0);
    CHECK(cut);
    CHECK(released);
}

TEST_CASE("Engaging and letting go of Cut on the Suction filter leaves the cutter without an error", "[plugin][play]") {
    Session session(128);
    useDefaults(*session.processor);
    setParam(*session.processor, P::play, static_cast<float>(lc::Play::held));
    setParam(*session.processor, P::midiNotes, 1.0f);
    setParam(*session.processor, P::filterOn, 1.0f);
    setParam(*session.processor, P::filterType, static_cast<float>(lc::FilterType::suction));
    session.prepare();
    auto& processor = *session.processor;
    const auto beat = static_cast<std::int64_t>(session.framesPerBeat());
    bool band = false;
    const auto play = [&](std::int64_t frames, juce::MidiBuffer midi = {}) {
        for (std::int64_t done = 0; done < frames; done += session.blockSize) {
            session.play(session.blockSize, done == 0 ? midi : juce::MidiBuffer{});
            REQUIRE(processor.getCutter().error() == livecut::engine::Cutter::Error::none);
            band |= processor.getCutter().impact().diagnostics().bandLowHz > 0.0;
        }
    };
    for (int round = 0; round < 3; ++round) {
        play(beat + beat / 3);
        play(beat, message(juce::MidiMessage::noteOn(1, 60, 0.8f)));
        REQUIRE(processor.getCutter().isCutting());
        play(session.blockSize, message(juce::MidiMessage::noteOff(1, 60)));
        play(2 * beat);
        CHECK_FALSE(processor.telemetry.read().engaged);
    }
    CHECK(band);
}

TEST_CASE("Passing MIDI notes leave Cut and Pads idle while MIDI Notes is off", "[plugin][play][midi]") {
    Session session(128);
    useDefaults(*session.processor);
    useAudibleCuts(*session.processor);
    setParam(*session.processor, P::play, static_cast<float>(lc::Play::held));
    session.prepare();
    const auto beat = static_cast<std::int64_t>(session.framesPerBeat());

    session.play(beat, message(juce::MidiMessage::noteOn(1, 60, 0.9f)));
    CHECK_FALSE(session.processor->getCutter().isCutting());
    CHECK_FALSE(session.processor->telemetry.read().engaged);

    setParam(*session.processor, P::padMode, 1.0f);
    session.play(beat, message(juce::MidiMessage::noteOn(1, 38, 1.0f)));
    CHECK(session.processor->telemetry.read().activePad == -1);
}

TEST_CASE("A v3 session without midiNotes migrates MIDI Notes on so saved MIDI triggers keep working",
          "[plugin][state][midi]") {
    juce::MemoryBlock v3State;
    {
        auto source = makeProcessor();
        useDefaults(*source);
        useAudibleCuts(*source);
        setParam(*source, P::play, static_cast<float>(lc::Play::held));
        source->getStateInformation(v3State);
        auto xml = juce::AudioProcessor::getXmlFromBinary(v3State.getData(), static_cast<int>(v3State.getSize()));
        REQUIRE(xml != nullptr);
        xml->setAttribute("livecutState", 3);
        for (auto* child = xml->getFirstChildElement(); child != nullptr;) {
            auto* next = child->getNextElement();
            if (child->hasTagName("PARAM") && child->getStringAttribute("id") == "midiNotes")
                xml->removeChildElement(child, true);
            child = next;
        }
        juce::AudioProcessor::copyXmlToBinary(*xml, v3State);
    }

    Session session(128);
    REQUIRE(value(*session.processor, P::midiNotes) == 0.0f);
    session.processor->setStateInformation(v3State.getData(), static_cast<int>(v3State.getSize()));
    CHECK(value(*session.processor, P::midiNotes) == 1.0f);

    session.prepare();
    const auto beat = static_cast<std::int64_t>(session.framesPerBeat());
    session.play(beat, message(juce::MidiMessage::noteOn(1, 60, 0.9f)));
    CHECK(session.processor->telemetry.read().engaged);

    setParam(*session.processor, P::padMode, 1.0f);
    session.play(beat, message(juce::MidiMessage::noteOn(1, 38, 1.0f)));
    CHECK(session.processor->telemetry.read().activePad >= 0);

    setParam(*session.processor, P::midiNotes, 0.0f);
    juce::MemoryBlock resaved;
    session.processor->getStateInformation(resaved);
    auto reloaded = makeProcessor();
    reloaded->setStateInformation(resaved.getData(), static_cast<int>(resaved.getSize()));
    CHECK(value(*reloaded, P::midiNotes) == 0.0f);
}

TEST_CASE("The mod wheel, slide and pressure reach their sources", "[plugin][midi]") {
    Session session(128);
    session.prepare();
    const auto source = [&](lc::ModSource s) {
        return session.processor->telemetry.read().sources[static_cast<std::size_t>(s)];
    };
    session.play(128);
    CHECK(source(lc::ModSource::wheel) == 0.0f);
    CHECK(source(lc::ModSource::slide) == 0.0f);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 127), 0);
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 74, 0), 1);
    midi.addEvent(juce::MidiMessage::channelPressureChange(1, 64), 2);
    session.play(128, midi);
    // With no Wheel route the controller plays Macro 1 exclusively.
    CHECK(source(lc::ModSource::wheel) == 0.0f);
    CHECK(session.processor->midiLearn().table().macroWheel() == 1.0f);
    CHECK(source(lc::ModSource::slide) == -1.0f);
    CHECK(source(lc::ModSource::pressure) == Catch::Approx(64.0f / 127.0f));
    juce::MidiBuffer centre;
    centre.addEvent(juce::MidiMessage::controllerEvent(1, 74, 64), 0);
    centre.addEvent(juce::MidiMessage::controllerEvent(1, 1, 0), 1);
    session.play(128, centre);
    CHECK(source(lc::ModSource::slide) == 0.0f);
    CHECK(source(lc::ModSource::wheel) == 0.0f);
    juce::MidiBuffer top;
    top.addEvent(juce::MidiMessage::controllerEvent(1, 74, 127), 0);
    session.play(128, top);
    CHECK(source(lc::ModSource::slide) == 1.0f);

    // A route from the wheel moves its destination as played.
    lc::ModRoutes routes{};
    routes[0] = lc::makeRoute(lc::ModSource::wheel, P::mix, -0.5f);
    session.processor->setRoutes(routes);
    juce::MidiBuffer wheel;
    wheel.addEvent(juce::MidiMessage::controllerEvent(1, 1, 127), 0);
    session.play(256, wheel);
    CHECK(source(lc::ModSource::wheel) == 1.0f);
    CHECK(session.processor->midiLearn().table().macroWheel() == 0.0f);
    const auto played = session.processor->telemetry.read().played[static_cast<std::size_t>(P::mix)];
    CHECK(played < value(*session.processor, P::mix));
}

TEST_CASE("A host's reset lets go of the keys and drops what is still in the delay", "[plugin][play][reset]") {
    const auto [studio, spectral] =
        GENERATE(std::pair{false, false}, std::pair{true, false}, std::pair{false, true}, std::pair{true, true});
    CAPTURE(studio, spectral);
    Session session(256);
    useDefaults(*session.processor);
    useAudibleCuts(*session.processor);
    setParam(*session.processor, P::play, static_cast<float>(lc::Play::held));
    setParam(*session.processor, P::midiNotes, 1.0f);
    setParam(*session.processor, P::mode, studio ? 1.0f : 0.0f);
    setParam(*session.processor, P::spectral, spectral ? 1.0f : 0.0f);
    session.processor->setNonRealtime(true);
    session.prepare();
    const auto latency = session.processor->getLatencySamples();
    const auto beat = static_cast<std::int64_t>(session.framesPerBeat());
    session.play(latency + 4 * beat, message(juce::MidiMessage::noteOn(1, 60, 0.8f)));
    REQUIRE(session.processor->getCutter().isCutting());

    session.processor->reset();
    const auto start = session.frame;
    const auto out = session.play(2 * latency + 4 * beat);
    // The spectral engine resynthesises the input to within rounding once its own delay has passed again.
    const auto from = spectral ? latency + session.processor->spectralAddedLatencySamples() : latency;
    float before = 0.0f, apart = 0.0f;
    for (std::int64_t i = 0; i < static_cast<std::int64_t>(out.size()); ++i) {
        const float heard = out[static_cast<std::size_t>(i)];
        if (i < latency)
            before = std::max(before, std::abs(heard));
        else if (i >= from)
            apart = std::max(apart, std::abs(heard - session.input(start + i - latency, 0)));
    }
    CHECK(before == 0.0f);
    CHECK(apart <= (spectral ? 1e-6f : 0.0f));
}

TEST_CASE("The latency reported is the latency processed, in Live, Studio and with the spectral engine",
          "[plugin][latency]") {
    const auto studio = GENERATE(false, true);
    const auto spectral = GENERATE(false, true);
    CAPTURE(studio, spectral);
    auto processor = makeProcessor();
    useDefaults(*processor);
    setParam(*processor, P::mode, studio ? 1.0f : 0.0f);
    setParam(*processor, P::spectral, spectral ? 1.0f : 0.0f);
    setParam(*processor, P::mix, 0.0f); // the dry path: an impulse comes out as it went in, that much later
    constexpr int block = 256;
    processor->setNonRealtime(true);
    processor->prepareToPlay(48000.0, block);
    const auto latency = processor->getLatencySamples();
    CHECK(latency == processor->reportedLatencySamples());
    CHECK(latency == (studio ? 24000 : 0) + processor->spectralAddedLatencySamples());
    CHECK(processor->telemetry.read().latency == 0); // nothing processed yet
    Head head;
    processor->setPlayHead(&head);
    constexpr int impulseAt = 1000;
    std::int64_t found = -1;
    double ppq = 0.0;
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buffer(2, block);
    for (std::int64_t frame = 0; frame < 30000 + latency && found < 0; frame += block) {
        buffer.clear();
        if (impulseAt >= frame && impulseAt < frame + block)
            for (int c = 0; c < 2; ++c)
                buffer.setSample(c, static_cast<int>(impulseAt - frame), 1.0f);
        head.at(ppq);
        processor->processBlock(buffer, midi);
        ppq += block * 120.0 / 60.0 / 48000.0;
        for (int s = 0; s < block && found < 0; ++s)
            if (std::abs(buffer.getSample(0, s)) > 0.5f)
                found = frame + s;
    }
    CHECK(found == impulseAt + latency);
    CHECK(processor->telemetry.read().latency == latency);
}

TEST_CASE("The telemetry is the phrase the engine plays, its playhead where the host is heard", "[plugin][telemetry]") {
    const auto studio = GENERATE(false, true);
    CAPTURE(studio);
    Session session(240);
    useDefaults(*session.processor);
    setParam(*session.processor, P::mode, studio ? 1.0f : 0.0f);
    session.prepare();
    auto& processor = *session.processor;
    const auto latency = processor.getLatencySamples();
    const auto beatsPerFrame = session.bpm / 60.0 / session.sampleRate;
    int checked = 0;
    for (int b = 0; b < 2400; ++b) {
        session.play(session.blockSize);
        if (session.frame <= latency)
            continue; // Studio's look-ahead filling: nothing heard yet
        const auto t = processor.telemetry.read();
        // Heard: the sample the host plays now, its latency compensated.
        const auto heardPpq = session.ppq - latency * beatsPerFrame;
        REQUIRE(t.hostPpq == Catch::Approx(heardPpq).margin(1e-9));
        CHECK(t.latency == latency);
        if (!t.cutting)
            continue;
        lc::PhraseReport report;
        processor.getCutter().reportPhrase(report);
        REQUIRE(t.phrase.bar == report.bar);
        REQUIRE(t.phrase.bars == report.bars);
        REQUIRE(t.phrase.blockCount == report.blockCount);
        REQUIRE(t.phrase.cutCount == report.cutCount);
        for (std::size_t c = 0; c < report.cutCount; ++c) {
            REQUIRE(t.phrase.cuts[c].start == report.cuts[c].start);
            REQUIRE(t.phrase.cuts[c].units == report.cuts[c].units);
        }
        // Its playhead: the heard sample's place in the phrase (no swing at rest).
        REQUIRE(t.phrase.startPpq == Catch::Approx(static_cast<double>(t.phrase.bar) * 4.0));
        const auto position = (heardPpq - t.phrase.startPpq) * t.phrase.unitsPerBar / t.phrase.beatsPerBar;
        REQUIRE(t.position == Catch::Approx(position).margin(1e-6));
        ++checked;
    }
    CHECK(checked > 1000);
}

TEST_CASE("With the spectral engine, the telemetry is the phrase heard, its delay accounted", "[plugin][telemetry]") {
    // The spectral engine plays a sample its FFT's delay after the Cutter cut it: the playhead and the transport
    // are the heard sample's, and the phrase is the one it belongs to (the one before, just after a phrase starts).
    Session session(240);
    useDefaults(*session.processor);
    setParam(*session.processor, P::spectral, 1.0f);
    setParam(*session.processor, P::phraseMin, 1.0f);
    setParam(*session.processor, P::phraseMax, 1.0f);
    session.processor->setNonRealtime(true);
    session.prepare();
    auto& processor = *session.processor;
    const auto latency = processor.getLatencySamples();
    REQUIRE(latency == processor.spectralAddedLatencySamples());
    REQUIRE(latency > 0);
    const auto beatsPerFrame = session.bpm / 60.0 / session.sampleRate;
    int checked = 0, previous = 0;
    std::map<std::int64_t, lc::PhraseReport> seen; // each phrase as the Cutter last showed it
    for (int b = 0; b < 1600; ++b) {
        session.play(session.blockSize);
        lc::PhraseReport cut;
        processor.getCutter().reportPhrase(cut);
        if (cut.bars > 0)
            seen[cut.bar] = cut;
        if (session.frame <= 4 * latency)
            continue;
        const auto t = processor.telemetry.read();
        const auto heardPpq = session.ppq - latency * beatsPerFrame;
        REQUIRE(t.hostPpq == Catch::Approx(heardPpq).margin(1e-9));
        REQUIRE(t.cutting);
        lc::PhraseReport now;
        processor.getCutter().reportPhrase(now);
        if (t.phrase.bar != now.bar) {
            // The phrase heard is the one before the Cutter's.
            REQUIRE(t.phrase.bar == now.bar - 1);
            // Whole: every block the Cutter planned for it, the last one included.
            REQUIRE(t.phrase.blockCount >= seen[t.phrase.bar].blockCount);
            REQUIRE(t.phrase.blocks[t.phrase.blockCount - 1].end == t.phrase.units());
            ++previous;
        }
        const auto position = (heardPpq - t.phrase.startPpq) * t.phrase.unitsPerBar / t.phrase.beatsPerBar;
        REQUIRE(t.position == Catch::Approx(position).margin(1e-6));
        REQUIRE(t.position <= t.phrase.units() + 1e-6);
        ++checked;
    }
    CHECK(checked > 1000);
    CHECK(previous > 0);
}

TEST_CASE("With the spectral engine, the playhead stays on the phrase heard as its Grid changes",
          "[plugin][telemetry]") {
    const auto [before, after] = GENERATE(table<float, float>({{1.0f, 3.0f}, {3.0f, 2.0f}}));
    CAPTURE(before, after);
    Session session(48);
    useDefaults(*session.processor);
    setParam(*session.processor, P::spectral, 1.0f);
    setParam(*session.processor, P::phraseMin, 4.0f);
    setParam(*session.processor, P::phraseMax, 4.0f);
    setParam(*session.processor, P::grid, before);
    session.processor->setNonRealtime(true);
    session.prepare();
    auto& processor = *session.processor;
    const auto latency = processor.getLatencySamples();
    const auto units = processor.getCutter().activeUnitsPerBar();
    while (session.ppq < 6.0) { // the new Grid lands on beat 4
        if (session.ppq >= 2.0)
            setParam(processor, P::grid, after);
        session.play(session.blockSize);
        if (session.frame <= 4 * latency)
            continue;
        const auto t = processor.telemetry.read();
        INFO("heard at beat " << t.hostPpq << ", " << t.phrase.unitsPerBar << " units a bar");
        REQUIRE(t.position == Catch::Approx(t.hostPpq * t.phrase.unitsPerBar / t.phrase.beatsPerBar).margin(1e-6));
    }
    CHECK(processor.getCutter().activeUnitsPerBar() != units);
}

TEST_CASE("The kept phrase is there to drag once a phrase completes", "[plugin][capture]") {
    Session session(256);
    useDefaults(*session.processor);
    setParam(*session.processor, P::phraseMin, 1.0f);
    setParam(*session.processor, P::phraseMax, 1.0f);
    session.prepare();
    livecut::PluginModel model(*session.processor);
    CHECK_FALSE(model.phraseKept());
    session.play(static_cast<std::int64_t>(session.framesPerBeat() * 9));
    CHECK(model.phraseKept());
}

TEST_CASE("A library print renders the preset through the engine", "[plugin][presets]") {
    auto processor = makeProcessor();
    livecut::PluginModel model(*processor);
    std::uint64_t first = 0, second = 0;
    std::function<std::array<float, 24>()> job;
    REQUIRE(model.presetPrint(0, first, job));
    const auto print = job();
    CHECK(std::any_of(print.begin(), print.end(), [](float v) { return v > 0.0f; }));
    REQUIRE(model.presetPrint(1, second, job));
    CHECK(first != second);
}

TEST_CASE("A library print is drawn again when a route's second source changes", "[plugin][presets]") {
    auto processor = makeProcessor();
    livecut::PluginModel model(*processor);
    std::uint64_t before = 0, after = 0;
    std::function<std::array<float, 24>()> job;
    REQUIRE(model.presetPrint(0, before, job));
    auto& presets = const_cast<std::vector<lc::PresetData>&>(processor->presets.all()); // the processor's own
    presets[0].routes[0].via = lc::ModSource::macro2;
    REQUIRE(model.presetPrint(0, after, job));
    CHECK(after != before);
}

TEST_CASE("The offline render of a Pads preset is what the plug-in plays", "[plugin][presets]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    constexpr double kRate = 48000.0, kBpm = 172.0;
    constexpr int kBlock = 512;
    const auto bank = makeProcessor()->presets.all();
    const auto input = livecut::syntheticBreak(kRate, kBpm, 2);
    int padsPresets = 0;
    for (auto preset : bank) {
        if (!preset.params.flag(P::padMode))
            continue;
        ++padsPresets;
        INFO(preset.name);
        preset.params.set(P::play, static_cast<float>(lc::Play::always));
        preset.params.set(P::mode, 0.0f);
        preset.params.set(P::spectral, 0.0f);
        const auto rendered = livecut::renderPresetOffline(preset, kRate, kBpm, 2);
        auto processor = makeProcessor();
        processor->presets.apply(preset);
        Head head;
        processor->setPlayHead(&head);
        processor->prepareToPlay(kRate, kBlock);
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> buffer(2, kBlock);
        double furthest = 0.0;
        for (std::size_t at = 0; at + kBlock <= input.left.size(); at += kBlock) {
            buffer.copyFrom(0, 0, input.left.data() + at, kBlock);
            buffer.copyFrom(1, 0, input.right.data() + at, kBlock);
            head.at(static_cast<double>(at) * kBpm / 60.0 / kRate, kBpm);
            processor->processBlock(buffer, midi);
            for (std::size_t s = 0; s < kBlock; ++s) {
                const auto i = static_cast<int>(s);
                furthest =
                    std::max({furthest, std::abs(static_cast<double>(buffer.getSample(0, i) - rendered.left[at + s])),
                              std::abs(static_cast<double>(buffer.getSample(1, i) - rendered.right[at + s]))});
            }
        }
        CHECK(furthest == 0.0);
    }
    CHECK(padsPresets == 39);
}

TEST_CASE("The editor's size survives a save and reload of the session", "[plugin][state]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    juce::MemoryBlock saved;
    {
        const auto edited = std::make_unique<LivecutAudioProcessor>();
        hba::host::setSessionEditorScale(hba::host::sessionTree(*edited), 1.25);
        edited->getStateInformation(saved);
    }
    const auto reloaded = std::make_unique<LivecutAudioProcessor>();
    REQUIRE_FALSE(hba::host::sessionEditorScale(hba::host::sessionTree(*reloaded)).has_value());
    reloaded->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK(hba::host::sessionEditorScale(hba::host::sessionTree(*reloaded)) == 1.25);
}

TEST_CASE("A session or a favourite naming a factory preset by its old name finds it by its new one",
          "[plugin][presets]") {
    const auto proc = makeProcessor();
    const auto keyOf = [](const auto& p) { return p.category + "/" + p.name; };
    const auto shipped = proc->presets.entries();
    for (const auto& renamed : lc::kRenamedFavourites) {
        INFO(renamed.was);
        CHECK(std::ranges::any_of(shipped, [&](const auto& p) { return keyOf(p) == renamed.is; }));
        CHECK(std::ranges::none_of(shipped, [&](const auto& p) { return keyOf(p) == renamed.was; }));
    }
    for (const auto& renamed : lc::kRenamedPresets) {
        INFO(renamed.was);
        juce::MemoryBlock saved;
        {
            const auto saving = makeProcessor();
            saving->presets.setCurrentName(std::string(renamed.was));
            saving->getStateInformation(saved);
        }
        const auto restored = makeProcessor();
        restored->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        CHECK(restored->presets.currentName() == renamed.is);
        const int index = restored->presets.currentIndex();
        REQUIRE(index >= 0);
        const auto& preset = shipped[static_cast<std::size_t>(index)];
        CHECK(preset.name == renamed.is);
        const std::string was = preset.category + "/" + std::string(renamed.was);
        const std::string is = preset.category + "/" + std::string(renamed.is);
        CHECK(std::ranges::any_of(lc::kRenamedFavourites, [&](const auto& r) { return r.was == was && r.is == is; }));
    }
}

TEST_CASE("Mutate varies only marked controls, stays within level limits, and undoes in one step", "[plugin][mutate]") {
    auto processor = makeProcessor();
    livecut::PluginModel model(*processor);
    REQUIRE(model.mutates());
    const auto levelNow = [&] {
        const auto vals = hba::host::modelValues(model);
        return model.mutateLevel(vals).value_or(hba::core::Level{});
    };
    const auto take = hba::host::probeMutate(model, 8, 0.5f, levelNow);
    CHECK(take.made >= 4);
    CHECK(take.overLimit == 0);
    CHECK(take.silent == 0);
    CHECK(take.unmarkedMoved == 0);
    CHECK(take.notOneStep == 0);
    CHECK(take.continuousMoved > 0);
}

TEST_CASE("Reseed keeps back/forward seed history with one-step undo", "[plugin][history]") {
    auto processor = makeProcessor();
    livecut::PluginModel model(*processor);
    const int s0 = static_cast<int>(std::lround(model.get(P::seed)));
    CHECK_FALSE(model.canStepSeed(-1));
    model.reseed();
    const int s1 = static_cast<int>(std::lround(model.get(P::seed)));
    CHECK(s1 != s0);
    REQUIRE(model.canStepSeed(-1));
    model.reseed();
    const int s2 = static_cast<int>(std::lround(model.get(P::seed)));
    CHECK(s2 != s1);
    model.stepSeed(-1);
    CHECK(static_cast<int>(std::lround(model.get(P::seed))) == s1);
    REQUIRE(model.canStepSeed(1));
    model.stepSeed(-1);
    CHECK(static_cast<int>(std::lround(model.get(P::seed))) == s0);
    model.stepSeed(1);
    CHECK(static_cast<int>(std::lround(model.get(P::seed))) == s1);
}

TEST_CASE("Legacy v3 session strips reader and fade after migrating so later edits persist across reloads",
          "[plugin][state]") {
    juce::MemoryBlock legacyState;
    {
        auto p = makeProcessor();
        auto state = p->getParameterState().copyState();
        state.setProperty("stateVersion", 2, nullptr);
        if (auto dc = state.getChildWithProperty("id", "declick"); dc.isValid())
            state.removeChild(dc, nullptr);
        juce::ValueTree oldFade("PARAM");
        oldFade.setProperty("id", "fade", nullptr);
        oldFade.setProperty("value", 5.5f, nullptr);
        state.appendChild(oldFade, nullptr);
        juce::ValueTree oldReader("PARAM");
        oldReader.setProperty("id", "reader", nullptr);
        oldReader.setProperty("value", 1.0f, nullptr); // Grain
        state.appendChild(oldReader, nullptr);
        if (const auto xml = state.createXml()) {
            const auto text = xml->toString();
            juce::AudioProcessor::copyXmlToBinary(*xml, legacyState);
            (void)text;
        }
    }
    // Load legacy state -> migrates to Flip + declick 5.5 ms.
    auto p = makeProcessor();
    p->setStateInformation(legacyState.getData(), static_cast<int>(legacyState.getSize()));
    CHECK(p->currentParams().choice(P::procedure) == static_cast<int>(lc::Procedure::flip));
    CHECK(p->currentParams()[P::declick] == Catch::Approx(5.5f));

    // User switches procedure to WarpCut and saves project again.
    setParam(*p, P::procedure, static_cast<float>(lc::Procedure::warpCut));
    juce::MemoryBlock resaved;
    p->getStateInformation(resaved);

    // Reloading the re-saved state must stay WarpCut (never revert to Flip).
    auto reloaded = makeProcessor();
    reloaded->setStateInformation(resaved.getData(), static_cast<int>(resaved.getSize()));
    CHECK(reloaded->currentParams().choice(P::procedure) == static_cast<int>(lc::Procedure::warpCut));
    CHECK(reloaded->currentParams()[P::declick] == Catch::Approx(5.5f));
}

TEST_CASE("Hold goes round the host's loop, a loop of one bar included, and a seek still lets go", "[plugin][hold]") {
    using Hold = livecut::engine::WetHold::State;
    const auto [bars, spectral, studio] =
        GENERATE(std::tuple{1, false, false}, std::tuple{2, false, false}, std::tuple{4, false, false},
                 std::tuple{1, true, false}, std::tuple{1, true, true});
    CAPTURE(spectral, studio);
    const int spill = GENERATE(0, 96); // a host that wraps on a block edge, and one whose block runs on past the end
    INFO(bars << " bars, " << spill << " frames past the end");
    Session session(240);
    useDefaults(*session.processor);
    setParam(*session.processor, P::spectral, spectral ? 1.0f : 0.0f);
    setParam(*session.processor, P::mode, studio ? 1.0f : 0.0f);
    session.processor->setNonRealtime(spectral);
    setParam(*session.processor, P::phraseMin, 1.0f);
    setParam(*session.processor, P::phraseMax, 1.0f);
    session.prepare();
    auto& processor = *session.processor;
    const double end = 4.0 * bars, past = spill / session.framesPerBeat();
    session.ppq = past;
    session.head.info.setIsLooping(true);
    session.head.info.setLoopPoints(juce::AudioPlayHead::LoopPoints{0.0, end});
    int held = 0, blocks = 0;
    std::vector<float> heard, last;
    const auto goRound = [&](int passes) {
        held = blocks = 0;
        for (int pass = 0; pass < passes; ++pass) {
            last = std::exchange(heard, {});
            do {
                const auto out = session.play(session.blockSize);
                heard.insert(heard.end(), out.begin(), out.end());
                held += processor.getDisplayState().hold.load() == Hold::held;
                ++blocks;
            } while (session.ppq < end - 1.0e-9);
            session.ppq -= end;
        }
    };
    goRound(2);
    setParam(processor, P::hold, 1.0f);
    goRound(4 / bars + 1);
    goRound(8 / bars);
    CHECK(held == blocks);
    // A held bar repeats whatever comes in, so each pass is the one before it.
    std::size_t apart = 0;
    for (std::size_t i = 0; i < heard.size(); ++i)
        apart += std::abs(heard[i] - last[i]) > 1.0e-3f;
    CHECK(apart == 0);

    session.ppq = 37.25;
    session.play(processor.getLatencySamples() + session.blockSize);
    CHECK(processor.getDisplayState().hold.load() == Hold::waiting);
}

TEST_CASE("A bar tile clicked under the host's bypass plays nothing, then or once the bypass ends",
          "[plugin][capture][audition]") {
    Session session(240);
    useDefaults(*session.processor);
    setParam(*session.processor, P::mode, GENERATE(0.0f, 1.0f));
    session.prepare();
    auto& processor = *session.processor;
    livecut::CapturedPhrase clip;
    clip.channels = {std::vector<float>(48000, 0.5f), std::vector<float>(48000, 0.5f)};
    clip.sampleRate = 48000.0;
    const auto loudest = [&](int blocks, bool bypassed) {
        float peak = 0.0f;
        juce::AudioBuffer<float> buffer(2, 240);
        juce::MidiBuffer midi;
        for (int block = 0; block < blocks; ++block) {
            buffer.clear();
            session.head.at(0.0, 120.0, false);
            bypassed ? processor.processBlockBypassed(buffer, midi) : processor.processBlock(buffer, midi);
            peak = std::max(peak, buffer.getMagnitude(0, 240));
        }
        return peak;
    };
    REQUIRE(processor.getAuditionPlayer().play(clip, 1, false));
    CHECK(loudest(40, false) > 0.2f); // a tile plays while the host is stopped
    CHECK(loudest(400, true) < 1.0e-4f);
    CHECK_FALSE(processor.getAuditionPlayer().isPlaying()); // the one the bypass cut off
    REQUIRE(processor.getAuditionPlayer().play(clip, 2, false));
    CHECK(loudest(40, true) < 1.0e-4f);
    CHECK(loudest(400, false) < 1.0e-4f);
    REQUIRE(processor.getAuditionPlayer().play(clip, 3, false));
    CHECK(loudest(40, false) > 0.2f);
}
