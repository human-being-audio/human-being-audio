// SPDX-License-Identifier: GPL-3.0-or-later
// The Recycle Bin as the preset library's trash (hba/host/system_trash.h).
#include <catch2/catch_test_macros.hpp>
#include <hba/host/preset_save.h>
#include <hba/host/system_trash.h>
#include <juce_core/juce_core.h>
#include <objbase.h>

#include <filesystem>
#include <string>
#include <thread>

namespace {
juce::File scratchPreset() {
    const auto file =
        juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("hba-trash-" + juce::String(juce::Random::getSystemRandom().nextInt64()) + ".json");
    REQUIRE(file.replaceWithText("{\"name\": \"Trash me\"}"));
    return file;
}

std::filesystem::path pathOf(const juce::File& file) {
    return hba::host::utf8Path(file.getFullPathName().toStdString());
}
} // namespace

TEST_CASE("A preset goes to the Recycle Bin from the library's worker, and the thread's apartment is let go",
          "[windows-trash]") {
    const auto file = scratchPreset();
    bool moved = false;
    std::string reason;
    HRESULT after = E_FAIL;
    std::thread worker([&] {
        moved = hba::host::moveToSystemTrash(pathOf(file), reason);
        after = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (SUCCEEDED(after))
            CoUninitialize();
    });
    worker.join();
    CHECK(moved);
    CHECK(reason.empty());
    CHECK_FALSE(file.existsAsFile());
    CHECK(SUCCEEDED(after));
}

TEST_CASE("A preset on a network share, which has no Recycle Bin, is never deleted", "[windows-trash]") {
    const auto file = scratchPreset();
    // The same file through the machine's administrative share: a network path.
    const auto local = file.getFullPathName();
    const juce::File shared("\\\\localhost\\" + local.substring(0, 1) + "$" + local.substring(2));
    if (!shared.existsAsFile()) {
        file.deleteFile();
        SKIP("the administrative share is not reachable here");
    }
    std::string reason;
    CHECK_FALSE(hba::host::moveToSystemTrash(pathOf(shared), reason));
    CHECK_FALSE(reason.empty());
    CHECK(file.existsAsFile());
    file.deleteFile();
}
