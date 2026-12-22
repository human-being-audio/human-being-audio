// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "fake_model.h"

#include "ln/dsp_law.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

namespace ln::ui {

namespace {
constexpr float kTwoPi = 6.2831853f;
constexpr int kRenderFrames = 24; // about as long as a print takes
} // namespace

FakeModel::FakeModel(double time) : time_(time) {
    // What the processor keeps: an on-render step and MPE in the session, and a steady CPU figure.
    renderQuality = [this] { return renderStep_; };
    setRenderQuality = [this](int step) { renderStep_ = step; };
    mpe = [this] { return mpe_; };
    setMpe = [this](bool on) { mpe_ = on; };
    cpuLoad = [] { return 0.064f; };
    triggerPrint(false);
    rendering_ = 0;
    remakeDone();
}

void FakeModel::remake(std::size_t from) {
    ++printRevision_;
    rendering_ = kRenderFrames;
    tiles_.resize(prints_.size());
    for (std::size_t k = from; k < prints_.size(); ++k) {
        auto& tile = tiles_[k];
        const auto& recipe = prints_[k].recipe;
        const int gen = static_cast<int>(k) + 2;
        const auto length = printLength(recipe.value_or(PrintRecipe{}));
        tile.generation = gen;
        tile.label = recipe ? ln::printLabel(gen, prints_.front().recipe.value_or(PrintRecipe{}).root, recipe->params)
                            : "LOADED \xc2\xb7 F1";
        tile.samples = length.samples;
        tile.sampleRate = length.sampleRate;
        tile.opens = recipe.has_value();
        tile.rendering = recipe.has_value();
        const float g = static_cast<float>(gen), drive = recipe ? recipe->params[ParamId::drive] : 0.2f;
        for (int i = 0; i < PrintBuffer::kWaveformPoints; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(PrintBuffer::kWaveformPoints - 1);
            const float env = std::sin(3.14159265f * u);
            const float mod = 0.55f + 0.35f * std::sin(u * kTwoPi * (2.5f + 0.8f * g) + 0.6f * g + 4.0f * drive) +
                              0.16f * std::cos(u * kTwoPi * (7.0f + g));
            tile.peaks[static_cast<std::size_t>(i)] =
                std::clamp(0.18f + 0.78f * std::abs(mod) * (0.45f + 0.55f * env), 0.08f, 0.96f);
        }
    }
}

void FakeModel::remakeDone() {
    ++printRevision_;
    for (auto& tile : tiles_)
        tile.rendering = false;
}

void FakeModel::triggerPrint(bool stackGeneration) {
    if (!stackGeneration)
        prints_.clear();
    prints_.push_back({PrintRecipe{live_, 48000.0, 172.0, soundingMidiFor(29, live_.params)}});
    setOpenPrint(0);
    remake(prints_.size() - 1);
}

void FakeModel::stepBackPrint() {
    if (canStepBackPrint())
        prints_.pop_back();
    setOpenPrint(0);
    remake(prints_.size());
}

void FakeModel::clearPrint() {
    prints_.clear();
    setOpenPrint(0);
    remake();
    rendering_ = 0;
}

void FakeModel::loadAudioFile() {
    prints_.assign(1, {});
    setOpenPrint(0);
    remake();
}

void FakeModel::setOpenPrint(int generation) {
    const auto k = static_cast<std::size_t>(generation - 2);
    if (generation > 0 && (generation < 2 || k >= prints_.size() || !prints_[k].recipe))
        return;
    open_ = generation;
    solo_ = solo_ && open_ > 0;
    ++printRevision_;
}

std::string FakeModel::printLabel() const {
    if (tiles_.empty())
        return "GEN 1 LIVE";
    const auto* read = printRead();
    return read != nullptr ? read->label : tiles_.front().label;
}

std::array<float, PrintBuffer::kWaveformPoints> FakeModel::printPeaks() const {
    if (tiles_.empty())
        return {};
    const auto* read = printRead();
    return read != nullptr ? read->peaks : tiles_.front().peaks;
}

void FakeModel::compute() {
    if (rendering_ > 0 && --rendering_ == 0)
        remakeDone();
    const auto t = static_cast<float>(time_);
    const double quarters = time_ * 172.0 / 60.0;
    const LaneClock clock{quarters, quarters, time_, time_};
    const Patch& patch = solo_ ? edited() : live_;
    visuals_.mod = modulationAt(patch.params, patch.routes, patch.curves, clock, 0.92, 29);
    Params played;
    played.values = visuals_.mod.effective;

    for (int v = 0; v < 7; ++v)
        visuals_.voicePhases[static_cast<std::size_t>(v)] =
            std::fmod(0.14f * static_cast<float>(v) + t * (0.45f + 0.08f * static_cast<float>(v)), 1.0f);

    const float subLvl = played[ParamId::subLevel];
    const float drive = played[ParamId::drive];
    for (int i = 0; i < Visuals::kScopePoints; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(Visuals::kScopePoints - 1);
        const float ph = kTwoPi * 2.0f * u;
        const float sub = std::sin(ph) * subLvl * 0.55f;
        const float reese = std::tanh((0.6f * std::sin(ph * 2.0f + t * 2.2f) + 0.4f * std::sin(ph * 5.0f - t * 1.4f)) *
                                      (1.2f + 3.2f * drive)) *
                            0.42f;
        visuals_.scope[static_cast<std::size_t>(i)] = gate_ ? std::clamp(sub + reese, -0.95f, 0.95f) : 0.0f;
    }

    const float width = played[ParamId::width];
    for (int i = 0; i < Visuals::kGonioPoints; ++i) {
        const float ph = kTwoPi * 3.0f * static_cast<float>(i) / Visuals::kGonioPoints;
        const float mid = 0.58f * std::sin(ph);
        const float side = 0.36f * width * std::sin(ph * 2.3f + 0.8f);
        visuals_.gonioLeft[static_cast<std::size_t>(i)] = gate_ ? mid + side : 0.0f;
        visuals_.gonioRight[static_cast<std::size_t>(i)] = gate_ ? mid - side : 0.0f;
    }
    visuals_.correlation = gate_ ? (0.95f - 0.65f * width) : 0.0f;

    const float f1 = played[ParamId::filt1Hz];
    for (int i = 0; i < Visuals::kSpectrumBands; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(Visuals::kSpectrumBands - 1);
        const float hz = 20.0f * std::pow(1000.0f, u);
        const float sub = -10.0f - 38.0f * std::abs(std::log2(hz / 43.65f));
        const float body = -18.0f - 12.0f * std::max(0.0f, std::log2(hz / std::max(f1, 80.0f)));
        visuals_.spectrumDb[static_cast<std::size_t>(i)] = gate_ ? std::max({sub, body, -88.0f}) : -100.0f;
    }

    visuals_.peakDbLeft = gate_ ? -2.8f : -100.0f;
    visuals_.peakDbRight = gate_ ? -2.7f : -100.0f;
    visuals_.rms = gate_ ? 0.54f : 0.0f;
    visuals_.subPeak = gate_ ? 0.62f * subLvl : 0.0f;
    visuals_.gainReductionDb = gate_ ? -1.2f : 0.0f;
    visuals_.note = gate_ ? 29 : -1;
    visuals_.hz = 43.6535f;
    visuals_.gate = gate_;
    visuals_.padActive = live_.params.on(ParamId::padTouch) || live_.params.on(ParamId::padHold);
    visuals_.bpm = 172.0;
    visuals_.sampleRate = 48000.0;
    visuals_.oversampling = 4;

    const bool hasPrint = !tiles_.empty();
    visuals_.hasPrint = hasPrint;
    visuals_.generation = hasPrint ? tiles_.back().generation : 0;
    visuals_.printRootMidi = hasPrint ? prints_.front().recipe.value_or(PrintRecipe{}).root : kDefaultPrintRoot;
    visuals_.activeGrainCount = 0;
    const auto* read = printRead();
    law::StrataRegion region;
    if (read != nullptr)
        region = law::strataRegion(played, read->samples, read->sampleRate, visuals_.bpm);
    const float crossed = region.end - region.start;
    visuals_.loopStartNorm = region.start;
    visuals_.loopEndNorm = region.end;
    if (played.choice(ParamId::strataDir) == static_cast<int>(StrataDir::freeze) && read != nullptr) {
        const auto gSec = static_cast<float>(
            law::grainDurationSec(played[ParamId::grainLen], played.on(ParamId::grainSync), visuals_.bpm));
        const float refFrac = gSec / static_cast<float>(read->samples / read->sampleRate);
        const float scanned = std::max(0.0f, crossed - refFrac), stretch = played[ParamId::grainStretch];
        const float crossing = scanned > 1.0e-4f ? t * stretch / 2.8f / scanned : 0.0f;
        visuals_.playheadNorm = region.start + (gate_ ? (crossing - std::floor(crossing)) * scanned : 0.0f);
        if (gate_ && played[ParamId::genMix] > 1.0e-4f) {
            const float ovl = std::clamp(played[ParamId::grainOverlap], 0.25f, 8.0f);
            const float shape = std::clamp(played[ParamId::grainShape], 0.0f, 1.0f);
            const float spray = std::clamp(played[ParamId::grainSpray], 0.0f, 1.0f);
            const float rev = std::clamp(played[ParamId::grainReverse], 0.0f, 1.0f);
            const float spread = std::clamp(played[ParamId::grainSpread], 0.0f, 1.0f);
            const int nGrains = std::clamp(static_cast<int>(std::ceil(ovl)), 1, TelemetrySnapshot::kMaxVisualGrains);
            for (int gi = 0; gi < nGrains; ++gi) {
                const float ph =
                    std::fmod(t / std::max(0.02f, gSec) + static_cast<float>(gi) / static_cast<float>(nGrains), 1.0f);
                const float env = static_cast<float>(law::grainWindow(ph, shape));
                const float side = (gi & 1) ? 1.0f : -1.0f;
                const float weyl = std::fmod(static_cast<float>(gi + 1) * 0.61803399f, 1.0f);
                const bool isRev = rev >= 0.999f || (rev > 0.01f && weyl < rev);
                const float sprayOff = (weyl - 0.5f) * 2.0f * spray * spray * 0.28f;
                const float dir = isRev ? -1.0f : 1.0f;
                auto& gv = visuals_.grains[static_cast<std::size_t>(gi)];
                gv.posNorm = std::clamp(visuals_.playheadNorm + sprayOff + dir * ph * refFrac, 0.0f, 1.0f);
                gv.env = env;
                gv.pan = side * (0.45f + 0.55f * weyl) * spread;
                gv.dir = dir;
            }
            visuals_.activeGrainCount = nGrains;
        }
    } else if (gate_) {
        visuals_.playheadNorm = region.start + std::fmod(t * 0.28f, 1.0f) * crossed;
    } else {
        visuals_.playheadNorm = std::clamp(visuals_.playheadNorm, region.start, region.end);
    }
    if (open_ > 0 && !solo_)
        showOpenPrint(visuals_, *prints_[static_cast<std::size_t>(open_ - 2)].recipe, visuals_.printRootMidi);
}

std::vector<PresetInfo> FakeModel::presets() const {
    std::vector<PresetInfo> out;
    for (const auto& p : bank_)
        out.push_back({p.name, p.category});
    return out;
}

void FakeModel::load(const Preset& preset) {
    live_ = preset;
    name_ = preset.name;
    prints_.clear();
    for (const auto& recipe : printRecipes(preset, 48000.0, 172.0))
        prints_.push_back({recipe});
    setOpenPrint(0);
    remake();
    rendering_ = 0;
    remakeDone();
    compute();
}

void FakeModel::loadPreset(int index) {
    if (index >= 0 && index < static_cast<int>(bank_.size()))
        load(bank_[static_cast<std::size_t>(index)]);
}

void FakeModel::stepPreset(int delta) { loadPreset(hba::core::stepPresetIndex(bank_, name_, delta)); }

bool FakeModel::loadFile(const std::string& path) {
    std::ifstream in(path);
    std::stringstream ss;
    ss << in.rdbuf();
    auto preset = parsePreset(ss.str());
    if (!preset)
        return false;
    load(*preset);
    return true;
}

void FakeModel::loadBank(const std::string& presetPath) {
    bank_ = hba::core::snapshotBank<FactoryOrder>(presetPath, parsePreset);
}

} // namespace ln::ui
