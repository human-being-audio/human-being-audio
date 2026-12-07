// SPDX-License-Identifier: AGPL-3.0-or-later
// A model with Torus Glide's real engine behind it, for the off-screen harness and the UI tests: every frame plays
// a frame of audio through the engine (172 BPM, the transport running), so the pictures show what it plays. It
// counts host gestures (and open chord edits), so a script can check none is left open.
#pragma once

#include "tg/engine.h"
#include "tg/preset.h"
#include "tg/ui/model.h"

#include <memory>
#include <string>
#include <vector>

namespace tg::ui {

class FakeModel final : public Model {
  public:
    FakeModel();

    float get(ParamId id) const override { return params_.real(id); }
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

    SceneMatrix sceneMatrix() const override { return matrix_; }
    void beginSceneEdit() override { ++sceneEdits_; }
    void setSceneMatrix(const SceneMatrix& next) override { matrix_ = next; }
    void endSceneEdit() override { --sceneEdits_; }
    void optimizeVoiceLeading() override;
    void resetSceneMatrix() override;
    bool captureHeldChord(int sceneIndex) override;
    void jumpToScene(int sceneIndex) override;

    ModRoute modRoute(int slot) const override { return routes_[static_cast<std::size_t>(slot)]; }
    void setModRoute(int slot, const ModRoute& route) override { routes_[static_cast<std::size_t>(slot)] = route; }
    hba::dsp::Curve modCurve(int mod) const override { return curves_[static_cast<std::size_t>(mod)]; }
    void setModCurve(int mod, const hba::dsp::Curve& curve) override { curves_[static_cast<std::size_t>(mod)] = curve; }
    std::string macroName(int k) const override { return names_[static_cast<std::size_t>(k)]; }
    void setMacroName(int k, const std::string& name) override { names_[static_cast<std::size_t>(k)] = name; }

    const TelemetrySnapshot& visuals() const override { return visuals_; }
    void refreshVisuals() override; // a frame of audio through the engine

    void setAudition(bool active) override;
    ResampleState resampleState() const override { return resample_; }
    void startResample() override { resample_ = ResampleState::ready; }

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;
    std::string presetName() const override { return name_; }
    std::vector<PresetEntry> presets() const override;
    void loadPreset(int index) override;
    void stepPreset(int delta) override;
    void savePreset() override {}
    std::vector<std::string> favourites() const override { return favourites_; }
    bool setFavourites(const std::vector<std::string>& keys) override {
        favourites_ = keys;
        return true;
    }
    std::vector<hba::kit::Shape> userShapes() const override { return shapes_.shapes; }
    bool setUserShapes(const std::vector<hba::kit::Shape>& shapes) override {
        shapes_.shapes = shapes;
        return true;
    }
    hba::kit::ShapeLibrary shapeLibrary() const override { return shapes_; }
    bool setShapeLibrary(const hba::kit::ShapeLibrary& library) override {
        shapes_ = library;
        return true;
    }
    void beginCurveEdit() override {}

    // Harness controls.
    bool loadFile(const std::string& path);
    void loadBank(const std::string& presetPath); // every preset in the same folder
    void note(bool on);
    void setParamLive(ParamId id, float real) { set(id, real); }
    void beginMatrixEdit() override { ++matrixEdits_; }
    void endMatrixEdit() override { --matrixEdits_; }
    int openGestures() const {
        int n = std::abs(matrixEdits_) + std::abs(sceneEdits_) + faults_ + (auditioning_ ? 1 : 0);
        for (int o : open_)
            n += o;
        return n;
    }

  private:
    void load(const PresetData& preset);

    std::unique_ptr<Engine> engine_;
    Params params_ = Params::defaults();
    ModRoutes routes_ = defaultRoutes();
    ModCurves curves_ = defaultModCurves();
    MacroNames names_ = defaultMacroNames();
    SceneMatrix matrix_ = matrixForPack(0);
    std::vector<std::string> favourites_;
    hba::kit::ShapeLibrary shapes_;
    std::vector<PresetData> bank_;
    std::string name_ = "Sidewinder F Bass 4Bar";
    TelemetrySnapshot visuals_{};
    std::vector<float> left_, right_;
    double ppq_ = 0.0;
    int note_ = 41;
    bool gate_ = false, auditioning_ = false;
    ResampleState resample_ = ResampleState::idle;
    std::array<int, kParamCount> open_{};
    int faults_ = 0, matrixEdits_ = 0, sceneEdits_ = 0;
    int renderStep_ = -1;
};

} // namespace tg::ui
