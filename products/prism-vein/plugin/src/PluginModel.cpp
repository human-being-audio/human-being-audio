// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"

#include <hba/core/hash.h>
#include <hba/core/test_signals.h>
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

} // namespace

PluginModel::PluginModel(PluginProcessor& processor) : StudioPluginModel(processor, inHistory) {
    visuals_ = processor_.telemetry.read();
}

void PluginModel::refreshVisuals() {
    visuals_ = processor_.telemetry.read();
    invalidateRest();
}

void PluginModel::setModRoute(int slot, const ModRoute& route) {
    StudioPluginModel::setModRoute(slot, route);
    invalidateRest();
}

Chords PluginModel::chords() const {
    // The revision first: the store writes, then bumps it, so a write landing between these reads leaves the new
    // chords under the old revision (read again next time), never old chords under the new one.
    if (const auto revision = processor_.chords.revision(); revision != chordsRevision_) {
        chordsRevision_ = revision;
        chords_ = processor_.chords.get();
    }
    return chords_;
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
    hba::core::Fnv1a h;
    const auto mix = [&h](const void* data, std::size_t size) { h.bytes(data, size); };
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
        const auto src = static_cast<int>(r.source), dest = static_cast<int>(r.dest), via = static_cast<int>(r.via);
        mix(&src, sizeof src);
        mix(&dest, sizeof dest);
        mix(&via, sizeof via);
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
    key = h.value();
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

std::optional<hba::core::Level> PluginModel::mutateLevel(std::span<const float> values) const {
    Params params = processor_.currentParams();
    for (std::size_t i = 0; i < kParamCount && i < values.size(); ++i)
        params.set(static_cast<ParamId>(i), values[i]);
    return signalLevel(params);
}

hba::core::Level PluginModel::signalLevel(const Params& params) const {
    constexpr double kRate = 48000.0;
    constexpr int kBlock = 256, kBlocks = 64;
    static const auto kAudio = hba::core::testSignal(hba::core::TestSource::mix, kBlock * kBlocks, kRate, 172.0);
    auto engine = std::make_unique<Engine>();
    Params p = params;
    p.set(ParamId::demo, 0.0f);
    engine->setParams(p);
    engine->prepare(kRate, kBlock, 1);
    engine->setRoutes(processor_.routes());
    engine->setCurves(processor_.curves.all());
    const Chords chords = processor_.chords.get();
    engine->setChords(chords);
    // MIDI-only patches wait silently until a chord is held; sound the active slot's chord (or default) so the
    // level guard measures the sounding resonator rather than the dry path alone.
    if (static_cast<ChordSource>(p.choice(ParamId::chordSource)) == ChordSource::midi) {
        const auto slot = static_cast<std::size_t>(std::clamp(p.choice(ParamId::chord), 0, kChordSlots - 1));
        const Chord active = chords[slot].empty() ? defaultChords()[0] : chords[slot];
        std::array<int, kMaxVoices> notes{};
        const int count = chordNotes(active, 0, notes);
        for (int i = 0; i < count; ++i)
            engine->noteOn(notes[static_cast<std::size_t>(i)], 0.85f);
    }
    std::vector<float> inL(static_cast<std::size_t>(kBlock * kBlocks)), inR(inL.size());
    std::vector<float> outL(inL.size()), outR(inL.size());
    for (std::size_t i = 0; i < inL.size(); ++i) {
        inL[i] = kAudio[i * 2];
        inR[i] = kAudio[i * 2 + 1];
    }
    double ppq = 0.0;
    for (int b = 0; b < kBlocks; ++b) {
        const auto at = static_cast<std::size_t>(b * kBlock);
        engine->setTransport({172.0, ppq, true});
        engine->process(inL.data() + at, inR.data() + at, nullptr, nullptr, outL.data() + at, outR.data() + at, kBlock);
        ppq += 172.0 / 60.0 * kBlock / kRate;
    }
    return hba::core::measureLevel(outL, outR, kRate);
}

PluginModel::Snapshot PluginModel::captureSnapshot() const {
    auto s = StudioPluginModel::captureSnapshot();
    s.chords = processor_.chords.get();
    return s;
}

void PluginModel::applySnapshot(const Snapshot& snapshot) {
    StudioPluginModel::applySnapshot(snapshot);
    if (processor_.chords.get() != snapshot.chords)
        processor_.chords.set(snapshot.chords);
}

} // namespace pv
