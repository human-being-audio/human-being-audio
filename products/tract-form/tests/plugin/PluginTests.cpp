#include "PluginEditor.h"
#include "PluginModel.h"
#include "PluginProcessor.h"
#include "tf/renamed.h"
#include <hba/core/test/renamed.h>
#include <hba/host/editor_scale.h>
#include <hba/host/render_quality_probe.h>
#include <memory>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <string_view>
#include <thread>
#include <vector>

#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#endif

#if JUCE_MAC
#include <CoreFoundation/CoreFoundation.h>
#include <atomic>
#include <pthread.h>
// libmalloc calls this hook, when set, for every allocation and free. It is how
// Apple's own memory tools watch a process, and it sees malloc as well as new.
extern "C" void (*malloc_logger)(uint32_t type, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uint32_t);
#endif

#if !JUCE_MAC
// JUCE's own dispatch step (juce_Messaging_linux.cpp / juce_Messaging_windows.cpp), which its modal
// runDispatchLoopUntil wraps.
namespace juce::detail {
bool dispatchNextMessageOnSystemQueue(bool returnIfNoPendingMessages);
}
#endif

using Catch::Approx;
using namespace tf;

namespace {
constexpr double kSampleRate = 48000.0;
constexpr int kBlock = 512;

struct Host {
    juce::ScopedJuceInitialiser_GUI juce;
    PluginProcessor processor;
    juce::AudioBuffer<float> buffer { 2, kBlock };

    Host() {
        processor.setPlayConfigDetails(0, 2, kSampleRate, kBlock);
        processor.prepareToPlay(kSampleRate, kBlock);
    }

    // Runs `blocks` blocks; `first` is delivered at the start of the first one.
    float run(int blocks, const juce::MidiMessage* first = nullptr) {
        float peak = 0.0f;
        for (int i = 0; i < blocks; ++i) {
            juce::MidiBuffer midi;
            if (i == 0 && first != nullptr) midi.addEvent(*first, 0);
            buffer.clear();
            processor.processBlock(buffer, midi);
            peak = std::max(peak, buffer.getMagnitude(0, kBlock));
        }
        return peak;
    }
};

#if JUCE_MAC
// Counts this thread's allocations while one is alive. Avoids thread_local inside
// malloc_logger because Darwin allocates TLS lazily via malloc on background threads.
class AllocationCount {
  public:
    AllocationCount() {
        owner_.store(pthread_self(), std::memory_order_release);
        count_.store(0, std::memory_order_relaxed);
        active_.store(true, std::memory_order_release);
        malloc_logger = [](uint32_t type, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uint32_t) {
            constexpr uint32_t allocation = 2;
            if ((type & allocation) != 0 && active_.load(std::memory_order_acquire) &&
                pthread_equal(pthread_self(), owner_.load(std::memory_order_acquire))) {
                count_.fetch_add(1, std::memory_order_relaxed);
            }
        };
    }
    ~AllocationCount() {
        active_.store(false, std::memory_order_release);
        malloc_logger = nullptr;
    }
    int get() const { return count_.load(std::memory_order_relaxed); }

  private:
    static std::atomic<bool> active_;
    static std::atomic<pthread_t> owner_;
    static std::atomic<int> count_;
};
std::atomic<bool> AllocationCount::active_{false};
std::atomic<pthread_t> AllocationCount::owner_{};
std::atomic<int> AllocationCount::count_{0};
#endif

// Runs every callback already queued for the message thread, without a modal loop (the plugin is
// built with JUCE_MODAL_LOOPS_PERMITTED=0): a marker queued behind them ends the run when its turn comes.
void runMessageLoop() {
#if JUCE_MAC
    REQUIRE(juce::MessageManager::callAsync([] { CFRunLoopStop(CFRunLoopGetCurrent()); }));
    CFRunLoopRun();
#else
    bool reached = false;
    REQUIRE(juce::MessageManager::callAsync([&reached] { reached = true; }));
    while (!reached)
        juce::detail::dispatchNextMessageOnSystemQueue(false);
#endif
}

// Where this thread's stack stands: a call made inside another sits lower, on every platform the studio builds for.
std::uintptr_t stackPosition() {
#if defined(_MSC_VER) && !defined(__clang__)
    return reinterpret_cast<std::uintptr_t>(_AddressOfReturnAddress());
#else
    return reinterpret_cast<std::uintptr_t>(__builtin_frame_address(0));
#endif
}

float bandHz(int band) {
    return 20.0f * std::pow(1000.0f, (static_cast<float>(band) + 0.5f) / ui::Visuals::kSpectrumBands);
}
}

namespace kitflow {
// The editor edits the matrix and the names the way the kit does: an edit begins one undo step (only
// when something changes), then sets each slot; each rename is a step of its own.
tf::ModRoutes routesOf(const tf::ui::Model& m) {
    tf::ModRoutes r{};
    for (int i = 0; i < tf::kModSlotCount; ++i)
        r[static_cast<std::size_t>(i)] = m.modRoute(i);
    return r;
}
void setRoutes(tf::ui::Model& m, const tf::ModRoutes& r) {
    if (routesOf(m) == r)
        return;
    m.beginMatrixEdit();
    for (int i = 0; i < tf::kModSlotCount; ++i)
        m.setModRoute(i, r[static_cast<std::size_t>(i)]);
}
tf::MacroNames namesOf(const tf::ui::Model& m) {
    tf::MacroNames n{};
    for (int k = 0; k < tf::kMacroCount; ++k)
        n[static_cast<std::size_t>(k)] = m.macroName(k);
    return n;
}
void setNames(tf::ui::Model& m, const tf::MacroNames& n) {
    for (int k = 0; k < tf::kMacroCount; ++k)
        m.setMacroName(k, n[static_cast<std::size_t>(k)]);
}
} // namespace kitflow

TEST_CASE("a note sounds and silence returns after it") {
    Host host;
    CHECK(host.run(8) == 0.0f);

    const auto on = juce::MidiMessage::noteOn(1, 29, 1.0f);
    CHECK(host.run(60, &on) > 0.1f);

    const auto off = juce::MidiMessage::noteOff(1, 29);
    host.run(60, &off);
    CHECK(host.run(8) == 0.0f);
}

TEST_CASE("the interface sees what is playing") {
    Host host;
    PluginModel model(host.processor);

    const auto on = juce::MidiMessage::noteOn(1, 29, 1.0f);
    host.run(4, &on);
    model.refreshVisuals(); // drain the start-up
    host.run(40);
    model.refreshVisuals();
    const auto& visuals = model.visuals();

    CHECK(visuals.gate);
    CHECK(visuals.note == 29);
    CHECK(visuals.hz == Approx(43.65f).margin(0.5f));

    // The scope is locked to the master: it starts at a rising zero crossing.
    CHECK(std::abs(visuals.scopeMaster[0]) < 0.1f);
    CHECK(visuals.scopeMaster[ui::Visuals::kScopePoints / 8] > 0.5f);
    CHECK(*std::max_element(visuals.scopeOut.begin(), visuals.scopeOut.end()) > 0.05f);

    // The loudest thing below 100 Hz is the sub at the note's pitch.
    int loudest = 0;
    for (int band = 0; bandHz(band) < 100.0f; ++band)
        if (visuals.spectrumDb[static_cast<std::size_t>(band)] > visuals.spectrumDb[static_cast<std::size_t>(loudest)]) loudest = band;
    CHECK(bandHz(loudest) == Approx(43.65f).margin(8.0f));
    CHECK(visuals.spectrumDb[static_cast<std::size_t>(loudest)] > -30.0f);

    CHECK(visuals.peakDbLeft > -30.0f);
    CHECK(visuals.correlation > 0.0f);
}

TEST_CASE("the plugin reports the engine's latency") {
    Host host;
    CHECK(host.processor.getLatencySamples() > 0);
    CHECK(host.processor.getLatencySamples() < 256);
}

TEST_CASE("state survives a save and restore") {
    Host host;
    PluginModel model(host.processor);
    model.set(ParamId::coupling, 0.25f);
    model.set(ParamId::tractMode, 2.0f);
    model.set(ParamId::mod2Depth, -0.5f);

    juce::MemoryBlock saved;
    host.processor.getStateInformation(saved);

    Host restored;
    restored.processor.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    PluginModel restoredModel(restored.processor);
    CHECK(restoredModel.get(ParamId::coupling) == Approx(0.25f));
    CHECK(restoredModel.get(ParamId::tractMode) == Approx(2.0f));
    CHECK(restoredModel.get(ParamId::mod2Depth) == Approx(-0.5f));
    CHECK(restoredModel.presetName() == model.presetName());
}

TEST_CASE("a session without a parameter restores that parameter's default") {
    // A session saved before aModel and stack existed, loaded into an edited instance.
    // APVTS gives each parameter missing from the restored tree an empty PARAM
    // child, and adding it applies the parameter's default.
    Host saved;
    juce::MemoryBlock block;
    saved.processor.getStateInformation(block);
    auto xml = juce::AudioProcessor::getXmlFromBinary(block.getData(), static_cast<int>(block.getSize()));
    REQUIRE(xml != nullptr);
    for (const char* id : {"aModel", "stack"}) {
        auto* param = xml->getChildByAttribute("id", id);
        REQUIRE(param != nullptr);
        xml->removeChildElement(param, true);
    }
    juce::MemoryBlock old;
    juce::AudioProcessor::copyXmlToBinary(*xml, old);

    Host host;
    PluginModel model(host.processor);
    model.set(ParamId::aModel, 3.0f);
    model.set(ParamId::stack, 4.0f);
    model.set(ParamId::coupling, 0.25f);
    host.processor.setStateInformation(old.getData(), static_cast<int>(old.getSize()));
    CHECK(model.get(ParamId::aModel) == Approx(spec(ParamId::aModel).def));
    CHECK(model.get(ParamId::stack) == Approx(spec(ParamId::stack).def));
    CHECK(host.processor.currentParams()[ParamId::stack] == Approx(spec(ParamId::stack).def));
    CHECK(model.get(ParamId::coupling) == Approx(spec(ParamId::coupling).def));
}

TEST_CASE("every factory preset loads") {
    Host host;
    PluginModel model(host.processor);
    std::vector<std::string> names;
    for (const auto& preset : model.presets()) names.push_back(preset.name);
    REQUIRE(names.size() >= 28);

    for (int i = 0; i < static_cast<int>(names.size()); ++i) {
        model.loadPreset(i);
        CHECK(model.presetName() == names[static_cast<std::size_t>(i)]);
    }

    // Stepping wraps around both ends.
    model.loadPreset(0);
    model.stepPreset(-1);
    CHECK(model.presetName() == names.back());
    model.stepPreset(1);
    CHECK(model.presetName() == names.front());
}

TEST_CASE("the parameter the host sees maps exactly like the core table") {
    Host host;
    PluginModel model(host.processor);
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto id = static_cast<ParamId>(i);
        CAPTURE(kParams[i].key);
        CHECK(model.get(id) == Approx(kParams[i].def).margin(1e-3));
        model.set(id, kParams[i].max);
        CHECK(model.get(id) == Approx(kParams[i].max).margin(1e-3));
        model.set(id, kParams[i].min);
        CHECK(model.get(id) == Approx(kParams[i].min).margin(1e-3));
    }
}

TEST_CASE("a drawn curve is saved with the session and with a preset's modulator") {
    Host host;
    PluginModel model(host.processor);
    const Curve drawn = curves::make({ { 0.0f, -1.0f, 0.4f, Segment::line }, { 0.5f, 1.0f, 0.0f, Segment::hold } });
    model.set(modParam(2, ModField::shape), static_cast<float>(ModShape::custom));
    model.setModCurve(2, drawn);
    model.setModCurve(5, drawn);
    CHECK(model.modCurve(2) == drawn);

    juce::MemoryBlock saved;
    host.processor.getStateInformation(saved);

    Host restored;
    restored.processor.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    PluginModel restoredModel(restored.processor);
    CHECK(restoredModel.modCurve(2) == drawn);
    CHECK(restoredModel.modCurve(5) == drawn);
    CHECK(restoredModel.modCurve(0) == defaultModCurves()[0]);

    // Loading a factory preset replaces the drawn curve with that preset's:
    // its own where it draws one, the default where it does not.
    const auto presets = restoredModel.presets();
    const auto load = [&](const std::string& name) {
        const auto found = std::find_if(presets.begin(), presets.end(), [&](const auto& preset) { return preset.name == name; });
        REQUIRE(found != presets.end());
        restoredModel.loadPreset(static_cast<int>(found - presets.begin()));
    };
    load("Braided Cable");
    CHECK(restoredModel.get(modParam(2, ModField::shape)) == static_cast<float>(ModShape::custom));
    CHECK_FALSE(restoredModel.modCurve(2) == drawn);
    CHECK_FALSE(restoredModel.modCurve(2) == defaultModCurves()[2]);
    load("Coupled Reese");
    CHECK(restoredModel.modCurve(2) == defaultModCurves()[2]);
    CHECK(restoredModel.modCurve(5) == defaultModCurves()[5]);
}

#if JUCE_MAC
TEST_CASE("Apple libmalloc counts no audio callback allocations for note and SysEx events") {
    Host host;
    const auto allocationsFor = [&](const juce::MidiMessage& message) {
        juce::MidiBuffer midi;
        midi.addEvent(message, 7);
        host.buffer.clear();
        const AllocationCount allocations;
        host.processor.processBlock(host.buffer, midi);
        return allocations.get();
    };
    const std::vector<juce::uint8> payload(200, 0x01);
    const auto sysex = juce::MidiMessage::createSysExMessage(payload.data(), static_cast<int>(payload.size()));
    {
        // The counter does count: copying a long message is one allocation.
        // Escape the raw pointer via volatile so Release LTO cannot elide the heap copy.
        const AllocationCount allocations;
        const juce::MidiMessage copy(sysex);
        const auto* volatile escaped = copy.getRawData();
        CHECK(escaped != nullptr);
        CHECK(allocations.get() == 1);
    }
    CHECK(allocationsFor(juce::MidiMessage::noteOn(1, 29, 1.0f)) == 0);
    CHECK(allocationsFor(juce::MidiMessage::controllerEvent(1, 1, 96)) == 0);
    CHECK(allocationsFor(juce::MidiMessage::controllerEvent(1, 74, 110)) == 0);
    CHECK(allocationsFor(juce::MidiMessage::channelPressureChange(1, 88)) == 0);
    CHECK(allocationsFor(juce::MidiMessage::controllerEvent(1, 101, 0)) == 0);
    CHECK(allocationsFor(juce::MidiMessage::controllerEvent(1, 100, 0)) == 0);
    CHECK(allocationsFor(juce::MidiMessage::controllerEvent(1, 6, 12)) == 0);
    CHECK(allocationsFor(sysex) == 0);
}
#endif

TEST_CASE("PluginProcessor applies RPN 00 00 pitch bend range and MIDI expression controllers") {
    Host host;
    const auto renderBlock = [&](juce::MidiBuffer& midi) {
        host.buffer.clear();
        host.processor.processBlock(host.buffer, midi);
    };

    // Configure RPN 00 00 = 12 semitones, play A2 (45), bend full up (+12 st -> A3 = 220 Hz).
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 101, 0), 0);
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 100, 0), 0);
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 6, 12), 0);
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 100), 0);
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 74, 120), 0);
    midi.addEvent(juce::MidiMessage::channelPressureChange(1, 96), 0);
    midi.addEvent(juce::MidiMessage::noteOn(1, 45, 1.0f), 0);
    midi.addEvent(juce::MidiMessage::pitchWheel(1, 16383), 0);
    renderBlock(midi);

    juce::MidiBuffer empty;
    for (int i = 0; i < 40; ++i)
        renderBlock(empty);

    tf::ui::Visuals visuals;
    host.processor.analysis.update(visuals, 0.016f);
    CHECK(12.0 * std::log2(static_cast<double>(visuals.hz) / 110.0) == Catch::Approx(12.0).margin(0.15));
    // The wheel and slide move Cutoff, Morph Y, and Morph X through the default routes.
    REQUIRE(host.processor.modulation().has_value());
    const auto still = modulated(host.processor.currentParams(), host.processor.routes(),
                                 restingSources(host.processor.currentParams(), 1.0, 45));
    CHECK(visuals.mod.effective[static_cast<std::size_t>(ParamId::cutoff)] > still[ParamId::cutoff] * 1.4f);
    CHECK(visuals.mod.effective[static_cast<std::size_t>(ParamId::morphX)] > still[ParamId::morphX] + 0.1f);

    // CC121 Reset All Controllers returns pitch bend to 0 st (A2 = 110 Hz).
    juce::MidiBuffer resetMidi;
    resetMidi.addEvent(juce::MidiMessage::controllerEvent(1, 121, 0), 0);
    renderBlock(resetMidi);
    for (int i = 0; i < 40; ++i)
        renderBlock(empty);

    host.processor.analysis.update(visuals, 0.016f);
    CHECK(12.0 * std::log2(static_cast<double>(visuals.hz) / 110.0) == Catch::Approx(0.0).margin(0.15));
}

TEST_CASE("Quality set from another thread takes effect on the message thread") {
    const auto setQualityElsewhere = [](PluginProcessor& processor, float normalised) {
        std::thread([&] { processor.state.getParameter("quality")->setValueNotifyingHost(normalised); }).join();
    };
    {
        Host host;
        const int before = host.processor.engineOversamplingFactor();
        REQUIRE(before == 4);
        setQualityElsewhere(host.processor, 0.0f);
        CHECK(host.processor.engineOversamplingFactor() == before);
        runMessageLoop();
        CHECK(host.processor.engineOversamplingFactor() == 2);
    }
    {
        // A processor destroyed with a change still queued leaves nothing behind to run.
        const juce::ScopedJuceInitialiser_GUI juce;
        {
            PluginProcessor processor;
            processor.setPlayConfigDetails(0, 2, kSampleRate, kBlock);
            processor.prepareToPlay(kSampleRate, kBlock);
            setQualityElsewhere(processor, 1.0f);
        }
        runMessageLoop();
    }
}

TEST_CASE("About identifies the studio, links to this synth and returns to the same preset") {
    Host host;
    const int preset = host.processor.getCurrentProgram();
    PluginEditor editor(host.processor);
    CHECK(juce::String(JucePlugin_Manufacturer) == "Human Being Audio");
    CHECK(JucePlugin_ManufacturerCode == 0x48626d75);
    CHECK(JucePlugin_PluginCode == 0x5472666d);
    auto* sheet = editor.findChildWithID("aboutSheet");
    REQUIRE(sheet != nullptr);
    CHECK_FALSE(sheet->isVisible());
    auto* instrument = editor.findChildWithID("instrumentSurface");
    REQUIRE(instrument != nullptr);
    REQUIRE(instrument->isVisible());
    editor.showAbout();
    REQUIRE(sheet->isVisible());
    CHECK_FALSE(instrument->isVisible());
    CHECK(sheet->getTitle() == "About Tract Form");
    juce::Image header(juce::Image::ARGB, 128, 64, true, juce::SoftwareImageType{});
    {
        juce::Graphics graphics(header);
        sheet->paintOverChildren(graphics);
    }
    const auto mark = header.getPixelAt(35, 24);
    CHECK(mark.getBlue() > mark.getRed());
    auto* source = dynamic_cast<juce::HyperlinkButton*>(sheet->findChildWithID("aboutSource"));
    REQUIRE(source != nullptr);
    CHECK(source->getURL().toString(false) ==
          "https://github.com/human-being-audio/human-being-audio/tree/main/products/tract-form");
    auto* manual = dynamic_cast<juce::HyperlinkButton*>(sheet->findChildWithID("aboutManual"));
    REQUIRE(manual != nullptr);
    CHECK(manual->getURL().toString(false) == "https://humanbeingaudio.com/plugins/tract-form/manual");
    CHECK(manual->getX() + manual->getWidth() <= source->getX());
    CHECK(sheet->getDescription().contains("AGPL"));
    CHECK(sheet->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    CHECK_FALSE(sheet->isVisible());
    CHECK(instrument->isVisible());
    CHECK(host.processor.getCurrentProgram() == preset);
}

TEST_CASE("Tract Form About page draws the current logo", "[plugin][brand]") {
    juce::ScopedJuceInitialiser_GUI gui;
    hba::host::StudioAboutPage page(aboutConfig());
    page.setSize(1280, 800);
    const juce::Image shot = page.createComponentSnapshot(page.getLocalBounds(), true, 1.0f);
    // Set TF_ABOUT_PNG to a path to look at the page.
    if (const auto path = juce::SystemStats::getEnvironmentVariable("TF_ABOUT_PNG", {}); path.isNotEmpty()) {
        juce::FileOutputStream out{juce::File(path)};
        out.setPosition(0);
        out.truncate();
        juce::PNGImageFormat().writeImageToStream(shot, out);
    }
    // The logo is ink on the editor's black: count the near-white pixels below the studio's masthead (which keeps
    // the studio's own coloured mark), and any saturated ones (a coloured logo's cyan and amber).
    int ink = 0, coloured = 0;
    for (int y = 64; y < shot.getHeight(); y += 2) {
        for (int x = 0; x < shot.getWidth(); x += 2) {
            const juce::Colour c = shot.getPixelAt(x, y);
            if (c.getBrightness() > 0.85f)
                ++ink;
            if (c.getSaturation() > 0.45f && c.getBrightness() > 0.4f)
                ++coloured;
        }
    }
    CHECK(ink > 400);
    CHECK(coloured == 0);
}

TEST_CASE("PluginModel supports Undo/Redo and A/B compare across params, curves, routes and macro names") {
    Host host;
    PluginModel model(host.processor);

    CHECK_FALSE(model.canUndo());
    CHECK_FALSE(model.canRedo());
    CHECK_FALSE(model.isSlotB());

    const float initialCoupling = model.get(ParamId::coupling);
    model.begin(ParamId::coupling);
    model.set(ParamId::coupling, 0.90f);
    model.end(ParamId::coupling);
    CHECK(model.canUndo());
    CHECK(model.get(ParamId::coupling) == Approx(0.90f).margin(1e-3f));

    model.beginCurveEdit(); // as the curve editor does: the curve is its own step
    model.setModCurve(0, curves::rampUp());
    CHECK(model.modCurve(0) == curves::rampUp());

    // A route and a name are a step each; setting what is already there records none.
    auto routes = kitflow::routesOf(model);
    routes[30] = {ModSource::random, *modDestFor(ParamId::fit), 0.5f};
    kitflow::setRoutes(model, routes);
    kitflow::setRoutes(model, routes);
    auto names = kitflow::namesOf(model);
    names[2] = "Yell";
    kitflow::setNames(model, names);
    kitflow::setNames(model, names);
    CHECK(model.macroName(2) == "Yell");
    CHECK(host.processor.routes()[30] == routes[30]);

    REQUIRE(model.canUndo());
    model.undo();
    CHECK(kitflow::namesOf(model) == defaultMacroNames());
    CHECK(model.modRoute(30) == routes[30]);
    REQUIRE(model.canUndo());
    model.undo();
    CHECK(kitflow::routesOf(model) == defaultRoutes());
    CHECK(model.modCurve(0) == curves::rampUp());
    REQUIRE(model.canUndo());
    model.undo();
    CHECK_FALSE(model.modCurve(0) == curves::rampUp());
    CHECK(model.get(ParamId::coupling) == Approx(0.90f).margin(1e-3f));
    REQUIRE(model.canUndo());
    model.undo();
    CHECK(model.get(ParamId::coupling) == Approx(initialCoupling).margin(1e-3f));
    CHECK_FALSE(model.canUndo());

    // A matrix gesture that changed nothing (a bar clicked, not dragged) leaves no step behind.
    model.redo(); // the Coupling edit again: one step to undo
    model.beginMatrixEdit();
    model.endMatrixEdit();
    REQUIRE(model.canUndo());
    model.undo(); // an empty step would leave Coupling where it is
    CHECK(model.get(ParamId::coupling) == Approx(initialCoupling).margin(1e-3f));

    model.redo();
    CHECK(model.get(ParamId::coupling) == Approx(0.90f).margin(1e-3f));

    model.toggleAB();
    CHECK(model.isSlotB());
    model.begin(ParamId::coupling);
    model.set(ParamId::coupling, 0.12f);
    model.end(ParamId::coupling);

    model.toggleAB();
    CHECK_FALSE(model.isSlotB());
    CHECK(model.get(ParamId::coupling) == Approx(0.90f).margin(1e-3f));

    model.copyAB();
    model.toggleAB();
    CHECK(model.isSlotB());
    CHECK(model.get(ParamId::coupling) == Approx(0.90f).margin(1e-3f));

    // Processor owns history so Undo/Redo and A/B survive closing and reopening the editor.
    {
        PluginModel reopened(host.processor);
        CHECK(reopened.isSlotB());
        CHECK(reopened.canUndo());
        reopened.begin(ParamId::coupling);
        reopened.set(ParamId::coupling, 0.33f);
        reopened.end(ParamId::coupling);
        reopened.undo();
        CHECK(reopened.get(ParamId::coupling) == Approx(0.90f).margin(1e-3f));
    }
}

TEST_CASE("PluginProcessor chunks oversized host blocks cleanly and filters Poly AT to active note") {
    Host host;
    juce::AudioBuffer<float> big(2, 5000);
    big.clear();
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 29, 1.0f), 0);
    // Poly AT for a DIFFERENT note (40 != 29) must not move Pressure or its live destination (tractQ).
    midi.addEvent(juce::MidiMessage::aftertouchChange(1, 40, 127), 100);
    host.processor.processBlock(big, midi);
    CHECK(big.getMagnitude(0, 5000) > 0.1f);

    PluginModel model(host.processor);
    model.refreshVisuals();
    CHECK(model.visuals().gate);
    CHECK(model.visuals().mod.source[static_cast<std::size_t>(ModSource::pressure)] == Approx(0.0f).margin(1e-3f));
    const float tractQInactive = model.effective(ParamId::tractQ);

    // Poly AT for the ACTIVE note (29) must raise Pressure and push its routed destination (tractQ).
    midi.clear();
    midi.addEvent(juce::MidiMessage::aftertouchChange(1, 29, 127), 0);
    juce::AudioBuffer<float> follow(2, 2048);
    follow.clear();
    host.processor.processBlock(follow, midi);
    model.refreshVisuals();
    CHECK(model.visuals().mod.source[static_cast<std::size_t>(ModSource::pressure)] > 0.9f);
    CHECK(model.effective(ParamId::tractQ) > tractQInactive + 0.15f);
}

TEST_CASE("PluginModel audition pill triggers lock-free F1 note and bank exposes all 58 factory presets") {
    Host host;
    PluginModel model(host.processor);
    CHECK(model.presets().size() >= 58);

    model.setAudition(true);
    juce::MidiBuffer midi;
    host.buffer.clear();
    host.processor.processBlock(host.buffer, midi);
    CHECK(host.buffer.getMagnitude(0, host.buffer.getNumSamples()) > 0.05f);
    model.refreshVisuals();
    CHECK(model.visuals().gate);
    CHECK(model.visuals().note == 29);

    model.setAudition(false);
    for (int i = 0; i < 32; ++i) {
        host.buffer.clear();
        host.processor.processBlock(host.buffer, midi);
    }
    model.refreshVisuals();
    CHECK_FALSE(model.visuals().gate);
}

TEST_CASE("tract-form renders its longest release inside the reported host tail", "[plugin][tail]") {
    juce::ScopedJuceInitialiser_GUI gui;
    tf::PluginProcessor proc;
    constexpr int rate = 22050, block = 256;
    proc.setRateAndBufferSizeDetails(rate, block);
    proc.prepareToPlay(rate, block);
    proc.state.getParameter("ampRelease")->setValueNotifyingHost(1.0f);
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

TEST_CASE("the first curve-editor edit of a preset-shape modulator is one undo step") {
    Host host;
    PluginModel model(host.processor);
    const ParamId shape = modParam(0, ModField::shape);
    const float shapeBefore = model.get(shape);
    const Curve curveBefore = model.modCurve(0);
    REQUIRE(static_cast<int>(shapeBefore + 0.5f) != static_cast<int>(ModShape::custom));

    // The kit's curve editor: one step begins, the modulator switches to its drawn curve within it, and
    // the drag sets the curve as it goes.
    model.beginCurveEdit();
    model.playCurve(0);
    model.setCurve(0, curves::rampUp());
    model.setCurve(0, curves::rampDown());
    CHECK(static_cast<int>(model.get(shape) + 0.5f) == static_cast<int>(ModShape::custom));
    CHECK(model.modCurve(0) == curves::rampDown());

    model.undo();
    CHECK(model.get(shape) == Approx(shapeBefore));
    CHECK(model.modCurve(0) == curveBefore);
    CHECK_FALSE(model.canUndo());
}

TEST_CASE("a burst of nudges on one control is one undo step") {
    Host host;
    PluginModel model(host.processor);
    const float before = model.get(ParamId::coupling);
    for (int i = 1; i <= 4; ++i) {
        model.beginNudge(ParamId::coupling);
        model.set(ParamId::coupling, before + 0.05f * static_cast<float>(i));
        model.end(ParamId::coupling);
    }
    REQUIRE(model.get(ParamId::coupling) == Approx(before + 0.20f).margin(1e-3f));
    CHECK(model.canUndo());
    model.undo();
    CHECK(model.get(ParamId::coupling) == Approx(before).margin(1e-3f));
    CHECK_FALSE(model.canUndo());
}

TEST_CASE("restoring a session clears undo and A/B") {
    Host host;
    PluginModel model(host.processor);
    model.begin(ParamId::coupling);
    model.set(ParamId::coupling, 0.2f);
    model.end(ParamId::coupling);
    model.toggleAB();
    REQUIRE(model.isSlotB());
    juce::MemoryBlock saved;
    host.processor.getStateInformation(saved);
    host.processor.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK_FALSE(model.canUndo());
    CHECK_FALSE(model.isSlotB());
}

TEST_CASE("a note lands on its sample inside the host block") {
    Host host;
    const int latency = host.processor.getLatencySamples();
    constexpr int kAt = 300;
    REQUIRE(kAt + latency < kBlock);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 29, 1.0f), kAt);
    host.buffer.clear();
    host.processor.processBlock(host.buffer, midi);
    CHECK(host.buffer.getMagnitude(0, 0, kAt + latency) == 0.0f);
    host.run(4);
    CHECK(host.buffer.getMagnitude(0, 0, kBlock) > 0.05f);
}

TEST_CASE("the host sees the eight macros first and at most 64 automatable parameters") {
    Host host;
    const auto& parameters = host.processor.getParameters();
    REQUIRE(parameters.size() == kParamCount);
    int automatable = 0;
    for (int i = 0; i < parameters.size(); ++i) {
        CAPTURE(i);
        automatable += parameters[i]->isAutomatable() ? 1 : 0;
        if (i < kMacroCount) {
            CHECK(parameters[i]->getName(32) == "Macro " + juce::String(i + 1));
            CHECK(parameters[i]->isAutomatable());
            CHECK(parameters[i]->getValue() == 0.0f);
        }
    }
    CHECK(automatable <= 64);
}

TEST_CASE("the host reads typed values the way the plugin shows them") {
    Host host;
    const auto read = [&](const char* id, const char* text) {
        auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(host.processor.state.getParameter(id));
        REQUIRE(parameter != nullptr);
        return parameter->convertFrom0to1(parameter->getValueForText(juce::String::fromUTF8(text)));
    };
    CHECK(read("xover", "0.15k") == Approx(150.0f).margin(0.01f));
    CHECK(read("ampRelease", "0.5 s") == Approx(500.0f).margin(0.1f));
    CHECK(read("sideGain", "-3 dB") == Approx(-3.0f).margin(1e-3f));
    CHECK(read("coupling", "40 %") == Approx(0.4f).margin(1e-4f));
    CHECK(read("cutoff", "680 Hz") == Approx(680.0f).margin(0.5f));
    CHECK(read("macro3", "75") == Approx(0.75f).margin(1e-4f));
    // What a parameter shows reads back as itself.
    for (const char* id : {"glide", "aDetune", "fit", "tractShift", "mod2Hz"}) {
        CAPTURE(id);
        auto* parameter = host.processor.state.getParameter(id);
        const auto shown = parameter->getText(0.37f, 64);
        CHECK(parameter->getText(parameter->getValueForText(shown), 64) == shown);
    }
}

TEST_CASE("routes, macro names and every modulator's curve travel with the session and with presets") {
    Host host;
    PluginModel model(host.processor);
    auto routes = kitflow::routesOf(model);
    routes[0] = {ModSource::slide, *modDestFor(ParamId::subWarmth), -0.25f};
    routes[31] = {ModSource::mod6, *modDestFor(ParamId::mod1Depth), 0.75f};
    kitflow::setRoutes(model, routes);
    auto names = kitflow::namesOf(model);
    names[0] = "Open";
    names[7] = "";
    kitflow::setNames(model, names);
    const Curve drawn = curves::make({{0.1f, 0.5f, 0.0f, Segment::hold}, {0.6f, -0.5f}});
    model.setModCurve(5, drawn);

    juce::MemoryBlock saved;
    host.processor.getStateInformation(saved);
    Host restored;
    restored.processor.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    PluginModel restoredModel(restored.processor);
    CHECK(kitflow::routesOf(restoredModel) == routes);
    CHECK(kitflow::namesOf(restoredModel) == names);
    CHECK(restoredModel.modCurve(5) == drawn);

    // The audio thread plays the routes it was given: Slide moves Sub warmth down.
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 74, 127), 0);
    midi.addEvent(juce::MidiMessage::noteOn(1, 29, 1.0f), 0);
    restored.buffer.clear();
    restored.processor.processBlock(restored.buffer, midi);
    restored.run(30);
    const auto played = restored.processor.modulation();
    REQUIRE(played.has_value());
    CHECK(played->effective[static_cast<std::size_t>(ParamId::subWarmth)] <
          restored.processor.currentParams()[ParamId::subWarmth] - 0.05f);

    // A factory preset brings its own matrix and names; a saved user preset keeps these.
    const auto presets = restoredModel.presets();
    const auto coupled =
        std::find_if(presets.begin(), presets.end(), [](const auto& p) { return p.name == "Coupled Reese"; });
    REQUIRE(coupled != presets.end());
    restoredModel.loadPreset(static_cast<int>(coupled - presets.begin()));
    CHECK(kitflow::routesOf(restoredModel) == defaultRoutes());
    CHECK(kitflow::namesOf(restoredModel) == defaultMacroNames());
    restoredModel.undo();
    CHECK(kitflow::routesOf(restoredModel) == routes);
    CHECK(kitflow::namesOf(restoredModel) == names);
}

TEST_CASE("a route's map travels with the session and with undo, and the audio thread plays it") {
    Host host;
    PluginModel model(host.processor);
    // The default patch's Macro 1 on Reach, made to act over the macro's second half only.
    auto routes = host.processor.routes();
    const auto it = std::find_if(routes.begin(), routes.end(),
                                 [](const ModRoute& r) { return r.active() && r.source == ModSource::macro1; });
    REQUIRE(it != routes.end());
    const int slot = static_cast<int>(it - routes.begin());
    const auto slotU = static_cast<std::size_t>(slot);
    routes[slotU].map = maps::make({{0.5f, 0.0f}, {1.0f, 1.0f, 0.4f, Segment::smooth}});
    model.beginMatrixEdit();
    model.setModRoute(slot, routes[slotU]);
    model.endMatrixEdit();
    CHECK(host.processor.routes() == routes);
    CHECK(model.modRoute(slot).map == routes[slotU].map);

    juce::MemoryBlock saved;
    host.processor.getStateInformation(saved);
    Host restored;
    restored.processor.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK(restored.processor.routes() == routes);

    // Macro 1 below half sends nothing through the map; at the top, all of the route's amount.
    PluginModel restoredModel(restored.processor);
    const auto on = juce::MidiMessage::noteOn(1, 29, 1.0f);
    restored.run(4, &on);
    const auto sendAt = [&](float macro) {
        restoredModel.set(ParamId::macro1, macro);
        restored.run(30);
        const auto played = restored.processor.modulation();
        REQUIRE(played.has_value());
        return played->route[slotU];
    };
    CHECK(sendAt(0.4f) == 0.0f);
    CHECK(sendAt(1.0f) == Approx(routes[slotU].amount).margin(1e-3f));

    // Undo takes the map off with the edit that drew it; redo puts it back.
    REQUIRE(model.canUndo());
    model.undo();
    CHECK(host.processor.routes() == defaultRoutes());
    model.redo();
    CHECK(host.processor.routes() == routes);
}

TEST_CASE("a route's via source scales modulation on the audio thread and survives session save") {
    Host host;
    PluginModel model(host.processor);
    CHECK(model.routesVia());
    auto routes = host.processor.routes();
    const auto it = std::find_if(routes.begin(), routes.end(),
                                 [](const ModRoute& r) { return r.active() && r.source == ModSource::macro1; });
    REQUIRE(it != routes.end());
    const int slot = static_cast<int>(it - routes.begin());
    const auto slotU = static_cast<std::size_t>(slot);
    routes[slotU].via = ModSource::wheel;
    model.beginMatrixEdit();
    model.setModRoute(slot, routes[slotU]);
    model.endMatrixEdit();
    CHECK(model.modRoute(slot).via == ModSource::wheel);

    juce::MemoryBlock saved;
    host.processor.getStateInformation(saved);
    Host restored;
    restored.processor.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK(restored.processor.routes()[slotU].via == ModSource::wheel);

    PluginModel restoredModel(restored.processor);
    restoredModel.set(ParamId::macro1, 1.0f);
    const auto on = juce::MidiMessage::noteOn(1, 29, 1.0f);
    restored.run(12, &on);
    auto played = restored.processor.modulation();
    REQUIRE(played.has_value());
    CHECK(played->route[slotU] == Approx(0.0f).margin(1e-3f));

    const auto wheelUp = juce::MidiMessage::controllerEvent(1, 1, 127);
    restored.run(24, &wheelUp);
    played = restored.processor.modulation();
    REQUIRE(played.has_value());
    CHECK(played->route[slotU] == Approx(routes[slotU].amount).margin(1e-2f));
}

TEST_CASE("MPE: the sounding note's channel supplies pressure, slide and bend") {
    Host host;
    const auto source = [&](ModSource s) {
        host.run(20);
        const auto m = host.processor.modulation();
        REQUIRE(m.has_value());
        return m->source[static_cast<std::size_t>(s)];
    };
    juce::MidiBuffer midi;
    // A note on channel 2 with its own pressure; channel 3's pressure belongs to no sounding note.
    midi.addEvent(juce::MidiMessage::channelPressureChange(2, 64), 0);
    midi.addEvent(juce::MidiMessage::noteOn(2, 29, 1.0f), 0);
    midi.addEvent(juce::MidiMessage::channelPressureChange(3, 127), 1);
    midi.addEvent(juce::MidiMessage::controllerEvent(3, 74, 0), 1);
    host.buffer.clear();
    host.processor.processBlock(host.buffer, midi);
    CHECK(source(ModSource::pressure) == Approx(64.0f / 127.0f).margin(1e-3f));
    CHECK(source(ModSource::slide) == Approx(0.0f).margin(1e-3f));

    // A tied note on channel 3 sounds with channel 3's pressure and slide; releasing it returns to
    // channel 2's.
    juce::MidiBuffer second;
    second.addEvent(juce::MidiMessage::noteOn(3, 33, 1.0f), 0);
    host.buffer.clear();
    host.processor.processBlock(host.buffer, second);
    CHECK(source(ModSource::pressure) == Approx(1.0f).margin(1e-3f));
    CHECK(source(ModSource::slide) == Approx(-1.0f).margin(1e-3f));
    juce::MidiBuffer release;
    release.addEvent(juce::MidiMessage::noteOff(3, 33), 0);
    host.buffer.clear();
    host.processor.processBlock(host.buffer, release);
    CHECK(source(ModSource::pressure) == Approx(64.0f / 127.0f).margin(1e-3f));

    // Plain MIDI on channel 1 always reaches it (MPE's master channel).
    juce::MidiBuffer master;
    master.addEvent(juce::MidiMessage::channelPressureChange(1, 0), 0);
    host.buffer.clear();
    host.processor.processBlock(host.buffer, master);
    CHECK(source(ModSource::pressure) == Approx(0.0f).margin(1e-3f));
}

TEST_CASE("The editor's size survives a save and reload of the session", "[plugin][state]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    juce::MemoryBlock saved;
    {
        const auto edited = std::make_unique<tf::PluginProcessor>();
        hba::host::setSessionEditorScale(hba::host::sessionTree(*edited), 1.25);
        edited->getStateInformation(saved);
    }
    const auto reloaded = std::make_unique<tf::PluginProcessor>();
    REQUIRE_FALSE(hba::host::sessionEditorScale(hba::host::sessionTree(*reloaded)).has_value());
    reloaded->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK(hba::host::sessionEditorScale(hba::host::sessionTree(*reloaded)) == 1.25);
}

TEST_CASE("A size the player gives the editor is saved with the session, and the editor reopens at it",
          "[plugin][state]") {
    constexpr auto smallest = hba::ui::scaledExtent({ui::kDefaultWidth, ui::kDefaultHeight}, hba::ui::kMinEditorScale);
    juce::MemoryBlock saved;
    {
        Host host;
        PluginEditor editor(host.processor);
        // Two sizes, so the last is a change whatever size the editor opened at; each is what a corner drag sets.
        editor.setSize(ui::kDefaultWidth, ui::kDefaultHeight);
        editor.setSize(smallest.width, smallest.height);
        host.processor.getStateInformation(saved);
    }
    Host host;
    host.processor.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    const auto scale = hba::host::sessionEditorScale(hba::host::sessionTree(host.processor));
    REQUIRE(scale.has_value());
    CHECK(*scale == Approx(hba::ui::kMinEditorScale));
    const PluginEditor editor(host.processor);
    CHECK(editor.getWidth() == smallest.width);
    CHECK(editor.getHeight() == smallest.height);
}

TEST_CASE("a program the host picks with the editor closed lets go of the preset before's resample",
          "[plugin][programs]") {
    Host host;
    auto& processor = host.processor;
    REQUIRE(processor.getNumPrograms() > 2);
    {
        PluginModel model(processor); // a resample is started, then the editor is closed
        model.resample();
    }
    REQUIRE(processor.resampler.state() == ui::ResampleState::rendering);
    const int other = processor.getCurrentProgram() == 1 ? 2 : 1;
    processor.setCurrentProgram(other);
    CHECK(processor.getCurrentProgram() == other);
    for (int i = 0; i < 4000 && processor.resampler.state() == ui::ResampleState::rendering; ++i)
        juce::Thread::sleep(5);
    // Never ready to drag out under the new preset's name.
    CHECK(processor.resampler.state() == ui::ResampleState::idle);
    CHECK(processor.resampler.file() == juce::File{});
}

TEST_CASE("an import of many files takes one file a message, so the stack never grows with the count",
          "[plugin][presets]") {
    Host host;
    PluginModel model(host.processor);
    juce::Component over;
    auto& bank = host.processor.programs.bank();
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getChildFile("hba-import-" + juce::String(juce::Random::getSystemRandom().nextInt64()));
    const auto source = root.getChildFile("Chosen");
    const auto folder = root.getChildFile("Presets");
    REQUIRE(source.createDirectory());
    const auto userFolder = bank.userFolder;
    bank.userFolder = folder;

    constexpr int kFiles = 200;
    std::vector<std::filesystem::path> files;
    for (int i = 0; i < kFiles; ++i) {
        const auto file = source.getChildFile("p" + juce::String(i) + ".json");
        REQUIRE(file.replaceWithText("{\"name\": \"Imported " + juce::String(i) + "\"}"));
        files.push_back(hba::host::utf8Path(file.getFullPathName().toStdString()));
    }
    // The library asks the bank's reader once as it writes each file, on the message thread: where the stack stands
    // then is how deep that file's import runs. A file taken inside the one before would sit lower than it, every
    // file of the two hundred a nesting deeper. How many messages a turn of the platform's loop delivers (JUCE's
    // macOS queue four, its Windows queue those posted before the turn, its Linux queue all it has, for up to
    // 100 ms) changes nothing here.
    std::vector<std::uintptr_t> writes;
    const auto reads = bank.reads;
    bank.reads = [&writes, reads](std::string_view json) {
        if (juce::MessageManager::existsAndIsCurrentThread())
            writes.push_back(stackPosition());
        return reads(json);
    };
    const auto imported = [&folder] { return folder.getNumberOfChildFiles(juce::File::findFiles, "*.json"); };
    {
        hba::host::PresetLibrary library(host.processor.programs, model, over);
        library.importFiles(files);
        for (int turn = 0; turn < 4000 && imported() < kFiles; ++turn) {
            juce::Thread::sleep(1);
            runMessageLoop();
        }
        CHECK(imported() == kFiles);
    }
    bank.reads = reads;
    bank.userFolder = userFolder;
    root.deleteRecursively();
    REQUIRE(writes.size() == static_cast<std::size_t>(kFiles));
    const auto [lowest, highest] = std::minmax_element(writes.begin(), writes.end());
    // Within a page: taken one inside another, two hundred files reach well over 100 kB deep.
    CHECK(*highest - *lowest < 4096);
}

TEST_CASE("an import tells once about the files Tract Form can't read, writes none of them, and takes the rest",
          "[plugin][presets]") {
    Host host;
    PluginModel model(host.processor);
    juce::Component over;
    auto& bank = host.processor.programs.bank();
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getChildFile("hba-import-" + juce::String(juce::Random::getSystemRandom().nextInt64()));
    const auto source = root.getChildFile("Chosen");
    const auto folder = root.getChildFile("Presets");
    REQUIRE(source.createDirectory());
    const auto userFolder = bank.userFolder;
    bank.userFolder = folder;
    const auto chosen = [&source](const char* name, const char* text) {
        const auto file = source.getChildFile(name);
        REQUIRE(file.replaceWithText(text));
        return hba::host::utf8Path(file.getFullPathName().toStdString());
    };
    const std::vector<std::filesystem::path> files{
        chosen("a.json", R"({"name": "Imported A"})"),
        chosen("serpent.json", R"({"format": "pole-field-preset", "version": 2, "name": "Serpent", "params": {}})"),
        chosen("shopping.json", R"({"title": "Shopping", "items": ["eggs", "milk"]})"),
        chosen("b.json", R"({"name": "Imported B"})")};
    const auto imported = [&folder] { return folder.getNumberOfChildFiles(juce::File::findFiles, "*.json"); };
    auto& modals = *juce::ModalComponentManager::getInstance();
    {
        hba::host::PresetLibrary library(host.processor.programs, model, over);
        library.importFiles(files);
        for (int turn = 0; turn < 2000 && modals.getNumModalComponents() == 0; ++turn) {
            juce::Thread::sleep(1);
            runMessageLoop();
        }
        // One message for both files refused, before the next file in the list is taken.
        REQUIRE(modals.getNumModalComponents() == 1);
        CHECK(modals.getModalComponent(0)->getName() == "Presets not imported");
        CHECK(imported() == 1);
        modals.getModalComponent(0)->exitModalState(1);
        for (int turn = 0; turn < 200 && imported() < 2; ++turn)
            runMessageLoop();
        CHECK(modals.getNumModalComponents() == 0);
    }
    CHECK(imported() == 2);
    CHECK(folder.getChildFile("Imported A.json").existsAsFile());
    CHECK(folder.getChildFile("Imported B.json").existsAsFile());
    bank.userFolder = userFolder;
    root.deleteRecursively();
}

TEST_CASE("a preset saved with a choice's old label is imported and read as its new one", "[plugin][presets]") {
    Preset preset;
    preset.name = "Old Labels";
    int renamedChoices = 0;
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        for (const auto& renamed : kRenamedLabels) {
            const auto& choices = kParams[i].choices;
            const auto at = std::find(choices.begin(), choices.end(), renamed.is);
            if (at != choices.end()) {
                preset.params.values[i] = static_cast<float>(at - choices.begin());
                ++renamedChoices;
            }
        }
    }
    REQUIRE(renamedChoices >= static_cast<int>(kRenamedLabels.size()));
    auto old = hba::core::Json::parse(serialisePreset(preset));
    for (std::size_t i = 0; i < kParams.size(); ++i)
        for (const auto& renamed : kRenamedLabels)
            hba::core::test::restoreOldLabel(old, kParams[i].key, renamed);
    const auto oldText = old.dump();
    for (const auto& renamed : kRenamedLabels)
        REQUIRE(oldText.find("\"" + std::string(renamed.was) + "\"") != std::string::npos);

    Host host;
    PluginModel model(host.processor);
    juce::Component over;
    auto& bank = host.processor.programs.bank();
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getChildFile("hba-import-" + juce::String(juce::Random::getSystemRandom().nextInt64()));
    const auto source = root.getChildFile("Chosen");
    const auto folder = root.getChildFile("Presets");
    REQUIRE(source.createDirectory());
    const auto file = source.getChildFile("old-labels.json");
    REQUIRE(file.replaceWithText(juce::String::fromUTF8(oldText.c_str())));
    const auto userFolder = bank.userFolder;
    bank.userFolder = folder;
    const auto written = folder.getChildFile("Old Labels.json");
    {
        hba::host::PresetLibrary library(host.processor.programs, model, over);
        library.importFiles({hba::host::utf8Path(file.getFullPathName().toStdString())});
        for (int turn = 0; turn < 2000 && !written.existsAsFile(); ++turn) {
            juce::Thread::sleep(1);
            runMessageLoop();
        }
    }
    bank.userFolder = userFolder;
    REQUIRE(written.existsAsFile());
    const auto read = Presets::parseUser(written.loadFileAsString().toStdString());
    root.deleteRecursively();
    REQUIRE(read.has_value());
    CHECK(read->params.values == preset.params.values);
}

TEST_CASE("A session or a favourite naming a factory preset by its old name finds it by its new one",
          "[plugin][presets]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto proc = std::make_unique<tf::PluginProcessor>();
    const auto keyOf = [](const auto& p) { return p.category + "/" + p.name; };
    const auto& shipped = proc->presets.all();
    for (const auto& renamed : tf::kRenamedFavourites) {
        INFO(renamed.was);
        CHECK(std::ranges::any_of(shipped, [&](const auto& p) { return keyOf(p) == renamed.is; }));
        CHECK(std::ranges::none_of(shipped, [&](const auto& p) { return keyOf(p) == renamed.was; }));
    }
    for (const auto& renamed : tf::kRenamedPresets) {
        INFO(renamed.was);
        juce::MemoryBlock saved;
        {
            const auto saving = std::make_unique<tf::PluginProcessor>();
            saving->presets.setCurrentName(std::string(renamed.was));
            saving->getStateInformation(saved);
        }
        const auto restored = std::make_unique<tf::PluginProcessor>();
        restored->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        CHECK(restored->presets.currentName() == renamed.is);
        const auto it = std::ranges::find_if(shipped, [&](const auto& p) { return p.name == renamed.is; });
        REQUIRE(it != shipped.end());
        const std::string suffix = "/" + std::string(renamed.was);
        const std::string is = keyOf(*it);
        CHECK(std::ranges::any_of(tf::kRenamedFavourites, [&](const auto& r) {
            return r.is == is && r.was.size() > suffix.size() && r.was.ends_with(suffix);
        }));
    }
}

TEST_CASE("A session saved before programs were kept, on a preset since renamed, opens on its new name's program "
          "without telling the host of an edit",
          "[plugin][presets][programs]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    struct HostEars final : juce::AudioProcessorListener {
        int edits = 0, gestures = 0, programReports = 0;
        void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override { ++edits; }
        void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& details) override {
            if (details.programChanged)
                ++programReports;
        }
        void audioProcessorParameterChangeGestureBegin(juce::AudioProcessor*, int) override { ++gestures; }
        void audioProcessorParameterChangeGestureEnd(juce::AudioProcessor*, int) override { ++gestures; }
    };
    int checked = 0;
    for (const auto& renamed : tf::kRenamedPresets) {
        const auto restored = std::make_unique<tf::PluginProcessor>();
        const int program = restored->programs.programOf(renamed.is);
        if (program < 0 || program == restored->getCurrentProgram())
            continue;
        INFO(renamed.was << " -> " << renamed.is);
        juce::MemoryBlock older;
        {
            const auto saving = std::make_unique<tf::PluginProcessor>();
            saving->presets.setCurrentName(std::string(renamed.was));
            juce::MemoryBlock saved;
            saving->getStateInformation(saved);
            const auto xml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize()));
            REQUIRE(xml != nullptr);
            xml->removeAttribute(hba::host::kHostProgramProperty.toString());
            juce::AudioProcessor::copyXmlToBinary(*xml, older);
        }
        HostEars host;
        restored->addListener(&host);
        restored->setStateInformation(older.getData(), static_cast<int>(older.getSize()));
        const int reportsWhileLoading = host.programReports;
        host.edits = host.gestures = 0;
        const int readBack = restored->getCurrentProgram();
        runMessageLoop();
        restored->removeListener(&host);
        INFO("Loading a session must never report a program change or an edit to the host (Live overrides its "
             "automation): resolve the renamed preset's program before the host reads getCurrentProgram() "
             "(HostPrograms in hba/host/host_programs.h).");
        CHECK(readBack == program);
        CHECK(restored->getCurrentProgram() == program);
        CHECK(reportsWhileLoading == 0);
        CHECK(host.programReports == 0);
        CHECK(host.edits == 0);
        CHECK(host.gestures == 0);
        ++checked;
    }
    CHECK(checked > 0);
}

TEST_CASE("Tract Form bounces at its on-render Quality and plays live as before", "[plugin][render-quality]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    // Both voices on the note with nothing moving them and the tract out, driven hard: what is off the note's
    // harmonics is folding.
    hba::host::BounceSetup setup;
    setup.patch = [](juce::AudioProcessor& p) {
        using hba::host::setParameter;
        for (const auto* id : {"aDetune", "bDetune", "drift", "beat", "width", "chorus", "subLevel", "tract", "mod1On",
                               "mod2On", "mod3On", "mod4On", "mod5On", "mod6On"})
            setParameter(p, id, 0.0f);
        setParameter(p, "foldType", 3.0f);
        setParameter(p, "cutoff", 18000.0f);
        setParameter(p, "drive", 1.0f);
    };
    const double f0 = 440.0 * std::pow(2.0, (setup.note - 69) / 12.0);
    const auto make = [] { return std::make_unique<tf::PluginProcessor>(); };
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

TEST_CASE("A Tract Form 2.1.4 session remaps VoiceModel indices and Morph into 3.0.0", "[plugin][state]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<tf::PluginProcessor>();
    // 2.1.4 VoiceModel indices: 0=Sine, 1=Saw, 2=Pulse, 3=PD.
    const std::array<std::pair<int, tf::VoiceModel>, 4> expected{{
        {0, tf::VoiceModel::sine},
        {1, tf::VoiceModel::saw},
        {2, tf::VoiceModel::pulse},
        {3, tf::VoiceModel::pd},
    }};
    for (const auto& [oldA, wantA] : expected) {
        const int oldB = (oldA + 1) % 4;
        const auto wantB = expected[static_cast<std::size_t>(oldB)].second;
        juce::ValueTree tree(proc->state.state.getType());
        const auto addParam = [&](const char* id, float val) {
            juce::ValueTree p("PARAM");
            p.setProperty("id", id, nullptr);
            p.setProperty("value", val, nullptr);
            tree.addChild(p, -1, nullptr);
        };
        addParam("reach", 14.0f);
        addParam("morph", 0.65f);
        addParam("aModel", static_cast<float>(oldA));
        addParam("bModel", static_cast<float>(oldB));
        juce::MemoryBlock blob;
        const auto xml = tree.createXml();
        REQUIRE(xml != nullptr);
        juce::AudioProcessor::copyXmlToBinary(*xml, blob);

        proc->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
        const auto params = proc->currentParams();
        CHECK(params.choice(tf::ParamId::aModel) == static_cast<int>(wantA));
        CHECK(params.choice(tf::ParamId::bModel) == static_cast<int>(wantB));
        CHECK(params[tf::ParamId::morphX] == Approx(0.65f).margin(0.01f));
    }
}
