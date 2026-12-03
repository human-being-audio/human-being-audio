// SPDX-License-Identifier: AGPL-3.0-or-later
// Everything the interface knows about the outside world. The plugin implements it over JUCE; the off-screen
// harness implements it with the real engine rendering hits. On top of Strike Body's own typed interface it
// is the studio kit's model (hba/kit/model.h), implemented once here by forwarding (ui/src/kit_model.cpp).
#pragma once

#include <hba/kit/model.h>
#include <hba/ui/accessible_controls.h>

#include "sb/anatomy.h"
#include "sb/archetypes.h"
#include "sb/modulation.h"
#include "sb/params.h"
#include "sb/telemetry.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace sb::ui {

enum class BounceState { idle, rendering, ready, failed };
using Archetype = sb::Archetype;
using PresetEntry = hba::kit::PresetInfo;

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

    // ---- Strike Body's typed interface (the plugin and the harness implement this) ---------
    virtual float get(ParamId id) const = 0;
    virtual void begin(ParamId id) = 0;
    virtual void beginNudge(ParamId id) { begin(id); }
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
    // Each one undo step: lines the shell and wire up with the body, varies the sound, starts from a type.
    virtual void runAutoAlign() = 0;
    virtual void loadArchetype(Archetype kind) = 0;
    virtual void mutateSound() = 0;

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

    // ---- The studio kit's interface, forwarded to the typed one above ----------------------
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
    bool sounding() const final { return visuals().active; }
    int macroCount() const final { return kMacroCount; }
    int macroParam(int k) const final { return static_cast<int>(sb::macroParam(k)); }
    int macroSource(int k) const final { return static_cast<int>(sb::macroSource(k)); }
    int curveCount() const final { return kModCurveCount; }
    std::string curveName(int index) const final;
    hba::dsp::Curve curve(int index) const final { return modCurve(index); }
    void setCurve(int index, const hba::dsp::Curve& c) final { setModCurve(index, c); }
    bool curvePlayed(int index) const final;
    void playCurve(int index) final;
    float curvePhase(int index) const final;

    bool reportsPlayed(int id) const final { return modDestFor(static_cast<ParamId>(id)).has_value(); }
    float played(int id) final;
    // Where a parameter is being played now (routes and performance moves applied), for live marks.
    float effective(ParamId id) { return played(static_cast<int>(id)); }
};

} // namespace sb::ui
