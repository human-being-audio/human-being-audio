// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"
#include "Processor.h"
#include "kd/ui/editor.h"
#include <hba/host/audio_unit_order.h>
#include <hba/kit/shell.h>
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <regex>
#include <thread>

TEST_CASE("PROCESSOR_STATE and PIN_RECALL survive host storage without embedding local audio") {
    const juce::ScopedJuceInitialiser_GUI gui;
    kd::Processor source;
    kd::Session saved;
    saved.location = "/Music/user/Library";
    saved.pin = "Drums/One shot.wav";
    SECTION("Original mode") { saved.match = kd::Match::attack; }
    SECTION("Variety") { saved.match = kd::Match::variety; }
    SECTION("Instrument") { saved.match = kd::Match::instrument; }
    saved.zoom = 3.25f;
    saved.x = .37f;
    saved.y = -.22f;
    saved.query = "snare";
    saved.families = 5;
    saved.starredOnly = true;
    saved.sort = kd::Sort::length;
    source.setSession(saved);
    juce::MemoryBlock block;
    source.getStateInformation(block);
    // Every parameter's value and the kit's document, and not one sample: a short one-shot alone is larger.
    REQUIRE(block.getSize() < 96 * 1024);
    kd::Processor recalled;
    recalled.setStateInformation(block.getData(), static_cast<int>(block.getSize()));
    CHECK(recalled.session() == saved);
    const char bad[] = "other format";
    recalled.setStateInformation(bad, sizeof(bad));
    CHECK(recalled.session() == saved);
    CHECK_FALSE(recalled.error().isEmpty());
}

#include "Browser.h"
#include "Favourites.h"
#include <hba/core/user_library.h>
#include <hba/core/test/allocations.h>
#include <hba/host/message_thread.h>
#include <hba/host/offline_export.h>
#include <hba/host/playback_modes.h>
#include <hba/host/render_quality_probe.h>
#include <hba/host/wheel_export_probe.h>
#include <hba/core/wav.h>
#include <hba/core/preset_json.h>
#include <functional>
#include <utility>

namespace {
// Rewrites the kit's document inside a saved session.
void editKit(juce::MemoryBlock& bytes, const std::function<void(hba::core::Json&)>& change) {
    auto xml = juce::AudioProcessor::getXmlFromBinary(bytes.getData(), static_cast<int>(bytes.getSize()));
    REQUIRE(xml);
    auto kit = hba::core::Json::parse(xml->getStringAttribute("KindredKit").toStdString(), nullptr, false);
    REQUIRE(kit.is_object());
    change(kit);
    xml->setAttribute("KindredKit", juce::String::fromUTF8(kit.dump().c_str()));
    juce::AudioProcessor::copyXmlToBinary(*xml, bytes);
}
struct Folder {
    juce::File root = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(juce::Uuid().toString());
    juce::File dir = root.getChildFile("library");
    Folder() {
        REQUIRE(dir.createDirectory().wasOk());
        for (int i = 0; i < 12; ++i) {
            std::vector<float> audio(7200);
            for (std::size_t j = 0; j < audio.size(); ++j)
                audio[j] = .35f * static_cast<float>(std::sin(static_cast<double>(j) * .02 * (1 + i)));
            auto f = dir.getChildFile("Clip " + juce::String(i) + ".wav");
            REQUIRE(hba::core::writeWavFloat(f.getFullPathName().toStdString(), audio, 1, 48000));
        }
    }
    ~Folder() { root.deleteRecursively(); }
};
// Pad 1's value of one field.
float& pad(kd::Params& p, kd::PadField f) { return p[kd::padParam(0, f)]; }
// What the editor's Undo, Redo and A/B restore: every parameter, the matrix, Motion and the kit's document.
void restore(kd::Processor& p, const kd::Processor::HistorySnapshot& s) {
    kd::Params params;
    params.values = s.params;
    p.setParams(params);
    p.curves.setAll(s.curves);
    p.setRoutes(s.routes);
    p.setMacroNames(s.macroNames);
    p.kit.set(s.kit);
}
bool undo(kd::Processor& p) {
    const auto s = p.history.undo(p.snapshot());
    if (s)
        restore(p, *s);
    return s.has_value();
}
bool redo(kd::Processor& p) {
    const auto s = p.history.redo(p.snapshot());
    if (s)
        restore(p, *s);
    return s.has_value();
}
// Scans, ranks, kits, prints and analyses run on worker threads, which a loaded runner can hold for seconds past the
// shared wait's default; the wait ends as soon as they finish.
template <typename Done> bool untilWorkers(Done&& done) {
    return hba::host::runMessageThreadUntil(std::forward<Done>(done), 20.0);
}
void ready(kd::Browser& browser) {
    REQUIRE(untilWorkers([&] { return !browser.scanning() && !browser.ranking() && !browser.kitBusy(); }));
}
} // namespace

TEST_CASE("Every host parameter is the table's: the macros first, musical controls, each typed value read back") {
    const juce::ScopedJuceInitialiser_GUI gui;
    kd::Processor player;
    const auto& parameters = player.getParameters();
    REQUIRE(parameters.size() == kd::kParamCount + hba::core::kDepthSlots);
    int automated = 0;
    for (int i = 0; i < kd::kParamCount; ++i) {
        const auto* parameter = dynamic_cast<const juce::RangedAudioParameter*>(parameters[i]);
        REQUIRE(parameter);
        CAPTURE(parameter->getParameterID());
        CHECK(parameter->getParameterID() == hba::host::toJuce(kd::kParams[static_cast<std::size_t>(i)].key));
        automated += parameter->isAutomatable() ? 1 : 0;
        if (i < kd::kMacroCount)
            CHECK(parameter->isAutomatable());
    }
    CHECK(automated == kd::kParamCount);
    const auto& level = *player.state.getParameter("level");
    for (int tenth = -600; tenth <= 0; ++tenth) {
        const float db = static_cast<float>(tenth) * .1f;
        const auto text = level.getText(level.convertTo0to1(db), 100);
        CAPTURE(text);
        CHECK(std::abs(level.convertFrom0to1(level.getValueForText(text)) - db) < .001f);
    }
}

TEST_CASE("Kindred plays an unrouted wheel like Macro 1 and leaves the recorded knob alone", "[wheel]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    std::vector<float> wave(4800);
    for (std::size_t i = 0; i < wave.size(); ++i)
        wave[i] = 0.35f * static_cast<float>(std::sin(0.04 * static_cast<double>(i)));
    const auto render = [&](float base, int cc) {
        kd::Processor p;
        p.prepareToPlay(48000, 256);
        p.setNonRealtime(true);
        std::array<kd::Audition, kd::kPads> sources{};
        sources[0] = {wave, {}, 48000, 1};
        REQUIRE(p.sampler.publish(p.sampler.request(), sources, kd::defaultLabels()));
        auto* macro = p.state.getParameter("macro1");
        REQUIRE(macro != nullptr);
        macro->setValueNotifyingHost(base);
        juce::AudioBuffer<float> block(2, 256);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, cc), 32);
        p.processBlock(block, midi);
        midi.addEvent(juce::MidiMessage::noteOn(1, kd::kPadNotes[0], 1.0f), 0);
        std::vector<float> samples;
        for (int i = 0; i < 8; ++i) {
            p.processBlock(block, midi);
            samples.insert(samples.end(), block.getReadPointer(0), block.getReadPointer(0) + block.getNumSamples());
        }
        CHECK(macro->getValue() == base);
        return samples;
    };
    const auto wheel = render(0.25f, 127);
    const auto full = render(1.0f, 0);
    const auto rest = render(0.25f, 0);
    float error = 0, change = 0;
    for (std::size_t i = 0; i < wheel.size(); ++i) {
        error = std::max(error, std::abs(wheel[i] - full[i]));
        change = std::max(change, std::abs(wheel[i] - rest[i]));
    }
    CHECK(error < 0.00001f);
    CHECK(change > 0.01f);
}

TEST_CASE("A MIDI note on a pad's key plays it from the event's frame, and the processor clears the incoming notes") {
    const juce::ScopedJuceInitialiser_GUI gui;
    kd::Processor p;
    p.prepareToPlay(48000, 256);
    std::vector<float> wave(4800, .5f);
    std::array<kd::Audition, kd::kPads> sources{};
    sources[1] = {wave, {}, 48000, 1};
    REQUIRE(p.sampler.publish(p.sampler.request(), sources, kd::defaultLabels()));
    p.sampler.controls(kd::Beat{});
    juce::AudioBuffer<float> out(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 37, 1.f), 7);
    midi.addEvent(juce::MidiMessage::noteOn(1, kd::kPadNotes[1], 1.f), 73);
    p.processBlock(out, midi);
    CHECK(midi.isEmpty());
    CHECK(out.getMagnitude(0, 73) == 0.f);
    CHECK(out.getMagnitude(73, 160) > .01f);
    CHECK_FALSE(p.engine.playback().playing);
}

TEST_CASE("A session from another machine waits for the musician to choose the sample folder") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    const auto cache = fixture.root.getChildFile("cache");
    kd::Session session;
    session.location = fixture.dir.getFullPathName();
    session.pin = "Clip 8.wav";
    session.match = kd::Match::body;
    {
        kd::Processor player(cache);
        player.setSession(session);
        auto& browser = player.browser();
        REQUIRE(untilWorkers([&] { return !browser.scanning(); }));
        CHECK_FALSE(browser.library());
        CHECK_FALSE(cache.exists());
        CHECK(browser.notice().containsIgnoreCase("choose"));
        browser.open(fixture.dir);
        REQUIRE(untilWorkers([&] { return browser.library() && !browser.ranking(); }));
        CHECK(browser.session().pin == session.pin);
        CHECK(browser.session().match == session.match);
    }
    kd::Processor recalled(cache);
    recalled.setSession(session);
    auto& browser = recalled.browser();
    REQUIRE(untilWorkers([&] { return !browser.scanning(); }));
    REQUIRE(browser.library());
    CHECK(browser.library()->hits == 12);
    CHECK(browser.session().pin == session.pin);
}

TEST_CASE("Dismissing an invalid recall warning leaves the actual session alone") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    auto& b = p.browser();
    b.open(fixture.dir);
    REQUIRE(untilWorkers([&] { return b.library() && !b.ranking(); }));
    const auto previous = b.session();
    p.setStateInformation(nullptr, 0);
    REQUIRE(b.notice().isNotEmpty());
    b.clearNotice();
    CHECK(b.notice().isEmpty());
    CHECK(b.session() == previous);
}

TEST_CASE("A corrupted index stays intact until the player requests a rebuild") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    const auto cache = fixture.root.getChildFile("cache");
    kd::Processor p(cache);
    auto& b = p.browser();
    b.open(fixture.dir);
    REQUIRE(untilWorkers([&] { return b.library() && !b.ranking(); }));
    auto files = cache.findChildFiles(juce::File::findFiles, false, "*.index");
    REQUIRE(files.size() == 1);
    juce::MemoryBlock bytes;
    REQUIRE(files[0].loadFileAsData(bytes));
    REQUIRE(bytes.getSize() > 500);
    bytes[480] ^= 1;
    REQUIRE(files[0].replaceWithData(bytes.getData(), bytes.getSize()));
    auto old = b.snapshot();
    b.rescan();
    REQUIRE(untilWorkers([&] { return !b.scanning(); }));
    CHECK(b.library() == old.get());
    REQUIRE(b.canRebuild());
    juce::MemoryBlock again;
    REQUIRE(files[0].loadFileAsData(again));
    CHECK(bytes == again);
    b.rebuild();
    REQUIRE(untilWorkers([&] { return !b.scanning(); }));
    REQUIRE(b.library() != old.get());
    CHECK_FALSE(b.canRebuild());
    CHECK(b.library()->sounds.size() == 12);
    CHECK(b.library()->hits == 0);
    b.rescan();
    REQUIRE(untilWorkers([&] { return !b.scanning(); }));
    CHECK(b.library()->hits == 12);
}

TEST_CASE("The editor offers a rebuild of a damaged map, and the rebuild makes it again from its folder", "[maps]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    const auto cache = fixture.root.getChildFile("cache");
    kd::Processor p(cache);
    auto& b = p.browser();
    kd::PluginModel model(p);
    const auto data = b.maps().baseDirectory();
    const auto damage = [&] {
        const auto blocks = data.getChildFile("blocks").findChildFiles(juce::File::findFiles, false);
        REQUIRE_FALSE(blocks.isEmpty());
        for (const auto& block : blocks)
            REQUIRE(block.replaceWithText("damaged"));
    };
    const auto opens = [&] {
        CHECK_FALSE(model.scan().rebuild);
        CHECK(model.scan().notice == "");
        REQUIRE(b.library());
        CHECK(b.library()->sounds.size() == 12);
        REQUIRE(model.maps().size() == 1);
        CHECK(model.maps().front().open);
        CHECK(model.maps().front().name == "library");
        CHECK(b.maps().open(b.session().mapId)->sounds.size() == 12);
    };
    b.createMap({}, {fixture.dir});
    ready(b);
    opens();
    damage();
    SECTION("Map again") {
        model.refreshMap(model.maps().front().id);
        ready(b);
    }
    SECTION("Forgotten, then its folder mapped again") {
        model.removeMap(model.maps().front().id);
        b.createMap({}, {fixture.dir});
        ready(b);
    }
    CHECK(model.scan().notice == "Damaged local map data. Rebuild from the original folders.");
    REQUIRE(model.scan().rebuild);
    model.rebuildMap();
    CHECK(model.scan().scanning);
    CHECK_FALSE(model.scan().rebuild);
    ready(b);
    opens();
    CHECK(b.library()->hits == 0);
}

TEST_CASE("A project that opens on a damaged map plays its kit and offers the rebuild", "[maps]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    const auto cache = fixture.root.getChildFile("cache");
    juce::MemoryBlock saved;
    {
        kd::Processor p(cache);
        p.prepareToPlay(48000, 256);
        auto& b = p.browser();
        b.createMap({}, {fixture.dir});
        ready(b);
        b.assignPin(0);
        ready(b);
        p.getStateInformation(saved);
        const auto revision = b.maps().info(b.session().mapId).revision;
        REQUIRE(b.maps().baseDirectory().getChildFile("revisions").getChildFile(revision).deleteFile());
    }
    kd::Processor p(cache);
    p.prepareToPlay(48000, 256);
    p.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    auto& b = p.browser();
    kd::PluginModel model(p);
    ready(b);
    CHECK_FALSE(b.library());
    CHECK(b.renderedPad(0).source);
    REQUIRE(model.scan().rebuild);
    model.rebuildMap();
    ready(b);
    REQUIRE(b.library());
    CHECK(b.library()->sounds.size() == 12);
    CHECK(model.scan().notice == "");
}

TEST_CASE("A damaged map whose folders are lost with it says to map them again and offers no rebuild", "[maps]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    auto& b = p.browser();
    kd::PluginModel model(p);
    b.createMap("Drums", {fixture.dir});
    ready(b);
    const auto id = b.session().mapId;
    REQUIRE(b.maps().baseDirectory().getChildFile("catalog").getChildFile(id + ".map").replaceWithText("damaged"));
    model.refreshMap(id.toStdString());
    ready(b);
    CHECK_FALSE(model.scan().rebuild);
    CHECK(model.scan().notice.find("Map a Folder") != std::string::npos);
    CHECK(model.maps().size() == 1);
}

TEST_CASE("A map that goes while the maps are listed is left out of the list", "[maps]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    auto& b = p.browser();
    kd::PluginModel model(p);
    b.createMap("Drums", {fixture.dir});
    ready(b);
    const auto catalog = b.maps().baseDirectory().getChildFile("catalog");
    // A link to nothing is found in the folder and can't be read, as a map another instance forgets in between.
    if (!catalog.getChildFile("nowhere").createSymbolicLink(
            catalog.getChildFile(juce::String::repeatedString("0", 32) + ".map"), false))
        SKIP("this system makes no links");
    std::vector<kd::ui::MapEntry> maps;
    REQUIRE_NOTHROW(maps = model.maps());
    REQUIRE(maps.size() == 1);
    CHECK(maps.front().name == "Drums");
}

TEST_CASE("A map that can't be forgotten stays in the list and says why", "[maps]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    auto& b = p.browser();
    kd::PluginModel model(p);
    b.createMap("Drums", {fixture.dir});
    ready(b);
    const auto id = b.session().mapId;
    const auto catalog = b.maps().baseDirectory().getChildFile("catalog");
    // Windows keeps a read-only file, and the others a file in a read-only folder.
    const auto keep = [&](bool on) {
        for (const auto& path : {catalog.getChildFile(id + ".map"), catalog})
            REQUIRE(path.setReadOnly(on));
    };
    keep(true);
    CHECK_NOTHROW(model.removeMap(id.toStdString()));
    keep(false);
    CHECK(model.scan().notice.find("Could not forget this map") != std::string::npos);
    CHECK(model.scan().notice.find(catalog.getFullPathName().toStdString()) != std::string::npos);
    CHECK(model.maps().size() == 1);
    model.dismissNotice();
    model.removeMap(id.toStdString());
    CHECK(model.scan().notice == "");
    CHECK(model.maps().empty());
}

TEST_CASE("The host tail covers the last audible frame of a maximum-length audition", "[tail]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    constexpr int rate = 48000;
    constexpr int frames = static_cast<int>(kd::kPreviewSeconds * rate);
    constexpr int block = 333;
    constexpr float floor = 0.00003162278f; // -90 dBFS
    std::vector<float> clip(static_cast<std::size_t>(frames), .4f);
    const std::array<kd::Audition, 1> items{{{clip, {}, rate, 1.f}}};
    kd::Processor p;
    p.prepareToPlay(rate, block);
    REQUIRE(p.engine.publishBank(p.engine.requestBank(), items));
    REQUIRE(p.engine.triggerSlot(p.engine.bankGeneration(), 0));
    juce::AudioBuffer<float> audio(2, block);
    juce::MidiBuffer midi;
    int last = -1;
    for (int base = 0; base < frames + rate; base += block) {
        p.processBlock(audio, midi);
        for (int i = 0; i < block; ++i)
            if (std::max(std::abs(audio.getSample(0, i)), std::abs(audio.getSample(1, i))) > floor)
                last = base + i;
    }
    CHECK(last >= frames - rate / 100);
    CHECK(last + 1 <= p.getTailLengthSeconds() * rate);
    CHECK_FALSE(p.engine.playback().playing);
}

TEST_CASE("Kindred reserves the full downward bend of a Classic one shot in its MPE tail", "[mpe][tail]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    kd::Processor p;
    p.setRoutes({});
    p.mpe.set(true);
    CHECK(p.getTailLengthSeconds() >= 16 * kd::kPreviewSeconds);
    p.mpe.set(false);
    CHECK(p.getTailLengthSeconds() < kd::kPreviewSeconds + 1);
}

TEST_CASE("A route that nearly stops a pad makes the reported tail the longest a print may be", "[tail]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    kd::Processor p;
    p.setRoutes({});
    CHECK(p.getTailLengthSeconds() < kd::kPreviewSeconds + 1);
    auto routes = p.routes();
    routes[0].source = kd::ModSource::macro1;
    routes[0].dest = *kd::modDestFor(kd::padParam(3, kd::PadField::speed));
    routes[0].amount = -.99f;
    p.setRoutes(routes);
    CHECK(p.getTailLengthSeconds() > 600);
}

TEST_CASE("Reaching the browser during host recall keeps the incoming library, pin and query") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor source, player(fixture.root.getChildFile("cache"));
    kd::Session next;
    next.location = fixture.dir.getFullPathName();
    next.pin = "Clip 4.wav";
    next.query = "Clip 4";
    source.setSession(next);
    juce::MemoryBlock encoded;
    source.getStateInformation(encoded);
    auto& browser = player.browser();
    player.setStateInformation(encoded.getData(), static_cast<int>(encoded.getSize()));
    (void)player.browser();
    CHECK(player.session().location == next.location);
    CHECK(player.session().pin == next.pin);
    CHECK(player.session().query == next.query);
    REQUIRE(browser.scanning());
    REQUIRE(untilWorkers([&] { return !browser.scanning(); }));
    CHECK(browser.session().pin == next.pin);
    CHECK(browser.session().query == next.query);
}

TEST_CASE("A pinned sound plays on its GM pad at the exact MIDI offset and returns with the saved kit") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    const auto cache = fixture.root.getChildFile("cache");
    kd::Processor p(cache);
    p.prepareToPlay(48000, 256);
    auto& b = p.browser();
    b.open(fixture.dir);
    REQUIRE(untilWorkers([&] { return !b.scanning() && !b.ranking(); }));
    b.assignPin(0);
    b.lockPad(0, true);
    const auto initial = b.padSound(0);
    b.roll();
    CHECK(b.padSound(0) == initial);
    auto params = p.currentParams();
    pad(params, kd::PadField::hold) = 81;
    pad(params, kd::PadField::mode) = static_cast<float>(kd::PadMode::loop);
    pad(params, kd::PadField::release) = 2;
    pad(params, kd::PadField::pan) = -1;
    pad(params, kd::PadField::tune) = -7;
    p.setParams(params);
    ready(b);
    const auto check = [](kd::Processor& host) {
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> block(2, 256);
        midi.addEvent(juce::MidiMessage::noteOn(1, 36, .75f), 100);
        host.processBlock(block, midi);
        CHECK(block.getMagnitude(0, 0, 100) == 0);
        CHECK(block.getMagnitude(0, 100, 156) > .01f);
        CHECK(block.getMagnitude(1, 0, 256) == 0);
        midi.addEvent(juce::MidiMessage::noteOff(1, 36), 64);
        host.processBlock(block, midi);
        CHECK(block.getMagnitude(0, 0, 64) > .01f);
        CHECK(block.getMagnitude(0, 161, 95) == 0);
    };
    check(p);
    juce::MemoryBlock raw;
    p.getStateInformation(raw);
    kd::Processor clone(cache);
    clone.prepareToPlay(48000, 256);
    clone.setStateInformation(raw.getData(), static_cast<int>(raw.getSize()));
    auto& copy = clone.browser();
    ready(copy);
    CHECK(clone.kit.get() == p.kit.get());
    CHECK(clone.currentParams() == p.currentParams());
    check(clone);
    REQUIRE(untilWorkers([&] { return !copy.ranking() && clone.engine.bankGeneration() != 0; }));
    check(clone);
}

TEST_CASE("Each edit of the kit is one undo step of the session, a held edit is one, and an edit branches") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    p.prepareToPlay(48000, 128);
    auto& b = p.browser();
    kd::PluginModel model(p);
    b.open(fixture.dir);
    REQUIRE(untilWorkers([&] { return !b.scanning() && !b.ranking(); }));
    b.assignPin(0);
    const auto base = p.kit.get();
    b.lockPad(0, true);
    const auto locked = p.kit.get();
    CHECK_FALSE(b.canAssignPin(2));
    b.assignPin(2);
    CHECK(p.kit.get() == locked);
    REQUIRE(undo(p));
    REQUIRE(b.canAssignPin(2));
    b.assignPin(2);
    CHECK(b.padSound(2) == b.selected());
    CHECK(b.padSound(0) != b.selected());
    REQUIRE(undo(p));
    CHECK(p.kit.get() == base);
    b.lockPad(0, true);
    auto beat = locked.beat;
    model.beginPatternEdit();
    beat.patterns[0].steps[3][1] = 90;
    b.setBeat(beat);
    beat.patterns[0].steps[3][2] = 70;
    b.setBeat(beat);
    model.endPatternEdit();
    const auto stepped = p.kit.get();
    REQUIRE(undo(p));
    CHECK(p.kit.get() == locked);
    REQUIRE(undo(p));
    CHECK(p.kit.get() == base);
    REQUIRE(redo(p));
    CHECK(p.kit.get() == locked);
    REQUIRE(p.history.canRedo());
    // A held edit that comes back to where it started leaves no step and keeps what Redo would bring back.
    model.beginPatternEdit();
    auto moving = locked.beat;
    moving.patterns[1].steps[0][0] = 12;
    b.setBeat(moving);
    b.setBeat(locked.beat);
    model.endPatternEdit();
    REQUIRE(p.history.canRedo());
    CHECK(p.kit.get() == locked);
    REQUIRE(redo(p));
    CHECK(p.kit.get() == stepped);
    REQUIRE(undo(p));
    b.lockPad(2, true);
    CHECK_FALSE(p.history.canRedo());
    const auto branched = p.kit.get();
    CHECK_FALSE(redo(p));
    CHECK(p.kit.get() == branched);
    // A rescan keeps the session's history: the kit is the processor's, not the browser's.
    b.rescan();
    REQUIRE(untilWorkers([&] { return !b.scanning(); }));
    REQUIRE(undo(p));
    CHECK(p.kit.get() == locked);
}

TEST_CASE("Undo pressed while the pattern is painted leaves the rest of the stroke its undo step") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    p.prepareToPlay(48000, 128);
    auto& b = p.browser();
    kd::PluginModel model(p);
    const auto base = p.kit.get();
    auto beat = base.beat;
    model.beginPatternEdit();
    beat.patterns[0].steps[3][1] = 90;
    b.setBeat(beat);
    model.undo();
    CHECK(p.kit.get() == base);
    beat = base.beat;
    beat.patterns[0].steps[3][2] = 70;
    b.setBeat(beat);
    beat.patterns[0].steps[3][3] = 70;
    b.setBeat(beat);
    model.endPatternEdit();
    REQUIRE(model.canUndo());
    model.undo();
    CHECK(p.kit.get() == base);
    CHECK_FALSE(model.canUndo());
}

TEST_CASE("Swap, clear, copy and paste are each one undo step, and a locked pad refuses them") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    p.prepareToPlay(48000, 128);
    auto& b = p.browser();
    b.open(fixture.dir);
    ready(b);
    b.assign(0, 3);
    b.assign(1, 5);
    auto params = p.currentParams();
    pad(params, kd::PadField::tune) = 5;
    pad(params, kd::PadField::output) = 3;
    p.setParams(params);
    params = p.currentParams();
    auto beat = p.kit.get().beat;
    beat.patterns[0].steps[0].fill(0);
    beat.patterns[0].steps[0][4] = 100;
    b.setBeat(beat);
    const auto before = p.kit.get();
    b.swapPads(0, 1);
    CHECK(b.padSound(0) == 5);
    CHECK(b.padSound(1) == 3);
    CHECK(p.currentParams()[kd::padParam(1, kd::PadField::tune)] == params[kd::padParam(0, kd::PadField::tune)]);
    CHECK(p.currentParams().choice(kd::padParam(1, kd::PadField::output)) == 3);
    CHECK(p.currentParams().choice(kd::padParam(0, kd::PadField::output)) == 0);
    CHECK(p.kit.get().beat.patterns[0].steps[1][4] == 100);
    CHECK(p.kit.get().pads[0].sha256 == before.pads[1].sha256);
    REQUIRE(undo(p));
    CHECK(p.kit.get() == before);
    CHECK(b.padSound(0) == 3);
    CHECK(p.currentParams()[kd::padParam(0, kd::PadField::tune)] == params[kd::padParam(0, kd::PadField::tune)]);
    CHECK(p.currentParams().choice(kd::padParam(0, kd::PadField::output)) == 3);
    b.clearPad(1);
    CHECK_FALSE(b.padSource(1));
    CHECK(p.kit.get().pads[1].sha256.empty());
    REQUIRE(undo(p));
    CHECK(b.padSound(1) == 5);
    b.copyPad(1);
    REQUIRE(b.canPaste());
    b.lockPad(4, true);
    b.pastePad(4);
    CHECK_FALSE(b.padSource(4));
    b.lockPad(4, false);
    b.pastePad(4);
    CHECK(b.padSound(4) == 5);
    CHECK(b.padSound(1) == 5);
    REQUIRE(undo(p));
    CHECK_FALSE(b.padSource(4));
    const auto kept = p.kit.get();
    b.pastePad(1);
    CHECK(p.kit.get() == kept);
    ready(b);
}

TEST_CASE("A sound the kit names that no map or reference holds leaves its pad silent, named, and in the kit") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    // A kit of the player's own, which no map fills by itself.
    kd::Kit original;
    original.pads[1].locked = true;
    original.pads[1].sha256 = std::string(64, 'a');
    original.pads[1].sound = "Lost Snare";
    p.kit.set(original);
    auto& b = p.browser();
    b.open(fixture.dir);
    ready(b);
    REQUIRE(b.library());
    CHECK(b.notice().contains("Lost Snare"));
    kd::PluginModel model(p);
    CHECK(model.padSound(1).missing);
    CHECK(model.padSound(1).name == "Lost Snare");
    CHECK_FALSE(b.padSource(1));
    b.assignPin(0);
    CHECK(p.kit.get().pads[1] == original.pads[1]);
    b.lockPad(0, true);
    REQUIRE(undo(p));
    CHECK_FALSE(p.kit.get().pads[0].locked);
    CHECK(b.padSound(0) != kd::none);
    REQUIRE(undo(p));
    CHECK(p.kit.get() == original);
}

TEST_CASE("A recipe's pads draw the same sounds from the same map, and a locked pad keeps its own") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    const auto cache = fixture.root.getChildFile("cache");
    kd::Kit recipe;
    for (auto& pad : recipe.pads)
        pad.fill = true;
    const auto drawn = [&](std::uint64_t seed, int locked) {
        kd::Processor p(cache);
        auto& b = p.browser();
        b.open(fixture.dir);
        ready(b);
        if (locked >= 0) {
            b.assign(static_cast<kd::Id>(locked), 11);
            b.lockPad(static_cast<kd::Id>(locked), true);
        }
        auto kit = recipe;
        kit.seed = seed;
        if (locked >= 0)
            kit.pads[static_cast<std::size_t>(locked)] = p.kit.get().pads[static_cast<std::size_t>(locked)];
        p.kit.set(kit);
        ready(b);
        return p.kit.get();
    };
    const auto first = drawn(7, -1);
    CHECK(std::ranges::any_of(first.pads, [](const auto& pad) { return !pad.sha256.empty() && !pad.fill; }));
    CHECK(drawn(7, -1) == first);
    const auto keep = drawn(7, 2);
    CHECK(keep.pads[2].locked);
    CHECK_FALSE(keep.pads[2].sha256.empty());

    // A pad locked while empty stays empty, one the same draw fills when it is not locked.
    const auto filled = static_cast<std::size_t>(
        std::ranges::find_if(first.pads, [](const auto& pad) { return !pad.sha256.empty(); }) - first.pads.begin());
    REQUIRE(filled < kd::kPads);
    auto empty = recipe;
    empty.pads[filled].locked = true;
    kd::Processor p(cache);
    auto& b = p.browser();
    b.open(fixture.dir);
    ready(b);
    empty.seed = 7;
    p.kit.set(empty);
    ready(b);
    CHECK(p.kit.get().pads[filled].locked);
    CHECK(p.kit.get().pads[filled].sha256.empty());
    CHECK_FALSE(b.padSource(static_cast<kd::Id>(filled)));
}

TEST_CASE("Every kit value survives the host, an unknown one is skipped and a damaged one is refused") {
    const juce::ScopedJuceInitialiser_GUI gui;
    kd::Processor source;
    auto params = source.currentParams();
    pad(params, kd::PadField::start) = .125f;
    pad(params, kd::PadField::end) = .875f;
    pad(params, kd::PadField::loop) = .25f;
    pad(params, kd::PadField::speed) = .7f;
    pad(params, kd::PadField::tune) = -3.3f;
    pad(params, kd::PadField::reverse) = 1;
    params[kd::ParamId::swing] = .3f;
    source.setParams(params);
    auto kit = source.kit.get();
    kit.beat.chain = kd::Chain::aaab;
    kit.beat.patterns[1].steps[2][5] = 99;
    kit.labels[7] = 4;
    source.kit.set(kit);
    juce::MemoryBlock bytes;
    source.getStateInformation(bytes);
    kd::Processor dest;
    dest.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
    CHECK(dest.kit.get() == kit);
    CHECK(dest.currentParams() == source.currentParams());
    auto unknown = bytes;
    editKit(unknown, [](auto& k) { k["future"] = 2; });
    kd::Processor later;
    later.setStateInformation(unknown.getData(), static_cast<int>(unknown.getSize()));
    CHECK(later.error().isEmpty());
    CHECK(later.kit.get() == kit);
    editKit(bytes, [](auto& k) { k["chain"] = "C"; });
    dest.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
    CHECK(dest.error().isNotEmpty());
    CHECK(dest.kit.get() == kit);
}

TEST_CASE("A pad set to Additive asks, the worker makes its model, and the pad and its picture then play it") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder f;
    kd::Processor p(f.root.getChildFile("cache"));
    p.prepareToPlay(48000, 64);
    auto& b = p.browser();
    b.open(f.dir);
    REQUIRE(untilWorkers([&] { return !b.scanning() && !b.ranking(); }));
    b.assignPin(0);
    ready(b);
    const auto clip = b.renderedPad(0);
    REQUIRE(clip.source);
    CHECK(kd::partialProgress(clip) == 0);
    kd::PluginModel model(p);
    auto params = p.currentParams();
    pad(params, kd::PadField::engine) = static_cast<float>(kd::PadEngine::additive);
    p.setParams(params);
    model.refreshVisuals();
    const auto asked = model.analysisRevision();
    CHECK(model.padPartials(0).analysing);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> block(2, 64);
    REQUIRE(untilWorkers([&] {
        p.processBlock(block, midi);
        return kd::partialProgress(clip) == 1;
    }));
    model.refreshVisuals();
    CHECK(model.analysisRevision() != asked);
    const auto made = model.padPartials(0);
    CHECK_FALSE(made.analysing);
    CHECK_FALSE(made.partials.empty());
    midi.addEvent(juce::MidiMessage::noteOn(1, kd::kPadNotes[0], 1.f), 0);
    p.processBlock(block, midi);
    CHECK(block.getMagnitude(0, 64) > .001f);
}

TEST_CASE("A pad set to Spectral asks, the worker measures its sound, and its picture then draws it") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder f;
    kd::Processor p(f.root.getChildFile("cache"));
    p.prepareToPlay(48000, 64);
    auto& b = p.browser();
    b.open(f.dir);
    REQUIRE(untilWorkers([&] { return !b.scanning() && !b.ranking(); }));
    b.assignPin(0);
    ready(b);
    const auto clip = b.renderedPad(0);
    REQUIRE(clip.source);
    kd::PluginModel model(p);
    model.refreshVisuals();
    CHECK(model.padSpectrum(0) == nullptr);
    auto params = p.currentParams();
    pad(params, kd::PadField::engine) = static_cast<float>(kd::PadEngine::spectral);
    p.setParams(params);
    model.refreshVisuals();
    const auto asked = model.analysisRevision();
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> block(2, 64);
    REQUIRE(untilWorkers([&] {
        p.processBlock(block, midi);
        return kd::padSpectrum(clip) != nullptr;
    }));
    model.refreshVisuals();
    CHECK(model.analysisRevision() != asked);
    const auto db = model.padSpectrum(0);
    REQUIRE(db != nullptr);
    // dB re its loudest cell: the loudest at 0, nothing under the floor.
    CHECK(*std::ranges::max_element(*db) == 0.f);
    CHECK(*std::ranges::min_element(*db) >= hba::dsp::hit::kFloorDb);
    // Additive's model is not asked for a pad on Spectral.
    CHECK(kd::partialProgress(clip) == 0);
}

TEST_CASE("Live, an Additive hit before its model is made plays Classic; offline, the first hit plays Additive") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder f;
    // How long pad 1's first hit sounds, struck in the block its engine is set to Additive, an octave up: Classic
    // reads the file twice as fast, Additive keeps its length.
    const auto hitFrames = [&](bool offline) {
        kd::Processor p(f.root.getChildFile(offline ? "offline" : "live"));
        p.setNonRealtime(offline);
        p.prepareToPlay(48000, 512);
        auto& b = p.browser();
        b.open(f.dir);
        REQUIRE(untilWorkers([&] { return !b.scanning() && !b.ranking(); }));
        b.assignPin(0);
        ready(b);
        REQUIRE(b.renderedPad(0).source);
        CHECK(kd::partialProgress(b.renderedPad(0)) == 0);
        auto params = p.currentParams();
        pad(params, kd::PadField::engine) = static_cast<float>(kd::PadEngine::additive);
        pad(params, kd::PadField::mode) = static_cast<float>(kd::PadMode::oneShot);
        pad(params, kd::PadField::tune) = 12;
        p.setParams(params);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, kd::kPadNotes[0], 1.f), 0);
        juce::AudioBuffer<float> block(2, 512);
        std::size_t last = 0;
        for (std::size_t at = 0; at < 48000; at += 512) {
            p.processBlock(block, midi);
            midi.clear();
            for (int n = 0; n < 512; ++n)
                if (std::abs(block.getSample(0, n)) > 1e-4f)
                    last = at + static_cast<std::size_t>(n);
        }
        return last;
    };
    const auto live = hitFrames(false), offline = hitFrames(true);
    CAPTURE(live, offline);
    // The fixture's clips are 7200 frames long.
    CHECK(live < 5400);
    CHECK(offline > 6600);
}

TEST_CASE("An offline render lays every Granular grain at 192 kHz, where a live block thins a costly pad's quietest "
          "taps") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder f;
    // The least share any tap of pad 1 lays while its hit plays Granular at Density 10 with eight taps, the shortest
    // grains read three octaves up.
    const auto least = [&](bool offline) {
        kd::Processor p(f.root.getChildFile(offline ? "offline" : "live"));
        p.setNonRealtime(offline);
        p.prepareToPlay(192000, 512);
        auto& b = p.browser();
        b.open(f.dir);
        REQUIRE(untilWorkers([&] { return !b.scanning() && !b.ranking(); }));
        b.assignPin(0);
        ready(b);
        REQUIRE(b.renderedPad(0).source);
        auto params = p.currentParams();
        using hba::core::SampleField;
        pad(params, kd::PadField::engine) = static_cast<float>(kd::PadEngine::granular);
        pad(params, kd::PadField::mode) = static_cast<float>(kd::PadMode::oneShot);
        pad(params, kd::PadField::tune) = kd::kTuneSemitones;
        pad(params, kd::PadField::speed) = .67f;
        pad(params, kd::padField(SampleField::density)) = hba::core::sampleRange(SampleField::density).max;
        pad(params, kd::padField(SampleField::taps)) = hba::core::sampleRange(SampleField::taps).max;
        pad(params, kd::padField(SampleField::size)) = hba::core::sampleRange(SampleField::size).min;
        params[kd::ParamId::tune] = 36 - kd::kTuneSemitones;
        p.setParams(params);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, kd::kPadNotes[0], 1.f), 0);
        juce::AudioBuffer<float> block(2, 512);
        float out = 1;
        int reported = 0;
        for (int at = 0; at < 96; ++at) {
            p.processBlock(block, midi);
            midi.clear();
            const auto& report = p.sampler.report();
            if (at == 0 || report.grainCount[0] == 0)
                continue;
            ++reported;
            for (const float share : report.tapShare[0])
                out = std::min(out, share);
        }
        CHECK(reported > 4);
        return out;
    };
    CHECK(least(false) < 1);
    CHECK(least(true) == 1);
}

TEST_CASE("A kit keeps playing across maps, trades only the chosen pad, undoes and recalls both sources",
          "[kit-maps]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder f;
    const auto cache = f.root.getChildFile("cache");
    const auto other = f.root.getChildFile("Alternate");
    REQUIRE(other.createDirectory().wasOk());
    std::vector<float> wave(4800);
    for (std::size_t i = 0; i < wave.size(); ++i)
        wave[i] = .5f * static_cast<float>(std::sin(static_cast<double>(i) * .11));
    REQUIRE(hba::core::writeWavFloat(other.getChildFile("Clip 0.wav").getFullPathName().toStdString(), wave, 1, 48000));
    kd::Processor p(cache);
    p.prepareToPlay(48000, 64);
    auto& b = p.browser();
    auto loaded = [](kd::Browser& browser) {
        ready(browser);
        REQUIRE(browser.library());
    };
    b.createMap("Original", {f.dir});
    loaded(b);
    const auto first = b.session().mapId;
    REQUIRE(first.isNotEmpty());
    b.assignPin(0);
    b.lockPad(0, true);
    auto params = p.currentParams();
    pad(params, kd::PadField::pan) = -.5f;
    p.setParams(params);
    loaded(b);
    auto kick = b.renderedPad(0).source;
    REQUIRE(kick);
    p.sampler.beat(true);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> block(2, 64);
    p.processBlock(block, midi);
    REQUIRE(block.getMagnitude(0, 64) > .001f);
    b.createMap("Alternate", {other});
    // This edit occurs during the pending scan and must reach the eventual kit.
    b.lockPad(2, true);
    const auto before = p.kit.get();
    loaded(b);
    REQUIRE(b.library()->sounds.size() == 1);
    CHECK(first != b.session().mapId);
    CHECK(p.kit.get() == before);
    CHECK(p.history.canUndo());
    CHECK(p.sampler.running());
    REQUIRE(b.renderedPad(0).source == kick);
    p.processBlock(block, midi);
    CHECK(block.getMagnitude(0, 64) > .001f);
    p.sampler.beat(false);
    REQUIRE(b.padSource(0));
    CHECK(b.padSource(0)->path.getParentDirectory() == f.dir);
    CHECK(b.padSound(0) == kd::none);
    CHECK_FALSE(b.canAssignPin(0));
    REQUIRE(b.canAssignPin(1));
    b.assignPin(1);
    loaded(b);
    const auto mixed = p.kit.get();
    CHECK(mixed.pads[0].sha256 == before.pads[0].sha256);
    CHECK(mixed.pads[1].sha256 != before.pads[1].sha256);
    CHECK(b.renderedPad(0).source == kick);
    REQUIRE(b.renderedPad(1).source);
    REQUIRE(undo(p));
    loaded(b);
    CHECK(p.kit.get() == before);
    REQUIRE(redo(p));
    loaded(b);
    CHECK(p.kit.get() == mixed);
    juce::MemoryBlock bytes;
    p.getStateInformation(bytes);
    kd::Processor clone(cache);
    clone.prepareToPlay(48000, 64);
    clone.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
    auto& copy = clone.browser();
    loaded(copy);
    CHECK(clone.kit.get() == mixed);
    REQUIRE(copy.renderedPad(0).source);
    REQUIRE(copy.renderedPad(1).source);
    CHECK(copy.renderedPad(0).frames == b.renderedPad(0).frames);
    CHECK(copy.renderedPad(1).frames == b.renderedPad(1).frames);
    midi.addEvent(juce::MidiMessage::noteOn(1, 36, .9f), 0);
    clone.processBlock(block, midi);
    CHECK(block.getMagnitude(0, 64) > .001f);

    b.openMap(first);
    loaded(b);
    CHECK(b.padSound(0) != kd::none);
    CHECK(b.padSound(1) == kd::none);
    REQUIRE(undo(p));
    loaded(b);
    CHECK(p.kit.get() == before);
    REQUIRE(redo(p));
    loaded(b);
    CHECK(p.kit.get() == mixed);
    // Re-pitch a decoded, now foreign hit while its original folder is offline.
    REQUIRE(f.dir.moveFileTo(f.root.getChildFile("disconnected")));
    params = clone.currentParams();
    pad(params, kd::PadField::tune) = -3;
    clone.setParams(params);
    ready(copy);
    REQUIRE(copy.renderedPad(0).source);
    kd::Processor offline(cache);
    offline.prepareToPlay(48000, 64);
    offline.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
    auto& partial = offline.browser();
    loaded(partial);
    CHECK(partial.notice().isNotEmpty());
    CHECK_FALSE(partial.renderedPad(0).source);
    CHECK(partial.renderedPad(1).source);
    CHECK(offline.kit.get() == mixed);
    REQUIRE(f.root.getChildFile("disconnected").moveFileTo(f.dir));
    partial.rescan();
    loaded(partial);
    CHECK(partial.renderedPad(0).source);
    CHECK(partial.renderedPad(1).source);
    SECTION("Removing a map does not remove a saved session's independent kit") {
        b.maps().remove(copy.session().mapId);
        kd::Processor missing(cache);
        missing.prepareToPlay(48000, 64);
        missing.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
        auto& kit = missing.browser();
        ready(kit);
        CHECK(kit.notice().isNotEmpty());
        CHECK_FALSE(kit.library());
        CHECK(kit.renderedPad(0).source);
        CHECK(kit.renderedPad(1).source);
        CHECK(missing.kit.get() == mixed);
        kit.openMap(first);
        loaded(kit);
        CHECK(missing.kit.get() == mixed);
        return;
    }
    SECTION("Damaged receipt") {
        const auto receipt = b.maps().baseDirectory().getChildFile("pads").getChildFile(mixed.pads[0].reference);
        REQUIRE(receipt.replaceWithText("damaged"));
        kd::Processor damaged(cache);
        damaged.prepareToPlay(48000, 64);
        damaged.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
        auto& safe = damaged.browser();
        loaded(safe);
        CHECK(safe.notice().isNotEmpty());
        CHECK_FALSE(safe.padSource(0));
        CHECK_FALSE(safe.renderedPad(0).source);
        CHECK(safe.renderedPad(1).source);
        editKit(bytes, [&](auto& kit) { kit["pads"][0]["reference"] = f.dir.getFullPathName().toStdString(); });
        damaged.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
        CHECK(damaged.error().isNotEmpty());
        CHECK(damaged.kit.get() == mixed);
        safe.openMap(first);
        loaded(safe);
        REQUIRE(safe.padSource(0));
        CHECK(safe.renderedPad(0).source);
        CHECK(safe.renderedPad(1).source);
        CHECK(damaged.kit.get() == mixed);
    }
}

TEST_CASE("New kit fills empty unlocked pads from the new map only on request", "[kit-maps]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder f;
    const auto other = f.root.getChildFile("Drums");
    REQUIRE(other.createDirectory().wasOk());
    std::vector<float> kick(24000);
    for (std::size_t i = 0; i < kick.size(); ++i) {
        const auto t = static_cast<double>(i) / 48000.;
        kick[i] = static_cast<float>(.75 * std::sin(300 * t + 20 * (1 - std::exp(-80 * t))) * std::exp(-10 * t));
    }
    REQUIRE(hba::core::writeWavFloat(other.getChildFile("Hit.wav").getFullPathName().toStdString(), kick, 1, 48000));
    kd::Processor p(f.root.getChildFile("cache"));
    // A kit of the player's own, not a recipe that draws from whichever map opens.
    p.kit.set(kd::Kit{});
    auto& b = p.browser();
    const auto settled = [&] { return !b.scanning() && !b.ranking() && !b.kitBusy(); };
    b.createMap("Pitched", {f.dir});
    REQUIRE(untilWorkers(settled));
    b.lockPad(0, true);
    for (kd::Id flex = kd::kFlex; flex < kd::kPads; ++flex)
        b.lockPad(flex, true);
    REQUIRE_FALSE(b.padSource(0));
    b.createMap("Drums", {other});
    REQUIRE(untilWorkers(settled));
    REQUIRE(b.sound(0));
    REQUIRE(b.sound(0)->label() == 0);
    CHECK_FALSE(b.padSource(0));
    CHECK_FALSE(b.canRoll());
    // A Flex pad with no sound of its own family falls back on the kick.
    b.lockPad(kd::kFlex, false);
    CHECK(b.canRoll(kd::kFlex));
    b.lockPad(kd::kFlex, true);
    b.lockPad(0, false);
    CHECK_FALSE(b.canRoll(1));
    REQUIRE(b.canRoll());
    const auto before = p.kit.get();
    b.roll();
    CHECK(b.padSound(0) == 0);
    REQUIRE(undo(p));
    CHECK(p.kit.get() == before);
    REQUIRE(redo(p));
    CHECK(b.padSound(0) == 0);
}

TEST_CASE("Match hits is a parameter: it renders nothing again, plays at once and the session keeps it") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    p.prepareToPlay(48000, 64);
    auto& b = p.browser();
    b.open(fixture.dir);
    REQUIRE(untilWorkers([&] { return !b.scanning() && !b.ranking(); }));
    b.assignPin(0);
    ready(b);
    const auto source = b.renderedPad(0).source;
    REQUIRE(source);
    auto params = p.currentParams();
    REQUIRE(params.on(kd::ParamId::matchHits));
    params[kd::ParamId::matchHits] = 0;
    p.setParams(params);
    CHECK_FALSE(b.kitBusy());
    CHECK(b.renderedPad(0).source == source);
    CHECK_FALSE(p.currentParams().on(kd::ParamId::matchHits));
    juce::MemoryBlock block;
    p.getStateInformation(block);
    kd::Processor copy;
    copy.setStateInformation(block.getData(), static_cast<int>(block.getSize()));
    CHECK_FALSE(copy.currentParams().on(kd::ParamId::matchHits));
    CHECK(copy.currentParams() == p.currentParams());
}

TEST_CASE("Host restarts and resets keep the kit's bank and offline bounces exclude audition commands") {
    const juce::ScopedJuceInitialiser_GUI gui;
    kd::Processor p;
    p.prepareToPlay(48000, 128);
    std::vector<float> wave(4800, .25f);
    std::array<kd::Audition, kd::kPads> sources{};
    sources[0] = {wave, {}, 48000, 1};
    REQUIRE(p.engine.publishBank(p.engine.requestBank(), std::span(sources).first(1)));
    REQUIRE(p.sampler.publish(p.sampler.request(), sources, kd::defaultLabels()));
    p.sampler.controls(kd::Beat{});
    juce::AudioBuffer<float> audio(2, 128);
    juce::MidiBuffer midi;
    auto render = [&] {
        p.processBlock(audio, midi);
        return audio.getMagnitude(0, 128);
    };
    p.setNonRealtime(false);
    p.sampler.beat(true);
    p.sampler.preview(0, true);
    REQUIRE(p.engine.triggerSlot(p.engine.bankGeneration(), 0));
    REQUIRE(render() > .01f);
    p.setNonRealtime(true);
    p.sampler.preview(0, true);
    REQUIRE(p.engine.triggerSlot(p.engine.bankGeneration(), 0));
    CHECK(render() == 0);
    // A bounce leaves the pattern armed, as the session keeps it, and silent.
    CHECK(p.sampler.running());
    REQUIRE(p.engine.publish(p.engine.request(), wave, {}, 48000, 1));
    CHECK(render() == 0);
    // With no host clock the armed beat would play on its own. Isolate the browser here.
    p.sampler.beat(false);
    // Return without a prepare. Suppressed browser commands must not replay, but a fresh click must work.
    using hba::host::test::Playback;
    hba::host::test::playBlocks(p, Playback::accelerated, 256, 128, 48000., [&](int at, int) {
        if (at == 0) {
            CHECK(render() == 0.f);
        } else {
            REQUIRE(p.engine.triggerSlot(p.engine.bankGeneration(), 0));
            CHECK(render() > .01f);
        }
    });
    p.setNonRealtime(true);
    p.releaseResources();
    p.prepareToPlay(48000, 128);
    midi.addEvent(juce::MidiMessage::noteOn(1, 36, 1.f), 37);
    REQUIRE(render() > .01f);
    CHECK(audio.getMagnitude(0, 37) == 0);
    CHECK(render() > .01f);
    // A host's reset stops what sounds, and the next hit plays from the same kit.
    p.reset();
    midi.clear();
    CHECK(render() == 0);
    midi.addEvent(juce::MidiMessage::noteOn(1, 36, 1.f), 0);
    CHECK(render() > .01f);
}

namespace {
// A host's transport as a test moves it: its tempo, its position in quarter notes and whether it runs.
struct TestHead final : juce::AudioPlayHead {
    double bpm = 120, ppq = 0;
    bool playing = false;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo info;
        info.setBpm(bpm);
        info.setPpqPosition(ppq);
        info.setIsPlaying(playing);
        return info;
    }
};
} // namespace

TEST_CASE("Armed by Play, the pattern plays while the host's transport runs, locked to its position, and rests when it "
          "stops",
          "[transport]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    constexpr double rate = 48000, perQuarter = rate / 2; // at the host's 120 BPM
    constexpr int block = 512;
    kd::Processor p;
    TestHead head;
    p.setPlayHead(&head);
    p.prepareToPlay(rate, block);
    p.setNonRealtime(false);
    auto params = p.currentParams();
    REQUIRE(params.on(kd::ParamId::followHost));
    params[kd::ParamId::swing] = .5f;
    p.setParams(params);
    const std::vector<float> click(240, .5f);
    std::array<kd::Audition, kd::kPads> sources{};
    sources[0] = {click, {}, rate, 1};
    REQUIRE(p.sampler.publish(p.sampler.request(), sources, kd::defaultLabels()));
    // Pad 1 on every step of both variations.
    kd::Beat beat;
    for (auto& pattern : beat.patterns) {
        pattern = {};
        pattern.steps[0].fill(127);
    }
    p.sampler.controls(beat);

    // The left channel of `blocks` blocks, the host's position moving with them while it runs; `midi` plays in the
    // first.
    juce::MidiBuffer midi;
    const auto render = [&](int blocks) {
        std::vector<float> out;
        juce::AudioBuffer<float> audio(2, block);
        for (int b = 0; b < blocks; ++b) {
            audio.clear();
            p.processBlock(audio, midi);
            midi.clear();
            out.insert(out.end(), audio.getReadPointer(0), audio.getReadPointer(0) + block);
            if (head.playing)
                head.ppq += block / perQuarter;
        }
        return out;
    };
    const auto onsets = [](const std::vector<float>& x) {
        std::vector<std::size_t> at;
        for (std::size_t i = 0; i < x.size(); ++i)
            if (x[i] != 0 && (i == 0 || x[i - 1] == 0))
                at.push_back(i);
        return at;
    };
    // Where a hit struck at a frame first sounds: a MIDI note at frame 100.
    midi.addEvent(juce::MidiMessage::noteOn(1, kd::kPadNotes[0], 1.f), 100);
    const auto note = onsets(render(4));
    REQUIRE(note.size() == 1);
    REQUIRE(note[0] >= 100);
    const std::size_t lag = note[0] - 100;
    // Each step from `from` on, on the host's clock, at the first frame at or after it, over `frames`.
    const auto steps = [&](double from, std::size_t frames) {
        std::vector<std::size_t> at;
        for (auto g = static_cast<std::int64_t>(std::floor(from * 4)) - 1;; ++g) {
            const double start = std::floor(static_cast<double>(g) / 2) * .5 + (g % 2 ? kd::stepBeats(0, .5f) : 0.0);
            if (start < from)
                continue;
            double frame = (start - from) * perQuarter;
            frame = std::abs(frame - std::round(frame)) < 1e-6 ? std::round(frame) : std::ceil(frame);
            if (frame + static_cast<double>(lag) >= static_cast<double>(frames))
                return at;
            at.push_back(static_cast<std::size_t>(frame) + lag);
        }
    };
    const auto silent = [](const std::vector<float>& x) {
        return std::all_of(x.begin(), x.end(), [](float v) { return v == 0; });
    };

    INFO("Not armed, the pattern stays silent while the host plays");
    head.playing = true;
    CHECK(silent(render(60)));
    CHECK_FALSE(p.sampler.running());

    INFO("Play while the host runs: the pattern plays with it from its next step");
    p.sampler.beat(true);
    const double armedAt = head.ppq;
    auto played = render(60);
    CHECK(onsets(played) == steps(armedAt, played.size()));
    CHECK(p.sampler.report().withHost);

    INFO("The host stops, sending CC 123 as many do: what sounds releases to silence, and the pattern stays armed");
    head.playing = false;
    midi.addEvent(juce::MidiMessage::allNotesOff(1), 0);
    played = render(40);
    CHECK(onsets(played).empty());
    CHECK(silent({played.begin() + 2400, played.end()}));
    CHECK(p.sampler.running());
    CHECK_FALSE(p.sampler.report().playing);

    INFO("The host starts mid-bar, between steps: the pattern plays its steps on the host's frames");
    head.ppq = 1.375;
    head.playing = true;
    played = render(60);
    REQUIRE(onsets(played).size() > 4);
    CHECK(onsets(played).front() == 3000 + lag);
    CHECK(onsets(played) == steps(1.375, played.size()));

    INFO("Stopped and started again elsewhere, it is placed again on the host's position");
    head.playing = false;
    (void)render(20);
    head.ppq = 3.0625;
    head.playing = true;
    played = render(60);
    // Swung, the second sixteenth of the beat starts at 3.3125.
    CHECK(onsets(played).front() == 6000 + lag);
    CHECK(onsets(played) == steps(3.0625, played.size()));

    INFO("Play while the host is stopped plays it free at once, until the host starts");
    p.sampler.beat(false);
    head.playing = false;
    (void)render(20);
    p.sampler.beat(true);
    played = render(20);
    REQUIRE_FALSE(onsets(played).empty());
    CHECK(onsets(played).front() == lag);
    CHECK_FALSE(p.sampler.report().withHost);

    INFO("The session keeps the pattern armed, and a recalled one waits for the host");
    juce::MemoryBlock saved;
    p.getStateInformation(saved);
    kd::Processor recalled;
    TestHead other;
    recalled.setPlayHead(&other);
    recalled.prepareToPlay(rate, block);
    recalled.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK(recalled.sampler.running());
    CHECK_FALSE(recalled.state.state.hasProperty("armed"));
    p.sampler.beat(false);
    juce::MemoryBlock stopped;
    p.getStateInformation(stopped);
    recalled.setStateInformation(stopped.getData(), static_cast<int>(stopped.getSize()));
    CHECK_FALSE(recalled.sampler.running());

    INFO("With Follow host off the pattern plays on its own clock whatever the host does");
    params[kd::ParamId::followHost] = 0;
    params[kd::ParamId::swing] = 0;
    p.setParams(params);
    (void)render(20);
    p.sampler.beat(true);
    played = render(60);
    head.ppq = 0;
    head.playing = true;
    auto more = render(60);
    head.playing = false;
    auto last = render(60);
    played.insert(played.end(), more.begin(), more.end());
    played.insert(played.end(), last.begin(), last.end());
    const auto own = onsets(played);
    const auto spacing = static_cast<std::size_t>(rate * 60 / params[kd::ParamId::tempo] / 4);
    REQUIRE(own.size() > 10);
    for (std::size_t i = 1; i < own.size(); ++i)
        CHECK(own[i] - own[i - 1] == spacing);
    p.setPlayHead(nullptr);
}

TEST_CASE("A refreshed map and an earlier saved kit follow a renamed hit by content") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder f;
    auto cache = f.root.getChildFile("cache");
    kd::Processor p(cache);
    p.prepareToPlay(48000, 128);
    auto& b = p.browser();
    auto loaded = [](kd::Browser& browser) {
        REQUIRE(untilWorkers(
            [&] { return browser.library() && !browser.scanning() && !browser.ranking() && !browser.kitBusy(); }));
    };
    b.createMap("Rename", {f.dir});
    loaded(b);
    b.assignPin(0);
    loaded(b);
    REQUIRE(b.padSource(0));
    const auto name = f.dir.getChildFile("Moved.wav");
    juce::MemoryBlock before;
    p.getStateInformation(before);
    REQUIRE(b.padSource(0)->path.moveFileTo(name));
    b.refreshMap(b.session().mapId);
    loaded(b);
    REQUIRE(b.padSource(0));
    CHECK(b.padSource(0)->path == name);
    kd::Processor restored(cache);
    restored.prepareToPlay(48000, 128);
    restored.setStateInformation(before.getData(), static_cast<int>(before.getSize()));
    auto& copy = restored.browser();
    loaded(copy);
    REQUIRE(copy.padSource(0));
    CHECK(copy.padSource(0)->path == name);
    CHECK(copy.renderedPad(0).source);
}

TEST_CASE("A reopened project plays its dropped files with no map open and the editor never opened", "[kit-maps]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder f;
    const auto cache = f.root.getChildFile("cache");
    juce::MemoryBlock saved;
    {
        kd::Processor p(cache);
        p.prepareToPlay(48000, 256);
        auto& b = p.browser();
        ready(b);
        const auto ticket = b.assignFile(0, f.dir.getChildFile("Clip 3.wav"));
        REQUIRE(ticket);
        REQUIRE(untilWorkers([&] { return b.readyDrop(ticket).has_value(); }));
        REQUIRE(b.renderedPad(0).source);
        REQUIRE(p.session().mapId.isEmpty());
        REQUIRE(p.session().location.isEmpty());
        p.getStateInformation(saved);
    }
    // A host recalls a project before it prepares its instruments, or after.
    const auto plays = [&](bool prepareFirst) {
        kd::Processor p(cache);
        if (prepareFirst)
            p.prepareToPlay(48000, 256);
        p.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        if (!prepareFirst)
            p.prepareToPlay(48000, 256);
        p.setNonRealtime(true);
        return untilWorkers([&] {
            juce::AudioBuffer<float> audio(2, 256);
            audio.clear();
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOn(1, kd::kPadNotes[0], 1.f), 0);
            p.processBlock(audio, midi);
            return audio.getMagnitude(0, 256) > .01f;
        });
    };
    CHECK(plays(false));
    CHECK(plays(true));
}

TEST_CASE("What the browser shows is kept with the session, and only the pin and the map mark it changed") {
    const juce::ScopedJuceInitialiser_GUI gui;
    struct Listener final : juce::AudioProcessorListener {
        int changes = 0;
        void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& details) override {
            if (details.nonParameterStateChanged)
                ++changes;
        }
    } listener;
    kd::Processor p;
    p.addListener(&listener);
    auto s = p.session();
    p.setSession(s);
    CHECK(listener.changes == 0);
    s.pin = "new hit";
    p.setSession(s);
    p.setSession(s);
    CHECK(listener.changes == 1);
    s.location = juce::File::getSpecialLocation(juce::File::tempDirectory).getFullPathName();
    p.setSession(s);
    s.location = {};
    s.mapId = "0123456789abcdef0123456789abcdef";
    p.setSession(s);
    CHECK(listener.changes == 3);
    // Panning, zooming, each keystroke of a search, the filters, the order and the match.
    for (int i = 1; i <= 10; ++i) {
        s.zoom = 1.f + static_cast<float>(i) * .25f;
        s.x = static_cast<float>(i) * .01f;
        s.y = -static_cast<float>(i) * .01f;
        s.query = juce::String("rimshot").substring(0, i);
        p.setSession(s);
    }
    s.families = 3;
    s.starredOnly = true;
    s.sort = kd::Sort::length;
    s.match = kd::Match::attack;
    p.setSession(s);
    CHECK(listener.changes == 3);
    CHECK(p.session() == s);
    juce::MemoryBlock saved;
    p.getStateInformation(saved);
    kd::Processor recalled;
    recalled.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK(recalled.session() == s);
    p.removeListener(&listener);
}

TEST_CASE("Undoing an edit of the kit leaves a route's depth where the host has it", "[kindred][plugin]") {
    kd::Processor p;
    kd::PluginModel model(p);
    const int slot = model.routeSlots() - 1;
    hba::kit::Route route;
    route.source = 1;
    route.dest = model.destinations().front();
    route.amount = 0.25f;
    model.beginMatrixEdit();
    model.setRoute(slot, route);
    model.endMatrixEdit();
    auto& controls = *model.depthControls();
    controls.assign(0, model.depthKey(slot), "Route", 0.25f);
    controls.move(0, 0.75f);
    controls.finish();

    const auto before = p.kit.get();
    p.rememberKit();
    auto kit = before;
    kit.pads[0].locked = !kit.pads[0].locked;
    p.kit.set(kit);
    model.undo();
    CHECK(p.kit.get() == before);
    CHECK(model.route(slot).amount == 0.75f);
}

TEST_CASE("A file on the Sample picture or the pad auditions the assigned sound once the new bank is ready") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    p.prepareToPlay(48000.0, 256);
    kd::PluginModel model(p);
    kd::ui::Editor editor(model);
    editor.shell().showAt(1.0f);
    editor.setFocus(1, 6);
    editor.shell().advance(40);
    const auto tabs = editor.shell().turnTabs();
    CHECK(std::ranges::find(tabs.names, "Load sample") != tabs.names.end());
    // Visage searches from the innermost frame up to a willing parent, including over a graph handle.
    const auto target = [&](float x, float y) {
        auto* f = editor.rootFrame().frameAtPoint({x, y});
        while (f && !f->receivesDragDropFiles())
            f = f->parent();
        return f;
    };
    auto* graph = target(610, 600);
    auto* plate = target(922, 342);
    REQUIRE(graph);
    REQUIRE(plate);
    CHECK_FALSE(target(950, 600));
    const std::regex filter(graph->dragDropFileExtensionRegex());
    CHECK(std::regex_search(".WaV", filter));
    CHECK_FALSE(std::regex_search(".wav.asd", filter));
    CHECK_FALSE(model.assignFile(6, "relative.wav"));
    const auto path = fixture.dir.getChildFile("Clip 0.wav").getFullPathName().toStdString();
    const auto other = fixture.dir.getChildFile("Clip 1.wav").getFullPathName().toStdString();
    const auto before = p.kit.get();
    graph->dragFilesEnter({path});
    graph->dragFilesExit();
    CHECK(p.kit.get() == before);
    CHECK(model.takeDroppedPad() == -1);
    plate->dropFiles({other});
    graph->dragFilesEnter({path});
    graph->dropFiles({path});
    CHECK(model.takeDroppedPad() == -1);
    REQUIRE(untilWorkers([&] { return p.browser().renderedPad(6).source != nullptr; }));
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    const auto play = [&] {
        audio.clear();
        p.processBlock(audio, midi);
        return audio.getMagnitude(0, audio.getNumSamples());
    };
    CHECK(play() == 0.0f);
    editor.shell().advance(1);
    CHECK(play() > 0.001f);
    CHECK(model.takeDroppedPad() == -1);
    CHECK(model.padSound(6).name == "Clip 0");
    CHECK_FALSE(model.padPeaks(6).empty());
    CHECK(p.kit.get().pads[7] == before.pads[7]);
    model.undo();
    CHECK(p.kit.get() == before);
    model.lockPad(6, true);
    CHECK_FALSE(target(610, 600));
    CHECK_FALSE(target(922, 342));
    CHECK_FALSE(model.assignFile(6, path));
    model.lockPad(6, false);
    REQUIRE(model.assignFile(6, other));
    model.strike(7, 0.5f);
    model.release(7);
    REQUIRE(untilWorkers([&] { return model.padSound(6).name == "Clip 1" && !p.browser().kitBusy(); }));
    CHECK(model.takeDroppedPad() == -1);

    // A lock, even one since released, supersedes a read or an unplayed preview.
    REQUIRE(model.assignFile(6, path));
    model.lockPad(6, true);
    model.lockPad(6, false);
    hba::host::runMessageThread(0.15);
    CHECK(model.padSound(6).name == "Clip 1");
    CHECK(model.takeDroppedPad() == -1);
    REQUIRE(model.assignFile(6, path));
    const auto start = kd::padParam(6, kd::PadField::start);
    model.begin(start);
    model.set(start, 0.25f);
    hba::host::runMessageThread(0.15);
    CHECK(model.padSound(6).name == "Clip 1");
    model.end(start);
    REQUIRE(untilWorkers([&] { return model.padSound(6).name == "Clip 0" && !p.browser().kitBusy(); }));
    model.lockPad(6, true);
    model.lockPad(6, false);
    CHECK(model.takeDroppedPad() == -1);
}

TEST_CASE("The library calls a factory kit a recipe and counts the sounds a saved kit would leave silent") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    kd::PluginModel model(p);
    auto& b = p.browser();
    b.open(fixture.dir);
    ready(b);
    const auto list = model.presets();
    REQUIRE(list.size() >= p.presets.all().size());
    for (std::size_t i = 0; i < p.presets.all().size(); ++i)
        if (p.presets.all()[i].category != hba::host::kUserPresetCategory) {
            CAPTURE(list[i].name);
            CHECK(list[i].remark == "Recipe");
            CHECK_FALSE(list[i].warns);
        }

    kd::Kit saved;
    b.assignPin(0);
    saved.pads[0] = p.kit.get().pads[0];
    REQUIRE_FALSE(saved.pads[0].sha256.empty());
    CHECK(b.missing(saved) == 0);
    saved.pads[1].sha256 = std::string(64, 'a');
    saved.pads[1].sound = "Lost Snare";
    CHECK(b.missing(saved) == 1);
    saved.pads[2].sha256 = std::string(64, 'b');
    saved.pads[2].reference = std::string(64, 'c');
    CHECK(b.missing(saved) == 2);
}

TEST_CASE("A pin's neighbours reach the editor under a new browse revision, and a kit with no sounds has no beat to "
          "render") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    kd::PluginModel model(p);
    auto& b = p.browser();
    b.open(fixture.dir);
    ready(b);

    // The neighbours arrive from a worker after the pin itself; a view keyed on the pin alone would keep none.
    const kd::ui::SoundId other = model.pinned() == 0 ? 1 : 0;
    model.pin(other, false);
    REQUIRE(model.pinned() == other);
    REQUIRE(model.nearby().empty());
    const auto asked = model.browseRevision();
    ready(b);
    REQUIRE_FALSE(model.nearby().empty());
    CHECK(model.browseRevision() != asked);

    p.kit.set(kd::Kit{});
    REQUIRE(untilWorkers([&] { return !b.hasKit() && !b.kitBusy(); }));
    CHECK(model.exportState(kd::ui::ExportKind::wav) == kd::ui::ExportState::idle);
}

TEST_CASE("A still editor allocates and writes nothing, a print renders only when asked for, automation renders "
          "nothing, the beat's print follows the host's tempo and each instance prints in its own folder",
          "[files]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    p.prepareToPlay(48000, 64);
    kd::PluginModel model(p);
    auto& b = p.browser();
    b.open(fixture.dir);
    ready(b);
    b.assignPin(0);
    ready(b);
    REQUIRE(b.renderedPad(0).source);
    auto pattern = model.pattern();
    pattern.variations[0][0][0] = 100;
    pattern.variations[0][0][8] = 80;
    model.setPattern(pattern);
    ready(b);

    const auto exports = hba::host::exportFolder("Kindred");
    const auto dragFolders = [&] {
        return exports.getChildFile("Drag").findChildFiles(juce::File::findDirectories, true).size();
    };
    const auto files = [&] { return exports.getNumberOfChildFiles(juce::File::findFiles, "*.mid") + dragFolders(); };
    const auto frame = [&] {
        model.refreshVisuals();
        for (const auto kind : {kd::ui::ExportKind::midi, kd::ui::ExportKind::wav, kd::ui::ExportKind::kit})
            (void)model.exportState(kind);
    };
    frame();
    const auto before = files();
    std::size_t allocated = 0;
    {
        hba::core::test::Allocations counted;
        for (int i = 0; i < 200; ++i)
            frame();
        allocated = counted.allocated();
    }
    CHECK(allocated == 0);
    CHECK(files() == before);
    CHECK(model.exportState(kd::ui::ExportKind::midi) == kd::ui::ExportState::ready);
    CHECK(model.exportState(kd::ui::ExportKind::wav) == kd::ui::ExportState::idle);
    CHECK(b.print(0) == kd::Browser::Print::none);

    // The drag writes the pattern's file once, and writes it again only when the pattern changes.
    const auto midi = b.patternFile();
    REQUIRE(midi.existsAsFile());
    CHECK(b.patternFile() == midi);
    pattern.variations[0][0][4] = 60;
    model.setPattern(pattern);
    CHECK(b.patternFile() != midi);

    // The file swings as the pattern plays, whether Swing itself or a macro routed to it sets it.
    pattern.variations[0][0][1] = 70;
    model.setPattern(pattern);
    const auto swungBy = [&](float swing, float macro) {
        const auto set = p.currentParams();
        auto params = set;
        params[kd::ParamId::swing] = swing;
        params[kd::macroParam(2)] = macro;
        p.setParams(params);
        juce::MemoryBlock bytes;
        CHECK(b.patternFile().loadFileAsData(bytes));
        p.setParams(set);
        return bytes;
    };
    REQUIRE(kd::defaultMacroNames()[2] == "Swing");
    CHECK(swungBy(0.f, 1.f) == swungBy(.6f, 0.f));
    CHECK(swungBy(0.f, 1.f) != swungBy(0.f, 0.f));

    // Asked for, the beat's print renders and stays ready while nothing changes.
    model.renderExport(kd::ui::ExportKind::wav);
    CHECK(model.exportState(kd::ui::ExportKind::wav) == kd::ui::ExportState::working);
    REQUIRE(untilWorkers([&] { return model.exportState(kd::ui::ExportKind::wav) == kd::ui::ExportState::ready; }));
    CHECK(b.beatFile().existsAsFile());
    CHECK(b.print(0) == kd::Browser::Print::none);

    // The system may empty its temporary folder while the editor is open: the print is asked for and made again.
    REQUIRE(b.beatFile().deleteFile());
    CHECK(model.exportState(kd::ui::ExportKind::wav) == kd::ui::ExportState::idle);
    model.dragExport(kd::ui::ExportKind::wav);
    REQUIRE(untilWorkers([&] { return model.exportState(kd::ui::ExportKind::wav) == kd::ui::ExportState::ready; }));
    CHECK(b.beatFile().existsAsFile());
    model.askPadPrint(0);
    REQUIRE(untilWorkers([&] { return b.print(0) == kd::Browser::Print::ready; }));
    CHECK(b.padFile(0).existsAsFile());
    CHECK(b.print(kd::Browser::kBeatPrint) == kd::Browser::Print::ready);

    // A Route Depth the host moves leaves both out of date, until it is back where they were made.
    const auto depth = p.playedRoutes()[0].amount;
    p.midiLearn().depths.assign(0, hba::core::depthTarget(0, p.playedRoutes()[0]), "Macro 1 to Tune", depth);
    for (const auto [amount, expected] : {std::pair{depth, kd::Browser::Print::ready},
                                          {depth + .25f, kd::Browser::Print::none},
                                          {depth, kd::Browser::Print::ready}}) {
        hba::host::setParameter(p, hba::host::depthId(0), amount);
        CAPTURE(amount);
        CHECK(b.print(0) == expected);
        CHECK(b.print(kd::Browser::kBeatPrint) == expected);
    }
    p.midiLearn().depths.assign(0, 0, {}, 0.f);

    // A macro, Output or Swing the host automates leaves the prints out of date and renders nothing until one is
    // asked for again.
    const auto beat = b.beatFile();
    const auto drags = dragFolders();
    for (const kd::ParamId id : {kd::macroParam(0), kd::ParamId::level, kd::ParamId::swing})
        for (int i = 1; i <= 20; ++i) {
            auto params = p.currentParams();
            params[id] = kd::fromNormalised(kd::kParams[static_cast<std::size_t>(id)], static_cast<float>(i) / 20.f);
            p.setParams(params);
            frame();
        }
    juce::Thread::sleep(300);
    frame();
    CHECK(model.exportState(kd::ui::ExportKind::wav) == kd::ui::ExportState::idle);
    CHECK(b.print(0) == kd::Browser::Print::none);
    CHECK(dragFolders() == drags);
    model.renderExport(kd::ui::ExportKind::wav);
    REQUIRE(untilWorkers([&] { return model.exportState(kd::ui::ExportKind::wav) == kd::ui::ExportState::ready; }));
    CHECK(b.beatFile() != beat);

    // Following the host, a new host tempo leaves the beat's print out of date, and the next print plays at it.
    REQUIRE(p.currentParams().on(kd::ParamId::followHost));
    TestHead head;
    head.bpm = 120;
    p.setPlayHead(&head);
    juce::AudioBuffer<float> audio(2, 64);
    juce::MidiBuffer noMidi;
    p.processBlock(audio, noMidi);
    frame();
    model.renderExport(kd::ui::ExportKind::wav);
    REQUIRE(untilWorkers([&] { return model.exportState(kd::ui::ExportKind::wav) == kd::ui::ExportState::ready; }));
    const auto at120 = b.beatFile();
    head.bpm = 90;
    p.processBlock(audio, noMidi);
    frame();
    CHECK(model.exportState(kd::ui::ExportKind::wav) == kd::ui::ExportState::idle);
    model.renderExport(kd::ui::ExportKind::wav);
    REQUIRE(untilWorkers([&] { return model.exportState(kd::ui::ExportKind::wav) == kd::ui::ExportState::ready; }));
    CHECK(b.beatFile().getSize() > at120.getSize());
    p.setPlayHead(nullptr);

    // A second instance numbers its prints as this one does, so it writes them in a folder of its own.
    model.askPadPrint(0);
    REQUIRE(untilWorkers([&] { return b.print(0) == kd::Browser::Print::ready; }));
    kd::Processor second(fixture.root.getChildFile("cache"));
    second.prepareToPlay(48000, 64);
    kd::PluginModel secondModel(second);
    auto& c = second.browser();
    c.open(fixture.dir);
    ready(c);
    c.assignPin(0);
    ready(c);
    secondModel.askPadPrint(0);
    REQUIRE(untilWorkers([&] { return c.print(0) == kd::Browser::Print::ready; }));
    const auto instanceOf = [](const juce::File& print) { return print.getParentDirectory().getParentDirectory(); };
    CHECK(instanceOf(c.padFile(0)) != instanceOf(b.padFile(0)));
    CHECK(instanceOf(c.padFile(0)).getParentDirectory() == exports.getChildFile("Drag"));
    CHECK(c.padFile(0).existsAsFile());
    CHECK(b.padFile(0).existsAsFile());
}

namespace {
// One of the kit's prints, as hba::host::probeWheelExport drives an instrument and the file it makes.
struct PrintBounce {
    enum class State { idle, rendering, ready };
    struct Print {
        const kd::Browser& browser;
        kd::Id what;
        juce::File file() const { return what == kd::Browser::kBeatPrint ? browser.beatFile() : browser.padFile(what); }
    };
    kd::Processor& processor;
    kd::PluginModel& model;
    Print bouncer;

    operator hba::kit::Model&() { return model; }
    int getTotalNumOutputChannels() const { return processor.getTotalNumOutputChannels(); }
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) { processor.processBlock(audio, midi); }
    void prepareWavBounce(bool) { processor.browser().askPrint(bouncer.what); }
    State bounceState() const {
        const auto print = bouncer.browser.print(bouncer.what);
        return print == kd::Browser::Print::working ? State::rendering
               : print == kd::Browser::Print::ready ? State::ready
                                                    : State::idle;
    }
};
// A kit of one sound, on pad 1, and a beat of it with steps that Swing moves.
void playPadOne(kd::Browser& b, kd::PluginModel& model, const juce::File& sounds) {
    b.open(sounds);
    ready(b);
    b.assignPin(0);
    ready(b);
    REQUIRE(b.renderedPad(0).source);
    auto pattern = model.pattern();
    for (const std::size_t step : {0u, 3u, 9u})
        pattern.variations[0][0][step] = 100;
    model.setPattern(pattern);
    ready(b);
}
juce::MemoryBlock contents(const juce::File& file) {
    juce::MemoryBlock bytes;
    REQUIRE(file.loadFileAsData(bytes));
    return bytes;
}
} // namespace

TEST_CASE("A pad's print and the beat's play the mod wheel where the player has it", "[wheel][export]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    p.prepareToPlay(48000, 256);
    kd::PluginModel model(p);
    playPadOne(p.browser(), model, fixture.dir);
    const auto wrong = [&](kd::Id what, kd::ParamId first) {
        PrintBounce print{p, model, {p.browser(), what}};
        const std::vector<int> moved{static_cast<int>(first), static_cast<int>(kd::padParam(0, kd::PadField::level))};
        std::string faults;
        for (const auto& fault :
             hba::host::probeWheelExport(print, print, static_cast<int>(kd::ModSource::wheel), moved))
            faults += "\n  " + fault;
        return faults;
    };
    CHECK(wrong(0, kd::padParam(0, kd::PadField::start)) == "");
    CHECK(wrong(kd::Browser::kBeatPrint, kd::ParamId::swing) == "");
}

namespace {
// Every note a MIDI file starts: its key and its place in quarter notes.
std::vector<std::pair<int, double>> notesOf(const juce::File& file) {
    juce::MidiFile midi;
    juce::FileInputStream in(file);
    REQUIRE((in.openedOk() && midi.readFrom(in, false)));
    std::vector<std::pair<int, double>> out;
    for (int t = 0; t < midi.getNumTracks(); ++t)
        for (const auto* e : *midi.getTrack(t))
            if (e->message.isNoteOn())
                out.emplace_back(e->message.getNoteNumber(), e->message.getTimeStamp() / midi.getTimeFormat());
    return out;
}
} // namespace

TEST_CASE("The beat's MIDI and WAV hold what plays: no pad muted, or left out by a solo", "[export]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    p.prepareToPlay(48000, 256);
    kd::PluginModel model(p);
    auto& b = p.browser();
    b.open(fixture.dir);
    ready(b);
    b.assign(0, 3);
    b.assign(1, 5);
    auto pattern = model.pattern();
    for (auto& row : pattern.variations[0])
        row.fill(0);
    pattern.variations[0][0][0] = 100;
    pattern.variations[0][1][4] = 100;
    model.setPattern(pattern);
    ready(b);
    const auto set = [&](kd::PadField f, int pad, float value) {
        auto params = p.currentParams();
        params[kd::padParam(pad, f)] = value;
        p.setParams(params);
    };
    const auto keys = [&] {
        std::vector<int> out;
        for (const auto& [key, at] : notesOf(b.patternFile()))
            out.push_back(key);
        return out;
    };
    // The beat's print, and the loudest sample of its first beat and of its second, where each pad's one hit is.
    const auto printed = [&] {
        b.askPrint(kd::Browser::kBeatPrint);
        REQUIRE(untilWorkers([&] { return b.print(kd::Browser::kBeatPrint) == kd::Browser::Print::ready; }));
        const auto wav = hba::core::readWav(b.beatFile().getFullPathName().toStdString());
        REQUIRE(wav);
        REQUIRE(wav->channels == 2);
        const auto beat = static_cast<std::size_t>(std::lround(wav->sampleRate * 60 / p.sampler.tempo()));
        REQUIRE(wav->interleaved.size() >= 4 * beat);
        std::array<float, 2> loudest{};
        for (std::size_t k = 0; k < 2; ++k)
            for (std::size_t i = 2 * k * beat; i < 2 * k * beat + beat; ++i)
                loudest[k] = std::max(loudest[k], std::abs(wav->interleaved[i]));
        return loudest;
    };
    CHECK(keys() == std::vector<int>{36, 38});
    auto heard = printed();
    CHECK(heard[0] > .01f);
    CHECK(heard[1] > .01f);

    set(kd::PadField::mute, 0, 1);
    CHECK(keys() == std::vector<int>{38});
    heard = printed();
    CHECK(heard[0] == 0);
    CHECK(heard[1] > .01f);
    b.exportKit(fixture.root.getChildFile("exports"));
    REQUIRE(untilWorkers([&] { return !b.exportState().running; }));
    const auto midi = b.exportState().folder.findChildFiles(juce::File::findFiles, false, "*.mid");
    REQUIRE(midi.size() == 1);
    CHECK(notesOf(midi.getFirst()).size() == 1);

    set(kd::PadField::solo, 0, 1);
    CHECK(keys() == std::vector<int>{36});
    heard = printed();
    CHECK(heard[0] > .01f);
    CHECK(heard[1] == 0);

    set(kd::PadField::solo, 0, 0);
    set(kd::PadField::mute, 1, 1);
    CHECK(model.exportState(kd::ui::ExportKind::midi) == kd::ui::ExportState::idle);
    CHECK(model.exportState(kd::ui::ExportKind::wav) == kd::ui::ExportState::idle);
}

TEST_CASE("A blocked kit export folder reports failure and can be retried", "[export]") {
    using kd::ui::ExportKind;
    using kd::ui::ExportState;
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    p.prepareToPlay(48000, 64);
    kd::PluginModel model(p);
    auto& b = p.browser();
    b.open(fixture.dir);
    ready(b);
    b.assignPin(0);
    ready(b);
    const auto kits = fixture.root.getChildFile("Kits");
    REQUIRE(kits.replaceWithText("keep"));
    model.renderKit(kits);
    model.refreshVisuals();
    CHECK(model.exportState(ExportKind::kit) == ExportState::failed);
    CHECK(kits.loadFileAsString() == "keep");
    REQUIRE(kits.deleteFile());
    model.renderKit(kits);
    REQUIRE(untilWorkers([&] { return model.exportState(ExportKind::kit) != ExportState::working; }));
    REQUIRE(model.exportState(ExportKind::kit) == ExportState::ready);
    model.renderKit({});
    CHECK(model.exportState(ExportKind::kit) == ExportState::failed);
    CHECK(b.exportState().folder.isDirectory());
}

TEST_CASE("A kit export that is refused offers no folder of an earlier kit", "[export]") {
    using kd::ui::ExportKind;
    using kd::ui::ExportState;
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    p.prepareToPlay(48000, 64);
    kd::PluginModel model(p);
    auto& b = p.browser();
    b.open(fixture.dir);
    ready(b);
    b.assignPin(0);
    ready(b);
    // What the corner shows a frame after it is pressed.
    const auto pressed = [&] {
        model.refreshVisuals();
        model.renderExport(ExportKind::kit);
        model.refreshVisuals();
        return model.exportState(ExportKind::kit);
    };
    CHECK(pressed() == ExportState::working);
    REQUIRE(untilWorkers([&] { return model.exportState(ExportKind::kit) != ExportState::working; }));
    REQUIRE(model.exportState(ExportKind::kit) == ExportState::ready);
    b.assignPin(1);

    SECTION("While the next kit is prepared") {
        REQUIRE(b.kitBusy());
        CHECK(pressed() == ExportState::idle);
    }
    SECTION("With no sound on any pad") {
        ready(b);
        for (kd::Id i = 0; i < kd::kPads; ++i)
            b.clearPad(i);
        ready(b);
        CHECK(pressed() == ExportState::idle);
    }
    SECTION("With the audio device stopped") {
        ready(b);
        p.releaseResources();
        CHECK(pressed() == ExportState::idle);
    }
    CHECK_FALSE(b.notice().isEmpty());
}

TEST_CASE("The beat's MIDI swings as a Motion lane or a hit's velocity moves Swing", "[export]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    p.prepareToPlay(48000, 256);
    kd::PluginModel model(p);
    auto& b = p.browser();
    playPadOne(b, model, fixture.dir);
    auto pattern = model.pattern();
    for (auto& row : pattern.variations[0])
        row.fill(0);
    for (std::size_t t = 0; t < kd::kSteps; ++t)
        pattern.variations[0][0][t] = t < 8 ? 20 : 120;
    model.setPattern(pattern);
    ready(b);
    auto params = p.currentParams();
    params[kd::ParamId::swing] = 0;
    params[kd::modParam(0, kd::ModField::on)] = 1;
    p.setParams(params);
    constexpr auto midi = kd::ui::ExportKind::midi;
    // How late each second step of a pair is, in quarter notes past where a straight one plays.
    const auto late = [&](kd::ModSource source, float amount) {
        kd::ModRoutes routes{};
        routes[0] = kd::Matrix::route(source, kd::ParamId::swing, amount);
        p.setRoutes(routes);
        // One that moves is read from the beat played: the drag waits for a worker, and the editor never does.
        const bool moves = source != kd::ModSource::off;
        CHECK(model.exportState(midi) == (moves ? kd::ui::ExportState::idle : kd::ui::ExportState::ready));
        if (moves) {
            CHECK(b.patternFile() == juce::File());
            model.renderExport(midi);
            CHECK(model.exportState(midi) == kd::ui::ExportState::working);
            REQUIRE(untilWorkers([&] { return model.exportState(midi) == kd::ui::ExportState::ready; }));
        }
        const auto notes = notesOf(b.patternFile());
        REQUIRE(notes.size() == kd::kSteps);
        std::vector<double> out;
        for (std::size_t t = 0; t < kd::kSteps; ++t) {
            if (t % 2)
                out.push_back(notes[t].second - .25 * static_cast<double>(t));
            else
                CHECK(std::abs(notes[t].second - .25 * static_cast<double>(t)) < .002);
        }
        return out;
    };
    const auto straight = late(kd::ModSource::off, 0);
    CHECK(std::ranges::max(straight) == 0);
    const auto lane = late(kd::ModSource::mod1, 1);
    CHECK(std::ranges::max(lane) > .03);
    CHECK(std::ranges::max(lane) - std::ranges::min(lane) > .02);
    const auto struck = late(kd::ModSource::vel, 1);
    CHECK(struck[1] > .01);
    CHECK(struck[6] > struck[1] + .05);
}

TEST_CASE("An exported kit plays the wheel and the Route Depths the host holds, and its kit file keeps the kit as set",
          "[wheel][export]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    p.prepareToPlay(48000, 256);
    kd::PluginModel model(p);
    auto& b = p.browser();
    playPadOne(b, model, fixture.dir);
    const auto level = kd::padParam(0, kd::PadField::level);
    auto params = p.currentParams();
    params[kd::macroParam(1)] = 1;
    p.setParams(params);
    kd::ModRoutes routes{};
    routes[0] = kd::Matrix::route(kd::ModSource::macro1, kd::ParamId::swing, .6f);
    routes[1] = kd::Matrix::route(kd::ModSource::macro2, level, -.125f);
    p.setRoutes(routes);
    p.midiLearn().depths.assign(0, hba::core::depthTarget(1, routes[1]), "Macro 2 to Level", routes[1].amount);
    hba::host::setParameter(p, hba::host::depthId(0), -.5f);
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 127), 0);
    p.processBlock(audio, midi);

    b.exportKit(fixture.root.getChildFile("exports"));
    b.askPrint(0);
    REQUIRE(untilWorkers([&] { return !b.exportState().running && b.print(0) == kd::Browser::Print::ready; }));
    const auto done = b.exportState();
    REQUIRE(done.error == "");
    const auto one = [&](const char* pattern) {
        const auto found = done.folder.findChildFiles(juce::File::findFiles, false, pattern);
        REQUIRE(found.size() == 1);
        return found.getFirst();
    };
    CHECK(bool(contents(one("01 *.wav")) == contents(b.padFile(0))));
    const auto swung = contents(b.patternFile());
    CHECK(bool(contents(one("*.mid")) == swung));

    // The beat's notes swing as they do with Swing set to what the wheel makes of it.
    p.setRoutes({});
    auto set = params;
    set[kd::ParamId::swing] = .6f;
    p.setParams(set);
    CHECK(bool(contents(b.patternFile()) == swung));

    const auto kit = kd::parsePreset(one("*.json").loadFileAsString().toStdString());
    REQUIRE(kit);
    CHECK(kit->routes == routes);
    CHECK(kit->params[kd::macroParam(0)] == params[kd::macroParam(0)]);
}

TEST_CASE("A sound played above full scale leaves in the print and the kit's folder unclipped", "[export]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    // Kindred matches a sound's loudness as it loads, which leaves a short hit its high peak.
    for (const auto& file : fixture.dir.findChildFiles(juce::File::findFiles, false, "*.wav")) {
        const auto path = file.getFullPathName().toStdString();
        auto wav = hba::core::readWav(path);
        REQUIRE(wav);
        for (std::size_t n = 0; n < wav->interleaved.size(); ++n)
            wav->interleaved[n] *= std::exp(static_cast<float>(n) * -.004f);
        REQUIRE(hba::core::writeWavFloat(path, wav->interleaved, wav->channels, wav->sampleRate));
    }
    kd::Processor p(fixture.root.getChildFile("cache"));
    p.prepareToPlay(48000, 256);
    kd::PluginModel model(p);
    auto& b = p.browser();
    playPadOne(b, model, fixture.dir);
    auto params = p.currentParams();
    params[kd::padParam(0, kd::PadField::level)] = params[kd::ParamId::bodyLevel] = kd::kLevelMaxDb;
    p.setParams(params);
    const auto played = kd::renderPad(b.renderedPad(0), params, 0, {p.playedRoutes(), p.curves.all()});
    const auto peak = [](const std::vector<float>& audio) {
        float out = 0;
        for (const float v : audio)
            out = std::max(out, std::abs(v));
        return out;
    };
    REQUIRE(peak(played) > 1.2f);
    b.exportKit(fixture.root.getChildFile("exports"));
    b.askPrint(0);
    REQUIRE(untilWorkers([&] { return !b.exportState().running && b.print(0) == kd::Browser::Print::ready; }));
    const auto kept = b.exportState().folder.findChildFiles(juce::File::findFiles, false, "01 *.wav");
    REQUIRE(kept.size() == 1);
    for (const auto& file : {b.padFile(0), kept.getFirst()}) {
        const auto wav = hba::core::readWav(file.getFullPathName().toStdString());
        REQUIRE(wav);
        CHECK(wav->sampleRate == 48000);
        CHECK(peak(wav->interleaved) == peak(played));
        CHECK(bool(wav->interleaved == played));
    }
}

TEST_CASE("An armed pattern stays armed through a recall, the editor's first open and a kit emptied, and plays with "
          "the host",
          "[transport]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    const auto cache = fixture.root.getChildFile("cache");
    juce::MemoryBlock saved;
    {
        kd::Processor p(cache);
        p.prepareToPlay(48000, 512);
        auto& b = p.browser();
        b.open(fixture.dir);
        ready(b);
        b.assignPin(0);
        ready(b);
        kd::Beat beat = p.kit.get().beat;
        for (auto& pattern : beat.patterns)
            pattern.steps[0].fill(127);
        b.setBeat(beat);
        ready(b);
        p.sampler.beat(true);
        p.getStateInformation(saved);
    }
    kd::Processor recalled(cache);
    TestHead head;
    recalled.setPlayHead(&head);
    recalled.prepareToPlay(48000, 512);
    recalled.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    auto& b = recalled.browser();
    REQUIRE(untilWorkers([&] { return b.renderedPad(0).source != nullptr; }));
    ready(b);
    CHECK(recalled.sampler.running());
    juce::AudioBuffer<float> audio(2, 512);
    juce::MidiBuffer midi;
    head.playing = true;
    float loudest = 0;
    for (int block = 0; block < 40; ++block) {
        audio.clear();
        recalled.processBlock(audio, midi);
        loudest = std::max(loudest, audio.getMagnitude(0, 512));
        head.ppq += 512 / 24000.0;
    }
    CHECK(loudest > .01f);

    recalled.kit.set(kd::Kit{});
    REQUIRE(untilWorkers([&] { return !b.hasKit() && !b.kitBusy(); }));
    CHECK(recalled.sampler.running());
}

TEST_CASE("A bypass lets every voice go: a Loop pad held into it is silent once the host plays the kit again") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    p.prepareToPlay(48000, 512);
    auto& b = p.browser();
    b.open(fixture.dir);
    ready(b);
    b.assignPin(0);
    ready(b);
    REQUIRE(b.renderedPad(0).source);
    auto params = p.currentParams();
    pad(params, kd::PadField::mode) = static_cast<float>(kd::PadMode::loop);
    p.setParams(params);
    juce::AudioBuffer<float> audio(2, 512);
    juce::MidiBuffer midi;
    const auto play = [&](int blocks, bool bypassed) {
        float loudest = 0;
        for (int block = 0; block < blocks; ++block) {
            audio.clear();
            if (bypassed)
                p.processBlockBypassed(audio, midi);
            else
                p.processBlock(audio, midi);
            midi.clear();
            loudest = std::max(loudest, audio.getMagnitude(0, 512));
        }
        return loudest;
    };
    midi.addEvent(juce::MidiMessage::noteOn(1, kd::kPadNotes[0], 1.f), 0);
    REQUIRE(play(40, false) > .01f);
    midi.addEvent(juce::MidiMessage::noteOff(1, kd::kPadNotes[0]), 0);
    CHECK(play(10, true) == 0);
    (void)play(4, false);
    CHECK(play(40, false) < 1e-6f);
}

namespace {
// The first factory kit that leaves pads to be drawn.
int firstRecipe(const kd::Processor& p) {
    const auto& all = p.presets.all();
    for (std::size_t i = 0; i < all.size(); ++i)
        if (std::ranges::any_of(all[i].kit.pads, [](const auto& pad) { return pad.fill && pad.sha256.empty(); }))
            return static_cast<int>(i);
    return -1;
}
std::array<std::string, kd::kPads> sounds(const kd::Kit& kit) {
    std::array<std::string, kd::kPads> out;
    for (std::size_t i = 0; i < kd::kPads; ++i)
        out[i] = kit.pads[i].sha256;
    return out;
}
} // namespace

TEST_CASE("A recipe not yet drawn draws alike after its load, an undo step, A/B and a recall: the kit carries its "
          "seed") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    const auto cache = fixture.root.getChildFile("cache");
    // Loaded where no map is open, the recipe's pads wait to be drawn.
    kd::Processor before(cache);
    const int recipe = firstRecipe(before);
    REQUIRE(recipe >= 0);
    const auto name = before.presets.all()[static_cast<std::size_t>(recipe)].name;
    before.presets.load(recipe);
    REQUIRE(before.kit.get().seed == kd::recipeSeed(name));
    const auto snapshot = before.snapshot();
    juce::MemoryBlock session;
    before.getStateInformation(session);

    const auto drawn = [&](const std::function<void(kd::Processor&)>& set) {
        kd::Processor p(cache);
        set(p);
        auto& b = p.browser();
        b.open(fixture.dir);
        ready(b);
        return sounds(p.kit.get());
    };
    const auto loaded = drawn([&](kd::Processor& p) { p.presets.load(recipe); });
    REQUIRE(std::ranges::any_of(loaded, [](const auto& s) { return !s.empty(); }));
    // Undo and A/B restore a snapshot as the editor does.
    CHECK(drawn([&](kd::Processor& p) { restore(p, snapshot); }) == loaded);
    CHECK(drawn([&](kd::Processor& p) {
              p.setStateInformation(session.getData(), static_cast<int>(session.getSize()));
          }) == loaded);
}

TEST_CASE("A locked pad keeps its sound, its own values and the routes that reach them when a kit loads; the rest "
          "loads") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    auto& b = p.browser();
    b.open(fixture.dir);
    ready(b);
    b.assign(2, 5);
    b.assign(0, 7);
    ready(b);
    b.lockPad(2, true);
    const auto heldPad = p.kit.get().pads[2];
    REQUIRE_FALSE(heldPad.sha256.empty());
    auto params = p.currentParams();
    params[kd::padParam(2, kd::PadField::tune)] = 5;
    params[kd::padParam(2, kd::PadField::decay)] = .3f;
    params[kd::padParam(2, kd::PadField::engine)] = static_cast<float>(kd::PadEngine::granular);
    params[kd::padParam(2, kd::PadField::size)] = 140;
    params[kd::padParam(2, kd::PadField::choke)] = 2;
    params[kd::padParam(2, kd::PadField::output)] = 4;
    params[kd::padParam(0, kd::PadField::tune)] = 3;
    params[kd::ParamId::swing] = .42f;
    p.setParams(params);
    const auto held = p.currentParams();
    auto routes = p.routes();
    routes[3] = kd::Matrix::route(kd::ModSource::macro1, kd::padParam(2, kd::PadField::tune), .5f);
    routes[4] = kd::Matrix::route(kd::ModSource::macro1, kd::padParam(0, kd::PadField::tune), .25f);
    p.setRoutes(routes);

    const int recipe = firstRecipe(p);
    REQUIRE(recipe >= 0);
    const auto& preset = p.presets.all()[static_cast<std::size_t>(recipe)];
    p.presets.load(recipe);
    ready(b);
    const auto now = p.currentParams();
    for (const auto& spec : kd::kParams) {
        CAPTURE(spec.key);
        if (kd::padOf(spec.id) == 2)
            CHECK(now[spec.id] == held[spec.id]);
        else // through the host's 0..1, as a load sets it
            CHECK(std::abs(now[spec.id] - preset.params[spec.id]) <=
                  1e-5f * std::max(1.f, std::abs(preset.params[spec.id])));
    }
    CHECK(p.kit.get().pads[2] == heldPad);
    CHECK(b.padSource(2));
    CHECK(p.kit.get().beat == preset.kit.beat);
    const auto loaded = p.routes();
    const auto reaches = [&](kd::ParamId param) {
        return std::ranges::any_of(loaded, [&](const kd::ModRoute& r) {
            return r.source != kd::ModSource::off && kd::Matrix::destInfo(r.dest).param == param;
        });
    };
    // In its own slot where the kit leaves that free, else in the first free one.
    CHECK(std::ranges::find(loaded, routes[3]) != loaded.end());
    CHECK(reaches(kd::padParam(0, kd::PadField::tune)) ==
          std::ranges::any_of(preset.routes, [&](const kd::ModRoute& r) {
              return r.source != kd::ModSource::off &&
                     kd::Matrix::destInfo(r.dest).param == kd::padParam(0, kd::PadField::tune);
          }));
}

TEST_CASE("Closing while a print renders waits for a block of it, not the whole print", "[timing]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    auto p = std::make_unique<kd::Processor>(fixture.root.getChildFile("cache"));
    p->prepareToPlay(48000, 64);
    auto& b = p->browser();
    b.open(fixture.dir);
    ready(b);
    b.assignPin(0);
    ready(b);
    REQUIRE(b.renderedPad(0).source);
    // So slow a tape plays its region past the print's ten-minute limit.
    auto params = p->currentParams();
    pad(params, kd::PadField::speed) = .0002f;
    p->setParams(params);
    b.askPrint(0);
    REQUIRE(b.print(0) == kd::Browser::Print::working);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    REQUIRE(b.print(0) == kd::Browser::Print::working);
    const auto started = std::chrono::steady_clock::now();
    p.reset();
    const std::chrono::duration<double> took = std::chrono::steady_clock::now() - started;
    CHECK(took.count() < .25);
}

TEST_CASE("Kindred recalls MPE and routes pedal, lift, bend, CC74 and pressure to the playing member", "[mpe]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    kd::Processor p;
    REQUIRE(p.supportsMPE());
    REQUIRE_FALSE(p.mpe.on());
    p.mpe.set(true);
    juce::MemoryBlock saved;
    p.getStateInformation(saved);
    kd::Processor recalled;
    recalled.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK(recalled.mpe.on());
    p.prepareToPlay(48000, 1024);
    auto params = p.currentParams();
    params[kd::ParamId::matchHits] = 0;
    for (int i : {0, 1}) {
        params[kd::padParam(i, kd::PadField::mode)] = static_cast<float>(kd::PadMode::loop);
        params[kd::padParam(i, kd::PadField::pan)] = i ? 1.f : -1.f;
        params[kd::padParam(i, kd::PadField::release)] = 30;
        params[kd::padParam(i, kd::PadField::fade)] = 0;
    }
    p.setParams(params);
    std::vector<float> tone(4800);
    for (std::size_t i = 0; i < tone.size(); ++i)
        tone[i] = .14f * std::sin(static_cast<float>(i) * .130899694f);
    std::array<kd::Audition, kd::kPads> clips{};
    clips[0] = clips[1] = {tone, {}, 48000};
    REQUIRE(p.sampler.publish(p.sampler.request(), clips, kd::defaultLabels()));
    p.sampler.controls({});
    p.setRoutes({});
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> block(2, 1024);
    const auto play = [&] {
        p.processBlock(block, midi);
        CHECK(midi.isEmpty());
    };
    using M = juce::MidiMessage;
    midi.addEvent(M::noteOn(2, 36, .7f), 0);
    midi.addEvent(M::noteOn(3, 38, .7f), 0);
    midi.addEvent(M::channelPressureChange(2, 127), 512);
    midi.addEvent(M::controllerEvent(2, 74, 0), 512);
    play();
    REQUIRE(block.getMagnitude(1, 0, 512) > .01f);
    CHECK(std::equal(block.getReadPointer(0), block.getReadPointer(0) + 512, block.getReadPointer(1)));
    CHECK_FALSE(
        std::equal(block.getReadPointer(0) + 768, block.getReadPointer(0) + 1024, block.getReadPointer(1) + 768));
    midi.addEvent(M::controllerEvent(2, 121, 0), 0);
    midi.addEvent(M::pitchWheel(2, 10240), 0);
    play();
    play();
    const auto cycles = [&](int ch) {
        const auto* x = block.getReadPointer(ch);
        int count = 0;
        for (int i = 1; i < 1024; ++i)
            if (x[i - 1] < 0 && x[i] >= 0)
                ++count;
        return count;
    };
    CHECK(std::abs(cycles(0) - 43) <= 1);
    CHECK(std::abs(cycles(1) - 21) <= 1);
    midi.addEvent(M::controllerEvent(1, 64, 127), 0);
    midi.addEvent(M::noteOff(2, 36, 1.f), 1);
    midi.addEvent(M::noteOff(2, 38), 1);
    play();
    CHECK(block.getMagnitude(0, 800, 224) > .01f);
    midi.addEvent(M::controllerEvent(1, 64, 0), 0);
    play();
    CHECK(block.getMagnitude(0, 600, 424) == 0);
    CHECK(block.getMagnitude(1, 600, 424) > .01f);
    midi.addEvent(M::allNotesOff(3), 0);
    play();
    CHECK(block.getMagnitude(1, 600, 424) == 0);
}

TEST_CASE("Kindred exposes stereo multi-output buses, validates layouts, routes sparsely, and clears on bypass",
          "[multiout]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    kd::Processor p;
    REQUIRE(p.getBusCount(false) == kd::kOutputCount);
    CHECK(p.getBus(false, 0)->getName() == "Output");
    CHECK(p.getBus(false, 0)->getDefaultLayout() == juce::AudioChannelSet::stereo());
    for (int pad = 0; pad < kd::kPadCount; ++pad) {
        const auto* bus = p.getBus(false, pad + 1);
        REQUIRE(bus != nullptr);
        CHECK(bus->getName() == hba::host::toJuce(kd::kPadNames[static_cast<std::size_t>(pad)]));
        CHECK(bus->getDefaultLayout() == juce::AudioChannelSet::stereo());
    }

    auto makeLayout = [&p](juce::AudioChannelSet mainOut, std::initializer_list<int> activeAux) {
        auto layout = p.getBusesLayout();
        layout.outputBuses.set(0, mainOut);
        for (int b = 1; b < kd::kOutputCount; ++b)
            layout.outputBuses.set(b, juce::AudioChannelSet::disabled());
        for (const int b : activeAux)
            layout.outputBuses.set(b, juce::AudioChannelSet::stereo());
        return layout;
    };

    CHECK(p.checkBusesLayoutSupported(makeLayout(juce::AudioChannelSet::stereo(), {1, 2, 3, 4, 5, 6, 7, 8, 9})));
    CHECK(p.checkBusesLayoutSupported(makeLayout(juce::AudioChannelSet::stereo(), {})));
    CHECK(p.checkBusesLayoutSupported(makeLayout(juce::AudioChannelSet::stereo(), {4})));

    auto monoAux = makeLayout(juce::AudioChannelSet::stereo(), {});
    monoAux.outputBuses.set(1, juce::AudioChannelSet::mono());
    CHECK_FALSE(p.checkBusesLayoutSupported(monoAux));
    CHECK_FALSE(p.checkBusesLayoutSupported(makeLayout(juce::AudioChannelSet::mono(), {})));
    CHECK_FALSE(p.checkBusesLayoutSupported(makeLayout(juce::AudioChannelSet::quadraphonic(), {})));

    std::vector<float> wave(4800, 0.5f);
    std::array<kd::Audition, kd::kPads> sources{};
    sources[0] = {wave, {}, 48000, 1};
    sources[1] = {wave, {}, 48000, 1};
    sources[3] = {wave, {}, 48000, 1};
    REQUIRE(p.setBusesLayout(makeLayout(juce::AudioChannelSet::stereo(), {1, 2, 3, 4, 5, 6, 7, 8, 9})));
    p.prepareToPlay(48000, 256);
    REQUIRE(p.sampler.publish(p.sampler.request(), sources, kd::defaultLabels()));
    p.sampler.controls(kd::Beat{});
    auto params = p.currentParams();
    params[kd::ParamId::level] = 0;
    params[kd::ParamId::matchHits] = 0;
    params[kd::padParam(0, kd::PadField::output)] = 1; // Kick -> aux 1
    params[kd::padParam(1, kd::PadField::output)] = 2; // Snare -> aux 2
    p.setParams(params);

    juce::AudioBuffer<float> full(p.getTotalNumOutputChannels(), 256);
    for (int ch = 0; ch < full.getNumChannels(); ++ch)
        std::fill_n(full.getWritePointer(ch), 256, 1.0f);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, kd::kPadNotes[0], 1.f), 64);
    midi.addEvent(juce::MidiMessage::noteOn(1, kd::kPadNotes[1], 1.f), 128);
    p.processBlock(full, midi);
    CHECK(p.getBusBuffer(full, false, 0).getMagnitude(0, 256) == 0.f);
    CHECK(p.getBusBuffer(full, false, 1).getMagnitude(0, 64) == 0.f);
    CHECK(p.getBusBuffer(full, false, 1).getMagnitude(64, 192) > 0.1f);
    CHECK(p.getBusBuffer(full, false, 2).getMagnitude(0, 128) == 0.f);
    CHECK(p.getBusBuffer(full, false, 2).getMagnitude(128, 128) > 0.1f);
    for (int b = 3; b < kd::kOutputCount; ++b)
        CHECK(p.getBusBuffer(full, false, b).getMagnitude(0, 256) == 0.f);

    // Bypass clears every enabled output bus.
    for (int ch = 0; ch < full.getNumChannels(); ++ch)
        std::fill_n(full.getWritePointer(ch), 256, 0.5f);
    p.processBlockBypassed(full, midi);
    for (int b = 0; b < kd::kOutputCount; ++b)
        CHECK(p.getBusBuffer(full, false, b).getMagnitude(0, 256) == 0.f);

    // Sparse aux: only Main (0) and Closed hat (4) enabled. Kick routed to disabled aux 1 falls back to Main;
    // Closed hat routed to enabled aux 4 renders on aux 4 (buffer channels 2..3).
    REQUIRE(p.setBusesLayout(makeLayout(juce::AudioChannelSet::stereo(), {4})));
    REQUIRE(p.getTotalNumOutputChannels() == 4);
    p.prepareToPlay(48000, 256);
    params[kd::padParam(3, kd::PadField::output)] = 4;
    p.setParams(params);
    juce::AudioBuffer<float> sparse(4, 256);
    sparse.clear();
    midi.clear();
    midi.addEvent(juce::MidiMessage::noteOn(1, kd::kPadNotes[0], 1.f), 0);
    midi.addEvent(juce::MidiMessage::noteOn(1, kd::kPadNotes[3], 1.f), 0);
    p.processBlock(sparse, midi);
    CHECK(p.getBusBuffer(sparse, false, 0).getMagnitude(0, 256) > 0.1f);
    CHECK(p.getBusBuffer(sparse, false, 4).getMagnitude(0, 256) > 0.1f);

    // Browser audition stays on Main even when pad 0 (or pad 3) is routed to an aux bus.
    p.sampler.suspend();
    params[kd::padParam(0, kd::PadField::output)] = 1;
    p.setParams(params);
    REQUIRE(p.engine.publish(p.engine.request(), wave, {}, 48000, 1));
    sparse.clear();
    midi.clear();
    p.processBlock(sparse, midi);
    CHECK(p.getBusBuffer(sparse, false, 0).getMagnitude(0, 256) > 0.1f);
    CHECK(p.getBusBuffer(sparse, false, 4).getMagnitude(0, 256) == 0.f);
    p.engine.stop();

    // State round-trip preserves padNOutput.
    juce::MemoryBlock saved;
    p.getStateInformation(saved);
    kd::Processor recalled;
    recalled.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK(recalled.currentParams().choice(kd::padParam(0, kd::PadField::output)) == 1);
    CHECK(recalled.currentParams().choice(kd::padParam(1, kd::PadField::output)) == 2);
    CHECK(recalled.currentParams().choice(kd::padParam(3, kd::PadField::output)) == 4);
    CHECK(recalled.currentParams().choice(kd::padParam(2, kd::PadField::output)) == 0);
}

TEST_CASE("Loading a kit leaves every pad on the output the session gave it", "[multiout]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    p.prepareToPlay(48000, 128);
    auto params = p.currentParams();
    params[kd::padParam(0, kd::PadField::output)] = 1;
    params[kd::padParam(5, kd::PadField::output)] = 6;
    p.setParams(params);
    const auto routed = [&] {
        const auto now = p.currentParams();
        CHECK(now.choice(kd::padParam(0, kd::PadField::output)) == 1);
        CHECK(now.choice(kd::padParam(5, kd::PadField::output)) == 6);
        CHECK(now.choice(kd::padParam(1, kd::PadField::output)) == 0);
    };
    p.presets.load(3);
    routed();
    // Nor does one that names an output of its own.
    auto& presets = const_cast<std::vector<kd::Preset>&>(p.presets.all()); // the processor's own, not const
    presets[4].params[kd::padParam(0, kd::PadField::output)] = 4;
    presets[4].params[kd::padParam(1, kd::PadField::output)] = 3;
    p.presets.load(4);
    routed();
}

TEST_CASE("Two open copies keep each other's stars, and a damaged list is left as it is", "[favourites]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(juce::Uuid().toString());
    const auto file = root.getChildFile("Starred.json");
    const auto name = [](char c) { return std::string(64, c); };
    const auto sound = [](std::uint8_t byte) {
        kd::Digest d{};
        d.fill(byte);
        return d;
    };
    const auto names = [&] { return hba::core::parseNameList(file.loadFileAsString().toStdString()); };
    // Another process's copy writes the list as this one's does.
    const auto elsewhere = [&](std::vector<std::string> list) {
        REQUIRE(file.replaceWithText(hba::core::serialiseNameList(list)));
    };
    {
        const auto stars = kd::Favourites::at(file);
        const auto kept = [&] { return stars->saved(); };
        stars->set(sound(0xaa), true);
        stars->set(sound(0xbb), true);
        REQUIRE(untilWorkers(kept));
        CHECK(names() == std::vector{name('a'), name('b')});

        // The other copy starred one, took the star off another and kept an entry this version cannot read.
        elsewhere({name('b'), name('c'), "later"});
        const auto shown = stars->revision();
        stars->set(sound(0xdd), true);
        REQUIRE(untilWorkers(kept));
        CHECK(names() == std::vector{name('b'), name('c'), name('d'), std::string("later")});
        CHECK(stars->has(sound(0xcc)));
        CHECK_FALSE(stars->has(sound(0xaa)));
        CHECK(stars->revision() > shown + 1);

        elsewhere({name('b'), name('c'), name('d'), name('e')});
        stars->set(sound(0xbb), false);
        REQUIRE(untilWorkers(kept));
        CHECK(names() == std::vector{name('c'), name('d'), name('e')});

        REQUIRE(file.replaceWithText("[\"" + juce::String(name('c'))));
        stars->set(sound(0xff), true);
        CHECK_FALSE(hba::host::runMessageThreadUntil(kept, .3));
        CHECK(stars->has(sound(0xff)));
        CHECK(file.loadFileAsString() == "[\"" + juce::String(name('c')));
        CHECK_FALSE(stars->readable());

        // Closing writes what no earlier attempt could.
        elsewhere({name('c')});
    }
    CHECK(names() == std::vector{name('c'), name('f')});
    root.deleteRecursively();
}

TEST_CASE("Every parameter Kindred 1.0.2 had keeps its place in an Audio Unit host") {
    // What 1.0.2, the last release without the pads' Output, listed: 442 parameters and the eight Route Depths.
    constexpr std::size_t kReleased = 450;
    const juce::ScopedJuceInitialiser_GUI gui;
    const kd::Processor processor;
    const auto order = hba::host::audioUnitOrder(processor);
    REQUIRE(order.size() >= kReleased + 9);
    for (std::size_t i = 0; i < order.size(); ++i) {
        const bool added = order[i].starts_with("pad") && order[i].ends_with("Output");
        INFO(order[i] << " is parameter " << i);
        if (added)
            CHECK(i >= kReleased);
        else if (i >= kReleased)
            CHECK(i >= kReleased + 9);
    }
}

TEST_CASE("Dropping an unreachable file reports the read failure and keeps the pad", "[network]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder f;
    kd::Processor p(f.root.getChildFile("cache"));
    p.prepareToPlay(48000, 64);
    auto& b = p.browser();
    const auto drop = b.assignFile(0, f.dir.getChildFile("Clip 1.wav"));
    REQUIRE(untilWorkers([&] { return b.readyDrop(drop).has_value(); }));
    const auto before = p.kit.get();
    const auto playing = b.renderedPad(0).source;
    REQUIRE(playing);
    const auto lost = b.assignFile(0, f.dir.getChildFile("Offline.wav"));
    REQUIRE(lost);
    REQUIRE(untilWorkers([&] { return b.readyDrop(lost).has_value(); }));
    CHECK(*b.readyDrop(lost) == kd::none);
    CHECK(b.notice().contains("Offline.wav"));
    CHECK(p.kit.get() == before);
    CHECK(b.renderedPad(0).source == playing);
}

TEST_CASE("Reconnecting the samples of a saved kit needs no map or new assignment", "[network]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder f;
    const auto cache = f.root.getChildFile("cache");
    const auto original = f.dir.getChildFile("Clip 1.wav");
    const auto away = f.root.getChildFile("away.wav");
    juce::MemoryBlock saved;
    {
        kd::Processor p(cache);
        p.prepareToPlay(48000, 64);
        auto& b = p.browser();
        for (std::size_t i = 0; i < 3; ++i) {
            const auto ticket =
                b.assignFile(i, f.dir.getChildFile("Clip " + juce::String(static_cast<int>(i)) + ".wav"));
            REQUIRE(untilWorkers([&] { return b.readyDrop(ticket).has_value(); }));
            REQUIRE(*b.readyDrop(ticket) == i);
        }
        b.lockPad(1, true);
        p.getStateInformation(saved);
    }
    REQUIRE(original.moveFileTo(away));
    REQUIRE(f.dir.getChildFile("Clip 2.wav").deleteFile());
    kd::Processor p(cache);
    p.prepareToPlay(48000, 64);
    p.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    auto& b = p.browser();
    kd::PluginModel model(p);
    ready(b);
    const auto working = b.renderedPad(0).source;
    REQUIRE(working);
    REQUIRE_FALSE(b.renderedPad(1).source);
    REQUIRE_FALSE(b.renderedPad(2).source);
    REQUIRE(b.notice().contains("2, 3"));
    CHECK(model.padSound(1).unavailable);
    CHECK(model.padSound(1).name == "Clip 1");
    CHECK(model.padSound(1).locked);
    CHECK_FALSE(model.padSound(0).unavailable);
    CHECK_FALSE(model.padSound(3).unavailable);
    CHECK(model.padSound(3).empty());
    CHECK(model.scan().retry);
    const auto kit = p.kit.get();
    model.dismissNotice();
    CHECK(model.scan().notice.empty());
    CHECK(model.padSound(1).unavailable);
    REQUIRE(away.moveFileTo(original));
    model.retrySamples();
    CHECK(b.kitBusy());
    CHECK(model.padSound(1).loading);
    CHECK_FALSE(model.padSound(0).loading);
    ready(b);
    CHECK(b.renderedPad(0).source == working);
    REQUIRE(b.renderedPad(1).source);
    CHECK_FALSE(model.padSound(1).unavailable);
    CHECK(model.padSound(2).unavailable);
    CHECK(model.scan().retry);
    CHECK(b.notice().contains("Pad 3 is silent"));
    CHECK(p.kit.get() == kit);
    CHECK_FALSE(p.history.canUndo());
    juce::AudioBuffer<float> block(2, 64);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, kd::kPadNotes[1], 1.f), 0);
    p.processBlock(block, midi);
    CHECK(block.getMagnitude(0, 64) > .001f);
}

TEST_CASE("A saved map shows which folders went away and which pads can still play", "[network]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder f;
    const auto cache = f.root.getChildFile("cache");
    const auto other = f.root.getChildFile("other");
    REQUIRE(other.createDirectory().wasOk());
    REQUIRE(f.dir.getChildFile("Clip 0.wav").moveFileTo(other.getChildFile("Here.wav")));
    kd::Processor p(cache);
    p.prepareToPlay(48000, 64);
    auto& b = p.browser();
    kd::PluginModel model(p);
    b.createMap("Mixed", {other, f.dir});
    ready(b);
    REQUIRE(b.library());
    b.assign(0, 1);
    ready(b);
    const auto playing = b.renderedPad(0).source;
    REQUIRE(playing);
    const auto away = f.root.getChildFile("away");
    REQUIRE(f.dir.moveFileTo(away));
    REQUIRE(untilWorkers([&] {
        model.refreshVisuals();
        return model.scan().notice.find("offline") != std::string::npos;
    }));
    REQUIRE(b.renderedPad(0).source == playing);
    CHECK_FALSE(model.padSound(0).unavailable);
    CHECK(model.map().status() == "Partly offline");
    CHECK_FALSE(model.map().offline(0));
    CHECK(model.map().offline(1));
    REQUIRE(model.maps().size() == 1);
    CHECK(model.maps()[0].offline == 1);
    CHECK(model.scan().retry);
    kd::Processor reopened(cache);
    reopened.prepareToPlay(48000, 64);
    auto& copy = reopened.browser();
    copy.openMap(b.session().mapId);
    ready(copy);
    kd::PluginModel cold(reopened);
    REQUIRE(untilWorkers([&] {
        cold.refreshVisuals();
        return cold.map().status() == "Partly offline";
    }));
    CHECK_FALSE(cold.map().offline(0));
    CHECK(cold.map().offline(1));
    copy.assign(0, 1);
    ready(copy);
    CHECK(cold.padSound(0).unavailable);
    CHECK(cold.scan().retry);
    REQUIRE(away.moveFileTo(f.dir));
    const auto revision = b.library()->mapRevision;
    cold.retrySamples();
    ready(copy);
    REQUIRE(copy.renderedPad(0).source);
    CHECK_FALSE(cold.padSound(0).unavailable);
    model.retrySamples();
    REQUIRE(untilWorkers([&] {
        model.refreshVisuals();
        return model.map().status().empty() && model.scan().notice.empty();
    }));
    CHECK(b.library()->mapRevision == revision);
    CHECK_FALSE(model.scan().retry);
    CHECK_FALSE(model.map().offline(1));
    CHECK(b.renderedPad(0).source == playing);
}

TEST_CASE("Opening the browser consumes the pending prepare but a new rate still rebuilds the kit", "[network]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder f;
    kd::Processor p(f.root.getChildFile("cache"));
    p.prepareToPlay(48000, 64);
    auto& b = p.browser();
    const auto revision = b.printRevision();
    hba::host::runMessageThread(.12);
    REQUIRE(b.printRevision() == revision);
    p.prepareToPlay(96000, 64);
    REQUIRE(untilWorkers([&] { return b.printRevision() != revision; }));
}

TEST_CASE("A failed pad from another folder and a missing reference each get their own remedy", "[network]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder f;
    const auto cache = f.root.getChildFile("cache");
    const auto padFile = f.root.getChildFile("Sample.wav");
    REQUIRE(f.dir.getChildFile("Clip 0.wav").moveFileTo(padFile));
    juce::MemoryBlock saved;
    {
        kd::Processor p(cache);
        p.prepareToPlay(48000, 64);
        auto& b = p.browser();
        b.createMap("Drums", {f.dir});
        ready(b);
        const auto ticket = b.assignFile(0, padFile);
        REQUIRE(untilWorkers([&] { return b.readyDrop(ticket).has_value(); }));
        REQUIRE(*b.readyDrop(ticket) == 0);
        kd::Kit kit;
        kit.pads[0] = p.kit.get().pads[0];
        kit.pads[1].sha256 = std::string(64, 'a');
        kit.pads[1].sound = "Lost Snare";
        p.kit.set(kit);
        ready(b);
        p.getStateInformation(saved);
    }
    const auto away = f.root.getChildFile("away.wav");
    REQUIRE(padFile.moveFileTo(away));
    REQUIRE(f.dir.moveFileTo(f.root.getChildFile("unplugged")));
    kd::Processor p(cache);
    p.prepareToPlay(48000, 64);
    p.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    auto& b = p.browser();
    kd::PluginModel model(p);
    ready(b);
    REQUIRE(untilWorkers([&] {
        model.refreshVisuals();
        return model.map().status() == "Offline";
    }));
    CHECK(model.padSound(0).unavailable);
    CHECK(model.padSound(1).missing);
    CHECK_FALSE(b.notice().contains(f.dir.getFullPathName()));
    REQUIRE(away.moveFileTo(padFile));
    model.retrySamples();
    ready(b);
    REQUIRE(b.renderedPad(0).source);
    if (model.scan().retry)
        model.dismissNotice();
    CHECK(b.notice().contains("Lost Snare"));
    b.clearPad(1);
    CHECK(model.padSound(1).empty());
    CHECK_FALSE(b.notice().contains("Lost Snare"));
}
