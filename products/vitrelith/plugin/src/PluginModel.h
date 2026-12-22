// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "PluginProcessor.h"
#include "vt/ui/model.h"

#include <hba/host/studio_plugin_model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <optional>
#include <span>

namespace vt {

class PluginModel final : public hba::host::StudioPluginModel<ui::Model, PluginProcessor, ParamId> {
  public:
    explicit PluginModel(PluginProcessor& processor);
    ~PluginModel() override;

    void set(ParamId id, float real) override;
    void setModRoute(int slot, const ModRoute& route) override;
    void setModCurve(int mod, const hba::dsp::Curve& curve) override;

    hba::dsp::Curve freeCurve(int lane) const override { return processor_.freeCurves.get(lane); }
    void beginFreeEdit() override { recordUndoBoundary(); }
    void endFreeEdit() override { dropIfUnchanged(); }
    void setFreeCurve(int lane, const hba::dsp::Curve& curve) override;

    void refreshVisuals() override;
    const TelemetrySnapshot& visuals() const override { return visuals_; }

    void setTouchPlay(bool active, int midiNote, int chordMode = 0) override;
    ui::BounceState bounceState() const override;
    void prepareWavBounce(bool force = false) override;
    void startWavDrag() override;

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;
    void savePreset() override { savePresetAs("Custom Vitrelith"); }

    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override;
    hba::core::Level noteLevel(const Params& params) const;

  private:
    Snapshot captureSnapshot() const override;
    void applySnapshot(const Snapshot& snapshot) override;
    void restored() override;
    BounceRequest bounceRequest() const;

    std::optional<BounceRequest> prepared_; // what the finished bounce plays
    TelemetrySnapshot visuals_{};
};

} // namespace vt
