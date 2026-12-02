// SPDX-License-Identifier: AGPL-3.0-or-later
// Everything the interface knows about the outside world. The plugin implements it over JUCE; the off-screen
// harness implements it with the real engine playing. On top of Datum's own typed interface it is the studio
// kit's model (hba/kit/model.h), implemented once here by forwarding (ui/src/kit_model.cpp).
#pragma once

#include <hba/kit/model.h>
#include <hba/ui/accessible_controls.h>

#include "dt/hit.h"
#include "dt/modulation.h"
#include "dt/modulators.h"
#include "dt/params.h"
#include "dt/pattern.h"
#include "dt/telemetry.h"

#include <hba/dsp/envelope_curve.h>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace dt::ui {

using PresetInfo = hba::kit::PresetInfo;

enum class ExportState : std::uint8_t { idle, rendering, ready, failed };
// What the drag-out corners hand the host: one hit (the stage's corner) or the pattern's loop (Compose's).
enum class ExportKind : std::uint8_t { hit, loop };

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

    // ---- Datum's typed interface (the plugin and the harness implement this) -----------------
    virtual float get(ParamId id) const = 0;
    virtual void begin(ParamId id) = 0;
    // A discrete step (wheel notch, arrow key): a burst on one control is one undo step.
    virtual void beginNudge(ParamId id) { begin(id); }
    // A second parameter's gesture inside an edit already begun: no undo step of its own.
    virtual void beginJoined(ParamId id) { begin(id); }
    virtual void beginPair(ParamId a, ParamId b) {
        begin(a);
        beginJoined(b);
    }
    virtual void set(ParamId id, float real) = 0;
    virtual void end(ParamId id) = 0;
    virtual void endPair(ParamId a, ParamId b) {
        end(a);
        end(b);
    }

    virtual ModRoute modRoute(int slot) const = 0;
    virtual void setModRoute(int slot, const ModRoute& route) = 0;
    virtual hba::dsp::Curve modCurve(int modulator) const = 0;
    virtual void setModCurve(int modulator, const hba::dsp::Curve& curve) = 0;

    // What the engine reported, read once a frame (refreshVisuals).
    virtual const TelemetrySnapshot& visuals() const = 0;
    // The rate the engine runs at (the host's), so a picture of a filter draws the digital filter that plays.
    virtual double sampleRate() const { return 48000.0; }
    // The next hit as set, rendered and measured off the audio thread (dt/hit.h): the latest finished one, or null
    // before the first. Its key says what it was rendered from.
    virtual std::shared_ptr<const HitPicture> hitPicture() const { return nullptr; }

    // The kick's drawn pitch and amplitude curves over its length; each edit coalesces into one undo step.
    virtual hba::dsp::EnvelopeCurve pitchCurve() const = 0;
    virtual hba::dsp::EnvelopeCurve ampCurve() const = 0;
    virtual void setPitchCurve(const hba::dsp::EnvelopeCurve& curve) = 0;
    virtual void setAmpCurve(const hba::dsp::EnvelopeCurve& curve) = 0;

    // The kit's four slots and the step pattern (Compose).
    virtual ComposePattern pattern() const = 0;
    virtual void setPattern(const ComposePattern& pattern) = 0;

    // A pattern edit, or a pitch or amplitude curve edit, as one undo step: begin on the press, set as the hand
    // moves, end on the release (which drops the step if nothing changed). A set outside an edit (a wheel
    // notch) coalesces with the sets just before it.
    virtual void beginPatternEdit() {}
    virtual void endPatternEdit() {}
    // The second press of a double-click on what the first press edited: joins the undo step the first press made
    // (or makes one, if it changed nothing). Ended by endPatternEdit.
    virtual void beginJoinedPatternEdit() { beginPatternEdit(); }
    virtual void beginEnvelopeEdit() {}
    virtual void endEnvelopeEdit() {}

    // Strikes kit slot `slot` (-1: the active one) from the editor, on the message thread, lock-free.
    virtual void triggerAudition(int slot, float velocity) = 0;

    // The optional click sample layered into the impact.
    virtual std::string clickSampleName() const { return {}; }
    virtual bool hasClickSample() const { return false; }
    virtual void browseClickSample() {}
    virtual void alignClickSample() {}
    virtual void clearClickSample() {}

    // Sub-Link's Match: one undo step that sets Start phase to line the last hit up with the sidechain's bass, as
    // that hit was struck (its slot, note and velocity). (Tune to root is the editor's: ui/src/played.h tuneForRoot.)
    virtual void matchSubLinkPhase() = 0;

    // The drag-out corners: a WAV of one hit or of the pattern's loop, rendered off the audio thread, and the
    // pattern as MIDI.
    virtual ExportState exportState(ExportKind /*kind*/) const { return ExportState::idle; }
    virtual void startExport(ExportKind /*kind*/) {}
    virtual void dragExport(ExportKind /*kind*/) {}
    virtual void dragPatternMidi() {}

    // A library fingerprint for preset `index`: a key for its content, and a job (run on a worker thread)
    // that renders its hit through the engine and measures its start. False when it cannot be measured.
    virtual bool presetPrint(int /*index*/, std::uint64_t& /*key*/,
                             std::function<std::array<float, 24>()>& /*job*/) const {
        return false;
    }

    // Set by the editor while it is open: lets go of a control still gliding on a parameter (a flicked tape), so a
    // change made from outside the editor's controls (a dropped click raising the Sample mix) never nests in its
    // gesture. Call it before beginning that parameter's gesture.
    std::function<void(ParamId)> settle;

    // ---- The studio kit's interface, forwarded to the typed one above ------------------------
    int paramCount() const final { return static_cast<int>(kParamCount); }
    const hba::kit::ParamInfo& param(int id) const final;
    float get(int id) const final { return get(static_cast<ParamId>(id)); }
    void begin(int id) final { begin(static_cast<ParamId>(id)); }
    void beginNudge(int id) final { beginNudge(static_cast<ParamId>(id)); }
    void beginJoined(int id) final { beginJoined(static_cast<ParamId>(id)); }
    void beginPair(int a, int b) final { beginPair(static_cast<ParamId>(a), static_cast<ParamId>(b)); }
    void set(int id, float real) final { set(static_cast<ParamId>(id), real); }
    void end(int id) final { end(static_cast<ParamId>(id)); }
    void endPair(int a, int b) final { endPair(static_cast<ParamId>(a), static_cast<ParamId>(b)); }
    std::string format(int id, float real) const final;
    std::optional<float> parse(int id, std::string_view text) const final;
    int sourceCount() const final { return kModSourceCount; }
    hba::kit::SourceInfo source(int s) const final;
    bool sourceLevel(int s, float& value) const final;
    float reach(int param) const final;
    std::string_view destGroup(int param) const final;
    std::vector<std::string> destGroupOrder() const final;
    int routeSlots() const final { return kModSlotCount; }
    hba::kit::Route route(int slot) const final;
    void setRoute(int slot, const hba::kit::Route& route) final;
    bool routeLevel(int slot, float& value) const final;
    bool sounding() const final { return visuals().sounding; }
    int macroCount() const final { return kMacroCount; }
    int macroParam(int k) const final { return static_cast<int>(dt::macroParam(k)); }
    int macroSource(int k) const final { return static_cast<int>(dt::macroSource(k)); }
    int curveCount() const final { return kModulatorCount; }
    std::string curveName(int index) const final;
    hba::dsp::Curve curve(int index) const final { return modCurve(index); }
    void setCurve(int index, const hba::dsp::Curve& c) final { setModCurve(index, c); }
    bool curvePlayed(int index) const final;
    void playCurve(int index) final;
    float curvePhase(int index) const final;

    bool reportsPlayed(int id) const final { return modDestFor(static_cast<ParamId>(id)).has_value(); }
    float played(int id) final;
    // Where a parameter is being played now (its routes applied), for live marks.
    float effective(ParamId id) { return played(static_cast<int>(id)); }
};

} // namespace dt::ui
