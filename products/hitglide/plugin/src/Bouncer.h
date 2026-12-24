// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Offline Beat-1-aligned stereo WAV phrase renderer (on hba::host::OfflineWavWorker) and instant
// exact-ballistic Standard MIDI File exporter (on hba::core::encodeSmf + writeTempMidiFile).
#pragma once

#include "rc/engine.h"
#include "rc/modulation.h"
#include "rc/modulators.h"
#include "rc/params.h"
#include "rc/sample.h"

#include <hba/host/offline_export.h>
#include <juce_core/juce_core.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace rc {

struct BounceRequest {
    Params params = Params::defaults();
    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    UserSample userSample{};
    UserSample frozenLive{};
    double sampleRate = 48000.0;
    double bpm = 140.0;
    float wheel = 0.0f; // what the patch's Wheel routes read
    std::string presetName = "Hitglide";
};

// After the phrase the file plays on until it falls silent, up to this long. Every file ends on a short fade.
inline constexpr double kBounceMaxTailSeconds = 30.0;
inline constexpr double kBounceEndFadeSeconds = 0.02;

// The dragged-out file's audio, interleaved stereo: one phrase from its first beat, and what rings on after it. Empty
// when `cancelled` says so.
std::vector<float> renderBounce(const BounceRequest& req, const std::function<bool()>& cancelled);

class Bouncer {
  public:
    enum class State { idle, rendering, ready, failed };

    Bouncer();
    ~Bouncer() = default;

    bool startWav(const BounceRequest& request, std::uint64_t key);
    void invalidate() noexcept { worker_.invalidate(); }
    State state() const noexcept { return worker_.state(); }
    std::uint64_t key() const noexcept { return key_; }
    juce::File wavFile() const { return worker_.file(); }

    // Synchronous MIDI clip writer: plays the phrase through the engine and writes the time, note and
    // dynamics-scaled velocity of every hit it fires into a DAW-ready Type-0 Standard MIDI File.
    static juce::File writeMidiClip(const BounceRequest& req);
    static juce::File directory();

  private:
    juce::File directory_ = directory();
    std::uint64_t key_ = 0;
    hba::host::OfflineWavWorker<BounceRequest, State> worker_;
};

} // namespace rc
