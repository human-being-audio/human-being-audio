// SPDX-License-Identifier: GPL-3.0-or-later
// The audio files a product takes from a drop or its file chooser: every extension loadAudioFile
// (audio_file_loader.h) decodes on macOS, Windows and Linux alike, so a product takes the same files everywhere. What
// only one system decodes (Core Audio's .m4a and .caf, Windows Media's .wma) is left out on purpose.
// modules/plugin-host/tests/AudioFileLoaderTests.cpp fails when this list and the decoder's formats part.
#pragma once

#include <algorithm>
#include <array>
#include <string>
#include <string_view>

namespace hba::host {

inline constexpr std::array<std::string_view, 8> kAudioFileExtensions{".wav",  ".bwf", ".aif",  ".aiff",
                                                                      ".flac", ".ogg", ".opus", ".mp3"};

// Whether a file of this name or path is one of them, by its extension in any case, as juce::File reads one: what
// follows the name's last dot, so a dotfile named ".wav" counts and a dotted folder does not.
constexpr bool isAudioFile(std::string_view path) noexcept {
    const auto name = path.substr(path.find_last_of("/\\") + 1); // npos + 1 is 0: the whole path
    const auto dot = name.rfind('.');
    if (dot == std::string_view::npos)
        return false;
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    const auto extension = name.substr(dot);
    return std::ranges::any_of(kAudioFileExtensions, [&](std::string_view known) {
        return std::ranges::equal(extension, known, [&](char a, char b) { return lower(a) == b; });
    });
}

// The same files as a file chooser's pattern: "*.wav;*.bwf;...".
inline std::string audioFileWildcards() {
    std::string patterns;
    for (const auto extension : kAudioFileExtensions)
        patterns.append(patterns.empty() ? "*" : ";*").append(extension);
    return patterns;
}

} // namespace hba::host
