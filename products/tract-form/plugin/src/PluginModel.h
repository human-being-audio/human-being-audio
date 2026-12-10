// The interface's view of the plugin (hba/host/studio_plugin_model.h), with what is Tract Form's own: visuals from the
// processor's analysis, the matrix and macro names read once a frame, the presets' prints, Mutate's measure and the
// resample. Message thread only.
#pragma once

#include "PluginProcessor.h"
#include "tf/renamed.h"
#include "tf/ui/model.h"

#include <hba/host/studio_plugin_model.h>

#include <array>
#include <memory>

namespace tf {

class PluginModel final : public hba::host::StudioPluginModel<ui::Model, PluginProcessor, ParamId> {
  public:
    explicit PluginModel(PluginProcessor& processor);
    ~PluginModel() override;

    void set(ParamId id, float real) override;

    void refreshVisuals() override;
    const ui::Visuals& visuals() override;

    ModRoute modRoute(int slot) const override;
    void setModRoute(int slot, const ModRoute& route) override;
    void setModCurve(int mod, const Curve& curve) override;
    std::string macroName(int k) const override;
    void setMacroName(int k, const std::string& name) override;

    bool presetParams(int index, Params& out) const override;
    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;

    ui::ResampleState resampleState() const override;
    void resample() override;
    void dragResampledFile() override;

    // A variation is measured as a held note plays.
    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override;
    // Half a bar of the held F1 the exports play, at 2x, at `params` with the matrix and curves as they are: what
    // mutateLevel measures.
    hba::core::Level noteLevel(const Params& params) const;
    void setAudition(bool down) override { processor_.setAudition(down); }

  private:
    void restored() override {
        processor_.resampler.invalidate();
        readMatrix();
    }

    ui::Visuals visuals_;
    // The matrix and the names as the processor last had them, read once a frame: every control asks
    // for its routes each tick.
    ModRoutes routes_ = defaultRoutes();
    MacroNames names_ = defaultMacroNames();
    void readMatrix();
    juce::int64 lastUpdateTicks_ = 0;
};

} // namespace tf
