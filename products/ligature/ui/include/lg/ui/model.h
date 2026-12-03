// SPDX-License-Identifier: AGPL-3.0-or-later
// Everything the Ligature editor knows about the outside world: the song (a Document), the host parameters, the
// performance, what the engine reports, presets and history. The plugin implements it over the processor; the
// off-screen harness implements it with the real engine playing. On top of Ligature's own typed interface it is the
// studio kit's model (hba/kit/model.h), implemented once by forwarding (ui/src/kit_model.cpp): host parameters are
// the host's, song parameters are the document's (each gesture one undo step), and the modulation matrix, the
// macros' names and the Motion curves live in the song.
#pragma once

#include <hba/kit/model.h>
#include <hba/ui/accessible_controls.h>

#include "lg/document.h"
#include "lg/engine.h"
#include "lg/params.h"
#include "lg/perform.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace lg::ui {

enum class DragScope : std::uint8_t {
    item,       // the focused section or bridge
    song,       // every section and bridge in strip order
    performance // everything played since Play, bridges included
};

class Model : public hba::kit::Model, public hba::ui::PresetMenuHost {
  public:
    ~Model() override = default;
    using hba::kit::Model::begin;
    using hba::kit::Model::beginJoined;
    using hba::kit::Model::beginNudge;
    using hba::kit::Model::beginPair;
    using hba::kit::Model::end;
    using hba::kit::Model::endPair;
    using hba::kit::Model::format;
    using hba::kit::Model::get;
    using hba::kit::Model::param;
    using hba::kit::Model::set;

    // ---- Ligature's typed interface (the plugin and the harness implement this) ----------------
    // The song. Read freely; change it only through edit(), which takes the undo step and publishes the song to
    // the engine. editLive: a continuous gesture (a drag), published at most once a frame.
    virtual Document& document() = 0;
    virtual void edit(const std::function<void(Document&)>& change) = 0;
    virtual void editLive(const std::function<void(Document&)>& change) { edit(change); }

    // The host's own parameters (the macros and the performance settings), in real values.
    virtual float hostValue(ParamId id) const = 0;
    virtual void hostBegin(ParamId id) = 0;
    virtual void hostSet(ParamId id, float real) = 0;
    virtual void hostEnd(ParamId id) = 0;

    // Performance: all of these work while the host plays; while it is stopped they drive the preview clock.
    virtual void launch(int section, bool direct) = 0;
    virtual void fire(int bridge) = 0;
    virtual void hold(int bridge, bool down) = 0;
    virtual void togglePreview(ItemRef from) = 0;
    // Plays one chord and its bass while stopped (a chord clicked or swapped, a pad): as MIDI, and through the
    // built-in sound when it is on.
    virtual void auditionChord(ItemRef item, int span) = 0;

    // Followers: is there a leader in this instance's Link Group, and how many Ligature Link satellites follow.
    virtual bool leaderFound() const { return true; }
    virtual int linkedSatelliteCount() const { return 0; }
    // The chord last held on the MIDI input (three or more notes outside the one-key range).
    virtual std::optional<Chord> playedChord() const { return std::nullopt; }
    // The sidechain kick listener, and live MIDI riff capture (one section long) -> reharmonise.
    virtual bool sidechainActive() const { return false; }
    virtual std::uint16_t detectedKickMask() const { return 0x1111u; }
    virtual bool riffRecording() const { return false; }
    virtual int capturedRiffNoteCount() const { return 0; }
    virtual void toggleRiffCapture(int /*section*/) {}

    // What the engine reported, refreshed once per frame (refreshVisuals).
    virtual const EngineTelemetry& telemetry() const = 0;

    // A preset's song as JSON, for the library's prints (measured on a worker thread). False when there is none.
    virtual bool presetJson(int /*index*/, std::string& /*json*/) const { return false; }

    // MIDI drag-out. `role` empty: one track per part.
    virtual void dragMidi(DragScope scope, ItemRef item, std::optional<Role> role) = 0;
    virtual std::string exportStatus() const { return {}; }

    // ---- The studio kit's interface, forwarded to the typed one above (ui/src/kit_model.cpp) -----------
    int paramCount() const final { return kParamCount; }
    const hba::kit::ParamInfo& param(int id) const final;
    float get(int id) const final;
    void begin(int id) final;
    void beginNudge(int id) final;
    void beginJoined(int id) final;
    // Two values moved by one handle are one undo step (an edit group in the document), taken at the first change.
    void beginPair(int a, int b) final;
    void endPair(int a, int b) final;
    void set(int id, float real) final;
    void end(int id) final;
    std::string format(int id, float real) const final;
    std::optional<float> parse(int id, std::string_view text) const final;

    int sourceCount() const final { return kModSourceCount; }
    hba::kit::SourceInfo source(int s) const final;
    bool sourceLevel(int s, float& value) const final;
    float reach(int param) const final;
    std::optional<float> moved(int param, float base, float sum) const final;
    std::string_view destGroup(int param) const final;
    std::vector<std::string> destGroupOrder() const final;
    int routeSlots() const final { return kModSlotCount; }
    hba::kit::Route route(int slot) const final;
    void beginMatrixEdit() final;
    void endMatrixEdit() final;
    void setRoute(int slot, const hba::kit::Route& route) final;
    bool routeLevel(int slot, float& value) const final;
    bool sounding() const final { return telemetry().playing; }
    bool reportsPlayed(int id) const final { return isDestination(static_cast<ParamId>(id)); }
    float played(int id) final;

    int macroCount() const final { return kMacroCount; }
    int macroParam(int k) const final { return static_cast<int>(lg::macroParam(k)); }
    int macroSource(int k) const final { return static_cast<int>(lg::macroSource(k)); }
    std::string macroName(int k) const final;
    void setMacroName(int k, const std::string& name) final;

    int curveCount() const final { return kMotionCount; }
    std::string curveName(int index) const final;
    hba::dsp::Curve curve(int index) const final;
    bool curvePlayed(int index) const final;
    void playCurve(int index) final;
    float curvePhase(int index) const final;
    // A curve stroke, with the shape and length it switches the modulator to, is one undo step: an edit group that
    // lasts until the next gesture begins.
    void beginCurveEdit() final;
    void setCurve(int index, const hba::dsp::Curve& c) final;
    std::optional<hba::dsp::LaneTime> curveTime(int index) const final;
    bool curveClock(int index, double& clock) const final;
    bool curveSend(int index, float& value) const final;
    float curveDepth(int index) const final;
    std::string stockName(int index) const final;
    bool stockValue(int index, double phase, float& value) const final;
    hba::dsp::Curve stockCurve(int index) const final;
    bool setCurveQuarters(int index, double quarters) final;

    // Undo, redo and A/B are the document's; the plugin and the harness publish what they change.
    bool canUndo() const final { return const_cast<Model&>(*this).document().canUndo(); }
    bool canRedo() const final { return const_cast<Model&>(*this).document().canRedo(); }
    bool isSlotB() const final { return const_cast<Model&>(*this).document().isSlotB(); }

    // ---- For the editor's own pictures -----------------------------------------------------------
    const Song& song() const { return const_cast<Model&>(*this).document().song(); }
    // Where the routes read the song right now: the host's macros, the tempo, and the playing pass of `item` (its
    // pass as it plays now, or, when it is not playing, as it would play from bar 1).
    PlayContext playContext(ItemRef item) const;

  protected:
    // A matrix edit begun and not yet ended (the harness counts it as an open gesture).
    bool matrixEditOpen() const { return modEditOpen_; }

  private:
    std::array<bool, kParamCount> gestureStart_{};
    std::array<double, kParamCount> lastNudge_{};
    bool modEditOpen_ = false;
    bool curveGesture_ = false;
    bool curveGroupOpen_ = false;
    bool pairOpen_ = false;
    // A curve stroke's group ends when anything else begins.
    void closeCurveGroup();
};

} // namespace lg::ui
