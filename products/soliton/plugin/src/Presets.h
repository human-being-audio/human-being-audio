// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "RouteStore.h"
#include "so/preset.h"

#include <hba/host/curve_store.h>
#include <hba/host/studio_preset_bank.h>

#include <hba/dsp/sample_exchange.h>

#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace so {

using CurveStore = hba::host::CurveStore<kModCount>;

// Only the producer changes reference counts. The audio thread borrows one slot through the block.
class ImageStore {
  public:
    ImagePtr get() const {
        const std::lock_guard lock(mutex_);
        return image_;
    }
    void set(ImagePtr image) {
        const std::lock_guard lock(mutex_);
        image_ = std::move(image);
        exchange_.writable() = image_;
        exchange_.publish();
        ++revision_;
    }
    std::uint64_t revision() const { return revision_.load(); }
    const SpectralImage* pull() noexcept {
        exchange_.pull();
        return exchange_.current().get();
    }

  private:
    mutable std::mutex mutex_;
    ImagePtr image_;
    hba::dsp::SampleExchange<ImagePtr> exchange_;
    std::atomic<std::uint64_t> revision_{};
};

struct PresetTraits {
    using Preset = so::Preset;
    struct Stores {
        juce::AudioProcessorValueTreeState& state;
        CurveStore& curves;
        RouteStore& routes;
        ImageStore& images;
    };
    static constexpr const char* nameProperty = "SolitonPresetName";
    static constexpr std::string_view opening = "Tidal Glass";
    static constexpr auto order = hba::host::PresetOrder::byFile;

    static hba::host::FactoryPresets factory();
    static int categoryRank(const std::string& category);
    static std::optional<Preset> parse(std::string_view json, std::string* error) { return parsePreset(json, error); }
    static std::string serialise(const Preset& preset) { return serializePreset(preset); }
    // Its parameters (not Quality or the touch pad), curves, routes and macro names.
    static void apply(Stores& stores, const Preset& preset);
    static Preset capture(const Stores& stores);
};

using Presets = hba::host::StudioPresetBank<PresetTraits>;

} // namespace so
