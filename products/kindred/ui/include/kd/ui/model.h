// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Everything Kindred's editor knows about the outside world: the parameter table, the matrix and the Motion
// modulators through the studio kit (hba/kit/typed_model.h), and Kindred's own document as plain data, no JUCE: the
// map of sounds and what the browser shows of it, the nine pads' sounds, the pattern, the transport, the files a
// drag hands to the host, and what the engine reported. The plug-in implements it as a thin adapter over its Browser
// and processor; the off-screen harness implements it over a synthetic library (ui/tools/fake_model.h).
//
// Every call is on the message thread. Each edit of the document (a pad's sound, a lock, a pattern press) is one
// undo step; between beginPatternEdit and endPatternEdit (one press in the grid) the pattern's sets are one.
#pragma once

#include <hba/dsp/lane_math.h>
#include <hba/kit/sample_engine.h>
#include <hba/kit/typed_model.h>

#include "kd/model.h"
#include "kd/modulation.h"
#include "kd/param_help.h"
#include "kd/params.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace kd::ui {

using PresetInfo = hba::kit::PresetInfo;

// A sound in the map: its index there. The map's order never changes while its revision stays.
using SoundId = std::uint32_t;
inline constexpr SoundId kNoSound = std::numeric_limits<SoundId>::max();

// The thirteen families the map colours, the legend filters and the list names (the plug-in's kd::Family, in its
// order: the model's seventeen labels fold into them).
inline constexpr int kFamilyCount = 13;
inline constexpr std::array<std::string_view, kFamilyCount> kFamilyNames{
    "Kicks",  "Snares", "Claps", "Hats",  "Toms",   "Percussion", "Bass",
    "Synths", "Piano",  "Harp",  "Winds", "Guitar", "Pitched"};
inline constexpr std::uint32_t kAllFamilies = (1u << kFamilyCount) - 1u;
constexpr std::uint32_t familyBit(int family) noexcept { return 1u << static_cast<unsigned>(family); }

// A sound as the map places it.
struct MapSound {
    float x = 0.0f, y = 0.0f; // where the map puts it, 0..1 across and down
    std::uint8_t family = 0;  // into kFamilyNames
    float seconds = 0.0f;     // its length
    std::string name;         // its title, as the list and the card show it ("Kick 014")
    std::string folder;       // the folder it sits in, relative to the map's root ("Drums/Kicks")
    std::size_t root{};
};

// The map: every sound, laid out. `revision` changes whenever any of it does (a new map, a rescan).
struct MapData {
    std::uint64_t revision = 0;
    std::string name; // "Studio", or the folder's
    std::vector<MapSound> sounds;
    std::vector<bool> offlineRoots;
    bool checking{};
    bool offline(SoundId id) const {
        return id < sounds.size() && sounds[id].root < offlineRoots.size() && offlineRoots[sounds[id].root];
    }
    std::string_view status() const {
        if (checking)
            return "Checking folders";
        const auto n = std::count(offlineRoots.begin(), offlineRoots.end(), true);
        return n == 0 ? "" : static_cast<std::size_t>(n) == offlineRoots.size() ? "Offline" : "Partly offline";
    }
};

// How the results list is ordered. Map order walks the map so sounds that sit together sit together in the list.
enum class SortBy : std::uint8_t { map, name, family, length };
inline constexpr std::array<std::string_view, 4> kSortNames{"Map order", "Name", "Family", "Length"};
// What "near" means: the whole sound, its attack, body or tail, a variation of it, or the same instrument
// (kd::Match, which the model ranks with).
inline constexpr std::array<std::string_view, 6> kMatchNames{"Overall", "Attack",  "Body",
                                                             "Tail",    "Variety", "Instrument"};

// What the map and the list let through, and how the list is ordered: the session keeps it.
struct BrowseState {
    std::string query;                     // every word must match a sound's name, folder or family
    std::uint32_t families = kAllFamilies; // familyBit for each family shown
    bool starredOnly = false;
    SortBy sort = SortBy::map;
    Match match = Match::overall;
    bool operator==(const BrowseState&) const = default;
};

// Where the map is looking: the centre of the view in map units and how far in (1 shows the whole map).
struct MapView {
    float zoom = 1.0f;
    float x = 0.5f, y = 0.5f;
    bool operator==(const MapView&) const = default;
};

// A neighbour of the pinned sound and how far it sits from it in the current match (below 0: not measured).
struct Neighbour {
    SoundId sound = kNoSound;
    float distance = -1.0f;
};

// A sound's peaks for a picture: `bins` min/max pairs across the whole sound, -1..1, left channel's then the fold of
// both. Empty while it is being read.
struct Peaks {
    std::vector<float> minMax; // min, max, min, max ...
    double seconds = 0.0;
    std::size_t bins() const { return minMax.size() / 2; }
    bool empty() const { return minMax.empty(); }
};

// A pad's sound. `sound` is the map's when it came from the map, kNoSound for a file dropped from outside it.
struct PadSound {
    SoundId sound = kNoSound;
    std::string name; // empty: the pad is empty
    int family = -1;  // into kFamilyNames, -1 unknown
    double seconds = 0.0;
    double frames = 0.0; // its length in its own samples: the region's shortest length is read in these
    bool locked = false; // New kit leaves it as it is
    bool unavailable = false;
    bool missing = false;
    bool loading = false;
    bool empty() const { return name.empty(); }
};

// The pattern, the kit's document beside its parameters: two variations of sixteen steps for each pad, each step's
// velocity 1..127 (0 off), and the chain that plays them.
inline constexpr int kSteps = 16;
inline constexpr int kVariations = 2;
using StepRow = std::array<std::uint8_t, kSteps>;
using Variation = std::array<StepRow, kPadCount>;
enum class Chain : std::uint8_t { a, b, ab, aaab };
inline constexpr std::array<std::string_view, 4> kChainNames{"A", "B", "A B", "A A A B"};
struct Pattern {
    std::array<Variation, kVariations> variations{};
    Chain chain = Chain::a;
    bool operator==(const Pattern&) const = default;
};
// A factory groove the Pattern page's menu loads into the variation shown.
struct Groove {
    std::string name;
    Variation steps{};
};

// The files a drag hands to the host: the pattern as MIDI, the beat played by the kit as WAV, the kit's sounds as a
// folder.
enum class ExportKind : std::uint8_t { midi, wav, kit };
enum class ExportState : std::uint8_t { idle, working, ready, failed };

// What the editor reads once a frame (refreshVisuals): the engine's report and the meter.
constexpr std::array<float, kPadCount> silentPads() {
    std::array<float, kPadCount> a{};
    a.fill(-1.0f);
    return a;
}

struct Visuals {
    std::array<float, kParamCount> played{};     // each parameter as played (routes applied)
    std::array<float, kModSourceCount> source{}; // each source's level
    std::array<float, kModCount> modPhase{};     // each Motion modulator's phase 0..1
    std::array<double, kModCount> modClock{};    // ... its clock (quarter notes, or seconds when free)
    std::array<float, kModCount> modSend{};      // ... what it sends, -1..1
    std::array<hba::dsp::LaneTime, kModCount> modTime{};
    std::array<float, kPadCount> padPosition = silentPads(); // each pad's play head, a fraction of its file; -1 silent
    std::array<float, kPadCount> padLevel{};                 // how loud each pad sounds, 0..1
    int step = -1;                                           // the pattern's step playing, -1 stopped
    int variation = 0;                                       // the variation it plays
    double bpm = 96.0;
    double ppq = 0.0;                                  // the host's position (quarter notes)
    bool sounding = false;                             // a pad sounds or the pattern plays
    bool playing = false;                              // the pattern plays
    bool armed = false;                                // Play has armed it; following the host it may be waiting
    bool withHost = false;                             // it plays locked to the host's transport
    bool hostPlaying = false;                          // the host's transport runs
    float peakDbLeft = -100.0f, peakDbRight = -100.0f; // sample peaks since the last read
};

// How far a scan has come, while one runs.
struct ScanStatus {
    bool scanning = false;
    float done = 0.0f;  // 0..1
    std::string stage;  // "Reading", "Listening", "Placing"
    std::string notice; // a warning to show until it is dismissed, empty for none
    std::string map;    // the id of the map being made or made again
    bool retry = false;
    bool rebuild = false; // the notice is of damaged map data that rebuildMap() makes again
};

// A map: the sounds of one or more folders, each heard and placed by how it sounds. One is open on the stage.
struct MapEntry {
    std::string id, name;
    std::vector<std::string> folders;
    int sounds = 0;
    bool open = false;
    int offline = 0;
    bool checking{};
};

// What the studio kit reads of Kindred beyond its tables (hba/kit/typed_model.h).
struct Kit {
    using Matrix = kd::Matrix;
    using Params = kd::Params;
    using Motion = kd::MotionTraits;
    static constexpr auto& help = kParamHelp;
    static constexpr int macros = kMacroCount;
    static void engrave(const hba::kit::Engrave<ParamId>& engrave);
    static Params rest(const Params& set, const ModRoutes& routes, const ModSourceValues& sources);
};

class Model : public hba::kit::TypedModel<Model, Kit> {
  public:
    ~Model() override = default;

    // The Motion modulators' drawn curves (beginCurveEdit, then set as the hand moves).
    virtual hba::dsp::Curve modCurve(int mod) const = 0;
    virtual void setModCurve(int mod, const hba::dsp::Curve& curve) = 0;

    virtual const Visuals& visuals() const = 0;

    // ---- The map and what the browser shows of it.
    virtual const MapData& map() const = 0;
    virtual const BrowseState& browse() const = 0;
    virtual void setBrowse(const BrowseState& state) = 0;
    // Each sound: 1 when the search, the families and the starred filter all let it through. As long as the map.
    virtual std::span<const std::uint8_t> shown() const = 0;
    // The shown sounds in the chosen order, and how many of each family the search and the starred filter let
    // through (what each legend chip would show).
    virtual const std::vector<SoundId>& results() const = 0;
    virtual std::array<int, kFamilyCount> familyCounts() const = 0;
    // Changes whenever the counts, the shown sounds or the pin's neighbours do, which a worker may finish after the
    // browse state that asked for them; what draws them keys on it.
    virtual std::uint64_t browseRevision() const { return 0; }
    virtual bool starred(SoundId sound) const = 0;
    virtual void star(SoundId sound, bool on) = 0;
    virtual int starredCount() const = 0;

    // The pinned sound and its neighbours in the current match, nearest first.
    virtual SoundId pinned() const = 0;
    virtual void pin(SoundId sound, bool play) = 0;
    // Back or forward through the sounds pinned before; false when there is none that way.
    virtual bool stepPinned(int delta) = 0;
    virtual std::vector<Neighbour> nearby() const = 0;

    // Plays a sound on its own (the audition voice), and stops it. listening() is the one playing, else kNoSound.
    virtual void listen(SoundId sound) = 0;
    virtual void stopListening() = 0;
    virtual SoundId listening() const = 0;
    // Rises whenever peaks that were still being read arrive, so what drew them empty draws them again.
    virtual std::uint64_t peaksRevision() const { return 0; }
    virtual Peaks soundPeaks(SoundId sound) const = 0;

    virtual MapView mapView() const = 0;
    virtual void setMapView(const MapView& view) = 0;

    // The operating system's own: show the file in its folder, put its path on the clipboard, drag it out of the
    // window as a file (the plug-in: hba::host::dragExternalFile).
    virtual void revealSound(SoundId /*sound*/) {}
    virtual void copySoundPath(SoundId /*sound*/) {}
    virtual void dragSoundOut(SoundId /*sound*/) {}

    virtual ScanStatus scan() const { return {}; }
    virtual void dismissNotice() {}
    // Reads and analyses every sound of the damaged map's folders again; nothing unless scan() says it would help.
    virtual void rebuildMap() {}
    virtual void retrySamples() {}
    // Asks for a folder and maps it (the plug-in: an asynchronous chooser), and maps the same folder again.
    virtual void chooseFolder() {}
    virtual void rescan() {}
    // The maps made so far; open one on the stage, map one's folders again, forget one (its index only: the sounds
    // stay where they are), and stop the mapping under way.
    virtual std::vector<MapEntry> maps() const { return {}; }
    virtual void openMap(const std::string& /*id*/) {}
    virtual void refreshMap(const std::string& /*id*/) {}
    virtual void removeMap(const std::string& /*id*/) {}
    virtual void cancelScan() {}

    // ---- The pads.
    virtual PadSound padSound(int pad) const = 0;
    // The pad's file's peaks: the Sample page and the plates draw the region over these.
    virtual Peaks padPeaks(int pad) const = 0;
    // What the Engine tab's pictures draw (hba/kit/sample_engine.h); each has a default so a model can come before
    // its engine reports it. The grains a Granular pad plays now, from the engine's report: empty while it is silent.
    virtual std::vector<hba::kit::engines::Grain> padGrains(int /*pad*/) const { return {}; }
    // The share of its grains each tap of a Granular pad lays now, head first (Report::tapShare): empty while it is
    // silent.
    virtual std::vector<float> padTapShares(int /*pad*/) const { return {}; }
    // Additive's model of the pad's sound, analysed when a sound is assigned or Additive chosen: `analysing`, with
    // its progress, until it is made.
    virtual hba::kit::engines::PartialModel padPartials(int /*pad*/) const { return {}; }
    // The pad's sound measured as frequency over time (hba/dsp/hit_grid.h: measure, then toDb re its loudest cell)
    // over its whole length; null while it is measured.
    virtual std::shared_ptr<const hba::dsp::hit::Cells> padSpectrum(int /*pad*/) const { return nullptr; }
    // The newest frame a Spectral pad sounds now, from the engine's report: empty while it is silent.
    virtual hba::kit::engines::LiveSpectrum padLevels(int /*pad*/) const { return {}; }
    // Changes whenever any pad's padPartials or padSpectrum does, an analysis's progress included.
    virtual std::uint64_t analysisRevision() const { return 0; }
    // Each is one undo step. assign and assignFile refuse a locked pad (false); a file is decoded as every product
    // decodes one (hba/host/audio_file_loader.h).
    virtual bool assign(int pad, SoundId sound) = 0;
    virtual bool assignFile(int /*pad*/, const std::string& /*path*/) { return false; }
    virtual void chooseSample(int /*pad*/) {}
    virtual int takeDroppedPad() { return -1; }
    virtual void clearPad(int pad) = 0;
    virtual void lockPad(int pad, bool locked) = 0;
    virtual void swapPads(int a, int b) = 0;
    virtual void copyPad(int pad) = 0;
    virtual bool canPaste() const = 0;
    virtual void pastePad(int pad) = 0;
    // A new sound on every unlocked pad, each near the one it replaces in its role: one undo step.
    virtual void newKit() = 0;
    // A new sound on one pad, near the one it replaces in its role (refused on a locked pad): one undo step.
    virtual void rollPad(int pad) = 0;
    // Plays a pad as a hit at `velocity` (0..1) would, and lets it go (Gate and Loop pads stop on release).
    virtual void strike(int pad, float velocity) = 0;
    virtual void release(int /*pad*/) {}
    // The pointer came over a pad, or pressed it: render its print, so it is ready if the press becomes a drag.
    virtual void askPadPrint(int /*pad*/) {}
    // The pad's print (its region as it plays) dragged out of the window as a WAV.
    virtual void dragPadOut(int /*pad*/) {}

    // ---- The pattern and the transport.
    virtual const Pattern& pattern() const = 0;
    virtual void setPattern(const Pattern& pattern) = 0;
    virtual void beginPatternEdit() {}
    virtual void endPatternEdit() {}
    virtual const std::vector<Groove>& grooves() const = 0;
    // The pattern plays on its own (the standalone app, or with Follow host off); with Follow host on it plays with
    // the host's transport.
    virtual void setPlaying(bool playing) = 0;

    virtual ExportState exportState(ExportKind /*kind*/) const { return ExportState::idle; }
    virtual void renderExport(ExportKind /*kind*/) {}
    virtual void dragExport(ExportKind /*kind*/) {}

    // ---- What the kit reads.
    // A library fingerprint for kit `index`: a key for its content and a job (on a worker thread) that measures it.
    virtual bool presetPrint(int /*index*/, std::uint64_t& /*key*/,
                             std::function<std::array<float, 24>()>& /*job*/) const {
        return false;
    }

    // A destination as the matrix and its menus name it: as the host names it, but "Hat" for the closed hat, which
    // the matrix's destination column has no room to spell out beside the open one.
    std::string destName(int param) const final;
    std::string_view destGroup(int param) const final;
    std::vector<std::string> destGroupOrder() const final;
    bool sounding() const final { return visuals().sounding; }

    float reportedSource(int s) const { return visuals().source[static_cast<std::size_t>(s)]; }
    float reportedPlayed(ParamId id) const { return visuals().played[static_cast<std::size_t>(id)]; }
    hba::kit::LaneReport reportedLane(int m) const;
    ModSourceValues sourcesAtRest(const Params& set) const { return restingSources(set); }

    // Conveniences over the above.
    const MapSound* sound(SoundId id) const {
        const auto& s = map().sounds;
        return id < s.size() ? &s[id] : nullptr;
    }
    bool isShown(SoundId id) const {
        const auto s = shown();
        return id < s.size() && s[id] != 0;
    }
    // A pad's region as it plays now, from playedParams (core: kd::padRegion, the function the engine plays).
    Region playedRegion(int pad) const;
    // The same on the file as it lies, whichever way the pad plays: what every picture of the file draws.
    FileRegion playedFileRegion(int pad) const;
    bool reversed(int pad, bool played = true) const {
        const auto id = padParam(pad, PadField::reverse);
        return (played ? playedParams()[id] : restParams()[id]) >= 0.5f;
    }
};

} // namespace kd::ui
