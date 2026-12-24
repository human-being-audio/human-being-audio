// SPDX-License-Identifier: GPL-3.0-or-later
// What a session keeps beside the parameters (hba/host/route_store.h, curve_store.h), built by hba_product_tests
// against each product's plug-in: a matrix route, a Motion curve and a macro's name, set through the editor's model,
// come back in a new instance. Then a route whose depth the host automates (depth_automation.h) sounds, rings, is
// drawn and is measured as one whose patch holds that depth, before and after the host prepares the plug-in again.
// Last, controllers a host sends in a block of no samples.
#include <hba/host/model_edits.h>
#include <hba/host/plugin_editor.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace {
struct Opened {
    std::unique_ptr<juce::AudioProcessor> processor{createPluginFilter()};
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    hba::kit::Model* model = nullptr;

    explicit Opened(const juce::MemoryBlock* session = nullptr) {
        REQUIRE(processor != nullptr);
        processor->prepareToPlay(48000.0, 512);
        if (session != nullptr)
            processor->setStateInformation(session->getData(), static_cast<int>(session->getSize()));
        editor.reset(processor->createEditorAndMakeActive());
        auto* host = dynamic_cast<hba::host::KitModelHost*>(editor.get());
        INFO("The editor is not an hba::host::StudioPluginEditor over a kit model, so this test cannot reach the model "
             "it draws.");
        REQUIRE(host != nullptr);
        model = host->kitModel();
        REQUIRE(model != nullptr);
        // Two instances are compared below. A host about to render offline is given the finished sound: what a preset
        // still makes on a thread of its own (Subprint's prints) is done when this returns.
        processor->setNonRealtime(true);
        processor->setNonRealtime(false);
    }

    // Macro 1 at the top of its travel, in the last slot, moves `dest` by `depth` of its reach. `live`: the depth the
    // host's first Route Depth holds it at instead.
    void route(int dest, float depth, std::optional<float> live = std::nullopt) const {
        auto& controls = *model->depthControls();
        const int slot = model->routeSlots() - 1, macro = model->macroParam(0);
        controls.assign(0, 0, {}, 0.0f);
        model->begin(macro);
        model->set(macro, model->param(macro).max);
        model->end(macro);
        hba::kit::Route route;
        route.source = model->macroSource(0);
        route.dest = dest;
        route.amount = depth;
        model->beginMatrixEdit();
        model->setRoute(slot, route);
        model->endMatrixEdit();
        if (live) {
            controls.assign(0, model->depthKey(slot), "Macro 1", depth);
            controls.move(0, *live);
            controls.finish();
        }
    }

    // `source` alone moves `dest`, by `depth` of its reach.
    void routeFrom(int source, int dest, float depth) const {
        hba::kit::Route route;
        route.source = source;
        route.dest = dest;
        route.amount = depth;
        model->beginMatrixEdit();
        model->setRoute(model->routeSlots() - 1, route);
        model->endMatrixEdit();
    }

    // Noise in every input, then every controller a source reads, the key heard() holds and a high one, sent `When`,
    // and what follows them.
    enum class When { never, emptyBlock, nextBlock };
    std::vector<float> heardAfterMidi(When when) const {
        constexpr int kBlock = 512;
        const int inputs = processor->getTotalNumInputChannels(), outputs = processor->getTotalNumOutputChannels();
        juce::AudioBuffer<float> audio(std::max(1, std::max(inputs, outputs)), kBlock);
        juce::MidiBuffer midi;
        juce::Random noise(575);
        std::vector<float> out;
        processor->prepareToPlay(48000.0, kBlock);
        for (int block = 0; block < 10; ++block) {
            if (block == 4 && when != When::never) {
                midi.addEvent(juce::MidiMessage::pitchWheel(1, 16383), 0);
                midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 127), 0);
                midi.addEvent(juce::MidiMessage::controllerEvent(1, 74, 127), 0);
                midi.addEvent(juce::MidiMessage::channelPressureChange(1, 127), 0);
                midi.addEvent(juce::MidiMessage::noteOn(1, 36, static_cast<std::uint8_t>(127)), 0);
                midi.addEvent(juce::MidiMessage::noteOn(1, 72, static_cast<std::uint8_t>(127)), 0);
                if (when == When::emptyBlock) {
                    juce::AudioBuffer<float> empty(audio.getArrayOfWritePointers(), audio.getNumChannels(), 0);
                    processor->processBlock(empty, midi);
                    midi.clear();
                }
            }
            audio.clear();
            for (int ch = 0; ch < inputs; ++ch)
                for (int i = 0; i < kBlock; ++i)
                    audio.setSample(ch, i, 0.5f * (noise.nextFloat() - 0.5f));
            processor->processBlock(audio, midi);
            midi.clear();
            for (int ch = 0; block >= 4 && ch < outputs; ++ch)
                out.insert(out.end(), audio.getReadPointer(ch), audio.getReadPointer(ch) + kBlock);
        }
        return out;
    }

    // The host prepares the plug-in, plays a moment, prepares it again as it does when its settings change, and plays
    // a held note over noise in every input: that.
    std::vector<float> heard() const {
        constexpr int kBlock = 512;
        juce::AudioBuffer<float> audio(
            std::max(1, std::max(processor->getTotalNumInputChannels(), processor->getTotalNumOutputChannels())),
            kBlock);
        juce::MidiBuffer midi;
        juce::Random noise(561);
        std::vector<float> out;
        const auto play = [&](int blocks, bool keep) {
            for (int block = 0; block < blocks; ++block) {
                audio.clear();
                for (int ch = 0; ch < processor->getTotalNumInputChannels(); ++ch)
                    for (int i = 0; i < kBlock; ++i)
                        audio.setSample(ch, i, 0.5f * (noise.nextFloat() - 0.5f));
                if (block == 0)
                    midi.addEvent(juce::MidiMessage::noteOn(1, 36, static_cast<std::uint8_t>(100)), 0);
                processor->processBlock(audio, midi);
                midi.clear();
                for (int ch = 0; keep && ch < processor->getTotalNumOutputChannels(); ++ch)
                    out.insert(out.end(), audio.getReadPointer(ch), audio.getReadPointer(ch) + kBlock);
            }
        };
        processor->prepareToPlay(48000.0, kBlock);
        play(4, false);
        processor->prepareToPlay(48000.0, kBlock);
        play(20, true);
        return out;
    }
};

float furthestApart(const std::vector<float>& a, const std::vector<float>& b) {
    float apart = a.size() == b.size() ? 0.0f : 1.0e3f;
    for (std::size_t i = 0; i < std::min(a.size(), b.size()); ++i)
        apart = std::max(apart, std::abs(a[i] - b[i]));
    return apart;
}
} // namespace

TEST_CASE("A route, a Motion curve and a macro's name set in the editor come back with the session",
          "[formats][state]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    juce::MemoryBlock session;
    hba::host::ModelEdits edits;
    {
        const Opened before;
        edits = hba::host::editModel(*before.model);
        if (edits.slot < 0 && edits.curve < 0 && edits.macro < 0)
            SKIP("the product has no matrix, Motion curves or macros");
        for (const auto& edit : hba::host::missingEdits(*before.model, edits)) {
            INFO("The model did not take " << edit << " as the editor sets it (hba/host/model_edits.h)");
            CHECK(edit.empty());
        }
        before.processor->getStateInformation(session);
    }
    const Opened after(&session);
    for (const auto& edit : hba::host::missingEdits(*after.model, edits)) {
        INFO(edit << " did not come back with the session: keep it in the state tree (hba::host::RouteStore, "
                     "CurveStore) and read it back in setStateInformation");
        CHECK(edit.empty());
    }
}

TEST_CASE("A Route Depth the host holds plays, rings, is drawn and is measured as the patch's own depth would be",
          "[automation][depth]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    constexpr float kPatch = 0.6f, kLive = -0.6f;
    const Opened patched, live, untouched;
    auto& model = *live.model;
    if (model.routeSlots() < 1 || model.macroCount() < 1 || model.depthControls() == nullptr)
        SKIP("the product has no matrix");
    const auto destinations = model.destinations();

    // Its tail and its pictures at rest, for every destination.
    std::string wrong;
    for (const int dest : destinations) {
        patched.route(dest, kLive);
        live.route(dest, kPatch, kLive);
        REQUIRE(model.route(model.routeSlots() - 1).amount == Catch::Approx(kLive).margin(1.0e-4));
        const double tails[]{patched.processor->getTailLengthSeconds(), live.processor->getTailLengthSeconds()};
        if (std::abs(tails[0] - tails[1]) > 1.0e-3 * (1.0 + std::abs(tails[0])))
            wrong += "\n  the tail with " + model.destName(dest) + " routed is " + std::to_string(tails[1]) +
                     " s, not " + std::to_string(tails[0]);
        patched.model->refreshVisuals();
        model.refreshVisuals();
        const float shown[]{patched.model->played(dest), model.played(dest)};
        if (std::abs(shown[0] - shown[1]) > 1.0e-3f * (1.0f + std::abs(shown[0])))
            wrong += "\n  " + model.destName(dest) + " is drawn at " + std::to_string(shown[1]) + ", not " +
                     std::to_string(shown[0]);
    }
    INFO("Work a tail out from StudioProcessor::playedRoutes(), and draw from TypedModel::routesNow():" << wrong);
    CHECK(wrong.empty());

    // Its sound, through the first destination the two depths set clearly apart.
    for (const int dest : destinations) {
        patched.route(dest, kLive);
        untouched.route(dest, kPatch);
        const auto asked = patched.heard();
        if (const float between = furthestApart(asked, untouched.heard()); between > 0.05f) {
            live.route(dest, kPatch, kLive);
            INFO("Macro 1 to " << model.destName(dest)
                               << ", in processBlock after a second prepareToPlay: give the "
                                  "engine DepthAutomation::prepared(store, audioRoutes_) in prepareToPlay");
            CHECK(furthestApart(asked, live.heard()) < 0.25f * between);

            std::vector<float> values;
            for (int id = 0; id < model.paramCount(); ++id)
                values.push_back(model.get(id));
            const auto measured = model.mutateLevel(values), as = patched.model->mutateLevel(values);
            REQUIRE(measured.has_value() == as.has_value());
            if (measured) {
                INFO("Render Mutate's level check from StudioProcessor::playedRoutes()");
                CHECK(measured->peakDb == Catch::Approx(as->peakDb).margin(0.05));
                CHECK(measured->rmsDb == Catch::Approx(as->rmsDb).margin(0.05));
            }
            return;
        }
    }
    SKIP("no destination a route from Macro 1 moves is heard in a fifth of a second");
}

TEST_CASE("Controllers sent in a block of no samples move what they are routed to as ones in the next block do",
          "[midi][matrix]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const Opened empty, next, still;
    const auto& model = *still.model;
    if (model.routeSlots() < 1 || model.macroCount() < 1)
        SKIP("the product has no matrix");

    // The first destination that is clearly heard at either end.
    int heard = -1;
    for (const int dest : model.destinations()) {
        empty.route(dest, -0.6f);
        next.route(dest, 0.6f);
        if (furthestApart(empty.heard(), next.heard()) > 0.05f) {
            heard = dest;
            break;
        }
    }
    if (heard < 0)
        SKIP("no route is heard in a new instance");

    std::string lost;
    int moved = 0;
    for (int source = 1; source < model.sourceCount(); ++source) {
        for (const auto* opened : {&empty, &next, &still})
            opened->routeFrom(source, heard, 0.8f);
        const auto asked = next.heardAfterMidi(Opened::When::nextBlock);
        const float between = furthestApart(asked, still.heardAfterMidi(Opened::When::never));
        if (between < 0.02f)
            continue; // no controller moves this one
        ++moved;
        if (furthestApart(asked, empty.heardAfterMidi(Opened::When::emptyBlock)) > 0.25f * between)
            lost += " " + std::string(model.source(source).name);
    }
    INFO("In a block of no samples processBlock still hands its MIDI on (hba::host::takeMidi, or renderMidiBlock after "
         "the parameters). Lost, routed to "
         << model.destName(heard) << ":" << lost);
    CHECK(moved > 0);
    CHECK(lost.empty());
}
