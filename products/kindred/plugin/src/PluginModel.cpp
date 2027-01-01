// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"

#include "Family.h"
#include "kd/patterns.h"

#include <hba/core/hash.h>
#include <hba/dsp/spectral_engine.h>
#include <hba/host/audio_files.h>
#include <hba/host/external_file_drag.h>

#include <algorithm>
#include <cmath>

namespace kd {

namespace {
// The map's own units, as the layout places sounds (kd/layout.h), and the editor's 0..1 across and down.
float across(float x) { return std::clamp((x + kMapBounds.x) / (2 * kMapBounds.x), 0.f, 1.f); }
float down(float y) { return std::clamp((y + kMapBounds.y) / (2 * kMapBounds.y), 0.f, 1.f); }

std::string utf8(const juce::String& text) { return text.toStdString(); }

ui::Chain toUi(Chain c) { return static_cast<ui::Chain>(c); }
Chain fromUi(ui::Chain c) { return static_cast<Chain>(c); }

ui::Pattern toUi(const Beat& beat) {
    ui::Pattern out;
    for (std::size_t v = 0; v < beat.patterns.size(); ++v)
        for (std::size_t pad = 0; pad < kPads; ++pad)
            out.variations[v][pad] = beat.patterns[v].steps[pad];
    out.chain = toUi(beat.chain);
    return out;
}

Beat fromUi(const ui::Pattern& pattern) {
    Beat beat;
    for (std::size_t v = 0; v < beat.patterns.size(); ++v)
        for (std::size_t pad = 0; pad < kPads; ++pad)
            for (std::size_t t = 0; t < ui::kSteps; ++t)
                beat.patterns[v].steps[pad][t] = std::min<std::uint8_t>(pattern.variations[v][pad][t], 127);
    beat.chain = fromUi(pattern.chain);
    return beat;
}

// A sound's level across its whole length, from the 192 bins the index keeps of its active part (each the loudest
// sample there, raised to the 0.48 power and scaled to the sound's own peak): the sound's own envelope, its peak at 1.
ui::Peaks envelopePeaks(const Sound& s, std::size_t bins) {
    ui::Peaks out;
    const auto& c = s.clip;
    if (c.frames <= 0 || c.rate <= 0)
        return out;
    out.seconds = static_cast<double>(c.frames) / c.rate;
    out.minMax.assign(2 * bins, 0.f);
    const auto active = static_cast<double>(std::max(1, c.waveEnd - c.waveStart));
    for (std::size_t b = 0; b < bins; ++b) {
        const double from = static_cast<double>(b) * c.frames / static_cast<double>(bins);
        const double to = static_cast<double>(b + 1) * c.frames / static_cast<double>(bins);
        float level = 0;
        for (double at = from; at < to; at += std::max(1.0, active / static_cast<double>(c.wave.size()))) {
            const double into = (at - c.waveStart) / active;
            if (into < 0 || into >= 1)
                continue;
            const auto i = static_cast<std::size_t>(into * static_cast<double>(c.wave.size()));
            level = std::max(level, std::pow(static_cast<float>(c.wave[i]) / 255.f, 1.f / .48f));
        }
        out.minMax[2 * b] = -level;
        out.minMax[2 * b + 1] = level;
    }
    return out;
}

const char* stageName(Stage stage) {
    switch (stage) {
    case Stage::discover:
        return "Reading";
    case Stage::analyze:
        return "Listening";
    case Stage::arrange:
        return "Placing";
    case Stage::save:
        return "Saving";
    case Stage::opening:
        return "Opening";
    case Stage::qualify:
        return "Checking";
    }
    return "";
}
} // namespace

PluginModel::PluginModel(Processor& processor)
    : StudioPluginModel(processor, [](ParamId) { return true; }), browser_(processor.browser()) {
    // What was played with no editor open is not shown.
    processor.meterLeft.takePeak();
    processor.meterRight.takePeak();
    grooves_.reserve(kGrooves.size());
    for (const auto& g : kGrooves) {
        ui::Groove groove;
        groove.name = std::string(g.name);
        const auto steps = grooveSteps(g.a);
        for (std::size_t pad = 0; pad < kPads; ++pad)
            groove.steps[pad] = steps[pad];
        grooves_.push_back(std::move(groove));
    }
    follow();
    browser_.editingParameters = [this] { return editing(); };
}

PluginModel::~PluginModel() {
    browser_.editingParameters = {};
    for (int pad = 0; pad < kPadCount; ++pad)
        processor_.sampler.preview(static_cast<std::size_t>(pad), false);
}

Processor::HistorySnapshot PluginModel::captureSnapshot() const {
    auto s = StudioPluginModel::captureSnapshot();
    s.kit = processor_.kit.get();
    return s;
}

void PluginModel::applySnapshot(const Processor::HistorySnapshot& snapshot) {
    StudioPluginModel::applySnapshot(snapshot);
    processor_.kit.set(snapshot.kit);
}

void PluginModel::refreshVisuals() {
    const auto report = processor_.telemetry.read();
    visuals_.played = report.played;
    visuals_.source = report.source;
    visuals_.modPhase = report.modPhase;
    visuals_.modClock = report.modClock;
    visuals_.modSend = report.modSend;
    visuals_.modTime = report.modTime;
    visuals_.padPosition = report.padPosition;
    grains_ = report.grains;
    grainCount_ = report.grainCount;
    tapShare_ = report.tapShare;
    spectralLevel_ = report.spectralLevel;
    spectralLive_ = report.spectralLive;
    visuals_.padLevel = report.padLevel;
    visuals_.step = report.step;
    visuals_.variation = std::max(0, report.variation);
    visuals_.bpm = report.bpm;
    visuals_.ppq = report.ppq;
    visuals_.sounding = report.sounding;
    visuals_.playing = report.playing;
    visuals_.armed = report.armed;
    visuals_.withHost = report.withHost;
    visuals_.hostPlaying = report.hostPlaying;
    const auto db = [](float peak) { return peak > 0 ? std::max(-100.f, 20.f * std::log10(peak)) : -100.f; };
    visuals_.peakDbLeft = db(processor_.meterLeft.takePeak());
    visuals_.peakDbRight = db(processor_.meterRight.takePeak());
    if (exported_ && *exported_ != browser_.printRevision()) {
        exported_.reset();
        kitExport_ = juce::File();
    }
    follow();
}

// What the editor reads, converted only when the Browser or the kit has changed.
void PluginModel::follow() {
    const auto& session = browser_.session();
    browse_.query = utf8(session.query);
    browse_.families = session.families & ui::kAllFamilies;
    browse_.starredOnly = session.starredOnly;
    browse_.sort = static_cast<ui::SortBy>(session.sort);
    browse_.match = session.match;

    if (const auto* library = browser_.library(); library != mapped_) {
        mapped_ = library;
        // Which saved kits' sounds are missing depends on the map.
        processor_.presets.libraryScan.changed();
        map_.sounds.clear();
        map_.name.clear();
        if (library) {
            map_.name = utf8(library->mapName.isNotEmpty() ? library->mapName : library->location.getFileName());
            map_.sounds.reserve(library->sounds.size());
            for (const auto& s : library->sounds) {
                ui::MapSound m;
                m.x = across(s.point.x);
                m.y = down(s.point.y);
                m.family = static_cast<std::uint8_t>(family(s));
                m.seconds = s.clip.rate > 0 ? static_cast<float>(s.clip.frames) / static_cast<float>(s.clip.rate) : 0.f;
                m.root = s.root;
                m.name = utf8(s.title);
                m.folder = utf8(s.relative.replaceCharacter('\\', '/').upToLastOccurrenceOf("/", false, false));
                map_.sounds.push_back(std::move(m));
            }
        }
        ++map_.revision;
        allShown_.clear();
    }

    browser_.checkFolders();
    bool checking = false;
    if (mapped_) {
        map_.offlineRoots.resize(mapped_->roots.size());
        for (std::size_t i = 0; i < mapped_->roots.size(); ++i) {
            checking |= browser_.checking(mapped_->roots[i]);
            const bool away = browser_.offline(mapped_->roots[i]);
            if (map_.offlineRoots[i] != away) {
                map_.offlineRoots[i] = away;
                ++map_.revision;
            }
        }
    } else
        map_.offlineRoots.clear();
    if (std::exchange(map_.checking, checking) != checking)
        ++map_.revision;
    const auto& results = browser_.results();
    if (browser_.revision() != browserRevision_ || results.data() != resultsAt_ || results.size() != resultsSize_) {
        browserRevision_ = browser_.revision();
        resultsAt_ = results.data();
        resultsSize_ = results.size();
        results_.assign(results.begin(), results.end());
    }

    if (const auto next = toUi(processor_.kit.get().beat); next != pattern_)
        pattern_ = next;

    for (std::size_t pad = 0; pad < kPads; ++pad) {
        if (browser_.renderedPad(pad).source.get() != padPictures_[pad].source) {
            padPictures_[pad] = {};
            ++peaksRevision_;
        }
        if (const auto signature = partialSignature(pad); signature != partialPictures_[pad].signature) {
            partialPictures_[pad].signature = signature;
            ++analysisRevision_;
        }
    }
}

// The model is drawn through the pad's law as it plays (kd::partialTracks); its rows are rounded so that a row
// modulated every frame redraws it only as fast as the picture can show. Spectral's picture changes once, when its
// spectrum is measured.
std::uint64_t PluginModel::partialSignature(std::size_t pad) const {
    const auto audio = browser_.renderedPad(pad);
    hba::core::Fnv1a key;
    key(reinterpret_cast<std::uintptr_t>(audio.source.get()))(std::lround(100 * kd::partialProgress(audio)))(
        kd::padSpectrum(audio) != nullptr);
    const auto& played = playedParams();
    for (const auto field :
         {hba::core::SampleField::wobble, hba::core::SampleField::oddEven, hba::core::SampleField::inharmonic,
          hba::core::SampleField::noise, hba::core::SampleField::formant})
        key(std::lround(200 * played[padParam(static_cast<int>(pad), padField(field))]));
    return key.value();
}

std::vector<hba::kit::engines::Grain> PluginModel::padGrains(int pad) const {
    const auto i = padId(pad);
    if (i == none)
        return {};
    std::vector<hba::kit::engines::Grain> out;
    for (std::size_t g = 0; g < std::min<std::size_t>(grainCount_[i], kReportGrains); ++g) {
        const auto& m = grains_[i][g];
        out.push_back(
            {.at = m.at, .seconds = m.seconds, .level = m.level, .age = m.age, .taper = m.taper, .tap = m.tap});
    }
    return out;
}

std::vector<float> PluginModel::padTapShares(int pad) const {
    const auto i = padId(pad);
    if (i == none || visuals_.padPosition[i] < 0)
        return {};
    return {tapShare_[i].begin(), tapShare_[i].end()};
}

hba::kit::engines::LiveSpectrum PluginModel::padLevels(int pad) const {
    const auto i = padId(pad);
    if (i == none || !spectralLive_[i])
        return {};
    hba::kit::engines::LiveSpectrum out;
    for (std::size_t b = 0; b < kReportBands; ++b) {
        out.hz.push_back(static_cast<float>(hba::dsp::SpectralEngine::reportHz(static_cast<int>(b))));
        out.db.push_back(spectralLevel_[i][b]);
    }
    return out;
}

hba::kit::engines::PartialModel PluginModel::padPartials(int pad) const {
    const auto i = padId(pad);
    if (i == none)
        return {};
    auto& picture = partialPictures_[i];
    if (picture.drawn != picture.signature) {
        picture.drawn = picture.signature;
        constexpr int kColumns = 160;
        const auto audio = browser_.renderedPad(i);
        std::array<float, hba::core::kSampleFieldCount> rows{};
        const auto& played = playedParams();
        for (std::size_t f = 0; f < rows.size(); ++f)
            rows[f] = played[padParam(pad, padField(static_cast<hba::core::SampleField>(f)))];
        auto tracks = kd::partialTracks(audio, rows, kColumns);
        hba::kit::engines::PartialModel model;
        if (audio.source && tracks.progress < 1) {
            model.analysing = true;
            model.progress = tracks.progress;
        }
        for (std::size_t k = 0; k < tracks.hz.size(); ++k)
            model.partials.push_back({std::move(tracks.hz[k]), std::move(tracks.level[k])});
        picture.model = std::move(model);
    }
    return picture.model;
}

std::shared_ptr<const hba::dsp::hit::Cells> PluginModel::padSpectrum(int pad) const {
    const auto i = padId(pad);
    return i == none ? nullptr : kd::padSpectrum(browser_.renderedPad(i));
}

std::vector<hba::kit::PresetInfo> PluginModel::presets() const {
    auto list = StudioPluginModel::presets();
    const auto& all = processor_.presets.all();
    for (std::size_t i = 0; i < list.size() && i < all.size(); ++i) {
        const auto& kit = all[i].kit;
        if (std::ranges::any_of(kit.pads, [](const KitPad& pad) { return pad.fill; })) {
            list[i].remark = "Recipe";
        } else if (const int n = browser_.missing(kit); n > 0) {
            list[i].remark = std::to_string(n) + " missing";
            list[i].warns = true;
        }
    }
    return list;
}

void PluginModel::setBrowse(const ui::BrowseState& state) {
    const auto query = juce::String::fromUTF8(state.query.c_str());
    if (query != browser_.session().query)
        browser_.filter(query);
    if (state.families != browser_.families())
        browser_.families(state.families & ui::kAllFamilies);
    if (state.starredOnly != browser_.starredOnly())
        browser_.starredOnly(state.starredOnly);
    if (static_cast<Sort>(state.sort) != browser_.sort())
        browser_.sort(static_cast<Sort>(state.sort));
    if (state.match != browser_.session().match)
        browser_.focus(state.match);
    follow();
}

std::span<const std::uint8_t> PluginModel::shown() const {
    const auto mask = browser_.visibility();
    if (!mask.empty() || map_.sounds.empty())
        return mask;
    // No filter yet: every sound shows.
    if (allShown_.size() != map_.sounds.size())
        allShown_.assign(map_.sounds.size(), 1);
    return allShown_;
}

std::array<int, ui::kFamilyCount> PluginModel::familyCounts() const {
    std::array<int, ui::kFamilyCount> out{};
    const auto& counts = browser_.familyCounts();
    for (std::size_t f = 0; f < out.size() && f < counts.size(); ++f)
        out[f] = static_cast<int>(counts[f]);
    return out;
}

void PluginModel::pin(ui::SoundId sound, bool play) {
    if (sound != ui::kNoSound)
        browser_.pin(sound, play);
}

bool PluginModel::stepPinned(int delta) {
    if (delta == 0 || !browser_.canStep(delta))
        return false;
    browser_.history(delta);
    return true;
}

std::vector<ui::Neighbour> PluginModel::nearby() const {
    std::vector<ui::Neighbour> out;
    const auto& group = browser_.group();
    for (std::size_t slot = 1; slot < group.size(); ++slot)
        if (group[slot] != none)
            out.push_back({toSound(group[slot]), browser_.distance(slot)});
    return out;
}

void PluginModel::listen(ui::SoundId sound) {
    if (sound != ui::kNoSound)
        browser_.listen(sound);
}

ui::Peaks PluginModel::soundPeaks(ui::SoundId sound) const {
    const auto* s = browser_.sound(sound);
    return s ? envelopePeaks(*s, kPeakBins) : ui::Peaks{};
}

ui::MapView PluginModel::mapView() const {
    const auto& s = browser_.session();
    return {s.zoom, (s.x + 1.f) * .5f, (s.y + 1.f) * .5f};
}

void PluginModel::setMapView(const ui::MapView& view) {
    browser_.position(view.zoom, view.x * 2.f - 1.f, view.y * 2.f - 1.f);
}

void PluginModel::revealSound(ui::SoundId sound) {
    if (const auto* s = browser_.sound(sound))
        s->path.revealToUser();
}

void PluginModel::copySoundPath(ui::SoundId sound) {
    if (const auto* s = browser_.sound(sound))
        juce::SystemClipboard::copyTextToClipboard(s->path.getFullPathName());
}

void PluginModel::dragSoundOut(ui::SoundId sound) {
    if (const auto* s = browser_.sound(sound); s && !map_.offline(sound) && s->path.existsAsFile())
        hba::host::dragExternalFile(s->path, dragSource_);
}

ui::ScanStatus PluginModel::scan() const {
    ui::ScanStatus out;
    out.notice = utf8(browser_.notice());
    out.rebuild = browser_.canRebuild();
    out.retry = browser_.canRetry();
    if (const auto progress = browser_.progress()) {
        out.scanning = true;
        out.done = progress->count > 0 ? static_cast<float>(progress->done) / static_cast<float>(progress->count) : 0.f;
        out.stage = stageName(progress->stage);
        out.map = utf8(progress->map);
    }
    return out;
}

void PluginModel::chooseFolder() {
    chooser_ = std::make_unique<juce::FileChooser>("Choose a folder of sounds to map",
                                                   juce::File::getSpecialLocation(juce::File::userMusicDirectory));
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this](const juce::FileChooser& chosen) {
                              const auto folder = chosen.getResult();
                              if (folder != juce::File{})
                                  browser_.createMap({}, {folder});
                          });
}

std::vector<ui::MapEntry> PluginModel::maps() const {
    std::vector<ui::MapEntry> out;
    const auto open = browser_.session().mapId;
    const auto catalog = browser_.maps().list();
    browser_.checkFolders(catalog);
    for (const auto& m : catalog) {
        ui::MapEntry e;
        e.id = utf8(m.id);
        e.name = utf8(m.name);
        for (const auto& root : m.roots) {
            const bool offline = browser_.offline(root);
            e.offline += offline ? 1 : 0;
            e.checking |= browser_.checking(root);
            e.folders.push_back((offline ? "[Offline] " : "") + utf8(root.getFullPathName()));
        }
        e.sounds = static_cast<int>(m.count);
        e.open = m.id == open;
        out.push_back(std::move(e));
    }
    return out;
}

void PluginModel::removeMap(const std::string& id) {
    const auto map = juce::String::fromUTF8(id.c_str());
    if (const auto progress = browser_.progress(); progress && progress->map == map)
        return;
    browser_.removeMap(map);
}

ui::PadSound PluginModel::padSound(int pad) const {
    ui::PadSound out;
    const auto i = padId(pad);
    if (i == none)
        return out;
    out.locked = processor_.kit.get().pads[i].locked;
    if (const auto* s = browser_.padSource(i)) {
        out.sound = toSound(browser_.padSound(i));
        out.name = utf8(s->title.isNotEmpty() ? s->title : s->path.getFileNameWithoutExtension());
        out.family = static_cast<int>(family(*s));
        out.frames = static_cast<double>(s->clip.frames);
        out.seconds = s->clip.rate > 0 ? out.frames / s->clip.rate : 0.0;
        out.unavailable = browser_.padUnavailable(i);
        out.loading = browser_.kitBusy() && !browser_.renderedPad(i).source;
    } else if (const auto& saved = processor_.kit.get().pads[i]; !saved.sha256.empty()) {
        out.name = saved.sound.empty() ? "Unknown sample" : saved.sound;
        out.missing = true;
    }
    return out;
}

ui::Peaks PluginModel::padPeaks(int pad) const {
    const auto i = padId(pad);
    if (i == none)
        return {};
    const auto audio = browser_.renderedPad(i);
    auto& picture = padPictures_[i];
    if (audio.source.get() != picture.source || (audio.source && picture.peaks.empty())) {
        picture.source = audio.source.get();
        picture.peaks.minMax = kd::padPeaks(audio, kPeakBins);
        picture.peaks.seconds = audio.rate > 0 ? static_cast<double>(audio.frames) / audio.rate : 0.0;
    }
    return picture.peaks;
}

bool PluginModel::assign(int pad, ui::SoundId sound) {
    const auto i = padId(pad);
    if (i == none || processor_.kit.get().pads[i].locked || !browser_.sound(sound))
        return false;
    browser_.assign(i, sound);
    return browser_.padSound(i) == sound;
}

void PluginModel::chooseSample(int pad) {
    if (padId(pad) == none || padSound(pad).locked)
        return;
    chooser_ = std::make_unique<juce::FileChooser>("Load a sample on pad " + juce::String(pad + 1), juce::File{},
                                                   hba::host::audioFileWildcards());
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this, pad, revision = processor_.kit.revision()](const juce::FileChooser& chosen) {
                              if (revision == processor_.kit.revision())
                                  assignFile(pad, utf8(chosen.getResult().getFullPathName()));
                          });
}

bool PluginModel::assignFile(int pad, const std::string& path) {
    const auto i = padId(pad);
    const auto name = juce::String::fromUTF8(path.c_str());
    if (i == none || !hba::host::isAudioFile(path) || !juce::File::isAbsolutePath(name))
        return false;
    const auto ticket = browser_.assignFile(i, juce::File(name));
    if (!ticket)
        return false;
    dropTicket_ = ticket;
    return true;
}

int PluginModel::takeDroppedPad() {
    if (dropTicket_ != 0)
        if (const auto pad = browser_.readyDrop(dropTicket_)) {
            dropTicket_ = 0;
            if (*pad != none)
                return static_cast<int>(*pad);
        }
    return -1;
}

void PluginModel::strike(int pad, float velocity) {
    dropTicket_ = 0;
    if (const auto i = padId(pad); i != none)
        processor_.sampler.preview(i, true, velocity);
}

void PluginModel::release(int pad) {
    if (const auto i = padId(pad); i != none)
        processor_.sampler.preview(i, false);
}

void PluginModel::askPadPrint(int pad) {
    if (const auto i = padId(pad); i != none)
        browser_.askPrint(i);
}

void PluginModel::dragPadOut(int pad) {
    const auto i = padId(pad);
    if (i == none)
        return;
    if (const auto file = browser_.padFile(i); file.existsAsFile())
        hba::host::dragExternalFile(file, dragSource_);
    else
        browser_.askPrint(i);
}

void PluginModel::setPattern(const ui::Pattern& pattern) {
    browser_.setBeat(fromUi(pattern));
    pattern_ = toUi(processor_.kit.get().beat);
}

juce::File PluginModel::kitFolder() const {
    return exportState(ui::ExportKind::kit) == ui::ExportState::ready ? browser_.exportState().folder : juce::File();
}

ui::ExportState PluginModel::exportState(ui::ExportKind kind) const {
    switch (kind) {
    case ui::ExportKind::midi:
    case ui::ExportKind::wav:
        switch (kind == ui::ExportKind::midi ? browser_.pattern() : browser_.print(Browser::kBeatPrint)) {
        case Browser::Print::ready:
            return ui::ExportState::ready;
        case Browser::Print::working:
            return ui::ExportState::working;
        case Browser::Print::failed:
            return ui::ExportState::failed;
        case Browser::Print::none:
            return ui::ExportState::idle;
        }
        return ui::ExportState::idle;
    case ui::ExportKind::kit: {
        const auto state = browser_.exportState();
        if (state.running)
            return ui::ExportState::working;
        if (kitFolderFailed_ || state.error.isNotEmpty())
            return ui::ExportState::failed;
        return kitExport_ != juce::File() && state.folder.isDirectory() ? ui::ExportState::ready
                                                                        : ui::ExportState::idle;
    }
    }
    return ui::ExportState::idle;
}

void PluginModel::renderExport(ui::ExportKind kind) {
    if (kind == ui::ExportKind::midi)
        browser_.askPattern();
    if (kind == ui::ExportKind::wav)
        browser_.askPrint(Browser::kBeatPrint);
    if (kind != ui::ExportKind::kit)
        return;
    if (browser_.exportState().running)
        return;
    // A folder of its own each time: the export never writes over a file, and a drag may still be reading the last.
    const auto exports = hba::host::exportFolder("Kindred");
    if (exports == juce::File())
        return renderKit({});
    const auto kits = exports.getChildFile("Kits");
    for (const auto& old : kits.findChildFiles(juce::File::findDirectories, false))
        if (old != kitExport_ &&
            old.getLastModificationTime() < juce::Time::getCurrentTime() - juce::RelativeTime::days(1))
            old.deleteRecursively();
    renderKit(kits);
}

void PluginModel::renderKit(const juce::File& kits) {
    if (browser_.exportState().running)
        return;
    kitExport_ = juce::File();
    exported_.reset();
    kitFolderFailed_ = kits == juce::File() || hba::host::ensureDirectory(kits).failed();
    if (kitFolderFailed_)
        return;
    const auto folder = kits.getChildFile(juce::Uuid().toString());
    if (browser_.exportKit(folder)) {
        kitExport_ = folder;
        exported_ = browser_.printRevision();
    }
}

void PluginModel::dragExport(ui::ExportKind kind) {
    juce::File file;
    switch (kind) {
    case ui::ExportKind::midi:
        file = browser_.patternFile();
        if (!file.existsAsFile())
            browser_.askPattern();
        break;
    case ui::ExportKind::wav:
        file = browser_.beatFile();
        if (!file.existsAsFile())
            browser_.askPrint(Browser::kBeatPrint);
        break;
    case ui::ExportKind::kit:
        file = kitFolder();
        break;
    }
    if (file.exists())
        hba::host::dragExternalFile(file, dragSource_);
}

} // namespace kd
