// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "ln/engine.h"
#include "ln/ui/model.h"

#include <hba/host/offline_export.h>

#include <vector>

namespace ln {

struct ExportRequest {
    Params params = Params::defaults();
    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    PrintHandle printBuf;
    double sampleRate = 48000.0;
    double bpm = 172.0;
    int note = 29;
    int bars = 2;
};

// The note is let go too near the end to have fallen silent there.
inline constexpr double kResampleEndFadeSeconds = 0.01;

// The file's audio, interleaved stereo: the note for its bars, ending on a short fade. Empty when `cancelled` says so.
std::vector<float> renderResample(const ExportRequest& request, const RenderCancelFn& cancelled = {});

class Resampler {
  public:
    Resampler();

    static juce::File directory();

    ui::ResampleState state() const noexcept { return worker_.state(); }
    void start(const ExportRequest& request, const juce::String& presetName);
    void invalidate() noexcept { worker_.invalidate(); }
    juce::File file() const { return worker_.file(); }

  private:
    hba::host::OfflineWavWorker<ExportRequest, ui::ResampleState> worker_;
};

} // namespace ln
