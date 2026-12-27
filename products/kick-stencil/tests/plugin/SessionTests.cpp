// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the host sees and keeps: the parameters as the host lists them, typed values, the session (routes with
// their maps, macro names, curves, macros), 1.x sessions, undo steps and balanced gestures.
#include "PluginModel.h"
#include "PluginProcessor.h"
#include "dt/preset.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <hba/core/wav.h>
#include <hba/host/message_thread.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

using Catch::Approx;

namespace {
// Counts each parameter's open gestures as the host sees them, and the changes made outside one.
struct GestureCounter final : juce::AudioProcessorListener {
    std::map<int, int> open;
    int begins = 0;
    int unbracketed = 0;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int index, float) override {
        if (open[index] <= 0)
            ++unbracketed;
    }
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override {}
    void audioProcessorParameterChangeGestureBegin(juce::AudioProcessor*, int index) override {
        ++open[index];
        ++begins;
    }
    void audioProcessorParameterChangeGestureEnd(juce::AudioProcessor*, int index) override { --open[index]; }
    bool balanced() const {
        for (const auto& [index, count] : open)
            if (count != 0)
                return false;
        return true;
    }
};

dt::ModRoute envRoute() {
    dt::ModRoute r;
    r.source = dt::ModSource::env1;
    r.dest = *dt::modDestFor(dt::ParamId::beaterTone);
    r.amount = -0.6f;
    r.map = hba::dsp::maps::make({{0.0f, 0.0f, 0.3f, hba::dsp::Segment::smooth}, {0.7f, 1.0f}});
    return r;
}
} // namespace

TEST_CASE("Kick Stencil shows the host its macros first and musical controls", "[plugin][host]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    dt::PluginProcessor proc;
    const auto& params = proc.getParameters();
    REQUIRE(params.size() == static_cast<int>(dt::kParamCount) + hba::core::kDepthSlots);
    int automatable = 0;
    for (auto* p : params)
        automatable += p->isAutomatable() ? 1 : 0;
    CHECK(automatable == dt::kAutomatableCount + hba::core::kDepthSlots);
    for (int k = 0; k < dt::kMacroCount; ++k) {
        auto* macro = dynamic_cast<juce::RangedAudioParameter*>(params[k]);
        REQUIRE(macro != nullptr);
        CHECK(macro->paramID == "macro" + juce::String(k + 1));
        CHECK(macro->isAutomatable());
    }
    for (const char* musical : {"keyTrack", "chokeMode", "zeroCross", "headroomMode", "seqRun"})
        CHECK(proc.state.getParameter(musical)->isAutomatable());
    for (const char* setup : {"quality", "refBassMode"})
        CHECK_FALSE(proc.state.getParameter(setup)->isAutomatable());
}

TEST_CASE("Kick Stencil reads values typed into the host the way it shows them", "[plugin][host]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    dt::PluginProcessor proc;
    const auto read = [&](const char* key, const char* text) {
        auto* p = proc.state.getParameter(key);
        return p->convertFrom0to1(p->getValueForText(text));
    };
    CHECK(read("beaterTone", "2.4k") == Approx(2400.0f).margin(1.0f));
    CHECK(read("lengthMs", "0.3 s") == Approx(300.0f).margin(0.5f));
    CHECK(read("outputDb", "-3 dB") == Approx(-3.0f).margin(0.01f));
    CHECK(read("punchAmt", "40%") == Approx(0.40f).margin(1e-4f));
    CHECK(read("tuneHz", "A1") == Approx(55.0f).margin(0.01f));
    CHECK(read("phaseRotate", "90") == Approx(90.0f).margin(0.01f));
    // And shows them the way the editor does.
    auto* tune = proc.state.getParameter("tuneHz");
    CHECK(tune->getText(tune->convertTo0to1(55.0f), 64) == "55.0 Hz A1");
}

TEST_CASE("A Kick Stencil session keeps its routes with their maps, macro names, curves and macros",
          "[plugin][recall]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    dt::PluginProcessor source;
    dt::PluginModel model(source);
    model.beginMatrixEdit();
    model.setModRoute(9, envRoute());
    model.endMatrixEdit();
    model.setMacroName(2, "Boom");
    auto curve = hba::dsp::curves::make({{0.0f, 0.2f}, {0.5f, 0.9f, -0.4f}, {0.9f, 0.0f}});
    model.beginCurveEdit();
    model.setModCurve(1, curve);
    model.endCurveEdit();
    model.begin(dt::ParamId::macro3);
    model.set(dt::ParamId::macro3, 0.45f);
    model.end(dt::ParamId::macro3);

    juce::MemoryBlock blob;
    source.getStateInformation(blob);
    dt::PluginProcessor restored;
    restored.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(restored.routes() == source.routes());
    CHECK(restored.routes()[9] == envRoute());
    CHECK(restored.macroNames()[2] == "Boom");
    CHECK(restored.curves.all()[1] == curve);
    CHECK(restored.currentParams()[dt::ParamId::macro3] == Approx(0.45f).margin(1e-5f));
    CHECK(restored.currentPatch() == source.currentPatch());
    // Saved under the exact session property keys Kick Stencil has always written, each part once.
    CHECK(source.state.state.hasProperty("KickStencilStateJson"));
    CHECK(source.state.state.hasProperty("KickStencilRoutesJson"));
    CHECK(source.state.state.hasProperty("KickStencilModCurvesJson"));
    CHECK(source.state.state.hasProperty("KickStencilMacroNamesJson"));
    const auto bundle = source.state.state.getProperty("KickStencilStateJson").toString();
    CHECK(bundle.contains("pitchCurve"));
    CHECK_FALSE(bundle.contains("modMatrix"));
    CHECK_FALSE(bundle.contains("env1Curve"));
}

TEST_CASE("An older Kick Stencil 2 session, a whole preset where the curves and pattern are, still loads",
          "[plugin][recall]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    dt::PluginProcessor source;
    dt::Preset older;
    hba::dsp::insertEnvelopeNode(older.pitchCurve, 0.42f, 0.24f, -0.3f, hba::dsp::EnvSegment::exp);
    older.pattern.steps[5] = {100, 1, 2};
    older.routes = {}; // the routes property's are the ones that play
    auto session = source.state.copyState();
    session.setProperty("KickStencilStateJson", juce::String(dt::serializePreset(older)), nullptr);
    juce::MemoryBlock blob;
    juce::AudioProcessor::copyXmlToBinary(*session.createXml(), blob);

    dt::PluginProcessor restored;
    restored.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(restored.kick.pitchCurve() == older.pitchCurve);
    CHECK(restored.kick.pattern() == older.pattern);
    CHECK(restored.routes() == source.routes());
}

TEST_CASE("Route, curve and name edits are each one undo step, with their maps", "[plugin][history]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    dt::PluginProcessor proc;
    dt::PluginModel model(proc);
    const auto before = proc.routes();

    model.beginMatrixEdit();
    model.setModRoute(9, envRoute());
    auto moved = envRoute();
    moved.amount = -0.2f;
    model.setModRoute(9, moved); // a drag: many sets, one step
    model.endMatrixEdit();
    REQUIRE(model.canUndo());
    model.undo();
    CHECK(proc.routes() == before);
    CHECK_FALSE(model.canUndo());
    model.redo();
    CHECK(proc.routes()[9] == moved);

    // A matrix edit that changed nothing leaves no step; an unchanged name records none.
    model.undo();
    model.beginMatrixEdit();
    model.endMatrixEdit();
    CHECK_FALSE(model.canUndo());
    const auto preset = model.macroName(0); // the first factory preset's own name for it
    model.setMacroName(0, preset);
    CHECK_FALSE(model.canUndo());
    REQUIRE(preset != "Thump");
    model.setMacroName(0, "Thump");
    REQUIRE(model.canUndo());
    model.undo();
    CHECK(model.macroName(0) == preset);
    // A curve grabbed and let go unchanged leaves no step either.
    while (model.canUndo())
        model.undo();
    model.beginCurveEdit();
    model.setModCurve(0, model.modCurve(0));
    model.endCurveEdit();
    CHECK_FALSE(model.canUndo());
}

TEST_CASE("A starting point and a Mutate are one undo step each, with balanced gestures", "[plugin][history]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    dt::PluginProcessor proc;
    GestureCounter gestures;
    proc.addListener(&gestures);
    dt::PluginModel model(proc);
    const auto start = proc.currentParams();

    model.applyArchetype(1);
    CHECK(gestures.balanced());
    CHECK(gestures.begins > 0);
    CHECK(gestures.unbracketed == 0);                  // every value it changed, inside a gesture the host sees
    CHECK(proc.presets.currentName() == "Twin-T 808"); // the name the menu's "Start from" lists
    REQUIRE(model.canUndo());
    model.undo();
    CHECK_FALSE(model.canUndo());
    CHECK(proc.currentParams()[dt::ParamId::tuneHz] == Approx(start[dt::ParamId::tuneHz]).margin(1e-3f));

    REQUIRE(model.mutate(1u));
    CHECK(gestures.balanced());
    CHECK(gestures.begins > 0);
    model.undo();
    CHECK_FALSE(model.canUndo());

    model.begin(dt::ParamId::drive);
    model.set(dt::ParamId::drive, 0.8f);
    model.end(dt::ParamId::drive);
    model.beginNudge(dt::ParamId::punchAmt);
    model.set(dt::ParamId::punchAmt, 0.3f);
    model.end(dt::ParamId::punchAmt);
    CHECK(gestures.balanced());
    proc.removeListener(&gestures);
}

TEST_CASE("A Quality change leaves Undo and Redo as they were", "[plugin][history]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    dt::PluginProcessor proc;
    dt::PluginModel model(proc);
    model.begin(dt::ParamId::drive);
    model.set(dt::ParamId::drive, 0.8f);
    model.end(dt::ParamId::drive);
    model.undo();
    REQUIRE(model.canRedo());

    const float quality = model.get(dt::ParamId::quality);
    model.begin(dt::ParamId::quality);
    model.set(dt::ParamId::quality, quality < 0.5f ? 1.0f : 0.0f);
    model.end(dt::ParamId::quality);
    CHECK(model.canRedo());
    model.beginNudge(dt::ParamId::quality);
    model.set(dt::ParamId::quality, quality);
    model.end(dt::ParamId::quality);
    CHECK(model.canRedo());
    CHECK_FALSE(model.canUndo());
    model.redo();
    CHECK(model.get(dt::ParamId::drive) == Approx(0.8f).margin(1e-4f));
}

TEST_CASE("A Kick Stencil 1.x session plays as it did: its velocity laws become routes, its decays times",
          "[plugin][recall]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    // A 1.x session: parameters in their 1.x meaning, no routes, no macros or new parameters.
    juce::ValueTree session("KickStencil");
    const auto param = [&](const char* id, float value) {
        juce::ValueTree node("PARAM");
        node.setProperty("id", id, nullptr);
        node.setProperty("value", value, nullptr);
        session.appendChild(node, nullptr);
    };
    param("tuneHz", 49.0f);
    param("beaterTone", 3000.0f);
    param("noiseHz", 4000.0f);
    param("fmDecayMs", 10.0f);
    param("noiseDecayMs", 15.0f);
    param("velToPunch", 0.4f);
    juce::MemoryBlock blob;
    juce::AudioProcessor::copyXmlToBinary(*session.createXml(), blob);

    // Loaded into an instance whose newer parameters are in use: they start from their defaults.
    dt::PluginProcessor proc;
    proc.state.getParameter("macro1")->setValueNotifyingHost(0.7f);
    proc.state.getParameter("force")->setValueNotifyingHost(0.2f);
    proc.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    const auto p = proc.currentParams();
    CHECK(p[dt::ParamId::tuneHz] == Approx(49.0f).margin(0.01f));
    CHECK(p[dt::ParamId::beaterTone] == Approx(3900.0f).margin(0.5f));
    CHECK(p[dt::ParamId::noiseHz] == Approx(4800.0f).margin(0.5f));
    CHECK(p[dt::ParamId::fmDecayMs] == Approx(69.08f).margin(0.01f));
    CHECK(p[dt::ParamId::noiseDecayMs] == Approx(103.62f).margin(0.01f));
    CHECK(p[dt::ParamId::macro1] == 0.0f);
    CHECK(p[dt::ParamId::force] == 1.0f);
    const auto routes = proc.routes();
    CHECK(routes == dt::defaultRoutes(0.4f));
    CHECK(routes[0].amount == Approx(0.22f));
}

TEST_CASE("A WAV bounce plays the routes", "[plugin][export]") {
    // The export request carries the patch; the bounce renders it.
    dt::Patch plain;
    plain.routes = {};
    dt::Patch routed = plain;
    routed.routes[0] = envRoute();
    std::vector<float> a, b, l, r;
    const auto p = dt::Params::defaults();
    dt::Engine::renderOffline(p, plain, nullptr, 48000.0, 172.0, false, 0, a, r);
    dt::Engine::renderOffline(p, routed, nullptr, 48000.0, 172.0, false, 0, b, l);
    REQUIRE(a.size() == b.size());
    double diff = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i)
        diff = std::max(diff, static_cast<double>(std::abs(a[i] - b[i])));
    CHECK(diff > 1.0e-3);
    dt::ExportRequest request;
    CHECK(request.patch == dt::Patch{});
}

TEST_CASE("A WAV bounce plays the mod wheel where the player has it", "[plugin][export]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto folder =
        juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("dt-wheel-" + juce::Uuid().toString());
    REQUIRE(folder.createDirectory());
    {
        dt::PluginProcessor processor;
        processor.prepareToPlay(48000.0, 512);
        processor.resampler.setDirectory(folder);
        dt::PluginModel model(processor);
        for (int slot = 0; slot < dt::kModSlotCount; ++slot)
            model.setModRoute(slot, {});
        const auto tune = *dt::modDestFor(dt::ParamId::tuneHz);
        model.setModRoute(0, {dt::ModSource::wheel, tune, 0.5f, {}});
        const auto wheel = [&](int value) {
            juce::AudioBuffer<float> audio(processor.getTotalNumOutputChannels(), 512);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, value), 0);
            processor.processBlock(audio, midi);
        };
        const auto bounce = [&](dt::ui::ExportKind kind) {
            processor.resampler.invalidate();
            model.startExport(kind);
            REQUIRE(hba::host::runMessageThreadUntil(
                [&] { return processor.resampler.state() == dt::ui::ExportState::ready; }, 30.0));
            const auto wav = hba::core::readWav(processor.resampler.file().getFullPathName().toStdString());
            REQUIRE(wav);
            return wav->interleaved;
        };
        using Kind = dt::ui::ExportKind;
        wheel(0);
        const auto hitAtRest = bounce(Kind::hit);
        const auto loopAtRest = bounce(Kind::loop);
        model.refreshVisuals();
        REQUIRE(model.exportState(Kind::loop) == dt::ui::ExportState::ready);
        wheel(127);
        model.refreshVisuals();
        juce::Thread::sleep(static_cast<int>(dt::PluginModel::kExportSettleMs) + 50);
        model.refreshVisuals();
        CHECK(model.exportState(Kind::loop) == dt::ui::ExportState::idle);
        const auto routed = bounce(Kind::hit);
        CHECK(bool(routed != hitAtRest));
        CHECK(bool(bounce(Kind::loop) != loopAtRest));
        {
            // The same hit from an engine whose wheel is up, its latency dropped.
            dt::Engine live;
            live.prepare(48000.0, 256, dt::kBounceOversampling);
            live.setPatch(processor.currentPatch());
            live.setModWheel(1.0f);
            auto params = processor.currentParams();
            params[dt::ParamId::humanize] = 0.0f;
            params[dt::ParamId::seqRun] = 0.0f;
            params[dt::ParamId::refBassMode] = 0.0f;
            live.triggerSlot(params.choice(dt::ParamId::activeSlot), dt::kFullVelocity);
            const auto latency = static_cast<std::size_t>(live.latencySamples());
            std::vector<float> l(routed.size() / 2 + latency), r(l.size());
            for (std::size_t at = 0; at < l.size(); at += 256)
                live.process(params, {processor.lastBpm(), 0.0, false}, l.data() + at, r.data() + at,
                             static_cast<int>(std::min<std::size_t>(256, l.size() - at)));
            float off = 0.0f;
            for (std::size_t i = 0; i + latency < l.size(); ++i)
                off = std::max(off, std::abs(routed[2 * i] - l[i + latency]));
            CHECK(off < 1.0e-5f);
        }
        wheel(0);
        CHECK(bool(bounce(Kind::hit) == hitAtRest));

        // With no route from the wheel, it plays Macro 1.
        model.setModRoute(0, {dt::macroSource(0), tune, 0.5f, {}});
        model.set(dt::macroParam(0), 0.0f);
        wheel(127);
        const auto wheelUp = bounce(Kind::hit);
        CHECK(bool(wheelUp != hitAtRest));
        wheel(0);
        model.set(dt::macroParam(0), 1.0f);
        CHECK(bool(bounce(Kind::hit) == wheelUp));
    }
    folder.deleteRecursively();
}

TEST_CASE("A double-click on a step is one undo step with the click it follows", "[plugin][history]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    dt::PluginProcessor processor;
    dt::PluginModel model(processor);
    const auto stepAt = [&model] { return model.pattern().steps[3].velocity; };
    const auto edit = [&model](bool joined, std::uint8_t velocity) {
        auto pat = model.pattern();
        pat.steps[3].velocity = velocity;
        if (joined)
            model.beginJoinedPatternEdit();
        else
            model.beginPatternEdit();
        model.setPattern(pat);
        model.endPatternEdit();
    };
    const auto original = stepAt();
    edit(false, 100); // a step there, its own undo step

    // The first click paints it to 80, the second (a double-click) clears it: one step back to 100.
    edit(false, 80);
    edit(true, 0);
    CHECK(stepAt() == 0);
    model.undo();
    CHECK(stepAt() == 100);
    model.undo();
    CHECK(stepAt() == original);
    CHECK_FALSE(model.canUndo());

    // A first click that changes nothing leaves no step to join: the clear is a step of its own.
    model.redo();
    REQUIRE(stepAt() == 100);
    edit(false, 100);
    edit(true, 0);
    model.undo();
    CHECK(stepAt() == 100);
}

TEST_CASE("A dropped click raises the Sample mix in a gesture of its own, after a gliding control lets go",
          "[plugin][history]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    dt::PluginProcessor processor;
    dt::PluginModel model(processor);
    GestureCounter gestures;
    processor.addListener(&gestures);
    std::vector<dt::ParamId> settled;
    int beginsAtSettle = -1;
    model.settle = [&](dt::ParamId id) {
        settled.push_back(id);
        beginsAtSettle = gestures.begins;
    };
    juce::TemporaryFile wav(".wav");
    std::array<float, 512> samples{};
    samples[40] = 0.8f;
    REQUIRE(hba::core::writeWavFloat(wav.getFile().getFullPathName().toStdString(), samples, 1, 48000));
    REQUIRE(model.get(dt::ParamId::clickWavMix) < 0.05f);
    REQUIRE(model.loadClickFile(wav.getFile()));
    CHECK(settled == std::vector<dt::ParamId>{dt::ParamId::clickWavMix});
    CHECK(beginsAtSettle == 0); // let go before its gesture began
    CHECK(gestures.begins == 1);
    CHECK(gestures.balanced());
    CHECK(model.get(dt::ParamId::clickWavMix) == Approx(0.65f).margin(1.0e-4));
    processor.removeListener(&gestures);
    model.settle = nullptr;
}
