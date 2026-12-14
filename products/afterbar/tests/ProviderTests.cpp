// SPDX-License-Identifier: AGPL-3.0-or-later
// What a request to the model carries and how its reply is read.

#include "Helpers.h"
#include <catch2/matchers/catch_matchers_exception.hpp>
#include <hba/core/test/environment.h>
#include <iostream>
#include "Provider.h"

using namespace afterbar;
using namespace afterbar::test;

namespace afterbar {
Json output(const Json&);
Clip parseScore(const Json&, Grid, const Plan&, std::string*, bool);
Json partials(const Clip&);
Json drumHits(const Clip&);
} // namespace afterbar

static Clip decode(const std::string& response, Grid grid, const Plan& plan) {
    return parseScore(output(Json::parse(response, nullptr, false)), grid, plan, nullptr, false);
}

// A held note, a second note that starts at tick 2880 with no drum beside it, and four 40 ms noise bursts: at
// ticks 480 and 2400, half as loud at 1440, and a fifth as loud at 2550, as an echo of the one before it.
static Clip heldNoteWithBursts() {
    Clip mix{{120, 4, 4}, 1, {}, std::vector<float>(96000), 48000};
    mix.right.resize(96000);
    for (int i = 0; i < 96000; ++i) {
        const float held = float(.3 * std::sin(6.283185307179586 * i * 220. / 48000.));
        const float late = i < 72000 ? 0.f : float(.3 * std::sin(6.283185307179586 * (i - 72000) * 110. / 48000.));
        mix.audio[size_t(i)] = held + late;
        mix.right[size_t(i)] = held - late;
    }
    unsigned seed = 59;
    auto burst = [&](int tick, float level) {
        const int start = tick * 25;
        for (int j = 0; j < 1920; ++j) {
            seed = seed * 1664525u + 1013904223u;
            const float noise = float(double(seed >> 8) / 8388608. - 1.) * level * float(std::exp(-j / 480.));
            mix.audio[size_t(start + j)] += noise;
            mix.right[size_t(start + j)] += noise;
        }
    };
    burst(480, .4f);
    burst(1440, .2f);
    burst(2400, .4f);
    burst(2550, .08f);
    return mix;
}

static Clip readPart(const std::string& response, Grid g, const Ask& plan) {
    auto body = Json::parse(response);
    for (auto& item : body["output"])
        if (item["type"] == "message") {
            auto part = Json::parse(item.at("content").at(0).at("text").get<std::string>()).at("parts").at(0);
            return decode(reply(Json{{"bars", part.at("bars")}}.dump()), g, plan);
        }
    throw std::runtime_error("No message returned");
}

TEST_CASE("The bridge request labels the music on both sides and demands exactly the gap") {
    const Clip a{{174, 4, 4}, 2, {{0, 36, 48, 99}, {3852, 42, 12, 65}}};
    const Clip b{{174, 4, 4}, 1, {{12, 38, 18, 110}}};
    const Ask plan{Mode::bridge, 4, true, "Half-time break"};
    const auto req = Json::parse(request(a, b, plan));
    CHECK(req.at("model") == "gpt-6.3-astra");
    CHECK(req.at("store") == false);
    auto content = req.at("input").at(0).at("content");
    auto text = content.dump();
    CHECK(text.find("Half-time break") != std::string::npos);
    CHECK(text.find(" A, ") < text.find(" B, "));
    CHECK(text.find("[[0,36,48,99],[12,42,12,65]]") != std::string::npos);
    CHECK(text.find("[[12,38,18,110]]") != std::string::npos);
    CHECK(text.find("384") != std::string::npos);
    const auto& format = req.at("text").at("format");
    CHECK(format.at("strict") == true);
    CHECK(format.at("schema").at("properties").at("parts").at("items").at("properties").at("bars").at("minItems") == 4);
    CHECK(format.at("schema").at("properties").at("parts").at("items").at("properties").at("bars").at("maxItems") == 4);
    CHECK_THROWS(request(a, {}, plan));
}

TEST_CASE("Real audio goes in a user content part, with a WAV header and no disk reference") {
    Clip a{{120, 4, 4}, 1, {}, std::vector<float>(96000, 0.25f), 48000};
    const auto req = Json::parse(request(a, {}, {Mode::transcribe, 1, false, {}}));
    const auto& msg = req.at("input").at(0);
    CHECK(msg.at("role") == "user");
    const auto& part = msg.at("content").at(1);
    CHECK(part.at("type") == "input_audio");
    CHECK(part.at("audio_url").get<std::string>().starts_with("data:audio/wav;base64,UklGR"));
    CHECK_FALSE(part.contains("file_id"));
}

TEST_CASE("Responses decoding keeps rests and ties across bar lines and rejects unplayable replies") {
    const Plan plan{Mode::part, 2, true};
    const Grid grid{174, 3, 4};
    auto read = [&](std::string text) { return decode(reply(text), grid, plan); };
    auto clip = read(R"({"bars":[[2856,36,48,118],[24,36,24,96]]})");
    REQUIRE(clip.notes.size() == 2);
    CHECK(clip.notes[1] == Note{2904, 36, 24, 96});
    CHECK(clip.drums);
    CHECK(read(R"({"bars":[[],[0,42,8,90]]})").notes[0].tick == 2880);
    for (auto bad : {"invalid", R"({"bars":[[]]})", R"({"bars":[[],[]]})", R"({"bars":[[0,36,12],[]]})",
                     R"({"bars":[[2880,36,12,60],[]]})", R"({"bars":[[0,128,12,60],[]]})",
                     R"({"bars":[[0,60,12,0],[]]})", R"({"bars":[[0.1,60,12,78],[]]})",
                     R"({"bars":[[0,36,48,98,24,36,12,104],[]]})", R"({"bars":[[],[2879,36,2,90]]})"})
        CHECK_THROWS(read(bad));
    CHECK_THROWS(decode(R"({"status":"incomplete","output":[]})", grid, plan));
    CHECK_THROWS(
        decode(R"({"status":"completed","output":[{"type":"message","content":[{"type":"refusal"}]}]})", grid, plan));
}

TEST_CASE("Split mix evidence names each sustained pitch with its place and side", "[partials]") {
    Clip mix{{120, 4, 4}, 1, {}, std::vector<float>(96000), 48000};
    mix.right.resize(96000);
    for (int i = 0; i < 96000; ++i) {
        const bool second = i >= 48000;
        const float tone = float(.4 * std::sin(6.283185307179586 * i * (second ? 329.6276 : 220.) / 48000.));
        (second ? mix.right : mix.audio)[size_t(i)] = tone;
    }
    // Each span is a start tick, an end tick, a pitch and a side from -10 (left) to 10 (right).
    // The measuring window is 240 ticks long here, so the change of note can read that much early or late.
    const auto spans = partials(mix);
    REQUIRE(spans.size() == 2);
    CHECK(spans[0][0] == 0);
    CHECK(std::abs(spans[0][1].get<int>() - 1920) <= 240);
    CHECK(spans[0][2] == 57);
    CHECK(spans[0][3] == -10);
    CHECK(std::abs(spans[1][0].get<int>() - 1920) <= 240);
    CHECK(spans[1][1] == 3840);
    CHECK(spans[1][2] == 64);
    CHECK(spans[1][3] == 10);
}

TEST_CASE("Split mix evidence lists each drum hit with its level, and no note attack", "[hits]") {
    // Each hit is a tick and its level in dB below the loudest.
    const auto list = drumHits(heldNoteWithBursts());
    INFO(list.dump());
    REQUIRE(list.size() == 4);
    const std::array ticks{480, 1440, 2400, 2550}, levels{0, -6, 0, -14};
    for (size_t i = 0; i < 4; ++i) {
        CHECK(std::abs(list[i][0].get<int>() - ticks[i]) <= 4);
        CHECK(std::abs(list[i][1].get<int>() - levels[i]) <= 1);
    }
    // Nothing above 4 kHz can be measured in a recording sampled below 12 kHz.
    const Clip narrow{{120, 4, 4}, 1, {}, std::vector<float>(16000, .1f), 8000};
    CHECK(drumHits(narrow).empty());
    // A loop cut while a note sounds starts at full level. That is no hit.
    Clip cut{{120, 4, 4}, 1, {}, std::vector<float>(96000), 48000};
    for (int i = 0; i < 96000; ++i)
        cut.audio[size_t(i)] = float(.5 * std::cos(6.283185307179586 * i * 220. / 48000.));
    CHECK(drumHits(cut).empty());
}

TEST_CASE("A Split mix request carries the drum hits beside the pitch lines, and no list when there are none") {
    const auto text = [](const Clip& mix) {
        return Json::parse(request(mix, {}, {Mode::extract, 1, false, {}}))["input"][0]["content"].dump();
    };
    const auto mix = heldNoteWithBursts();
    const auto with = text(mix);
    CHECK(with.find("Measured sustained spectral lines") != std::string::npos);
    CHECK(with.find("Measured sharp rises above 4 kHz [absolute tick, dB below the loudest]") != std::string::npos);
    CHECK(with.find(drumHits(mix).dump()) != std::string::npos);
    Clip tone = mix;
    for (int i = 0; i < 96000; ++i)
        tone.audio[size_t(i)] = tone.right[size_t(i)] = float(.3 * std::sin(6.283185307179586 * i * 220. / 48000.));
    const auto without = text(tone);
    CHECK(without.find("Measured sustained spectral lines") != std::string::npos);
    CHECK(without.find("Measured sharp rises") == std::string::npos);
}

TEST_CASE("An empty reply reads the same whatever the status") {
    for (long status : {200L, 401L, 403L, 429L, 500L}) {
        std::string expected;
        try {
            checkResponse(status, 0);
        } catch (const std::exception& e) {
            expected = e.what();
        }
        REQUIRE_FALSE(expected.empty());
        CHECK_THROWS_WITH(responseBody(status, "application/json", ""), expected);
    }
}

TEST_CASE("A cancelled request cannot leave this machine") {
    std::stop_source stop;
    stop.request_stop();
    CHECK_THROWS_WITH(post("test", "{}", stop.get_token()), "Cancelled.");
    CHECK_THROWS_WITH(post("", "{}", {}), "Enter an OpenAI API key.");
}

TEST_CASE("Astra writes a drum continuation, a bridge, a new line and transcribes a known recording", "[.live]") {
    const auto key = hba::core::test::environment("OPENAI_API_KEY");
    REQUIRE(key);
    Clip a{
        {120, 4, 4}, 1, {{0, 36, 16, 110}, {48, 42, 8, 80}, {96, 38, 16, 110}, {192, 36, 16, 101}, {288, 38, 12, 114}}};
    a.drums = true;
    Clip b{{120, 4, 4}, 1, {{0, 48, 96, 100}, {96, 52, 96, 100}, {192, 55, 96, 100}, {288, 59, 96, 100}}};
    Clip c{{120, 4, 4}, 1, {{0, 57, 192, 100}, {192, 60, 192, 100}}};
    for (auto* part : {&a, &b, &c})
        for (auto& n : part->notes) {
            n.tick *= 10;
            n.length *= 10;
        }
    Clip wav{{120, 4, 4}, 1, {}, std::vector<float>(96000), 48000};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 18000; ++j)
            wav.audio[size_t(i * 24000 + j)] =
                float(0.45 * std::sin(6.283185307179586 * j * 440.0 / 48000.0) * std::exp(-j / 12000.));
    auto exercise = [&](const char* name, const Clip& from, const Clip& to, const Ask& plan) {
        auto response = post(*key, request(from, to, plan), {});
        auto json = Json::parse(response);
        std::cout << name << " " << json.at("model") << " tokens " << json["usage"]["input_tokens"] << "/"
                  << json["usage"]["output_tokens"] << std::endl;
        const auto clip = readPart(response, from.grid, plan);
        for (auto n : clip.notes)
            std::cout << n.tick << "/" << n.pitch << "/" << n.length << "/" << n.velocity << " ";
        std::cout << std::endl;
        CHECK(clip.bars == plan.bars);
        CHECK_FALSE(clip.notes.empty());
    };
    SECTION("continue") {
        exercise("continue", a, {},
                 {Mode::continuation, 2, true, "Keep the backbeat, break up the kicks and add a short fill."});
    }
    SECTION("bridge") {
        exercise("bridge", b, c, {Mode::bridge, 1, false, "Use a monophonic bass walk to approach the target."});
    }
    SECTION("part") { exercise("part", a, {}, {Mode::part, 1, false, "Syncopated bass in C minor over these drums."}); }
    SECTION("audio") {
        exercise("audio", wav, {},
                 {Mode::transcribe, 1, false, "Estimate the pitch and timing of the individual tones."});
    }
}

TEST_CASE("The model sees measured attacks, not a guessed octave or a silent extra note") {
    Clip clip{{120, 4, 4}, 1, {}, std::vector<float>(96000), 48000};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 18000; ++j)
            clip.audio[size_t(i * 24000 + j)] =
                float(0.45 * std::sin(6.283185307179586 * j * 440. / 48000) * std::exp(-j / 12000.));
    const auto text = Json::parse(request(clip, {}, {Mode::transcribe, 1, false, {}}))["input"][0]["content"][0]["text"]
                          .get<std::string>();
    CHECK(text.find("[[0,69],[960,69],[1920,69],[2880,69]]") != std::string::npos);
}

TEST_CASE("Astra continues two minutes of MIDI and reads a changing pitch from audio", "[.measure]") {
    const auto key = hba::core::test::environment("OPENAI_API_KEY");
    REQUIRE(key);
    SECTION("long MIDI") {
        Clip clip{{174, 4, 4}, 87};
        clip.drums = true;
        for (int i = 0; i < 87; ++i) {
            const int t = i * 3840;
            for (auto n : std::array<Note, 6>{{{0, 36, 14, 110},
                                               {48, 42, 8, 80},
                                               {96, 38, 12, 114},
                                               {168, 42, 12, 79},
                                               {216, 36, 14, 102},
                                               {288, 38, 12, 106}}}) {
                n.tick = n.tick * 10 + t;
                n.length *= 10;
                clip.notes.push_back(n);
            }
            if (i % 4 == 3)
                clip.notes.push_back({t + 3600, 38, 120, 58});
        }
        const Ask plan{Mode::continuation, 4, true, "Keep the DnB groove. End with a one-beat fill."};
        const auto response = post(*key, request(clip, {}, plan), {});
        const auto score = readPart(response, clip.grid, plan);
        std::cout << clip.notes.size() << " in, " << score.notes.size() << " out. "
                  << Json::parse(response)["usage"].dump() << std::endl;
        CHECK(score.bars == 4);
        CHECK(score.drums);
        CHECK(readMidi(midiFile(score), {}).notes == score.notes);
    }
    SECTION("changing pitches") {
        Clip clip{{120, 4, 4}, 1, {}, std::vector<float>(88200), 44100};
        const std::array<int, 4> pitches{57, 60, 64, 69};
        for (int i = 0; i < 4; ++i) {
            double hz = 440. * std::exp2((pitches[size_t(i)] - 69) / 12.);
            for (int j = 0; j < 16538; ++j)
                clip.audio[size_t(i * 22050 + j)] =
                    float(0.45 * std::sin(6.283185307179586 * j * hz / 44100.) * std::exp(-j / 12000.));
        }
        const Ask plan{Mode::transcribe, 1, false, "Transcribe the isolated notes."};
        auto score = readPart(post(*key, request(clip, {}, plan), {}), clip.grid, plan);
        for (auto n : score.notes)
            std::cout << n.tick << "/" << n.pitch << "/" << n.length << "/" << n.velocity << " ";
        std::cout << std::endl;
        REQUIRE(score.notes.size() == 4);
        for (int i = 0; i < 4; ++i) {
            CHECK(score.notes[size_t(i)].pitch == pitches[size_t(i)]);
            CHECK(score.notes[size_t(i)].tick == i * 960);
        }
    }
}

TEST_CASE("Attack positions and periodicity follow the signal inside a partially silent analysis window") {
    for (int rate : {44100, 48000}) {
        Clip clip{{120, 4, 4}, 1, {}, std::vector<float>(size_t(rate * 2)), double(rate)};
        const std::array<int, 4> pitches{57, 60, 64, 69};
        for (int i = 0; i < 4; ++i) {
            double hz = 440. * std::exp2((pitches[size_t(i)] - 69) / 12.);
            for (int j = 0; j < rate * 3 / 8; ++j)
                clip.audio[size_t(i * rate / 2 + j)] =
                    float(0.45 * std::sin(6.283185307179586 * j * hz / rate) * std::exp(-j / 12000.));
        }
        auto msg = Json::parse(request(clip, {}, {Mode::transcribe, 1, false, {}}))["input"][0]["content"][0]["text"]
                       .get<std::string>();
        CHECK(msg.find("[[0,57],[960,60],[1920,64],[2880,69]]") != std::string::npos);
    }
}

TEST_CASE("A drum result must stay on the GM percussion map") {
    const auto phrase = reply(R"({"bars":[[0,32,12,80]]})");
    CHECK_THROWS(decode(phrase, {}, {Mode::part, 1, true}));
    CHECK(decode(phrase, {}, {Mode::part, 1, false}).notes.front().pitch == 32);
}
