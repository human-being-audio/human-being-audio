// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <hba/kit/typed_model.h>

#include "tl/modulation.h"
#include "tl/modulators.h"
#include "tl/param_help.h"
#include "tl/params.h"
#include "tl/telemetry.h"
#include "tl/shape_banks.h"
#include "tl/timeslip_math.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace tl::ui {

using PresetInfo = hba::kit::PresetInfo;

struct Visuals {
    static constexpr int kSpectrumBands = 160;
    static constexpr int kEnvHistoryPoints = 96;

    TelemetrySnapshot engine{};
    std::array<float, kSpectrumBands> inputSpectrumDb{};
    std::array<float, kEnvHistoryPoints> envHistory{};
    float peakDbLeft = -100.0f;
    float peakDbRight = -100.0f;
    float inPeakDbLeft = -100.0f;
    float inPeakDbRight = -100.0f;
    float gainReductionDb = 0.0f;
    int latencySamples = 0;
};

struct Kit {
    using Matrix = tl::Matrix;
    using Params = tl::Params;
    using Motion = tl::Motion;
    static constexpr auto& help = kParamHelp;
    static constexpr int macros = kMacroCount;
    static constexpr bool via = true;
    static void engrave(const hba::kit::Engrave<ParamId>& engrave);
    static Params rest(const Params& set, const ModRoutes& routes, const ModSourceValues& sources);
};

class Model : public hba::kit::TypedModel<Model, Kit> {
  public:
    ~Model() override = default;

    virtual hba::dsp::Curve modCurve(int mod) const = 0;
    virtual void setModCurve(int mod, const hba::dsp::Curve& curve) = 0;

    bool printTrace(const TraceRoll& roll, std::size_t lane, int beats, int mod) {
        if (mod < 0 || mod >= kModCount || slotEditing())
            return false;
        const auto c = traceCurve(roll, lane, beats);
        if (c.count < 2)
            return false;
        beginCurveEdit();
        const auto write = [&](ModField field, float v) {
            const auto id = tl::modParam(mod, field);
            if (get(id) == v)
                return;
            beginJoined(id);
            set(id, v);
            end(id);
        };
        // A follower edits its leader. Detach this lane before touching its clock or shape.
        write(ModField::follow, 0);
        write(ModField::mode, 0);
        write(ModField::phase, 0);
        write(ModField::speed, 1);
        write(ModField::swing, hba::dsp::kLaneSwingMin);
        setCurveQuarters(mod, beats);
        setModCurve(mod, c);
        playCurve(mod);
        write(ModField::on, 1);
        endCurveEdit();
        return true;
    }

    // 12-slot Time & Gate curve bank with single-step undo boundaries.
    virtual SlotData slotData(int index) const = 0;
    virtual void setSlotData(int index, const SlotData& data) = 0;
    virtual void setSlotBank(const SlotBank& bank) = 0;

    void applyShapes(int slot, int index, bool gate, bool paired, bool all) {
        static_assert(kShapesPerBank == kSlotCount);
        if (slotEditing() || index < 0 || index >= kShapeCount || slot < 0 || slot >= kSlotCount)
            return;
        SlotBank bank;
        bool changed = false;
        for (int i = 0; i < kSlotCount; ++i) {
            auto& next = bank[static_cast<std::size_t>(i)];
            next = slotData(i);
            if (!all && i != slot)
                continue;
            const auto old = next;
            const int shape = all ? index - index % kShapesPerBank + i : index;
            if (!gate || paired) {
                next.timeCurve = bankShape(false, shape);
                next.name.assign(shapeName(false, shape));
            }
            if (gate || paired)
                next.gateCurve = bankShape(true, shape);
            changed = changed || next != old;
        }
        if (!changed)
            return;
        beginSlotEdit();
        if (all)
            setSlotBank(bank);
        else
            setSlotData(slot, bank[static_cast<std::size_t>(slot)]);
        endSlotEdit();
    }

    virtual std::uint64_t slotsRevision() const { return 0; }
    virtual bool slotEditing() const = 0;
    virtual void beginSlotEdit() {}
    virtual void endSlotEdit() {}

    // Live performance pad press/release on the stage.
    virtual void pressStagePad(int /*slot*/, bool /*down*/) {}

    // Atomic one-undo-step helpers for stamping built-in moves or resetting the active slot.
    void stampTimeMove(int index, TimeMove move) {
        if (slotEditing())
            return;
        auto s = slotData(index);
        s.timeCurve = makeTimeMove(move);
        s.name.assign(kTimeMoveNames[static_cast<std::size_t>(move)]);
        beginSlotEdit();
        setSlotData(index, s);
        endSlotEdit();
    }

    void stampGateMove(int index, GateMove move) {
        if (slotEditing())
            return;
        auto s = slotData(index);
        s.gateCurve = makeGateMove(move);
        beginSlotEdit();
        setSlotData(index, s);
        endSlotEdit();
    }

    void resetSlotClean(int index) {
        if (slotEditing())
            return;
        auto s = slotData(index);
        s.name.assign("Clean");
        s.timeCurve = makeTimeMove(TimeMove::clean);
        s.gateCurve = makeGateMove(GateMove::open);
        s.pitchOffsetSt = 0.0f;
        s.cycleOverride = -1;
        beginSlotEdit();
        setSlotData(index, s);
        endSlotEdit();
    }

    virtual const Visuals& visuals() const = 0;
    double sampleRate() const { return static_cast<double>(std::max(8000.0f, visuals().engine.sampleRate)); }
    virtual bool presetPrint(int /*index*/, std::uint64_t& /*key*/,
                             std::function<std::array<float, 24>()>& /*job*/) const {
        return false;
    }

    static Section destSection(ParamId id);
    std::string_view destGroup(int param) const final;
    std::vector<std::string> destGroupOrder() const final;
    bool sounding() const final { return visuals().engine.active; }

    float reportedSource(int s) const { return visuals().engine.source[static_cast<std::size_t>(s)]; }
    float reportedPlayed(ParamId id) const { return visuals().engine.played[static_cast<std::size_t>(id)]; }
    hba::kit::LaneReport reportedLane(int m) const;
    ModSourceValues sourcesAtRest(const Params& set) const;
};

} // namespace tl::ui
