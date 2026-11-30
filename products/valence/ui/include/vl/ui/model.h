// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <hba/ui/accessible_controls.h>

#include "vl/engine.h"
#include "vl/params.h"
#include "vl/preset.h"

#include <string>
#include <vector>

namespace vl::ui {

struct PresetInfo {
    std::string name;
    std::string category;
};

class Model : public hba::ui::PresetMenuHost {
  public:
    virtual ~Model() = default;

    virtual float get(ParamId id) const = 0;
    virtual void begin(ParamId id) = 0;
    virtual void beginNudge(ParamId id) { begin(id); }
    virtual void beginPair(ParamId a, ParamId b) {
        begin(a);
        begin(b);
    }
    // Opens a second parameter's gesture inside one already begun, as part of the same undo step.
    virtual void beginJoined(ParamId id) { begin(id); }
    virtual void set(ParamId id, float real) = 0;
    virtual void end(ParamId id) = 0;
    virtual void endPair(ParamId a, ParamId b) {
        end(a);
        end(b);
    }

    virtual hba::dsp::Curve customLfoCurve(int lane) const {
        const auto defs = defaultLfoCurves();
        return defs[static_cast<std::size_t>(std::clamp(lane, 0, kLfoLaneCount - 1))];
    }
    virtual void beginCurveEdit() {}
    virtual void setCustomLfoCurve(int /*lane*/, const hba::dsp::Curve& /*curve*/) {}
    virtual void setCustomLfoCurveSingleStep(int lane, const hba::dsp::Curve& curve) {
        beginCurveEdit();
        setCustomLfoCurve(lane, curve);
    }

    // The macros' names (empty: the editor names a macro after what it moves). Renaming is an undo step.
    virtual std::string macroName(int /*k*/) const { return {}; }
    virtual void setMacroName(int /*k*/, const std::string& /*name*/) {}
    // Favourite presets, by name, kept for every session; false means they could not be kept.
    virtual std::vector<std::string> favourites() const { return {}; }
    virtual bool setFavourites(const std::vector<std::string>& /*names*/) { return false; }

    // The user's saved LFO shapes (the factory ones belong to the editor). The editor reads the
    // list fresh, edits it and hands it back whole; false means it could not be kept.
    virtual std::vector<CurveShape> userCurves() const { return {}; }
    virtual bool setUserCurves(const std::vector<CurveShape>& /*shapes*/) { return false; }

    virtual ModSlot modSlot(int /*index*/) const { return ModSlot{}; }
    virtual void beginMatrixEdit() {}
    virtual void setModSlot(int /*index*/, const ModSlot& /*slot*/) {}
    virtual std::string userWavName() const { return {}; }

    // Per-stage signal history for the spectral bench; null when no engine is attached.
    virtual const StageScope* stageScope() const { return nullptr; }
    virtual double sampleRate() const { return 48000.0; }

    virtual void refreshVisuals() {}
    virtual const TelemetrySnapshot& visuals() = 0;

    virtual std::string presetName() const = 0;
    virtual std::vector<PresetInfo> presets() const = 0;
    // The parameter values a preset would load, for previews. False if unavailable.
    virtual bool presetParams(int /*index*/, Params& /*out*/) const { return false; }
    virtual void loadPreset(int index) = 0;
    virtual void stepPreset(int delta) = 0;
    virtual void savePreset() = 0;

    virtual bool canUndo() const { return false; }
    virtual bool canRedo() const { return false; }
    virtual void undo() {}
    virtual void redo() {}
    virtual bool isSlotB() const { return false; }
    virtual void toggleAB() {}
    virtual void copyAB() {}
};

} // namespace vl::ui
