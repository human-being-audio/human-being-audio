// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "fake_model.h"

#include "st/ui/preset_print.h"

#include <hba/core/preset_order.h>
#include <hba/core/test_signals.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

namespace st::ui {

namespace {
constexpr double kRate = 48000.0;
constexpr int kFrame = 800; // a 60 Hz frame of audio
constexpr double kBpm = 172.0;
constexpr int kNote = 41; // F2, held while playing

std::string readFile(const std::string& path) {
    std::ifstream in(path);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

} // namespace

FakeModel::FakeModel()
    : engine_(std::make_unique<Engine>()),
      material_(hba::core::testSignal(hba::core::TestSource::mix, 8 * 48000, kRate, kBpm)), left_(kFrame),
      right_(kFrame) {
    engine_->prepare(kRate);
    refreshVisuals();
}

void FakeModel::refreshVisuals() {
    engine_->setModCurves(curves_);
    engine_->setRoutes(routes_);
    const std::size_t frames = material_.size() / 2;
    for (int i = 0; i < kFrame; ++i) {
        const std::size_t at = (cursor_ + static_cast<std::size_t>(i)) % frames;
        left_[static_cast<std::size_t>(i)] = playing_ ? material_[at * 2] : 0.0f;
        right_[static_cast<std::size_t>(i)] = playing_ ? material_[at * 2 + 1] : 0.0f;
    }
    if (playing_)
        cursor_ = (cursor_ + kFrame) % frames;
    const Transport transport{kBpm, ppq_, playing_};
    engine_->process(params_, transport, left_.data(), right_.data(), kFrame);
    if (playing_)
        ppq_ += kBpm / 60.0 * kFrame / kRate;
    visuals_.take(engine_->telemetry(), static_cast<float>(kFrame / kRate));
    invalidateRest();
}

void FakeModel::play(bool on) {
    if (on == playing_)
        return;
    playing_ = on;
    if (on)
        engine_->noteOn(kNote, 0.8f);
    else
        engine_->noteOff(kNote);
}

bool FakeModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    if (index < 0 || index >= static_cast<int>(bank_.size()))
        return false;
    return presetPrintJob(bank_[static_cast<std::size_t>(index)], key, job);
}

std::vector<PresetInfo> FakeModel::presets() const {
    std::vector<PresetInfo> out;
    for (const auto& p : bank_)
        out.push_back({p.name, p.category});
    return out;
}

void FakeModel::load(const Preset& preset) {
    params_ = preset.params;
    routes_ = preset.routes;
    names_ = preset.macroNames;
    curves_ = preset.curves;
    name_ = preset.name;
}

bool FakeModel::loadFile(const std::string& path) {
    const auto parsed = parsePreset(readFile(path));
    if (!parsed)
        return false;
    load(*parsed);
    for (int i = 0; i < 3; ++i)
        refreshVisuals();
    return true;
}

void FakeModel::loadBank(const std::string& presetPath) {
    bank_ = hba::core::snapshotBank<hba::core::InitFirst>(presetPath, parsePreset);
}

void FakeModel::loadPreset(int index) {
    if (index >= 0 && index < static_cast<int>(bank_.size()))
        load(bank_[static_cast<std::size_t>(index)]);
}

void FakeModel::stepPreset(int delta) { loadPreset(hba::core::stepPresetIndex(bank_, name_, delta)); }

} // namespace st::ui
