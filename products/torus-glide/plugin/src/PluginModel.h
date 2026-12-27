// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The interface's model over the processor (hba/host/studio_plugin_model.h), with what is Torus Glide's own: the chord
// scenes, the engine's telemetry, the presets' prints, Mutate's measure and the loop's WAV and MIDI.
#pragma once

#include "PluginProcessor.h"
#include "tg/ui/model.h"

#include <hba/host/studio_plugin_model.h>

#include <array>
#include <cstdint>

namespace tg {

class PluginModel final : public hba::host::StudioPluginModel<ui::Model, PluginProcessor, ParamId> {
  public:
    explicit PluginModel(PluginProcessor& processor);

    void set(ParamId id, float real) override;
    void setModCurve(int mod, const hba::dsp::Curve& curve) override;

    SceneMatrix sceneMatrix() const override { return processor_.matrix.get(); }
    void beginSceneEdit() override { beginEdit(); }
    void setSceneMatrix(const SceneMatrix& next) override;
    void endSceneEdit() override { endEdit(); }
    void optimizeVoiceLeading() override;
    void resetSceneMatrix() override;
    bool captureHeldChord(int sceneIndex) override;
    void jumpToScene(int sceneIndex) override;

    const TelemetrySnapshot& visuals() const override { return visuals_; }
    void refreshVisuals() override;

    void setAudition(bool active) override { processor_.setAudition(active); }
    ui::ResampleState resampleState() const override { return processor_.resampler.state(); }
    int resampleNote() const override { return processor_.resampler.note(); }
    void startResample() override;
    void dragResampledWav() override;
    void dragExportedMidi() override;

    // Each factory or user preset's fingerprint for the library: its sound, rendered through the engine on a worker.
    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;

    // A preset's chord takes over from a key switch's.
    void loadPreset(int index) override;
    void stepPreset(int delta) override;
    void savePreset() override { savePresetAs("Custom Torus"); }

    // A variation is measured as a held note plays.
    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override;
    // Two bars of the held F2 the loop bounces play, at 2x at `params` with the matrix, curves and chord scenes as they
    // are: what mutateLevel measures.
    hba::core::Level noteLevel(const Params& params) const;

    // How long what is set must hold still before a finished (or running) resample of something else is made stale:
    // a knob turned re-renders, automation that keeps moving does not cancel every render.
    static constexpr double kExportSettleMs = 150.0;

  private:
    // The loop as it would be made now.
    RenderRequest resampleRequest() const;
    // Invalidates the resample once what is set has moved away from what it rendered and held still (above).
    void keepResampleCurrent();
    // The chord scenes are part of the sound Undo and A/B take back.
    Snapshot captureSnapshot() const override;
    void applySnapshot(const Snapshot& snapshot) override;
    void restored() override { processor_.resampler.invalidate(); }
    void setInGesture(ParamId id, float real);

    TelemetrySnapshot visuals_{};
    // What the resample would render now, and since when (message thread only).
    std::uint64_t resampleSeenKey_ = 0;
    double resampleSeenAt_ = 0.0;
};

} // namespace tg
