// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Account.h"
#include "Compose.h"
#include "Lineage.h"
#include "Shots.h"
#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

using namespace afterbar;

namespace {
std::string answer(const std::vector<int>& lanes) {
    nlohmann::json parts = nlohmann::json::array();
    for (int lane : lanes)
        parts.push_back({{"track", lane + 1}, {"title", "Answer"}, {"idea", "Carry"}, {"bars", {{4, 53, 480, 96}}}});
    nlohmann::json value = nlohmann::json::parse(
        R"({"status":"completed","output":[{"type":"message","content":[{"type":"output_text"}]}]})");
    value["output"][0]["content"][0]["text"] = nlohmann::json{{"parts", parts}}.dump();
    return value.dump();
}

const auto dot = juce::String::fromUTF8(" \xc2\xb7 ");

struct Desk {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    std::unique_ptr<juce::AudioProcessorEditor> window;
    std::vector<std::string> bodies;
    std::vector<int> answering;
    explicit Desk(const Song& song) {
        p.prepareToPlay(48000, 480);
        p.book.restore(song);
        p.account->connect("offline", false).get();
        answering = {song.focus};
        p.services.request = [this](auto&, auto& body, std::stop_token) {
            bodies.push_back(body);
            return answer(answering);
        };
        window.reset(p.createEditor());
        window->setSize(1192, 820);
        window->setVisible(true);
    }
    ~Desk() { p.services.finish(); }
    juce::Component* find(const char* id) const { return test::byId(*window, id); }
    template <class T = juce::Button> T& control(const char* id) {
        INFO(id);
        auto* c = dynamic_cast<T*>(find(id));
        REQUIRE(c);
        REQUIRE(c->isVisible());
        REQUIRE(c->isEnabled());
        return *c;
    }
    juce::String text(const char* id) { return control(id).getButtonText(); }
    // What a button that sends a request asks for, without its price.
    juce::String asks(const char* id) { return text(id).upToFirstOccurrenceOf(dot, false, false); }
    juce::String says(const char* id) const {
        INFO(id);
        REQUIRE(find(id));
        return find(id)->getDescription();
    }
    void settle() { juce::MessageManager::getInstance()->runDispatchLoopUntil(60); }
    std::string press(const char* id) {
        const auto sent = bodies.size();
        control(id).onClick();
        const auto end = juce::Time::getMillisecondCounterHiRes() + 3000;
        while ((p.running || bodies.size() == sent || find("Activity")->isVisible()) &&
               juce::Time::getMillisecondCounterHiRes() < end)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
        REQUIRE(bodies.size() == sent + 1);
        REQUIRE_FALSE(p.running);
        return bodies.back();
    }
};

Clip notes(int pitch, int bars = 1) { return {{120, 4, 4}, bars, {{0, pitch, 471, 112}, {966, pitch + 2, 489, 99}}}; }
Source audio(float level) {
    Clip c{{120, 4, 4}, 1, {}, std::vector<float>(48000, level), 24000};
    c.right.assign(48000, -level);
    return std::make_shared<Clip>(std::move(c));
}

// Bass: A with a full print, Take 01 after A and Take 02 after Take 01. Chords: MIDI in A and a recording in B that
// can go with a request as the extra reference.
Song threeSteps() {
    Song s;
    s.bars = 1;
    s.mode = Mode::continuation;
    auto& bass = s.lanes[1];
    bass.a = std::make_shared<Clip>(notes(40));
    bass.setSound(audio(.2f), SoundUse::full);
    bass.add(notes(43), "Answer", {}, 0, 0);
    bass.add(notes(46), "Climb", {}, 0, 2);
    bass.pick = 0;
    auto& chords = s.lanes[2];
    chords.a = std::make_shared<Clip>(notes(60));
    chords.b = audio(.3f);
    return s;
}
constexpr int chordsB = 2 * 2 + 1 + 2;

// A, then four takes each written after the one before, the last landing on B.
Lane fourSteps() {
    Lane l{"Bass", 1, Voice::mono};
    l.a = std::make_shared<Clip>(notes(40));
    l.b = std::make_shared<Clip>(notes(52));
    l.add(notes(43), "One", {}, 0, 0);
    l.add(notes(45), "Two", {}, 0, 2);
    l.add(notes(47), "Three", {}, 0, 3);
    l.add(notes(49, 2), "Four", {}, 0, 4, true);
    return l;
}
} // namespace

TEST_CASE("A take's chain runs back through every take it followed to the clip it began from", "[lineage]") {
    auto l = fourSteps();
    CHECK(l.chain(4) == std::vector{0, 2, 3, 4});
    CHECK(l.chain(5) == std::vector{0, 2, 3, 4, 5});
    CHECK(l.context(5) == std::vector{0, 2, 3, 4, 5, 1});
    CHECK(l.context(4) == l.chain(4));
    CHECK(l.chain(0) == std::vector{0});
    CHECK(origin(l, 2) == "after A");
    CHECK(origin(l, 4) == "after 02");
    CHECK(origin(l, 5) == "to B");
    CHECK(origin(l, 0).isEmpty());

    SECTION("Deleting a take in the middle starts its follower a line of its own") {
        l.pick = 3;
        l.eraseTake();
        CHECK(origin(l, 3).isEmpty());
        CHECK(l.chain(3) == std::vector{3});
        CHECK(origin(l, 4) == "to B");
        CHECK(l.chain(4) == std::vector{3, 4});
        CHECK(l.context(4) == std::vector{3, 4, 1});
    }
    SECTION("A take saved before takes kept their origin follows A and lands on B when there is one") {
        Lane old;
        old.a = l.a;
        old.add(notes(43), "Saved", {}, 0);
        CHECK(old.follows(2) == 0);
        CHECK(old.chain(2) == std::vector{0, 2});
        CHECK(origin(old, 2) == "after A");
        old.b = l.b;
        CHECK(origin(old, 2) == "to B");
        CHECK(old.context(2) == std::vector{0, 2, 1});
        old.a.reset();
        CHECK(old.chain(2) == std::vector{2});
        CHECK(origin(old, 2) == "to B");
    }
    SECTION("Arpeggios, cuts and imports stand alone") {
        l.add(notes(50), "Arp", {}, 0, standalone);
        CHECK(origin(l, 6).isEmpty());
        CHECK(l.chain(6) == std::vector{6});
    }
}

TEST_CASE("A long line keeps its source and its last steps when it has to shorten", "[lineage]") {
    const auto type = font(11, true);
    juce::StringArray steps{"A", "01", "02", "03", "04", "05", "06", "07"};
    const auto whole = steps.joinIntoString(chevron);
    CHECK(chainText(steps, type, 1000) == whole);
    const auto narrow = chainText(steps, type, 80);
    CHECK(narrow.startsWith("A" + chevron + ellipsis + chevron));
    CHECK(narrow.endsWith("06" + chevron + "07"));
    CHECK(juce::GlyphArrangement::getStringWidth(type, narrow) <= 80);
    juce::StringArray parts{"Drums Take 01", "Bass Take 02", "Chords A", "Lead Take 03", "Pad B"};
    CHECK(listText(parts, type, 1000) == parts.joinIntoString(dot));
    const auto cut = listText(parts, type, 200);
    CHECK(cut.endsWith(" more"));
    CHECK(cut.startsWith("Drums Take 01"));
    CHECK(juce::GlyphArrangement::getStringWidth(type, cut) <= 200);
}

TEST_CASE("With A selected, Continue writes after A and offers no second request", "[lineage]") {
    auto song = threeSteps();
    Desk d(song);
    CHECK(d.text("Generate") == "Continue from A" + dot + dollars(forecast(song, false, false)));
    CHECK_FALSE(d.find("Regenerate")->isVisible());
    CHECK(d.says("Generate") == "Continue Bass from A for 1 bar");
    CHECK(d.press("Generate") == proposal(song, false).body);
    CHECK(d.p.book.get().lane().follows(d.p.book.get().lane().pick) == 0);
}

TEST_CASE("Continue writes after the selected take and Another writes its step again", "[lineage]") {
    auto song = threeSteps();
    const auto reference = song.lanes[2].b;
    // A request is the song with the clip it writes after selected: Continue sends the song as it is, Another sends
    // it with the step's source selected.
    auto body = [&](int pick) {
        auto s = song;
        s.lane().pick = pick;
        return proposal(s, false, reference).body;
    };
    auto price = [&](int pick) {
        auto s = song;
        s.lane().pick = pick;
        return "$" + juce::String(forecast(s, false, false, reference), 4);
    };
    SECTION("A continuation of A") {
        song.lane().pick = 2;
        Desk d(song);
        d.control<juce::ComboBox>("Audio reference").setSelectedId(chordsB, juce::sendNotificationSync);
        CHECK(d.asks("Generate") == "Continue from Take 01");
        CHECK(d.says("Generate") == "Continue Bass from Take 01 for 1 bar");
        CHECK(d.text("Regenerate") == "Another after A" + dot + price(0));
        SECTION("Continue") {
            CHECK(d.press("Generate") == body(2));
            CHECK(d.p.book.get().lane().follows(4) == 2);
        }
        SECTION("Another") {
            CHECK(d.press("Regenerate") == body(0));
            const auto after = d.p.book.get();
            CHECK(after.lane().pick == 4);
            CHECK(after.lane().follows(4) == 0);
            CHECK(d.text("Regenerate").startsWith("Another after A"));
        }
    }
    SECTION("A take two steps from A") {
        song.lane().pick = 3;
        Desk d(song);
        d.control<juce::ComboBox>("Audio reference").setSelectedId(chordsB, juce::sendNotificationSync);
        CHECK(d.asks("Generate") == "Continue from Take 02");
        CHECK(d.text("Regenerate").startsWith("Another after "));
        CHECK(d.text("Regenerate").endsWith(price(2)));
        CHECK(d.find("Regenerate")->getTitle() == "Another after Take 01" + dot + price(2));
        SECTION("Continue") { CHECK(d.press("Generate") == body(3)); }
        SECTION("Another") {
            CHECK(d.press("Regenerate") == body(2));
            CHECK(d.p.book.get().lane().follows(4) == 2);
        }
    }
    SECTION("A continuation of Take 02 is written after it") {
        song.lane().pick = 3;
        Desk d(song);
        d.press("Generate");
        const auto after = d.p.book.get();
        CHECK(after.lane().chain(after.lane().pick) == std::vector{0, 2, 3, 4});
        CHECK(d.asks("Generate") == "Continue from Take 03");
        CHECK(d.find("Regenerate")->getTitle().startsWith("Another after Take 02"));
    }
}

TEST_CASE("All parts names each part's selected clip and continues from it", "[lineage]") {
    auto song = threeSteps();
    song.lane().pick = 3;
    Desk d(song);
    d.answering = {1, 2};
    d.control<juce::ComboBox>("Request part").setSelectedId(2, juce::sendNotificationSync);
    CHECK(d.says("Generate") == "Continue all 2 parts from Bass Take 02" + dot + "Chords A for 1 bar each");
    CHECK(d.asks("Generate") == "Continue 2 parts");
    auto expected = d.p.book.get();
    CHECK(d.press("Generate") == proposal(expected, true).body);
    auto after = d.p.book.get();
    CHECK(after.lanes[1].follows(after.lanes[1].pick) == 3);
    CHECK(after.lanes[2].follows(after.lanes[2].pick) == 0);
}

TEST_CASE("Play context, Join and the song run each selected take's whole chain and its landing", "[lineage]") {
    Song song;
    song.mode = Mode::continuation;
    song.lane() = fourSteps();
    song.lane().pick = 5;
    const auto& l = song.lane();
    auto path = timeline(song, Listen::context);
    REQUIRE(path.size() == 6);
    const std::vector<int> slots{0, 2, 3, 4, 5, 1};
    for (size_t i = 0; i < path.size(); ++i) {
        CHECK(path[i].slot == slots[i]);
        CHECK(path[i].offset == int(i < 5 ? i : 6) * 3840);
    }

    SECTION("The roll names every section of the line") {
        Desk d(song);
        d.control("Chain").onClick();
        d.control("Play").onClick();
        d.settle();
        auto& roll = d.control<Roll>("Piano roll");
        CHECK(roll.sections().size() == 6);
        CHECK(roll.getDescription() == "A   /   Lead-in, Take 01   /   Lead-in, Take 02   /   Lead-in, Take 03   /   "
                                       "Lead-in, Take 04   /   Edit, B   /   Landing");
        d.p.preview.stop();
    }
    SECTION("Join writes the line end to end as one standalone take, in one undo step") {
        Desk d(song);
        d.control("Join").onClick();
        const auto joined = d.p.book.get();
        const auto& take = joined.lane().takes.back();
        CHECK(joined.lane().takes.size() == 5);
        CHECK(take.from == standalone);
        CHECK(take.clip->bars == 7);
        std::vector<Note> expected;
        int start = 0;
        for (int slot : slots) {
            for (auto n : l.at(slot)->notes)
                expected.push_back({n.tick + start, n.pitch, n.length, n.velocity});
            start += l.at(slot)->ticks();
        }
        CHECK(take.clip->notes == expected);
        d.control("Undo").onClick();
        CHECK(d.p.book.get() == song);
    }
    SECTION("The song plays every selected take together, each part's chain leading up to it") {
        song.lanes[2].a = std::make_shared<Clip>(notes(60));
        song.lanes[2].add(notes(62), "Answer", {}, 0, 0);
        song.lanes[3].a = std::make_shared<Clip>(notes(70, 2));
        auto parts = timeline(song, Listen::song);
        auto at = [&](int lane, int slot) {
            auto it = std::find_if(parts.begin(), parts.end(),
                                   [&](const Segment& s) { return s.lane == lane && s.slot == slot; });
            REQUIRE(it != parts.end());
            return it->offset;
        };
        CHECK(at(3, 0) == 0);
        CHECK(at(1, 0) == 0);
        CHECK(at(1, 2) == 7680);
        CHECK(at(1, 5) == 3 * 3840 + 7680);
        CHECK(at(2, 0) == at(1, 4));
        CHECK(at(2, 2) == at(1, 5));
        CHECK(at(1, 1) == at(1, 5) + 2 * 3840);
        CHECK(parts.size() == 9);
        size_t count = 0;
        for (const auto& track : splitMidi(bandMidi(song, true), song.grid))
            count += track.clip->notes.size();
        CHECK(count == 18);
    }
}

TEST_CASE("Each take cell says what it follows, and selecting a take lights its line", "[lineage]") {
    Song song;
    song.mode = Mode::continuation;
    song.lane() = fourSteps();
    song.lane().add(notes(50), "Arp", {}, 0, standalone);
    song.lane().pick = 4;
    Desk d(song);
    CHECK(d.says("2 Take 1") == "after A, leads to Take 03");
    CHECK(d.says("2 Take 2") == "after 01, leads to Take 03");
    CHECK(d.says("2 A") == "leads to Take 03");
    CHECK(d.says("2 B").isEmpty());
    CHECK(d.says("2 Take 3") == "after 02");
    CHECK(d.says("2 Take 4") == "to B");

    SECTION("A bridge offers no second request, and a standalone take says nothing and lights nothing") {
        d.control("2 Take 4").onClick();
        CHECK(d.asks("Generate") == "Continue from Take 04");
        CHECK_FALSE(d.find("Regenerate")->isVisible());
        CHECK(d.says("2 Take 3") == "after 02, leads to Take 04");
        d.control("Next take").onClick();
        REQUIRE(d.p.book.get().lane().pick == 6);
        CHECK(d.text("2 Take 4") == "Arp");
        CHECK(d.says("2 Take 4").isEmpty());
        CHECK(d.says("2 A").isEmpty());
        CHECK_FALSE(d.find("Regenerate")->isVisible());
    }
    SECTION("A take whose source is on another page names it") {
        auto more = song;
        for (int i = 0; i < 3; ++i)
            more.lane().add(notes(55), "Filler", {}, 0, standalone);
        more.lane().add(notes(57), "Late", {}, 0, 2);
        Desk late(more);
        REQUIRE(late.p.book.get().lane().pick == 10);
        CHECK(late.text("2 Take 4") == "Late");
        CHECK(late.says("2 Take 4") == "after 01");
        CHECK(late.says("2 A") == "leads to Take 09");
        CHECK(late.says("Generate") == "Continue Bass from Take 09 for 4 bars");
    }
    SECTION("Deleting the middle take re-points its follower, and Undo brings the line back") {
        d.control("2 Take 2").onClick();
        d.control("Clear").onClick();
        REQUIRE(d.p.book.get().lane().pick == 3);
        CHECK(d.says("2 Take 2").isEmpty());
        CHECK(d.says("2 Take 3") == "to B");
        CHECK(d.says("2 A").isEmpty());
        d.control("Undo").onClick();
        CHECK(d.says("2 Take 3").startsWith("after 02"));
        CHECK(d.says("2 Take 2").startsWith("after 01"));
        CHECK(d.says("2 Take 1") ==
              "after A, leads to Take " + juce::String(d.p.book.get().lane().pick - 1).paddedLeft('0', 2));
    }
}

TEST_CASE("Screenshots: a take's line, A, and All parts in Continue", "[.shots]") {
    test::Shots s("lineage");
    s.click("Skip to editor", s.find("First phrase"));
    auto song = exampleSong();
    song.mode = Mode::continuation;
    song.focus = 3;
    auto& lead = song.lanes[3];
    lead.add(*lead.takes[0].clip, "Answer", "Climb to the fifth, then leave bar four open.", .0427, 2);
    lead.add(*lead.takes[1].clip, "Second answer", {}, .0398, 6);
    lead.pick = 6;
    s.processor.book.restore(song);
    s.editor.reset(s.processor.createEditor());
    s.shot("second step selected");
    s.editor->setSize(834, 574);
    s.shot("second step small");
    s.editor->setSize(1192, 820);
    s.click("Previous takes");
    s.shot("second step, its source on view");
    s.click("Next take");
    s.shot("third step selected");
    s.editor->setSize(834, 574);
    s.shot("third step small");
    s.editor->setSize(1192, 820);
    s.click("4 A");
    s.shot("A selected");
    dynamic_cast<juce::ComboBox&>(*s.find("Request part")).setSelectedId(2, juce::sendNotificationSync);
    s.shot("all parts");
    s.editor->setSize(834, 574);
    s.shot("all parts small");
    s.editor->setSize(1192, 820);
    dynamic_cast<juce::ComboBox&>(*s.find("Request part")).setSelectedId(1, juce::sendNotificationSync);
    for (int i = 0; i < 6; ++i)
        lead.add(*lead.takes[size_t(i % 4)].clip, "Step " + std::to_string(i + 3), {}, .04, lead.pick);
    s.processor.book.restore(song);
    s.editor.reset(s.processor.createEditor());
    s.shot("a long line");
}
