// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Account.h"
#include "Context.h"
#include <hba/core/test/environment.h>
#include "Helpers.h"
#include "Shots.h"
#include <set>

using namespace afterbar;
using Json = nlohmann::json;

namespace {
Clip phrase(int pitch, int bars = 1) {
    Clip c{{120, 4, 4}, bars, {}};
    for (int bar = 0; bar < bars; ++bar) {
        c.notes.push_back({bar * 3840, pitch, 471, 112});
        c.notes.push_back({bar * 3840 + 966, pitch + 2, 489, 99});
    }
    return c;
}
Source recording(int bars = 1) {
    auto c = std::make_shared<Clip>(Clip{{120, 4, 4}, bars, {}, std::vector<float>(size_t(16000 * bars), .1f), 8000});
    for (size_t i = 0; i < c->audio.size(); i += 4000)
        c->audio[i] = .8f;
    c->right = c->audio;
    c->right[2000] = -.4f;
    return c;
}
// Drums, bass, chords and lead as a session leaves them: lines of takes, a recording beside its transcription, and
// prints that go with their notes.
Song band() {
    Song s;
    auto& drums = s.lanes[0];
    drums.a = std::make_shared<Clip>(phrase(36));
    drums.add(phrase(38), "Fill", {}, 0, 0);
    auto& bass = s.lanes[1];
    bass.a = std::make_shared<Clip>(phrase(36));
    bass.b = std::make_shared<Clip>(phrase(41));
    bass.add(phrase(43), "Walk", {}, 0, 0);
    bass.add(phrase(45), "Climb", {}, 0, 2);
    auto& chords = s.lanes[2];
    chords.a = recording();
    chords.b = std::make_shared<Clip>(phrase(65));
    chords.add(phrase(60), "Transcribed", {}, 0, standalone);
    chords.setSound(recording(), SoundUse::full);
    auto& lead = s.lanes[3];
    lead.a = std::make_shared<Clip>(phrase(72));
    lead.b = std::make_shared<Clip>(phrase(77));
    lead.add(phrase(74, 2), "Answer", {}, 0, 0);
    lead.setSound(recording(2), SoundUse::last);
    s.brief = "Leave room for the snare.";
    s.bars = 2;
    return s;
}
using Sent = std::set<std::pair<int, int>>;
Sent clips(const Route& r) {
    Sent all;
    for (const auto& item : r.items)
        if (item.kind != Route::Item::Kind::reference)
            all.emplace(item.lane, item.slot);
    return all;
}
// A request as it is sent, or why it cannot be.
std::string sent(const Song& s, bool everyPart, const Source& reference = {}) {
    try {
        return proposal(s, everyPart, reference).body;
    } catch (const std::runtime_error& e) {
        return e.what();
    }
}
template <class Each> void everyRequest(Each each) {
    for (int mode = 0; mode <= int(Mode::vary); ++mode)
        for (bool everyPart : {false, true})
            for (int focus : {1, 2}) {
                auto s = band();
                s.mode = Mode(mode);
                s.focus = focus;
                INFO("mode " << mode << (everyPart ? " every part" : " one part") << " focus " << focus);
                each(s, everyPart && s.mode != Mode::vary);
            }
}
} // namespace

TEST_CASE("Mute and solo change what is heard and never what a request sends", "[context]") {
    everyRequest([](const Song& s, bool everyPart) {
        auto hushed = s;
        hushed.lanes[0].mute = true;
        hushed.lanes[3].solo = true;
        REQUIRE_FALSE(hushed.audible(0));
        REQUIRE_FALSE(hushed.audible(s.focus));
        CHECK(sent(hushed, everyPart) == sent(s, everyPart));
        CHECK(sent(hushed, everyPart, s.lanes[2].a) == sent(s, everyPart, s.lanes[2].a));
    });
}

TEST_CASE("A part left out takes its own clips with it and no other's", "[context]") {
    everyRequest([](const Song& s, bool everyPart) {
        const auto whole = route(s, everyPart);
        auto without = s;
        without.lanes[0].included = false;
        const auto rest = route(without, everyPart);
        if (!whole.issue.empty() || !rest.issue.empty())
            return;
        auto expected = clips(whole);
        std::erase_if(expected, [](auto clip) { return clip.first == 0; });
        CHECK(clips(rest) == expected);
        CHECK_FALSE(rest.includes(0));
        CHECK(sent(without, everyPart).find("Track 1 ") == std::string::npos);
    });
}

TEST_CASE("The part a request writes alone is in it wherever else it is left out", "[context]") {
    auto s = band();
    s.lane().included = false;
    s.mode = Mode::continuation;
    auto r = route(s, false);
    REQUIRE(r.issue.empty());
    CHECK(r.targets == std::vector<int>{s.focus});
    CHECK(clips(r).contains({s.focus, s.lane().pick}));

    // A new phrase for it starts from nothing of its own, and with every part out, from the brief alone.
    s.mode = Mode::part;
    r = route(s, false);
    REQUIRE(r.issue.empty());
    CHECK(r.targets == std::vector<int>{s.focus});
    CHECK(r.from[size_t(s.focus)] == standalone);
    for (int i = 0; i < s.count(); ++i)
        s.lanes[size_t(i)].included = false;
    r = route(s, false);
    REQUIRE(r.issue.empty());
    CHECK(r.items.empty());
    CHECK(r.audio.empty());
    CHECK(Json::parse(sent(s, false))["input"][0]["content"].size() == 1);
    s.brief.clear();
    CHECK(route(s, false).need == "Needs a brief or a phrase");
    CHECK(route(s, true).need == "Needs a part in the request");
}

TEST_CASE("What the context line offers is what the request sends", "[context]") {
    everyRequest([](const Song& s, bool everyPart) {
        for (int left : {-1, 0, 3}) {
            auto song = s;
            if (left >= 0)
                song.lanes[size_t(left)].included = false;
            const auto r = route(song, everyPart);
            if (!r.issue.empty() || song.mode == Mode::extract)
                continue;
            INFO("left out " << left);
            const bool alone = !everyPart;
            Sent offered;
            std::vector<int> written;
            for (const auto& o : offers(song, everyPart)) {
                CHECK(o.on == (o.kind == Offer::Kind::part ? song.lanes[size_t(o.lane)].included
                               : o.kind == Offer::Kind::print
                                   ? song.lanes[size_t(o.lane)].at(o.slots[0])->use != SoundUse::local
                                   : false));
                if (o.kind == Offer::Kind::print)
                    CHECK(r.sends(o.lane, song.lanes[size_t(o.lane)].at(o.slots[0])) == o.on);
                if (o.kind != Offer::Kind::part || !o.on)
                    continue;
                for (int slot : o.slots)
                    offered.emplace(o.lane, slot);
                if (o.writes)
                    written.push_back(o.lane);
            }
            // The subject is the sentence's to name.
            if (alone && song.mode != Mode::part)
                for (auto clip : clips(r))
                    if (clip.first == song.focus)
                        offered.insert(clip);
            CHECK(offered == clips(r));
            CHECK(written == (alone ? std::vector<int>{} : r.targets));
        }
    });
}

TEST_CASE("A recording beside the notes is offered once, and on when it goes", "[context]") {
    auto s = band();
    s.mode = Mode::part;
    const auto recording = [&](const Source& extra) {
        std::vector<Offer> found;
        for (const auto& o : offers(s, false, extra))
            if (o.kind == Offer::Kind::recording)
                found.push_back(o);
        return found;
    };
    REQUIRE(recording({}).size() == 1);
    CHECK(recording({})[0] == Offer{Offer::Kind::recording, 2, {0}, false, false, true});
    CHECK(recording(s.lanes[2].a)[0].on);
    CHECK(route(s, false, s.lanes[2].a).items.back().kind == Route::Item::Kind::reference);
}

TEST_CASE("Splitting a mix offers the parts it writes into", "[context]") {
    auto s = band();
    s.mode = Mode::extract;
    s.focus = 2;
    s.lanes[2].pick = 0;
    s.lanes[2].included = false;
    const auto r = route(s, false);
    REQUIRE(r.issue.empty());
    std::vector<int> on;
    for (const auto& o : offers(s, false)) {
        CHECK(o.kind == Offer::Kind::part);
        CHECK(o.slots.empty());
        if (o.on)
            on.push_back(o.lane);
    }
    CHECK(on == r.targets);
}

TEST_CASE("A project keeps each part's place in the request, and one saved before it had one sends what it played",
          "[context][project]") {
    auto s = band();
    s.lanes[0].mute = true;
    s.lanes[3].included = false;
    auto loaded = readSong(saveSong(s));
    CHECK(loaded.lanes[0].mute);
    CHECK(loaded.lanes[0].included);
    CHECK_FALSE(loaded.lanes[3].included);

    // Before, a part was sent while it was heard: such a project says nothing of the request.
    auto old = band();
    old.lanes[0].mute = true;
    old.lanes[0].included = false;
    const auto bytes = saveSong(old);
    const auto project = Json::from_cbor(bytes.begin(), bytes.end());
    for (const auto& track : project.at("tracks"))
        CHECK_FALSE(track.contains("included"));
    loaded = readSong(bytes);
    CHECK(loaded.lanes[0].mute);
    CHECK_FALSE(loaded.lanes[0].included);
    CHECK(loaded.lanes[1].included);
    old.lanes[0].solo = old.lanes[0].mute = false;
    old.lanes[1].solo = true;
    loaded = readSong(saveSong([&] {
        auto solo = old;
        for (int i = 0; i < solo.count(); ++i)
            solo.lanes[size_t(i)].included = solo.audible(i);
        return solo;
    }()));
    CHECK(loaded.lanes[1].included);
    CHECK_FALSE(loaded.lanes[0].included);
    CHECK_FALSE(loaded.lanes[2].included);
}

TEST_CASE("The request's text is every part of it in order, a recording as one line", "[context]") {
    auto s = band();
    s.mode = Mode::part;
    const auto body = proposal(s, false).body;
    const auto text = requestText(body);
    size_t at = 0, recordings = 0;
    const auto request = Json::parse(body);
    CHECK(text.starts_with(request["instructions"].get<std::string>()));
    for (const auto& part : request["input"][0]["content"]) {
        if (part["type"] == "input_text") {
            at = text.find(part["text"].get<std::string>(), at);
            REQUIRE(at != std::string::npos);
        } else
            ++recordings;
    }
    REQUIRE(recordings > 0);
    size_t lines = 0;
    for (size_t i = text.find("[Recording, WAV, "); i != std::string::npos; i = text.find("[Recording, WAV, ", i + 1))
        ++lines;
    CHECK(lines == recordings);
    CHECK(text.find("base64") == std::string::npos);
}

namespace {
using afterbar::test::control;
using afterbar::test::Session;
juce::String help(juce::Component& editor, const char* id) { return control(editor, id).getHelpText(); }
} // namespace

TEST_CASE("The context line puts a part in or out of the request with one click, apart from mute", "[context][ui]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto song = exampleSong();
    song.mode = Mode::part;
    Session s(song);
    auto& ed = *s.window;
    s.p.account->connect("offline", false).get();
    std::string body;
    s.p.services.request = [&](auto&, auto& request, std::stop_token) {
        body = request;
        return test::reply(R"({"parts":[{"track":2,"title":"Answer","idea":"Carry","bars":[[4,53,480,96]]}]})");
    };
    auto& drums = control(ed, "Context 1");
    CHECK(drums.getToggleState());
    CHECK(drums.getButtonText() == "Drums 01");
    CHECK(drums.getDescription() == "In the request");
    CHECK(help(ed, "1 Take 1") == "In the request");
    CHECK(help(ed, "1 Take 2").isEmpty());
    CHECK(control(ed, "Request contents").getButtonText().contains("4 clips"));

    drums.onClick();
    CHECK_FALSE(s.p.book.get().lanes[0].included);
    CHECK_FALSE(s.p.book.get().lanes[0].mute);
    CHECK_FALSE(control(ed, "Context 1").getToggleState());
    CHECK(control(ed, "Context 1").getDescription() == "Not in the request");
    CHECK(help(ed, "1 Take 1").isEmpty());
    CHECK(control(ed, "Request contents").getButtonText().contains("3 clips"));

    control(ed, "1 Mute").onClick();
    control(ed, "3 Solo").onClick();
    CHECK(s.p.book.get().lanes[0].mute);
    CHECK(control(ed, "Context 3").getToggleState());
    CHECK(control(ed, "Context 4").getToggleState());
    CHECK(control(ed, "Request contents").getButtonText().contains("3 clips"));

    control(ed, "Generate").onClick();
    test::untilUI([&] { return !body.empty(); });
    CHECK(body.find("Track 1 ") == std::string::npos);
    CHECK(body.find("Track 3 ") != std::string::npos);
    CHECK(body.find("Track 4 ") != std::string::npos);
}

TEST_CASE("None leaves a new part the brief alone, All puts every part back, and each is one undo", "[context][ui]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto song = exampleSong();
    song.mode = Mode::part;
    Session s(song);
    auto& ed = *s.window;
    control(ed, "Context none").onClick();
    for (int i = 0; i < 4; ++i)
        CHECK_FALSE(s.p.book.get().lanes[size_t(i)].included);
    CHECK(control(ed, "Request contents").getButtonText().contains("the brief alone"));
    CHECK(control(ed, "Generate").getButtonText().startsWith("Write Bass"));
    control(ed, "Undo").onClick();
    for (int i = 0; i < 4; ++i)
        CHECK(s.p.book.get().lanes[size_t(i)].included);
    control(ed, "Context none").onClick();
    control(ed, "Context all").onClick();
    for (int i = 0; i < 4; ++i)
        CHECK(control(ed, ("Context " + std::to_string(i + 1)).c_str()).getToggleState());
    control(ed, "Undo").onClick();
    for (int i = 0; i < 4; ++i)
        CHECK_FALSE(s.p.book.get().lanes[size_t(i)].included);
}

TEST_CASE("All leaves a mix kept for reference out, where its layout put it", "[context][ui]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto song = exampleSong();
    song.mode = Mode::part;
    song.focus = 1;
    song.lanes[0].mixReference = true;
    song.lanes[0].included = false;
    Session s(song);
    control(*s.window, "Context none").onClick();
    control(*s.window, "Context all").onClick();
    CHECK_FALSE(s.p.book.get().lanes[0].included);
    for (int i = 1; i < 4; ++i)
        CHECK(s.p.book.get().lanes[size_t(i)].included);
}

TEST_CASE("Sixteen parts with long names all stay within reach of the context strip", "[context][ui]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Song song;
    song.mode = Mode::part;
    while (song.count() < maxLanes)
        song.lanes.push_back(song.lanes[2]);
    for (int i = 0; i < song.count(); ++i) {
        song.lanes[size_t(i)].name = "A part with a long name " + std::to_string(i + 1);
        song.lanes[size_t(i)].a = std::make_shared<Clip>(phrase(40 + i));
    }
    song.lanes[5].name = std::string(100, 'W');
    Session s(song);
    auto& ed = *s.window;
    auto* strip = dynamic_cast<Context*>(control(ed, "Context none").getParentComponent());
    REQUIRE(strip);
    int shown = 0;
    for (int i = 0; i < song.count(); ++i)
        if (auto* chip = test::byId(ed, "Context " + juce::String(i + 1)); chip && chip->isVisible()) {
            ++shown;
            CHECK(chip->getRight() <= control(ed, "Context none").getX());
            CHECK(chip->getWidth() <= 200);
        }
    const auto rest = strip->hidden();
    CHECK(shown >= 4);
    REQUIRE(shown + int(rest.size()) == song.count());
    CHECK(control(ed, "Context more").getButtonText() == "+" + juce::String(int(rest.size())) + " more");
    CHECK(strip->overflow().getNumItems() == int(rest.size()) + 1);
    if (const auto folder = hba::core::test::environment("AB_SHOTS")) {
        juce::File(*folder).getChildFile("context").createDirectory();
        juce::FileOutputStream out(juce::File(*folder).getChildFile("context/05 sixteen long names.png"));
        out.setPosition(0);
        out.truncate();
        juce::PNGImageFormat().writeImageToStream(ed.createComponentSnapshot(ed.getLocalBounds(), true, 2), out);
    }
    // A part that does not fit goes in and out from the list the strip opens.
    const int last = rest.back().lane;
    strip->flip(rest.back());
    CHECK_FALSE(s.p.book.get().lanes[size_t(last)].included);
    REQUIRE(strip->hidden().size() == rest.size());
    CHECK_FALSE(strip->hidden().back().on);
}

TEST_CASE("The grid marks where the request writes its take", "[context][ui]") {
    juce::ScopedJuceInitialiser_GUI gui;
    Song song;
    song.mode = Mode::part;
    song.lanes[2].a = std::make_shared<Clip>(phrase(60));
    Session s(song);
    auto& ed = *s.window;
    CHECK(help(ed, "2 Take 1") == "The request writes its take here");
    CHECK(help(ed, "3 A") == "In the request");
    CHECK(help(ed, "3 Take 1").isEmpty());
    control<juce::ComboBox>(ed, "Request part").setSelectedId(2, juce::sendNotificationSync);
    CHECK(help(ed, "3 Take 1") == "The request writes its take here");
    control(ed, "Context 3").onClick();
    CHECK(help(ed, "3 Take 1").isEmpty());
    CHECK(help(ed, "3 A").isEmpty());
}

TEST_CASE("The request sheet shows each clip against the bars being written and the text the model reads",
          "[context][ui]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto song = exampleSong();
    song.mode = Mode::continuation;
    song.lanes[0].included = false;
    Session s(song);
    auto& ed = *s.window;
    control(ed, "Request contents").onClick();
    auto& sheet = control<juce::Component>(ed, "Panel");
    const auto picture = control<juce::Component>(sheet, "Request picture").getDescription();
    CHECK(picture.contains("Drums: left out"));
    CHECK(picture.contains("Bass: Take 02 before, writes 4 bars"));
    CHECK(picture.contains("Chords: A before, Take 03 during"));
    auto& list = control<juce::TextEditor>(sheet, "Request text");
    const auto request = proposal(s.p.book.get(), false).body;
    test::untilUI([&] { return list.getText().toStdString() == requestText(request); });
    const auto text = list.getText().toStdString();
    CHECK(text.starts_with(Json::parse(request)["instructions"].get<std::string>()));
    CHECK(text.find("Track 3 ") != std::string::npos);
    CHECK(text.find("Track 1 ") == std::string::npos);
    control(sheet, "Apply").onClick();
}

TEST_CASE("Screenshots: the context line and the request sheet", "[.shots]") {
    test::Shots s("context");
    s.click("Skip to editor", s.find("First phrase"));
    s.click("Load example");
    s.click("New part");
    s.shot("every part");
    s.click("Context 1");
    s.shot("drums left out");
    s.click("Continue");
    s.click("Request contents");
    s.shot("request sheet");
    s.click("Apply", s.find("Panel"));
    s.click("Context none");
    s.click("New part");
    s.shot("nothing else");
}
