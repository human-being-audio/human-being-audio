// SPDX-License-Identifier: AGPL-3.0-or-later
#include "fake_model.h"

#include <hba/kit/library.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace tg::ui {

namespace {
constexpr double kRate = 48000.0;
constexpr int kFrame = 800; // a 60 Hz frame of audio
constexpr double kBpm = 172.0;

std::string readFile(const std::string& path) {
    std::ifstream in(path);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}
} // namespace

FakeModel::FakeModel() : engine_(std::make_unique<Engine>()), left_(kFrame), right_(kFrame) {
    // What the processor keeps: an on-render step in the session, and a steady CPU figure.
    renderQuality = [this] { return renderStep_; };
    setRenderQuality = [this](int step) { renderStep_ = step; };
    cpuLoad = [] { return 0.064f; };
    engine_->prepare(kRate, kFrame, 4);
    refreshVisuals();
}

void FakeModel::set(ParamId id, float real) { params_.set(id, clampValue(specOf(id), real)); }

void FakeModel::refreshVisuals() {
    engine_->setSceneMatrix(matrix_);
    engine_->setModCurves(curves_);
    engine_->setRoutes(routes_);
    const Transport transport{kBpm, ppq_, true};
    engine_->process(params_, transport, left_.data(), right_.data(), kFrame, nullptr);
    ppq_ += kBpm / 60.0 * kFrame / kRate;
    visuals_ = engine_->telemetry();
    invalidateRest();
}

void FakeModel::note(bool on) {
    if (on == gate_)
        return;
    gate_ = on;
    if (on)
        engine_->noteOn(note_, 0.9f);
    else
        engine_->noteOff(note_);
}

void FakeModel::setAudition(bool active) {
    if (active == auditioning_)
        return;
    auditioning_ = active;
    if (active)
        engine_->noteOn(note_, 0.9f);
    else
        engine_->noteOff(note_);
}

void FakeModel::optimizeVoiceLeading() {
    tg::optimizeVoiceLeading(matrix_, get(ParamId::anchorSub) >= 0.5f);
    matrix_.isCustom = true;
}

void FakeModel::resetSceneMatrix() {
    matrix_ = matrixForPack(static_cast<int>(std::lround(get(ParamId::voicingPack))));
}

bool FakeModel::captureHeldChord(int sceneIndex) {
    if (visuals_.heldNoteCount <= 0)
        return false;
    const int rootPc = static_cast<int>(std::lround(get(ParamId::rootKey)));
    const int lowestOct = std::max(1, (visuals_.heldNotes[0] / 12) - 1);
    return captureChordIntoScene(matrix_, sceneIndex, visuals_.heldNotes.data(), visuals_.heldNoteCount,
                                 (lowestOct + 1) * 12 + rootPc, true, get(ParamId::anchorSub) >= 0.5f);
}

void FakeModel::jumpToScene(int sceneIndex) {
    const float morph = sceneMorph(sceneIndex);
    set(ParamId::morphAuto, 0.0f);
    set(ParamId::morph, morph);
}

bool FakeModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    if (index < 0 || index >= static_cast<int>(bank_.size()))
        return false;
    const PresetData preset = bank_[static_cast<std::size_t>(index)];
    key = std::hash<std::string>{}(preset.name) ^ static_cast<std::uint64_t>(index);
    job = [preset] { // half a second of F2 held, as the plugin measures it
        constexpr int kBlock = 256, kBlocks = 94;
        auto engine = std::make_unique<Engine>();
        engine->prepare(kRate, kBlock, 2);
        engine->setRoutes(preset.routes);
        engine->setModCurves(preset.curves);
        engine->setSceneMatrix(preset.matrix);
        engine->noteOn(41, 0.95f);
        std::vector<float> left(static_cast<std::size_t>(kBlock * kBlocks)), right(left.size());
        double ppq = 0.0;
        for (int b = 0; b < kBlocks; ++b) {
            const auto at = static_cast<std::size_t>(b * kBlock);
            engine->process(preset.params, Transport{kBpm, ppq, true}, left.data() + at, right.data() + at, kBlock,
                            nullptr);
            ppq += kBpm / 60.0 * kBlock / kRate;
        }
        return hba::kit::measurePrint(left, right, kRate);
    };
    return true;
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
    names_ = preset.macroNames;
    curves_ = preset.curves;
    matrix_ = preset.matrix;
    name_ = preset.name;
}

bool FakeModel::loadFile(const std::string& path) {
    const auto parsed = parsePresetJson(readFile(path));
    if (!parsed)
        return false;
    load(*parsed);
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

} // namespace tg::ui
