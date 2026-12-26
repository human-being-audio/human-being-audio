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
    float wheel = 0.0f; // what the patch's Wheel routes read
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
    int note() const noexcept { return note_; } // the MIDI note the last render sounds
    // Whether the last render's Macro 1, Wheel routes and route amounts stood here, at this sample rate and tempo.
    bool playsAt(float macro1, float wheel, const ModRoutes& routes, double sampleRate, double bpm) const noexcept;

  private:
    hba::host::OfflineWavWorker<ExportRequest, ui::ResampleState> worker_;
    int note_ = -1;
    float macro1_ = 0.0f, wheel_ = 0.0f;
    ModRoutes routes_{};
    double sampleRate_ = 0.0, bpm_ = 0.0;
};

} // namespace ln
