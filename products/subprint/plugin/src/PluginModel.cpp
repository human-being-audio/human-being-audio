// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"

#include <hba/core/hash.h>
#include <hba/host/editor_scale.h>
#include <hba/host/mutate_amount.h>
#include <hba/host/external_file_drag.h>
#include <hba/kit/library.h>

#include <algorithm>
#include <vector>

namespace ln {

namespace {
// Quality, the pad's touch and Touch Play are session settings the history leaves out.
bool inHistory(ParamId id) { return id != ParamId::quality && id != ParamId::padTouch && id != ParamId::touchPlay; }
} // namespace

PluginModel::PluginModel(PluginProcessor& processor) : StudioPluginModel(processor, inHistory, kRenamedFavourites) {}

PluginModel::~PluginModel() {
    *alive_ = false;
    processor_.printStore.setSolo(false); // nothing on screen would say why the bass sounds unfinished
}

// The revision first, as the matrix's routes are read (StudioPluginModel).
const PluginModel::Shown& PluginModel::shown() const {
    const auto& store = processor_.printStore;
    if (const auto revision = store.revision(); revision != shown_.revision)
        shown_ = {store.tiles(), store.openRecipe(), store.openGeneration(), store.isSolo(), store.playing(), revision};
    return shown_;
}

PrintKind PluginModel::openKind() const {
    const auto& now = shown();
    return now.open == now.tiles.front().generation ? PrintKind::first : PrintKind::stacked;
}

void PluginModel::edit(const PrintRecipe& recipe) {
    processor_.printStore.edit(recipe);
    processor_.resampler.invalidate();
}

float PluginModel::get(ParamId id) const {
    return movesHost(id) ? StudioPluginModel::get(id) : shown().recipe->params[id];
}

void PluginModel::set(ParamId id, float real) {
    if (movesHost(id))
        return StudioPluginModel::set(id, real);
    // On the step the host would keep it at, so a print changed here is the print the live sound would make.
    const auto& p = *params_[static_cast<std::size_t>(id)];
    auto recipe = *shown().recipe;
    recipe.params[id] = p.convertFrom0to1(p.convertTo0to1(clampValue(spec(id), real)));
    edit(recipe);
}

ModRoute PluginModel::modRoute(int slot) const {
    const auto& recipe = shown().recipe;
    if (!recipe)
        return StudioPluginModel::modRoute(slot);
    return slot >= 0 && slot < std::ssize(recipe->routes) ? recipe->routes[static_cast<std::size_t>(slot)] : ModRoute{};
}

void PluginModel::setModRoute(int slot, const ModRoute& route) {
    if (!shown().recipe)
        return StudioPluginModel::setModRoute(slot, route);
    auto recipe = *shown().recipe;
    if (slot < 0 || slot >= std::ssize(recipe.routes))
        return;
    recipe.routes[static_cast<std::size_t>(slot)] = route;
    edit(recipe);
}

std::string PluginModel::macroName(int k) const {
    const auto& recipe = shown().recipe;
    if (!recipe)
        return StudioPluginModel::macroName(k);
    return k >= 0 && k < std::ssize(recipe->macroNames) ? recipe->macroNames[static_cast<std::size_t>(k)]
                                                        : std::string{};
}

void PluginModel::setMacroName(int k, const std::string& name) {
    if (!shown().recipe)
        return StudioPluginModel::setMacroName(k, name);
    auto recipe = *shown().recipe;
    if (k < 0 || k >= std::ssize(recipe.macroNames) || recipe.macroNames[static_cast<std::size_t>(k)] == name)
        return;
    recordUndoBoundary();
    recipe.macroNames[static_cast<std::size_t>(k)] = name;
    edit(recipe);
}

Curve PluginModel::modCurve(int mod) const {
    const auto& recipe = shown().recipe;
    return recipe ? recipe->curves[static_cast<std::size_t>(std::clamp(mod, 0, kModCount - 1))]
                  : StudioPluginModel::modCurve(mod);
}

void PluginModel::setModCurve(int mod, const Curve& curve) {
    if (!shown().recipe) {
        StudioPluginModel::setModCurve(mod, curve);
        processor_.resampler.invalidate();
        return;
    }
    if (mod < 0 || mod >= kModCount)
        return;
    auto recipe = *shown().recipe;
    recipe.curves[static_cast<std::size_t>(mod)] = curve;
    edit(recipe);
}

bool PluginModel::inPlay(int id) const { return !shown().recipe || printHears(static_cast<ParamId>(id), openKind()); }

// Where the player is, not an edit: it leaves no step. Every step holds the print it was made in, so undoing one shows
// that print again.
void PluginModel::setOpenPrint(int generation) { processor_.printStore.open(generation); }

void PluginModel::setPrintSolo(bool on) { processor_.printStore.setSolo(on); }

std::array<float, PrintBuffer::kWaveformPoints> PluginModel::printPeaks() const {
    const auto* read = printRead();
    return read != nullptr ? read->peaks : prints().empty() ? decltype(read->peaks){} : prints().front().peaks;
}

std::string PluginModel::printLabel() const {
    const auto* read = printRead();
    return openPrint() == 0 ? processor_.printStore.label() : read != nullptr ? read->label : prints().front().label;
}

// The mod wheel, a Route Depth the host holds and the host's tempo and sample rate are none of the sound's parameters,
// so nothing else tells the resample it is out of date. Another note does not make it so: a playing track changes notes
// faster than a bounce renders, and the button names the note the file holds.
void PluginModel::keepResampleCurrent() {
    auto& resampler = processor_.resampler;
    const auto state = resampler.state();
    if (state != ui::ResampleState::ready && state != ui::ResampleState::rendering)
        return;
    float macro1 = processor_.currentParams()[ParamId::macro1];
    const float wheel = processor_.exportWheel(macro1);
    if (!resampler.playsAt(macro1, wheel, processor_.playedRoutes(), processor_.currentSampleRate(),
                           processor_.lastPerformance().bpm))
        resampler.invalidate();
}

void PluginModel::refreshVisuals() {
    keepResampleCurrent();
    const auto now = juce::Time::getHighResolutionTicks();
    const double seconds =
        lastUpdateTicks_ == 0 ? 0.0 : juce::Time::highResolutionTicksToSeconds(now - lastUpdateTicks_);
    lastUpdateTicks_ = now;
    processor_.analysis.update(visuals_, static_cast<float>(std::min(seconds, 0.25)));

    const auto& playing = shown().playing;
    visuals_.hasPrint = playing != nullptr;
    visuals_.generation = playing ? playing->generation : 0;
    visuals_.printRootMidi = playing ? playing->rootMidiNote : kDefaultPrintRoot;
    if (!playing) {
        visuals_.loopStartNorm = 0.0f;
        visuals_.loopEndNorm = 1.0f;
        visuals_.playheadNorm = 0.0f;
        visuals_.activeGrainCount = 0;
    }
    if (!processor_.analysis.hasLiveTelemetry()) {
        visuals_.sampleRate = processor_.currentSampleRate();
        const int qIdx = std::clamp(static_cast<int>(std::lround(get(ParamId::quality))), 0,
                                    static_cast<int>(kQualityFactors.size()) - 1);
        visuals_.oversampling = kQualityFactors[static_cast<std::size_t>(qIdx)];
    }
    // The engine reports the sound it plays, which an open print is only on Solo.
    if (const auto& open = shown(); open.recipe && (!open.solo || !processor_.analysis.hasLiveTelemetry()))
        showOpenPrint(visuals_, *open.recipe, open.playing ? open.playing->rootMidiNote : open.recipe->root);
    else if (!processor_.analysis.hasLiveTelemetry())
        for (std::size_t i = 0; i < kParams.size(); ++i)
            visuals_.mod.effective[i] = get(static_cast<ParamId>(i));
}

bool PluginModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    const auto& all = processor_.presets.all();
    if (index < 0 || index >= static_cast<int>(all.size()))
        return false;
    const Preset& preset = all[static_cast<std::size_t>(index)];
    hba::core::Fnv1a h;
    const auto mix = [&h](const void* data, std::size_t size) { h.bytes(data, size); };
    mix(preset.params.values.data(), sizeof(float) * preset.params.values.size());
    mix(&preset.autoPrint, sizeof preset.autoPrint);
    mix(&preset.printRoot, sizeof preset.printRoot);
    mix(&preset.printStacks, sizeof preset.printStacks);
    for (const auto& print : preset.prints) {
        const auto made = serialisePatch(print);
        mix(made.data(), made.size());
    }
    for (const auto& r : preset.routes) {
        const int src = static_cast<int>(r.source), dest = static_cast<int>(r.dest), via = static_cast<int>(r.via);
        mix(&src, sizeof src);
        mix(&dest, sizeof dest);
        mix(&via, sizeof via);
        mix(&r.amount, sizeof r.amount);
        const int mn = std::clamp(r.map.count, 0, hba::dsp::kMaxMapPoints);
        mix(&mn, sizeof mn);
        for (int i = 0; i < mn; ++i) {
            const auto& pt = r.map.points[static_cast<std::size_t>(i)];
            const auto seg = static_cast<std::uint8_t>(pt.segment);
            mix(&pt.x, sizeof pt.x);
            mix(&pt.y, sizeof pt.y);
            mix(&pt.tension, sizeof pt.tension);
            mix(&seg, sizeof seg);
        }
    }
    for (const auto& c : preset.curves) {
        const int n = std::clamp(c.count, 0, hba::dsp::kMaxCurvePoints);
        mix(&n, sizeof n);
        for (int i = 0; i < n; ++i) {
            const auto& pt = c.points[static_cast<std::size_t>(i)];
            const auto seg = static_cast<std::uint8_t>(pt.segment);
            mix(&pt.x, sizeof pt.x);
            mix(&pt.y, sizeof pt.y);
            mix(&pt.tension, sizeof pt.tension);
            mix(&seg, sizeof seg);
        }
    }
    key = h.value();
    job = [preset] {
        constexpr double kSr = 48000.0;
        const auto printed = Engine::renderPrints(printRecipes(preset, kSr, 172.0));
        std::vector<float> left, right;
        Engine::renderOffline(preset.params, preset.routes, preset.curves, kSr, 172.0, 29, 1, &printed, left, right, 2);
        return hba::kit::measurePrint(left, right, kSr);
    };
    return true;
}

void PluginModel::triggerPrint(bool stackGeneration) {
    recordUndoBoundary();
    processor_.triggerPrint(stackGeneration);
    processor_.resampler.invalidate();
}

void PluginModel::stepBackPrint() {
    if (!processor_.printStore.canStepBack())
        return;
    recordUndoBoundary();
    processor_.printStore.stepBack();
    processor_.resampler.invalidate();
}

void PluginModel::clearPrint() {
    if (!processor_.printStore.hasClearablePrint() && processor_.printStore.state() != ui::PrintState::printing)
        return;
    recordUndoBoundary();
    processor_.printStore.clear();
    processor_.resampler.invalidate();
}

void PluginModel::loadAudioFile() {
    const auto alive = alive_;
    processor_.printStore.browseAudioFileAsync([this, alive](const juce::File& file) {
        if (*alive)
            loadAudioFile(file);
    });
}

bool PluginModel::loadAudioFile(const juce::File& file) {
    const double sr = processor_.currentSampleRate();
    const auto before = captureSnapshot();
    if (const auto error = processor_.printStore.loadAudioFile(file, sr); !error.empty()) {
        tell("Audio file not loaded", hba::host::toJuce(error));
        return false;
    }
    if (!applyingSnapshot_)
        processor_.history.push(before);
    if (get(ParamId::genMix) < 0.05f) {
        auto* p = params_[static_cast<std::size_t>(ParamId::genMix)];
        p->beginChangeGesture();
        p->setValueNotifyingHost(p->convertTo0to1(0.85f));
        p->endChangeGesture();
    }
    processor_.resampler.invalidate();
    return true;
}

void PluginModel::resample() {
    // What plays until the prints are made is the audio from before the edit.
    if (printState() == ui::PrintState::printing)
        return;
    keepResampleCurrent();
    const auto perf = processor_.lastPerformance();
    ExportRequest req;
    req.params = processor_.currentParams();
    // The file offered is already this note.
    if (resampleState() == ui::ResampleState::ready && processor_.resampler.file().existsAsFile() &&
        resampleNote() == soundingMidiFor(perf.note, req.params))
        return;
    req.wheel = processor_.exportWheel(req.params[ParamId::macro1]);
    req.routes = processor_.playedRoutes();
    req.curves = processor_.curves.all();
    req.printBuf = processor_.printStore.playing();
    req.sampleRate = processor_.currentSampleRate();
    req.bpm = perf.bpm;
    req.note = perf.note;
    const int barIdx = std::clamp(req.params.choice(ParamId::printBars), 0, 2);
    req.bars = kPrintBarCounts[static_cast<std::size_t>(barIdx)];
    processor_.resampler.start(req, juce::String(processor_.presets.currentName()));
}

void PluginModel::dragResampledFile() {
    const auto file = processor_.resampler.file();
    if (dragSource_ == nullptr || !file.existsAsFile())
        return;
    hba::host::dragExternalFile(file, dragSource_);
}

PluginModel::Snapshot PluginModel::captureSnapshot() const {
    auto s = StudioPluginModel::captureSnapshot();
    s.print = processor_.printStore.snapshot();
    return s;
}

void PluginModel::applySnapshot(const Snapshot& snapshot) {
    StudioPluginModel::applySnapshot(snapshot);
    if (!(processor_.printStore.snapshot() == snapshot.print))
        processor_.printStore.restore(snapshot.print);
}

std::optional<hba::core::Level> PluginModel::mutateLevel(std::span<const float> values) const {
    if (shown().recipe)
        return std::nullopt; // a print is brought to one level as it is made
    Params p = processor_.currentParams();
    for (std::size_t i = 0; i < kParamCount && i < values.size(); ++i)
        p[static_cast<ParamId>(i)] = values[i];
    return noteLevel(p);
}

hba::core::Level PluginModel::noteLevel(const Params& params) const {
    const double rate = processor_.currentSampleRate() > 8000.0 ? processor_.currentSampleRate() : 48000.0;
    const auto print = processor_.printStore.playing();
    std::vector<float> left, right;
    Engine::renderOffline(params, processor_.playedRoutes(), processor_.curves.all(), rate, 172.0, 29, 1, print.get(),
                          left, right, 2);
    return hba::core::measureLevel(left, right, rate);
}

} // namespace ln
