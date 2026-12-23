// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Everything the interface knows about the outside world. The plugin implements it over JUCE; the off-screen
// harness implements it with the real engine playing. It is the studio kit's model over Kick Stencil's tables
// (hba/kit/typed_model.h).
#pragma once

#include <hba/kit/typed_model.h>

#include "dt/hit.h"
#include "dt/modulation.h"
#include "dt/modulators.h"
#include "dt/param_help.h"
#include "dt/params.h"
#include "dt/pattern.h"
#include "dt/telemetry.h"

#include <hba/dsp/envelope_curve.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace dt::ui {

using PresetInfo = hba::kit::PresetInfo;

enum class ExportState : std::uint8_t { idle, rendering, ready, failed };
// What the drag-out corners hand the host: one hit (the stage's corner) or the pattern's loop (Compose's).
enum class ExportKind : std::uint8_t { hit, loop };

// What the studio kit reads of Kick Stencil beyond its tables (hba/kit/typed_model.h).
struct Kit {
    using Matrix = dt::Matrix;
    using Params = dt::Params;
    static constexpr auto& help = kParamHelp;
    static constexpr int macros = kMacroCount;
    // The tags drawn after a control's label and on the source strip.
    static constexpr std::array<std::string_view, kModSourceCount> tags{
        "", "Env 1", "Env 2", "LFO", "Vel", "Note", "Rnd", "Whl", "M1", "M2", "M3", "M4", "M5", "M6", "M7", "M8",
    };
    static void engrave(const hba::kit::Engrave<ParamId>& engrave);
};

class Model : public hba::kit::TypedModel<Model, Kit> {
  public:
    ~Model() override = default;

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
    // that hit was struck (its slot, note and velocity).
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

    std::string_view destGroup(int param) const final;
    std::vector<std::string> destGroupOrder() const final;
    bool sounding() const final { return visuals().sounding; }
    // The envelopes and the LFO, each a drawn curve.
    int curveCount() const final { return kModulatorCount; }
    std::string curveName(int index) const final;
    hba::dsp::Curve curve(int index) const final { return modCurve(index); }
    void setCurve(int index, const hba::dsp::Curve& c) final { setModCurve(index, c); }
    bool curvePlayed(int index) const final;
    void playCurve(int index) final;
    float curvePhase(int index) const final;
    std::string stockName(int index) const final;
    bool stockValue(int index, double phase, float& value) const final;
    hba::dsp::Curve stockCurve(int index) const final;

    float reportedSource(int s) const { return visuals().source[static_cast<std::size_t>(s)]; }
    float reportedPlayed(ParamId id) const { return visuals().played[static_cast<std::size_t>(id)]; }
};

} // namespace dt::ui
