// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Card.h"
#include "Editor.h"
#include "Favourites.h"
#include "Legend.h"
#include "Listing.h"
#include "SoundList.h"
#include "SoundMenu.h"
#include "Stage.h"
#include <catch2/catch_test_macros.hpp>
#include <hba/core/wav.h>
#include <hba/host/message_thread.h>
#include <chrono>

namespace {
using kd::Family;
using kd::Id;

struct Sounds {
    juce::File root = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(juce::Uuid().toString());
    juce::File dir = root.getChildFile("library"), other = root.getChildFile("other");
    Sounds() {
        REQUIRE(dir.createDirectory().wasOk());
        REQUIRE(other.createDirectory().wasOk());
        for (int i = 0; i < 12; ++i) {
            std::vector<float> audio(7200 + static_cast<std::size_t>(i) * 600);
            for (std::size_t j = 0; j < audio.size(); ++j)
                audio[j] = .35f * static_cast<float>(std::sin(static_cast<double>(j) * .02 * (1 + i)));
            const auto name = "Clip " + juce::String(i) + ".wav";
            REQUIRE(hba::core::writeWavFloat(dir.getChildFile(name).getFullPathName().toStdString(), audio, 1, 48000));
            if (i < 4)
                REQUIRE(hba::core::writeWavFloat(other.getChildFile(name).getFullPathName().toStdString(), audio, 1,
                                                 48000));
        }
    }
    ~Sounds() { root.deleteRecursively(); }
};
juce::Component* named(juce::Component& c, const juce::String& id) {
    if (c.getComponentID() == id)
        return &c;
    for (auto* child : c.getChildren())
        if (auto* hit = named(*child, id))
            return hit;
    return nullptr;
}
bool settled(kd::Browser& b) { return b.library() && !b.scanning() && !b.ranking() && !b.sorting(); }
Id find(const kd::Browser& b, const juce::String& file) {
    for (Id i = 0; b.sound(i); ++i)
        if (b.sound(i)->path.getFileName() == file)
            return i;
    return kd::none;
}

// Sounds with a family, a name and a length, placed on the map in rows.
std::shared_ptr<kd::Library> synthetic(std::size_t n) {
    auto lib = std::make_shared<kd::Library>();
    lib->sounds.resize(n);
    for (Id i = 0; i < n; ++i) {
        auto& s = lib->sounds[i];
        s.scores[(i * 7) % kd::kRoles.size()] = 1;
        s.title = "Sound " + juce::String(static_cast<int>((i * 7919) % n));
        s.clip.rate = 48000;
        s.clip.frames = static_cast<int>(4800 + (i * 37) % 9000);
        s.clip.digest[0] = static_cast<std::uint8_t>(i);
        s.clip.digest[1] = static_cast<std::uint8_t>(i >> 8);
        s.clip.digest[2] = static_cast<std::uint8_t>(i >> 16);
        s.point = {static_cast<float>((i * 157) % 951) - 475.f, static_cast<float>((i * 237) % 663) - 331.f};
    }
    return lib;
}
} // namespace

TEST_CASE("A legend click shows one family, a second shows all again and a modified click adds or removes", "[shell]") {
    using kd::familyBit, kd::kAllFamilies, kd::ui::legendClick;
    const auto kicks = familyBit(Family::kicks), hats = familyBit(Family::hats);
    CHECK(legendClick(kAllFamilies, Family::kicks, false) == kicks);
    CHECK(legendClick(kicks, Family::kicks, false) == kAllFamilies);
    CHECK(legendClick(kicks, Family::hats, false) == hats);
    CHECK(legendClick(kicks, Family::hats, true) == (kicks | hats));
    CHECK(legendClick(kicks | hats, Family::kicks, true) == hats);
    INFO("Removing the last family shown must show every family, never an empty map");
    CHECK(legendClick(hats, Family::hats, true) == kAllFamilies);
    CHECK(legendClick(kAllFamilies, Family::hats, true) == (kAllFamilies & ~hats));
}

TEST_CASE("The hover card never covers its dot and never leaves the map", "[shell]") {
    const auto area = kd::ui::Stage::mapArea().reduced(12);
    for (float clearance : {6.f, 12.f, 20.f})
        for (float x = area.getX(); x <= area.getRight(); x += 17)
            for (float y = area.getY(); y <= area.getBottom(); y += 13) {
                const kd::ui::XY dot{x, y};
                const auto card = kd::ui::cardPlace(dot, clearance, area);
                CAPTURE(x, y, clearance);
                INFO("cardPlace must keep the card inside the map and clear of the dot it describes");
                CHECK(area.contains(card));
                CHECK_FALSE(card.intersects(kd::ui::Rect{x - clearance, y - clearance, 2 * clearance, 2 * clearance}));
                CHECK(card.getWidth() == kd::ui::cardWidth);
            }
}

TEST_CASE("Search, families and stars combine into what shows and what each chip counts", "[shell]") {
    const auto lib = synthetic(400);
    std::vector<std::uint8_t> search(lib->sounds.size()), stars(lib->sounds.size());
    for (Id i = 0; i < search.size(); ++i) {
        search[i] = i % 3 != 0;
        stars[i] = i % 5 == 0;
    }
    const auto kicks = kd::familyBit(Family::kicks) | kd::familyBit(Family::hats);
    for (const bool starredOnly : {false, true})
        for (const auto families : {kd::kAllFamilies, kicks}) {
            const auto shown = kd::show(*lib, search, families, starredOnly, stars);
            Id count = 0, starred = 0;
            std::array<Id, kd::kFamilies> per{};
            for (Id i = 0; i < lib->sounds.size(); ++i) {
                const auto f = kd::family(lib->sounds[i]);
                const bool passes = search[i] && (!starredOnly || stars[i]);
                const bool visible = passes && (families & kd::familyBit(f));
                count += visible;
                starred += visible && stars[i];
                per[static_cast<Id>(f)] += passes;
                CAPTURE(i, starredOnly, families);
                INFO("show() must let a sound through only when the search, its family and the starred filter all do");
                CHECK((shown.mask.empty() || shown.mask[i] != 0) == visible);
            }
            CHECK(shown.count == count);
            CHECK(shown.starred == starred);
            INFO("A chip counts what its family alone would show: the search and the starred filter, not the others");
            CHECK(shown.perFamily == per);
        }
    INFO("Everything passing shows as an empty mask, as a search does");
    CHECK(kd::show(*lib, {}, kd::kAllFamilies, false, {}).mask.empty());
}

TEST_CASE("Every results order is total, stable and keeps ties in map order", "[shell]") {
    const auto lib = synthetic(1000);
    const auto first = kd::orders(*lib), again = kd::orders(*lib);
    REQUIRE(first);
    for (Id k = 0; k < kd::sortNames.size(); ++k) {
        const auto sort = static_cast<kd::Sort>(k);
        const auto& order = (*first)[sort];
        CAPTURE(kd::sortNames[k]);
        INFO("Each order must list every sound once and come out the same on every run");
        REQUIRE(order.size() == lib->sounds.size());
        auto seen = order;
        std::sort(seen.begin(), seen.end());
        CHECK(std::adjacent_find(seen.begin(), seen.end()) == seen.end());
        CHECK(order == (*again)[sort]);
    }
    const auto& byName = (*first)[kd::Sort::name];
    for (Id i = 1; i < byName.size(); ++i) {
        const auto& a = lib->sounds[byName[i - 1]];
        const auto& b = lib->sounds[byName[i]];
        const int c = a.caption().compareNatural(b.caption());
        CHECK((c < 0 || (c == 0 && byName[i - 1] < byName[i])));
    }
    const auto& byFamily = (*first)[kd::Sort::family];
    for (Id i = 1; i < byFamily.size(); ++i)
        CHECK(kd::family(lib->sounds[byFamily[i - 1]]) <= kd::family(lib->sounds[byFamily[i]]));
    const auto& byLength = (*first)[kd::Sort::length];
    for (Id i = 1; i < byLength.size(); ++i)
        CHECK(lib->sounds[byLength[i - 1]].clip.frames <= lib->sounds[byLength[i]].clip.frames);
    INFO("Map order walks the map: consecutive sounds sit close together far more often than in index order");
    const auto& byMap = (*first)[kd::Sort::map];
    double walked = 0, indexed = 0;
    for (Id i = 1; i < byMap.size(); ++i) {
        walked += std::hypot(lib->sounds[byMap[i]].point.x - lib->sounds[byMap[i - 1]].point.x,
                             lib->sounds[byMap[i]].point.y - lib->sounds[byMap[i - 1]].point.y);
        indexed += std::hypot(lib->sounds[i].point.x - lib->sounds[i - 1].point.x,
                              lib->sounds[i].point.y - lib->sounds[i - 1].point.y);
    }
    CHECK(walked < indexed * .25);
}

TEST_CASE("The results list stays quick at a hundred thousand sounds", "[shell][performance]") {
    using Clock = std::chrono::steady_clock;
    const auto lib = synthetic(100000);
    auto start = Clock::now();
    const auto all = kd::orders(*lib);
    const auto sorted = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    std::vector<std::uint8_t> search(lib->sounds.size(), 1), stars(lib->sounds.size());
    for (Id i = 0; i < stars.size(); i += 9)
        stars[i] = 1;
    start = Clock::now();
    const auto shown =
        kd::show(*lib, search, kd::familyBit(Family::snares) | kd::familyBit(Family::kicks), false, stars);
    const auto rows = kd::listed((*all)[kd::Sort::name], shown.mask);
    const auto filtered = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    UNSCOPED_INFO("orders " << sorted << " ms, filter and list " << filtered << " ms for " << rows.size() << " rows");
    CHECK(rows.size() == shown.count);
    INFO("Sorting runs off the message thread; a filter change runs on it and must stay under a frame or two");
    CHECK(filtered < 40);
    CHECK(sorted < 4000);
}

TEST_CASE("Stars follow a sound's audio into every map and outlive the instance", "[shell][favourites]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Sounds f;
    const auto cache = f.root.getChildFile("cache");
    {
        kd::Processor p(cache);
        auto& b = p.browser();
        b.open(f.dir);
        REQUIRE(hba::host::runMessageThreadUntil([&] { return settled(b); }));
        const auto clip = find(b, "Clip 2.wav");
        REQUIRE(clip != kd::none);
        CHECK_FALSE(b.starred(clip));
        b.star(clip, true);
        b.star(find(b, "Clip 9.wav"), true);
        CHECK(b.starred(clip));
        CHECK(b.starredCount() == 2);
        b.open(f.other);
        REQUIRE(hba::host::runMessageThreadUntil([&] { return settled(b) && b.library()->sounds.size() == 4; }));
        INFO("A star belongs to the audio, so the same file in another map is starred there too");
        CHECK(b.starred(find(b, "Clip 2.wav")));
        CHECK(b.starredCount() == 1);
    }
    kd::Processor later(cache);
    auto& b = later.browser();
    b.open(f.dir);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return settled(b); }));
    INFO("Stars are the player's, written to the maps folder, so a new instance reads them back");
    CHECK(b.starred(find(b, "Clip 2.wav")));
    CHECK(b.starred(find(b, "Clip 9.wav")));
    CHECK_FALSE(b.starred(find(b, "Clip 3.wav")));
    kd::Session session = later.session();
    CHECK(session.families == kd::kAllFamilies);
}

TEST_CASE("The browser's filters reach the count, the map, the list and the session", "[shell]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Sounds f;
    kd::Processor p(f.root.getChildFile("cache"));
    auto& b = p.browser();
    b.open(f.dir);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return settled(b); }));
    const auto total = b.count();
    REQUIRE(total == 12);
    CHECK(b.results().size() == total);
    const auto one = kd::family(*b.sound(0));
    b.families(kd::familyBit(one));
    Id expected = 0;
    for (Id i = 0; i < total; ++i)
        expected += kd::family(*b.sound(i)) == one;
    CHECK(b.count() == expected);
    CHECK(b.results().size() == expected);
    for (Id i = 0; i < total; ++i)
        CHECK(b.visible(i) == (kd::family(*b.sound(i)) == one));
    CHECK(b.familyCounts()[static_cast<Id>(one)] == expected);
    b.families(kd::kAllFamilies);
    const auto three = find(b, "Clip 3.wav"), seven = find(b, "Clip 7.wav");
    b.star(three, true);
    b.star(seven, true);
    b.starredOnly(true);
    CHECK(b.count() == 2);
    CHECK(b.starredShown() == 2);
    auto listed = b.results();
    std::sort(listed.begin(), listed.end());
    CHECK(listed == std::vector<Id>{std::min(three, seven), std::max(three, seven)});
    CHECK(b.starredResults().size() == 2);
    b.filter("Clip 7");
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.ranking(); }));
    INFO("The search and the starred filter must combine");
    CHECK(b.count() == 1);
    CHECK(b.visible(seven));
    CHECK_FALSE(b.visible(three));
    b.sort(kd::Sort::length);
    juce::MemoryBlock saved;
    p.getStateInformation(saved);
    kd::Processor recalled;
    recalled.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    INFO("The filter and the order are the session's; the stars are not");
    CHECK(recalled.session().starredOnly);
    CHECK(recalled.session().sort == kd::Sort::length);
    CHECK(recalled.session().families == kd::kAllFamilies);
}

TEST_CASE("A sound's menu pins, stars, reveals, copies and puts it on a pad, and a drag carries its file", "[shell]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Sounds f;
    kd::Processor p(f.root.getChildFile("cache"));
    auto& b = p.browser();
    b.open(f.dir);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return settled(b); }));
    const auto other = b.group()[1];
    REQUIRE(other != kd::none);
    auto menu = kd::ui::soundMenu(b, other);
    juce::StringArray items;
    bool pads = false;
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();) {
        const auto& item = it.getItem();
        items.add(item.text);
        if (item.subMenu) {
            int n = 0;
            for (juce::PopupMenu::MenuItemIterator sub(*item.subMenu); sub.next();)
                ++n;
            pads = n == static_cast<int>(kd::kPads);
        }
    }
    INFO(items.joinIntoString(" | "));
    for (const auto* word : {"Pin", "Star", "Copy path", "Use on pad"})
        CHECK(items.contains(word));
    CHECK(items.contains(kd::ui::revealLabel()));
    CHECK(pads);
    kd::ui::chooseFromMenu(b, other, kd::ui::starItem);
    CHECK(b.starred(other));
    CHECK(kd::ui::soundMenu(b, other).containsAnyActiveItems());
    kd::ui::chooseFromMenu(b, other, kd::ui::copyItem);
    CHECK(juce::SystemClipboard::getTextFromClipboard() == b.sound(other)->path.getFullPathName());
    kd::ui::chooseFromMenu(b, other, kd::ui::pinItem);
    CHECK(b.selected() == other);
    INFO("A drag out must carry the sound's own file");
    CHECK(kd::ui::dragFile(b, other) == b.sound(other)->path);
    CHECK(kd::ui::dragFile(b, kd::none) == juce::File{});
}

TEST_CASE("The legend and the results list are reachable by keyboard and hidden pages do no work", "[shell]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Sounds f;
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
    kd::Processor p(f.root.getChildFile("cache"));
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
    p.prepareToPlay(48000, 256);
    auto& b = p.browser();
    b.open(f.dir);
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditorAndMakeActive());
    REQUIRE(hba::host::runMessageThreadUntil([&] { return settled(b); }));
    hba::host::runMessageThread(.05);
    int chips = 0;
    for (Id i = 0; i < kd::kFamilies; ++i) {
        auto* chip = named(*editor, "family" + juce::String(kd::familyNames[i]));
        REQUIRE(chip);
        CAPTURE(kd::familyNames[i]);
        CHECK(chip->isVisible() == (b.familyCounts()[i] > 0));
        if (!chip->isVisible())
            continue;
        ++chips;
        INFO("Every chip must be a focusable button whose name says its family and count");
        CHECK(chip->getWantsKeyboardFocus());
        CHECK(chip->getTitle().startsWith(kd::familyNames[i]));
    }
    CHECK(chips > 0);
    CHECK(named(*editor, "starredFilter")->getWantsKeyboardFocus());
    auto* list = dynamic_cast<kd::ui::SoundList*>(named(*editor, "soundList"));
    REQUIRE(list);
    CHECK_FALSE(list->isVisible());
    const auto before = list->updates();
    b.filter("Clip 1");
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.ranking(); }));
    b.filter({});
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !b.ranking(); }));
    hba::host::runMessageThread(.05);
    INFO("A hidden list must not rebuild while the browser changes");
    CHECK(list->updates() == before);
    dynamic_cast<juce::Button*>(named(*editor, "railResults"))->onClick();
    hba::host::runMessageThread(.05);
    REQUIRE(list->isVisible());
    CHECK(list->updates() == before + 1);
    auto& box = list->box();
    CHECK(box.getWantsKeyboardFocus());
    CHECK(box.getNumRowsOnScreen() > 0);
    box.selectRow(0);
    CHECK(box.keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    const auto second = list->rowSound(1);
    CHECK(box.getSelectedRow() == 1);
    CHECK(box.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    INFO("Return in the list pins the selected row");
    CHECK(b.selected() == second);
}

TEST_CASE("The About page shows the logotype, the tile and one sentence each", "[shell]") {
    const auto config = kd::aboutKindred();
    CHECK(config.wordmarkData != nullptr);
    CHECK(config.wordmarkSize > 0);
    CHECK(config.monogramData != nullptr);
    CHECK(config.monogramSize > 0);
    CHECK(juce::approximatelyEqual(config.wordmarkWidth, 54.f * 1400.5f / 334.f));
    const juce::String headline(config.headline), body(config.body);
    INFO("The headline is one plain phrase and the body one sentence");
    CHECK(headline.isNotEmpty());
    CHECK_FALSE(headline.containsChar('.'));
    CHECK(body.endsWithChar('.'));
    CHECK(body.indexOfChar('.') == body.length() - 1);
    CHECK(config.backgroundArgb == 0xff09090bu);
}
