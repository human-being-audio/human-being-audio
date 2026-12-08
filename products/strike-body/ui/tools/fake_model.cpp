// SPDX-License-Identifier: AGPL-3.0-or-later
#include "fake_model.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace sb::ui {

namespace {
constexpr double kRate = 48000.0;
constexpr int kFrame = 800; // a 60 Hz frame of audio

float clampToSpec(ParamId id, float v) {
    const auto& s = spec(id);
    v = std::clamp(v, s.min, s.max);
    return s.kind == ParamKind::continuous ? v : std::round(v);
}

std::string readFile(const std::string& path) {
    std::ifstream in(path);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}
} // namespace

FakeModel::FakeModel() : left_(kFrame), right_(kFrame) {
    // What the processor keeps: an on-render step in the session, and a steady CPU figure.
    renderQuality = [this] { return renderStep_; };
    setRenderQuality = [this](int step) { renderStep_ = step; };
    cpuLoad = [] { return 0.064f; };
    engine_.prepare(kRate, kFrame, 4);
    engine_.process(params_, nullptr, nullptr, 0);
    strike();
    for (int i = 0; i < 3; ++i) // the hit's first 50 ms, so the stage has one to show
        refreshVisuals();
}

void FakeModel::set(ParamId id, float real) { params_[id] = clampToSpec(id, real); }

void FakeModel::refreshVisuals() {
    if (!anatomy_ || anatomy_->key != anatomyKey(params_, routes_, curves_, kRate))
        anatomy_ = renderAnatomy(params_, routes_, curves_, kRate);
    engine_.setRoutes(routes_);
    engine_.setCurves(curves_);
    engine_.process(params_, left_.data(), right_.data(), kFrame);
    visuals_ = engine_.telemetry();
}

void FakeModel::triggerAudition(Articulation art, float velocity) {
    engine_.setRoutes(routes_);
    engine_.setCurves(curves_);
    engine_.process(params_, nullptr, nullptr, 0);
    engine_.trigger(art, velocity);
}

void FakeModel::runAutoAlign() {
    const auto align = solveAutoAlign(params_, kRate);
    for (ParamId id :
         {ParamId::bodyPhase, ParamId::shellOffsetMs, ParamId::shellInvert, ParamId::wireOffsetMs, ParamId::wireInvert})
        begin(id);
    set(ParamId::bodyPhase, align.bodyPhaseDeg);
    set(ParamId::shellOffsetMs, align.shellOffsetMs);
    set(ParamId::shellInvert, align.shellInvert ? 1.0f : 0.0f);
    set(ParamId::wireOffsetMs, align.wireOffsetMs);
    set(ParamId::wireInvert, align.wireInvert ? 1.0f : 0.0f);
    for (ParamId id :
         {ParamId::bodyPhase, ParamId::shellOffsetMs, ParamId::shellInvert, ParamId::wireOffsetMs, ParamId::wireInvert})
        end(id);
}

void FakeModel::loadArchetype(Archetype kind) {
    params_ = makeArchetypeRecipe(kind).params;
    routes_ = defaultRoutes();
    names_ = defaultMacroNames();
    curves_ = defaultModCurves();
}

std::vector<PresetEntry> FakeModel::presets() const {
    std::vector<PresetEntry> out;
    for (const auto& p : bank_)
        out.push_back({p.name, p.category});
    return out;
}

void FakeModel::load(const PresetData& preset) {
    params_ = preset.params;
    routes_ = preset.routes;
    curves_ = preset.curves;
    names_ = preset.macroNames;
    name_ = preset.name;
}

bool FakeModel::loadFile(const std::string& path) {
    const auto parsed = parsePresetJson(readFile(path));
    if (!parsed)
        return false;
    load(*parsed);
    strike();
    for (int i = 0; i < 3; ++i)
        refreshVisuals();
    return true;
}

void FakeModel::loadBank(const std::string& presetPath) {
    bank_.clear();
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(std::filesystem::path(presetPath).parent_path()))
        if (entry.path().extension() == ".json")
            files.push_back(entry.path());
    std::sort(files.begin(), files.end());
    for (const auto& file : files)
        if (auto parsed = parsePresetJson(readFile(file.string())))
            bank_.push_back(std::move(*parsed));
}

void FakeModel::loadPreset(int index) {
    if (index >= 0 && index < static_cast<int>(bank_.size()))
        load(bank_[static_cast<std::size_t>(index)]);
}

void FakeModel::stepPreset(int delta) {
    if (bank_.empty())
        return;
    int at = 0;
    for (std::size_t i = 0; i < bank_.size(); ++i)
        if (bank_[i].name == name_)
            at = static_cast<int>(i);
    loadPreset((at + delta + static_cast<int>(bank_.size())) % static_cast<int>(bank_.size()));
}

} // namespace sb::ui
