// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/host/offline_export.h>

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
