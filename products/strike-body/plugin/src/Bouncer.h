// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "sb/export.h"
#include "sb/ui/model.h"

#include <hba/host/offline_export.h>

#include <cstdint>

namespace sb {

class Bouncer {
  public:
    Bouncer();

    // Where bounces go: the user's Strike Body/One-Shots folder (a test points it elsewhere with setDirectory).
    static juce::File directory();
    void setDirectory(const juce::File& folder) { directory_ = folder; }

    ui::BounceState state() const noexcept { return worker_.state(); }
    // False while a render is running (the request is dropped). `key` names what the request renders (PluginModel
    // compares it with what is set now).
    bool start(const OneShotRequest& request, const juce::String& presetName, std::uint64_t key = 0);
    std::uint64_t key() const noexcept { return key_; }
    void invalidate() noexcept { worker_.invalidate(); }
    bool cancellable() const noexcept { return worker_.cancellable(); }
    juce::File file() const { return worker_.file(); }

  private:
    friend class hba::host::PendingWav;
    hba::host::OfflineWavWorker<OneShotRequest, ui::BounceState> worker_;
    std::uint64_t key_ = 0;
    juce::File directory_ = directory();
};

} // namespace sb
