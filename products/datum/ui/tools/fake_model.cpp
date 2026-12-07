// SPDX-License-Identifier: AGPL-3.0-or-later
#include "fake_model.h"

#include "dt/kick.h"

#include <hba/core/hash.h>
#include <hba/kit/library.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace dt::ui {

namespace {
constexpr double kRate = 48000.0;
constexpr int kFrame = 800; // a 60 Hz frame of audio
constexpr double kBassHz = 49.0;
constexpr double kBassLevel = 0.3;

std::string readFile(const std::string& path) {
    std::ifstream in(path);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

int qualityFactor(const Params& p) { return kQualityFactors[static_cast<std::size_t>(p.choice(ParamId::quality))]; }
} // namespace

FakeModel::FakeModel() : left_(kFrame), right_(kFrame), scLeft_(kFrame), scRight_(kFrame) {
    // What the processor keeps: an on-render step in the session, and a steady CPU figure.
    renderQuality = [this] { return renderStep_; };
    setRenderQuality = [this](int step) { renderStep_ = step; };
    cpuLoad = [] { return 0.064f; };
    engine_.prepare(kRate, kFrame, qualityFactor(params_));
    strike();
    for (int i = 0; i < 14; ++i) // past the scope's 180 ms window, so the stage and Sub-Link have a hit to show
        refreshVisuals();
}

void FakeModel::set(ParamId id, float real) {
    const int quality = qualityFactor(params_);
    params_.set(id, real);
    if (qualityFactor(params_) != quality) // as the plugin does: Quality re-prepares the engine
        engine_.prepare(kRate, kFrame, qualityFactor(params_));
}

void FakeModel::refreshVisuals() {
    for (int i = 0; i < kFrame; ++i) {
        const auto s = static_cast<float>(kBassLevel * std::sin(bassPhase_));
        scLeft_[static_cast<std::size_t>(i)] = s;
        scRight_[static_cast<std::size_t>(i)] = s;
        bassPhase_ = std::fmod(bassPhase_ + 2.0 * dt::kick::kPi * kBassHz / kRate, 2.0 * dt::kick::kPi);
    }
    engine_.setPatch(patch_);
    Transport transport;
    engine_.process(params_, transport, left_.data(), right_.data(), kFrame, scLeft_.data(), scRight_.data());
    visuals_ = engine_.telemetry();
    // The hit picture, rendered when what it depends on changed (the plugin does this on a worker thread).
    const auto key = hitKey(params_, patch_, kRate, 0);
    if (!picture_ || picture_->key != key)
        picture_ = renderHit(params_, patch_, nullptr, kRate, key);
}

void FakeModel::triggerAudition(int slot, float velocity) {
    engine_.setPatch(patch_);
    engine_.triggerSlot(slot < 0 ? params_.choice(ParamId::activeSlot) : slot, velocity);
}

void FakeModel::matchSubLinkPhase() {
    if (!visuals_.scActive)
        return;
    const float deg = Engine::solveSubLinkPhase(params_, patch_, visuals_.scScope, visuals_.scopeHit);
    begin(ParamId::startPhase);
    set(ParamId::startPhase, deg);
    end(ParamId::startPhase);
}

// The preset's hit rendered from its onset (the bounce's chain) and measured from its start.
bool FakeModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    if (index < 0 || index >= static_cast<int>(bank_.size()))
        return false;
    const Preset preset = bank_[static_cast<std::size_t>(index)];
    key = hba::core::Fnv1a{}.add(serializePreset(preset)).value();
    job = [preset] {
        std::vector<float> left, right;
        Engine::renderOffline(preset.params, preset.patch(), nullptr, kRate, 172.0, false,
                              preset.params.choice(ParamId::activeSlot), left, right, {}, 0.1, kFullVelocity);
        return hba::kit::measurePrint(left, right, kRate, hba::kit::PrintFrom::start);
    };
    return true;
}

std::vector<PresetInfo> FakeModel::presets() const {
    std::vector<PresetInfo> out;
    for (const auto& p : bank_)
        out.push_back({p.name, p.category});
    return out;
}

void FakeModel::load(const Preset& preset) {
    const int quality = qualityFactor(params_);
    params_ = preset.params;
    params_[ParamId::quality] = static_cast<float>(std::find(kQualityFactors.begin(), kQualityFactors.end(), quality) -
                                                   kQualityFactors.begin());
    patch_ = preset.patch();
    names_ = preset.macroNames;
    name_ = preset.name;
}

bool FakeModel::loadFile(const std::string& path) {
    const auto parsed = parsePreset(readFile(path));
    if (!parsed)
        return false;
    load(*parsed);
    strike();
    for (int i = 0; i < 14; ++i)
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
        if (auto parsed = parsePreset(readFile(file.string())))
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

} // namespace dt::ui
