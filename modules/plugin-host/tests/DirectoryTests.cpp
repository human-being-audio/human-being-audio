// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/host/offline_export.h>
#include <hba/host/preset_save.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <thread>
#include <vector>

namespace {

struct TempFolder {
    juce::File dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("hba-directory-" + juce::Uuid().toString());
    ~TempFolder() { dir.deleteRecursively(); }
};

} // namespace

// With juce::File::createDirectory() alone, a thread of the eight failed in each of the 40 rounds (macOS, 2026-12-13).
TEST_CASE("A folder that threads make at once is made for every one of them") {
    const TempFolder temp;
    constexpr int kThreads = 8;
    for (int round = 0; round < 40; ++round) {
        const auto dir =
            temp.dir.getChildFile(juce::String(round)).getChildFile("HumanBeingAudio").getChildFile("HBA-3X12");
        std::atomic<int> waiting{kThreads};
        std::array<bool, kThreads> made{};
        std::vector<std::thread> threads;
        // Each thread has its own File. On Windows a String asked for its UTF-16 form writes that form into itself, so
        // one juce::File read by two threads at once corrupts the heap.
        for (int t = 0; t < kThreads; ++t)
            threads.emplace_back([&, t, own = dir] {
                waiting.fetch_sub(1);
                while (waiting.load() > 0)
                    std::this_thread::yield();
                made[static_cast<std::size_t>(t)] = hba::host::ensureDirectory(own).wasOk();
            });
        for (auto& thread : threads)
            thread.join();
        INFO("round " << round);
        CHECK(std::ranges::all_of(made, [](bool ok) { return ok; }));
        CHECK(dir.isDirectory());
    }
}

TEST_CASE("A folder that can't be made is still reported") {
    const TempFolder temp;
    const auto blocker = temp.dir.getChildFile("file");
    REQUIRE(blocker.create().wasOk());
    CHECK(hba::host::ensureDirectory(blocker).failed());
    CHECK(hba::host::ensureDirectory(blocker.getChildFile("below")).failed());
}

#if !JUCE_WINDOWS
TEST_CASE("A preset a test saves lands in the tests' own home, not in the player's Music folder") {
    const auto home = juce::SystemStats::getEnvironmentVariable("HBA_TEST_HOME", {});
    INFO("CTest gives every test a home in the build folder (cmake/test-budget): run this through ctest");
    REQUIRE(home.isNotEmpty());
    const auto folder = hba::host::studioUserDirectory("HBA Directory Tests " + juce::Uuid().toString(), "Presets");
    REQUIRE(folder.isAChildOf(juce::File(home)));
    const auto saved = hba::host::writeUserPreset(folder.getFullPathName().toStdString(), "Glass Pad", "{}", false);
    CHECK(saved.status == hba::host::PresetSaveStatus::saved);
    CHECK(folder.getChildFile("Glass Pad.json").loadFileAsString() == "{}");
}
#endif

TEST_CASE("An export file is named for the preset, or for the product when the preset's name leaves nothing") {
    const juce::String product = "HBA Directory Tests " + juce::Uuid().toString();
    const auto folder = hba::host::exportFolder(product);
    REQUIRE(folder.isDirectory());
    CHECK(folder.getParentDirectory().getFileName() == "HumanBeingAudio");
    CHECK(hba::host::exportFile(product, "Glass Pad", ".wav") == folder.getChildFile("Glass Pad.wav"));
    CHECK(hba::host::exportFile(product, "  ", " C3 2 bars.wav") == folder.getChildFile(product + " C3 2 bars.wav"));
    CHECK(hba::host::exportFile(product, "a/b:c", ".wav").getParentDirectory() == folder);
    folder.deleteRecursively();
}

TEST_CASE("A host is given its own copy of a temporary WAV, under the name the player knows") {
    const TempFolder music;
    const juce::String product = "HBA Directory Tests " + juce::Uuid().toString();
    const auto scratch = hba::host::exportFolder(product);
    const auto render = [&](const juce::String& audio) {
        const auto file = hba::host::uniqueExportFile(hba::host::exportFile(product, "Glass Pad", " C3 2 bars.wav"));
        REQUIRE(file.replaceWithText(audio));
        return file;
    };
    const auto kept = music.dir.getChildFile("Bounces");
    const auto first = render("one");
    const auto given = hba::host::keepForHost(first, kept);
    CHECK(given == kept.getChildFile("Glass Pad C3 2 bars.wav"));
    CHECK(given.loadFileAsString() == "one");
    CHECK(first.existsAsFile());

    // Dragged again it is the same file; another take of that name leaves the first as the host has it.
    CHECK(hba::host::keepForHost(first, kept) == given);
    CHECK(hba::host::keepForHost(render("one"), kept) == given);
    const auto second = hba::host::keepForHost(render("two"), kept);
    CHECK(second == kept.getChildFile("Glass Pad C3 2 bars 2.wav"));
    CHECK(second.loadFileAsString() == "two");
    CHECK(given.loadFileAsString() == "one");
    CHECK(kept.getNumberOfChildFiles(juce::File::findFiles) == 2);

    // A host reads a MIDI file whole, and a file outside the temporary export folder already stays.
    const auto midi = scratch.getChildFile("Glass Pad.mid");
    REQUIRE(midi.replaceWithText("notes"));
    CHECK(hba::host::keepForHost(midi, kept) == midi);
    CHECK(hba::host::keepForHost(given, music.dir.getChildFile("Other")) == given);

    // A folder of WAVs is kept whole, and is the same folder after the host has written beside them.
    const auto kit = scratch.getChildFile("Kits").getChildFile(juce::Uuid().toString()).getChildFile("Dub v1.5");
    REQUIRE(hba::host::ensureDirectory(kit).wasOk());
    REQUIRE(kit.getChildFile("Kick.wav").replaceWithText("kick"));
    const auto keptKit = hba::host::keepForHost(kit, kept);
    CHECK(keptKit == kept.getChildFile("Dub v1.5"));
    CHECK(keptKit.getChildFile("Kick.wav").loadFileAsString() == "kick");
    REQUIRE(keptKit.getChildFile("Kick.wav.asd").replaceWithText("the host's own"));
    CHECK(hba::host::keepForHost(kit, kept) == keptKit);
    REQUIRE(kit.getChildFile("Kick.wav").replaceWithText("a deeper kick"));
    const auto secondKit = hba::host::keepForHost(kit, kept);
    CHECK(secondKit == kept.getChildFile("Dub v1.5 2"));
    CHECK(secondKit.getChildFile("Kick.wav").loadFileAsString() == "a deeper kick");
    CHECK(keptKit.getChildFile("Kick.wav").loadFileAsString() == "kick");

    // With nowhere to keep it, the host is given what there is.
    const auto blocker = music.dir.getChildFile("file");
    REQUIRE(blocker.create().wasOk());
    CHECK(hba::host::keepForHost(first, blocker) == first);
    scratch.deleteRecursively();
}

TEST_CASE("Only old files beyond the newest few leave a temporary export folder, and none leaves any other") {
    const TempFolder music;
    const juce::String product = "HBA Directory Tests " + juce::Uuid().toString();
    const auto scratch = hba::host::exportFolder(product);
    REQUIRE(hba::host::ensureDirectory(music.dir).wasOk());
    const auto now = juce::Time::getCurrentTime();
    for (const auto& dir : {scratch, music.dir})
        for (int hours = 0; hours < 60; hours += 5) {
            const auto file = dir.getChildFile(juce::String(hours) + ".wav");
            REQUIRE(file.create().wasOk());
            REQUIRE(file.setLastModificationTime(now - juce::RelativeTime::hours(hours)));
        }
    REQUIRE(scratch.getChildFile("0.mid").create().wasOk());

    hba::host::pruneExports(scratch, "*.wav", 8);
    CHECK(scratch.getNumberOfChildFiles(juce::File::findFiles, "*.wav") == 8);
    CHECK(scratch.getChildFile("35.wav").exists());
    CHECK_FALSE(scratch.getChildFile("40.wav").exists());
    hba::host::pruneExports(scratch, "*.wav", 2);
    CHECK(scratch.getNumberOfChildFiles(juce::File::findFiles, "*.wav") == 5); // those of the last day
    CHECK(scratch.getChildFile("0.mid").exists());
    hba::host::pruneExports(music.dir, "*.wav", 2);
    CHECK(music.dir.getNumberOfChildFiles(juce::File::findFiles) == 12);
    scratch.deleteRecursively();
}
