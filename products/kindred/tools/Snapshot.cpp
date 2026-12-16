// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Stage.h"
#include "SoundList.h"
#include "PadEdit.h"
#include "MapsPanel.h"
#include "Editor.h"
#include <hba/host/message_thread.h>
#include <hba/core/wav.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <chrono>

namespace {
using namespace kd;
using Clock = std::chrono::steady_clock;
void check(bool result, const char* message) {
    if (!result)
        throw std::runtime_error(message);
}

juce::Component* find(juce::Component& root, const juce::String& name) {
    if (root.getComponentID() == name)
        return &root;
    for (auto* child : root.getChildren())
        if (auto* item = find(*child, name))
            return item;
    return nullptr;
}
void shot(juce::AudioProcessorEditor& editor, const juce::File& folder, const juce::String& id) {
    const auto file = folder.getChildFile(id + ".png");
    juce::FileOutputStream out(file);
    check(out.openedOk() && out.setPosition(0) && out.truncate().wasOk(), "Cannot write shot");
    const auto start = Clock::now();
    const auto img = editor.createComponentSnapshot(editor.getLocalBounds(), true, 1.f);
    std::cout << id << " " << img.getWidth() << "x" << img.getHeight() << " "
              << std::chrono::duration<double, std::milli>(Clock::now() - start).count() << " ms" << std::endl;
    check(juce::PNGImageFormat{}.writeImageToStream(img, out), "PNG encode failed");
}

void drive(const juce::File& path, const juce::File& dest, bool demo) {
    check(path.isDirectory(), "Missing sample folder");
    check(dest.createDirectory().wasOk(), "Cannot create output folder");
    const auto start = Clock::now();
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
    Processor p(dest.getChildFile("cache"));
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
    p.prepareToPlay(48000, 128);
    auto& b = p.browser();
    b.open(path);
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditorAndMakeActive());
    editor->setSize(1536, 1024);
    auto* stage = dynamic_cast<ui::Stage*>(find(*editor, "field"));
    check(stage != nullptr, "Missing map");
    check(hba::host::runMessageThreadUntil(
              [&] { return !b.scanning() && !b.ranking() && (stage->ready() || b.notice().isNotEmpty()); }, 60),
          "Library did not finish");
    if (!b.notice().isEmpty())
        std::cerr << b.notice() << std::endl;
    check(b.library() != nullptr, "No sounds");
    auto& sounds = b.library()->sounds;
    std::cout << sounds.size() << " samples, " << b.library()->hits << " cached. Map visible in "
              << std::chrono::duration<double, std::milli>(Clock::now() - start).count() << " ms" << std::endl;
    const auto where = std::find_if(sounds.begin(), sounds.end(),
                                    [](auto& s) { return s.title == "Snare 18" && s.variation == "Dry"; });
    if (where != sounds.end())
        b.pin(static_cast<Id>(where - sounds.begin()), false);
    check(hba::host::runMessageThreadUntil([&] { return !b.ranking() && p.engine.bankGeneration() != 0; }),
          "Bank publication failed");
    hba::host::runMessageThread(.04);
    std::cout << b.sound(b.selected())->details() << std::endl;
    shot(*editor, dest, "map");
    b.view(true);
    hba::host::runMessageThread(.04);
    shot(*editor, dest, "nearby");
    b.playSlot(2);
    juce::AudioBuffer<float> audio(2, 128);
    juce::MidiBuffer midi;
    for (int i = 0; i < 37; ++i)
        p.processBlock(audio, midi);
    hba::host::runMessageThread(.04);
    shot(*editor, dest, "playing");
    b.stop();
    p.processBlock(audio, midi);
    b.view(false);
    b.filter("hat");
    check(hba::host::runMessageThreadUntil([&] { return !b.ranking(); }), "Search failed");
    hba::host::runMessageThread(.04);
    shot(*editor, dest, "filtered");
    b.filter({});
    check(hba::host::runMessageThreadUntil([&] { return !b.ranking(); }), "Clear failed");
    hba::host::runMessageThread(.04);
    editor->setSize(983, 655);
    shot(*editor, dest, "compact");
    b.view(true);
    hba::host::runMessageThread(.04);
    shot(*editor, dest, "compact-nearby");
    b.view(false);
    editor->setSize(1536, 1024);
    hba::host::runMessageThread(.04);
    auto press = [&](juce::String id) {
        auto* c = dynamic_cast<juce::Button*>(find(*editor, id));
        if (!c || !c->isVisible() || !c->isEnabled())
            throw std::runtime_error("Not an active button: " + id.toStdString());
        c->onClick();
        hba::host::runMessageThread(.04);
    };
    auto settle = [&] {
        check(hba::host::runMessageThreadUntil([&] { return !b.ranking() && !b.sorting() && stage->ready(); }),
              "Browser did not settle");
        hba::host::runMessageThread(.05);
    };
    // The legend with one family soloed, then a search and two families together.
    press("familyHats");
    settle();
    shot(*editor, dest, "legend-solo");
    b.families(kAllFamilies);
    b.filter("dry");
    b.families(familyBit(Family::snares) | familyBit(Family::claps));
    settle();
    shot(*editor, dest, "search-family");
    b.families(kAllFamilies);
    b.filter({});
    settle();
    // A few stars, so the map's rings, the legend's count and the Starred page have something to show.
    for (Id i = 1; i <= 4; ++i)
        b.star(b.group()[i], true);
    b.star(b.selected(), true);
    settle();
    const auto hovered = b.group()[3];
    stage->hover(hovered);
    hba::host::runMessageThread(.35);
    shot(*editor, dest, "hover-card");
    stage->hover(none);
    press("railResults");
    b.sort(Sort::name);
    settle();
    shot(*editor, dest, "results-name");
    b.sort(Sort::family);
    settle();
    shot(*editor, dest, "results-family");
    if (auto* list = dynamic_cast<ui::SoundList*>(find(*editor, "soundList"))) {
        const auto began = Clock::now();
        const int frames = 60;
        for (int i = 0; i < frames; ++i) {
            list->box().scrollToEnsureRowIsOnscreen((i * 37) % list->box().getListBoxModel()->getNumRows());
            [[maybe_unused]] const auto img = list->createComponentSnapshot(list->getLocalBounds(), true, 2.f);
        }
        std::cout << "results list: "
                  << std::chrono::duration<double, std::milli>(Clock::now() - began).count() / frames
                  << " ms a scrolled frame at 2x" << std::endl;
    }
    b.sort(Sort::map);
    press("railStarred");
    settle();
    shot(*editor, dest, "starred");
    press("railNearby");
    press("about");
    shot(*editor, dest, "about");
    press("closeAbout");
    press("folder");
    hba::host::runMessageThread(.2);
    shot(*editor, dest, "maps-sheet");
    press("closeMaps");
    settle();
    b.rescan();
    check(hba::host::runMessageThreadUntil([&] { return b.progress().has_value(); }, 5), "Rescan did not start");
    hba::host::runMessageThread(.02);
    shot(*editor, dest, "scanning");
    check(hba::host::runMessageThreadUntil([&] { return !b.scanning(); }, 60), "Rescan did not finish");
    settle();

    press("help");
    shot(*editor, dest, "guide");
    press("dismiss");
    press("info");
    shot(*editor, dest, "detail");
    press("dismiss");
    for (auto mode : {"instrument", "variety"}) {
        const auto pin = b.selected();
        press(mode);
        check(hba::host::runMessageThreadUntil([&] { return !b.ranking(); }), "Mode search failed");
        check(pin == b.selected(), "Pin changed");
        shot(*editor, dest, mode);
    }
    press("attack");
    stage->zoom(2.25f, stage->project(b.selected()));
    hba::host::runMessageThread(.05);
    shot(*editor, dest, "zoom");
    {
        // Paints over two idle seconds, counted by a transparent layer above everything: any repaint reaches it.
        struct Count final : juce::Component {
            int paints = 0;
            void paint(juce::Graphics&) override { ++paints; }
        } count;
        count.setInterceptsMouseClicks(false, false);
        editor->addAndMakeVisible(count);
        count.setBounds(editor->getLocalBounds());
        editor->addToDesktop(juce::ComponentPeer::windowIsTemporary);
        editor->setVisible(true);
        hba::host::runMessageThread(1.);
        count.paints = 0;
        hba::host::runMessageThread(2.);
        std::cout << "idle: " << count.paints << " paints in 2 s" << std::endl;
        b.pin(b.group()[2], false);
        hba::host::runMessageThread(.3);
        std::cout << "after a pin: " << count.paints << " paints" << std::endl;

        editor->removeChildComponent(&count);
        editor->removeFromDesktop();
        editor->setSize(1536, 1024);
        settle();
    }
    press("kit");
    check(hba::host::runMessageThreadUntil([&] { return !b.kitBusy(); }), "Kit did not prepare");
    hba::host::runMessageThread(.05);
    shot(*editor, dest, "kit");
    if (demo) {
        const auto base = b.session().kit;
        std::array<KitState, 9> kits;
        kits[0] = base;
        for (Id i = 1; i < kits.size(); ++i) {
            check(editor->keyPressed(juce::KeyPress('N')), "New kit key missed");
            kits[i] = b.session().kit;
            check(kits[i] != kits[i - 1], "Roll did nothing");
            for (Id j = 0; j < kPads; ++j) {
                const auto& hashes = kits[i].hashes;
                check(hashes[j].isNotEmpty() && std::count(hashes.begin(), hashes.end(), hashes[j]) == 1,
                      "Missing or duplicate starter pad");
                check(hashes[j] != kits[i - 1].hashes[j], "Repeated starter sound");
            }
        }
        for (Id i = kits.size() - 1; i > 0; --i) {
            check(editor->keyPressed(juce::KeyPress('Z', juce::ModifierKeys::commandModifier, 0)),
                  "Undo shortcut missed");
            check(b.session().kit == kits[i - 1], "History mismatch");
        }
        press("redoKit");
        check(b.session().kit == kits[1], "Redo missed the exact roll");
        press("undoKit");
        check(b.session().kit == base, "Lost base kit");
        // Move away during the load. The snare must not interrupt the next edit.
        auto activate = [&](const char* id) {
            auto* button = dynamic_cast<juce::Button*>(find(*editor, id));
            check(button && button->isEnabled() && button->isVisible(), "Missing kit action");
            button->onClick();
        };
        activate("swap2");
        activate("editPad6");
        auto* graph = dynamic_cast<ui::PadEdit*>(find(*editor, "padEditor"));
        check(graph && hba::host::runMessageThreadUntil([&] { return !b.kitBusy() && graph->ready(); }), "No tom view");
        p.processBlock(audio, midi);
        check(p.sampler.position(1) < 0, "Stale swap interrupted the tom");
        press("pads");
        press("undoKit");
        b.stop();
        p.processBlock(audio, midi);
        press("swap2");
        const auto next = b.session().kit;
        check(!b.canRedoKit(), "New choice left a stale redo");
        for (Id i = 0; i < kPads; ++i)
            check((next.hashes[i] != base.hashes[i]) == (i == 1), "Swap changed the wrong pad");
        check(hba::host::runMessageThreadUntil([&] {
                  p.processBlock(audio, midi);
                  return !b.kitBusy() && audio.getMagnitude(0, 128) > 0;
              }),
              "Stopped swap had no audition");
        check(p.sampler.position(1) >= 0, "Swap auditioned a different pad");
        press("undoKit");
        check(b.session().kit == base, "Undo missed single swap");
        shot(*editor, dest, "history");
        auto* pad = find(*editor, "pad2");
        pad->focusGained(juce::Component::focusChangedByTabKey);
        shot(*editor, dest, "keyboard");
        pad->focusLost(juce::Component::focusChangedByTabKey);
        press("redoKit");
        check(b.session().kit == next, "Redo rerolled the pad");
        press("undoKit");
        b.stop();
        p.processBlock(audio, midi);
        std::cout << "Eight rapid kits, exact history, branch and single-pad audition passed" << std::endl;
    }
    press("lock1");
    press("lock2");
    auto prior = b.session().kit.hashes;
    auto* roll = find(*editor, "newKit");
    if (roll && roll->isEnabled()) {
        press("newKit");
        const auto& next = b.session().kit.hashes;
        check(next[0] == prior[0] && next[1] == prior[1] && next != prior, "Roll violated pad locks");
        press("undoKit");
        check(b.session().kit.hashes == prior, "Undo lost kit");
    }
    check(hba::host::runMessageThreadUntil([&] { return !b.kitBusy(); }), "Second kit did not prepare");
    hba::host::runMessageThread(.05);
    auto* snare = dynamic_cast<juce::Button*>(find(*editor, "pad2"));
    check(snare != nullptr, "Missing snare pad");
    snare->setState(juce::Button::buttonDown);
    p.processBlock(audio, midi);
    snare->setState(juce::Button::buttonNormal);
    if (b.padSound(1) != none)
        check(p.sampler.position(1) >= 0, "Snare button missed its trigger");
    if (find(*editor, "kitBeat")->isEnabled()) {
        press("kitBeat");
        for (int i = 0; i < 280; ++i)
            p.processBlock(audio, midi);
        hba::host::runMessageThread(.05);
    }
    shot(*editor, dest, "kit-locked");
    editor->setSize(983, 655);
    shot(*editor, dest, "kit-compact");
    b.stop();
    p.processBlock(audio, midi);
    const auto original = b.session().kit.mix;
    if (b.padSound(1) != none) {
        editor->setSize(1536, 1024);
        auto* edit = dynamic_cast<ui::PadEdit*>(find(*editor, "padEditor"));
        check(edit != nullptr, "No pad editor");
        auto capture = [&](const char* id) {
            hba::host::runMessageThread(.05);
            check(hba::host::runMessageThreadUntil([&] { return !b.kitBusy() && edit->ready(); }), "No waveform print");
            shot(*editor, dest, id);
        };
        auto change = [&](const char* key, double value) {
            auto* param = dynamic_cast<juce::Slider*>(find(*editor, key));
            check(param && param->isEnabled(), "Missing control");
            param->setValue(value, juce::sendNotificationSync);
        };
        press("sample");
        change("Duration", 132);
        capture("stretch");
        change("Loop in", 52);
        change("Loop out", 410);
        change("End", 646);
        press("loop");
        capture("sample");
        if (demo) {
            const auto before = b.session().kit;
            auto event = [&](float x) {
                return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), {x, 280},
                                        juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, edit, edit, {},
                                        {155, 280}, {}, 1, false);
            };
            edit->mouseDown(event(155));
            edit->mouseDrag(event(210));
            edit->mouseDrag(event(255));
            const auto moved = b.session().kit;
            check(moved.mix.pads[1].region.loopIn > before.mix.pads[1].region.loopIn, "Loop did not move");
            shot(*editor, dest, "move-loop");
            edit->mouseUp(event(255));
            press("undoKit");
            check(b.session().kit == before, "Loop drag undo missed");
            press("redoKit");
            check(b.session().kit == moved, "Loop redo missed");
            press("undoKit");
            auto narrow = before.mix;
            auto clip = b.renderedPad(1);
            narrow.pads[1].region.end = narrow.pads[1].region.loopOut = 1;
            narrow.pads[1].region.loopIn = 1 - clip.rate / 1000 / static_cast<double>(clip.frames);
            b.mix(narrow);
            capture("short-loop");
            press("undoKit");
            check(b.session().kit == before, "Short loop undo missed");
        }
        press("waveAttack");
        for (int i = 0; i < 5; ++i)
            press("waveIn");
        capture("sample-frames");
        press("waveFit");
        press("one shot");
        press("envelope");
        change("kitAttack", 3.5);
        change("kitHold", 32);
        change("kitDecay", 187);
        change("kitSustain", 36);
        change("kitRelease", 225);
        capture("envelope");
        press("waveAttack");
        capture("attack-zoom");
        press("waveFit");
        press("multi");
        press("point3");
        press("addPoint");
        change("Level", 24);
        change("Bend", -48);
        press("point4");
        change("Level", 62);
        change("Bend", 39);
        capture("multi");
        press("waveScale");
        capture("linear");
        press("waveScale");
        editor->setSize(983, 655);
        capture("compact-curve");
        press("pads");
        b.mix(original);
        check(hba::host::runMessageThreadUntil([&] { return !b.kitBusy(); }), "Kit did not restore");
    }
    if (!demo)
        return;
    check(b.canRoll() && b.padSound(0) != none && b.padSound(1) != none,
          "Demo needs a kick, snare and alternate sounds");
    // Bounce two bars of each kit, preserving both anchors. Exercise the real processor, including the callback
    // that receives the next bank. No gain changes or additional mixing outside the instrument.
    for (int n = 0; n < 512; ++n)
        p.processBlock(audio, midi);
    std::vector<float> result;
    std::vector<double> times;
    auto render = [&](int frames) {
        while (frames > 0) {
            const int block = std::min(128, frames);
            audio.setSize(2, block, false, false, true);
            const auto at = Clock::now();
            p.processBlock(audio, midi);
            if (block == 128)
                times.push_back(std::chrono::duration<double, std::micro>(Clock::now() - at).count());
            for (int f = 0; f < block; f++)
                for (int c = 0; c < 2; c++) {
                    const auto v = audio.getSample(c, f);
                    check(std::isfinite(v) && std::abs(v) < 1, "Demo clipped or nonfinite");
                    result.push_back(v);
                }
            frames -= block;
        }
    };
    p.sampler.beat(true);
    for (int take = 0; take < 2; take++) {
        if (take) {
            b.roll();
            check(hba::host::runMessageThreadUntil([&] { return !b.kitBusy(); }), "Kit swap failed");
            const auto& second = b.session().kit.hashes;
            check(second[0] == prior[0] && second[1] == prior[1] && second != prior, "Locked anchors changed");
        }
        std::cout << "Kit " << take + 1;
        for (Id i = 0; i < kPads; ++i) {
            const auto* s = b.sound(b.padSound(i));
            check(s != nullptr, "Demo has a missing role");
            std::cout << " / " << s->caption();
        }
        std::cout << std::endl;
        render(240000);
    }
    p.sampler.beat(false);
    render(128);
    std::sort(times.begin(), times.end());
    std::cout << times.size() << " blocks of 128 frames, microseconds p50 " << times[times.size() / 2] << " p99 "
              << times[times.size() * 99 / 100] << " max " << times.back() << std::endl;
    auto out = dest.getChildFile("kit-demo.wav");
    check(!out.exists() && hba::core::writeWavFloat(out.getFullPathName().toStdString(), result, 2, 48000),
          "Cannot create new demo WAV");
    result.clear();
    for (int take = 0; take < 4; ++take) {
        auto mix = original;
        auto& pad = mix.pads[1];
        if (take == 1)
            pad.duration = 1.65f;
        if (take == 2)
            pad.tune = -5.f;
        if (take == 3) {
            pad.duration = 1.65f;
            pad.custom = true;
            pad.shape.count = 6;
            pad.shape.sustain = 4;
            pad.shape.points = {
                {{.2f, 1, 0}, {18, 1, 0}, {45, .07f, -.7f}, {60, .9f, .45f}, {165, .13f, -.55f}, {380, 0, -.7f}}};
        }
        b.mix(mix);
        check(hba::host::runMessageThreadUntil([&] { return !b.kitBusy(); }), "Render failed");
        check(b.renderedPad(1).source != nullptr, "No snare render");
        midi.addEvent(juce::MidiMessage::noteOn(1, 38, 1.f), 0);
        render(96000);
    }
    auto clip = dest.getChildFile("pad-demo.wav");
    check(!clip.exists() && hba::core::writeWavFloat(clip.getFullPathName().toStdString(), result, 2, 48000),
          "Cannot create sample comparison WAV");

    // Drive the same handles as the player while the real processor renders at 48 kHz.
    // One move every 800 samples corresponds to a 60 Hz pointer.
    auto* graph = dynamic_cast<ui::PadEdit*>(find(*editor, "padEditor"));
    check(graph != nullptr, "Missing editing surface");
    auto ready = [&] {
        check(hba::host::runMessageThreadUntil([&] { return !b.kitBusy() && graph->ready(); }), "Edit not ready");
    };
    auto sweep = [&](ui::XY down, ui::XY delta, bool reverse) {
        auto event = [&](ui::XY pos) {
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), pos,
                                    juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, graph, graph, {}, down, {},
                                    1, false);
        };
        graph->mouseDown(event(down));
        for (int frame = 1; frame <= 150; ++frame) {
            float t = static_cast<float>(frame) / 150;
            if (reverse)
                t = 1 - std::abs(2 * t - 1);
            graph->mouseDrag(event(down + delta * t));
            if (frame == 66 && !reverse)
                shot(*editor, dest, "drag");
            render(800);
        }
        graph->mouseUp(event(reverse ? down : down + delta));
    };
    b.mix(original);
    check(hba::host::runMessageThreadUntil([&] { return !b.kitBusy(); }), "Original bank unavailable");
    editor->setSize(1536, 1024);
    press("envelope");
    press("waveAttack");
    ready();
    result.clear();
    sweep({55, 110}, {700, 0}, false);
    check(b.session().kit.mix.pads[1].attack > 39, "Missed attack gesture");
    b.mix(original);
    press("sample");
    press("waveAttack");
    ready();
    sweep({65, 120}, {640, 0}, true);
    check(b.session().kit.mix.pads[1].region.start == 0, "Trim failed to return");
    auto held = original;
    auto& snarePad = held.pads[1];
    snarePad.mode = Mode::loop;
    snarePad.region = {0, 1, .008, .083, 6};
    snarePad.decay = 30;
    b.mix(held);
    press("envelope");
    press("waveAttack");
    ready();
    midi.addEvent(juce::MidiMessage::noteOn(1, 38, 1.f), 0);
    render(128);
    sweep({55 + 882 * .6f, 110}, {0, 250}, true);
    midi.addEvent(juce::MidiMessage::noteOff(1, 38), 0);
    render(12000);
    check(p.sampler.position(1) < 0, "Edit left a hanging loop");
    auto live = dest.getChildFile("live-edits.wav");
    check(!live.exists() && hba::core::writeWavFloat(live.getFullPathName().toStdString(), result, 2, 48000),
          "Cannot create live edit WAV");
    std::cout << "Live edits: 3 gestures, 450 moves, " << result.size() / 2 << " stereo frames" << std::endl;
}
void driveMap(const juce::String& name, const juce::File& dest, int repeats) {
    check(dest.createDirectory().wasOk(), "Cannot create output folder");
    Processor p;
    auto& b = p.browser();
    juce::String id;
    for (const auto& map : b.maps().list())
        if (map.name == name)
            id = map.id;
    check(id.isNotEmpty(), "No saved map by this name");
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditorAndMakeActive());
    editor->setSize(1536, 1024);
    auto* stage = dynamic_cast<ui::Stage*>(find(*editor, "field"));
    check(stage != nullptr, "Missing map");
    auto* first = find(*editor, "listen1");
    check(first != nullptr, "Missing nearby action");
    for (int i = 0; i < repeats; ++i) {
        const auto start = Clock::now();
        auto ms = [&] { return std::chrono::duration<double, std::milli>(Clock::now() - start).count(); };
        b.openMap(id);
        check(hba::host::runMessageThreadUntil([&] { return !b.scanning(); }), "Map loader did not finish");
        const auto loaded = ms();
        check(b.library() && b.library()->mapId == id && b.notice().isEmpty(), "Map open failed");
        check(hba::host::runMessageThreadUntil([&] { return !b.ranking() && stage->ready() && first->isVisible(); }),
              "Field or ranking unavailable");
        const auto art = ms();
        const auto frame = editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.f);
        check(frame.isValid(), "Invalid rendered frame");
        std::cout << "ready " << i << " " << loaded << " " << art << " " << ms() << std::endl;
    }
    shot(*editor, dest, "named");
    stage->zoom(4.f);
    shot(*editor, dest, "detail");
    stage->fit();
    auto press = [&](const char* key) {
        auto* button = dynamic_cast<juce::Button*>(find(*editor, key));
        check(button && button->isVisible() && button->isEnabled(), "Missing maps action");
        button->onClick();
    };
    press("folder");
    check(hba::host::runMessageThreadUntil([&] {
              auto* c = find(*editor, "mapOpen");
              return c && c->isEnabled();
          }),
          "No map selection");
    shot(*editor, dest, "maps");
    press("mapCopy");
    shot(*editor, dest, "draft");
    press("closeMaps");
    if (b.count() >= ui::Plot::adaptiveThreshold) {
        // Keyboard navigation reaches every match, including dots that
        // only become independent pointer targets at higher zoom.
        stage->focusGained(juce::Component::focusChangedByTabKey);
        const auto before = b.selected();
        for (auto key : {juce::KeyPress::rightKey, juce::KeyPress::leftKey}) {
            stage->keyPressed(juce::KeyPress(key));
            if (stage->cursor() != before)
                break;
        }
        const auto target = stage->cursor();
        check(target != none && target != before, "Could not step to a dense-map neighbour");
        const auto point = stage->project(target);
        check(stage->hit(point) == target, "Highlighted sound is not the pointer target");
        const auto mouse = juce::Desktop::getInstance().getMainMouseSource();
        juce::MouseEvent event(mouse, point, juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, stage, stage, {},
                               point, {}, 1, false);
        stage->mouseDown(event);
        stage->mouseUp(event);
        check(b.selected() == target, "Click missed highlighted sound");
        b.clearNotice();
        b.filter("kick");
        check(hba::host::runMessageThreadUntil(
                  [&] { return !b.ranking() && stage->ready() && stage->showing(b.visibility()); }, 10.),
              "Filtered map did not settle");
        shot(*editor, dest, "filtered");
    }
    juce::Image sample(juce::Image::RGB, 994, 330, true);
    juce::Graphics g(sample);
    ui::drawFormation(g, sample.getBounds().toFloat(), {Stage::analyze, 3, 5, "Demo"}, 2.3f, false);
    juce::FileOutputStream frame(dest.getChildFile("formation.png"));
    check(frame.openedOk() && frame.setPosition(0) && frame.truncate().wasOk() &&
              juce::PNGImageFormat{}.writeImageToStream(sample, frame),
          "Cannot render animation frame");
}
} // namespace
int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    try {
        if (argc == 5 && juce::String(argv[1]) == "--map") {
            driveMap(juce::String::fromUTF8(argv[2]), juce::File(juce::String::fromUTF8(argv[3])),
                     juce::String(argv[4]).getIntValue());
            return 0;
        }
        const bool demo = argc == 4 && juce::String(argv[3]) == "--kit-demo";
        check(argc == 3 || demo, "kd-ui-snapshot <library> <output> [--kit-demo]");
        const auto cwd = juce::File::getCurrentWorkingDirectory();
        drive(cwd.getChildFile(juce::String::fromUTF8(argv[1])), cwd.getChildFile(juce::String::fromUTF8(argv[2])),
              demo);
    } catch (const std::exception& e) {
        std::cerr << e.what() << std::endl;
        return 1;
    }
    return 0;
}
