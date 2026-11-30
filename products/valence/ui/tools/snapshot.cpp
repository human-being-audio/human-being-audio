// SPDX-License-Identifier: AGPL-3.0-or-later
#include "vl/engine.h"
#include "vl/preset.h"
#include "vl/ui/editor.h"

#include <array>
#include <cmath>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <thread>
#include <vector>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace {
class SnapshotModel final : public vl::ui::Model {
  public:
    SnapshotModel() { render(); }

    void loadPresetFile(const std::string& path) {
        std::ifstream f(path);
        std::ostringstream ss;
        ss << f.rdbuf();
        if (auto p = vl::parsePreset(ss.str())) {
            params_ = p->params;
            curves_ = p->curves;
            name_ = p->name;
            matrix_ = p->modMatrix;
            macroNames_ = p->macroNames;
            render();
        }
    }

    // Holds a chord long enough for the editor's stage taps and telemetry to fill.
    void render() {
        engine_ = std::make_unique<vl::Engine>();
        engine_->prepare(48000.0, 256, 2);
        engine_->setCustomLfoCurves(curves_);
        float wake = 0.0f;
        engine_->stageScope().read(vl::StageTap::output, &wake,
                                   1); // the engine feeds the taps only once something reads them
        if (!silent_) {
            engine_->noteOn(39, 0.9f);
            engine_->noteOn(51, 0.85f);
        }
        std::vector<float> l(256, 0.0f), r(256, 0.0f);
        vl::Transport tr{};
        for (int i = 0; i < 60; ++i)
            engine_->process(params_, tr, l.data(), r.data(), 256);
        vis_ = engine_->telemetry();
    }

    void setSilent(bool silent) {
        silent_ = silent;
        render();
    }

    void setParam(vl::ParamId id, float real) {
        params_[id] = vl::clampToRange(vl::spec(id), real);
        render();
    }

    // Keep audio flowing between UI ticks, as a host would: the bench fades when the taps stop.
    void refreshVisuals() override {
        if (!engine_)
            return;
        std::array<float, 256> l{}, r{};
        vl::Transport tr{};
        for (int i = 0; i < 3; ++i)
            engine_->process(params_, tr, l.data(), r.data(), static_cast<int>(l.size()));
        vis_ = engine_->telemetry();
    }

    const vl::StageScope* stageScope() const override { return engine_ ? &engine_->stageScope() : nullptr; }
    double sampleRate() const override { return 48000.0; }

    float get(vl::ParamId id) const override { return params_[id]; }
    void begin(vl::ParamId) override { ++open_; }
    void set(vl::ParamId id, float real) override { params_[id] = vl::clampToRange(vl::spec(id), real); }
    void end(vl::ParamId) override { --open_; }
    int openGestures() const { return open_; }
    void setParamLive(vl::ParamId id, float real) { params_[id] = vl::clampToRange(vl::spec(id), real); }
    void note(bool on) {
        if (!engine_)
            return;
        if (on) {
            engine_->noteOn(39, 0.9f);
            engine_->noteOn(51, 0.85f);
        } else {
            engine_->allNotesOff();
        }
    }
    const vl::TelemetrySnapshot& visuals() override { return vis_; }
    std::string presetName() const override { return name_; }
    std::vector<vl::ui::PresetInfo> presets() const override {
        std::vector<vl::ui::PresetInfo> out;
        for (const auto& p : bank_)
            out.push_back({p.name, p.category});
        if (out.empty())
            out.push_back({name_, "Leads"});
        return out;
    }
    bool presetParams(int index, vl::Params& out) const override {
        if (index < 0 || index >= static_cast<int>(bank_.size()))
            return false;
        out = bank_[static_cast<std::size_t>(index)].params;
        return true;
    }
    // Loads every preset beside the given one, so the library has a real bank to show.
    void loadBank(const std::string& presetPath) {
        namespace fs = std::filesystem;
        std::vector<fs::path> files;
        auto dir = fs::path(presetPath).parent_path();
        if (dir.empty())
            dir = ".";
        std::error_code ec;
        for (const auto& entry : fs::directory_iterator(dir, ec)) {
            if (entry.path().extension() == ".json")
                files.push_back(entry.path());
        }
        std::sort(files.begin(), files.end());
        for (const auto& file : files) {
            std::ifstream f(file);
            std::ostringstream ss;
            ss << f.rdbuf();
            if (auto p = vl::parsePreset(ss.str()))
                bank_.push_back(*p);
        }
    }
    void loadPreset(int index) override {
        if (index < 0 || index >= static_cast<int>(bank_.size()))
            return;
        const auto& p = bank_[static_cast<std::size_t>(index)];
        params_ = p.params;
        curves_ = p.curves;
        name_ = p.name;
        macroNames_ = p.macroNames;
        matrix_ = p.modMatrix;
        if (engine_)
            engine_->setCustomLfoCurves(curves_);
    }
    void stepPreset(int) override {}
    void savePreset() override {}

    hba::dsp::Curve customLfoCurve(int lane) const override {
        return curves_[static_cast<std::size_t>(std::clamp(lane, 0, vl::kLfoLaneCount - 1))];
    }

    void setCustomLfoCurve(int lane, const hba::dsp::Curve& curve) override {
        curves_[static_cast<std::size_t>(std::clamp(lane, 0, vl::kLfoLaneCount - 1))] = curve;
        if (engine_)
            engine_->setCustomLfoCurves(curves_);
    }

    std::string macroName(int k) const override {
        return k >= 0 && k < vl::kMacroCount ? macroNames_[static_cast<std::size_t>(k)] : std::string();
    }
    void setMacroName(int k, const std::string& name) override {
        if (k >= 0 && k < vl::kMacroCount)
            macroNames_[static_cast<std::size_t>(k)] = name;
    }
    std::vector<std::string> favourites() const override { return favourites_; }
    bool setFavourites(const std::vector<std::string>& names) override {
        favourites_ = names;
        return true;
    }

    std::vector<vl::CurveShape> userCurves() const override { return shapes_; }
    bool setUserCurves(const std::vector<vl::CurveShape>& shapes) override {
        shapes_ = shapes;
        return true;
    }

    // The matrix is held here only so its editor can be exercised; the snapshot engine ignores it.
    vl::ModSlot modSlot(int index) const override {
        return matrix_[static_cast<std::size_t>(std::clamp(index, 0, vl::kModSlotCount - 1))];
    }
    void setModSlot(int index, const vl::ModSlot& slot) override {
        if (index >= 0 && index < vl::kModSlotCount)
            matrix_[static_cast<std::size_t>(index)] = slot;
    }

  private:
    vl::Params params_{};
    vl::ModMatrix matrix_ = vl::defaultModMatrix();
    std::vector<vl::CurveShape> shapes_;
    vl::MacroNames macroNames_{};
    std::vector<std::string> favourites_;
    vl::LfoCurves curves_ = vl::defaultLfoCurves();
    vl::TelemetrySnapshot vis_{};
    std::unique_ptr<vl::Engine> engine_;
    bool silent_ = false;
    int open_ = 0;
    std::vector<vl::Preset> bank_;
    std::string name_ = "HyperSaw Cathedral";
};
} // namespace

// Script mode: vl-ui-snapshot --script <file> [preset.json]
//   focus F [TAB] | move X Y | down X Y | drag X Y | up X Y | dbl X Y | wheel X Y D | shift 0|1
//   alt 0|1 | right 0|1
//   tick N | param KEY VALUE | print KEY | note on|off | shot FILE        (X, Y in 1280x800 design pixels)
int runScript(const std::string& scriptPath, SnapshotModel& model) {
    using P = vl::ui::Editor::Pointer;
    vl::ui::Editor editor(model, [] {});
    editor.openOffscreen();
    editor.advance(30);
    std::ifstream in(scriptPath);
    std::string line;
    bool shift = false, alt = false, right = false;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string cmd;
        if (!(ls >> cmd) || cmd[0] == '#')
            continue;
        float x = 0.0f, y = 0.0f, d = 0.0f;
        if (cmd == "focus") {
            int f = 1, t = 0;
            ls >> f >> t;
            editor.setFocus(f, t);
        } else if (cmd == "type") { // the rest of the line, into the field on show
            std::string rest;
            std::getline(ls, rest);
            if (!rest.empty() && rest.front() == ' ')
                rest.erase(0, 1);
            if (!editor.typeText(rest))
                std::cerr << "type: no text field is showing\n";
        } else if (cmd == "alt" || cmd == "right") {
            int v = 0;
            ls >> v;
            (cmd == "alt" ? alt : right) = v != 0;
            editor.setPointerState(alt, right);
        } else if (cmd == "shift") {
            int v = 0;
            ls >> v;
            shift = v != 0;
        } else if (cmd == "move" && ls >> x >> y) {
            editor.pointer(P::move, x, y, shift);
        } else if (cmd == "down" && ls >> x >> y) {
            editor.pointer(P::move, x, y, shift);
            editor.pointer(P::down, x, y, shift);
        } else if (cmd == "drag" && ls >> x >> y) {
            editor.pointer(P::drag, x, y, shift);
        } else if (cmd == "up" && ls >> x >> y) {
            editor.pointer(P::up, x, y, shift);
        } else if (cmd == "dbl" && ls >> x >> y) {
            editor.pointer(P::doubleClick, x, y, shift);
            editor.pointer(P::up, x, y, shift);
        } else if (cmd == "wheel" && ls >> x >> y >> d) {
            editor.pointer(P::wheel, x, y, shift, d);
        } else if (cmd == "tick") {
            int n = 1;
            ls >> n;
            editor.advance(n);
        } else if (cmd == "time") { // mean cost of a ticked and drawn frame
            int n = 120;
            ls >> n;
            std::printf("frame = %.2f ms over %d frames\n", editor.measureFrame(n), n);
        } else if (cmd == "param") {
            std::string key;
            float v = 0.0f;
            ls >> key >> v;
            if (auto id = vl::findParam(key))
                model.setParamLive(*id, v);
        } else if (cmd == "print") {
            std::string key;
            ls >> key;
            if (auto id = vl::findParam(key))
                std::cout << key << " = " << model.get(*id) << "  (gestures open: " << model.openGestures() << ")\n";
        } else if (cmd == "note") {
            std::string state;
            ls >> state;
            model.note(state == "on");
        } else if (cmd == "wait") { // real milliseconds, for background work such as fingerprints
            int ms = 0;
            ls >> ms;
            std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        } else if (cmd == "shot") {
            std::string file;
            ls >> file;
            editor.capture(file);
        }
    }
    std::cout << "gestures open at end: " << model.openGestures() << "\n";
    return model.openGestures() == 0 ? 0 : 2;
}

// vl-ui-snapshot <out.png> [preset.json] [focus 0..6] [tab] [route 0..3] [satPost 0|1] [silent 0|1] [width height]
int main(int argc, char** argv) {
    const std::string out = argc > 1 ? argv[1] : "valence-snapshot.png";
    SnapshotModel model;
    if (out == "--script" && argc > 2) {
        if (argc > 3)
            model.loadPresetFile(argv[3]);
        if (argc > 3)
            model.loadBank(argv[3]);
        return runScript(argv[2], model);
    }
    if (argc > 2 && std::string(argv[2]) != "-")
        model.loadPresetFile(argv[2]);
    if (argc > 2 && std::string(argv[2]) != "-")
        model.loadBank(argv[2]);
    if (argc > 5)
        model.setParam(vl::ParamId::filterRouting, static_cast<float>(std::atoi(argv[5])));
    if (argc > 6)
        model.setParam(vl::ParamId::satPost, static_cast<float>(std::atoi(argv[6])));
    if (argc > 7 && std::atoi(argv[7]) != 0)
        model.setSilent(true);
    vl::ui::Editor editor(model, [] {});
    if (argc > 3)
        editor.setFocus(std::atoi(argv[3]), argc > 4 ? std::atoi(argv[4]) : 0);
    const int width = argc > 8 ? std::atoi(argv[8]) : vl::ui::kDefaultWidth;
    const int height = argc > 9 ? std::atoi(argv[9]) : vl::ui::kDefaultHeight;
    editor.renderToPng(out, width, height);
    std::cout << "Saved " << out << "\n";
    return 0;
}
