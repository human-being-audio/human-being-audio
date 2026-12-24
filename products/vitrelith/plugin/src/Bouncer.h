// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Background stereo WAV bounce for drag-out from Vitrelith straight onto a DAW timeline or sampler track.
#pragma once

#include "vt/engine.h"
#include "vt/ui/model.h"

#include <hba/host/offline_export.h>

#include <functional>
#include <string>
#include <vector>

namespace vt {

struct BounceRequest {
    Params params{};
    ModRoutes routes{};
    ModCurves curves = defaultModCurves();
    float wheel = 0.0f; // the mod wheel, as the patch's Wheel routes read it
    FreeCurves freeCurves = defaultFreeCurves();
    hba::dsp::TuningTable tuning = hba::dsp::TuningTable::equal12();
    double sampleRate = 48000.0;
    double bpm = 128.0;
    int oversampling = 2;
    int rootMidi = 48;
    bool operator==(const BounceRequest&) const = default;
};

// The longest a dragged-out file plays on after its keys lift. A tail the engine reports longer than this is faded
// out over kBounceCutFadeSeconds; any other file ends on a kBounceEndFadeSeconds fade, so every file ends at zero.
inline constexpr double kBounceMaxTailSeconds = 8.0;
inline constexpr double kBounceCutFadeSeconds = 0.5;
inline constexpr double kBounceEndFadeSeconds = 0.02;

// The dragged-out file's audio, interleaved stereo: a chord held for about a bar, then the engine's own tail. Empty
// when `cancelled` says so.
std::vector<float> renderBounce(const BounceRequest& req, const std::function<bool()>& cancelled);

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

} // namespace vt
