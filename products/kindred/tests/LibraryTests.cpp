// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include <kd/kit_selector.h>
#include "Library.h"
#include <juce_events/juce_events.h>
#include <hba/core/wav.h>
#include <catch2/catch_test_macros.hpp>
#include <atomic>
#include <chrono>
#include <cmath>
#include <future>
#include <thread>
#include <filesystem>
#include <memory>
#include <system_error>

namespace {
struct Kit {
    juce::File root = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getChildFile("Kindred test " + juce::Uuid().toString());
    juce::File cache = root.getChildFile("data");
    juce::File wav = root.getChildFile("sounds");
    Kit() { REQUIRE(wav.createDirectory().wasOk()); }
    ~Kit() { root.deleteRecursively(); }
    void sound(const juce::String& name, double hz, int rate = 48000) {
        std::vector<float> data(static_cast<std::size_t>(rate / 2));
        for (std::size_t i = 0; i < data.size(); ++i) {
            const double t = static_cast<double>(i) / rate;
            data[i] = static_cast<float>(.8 * std::sin(t * hz * 6.28318) * std::exp(-6 * t));
        }
        auto f = wav.getChildFile(name);
        REQUIRE(f.getParentDirectory().createDirectory().wasOk());
        REQUIRE(hba::core::writeWavFloat(f.getFullPathName().toStdString(), data, 1, rate));
    }
};
} // namespace
TEST_CASE("Folder scan rejects bad files, records duplicate paths and caches without moving old pins") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Kit kit;
    kit.sound("Alpha.wav", 43);
    kit.sound("Bass/Alpha copy.wav", 43);
    kit.sound("Snare.wav", 431, 44100);
    kit.sound("Bass/Zero.wav", 0);
    REQUIRE(kit.wav.getChildFile("Broken.wav").replaceWithText("WAVE"));
    auto first = kd::scan(kit.wav, kit.cache, {}, {});
    REQUIRE(first);
    REQUIRE(first->sounds.size() == 2);
    CHECK(first->duplicates == 1);
    CHECK(first->failures == 2);
    CHECK(first->issues.size() == 3);
    CHECK(first->hits == 0);
    CHECK(first->sounds[1].clip.rate == 44100);
    CHECK(first->sounds[1].clip.frames == 22050);
    const auto pin = first->sounds.front().point;
    auto second = kd::scan(kit.wav, kit.cache, {}, {});
    REQUIRE(second);
    CHECK(second->hits == 2);
    kit.sound("Kick.wav", 100);
    auto third = kd::scan(kit.wav, kit.cache, {}, {});
    REQUIRE(third);
    CHECK(third->hits == 2);
    CHECK(third->sounds.size() == 3);
    CHECK(third->sounds.front().point == pin);
    CHECK_FALSE(kd::scan(kit.wav, kit.cache, [] { return true; }, {}));
    const auto filter = kd::matches(*third, "KICK");
    REQUIRE(filter.size() == 3);
    CHECK(filter[1] == 1);
}

TEST_CASE("A short hit uses the available waveform width without changing its playback span") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Kit kit;
    std::vector<float> fast(48000);
    for (std::size_t i = 2400; i < 4800; ++i)
        fast[i] = static_cast<float>(std::cos(.2 * static_cast<double>(i)) * .8);
    REQUIRE(hba::core::writeWavFloat(kit.wav.getChildFile("Pop.wav").getFullPathName().toStdString(), fast, 1, 48000));
    auto lib = kd::scan(kit.wav, kit.cache, {}, {});
    REQUIRE(lib);
    REQUIRE(lib->sounds.size() == 1);
    const auto& c = lib->sounds[0].clip;
    CHECK(c.frames == 48000);
    CHECK(c.wave[100] > 100);
    CHECK(c.waveStart <= 2400);
    CHECK(c.waveEnd >= 4800);
    CHECK(c.waveStart > 2000);
    CHECK(c.waveEnd < 5500);
    CHECK(c.wavePosition(.01f) < 0.f);
    CHECK(c.wavePosition(.075f) > .33f);
    CHECK(c.wavePosition(.075f) < .67f);
    CHECK(c.wavePosition(.15f) >= 1.f);
}

#include "IndexRecord.h"
#include <juce_cryptography/juce_cryptography.h>
#include <limits>
TEST_CASE("The saved map rejects unsafe records before using them for drawing, ranking or playback", "[index]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Kit kit;
    kit.sound("Alpha.wav", 84);
    REQUIRE(kd::scan(kit.wav, kit.cache, {}, {})->sounds.size() == 1);
    const auto entries = kit.cache.findChildFiles(juce::File::findFiles, false, "*.index");
    REQUIRE(entries.size() == 1);
    const auto& path = entries[0];
    kd::disk::Record row{};
    REQUIRE(path.getSize() == static_cast<juce::int64>(sizeof row));
    {
        juce::FileInputStream input(path);
        REQUIRE(input.read(&row, sizeof row) == static_cast<int>(sizeof row));
    }
    auto& s = row.saved;
    bool update = true;
    const float bad = std::numeric_limits<float>::quiet_NaN();
    SECTION("Path key corruption must not authorize a scan as a cache miss") {
        s.path[14] ^= 1;
        update = false;
    }
    SECTION("A nonfinite coordinate") { s.point.x = bad; }
    SECTION("A finite coordinate outside of the projection") { s.point.y = 340; }
    SECTION("An empty hit") { s.clip.waveEnd = s.clip.waveStart; }
    SECTION("More frames than the preview") { s.clip.frames = s.clip.rate * 31; }
    SECTION("Zero sample rate") { s.clip.rate = 0; }
    SECTION("Unsafe playback gain") { s.clip.gain = 1.25f; }
    SECTION("Invalid probability") { s.scores[4] = -.5f; }
    SECTION("Unusable graph inputs") { s.audio.peers[1] = bad; }
    SECTION("Missing fingerprint") { s.audio.overall.fill(0); }
    SECTION("Invalid listening lens") { s.audio.character[2][5] = bad; }
    SECTION("Invalid instrument projection") { s.audio.instrument[3] = bad; }
    SECTION("Invalid classification score") { s.audio.category[0] = bad; }
    SECTION("Invalid variety features") { s.audio.profile.bass.sustain[0] = bad; }
    if (update)
        juce::SHA256(&s, sizeof s).getRawData().copyTo(row.sum.data(), 0, row.sum.size());
    REQUIRE(path.replaceWithData(&row, sizeof row));
    CHECK_THROWS_AS(kd::scan(kit.wav, kit.cache, {}, {}, kd::ScanMode::recall), kd::DamagedIndex);
}

TEST_CASE("Digital padding cannot change a sound's label or its neighbors at any typical rate") {
    const juce::ScopedJuceInitialiser_GUI gui;
    for (const int rate : {44100, 48000, 96000}) {
        CAPTURE(rate);
        Kit kit;
        std::vector<float> hit(static_cast<std::size_t>(rate / 3));
        for (std::size_t i = 0; i < hit.size(); ++i) {
            const double t = static_cast<double>(i) / rate;
            hit[i] = static_cast<float>(.6 * std::cos(3400 * t) * std::exp(-24 * t));
        }
        auto save = [&](const char* name) {
            REQUIRE(hba::core::writeWavFloat(kit.wav.getChildFile(name).getFullPathName().toStdString(), hit, 1, rate));
        };
        save("direct.wav");
        const auto lead = rate / 9 + 17;
        hit.insert(hit.begin(), static_cast<std::size_t>(lead), 0.f);
        save("padded.wav");
        auto library = kd::scan(kit.wav, kit.cache, {}, {});
        REQUIRE(library);
        REQUIRE(library->sounds.size() == 2);
        CHECK(library->sounds[1].clip.frames - library->sounds[0].clip.frames == lead);
        const auto& a = library->audio[0];
        const auto& b = library->audio[1];
        const bool same = a.probability == b.probability && a.instrument == b.instrument && a.category == b.category &&
                          a.tone == b.tone && a.peers == b.peers && a.character == b.character &&
                          a.overall == b.overall;
        CHECK(same);
    }
}

TEST_CASE("A displayed name distinguishes packs and keeps the exact filename searchable", "[filenames]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Kit kit;
    kit.sound("Blue Kit/One Shots/Low_Tom_01.wav", 85);
    kit.sound("Red Kit/One Shots/Low Tom 01.wav", 122);
    kit.sound("Other/Hat__F#3_Vel_045.wav", 321);
    for (int pass = 0; pass < 2; ++pass) {
        const auto lib = kd::scan(kit.wav, kit.cache, {}, {});
        REQUIRE(lib);
        REQUIRE(lib->sounds.size() == 3);
        const auto& first = lib->sounds.front();
        const auto& last = lib->sounds.back();
        CHECK(first.caption().contains("Low Tom 01"));
        CHECK(first.caption().contains("Blue Kit"));
        CHECK(last.caption().contains("Red Kit"));
        CHECK(first.details().contains("Low_Tom_01.wav"));
        CHECK(lib->sounds[1].caption() == "Hat F#3 Vel 045");
        CHECK(kd::matches(*lib, "Low_Tom_01.wav") == std::vector<std::uint8_t>{1, 0, 0});
        CHECK(kd::matches(*lib, "Hat F#3 Vel 045") == std::vector<std::uint8_t>{0, 1, 0});
    }
}

#include "Maps.h"
TEST_CASE("A cancelled source scan keeps verified work, rechecks changes and never publishes a partial source",
          "[maps]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Kit kit;
    for (int i = 1; i <= 72; ++i)
        kit.sound(juce::String(i) + ".wav", i * 43);
    std::atomic<bool> stop{};
    const kd::Maps maps(kit.cache);
    CHECK_FALSE(maps.ingest(
        kit.wav, [&] { return stop.load(); },
        [&](kd::Stage stage, auto n, auto) {
            if (stage == kd::Stage::analyze && n >= 32)
                stop = true;
        }));
    CHECK_THROWS(maps.source(kit.wav));
    const auto result = maps.ingest(kit.wav, {}, {});
    REQUIRE(result);
    CHECK(result->hits >= 32);
    CHECK(result->files.size() == 72);
    REQUIRE(kit.wav.getChildFile("1.wav").deleteFile());
    kit.sound("1.wav", 339, 44100);
    CHECK(maps.ingest(kit.wav, {}, {})->hits == 71);
    REQUIRE(kit.wav.moveFileTo(kit.root.getChildFile("disconnected")));
    CHECK(maps.source(kit.wav).files.size() == 72);
    CHECK_THROWS(maps.ingest(kit.wav, {}, {}));
}

TEST_CASE("Named maps share analysis, preserve offline coordinates, deduplicate by audio and isolate failed refresh",
          "[maps]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Kit kit;
    const kd::Maps maps(kit.cache);
    kit.sound("Same.wav", 91);
    kit.sound("right/Same.wav", 801);
    kit.sound("left/Copy.wav", 801);
    const auto left = kit.wav.getChildFile("left"), right = kit.wav.getChildFile("right");
    auto first = maps.build({{}, "Two folders", {left, right}}, {}, {});
    REQUIRE(first);
    REQUIRE(first->sounds.size() == 1);
    CHECK(first->duplicates == 1);
    REQUIRE(maps.list().size() == 1);
    auto both = maps.list().front();
    CHECK_THROWS(maps.build({{}, "two FOLDERS", {right}}, {}, {}));
    CHECK_THROWS(maps.build({{}, "Nested", {kit.wav, right}}, {}, {}));
    auto another = maps.build({{}, "Right only", {right}}, {}, {});
    REQUIRE(another);
    CHECK(another->hits == 1);
    CHECK(maps.list().size() == 2);
    CHECK_THROWS(maps.open("../current"));
    maps.rename(both.id, "My drums");
    REQUIRE(kit.wav.moveFileTo(kit.root.getChildFile("offline")));
    CHECK_THROWS(maps.build(both, {}, {}, kd::Update::refresh));
    auto opened = maps.open(both.id);
    REQUIRE(opened);
    REQUIRE(opened->sounds.size() == 1);
    CHECK(opened->mapName == "My drums");
    CHECK(opened->sounds.front().point == first->sounds.front().point);
    CHECK(opened->sounds.front().clip.digest == first->sounds.front().clip.digest);
    CHECK(opened->audio.front().tone == first->audio.front().tone);
    maps.remove(both.id);
    CHECK_THROWS(maps.open(both.id));
    CHECK(maps.list().size() == 1);
    CHECK(kit.root.getChildFile("offline/left/Copy.wav").existsAsFile());
}

TEST_CASE(
    "Map refresh preserves existing positions and prior revision through cancellation, corrupt blocks are explicit",
    "[maps]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Kit kit;
    const kd::Maps maps(kit.cache);
    kit.sound("Kick.wav", 100);
    kit.sound("Clap.wav", 401);
    auto first = maps.build({{}, "One", {kit.wav}}, {}, {});
    REQUIRE(first);
    const auto info = maps.info(first->mapId);
    kit.sound("Tom.wav", 901);
    bool cancel = false;
    REQUIRE_FALSE(maps.build(
        info, [&] { return cancel; }, [&](kd::Stage stage, auto, auto) { cancel = stage == kd::Stage::save; },
        kd::Update::refresh));
    CHECK(maps.info(first->mapId).revision == info.revision);
    CHECK(maps.open(info.id)->sounds.size() == 2);
    const auto next = maps.build(info, {}, {}, kd::Update::refresh);
    REQUIRE(next);
    CHECK(next->sounds.size() == 3);
    CHECK(next->sounds.front().point == first->sounds.front().point);
    const auto blocks = kit.cache.getChildFile("blocks").findChildFiles(juce::File::findFiles, false);
    REQUIRE(!blocks.isEmpty());
    for (const auto& block : blocks)
        REQUIRE(block.replaceWithText("damaged"));
    CHECK_THROWS_AS(maps.open(info.id), kd::DamagedIndex);
    CHECK_THROWS_AS(maps.build(info, {}, {}, kd::Update::refresh), kd::DamagedIndex);
    auto recovered = maps.build(info, {}, {}, kd::Update::rebuild);
    CHECK(recovered->hits == 0);
    CHECK(maps.open(info.id)->sounds.size() == 3);
}

TEST_CASE("A new map holds what its folder holds now, and the saved list only while the folder is away", "[maps]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Kit kit;
    const kd::Maps maps(kit.cache);
    const auto held = [](const kd::Library& lib) {
        juce::StringArray names;
        for (const auto& s : lib.sounds)
            names.add(s.relative);
        return names.joinIntoString(" ");
    };
    kit.sound("Clap.wav", 401);
    kit.sound("Kick.wav", 100);
    const auto first = maps.build({{}, "Drums", {kit.wav}}, {}, {});
    REQUIRE(first);
    CHECK(held(*first) == "Clap.wav Kick.wav");
    maps.remove(first->mapId);
    REQUIRE(kit.wav.getChildFile("Clap.wav").deleteFile());
    kit.sound("Tom.wav", 901);
    const auto second = maps.build({{}, "Drums", {kit.wav}}, {}, {});
    REQUIRE(second);
    CHECK(held(*second) == "Kick.wav Tom.wav");
    CHECK(second->hits == 1);
    REQUIRE(kit.wav.moveFileTo(kit.root.getChildFile("away")));
    const auto away = maps.build({{}, "Away", {kit.wav}}, {}, {});
    REQUIRE(away);
    CHECK(held(*away) == "Kick.wav Tom.wav");
}

TEST_CASE("A folder inside that can't be read is named in the map and the rest is mapped", "[maps]") {
    namespace fs = std::filesystem;
    const juce::ScopedJuceInitialiser_GUI gui;
    Kit kit;
    const kd::Maps maps(kit.cache);
    kit.sound("Kick.wav", 100);
    kit.sound("Open/Clap.wav", 401);
    kit.sound("Open/Locked/Tom.wav", 901);
    struct Lock {
        fs::path folder;
        explicit Lock(const juce::File& f) : folder(f.getFullPathName().toStdString()) { set(fs::perms::none); }
        ~Lock() { set(fs::perms::owner_all); }
        void set(fs::perms to) const {
            std::error_code ignored;
            fs::permissions(folder, to, ignored);
        }
        bool holds() const {
            std::error_code refused;
            const fs::directory_iterator listing(folder, refused);
            return static_cast<bool>(refused);
        }
    };
    juce::String id;
    {
        const Lock lock(kit.wav.getChildFile("Open/Locked"));
        if (!lock.holds())
            SKIP("this system reads every folder");
        std::shared_ptr<kd::Library> lib;
        REQUIRE_NOTHROW(lib = maps.build({{}, "Drums", {kit.wav}}, {}, {}));
        REQUIRE(lib);
        CHECK(lib->sounds.size() == 2);
        CHECK(lib->failures == 1);
        REQUIRE(lib->issues.size() == 1);
        CHECK(lib->issues.front() == juce::String::fromUTF8("Open/Locked  —  This folder can't be read."));
        id = lib->mapId;
        CHECK(maps.open(id)->issues == lib->issues);
    }
    const auto again = maps.build(maps.info(id), {}, {}, kd::Update::refresh);
    REQUIRE(again);
    CHECK(again->sounds.size() == 3);
    CHECK(again->failures == 0);
    // The chosen folder itself refused is no map of nothing: the one there was stays.
    const Lock lock(kit.wav);
    CHECK_THROWS(maps.build(maps.info(id), {}, {}, kd::Update::refresh));
    CHECK(maps.open(id)->sounds.size() == 3);
}

TEST_CASE("Maps made from folders of one name are told apart by the folder above, then by a number", "[maps]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Kit kit;
    const kd::Maps maps(kit.cache);
    const auto made = [&](const char* folder, const kd::Progress& progress = {}) {
        kit.sound(juce::String(folder) + "/Kick.wav", 100);
        const auto lib = maps.build({{}, {}, {kit.wav.getChildFile(folder)}}, {}, progress);
        REQUIRE(lib);
        CHECK(maps.info(lib->mapId).name == lib->mapName);
        return lib->mapName;
    };
    CHECK(made("PackA/Drums") == "Drums");
    CHECK(made("PackB/Drums") == "Drums (PackB)");
    CHECK(made("More/PackB/Drums") == "Drums (PackB) 2");
    CHECK(made("PackC/DRUMS") == "DRUMS (PackC)");
    // Another instance saves its own map of this name while the first is still mapping.
    juce::String other;
    const auto last = made("PackD/Bass", [&](kd::Stage stage, auto, auto) {
        if (stage == kd::Stage::save && other.isEmpty())
            other = made("PackE/Bass");
    });
    CHECK(other == "Bass");
    CHECK(last == "Bass (PackD)");
    // A name the caller chose is still theirs to change.
    CHECK_THROWS(maps.build({{}, "bass", {kit.wav.getChildFile("PackA/Drums")}}, {}, {}));
}

TEST_CASE("A folder's map name is within the limit, keeps what tells it apart and never splits a character", "[maps]") {
    const auto temp = juce::File::getSpecialLocation(juce::File::tempDirectory);
    std::vector<kd::MapInfo> saved;
    const auto name = [&](const juce::File& folder) {
        const auto out = kd::mapName(folder, saved);
        CHECK(out == out.trim());
        CHECK(out.isNotEmpty());
        CHECK(out.length() <= 72);
        CHECK_FALSE(out.containsAnyOf("\r\n\t"));
        CHECK(juce::CharPointer_UTF8::isValidString(out.toRawUTF8(), static_cast<int>(out.getNumBytesAsUTF8())));
        CHECK(std::ranges::none_of(saved, [&](const auto& m) { return m.name.equalsIgnoreCase(out); }));
        saved.push_back({{}, out, {folder}});
        return out;
    };
    const auto x = juce::String::repeatedString("x", 200);
    CHECK(name(temp.getChildFile("A").getChildFile(x)) == x.substring(0, 72));
    CHECK(name(temp.getChildFile("B").getChildFile(x)) == x.substring(0, 68) + " (B)");
    CHECK(name(temp.getChildFile("C/B").getChildFile(x)) == x.substring(0, 66) + " (B) 2");
    // Two folders above that part only past what is shown of them.
    const auto above = juce::String::repeatedString("y", 100);
    CHECK(name(temp.getChildFile(above + "1").getChildFile(x)).endsWith("y)"));
    CHECK(name(temp.getChildFile(above + "2").getChildFile(x)).endsWith("y) 2"));
    const auto drums = juce::String::fromUTF8("Trommeln \xf0\x9f\xa5\x81 \xc3\xa4");
    CHECK(name(temp.getChildFile("A").getChildFile(drums)) == drums);
    CHECK(name(temp.getChildFile("B").getChildFile(drums)) == drums + " (B)");
    const auto drum = juce::String::fromUTF8("\xf0\x9f\xa5\x81");
    const auto many = juce::String::repeatedString(drum, 80);
    CHECK(name(temp.getChildFile("A").getChildFile(many)) == juce::String::repeatedString(drum, 72));
    CHECK(name(temp.getChildFile("B").getChildFile(many)) == juce::String::repeatedString(drum, 68) + " (B)");
#if JUCE_WINDOWS
    CHECK(name(juce::File("E:\\")) == "E:");
    CHECK(name(juce::File("E:\\")) == "E: 2");
#else
    CHECK(name(temp.getChildFile("Two\nlines\t")) == "Two lines");
    CHECK(name(temp.getChildFile(" ")) == "Sounds");
    CHECK(name(juce::File("/")) == "Sounds 2");
#endif
}

TEST_CASE("A competing writer cannot commit while the first source job is active", "[maps]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Kit kit;
    kit.sound("Drum.wav", 111);
    const kd::Maps maps(kit.cache);
    bool blocked = false;
    REQUIRE(maps.ingest(kit.wav, {}, [&](kd::Stage, auto, auto) {
        if (!blocked) {
            try {
                (void)maps.ingest(kit.wav, {}, {});
            } catch (const std::runtime_error& e) {
                blocked = std::string(e.what()).find("Another instance") != std::string::npos;
            }
        }
    }));
    CHECK(blocked);
}

TEST_CASE("Unchanged map refresh keeps its revision and a broken second map stays isolated", "[maps]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Kit kit;
    const kd::Maps maps(kit.cache);
    kit.sound("Kick.wav", 88);
    const auto a = maps.build({{}, "Main", {kit.wav}}, {}, {});
    REQUIRE(a);
    CHECK(maps.build(maps.info(a->mapId), {}, {}, kd::Update::refresh)->mapRevision == a->mapRevision);
    const auto b = maps.build({{}, "Second", {kit.wav}}, {}, {});
    REQUIRE(b);
    REQUIRE(kit.cache.getChildFile("catalog").getChildFile(b->mapId + ".map").replaceWithText("damaged"));
    CHECK_THROWS(maps.open(b->mapId));
    CHECK_NOTHROW(maps.rename(a->mapId, "Main map"));
    CHECK(maps.list().size() == 2);
    maps.remove(b->mapId);
    CHECK(maps.list().size() == 1);
}

TEST_CASE("A literal tilde inside a source stays inside the selected folder", "[maps]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Kit kit;
    const kd::Maps maps(kit.cache);
    kit.sound("./~/kick.wav", 90);
    kit.sound("./.hidden/clap.wav", 440);
    const auto a = maps.build({{}, "Nested", {kit.wav}}, {}, {});
    REQUIRE(a);
    const auto b = maps.open(a->mapId);
    REQUIRE(b->sounds.size() == 1);
    CHECK(b->sounds.front().path == kit.wav.getChildFile("./~/kick.wav"));
    CHECK(b->sounds.front().path.isAChildOf(kit.wav));
}

TEST_CASE("Refresh compares failure notes by content even for an earlier worker completion order", "[maps]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Kit kit;
    const kd::Maps maps(kit.cache);
    kit.sound("usable.wav", 88);
    kit.sound("first.wav", 0);
    kit.sound("other.wav", 0);
    const auto a = maps.build({{}, "Two failures", {kit.wav}}, {}, {});
    REQUIRE(a);
    REQUIRE(a->issues.size() == 2);
    // Earlier scans wrote notes in worker completion order, with the same checksum format.
    const auto file = kit.cache.getChildFile("revisions").getChildFile(a->mapRevision);
    juce::MemoryBlock bytes;
    REQUIRE(file.loadFileAsData(bytes));
    const auto n = a->issues[0].getNumBytesAsUTF8() + 1;
    REQUIRE(n == a->issues[1].getNumBytesAsUTF8() + 1);
    const auto size = bytes.getSize() - sizeof(kd::Digest);
    REQUIRE(size > 2 * n);
    auto* end = static_cast<char*>(bytes.getData()) + size;
    std::swap_ranges(end - 2 * n, end - n, end - n);
    const auto key = kd::checksum(bytes.getData(), size);
    std::copy(key.begin(), key.end(), reinterpret_cast<std::uint8_t*>(end));
    REQUIRE(file.replaceWithData(bytes.getData(), bytes.getSize()));
    const auto earlier = maps.open(a->mapId);
    REQUIRE(earlier->issues[0] == a->issues[1]);
    const auto refreshed = maps.build(maps.info(a->mapId), {}, {}, kd::Update::refresh);
    CHECK(refreshed->mapRevision == earlier->mapRevision);
    CHECK(refreshed->issues == earlier->issues);
    REQUIRE(kit.wav.getChildFile("first.wav").moveFileTo(kit.wav.getChildFile("renamed.wav")));
    const auto changed = maps.build(maps.info(a->mapId), {}, {}, kd::Update::refresh);
    CHECK(changed->mapRevision != earlier->mapRevision);
    CHECK(changed->issues != earlier->issues);
}

TEST_CASE("Checked one-shots survive offline opens and damaged scores leave the map searchable", "[maps][gate]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Kit kit;
    const kd::Maps maps(kit.cache);
    for (int i = 0; i < 36; ++i)
        kit.sound("hit " + juce::String(i) + ".wav", 52 + i * 2);
    const auto a = maps.build({{}, "Hits", {kit.wav}}, {}, {});
    REQUIRE(a);
    auto pool = [](const kd::Library& lib) {
        kd::KitSelector picker;
        picker.build(lib.sounds.size(), [&](size_t i) {
            const auto& features = lib.audio[i];
            return kd::KitSelector::Clip{features.category, lib.sounds[i].scores, features.tone,
                                         lib.sounds[i].clip.kitScore(features.oneShot)};
        });
        std::vector<size_t> picks;
        picker.forEachCandidate([&](size_t id) { picks.push_back(id); });
        return picks;
    };
    const auto expected = pool(*a);
    REQUIRE_FALSE(expected.empty());
    const auto reopened = maps.open(a->mapId);
    REQUIRE(reopened->audio.size() == a->audio.size());
    for (size_t i = 0; i < a->sounds.size(); ++i) {
        CHECK(a->audio[i].oneShot >= 0);
        CHECK(reopened->audio[i].oneShot == a->audio[i].oneShot);
        CHECK(kd::checkOneShot(a->sounds[i]) == a->audio[i].oneShot);
    }
    const auto scores = kit.cache.getChildFile("OneShots23");
    REQUIRE(scores.deleteRecursively());
    const auto offline = kit.root.getChildFile("offline");
    REQUIRE(kit.wav.moveFileTo(offline));
    const auto old = maps.open(a->mapId);
    REQUIRE(old->notice.isNotEmpty());
    CHECK(old->sounds.size() == 36);
    CHECK(pool(*old).empty());
    const auto clone = maps.build({{}, "Offline", {kit.wav}}, {}, {});
    REQUIRE(clone->notice.isNotEmpty());
    CHECK_THROWS(maps.qualify(a->mapId));
    REQUIRE(offline.moveFileTo(kit.wav));
    const auto upgraded = maps.qualify(a->mapId);
    REQUIRE(upgraded->notice.isEmpty());
    REQUIRE(upgraded->mapRevision == a->mapRevision);
    CHECK(pool(*upgraded) == expected);
    REQUIRE(kit.wav.moveFileTo(offline));
    CHECK(pool(*maps.open(a->mapId)) == expected);
    CHECK(pool(*maps.build({{}, "Checked", {kit.wav}}, {}, {})) == expected);
    const auto file = scores.getChildFile(a->mapId + ".scores");
    REQUIRE(file.existsAsFile());
    REQUIRE(file.replaceWithText("bad checksum"));
    const auto damaged = maps.open(a->mapId);
    REQUIRE(damaged->notice.isNotEmpty());
    CHECK(damaged->sounds[0].point == a->sounds[0].point);
    CHECK(pool(*damaged).empty());
    // The notice names the control that checks them again: Map again, in Maps, refreshes the map.
    CHECK(damaged->notice.contains("Map again"));
    REQUIRE(offline.moveFileTo(kit.wav));
    const auto again = maps.build(maps.info(a->mapId), {}, {}, kd::Update::refresh);
    CHECK(again->notice.isEmpty());
    CHECK(pool(*again) == expected);
}

#include "PreviewCache.h"
TEST_CASE("A full preview cache still predicts new sounds without evicting the most recent hit", "[cache]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Kit kit;
    kd::preview::Previews previews;
    auto make = [&](int i, int rate) {
        kd::Sound s;
        s.path = kit.wav.getChildFile("entry" + juce::String(i) + ".wav");
        kit.sound(s.path.getFileName(), 90 + i, rate);
        s.clip.bytes = s.path.getSize();
        s.clip.modified = s.path.getLastModificationTime().toMilliseconds();
        auto file = hba::host::loadAudioFile(s.path);
        REQUIRE(file.ok());
        s.clip.digest = kd::audioDigest(file.audio);
        return s;
    };
    int n = 520, rate = 8000;
    SECTION("Entry limit") {}
    SECTION("Byte limit") {
        n = 92;
        rate = 192000;
    }
    for (int i = 0; i < n; ++i)
        REQUIRE(previews.get(make(i, rate)));
    const auto prior = make(n, rate);
    const auto active = previews.get(prior);
    for (int i = n + 1; i < n + 25; ++i) {
        auto next = make(i, rate);
        previews.predict(next, [] { return false; });
        CHECK(previews.stats().totalBytes <= 64 * 1024 * 1024);
        CHECK(previews.stats().pendingBytes <= 8 * 1024 * 1024);
        if (i == n + 24) {
            REQUIRE(next.path.deleteFile());
            REQUIRE(previews.get(next));
        }
    }
    CHECK(previews.stats().predicted == 24);
    CHECK(previews.stats().promoted == 1);
    CHECK(previews.get(prior) == active);
}

TEST_CASE("A long padded hit and a decay survive while sustained material and separated attacks stay off auto pads",
          "[maps][gate]") {
    kd::Clip c;
    c.rate = 48000;
    c.frames = 30 * c.rate;
    c.waveEnd = c.rate / 8;
    c.wave.fill(210);
    CHECK(c.kitScore(.96f) == .96f);
    c.waveEnd = c.frames;
    CHECK(c.kitScore(.96f) == 0.f);
    CHECK(c.kitScore(kd::kUncheckedShot) == kd::kUncheckedShot);
    c.wave.fill(30);
    c.wave[0] = 255;
    CHECK(c.kitScore(kd::kUncheckedShot) == kd::kUncheckedShot);
    c.waveEnd = c.rate;
    c.wave[58] = 182;
    CHECK(c.kitScore(.96f) == .96f);
    c.wave[118] = 188;
    CHECK(c.kitScore(.96f) == 0.f);
    c.wave.fill(90);
    c.wave[0] = c.wave[58] = c.wave[118] = 182;
    CHECK(c.kitScore(.96f) == .96f);
}

TEST_CASE("A bounded view rejects an unterminated field even with a valid digest", "[maps]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Kit kit;
    kit.sound("kit/test.wav", 85);
    const kd::Maps maps(kit.cache);
    const auto saved = maps.build({{}, "Test", {kit.wav}}, {}, {});
    REQUIRE(saved);
    const auto file = kit.cache.getChildFile("revisions").getChildFile(saved->mapRevision);
    juce::MemoryBlock bytes;
    REQUIRE(file.loadFileAsData(bytes));
    auto* data = static_cast<std::uint8_t*>(bytes.getData());
    const auto n = bytes.getSize() - sizeof(kd::Digest);
    std::fill_n(data, n, static_cast<std::uint8_t>('a'));
    const auto sum = kd::checksum(data, n);
    std::copy(sum.begin(), sum.end(), data + n);
    REQUIRE(file.replaceWithData(data, bytes.getSize()));
    CHECK_FALSE(maps.open(saved->mapId, [] { return true; }));
    CHECK_THROWS_AS(maps.open(saved->mapId), kd::DamagedIndex);
}

TEST_CASE("Case-folded duplicate titles and full-text search survive partition boundaries", "[maps]") {
    kd::Library library;
    library.sounds.resize(4200);
    for (std::size_t i = 0; i < library.sounds.size(); ++i) {
        auto& s = library.sounds[i];
        s.relative = "Packs/Hit" + juce::String(static_cast<int>(i)) + ".wav";
        s.title = "Hit" + juce::String(static_cast<int>(i));
        s.source = "Pack";
        s.scores[0] = 1.f;
    }
    auto& last = library.sounds.back();
    last.source = "Elsewhere";
    last.title = "HIT0";
    kd::finishLibrary(library);
    CHECK(library.sounds.front().showSource);
    CHECK(last.showSource);
    CHECK_FALSE(library.sounds[1].showSource);
    const auto mask = kd::matches(library, "hit4199 kick");
    REQUIRE(mask.size() == library.sounds.size());
    CHECK(mask.back() == 1);
    CHECK(mask.front() == 0);
}

TEST_CASE("A saved sound refuses different audio even if a share reports the same size and timestamp", "[network]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Kit kit;
    kit.sound("Source.wav", 120);
    const auto library = kd::scan(kit.wav, kit.cache, {}, {});
    REQUIRE(library);
    REQUIRE(library->sounds.size() == 1);
    const auto& sound = library->sounds[0];
    const auto modified = sound.path.getLastModificationTime();
    kit.sound("Source.wav", 220);
    REQUIRE(sound.path.setLastModificationTime(modified));
    REQUIRE(kd::current(sound));
    kd::preview::Previews cache;
    REQUIRE_THROWS_AS(cache.get(sound), kd::preview::Changed);
}

TEST_CASE("The kit and a press share a pending read and can retry a failed one", "[cache][network]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    Kit kit;
    kd::Sound s;
    s.path = kit.wav.getChildFile("Snare.wav");
    kd::Sound other;
    other.path = kit.wav.getChildFile("Kick.wav");
    other.clip.digest[0] = 1;
    std::promise<void> started, release;
    const auto gate = release.get_future().share();
    std::atomic<int> reads{};
    bool fail = false;
    SECTION("A single decode") {}
    SECTION("A failed read leaves no ticket") { fail = true; }
    kd::preview::Previews previews([&](const kd::Sound& sound) {
        if (sound.path == s.path && ++reads == 1) {
            started.set_value();
            gate.wait();
            if (fail)
                throw std::runtime_error("Offline");
        }
        return kd::preview::Audio{};
    });
    auto first = std::async(std::launch::async, [&] { return previews.get(s); });
    started.get_future().wait();
    auto second = std::async(std::launch::async, [&] { return previews.get(s); });
    auto independent = std::async(std::launch::async, [&] { return previews.get(other); });
    const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!previews.stats().joined && reads == 1 && std::chrono::steady_clock::now() < limit)
        std::this_thread::yield();
    const auto ready = independent.wait_until(limit);
    release.set_value();
    CHECK(ready == std::future_status::ready);
    CHECK(previews.stats().joined == 1);
    CHECK(reads == 1);
    if (fail) {
        REQUIRE_THROWS(first.get());
        REQUIRE_THROWS(second.get());
        REQUIRE(previews.get(s));
        CHECK(reads == 2);
    } else {
        CHECK(first.get() == second.get());
        CHECK(previews.get(s));
        CHECK(reads == 1);
    }
}
