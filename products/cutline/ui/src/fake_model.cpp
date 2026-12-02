// SPDX-License-Identifier: AGPL-3.0-or-later
#include "cl/ui/fake_model.h"

#include "cl/groove_json.h"
#include "cl/smf.h"

#include <hba/kit/library.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <tuple>

#ifndef CL_PATTERNS_DIR
#define CL_PATTERNS_DIR ""
#endif
#ifndef CL_FILLS_DIR
#define CL_FILLS_DIR ""
#endif

namespace cl::ui {

namespace {

constexpr double kSampleRate = 48000.0;
constexpr int kFrameSamples = 800; // one 60 Hz frame
constexpr int kBlock = 200;

std::string readFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// The factory library from the source folders (the plugin embeds the same files).
void loadLibrary(std::vector<LibraryPattern>& patterns, std::vector<LibraryFill>& fills) {
    namespace fs = std::filesystem;
    for (const char* dir : {CL_PATTERNS_DIR, CL_FILLS_DIR}) {
        std::error_code ec;
        if (std::string(dir).empty() || !fs::is_directory(dir, ec))
            continue;
        for (const auto& entry : fs::directory_iterator(dir, ec)) {
            if (entry.path().extension() != ".json")
                continue;
            const std::string json = readFile(entry.path().string());
            const std::string category = libraryCategory(json);
            std::string name;
            if (auto fill = parseFill(json, nullptr, &name); fill && !name.empty()) {
                fills.push_back({name, category.empty() ? "Fills" : category, *fill});
                continue;
            }
            if (auto pattern = parsePattern(json, nullptr, &name); pattern && !name.empty())
                patterns.push_back({name, category.empty() ? "Patterns" : category, *pattern});
        }
    }
    const auto byCategoryThenName = [](const auto& a, const auto& b) {
        return std::tie(a.category, a.name) < std::tie(b.category, b.name);
    };
    std::sort(patterns.begin(), patterns.end(), byCategoryThenName);
    std::sort(fills.begin(), fills.end(), byCategoryThenName);
}

} // namespace

FakeModel::FakeModel() : engine_(std::make_unique<Engine>()) {
    engine_->prepare(kSampleRate, kBlock);
    preset_.name = "Init";
    loadLibrary(patterns_, fills_);
    publish();
    history_.push_back(capture());
    other_ = history_.back();
    refreshVisuals();
}

FakeModel::~FakeModel() = default;

// ---- Parameters -------------------------------------------------------------------------------------------------

void FakeModel::begin(ParamId id) {
    if (curveOpen_) {
        curveOpen_ = false;
        commit();
    }
    ++open_[static_cast<std::size_t>(id)];
}

void FakeModel::beginJoined(ParamId id) { ++open_[static_cast<std::size_t>(id)]; }

void FakeModel::set(ParamId id, float real) {
    params_[id] = clampToRange(spec(id), real);
    if (id == ParamId::scene && !playing_)
        visuals_.activeScene = params_.choice(ParamId::scene);
}

void FakeModel::end(ParamId id) {
    auto& n = open_[static_cast<std::size_t>(id)];
    n = std::max(0, n - 1);
    if (n == 0 && !isPerformanceParam(id))
        commit();
}

void FakeModel::setParamLive(ParamId id, float value) { params_[id] = clampToRange(spec(id), value); }

// ---- Modulation -------------------------------------------------------------------------------------------------

ModRoute FakeModel::modRoute(int slot) const {
    return routes_[static_cast<std::size_t>(std::clamp(slot, 0, kModSlotCount - 1))];
}

void FakeModel::setModRoute(int slot, const ModRoute& route) {
    routes_[static_cast<std::size_t>(std::clamp(slot, 0, kModSlotCount - 1))] = route;
    publish();
    if (!matrixOpen_)
        commit();
}

void FakeModel::beginMatrixEdit() {
    if (curveOpen_) {
        curveOpen_ = false;
        commit();
    }
    matrixOpen_ = true;
}

void FakeModel::endMatrixEdit() {
    matrixOpen_ = false;
    commit();
}

Curve FakeModel::motionCurve(int motion) const {
    return curves_[static_cast<std::size_t>(std::clamp(motion, 0, kMotionCount - 1))];
}

void FakeModel::setMotionCurve(int motion, const Curve& curve) {
    curves_[static_cast<std::size_t>(std::clamp(motion, 0, kMotionCount - 1))] = curve;
    publish();
    if (!curveOpen_)
        commit();
}

void FakeModel::beginCurveEdit() {
    if (curveOpen_)
        commit();
    curveOpen_ = true;
}

void FakeModel::setMacroNames(const MacroNames& names) {
    names_ = names;
    commit();
}

// ---- The groove ---------------------------------------------------------------------------------------------------

void FakeModel::setGrooveBank(const GrooveBank& bank) {
    GrooveBank clean = bank;
    sanitise(clean);
    groove_ = GrooveState(clean);
    publish();
    if (!inGrooveEdit_)
        commit();
}

void FakeModel::beginGrooveEdit() {
    if (curveOpen_) {
        curveOpen_ = false;
        commit();
    }
    inGrooveEdit_ = true;
}

void FakeModel::endGrooveEdit() {
    if (!inGrooveEdit_)
        return;
    inGrooveEdit_ = false;
    commit();
}

void FakeModel::strikeLane(int lane, float velocity) {
    if (lane >= 0 && lane < kDrumLaneCount)
        strikes_[static_cast<std::size_t>(lane)] = std::clamp(static_cast<int>(std::lround(velocity * 127.0f)), 1, 127);
}

ExportState FakeModel::exportState(ExportKind kind) const { return exports_[static_cast<std::size_t>(kind)]; }

void FakeModel::renderExport(ExportKind kind) { exports_[static_cast<std::size_t>(kind)] = ExportState::ready; }

// A library print: the preset's groove, its notes summed per sixteenth across the first one and a half bars of its
// scene A, at its own Density (24 bands: the rhythm, lowest band the first sixteenth).
bool FakeModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    if (index < 0 || index >= static_cast<int>(presetFiles_.size()))
        return false;
    const std::string path = presetFiles_[static_cast<std::size_t>(index)];
    key = std::hash<std::string>{}(path);
    job = [path] {
        std::array<float, 24> out{};
        const auto preset = parsePreset(readFile(path));
        if (!preset)
            return out;
        const GrooveState groove(preset->bank);
        const Pattern& pattern = groove.bank.scenes[0];
        const Params& p = preset->params;
        for (int i = 0; i < 24; ++i) {
            const int bar = (i / kStepsPerBar) % patternBars(pattern);
            ResolvedBar resolved;
            resolveBar(pattern, groove.maps[0], bar,
                       {p[ParamId::density], p[ParamId::dynamics], false, p[ParamId::velocity]}, resolved);
            float sum = 0.0f;
            for (const auto& lane : resolved.lanes)
                sum += static_cast<float>(lane[static_cast<std::size_t>(i % kStepsPerBar)].velocity) / 127.0f;
            out[static_cast<std::size_t>(i)] = sum;
        }
        const float most = std::max(1.0e-6f, *std::max_element(out.begin(), out.end()));
        for (auto& v : out)
            v /= most;
        return out;
    };
    return true;
}

// ---- The engine ---------------------------------------------------------------------------------------------------

void FakeModel::publish() {
    engine_->setGroove(groove_);
    engine_->setRoutes(routes_);
    engine_->setMotionCurves(curves_);
}

void FakeModel::holdNotes(const std::vector<int>& notes) {
    for (const int n : notes)
        engine_->inputNoteOn(n, 100, ppq_);
}

void FakeModel::note(bool on) {
    if (on && !playing_)
        ppq_ = 0.0;
    playing_ = on;
}

void FakeModel::refreshVisuals() {
    nextFrame();
    for (int lane = 0; lane < kDrumLaneCount; ++lane) {
        auto& s = strikes_[static_cast<std::size_t>(lane)];
        if (s > 0) {
            engine_->strikeLane(lane, s);
            s = 0;
        }
    }
    const double bpm = 172.0;
    std::array<float, kBlock> left{}, right{};
    MidiEventBuffer midi;
    visuals_.sentCount = 0;
    float peakL = 0.0f, peakR = 0.0f;
    for (int done = 0; done < kFrameSamples; done += kBlock) {
        engine_->process(params_, Transport{bpm, ppq_, playing_}, midi, left.data(), right.data(), kBlock);
        for (int i = 0; i < kBlock; ++i) {
            peakL = std::max(peakL, std::abs(left[static_cast<std::size_t>(i)]));
            peakR = std::max(peakR, std::abs(right[static_cast<std::size_t>(i)]));
        }
        for (const SentNote& n : engine_->sentNotes()) {
            if (visuals_.sentCount >= kMaxSentPerRefresh)
                break;
            SentNote copy = n;
            copy.seq = ++seq_;
            visuals_.sent[static_cast<std::size_t>(visuals_.sentCount++)] = copy;
        }
        if (playing_)
            ppq_ += bpm / 60.0 / kSampleRate * static_cast<double>(kBlock);
    }
    const Engine& e = *engine_;
    visuals_.position = e.position();
    visuals_.heldNotes = e.activeHeldNotes();
    visuals_.activeScene = e.activeScene();
    visuals_.pendingScene = e.pendingScene();
    visuals_.activePadProgram = e.activePadProgram();
    visuals_.pendingPadProgram = e.pendingPadProgram();
    visuals_.padEngaged = e.padEngaged();
    visuals_.midiPadMask = e.midiPadMask();
    visuals_.capturedClipCount = e.capturedClipCount();
    visuals_.bpm = bpm;
    visuals_.ppq = e.hostPpq();
    const ModReading& mod = e.modulation();
    visuals_.played = mod.played.values;
    for (int s = 0; s < kModSourceCount; ++s)
        visuals_.source[static_cast<std::size_t>(s)] = static_cast<float>(mod.sources[static_cast<std::size_t>(s)]);
    visuals_.route = mod.sends;
    visuals_.motionTime = mod.time;
    for (int m = 0; m < kMotionCount; ++m)
        visuals_.motionSend[static_cast<std::size_t>(m)] = static_cast<float>(mod.motion[static_cast<std::size_t>(m)]);
    visuals_.laneFlash = e.laneHitFlashes();
    visuals_.activeNotesLow = e.activeNotesLowMask();
    visuals_.activeNotesHigh = e.activeNotesHighMask();
    visuals_.lastBlockEvents = e.lastBlockEventCount();
    visuals_.activityMask = e.lastActivityMask();
    visuals_.playing = e.isPlaying();
    visuals_.peakLeft = peakL;
    visuals_.peakRight = peakR;
    if (e.slicerPlanRevision() != visuals_.slicerPlanRevision) {
        visuals_.slicerPlan = e.slicerPlan();
        visuals_.slicerPlanRevision = e.slicerPlanRevision();
    }
}

// ---- Presets ------------------------------------------------------------------------------------------------------

bool FakeModel::loadFile(const std::string& path) {
    std::string error;
    const auto preset = parsePreset(readFile(path), &error);
    if (!preset)
        return false;
    namespace fs = std::filesystem;
    presetFiles_.clear();
    std::error_code ec;
    const fs::path folder = fs::path(path).parent_path();
    for (const auto& entry : fs::directory_iterator(folder, ec))
        if (entry.path().extension() == ".json")
            presetFiles_.push_back(entry.path().string());
    std::sort(presetFiles_.begin(), presetFiles_.end());
    presetIndex_ = static_cast<int>(std::find(presetFiles_.begin(), presetFiles_.end(), path) - presetFiles_.begin());
    preset_ = *preset;
    params_ = preset->params;
    routes_ = preset->routes;
    names_ = preset->macroNames;
    curves_ = preset->curves;
    groove_ = GrooveState(preset->bank);
    publish();
    commit();
    return true;
}

std::vector<hba::kit::PresetInfo> FakeModel::presets() const {
    std::vector<hba::kit::PresetInfo> out;
    for (const auto& file : presetFiles_) {
        const auto preset = parsePreset(readFile(file));
        out.push_back({preset ? preset->name : file, preset ? preset->category : ""});
    }
    return out;
}

void FakeModel::loadPreset(int index) {
    if (index >= 0 && index < static_cast<int>(presetFiles_.size())) {
        const std::string file = presetFiles_[static_cast<std::size_t>(index)];
        loadFile(file);
    }
}

void FakeModel::stepPreset(int delta) {
    if (presetFiles_.empty())
        return;
    const int n = static_cast<int>(presetFiles_.size());
    loadPreset(((presetIndex_ + delta) % n + n) % n);
}

// ---- History ------------------------------------------------------------------------------------------------------

FakeModel::Snapshot FakeModel::capture() const {
    Snapshot s;
    s.params = params_;
    // Performance gestures are played, not edited: they are never an undo step.
    for (ParamId id : {ParamId::padX, ParamId::padY, ParamId::padTouch, ParamId::padHold, ParamId::fillNow})
        s.params[id] = spec(id).def;
    s.routes = routes_;
    s.names = names_;
    s.curves = curves_;
    s.bank = groove_.bank;
    s.name = preset_.name;
    return s;
}

void FakeModel::apply(const Snapshot& s) {
    for (int i = 0; i < kParamCount; ++i)
        if (!isPerformanceParam(static_cast<ParamId>(i)))
            params_.values[static_cast<std::size_t>(i)] = s.params.values[static_cast<std::size_t>(i)];
    routes_ = s.routes;
    names_ = s.names;
    curves_ = s.curves;
    groove_ = GrooveState(s.bank);
    preset_.name = s.name;
    publish();
}

void FakeModel::commit() {
    const Snapshot now = capture();
    if (!history_.empty() && history_[static_cast<std::size_t>(undoAt_)] == now)
        return;
    history_.resize(static_cast<std::size_t>(undoAt_) + 1);
    history_.push_back(now);
    undoAt_ = static_cast<int>(history_.size()) - 1;
}

void FakeModel::undo() {
    if (curveOpen_) {
        curveOpen_ = false;
        commit();
    }
    if (undoAt_ <= 0)
        return;
    --undoAt_;
    apply(history_[static_cast<std::size_t>(undoAt_)]);
}

void FakeModel::redo() {
    if (undoAt_ + 1 >= static_cast<int>(history_.size()))
        return;
    ++undoAt_;
    apply(history_[static_cast<std::size_t>(undoAt_)]);
}

void FakeModel::toggleAB() {
    const Snapshot here = capture();
    apply(other_);
    other_ = here;
    slotB_ = !slotB_;
}

void FakeModel::copyAB() { other_ = capture(); }

int FakeModel::openGestures() const {
    int n = matrixOpen_ ? 1 : 0;
    n += inGrooveEdit_ ? 1 : 0;
    for (int open : open_)
        n += open > 0 ? 1 : 0;
    return n;
}

} // namespace cl::ui
