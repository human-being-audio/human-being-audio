// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "PluginProcessor.h"

#include <hba/host/latest_render.h>
#include <hba/host/studio_plugin_model.h>
#include "sb/ui/model.h"

#include <array>
#include <cstdint>
#include <memory>

namespace sb {

class PluginModel final : public hba::host::StudioPluginModel<ui::Model, PluginProcessor, ParamId> {
  public:
    explicit PluginModel(PluginProcessor& processor);
    ~PluginModel() override;
    PluginModel(const PluginModel&) = delete;
    PluginModel& operator=(const PluginModel&) = delete;

    void triggerAudition(Articulation art, float velocity = kShownVelocity) override;
    void runAutoAlign() override;
    void loadArchetype(ui::Archetype kind) override;

    // A variation is measured as the hit it strikes, its layers lined up again (Auto-Align), and once made it is named
    // "(Mut)" and struck.
    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override;
    void finishMutation(std::span<float> values) const override;
    void mutated() override;
    // The hit at `params` with the matrix, the curves and the wheel as they are: what mutateLevel measures.
    hba::core::Level hitLevel(const Params& params) const;

    // A preset is struck as it loads (the preset menu strikes none of its own).
    void loadPreset(int index) override;
    void stepPreset(int delta) override;
    void savePreset() override { savePresetAs("Custom Strike"); }

    ui::BounceState bounceState() const override { return processor_.bouncer.state(); }
    void startBounce() override;
    void dragBouncedWav() override;

    void refreshVisuals() override;
    const TelemetrySnapshot& visuals() const override { return visuals_; }

    // The matrix (a matrix edit is one undo step: begin, set slots, end) and the macros' names (a rename is one step).
    ModRoute modRoute(int slot) const override;
    void setModRoute(int slot, const ModRoute& route) override;
    std::string macroName(int k) const override;
    void setMacroName(int k, const std::string& name) override;
    void setModCurve(int index, const hba::dsp::Curve& curve) override;

    // The library's prints (each preset's hit rendered and measured from its start); the engine's rate.
    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;
    double sampleRate() const override { return processor_.engineSampleRate(); }
    // The hit as set, rendered and measured on the model's own thread whenever what it depends on changes.
    std::shared_ptr<const Anatomy> anatomy() const override;

    // How long what is set must hold still before a finished (or running) bounce of something else is made stale:
    // a knob turned re-renders, automation that keeps moving does not cancel every render.
    static constexpr double kExportSettleMs = 150.0;

  private:
    // Invalidates the bounce once what is set has moved away from what it rendered and held still (above).
    void keepBounceCurrent();
    void restored() override {
        processor_.bouncer.invalidate();
        readMatrix();
    }
    AlignResult alignmentOf(Params params) const;
    void applyParamsBatch(const Params& next, const std::string& label, bool resetModulation);
    void readMatrix();
    void requestAnatomy();

    TelemetrySnapshot visuals_{};
    // The matrix and names as the processor last had them, read once a frame.
    ModRoutes routes_{};
    MacroNames names_ = defaultMacroNames();
    // What the bounce would render now, and since when (message thread only).
    std::uint64_t bounceSeenKey_ = 0;
    double bounceSeenAt_ = 0.0;

    // The anatomy, rendered on a thread of its own from the newest request (a drag asks every frame; only the
    // newest is rendered, the ones it overtook are dropped).
    struct AnatomyRequest {
        Params params;
        ModRoutes routes;
        ModCurves curves;
        double sampleRate = 48000.0;
    };
    std::uint64_t anatomyAsked_ = 0; // the key last requested (message thread only)
    hba::host::LatestRender<AnatomyRequest, Anatomy> anatomies_;
};

} // namespace sb
