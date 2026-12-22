// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "PluginProcessor.h"
#include "ts/ui/model.h"

#include <hba/host/studio_plugin_model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <memory>
#include <optional>
#include <string>

namespace ts {

class PluginModel final : public hba::host::StudioPluginModel<ui::Model, PluginProcessor, ParamId> {
  public:
    explicit PluginModel(PluginProcessor& processor);
    ~PluginModel() override;

    void set(ParamId id, float real) override;
    void setModRoute(int slot, const ModRoute& route) override;
    void setModCurve(int mod, const hba::dsp::Curve& curve) override;

    void refreshVisuals() override;
    const TelemetrySnapshot& visuals() const override { return visuals_; }
    const Terrain& activeTerrain() const override;
    std::uint64_t terrainGeneration() const override;
    std::string userSampleName() const override { return processor_.samples.name(); }
    bool hasUserSample() const override { return processor_.samples.hasSample(); }

    void setTouchPlay(bool active, float x, float y, int midiNote, int chordMode = 0) override;
    void openSampleBrowser() override;
    void clearUserSample() override;
    bool importSampleFile(const juce::File& file);
    bool isDraggingFileOver() const override { return draggingFileOver_; }
    void setDraggingFileOver(bool over) { draggingFileOver_ = over; }

    ui::BounceState bounceState() const override;
    void prepareWavBounce(bool force = false) override;
    void startWavDrag() override;

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;
    void savePreset() override { savePresetAs("Custom HBA-G96"); }

    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override;
    hba::core::Level noteLevel(const Params& params) const;

  private:
    // A finished bounce and the terrain's drawing no longer show what is set.
    void restored() override {
        processor_.bouncer.invalidate();
        invalidateRest();
    }
    BounceRequest bounceRequest() const;

    std::optional<BounceRequest> prepared_; // what the finished bounce plays
    TelemetrySnapshot visuals_{};
    mutable std::shared_ptr<const Terrain> cachedUserTerrain_;
    bool draggingFileOver_ = false;
    std::unique_ptr<juce::FileChooser> fileChooser_;
};

} // namespace ts
