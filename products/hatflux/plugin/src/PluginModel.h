// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "PluginProcessor.h"
#include "ss/ui/model.h"

#include <hba/host/studio_plugin_model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <optional>
#include <span>

namespace ss {

class PluginModel final : public hba::host::StudioPluginModel<ui::Model, PluginProcessor, ParamId> {
  public:
    explicit PluginModel(PluginProcessor& processor);
    ~PluginModel() override;

    void set(ParamId id, float real) override;
    void setModRoute(int slot, const ModRoute& route) override;
    void setModCurve(int mod, const hba::dsp::Curve& curve) override;

    GroovePattern groove() const override { return processor_.groove.get(); }
    std::uint64_t grooveRevision() const override { return processor_.groove.revision(); }
    void beginGrooveEdit() override;
    void endGrooveEdit() override;
    void setGroove(const GroovePattern& pattern) override;
    bool grooveLocked() const override { return processor_.isGrooveLocked(); }
    void setGrooveLocked(bool locked) override { processor_.setGrooveLocked(locked); }

    void refreshVisuals() override;
    const Telemetry& visuals() const override { return visuals_; }

    void triggerHit(int lane = 0, float velocity = 0.90f, float openOverride = -1.0f) override {
        processor_.enqueueHit(lane, velocity, openOverride);
    }
    void triggerPedalChick(float velocity = 0.88f) override { processor_.enqueuePedalChick(velocity); }
    void setTouchPlay(bool active, float strikePos = 0.58f, float clutchOpen = 0.18f) override {
        processor_.enqueueTouchPlay(active, strikePos, clutchOpen);
    }
    ui::BounceState bounceState() const override;
    void prepareWavBounce(bool force = false) override;
    void startWavDrag() override;
    void startMidiDrag() override;

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;
    void savePreset() override { savePresetAs("Custom Hatflux"); }

    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override;
    hba::core::Level hitLevel(const Params& params) const;

  private:
    Snapshot captureSnapshot() const override;
    void applySnapshot(const Snapshot& snapshot) override;
    void restored() override;
    BounceRequest bounceRequest() const;

    std::optional<BounceRequest> prepared_; // what the finished bounce plays
    Telemetry visuals_{};
    int grooveEditDepth_ = 0;
    bool grooveDirty_ = false;
};

} // namespace ss
