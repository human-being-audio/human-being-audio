// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"
#include "PluginProcessor.h"
#include <memory>

#include "cl/groove_json.h"

#include <hba/host/audio_unit_order.h>
#include <hba/host/offline_export.h>
#include <hba/host/standalone_probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace cl;
using Catch::Approx;

namespace {
// Moves a processor away from its defaults, so a reset is visible.
void disturb(PluginModel& model) {
    model.set(ParamId::density, 0.9f);
    model.set(ParamId::swing, 0.6f);
    GrooveBank bank = model.groove().bank;
    bank.scenes[0] = Pattern{};
    bank.scenes[2].lanes[3].steps[5].velocity = 96;
    model.setGrooveBank(bank);
}

void requireDefaultState(PluginProcessor& proc) {
    PluginModel model(proc);
    for (int i = 0; i < kParamCount; ++i) {
        const auto id = static_cast<ParamId>(i);
        INFO(std::string(spec(id).key));
        CHECK(model.get(id) == Approx(spec(id).def).margin(1e-3f));
    }
    CHECK(model.groove().bank == GrooveBank{});
    CHECK(proc.curves.all() == defaultMotionCurves());
    CHECK(proc.matrix.routes() == ModRoutes{});
    CHECK(proc.matrix.macroNames() == MacroNames{});
}
} // namespace

TEST_CASE("The factory presets load: drum, Strike Body and slicer presets in eleven categories", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    const auto& all = proc.presets.all();
    std::set<std::string> categories;
    int factory = 0;
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (all[i].category == "User")
            continue; // presets saved on this machine
        ++factory;
        categories.insert(all[i].category);
        proc.presets.load(static_cast<int>(i));
        CHECK(proc.presets.currentName() == all[i].name);
        CHECK(proc.patterns.bank() == GrooveState(all[i].bank).bank);
    }
    CHECK(factory == 100);
    CHECK(categories == std::set<std::string>{"Drum & Bass", "Halftime", "Jungle", "Breaks", "Club", "Bass Music",
                                              "Strike Body", "MIDI Slicer", "Call & Response", "Turnarounds",
                                              "Minimal"});
}

TEST_CASE("A new instance opens on the default beat", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    requireDefaultState(proc);
    CHECK(proc.presets.currentName() == "Default Beat");
}

TEST_CASE("State round-trips parameters, curves and the groove bank", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor a;
    PluginModel modelA(a);
    modelA.set(ParamId::density, 0.72f);
    modelA.set(ParamId::fillEvery, 2.0f);
    modelA.setMotionCurve(1, curves::sine());
    ModRoute route{macroSource(2), destOf(ParamId::density), 0.4f, {}};
    modelA.setModRoute(5, route);
    MacroNames names{};
    names[2] = "Build";
    modelA.setMacroNames(names);

    GrooveBank bank = modelA.groove().bank;
    setPatternBars(bank.scenes[0], 2);
    bank.scenes[0].lanes[6].length = 7;
    bank.scenes[0].lanes[4].steps[15].velocity = 71;
    bank.scenes[0].lanes[4].steps[15].ratchet = 3;
    bank.scenes[0].fill.steps[1][14].velocity = 118;
    bank.slicerLength = 12;
    modelA.setGrooveBank(bank);
    const GrooveBank stored = modelA.groove().bank; // sanitised

    juce::MemoryBlock blob;
    a.getStateInformation(blob);
    REQUIRE(blob.getSize() > 0);

    PluginProcessor b;
    b.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    PluginModel modelB(b);
    CHECK(modelB.get(ParamId::density) == Approx(0.72f).margin(1e-3f));
    CHECK(static_cast<int>(modelB.get(ParamId::fillEvery) + 0.5f) == 2);
    CHECK(modelB.motionCurve(1) == curves::sine());
    CHECK(modelB.modRoute(5) == route);
    CHECK(modelB.macroName(2) == "Build");
    CHECK(modelB.groove().bank == stored);
}

TEST_CASE("A session saved before Keys loads with Keys off; a new one keeps its Keys", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor saving;
    {
        PluginModel model(saving);
        model.set(ParamId::keysMode, static_cast<float>(KeysMode::roll));
    }
    juce::MemoryBlock blob;
    saving.getStateInformation(blob);
    const auto xml = juce::AudioProcessor::getXmlFromBinary(blob.getData(), static_cast<int>(blob.getSize()));
    REQUIRE(xml != nullptr);

    PluginProcessor current;
    current.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(PluginModel(current).get(ParamId::keysMode) == Approx(static_cast<float>(KeysMode::roll)));

    // As 3.2 wrote it: no Keys parameter at all, and no kit stamp.
    xml->removeAttribute("kit");
    for (auto* child = xml->getFirstChildElement(); child != nullptr;) {
        auto* next = child->getNextElement();
        if (child->getStringAttribute("id") == juce::String(hba::host::toJuce(spec(ParamId::keysMode).key)))
            xml->removeChildElement(child, true);
        child = next;
    }
    juce::MemoryBlock old;
    juce::AudioProcessor::copyXmlToBinary(*xml, old);
    PluginProcessor restored;
    restored.setStateInformation(old.getData(), static_cast<int>(old.getSize()));
    CHECK(PluginModel(restored).get(ParamId::keysMode) == Approx(static_cast<float>(KeysMode::off)));
}

TEST_CASE("Saving state does not republish the bank", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    const std::uint32_t revision = proc.patterns.revision();
    juce::MemoryBlock first;
    proc.getStateInformation(first);
    juce::MemoryBlock second;
    proc.getStateInformation(second);
    CHECK(proc.patterns.revision() == revision);
    CHECK(first == second);
}

TEST_CASE("Each exported loop is a file of its own, which a host is given under the clip's name", "[plugin][export]") {
    // A host may still be reading the clip dragged before from where it lies.
    cl::RenderRequest request;
    cl::MidiExporter exporter;
    const auto first = exporter.writeTempWav(request, 0, "Export Test");
    REQUIRE(first.existsAsFile());
    const auto kept = first.getSize();
    request.bpm = 120.0;
    const auto second = exporter.writeTempWav(request, 0, "Export Test");
    REQUIRE(second.existsAsFile());
    CHECK(second != first);
    CHECK(first.getSize() == kept);
    CHECK(second.getSize() > kept);
    CHECK(hba::host::exportName(first) == "Export Test 172bpm Scene-A.wav");
    first.deleteFile();
    second.deleteFile();
}

TEST_CASE("A Cutline 2 session loads the default state", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    {
        PluginModel model(proc);
        disturb(model);
    }

    // What Cutline 2 wrote: no format attribute, a 2.0 pattern bank, parameters that no longer exist.
    juce::XmlElement old("Cutline");
    old.setAttribute("patternBank", R"({"scenes":[{"custom":true}]})");
    old.setAttribute("presetName", "Amen Chop 172");
    auto* param = old.createNewChildElement("PARAM");
    param->setAttribute("id", "gravity");
    param->setAttribute("value", 0.72);
    juce::MemoryBlock blob;
    juce::AudioProcessor::copyXmlToBinary(old, blob);

    proc.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    requireDefaultState(proc);
    CHECK(proc.presets.currentName() == "Default Beat");
}

namespace {
// A session as 3.1.3 saved it: the factory preset `now` loaded, under the name 3.1.3 gave it.
juce::MemoryBlock sessionNaming(std::string_view now, std::string_view was) {
    PluginProcessor saving;
    const auto& bank = saving.presets.all();
    const auto found = std::ranges::find(bank, now, &Preset::name);
    REQUIRE(found != bank.end());
    saving.presets.load(static_cast<int>(found - bank.begin()));
    saving.presets.setCurrentName(std::string(was));
    juce::MemoryBlock saved;
    saving.getStateInformation(saved);
    return saved;
}
} // namespace

TEST_CASE("A session or a favourite naming a factory preset by its old name finds it by its new one",
          "[plugin][presets]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto keyOf = [](const Preset& p) { return p.category + "/" + p.name; };
    PluginProcessor shipped;
    const auto& bank = shipped.presets.all();
    for (const auto& renamed : kRenamedFavourites) {
        INFO(renamed.was);
        CHECK(std::ranges::any_of(bank, [&](const Preset& p) { return keyOf(p) == renamed.is; }));
        CHECK(std::ranges::none_of(bank, [&](const Preset& p) { return keyOf(p) == renamed.was; }));
    }
    for (const auto& renamed : kRenamedPresets) {
        INFO(renamed.was);
        const auto saved = sessionNaming(renamed.is, renamed.was);
        PluginProcessor restored;
        restored.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        CHECK(restored.presets.currentName() == renamed.is);
        const int index = restored.presets.currentIndex();
        REQUIRE(index >= 0);
        const auto& preset = restored.presets.all()[static_cast<std::size_t>(index)];
        const std::string was = preset.category + "/" + std::string(renamed.was);
        CHECK(std::ranges::any_of(kRenamedFavourites,
                                  [&](const auto& r) { return r.was == was && r.is == keyOf(preset); }));
    }
}

TEST_CASE("A 3.1.3 session naming Amen opens Jungle Break, the pattern the library lists by its new name",
          "[plugin][presets]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto saved = sessionNaming("Jungle Break", "Amen");
    PluginProcessor restored;
    restored.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK(restored.presets.currentName() == "Jungle Break");
    PluginModel model(restored);
    const auto& library = model.patternLibrary();
    const auto pattern = std::ranges::find(library, std::string("Jungle Break"), &ui::LibraryPattern::name);
    REQUIRE(pattern != library.end());
    CHECK(model.groove().bank.scenes[0] == pattern->pattern);
    for (const std::string_view old : {"Amen", "Think"})
        CHECK(std::ranges::none_of(library, [old](const auto& p) { return p.name.find(old) != std::string::npos; }));
}

TEST_CASE("Rejected sessions preserve Cutline edits and the playing bank", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    {
        PluginModel model(proc);
        disturb(model);
    }
    juce::MemoryBlock before;
    proc.getStateInformation(before);
    const auto revision = proc.patterns.revision();
    const auto reject = [&](const juce::MemoryBlock& blob) {
        CHECK_FALSE(proc.restoreSession(blob.getData(), static_cast<int>(blob.getSize())));
        juce::MemoryBlock after;
        proc.getStateInformation(after);
        CHECK(after == before);
        CHECK(proc.patterns.revision() == revision);
    };
    reject(juce::MemoryBlock("junk", 4));
    const auto load = [&](const juce::XmlElement& xml) {
        juce::MemoryBlock blob;
        juce::AudioProcessor::copyXmlToBinary(xml, blob);
        reject(blob);
    };
    juce::XmlElement broken("Cutline");
    load(broken);
    broken.setAttribute("format", 3);
    broken.setAttribute("grooveBank", R"({"scenes":[{"bars":3}]})");
    load(broken);

    // The right format and a valid bank, under a root tag that is not Cutline's.
    juce::XmlElement other("NotCutline");
    other.setAttribute("format", 3);
    other.setAttribute("grooveBank", toJuce(serialiseGrooveBank(GrooveBank{})));
    load(other);

    // Cutline's tag and format 3, a parameter away from its default, and no bank.
    juce::XmlElement noBank("Cutline");
    noBank.setAttribute("format", 3);
    auto* param = noBank.createNewChildElement("PARAM");
    param->setAttribute("id", "density");
    param->setAttribute("value", 0.9);
    load(noBank);
}

TEST_CASE("A parameter the session does not carry takes its default, not the instance's value", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    {
        PluginModel model(proc);
        disturb(model);
        REQUIRE(model.get(ParamId::density) == Approx(0.9f).margin(1e-3f));
    }
    // A current session that carries Swing and the bank, but not Density. replaceState itself gives Density its
    // default: the APVTS appends a PARAM for it, and its child-added listener reads the missing value as the default.
    juce::XmlElement xml("Cutline");
    xml.setAttribute("format", 3);
    xml.setAttribute("grooveBank", toJuce(serialiseGrooveBank(GrooveBank{})));
    auto* param = xml.createNewChildElement("PARAM");
    param->setAttribute("id", "swing");
    param->setAttribute("value", 0.31);
    juce::MemoryBlock blob;
    juce::AudioProcessor::copyXmlToBinary(xml, blob);
    proc.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));

    PluginModel model(proc);
    CHECK(model.get(ParamId::swing) == Approx(0.31f).margin(1e-3f));
    CHECK(model.get(ParamId::density) == Approx(spec(ParamId::density).def).margin(1e-3f));
}

namespace {

// A host transport that is always playing at 120 BPM. The test advances it by each block's length.
struct FakePlayHead final : juce::AudioPlayHead {
    double ppq = 0.0;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo info;
        info.setBpm(120.0);
        info.setPpqPosition(ppq);
        info.setIsPlaying(true);
        return info;
    }
};

// Plays one bar (4 beats at 120 BPM and 48 kHz: 375 blocks of 256 samples) and returns the note numbers of its
// note-ons.
std::multiset<int> playBar(PluginProcessor& proc, FakePlayHead& head) {
    constexpr int kBlock = 256;
    juce::AudioBuffer<float> buf(2, kBlock);
    juce::MidiBuffer midi;
    std::multiset<int> notes;
    for (int i = 0; i < 375; ++i) {
        buf.clear();
        midi.clear();
        proc.processBlock(buf, midi);
        for (const auto metadata : midi) {
            const auto msg = metadata.getMessage();
            if (msg.isNoteOn())
                notes.insert(msg.getNoteNumber());
        }
        head.ppq += 120.0 / 60.0 / 48000.0 * kBlock;
    }
    return notes;
}

int laneNote(int lane) {
    return kKitNoteMaps[static_cast<std::size_t>(spec(ParamId::noteMap).def)][static_cast<std::size_t>(lane)];
}

} // namespace

TEST_CASE("With the transport playing, the plugin plays the bank it holds", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    FakePlayHead head;
    proc.setPlayHead(&head);
    proc.prepareToPlay(48000.0, 256);

    // The default beat: two kicks, two snares and eight closed hats.
    const std::multiset<int> first = playBar(proc, head);
    CHECK(first.size() == 12);
    CHECK(first.count(laneNote(0)) == 2);
    CHECK(first.count(laneNote(1)) == 2);
    CHECK(first.count(laneNote(4)) == 8);

    // An edit through the model: the hat lane cleared. The next bar plays without it.
    {
        PluginModel model(proc);
        GrooveBank bank = model.groove().bank;
        for (auto& step : bank.scenes[0].lanes[4].steps)
            step = {};
        model.setGrooveBank(bank);
    }
    const std::multiset<int> edited = playBar(proc, head);
    CHECK(edited.size() == 4);
    CHECK(edited.count(laneNote(4)) == 0);

    // A saved session with another bank: four on the floor on the kick only.
    PluginProcessor other;
    {
        PluginModel model(other);
        GrooveBank bank;
        bank.scenes[0] = Pattern{};
        for (const int step : {0, 4, 8, 12}) {
            bank.scenes[0].lanes[0].steps[static_cast<std::size_t>(step)].velocity = 100;
            bank.scenes[0].lanes[0].steps[static_cast<std::size_t>(step)].layer = Layer::core;
        }
        model.setGrooveBank(bank);
    }
    juce::MemoryBlock blob;
    other.getStateInformation(blob);
    proc.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    const std::multiset<int> loaded = playBar(proc, head);
    CHECK(loaded == std::multiset<int>{laneNote(0), laneNote(0), laneNote(0), laneNote(0)});
    proc.setPlayHead(nullptr);
}

TEST_CASE("The plugin plays a host's loop on time when a buffer runs past its end", "[plugin][loop]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    constexpr int kLoop = 24000, kBlock = 1024; // one beat at 120 BPM and 48 kHz
    struct Host final : juce::AudioPlayHead {
        int played = 0;
        juce::Optional<PositionInfo> getPosition() const override {
            PositionInfo info;
            info.setBpm(120.0);
            info.setPpqPosition((played % kLoop) / static_cast<double>(kLoop));
            info.setIsPlaying(true);
            info.setIsLooping(true);
            info.setLoopPoints(LoopPoints{0.0, 1.0});
            return info;
        }
    } host;
    PluginProcessor proc;
    proc.prepareToPlay(48000.0, kBlock);
    proc.setPlayHead(&host);
    std::array<std::vector<std::pair<int, int>>, 5> passes; // each one's note-ons: when, and which
    juce::AudioBuffer<float> buf(2, kBlock);
    for (; host.played < 5 * kLoop - kBlock; host.played += kBlock) {
        buf.clear();
        juce::MidiBuffer midi;
        proc.processBlock(buf, midi);
        for (const auto metadata : midi)
            if (metadata.getMessage().isNoteOn()) {
                const int at = host.played + metadata.samplePosition + 1; // a hit on the beat may round to before it
                passes[static_cast<std::size_t>(at / kLoop)].emplace_back(at % kLoop,
                                                                          metadata.getMessage().getNoteNumber());
            }
    }
    proc.setPlayHead(nullptr);
    // The first pass is played from its start with no turn behind it.
    REQUIRE(passes[0].size() >= 2);
    CHECK(passes[0].front().first <= 1);
    for (const std::size_t pass : {1u, 2u, 3u}) {
        CAPTURE(pass);
        REQUIRE(passes[pass].size() == passes[0].size());
        for (std::size_t i = 0; i < passes[0].size(); ++i) {
            CHECK(passes[pass][i].second == passes[0][i].second);
            CHECK(std::abs(passes[pass][i].first - passes[0][i].first) <= 1);
        }
    }
}

TEST_CASE("Undo and redo restore a parameter edit", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    PluginModel model(proc);

    model.begin(ParamId::density);
    model.set(ParamId::density, 0.85f);
    model.end(ParamId::density);
    REQUIRE(model.canUndo());
    model.undo();
    CHECK(model.get(ParamId::density) == Approx(spec(ParamId::density).def).margin(1e-3f));
    REQUIRE(model.canRedo());
    model.redo();
    CHECK(model.get(ParamId::density) == Approx(0.85f).margin(1e-3f));
}

namespace {

// Counts writes of the groove bank into the plugin's state tree.
struct BankWrites final : juce::ValueTree::Listener {
    explicit BankWrites(juce::ValueTree tree) : tree_(std::move(tree)) { tree_.addListener(this); }
    ~BankWrites() override { tree_.removeListener(this); }
    void valueTreePropertyChanged(juce::ValueTree&, const juce::Identifier& property) override {
        if (property == kGrooveBankProp)
            ++count;
    }
    int count = 0;

  private:
    juce::ValueTree tree_;
};

GrooveBank withHat(GrooveBank bank, int step) {
    bank.scenes[0].lanes[4].steps[static_cast<std::size_t>(step)].velocity = 64;
    bank.scenes[0].lanes[4].steps[static_cast<std::size_t>(step)].layer = Layer::detail;
    return bank;
}

} // namespace

TEST_CASE("One grid gesture is one undo step and one state write", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    PluginModel model(proc);
    BankWrites writes(proc.state.state);
    const GrooveBank original = model.groove().bank;
    const auto storedBank = [&proc] { return proc.state.state.getProperty(kGrooveBankProp).toString(); };
    const juce::String storedBefore = storedBank();

    // A paint drag across eight cells: every change reaches the engine at once, the state tree only at the end.
    GrooveBank bank = original;
    model.beginGrooveEdit();
    for (int step = 1; step < 16; step += 2) {
        bank = withHat(bank, step);
        model.setGrooveBank(bank);
        CHECK(proc.patterns.bank() == GrooveState(bank).bank);
    }
    CHECK(writes.count == 0);
    CHECK(storedBank() == storedBefore);
    model.endGrooveEdit();
    CHECK(writes.count == 1);
    CHECK(storedBank() == toJuce(serialiseGrooveBank(GrooveState(bank).bank)));

    REQUIRE(model.canUndo());
    model.undo();
    CHECK(model.groove().bank == original);
    CHECK_FALSE(model.canUndo());
    model.redo();
    CHECK(model.groove().bank == GrooveState(bank).bank);
    model.undo();

    // Two clicks 100 ms apart are two gestures, so two undo steps.
    const GrooveBank first = withHat(original, 1);
    const GrooveBank second = withHat(first, 3);
    model.beginGrooveEdit();
    model.setGrooveBank(first);
    model.endGrooveEdit();
    juce::Thread::sleep(100);
    model.beginGrooveEdit();
    model.setGrooveBank(second);
    model.endGrooveEdit();
    model.undo();
    CHECK(model.groove().bank == GrooveState(first).bank);
    model.undo();
    CHECK(model.groove().bank == original);

    // A gesture that edits nothing takes no snapshot and writes nothing.
    const int before = writes.count;
    model.beginGrooveEdit();
    model.endGrooveEdit();
    CHECK(writes.count == before);
    CHECK_FALSE(model.canUndo());
}

TEST_CASE("Undo or A/B pressed while the grid is painted leaves the rest of the stroke one undo step", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    PluginModel model(proc);
    const GrooveBank original = model.groove().bank;
    model.beginGrooveEdit();
    model.setGrooveBank(withHat(original, 1));
    GrooveBank from = original;
    SECTION("Undo") { model.undo(); }
    SECTION("A/B") {
        model.toggleAB(); // B starts as A
        from = GrooveState(withHat(original, 1)).bank;
    }
    CHECK(model.groove().bank == from);
    GrooveBank bank = from;
    for (int step = 3; step < 11; step += 2) {
        bank = withHat(bank, step);
        model.setGrooveBank(bank);
    }
    model.endGrooveEdit();
    CHECK(proc.state.state.getProperty(kGrooveBankProp).toString() ==
          toJuce(serialiseGrooveBank(GrooveState(bank).bank)));
    REQUIRE(model.canUndo());
    model.undo();
    CHECK(model.groove().bank == from);
    CHECK_FALSE(model.canUndo());
}

TEST_CASE("Edits outside a gesture are each their own undo step, written at once", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    PluginModel model(proc);
    BankWrites writes(proc.state.state);
    const GrooveBank original = model.groove().bank;
    const GrooveBank first = withHat(original, 1);
    const GrooveBank second = withHat(first, 3);
    model.setGrooveBank(first);  // a menu choice
    model.setGrooveBank(second); // Vary, straight after: no coalescing
    CHECK(writes.count == 2);
    model.undo();
    CHECK(model.groove().bank == GrooveState(first).bank);
    model.undo();
    CHECK(model.groove().bank == original);
}

TEST_CASE("The model serves a sanitised bank with the engine's density maps", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    PluginModel model(proc);
    GrooveBank bank = model.groove().bank;
    bank.scenes[0].lanes[0].steps[40].velocity = 96; // beyond a one-bar pattern
    bank.scenes[0].lanes[4].steps[3].velocity = 56;
    bank.scenes[0].lanes[4].steps[3].layer = Layer::detail;
    model.setGrooveBank(bank);

    const GrooveState& groove = model.groove();
    CHECK_FALSE(groove.bank.scenes[0].lanes[0].steps[40].on());
    CHECK(groove.maps[0].onAt[0][0] == Approx(0.0f)); // Core
    CHECK(groove.maps[0].onAt[4][3] == Approx(1.0f)); // the only Detail step arrives at 100%
    CHECK(groove.bank == proc.patterns.bank());
}

TEST_CASE("Bypass sends a note-off for every sounding note, then passes MIDI through, SysEx aside", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    for (const bool slicer : {false, true}) {
        INFO((slicer ? "MIDI Slicer with a held chord" : "drums"));
        PluginProcessor proc;
        FakePlayHead head;
        proc.setPlayHead(&head);
        proc.prepareToPlay(48000.0, 256);
        if (slicer) {
            PluginModel model(proc);
            model.set(ParamId::engineMode, static_cast<float>(EngineMode::slicer));
        }

        // One block from beat 0: the drums' kick and hat, or the slicer's first stab of the held chord, start ringing.
        juce::AudioBuffer<float> buf(2, 256);
        juce::MidiBuffer midi;
        if (slicer)
            for (const int note : {48, 55, 63})
                midi.addEvent(juce::MidiMessage::noteOn(1, note, static_cast<juce::uint8>(100)), 0);
        proc.processBlock(buf, midi);
        std::multiset<int> sounding;
        for (const auto metadata : midi) {
            const auto msg = metadata.getMessage();
            if (msg.isNoteOn())
                sounding.insert(msg.getNoteNumber());
            else if (msg.isNoteOff())
                sounding.erase(msg.getNoteNumber());
        }
        REQUIRE_FALSE(sounding.empty());

        // Bypassed, with a control change and a new note arriving: the note-offs come first, then the input as it was.
        // A SysEx dump, longer than Cutline sets aside for the input, is left out, as it is when Cutline plays.
        head.ppq += 120.0 / 60.0 / 48000.0 * 256;
        midi.clear();
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 7, 90), 0);
        const std::vector<juce::uint8> dump(8190, 0x11);
        midi.addEvent(juce::MidiMessage::createSysExMessage(dump.data(), static_cast<int>(dump.size())), 9);
        midi.addEvent(juce::MidiMessage::noteOn(1, 72, static_cast<juce::uint8>(80)), 17);
        proc.processBlockBypassed(buf, midi);
        std::multiset<int> released;
        std::vector<juce::MidiMessage> rest;
        for (const auto metadata : midi) {
            const auto msg = metadata.getMessage();
            if (msg.isNoteOff()) {
                CHECK(rest.empty()); // before the pass-through input
                CHECK(metadata.samplePosition == 0);
                released.insert(msg.getNoteNumber());
            } else {
                rest.push_back(msg);
            }
        }
        CHECK(released == sounding);
        REQUIRE(rest.size() == 2);
        CHECK(rest[0].isControllerOfType(7));
        CHECK(rest[1].isNoteOn());
        CHECK(rest[1].getNoteNumber() == 72);

        // Still bypassed: nothing more to release.
        midi.clear();
        proc.processBlockBypassed(buf, midi);
        CHECK(midi.getNumEvents() == 0);

        // A note-off for a note Cutline consumed (its note-on never passed through) does not pass while bypassed.
        midi.clear();
        midi.addEvent(juce::MidiMessage::noteOff(1, 60), 3);
        proc.processBlockBypassed(buf, midi);
        CHECK(midi.getNumEvents() == 0);

        // Bypass ends while 72 is still held: its note-off reaches the instrument once, and only once.
        auto noteOffsFor = [&](int note) {
            int count = 0;
            for (const auto metadata : midi)
                if (metadata.getMessage().isNoteOff() && metadata.getMessage().getNoteNumber() == note)
                    ++count;
            return count;
        };
        midi.clear();
        midi.addEvent(juce::MidiMessage::noteOff(1, 72), 5);
        proc.processBlock(buf, midi);
        CHECK(noteOffsFor(72) == 1);
        midi.clear();
        midi.addEvent(juce::MidiMessage::noteOff(1, 72), 5);
        proc.processBlock(buf, midi);
        CHECK(noteOffsFor(72) == 0);

        // 100 notes and the sustain pedal go down while bypassed; bypass ends; every release reaches the instrument.
        midi.clear();
        for (int i = 0; i < 100; ++i)
            midi.addEvent(juce::MidiMessage::noteOn(3 + i / 50, 20 + i % 50, static_cast<juce::uint8>(90)), i);
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 100);
        proc.processBlockBypassed(buf, midi);
        midi.clear();
        for (int i = 0; i < 100; ++i)
            midi.addEvent(juce::MidiMessage::noteOff(3 + i / 50, 20 + i % 50), i);
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 64, 0), 120);
        proc.processBlock(buf, midi);
        int offs = 0;
        int pedalUps = 0;
        for (const auto metadata : midi) {
            const auto msg = metadata.getMessage();
            offs += msg.isNoteOff() && (msg.getChannel() == 3 || msg.getChannel() == 4) ? 1 : 0;
            pedalUps += msg.isSustainPedalOff() ? 1 : 0;
        }
        CHECK(offs == 100);
        CHECK(pedalUps == 1);
        midi.clear();
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 64, 0), 0);
        proc.processBlock(buf, midi);
        pedalUps = 0;
        for (const auto metadata : midi)
            pedalUps += metadata.getMessage().isSustainPedalOff() ? 1 : 0;
        CHECK(pedalUps == 0); // released once only
        proc.setPlayHead(nullptr);
    }
}

TEST_CASE("A host that resets Cutline, or prepares it again, ends every note it sent and every sound of its own",
          "[plugin][reset]") {
    const bool prepares = GENERATE(false, true);
    INFO("the host " << (prepares ? "prepares again" : "resets"));
    const juce::ScopedJuceInitialiser_GUI gui;
    for (const bool slicer : {false, true})
        for (const bool stops : {false, true}) {
            INFO((slicer ? "MIDI Slicer with a held chord" : "drums, a pad struck")
                 << ", and the host " << (stops ? "stops" : "plays on"));
            PluginProcessor proc;
            struct Host final : juce::AudioPlayHead {
                FakePlayHead rolling;
                bool playing = true;
                juce::Optional<PositionInfo> getPosition() const override {
                    auto info = rolling.getPosition();
                    info->setIsPlaying(playing);
                    return info;
                }
            } host;
            host.rolling.ppq = 0.1; // past the kit's first hits: after the reset nothing new falls due
            proc.setPlayHead(&host);
            proc.prepareToPlay(48000.0, 256);
            PluginModel model(proc);
            juce::AudioBuffer<float> buf(2, 256);
            juce::MidiBuffer midi;
            if (slicer) {
                model.set(ParamId::engineMode, static_cast<float>(EngineMode::slicer));
                host.rolling.ppq = 0.0;
                for (const int note : {48, 55, 63})
                    midi.addEvent(juce::MidiMessage::noteOn(1, note, static_cast<juce::uint8>(100)), 0);
            } else {
                proc.strikeLane(0, 110);
            }
            proc.processBlock(buf, midi);
            std::multiset<int> sounding;
            for (const auto metadata : midi)
                if (const auto msg = metadata.getMessage(); msg.isNoteOn())
                    sounding.insert(msg.getNoteNumber());
                else if (msg.isNoteOff())
                    sounding.erase(msg.getNoteNumber());
            REQUIRE_FALSE(sounding.empty());
            REQUIRE(buf.getMagnitude(0, 256) > 0.0f);

            if (prepares)
                proc.prepareToPlay(96000.0, 512);
            else
                proc.reset();
            host.playing = !stops;
            host.rolling.ppq += 120.0 / 60.0 / 48000.0 * 256;
            midi.clear();
            proc.processBlock(buf, midi);
            std::multiset<int> released;
            for (const auto metadata : midi)
                if (const auto msg = metadata.getMessage(); msg.isNoteOff() && metadata.samplePosition == 0)
                    released.insert(msg.getNoteNumber());
                else
                    CHECK_FALSE(msg.isNoteOn());
            CHECK(released == sounding);
            CHECK(buf.getMagnitude(0, 256) == 0.0f);
            proc.setPlayHead(nullptr);
        }
}

TEST_CASE("Cutline comes back from a bypass with none of the drum it was sounding", "[plugin][bypass]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    FakePlayHead head;
    head.ppq = 0.1; // past the kit's first hits: only the struck pad sounds
    proc.setPlayHead(&head);
    proc.prepareToPlay(48000.0, 480);
    const auto play = [&](int blocks, bool bypassed) {
        float peak = 0.0f;
        for (int i = 0; i < blocks; ++i) {
            juce::AudioBuffer<float> buf(2, 480);
            juce::MidiBuffer midi;
            if (bypassed)
                proc.processBlockBypassed(buf, midi);
            else
                proc.processBlock(buf, midi);
            peak = std::max(peak, buf.getMagnitude(0, 480));
        }
        return peak;
    };
    proc.strikeLane(0, 110);
    REQUIRE(play(1, false) > 0.05f);
    CHECK(play(200, true) == 0.0f); // 2 s
    CHECK(play(10, false) == 0.0f);
    proc.strikeLane(0, 110);
    CHECK(play(1, false) > 0.05f);
    proc.setPlayHead(nullptr);
}

TEST_CASE("The model hands the UI every note the engine sent, once", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    FakePlayHead head;
    proc.setPlayHead(&head);
    proc.prepareToPlay(48000.0, 256);
    PluginModel model(proc);
    const std::multiset<int> played = playBar(proc, head);
    REQUIRE(played.size() == 12);

    model.refreshVisuals();
    const ui::Visuals& v = model.visuals();
    REQUIRE(v.sentCount == 12);
    std::multiset<int> sent;
    for (int i = 0; i < v.sentCount; ++i) {
        const SentNote& note = v.sent[static_cast<std::size_t>(i)];
        sent.insert(note.note);
        CHECK((note.lane == 0 || note.lane == 1 || note.lane == 4));
        if (i > 0)
            CHECK(note.seq == v.sent[static_cast<std::size_t>(i - 1)].seq + 1);
    }
    CHECK(sent == played);
    model.refreshVisuals();
    CHECK(model.visuals().sentCount == 0); // drained
    proc.setPlayHead(nullptr);
}

TEST_CASE("While the Density pad is held, the UI resolves with its Density and Dynamics", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    PluginModel model(proc);
    model.set(ParamId::padProgram, static_cast<float>(PadProgram::density));
    model.set(ParamId::padX, 0.15f);
    model.set(ParamId::padY, 0.85f);
    model.refreshVisuals();
    CHECK(model.visuals().position.density == Approx(spec(ParamId::density).def));

    model.set(ParamId::padHold, 1.0f);
    model.refreshVisuals(); // stopped: from the parameters
    CHECK(model.visuals().position.density == Approx(0.15f).margin(1e-3f));
    CHECK(model.visuals().position.dynamics == Approx(0.85f).margin(1e-3f));

    FakePlayHead head;
    proc.setPlayHead(&head);
    proc.prepareToPlay(48000.0, 256);
    playBar(proc, head);
    model.refreshVisuals(); // playing: from the engine's telemetry
    REQUIRE(model.visuals().playing);
    CHECK(model.visuals().position.density == Approx(0.15f).margin(1e-3f));
    CHECK(model.visuals().position.dynamics == Approx(0.85f).margin(1e-3f));
    proc.setPlayHead(nullptr);
}

TEST_CASE("processBlock renders finite audition audio", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);

    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    for (int i = 0; i < 40; ++i) {
        buf.clear();
        midi.clear();
        proc.processBlock(buf, midi);
        for (int ch = 0; ch < 2; ++ch) {
            const float* data = buf.getReadPointer(ch);
            for (int s = 0; s < 256; ++s)
                REQUIRE(std::isfinite(data[s]));
        }
    }
}

TEST_CASE("The audition kit rings out inside the reported host tail", "[plugin][tail]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    constexpr int rate = 48000, block = 256;
    proc.prepareToPlay(rate, block);

    proc.state.getParameter("audition")->setValueNotifyingHost(0.0f);
    {
        INFO("With Audition off Cutline writes no audio, so getTailLengthSeconds() must return 0");
        CHECK(proc.getTailLengthSeconds() == 0.0);
    }

    proc.state.getParameter("audition")->setValueNotifyingHost(1.0f);
    proc.state.getParameter("auditionGain")->setValueNotifyingHost(1.0f);
    const double asSet = proc.getTailLengthSeconds();
    double atLeast = 0.0;
    const auto lengthen = [&](ModSource source) {
        ModRoutes routes{};
        routes[0] = {source, destOf(voiceParam(7, kit::Field::decay)), 1.0f, {}};
        proc.matrix.setRoutes(routes);
        atLeast = asSet;
    };
    SECTION("The kit as set") {}
    SECTION("A macro lengthens a drum") {
        lengthen(macroSource(0));
        proc.state.getParameter("macro1")->setValueNotifyingHost(1.0f);
    }
    SECTION("The hit's velocity lengthens a drum") { lengthen(ModSource::velocity); }
    const double reported = proc.getTailLengthSeconds();
    REQUIRE(reported > 0.0);
    REQUIRE(reported < 60.0);

    // Every lane at once at full velocity and level, so the longest voice is among them.
    for (int lane = 0; lane < kDrumLaneCount; ++lane)
        proc.strikeLane(lane, 127);
    const float audible = std::pow(10.0f, -90.0f / 20.0f);
    juce::AudioBuffer<float> buf(2, block);
    juce::MidiBuffer midi;
    float peak = 0.0f;
    int lastAudible = -1;
    const int total = static_cast<int>(std::ceil((reported + 1.0) * rate));
    for (int start = 0; start < total; start += block) {
        buf.clear();
        midi.clear();
        proc.processBlock(buf, midi);
        for (int ch = 0; ch < 2; ++ch) {
            const float* data = buf.getReadPointer(ch);
            for (int s = 0; s < block; ++s) {
                const float level = std::abs(data[s]);
                peak = std::max(peak, level);
                if (level > audible)
                    lastAudible = std::max(lastAudible, start + s);
            }
        }
    }
    REQUIRE(peak > 0.01f);
    const double measured = static_cast<double>(lastAudible + 1) / rate;
    INFO("Audition kit, every lane struck at velocity 127 and 0 dB: above -90 dB for "
         << measured << " s after the strike, but the reported tail is " << reported
         << " s; make kit::tailSeconds() cover the longest voice");
    CHECK(measured <= reported);
    CHECK(measured > atLeast); // a route that lengthens a drum is heard past the kit's own tail
}

TEST_CASE("cutline renders a mono host block beyond the prepared size", "[plugin][oversized]") {
    juce::ScopedJuceInitialiser_GUI gui;
    cl::PluginProcessor proc;
    auto layout = proc.getBusesLayout();
    layout.outputBuses.set(0, juce::AudioChannelSet::mono());
    for (int b = 1; b < layout.outputBuses.size(); ++b)
        layout.outputBuses.set(b, juce::AudioChannelSet::disabled());
    REQUIRE(proc.setBusesLayout(layout));
    proc.prepareToPlay(48000, 64);
    FakePlayHead head;
    proc.setPlayHead(&head);
    proc.state.getParameter("audition")->setValueNotifyingHost(1.0f);
    juce::AudioBuffer<float> audio(1, 8192);
    audio.clear();
    juce::MidiBuffer midi;
    proc.processBlock(audio, midi);
    CHECK_FALSE(midi.isEmpty());
    CHECK(audio.getMagnitude(0, 8192) > 0.001f);
    proc.setPlayHead(nullptr);
}

TEST_CASE("The host reads typed values as the editor's fields do", "[plugin][host]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    REQUIRE(proc.getParameters().size() == kParamCount + hba::core::kDepthSlots);
    // A host's typed entry reads the way the editor's fields do.
    auto* density = dynamic_cast<juce::RangedAudioParameter*>(proc.state.getParameter("density"));
    REQUIRE(density != nullptr);
    CHECK(density->convertFrom0to1(density->getValueForText("62%")) == Approx(0.62f).margin(1e-4f));
    CHECK(density->getText(density->convertTo0to1(0.62f), 32) == "62%");
    auto* shift = dynamic_cast<juce::RangedAudioParameter*>(proc.state.getParameter("shiftMs"));
    REQUIRE(shift != nullptr);
    CHECK(shift->convertFrom0to1(shift->getValueForText("-4 ms")) == Approx(-4.0f).margin(1e-3f));
    auto* speed = dynamic_cast<juce::RangedAudioParameter*>(proc.state.getParameter("motion1Speed"));
    REQUIRE(speed != nullptr);
    CHECK(speed->convertFrom0to1(speed->getValueForText("x2")) == Approx(2.0f).margin(1e-3f));
}

TEST_CASE("A matrix edit, a rename and a curve stroke are each one undo step", "[plugin][host]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    PluginModel model(proc);
    model.beginMatrixEdit();
    model.setRoute(0, {static_cast<int>(ModSource::macro1), static_cast<int>(ParamId::density), 0.5f, {}});
    model.setRoute(1, {static_cast<int>(ModSource::macro1), static_cast<int>(ParamId::swing), 0.2f, {}});
    model.endMatrixEdit();
    REQUIRE(model.canUndo());
    model.setMacroName(0, "Build");
    model.beginCurveEdit();
    model.playCurve(0);
    model.setCurve(0, curves::sine());
    model.setCurve(0, curves::triangle());
    model.endCurveEdit();
    CHECK(model.curvePlayed(0));
    model.undo(); // the stroke, and the switch to the drawn curve with it
    CHECK_FALSE(model.curvePlayed(0));
    CHECK(model.motionCurve(0) == defaultMotionCurves()[0]);
    CHECK(model.macroName(0) == "Build");
    model.undo(); // the rename
    CHECK(model.macroName(0).empty());
    CHECK(model.route(1).dest == static_cast<int>(ParamId::swing));
    model.undo(); // both routes at once
    CHECK(model.route(0).source == hba::kit::kNoSource);
    CHECK(model.route(1).source == hba::kit::kNoSource);
    // A matrix edit that changed nothing leaves no step.
    model.beginMatrixEdit();
    model.endMatrixEdit();
    CHECK_FALSE(model.canUndo());
}

TEST_CASE("A route set outside a matrix edit is its own undo step", "[plugin][host]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    PluginModel model(proc);
    const ModRoute route{macroSource(0), destOf(ParamId::density), 0.5f, {}};
    model.setModRoute(0, route);
    REQUIRE(model.canUndo());
    model.undo();
    CHECK(model.modRoute(0) == ModRoute{});
    model.redo();
    CHECK(model.modRoute(0) == route);

    // Inside a matrix edit, every route it sets is one step.
    model.beginMatrixEdit();
    model.setModRoute(1, {macroSource(1), destOf(ParamId::swing), 0.2f, {}});
    model.setModRoute(2, {macroSource(2), destOf(ParamId::dynamics), 0.3f, {}});
    model.endMatrixEdit();
    model.undo();
    CHECK(model.modRoute(1) == ModRoute{});
    CHECK(model.modRoute(2) == ModRoute{});
    CHECK(model.modRoute(0) == route);
}

TEST_CASE("A macro routed to Density plays, and the engine reports it played", "[plugin][host]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    PluginModel model(proc);
    model.setModRoute(0, {macroSource(0), destOf(ParamId::density), 0.5f, {}});
    model.set(ParamId::density, 0.2f);
    model.set(macroParam(0), 0.6f);
    juce::AudioBuffer<float> audio(2, 512);
    juce::MidiBuffer midi;
    proc.processBlock(audio, midi);
    model.refreshVisuals();
    // Stopped: the model applies the routes as the engine reads them.
    CHECK(model.played(static_cast<int>(ParamId::density)) == Approx(0.5f).margin(1e-4f));
    CHECK(model.playedParams()[ParamId::density] == Approx(0.5f).margin(1e-4f));
}

TEST_CASE("A dragged clip is played with the mod wheel and the pitch bend where the player has them",
          "[plugin][host]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    PluginModel model(proc);
    model.setModRoute(0, {ModSource::modWheel, destOf(ParamId::velocity), -0.5f, {}});
    model.setModRoute(1, {ModSource::pitchBend, destOf(voiceParam(0, kit::Field::level)), 0.5f, {}});
    // What the editor's corner writes, read back and taken away again.
    const auto clip = [&](ui::ExportKind kind) {
        model.renderExport(kind);
        juce::MemoryBlock bytes;
        model.exportedFile(kind).loadFileAsData(bytes);
        model.exportedFile(kind).deleteFile();
        REQUIRE(bytes.getSize() > 0);
        return bytes;
    };
    const auto play = [&](const juce::MidiMessage& message) {
        juce::AudioBuffer<float> audio(2, 512);
        juce::MidiBuffer midi;
        midi.addEvent(message, 0);
        proc.processBlock(audio, midi);
        model.refreshVisuals();
    };
    const auto midiAtRest = clip(ui::ExportKind::midi);
    const auto wavAtRest = clip(ui::ExportKind::wav);
    play(juce::MidiMessage::controllerEvent(1, 1, 127));
    CHECK(bool(clip(ui::ExportKind::midi) != midiAtRest));
    play(juce::MidiMessage::controllerEvent(1, 1, 0));
    CHECK(bool(clip(ui::ExportKind::midi) == midiAtRest));
    play(juce::MidiMessage::pitchWheel(1, 0));
    CHECK(bool(clip(ui::ExportKind::wav) != wavAtRest));
    play(juce::MidiMessage::pitchWheel(1, 8192));

    // With no route from the wheel, it plays Macro 1.
    model.setModRoute(0, {macroSource(0), destOf(ParamId::velocity), -0.5f, {}});
    play(juce::MidiMessage::controllerEvent(1, 1, 0));
    CHECK(bool(clip(ui::ExportKind::midi) == midiAtRest));
    play(juce::MidiMessage::controllerEvent(1, 1, 127));
    const auto wheelUp = clip(ui::ExportKind::midi);
    CHECK(bool(wheelUp != midiAtRest));
    play(juce::MidiMessage::controllerEvent(1, 1, 0));
    model.set(macroParam(0), 1.0f);
    CHECK(bool(clip(ui::ExportKind::midi) == wheelUp));
}

TEST_CASE("The stage's corner hands over nothing while the clip is empty", "[plugin][export]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    PluginModel model(proc);
    juce::AudioBuffer<float> audio(2, 512);
    const auto play = [&](std::initializer_list<int> pressed, std::initializer_list<int> released) {
        juce::MidiBuffer midi;
        for (const int note : pressed)
            midi.addEvent(juce::MidiMessage::noteOn(1, note, static_cast<juce::uint8>(100)), 0);
        for (const int note : released)
            midi.addEvent(juce::MidiMessage::noteOff(1, note), 0);
        proc.processBlock(audio, midi);
        model.refreshVisuals();
    };
    const auto exports = [&] { // what each corner does when clicked
        std::array<ui::ExportState, 2> after{};
        for (const auto kind : {ui::ExportKind::midi, ui::ExportKind::wav}) {
            const auto before = model.exportedFile(kind);
            const bool nothing = model.exportState(kind) == ui::ExportState::nothing;
            model.renderExport(kind);
            after[static_cast<std::size_t>(kind)] = model.exportState(kind);
            CHECK((model.exportedFile(kind) == before) == nothing);
        }
        return after;
    };
    using enum ui::ExportState;
    play({}, {});
    CHECK(exports() == std::array{ready, ready});

    model.set(ParamId::engineMode, 1.0f);
    play({}, {});
    CHECK(exports() == std::array{nothing, nothing});
    play({48, 55}, {});
    CHECK(exports() == std::array{ready, ready});

    model.set(ParamId::slicerStyle, static_cast<float>(SlicerStyle::clipSlice));
    play({}, {});
    CHECK(exports() == std::array{nothing, nothing});

    model.set(ParamId::slicerStyle, static_cast<float>(SlicerStyle::stabChop));
    play({}, {48, 55});
    CHECK(exports() == std::array{nothing, nothing});
}

TEST_CASE("Playing the pad records no undo step, and Undo or A/B never re-engage Hold", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    PluginModel model(proc);

    model.begin(ParamId::density);
    model.set(ParamId::density, 0.8f);
    model.end(ParamId::density);
    REQUIRE(model.canUndo());

    // Hold engaged, the pad dragged and Fill now pressed: performance, not edits.
    for (const auto id : {ParamId::padHold, ParamId::padX, ParamId::padY, ParamId::padTouch, ParamId::fillNow}) {
        model.begin(id);
        model.set(id, 1.0f);
        model.end(id);
    }
    model.undo(); // the density edit, not the pad
    CHECK(model.get(ParamId::density) == Approx(spec(ParamId::density).def).margin(1e-3f));
    CHECK_FALSE(model.canUndo());
    CHECK(model.get(ParamId::padHold) == Approx(1.0f));
    CHECK(model.get(ParamId::padX) == Approx(1.0f));

    model.set(ParamId::padHold, 0.0f); // released
    model.redo();
    CHECK(model.get(ParamId::padHold) == Approx(0.0f));
    model.toggleAB();
    model.toggleAB();
    CHECK(model.get(ParamId::padHold) == Approx(0.0f));
}

TEST_CASE("Loading a preset neither releases nor engages Hold", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    PluginModel model(proc);
    model.set(ParamId::padHold, 1.0f);
    model.set(ParamId::padX, 0.3f);
    proc.presets.load(0);
    CHECK(model.get(ParamId::padHold) == Approx(1.0f));
    CHECK(model.get(ParamId::padX) == Approx(0.3f).margin(1e-3f));

    // A preset that holds Hold (as a user preset saved with Hold engaged once did) does not engage it.
    model.set(ParamId::padHold, 0.0f);
    auto& presets = const_cast<std::vector<Preset>&>(proc.presets.all()); // the processor's own, not const
    presets[0].params[ParamId::padHold] = 1.0f;
    proc.presets.load(0);
    CHECK(model.get(ParamId::padHold) == Approx(0.0f));
}

TEST_CASE("Loading a preset leaves every lane on the output the session gave it", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    PluginModel model(proc);
    model.set(voiceOutputParam(0), 1.0f);
    model.set(voiceOutputParam(5), 6.0f);
    const auto routed = [&] {
        CHECK(proc.currentParams().choice(voiceOutputParam(0)) == 1);
        CHECK(proc.currentParams().choice(voiceOutputParam(5)) == 6);
        CHECK(proc.currentParams().choice(voiceOutputParam(2)) == 0);
    };
    proc.presets.load(3);
    routed();
    // Nor does one that names an output of its own.
    auto& presets = const_cast<std::vector<Preset>&>(proc.presets.all()); // the processor's own, not const
    presets[4].params[voiceOutputParam(0)] = 4.0f;
    presets[4].params[voiceOutputParam(2)] = 3.0f;
    proc.presets.load(4);
    routed();
    model.undo();
    routed();
}

TEST_CASE("A preset's print is keyed on the values it is drawn from, not only its name and bank", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    PluginModel model(proc);
    std::uint64_t before = 0;
    std::uint64_t after = 0;
    std::function<std::array<float, 24>()> job;
    REQUIRE(model.presetPrint(0, before, job));
    // The same preset saved again under its name, category and bank, with another Density.
    auto& presets = const_cast<std::vector<Preset>&>(proc.presets.all()); // the processor's own, not const
    auto& density = presets[0].params[ParamId::density];
    density = density > 0.5f ? 0.1f : 0.9f;
    REQUIRE(model.presetPrint(0, after, job));
    CHECK(after != before);
}

TEST_CASE("Wheel nudges coalesce into one undo step and a session load clears history", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    PluginModel model(proc);
    const float start = model.get(ParamId::swing);
    for (int i = 0; i < 4; ++i) {
        model.beginNudge(ParamId::swing);
        model.set(ParamId::swing, model.get(ParamId::swing) + 0.05f);
        model.end(ParamId::swing);
    }
    REQUIRE(model.canUndo());
    model.undo();
    CHECK(model.get(ParamId::swing) == Approx(start).margin(1e-3f));
    CHECK_FALSE(model.canUndo());

    model.begin(ParamId::density);
    model.set(ParamId::density, 0.3f);
    model.end(ParamId::density);
    REQUIRE(model.canUndo());
    juce::MemoryBlock blob;
    proc.getStateInformation(blob);
    proc.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK_FALSE(model.canUndo());
}

TEST_CASE("Telemetry copies the slicer plan only when the engine recompiles it", "[plugin]") {
    Engine engine;
    engine.prepare(48000.0, 256);
    Params params;
    params[ParamId::engineMode] = static_cast<float>(EngineMode::slicer);
    params[ParamId::slicerLatch] = 1.0f;
    engine.inputNoteOn(48, 100);
    engine.inputNoteOn(55, 100);
    MidiEventBuffer midi;
    engine.process(params, {172.0, 0.0, true}, midi, nullptr, nullptr, 256);
    const std::uint32_t first = engine.slicerPlanRevision();
    REQUIRE(engine.slicerPlan().noteCount > 0);

    Telemetry telemetry;
    telemetry.publish(engine, 172.0, true, 0.0f, 0.0f);
    ui::Visuals out;
    telemetry.read(out);
    CHECK(out.slicerPlanRevision == first);
    CHECK(out.slicerPlan.noteCount == engine.slicerPlan().noteCount);

    // Same inputs: no recompile, and a read leaves the reader's plan alone.
    engine.process(params, {172.0, 256.0 * 172.0 / 60.0 / 48000.0, true}, midi, nullptr, nullptr, 256);
    CHECK(engine.slicerPlanRevision() == first);
    out.slicerPlan.noteCount = -1; // a marker a copy would overwrite
    telemetry.publish(engine, 172.0, true, 0.0f, 0.0f);
    telemetry.read(out);
    CHECK(out.slicerPlan.noteCount == -1);

    // A new chord recompiles: the next read copies it.
    engine.inputNoteOn(62, 100);
    engine.process(params, {172.0, 512.0 * 172.0 / 60.0 / 48000.0, true}, midi, nullptr, nullptr, 256);
    REQUIRE(engine.slicerPlanRevision() != first);
    telemetry.publish(engine, 172.0, true, 0.0f, 0.0f);
    telemetry.read(out);
    CHECK(out.slicerPlanRevision == engine.slicerPlanRevision());
    CHECK(out.slicerPlan.noteCount == engine.slicerPlan().noteCount);
}

TEST_CASE("The Cutline app plays nothing until the player does", "[plugin][standalone]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto make = [] { return std::make_unique<PluginProcessor>(); };
    const auto opened = hba::host::playUntouched(*hba::host::makeApp(make));
    CHECK(opened.peak == 0.0f);
    CHECK(opened.noteOns == 0);

    const auto hosted = hba::host::playUntouched(*make(), true);
    CHECK(hosted.peak > 0.0f);
    CHECK(hosted.noteOns > 0);
}

TEST_CASE("Cutline exposes stereo multi-output buses, validates layouts, routes sparsely, and clears on bypass",
          "[plugin][multiout]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    REQUIRE(proc.getBusCount(false) == kit::kOutputCount);
    CHECK(proc.getBus(false, 0)->getName() == "Output");
    CHECK(proc.getBus(false, 0)->getDefaultLayout() == juce::AudioChannelSet::stereo());
    for (int lane = 0; lane < kit::kVoiceCount; ++lane) {
        const auto* bus = proc.getBus(false, lane + 1);
        REQUIRE(bus != nullptr);
        CHECK(bus->getName() == juce::String(kit::kOutputNames[static_cast<std::size_t>(lane + 1)].data()));
        CHECK(bus->getDefaultLayout() == juce::AudioChannelSet::stereo());
    }

    auto makeLayout = [&proc](juce::AudioChannelSet mainOut, std::initializer_list<int> activeAux) {
        auto layout = proc.getBusesLayout();
        layout.outputBuses.set(0, mainOut);
        for (int b = 1; b < kit::kOutputCount; ++b)
            layout.outputBuses.set(b, juce::AudioChannelSet::disabled());
        for (const int b : activeAux)
            layout.outputBuses.set(b, juce::AudioChannelSet::stereo());
        return layout;
    };

    CHECK(proc.checkBusesLayoutSupported(makeLayout(juce::AudioChannelSet::stereo(), {1, 2, 3, 4, 5, 6, 7, 8})));
    CHECK(proc.checkBusesLayoutSupported(makeLayout(juce::AudioChannelSet::stereo(), {})));
    CHECK(proc.checkBusesLayoutSupported(makeLayout(juce::AudioChannelSet::stereo(), {5})));
    CHECK(proc.checkBusesLayoutSupported(makeLayout(juce::AudioChannelSet::mono(), {})));
    CHECK(proc.checkBusesLayoutSupported(makeLayout(juce::AudioChannelSet::disabled(), {})));

    auto monoAux = makeLayout(juce::AudioChannelSet::stereo(), {});
    monoAux.outputBuses.set(1, juce::AudioChannelSet::mono());
    CHECK_FALSE(proc.checkBusesLayoutSupported(monoAux));
    CHECK_FALSE(proc.checkBusesLayoutSupported(makeLayout(juce::AudioChannelSet::mono(), {1})));
    CHECK_FALSE(proc.checkBusesLayoutSupported(makeLayout(juce::AudioChannelSet::quadraphonic(), {})));

    // Full multi-out: Kick -> aux 1, Open hat -> aux 6.
    REQUIRE(proc.setBusesLayout(makeLayout(juce::AudioChannelSet::stereo(), {1, 2, 3, 4, 5, 6, 7, 8})));
    proc.prepareToPlay(48000.0, 512);
    {
        PluginModel model(proc);
        model.set(ParamId::audition, 1.0f);
        model.set(ParamId::auditionGain, 0.0f);
        model.set(voiceOutputParam(0), 1.0f);
        model.set(voiceOutputParam(5), 6.0f);
    }
    proc.strikeLane(0, 127);
    proc.strikeLane(5, 127);
    juce::AudioBuffer<float> full(proc.getTotalNumOutputChannels(), 512);
    for (int ch = 0; ch < full.getNumChannels(); ++ch)
        std::fill_n(full.getWritePointer(ch), 512, 1.0f);
    juce::MidiBuffer midi;
    proc.processBlock(full, midi);
    CHECK(proc.getBusBuffer(full, false, 0).getMagnitude(0, 512) == 0.0f);
    CHECK(proc.getBusBuffer(full, false, 1).getMagnitude(0, 512) > 0.01f);
    CHECK(proc.getBusBuffer(full, false, 6).getMagnitude(0, 512) > 0.01f);
    for (int b : {2, 3, 4, 5, 7, 8})
        CHECK(proc.getBusBuffer(full, false, b).getMagnitude(0, 512) == 0.0f);

    // Bypass clears every enabled output bus.
    for (int ch = 0; ch < full.getNumChannels(); ++ch)
        std::fill_n(full.getWritePointer(ch), 512, 0.5f);
    proc.processBlockBypassed(full, midi);
    for (int b = 0; b < kit::kOutputCount; ++b)
        CHECK(proc.getBusBuffer(full, false, b).getMagnitude(0, 512) == 0.0f);

    // Sparse aux: only Main (0) and Closed hat (5) enabled. Kick routed to disabled aux 1 falls back to Main;
    // Closed hat routed to enabled aux 5 plays on aux 5 (buffer channels 2..3).
    REQUIRE(proc.setBusesLayout(makeLayout(juce::AudioChannelSet::stereo(), {5})));
    REQUIRE(proc.getTotalNumOutputChannels() == 4);
    proc.prepareToPlay(48000.0, 512);
    {
        PluginModel model(proc);
        model.set(voiceOutputParam(4), 5.0f);
    }
    proc.strikeLane(0, 127);
    proc.strikeLane(4, 127);
    juce::AudioBuffer<float> sparse(4, 512);
    sparse.clear();
    midi.clear();
    proc.processBlock(sparse, midi);
    CHECK(proc.getBusBuffer(sparse, false, 0).getMagnitude(0, 512) > 0.01f);
    CHECK(proc.getBusBuffer(sparse, false, 5).getMagnitude(0, 512) > 0.01f);

    // State round-trip preserves voiceNOutput; missing keys default to Main (0).
    juce::MemoryBlock saved;
    proc.getStateInformation(saved);
    PluginProcessor recalled;
    recalled.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK(recalled.currentParams().choice(voiceOutputParam(0)) == 1);
    CHECK(recalled.currentParams().choice(voiceOutputParam(4)) == 5);
    CHECK(recalled.currentParams().choice(voiceOutputParam(5)) == 6);
    CHECK(recalled.currentParams().choice(voiceOutputParam(2)) == 0);
}

TEST_CASE("Every parameter Cutline 4.1.1 had keeps its place in an Audio Unit host", "[plugin]") {
    // What 4.1.1, the last release without the lanes' Output, listed: 150 parameters and the eight Route Depths.
    constexpr std::size_t kReleased = 158;
    const juce::ScopedJuceInitialiser_GUI gui;
    const PluginProcessor processor;
    const auto order = hba::host::audioUnitOrder(processor);
    REQUIRE(order.size() >= kReleased + 8);
    for (std::size_t i = 0; i < order.size(); ++i) {
        const bool added = order[i].starts_with("voice") && order[i].ends_with("Output");
        INFO(order[i] << " is parameter " << i);
        if (added)
            CHECK(i >= kReleased);
        else if (i >= kReleased)
            CHECK(i >= kReleased + 8);
    }
}
