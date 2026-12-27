// SPDX-License-Identifier: GPL-3.0-or-later
// What the studio kit needs from a product: its parameters, its modulation, its macros, presets and
// history. A product implements this once (its plugin model, and a fake one for the off-screen
// harness); every kit control and menu works through it. Parameters and modulation sources are plain
// indices, as JUCE's own parameters are, so the kit compiles once for every product.
#pragma once
#include <hba/core/depth_controls.h>

#include <hba/core/mutate.h>
#include <hba/core/user_library_types.h>
#include <hba/dsp/curve.h>
#include <hba/dsp/lane_math.h>

#include <concepts>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace visage {
class Frame;
}
namespace hba::core {
class MidiLearn;
}

namespace hba::kit {

enum class Kind : std::uint8_t { continuous, toggle, choice };

struct ParamInfo {
    std::string_view key;
    std::string_view name;
    Kind kind = Kind::continuous;
    float min = 0.0f;
    float max = 1.0f;
    float def = 0.0f;
    // real = min + (max - min) * normalised^skew; zero means logarithmic (hba::core::param_math).
    float skew = 1.0f;
    // Decides how the scale is engraved and read: "%" reads as whole numbers, "s" ticks in ms and s.
    std::string_view unit = {};
    std::span<const std::string_view> choices = {};
    // Engraving overrides, in display units (zero: worked out from the range).
    float major = 0.0f;
    float minor = 0.0f;
    float pxPerUnit = 0.0f; // design pixels per display unit
    // What it does to the sound, in one sentence (hba/core/param_help.h): the hover text and a screen reader's
    // description. Empty: no hover text.
    std::string_view description = {};
    // How far a Mutate may move it at full amount, from the product's table (hba/core/mutate.h); 0: never.
    float mutate = 0.0f;

    bool log() const { return skew == 0.0f && min > 0.0f; }
};

// The empty source: an unused matrix slot, "nothing selected".
inline constexpr int kNoSource = 0;

// How much of a control shows while its parameter does not play (Model::inPlay).
inline constexpr float kOutOfPlay = 0.3f;

struct SourceInfo {
    std::string_view name; // menus: "LFO 1", "Macro 3"
    std::string_view tag;  // drawn after a control's label and on the source strip: "LFO 1", "M3"
    bool bipolar = false;  // swings both ways about the control's value (LFOs, slide, key position)
    int macro = -1;        // 0.. for a macro, otherwise -1
};

struct Route {
    int source = kNoSource;
    int dest = -1;       // a parameter index; -1 for none
    float amount = 0.0f; // -1..1
    // How the route bends its source before the amount (hba/dsp/curve.h): empty is straight through.
    hba::dsp::MapCurve map{};
    // A second source that scales what the route sends (hba/core/modulation.h: viaGain), for a product whose
    // routes carry one (Model::routesVia); kNoSource for none.
    int via = kNoSource;
    bool operator==(const Route&) const = default;
};

// One source acting on a control: its matrix slot, or -1 for a route its source's own page wires in
// (an LFO's destination, a filter envelope's amount), which is shown but edited on that page.
struct RouteView {
    int source = kNoSource;
    float amount = 0.0f;
    int slot = -1;
};

struct PresetInfo {
    std::string name;
    std::string category;
    std::string searchTerms{};
    // A word or two on what loading it will do, at the row's right and found by the search ("Recipe", "3 missing");
    // `warns` shows it in the alert's colour.
    std::string remark{};
    bool warns = false;
};

// A drawn modulation shape the user saved (the same type the user library reads and writes).
using Shape = hba::core::NamedCurve;
using ShapeLibrary = hba::core::ShapeLibrary;

template <typename E>
concept ParamEnum = std::is_enum_v<E>;

class Model {
  public:
    virtual ~Model() = default;

    virtual int paramCount() const = 0;
    virtual const ParamInfo& param(int id) const = 0;
    // Real values, as the product's own parameter table has them.
    virtual float get(int id) const = 0;
    virtual void begin(int id) = 0;
    // A discrete step (wheel notch, arrow key): a burst on one control is one undo step.
    virtual void beginNudge(int id) { begin(id); }
    // Opens a second parameter's gesture inside one already begun, as part of the same undo step.
    virtual void beginJoined(int id) { begin(id); }
    virtual void beginPair(int a, int b) {
        begin(a);
        begin(b);
    }
    virtual void set(int id, float real) = 0;
    virtual void end(int id) = 0;
    virtual void endPair(int a, int b) {
        end(a);
        end(b);
    }
    // The hand has let go of a parameter whose control moves on (a flicked tape). Its gesture stays open until the
    // control ends it or another edit begins, which ends it first, so each stays an undo step of its own.
    virtual void glide(int /*id*/) {}
    // Whether that gesture is still its control's to end.
    virtual bool gliding(int /*id*/) const { return true; }
    // "2.40 kHz", and back again: the same text a host shows, and what typing accepts.
    virtual std::string format(int id, float real) const = 0;
    virtual std::optional<float> parse(int id, std::string_view text) const = 0;

    // Sources are 1..sourceCount()-1; 0 is kNoSource. A product without modulation leaves these alone.
    virtual int sourceCount() const { return 0; }
    virtual SourceInfo source(int /*s*/) const { return {}; }
    // Where a source stands right now, -1..1 (0..1 for unipolar ones), for those the engine reports.
    virtual bool sourceLevel(int /*s*/, float& /*value*/) const { return false; }
    // How far a full-depth route moves a control, as a share of its whole range; 0 when the
    // parameter is not a modulation destination.
    virtual float reach(int /*param*/) const { return 0.0f; }
    // Where routes adding up to `sum` (full-depth routes' worth: amount x source) take `param` from
    // `base`, in its own units, for a product whose modulation is not linear on the control's rail (octaves
    // on a power-skewed scale): reach bars end there. Empty: `reach` is linear on the rail.
    virtual std::optional<float> moved(int /*param*/, float /*base*/, float /*sum*/) const { return std::nullopt; }
    // The section a destination belongs to, for grouped menus, and its name there.
    virtual std::string_view destGroup(int /*param*/) const { return {}; }
    virtual std::string destName(int p) const { return std::string(param(p).name); }
    // Destinations in the order menus list them (default: every parameter that has reach, in table
    // order), and the order of their groups (default: as they first appear in that list).
    virtual std::vector<int> destinations() const;
    virtual std::vector<std::string> destGroupOrder() const;
    virtual hba::core::DepthControls* depthControls() const { return nullptr; }
    virtual hba::core::DepthTarget depthKey(int) const { return 0; }

    // The depth a route plays at: the host's while one of its Route Depths holds the route (`key`, from depthTarget),
    // else the patch's own.
    float playedDepth(hba::core::DepthTarget key, float patch) const {
        if (auto* controls = depthControls())
            if (const int i = controls->find(key); i >= 0)
                return controls->amount(i);
        return patch;
    }
    bool hostHoldsDepth(int slot) const {
        const auto* controls = depthControls();
        return controls != nullptr && controls->find(depthKey(slot)) >= 0;
    }

    // While assigned, move the host's depth and leave the patch's amount intact.
    template <class R> void editDepth(int slot, const R& current, R& next) {
        const auto key = hba::core::depthTarget(slot, current);
        if (auto* controls = depthControls(); controls && key && hba::core::depthTarget(slot, next) == key)
            if (const int i = controls->find(key); i >= 0) {
                if (controls->amount(i) != next.amount)
                    controls->move(i, next.amount);
                next.amount = current.amount;
            }
    }

    virtual int routeSlots() const { return 0; }
    // Whether a route can be scaled by a second source (Route::via): the matrix then shows a "by" cell on every
    // row. A product whose routes carry none leaves it false and its matrix is as it was.
    virtual bool routesVia() const { return false; }
    virtual Route route(int /*slot*/) const { return {}; }
    // A matrix edit begins an undo step; every setRoute until its end joins it. Every begin has an end, a
    // one-off change (a menu choice) right after it, a gesture (a depth drag, a bar dragged in the matrix, a
    // response drawn) on release; an edit that changed nothing leaves no undo step. The off-screen
    // harness counts unclosed edits as open gestures.
    virtual void beginMatrixEdit() {}
    virtual void endMatrixEdit() {}
    virtual void setRoute(int /*slot*/, const Route& /*route*/) {}
    // Routes wired in on their source's own page (not matrix slots).
    virtual void wiredRoutes(int /*param*/, std::vector<RouteView>& /*out*/) const {}
    virtual int wiredRouteCount(int /*source*/) const { return 0; }
    // Changes whenever anything wiredRoutes reports changes, so controls know to redraw.
    virtual float wiredKey() const { return 0.0f; }
    virtual bool sounding() const { return false; }
    // A parameter as the engine plays it right now (its routes applied, as set while silent), for the
    // live dot on its control and its handle. A product that reports it says so per parameter.
    virtual bool reportsPlayed(int /*id*/) const { return false; }
    virtual float played(int id) { return get(id); }

    virtual int macroCount() const { return 0; }
    virtual int macroParam(int /*k*/) const { return -1; }
    virtual int macroSource(int /*k*/) const { return kNoSource; }
    // Empty: the editor names a macro after what it moves. Renaming is an undo step.
    virtual std::string macroName(int /*k*/) const { return {}; }
    virtual void setMacroName(int /*k*/, const std::string& /*name*/) {}

    virtual std::string presetName() const = 0;
    // The row loaded or saved in this scan. A session name alone never identifies a user file.
    virtual int selectedPresetIndex() const { return -1; }
    virtual std::vector<PresetInfo> presets() const = 0;
    virtual void loadPreset(int index) = 0;
    virtual void stepPreset(int delta) = 0;
    // Every product asks for the name and reports a failure through hba::host::PresetSaveDialog.
    virtual void savePreset() = 0;
    // Favourite presets ("category/name"), kept for every session; false if they could not be kept.
    virtual std::vector<std::string> favourites() const { return {}; }
    virtual bool setFavourites(const std::vector<std::string>& /*keys*/) { return false; }

    // File-backed models run the edit under the same lock as the read and write.
    using FavouriteEdit = std::function<void(std::vector<std::string>&)>;
    virtual bool editFavourites(const FavouriteEdit& edit) {
        auto keys = favourites();
        edit(keys);
        return setFavourites(keys);
    }

    // The library's actions on preset files (indices as presets() lists them), set by the plug-in's editor
    // (hba::host::StudioPluginEditor) for every product; each asks and reports in its own dialogs. Unset where
    // nothing hosts the editor, the library offers none. Only the player's own presets can be renamed,
    // exported or moved to the trash.
    struct PresetFiles {
        int firstUser = -1;
        std::function<void(int index)> rename;
        std::function<void(int index)> trash;
        std::function<void(int index)> exportFile;
        std::function<void()> import;
        std::function<void()> showFolder;
        std::function<void()> favouritesFailed;
    };
    PresetFiles presetFiles;
    // The processor keeps the scan across editor windows. A snapshot has its own.
    virtual hba::core::PresetScan& presetScan() { return snapshotScan_; }

    virtual int curveCount() const { return 0; }
    virtual std::string curveName(int index) const { return "Curve " + std::to_string(index + 1); }
    virtual hba::dsp::Curve curve(int /*index*/) const { return {}; }
    // Whether the curve's modulator is playing its drawn curve (rather than a stock wave), and a
    // switch to it that joins the edit already begun, so one Undo takes back both.
    virtual bool curvePlayed(int /*index*/) const { return true; }
    virtual void playCurve(int /*index*/) {}
    // Where the curve's playhead is, 0..1; negative when there is none to show.
    virtual float curvePhase(int /*index*/) const { return -1.0f; }
    virtual void beginCurveEdit() {}
    virtual void endCurveEdit() {}
    virtual void setCurve(int /*index*/, const hba::dsp::Curve& /*curve*/) {}
    virtual void setCurveSingleStep(int index, const hba::dsp::Curve& c) {
        beginCurveEdit();
        setCurve(index, c);
        endCurveEdit();
    }
    // The user's saved shapes, read fresh and handed back whole; false if they could not be kept.
    virtual std::vector<Shape> userShapes() const { return {}; }
    virtual bool setUserShapes(const std::vector<Shape>& /*shapes*/) { return false; }
    // The saved shapes with the favourite shapes ("Bank/Name", factory shapes too), kept together. A product
    // that keeps no favourites leaves these: its shapes still save, and starring a shape says it cannot.
    virtual ShapeLibrary shapeLibrary() const { return {userShapes(), {}}; }
    virtual bool setShapeLibrary(const ShapeLibrary& library) {
        return library.favourites.empty() && setUserShapes(library.shapes);
    }

    using ShapeEdit = std::function<bool(ShapeLibrary&)>;
    virtual bool editShapeLibrary(const ShapeEdit& edit) {
        auto library = shapeLibrary();
        return edit(library) && setShapeLibrary(library);
    }

    // Optional: without these the editor draws one cycle in sixteenths.
    // When the modulator plays, from the product's own timing (hba/dsp/lane_math.h): its length, feel, speed,
    // swing and phase as they play right now (moved by their routes while a note sounds). The editor draws
    // its bars and beats, its timeline and its playhead from this, with the functions the engine plays.
    virtual std::optional<hba::dsp::LaneTime> curveTime(int /*index*/) const { return std::nullopt; }
    // Where the modulator's clock stands while it sounds, as LaneTime reads it: quarter notes for the tempo
    // modes (the host's position for Sync, the note's for Retrig and Envelope), seconds for the free ones.
    virtual bool curveClock(int /*index*/, double& /*clock*/) const { return false; }
    // What it sends its routes now, after its depth, -1..1, while it sounds; and its depth as set.
    virtual bool curveSend(int /*index*/, float& /*value*/) const { return false; }
    virtual float curveDepth(int /*index*/) const { return 1.0f; }
    // The shape it plays while it is not playing its drawn curve: its name ("Sine"), its value at `phase`
    // (false when it has no fixed picture, such as a random walk), and its points to start drawing from.
    virtual std::string stockName(int /*index*/) const { return {}; }
    virtual bool stockValue(int /*index*/, double /*phase*/, float& /*value*/) const { return false; }
    virtual hba::dsp::Curve stockCurve(int index) const { return curve(index); }
    // Sets the modulator's cycle to `quarters` (a shape made for four bars sets 16), joining the edit already
    // begun. False when no length the product offers is that long.
    virtual bool setCurveQuarters(int /*index*/, double /*quarters*/) { return false; }

    // Whether the parameter reaches the sound the controls show now; the control of one that does not recedes to
    // kOutOfPlay.
    virtual bool inPlay(int /*id*/) const { return true; }
    // Whether moving macro k can change the sound now; its slot recedes too when it cannot.
    virtual bool macroInPlay(int /*k*/) const { return true; }

    // Called once per frame before anything ticks: pick up what the engine reported since the last.
    virtual void refreshVisuals() {}

    // The instance's MIDI learn (hba/core/midi_learn.h), which knows parameters by key; null where no MIDI reaches
    // the parameters, and then no control offers to learn one.
    virtual hba::core::MidiLearn* midiLearn() const { return nullptr; }

    virtual bool canUndo() const { return false; }
    virtual bool canRedo() const { return false; }
    virtual void undo() {}
    virtual void redo() {}
    virtual bool isSlotB() const { return false; }
    virtual void toggleAB() {}
    virtual void copyAB() {}

    // Mutate (hba/core/mutate.h): a variation of the sound as it is, moving only what the product's table marks
    // (ParamInfo::mutate), by up to the amount set, as one undo step with a host gesture for each value it moves. Held
    // within the studio's level limit where the product says how its parameters play. A product that marks nothing
    // offers no Mutate.
    bool mutates() const;
    // How much of each parameter's reach a press uses, 0..1; a plug-in keeps it in the session.
    virtual float mutateAmount() const { return mutateAmount_; }
    virtual void setMutateAmount(float amount);
    // How a held note (a hit, for a drum) plays with every parameter at `values` (real, by index, as get() reads them)
    // and the rest of the sound as it is; nothing where the product cannot render one here, and Mutate then varies
    // the sound unmeasured.
    virtual std::optional<hba::core::Level> mutateLevel(std::span<const float> /*values*/) const {
        return std::nullopt;
    }
    // What the product does to a variation before it is measured and made (Strike Body lines its layers up again).
    virtual void finishMutation(std::span<float> /*values*/) const {}
    // Inside the Mutate's undo step, once its values are set (a drum strikes its hit so it is heard).
    virtual void mutated() {}
    // One Mutate; false when nothing changed, which leaves no undo step. A seed is one variation.
    bool mutate(std::uint32_t seed);
    bool mutate();
    // The sound as it is, measured once for every draw from it (outer: not measured yet).
    using MutateBefore = std::optional<std::optional<hba::core::Level>>;
    // One Mutate where the caller draws again from the same sound, as a test that undoes each press does: the first
    // draw measures that sound into `before` and the rest read it.
    bool mutate(std::uint32_t seed, MutateBefore& before);

    // Set by the plug-in's editor (hba::host::StudioPluginEditor), which owns the window's size: its scale now
    // (1 is the design size) and its size menu, opened from the top bar. Unset where nothing hosts the editor
    // (the off-screen harness), and the top bar then offers no size.
    std::function<double()> editorScale;
    std::function<void(visage::Frame& anchor)> openEditorSizeMenu;
    // Set by the plug-in's editor: the host's preset menu, which a right-click on the preset's name opens.
    std::function<void(visage::Frame& anchor)> openHostPresetMenu;
    using HostMenu = std::function<void()>;
    std::function<HostMenu(std::string_view key)> hostParameterMenu;

    // Set by the plug-in's editor before it builds the editor, where the processor keeps them: the step of the
    // voicing's Quality the host's offline renders play at (hba/core/render_quality.h; kRenderAsLive for the live
    // step), offered beside the Quality; and the share of each audio block's time the processor takes
    // (hba::host::CpuLoad), shown in the top bar. Unset, neither is shown.
    std::function<int()> renderQuality;
    std::function<void(int step)> setRenderQuality;
    std::function<float()> cpuLoad;
    // Set by the plug-in's editor where the processor keeps MPE in the session (hba/host/mpe.h): whether a note on an
    // MPE member channel plays as its own voice, offered in the voicing beside the BEND. Unset, it is not shown.
    std::function<bool()> mpe;
    std::function<void(bool on)> setMpe;

    // Set by the plug-in's editor where the processor keeps microtuning (hba/host/tuning.h): ODDSound MTS-ESP client
    // and session-persisted Scala .scl / .kbm import, offered in the voicing column. Unset, it is not shown.
    struct TuningActions {
        std::function<std::string()> label;
        std::function<std::string()> status;
        std::function<bool()> hasCustom;
        std::function<bool()> mtsOnline;
        std::function<void()> loadScl;
        std::function<void()> loadKbm;
        std::function<void()> reset;
        [[nodiscard]] bool available() const { return static_cast<bool>(label); }
    };
    TuningActions tuning;

    // So a product can write model.get(ParamId::cutoff) with its own enum.
    template <ParamEnum E> float get(E id) const { return get(static_cast<int>(id)); }
    template <ParamEnum E> void begin(E id) { begin(static_cast<int>(id)); }
    template <ParamEnum E> void beginNudge(E id) { beginNudge(static_cast<int>(id)); }
    template <ParamEnum E> void beginJoined(E id) { beginJoined(static_cast<int>(id)); }
    template <ParamEnum E> void beginPair(E a, E b) { beginPair(static_cast<int>(a), static_cast<int>(b)); }
    template <ParamEnum E> void set(E id, float real) { set(static_cast<int>(id), real); }
    template <ParamEnum E> void end(E id) { end(static_cast<int>(id)); }
    template <ParamEnum E> void endPair(E a, E b) { endPair(static_cast<int>(a), static_cast<int>(b)); }
    template <ParamEnum E> const ParamInfo& param(E id) const { return param(static_cast<int>(id)); }
    template <ParamEnum E> std::string format(E id, float real) const { return format(static_cast<int>(id), real); }

    bool isMacro(int s) const { return s > kNoSource && s < sourceCount() && source(s).macro >= 0; }
    // The matrix slot holding exactly this route, or -1.
    int findRoute(int src, int dest) const;
    // The slot routing `src` to `dest`, created at `amount` (one undo step) if there is room; -1 if full.
    int ensureRoute(int src, int dest, float amount = 0.35f);
    // Every source acting on a control: wired ones first, then matrix slots.
    std::vector<RouteView> routesTo(int param) const;
    bool sourceMoves(int src, int param) const;
    // How many things a source is moving (matrix routes with depth, plus wired ones).
    int routeCount(int src) const;
    bool anyRoutes() const;
    // A macro's live position, a source's reported level, or false.
    bool liveLevel(int src, float& value) const;

  protected:
    bool setRateAndFeel(double quarters, std::span<const double> rates, int rateId, int feelId);

  private:
    hba::core::PresetScan snapshotScan_;
    float mutateAmount_ = hba::core::kMutateDefaultAmount;
    std::uint32_t mutateSeed_ = 0;
};

} // namespace hba::kit
