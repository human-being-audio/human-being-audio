// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tests/Find.h"
#include "tests/Paid.h"
#include <hba/core/test/environment.h>
#include "Compose.h"
#include "Preview.h"
#include <hba/core/wav.h>
#include "Provider.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <nlohmann/json.hpp>
#include <chrono>
#include <iostream>
#include <fstream>
#include <filesystem>

namespace {
using namespace afterbar;
using Json = nlohmann::json;
Clip reference(int lane, int bars) {
    Clip c{{120, 4, 4}, bars};
    c.drums = lane == 0;
    for (int bar = 0; bar < bars; ++bar) {
        int base = bar * 3840;
        int root = std::array{36, 32, 39, 34}[size_t(bar % 4)];
        auto add = [&](int time, int pitch, int len, int vel) { c.notes.push_back({base + time, pitch, len, vel}); };
        switch (lane) {
        case 0:
            for (int j = 0; j < 8; ++j) {
                if (j == 0 || j == 5)
                    add(j * 480, 36, 184, 110);
                if (j == 2 || j == 6)
                    add(j * 480, 38, 180, 115);
                add(j * 480 + (j % 2 ? 27 : 0), 42, 94, 70 + j * 4);
            }
            break;
        case 1:
            add(0, root, 676, 112);
            add(737, root + 7, 180, 87);
            add(1443, root, 424, 94);
            add(2382, root + 12, 286, 109);
            add(3131, root + 7, 484, 84);
            break;
        case 2:
            for (int i : {0, 1920})
                for (int p : {0, bar == 0 ? 3 : 4, 7})
                    add(i, root + 24 + p, 1620, 92);
            break;
        case 3:
            for (int j = 0; j < 8; ++j)
                add(j * 480 + (j % 2 ? 32 : 0), root + 24 + std::array{12, 15, 19, 17, 15, 12, 10, 7}[size_t(j)], 330,
                    84 + j * 4);
            break;
        }
    }
    return c;
}

Clip asAudio(const Clip& midi) {
    Clip c{midi.grid, midi.bars, {}, std::vector<float>(size_t(midi.bars * 48000)), 24000};
    unsigned seed = 59;
    for (auto n : midi.notes) {
        double hz = 440. * std::exp2((n.pitch - 69) / 12.);
        int start = int(std::lround(n.tick * 12.5)), frames = int(std::lround(n.length * 12.5));
        for (int j = 0; j < frames && start + j < int(c.audio.size()); ++j) {
            const double t = j / 24000.;
            seed = seed * 1664525u + 1013904223u;
            double noise = double(seed >> 8) / 8388608. - 1.;
            const double phase = 6.283185307179586 * t * hz;
            double tone = std::sin(phase) + .17 * std::sin(2 * phase);
            if (midi.drums)
                tone = n.pitch == 36   ? std::sin(6.283185307179586 * (55 * t + 2 * (1 - std::exp(-60 * t))))
                       : n.pitch == 38 ? noise + 0.5 * std::sin(1200 * t)
                                       : noise;
            c.audio[size_t(start + j)] +=
                float(tone * (n.velocity / 127.) * 0.29 * std::exp(-t * (midi.drums ? 30 : 2)) *
                      std::min(1., (frames - j) / 120.));
        }
    }
    return c;
}

void report(const Clip& truth, const Clip& data) {
    std::vector<bool> used(data.notes.size());
    int found = 0, exact = 0;
    double onset = 0, duration = 0, velocity = 0;
    for (auto n : truth.notes) {
        int best = -1, diff = 97;
        for (int i = 0; i < int(data.notes.size()); ++i) {
            const auto& value = data.notes[size_t(i)];
            int distance = std::abs(value.tick - n.tick);
            if (!used[size_t(i)] && n.pitch == value.pitch && distance < diff) {
                diff = distance;
                best = i;
            }
        }
        if (best < 0)
            continue;
        used[size_t(best)] = true;
        ++found;
        if (!diff)
            ++exact;
        onset += diff;
        duration += std::abs(data.notes[size_t(best)].length - n.length);
        velocity += std::abs(data.notes[size_t(best)].velocity - n.velocity);
    }
    std::cout << " match " << found << "/" << truth.notes.size() << " expected, " << data.notes.size()
              << " returned, exact " << exact;
    if (found)
        std::cout << " MAE ticks " << onset / found << ", duration " << duration / found << ", velocity "
                  << velocity / found;
}

TEST_CASE("Measure four aligned stems, per-track substitution and transcription against an authored score", "[.band]") {
    const auto key = afterbar::test::paidKey();
    REQUIRE(key);
    auto folder =
        std::filesystem::path("trial-" + std::to_string(std::chrono::system_clock::now().time_since_epoch().count()));
    std::filesystem::create_directory(folder);
    Song s;
    s.grid = {120, 4, 4};
    s.bars = 2;
    const auto run = [&](std::string name, bool all) {
        auto p = proposal(s, all);
        Invoice bill;
        auto start = std::chrono::steady_clock::now();
        std::cout << name << " forecast " << forecast(s, all, true) << std::endl;
        try {
            auto finished = compose(s, p, true, bill, [&](auto& body) {
                auto reply = post(*key, body, {});
                auto json = Json::parse(reply);
                std::ofstream(folder / (name + "-" + std::to_string(bill.calls.size()) + ".json"))
                    << Json{{"usage", json.at("usage")}, {"output", json.at("output")}}.dump();
                return reply;
            });
            auto write = [&](std::string file, const Bytes& bytes) {
                std::ofstream out(folder / file, std::ios::binary);
                out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
                REQUIRE(out.good());
            };
            write(name + ".afterbar", saveSong(finished));
            if (all) {
                write(name + "-band.mid", bandMidi(finished));
                Preview preview;
                preview.start(timeline(finished, s.mode == Mode::continuation ? Listen::song : Listen::mix), 48000);
                std::vector<float> audio(size_t(s.bars * 96000 * (s.mode == Mode::continuation ? 2 : 1)));
                preview.mix(audio.data(), nullptr, int(audio.size()), 48000);
                REQUIRE(hba::core::writeWavFloat((folder / (name + ".wav")).string(), audio, 1, 48000));
            }
            for (int i = 0; i < 4; ++i) {
                if (std::find(p.targets.begin(), p.targets.end(), i) == p.targets.end()) {
                    CHECK(finished.lanes[size_t(i)].selected() == s.lanes[size_t(i)].selected());
                    continue;
                }
                auto clip = finished.lanes[size_t(i)].selected();
                REQUIRE(clip);
                CHECK(clip->bars == p.bars);
                CHECK(readMidi(midiFile(*clip), {}).notes == clip->notes);
                std::cout << "  " << finished.lanes[size_t(i)].name << " " << clip->notes.size() << " notes";
                if (s.mode == Mode::transcribe)
                    report(reference(i, s.bars), *clip);
                std::cout << std::endl;
                auto bytes = midiFile(*clip, finished.lanes[size_t(i)].channel);
                std::ofstream out(folder / (name + "-" + std::to_string(i) + ".mid"), std::ios::binary);
                out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
            }
        } catch (const std::exception& e) {
            std::cout << "  REJECTED " << e.what() << std::endl;
            CHECK(false);
        }
        for (auto u : bill.calls)
            std::cout << "  tokens " << u.input << "/" << u.output << " read " << u.read << " write " << u.written
                      << std::endl;
        std::cout << "  USD " << bill.total() << " seconds "
                  << std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() << " "
                  << bill.warning << std::endl;
    };
    for (int i = 0; i < 4; ++i)
        s.lanes[size_t(i)].a = std::make_shared<Clip>(asAudio(reference(i, 2)));
    s.mode = Mode::replace;
    s.brief = "Substitute an idiomatic line that interlocks with the existing band. Keep the two-bar harmony.";
    SECTION("replace") {
        for (int i : {1, 2, 3, 0}) {
            s.focus = i;
            run("replace" + std::to_string(i), false);
        }
    }
    SECTION("transcribe") {
        s.mode = Mode::transcribe;
        s.brief = "Recover the original performance.";
        run("transcribe", true);
    }
    SECTION("band") {
        s.mode = Mode::continuation;
        s.brief = "Develop this groove as a full four-track band.";
        run("continue", true);
    }
    SECTION("cache") {
        for (int i = 0; i < 4; ++i)
            s.lanes[size_t(i)].a = std::make_shared<Clip>(reference(i, 8));
        for (int i : {1, 3}) {
            s.focus = i;
            run("cache" + std::to_string(i), false);
        }
    }
}
} // namespace

TEST_CASE("Polyphonic analysis resolves simultaneous peaks without adding the harmonic") {
    Song song;
    song.mode = Mode::transcribe;
    song.focus = 2;
    song.lane().a = std::make_shared<Clip>(asAudio(reference(2, 2)));
    auto prompt = proposal(song, false).body;
    CHECK(prompt.find(",60,63,67]") != std::string::npos);
    CHECK(prompt.find(",56,60,63]") != std::string::npos);
    auto info = Json::parse(prompt)["input"][0]["content"][0]["text"].get<std::string>();
    auto hits = Json::parse(info.substr(info.find("[[")));
    CHECK(hits.size() == 4);
    CHECK(hits.at(0).size() == 4);
}

TEST_CASE("Compare identical drum MIDI with no sound, a dry kit and a ringing kit", "[.print-live]") {
    const auto key = afterbar::test::paidKey();
    REQUIRE(key);
    const int condition = GENERATE(0, 1, 2);
    Song s;
    s.focus = 0;
    s.bars = 1;
    auto midi = reference(0, 2);
    s.lane().a = std::make_shared<Clip>(midi);
    s.brief = "Keep the pocket and vary the hats to fit the instrument. In the idea, describe the audible decay and "
              "how it informed your choice. Do not assume a sound if no audio was given.";
    auto folder = std::filesystem::path("print-" + std::to_string(condition));
    std::filesystem::create_directories(folder);
    if (condition) {
        auto sound = asAudio(midi);
        if (condition == 2) {
            for (auto n : midi.notes) {
                int frame = int(std::round(n.tick * 12.5));
                double hz = n.pitch == 42 ? 3483. : n.pitch == 38 ? 257. : 76.;
                for (int i = frame; i < std::min(frame + 24000, int(sound.audio.size())); ++i) {
                    double t = (i - frame) / 24000.;
                    sound.audio[size_t(i)] += .12f * float(std::sin(6.283185307179586 * hz * t) * std::exp(-4 * t));
                }
            }
        }
        REQUIRE(hba::core::writeWavFloat((folder / "input.wav").string(), sound.audio, 1, 24000));
        s.lane().setSound(std::make_shared<Clip>(sound), SoundUse::last);
    }
    auto p = proposal(s, false);
    Invoice bill;
    auto result = compose(s, p, false, bill, [&](auto& body) { return post(*key, body, {}); });
    auto& t = result.lane().takes.back();
    std::cout << condition << " seconds " << p.seconds << " notes " << t.clip->notes.size() << " hat hits "
              << std::count_if(t.clip->notes.begin(), t.clip->notes.end(),
                               [](Note n) { return n.pitch == 42 || n.pitch == 46; })
              << " estimate " << forecast(s, false, false) << " actual " << bill.total() << " idea " << t.idea
              << std::endl;
    auto write = [&](const char* name, const Bytes& bytes) {
        std::ofstream out(folder / name, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
        REQUIRE(out.good());
    };
    write("result.afterbar", saveSong(result));
    write("result.mid", laneMidi(result.lane(), *t.clip));
}

TEST_CASE("Test exact microtiming transfer on a fast asymmetric two-bar riff", "[.riff]") {
    const auto key = afterbar::test::paidKey();
    REQUIRE(key);
    Song s;
    s.bars = 2;
    s.grid = {181, 7, 8};
    Clip c{s.grid, s.bars};
    for (int j = 0; j < 56; ++j) {
        int t = 120 * j + (j % 2 ? 11 : 0) + (j * 7) % 9;
        int n = 45 + std::array{0, 7, 10, 3, 5, 12, 7, 3}[size_t(j % 8)];
        c.notes.push_back({t, n, 72 + j % 17, 65 + j % 38});
    }
    s.lane().a = std::make_shared<Clip>(c);
    s.brief = "Repeat those exact two bars transposed UP two semitones. Retain every microtiming offset, length and "
              "velocity. No additions.";
    Invoice bill;
    auto result = compose(s, proposal(s, false), true, bill, [&](auto& body) { return post(*key, body, {}); });
    const auto& performance = *result.lane().selected();
    const auto& notes = performance.notes;
    for (auto& n : c.notes)
        n.pitch += 2;
    int exact = 0;
    for (auto& n : c.notes)
        if (performance.findNote(n) != notes.end())
            ++exact;
    std::cout << "Exact pitch, onset, length and velocity: " << exact << "/56; returned " << notes.size() << "; cost "
              << bill.total() << " USD" << std::endl;
    REQUIRE(readMidi(midiFile(*result.lane().selected()), {}).notes == notes);
    CHECK(c.notes == notes);
}

TEST_CASE("Reopen a packaged collection, round-trip all sessions and read every MIDI part", "[.examples]") {
    const auto root = hba::core::test::environment("AFTERBAR_EXAMPLES");
    REQUIRE(root);
    int sessions = 0, files = 0;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(*root)) {
        const auto path = entry.path();
        if (path.extension() != ".afterbar" && path.extension() != ".mid")
            continue;
        if (path.filename().string().starts_with("._"))
            continue;
        INFO(path.string());
        std::ifstream in(path, std::ios::binary);
        REQUIRE(in.good());
        Bytes bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        if (path.extension() == ".afterbar") {
            auto s = readSong(bytes);
            CHECK(saveSong(s) == bytes);
            Preview player;
            if (s.mode == Mode::extract && s.lane().mixReference) {
                REQUIRE(s.lane().mute);
                REQUIRE(s.lane().selected());
                REQUIRE_FALSE(s.lane().selected()->audio.empty());
                CHECK_FALSE(route(s, false).targets.empty());
                CHECK(route(s, false).issue.empty());
                player.start(timeline(s, Listen::clip), 48000);
            } else {
                player.start(timeline(s, Listen::mix), 48000);
            }
            ++sessions;
        } else {
            CHECK_FALSE(splitMidi(bytes, {}).empty());
            ++files;
        }
    }
    std::cout << sessions << " projects, " << files << " MIDI files" << std::endl;
    CHECK(sessions > 0);
    CHECK(files > 0);
}

TEST_CASE("Measure a stereo master, the new bass workflow and an odd-meter band", "[.complex]") {
    const auto key = afterbar::test::paidKey();
    REQUIRE(key);
    auto dir = std::filesystem::path("ensemble-" +
                                     std::to_string(std::chrono::system_clock::now().time_since_epoch().count()));
    std::filesystem::create_directory(dir);
    std::cout << dir << std::endl;
    auto write = [&](std::string name, const Bytes& bytes) {
        std::ofstream f(dir / name, std::ios::binary);
        f.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
        REQUIRE(f.good());
    };
    auto run = [&](Song s, bool band, std::string name) {
        auto p = proposal(s, band);
        Invoice bill;
        std::cout << name << " cold estimate " << forecast(s, band, true) << std::endl;
        try {
            auto out = compose(s, p, true, bill, [&](const auto& request) { return post(*key, request, {}); });
            write(name + ".afterbar", saveSong(out));
            write(name + ".mid", bandMidi(out));
            auto path =
                timeline(out, s.mode == Mode::continuation ? (band ? Listen::song : Listen::context) : Listen::mix);
            int length = 0;
            for (auto& item : path)
                length = std::max(length, item.offset + item.clip->ticks());
            Preview preview;
            preview.start(path, 48000);
            std::vector<float> audio(size_t(std::lround(length * 48000. * 60 / (resolution * p.grid.bpm))));
            preview.mix(audio.data(), nullptr, int(audio.size()), 48000);
            REQUIRE(hba::core::writeWavFloat((dir / (name + ".wav")).string(), audio, 1, 48000));
            for (int i : p.targets) {
                auto& l = out.lanes[size_t(i)];
                INFO(l.name << " " << bill.warning);
                REQUIRE(l.selected());
                auto& clip = *l.selected();
                CHECK(clip.bars == p.bars);
                CHECK(readMidi(midiFile(clip), {}).notes == clip.notes);
                std::cout << l.name << " " << clip.notes.size() << " notes";
                if (s.mode == Mode::extract || s.mode == Mode::transcribe)
                    report(reference(i, 2), clip);
                std::cout << std::endl;
            }
            std::cout << bill.calls.size() << " calls USD " << bill.total() << " " << bill.warning << std::endl;
            return out;
        } catch (const std::exception& e) {
            std::cout << bill.calls.size() << " calls USD " << bill.total() << " rejected " << e.what() << " "
                      << bill.warning << std::endl;
            throw;
        }
    };
    Song s;
    s.bars = 2;
    SECTION("Mixed stereo input") {
        const auto layout = GENERATE(0, 1, 2);
        s.mode = Mode::extract;
        Clip mix{s.grid, 2, {}, std::vector<float>(96000), 24000};
        mix.right.resize(mix.audio.size());
        for (int i = 0; i < 4; ++i) {
            auto part = asAudio(reference(i, 2));
            float pan = layout == 1   ? std::array{.5f, .5f, .59f, .41f}[size_t(i)]
                        : layout == 2 ? std::array{.55f, .5f, .75f, .27f}[size_t(i)]
                                      : std::array{.5f, .5f, .17f, .83f}[size_t(i)];
            if (layout == 2) {
                for (size_t j = 1800; j < part.audio.size(); ++j)
                    part.audio[j] += .22f * part.audio[j - 1800];
            }
            for (size_t j = 0; j < part.audio.size(); ++j) {
                mix.audio[j] += part.audio[j] * .64f * std::sqrt(1 - pan);
                mix.right[j] += part.audio[j] * .64f * std::sqrt(pan);
            }
        }
        std::vector<float> stereo;
        for (size_t j = 0; j < mix.audio.size(); ++j) {
            stereo.push_back(mix.audio[j]);
            stereo.push_back(mix.right[j]);
        }
        REQUIRE(hba::core::writeWavFloat((dir / "Original stereo.wav").string(), stereo, 2, 24000));
        s.lane().a = std::make_shared<Clip>(mix);
        run(s, true, std::array{"Mixed quartet", "Narrow", "Room"}[size_t(layout)]);
    }
    SECTION("Audio then empty bass then continue") {
        s.focus = 2;
        s.lane().a = std::make_shared<Clip>(asAudio(reference(2, 2)));
        s.mode = Mode::transcribe;
        s = run(s, false, "Keys");
        s.focus = 1;
        s.mode = Mode::part;
        s.brief = "Play a syncopated bass with alternating ghost pickups and long ties against the chord changes.";
        s = run(s, false, "Pocket");
        REQUIRE(s.lane().a);
        s.mode = Mode::continuation;
        s.brief = "Develop the bass rhythm. Keep the tone and add a rising turnaround.";
        s = run(s, false, "Turnaround");
        CHECK(timeline(s, Listen::context).size() == 2);
    }
    SECTION("Odd-meter full ensemble") {
        s.grid = {181, 7, 8};
        s.bars = 3;
        for (int i = 0; i < 4; ++i) {
            auto c = reference(i, 4);
            c.grid = s.grid;
            for (auto& n : c.notes) {
                n.tick = int(std::lround(n.tick * .875));
                n.length = int(std::lround(n.length * .875));
            }
            s.lanes[size_t(i)].a = std::make_shared<Clip>(c);
        }
        s.mode = Mode::continuation;
        s.brief = "Group eighths 2+2+3. Keep the delayed upbeats. Evolve the broken lead into a syncopated answer, "
                  "ghost notes on snare, voice-led seventh chords, bass pushes through the bar.";
        auto out = run(s, true, "Seven");
        write("Seven full song.mid", bandMidi(out, true));
    }
}

#include "Roll.h"
#include <juce_events/juce_events.h>

TEST_CASE("Native editor writes a bass from stereo keys with a recording reference, continues and recalls it",
          "[.studio-live]") {
    juce::ScopedJuceInitialiser_GUI gui;
    const auto key = afterbar::test::paidKey();
    REQUIRE(key);
    Processor p;
    p.prepareToPlay(48000, 256);
    Song song;
    song.bars = 2;
    song.brief = "A tight syncopated pulse. Leave space on beat three.";
    p.book.restore(song);
    auto dir = juce::File::getCurrentWorkingDirectory().getChildFile("Keys and bass-" + juce::Uuid().toString());
    REQUIRE(dir.createDirectory().wasOk());
    std::cout << dir.getFileName() << std::endl;
    auto keys = asAudio(reference(2, 2));
    std::vector<float> pcm;
    for (auto x : keys.audio) {
        pcm.push_back(x);
        pcm.push_back(.8f * x);
    }
    auto wav = dir.getChildFile("Keys.wav");
    REQUIRE(hba::core::writeWavFloat(wav.getFullPathName().toStdString(), pcm, 2, 24000));
    std::unique_ptr<juce::AudioProcessorEditor> window(p.createEditor());
    auto child = [&](const char* name) {
        auto* c = test::byId(*window, name);
        REQUIRE(c);
        return c;
    };
    auto click = [&](const char* name) {
        INFO(name);
        auto* b = dynamic_cast<juce::Button*>(child(name));
        REQUIRE(b);
        REQUIRE(b->isEnabled());
        b->onClick();
    };
    auto snap = [&](const char* name) {
        auto img = window->createComponentSnapshot(window->getLocalBounds());
        juce::MemoryOutputStream png;
        REQUIRE(juce::PNGImageFormat().writeImageToStream(img, png));
        REQUIRE(dir.getChildFile(name).replaceWithData(png.getData(), png.getDataSize()));
    };
    auto generate = [&] {
        auto* sheet = test::byId(*child("Panel"), "Account");
        auto* secret = dynamic_cast<juce::TextEditor*>(test::byId(*sheet, "API key"));
        REQUIRE(secret);
        const auto n = p.book.get().lane().takes.size();
        click("OpenAI");
        const bool entry = secret->isVisible();
        if (entry) {
            secret->setText(*key, false);
            dynamic_cast<juce::Button*>(test::byId(*sheet, "Keep key"))
                ->setToggleState(false, juce::dontSendNotification);
        }
        dynamic_cast<juce::Button*>(test::byId(*sheet, entry ? "Connect" : "Done"))->onClick();
        click("Generate");
        secret->setText("", false);
        while (!child("OpenAI")->isEnabled())
            juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
        auto result = p.book.get();
        REQUIRE(result.lane().takes.size() == n + 1);
        std::cout << result.lane().name << " " << result.lane().selected()->notes.size() << " notes USD "
                  << result.lane().takes.back().dollars << std::endl;
    };
    auto point = child("3 A")->getBoundsInParent().getCentre();
    dynamic_cast<juce::FileDragAndDropTarget*>(window.get())->filesDropped({wav.getFullPathName()}, point.x, point.y);
    REQUIRE(p.book.get().focus == 2);
    REQUIRE(!p.book.get().lane().a->right.empty());
    click("Split mix");
    snap("Split.png");
    click("Transcribe");
    generate();
    click("2 Take 1");
    REQUIRE(p.book.get().mode == Mode::part);
    auto* ref = dynamic_cast<juce::Button*>(child("Context 3 A audio"));
    REQUIRE(ref);
    REQUIRE(ref->isVisible());
    ref->onClick();
    REQUIRE(ref->getToggleState());
    snap("Reference.png");
    generate();
    REQUIRE(p.book.get().lane().a == p.book.get().lane().selected());
    click("Continue");
    generate();
    auto out = p.book.get();
    auto path = timeline(out, Listen::context);
    REQUIRE(path.size() == 2);
    REQUIRE(path[0].slot == 2);
    REQUIRE(path[1].slot == 3);
    click("Undo");
    CHECK(p.book.get().lane().takes.size() == 1);
    click("Redo");
    CHECK(p.book.get() == out);
    click("Chain");
    click("Play");
    std::vector<float> demo(384000);
    p.preview.mix(demo.data(), nullptr, 229000, 48000);
    auto* roll = dynamic_cast<Roll*>(child("Piano roll"));
    REQUIRE(roll);
    auto until = juce::Time::getMillisecondCounterHiRes() / 1000. + 1.;
    while (roll->playhead < 0 && juce::Time::getMillisecondCounterHiRes() / 1000. < until)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    REQUIRE(roll->playing(1));
    CHECK(roll->playing(1)->slot == 3);
    snap("Continue.png");
    p.preview.mix(demo.data() + 229000, nullptr, int(demo.size()) - 229000, 48000);
    REQUIRE(hba::core::writeWavFloat(dir.getChildFile("Bass.wav").getFullPathName().toStdString(), demo, 1, 48000));
    auto save = [&](const char* name, const Bytes& data) {
        REQUIRE(dir.getChildFile(name).replaceWithData(data.data(), data.size()));
    };
    save("Keys and bass.afterbar", saveSong(out));
    save("Bass.mid", midiFile(joined({path[0].clip.get(), path[1].clip.get()}), 1));
    save("Keys and bass.mid", bandMidi(out));
    REQUIRE(dynamic_cast<juce::Button*>(child("Regenerate"))->getTitle().startsWith("Another after Take 01"));
    click("Regenerate");
    while (!child("OpenAI")->isEnabled())
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    auto revised = p.book.get();
    REQUIRE(revised.lane().takes.size() == 3);
    REQUIRE(revised.lane().predecessor() == 2);
    std::cout << "Regenerated " << revised.lane().selected()->notes.size() << " notes USD "
              << revised.lane().takes.back().dollars << std::endl;
    click("Previous take");
    CHECK(p.book.get().lane().selected() == out.lane().selected());
    click("Next take");
    REQUIRE(p.book.get() == revised);
    save("Three takes.afterbar", saveSong(revised));
    snap("Compare.png");
}

TEST_CASE("Measure an independent arpeggio against four other parts", "[.arp-live]") {
    const auto key = afterbar::test::paidKey();
    REQUIRE(key);
    auto s = exampleSong();
    s.addPart("Arp", Voice::mono, 2);
    s.focus = 4;
    s.mode = Mode::part;
    s.brief = "A nimble, lightly swung 16th-note arpeggio. Use only Chords pitch classes. Leave the last eighth of "
              "every other bar empty for the lead.";
    auto& lane = s.lane();
    auto& chord = *s.lanes[2].selected();
    for (auto d : {Arp::up, Arp::down, Arp::bounce}) {
        lane.add(arpeggiate(chord, d, 240), std::array{"Up", "Down", "Bounce"}[size_t(int(d))], {}, 0, standalone);
        if (!lane.a)
            lane.a = lane.selected();
    }
    Invoice bill;
    auto out = compose(s, proposal(s, false), true, bill, [&](const auto& body) { return post(*key, body, {}); });
    std::cout << bill.calls.size() << " calls USD " << bill.total() << std::endl;
    auto& arp = out.lane();
    REQUIRE(arp.takes.size() == 4);
    for (int i = 0; i < 4; ++i)
        CHECK(out.lanes[size_t(i)] == s.lanes[size_t(i)]);
    int total = 0, active = 0, match = 0, doubles = 0;
    for (auto n : arp.selected()->notes) {
        bool on = false, fits = false;
        for (auto c : chord.notes)
            if (c.tick <= n.tick && n.tick < c.tick + c.length) {
                on = true;
                fits |= n.pitch % 12 == c.pitch % 12;
            }
        ++total;
        active += on;
        match += fits;
        for (auto m : s.lanes[3].selected()->notes)
            if (m.tick <= n.tick && n.tick < m.tick + m.length && n.pitch == m.pitch)
                ++doubles;
    }
    std::cout << total << " notes, " << match << " pitch classes matched out of " << active << " over active chords. "
              << doubles << " unisons with lead." << std::endl;
    auto dir = juce::File::getCurrentWorkingDirectory().getChildFile("Five lanes-" + juce::Uuid().toString());
    REQUIRE(dir.createDirectory().wasOk());
    auto save = [&](const char* name, const Bytes& data) {
        REQUIRE(dir.getChildFile(name).replaceWithData(data.data(), data.size()));
    };
    save("Five lanes.afterbar", saveSong(out));
    auto midi = bandMidi(out);
    REQUIRE(splitMidi(midi, {}).size() == 5);
    save("Five lanes.mid", midi);
    save("Arp.mid", midiFile(*arp.selected(), arp.channel));
    Preview preview;
    preview.start(timeline(out, Listen::mix), 48000);
    std::vector<float> audio(size_t(int(std::round(48000. * 60 * 4 * 4 / 174))));
    preview.mix(audio.data(), nullptr, int(audio.size()), 48000);
    REQUIRE(
        hba::core::writeWavFloat(dir.getChildFile("Five lanes.wav").getFullPathName().toStdString(), audio, 1, 48000));
}

TEST_CASE("A single ten-part generation round-trips through separate SMF tracks", "[.ten-live]") {
    const auto key = afterbar::test::paidKey();
    REQUIRE(key);
    Song s;
    s.lanes.clear();
    for (auto name :
         {"Flute", "Clarinet", "Oboe", "Trumpet", "Horn", "Violin I", "Violin II", "Viola", "Cello", "Contrabass"})
        s.addPart(name, Voice::mono);
    s.focus = 0;
    s.mode = Mode::part;
    s.grid = {108, 4, 4};
    s.bars = 4;
    s.brief = "A cinematic chamber miniature in D minor. First violins state a syncopated theme, winds answer in "
              "staggered pairs, soft brass swells, pizzicato cello and bass. Let each player breathe. Every part must "
              "sound. Four bars then resolve to the dominant.";
    Invoice bill;
    auto req = proposal(s, true);
    std::cout << req.targets.size() << " targets, cold estimate " << forecast(s, true, false) << std::endl;
    auto out = compose(s, req, true, bill, [&](auto& body) { return post(*key, body, {}); });
    std::cout << bill.calls.size() << " calls USD " << bill.total() << std::endl;
    auto folder = juce::File::getCurrentWorkingDirectory().getChildFile("Chamber-" + juce::Uuid().toString());
    REQUIRE(folder.createDirectory().wasOk());
    auto save = [&](const char* name, const Bytes& data) {
        REQUIRE(folder.getChildFile(name).replaceWithData(data.data(), data.size()));
    };
    save("Chamber.afterbar", saveSong(out));
    auto midi = bandMidi(out);
    save("Chamber.mid", midi);
    auto parts = splitMidi(midi, {});
    REQUIRE(parts.size() == 10);
    for (int i = 0; i < 10; ++i) {
        std::cout << parts[size_t(i)].name << " " << parts[size_t(i)].clip->notes.size() << " notes" << std::endl;
        CHECK(parts[size_t(i)].clip->notes == out.lanes[size_t(i)].selected()->notes);
        CHECK(parts[size_t(i)].channel == out.lanes[size_t(i)].channel);
        CHECK(parts[size_t(i)].name == out.lanes[size_t(i)].name);
    }
    Preview player;
    player.start(timeline(out, Listen::mix), 48000);
    std::vector<float> audio(size_t(int(std::round(48000. * 60 * 16 / 108))));
    player.mix(audio.data(), nullptr, int(audio.size()), 48000);
    REQUIRE(
        hba::core::writeWavFloat(folder.getChildFile("Chamber.wav").getFullPathName().toStdString(), audio, 1, 48000));
}

static std::shared_ptr<Clip> stereoQuartet() {
    auto mix = std::make_shared<Clip>(Clip{{120, 4, 4}, 2, {}, std::vector<float>(96000), 24000});
    mix->right.resize(mix->audio.size());
    for (int i = 0; i < 4; ++i) {
        auto part = asAudio(reference(i, 2));
        float pan = std::array{.5f, .5f, .17f, .83f}[size_t(i)];
        for (size_t j = 0; j < part.audio.size(); ++j) {
            mix->audio[j] += part.audio[j] * .64f * std::sqrt(1 - pan);
            mix->right[j] += part.audio[j] * .64f * std::sqrt(pan);
        }
    }
    return mix;
}

TEST_CASE("Discover roles from a single mixed recording then split the proposed parts", "[.discover-live]") {
    const auto key = afterbar::test::paidKey();
    REQUIRE(key);
    auto mix = stereoQuartet();
    auto request = [&](const auto& body) { return post(*key, body, {}); };
    Invoice bill;
    auto out = discover(mix, bill, request);
    std::cout << "Analysis USD " << bill.total() << std::endl;
    for (auto& l : out.lanes)
        std::cout << l.name << " " << l.character << std::endl;
    auto folder = juce::File::getCurrentWorkingDirectory().getChildFile("Discovery-" + juce::Uuid().toString());
    REQUIRE(folder.createDirectory().wasOk());
    auto save = [&](const char* name, const Bytes& data) {
        REQUIRE(folder.getChildFile(name).replaceWithData(data.data(), data.size()));
    };
    save("Identified.afterbar", saveSong(out));
    Invoice second;
    auto score = compose(out, proposal(out, false), true, second, request);
    std::cout << "Split USD " << second.total() << " in " << second.calls.size() << " calls" << std::endl;
    for (int i = 1; i < score.count(); ++i)
        std::cout << score.lanes[size_t(i)].name << " " << score.lanes[size_t(i)].selected()->notes.size() << " notes"
                  << std::endl;
    score.focus = 1;
    auto midi = bandMidi(score);
    REQUIRE(splitMidi(midi, {}).size() == score.lanes.size() - 1);
    save("Discovered.mid", midi);
    save("Discovered.afterbar", saveSong(score));
}

TEST_CASE("Measure a semitone slide and a steady control through the provider and exported wheel", "[.bend-live]") {
    const auto key = afterbar::test::paidKey();
    REQUIRE(key);
    Song s;
    s.mode = Mode::transcribe;
    s.focus = 3;
    auto c = std::make_shared<Clip>(Clip{s.grid, 1, {}, std::vector<float>(48000), 24000});
    double phase = 0;
    for (int i = 0; i < 48000; ++i) {
        double t = i / 24000.;
        double hz = t < 1 ? 440. * std::exp2(std::clamp((t - .15) * 2., 0., 1.) / 12.) : 330.;
        phase += 6.283185307179586 * hz / 24000;
        double age = t - std::floor(t);
        c->audio[size_t(i)] = float(.35 * std::sin(phase) * std::clamp(std::min(age, .9 - age) * 100., 0., 1.));
    }
    s.lane().a = c;
    Invoice bill;
    auto out = compose(s, proposal(s, false), false, bill, [&](auto& body) { return post(*key, body, {}); });
    auto folder = juce::File::getCurrentWorkingDirectory().getChildFile("Slide-" + juce::Uuid().toString());
    REQUIRE(folder.createDirectory().wasOk());
    auto save = [&](const char* name, const Bytes& data) {
        REQUIRE(folder.getChildFile(name).replaceWithData(data.data(), data.size()));
    };
    save("Slide.afterbar", saveSong(out));
    auto midi = bandMidi(out);
    save("Slide.mid", midi);
    REQUIRE(
        hba::core::writeWavFloat(folder.getChildFile("Slide.wav").getFullPathName().toStdString(), c->audio, 1, 24000));
    auto clip = readMidi(midi, {});
    std::cout << clip.notes.size() << " notes, " << clip.bends.size() << " wheel events USD " << bill.total()
              << std::endl;
    for (auto n : clip.notes)
        std::cout << "MIDI " << n.pitch << " tick " << n.tick << " length " << n.length << std::endl;
    int peak = 8192;
    for (auto b : clip.bends) {
        peak = std::max(peak, b.value);
        CHECK(b.tick < 1920);
    }
    std::cout << "Peak cents " << (peak - 8192) / 40.96 << std::endl;
    CHECK(peak >= 12100);
    CHECK(peak <= 12500);
    REQUIRE(clip.notes.size() == 2);
    CHECK(clip.notes[0].pitch == 69);
    CHECK(clip.notes[1].pitch == 64);
}

TEST_CASE("Check example arrangements in the native editor and compare the identified roles to the score",
          "[.arranger-examples]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto folder = juce::File::getCurrentWorkingDirectory();
    for (auto path : {"Chamber/Chamber", "Discovery/Discovered", "Slide/Slide"}) {
        juce::MemoryBlock bytes;
        REQUIRE(folder.getChildFile(juce::String(path) + ".afterbar").loadFileAsData(bytes));
        auto song = readSong({(const uint8_t*)bytes.getData(), bytes.getSize()});
        if (song.mode == Mode::extract) {
            REQUIRE(route(song, false).issue.empty());
            for (int i = 1; i < song.count(); ++i) {
                std::cout << song.lanes[size_t(i)].name;
                report(reference(i - 1, 2), *song.lanes[size_t(i)].selected());
                std::cout << std::endl;
            }
        }
        Processor p;
        p.prepareToPlay(48000, 256);
        p.book.restore(song);
        std::unique_ptr<juce::AudioProcessorEditor> window(p.createEditor());
        auto click = [&](const char* id) {
            auto* b = dynamic_cast<juce::Button*>(test::byId(*window, id));
            REQUIRE(b);
            REQUIRE(b->isEnabled());
            b->onClick();
        };
        if (song.count() == 10) {
            auto* part = dynamic_cast<juce::ComboBox*>(test::byId(*window, "Request part"));
            REQUIRE(part);
            part->setSelectedId(2, juce::sendNotificationSync);
            click("Next parts");
            click("Mix");
            click("Play");
        } else if (song.mode == Mode::extract) {
            click("Mix");
            click("Play");
            auto mix = song.lanes[0].a;
            std::vector<float> pcm;
            for (size_t i = 0; i < mix->audio.size(); ++i) {
                pcm.push_back(mix->audio[i]);
                pcm.push_back(mix->right.at(i));
            }
            REQUIRE(hba::core::writeWavFloat(folder.getChildFile("Original stereo.wav").getFullPathName().toStdString(),
                                             pcm, 2, int(mix->sampleRate)));
        } else {
            click((std::to_string(song.focus + 1) + " lane").c_str());
            auto* range = dynamic_cast<juce::ComboBox*>(test::byId(*window, "Bend range"));
            REQUIRE(range);
            range->setSelectedId(12, juce::sendNotificationSync);
            auto mapped = p.book.get();
            auto session = saveSong(mapped);
            auto midi = bandMidi(mapped);
            REQUIRE(folder.getChildFile("Slide 12 st.afterbar").replaceWithData(session.data(), session.size()));
            REQUIRE(folder.getChildFile("Slide 12 st.mid").replaceWithData(midi.data(), midi.size()));
            auto wheel = readMidi(midi, {}).bends;
            REQUIRE(wheel.size() == song.lane().selected()->bends.size());
            for (size_t i = 0; i < wheel.size(); ++i) {
                auto original = song.lane().selected()->bends.at(i);
                CHECK(wheel[i].tick == original.tick);
                CHECK(std::abs(6 * (wheel[i].value - 8192) - (original.value - 8192)) <= 3);
            }
            click("Clip");
            click("Play");
        }
        std::vector<float> demo(24000);
        p.preview.mix(demo.data(), nullptr, int(demo.size()), 48000);
        auto* roll = dynamic_cast<Roll*>(test::byId(*window, "Piano roll"));
        REQUIRE(roll);
        auto until = juce::Time::getMillisecondCounterHiRes() / 1000. + 1.;
        while (roll->playhead < 0 && juce::Time::getMillisecondCounterHiRes() / 1000. < until)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
        REQUIRE(roll->playhead > 0);
        auto img = window->createComponentSnapshot(window->getLocalBounds());
        juce::MemoryOutputStream png;
        REQUIRE(juce::PNGImageFormat().writeImageToStream(img, png));
        REQUIRE(folder.getChildFile(juce::String(path).fromLastOccurrenceOf("/", false, false) + ".png")
                    .replaceWithData(png.getData(), png.getDataSize()));
    }
}

TEST_CASE("Capture a stereo quartet from the host, review the suggested players, then export MIDI", "[.welcome-live]") {
    juce::ScopedJuceInitialiser_GUI gui;
    const auto key = afterbar::test::paidKey();
    REQUIRE(key);
    Processor p;
    p.prepareToPlay(24000, 480);
    struct Head final : juce::AudioPlayHead {
        PositionInfo info;
        juce::Optional<PositionInfo> getPosition() const override { return info; }
    } head;
    head.info.setIsPlaying(true);
    head.info.setTimeSignature(juce::AudioPlayHead::TimeSignature{4, 4});
    head.info.setBpm(120.);
    p.setPlayHead(&head);
    auto mix = stereoQuartet();
    std::unique_ptr<juce::AudioProcessorEditor> window(p.createEditor());
    auto* guide = test::byId(*window, "First phrase");
    auto* dialog = test::byId(*window, "Panel");
    auto click = [](juce::Component* parent, const char* name) {
        INFO(name);
        auto* b = dynamic_cast<juce::Button*>(test::byId(*parent, name));
        REQUIRE(b);
        REQUIRE(b->isVisible());
        REQUIRE(b->isEnabled());
        b->onClick();
    };
    auto* length = dynamic_cast<juce::ComboBox*>(test::byId(*guide, "Length"));
    REQUIRE(length);
    length->setSelectedId(2, juce::sendNotificationSync);
    click(guide, "Arm phrase");
    juce::MidiBuffer midi;
    for (int i = 0; i < 96000; i += 480) {
        head.info.setPpqPosition(i / 12000.);
        head.info.setPpqPositionOfLastBarStart(i / 48000 * 4.);
        float* lr[] = {mix->audio.data() + i, mix->right.data() + i};
        juce::AudioBuffer<float> audio(lr, 2, 480);
        p.processBlock(audio, midi);
    }
    REQUIRE(p.capture.state() == State::ready);
    while (p.capture.state() == State::ready)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    auto source = p.book.get().lane().a;
    REQUIRE(source);
    REQUIRE((source->audio == mix->audio && source->right == mix->right));
    click(guide, "Connect");
    auto* sheet = test::byId(*dialog, "Account");
    auto* field = dynamic_cast<juce::TextEditor*>(test::byId(*sheet, "API key"));
    REQUIRE(field);
    field->setText(*key, false);
    dynamic_cast<juce::Button*>(test::byId(*sheet, "Keep key"))->setToggleState(false, juce::dontSendNotification);
    click(sheet, "Connect");
    click(guide, "Identify parts");
    click(dialog, "Apply");
    while (test::byId(*window, "Activity")->isVisible())
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    REQUIRE(dialog->isVisible());
    CHECK(p.book.get().count() == 1);
    juce::MemoryOutputStream png;
    REQUIRE(juce::PNGImageFormat().writeImageToStream(window->createComponentSnapshot(window->getLocalBounds()), png));
    auto folder = juce::File::getCurrentWorkingDirectory();
    REQUIRE(folder.getChildFile("welcome-players.png").replaceWithData(png.getData(), png.getDataSize()));
    click(dialog, "Apply");
    REQUIRE_FALSE(guide->isVisible());
    REQUIRE(p.book.get().mode == Mode::extract);
    REQUIRE(p.book.get().lanes[0].mute);
    click(window.get(), "Generate");
    while (!test::byId(*window, "OpenAI")->isEnabled())
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    auto out = p.book.get();
    REQUIRE(out.count() > 1);
    for (int i = 1; i < out.count(); ++i) {
        auto& part = out.lanes[size_t(i)];
        REQUIRE(part.takes.size() == 1);
        std::cout << part.name << " " << part.selected()->notes.size() << " notes" << std::endl;
    }
    std::cout << "Split USD " << out.lanes[1].takes[0].dollars << std::endl;
    auto bytes = bandMidi(out);
    REQUIRE(splitMidi(bytes, {}).size() == size_t(out.count() - 1));
    REQUIRE(folder.getChildFile("welcome-band.mid").replaceWithData(bytes.data(), bytes.size()));
    auto state = saveSong(out);
    REQUIRE(folder.getChildFile("welcome-band.afterbar").replaceWithData(state.data(), state.size()));
    p.setPlayHead(nullptr);
}

TEST_CASE("Write one groove through the GM, BFD3 and Addictive Drums 2 layouts", "[.kit-examples]") {
    auto folder = juce::File::getCurrentWorkingDirectory().getChildFile("Kit maps");
    REQUIRE(folder.createDirectory().wasOk());
    Song song;
    song.focus = 0;
    song.lanes.resize(1);
    song.grid = {120, 4, 4};
    auto groove = reference(0, 4);
    groove.notes.push_back({960 * 4 * 2, 49, 384, 107});
    groove.notes.push_back({960 * 4 * 3 + 223, 37, 110, 71});
    groove.notes.push_back({960 * 4 * 3 + 1443, 46, 188, 93});
    groove.notes.push_back({960 * 4 * 3 + 3200, 51, 330, 103});
    std::stable_sort(groove.notes.begin(), groove.notes.end(), [](auto a, auto b) { return a.tick < b.tick; });
    song.lane().a = std::make_shared<Clip>(groove);
    for (auto id : {drums::Kit::liveRack, drums::Kit::bfd3, drums::Kit::addictiveDrums}) {
        auto& part = song.lane();
        part.kit = drums::Map{id};
        auto name = juce::String(id == drums::Kit::liveRack ? "GM" : drums::names.at(static_cast<size_t>(id)).data());
        auto save = [&](juce::String extension, const Bytes& data) {
            REQUIRE(folder.getChildFile(name + extension).replaceWithData(data.data(), data.size()));
        };
        auto midi = laneMidi(part, groove);
        auto decoded = readMidi(midi, {});
        REQUIRE(decoded.notes.size() == groove.notes.size());
        for (auto n : groove.notes) {
            n.pitch = part.kit.output(n.pitch);
            CHECK(decoded.findNote(n) != decoded.notes.end());
        }
        save(".afterbar", saveSong(song));
        save(".mid", midi);
    }
}
