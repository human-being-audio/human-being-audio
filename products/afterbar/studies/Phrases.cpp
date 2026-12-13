// SPDX-License-Identifier: AGPL-3.0-or-later
#include <hba/core/test/environment.h>
#include "Compose.h"
#include "Provider.h"
#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>
#include <filesystem>
#include <iostream>
#include <fstream>

namespace {
using namespace afterbar;
using Json = nlohmann::json;

Song performance(int which) {
    Song s;
    s.mode = Mode::replace;
    s.focus = std::array{1, 3, 0, 2}[size_t(which)];
    s.bars = which == 2 ? 2 : 4;
    s.grid = which == 1 ? Grid{137.3, 7, 8} : Grid{std::array{106., 137.3, 174., 86.}[size_t(which)], 4, 4};
    s.brief = std::array{
        "Dusty funk in D minor. Keep the opening two-note hook. Make bar four pull back into the loop.",
        "A singing line in D minor, 7/8 grouped 2+2+3. Keep the opening two-note hook. Let the last bar answer.",
        "Broken two-step. Keep the main backbeats and kick. Give the ghost notes, hats and last pickups different "
        "colours.",
        "Warm electric piano over Dm9, Bbmaj7, Gm9 and A7. Voice lead the top note toward the repeat."}[size_t(which)];
    Clip bass{s.grid, s.bars}, keys{s.grid, s.bars}, drums{s.grid, s.bars}, lead{s.grid, s.bars};
    drums.drums = true;
    const int voicings[][4] = {{53, 57, 60, 64}, {53, 57, 62, 65}, {53, 58, 62, 69}, {52, 55, 61, 64}};
    const int roots[] = {38, 34, 31, 33};
    const int melody[][6] = {
        {69, 72, 74, 76, 74, 69}, {69, 72, 77, 76, 74, 72}, {67, 70, 74, 77, 74, 70}, {69, 73, 76, 79, 76, 73}};
    for (int b = 0; b < s.bars; ++b) {
        int t = b * s.grid.ticks();
        int root = roots[b];
        for (int i = 0; i < 4; ++i)
            keys.notes.push_back(
                {t + i * 7 + b, voicings[b][i], (which == 3 ? 1190 : 2340) - i * 8, 90 - i * 7 + b * 2});
        if (which == 3)
            for (int i = 0; i < 4; ++i)
                keys.notes.push_back({t + 1685 + i * 5 + b, voicings[b][i], 1671 - i * 5, i == 3 ? 87 : 65 + b});
        if (which == 0) {
            bass.notes.insert(bass.notes.end(), {{t + 12 + b, root, 272, 111},
                                                 {t + 551 - b, root + 12, 137, 77},
                                                 {t + 1183 + b, root + 7, 384, 93},
                                                 {t + 1817 - b, root + 10, 86, 56},
                                                 {t + 1939, root + 12, 402, 104},
                                                 {t + 2631 + b, root + 7, 155, 72},
                                                 {t + 3167 - b, root + 5, 191, 86},
                                                 {t + 3590, root + 3, 148, 69}});
        } else
            bass.notes.push_back({t + 19 + b, root, 2416, 105});
        if (which == 1) {
            int i = 0;
            for (int dt : {15, 491, 1003, 1466, 2187, 2884}) {
                lead.notes.push_back({t + dt + b, melody[b][i], i == 3 ? 641 : 301 - i * 11, 106 - i * 8 + b});
                ++i;
            }
            lead.bends.insert(lead.bends.end(), {{t + 1490, 8192}, {t + 1747, 9471}, {t + 2073, 8192}});
        } else {
            for (int i = 0; i < 16; i++) {
                int tick = t + 240 * i;
                if (i == 0 || i == 10 || (b % 2 && i == 7))
                    drums.notes.push_back({tick + 3, 36, 140, 113});
                if (i == 4 || i == 12)
                    drums.notes.push_back({tick + 21, 38, 168, 115});
                if (i == 6 || i == 13 || i == 15)
                    drums.notes.push_back({tick + 26, 38, 83, 49 + b * 3});
                if (i % 2 == 0 || i == 3 || i == 9 || i == 15)
                    drums.notes.push_back({tick + 33 + (i % 2) * 21, i == 14 ? 46 : 42, 111, i % 2 ? 56 : 82 + i});
            }
        }
    }
    for (int i = 0; i < 4; ++i) {
        auto part = std::array{&drums, &bass, &keys, &lead}[size_t(i)];
        if (!part->notes.empty())
            s.lanes[size_t(i)].a = std::make_shared<Clip>(*part);
    }
    return s;
}

void fullRequest(Proposal& p) {
    auto j = Json::parse(p.body);
    auto& schema = j["text"]["format"]["schema"]["properties"]["parts"];
    schema["minItems"] = schema["maxItems"] = 3;
    auto& task = j["input"][0]["content"].back()["text"];
    task = task.get<std::string>() +
           " Return THREE different alternatives for this same target track in order. "
           "First a close variation preserving the hook, second a lift with a fresh contour, third a twist that sets "
           "up the loop. "
           "Each must differ from the source and the others. Change pitches only. Copy every onset, duration, velocity "
           "and rest exactly. "
           "For GM drums change instruments instead of pitches, keeping the kick and main snare.";
    p.body = j.dump();
}

TEST_CASE("Compare rewriting events to regenerating only pitches against a fixed performance", "[.phrases]") {
    const auto key = hba::core::test::environment("OPENAI_API_KEY");
    const auto group = hba::core::test::environment("AFTERBAR_PHRASES");
    REQUIRE(key);
    REQUIRE(group);
    std::string arm = *group;
    REQUIRE((arm == "full" || arm == "vary" || arm == "final"));
    auto dir = std::filesystem::path(arm);
    REQUIRE(std::filesystem::create_directory(dir));
    for (int k = 0; k < 8; ++k) {
        int fixture = k < 4 ? k : 7 - k;
        auto s = performance(fixture);
        auto dest = dir / std::to_string(k);
        REQUIRE(std::filesystem::create_directory(dest));
        if (arm != "full")
            s.mode = Mode::vary;
        if (arm == "final" && fixture == 2)
            s.lane().kit = drums::Map(k == 2 ? drums::Kit::addictiveDrums : drums::Kit::xlnXo);
        auto p = proposal(s, false);
        if (arm == "full")
            fullRequest(p);
        Invoice bill;
        auto save = [&](std::string name, const Bytes& bytes) {
            std::ofstream out(dest / name, std::ios::binary);
            out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
            REQUIRE(out.good());
        };
        save("source.afterbar", saveSong(s));
        auto start = std::chrono::steady_clock::now();
        auto submit = [&](const std::string& body) {
            auto reply = post(*key, body, {});
            auto data = Json::parse(reply);
            Json kept{{"usage", data.at("usage")}};
            for (auto& item : data.at("output"))
                if (item["type"] == "message")
                    kept["score"] = Json::parse(item.at("content")[0].at("text").get<std::string>());
            kept["seconds"] = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
            kept["fixture"] = fixture;
            auto& u = kept["usage"];
            auto& d = u.at("input_tokens_details");
            Usage cost{u.at("input_tokens"), d.at("cached_tokens"), d.at("cache_write_tokens"), u.at("output_tokens")};
            kept["usd"] = cost.usd();
            std::ofstream(dest / "response.json") << kept.dump(2);
            std::cout << arm << " " << k << " fixture " << fixture << " " << kept["seconds"] << "s, USD " << cost.usd()
                      << std::endl;
            return reply;
        };
        if (arm == "full")
            submit(p.body);
        else {
            try {
                auto generated = compose(s, p, false, bill, submit);
                save("result.afterbar", saveSong(generated));
                for (int i = 0; i < variationCount; ++i)
                    save(std::to_string(i) + ".mid", laneMidi(generated.lane(), *generated.lane().at(i + 2)));
            } catch (const std::runtime_error& e) {
                if (bill.calls.empty())
                    throw;
                std::ofstream(dest / "rejected.txt") << e.what();
                std::cout << "Rejected " << e.what() << std::endl;
            }
        }
    }
}
} // namespace

namespace {
constexpr int progressions[][4] = {{50, 46, 53, 48}, {52, 55, 48, 50}, {45, 53, 48, 55},
                                   {48, 44, 51, 46}, {53, 49, 44, 51}, {47, 50, 55, 45}};

Note pianoNote(int bar, int root, int interval) {
    const int start = interval * 2;
    return {3840 * bar + start, root + interval, 3650 - start, 90};
}

TEST_CASE("Can a one-key performance follow the chords in a stereo recording?", "[.tap]") {
    const auto key = hba::core::test::environment("OPENAI_API_KEY");
    REQUIRE(key);
    const auto arm = hba::core::test::environment("AFTERBAR_TAP");
    REQUIRE(arm);
    std::string condition = *arm;
    REQUIRE((condition == "tap" || condition == "tuned" || condition == "wave" || condition == "hints" ||
             condition == "inversions"));
    REQUIRE(std::filesystem::create_directory(condition));
    for (int k = 0; k < 6; ++k) {
        Song s;
        s.mode = Mode::vary;
        s.grid.bpm = std::array{102., 151., 88.}[size_t(k / 2)];
        s.brief = "Turn my one-key bass rhythm into a real line for the electric piano. Put the chord root on the "
                  "first attack of each bar. Use chord tones with a little passing movement. Make the hook sing.";
        if (condition == "inversions")
            s.brief = "Give me three choices of bass harmony against the piano. On the first bass note of EVERY bar, "
                      "Close must play the chord root, Lift must play the chord third (minor or major as heard), Twist "
                      "must play the chord fifth. Make each a singable riff in the low register. Keep the inversions "
                      "clear and give the last bar a pickup into the loop.";
        else if (condition != "tap")
            s.brief.clear();
        Clip tapped{s.grid, 4}, piano{s.grid, 4};
        piano.sampleRate = 24000;
        piano.audio.resize(piano.frameAt(piano.ticks()));
        piano.right.resize(piano.audio.size());
        Json targets = Json::array();
        for (int bar = 0; bar < 4; ++bar) {
            int start = 3840 * bar;
            for (int i = 0; i < 6; ++i)
                tapped.notes.push_back({start + std::array{12, 538, 1173, 1941, 2554, 3325}[size_t(i)] + bar * 3, 36,
                                        std::array{373, 163, 440, 296, 130, 242}[size_t(i)],
                                        std::array{110, 71, 90, 102, 64, 79}[size_t(i)]});
            int root = progressions[k][bar];
            bool minor = bar == 0;
            targets.push_back({root % 12, (root + (minor ? 3 : 4)) % 12, (root + 7) % 12});
            for (int interval : {0, minor ? 3 : 4, 7, 12}) {
                auto n = pianoNote(bar, root, interval);
                auto begin = piano.frameAt(n.tick), end = piano.frameAt(n.tick + n.length);
                double hz = 440. * std::exp2((n.pitch - 69.) / 12.);
                for (size_t i = begin; i < end; ++i) {
                    double time = (double(i - begin)) / piano.sampleRate;
                    double phase = time * hz * 6.283185307179586;
                    double value = .14 * std::min({1., time * 260, (double(end - i)) / 1200.}) *
                                   std::exp(-time * 1.62) *
                                   (std::sin(phase) + .29 * std::sin(2 * phase) +
                                    .23 * std::exp(-5 * time) * std::sin(phase * 3.01));
                    piano.audio[i] += float(value * (1. - interval * .027));
                    piano.right[i] += float(value * (.58 + interval * .034));
                }
            }
        }
        s.lane().a = std::make_shared<Clip>(tapped);
        s.lanes[2].a = std::make_shared<Clip>(piano);
        auto dir = std::filesystem::path(condition) / std::to_string(k);
        REQUIRE(std::filesystem::create_directory(dir));
        auto p = proposal(s, false);
        if (condition == "wave" || condition == "hints") {
            auto request = Json::parse(p.body);
            auto& content = request["input"][0]["content"];
            bool stripped = false;
            for (auto it = content.begin(); it != content.end(); ++it) {
                if (condition == "wave") {
                    auto text = it->value("text", "");
                    auto index = text.find("Detected [absolute tick");
                    if (index == std::string::npos)
                        continue;
                    (*it)["text"] = text.substr(0, index);
                } else {
                    if (it->value("type", "") != "input_audio")
                        continue;
                    auto before = content.erase(it) - 1;
                    (*before)["prompt_cache_breakpoint"] = {{"mode", "explicit"}};
                }
                stripped = true;
                break;
            }
            REQUIRE(stripped);
            p.body = request.dump();
        }
        Invoice bill;
        auto result = compose(s, p, false, bill, [&](const auto& body) { return post(*key, body, {}); });
        auto save = [&](std::string name, const Bytes& bytes) {
            std::ofstream f(dir / name, std::ios::binary);
            f.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
            REQUIRE(f.good());
        };
        save("result.afterbar", saveSong(result));
        Json row{{"targets", targets}, {"usd", bill.total()}};
        int roots = 0, tones = 0;
        for (int t = 0; t < 3; t++) {
            auto& c = *result.lane().at(t + 2);
            save(std::to_string(t) + ".mid", laneMidi(result.lane(), c));
            REQUIRE(samePerformance(tapped, c));
            int j = 0;
            for (auto n : c.notes) {
                auto& chord = targets[size_t(n.tick / 3840)];
                if (j++ % 6 == 0)
                    roots += chord[0] == n.pitch % 12;
                tones += std::find(chord.begin(), chord.end(), n.pitch % 12) != chord.end();
            }
        }
        row["roots"] = roots;
        row["tones"] = tones;
        std::ofstream(dir / "result.json") << row.dump(2);
        std::cout << condition << " " << k << " roots " << roots << "/12 tones " << tones << "/72 USD " << bill.total()
                  << std::endl;
    }
}

TEST_CASE("Combine the saved one-key bass takes, two-step cut and original piano into a playable band",
          "[.one-key-band]") {
    auto open = [](std::string path) {
        std::ifstream in(path, std::ios::binary);
        REQUIRE(in.good());
        return readSong(Bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()});
    };
    auto drumSong = open("final/2/picked.afterbar");
    auto groove = drumSong.lane().selected();
    REQUIRE(groove);
    REQUIRE(groove->drums);
    REQUIRE(groove->bars == 2);
    for (int i = 0; i < 2; ++i) {
        auto s = open("inversions/" + std::to_string(i) + "/result.afterbar");
        auto& bass = s.lane();
        REQUIRE(bass.takes.size() == 3);
        auto cut = std::make_shared<Clip>(pickBars(bass, {2, 2, 3, 4}));
        bass.takes.push_back({cut, "One key",
                              "Try the fifth under bar two, then let the bass step back to the root in bar three.", 0,
                              standalone});
        bass.pick = 5;
        Clip kit{s.grid, 4}, keys{s.grid, 4};
        kit.drums = true;
        for (int offset : {0, groove->ticks()})
            for (auto n : groove->notes) {
                n.tick += offset;
                kit.notes.push_back(n);
            }
        s.lanes[0].a = std::make_shared<Clip>(kit);
        for (int bar = 0; bar < 4; ++bar)
            for (int interval : {0, bar == 0 ? 3 : 4, 7, 12})
                keys.notes.push_back(pianoNote(bar, progressions[i][bar], interval));
        auto& piano = s.lanes[2];
        auto source = piano.a;
        piano.a = std::make_shared<Clip>(keys);
        piano.setSound(source, SoundUse::full);
        s.removePart(3);
        auto dir = std::filesystem::path("inversions") / std::to_string(i);
        auto write = [&](std::string file, const Bytes& bytes) {
            std::ofstream out(dir / file, std::ios::binary);
            out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
            REQUIRE(out.good());
        };
        auto project = saveSong(s);
        CHECK(saveSong(readSong(project)) == project);
        write("One key.afterbar", project);
        auto all = bandMidi(s);
        auto tracks = splitMidi(all, s.grid);
        REQUIRE(tracks.size() == 3);
        for (auto& part : tracks) {
            const auto& lane = s.lanes.at(part.channel == 10 ? size_t{0} : size_t(part.channel));
            REQUIRE(lane.channel == part.channel);
            REQUIRE(lane.selected()->notes == part.clip->notes);
            write(lane.name + ".mid", laneMidi(lane, *lane.selected()));
        }
        write("Band.mid", all);
        s.lanes[0].kit = drums::Map(drums::Kit::addictiveDrums);
        write("Drums AD2.mid", laneMidi(s.lanes[0], kit));
    }
}
} // namespace
