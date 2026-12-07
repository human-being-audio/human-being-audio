// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "rc/engine.h"
#include "rc/preset.h"
#include "rc/ui/model.h"

#include <array>
#include <memory>
#include <string>
#include <vector>

namespace rc::ui {

class FakeModel final : public Model {
  public:
    FakeModel();

    float get(ParamId id) const override { return params_[id]; }
    void begin(ParamId id) override {
        auto& n = open_[static_cast<std::size_t>(id)];
        faults_ += n > 0 ? 1 : 0;
        ++n;
    }
    void set(ParamId id, float real) override { params_[id] = clampParam(spec(id), real); }
    void end(ParamId id) override {
        auto& n = open_[static_cast<std::size_t>(id)];
        faults_ += n <= 0 ? 1 : 0;
        n = n > 0 ? n - 1 : 0;
    }

    ModRoute modRoute(int slot) const override { return routes_[static_cast<std::size_t>(slot)]; }
    void setModRoute(int slot, const ModRoute& route) override { routes_[static_cast<std::size_t>(slot)] = route; }
    hba::dsp::Curve modCurve(int mod) const override { return curves_[static_cast<std::size_t>(mod)]; }
    void setModCurve(int mod, const hba::dsp::Curve& curve) override { curves_[static_cast<std::size_t>(mod)] = curve; }
    std::string macroName(int k) const override { return names_[static_cast<std::size_t>(k)]; }
    void setMacroName(int k, const std::string& name) override { names_[static_cast<std::size_t>(k)] = name; }

    const Visuals& visuals() const override { return visuals_; }
    void refreshVisuals() override;

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;
    std::string presetName() const override { return name_; }
    std::vector<PresetInfo> presets() const override;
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
    void selectHitSlot(int slot) override {
        if (engine_)
            engine_->selectHitSlot(slot);
    }
    void auditionHit() override {
        if (engine_)
            engine_->auditionHit();
    }

    bool loadFile(const std::string& path);
    void loadBank(const std::string& presetPath);
    void setUserPresets(const std::vector<Preset>& presets);
    int factoryCount() const { return factoryCount_; }
    void play(bool on);
    void setParamLive(ParamId id, float real) { set(id, real); }
    void beginMatrixEdit() override { ++matrixEdits_; }
    void endMatrixEdit() override { --matrixEdits_; }
    int openGestures() const {
        int n = std::abs(matrixEdits_) + faults_;
        for (int o : open_)
            n += o;
        return n;
    }

  private:
    void load(const Preset& preset);

    std::unique_ptr<Engine> engine_;
    Params params_ = Params::defaults();
    ModRoutes routes_ = defaultRoutes();
    ModCurves curves_ = defaultModCurves();
    MacroNames names_ = defaultMacroNames();
    std::vector<std::string> favourites_;
    hba::kit::ShapeLibrary shapes_;
    std::vector<Preset> bank_;
    int factoryCount_ = 0;
    std::string name_ = "Init";
    Visuals visuals_{};
    std::vector<float> left_, right_;
    std::size_t cursor_ = 0;
    double ppq_ = 0.0;
    bool playing_ = false;
    std::array<int, kParamCount> open_{};
    int faults_ = 0, matrixEdits_ = 0;
};

} // namespace rc::ui
