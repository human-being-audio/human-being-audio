// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/host/audio_files.h>

#include <catch2/catch_test_macros.hpp>

#include <cctype>
#include <cstddef>
#include <string>
#include <string_view>

static_assert(hba::host::isAudioFile("Kick.WAV"));
static_assert(!hba::host::isAudioFile("Kick"));

TEST_CASE("Every listed extension is taken in any case, at the end of a name or a path", "[audio-files]") {
    for (const auto extension : hba::host::kAudioFileExtensions) {
        std::string upper(extension), mixed(extension);
        for (std::size_t i = 0; i < upper.size(); ++i) {
            upper[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(upper[i])));
            if (i % 2 == 1)
                mixed[i] = upper[i];
        }
        for (const std::string& ext : {std::string(extension), upper, mixed}) {
            INFO(ext);
            CHECK(hba::host::isAudioFile("Break" + ext));
            CHECK(hba::host::isAudioFile("/Users/me/Samples/Break 2" + ext));
            CHECK(hba::host::isAudioFile("C:\\Samples\\Break.v2" + ext));
            CHECK(hba::host::isAudioFile(ext)); // a dotfile, as juce::File::getFileExtension reads it
            CHECK_FALSE(hba::host::isAudioFile("Break" + ext + ".txt"));
            CHECK_FALSE(hba::host::isAudioFile("/Samples" + ext + "/Break"));
            CHECK_FALSE(hba::host::isAudioFile("C:\\Samples" + ext + "\\Break"));
        }
    }
}

TEST_CASE("A file that is not one of the listed audio files is refused", "[audio-files]") {
    for (const std::string_view path :
         {"", ".", "Break", "Break.", "wav", "flac", "/Samples/wav", "notes.txt", "Preset.json", "Picture.png",
          "Song.mid", ".DS_Store", "Break.wave", "Break.wav ", "Break.wa", "Break.m4a", "Break.caf", "Break.wma"}) {
        INFO(path);
        CHECK_FALSE(hba::host::isAudioFile(path));
    }
}

TEST_CASE("A file chooser lists the same files, and a hint names them", "[audio-files]") {
    CHECK(hba::host::audioFileWildcards() == "*.wav;*.bwf;*.aif;*.aiff;*.flac;*.ogg;*.opus;*.mp3");
    CHECK(hba::host::audioFileTypes() == "WAV, BWF, AIF, AIFF, FLAC, OGG, OPUS or MP3");
}
