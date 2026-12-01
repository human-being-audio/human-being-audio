// SPDX-License-Identifier: AGPL-3.0-or-later
// A model with Strike Body's real engine behind it, for the off-screen harness and the UI tests: the stage
// shows a hit the engine actually rendered, and the pictures what it plays. It counts host gestures (and
// open matrix edits), so a script can check none is left open.
#pragma once

#include "sb/anatomy_render.h"
#include "sb/engine.h"
#include "sb/preset.h"
#include "sb/ui/model.h"

#include <string>
#include <vector>

namespace sb::ui {

class FakeModel final : public Model {
  public:
    FakeModel();

    float get(ParamId id) const override { return params_[id]; }
    // Gestures are counted per parameter, as a host sees them: a second begin on an open one, or an end on a
    // closed one, is a fault the script reports.
    void begin(ParamId id) override {
        auto& n = open_[static_cast<std::size_t>(id)];
        faults_ += n > 0 ? 1 : 0;
        ++n;
    }
    void set(ParamId id, float real) override;
    void end(ParamId id) override {
        auto& n = open_[static_cast<std::size_t>(id)];
        faults_ += n <= 0 ? 1 : 0;
        n = n > 0 ? n - 1 : 0;
    }

    ModRoute modRoute(int slot) const override { return routes_[static_cast<std::size_t>(slot)]; }
    void setModRoute(int slot, const ModRoute& route) override { routes_[static_cast<std::size_t>(slot)] = route; }
    hba::dsp::Curve modCurve(int index) const override { return curves_[static_cast<std::size_t>(index)]; }
    void setModCurve(int index, const hba::dsp::Curve& curve) override {
        curves_[static_cast<std::size_t>(index)] = curve;
    }

    std::string macroName(int k) const override { return names_[static_cast<std::size_t>(k)]; }
    void setMacroName(int k, const std::string& name) override { names_[static_cast<std::size_t>(k)] = name; }
    std::vector<std::string> favourites() const override { return favourites_; }
    bool setFavourites(const std::vector<std::string>& keys) override {
        favourites_ = keys;
        return true;
    }
    std::vector<hba::kit::Shape> userShapes() const override { return shapes_; }
    bool setUserShapes(const std::vector<hba::kit::Shape>& shapes) override {
        shapes_ = shapes;
        return true;
    }

    const TelemetrySnapshot& visuals() const override { return visuals_; }
    // Rendered as the plugin's worker does, but in step: at most once a frame, when what it depends on changed.
    std::shared_ptr<const Anatomy> anatomy() const override { return anatomy_; }
    void refreshVisuals() override; // a frame of audio through the engine

    void triggerAudition(Articulation art, float velocity) override;
    void runAutoAlign() override;
    void loadArchetype(Archetype kind) override;
    void mutateSound() override {}

    std::string presetName() const override { return name_; }
    std::vector<PresetEntry> presets() const override;
    void loadPreset(int index) override;
    void stepPreset(int delta) override;
    void savePreset() override {}

    // Harness controls.
    bool loadFile(const std::string& path);
    void loadBank(const std::string& presetPath); // every preset in the same folder
    void strike() { triggerAudition(Articulation::main, 1.0f); }
    void setParamLive(ParamId id, float real) { set(id, real); }
    void beginMatrixEdit() override { ++matrixEdits_; }
    void endMatrixEdit() override { --matrixEdits_; }
    void beginCurveEdit() override {}
    int openGestures() const {
        int n = matrixEdits_ + faults_;
        for (int o : open_)
            n += o;
        return n;
    }

  private:
    void load(const PresetData& preset);

    Engine engine_;
    Params params_ = Params::defaults();
    ModRoutes routes_ = defaultRoutes(); // as the plugin starts every patch: Velocity -> Force
    ModCurves curves_ = defaultModCurves();
    MacroNames names_ = defaultMacroNames();
    std::vector<std::string> favourites_;
    std::vector<hba::kit::Shape> shapes_;
    std::vector<PresetData> bank_;
    std::string name_ = "Neuro Crack 185Hz";
    TelemetrySnapshot visuals_{};
    std::shared_ptr<const Anatomy> anatomy_;
    std::vector<float> left_, right_;
    std::array<int, kParamCount> open_{};
    int faults_ = 0;
    int matrixEdits_ = 0;
};

} // namespace sb::ui
