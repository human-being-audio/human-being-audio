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
struct Study {
    int bpm;
    std::array<int, 4> answer;
};
constexpr Study studies[] = {{120, {0, 1, 1, 0}}, {162, {1, 1, 0, 1}}, {97, {0, 0, 1, 0}}};

Song backing(Study study, bool open) {
    Song s;
    s.mode = Mode::part;
    s.bars = 2;
    s.grid.bpm = study.bpm;
    s.lanes.resize(3);
    s.lanes[2].name = "Keys";
    Clip chord{s.grid, 2};
    for (int i = 0; i < 8; ++i)
        for (int pitch : {60, 63, 67})
            chord.notes.push_back({i * 960, pitch - (i >= 4 ? 5 : 0), 216, i % 2 ? 81 : 101});
    s.lanes[2].a = std::make_shared<Clip>(chord);
    s.brief = open ? "Play a syncopated fingerstyle bass response in the spaces left by the keys. Leave room for any "
                     "echoes, keep it sparse and make a little variation in bar two."
                   : "Add short round bass answers. In each half-bar play exactly one note on the quieter eighth-note "
                     "offbeat of the two, leaving any keyboard echo clear. Stay in the pocket.";
    return s;
}
Clip bounce(const Clip& midi, Study study, int flip) {
    Clip c{midi.grid, 2};
    c.sampleRate = 24000;
    c.audio.resize(c.frameAt(c.ticks()));
    c.right.resize(c.audio.size());
    for (auto n : midi.notes) {
        int beat = n.tick / 960;
        double hz = 440. * std::exp2((n.pitch - 69.) / 12.);
        for (int echo = 0; echo <= 1; echo++) {
            if (echo && beat % 2 == (study.answer[size_t(beat / 2)] ^ flip))
                continue;
            size_t begin = c.frameAt(n.tick + echo * 480), end = c.frameAt(n.tick + echo * 480 + 350);
            for (size_t j = begin; j < end; ++j) {
                double t = (double(j - begin)) / c.sampleRate;
                double a = 6.283185307179586 * t * hz;
                double envelope = std::min({1., t * 550, (double(end - j)) / 160.}) * std::exp(-t * 11.);
                float v = float(.0018 * n.velocity * envelope *
                                (std::sin(a) + .26 * std::sin(2 * a) + .09 * std::sin(3 * a)));
                c.audio[j] += v * (echo ? .40f : 1.f);
                c.right[j] += v * (echo ? .83f : .86f);
            }
        }
    }
    return c;
}

void setCondition(Proposal& p, std::string_view condition) {
    auto payload = Json::parse(p.body);
    auto& content = payload["input"][0]["content"];
    auto it = std::find_if(content.begin(), content.end(),
                           [](auto& item) { return item.value("text", "").starts_with("Quiet spans"); });
    REQUIRE(it != content.end());
    if (condition == "measured")
        return;
    if (condition == "guidance")
        (*it)["text"] = std::string(SpaceMap::guidance);
    else
        content.erase(it);
    p.body = payload.dump();
}

TEST_CASE("Measure bass responses against counterbalanced keyboard echoes", "[.listening]") {
    const auto key = hba::core::test::environment("OPENAI_API_KEY");
    const auto arm = hba::core::test::environment("AFTERBAR_STUDY");
    REQUIRE(key);
    REQUIRE(arm);
    std::string condition = *arm;
    REQUIRE((condition == "midi" || condition == "print" || condition == "guidance" || condition == "measured"));
    bool audio = condition != "midi";
    auto folder = std::filesystem::path(condition);
    REQUIRE(std::filesystem::create_directory(folder));
    double cost = 0;
    for (int i = 0; i < 6; i++) {
        auto study = studies[i % 3];
        for (int side = 0; side < (audio ? 2 : 1); side++) {
            int flip = audio ? side ^ (i % 2) : 0;
            auto s = backing(study, i >= 3);
            auto& keys = s.lanes[2];
            auto print = std::make_shared<Clip>(bounce(*keys.a, study, flip));
            if (audio)
                keys.setSound(print, SoundUse::full);
            auto p = proposal(s, false);
            if (audio)
                setCondition(p, condition);
            auto id = std::to_string(i) + "-" + std::to_string(flip);
            Invoice bill;
            auto result = compose(s, p, false, bill, [&](auto& body) { return post(*key, body, {}); });
            cost += bill.total();
            auto& bass = *result.lane().selected();
            Json row{{"trial", i},       {"side", flip},        {"bpm", study.bpm},
                     {"brief", s.brief}, {"usd", bill.total()}, {"idea", result.lane().takes.back().idea}};
            for (int group = 0; group < 4; ++group)
                row["answers"].push_back(1920 * group + 480 + (study.answer[size_t(group)] ^ flip) * 960);
            for (auto n : bass.notes)
                row["notes"].push_back({n.tick, n.pitch, n.length, n.velocity});
            for (auto u : bill.calls)
                row["usage"].push_back({u.input, u.read, u.written, u.output});
            std::ofstream file(folder / (id + ".json"));
            file << row.dump(2) << std::endl;
            REQUIRE(file.good());
            auto save = [&](std::string extension, const Bytes& bytes) {
                std::ofstream out(folder / (id + extension), std::ios::binary);
                out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
                REQUIRE(out.good());
            };
            save(".mid", laneMidi(result.lane(), bass));
            save(".afterbar", saveSong(result));
            std::cout << condition << " " << id << " cost so far " << cost << " USD  " << row["notes"].dump()
                      << std::endl;
        }
    }
}

TEST_CASE("A second instrument answers one ringing mallet in 7/8", "[.listening-odd]") {
    const auto key = hba::core::test::environment("OPENAI_API_KEY");
    REQUIRE(key);
    REQUIRE(std::filesystem::create_directory("odd"));
    Song s;
    s.focus = 0;
    s.mode = Mode::part;
    s.bars = 4;
    s.grid = {137.3, 7, 8};
    s.brief = "One short sidestick on GM 37 per bar in 7/8 grouped 2+2+3. Answer in the single quiet eighth "
              "immediately after the mallet that is damped early. Leave ringing notes alone.";
    auto& lane = s.lanes[3];
    lane.name = "Mallet";
    Clip part{s.grid, 4};
    for (int bar = 0; bar < 4; ++bar)
        for (int i = 0; i < 3; ++i)
            part.notes.push_back({bar * 3360 + i * 960, 62 + i * 3, 160, 88});
    lane.a = std::make_shared<Clip>(part);
    double total = 0;
    for (int take = 0; take < 5; ++take) {
        int side = take == 1 || take == 3;
        auto quiet = side ? std::array{1440, 480, 1440, 480} : std::array{480, 1440, 480, 1440};
        if (take) {
            auto wav = std::make_shared<Clip>(Clip{s.grid, 4});
            wav->sampleRate = 24000;
            wav->audio.resize(wav->frameAt(part.ticks()));
            for (auto n : part.notes) {
                bool damp = n.tick % 3360 + 480 == quiet[size_t(n.tick / 3360)];
                size_t begin = wav->frameAt(n.tick), end = wav->frameAt(n.tick + (damp                    ? 390
                                                                                  : n.tick % 3360 == 1920 ? 1440
                                                                                                          : 960));
                double hz = 440. * std::exp2((n.pitch - 69.) / 12.);
                for (size_t i = begin; i < end; ++i) {
                    double t = (double(i - begin)) / wav->sampleRate;
                    double a = 6.283185307179586 * hz * t;
                    wav->audio[i] = float(.35 * std::exp(-2 * t) * std::min({1., 500 * t, (double(end - i)) / 360.}) *
                                          (std::sin(a) + .5 * std::exp(-22 * t) * std::sin(a * 4.08)));
                }
            }
            lane.setSound(wav, SoundUse::full);
        }
        auto p = proposal(s, false);
        if (take)
            setCondition(p, take <= 2 ? "print" : "measured");
        Invoice bill;
        auto result = compose(s, p, false, bill, [&](auto& body) { return post(*key, body, {}); });
        total += bill.total();
        auto bytes = saveSong(result);
        std::ofstream out("odd/" + std::to_string(take) + ".afterbar", std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
        REQUIRE(out.good());
        Json actual = Json::array();
        for (auto n : result.lane().selected()->notes)
            actual.push_back({n.tick / 3360, n.tick % 3360, n.pitch, n.length});
        std::cout << take << " expected " << Json(quiet).dump() << " actual " << actual.dump() << " USD "
                  << bill.total() << " total " << total << std::endl;
    }
}
} // namespace
