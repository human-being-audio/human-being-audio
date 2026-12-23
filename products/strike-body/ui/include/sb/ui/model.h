// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Everything the interface knows about the outside world. The plugin implements it over JUCE; the off-screen
// harness implements it with the real engine rendering hits. It is the studio kit's model over Strike Body's
// tables (hba/kit/typed_model.h).
#pragma once

#include <hba/kit/typed_model.h>

#include "sb/anatomy.h"
#include "sb/archetypes.h"
#include "sb/modulation.h"
#include "sb/param_help.h"
#include "sb/params.h"
#include "sb/telemetry.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace sb::ui {

enum class BounceState { idle, rendering, ready, failed };
using Archetype = sb::Archetype;
using PresetEntry = hba::kit::PresetInfo;

// What the studio kit reads of Strike Body beyond its tables (hba/kit/typed_model.h).
struct Kit {
    using Matrix = sb::ModMatrix;
    using Params = sb::Params;
    static constexpr auto& help = kParamHelp;
    static constexpr int macros = kMacroCount;
    static void engrave(const hba::kit::Engrave<ParamId>& engrave);
};

class Model : public hba::kit::TypedModel<Model, Kit> {
  public:
    ~Model() override = default;

    virtual hba::dsp::Curve modCurve(int index) const = 0;
    virtual void setModCurve(int index, const hba::dsp::Curve& curve) = 0;

    // What the engine reported, read once a frame (refreshVisuals).
    virtual const TelemetrySnapshot& visuals() const = 0;
    // The hit as set, rendered and measured off the audio thread (sb/anatomy.h): the latest finished one, or null
    // before the first. Its key says what it was rendered from.
    virtual std::shared_ptr<const Anatomy> anatomy() const { return nullptr; }
    // The rate the engine runs its filters at (the host's), so a picture of a filter draws the digital
    // filter that plays (warping near Nyquist included).
    virtual double sampleRate() const { return 48000.0; }

    // Strikes the instrument from the editor (a pad, the drumhead), on the message thread, lock-free.
    virtual void triggerAudition(Articulation art, float velocity = kShownVelocity) = 0;
    // Each one undo step: lines the shell and wire up with the body, starts from a type.
    virtual void runAutoAlign() = 0;
    virtual void loadArchetype(Archetype kind) = 0;

    // The hit as a file: rendered off the audio thread, then dragged into the host.
    virtual BounceState bounceState() const { return BounceState::idle; }
    virtual void startBounce() {}
    virtual void dragBouncedWav() {}

    // A library fingerprint for preset `index`: a key for its content, and a job (run on a worker thread)
    // that renders the hit through the engine and measures its start. False when it cannot be measured.
    virtual bool presetPrint(int /*index*/, std::uint64_t& /*key*/,
                             std::function<std::array<float, 24>()>& /*job*/) const {
        return false;
    }

    std::string_view destGroup(int param) const final;
    std::vector<std::string> destGroupOrder() const final;
    bool sounding() const final { return visuals().active; }
    // The envelopes and the LFO, each a drawn curve.
    int curveCount() const final { return kModCurveCount; }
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

} // namespace sb::ui
