// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Processor.h"
#include <catch2/catch_test_macros.hpp>
#include <memory>

TEST_CASE("PROCESSOR_STATE and PIN_RECALL survive host storage without embedding local audio") {
    const juce::ScopedJuceInitialiser_GUI gui;
    kd::Processor source;
    kd::Session saved;
    saved.location = "/Music/user/Library";
    saved.pin = "Drums/One shot.wav";
    saved.nearby = true;
    SECTION("Original mode") { saved.match = kd::Match::attack; }
    SECTION("Variety") { saved.match = kd::Match::variety; }
    SECTION("Instrument") { saved.match = kd::Match::instrument; }
    saved.zoom = 3.25f;
    saved.x = .37f;
    saved.y = -.22f;
    saved.query = "snare";
    source.setSession(saved);
    juce::MemoryBlock block;
    source.getStateInformation(block);
    REQUIRE(block.getSize() < 4096);
    kd::Processor recalled;
    recalled.setStateInformation(block.getData(), static_cast<int>(block.getSize()));
    CHECK(recalled.session() == saved);
    const char bad[] = "other format";
    recalled.setStateInformation(bad, sizeof(bad));
    CHECK(recalled.session() == saved);
    CHECK_FALSE(recalled.error().isEmpty());
}

#include "Browser.h"
#include <hba/host/message_thread.h>
#include <hba/core/wav.h>
#include <hba/core/preset_json.h>
#include <functional>

namespace {
// Rewrites the kit text inside a saved session.
void editKit(juce::MemoryBlock& bytes, const std::function<void(hba::core::Json&)>& change) {
    auto xml = juce::AudioProcessor::getXmlFromBinary(bytes.getData(), static_cast<int>(bytes.getSize()));
    REQUIRE(xml);
    auto kit = hba::core::Json::parse(xml->getStringAttribute("kit").toStdString(), nullptr, false);
    REQUIRE(kit.is_object());
    change(kit);
    xml->setAttribute("kit", juce::String::fromUTF8(kit.dump().c_str()));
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
} // namespace
TEST_CASE("A MIDI audition starts at the event's frame and clears the incoming notes") {
    const juce::ScopedJuceInitialiser_GUI gui;
    kd::Processor p;
    p.prepareToPlay(48000, 256);
    std::array<float, 256> signal;
    signal.fill(.5f);
    std::array<kd::Audition, 2> sounds;
    sounds[1] = {signal, {}, 48000, 1};
    auto token = p.engine.requestBank();
    REQUIRE(p.engine.publishBank(token, sounds));
    juce::AudioBuffer<float> out(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 37, 1.f), 73);
    p.processBlock(out, midi);
    CHECK(midi.isEmpty());
    CHECK(out.getMagnitude(0, 73) == 0.f);
    CHECK(out.getMagnitude(73, 160) > .1f);
    CHECK(p.engine.playback().slot == 1);
}

TEST_CASE("Every host audition value including Mute survives text round trips") {
    const juce::ScopedJuceInitialiser_GUI gui;
    kd::Processor player;
    const juce::RangedAudioParameter& level = player.level;
    for (int tenth = -600; tenth <= 0; ++tenth) {
        const float db = static_cast<float>(tenth) * .1f;
        const auto text = level.getText(level.convertTo0to1(db), 100);
        CAPTURE(text);
        CHECK(std::abs(level.convertFrom0to1(level.getValueForText(text)) - db) < .001f);
    }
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
        REQUIRE(hba::host::runMessageThreadUntil([&] { return !browser.scanning(); }));
        CHECK_FALSE(browser.library());
        CHECK_FALSE(cache.exists());
        CHECK(browser.notice().containsIgnoreCase("choose"));
        browser.open(fixture.dir);
        REQUIRE(hba::host::runMessageThreadUntil([&] { return browser.library() && !browser.ranking(); }));
        CHECK(browser.session().pin == session.pin);
        CHECK(browser.session().match == session.match);
    }
    kd::Processor recalled(cache);
    recalled.setSession(session);
    auto& browser = recalled.browser();
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !browser.scanning(); }));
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
    REQUIRE(hba::host::runMessageThreadUntil([&] { return b.library() && !b.ranking(); }));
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
    REQUIRE(hba::host::runMessageThreadUntil([&] { return b.library() && !b.ranking(); }));
    auto files = cache.findChildFiles(juce::File::findFiles, false, "*.index");
    REQUIRE(files.size() == 1);
    juce::MemoryBlock bytes;
    REQUIRE(files[0].loadFileAsData(bytes));
    REQUIRE(bytes.getSize() > 500);
    bytes[480] ^= 1;
    REQUIRE(files[0].replaceWithData(bytes.getData(), bytes.getSize()));
    auto old = b.snapshot();
    b.rescan();
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.scanning(); }));
    CHECK(b.library() == old.get());
    REQUIRE(b.canRebuild());
    juce::MemoryBlock again;
    REQUIRE(files[0].loadFileAsData(again));
    CHECK(bytes == again);
    b.rebuild();
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.scanning(); }));
    REQUIRE(b.library() != old.get());
    CHECK_FALSE(b.canRebuild());
    CHECK(b.library()->sounds.size() == 12);
    CHECK(b.library()->hits == 0);
    b.rescan();
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.scanning(); }));
    CHECK(b.library()->hits == 12);
}

TEST_CASE("The host tail covers the last audible frame of a maximum-length audition", "[tail]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    constexpr int rate = 48000;
    constexpr int frames = static_cast<int>(kd::kPreviewSeconds * rate);
    constexpr int block = 333, offset = 127;
    constexpr float floor = 0.00003162278f; // -90 dBFS
    std::vector<float> clip(static_cast<std::size_t>(frames), .4f);
    const std::array<kd::Audition, 1> items{{{clip, {}, rate, 1.f}}};
    kd::Processor p;
    p.prepareToPlay(rate, block);
    REQUIRE(p.engine.publishBank(p.engine.requestBank(), items));
    juce::AudioBuffer<float> audio(2, block);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 36, 1.f), offset);
    int last = -1;
    for (int base = 0; base < frames + offset + rate; base += block) {
        p.processBlock(audio, midi);
        for (int i = 0; i < block; ++i)
            if (std::max(std::abs(audio.getSample(0, i)), std::abs(audio.getSample(1, i))) > floor)
                last = base + i;
    }
    CHECK(last >= offset + frames - rate / 100);
    CHECK(last + 1 - offset <= p.getTailLengthSeconds() * rate);
    CHECK_FALSE(p.engine.playback().playing);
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
    browser.options(true, true);
    browser.resize(1200, 800);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !browser.scanning(); }));
    CHECK(browser.session().highContrast);
    CHECK(browser.session().reduceMotion);
    CHECK(browser.session().width == 1200);
    CHECK(browser.session().height == 800);
    CHECK(browser.session().pin == next.pin);
}

TEST_CASE("A pinned sound plays on its GM pad at the exact MIDI offset and returns with the saved kit") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    const auto cache = fixture.root.getChildFile("cache");
    kd::Processor p(cache);
    p.prepareToPlay(48000, 256);
    auto& b = p.browser();
    b.open(fixture.dir);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.scanning() && !b.ranking(); }));
    b.showKit();
    b.assignPin(0);
    b.lockPad(0);
    const auto initial = b.padSound(0);
    b.roll();
    CHECK(b.padSound(0) == initial);
    auto params = b.session().kit.params;
    pad(params, kd::PadField::hold) = 81;
    pad(params, kd::PadField::mode) = static_cast<float>(kd::PadMode::loop);
    pad(params, kd::PadField::release) = 2;
    pad(params, kd::PadField::pan) = -1;
    pad(params, kd::PadField::tune) = -7;
    b.edit(params, b.session().kit.beat);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.kitBusy(); }));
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
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !copy.scanning() && !copy.kitBusy(); }));
    CHECK(copy.session().kit == b.session().kit);
    check(clone);
    copy.view(false);
    CHECK_FALSE(copy.session().kit.open);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !copy.ranking() && clone.engine.bankGeneration() != 0; }));
    check(clone);
}

TEST_CASE("Standalone Kit history goes both ways, groups a drag and branches") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    using AP = juce::AudioProcessor;
    AP::setTypeOfNextNewPlugin(AP::wrapperType_Standalone);
    kd::Processor p(fixture.root.getChildFile("cache"));
    AP::setTypeOfNextNewPlugin(AP::wrapperType_Undefined);
    p.prepareToPlay(48000, 128);
    auto& b = p.browser();
    b.open(fixture.dir);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.scanning() && !b.ranking(); }));
    b.showKit();
    b.assignPin(0);
    const auto base = b.session().kit;
    b.lockPad(0);
    const auto locked = b.session().kit;
    CHECK_FALSE(b.canAssignPin(2));
    b.assignPin(2);
    CHECK(b.session().kit == locked);
    b.undoKit();
    REQUIRE(b.canAssignPin(2));
    b.assignPin(2);
    CHECK(b.padSound(2) == b.selected());
    CHECK(b.padSound(0) != b.selected());
    b.undoKit();
    CHECK(b.session().kit == base);
    b.lockPad(0);
    auto params = locked.params;
    pad(params, kd::PadField::loop) = .25f;
    b.edit(params, locked.beat);
    pad(params, kd::PadField::end) = .75f;
    b.edit(params, locked.beat, true);
    const auto trimmed = b.session().kit;
    b.undoKit();
    CHECK(b.session().kit == locked);
    b.undoKit();
    CHECK(b.session().kit == base);
    b.redoKit();
    CHECK(b.session().kit == locked);
    REQUIRE(b.canRedoKit());
    // A drag that comes back to where it started leaves no step and keeps what Redo would bring back.
    auto moving = locked.params;
    pad(moving, kd::PadField::pan) = .32f;
    b.edit(moving, locked.beat);
    CHECK_FALSE(b.canRedoKit());
    b.edit(locked.params, locked.beat, true);
    b.finishKitGesture();
    REQUIRE(b.canRedoKit());
    CHECK(b.session().kit == locked);
    b.redoKit();
    CHECK(b.session().kit == trimmed);
    b.undoKit();
    b.lockPad(2);
    CHECK_FALSE(b.canRedoKit());
    auto branched = b.session().kit;
    b.redoKit();
    CHECK(b.session().kit == branched);
    for (int i = 0; i < 70; ++i)
        b.lockPad(3);
    for (int i = 0; i < 70; ++i)
        b.undoKit();
    b.undoKit();
    CHECK(b.session().kit == locked);
    b.rescan();
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.scanning(); }));
    CHECK_FALSE(b.canUndoKit());
    b.redoKit();
    CHECK(b.session().kit == locked);
}

TEST_CASE("Kit edits preserve missing locked references and undo the complete gesture") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    kd::Session original;
    original.location = fixture.dir.getFullPathName();
    original.kit.open = true;
    original.kit.locked[1] = true;
    original.kit.hashes[1] = juce::String::repeatedString("a", 64);
    p.setSession(original);
    auto& b = p.browser();
    b.open(fixture.dir);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.scanning() && !b.ranking(); }));
    REQUIRE(b.library());
    b.assignPin(0);
    CHECK(b.session().kit.hashes[1] == original.kit.hashes[1]);
    b.lockPad(0);
    b.undoKit();
    CHECK_FALSE(b.session().kit.locked[0]);
    CHECK(b.padSound(0) != kd::none);
    b.undoKit();
    CHECK(b.session().kit == original.kit);
}

TEST_CASE("Every kit value survives the host, an unknown one is skipped and a damaged one is refused") {
    const juce::ScopedJuceInitialiser_GUI gui;
    kd::Processor source;
    auto state = source.session();
    auto& p = state.kit.params;
    pad(p, kd::PadField::start) = .125f;
    pad(p, kd::PadField::end) = .875f;
    pad(p, kd::PadField::loop) = .25f;
    pad(p, kd::PadField::stretch) = 1.4f;
    pad(p, kd::PadField::tune) = -3.3f;
    pad(p, kd::PadField::reverse) = 1;
    p[kd::ParamId::swing] = .3f;
    state.kit.beat.chain = kd::Chain::aaab;
    state.kit.beat.patterns[1].steps[2][5] = 99;
    state.kit.labels[7] = 4;
    source.setSession(state);
    juce::MemoryBlock bytes;
    source.getStateInformation(bytes);
    kd::Processor dest;
    dest.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
    CHECK(dest.session() == state);
    auto unknown = bytes;
    editKit(unknown, [](auto& kit) { kit["params"]["padFuture"] = 2; });
    kd::Processor later;
    later.setStateInformation(unknown.getData(), static_cast<int>(unknown.getSize()));
    CHECK(later.error().isEmpty());
    CHECK(later.session() == state);
    editKit(bytes, [](auto& kit) { kit["params"]["pad1Loop"] = "start"; });
    dest.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
    CHECK(dest.error().isNotEmpty());
    CHECK(dest.session() == state);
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
    auto ready = [](kd::Browser& browser) {
        REQUIRE(hba::host::runMessageThreadUntil(
            [&] { return !browser.scanning() && !browser.ranking() && !browser.kitBusy(); }));
        REQUIRE(browser.library());
    };
    b.createMap("Original", {f.dir});
    ready(b);
    const auto first = b.session().mapId;
    REQUIRE(first.isNotEmpty());
    b.showKit();
    b.assignPin(0);
    b.lockPad(0);
    auto params = b.session().kit.params;
    pad(params, kd::PadField::pan) = -.5f;
    b.edit(params, b.session().kit.beat);
    ready(b);
    auto kick = b.renderedPad(0).source;
    REQUIRE(kick);
    p.sampler.beat(true);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> block(2, 64);
    p.processBlock(block, midi);
    REQUIRE(block.getMagnitude(0, 64) > .001f);
    b.createMap("Alternate", {other});
    // This edit occurs during the pending scan and must reach the eventual kit.
    b.lockPad(2);
    const auto before = b.session().kit;
    ready(b);
    REQUIRE(b.library()->sounds.size() == 1);
    CHECK(first != b.session().mapId);
    CHECK(b.session().kitMidi);
    CHECK(b.session().kit == before);
    CHECK(b.canUndoKit());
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
    ready(b);
    const auto mixed = b.session().kit;
    CHECK(mixed.hashes[0] == before.hashes[0]);
    CHECK(mixed.hashes[1] != before.hashes[1]);
    CHECK(b.renderedPad(0).source == kick);
    REQUIRE(b.renderedPad(1).source);
    b.undoKit();
    ready(b);
    CHECK(b.session().kit == before);
    b.redoKit();
    ready(b);
    CHECK(b.session().kit == mixed);
    juce::MemoryBlock bytes;
    p.getStateInformation(bytes);
    kd::Processor clone(cache);
    clone.prepareToPlay(48000, 64);
    clone.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
    auto& copy = clone.browser();
    ready(copy);
    CHECK(copy.session().kit == mixed);
    REQUIRE(copy.renderedPad(0).source);
    REQUIRE(copy.renderedPad(1).source);
    CHECK(copy.renderedPad(0).frames == b.renderedPad(0).frames);
    CHECK(copy.renderedPad(1).frames == b.renderedPad(1).frames);
    midi.addEvent(juce::MidiMessage::noteOn(1, 36, .9f), 0);
    clone.processBlock(block, midi);
    CHECK(block.getMagnitude(0, 64) > .001f);

    b.openMap(first);
    ready(b);
    CHECK(b.padSound(0) != kd::none);
    CHECK(b.padSound(1) == kd::none);
    b.undoKit();
    ready(b);
    CHECK(b.session().kit == before);
    b.redoKit();
    ready(b);
    CHECK(b.session().kit == mixed);
    // Re-pitch a decoded, now foreign hit while its original folder is offline.
    REQUIRE(f.dir.moveFileTo(f.root.getChildFile("disconnected")));
    params = copy.session().kit.params;
    pad(params, kd::PadField::tune) = -3;
    copy.edit(params, copy.session().kit.beat);
    ready(copy);
    REQUIRE(copy.renderedPad(0).source);
    kd::Processor offline(cache);
    offline.prepareToPlay(48000, 64);
    offline.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
    auto& partial = offline.browser();
    ready(partial);
    CHECK(partial.notice().isNotEmpty());
    CHECK_FALSE(partial.renderedPad(0).source);
    CHECK(partial.renderedPad(1).source);
    CHECK(partial.session().kit == mixed);
    REQUIRE(f.root.getChildFile("disconnected").moveFileTo(f.dir));
    partial.rescan();
    ready(partial);
    CHECK(partial.renderedPad(0).source);
    CHECK(partial.renderedPad(1).source);
    SECTION("Removing a map does not remove a saved session's independent kit") {
        b.maps().remove(copy.session().mapId);
        kd::Processor missing(cache);
        missing.prepareToPlay(48000, 64);
        missing.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
        auto& kit = missing.browser();
        REQUIRE(hba::host::runMessageThreadUntil([&] { return !kit.scanning() && !kit.kitBusy(); }));
        CHECK(kit.notice().isNotEmpty());
        CHECK_FALSE(kit.library());
        CHECK(kit.renderedPad(0).source);
        CHECK(kit.renderedPad(1).source);
        CHECK(kit.session().kit == mixed);
        kit.openMap(first);
        ready(kit);
        CHECK(kit.session().kit == mixed);
        return;
    }
    SECTION("Damaged receipt") {
        const auto receipt = b.maps().baseDirectory().getChildFile("pads").getChildFile(mixed.references[0]);
        REQUIRE(receipt.replaceWithText("damaged"));
        kd::Processor damaged(cache);
        damaged.prepareToPlay(48000, 64);
        damaged.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
        auto& safe = damaged.browser();
        ready(safe);
        CHECK(safe.notice().isNotEmpty());
        CHECK_FALSE(safe.padSource(0));
        CHECK_FALSE(safe.renderedPad(0).source);
        CHECK(safe.renderedPad(1).source);
        editKit(bytes, [&](auto& kit) { kit["pads"][0]["reference"] = f.dir.getFullPathName().toStdString(); });
        damaged.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
        CHECK(damaged.error().isNotEmpty());
        CHECK(damaged.session().kit == mixed);
        safe.openMap(first);
        ready(safe);
        REQUIRE(safe.padSource(0));
        CHECK(safe.renderedPad(0).source);
        CHECK(safe.renderedPad(1).source);
        CHECK(safe.session().kit == mixed);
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
    auto& b = p.browser();
    const auto ready = [&] { return !b.scanning() && !b.ranking() && !b.kitBusy(); };
    b.createMap("Pitched", {f.dir});
    REQUIRE(hba::host::runMessageThreadUntil(ready));
    b.lockPad(0);
    b.showKit();
    REQUIRE_FALSE(b.padSource(0));
    b.createMap("Drums", {other});
    REQUIRE(hba::host::runMessageThreadUntil(ready));
    REQUIRE(b.sound(0));
    REQUIRE(b.sound(0)->label() == 0);
    CHECK_FALSE(b.padSource(0));
    CHECK_FALSE(b.canRoll());
    b.lockPad(0);
    CHECK_FALSE(b.canRoll(0));
    REQUIRE(b.canRoll());
    const auto before = b.session().kit;
    b.roll();
    CHECK(b.padSound(0) == 0);
    b.undoKit();
    CHECK(b.session().kit == before);
    b.redoKit();
    CHECK(b.padSound(0) == 0);
}

TEST_CASE("Level matching is a live undoable choice that the session keeps") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder fixture;
    kd::Processor p(fixture.root.getChildFile("cache"));
    p.prepareToPlay(48000, 64);
    auto& b = p.browser();
    b.open(fixture.dir);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.scanning() && !b.ranking(); }));
    b.showKit();
    b.assignPin(0);
    b.lockPad(0);
    auto params = b.session().kit.params;
    pad(params, kd::PadField::level) = -4.3f;
    pad(params, kd::PadField::pan) = -.23f;
    params[kd::ParamId::bodyLevel] = -2.8f;
    b.edit(params, b.session().kit.beat);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.kitBusy(); }));
    const auto prior = b.session().kit;
    const auto source = b.renderedPad(0).source;
    REQUIRE(source);
    REQUIRE(prior.params.on(kd::ParamId::matchHits));
    auto plain = prior.params;
    plain[kd::ParamId::matchHits] = 0;
    b.edit(plain, prior.beat);
    auto expected = prior;
    expected.params = plain;
    CHECK(b.session().kit == expected);
    CHECK_FALSE(b.kitBusy());
    CHECK(b.renderedPad(0).source == source);
    CHECK_FALSE(p.played().on(kd::ParamId::matchHits));
    b.undoKit();
    CHECK(b.session().kit == prior);
    CHECK(p.played().on(kd::ParamId::matchHits));
    b.redoKit();
    CHECK(b.session().kit == expected);
    juce::MemoryBlock block;
    p.getStateInformation(block);
    kd::Processor copy;
    copy.setStateInformation(block.getData(), static_cast<int>(block.getSize()));
    CHECK(copy.session().kit == expected);
    CHECK(copy.played() == expected.params);
}

TEST_CASE("Host restarts keep both MIDI banks and offline bounces exclude audition commands") {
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
    for (bool kit : {true, false}) {
        CAPTURE(kit);
        auto session = p.session();
        session.kitMidi = kit;
        p.setSession(session);
        p.setNonRealtime(false);
        p.sampler.beat(true);
        p.sampler.preview(0, true);
        REQUIRE(p.engine.triggerSlot(p.engine.bankGeneration(), 0));
        REQUIRE(render() > .01f);
        p.setNonRealtime(true);
        p.sampler.preview(0, true);
        REQUIRE(p.engine.triggerSlot(p.engine.bankGeneration(), 0));
        CHECK(render() == 0);
        CHECK_FALSE(p.sampler.running());
        REQUIRE(p.engine.publish(p.engine.request(), wave, {}, 48000, 1));
        CHECK(render() == 0);
        p.releaseResources();
        p.prepareToPlay(48000, 128);
        midi.addEvent(juce::MidiMessage::noteOn(1, 36, 1.f), 37);
        REQUIRE(render() > .01f);
        CHECK(audio.getMagnitude(0, 37) == 0);
        CHECK(render() > .01f);
        p.releaseResources();
        p.prepareToPlay(48000, 128);
    }
}

TEST_CASE("A refreshed map and an earlier saved kit follow a renamed hit by content") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Folder f;
    auto cache = f.root.getChildFile("cache");
    kd::Processor p(cache);
    p.prepareToPlay(48000, 128);
    auto& b = p.browser();
    auto ready = [](kd::Browser& browser) {
        REQUIRE(hba::host::runMessageThreadUntil(
            [&] { return browser.library() && !browser.scanning() && !browser.ranking() && !browser.kitBusy(); }));
    };
    b.createMap("Rename", {f.dir});
    ready(b);
    b.showKit();
    b.assignPin(0);
    ready(b);
    REQUIRE(b.padSource(0));
    const auto name = f.dir.getChildFile("Moved.wav");
    juce::MemoryBlock before;
    p.getStateInformation(before);
    REQUIRE(b.padSource(0)->path.moveFileTo(name));
    b.refreshMap(b.session().mapId);
    ready(b);
    REQUIRE(b.padSource(0));
    CHECK(b.padSource(0)->path == name);
    kd::Processor restored(cache);
    restored.prepareToPlay(48000, 128);
    restored.setStateInformation(before.getData(), static_cast<int>(before.getSize()));
    auto& copy = restored.browser();
    ready(copy);
    REQUIRE(copy.padSource(0));
    CHECK(copy.padSource(0)->path == name);
    CHECK(copy.renderedPad(0).source);
}

TEST_CASE("Nearby MIDI changes dirty the host session but resizing does not") {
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
    s.width = 1200;
    p.setSession(s);
    CHECK(listener.changes == 0);
    s.pin = "new hit";
    p.setSession(s);
    s.query = "rim";
    p.setSession(s);
    s.match = kd::Match::attack;
    p.setSession(s);
    CHECK(listener.changes == 3);
    p.removeListener(&listener);
}
