// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "ln/preset.h"
#include "ln/ui/model.h"

#include <string>
#include <vector>

namespace ln::ui {

class FakeModel final : public Model {
  public:
    explicit FakeModel(double time = 1.25);

    float get(ParamId id) const override { return params_[id]; }
    void begin(ParamId) override { ++open_; }
    void set(ParamId id, float real) override { params_[id] = clampToRange(spec(id), real); }
    void end(ParamId) override { --open_; }

    ModRoute modRoute(int slot) const override { return routes_[static_cast<std::size_t>(slot)]; }
    void setModRoute(int slot, const ModRoute& route) override { routes_[static_cast<std::size_t>(slot)] = route; }
    Curve modCurve(int mod) const override { return curves_[static_cast<std::size_t>(mod)]; }
    void setModCurve(int mod, const Curve& curve) override { curves_[static_cast<std::size_t>(mod)] = curve; }

    std::string macroName(int k) const override { return macroNames_[static_cast<std::size_t>(k)]; }
    void setMacroName(int k, const std::string& name) override { macroNames_[static_cast<std::size_t>(k)] = name; }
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

    const Visuals& visuals() override { return visuals_; }
    void refreshVisuals() override {
        time_ += 1.0 / 60.0;
        compute();
    }

    std::string presetName() const override { return name_; }
    std::vector<PresetInfo> presets() const override;
    bool presetParams(int index, Params& out) const override;
    void loadPreset(int index) override;
    void stepPreset(int delta) override;
    void savePreset() override {}

    PrintState printState() const override { return hasPrint_ ? PrintState::ready : PrintState::idle; }
    std::uint64_t printRevision() const override { return printRevision_; }
    std::string printLabel() const override { return printLabel_; }
    std::array<float, PrintBuffer::kWaveformPoints> printPeaks() const override { return printPeaks_; }
    bool canStepBackPrint() const override { return generation_ > 2; }
    void triggerPrint(bool stackGeneration) override;
    void stepBackPrint() override;
    void clearPrint() override;

    ResampleState resampleState() const override { return resampleState_; }
    void resample() override { resampleState_ = ResampleState::ready; }

    void load(const Preset& preset);
    bool loadFile(const std::string& path);
    void loadBank(const std::string& presetPath);
    void note(bool on) { gate_ = on; }
    void setParamLive(ParamId id, float real) { params_[id] = clampToRange(spec(id), real); }
    void setAudition(bool down) override { auditions_ += down ? 1 : -1; }
    void beginMatrixEdit() override { ++matrixEdits_; }
    void endMatrixEdit() override { --matrixEdits_; }
    int openGestures() const { return open_ + auditions_ + matrixEdits_; }

  private:
    void compute();
    void synthPrintPeaks(int gen);

    Params params_ = Params::defaults();
    ModRoutes routes_ = defaultRoutes();
    ModCurves curves_ = defaultModCurves();
    MacroNames macroNames_ = defaultMacroNames();
    std::vector<std::string> favourites_;
    hba::kit::ShapeLibrary shapes_;
    std::vector<Preset> bank_;
    std::string name_ = "Velvet Analog Reese";
    Visuals visuals_{};
    double time_ = 0.0;
    bool gate_ = true;

    bool hasPrint_ = false;
    std::uint64_t printRevision_ = 1;
    int generation_ = 0;
    int printRoot_ = 29;
    std::string printLabel_ = "GEN 1 LIVE";
    std::array<float, PrintBuffer::kWaveformPoints> printPeaks_{};
    ResampleState resampleState_ = ResampleState::idle;

    int open_ = 0;
    int matrixEdits_ = 0;
    int auditions_ = 0;
};

} // namespace ln::ui
