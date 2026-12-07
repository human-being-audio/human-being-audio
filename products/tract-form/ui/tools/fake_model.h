// A model with no engine behind it: canned visuals, real parameters, routes and curves, for the
// off-screen harness and the UI tests. It counts host gestures, so a script can check none is left open.
#pragma once

#include "tf/preset.h"
#include "tf/ui/model.h"

#include <string>
#include <vector>

namespace tf::ui {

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

    // Computed once a frame, as the plugin's analysis is: every control reads the same picture.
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

    // Harness controls.
    void load(const Preset& preset);
    bool loadFile(const std::string& path);
    void loadBank(const std::string& presetPath); // every preset in the same folder
    void note(bool on) { gate_ = on; }
    void setParamLive(ParamId id, float real) { params_[id] = clampToRange(spec(id), real); }
    // A held audition note counts as an open gesture: letting go must release it.
    void setAudition(bool down) override { auditions_ += down ? 1 : -1; }
    // Matrix edits count too: a response or matrix gesture left open fails a script like a parameter's.
    void beginMatrixEdit() override { ++matrixEdits_; }
    void endMatrixEdit() override { --matrixEdits_; }
    int openGestures() const { return open_ + auditions_ + matrixEdits_; }

  private:
    void compute();

    Params params_ = Params::defaults();
    ModRoutes routes_ = defaultRoutes();
    ModCurves curves_ = defaultModCurves();
    MacroNames macroNames_ = defaultMacroNames();
    std::vector<std::string> favourites_;
    hba::kit::ShapeLibrary shapes_;
    std::vector<Preset> bank_;
    std::string name_ = "Coupled Reese";
    Visuals visuals_{};
    double time_ = 0.0;
    bool gate_ = true;
    int open_ = 0;
    int matrixEdits_ = 0;
    int auditions_ = 0;
    int renderStep_ = -1;
};

} // namespace tf::ui
