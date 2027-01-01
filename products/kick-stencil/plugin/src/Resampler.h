// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "dt/engine.h"
#include "dt/ui/model.h"

#include <hba/host/offline_export.h>

#include <cstdint>

namespace dt {

struct ExportRequest {
    Params params = Params::defaults();
    // The curves, pattern, routes and modulators' curves the bounce plays.
    Patch patch{};
    ClickSample click{};
    double sampleRate = 48000.0;
    double bpm = 172.0;
    float wheel = 0.0f; // what the patch's Wheel routes read
    bool renderPatternLoop = false;
    int slotIndex = 0;
};

class Resampler {
  public:
    Resampler();

    // Where bounces go: the user's Kick Stencil/Bounces folder (a test points it elsewhere with setDirectory).
    static juce::File directory();
    void setDirectory(const juce::File& folder) { directory_ = folder; }

    ui::ExportState state() const noexcept { return worker_.state(); }
    // False while a render is running (the request is dropped). `key` names what the request renders (PluginModel
    // compares it with what is set now).
    bool start(const ExportRequest& request, const juce::String& presetName, std::uint64_t key = 0);
    // What the file holds: one hit, or the pattern's loop (as the render the worker last started), and its key.
    ui::ExportKind kind() const noexcept { return kind_; }
    std::uint64_t key() const noexcept { return key_; }
    void invalidate() noexcept { worker_.invalidate(); }
    bool cancellable() const noexcept { return worker_.cancellable(); }
    juce::File file() const { return worker_.file(); }

  private:
    friend class hba::host::PendingWav;
    hba::host::OfflineWavWorker<ExportRequest, ui::ExportState> worker_;
    ui::ExportKind kind_ = ui::ExportKind::hit;
    std::uint64_t key_ = 0;
    juce::File directory_ = directory();
};

} // namespace dt
