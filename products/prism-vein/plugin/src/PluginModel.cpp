// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginModel.h"

#include <hba/kit/library.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

namespace pv {

namespace {
// Undo and A/B hold the sound, not the setup: Quality, Latency and the demo loop are never recorded, restored or
// compared.
bool inHistory(ParamId id) { return id != ParamId::quality && id != ParamId::latencyMode && id != ParamId::demo; }

std::int64_t nowMs() { return static_cast<std::int64_t>(juce::Time::currentTimeMillis()); }
} // namespace

PluginModel::PluginModel(PluginProcessor& processor) : processor_(processor) {
    for (std::size_t i = 0; i < kParamCount; ++i) {
        params_[i] = processor_.state.getParameter(std::string(kParamSpecs[i].key));
        jassert(params_[i] != nullptr);
    }
    readStores();
    visuals_ = processor_.telemetry.read();
}

float PluginModel::get(ParamId id) const {
    const auto* p = params_[static_cast<std::size_t>(id)];
    return p != nullptr ? p->convertFrom0to1(p->getValue()) : spec(id).def;
}

void PluginModel::begin(ParamId id) {
    if (!applyingSnapshot_ && inHistory(id)) {
        processor_.history.push(captureSnapshot());
        gesturePushedHistory_ = true;
    }
    ++gestureDepth_;
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->beginChangeGesture();
}

void PluginModel::beginNudge(ParamId id) {
    if (!applyingSnapshot_ && inHistory(id)) {
        processor_.history.pushCoalesced(captureSnapshot(), hba::studio::parameterTag(id), nowMs());
        gesturePushedHistory_ = true;
    }
    ++gestureDepth_;
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->beginChangeGesture();
}

void PluginModel::beginJoined(ParamId id) {
    ++gestureDepth_;
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->beginChangeGesture();
}

void PluginModel::set(ParamId id, float real) {
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->setValueNotifyingHost(p->convertTo0to1(clampValue(spec(id), real)));
}

void PluginModel::end(ParamId id) {
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->endChangeGesture();
    if (gestureDepth_ > 0)
        --gestureDepth_;
    if (gestureDepth_ == 0 && gesturePushedHistory_) {
        gesturePushedHistory_ = false;
        dropIfUnchanged();
    }
}

void PluginModel::readStores() {
    // The revisions first: a store writes, then bumps its revision, so a write landing between these reads leaves the
    // new value under the old revision (read again next frame), never an old value under the new one.
    routesRevision_ = processor_.modulation.revision();
    chordsRevision_ = processor_.chords.revision();
    routes_ = processor_.routes();
    names_ = processor_.macroNames();
    chords_ = processor_.chords.get();
}

void PluginModel::refreshVisuals() {
    if (processor_.modulation.revision() != routesRevision_ || processor_.chords.revision() != chordsRevision_)
        readStores();
    visuals_ = processor_.telemetry.read();
    invalidateRest();
}

ModRoute PluginModel::modRoute(int slot) const {
    return slot >= 0 && slot < kModSlotCount ? routes_[static_cast<std::size_t>(slot)] : ModRoute{};
}

void PluginModel::setModRoute(int slot, const ModRoute& route) {
    if (slot < 0 || slot >= kModSlotCount)
        return;
    routes_ = processor_.routes();
    if (routes_[static_cast<std::size_t>(slot)] == route)
        return;
    routes_[static_cast<std::size_t>(slot)] = route;
    processor_.setRoutes(routes_);
    routesRevision_ = processor_.modulation.revision();
    invalidateRest();
}

std::string PluginModel::macroName(int k) const {
    return k >= 0 && k < kMacroCount ? names_[static_cast<std::size_t>(k)] : std::string{};
}

void PluginModel::setMacroName(int k, const std::string& name) {
    if (k < 0 || k >= kMacroCount)
        return;
    auto names = processor_.macroNames();
    if (names[static_cast<std::size_t>(k)] == name)
        return;
    recordUndoBoundary();
    names[static_cast<std::size_t>(k)] = name;
    processor_.setMacroNames(names);
    names_ = names;
    routesRevision_ = processor_.modulation.revision();
}

hba::dsp::Curve PluginModel::modCurve(int mod) const {
    return processor_.curves.get(std::clamp(mod, 0, kModCount - 1));
}

void PluginModel::setModCurve(int mod, const hba::dsp::Curve& curve) {
    if (mod < 0 || mod >= kModCount)
        return;
    processor_.curves.set(mod, curve);
}

void PluginModel::setChord(int slot, const Chord& chord) {
    if (slot < 0 || slot >= kChordSlots)
        return;
    Chords next = processor_.chords.get();
    const Chord clean = sanitised(chord);
    if (next[static_cast<std::size_t>(slot)] == clean)
        return;
    recordUndoBoundary();
    next[static_cast<std::size_t>(slot)] = clean;
    processor_.chords.set(next);
    readStores();
}

bool PluginModel::captureHeldChord(int slot) {
    const auto& v = processor_.telemetry.read();
    if (!v.midiChord || v.chord.empty())
        return false;
    setChord(slot, v.chord);
    return true;
}

bool PluginModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    const auto& all = processor_.presets.all();
    if (index < 0 || index >= static_cast<int>(all.size()))
        return false;
    const PresetData preset = all[static_cast<std::size_t>(index)];
    std::uint64_t h = 1469598103934665603ull;
    const auto mix = [&h](const void* data, std::size_t size) {
        const auto* bytes = static_cast<const unsigned char*>(data);
        for (std::size_t i = 0; i < size; ++i)
            h = (h ^ bytes[i]) * 1099511628211ull;
    };
    const auto point = [&mix](const hba::dsp::CurvePoint& pt) {
        const auto segment = static_cast<int>(pt.segment);
        mix(&pt.x, sizeof pt.x);
        mix(&pt.y, sizeof pt.y);
        mix(&pt.tension, sizeof pt.tension);
        mix(&segment, sizeof segment);
    };
    mix(preset.params.values.data(), sizeof(float) * preset.params.values.size());
    for (const auto& c : preset.chords) {
        mix(&c.root, sizeof c.root);
        mix(&c.mask, sizeof c.mask);
    }
    for (const auto& r : preset.routes) {
        const auto src = static_cast<int>(r.source), dest = static_cast<int>(r.dest);
        mix(&src, sizeof src);
        mix(&dest, sizeof dest);
        mix(&r.amount, sizeof r.amount);
        mix(&r.map.count, sizeof r.map.count);
        for (int i = 0; i < std::clamp(r.map.count, 0, hba::dsp::kMaxMapPoints); ++i)
            point(r.map.points[static_cast<std::size_t>(i)]);
    }
    for (const auto& c : preset.curves) { // the Motion modulators' drawn shapes play in the print too
        mix(&c.count, sizeof c.count);
        for (int i = 0; i < std::clamp(c.count, 0, hba::dsp::kMaxCurvePoints); ++i)
            point(c.points[static_cast<std::size_t>(i)]);
    }
    key = h;
    // Two seconds of the demo loop through the preset at 172 BPM; the print reads its settled end.
    job = [preset] {
        constexpr double kRate = 48000.0;
        constexpr int kBlock = 256, kBlocks = 375;
        auto engine = std::make_unique<Engine>();
        Params p = preset.params;
        p.set(ParamId::demo, 1.0f);
        engine->setParams(p);
        engine->prepare(kRate, kBlock, 1);
        engine->setRoutes(preset.routes);
        engine->setCurves(preset.curves);
        engine->setChords(preset.chords);
        std::vector<float> left(static_cast<std::size_t>(kBlock * kBlocks)), right(left.size());
        std::vector<float> silence(static_cast<std::size_t>(kBlock), 0.0f);
        double ppq = 0.0;
        for (int b = 0; b < kBlocks; ++b) {
            const auto at = static_cast<std::size_t>(b * kBlock);
            engine->setTransport({172.0, ppq, true});
            engine->process(silence.data(), silence.data(), nullptr, nullptr, left.data() + at, right.data() + at,
                            kBlock);
            ppq += 172.0 / 60.0 * kBlock / kRate;
        }
        return hba::kit::measurePrint(left, right, kRate);
    };
    return true;
}

void PluginModel::loadPreset(int index) {
    recordUndoBoundary();
    processor_.presets.load(index);
    readStores();
}

void PluginModel::stepPreset(int delta) {
    recordUndoBoundary();
    processor_.presets.step(delta);
    readStores();
}

PluginModel::Snapshot PluginModel::captureSnapshot() const {
    Snapshot s;
    for (std::size_t i = 0; i < kParamCount; ++i) {
        if (!inHistory(static_cast<ParamId>(i)))
            continue;
        s.params[i] = params_[i] != nullptr ? params_[i]->convertFrom0to1(params_[i]->getValue()) : kParamSpecs[i].def;
    }
    s.curves = processor_.curves.all();
    s.routes = processor_.routes();
    s.macroNames = processor_.macroNames();
    s.chords = processor_.chords.get();
    s.presetName = processor_.presets.currentName();
    return s;
}

void PluginModel::applySnapshot(const Snapshot& snapshot) {
    applyingSnapshot_ = true;
    for (std::size_t i = 0; i < kParamCount; ++i) {
        if (!inHistory(static_cast<ParamId>(i)) || params_[i] == nullptr)
            continue;
        const float next = params_[i]->convertTo0to1(snapshot.params[i]);
        if (std::abs(params_[i]->getValue() - next) > 1.0e-6f)
            params_[i]->setValueNotifyingHost(next);
    }
    if (processor_.curves.all() != snapshot.curves)
        processor_.curves.setAll(snapshot.curves);
    if (processor_.routes() != snapshot.routes)
        processor_.setRoutes(snapshot.routes);
    if (processor_.macroNames() != snapshot.macroNames)
        processor_.setMacroNames(snapshot.macroNames);
    if (processor_.chords.get() != snapshot.chords)
        processor_.chords.set(snapshot.chords);
    if (!snapshot.presetName.empty() && processor_.presets.currentName() != snapshot.presetName)
        processor_.presets.setCurrentName(snapshot.presetName);
    readStores();
    applyingSnapshot_ = false;
}

void PluginModel::recordUndoBoundary() {
    if (!applyingSnapshot_)
        processor_.history.push(captureSnapshot());
}

void PluginModel::dropIfUnchanged() {
    if (!applyingSnapshot_)
        processor_.history.dropIfUnchanged(captureSnapshot());
}

void PluginModel::undo() {
    if (const auto target = processor_.history.undo(captureSnapshot()))
        applySnapshot(*target);
}

void PluginModel::redo() {
    if (const auto target = processor_.history.redo(captureSnapshot()))
        applySnapshot(*target);
}

void PluginModel::toggleAB() { applySnapshot(processor_.history.toggleAB(captureSnapshot())); }

void PluginModel::copyAB() { processor_.history.copyActiveToOther(captureSnapshot()); }

} // namespace pv
