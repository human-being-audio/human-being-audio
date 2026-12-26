// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include <catch2/matchers/catch_matchers_string.hpp>
#include <catch2/matchers/catch_matchers.hpp>
#include "Studio.h"
#include "Provider.h"
#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>
#include <limits>
using namespace afterbar;
using Json = nlohmann::json;

static Clip phrase(int pitch = 48, int bars = 1) {
    return {{120, 4, 4}, bars, {{0, pitch, 471, 112}, {966, pitch + 2, 489, 99}}};
}
TEST_CASE("Choosing a take affects one lane. Undo and redo keep the whole band and branching drops redo.") {
    Book book;
    auto song = book.get();
    song.lanes[0].a = std::make_shared<Clip>(phrase());
    song.lanes[1].add(phrase(40), "First");
    book.push(song);
    song.lanes[1].add(phrase(43), "Reply");
    book.push(song);
    CHECK(book.get().lanes[1].selected()->notes.front().pitch == 43);
    book.undo();
    REQUIRE(book.get().lanes[1].takes.size() == 1);
    CHECK(book.get().lanes[0].a == song.lanes[0].a);
    book.redo();
    REQUIRE(book.get().lanes[1].takes.size() == 2);
    book.undo();
    song = book.get();
    song.lanes[1].mute = true;
    book.push(song);
    CHECK_FALSE(book.canRedo());
}

#include "Compose.h"
TEST_CASE("All four stems precede the shared cache breakpoint. Only the target changes on substitution.") {
    Song song;
    song.mode = Mode::replace;
    for (int i = 0; i < 4; ++i)
        song.lanes[size_t(i)].a = std::make_shared<Clip>(phrase(40 + 5 * i));
    auto bass = proposal(song, false);
    song.focus = 2;
    auto chords = proposal(song, false);
    auto a = Json::parse(bass.body), b = Json::parse(chords.body);
    const auto& parts = a["input"][0]["content"];
    REQUIRE(parts.size() == 5);
    for (int i = 0; i < 4; ++i)
        CHECK(parts[size_t(i)] == b["input"][0]["content"][size_t(i)]);
    CHECK(parts[3]["prompt_cache_breakpoint"]["mode"] == "explicit");
    CHECK(a["prompt_cache_options"]["mode"] == "explicit");
    CHECK(parts[4] != b["input"][0]["content"][4]);
    CHECK(bass.targets == std::vector<int>{1});
    CHECK(chords.targets == std::vector<int>{2});
    CHECK(proposal(song, true).targets.size() == 4);
}
TEST_CASE("Cached reads, writes and ordinary tokens are disjoint including long prompts") {
    CHECK(std::abs(Usage{2400, 1600, 400, 300}.usd() - 0.01984) < 1e-8);
    CHECK(std::abs(Usage{300000, 0, 0, 1000}.usd() - 4.86) < 1e-8);
}

static std::string completion(Json outputs) {
    auto body = Json::parse(
        R"({"status":"completed","usage":{"input_tokens":2400,"input_tokens_details":{"cached_tokens":1600,"cache_write_tokens":400},"output_tokens":300},"output":[{"type":"message","content":[{"type":"output_text"}]}]})");
    body["output"][0]["content"][0]["text"] = Json{{"parts", outputs}}.dump();
    return body.dump();
}
TEST_CASE("A simultaneous mono chord requires a choice and an opt-in review receives the failed notes") {
    Song s;
    s.lane().a = std::make_shared<Clip>(phrase());
    s.bars = 1;
    auto bad = Json::parse(
        R"([{"track":2,"title":"Arc","idea":"Leave space on beat two","bars":[[0,40,480,102,0,43,120,93]]}])");
    auto good = bad;
    good[0]["bars"][0][2] = 220;
    good[0]["bars"][0][4] = 240;
    auto req = proposal(s, false);
    Invoice bill;
    auto rejected = [&](const std::string&) { return completion(bad); };
    CHECK_THROWS(compose(s, req, false, bill, rejected));
    REQUIRE(bill.calls.size() == 1);
    Invoice checked;
    int step = 0;
    auto result = compose(s, req, true, checked, [&](const std::string& body) {
        if (step++ == 0)
            return completion(bad);
        CHECK(body.find("monophonic overlap") != std::string::npos);
        CHECK(body.find("0,40,480") != std::string::npos);
        return completion(good);
    });
    CHECK(result.lane().selected()->notes[0].length == 220);
    CHECK(result.lane().takes.back().idea == "Leave space on beat two");
    CHECK(checked.calls.size() == 2);
    CHECK(std::abs(checked.total() - 0.03968) < 1e-7);
    CHECK(s.lane().takes.empty());
    Invoice wrong;
    good[0]["track"] = 1;
    CHECK_THROWS(compose(s, req, false, wrong, [&](const auto&) { return completion(good); }));
}

TEST_CASE("A project carries the selected alternatives, source audio, settings and ideas across instances") {
    Song song;
    song.grid = {120, 4, 4};
    song.lane().a = std::make_shared<Clip>(Clip{song.grid, 1, {}, std::vector<float>(48000, 0.2f), 24000});
    song.lane().b = std::make_shared<Clip>(phrase(51));
    song.lane().add(phrase(42), "Bass", "Anticipate beat three", 0.044);
    const auto keyless = saveSong(song);
    CHECK(readSong(keyless).lane().takes[0].key.empty());
    song.lane().takes[0].key = "F# minor";
    song.lanes[3].mute = true;
    song.brief = "Late hats";
    auto bytes = saveSong(song);
    auto loaded = readSong(bytes);
    CHECK(loaded.lane().takes[0].key == "F# minor");
    auto overlong = song;
    overlong.lane().takes[0].key = std::string(takeKeyBytes + 1, 'm');
    CHECK_THROWS(readSong(saveSong(overlong)));
    CHECK(loaded.lane().a->audio == song.lane().a->audio);
    CHECK(loaded.lane().b->notes == song.lane().b->notes);
    CHECK(loaded.lane().selected()->notes == phrase(42).notes);
    CHECK(loaded.lane().takes[0].idea == "Anticipate beat three");
    CHECK(loaded.lanes[3].mute);
    CHECK(loaded.brief == song.brief);
    CHECK(bytes.size() <= song.encodedBound());
    bytes.resize(bytes.size() / 2);
    CHECK_THROWS(readSong(bytes));
    CHECK_THROWS(readSong(midiFile(phrase(39))));
}

TEST_CASE("A project saved a few frames off its bars by a rounded tempo opens at their length") {
    constexpr size_t expected = 529'655; // eight bars at 174 BPM and 48 kHz
    auto saved = [](size_t frames) {
        Song song;
        song.grid = {174, 4, 4};
        song.lane().a = std::make_shared<Clip>(Clip{song.grid, 8, {}, std::vector<float>(frames, .2f), 48000});
        auto stereo = *song.lane().a;
        stereo.right.assign(frames, .1f);
        song.lane().b = std::make_shared<Clip>(std::move(stereo));
        return saveSong(song);
    };
    for (size_t frames : {expected - 30, expected, expected + 30}) {
        CAPTURE(frames);
        const auto song = readSong(saved(frames));
        for (const auto& clip : {song.lane().a, song.lane().b}) {
            REQUIRE(clip->audio.size() == expected);
            CHECK(clip->audio[expected - 31] == .2f);
            CHECK(clip->audio.back() == (frames < expected ? 0.f : .2f));
        }
        CHECK(song.lane().a->right.empty());
        CHECK(song.lane().b->right.size() == expected);
    }
    for (size_t frames : {expected - 1000, expected + 1000, expected / 2})
        CHECK_THROWS_WITH(readSong(saved(frames)), "Invalid project recording.");
}

TEST_CASE("A project saved with samples that are not numbers opens with silence in their place") {
    constexpr float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    Song song;
    song.grid = {120, 4, 4};
    Clip recording{song.grid, 1, {}, std::vector<float>(96'000), 48000};
    for (size_t i = 0; i < recording.audio.size(); ++i)
        recording.audio[i] = .5f * std::sin(.01f * float(i));
    recording.right.assign(recording.audio.size(), -.25f);
    auto left = recording.audio, right = recording.right;
    recording.audio[0] = nan;
    recording.audio[200] = inf;
    recording.right[300] = -inf;
    recording.right.back() = nan;
    left[0] = left[200] = right[300] = right.back() = 0.f;
    song.lane().a = std::make_shared<Clip>(recording);
    recording.right.clear();
    song.lane().b = std::make_shared<Clip>(std::move(recording));
    const auto reopened = readSong(saveSong(song));
    REQUIRE(reopened.lane().a);
    CHECK(reopened.lane().a->audio == left);
    CHECK(reopened.lane().a->right == right);
    REQUIRE(reopened.lane().b);
    CHECK(reopened.lane().b->audio == left);
    CHECK(reopened.lane().b->right.empty());
}

TEST_CASE("A project with an overlong recording or unreadable take details does not open") {
    Song song;
    song.grid = {120, 4, 4};
    song.lane().a = std::make_shared<Clip>(Clip{song.grid, 76, {}, std::vector<float>(1'216'000, 0.2f), 8000});
    CHECK_THROWS_WITH(readSong(saveSong(song)), "Invalid project recording.");
    song.lane().a = std::make_shared<Clip>(Clip{song.grid, 75, {}, std::vector<float>(1'200'000, 0.2f), 8000});
    song.lane().add(phrase(42), "Bass", "Anticipate beat three", 0.044);
    const auto saved = Json::from_cbor(saveSong(song));
    CHECK_NOTHROW(readSong(Json::to_cbor(saved)));
    auto broken = [&](const char* field, Json value) {
        auto j = saved;
        j["tracks"][size_t(song.focus)]["takes"][0][field] = std::move(value);
        return Json::to_cbor(j);
    };
    for (const auto& bytes : {broken("name", std::string(257, 'n')), broken("idea", std::string(1025, 'i')),
                              broken("cost", -0.01), broken("cost", std::numeric_limits<double>::quiet_NaN()),
                              broken("cost", std::numeric_limits<double>::infinity())})
        CHECK_THROWS_WITH(readSong(bytes), "Invalid take details.");
    CHECK_NOTHROW(readSong(broken("name", std::string(256, 'n'))));
    CHECK_THROWS(song.lane().add(phrase(42), std::string(257, 'n')));
    CHECK_THROWS(song.lane().add(phrase(42), "Bass", std::string(1025, 'i')));
}

TEST_CASE("A session file nested without end is refused, not read until the stack runs out") {
    const auto refused = "Unsupported Afterbar session.";
    // An array of one, an array of any length, one with more elements than the file has bytes, and a map's value.
    const std::vector<Bytes> openings{
        {0x81}, {0x9f}, {0x9b, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff}, {0xa1, 0x00}};
    for (const auto& opening : openings) {
        Bytes bytes;
        for (int i = 0; i < 400'000; ++i)
            bytes.insert(bytes.end(), opening.begin(), opening.end());
        CHECK_THROWS_WITH(readSong(bytes), refused);
        // The same inside a session that is otherwise whole.
        auto whole = Json::to_cbor(Json{{"afterbar", 2}, {"tracks", nullptr}});
        whole.pop_back();
        whole.insert(whole.end(), bytes.begin(), bytes.end());
        CHECK_THROWS_WITH(readSong(whole), refused);
    }
}

TEST_CASE("A reply that is not the expected JSON reads as one plain sentence") {
    Song s;
    s.lane().a = std::make_shared<Clip>(phrase());
    s.bars = 1;
    const auto req = proposal(s, false);
    const auto plain = "OpenAI returned an unexpected response. No notes imported.";
    for (const char* reply : {"<html>Bad gateway</html>", R"({"status":"completed"})",
                              R"({"status":"completed","output":[{"content":[]}]})"}) {
        Invoice bill;
        CHECK_THROWS_WITH(compose(s, req, false, bill, [&](const auto&) { return std::string(reply); }), plain);
    }
    auto wav = std::make_shared<Clip>(Clip{s.grid, 1, {}, std::vector<float>(16000, .1f), 8000});
    Invoice bill;
    CHECK_THROWS_WITH(
        discover(wav, bill, [](auto&) { return completion(Json::parse(R"([{"name":"Bass","character":"Round."}])")); }),
        plain);
}

#include <juce_audio_formats/juce_audio_formats.h>
TEST_CASE("A mixed-length SMF preserves lane names, channels, individual rests and the longest end") {
    Song s;
    for (int i = 0; i < 4; ++i)
        s.lanes[size_t(i)].add(phrase(40 + i, i + 1), "A");
    s.lanes[1].mute = true;
    auto bytes = bandMidi(s);
    juce::MemoryInputStream in(bytes.data(), bytes.size(), false);
    juce::MidiFile f;
    int type = -1;
    REQUIRE(f.readFrom(in, true, &type));
    CHECK(type == 1);
    REQUIRE(f.getNumTracks() == 4);
    CHECK(f.getTrack(0)->getEndTime() == 15360);
    CHECK(f.getTrack(1)->getEndTime() == 3840);
    CHECK(f.getTrack(2)->getEndTime() == 11520);
    CHECK(f.getTrack(3)->getEndTime() == 15360);
    CHECK(f.getTrack(2)->getEventPointer(0)->message.getTextFromTextMetaEvent() == "Chords");
    CHECK(f.getTrack(1)->getEventPointer(1)->message.getChannel() == 10);
    CHECK(f.getTrack(2)->getEventPointer(1)->message.getChannel() == 2);
    auto restored = splitMidi(bytes, {});
    REQUIRE(restored.size() == 3);
    CHECK(restored[0].clip->bars == 1);
    CHECK(restored[2].channel == 3);
    CHECK(restored[2].clip->notes == phrase(43).notes);
    s.lanes[2].channel = 10;
    CHECK_THROWS(bandMidi(s));
}

#include "Preview.h"
TEST_CASE("Bridge scheduling matches audio and MIDI sections, stops at the landing, and mix honours solo") {
    Song s;
    s.mode = Mode::bridge;
    s.lane().a = std::make_shared<Clip>(Clip{{120, 4, 4}, 1, {}, std::vector<float>(48000, .5f), 24000});
    s.lane().add(phrase(40, 2), "Movement");
    s.lane().b = std::make_shared<Clip>(phrase(48));
    s.lanes[0].a = s.lane().b;
    auto path = timeline(s, Listen::context);
    REQUIRE(path.size() == 3);
    CHECK(path[1].offset == 3840);
    CHECK(path[2].offset == 11520);
    Preview preview;
    preview.start(path, 48000);
    std::vector<float> out(384000);
    preview.mix(out.data(), nullptr, int(out.size()), 48000);
    CHECK(out[48000] > 0);
    CHECK(out[96500] != 0);
    CHECK(out[288500] != 0);
    CHECK(preview.position.load() == -1);
    CHECK(timeline(s, Listen::mix).size() == 2);
    s.lanes[0].solo = true;
    CHECK(timeline(s, Listen::mix).size() == 1);
    CHECK(timeline(s, Listen::mix)[0].clip == s.lanes[0].a);
}

TEST_CASE("Channel capture routes coincident pitches independently and rejects unassigned channels") {
    Capture in;
    auto grid = Clock{true, 120, 0, 0, 4, 4};
    in.arm(1, false, 48000, {10, 1, 2, 3});
    REQUIRE(in.begin(grid, 96000, 48000));
    for (int ch : {10, 1, 2, 3})
        in.midi(0, 143 + ch, 40, 91);
    for (int ch : {10, 1, 2, 3})
        in.midi(1000 * ch, 127 + ch, 40, 0);
    in.end();
    auto clips = in.takeBand();
    for (int i = 0; i < 4; ++i) {
        REQUIRE(clips[size_t(i)].notes.size() == 1);
        CHECK(clips[size_t(i)].notes.front().length == std::array{400, 40, 80, 120}[size_t(i)]);
        CHECK(clips[size_t(i)].drums == (i == 0));
    }
    CHECK_THROWS(in.arm(1, false, 48000, {10, 1, 2, 2}));
    in.arm(1, false, 48000, {10, 1, 2, 3});
    REQUIRE(in.begin(grid, 96000, 48000));
    in.midi(0, 148, 48, 80);
    in.end();
    CHECK(in.state() == State::channels);
}

TEST_CASE("The band reaches each new section on one downbeat, padding unequal tails with silence") {
    auto s = exampleSong();
    s.lanes[1].a = std::make_shared<Clip>(Clip{s.grid, 1, {{0, 33, 210, 80}}});
    auto path = timeline(s, Listen::song);
    REQUIRE(path.size() == 12);
    for (auto& segment : path)
        CHECK(segment.offset == s.grid.ticks() * (segment.slot == 0 ? 0 : segment.slot == 1 ? 6 : 2));
    s.lanes[0].mute = true;
    REQUIRE(timeline(s, Listen::song).size() == 9);
}

TEST_CASE("Estimates reflect exact repeated-bar references and include an optional correction") {
    Song s;
    s.bars = 2;
    auto clip = phrase(56, 32);
    for (int i = 1; i < clip.bars; ++i)
        for (int j = 0; j < 2; ++j) {
            auto n = clip.notes[size_t(j)];
            n.tick += 3840 * i;
            clip.notes.push_back(n);
        }
    s.lane().a = std::make_shared<Clip>(clip);
    auto repeated = forecast(s, false, false);
    CHECK(forecast(s, false, true) >= repeated * 2);
    for (size_t i = 0; i < clip.notes.size(); ++i)
        clip.notes[i].velocity = int(i) + 1;
    s.lane().a = std::make_shared<Clip>(clip);
    CHECK(forecast(s, false, false) > repeated);
}

TEST_CASE("Song export uses the same section boundaries as the audition for all four lanes") {
    auto s = exampleSong();
    s.lanes[1].a = std::make_shared<Clip>(Clip{s.grid, 1, {{0, 33, 210, 80}}});
    auto parts = splitMidi(bandMidi(s, true), {});
    REQUIRE(parts.size() == 4);
    for (int i = 0; i < 4; ++i) {
        auto& lane = s.lanes[size_t(i)];
        auto& c = *parts[size_t(i)].clip;
        CHECK(c.bars == 7);
        REQUIRE(c.notes.size() == lane.a->notes.size() + lane.b->notes.size() + lane.selected()->notes.size());
        CHECK(c.notes[lane.a->notes.size()].tick == 2 * s.grid.ticks() + lane.selected()->notes.front().tick);
        CHECK(c.notes.back().tick == 6 * s.grid.ticks() + lane.b->notes.back().tick);
    }
    s.lanes[3].a = std::make_shared<Clip>(Clip{s.grid, 1, {}, std::vector<float>(100, .1f), 48000});
    CHECK_THROWS(bandMidi(s, true));
}

TEST_CASE(
    "A new bridge hears the other chosen parts over the gap, excluding parts left out and its own prior attempt") {
    auto s = exampleSong();
    auto sound = std::make_shared<Clip>(Clip{s.grid, 1, {{247, 85, 70, 79}}});
    s.lanes[3].add(*sound, "New lead");
    s.lanes[1].add({s.grid, 1, {{49, 29, 157, 97}}}, "Prior bass");
    auto body = proposal(s, false).body;
    CHECK(body.find("247,85,70,79") != std::string::npos);
    CHECK(body.find("49,29,157,97") == std::string::npos);
    CHECK(proposal(s, true).body.find("247,85,70,79") == std::string::npos);
    s.lanes[3].included = false;
    CHECK(proposal(s, false).body.find("247,85,70,79") == std::string::npos);
}

TEST_CASE("A new bass under chords becomes a source and each continuation follows the selected take") {
    Song s;
    s.lanes[2].a = std::make_shared<Clip>(phrase(62));
    s.mode = Mode::part;
    s.bars = 1;
    int pitch = 35;
    auto generate = [&] {
        Invoice bill;
        s = compose(s, proposal(s, false), false, bill, [&](auto&) {
            auto data = Json::parse(R"([{"track":2,"title":"Pulse","idea":"Rest","bars":[[13,35,330,96]]}])");
            data[0]["bars"][0][1] = pitch++;
            return completion(data);
        });
    };
    generate();
    CHECK(s.lane().a == s.lane().selected());
    s.mode = Mode::continuation;
    CHECK(timeline(s, Listen::context).size() == 1);
    REQUIRE(proposal(s, false).body.find("13,35,330,96") != std::string::npos);
    generate();
    REQUIRE(proposal(s, false).body.find("13,36,330,96") != std::string::npos);
    generate();
    s = readSong(saveSong(s));
    auto path = timeline(s, Listen::context);
    REQUIRE(path.size() == 3);
    CHECK(path[0].slot == 2);
    CHECK(path[1].slot == 3);
    CHECK(path[2].slot == 4);
    CHECK(path[2].offset == 7680);
    CHECK(s.lane().a->notes.front().pitch == 35);
    s.lane().a.reset();
    CHECK(proposal(s, false).body.find("13,37,330,96") != std::string::npos);
    CHECK(proposal(s, true).targets == std::vector<int>{1, 2});
    s.mode = Mode::transcribe;
    CHECK_THROWS_WITH(proposal(s, false),
                      "Bass is already MIDI. Choose Continue or Replace, or import audio into A or B.");
}

TEST_CASE("Band transcription targets only recordings and can transcribe the selected B") {
    Song s;
    s.lanes[2].a = std::make_shared<Clip>(phrase(62));
    s.lane().b = std::make_shared<Clip>(Clip{s.grid, 1, {}, std::vector<float>(16000, .1f), 8000});
    s.lane().pick = 1;
    s.mode = Mode::transcribe;
    auto p = proposal(s, true);
    REQUIRE(p.targets == std::vector<int>{1});
    CHECK(p.bars == 1);
    Invoice bill;
    auto result = compose(s, p, false, bill, [](auto&) {
        return completion(Json::parse(R"([{"track":2,"title":"Pulse","idea":"Rest","bars":[[13,35,330,96]]}])"));
    });
    CHECK(result.lane().b == s.lane().b);
}

TEST_CASE("A mix is sent once as a single recording even when its own lane is left out of the request") {
    Song s;
    s.mode = Mode::extract;
    s.lane().a = std::make_shared<Clip>(Clip{s.grid, 1, {}, std::vector<float>(16000, .1f), 8000});
    s.lane().included = false;
    s.lanes[2].a = std::make_shared<Clip>(phrase(62));
    auto p = proposal(s, false);
    CHECK(p.bars == 1);
    CHECK(p.targets == std::vector<int>{0, 2, 3});
    CHECK(p.body.find("0,62,471") == std::string::npos);
    CHECK(p.body.find("input_audio") == p.body.rfind("input_audio"));
    CHECK(p.body.find("input_audio") != std::string::npos);
    CHECK(readSong(saveSong(s)).mode == Mode::extract);
}

TEST_CASE("Stereo survives project, WAV encoding and playback including opposite polarities") {
    Song s;
    auto c = std::make_shared<Clip>(Clip{s.grid, 1, {}, std::vector<float>(16000, .1f), 8000});
    c->right.assign(16000, -.1f);
    s.lane().a = c;
    auto loaded = readSong(saveSong(s));
    REQUIRE(loaded.lane().a->right == c->right);
    auto url = waveUrl(*loaded.lane().a);
    juce::MemoryOutputStream wav;
    REQUIRE(juce::Base64::convertFromBase64(wav, url.substr(url.find(',') + 1)));
    std::unique_ptr<juce::AudioFormatReader> reader(juce::WavAudioFormat{}.createReaderFor(
        new juce::MemoryInputStream(wav.getData(), wav.getDataSize(), false), true));
    REQUIRE(reader);
    CHECK(reader->numChannels == 2);
    juce::AudioBuffer<float> channels(2, 16);
    REQUIRE(reader->read(&channels, 0, 16, 0, true, true));
    CHECK(channels.getSample(0, 0) > .09f);
    CHECK(channels.getSample(1, 0) < -.09f);
    Preview preview;
    preview.start(timeline(loaded, Listen::clip), 8000);
    float l{}, r{};
    preview.mix(&l, &r, 1, 8000);
    CHECK(l > 0);
    CHECK(r == -l);
}

TEST_CASE("Ruler seeks restore held notes and loops span the exact 7/8 boundary") {
    auto source = std::make_shared<Clip>(Clip{{120, 7, 8}, 1, {{0, 45, 3200, 100}}});
    Timeline path{{source, 0, 0, 0}};
    Preview preview;
    std::vector<float> full(84000), partial(256);
    preview.start(path, 48000);
    preview.mix(full.data(), nullptr, 84000, 48000);
    preview.start(path, 48000, 480);
    preview.mix(partial.data(), nullptr, 256, 48000);
    CHECK(std::equal(partial.begin(), partial.end(), full.begin() + 12000));
    CHECK(preview.position == 490);
    preview.looping = true;
    preview.start(path, 48000, 3358);
    std::fill(partial.begin(), partial.end(), 0.f);
    preview.mix(partial.data(), nullptr, 256, 48000);
    CHECK(std::equal(partial.begin() + 50, partial.end(), full.begin()));
    CHECK(preview.position == 8);
    CHECK_THROWS(preview.start(path, 48000, 3360));
}

TEST_CASE("A recording can accompany the chosen MIDI by explicit reference, never when left out or already present") {
    Song s;
    auto& keys = s.lanes[2];
    keys.a = std::make_shared<Clip>(Clip{s.grid, 1, {}, std::vector<float>(16000, .1f), 8000});
    keys.add(phrase(62), "Transcribed", {}, 0, standalone);
    s.mode = Mode::part;
    CHECK(proposal(s, false).body.find("input_audio") == std::string::npos);
    auto with = proposal(s, false, keys.a);
    CHECK(with.body.find("input_audio") != std::string::npos);
    CHECK(with.body.find("0,62,471") != std::string::npos);
    CHECK(forecast(s, false, false, keys.a) > forecast(s, false, false));
    keys.included = false;
    CHECK_THROWS(proposal(s, false, keys.a));
    keys.included = true;
    keys.pick = 0;
    CHECK_THROWS(proposal(s, false, keys.a));
}

TEST_CASE("Deleting a take relinks subsequent references without playing the wrong source") {
    Song s;
    auto& l = s.lane();
    l.add(phrase(30), "A", {}, 0, standalone);
    l.add(phrase(31), "B", {}, 0, 2);
    l.add(phrase(32), "C", {}, 0, 3);
    l.pick = 2;
    l.eraseTake();
    CHECK(timeline(s, Listen::context).size() == 1);
    l.pick = 3;
    REQUIRE(timeline(s, Listen::context).size() == 2);
    CHECK(timeline(s, Listen::context)[0].clip->notes.front().pitch == 31);
}

TEST_CASE("The optional fifth part follows live chord tones, respects rests and has its own MIDI channel") {
    Song s = exampleSong();
    s.lanes[2].channel = 4;
    s.addPart("Arp", Voice::mono, 2);
    REQUIRE(s.count() == 5);
    auto& arp = s.lanes[4];
    CHECK(arp.channel == 2);
    CHECK(arp.voice == Voice::mono);
    const Clip changes{s.grid,
                       1,
                       {{17, 55, 960, 87},
                        {17, 60, 960, 89},
                        {17, 64, 960, 103},
                        {1570, 57, 540, 98},
                        {1570, 62, 540, 95},
                        {1570, 65, 540, 99}}};
    auto up = arpeggiate(changes, Arp::up, 240);
    CHECK(up.notes == std::vector<Note>{{17, 55, 180, 87},
                                        {257, 60, 180, 89},
                                        {497, 64, 180, 103},
                                        {737, 55, 180, 87},
                                        {1570, 57, 180, 98},
                                        {1810, 62, 180, 95},
                                        {2050, 65, 60, 99}});
    CHECK(arpeggiate(changes, Arp::down, 240).notes.front().pitch == 64);
    CHECK(arpeggiate(changes, Arp::bounce, 240).notes[3].pitch == 60);
    CHECK(arpeggiate(changes, Arp::up, 320).notes.size() == 5);
    CHECK_THROWS(arpeggiate(changes, Arp::up, 0));
    CHECK_THROWS(arpeggiate(Clip{}, Arp::up, 240));
    s.focus = 4;
    s.mode = Mode::part;
    auto req = proposal(s, false);
    CHECK(req.targets == std::vector<int>{4});
    CHECK(req.body.find("arpeggio") != std::string::npos);
    arp.add(up, "Rising", {}, 0, standalone);
    CHECK(timeline(s, Listen::mix).size() == 5);
    auto loaded = readSong(saveSong(s));
    REQUIRE(loaded.count() == 5);
    REQUIRE(loaded.lane().selected()->notes == up.notes);
    auto exported = splitMidi(bandMidi(loaded), {});
    REQUIRE(exported.size() == 5);
    CHECK(exported[4].clip->notes == up.notes);
    CHECK(exported[4].channel == 2);
    CHECK(proposal(loaded, true).targets.size() == 5);
    loaded.lane().included = false;
    CHECK(proposal(loaded, true).targets.size() == 4);
}

TEST_CASE("Native channel capture accepts a fifth independent performance") {
    Capture in;
    in.arm(1, false, 48000, {10, 1, 2, 3, 4});
    REQUIRE(in.begin({true, 120, 0, 0, 4, 4}, 96000, 48000));
    in.midi(100, 147, 67, 96);
    in.midi(1100, 131, 67, 0);
    in.end();
    auto band = in.takeBand();
    REQUIRE(band[4].notes == std::vector<Note>{{4, 67, 40, 96}});
}

TEST_CASE("Switching the next request does not change an existing bridge or its song export") {
    auto s = exampleSong();
    auto midi = bandMidi(s, true);
    s.mode = Mode::part;
    CHECK(timeline(s, Listen::context).size() == 3);
    CHECK(bandMidi(s, true) == midi);
}

TEST_CASE("Panned sustained notes stay distinct in the measured mix evidence") {
    Clip c{{120, 4, 4}, 1, {}, std::vector<float>(48000), 24000};
    c.right.resize(c.audio.size());
    for (int i = 0; i < 48000; ++i) {
        c.audio[size_t(i)] = float(.2f * std::sin(6.28318530718 * 220 * i / 24000));
        c.right[size_t(i)] = float(.2f * std::sin(6.28318530718 * 440 * i / 24000));
    }
    Song s;
    s.mode = Mode::extract;
    s.lane().a = std::make_shared<Clip>(c);
    auto text = Json::parse(proposal(s, true).body)["input"][0]["content"][0]["text"].get<std::string>();
    CHECK(text.find("[0,3840,57,-10]") != std::string::npos);
    CHECK(text.find("[0,3840,69,10]") != std::string::npos);
}

TEST_CASE("Ten named parts generate together and export as separate SMF1 tracks", "[orchestra]") {
    Song s;
    s.lanes.clear();
    for (auto name :
         {"Flute", "Clarinet", "Oboe", "Trumpet", "Horn", "Violin I", "Violin II", "Viola", "Cello", "Contrabass"})
        s.addPart(name, Voice::mono);
    s.focus = 9;
    s.mode = Mode::part;
    s.brief = "ten-part ensemble";
    s.bars = 1;
    auto p = proposal(s, true);
    CHECK(p.targets.size() == 10);
    CHECK(p.body.find("arpeggio") == std::string::npos);
    Invoice bill;
    auto out = compose(s, p, false, bill, [&](const std::string&) {
        Json parts = Json::array();
        for (int i = 0; i < 10; ++i)
            parts.push_back(
                {{"track", i + 1}, {"title", "Air"}, {"idea", "Breathe"}, {"bars", {{0, 74 - i, 420, 98}}}});
        return completion(parts);
    });
    CHECK(bill.calls.size() == 1);
    auto restored = readSong(saveSong(out));
    auto clips = splitMidi(bandMidi(restored), {});
    REQUIRE(clips.size() == 10);
    for (int i = 0; i < 10; ++i) {
        CHECK(clips[size_t(i)].name == s.lanes[size_t(i)].name);
        CHECK(clips[size_t(i)].channel == s.lanes[size_t(i)].channel);
        CHECK(clips[size_t(i)].clip->notes[0].pitch == 74 - i);
        CHECK(clips[size_t(i)].channel != 10);
    }
    restored.addPart("Pulse", Voice::mono, 6);
    restored.removePart(2);
    CHECK(restored.lanes.back().arpSource == 5);
    restored.removePart(5);
    CHECK(restored.lanes.back().arpSource == -1);
    while (restored.count() < 16)
        restored.addPart("Extra", Voice::poly);
    CHECK_THROWS(restored.addPart("Extra", Voice::poly));
    REQUIRE(readSong(saveSong(restored)).count() == 16);
}

TEST_CASE("Audio discovery uses one recording, proposes named parts and retains the exact reference", "[discover]") {
    Song s;
    auto wav = std::make_shared<Clip>(Clip{s.grid, 1, {}, std::vector<float>(16000, .1f), 8000});
    s.lanes[1].a = wav;
    s.lanes[0].a = std::make_shared<Clip>(phrase(64));
    Invoice bill;
    auto out = discover(wav, bill, [&](const auto& body) {
        CHECK(body.find("input_audio") != std::string::npos);
        CHECK(body.find("0,64,471") == std::string::npos);
        CHECK(Json::parse(body)["store"] == false);
        CHECK(Json::parse(body)["text"]["format"]["schema"]["required"] == Json{"parts"});
        CHECK_FALSE(Json::parse(body)["text"]["format"]["schema"]["properties"].contains("key"));
        return completion(Json::parse(
            R"([{"name":"Bowed bass","voice":"mono","character":"Round sustained swells."},{"name":"Snare","voice":"drums","character":"Short dry attacks."}])"));
    });
    REQUIRE(out.count() == 3);
    CHECK(out.lanes[0].mute);
    CHECK(out.lanes[0].a == wav);
    CHECK(out.lanes[2].voice == Voice::drums);
    CHECK(readSong(saveSong(out)).lanes[1].character == "Round sustained swells.");
    CHECK(proposal(out, false).targets == std::vector<int>{1, 2});
    out.focus = 1;
    auto selected = readSong(saveSong(out));
    CHECK(route(selected, false).issue.empty());
    CHECK(route(selected, false).from[0] == 0);
    selected.removePart(0);
    CHECK_FALSE(route(selected, false).issue.empty());
    CHECK(bill.calls.size() == 1);
    CHECK_THROWS(discover(wav, bill, [](auto&) { return completion(Json::array()); }));
}

TEST_CASE("Regenerate appends siblings from the same input instead of continuing the last reply", "[again]") {
    Song s;
    s.lane().add(phrase(43), "Original", {}, 0, standalone);
    s.bars = 1;
    Generation request{s, false, {}};
    int n = 0;
    auto reply = [&](const std::string& body) {
        CHECK(body.find("0,43,471,112") != std::string::npos);
        CHECK(body.find("0,53,120,93") == std::string::npos);
        auto data = Json::parse(R"([{"track":2,"title":"Answer","idea":"Rest","bars":[[0,53,120,93]]}])");
        data[0]["bars"][0][1] = 53 + n++;
        return completion(data);
    };
    Invoice a, b;
    auto one = request.write(s, false, a, reply);
    auto two = request.write(one, false, b, reply);
    REQUIRE(two.lane().takes.size() == 3);
    CHECK(two.lane().takes[1].clip->notes.front().pitch == 53);
    CHECK(two.lane().selected()->notes.front().pitch == 54);
    CHECK(two.lane().predecessor() == 2);
    CHECK(two.lane().pick == 4);
    CHECK(n == 2);
}

TEST_CASE("Measured mono pitch motion reaches the transcription prompt and MIDI export, steady notes stay centred",
          "[bend]") {
    for (bool bending : {false, true}) {
        Song s;
        s.mode = Mode::transcribe;
        auto c = std::make_shared<Clip>(Clip{s.grid, 1, {}, std::vector<float>(48000), 24000});
        double phase = 0;
        for (int i = 0; i < 24000; ++i) {
            double t = i / 24000.;
            phase += 6.283185307179586 * 440 * std::exp2((bending ? std::clamp(2 * t - .5, 0., 1.) : 0.) / 12) / 24000;
            c->audio[size_t(i)] = float(.4 * std::sin(phase));
        }
        s.lane().a = c;
        auto req = proposal(s, false);
        CHECK((req.body.find("pitch movement") != std::string::npos) == bending);
        Invoice bill;
        auto out = compose(s, req, false, bill, [&](const auto&) {
            return completion(Json::parse(R"([{"track":2,"title":"Bend","idea":"Test","bars":[[0,69,1920,90]]}])"));
        });
        auto restored = readSong(saveSong(out));
        auto bytes = bandMidi(restored);
        juce::MidiFile file;
        juce::MemoryInputStream stream(bytes.data(), bytes.size(), false);
        REQUIRE(file.readFrom(stream));
        auto* t = file.getTrack(1);
        int peak = 8192, last = 8192, count = 0;
        for (int i = 0; i < t->getNumEvents(); ++i) {
            auto m = t->getEventPointer(i)->message;
            if (!m.isPitchWheel())
                continue;
            last = m.getPitchWheelValue();
            peak = std::max(peak, last);
            ++count;
        }
        if (bending) {
            CHECK(peak >= 12100);
            CHECK(peak <= 12500);
            CHECK(last == 8192);
        } else
            CHECK(count == 0);
    }
}

TEST_CASE("Identifying a single instrument sets up transcription on its own audio lane", "[discover][solo]") {
    auto recording = std::make_shared<Clip>(Clip{Grid{105, 3, 4}, 2, {}, std::vector<float>(16000, .1f), 8000});
    Invoice bill;
    const auto song = discover(recording, bill, [](auto&) {
        return completion(Json::parse(R"([{"name":"Brush kit","voice":"drums","character":"Light swing."}])"));
    });
    REQUIRE(song.count() == 1);
    CHECK(song.mode == Mode::transcribe);
    CHECK(song.lane().a == recording);
    CHECK(song.lane().channel == 10);
    CHECK(song.lane().character == "Light swing.");
    CHECK(song.lane().name == "Brush kit");
    CHECK(song.grid == recording->grid);
    CHECK(song.bars == 2);
    CHECK(route(song, false).targets == std::vector<int>{0});
    CHECK(bill.calls.size() == 1);
}

TEST_CASE("A printed instrument stays with its MIDI take and only the chosen audio reaches composition", "[print]") {
    Song s;
    s.focus = 0;
    auto& l = s.lane();
    auto drums = phrase(36, 2);
    drums.drums = true;
    l.add(drums, "Hats");
    auto midi = laneMidi(l, *l.selected());
    auto sound = std::make_shared<Clip>(Clip{s.grid, 2, {}, std::vector<float>(32000, .5f), 8000});
    sound->right.assign(32000, -.1f);
    std::fill_n(sound->audio.begin(), 16000, .75f);
    const auto dry = proposal(s, false);
    const auto estimate = forecast(s, false, false);
    l.setSound(sound, SoundUse::local);
    CHECK(proposal(s, false).body == dry.body);
    CHECK(saveSong(readSong(saveSong(s))) == saveSong(s));
    l.setSound(sound, SoundUse::last);
    const auto last = proposal(s, false);
    const auto parts = Json::parse(last.body)["input"][0]["content"];
    REQUIRE(parts.size() == 4);
    CHECK(parts[0]["text"].get<std::string>().find("0,36,471,112") != std::string::npos);
    CHECK(parts[1]["text"].get<std::string>().find("bar 2 of 2") != std::string::npos);
    CHECK(parts[2]["type"] == "input_audio");
    Clip tail{s.grid, 1, {}, std::vector<float>(16000, .5f), 8000};
    tail.right.assign(16000, -.1f);
    CHECK(parts[2]["audio_url"] == waveUrl(tail));
    CHECK(parts[2].contains("prompt_cache_breakpoint"));
    CHECK(last.seconds == 2.);
    CHECK(forecast(s, false, false) > estimate);
    CHECK(laneMidi(l, *l.selected()) == midi);
    auto restored = readSong(saveSong(s));
    CHECK(proposal(restored, false).body == last.body);
    auto& track = restored.lane();
    track.setSound(track.selected()->sound, SoundUse::full);
    CHECK(proposal(restored, false).seconds == 4.);
    CHECK(forecast(restored, false, false) > forecast(s, false, false));
    track.add(drums, "Other");
    CHECK(proposal(restored, false).seconds == 0.);
    track.pick = 2;
    CHECK(proposal(restored, false).seconds == 4.);
    track.included = false;
    restored.focus = 1;
    restored.mode = Mode::part;
    restored.brief = "Bass";
    CHECK(proposal(restored, false).seconds == 0.);
}

TEST_CASE("Drum decay evidence comes only from the shared audio interval and respects later hits", "[print]") {
    Song s;
    s.focus = 0;
    auto make = [&](float early, float late) {
        Clip midi{s.grid, 2, {}, {}, 0, true};
        auto wav = std::make_shared<Clip>(Clip{s.grid, 2, {}, std::vector<float>(32000, 0.f), 8000});
        wav->right.assign(32000, 0.f);
        for (int i = 0; i < 8; ++i) {
            midi.notes.push_back({i * 960, 42, 100, 80});
            std::fill_n(wav->right.begin() + 4000 * i, 400, 0.5f);
            std::fill_n(wav->right.begin() + 4000 * i + 1000, 600, i < 4 ? early : late);
        }
        s.lane().a = std::make_shared<Clip>(midi);
        s.lane().setSound(wav, SoundUse::last);
        return proposal(s, false).body;
    };
    auto sustained = make(.001f, .25f);
    CHECK(sustained.find("-6 dB") != std::string::npos);
    CHECK(sustained == make(.45f, .25f));
    CHECK(make(.45f, .005f).find("-40 dB") != std::string::npos);
    auto crowded = *s.lane().a;
    for (int i = 0; i < 16; ++i)
        crowded.notes.push_back({3840 + i * 240, 36, 64, 112});
    std::stable_sort(crowded.notes.begin(), crowded.notes.end(), [](Note a, Note b) { return a.tick < b.tick; });
    s.lane().a = std::make_shared<Clip>(crowded);
    CHECK(proposal(s, false).body.find("relative RMS") == std::string::npos);
}

TEST_CASE("Bridge and accompaniment audio shown to the musician agree with the actual request", "[print]") {
    Song s;
    auto& l = s.lane();
    auto print = [&](float level) {
        return std::make_shared<Clip>(Clip{s.grid, 1, {}, std::vector<float>(16000, level), 8000});
    };
    l.a = std::make_shared<Clip>(phrase(41, 1));
    l.setSound(print(.3f), SoundUse::full);
    l.pick = 1;
    l.b = std::make_shared<Clip>(phrase(48, 1));
    l.setSound(print(.4f), SoundUse::full);
    l.add(phrase(50, 1), "Current");
    l.setSound(print(.5f), SoundUse::full);
    auto check = [&](std::vector<int> slots) {
        auto routePlan = route(s, false);
        auto request = proposal(s, false);
        auto parts = Json::parse(request.body)["input"][0]["content"];
        std::vector<std::string> audible;
        for (auto& part : parts)
            if (part["type"] == "input_audio")
                audible.push_back(part["audio_url"]);
        CHECK(request.seconds == 2. * double(slots.size()));
        REQUIRE(routePlan.audio.size() == slots.size());
        REQUIRE(audible.size() == slots.size());
        for (size_t i = 0; i < slots.size(); ++i) {
            auto slot = slots[i];
            CHECK(routePlan.audio[i].slot == slot);
            CHECK(routePlan.audio[i].lane == 1);
            CHECK(routePlan.playsAlongside(s.mode, 1, slot) == (s.focus == 2 && slot == 2));
            auto expected = waveUrl(*l.at(slot)->sound);
            CHECK(std::count(audible.begin(), audible.end(), expected) == 1);
        }
    };
    s.mode = Mode::bridge;
    check({0, 1});
    s.mode = Mode::continuation;
    check({2});
    s.focus = 2;
    s.lane().a = std::make_shared<Clip>(phrase(72, 1));
    check({0, 2});
    l.pick = 1;
    check({1});
    l.included = false;
    check({});
}

TEST_CASE("A stereo sound print shows where the instrument leaves room beyond its MIDI note releases",
          "[space][print]") {
    Song s;
    s.mode = Mode::part;
    auto& l = s.lanes[2];
    l.a = std::make_shared<Clip>(phrase(60, 2));
    auto wave = std::make_shared<Clip>(Clip{s.grid, 2, {}, std::vector<float>(32000, 0.f), 8000});
    wave->right.resize(32000);
    for (int pos : {0, 4000, 16000, 18000, 20000}) {
        std::fill_n(wave->right.begin() + pos, 2000, .4f);
        std::fill_n(wave->audio.begin() + pos, 2000, -.4f);
    }
    auto cue = [&] {
        std::string result;
        auto content = Json::parse(proposal(s, false).body)["input"][0]["content"];
        for (auto& row : content)
            if (row.value("text", "").starts_with("Quiet spans"))
                result = row["text"];
        return result;
    };
    l.setSound(wave, SoundUse::full);
    auto both = cue();
    CHECK(both.find("Effects can") != std::string::npos);
    s.focus = 2;
    for (auto mode : {Mode::replace, Mode::continuation}) {
        s.mode = mode;
        CHECK(cue().find("Effects can") == std::string::npos);
    }
    s.focus = 1;
    s.mode = Mode::part;
    s.bars = 1;
    CHECK(both.find("1:[[480,960],[1440,3840]]") != std::string::npos);
    CHECK(both.find("2:[[1440,3840]]") != std::string::npos);
    l.setSound(wave, SoundUse::last);
    auto last = cue();
    CHECK(last.find("Effects can") == std::string::npos);
    CHECK(last.find("1:[[") == std::string::npos);
    CHECK(last.find("2:[[1440,3840]]") != std::string::npos);
    auto snippet = std::make_shared<Clip>(Clip{s.grid, 1, {}, std::vector<float>(16000, .1f), 8000});
    l.setSound(snippet, SoundUse::full);
    CHECK(cue().empty());
    l.setSound(wave, SoundUse::local);
    CHECK(cue().empty());
}

TEST_CASE("Source audio gives a 7/8 space map only when composing, and no print borrows energy from a hidden bar",
          "[space]") {
    Song s;
    s.grid = {137.3, 7, 8};
    s.mode = Mode::part;
    auto wav = std::make_shared<Clip>(Clip{s.grid, 2, {}, {}, 44100});
    wav->audio.resize(wav->frameAt(wav->ticks()), .15f);
    auto start = wav->frameAt(3360);
    std::fill(wav->audio.begin() + std::ptrdiff_t(start), wav->audio.end(), .04f);
    std::fill(wav->audio.begin() + std::ptrdiff_t(wav->frameAt(3360 + 960)),
              wav->audio.begin() + std::ptrdiff_t(wav->frameAt(3360 + 1440)), .0001f);
    auto& l = s.lanes[2];
    l.a = wav;
    auto p = proposal(s, false);
    CHECK(p.body.find("2:[[960,1440]]") != std::string::npos);
    s.focus = 2;
    s.mode = Mode::transcribe;
    CHECK(proposal(s, false).body.find("Quiet spans") == std::string::npos);
    s.mode = Mode::continuation;
    l.a = std::make_shared<Clip>(Clip{s.grid, 2, {{0, 60, 720, 81}, {3360, 62, 240, 91}}});
    l.setSound(wav, SoundUse::last);
    auto last = proposal(s, false);
    CHECK(last.body.find("2:[[960,1440]]") != std::string::npos);
    auto louder = std::make_shared<Clip>(*wav);
    std::fill_n(louder->audio.begin(), start, .95f);
    l.setSound(louder, SoundUse::last);
    CHECK(last.body == proposal(s, false).body);
}

TEST_CASE("Vary returns three distinct playable takes with the exact source performance in one transaction", "[vary]") {
    Song s;
    s.mode = Mode::vary;
    auto& l = s.lane();
    auto source = phrase(43, 2);
    source.bendRange = 12;
    source.bends = {{31, 8500}, {137, 8192}};
    l.a = std::make_shared<Clip>(source);
    l.setSound(std::make_shared<Clip>(Clip{s.grid, 2, {}, std::vector<float>(32000, .05f), 8000}), SoundUse::last);
    auto response = Json::parse(
        R"([{"pitches":[43,47],"idea":"Keep it low."},{"pitches":[48,50],"idea":"Try a slide."},{"pitches":[55,48],"idea":"Bring it home."}])");
    CHECK_FALSE(route(s, true).issue.empty());
    CHECK(route(s, false).bars == 2);
    CHECK(forecast(s, false, false) > 0);
    auto p = proposal(s, false);
    CHECK(p.seconds == 2.);
    auto body = Json::parse(p.body);
    auto schema = body["text"]["format"]["schema"]["properties"]["parts"];
    CHECK(schema.at("maxItems") == 3);
    CHECK(schema.at("minItems") == 3);
    CHECK(schema["items"]["properties"]["pitches"]["minItems"] == 2);
    CHECK(schema["items"]["properties"]["pitches"]["maxItems"] == 2);
    CHECK(body["input"][0]["content"][2].contains("prompt_cache_breakpoint"));
    Invoice bill;
    auto result = compose(s, p, false, bill, [&](const auto&) { return completion(response); });
    CHECK(bill.calls.size() == 1);
    CHECK(s.lane().takes.empty());
    auto& lane = result.lane();
    REQUIRE(lane.takes.size() == 3);
    CHECK(lane.pick == 2);
    CHECK(lane.a == l.a);
    for (int k = 0; k < 3; ++k) {
        auto& c = *lane.takes[size_t(k)].clip;
        REQUIRE(c.notes.size() == 2);
        CHECK(c.notes[0].pitch == response[size_t(k)]["pitches"][0]);
        CHECK(samePerformance(c, source));
        CHECK(!c.sound);
        CHECK(c.use == SoundUse::local);
        CHECK(c.bends == source.bends);
        CHECK(c.bendRange == 12);
        CHECK(lane.takes[size_t(k)].from == standalone);
        CHECK(lane.takes[size_t(k)].dollars == bill.total());
    }
    CHECK(saveSong(readSong(saveSong(result))) == saveSong(result));
    auto again = Generation{s, false, {}}.write(result, false, bill, [&](const auto&) { return completion(response); });
    CHECK(again.lane().takes.size() == 6);
    for (const auto& pitches : {Json{43, 45}, Json{43}, Json{0, 128}, Json{43, 47}, Json{43, 4.25}}) {
        auto bad = response;
        bad[2]["pitches"] = pitches;
        Invoice rejected;
        auto partial = compose(s, p, false, rejected, [&](const auto&) { return completion(bad); });
        CHECK(partial.lane().takes.size() == 2);
        CHECK(rejected.warning.find("Twist") != std::string::npos);
        CHECK(rejected.calls.size() == 1);
    }
    l.takes.resize(30);
    CHECK_FALSE(route(s, false).issue.empty());
    CHECK_THROWS(compose(s, p, false, bill, [&](const auto&) {
        FAIL("Never pay when the takes are full.");
        return "";
    }));
}

TEST_CASE(
    "The bar picker protects note tails across the seam, rejects mismatched timing and leaves the print on its source",
    "[vary]") {
    Song s;
    auto& l = s.lane();
    l.setVoice(Voice::poly);
    auto src = Clip{s.grid, 2, {{19, 40, 307, 99}, {3527, 47, 560, 75}, {3890, 41, 642, 110}}};
    l.a = std::make_shared<Clip>(src);
    l.setSound(std::make_shared<Clip>(Clip{s.grid, 2, {}, std::vector<float>(32000, .05f), 8000}), SoundUse::local);
    auto alt = src;
    alt.notes[0].pitch = 43;
    alt.notes[1].pitch = 48;
    alt.notes[2].pitch = 47;
    l.add(alt, "Lift");

    CHECK_THROWS_WITH(pickBars(l, {0, 2}), Catch::Matchers::ContainsSubstring("bar 2"));
    auto combined = pickBars(l, {2, 0});
    CHECK(combined.notes[0].pitch == 43);
    CHECK(combined.notes[1].pitch == 48);
    CHECK(combined.notes[2].pitch == 41);
    CHECK_FALSE(combined.sound);
    CHECK(l.a->sound);
    CHECK_THROWS(pickBars(l, {2}));
    CHECK_THROWS(pickBars(l, {2, 1}));
    alt.notes.back().velocity++;
    l.add(alt, "Edited");
    CHECK_FALSE(samePerformance(src, alt));
    CHECK_THROWS(pickBars(l, {0, 3}));
}

TEST_CASE("Vary limits percussion to the connected kit and includes custom assignments", "[vary]") {
    Song song;
    song.focus = 0;
    song.mode = Mode::vary;
    auto drum = phrase(36);
    drum.drums = true;
    song.lane().a = std::make_shared<Clip>(drum);
    song.lane().kit = drums::Map(drums::Kit::toontrack);
    auto choices = [&] {
        auto body = Json::parse(proposal(song, false).body);
        CHECK(body["text"]["format"]["schema"]["properties"]["parts"]["items"]["properties"]["idea"]["maxLength"] ==
              160);
        return body["text"]["format"]["schema"]["properties"]["parts"]["items"]["properties"]["pitches"]["items"]
                   ["enum"];
    };
    auto keys = choices();
    REQUIRE(keys.is_array());
    CHECK(std::find(keys.begin(), keys.end(), 44) == keys.end());
    CHECK(std::find(keys.begin(), keys.end(), 36) != keys.end());
    song.lane().kit.custom[44] = 83;
    auto assigned = choices();
    CHECK(std::find(assigned.begin(), assigned.end(), 44) != assigned.end());
}

TEST_CASE("Vary keeps two hits that share a kit key and skips a variation that repeats a sounding key", "[vary]") {
    Song song;
    song.focus = 0;
    song.mode = Mode::vary;
    song.lane().kit = drums::Map(drums::Kit::addictiveDrums);
    Clip drum{{120, 4, 4}, 1, {{0, 36, 200, 100}, {0, 38, 200, 100}, {960, 36, 200, 100}, {960, 42, 200, 100}}};
    drum.drums = true;
    song.lane().a = std::make_shared<Clip>(drum);
    REQUIRE(song.lane().kit.output(43) == song.lane().kit.output(45));
    auto variation = [](std::vector<int> pitches) { return Json{{"pitches", pitches}, {"idea", "Answer it"}}; };
    const auto body = completion(
        Json::array({variation({36, 38, 43, 45}), variation({36, 38, 42, 42}), variation({36, 40, 36, 46})}));
    Invoice bill;
    const auto made = compose(song, proposal(song, false), false, bill, [&](const auto&) { return body; });
    REQUIRE(made.lane().takes.size() == 2);
    CHECK(bill.warning.find("Lift / Overlapping notes on key 42.") != std::string::npos);
    CHECK(readMidi(laneMidi(made.lane(), *made.lane().takes[0].clip), {}).notes.size() == 3);
    const auto saved = saveSong(made);
    CHECK(saveSong(readSong(saved)) == saved);
}

TEST_CASE("A request for a drum part names the hits its kit has a key for, and Live Rack / GM names none", "[kit]") {
    Song song;
    song.focus = 0;
    song.mode = Mode::part;
    song.bars = 1;
    song.brief = "Dry half-time break.";
    auto asks = [&] { return proposal(song, false).body; };
    CHECK(asks().find("Its kit plays only") == std::string::npos);
    song.lane().kit = drums::Map(drums::Kit::chromatic);
    CHECK(asks().find("Its kit plays only these GM keys, so write no others: [36,37,38,39,42,43,46,49].") !=
          std::string::npos);
    song.lane().kit.custom[54] = 60;
    CHECK(asks().find("[36,37,38,39,42,43,46,49,54]") != std::string::npos);
    song.lane().setVoice(Voice::poly);
    CHECK(asks().find("Its kit plays only") == std::string::npos);
}

TEST_CASE("A tapped note supplies rhythm for an entire line and keeps the unpitched guide in the request", "[vary]") {
    Song song;
    song.mode = Mode::vary;
    auto line = phrase(36);
    line.notes.back().pitch = 36;
    song.lane().a = std::make_shared<Clip>(line);
    CHECK(proposal(song, false).body.find("rhythm only") != std::string::npos);
    song.lane().a = std::make_shared<Clip>(phrase(36));
    CHECK(proposal(song, false).body.find("rhythm only") == std::string::npos);
}

TEST_CASE("A usable take survives absent cache writes and missing or inconsistent metering", "[receipt]") {
    Song s;
    s.bars = 1;
    s.lane().a = std::make_shared<Clip>(phrase());
    auto body = Json::parse(
        completion(Json::parse(R"([{"track":2,"title":"Dawn","idea":"Add air","bars":[[0,40,480,102]]}])")));
    body["usage"]["input_tokens_details"].erase("cache_write_tokens");
    SECTION("Only optional cache write data is absent") {}
    SECTION("No accounting") { body.erase("usage"); }
    SECTION("Cached reads exceed the total") { body["usage"]["input_tokens"] = 1; }
    Invoice bill;
    auto score = compose(s, proposal(s, false), false, bill, [&](const auto&) { return body.dump(); });
    REQUIRE(score.lane().takes.size() == 1);
    REQUIRE(bill.calls.size() == 1);
    if (body.contains("usage") && body["usage"]["input_tokens"] == 2400) {
        CHECK(bill.calls[0].read == 1600);
        CHECK(bill.calls[0].written == 0);
        CHECK(std::abs(bill.total() - .01904) < 1e-7);
    } else
        CHECK_FALSE(bill.warning.empty());
}

TEST_CASE("Repair unambiguous timing slips on paid drafts locally and report each part", "[rescue]") {
    Song s;
    s.bars = 1;
    for (int i = 0; i < 3; ++i)
        s.lanes[size_t(i)].a = std::make_shared<Clip>(phrase());
    auto parts = Json::parse(R"([
     {"track":1,"title":"Beat","idea":"Cut","bars":[[0,36,48,97,960,82,83,44]]},
     {"track":2,"title":"Bass","idea":"Push","bars":[[1920,43,1921,107,0,40,1921,99]]},
     {"track":3,"title":"Keys","idea":"Sing","bars":[[0,60,481,83,0,64,1600,92,480,60,240,47]]}])");
    Invoice bill;
    auto result = compose(s, proposal(s, true), true, bill, [&](const auto&) { return completion(parts); });
    CHECK(bill.calls.size() == 1);
    CHECK(result.lanes[0].selected()->notes == std::vector<Note>{{0, 36, 48, 97}});
    CHECK(result.lanes[1].selected()->notes == std::vector<Note>{{0, 40, 1920, 99}, {1920, 43, 1920, 107}});
    CHECK(result.lanes[2].selected()->notes ==
          std::vector<Note>{{0, 60, 480, 83}, {0, 64, 1600, 92}, {480, 60, 240, 47}});
    CHECK(bill.warning.find("Trimmed 1 release.") != std::string::npos);
    CHECK(bill.warning.find("Omitted 1 non-GM hit.") != std::string::npos);
    for (auto name : {"Drums", "Bass", "Chords"})
        CHECK(bill.warning.find(name) != std::string::npos);
    CHECK(saveSong(readSong(saveSong(result))) == saveSong(result));
}

TEST_CASE("Keep every usable paid part when another is invalid, missing or ambiguous", "[rescue]") {
    Song s;
    s.bars = 1;
    s.mode = Mode::part;
    s.brief = "A loose band";
    auto parts = Json::parse(R"([
    {"track":2,"title":"Unusable","idea":"Try","bars":[[0,41,60,90,0,45,120,91]]},
    {"track":3,"title":"Piano","idea":"Space","bars":[[60,66,252,96]]},
    {"track":1,"title":"Beat","idea":"Loose","bars":[[5,36,80,99]]}])");
    SECTION("One part is absent") {}
    SECTION("A repeated destination must not be guessed") { parts.push_back(parts[0]); }
    Invoice bill;
    auto result = compose(s, proposal(s, true), true, bill, [&](const auto&) { return completion(parts); });
    CHECK(bill.calls.size() == 1);
    CHECK(result.lanes[0].takes.size() == 1);
    CHECK(result.lanes[1].takes.empty());
    CHECK(result.lanes[2].takes.size() == 1);
    CHECK(result.lanes[3].takes.empty());
    CHECK(bill.warning.find("Bass") != std::string::npos);
    CHECK(bill.warning.find("Lead") != std::string::npos);
    CHECK(result.lane().selected() != nullptr);
    CHECK(saveSong(readSong(saveSong(result))) == saveSong(result));
}

TEST_CASE("Long requests stream while permitting only the server's finished response as a score", "[stream]") {
    Song s;
    s.lane().a = std::make_shared<Clip>(phrase());
    s.bars = 4;
    auto p = proposal(s, false);
    auto body = Json::parse(p.body);
    CHECK(body.value("stream", false));
    CHECK_FALSE(body.at("store").get<bool>());
    CHECK(body.value("max_output_tokens", 0) >= 1024);
    CHECK(body.value("max_output_tokens", 0) <= 4096);
    CHECK(body["text"]["format"]["schema"]["properties"]["parts"]["items"]["properties"]["bars"]["items"].contains(
        "maxItems"));
}

TEST_CASE("Use only the Responses terminal event and keep the bill on an incomplete stream", "[wire]") {
    const std::string partial = ": keep alive\r\n\r\nevent: response.output_text.done\r\ndata: "
                                "{\"type\":\"response.output_text.done\",\"text\":\"{}\"}\r\n\r\n";
    const auto reply = completion(Json::array());
    std::string end =
        "event: response.completed\ndata: {\"type\":\"response.completed\",\ndata: \"response\":" + reply + "}\n\n";
    const auto mime = "text/event-stream; charset=utf-8";
    CHECK_THROWS(responseBody(200, mime, partial));
    CHECK(Json::parse(responseBody(200, mime, partial + end)) == Json::parse(reply));
    CHECK_THROWS(responseBody(200, mime, "event: response.completed\ndata: {\"response\":"));
    CHECK_THROWS_WITH(
        responseBody(400, "application/json", R"({"error":{"code":"audio_too_large","message":"not for display"}})"),
        Catch::Matchers::ContainsSubstring("audio_too_large"));
    CHECK(responseBody(200, "application/json", reply) == reply);
    auto truncated = Json::parse(reply);
    truncated["status"] = "incomplete";
    auto wire = "data: " + Json{{"type", "response.incomplete"}, {"response", truncated}}.dump() + "\n\n";
    CHECK(Json::parse(responseBody(200, mime, wire)) == truncated);
}

TEST_CASE("A hot stereo take keeps the original floats and scales both channels for the upload", "[hot]") {
    Song s;
    auto audio = std::make_shared<Clip>(Clip{s.grid, 1, {}, std::vector<float>(16000, -.25f), 8000});
    audio->right.assign(16000, .75f);
    audio->right[120] = 1.5f;
    s.lane().a = std::make_shared<Clip>(phrase());
    s.lane().setSound(audio, SoundUse::full);
    auto expected = *audio;
    for (auto* channel : {&expected.audio, &expected.right})
        for (auto& v : *channel)
            v *= 1.f / 1.5f;
    CHECK(waveUrl(*audio) == waveUrl(expected));
    CHECK(saveSong(readSong(saveSong(s))) == saveSong(s));
    auto plan = proposal(s, false);
    Invoice bill;
    auto result = compose(s, plan, false, bill, [&](auto&) {
        return completion(Json::parse(R"([{"track":2,"title":"Line","idea":"Try","bars":[[0,47,127,90],[],[],[]]}])"));
    });
    REQUIRE(result.lane().takes.size() == 1);
    CHECK(bill.warning.find("dB") != std::string::npos);
    CHECK(audio->right[120] == 1.5f);
    expected.audio[1] = std::numeric_limits<float>::infinity();
    CHECK_THROWS(waveUrl(expected));
}

TEST_CASE("A stereo reference above 48 kHz sends the same length at the upload rate", "[upload-rate]") {
    Clip sound{{120, 4, 4}, 1, {}, std::vector<float>(96000, .04f), 48000};
    sound.right.assign(96000, -.05f);
    const auto length = waveUrl(sound).size();
    for (int ratio : {2, 4}) {
        sound.sampleRate = 48000 * ratio;
        sound.audio.resize(size_t(96000 * ratio), .04f);
        sound.right.resize(size_t(96000 * ratio), -.05f);
        CHECK(waveUrl(sound).size() == length);
        CHECK(waveUrl(sound, size_t(48000 * ratio)).size() < length);
    }
}
