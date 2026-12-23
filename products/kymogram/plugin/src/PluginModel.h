// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "PluginProcessor.h"
#include "vn/ui/model.h"

#include <hba/host/studio_plugin_model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace vn {

class PluginModel final : public hba::host::StudioPluginModel<ui::Model, PluginProcessor, ParamId> {
  public:
    explicit PluginModel(PluginProcessor& processor);
    ~PluginModel() override;

    void set(ParamId id, float real) override;
    void setModRoute(int slot, const ModRoute& route) override;
    void setModCurve(int mod, const hba::dsp::Curve& curve) override;

    void refreshVisuals() override;
    const TelemetrySnapshot& visuals() const override { return visuals_; }

    void setTouchPlay(bool active, int midiNote, int chordMode = 0) override;
    ui::BounceState bounceState() const override;
    void prepareWavBounce(bool force = false) override;
    void startWavDrag() override;

    const std::shared_ptr<const SampleData>& userSource() const override { return sample_; }
    void chooseSample() override { processor_.samples.choose(); }
    bool loadSampleFile(const std::string& path) override;
    std::string sampleNote() const override { return processor_.samples.note(); }
    std::string_view sampleDropName() const override { return dropName_; }
    void setSampleDropName(std::string_view name) { dropName_ = name; }

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;
    void savePreset() override { savePresetAs("Custom Kymogram"); }

    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override;
    hba::core::Level noteLevel(const Params& params) const;

  private:
    // A finished bounce and the drawings no longer show what is set.
    void restored() override {
        processor_.bouncer.invalidate();
        invalidateRest();
    }

    BounceRequest bounceRequest() const;

    std::optional<BounceRequest> prepared_; // what the finished bounce plays
    TelemetrySnapshot visuals_{};
    // Held between ticks, so the pointer the editor reads stays alive while it draws.
    std::shared_ptr<const SampleData> sample_;
    std::uint32_t seenLoads_ = 0;
    std::string dropName_;
};

} // namespace vn
