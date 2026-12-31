// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// A model for the off-screen harness and the UI tests: a library of six hundred sounds in the thirteen families,
// placed, named and drawn the same on every run (seeded), the nine pads filled from it, a pattern, and a clock that
// plays the pattern and each strike so the pictures move. The Motion modulators and the matrix run as the engine runs
// them (hba/core/motion.h), so a route moves what it reaches. It counts host gestures and open pattern edits, so a
// script can check none is left open.
#pragma once

#include "kd/ui/model.h"

#include <hba/core/midi_learn.h>
#include <hba/kit/snapshot_gestures.h>

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace kd::ui {

class FakeModel final : public hba::kit::SnapshotGestures<Model> {
  public:
    FakeModel();

    float get(ParamId id) const override { return params_[id]; }
    void set(ParamId id, float real) override { params_.set(id, real); }

    ModRoute modRoute(int slot) const override { return routes_[static_cast<std::size_t>(slot)]; }
    void setModRoute(int slot, const ModRoute& route) override { routes_[static_cast<std::size_t>(slot)] = route; }
    hba::dsp::Curve modCurve(int mod) const override { return curves_[static_cast<std::size_t>(mod)]; }
    void setModCurve(int mod, const hba::dsp::Curve& curve) override { curves_[static_cast<std::size_t>(mod)] = curve; }
    std::string macroName(int k) const override { return names_[static_cast<std::size_t>(k)]; }
    void setMacroName(int k, const std::string& name) override { names_[static_cast<std::size_t>(k)] = name; }

    const Visuals& visuals() const override { return visuals_; }
    void refreshVisuals() override; // a sixtieth of a second on the clock

    std::string presetName() const override { return name_; }
    std::vector<PresetInfo> presets() const override;
    void loadPreset(int index) override;
    void stepPreset(int delta) override;
    void savePreset() override {}
    std::vector<std::string> favourites() const override { return favourites_; }
    bool setFavourites(const std::vector<std::string>& keys) override {
        favourites_ = keys;
        return true;
    }
    std::vector<hba::kit::Shape> userShapes() const override { return shapes_.shapes; }
    bool setUserShapes(const std::vector<hba::kit::Shape>& shapes) override {
        shapes_.shapes = shapes;
        return true;
    }
    hba::kit::ShapeLibrary shapeLibrary() const override { return shapes_; }
    bool setShapeLibrary(const hba::kit::ShapeLibrary& library) override {
        shapes_ = library;
        return true;
    }
    hba::core::MidiLearn* midiLearn() const override { return &learn_; }

    // The map and the browser.
    const MapData& map() const override { return map_; }
    const BrowseState& browse() const override { return browse_; }
    void setBrowse(const BrowseState& state) override;
    std::span<const std::uint8_t> shown() const override { return shown_; }
    const std::vector<SoundId>& results() const override { return results_; }
    std::array<int, kFamilyCount> familyCounts() const override { return counts_; }
    bool starred(SoundId sound) const override { return sound < starred_.size() && starred_[sound] != 0; }
    void star(SoundId sound, bool on) override;
    int starredCount() const override { return starredCount_; }
    SoundId pinned() const override { return pinned_; }
    void pin(SoundId sound, bool play) override;
    bool stepPinned(int delta) override;
    std::vector<Neighbour> nearby() const override;
    void listen(SoundId sound) override;
    void stopListening() override { listening_ = kNoSound; }
    SoundId listening() const override { return listening_; }
    Peaks soundPeaks(SoundId sound) const override;
    MapView mapView() const override { return view_; }
    void setMapView(const MapView& view) override { view_ = view; }

    // Maps: three made already, one more from "Map a Folder" (always "New Folder"). A mapping takes three seconds on
    // the clock and leaves a notice that two files could not be read; every map is the same six hundred sounds.
    ScanStatus scan() const override { return scan_; }
    void dismissNotice() override {
        scan_.notice.clear();
        scan_.rebuild = false;
        scan_.retry = false;
    }
    void retrySamples() override {
        dismissNotice();
        map_.offlineRoots.clear();
        ++map_.revision;
        maps_[0].offline = 0;
        maps_[0].folders = {"Samples/Drums", "Samples/One shots"};
        for (auto& pad : pads_)
            pad.unavailable = false;
    }
    void rebuildMap() override;
    void chooseFolder() override;
    void rescan() override;
    std::vector<MapEntry> maps() const override { return maps_; }
    void openMap(const std::string& id) override;
    void refreshMap(const std::string& id) override;
    void removeMap(const std::string& id) override;
    void cancelScan() override;

    // The pads.
    PadSound padSound(int pad) const override { return pads_[static_cast<std::size_t>(pad)]; }
    Peaks padPeaks(int pad) const override { return soundPeaks(pads_[static_cast<std::size_t>(pad)].sound); }
    bool assign(int pad, SoundId sound) override;
    void clearPad(int pad) override;
    void lockPad(int pad, bool locked) override { pads_[static_cast<std::size_t>(pad)].locked = locked; }
    void swapPads(int a, int b) override;
    void copyPad(int pad) override { clipboard_ = pads_[static_cast<std::size_t>(pad)]; }
    bool canPaste() const override { return !clipboard_.empty(); }
    void pastePad(int pad) override;
    void newKit() override;
    void rollPad(int pad) override;
    void dragPadOut(int pad) override { draggedOut_ = pad; }
    void strike(int pad, float velocity) override;
    void release(int pad) override;
    // Stand-ins for what the engines report, drawn from each sound's own recipe: grains around the head, a partial
    // model that takes a moment to make after a sound is assigned, the measured spectrum of the same partials, and
    // that spectrum's column at the head as the frame Spectral sounds.
    std::vector<hba::kit::engines::Grain> padGrains(int pad) const override;
    std::vector<float> padTapShares(int pad) const override;
    hba::kit::engines::PartialModel padPartials(int pad) const override;
    std::shared_ptr<const hba::dsp::hit::Cells> padSpectrum(int pad) const override;
    hba::kit::engines::LiveSpectrum padLevels(int pad) const override;
    std::uint64_t analysisRevision() const override { return analysisRevision_; }

    // The pattern and the transport.
    const Pattern& pattern() const override { return pattern_; }
    void setPattern(const Pattern& pattern) override { pattern_ = pattern; }
    void beginPatternEdit() override { gesture(patternOpen_, true); }
    void endPatternEdit() override { gesture(patternOpen_, false); }
    const std::vector<Groove>& grooves() const override { return grooves_; }
    void setPlaying(bool playing) override;
    ExportState exportState(ExportKind kind) const override { return exports_[static_cast<std::size_t>(kind)]; }
    void renderExport(ExportKind kind) override;
    void dragExport(ExportKind kind) override { draggedExport_ = static_cast<int>(kind); }

    // For the harness.
    bool loadFile(const std::string& path);
    void setParamLive(ParamId id, float real) { set(id, real); }
    int openGestures() const noexcept { return SnapshotGestures::openGestures() + (patternOpen_ ? 1 : 0); }
    // The harness's own keys for `expect` and `print` (snapshot.cpp).
    std::optional<float> value(const std::string& key) const;
    void play(bool on) { setPlaying(on); }

  private:
    bool mpeOn_ = false;
    struct Sound {
        std::array<float, 6> features{}; // what "near" compares beside the place on the map
        std::uint32_t seed = 0;
        float attack = 0.002f, decay = 0.3f, body = 0.5f, noise = 0.3f;
    };

    void buildLibrary();
    void startEmpty();
    void refilter();
    void fillKit(std::uint32_t seed);
    SoundId pickNear(int family, SoundId around, std::uint32_t& seed) const;
    double distance(SoundId a, SoundId b, Match match) const;
    PadSound padFrom(SoundId sound) const;
    const std::vector<hba::kit::engines::Partial>& partialsOf(SoundId sound) const;
    void followAnalysis();
    void startScan(const std::string& id);
    void followScan();
    MapEntry* mapNamed(const std::string& id);

    MapData map_;
    std::vector<MapEntry> maps_;
    ScanStatus scan_;
    int foldersChosen_ = 0;
    std::vector<Sound> sounds_;
    BrowseState browse_;
    std::vector<std::uint8_t> shown_, starred_;
    std::vector<SoundId> results_, history_;
    std::array<int, kFamilyCount> counts_{};
    int starredCount_ = 0;
    std::size_t historyAt_ = 0;
    SoundId pinned_ = kNoSound, listening_ = kNoSound;
    double listenedAt_ = 0.0;
    MapView view_;
    mutable std::map<SoundId, Peaks> peaks_;
    mutable std::map<SoundId, std::vector<hba::kit::engines::Partial>> partials_;
    mutable std::map<SoundId, std::shared_ptr<const hba::dsp::hit::Cells>> spectra_;
    std::array<SoundId, kPadCount> analysed_{};       // the sound each pad's model was made from
    std::array<double, kPadCount> analysisStarted_{}; // when it began, on the clock
    std::uint64_t analysisRevision_ = 1;

    std::array<PadSound, kPadCount> pads_{};
    PadSound clipboard_;
    int draggedOut_ = -1; // the pad last dragged out of the window
    Pattern pattern_;
    std::vector<Groove> grooves_;
    std::array<ExportState, 3> exports_{};
    std::array<double, 3> exportDue_{}; // when a render under way is done, on the clock
    int draggedExport_ = -1;            // the export last dragged out
    std::array<bool, kPadCount> held_{};
    std::array<float, kPadCount> velocity_{};

    Params params_ = Params::defaults();
    ModRoutes routes_ = defaultRoutes();
    ModCurves curves_ = defaultModCurves();
    MacroNames names_ = defaultMacroNames();
    std::vector<std::string> favourites_;
    hba::kit::ShapeLibrary shapes_;
    std::string name_ = "Init";
    int preset_ = 0;
    Visuals visuals_{};
    double now_ = 0.0, ppq_ = 0.0;
    bool playing_ = false, patternOpen_ = false;
    // A host's transport for the pattern to follow, once a script starts from "host:stopped", "host:running" or
    // "host:waiting"; Play pressed while it is stopped plays the pattern free.
    bool hostPresent_ = false, hostRunning_ = false, free_ = false;
    std::uint32_t rolls_ = 1;

    mutable hba::core::MidiLearn learn_{[] {
                                            std::vector<std::string> keys;
                                            for (const auto& s : kParams)
                                                keys.emplace_back(s.key);
                                            return keys;
                                        }(),
                                        {hba::core::kModWheelCc, hba::core::kSustainCc, hba::core::kSlideCc},
                                        [] {
                                            std::vector<hba::core::MidiLearn::Refused> refused;
                                            for (const auto& s : kParams)
                                                if (!s.automatable)
                                                    refused.push_back({std::string(s.key), hba::core::kNotAutomated});
                                            return refused;
                                        }()};
};

} // namespace kd::ui
