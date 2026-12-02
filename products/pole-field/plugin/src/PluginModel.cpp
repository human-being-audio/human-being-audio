// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginModel.h"

#include "../../tools/test_signal.h"

#include <hba/kit/library.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace pf {

namespace {
// Undo and A/B hold the sound, not the CPU: Quality is never recorded, restored or compared.
bool inHistory(ParamId id) { return id != ParamId::quality; }

std::int64_t nowMs() { return static_cast<std::int64_t>(juce::Time::currentTimeMillis()); }
} // namespace

PluginModel::PluginModel(PluginProcessor& processor) : processor_(processor) {
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        params_[i] = processor_.state.getParameter(toJuce(kParams[i].key));
        jassert(params_[i] != nullptr);
    }
    readMatrix();
    refreshVisuals();
}

PluginModel::~PluginModel() {
    *alive_ = false;
    if (saveDialog_)
        saveDialog_->exitModalState(0);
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

void PluginModel::readMatrix() {
    // The revision first: the store writes the routes, then bumps it, so a write landing between these reads leaves
    // the new routes under the old revision (read again next frame), never old routes under the new one.
    routesRevision_ = processor_.modulation.revision();
    routes_ = processor_.routes();
    names_ = processor_.macroNames();
}

void PluginModel::refreshVisuals() {
    if (processor_.modulation.revision() != routesRevision_)
        readMatrix();
    const auto now = juce::Time::getHighResolutionTicks();
    const double seconds =
        lastUpdateTicks_ == 0 ? 0.0 : juce::Time::highResolutionTicksToSeconds(now - lastUpdateTicks_);
    lastUpdateTicks_ = now;
    processor_.analysis.update(visuals_, static_cast<float>(std::min(seconds, 0.25)));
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

void PluginModel::switchToImprintCube() {
    // Part of the imprint's undo step: the cube joins it.
    if (std::lround(get(ParamId::cube)) == kNumCubes - 1)
        return;
    applyingSnapshot_ = true;
    begin(ParamId::cube);
    set(ParamId::cube, static_cast<float>(kNumCubes - 1));
    end(ParamId::cube);
    applyingSnapshot_ = false;
}

bool PluginModel::imprintFileToSlot(const juce::File& file, int slot) {
    if (!file.existsAsFile() || slot < 0 || slot >= kNumImprintSlots)
        return false;
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->numChannels == 0 || reader->numChannels > 16 ||
        reader->sampleRate < 8000.0 || reader->sampleRate > 768000.0)
        return false;
    // Up to 4 seconds is plenty for the analysis, so even a long file imprints at once.
    const int maxSamples = static_cast<int>(
        std::min<juce::int64>(reader->lengthInSamples, static_cast<juce::int64>(reader->sampleRate * 4.0)));
    if (maxSamples <= 0)
        return false;
    juce::AudioBuffer<float> audio(static_cast<int>(reader->numChannels), maxSamples);
    reader->read(&audio, 0, maxSamples, 0, true, true);
    std::vector<float> mono(static_cast<std::size_t>(maxSamples), 0.0f);
    const int channels = audio.getNumChannels();
    const float invCh = 1.0f / static_cast<float>(std::max(1, channels));
    for (int c = 0; c < channels; ++c) {
        const float* src = audio.getReadPointer(c);
        for (int i = 0; i < maxSamples; ++i)
            mono[static_cast<std::size_t>(i)] += src[i] * invCh;
    }
    const CornerSpec corner = imprintFromAudio(mono, reader->sampleRate);
    recordUndoBoundary();
    juce::String baseName = file.getFileNameWithoutExtension();
    if (baseName.length() > 16)
        baseName = baseName.substring(0, 15) + juce::String::charToString(0x2026);
    processor_.imprint.setSlot(slot, corner, baseName.toStdString());
    switchToImprintCube();
    return true;
}

void PluginModel::browseImprintAudioSlot(int slot) {
    const int clampedSlot = std::clamp(slot, 0, kNumImprintSlots - 1);
    static constexpr std::array<const char*, kNumImprintSlots> kCornerLetters{"A", "B", "C", "D"};
    fileChooser_ = std::make_unique<juce::FileChooser>(
        juce::String("Imprint corner ") + kCornerLetters[static_cast<std::size_t>(clampedSlot)] + " from audio",
        juce::File::getSpecialLocation(juce::File::userMusicDirectory), "*.wav;*.aiff;*.aif;*.flac");
    const auto flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
    auto alive = alive_;
    fileChooser_->launchAsync(flags, [this, alive, clampedSlot](const juce::FileChooser& chooser) {
        if (!*alive)
            return;
        imprintFileToSlot(chooser.getResult(), clampedSlot);
    });
}

bool PluginModel::captureLiveImprint(int slot) {
    const int clampedSlot = std::clamp(slot, 0, kNumImprintSlots - 1);
    std::vector<float> mono;
    double sr = 48000.0;
    processor_.analysis.snapshotInput(mono, sr);
    if (mono.size() < 256)
        return false;
    double energy = 0.0;
    for (float s : mono)
        energy += static_cast<double>(s) * static_cast<double>(s);
    if (std::sqrt(energy / static_cast<double>(mono.size())) < 1.0e-5)
        return false;
    const CornerSpec corner = imprintFromAudio(mono, sr);
    recordUndoBoundary();
    static constexpr std::array<const char*, kNumImprintSlots> kLiveNames{"Live A", "Live B", "Live C", "Live D"};
    processor_.imprint.setSlot(clampedSlot, corner, kLiveNames[static_cast<std::size_t>(clampedSlot)]);
    switchToImprintCube();
    return true;
}

void PluginModel::clearImprintSlot(int slot) {
    if (!processor_.imprint.get().slotEnabled(slot))
        return;
    recordUndoBoundary();
    processor_.imprint.clearSlot(slot);
}

bool PluginModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    const auto& all = processor_.presets.all();
    if (index < 0 || index >= static_cast<int>(all.size()))
        return false;
    const Preset preset = all[static_cast<std::size_t>(index)];
    key = std::hash<std::string>{}(serialisePreset(preset));
    // Half a second of the test material through the preset at 172 BPM; the print reads its settled end.
    job = [preset] {
        constexpr double kRate = 48000.0;
        constexpr int kBlock = 256, kBlocks = 94;
        auto engine = std::make_unique<Engine>();
        engine->prepare(kRate, kBlock, 2);
        engine->setRoutes(preset.routes);
        engine->setModCurves(preset.curves);
        engine->setImprint(preset.imprint);
        const auto audio = tools::testSignal(tools::Source::mix, kBlock * kBlocks, kRate, 172.0);
        std::vector<float> left(static_cast<std::size_t>(kBlock * kBlocks)), right(left.size());
        for (std::size_t i = 0; i < left.size(); ++i) {
            left[i] = audio[i * 2];
            right[i] = audio[i * 2 + 1];
        }
        double ppq = 0.0;
        for (int b = 0; b < kBlocks; ++b) {
            const auto at = static_cast<std::size_t>(b * kBlock);
            engine->process(preset.params, Transport{172.0, ppq, true}, left.data() + at, right.data() + at, kBlock);
            ppq += 172.0 / 60.0 * kBlock / kRate;
        }
        return hba::kit::measurePrint(left, right, kRate);
    };
    return true;
}

std::vector<ui::PresetInfo> PluginModel::presets() const {
    std::vector<ui::PresetInfo> result;
    for (const auto& preset : processor_.presets.all())
        result.push_back({preset.name, preset.category});
    return result;
}

void PluginModel::loadPreset(int index) {
    recordUndoBoundary();
    processor_.presets.load(index);
    readMatrix();
}

void PluginModel::stepPreset(int delta) {
    recordUndoBoundary();
    processor_.presets.step(delta);
    readMatrix();
}

void PluginModel::savePreset() {
    saveDialog_ = std::make_unique<juce::AlertWindow>("Save preset", juce::String(), juce::MessageBoxIconType::NoIcon);
    saveDialog_->addTextEditor("name", toJuce(processor_.presets.currentName()));
    saveDialog_->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    saveDialog_->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    auto alive = alive_;
    saveDialog_->enterModalState(true, juce::ModalCallbackFunction::create([this, alive](int result) {
                                     if (!*alive)
                                         return;
                                     if (result == 1 && saveDialog_ != nullptr)
                                         processor_.presets.save(saveDialog_->getTextEditorContents("name"));
                                 }));
}

PluginModel::Snapshot PluginModel::captureSnapshot() const {
    Snapshot s;
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        if (!inHistory(static_cast<ParamId>(i)))
            continue;
        s.params[i] = params_[i] != nullptr ? params_[i]->convertFrom0to1(params_[i]->getValue()) : kParams[i].def;
    }
    s.curves = processor_.curves.all();
    s.routes = processor_.routes();
    s.macroNames = processor_.macroNames();
    s.imprint = processor_.imprint.get();
    s.imprintLabels = processor_.imprint.slotLabels();
    s.presetName = processor_.presets.currentName();
    return s;
}

void PluginModel::applySnapshot(const Snapshot& snapshot) {
    applyingSnapshot_ = true;
    for (std::size_t i = 0; i < kParams.size(); ++i) {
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
    if (!(processor_.imprint.get() == snapshot.imprint) || processor_.imprint.slotLabels() != snapshot.imprintLabels) {
        if (snapshot.imprint.hasAny())
            processor_.imprint.setAll(snapshot.imprint, snapshot.imprintLabels);
        else
            processor_.imprint.clear();
    }
    if (!snapshot.presetName.empty() && processor_.presets.currentName() != snapshot.presetName)
        processor_.presets.setCurrentName(snapshot.presetName);
    readMatrix();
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

} // namespace pf
