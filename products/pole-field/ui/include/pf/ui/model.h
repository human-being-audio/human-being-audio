// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <hba/ui/accessible_controls.h>

#include "pf/cubes.h"
#include "pf/lanes.h"
#include "pf/params.h"

#include <array>
#include <string>
#include <vector>

namespace pf::ui {

struct Visuals {
    static constexpr int kGonioPoints = 256;
    static constexpr int kSpectrumBands = 160;
    static constexpr int kEnvHistoryPoints = 64;

    std::array<float, kGonioPoints> gonioLeft {};
    std::array<float, kGonioPoints> gonioRight {};
    float correlation = 0.0f;

    std::array<float, kSpectrumBands> spectrumDb {};
    std::array<float, kEnvHistoryPoints> envHistory{};

    float peakDbLeft = -100.0f;
    float peakDbRight = -100.0f;
    float gainReductionDb = 0.0f;

    std::array<float, kLaneCount> lanePhase {};
    std::array<float, kLaneCount> laneValue {};
    double ppq = 0.0;
    double notePpq = 0.0;
    double freeSec = 0.0;
    double noteSec = 0.0;
    double sampleRate = 48000.0;
    int osFactor = 4;

    // Effective modulated Z-plane values from the audio engine.
    float effMorphX = 0.36f;
    float effMorphY = 0.28f;
    float effMorphZ = 0.18f;
    float effFreq = 0.0f;
    float effRes = 0.62f;
    float effDrive = 0.34f;
    float effTransform = 0.0f;
    float effSpread = 0.22f;
    float effFmAmount = 0.0f;
    float envLevel = 0.0f;
    float midiShiftSt = 0.0f;
    int activeNote = -1;
};

struct PresetInfo {
    std::string name;
    std::string category;
};

class Model : public hba::ui::PresetMenuHost {
  public:
    virtual ~Model() = default;

    virtual float get(ParamId id) const = 0;
    virtual void begin(ParamId id) = 0;
    virtual void set(ParamId id, float real) = 0;
    virtual void end(ParamId id) = 0;
    // A discrete step (mouse-wheel notch, arrow key). Models with undo history coalesce a burst on one
    // control into a single step; by default it is a plain begin().
    virtual void beginNudge(ParamId id) { begin(id); }

    virtual void refreshVisuals() {}
    virtual const Visuals& visuals() = 0;

    virtual Curve laneCurve(int lane) const = 0;
    virtual void setLaneCurve(int lane, const Curve& curve) = 0;
    // A drawn edit of `lane`'s curve: writes it and switches the lane's shape to Custom. Models with undo
    // history record both as one step; by default they are two separate writes.
    virtual void setCustomLaneCurve(int lane, const Curve& curve) {
        setLaneCurve(lane, curve);
        const ParamId shape = laneParam(lane, LaneField::shape);
        if (static_cast<LaneShape>(static_cast<int>(get(shape) + 0.5f)) != LaneShape::custom) {
            begin(shape);
            set(shape, static_cast<float>(LaneShape::custom));
            end(shape);
        }
    }

    virtual ImprintData imprint() const = 0;
    virtual std::string imprintLabel() const = 0;
    virtual std::string imprintSlotLabel(int slot) const { return slot == 0 ? imprintLabel() : std::string(); }
    virtual void browseImprintAudio() = 0;
    virtual void browseImprintAudioSlot(int slot) {
        (void)slot;
        browseImprintAudio();
    }
    virtual void captureLiveImprint(int slot = 0) { (void)slot; }
    virtual void clearImprint() = 0;
    virtual void clearImprintSlot(int slot) {
        (void)slot;
        clearImprint();
    }

    virtual std::string presetName() const = 0;
    virtual std::vector<PresetInfo> presets() const = 0;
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
}
