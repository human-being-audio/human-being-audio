#include "fake_model.h"

#include "tf/feel.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace tf::ui {

namespace {
constexpr float kTwoPi = 6.2831853f;
}

FakeModel::FakeModel(double time) : time_(time) {
    // What the processor keeps: an on-render step in the session, and a steady CPU figure.
    renderQuality = [this] { return renderStep_; };
    setRenderQuality = [this](int step) { renderStep_ = step; };
    cpuLoad = [] { return 0.064f; };
    compute();
}

// A rough picture of what the engine produces, good enough to judge layout and movement by. The
// modulation is real: the modulators run on the harness's clock and the routes move the parameters.
void FakeModel::compute() {
    const auto t = static_cast<float>(time_);
    const double quarters = time_ * 174.0 / 60.0;
    ModSourceValues sources = restingSources(params_, 0.9, 29);
    auto& mod = visuals_.mod;
    for (int m = 0; m < kModCount; ++m) {
        const LaneClock clock{quarters, quarters, time_, time_};
        const auto send = modSend(params_, curves_, m, clock); // the engine keeps them running in silence
        sources[static_cast<std::size_t>(modulatorSource(m))] = send;
        mod.modValue[static_cast<std::size_t>(m)] = static_cast<float>(send);
        mod.modPhase[static_cast<std::size_t>(m)] = static_cast<float>(modPhase(params_, m, clock));
        // The time it plays and the clock it reads, as the engine reports them (routes aside).
        const auto time = modTime(params_, m);
        mod.modTime[static_cast<std::size_t>(m)] = time;
        mod.modClock[static_cast<std::size_t>(m)] = time.tempo() ? quarters : time_;
    }
    for (int s = 0; s < kModSourceCount; ++s)
        mod.source[static_cast<std::size_t>(s)] = static_cast<float>(sources[static_cast<std::size_t>(s)]);
    for (int i = 0; i < kModSlotCount; ++i) {
        const auto& r = routes_[static_cast<std::size_t>(i)];
        mod.route[static_cast<std::size_t>(i)] = static_cast<float>(routeSend(r, sources)); // as the engine sends it
    }
    const Params played = modulated(params_, routes_, sources);
    for (int p = 0; p < kParamCount; ++p)
        mod.effective[static_cast<std::size_t>(p)] = played.values[static_cast<std::size_t>(p)];

    const float coupling = played[ParamId::coupling];
    const float drive = played[ParamId::drive] * (0.4f + played[ParamId::warp]);
    const float morphX = played[ParamId::morphX];
    const float morphY = played[ParamId::morphY];
    const float beatPhase = kTwoPi * 0.18f * t;
    for (int i = 0; i < Visuals::kScopePoints; ++i) {
        const float phase = kTwoPi * 2.0f * static_cast<float>(i) / Visuals::kScopePoints;
        const float master = std::sin(phase);
        const float a = std::sin(phase + beatPhase + feel::pmIndex(played[ParamId::aPm], coupling) * master);
        const float b =
            std::sin(phase - beatPhase + kTwoPi * 0.5f + feel::pmIndex(played[ParamId::bPm], coupling) * master);
        const float talk = std::sin(phase * (2.0f + 5.0f * morphX)) * (0.12f + 0.25f * morphY) * played[ParamId::tract];
        const float body =
            std::tanh((1.0f + 2.4f * drive) * (0.55f * (a + b) + talk + 0.55f * played[ParamId::subLevel] * master));
        const float sub = played[ParamId::subLevel] * master;
        visuals_.scopeMaster[static_cast<std::size_t>(i)] = master;
        visuals_.scopeSub[static_cast<std::size_t>(i)] = sub;
        visuals_.scopeGrowl[static_cast<std::size_t>(i)] = 0.65f * played[ParamId::growlLevel] * body;
        visuals_.scopeOut[static_cast<std::size_t>(i)] = 0.85f * body;
    }
    const float width = played[ParamId::width];
    for (int i = 0; i < Visuals::kGonioPoints; ++i) {
        const float phase = kTwoPi * 3.0f * static_cast<float>(i) / Visuals::kGonioPoints;
        const float mid = 0.6f * std::sin(phase);
        const float side = 0.35f * width * std::sin(phase * 2.7f + 1.0f);
        visuals_.gonioLeft[static_cast<std::size_t>(i)] = gate_ ? mid + side : 0.0f;
        visuals_.gonioRight[static_cast<std::size_t>(i)] = gate_ ? mid - side : 0.0f;
    }
    visuals_.correlation = gate_ ? 1.0f - 0.9f * width : 0.0f;
    for (int i = 0; i < Visuals::kSpectrumBands; ++i) {
        const float position = static_cast<float>(i) / (Visuals::kSpectrumBands - 1);
        const float hz = 20.0f * std::pow(1000.0f, position);
        const float sub = -12.0f - 40.0f * std::abs(std::log2(hz / 43.65f));
        const float comb = 6.0f * std::sin(hz * 0.02f);
        const float growl = -22.0f - 14.0f * std::log2(std::max(hz, 120.0f) / 120.0f) * (1.2f - coupling) + comb;
        visuals_.spectrumDb[static_cast<std::size_t>(i)] = std::max({sub, hz > 100.0f ? growl : -90.0f, -90.0f});
    }
    visuals_.peakDbLeft = gate_ ? -3.2f : -100.0f;
    visuals_.peakDbRight = gate_ ? -3.1f : -100.0f;
    visuals_.gainReductionDb = gate_ ? 1.4f : 0.0f;
    visuals_.growlClipDb = gate_ ? 2.6f : 0.0f;
    // At rest Squash's make-up matches a loud band: the compression it undoes, plus its 1.5 dB lift.
    visuals_.squashMakeupDb =
        1.5f * played[ParamId::squash] - static_cast<float>(feel::squashGainDb(-12.0, played[ParamId::squash]));
    visuals_.hz = 43.65f;
    visuals_.note = gate_ ? 29 : -1;
    visuals_.gate = gate_;
}

std::vector<PresetInfo> FakeModel::presets() const {
    std::vector<PresetInfo> out;
    for (const auto& p : bank_)
        out.push_back({p.name, p.category});
    return out;
}

bool FakeModel::presetParams(int index, Params& out) const {
    if (index < 0 || index >= static_cast<int>(bank_.size()))
        return false;
    out = bank_[static_cast<std::size_t>(index)].params;
    return true;
}

void FakeModel::load(const Preset& preset) {
    params_ = preset.params;
    routes_ = preset.routes;
    curves_ = preset.curves;
    macroNames_ = preset.macroNames;
    name_ = preset.name;
    compute();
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
        at = bank_[i].name == name_ ? static_cast<int>(i) : at;
    const int n = static_cast<int>(bank_.size());
    loadPreset(((at + delta) % n + n) % n);
}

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
    namespace fs = std::filesystem;
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(fs::path(presetPath).parent_path()))
        if (entry.path().extension() == ".json")
            files.push_back(entry.path());
    std::sort(files.begin(), files.end());
    bank_.clear();
    for (const auto& f : files) {
        std::ifstream in(f);
        std::stringstream ss;
        ss << in.rdbuf();
        if (auto preset = parsePreset(ss.str()))
            bank_.push_back(std::move(*preset));
    }
    std::stable_sort(bank_.begin(), bank_.end(),
                     [](const Preset& a, const Preset& b) { return a.category < b.category; });
}

} // namespace tf::ui
