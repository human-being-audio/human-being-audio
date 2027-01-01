// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Background stereo WAV bounce for drag-out from HBA-3X12 straight onto a DAW timeline or sampler track.
#pragma once

#include "hx/engine.h"
#include "hx/ui/model.h"

#include <hba/host/offline_export.h>

#include <string>

namespace hx {

struct BounceRequest {
    Params params{};
    ModRoutes routes{};
    ModCurves curves = defaultModCurves();
    float wheel = 0.0f; // the mod wheel, as the patch's Wheel routes read it
    double sampleRate = 48000.0;
    double barQuarters = 4.0;
    double bpm = 120.0;
    int oversampling = 2;
    ui::Audition audition{};
    bool operator==(const BounceRequest&) const = default;
};

class Bouncer {
  public:
    Bouncer();

    bool start(const BounceRequest& req, const std::string& presetName);
    void invalidate() noexcept { worker_.invalidate(); }
    ui::BounceState state() const noexcept { return worker_.state(); }
    juce::File file() const { return worker_.file(); }

  private:
    friend class hba::host::PendingWav;
    static std::vector<float> renderAudio(const BounceRequest& req, const hba::host::RenderCancel& cancel);

    hba::host::OfflineWavWorker<BounceRequest, ui::BounceState> worker_;
};

} // namespace hx
