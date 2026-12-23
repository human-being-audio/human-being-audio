// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The cable to the Stage Screen, one way only (nothing comes back into the plug-in). The Screen listens on two ports of
// this computer's own loopback address and writes them, with a token, to hub.json in its data folder; each plug-in
// instance reads that file and connects out to 127.0.0.1, and to nowhere else: factory/quality/repo_rules.py holds this
// file to that one address. The format of what is sent is in README.md, "What the plug-ins send".
#pragma once

#include "st/wire.h"

#include <juce_core/juce_core.h>

#include <memory>

namespace st {

// What an instance plays: the drums, a layer 1 to 4, or the song's sound (Stage Sound alone).
inline constexpr int kDrumsRole = 0;
inline constexpr int kLastLayerRole = 4;
inline constexpr int kSongRole = 5;

class ScreenLink {
  public:
    // Where the Screen says how to reach it.
    static juce::File hubFile();

    // Starts the thread that empties `wire`, which must outlive this.
    explicit ScreenLink(Wire& wire, const juce::File& hub = hubFile());
    ~ScreenLink();
    ScreenLink(const ScreenLink&) = delete;
    ScreenLink& operator=(const ScreenLink&) = delete;

    void setRole(int role) noexcept;
    // While no block plays.
    void setSampleRate(double rate) noexcept;
    bool connected() const noexcept;

  private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace st
