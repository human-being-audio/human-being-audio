// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Background stereo WAV bounce for drag-out from Kymogram straight onto a DAW timeline or sampler track.
#pragma once

#include "vn/engine.h"
#include "vn/ui/model.h"

#include <hba/host/offline_export.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace vn {

struct BounceRequest {
    Params params{};
    ModRoutes routes{};
    ModCurves curves = defaultModCurves();
    float wheel = 0.0f; // the mod wheel, as the patch's Wheel routes read it
    hba::dsp::TuningTable tuning = hba::dsp::TuningTable::equal12();
    double sampleRate = 48000.0;
    double bpm = 120.0;
    int oversampling = 2;
    int rootMidi = 48;
    std::shared_ptr<const SampleData> userSample; // the player's own, kept alive for the render
    bool operator==(const BounceRequest&) const = default;
};

// The longest a dragged-out file plays on after its keys lift and its One Shot slices end. A tail the engine reports
// longer than this is faded out over kBounceCutFadeSeconds; any other file ends on a kBounceEndFadeSeconds fade, so
// every file ends at zero.
inline constexpr double kBounceMaxTailSeconds = 8.0;
// The longest it waits for those slices: the longest import, whole, at a quarter speed.
inline constexpr double kBounceMaxHitSeconds = 4.0 * kMaxImportSeconds;
inline constexpr double kBounceCutFadeSeconds = 0.5;
inline constexpr double kBounceEndFadeSeconds = 0.02;

// The dragged-out file's audio, interleaved stereo: a bar of a chord, or of slices in turn, then the engine's own
// tail. Empty when `cancelled` says so.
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

} // namespace vn
