// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "tg/export.h"
#include "tg/ui/model.h"

#include <hba/host/offline_export.h>

#include <cstdint>

namespace tg {

class Resampler {
  public:
    Resampler();

    // Where resamples go: the user's Torus Glide/Resamples folder (a test points it elsewhere with setDirectory).
    static juce::File directory();
    void setDirectory(const juce::File& folder) { directory_ = folder; }

    ui::ResampleState state() const noexcept { return worker_.state(); }
    // False while a render is running (the request is dropped). `key` names what the request renders (PluginModel
    // compares it with what is set now).
    bool start(const RenderRequest& request, const juce::String& presetName, std::uint64_t key = 0);
    std::uint64_t key() const noexcept { return key_; }
    int note() const noexcept { return note_; } // the MIDI note the last render plays
    void invalidate() noexcept { worker_.invalidate(); }
    juce::File file() const { return worker_.file(); }

  private:
    friend class hba::host::PendingWav;
    hba::host::OfflineWavWorker<RenderRequest, ui::ResampleState> worker_;
    std::uint64_t key_ = 0;
    int note_ = -1;
    juce::File directory_ = directory();
};

} // namespace tg
