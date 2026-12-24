// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Background stereo WAV bounce for drag-out from Varactor straight onto an Ableton Live 12 timeline or Simpler track.
#pragma once

#include "vr/engine.h"
#include "vr/ui/model.h"

#include <hba/host/offline_export.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace vr {

struct BounceRequest {
    Params params{};
    ModRoutes routes{};
    ModCurves curves = defaultModCurves();
    float wheel = 0.0f; // the mod wheel, as the patch's Wheel routes read it
    SeqPattern sequence = defaultSeqPattern();
    double sampleRate = 48000.0;
    double bpm = 132.0;
    int oversampling = 2;
    int rootMidi = 48;
    bool operator==(const BounceRequest&) const = default;
};

// The file plays on after the notes for the engine's own tail, up to this long, and ends on a short fade.
inline constexpr double kBounceMaxTailSeconds = 30.0;
inline constexpr double kBounceEndFadeSeconds = 0.02;

// The dragged-out file's audio, interleaved stereo: eight beats of the sequence, or a held note or chord where it is
// off, and the tail. Empty when `cancelled` says so.
std::vector<float> renderBounce(const BounceRequest& req, const std::function<bool()>& cancelled);

// The sequence as a Standard MIDI File. Empty when `cancelled` says so.
std::vector<std::uint8_t> sequenceMidi(const BounceRequest& req, const std::function<bool()>& cancelled);

class Bouncer {
  public:
    Bouncer();

    bool start(const BounceRequest& req, const std::string& presetName);
    void invalidate() noexcept { worker_.invalidate(); }
    ui::BounceState state() const noexcept { return worker_.state(); }
    juce::File file() const { return worker_.file(); }

  private:
    static std::vector<float> renderAudio(const BounceRequest& req, const hba::host::RenderCancel& cancel);

    hba::host::OfflineWavWorker<BounceRequest, ui::BounceState> worker_;
};

} // namespace vr
