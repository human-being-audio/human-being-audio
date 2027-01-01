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

// Whether two requests render the same sound, whatever their notes: a playing track changes notes faster than a bounce
// renders, and the button names the note the file holds.
bool sameSound(const ExportRequest& a, const ExportRequest& b) noexcept;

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
    // Whether the last render is of the sound `request` would make.
    bool plays(const ExportRequest& request) const noexcept;

  private:
    friend class hba::host::PendingWav;
    hba::host::OfflineWavWorker<ExportRequest, ui::ResampleState> worker_;
    ExportRequest made_;
    int note_ = -1;
};

} // namespace ln
