// SPDX-License-Identifier: GPL-3.0-or-later
// Everything the processor needs from Livecut Redux's parameter table (lc/params.h), as the engine's own settings:
// one function reads every parameter, so the plug-in, the editor's forecast and the tests play the same values.
#pragma once

#include "engine/Cutter.h"
#include "engine/Effects.h"
#include "engine/Fracture.h"
#include "engine/FrequencyEffects.h"
#include "engine/ImpactEffects.h"
#include "engine/PadGate.h"
#include "engine/Resonator.h"
#include "engine/RouteRack.h"
#include "engine/ExactEquality.h"
#include "hba/dsp/nonblocking.h"

#include <lc/params.h>

#include <cstdint>

namespace livecut::engine {

// The output's safety limiter (OutputMixer): the identity up to kLimiterKnee (-1.1 dBFS), then a C2-smooth linked
// shoulder that approaches kLimiterCeiling (-0.13 dBFS) and never reaches it (hba::dsp::softClip). The editor draws
// the same transfer.
inline constexpr double kLimiterKnee = 0.88;
inline constexpr double kLimiterCeiling = 0.985;
// Sub Anchor: below this crossover the dry input's low end plays in mono (an LR4 split at the same frequency on the
// dry and the wet), above it the cuts; under kSubAnchorOnHz it is off.
inline constexpr double kSubAnchorOnHz = 40.0;
inline constexpr double kSubAnchorMaxHz = 200.0;

enum class ProcessingMode : std::uint8_t { live, studio };

struct Settings {
    // What cuts.
    Performance performance;
    PrintParameters print;
    Procedure procedure = Procedure::cutProc11;
    int unitsPerBar = 8;
    std::uint32_t seed = 1;
    lc::SliceEnvelope sliceEnvelope{};
    double swingPercent = 50.0; // 50..75: the second sixteenth of each pair lands this late
    float accent = 0.0f;
    double groove = 0.0, humanise = 0.0;

    // How it plays: always while the host plays, or while Cut is held or latched, from the next beat or bar.
    lc::Play play = lc::Play::always;
    bool held = false, latch = false;
    PadQuantize quantize = PadQuantize::beat;
    bool hold = false; // Audio Hold

    // The output.
    float wet = 1.0f;
    float outputTrimDb = 0.0f;
    float subAnchorHz = 0.0f; // off below lc::kSubAnchorOffBelowHz
    bool limiter = false;

    // Studio's look-ahead: attack align and reverse.
    ProcessingMode requestedMode = ProcessingMode::live;
    bool attackAlign = false;
    float attackThresholdDb = 6.0f, reverseChance = 0.0f;

    // The cut side (Cutter::CutSideSettings): the procedures' settings and every per-cut effect.
    CutParameters cut; // cut.straight: every cut on even divisions of the beat
    CrusherParameters crusher;
    CombParameters comb;
    ImpactParameters impact;
    FractureParameters fracture; // the reader, Cut (classic) or Tape, and the Grain effect's Activity
    FrequencyParameters frequency;
    ResonatorParameters resonance;
    EffectRoute effectRoute = EffectRoute::impactResonatorFrequency;

    // The spectral engine.
    bool requestedSpectral = false, spectralFreeze = false;
    float spectralSmearMs = 0.0f, spectralMix = 1.0f;
    std::uint8_t captureMode() const noexcept HBA_NONBLOCKING {
        return captureProcedure(procedure, fracture.procedure, performance);
    }
    LIVECUT_EXACT_EQUALITY(Settings)
};

// Every parameter as the engine plays it: whole numbers rounded (lc::Params::whole), choices to their engine
// enums, Swing's 0.5..0.75 to 50..75 percent, the Grid to its units a bar, the Loop to its share of the bar, the
// Tape's Stop to its beats. Suction is the band-pass whose edges both close on the cutoff:
// low = 30^(1-s) * c^s and high = 18000^(1-s) * c^s for cutoff c and squeeze s.
Settings settingsFrom(const lc::Params&) noexcept HBA_NONBLOCKING;

// The settings a block of cuts plays (Cutter::BlockSettingsSource's answer).
Cutter::CutSideSettings cutSide(const Settings&) noexcept HBA_NONBLOCKING;

// Applies every setting the Cutter holds: structure, phrase settings, the cut side (what a block plays when no
// BlockSettingsSource is set), the fade, the swing and the accent. Not the output stage, the mode or the spectral
// engine, which the processor runs.
void apply(Cutter&, const Settings&);

} // namespace livecut::engine
