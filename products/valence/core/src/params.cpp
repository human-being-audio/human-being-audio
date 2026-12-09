// SPDX-License-Identifier: AGPL-3.0-or-later
#include "vl/params.h"

#include <hba/core/param_math.h>

#include <algorithm>
#include <cstdlib>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace vl {

namespace {
constexpr std::array<std::string_view, 8> kOscModes{
    "Saw Stack", "Classic VA", "Wavetable", "WavePWM", "Formant", "Pulse Stack", "Grain", "TZFM",
};

constexpr std::array<std::string_view, 17> kWaveBanks{
    "Prism Saw",     "Choir Pulse",    "Glass Bell",  "Brass Stack", "Acid Hollow",   "Metal FM",
    "Drawbar",       "Spectral Swarm", "Neuro Growl", "Reese Phase", "Sub Harmonics", "Riddim Metal",
    "Talkbox Vowel", "TZFM Tear",      "Dirty Organ", "Laser Comb",  "User WAV",
};

constexpr std::array<std::string_view, 6> kSubShapes{
    "Sine", "Triangle", "Square", "Direct Sine", "Direct Tri", "Direct Punch",
};

constexpr std::array<std::string_view, 15> kFilt1Types{
    "LP 24", "LP 12", "Ladder 24", "Ladder 18", "Ladder 12", "Ladder 6",  "HP 12",     "BP 12",
    "Notch", "Vowel", "Comb+",     "Comb-",     "Stagger 5", "FreqShift", "VariSlope",
};

constexpr std::array<std::string_view, 13> kFilt2Types{
    "LP 12", "LP 24", "HP 12",  "BP 12",     "Notch",     "Ladder 24", "Vowel",
    "Comb+", "Comb-", "Bypass", "Stagger 5", "FreqShift", "VariSlope",
};

constexpr std::array<std::string_view, 4> kFilterRoutings{"Serial 4", "Serial 6", "Parallel", "Split"};

constexpr std::array<std::string_view, 17> kSatTypes{
    "Off",          "Light Asym",   "Soft Asym",  "Tube Asym",   "Hard Asym",   "Parabolic C1",
    "Sine Fold",    "Digital Wrap", "Bit/Rate",   "Rectifier",   "Soft Bounce", "Key Crush",
    "Bright Drive", "Mid Drive",    "Scoop Fuzz", "Octave Fuzz", "Metal Fuzz",
};

constexpr std::array<std::string_view, 8> kCharacterModes{
    "Clean", "Vintage Air", "Sub Boost", "Disperser", "Fixed-Pt 24", "Bass Enhancer", "Stereo Wide", "Speaker Cab",
};

// The lane shapes and modes in hba::dsp::LaneWaveform's and LaneMode's order, in the words Tract Form uses.
constexpr std::array<std::string_view, 9> kLfoShapes{
    "Sine", "Triangle", "Ramp up", "Ramp down", "Square", "Steps", "Custom", "Drift", "ADSR",
};
static_assert(kLfoShapes.size() == static_cast<std::size_t>(LfoShape::adsr) + 1);

constexpr std::array<std::string_view, 5> kLfoModes{"Sync", "Retrig", "Envelope", "Free", "Free R"};
static_assert(kLfoModes.size() == static_cast<std::size_t>(LfoMode::freeRetrig) + 1);

// An LFO's lengths, feels, speeds and swings are the lanes' (hba/dsp/lane_math.h); a length of 7 is a quarter note.
constexpr auto kLengths = hba::dsp::kLaneLengthLabels;
constexpr auto kFeels = hba::dsp::kLaneFeelLabels;
static_assert(kLengths[7] == "1/4");
constexpr float kSpeedMin = hba::dsp::kLaneSpeedMin, kSpeedMax = hba::dsp::kLaneSpeedMax;
constexpr float kSwingMin = hba::dsp::kLaneSwingMin, kSwingMax = hba::dsp::kLaneSwingMax;
constexpr std::span<const std::string_view> kNoChoices{};

constexpr std::array<std::string_view, 11> kLfo1Dests{
    "Cutoff 1",   "Cutoff 1+2", "Wave Morph", "Pitch",     "Hyper Detune", "Shape / PW",
    "Filter Bal", "Drive",      "Filter FM",  "Env Morph", "Env Drive",
};

constexpr std::array<std::string_view, 12> kLfo2Dests{
    "Wave Morph", "Cutoff 2", "Osc 2 Pitch", "Shape / PW", "Phaser Freq", "FM Amount",
    "Res 1",      "Pan",      "Filter FM",   "Env FM",     "Env Sync",    "Env Pitch",
};

constexpr std::array<std::string_view, 7> kPlayModes{
    "Poly 16", "Mono", "Legato", "Mono Punch", "Unison 2x", "Unison 4x", "Uni 4x LFO",
};
constexpr std::array<std::string_view, 5> kBendLabels{"2 st", "5 st", "7 st", "12 st", "24 st"};
constexpr std::array<std::string_view, 5> kOctaveLabels{"-2 oct", "-1 oct", "0", "+1 oct", "+2 oct"};
constexpr std::array<std::string_view, 3> kQualityLabels{"1x", "2x", "4x"};

constexpr std::array<std::string_view, static_cast<std::size_t>(ModSource::count)> kModSourceNames{
    "Off",     "Velocity", "ModWheel", "Aftertouch", "MPE Slide", "KeyTrack", "Env Amp", "Env Filt", "LFO 1", "LFO 2",
    "Macro 1", "Macro 2",  "Macro 3",  "Macro 4",    "Macro 5",   "Macro 6",  "Macro 7", "Macro 8",  "Bend",
};

constexpr std::array<std::string_view, static_cast<std::size_t>(ModDest::count)> kModDestNames{
    "Cutoff 1",   "Cutoff 2",    "Res 1",      "Res 2",      "Drive",       "WT Morph",   "Shape/PW",   "Osc2 Pitch",
    "FM Amt",     "Hard Sync",   "Ring Mod",   "Filt Bal",   "Phaser Hz",   "Pan",        "Detune",     "Density",
    "Spread",     "Osc Mix",     "Sub",        "Noise",      "Osc2 Fine",   "Key Track",  "Env Amt",    "Amp Atk",
    "Amp Dec",    "Amp Sus",     "Amp Rel",    "Filt Atk",   "Filt Dec",    "Filt Sus",   "Filt Rel",   "LFO1 Rate",
    "LFO1 Depth", "LFO2 Rate",   "LFO2 Depth", "Phaser Mix", "Phaser Rate", "Chorus",     "Delay",      "Delay Time",
    "Reverb",     "Reverb Size", "Glide",      "Level",      "Mono Sub",    "LFO1 Speed", "LFO1 Phase", "LFO1 Swing",
    "LFO2 Speed", "LFO2 Phase",  "LFO2 Swing",
};
constexpr ParamSpec mutates(float share, ParamSpec s) {
    s.mutate = share;
    return s;
}
} // namespace

// Mutate (mutates) varies the voice: oscillators, filters, saturation and envelopes. It leaves alone the macros, the
// oscillator modes and banks, Osc 2's tuning, the sub, the filter models and routing, the LFOs (a depth can reach
// pitch), the effects, the voicing and the output.
const std::array<ParamSpec, kParamCount> kParams{{
    {ParamId::macro1, "macro1", "Macro 1", "%", ParamKind::continuous, 0.0f, 1.0f, 0.0f, 1.0f},
    {ParamId::macro2, "macro2", "Macro 2", "%", ParamKind::continuous, 0.0f, 1.0f, 0.0f, 1.0f},
    {ParamId::macro3, "macro3", "Macro 3", "%", ParamKind::continuous, 0.0f, 1.0f, 0.0f, 1.0f},
    {ParamId::macro4, "macro4", "Macro 4", "%", ParamKind::continuous, 0.0f, 1.0f, 0.0f, 1.0f},
    {ParamId::macro5, "macro5", "Macro 5", "%", ParamKind::continuous, 0.0f, 1.0f, 0.0f, 1.0f},
    {ParamId::macro6, "macro6", "Macro 6", "%", ParamKind::continuous, 0.0f, 1.0f, 0.0f, 1.0f},
    {ParamId::macro7, "macro7", "Macro 7", "%", ParamKind::continuous, 0.0f, 1.0f, 0.0f, 1.0f},
    {ParamId::macro8, "macro8", "Macro 8", "%", ParamKind::continuous, 0.0f, 1.0f, 0.0f, 1.0f},

    mutates(0.2f,
            {ParamId::cutoff1, "cutoff1", "Cutoff 1", "Hz", ParamKind::continuous, 20.0f, 20000.0f, 2400.0f, 0.0f}),
    mutates(0.25f, {ParamId::res1, "res1", "Res 1", "%", ParamKind::continuous, 0.0f, 1.0f, 0.25f, 1.0f}),
    mutates(0.3f, {ParamId::drive, "drive", "Drive", "%", ParamKind::continuous, 0.0f, 1.0f, 0.30f, 1.0f}),
    mutates(0.3f, {ParamId::filterBalance, "filterBalance", "Filter Bal", "", ParamKind::continuous, -1.0f, 1.0f, 0.0f,
                   1.0f}),
    mutates(0.2f,
            {ParamId::cutoff2, "cutoff2", "Cutoff 2", "Hz", ParamKind::continuous, 20.0f, 20000.0f, 6500.0f, 0.0f}),
    mutates(0.3f,
            {ParamId::hyperDetune, "hyperDetune", "Hyper Detune", "%", ParamKind::continuous, 0.0f, 1.0f, 0.38f, 1.0f}),
    {ParamId::hyperDensity, "hyperDensity", "Density", "saws", ParamKind::continuous, 1.0f, 9.0f, 5.0f, 1.0f},
    mutates(0.35f, {ParamId::wtMorph, "wtMorph", "Wave Morph", "%", ParamKind::continuous, 0.0f, 1.0f, 0.25f, 1.0f}),

    {ParamId::osc1Mode, "osc1Mode", "Osc 1 Mode", "", ParamKind::choice, 0.0f, 7.0f, 0.0f, 1.0f, kOscModes},
    {ParamId::osc1Wave, "osc1Wave", "Osc 1 Bank", "", ParamKind::choice, 0.0f, 16.0f, 0.0f, 1.0f, kWaveBanks},
    mutates(0.25f,
            {ParamId::hyperSpread, "hyperSpread", "Hyper Spread", "%", ParamKind::continuous, 0.0f, 1.0f, 0.65f, 1.0f}),
    mutates(0.3f, {ParamId::osc1Shape, "osc1Shape", "Shape / PW", "%", ParamKind::continuous, 0.0f, 1.0f, 0.50f, 1.0f}),
    {ParamId::subLevel, "subLevel", "Sub Level", "%", ParamKind::continuous, 0.0f, 1.0f, 0.32f, 1.0f},
    {ParamId::subShape, "subShape", "Sub Shape", "", ParamKind::choice, 0.0f, 5.0f, 0.0f, 1.0f, kSubShapes},
    mutates(0.15f, {ParamId::noiseLevel, "noiseLevel", "Noise", "%", ParamKind::continuous, 0.0f, 1.0f, 0.03f, 2.0f}),

    {ParamId::osc2Mode, "osc2Mode", "Osc 2 Mode", "", ParamKind::choice, 0.0f, 7.0f, 1.0f, 1.0f, kOscModes},
    {ParamId::osc2Wave, "osc2Wave", "Osc 2 Bank", "", ParamKind::choice, 0.0f, 16.0f, 1.0f, 1.0f, kWaveBanks},
    {ParamId::osc2Semi, "osc2Semi", "Osc 2 Semi", "st", ParamKind::continuous, -24.0f, 24.0f, 0.0f, 1.0f},
    {ParamId::osc2Fine, "osc2Fine", "Osc 2 Fine", "ct", ParamKind::continuous, -50.0f, 50.0f, 7.0f, 1.0f},
    mutates(0.3f,
            {ParamId::oscBalance, "oscBalance", "Osc Balance", "", ParamKind::continuous, -1.0f, 1.0f, -0.35f, 1.0f}),
    mutates(0.25f,
            {ParamId::syncAmount, "syncAmount", "Hard Sync", "%", ParamKind::continuous, 0.0f, 1.0f, 0.0f, 1.0f}),
    mutates(0.2f, {ParamId::fmAmount, "fmAmount", "Phase FM", "%", ParamKind::continuous, 0.0f, 1.0f, 0.0f, 1.8f}),
    mutates(0.2f, {ParamId::ringMod, "ringMod", "Ring Mod", "%", ParamKind::continuous, 0.0f, 1.0f, 0.0f, 1.0f}),

    {ParamId::filt1Type, "filt1Type", "Filter 1", "", ParamKind::choice, 0.0f, 14.0f, 2.0f, 1.0f, kFilt1Types},
    {ParamId::filt2Type, "filt2Type", "Filter 2", "", ParamKind::choice, 0.0f, 12.0f, 0.0f, 1.0f, kFilt2Types},
    {ParamId::res2, "res2", "Res 2", "%", ParamKind::continuous, 0.0f, 1.0f, 0.15f, 1.0f},
    {ParamId::filterRouting, "filterRouting", "Routing", "", ParamKind::choice, 0.0f, 3.0f, 0.0f, 1.0f, kFilterRoutings,
     false},
    {ParamId::cutoffLink, "cutoffLink", "Link Cutoffs", "", ParamKind::toggle, 0.0f, 1.0f, 0.0f, 1.0f, {}, false},
    mutates(0.2f, {ParamId::keyTrack, "keyTrack", "Key Track", "%", ParamKind::continuous, 0.0f, 1.0f, 0.50f, 1.0f}),
    mutates(0.15f,
            {ParamId::satType, "satType", "Saturation", "", ParamKind::choice, 0.0f, 16.0f, 2.0f, 1.0f, kSatTypes}),
    {ParamId::satPost, "satPost", "Post-Filter Sat", "", ParamKind::toggle, 0.0f, 1.0f, 0.0f, 1.0f},
    {ParamId::ladderPreSat, "ladderPreSat", "Post-P1 Sat", "", ParamKind::toggle, 0.0f, 1.0f, 1.0f, 1.0f},
    mutates(0.15f, {ParamId::vintageAir, "vintageAir", "Character", "", ParamKind::choice, 0.0f, 7.0f, 0.0f, 1.0f,
                    kCharacterModes}),
    mutates(0.25f,
            {ParamId::filtEnvAmt, "filtEnvAmt", "Filt Env", "%", ParamKind::continuous, -1.0f, 1.0f, 0.42f, 1.0f}),

    mutates(0.15f,
            {ParamId::ampAttack, "ampAttack", "Amp Atk", "s", ParamKind::continuous, 0.0005f, 4.0f, 0.0045f, 0.0f}),
    mutates(0.2f, {ParamId::ampDecay, "ampDecay", "Amp Dec", "s", ParamKind::continuous, 0.005f, 6.0f, 0.85f, 0.0f}),
    mutates(0.2f, {ParamId::ampSustain, "ampSustain", "Amp Sus", "%", ParamKind::continuous, 0.0f, 1.0f, 0.72f, 1.0f}),
    mutates(0.2f,
            {ParamId::ampRelease, "ampRelease", "Amp Rel", "s", ParamKind::continuous, 0.005f, 8.0f, 0.84f, 0.0f}),
    mutates(0.2f,
            {ParamId::filtAttack, "filtAttack", "Filt Atk", "s", ParamKind::continuous, 0.0005f, 4.0f, 0.006f, 0.0f}),
    mutates(0.25f,
            {ParamId::filtDecay, "filtDecay", "Filt Dec", "s", ParamKind::continuous, 0.005f, 6.0f, 1.09f, 0.0f}),
    mutates(0.25f,
            {ParamId::filtSustain, "filtSustain", "Filt Sus", "%", ParamKind::continuous, 0.0f, 1.0f, 0.25f, 1.0f}),
    mutates(0.2f,
            {ParamId::filtRelease, "filtRelease", "Filt Rel", "s", ParamKind::continuous, 0.005f, 8.0f, 1.0f, 0.0f}),

    // Only the LFOs' rates, speeds and depths are automatable (the rest are setup, and Live
    // shows an empty device panel past 64 automatable parameters). LFO 2 starts 270 degrees in: its triangle
    // starts at its trough, as Valence's always has.
    {ParamId::lfo1Shape, "lfo1Shape", "LFO 1 Shape", "", ParamKind::choice, 0.0f, 8.0f, 0.0f, 1.0f, kLfoShapes, false},
    {ParamId::lfo1Mode, "lfo1Mode", "LFO 1 Mode", "", ParamKind::choice, 0.0f, 4.0f, 3.0f, 1.0f, kLfoModes, false},
    {ParamId::lfo1Length, "lfo1Length", "LFO 1 Length", "", ParamKind::choice, 0.0f, 10.0f, 7.0f, 1.0f, kLengths,
     false},
    {ParamId::lfo1Feel, "lfo1Feel", "LFO 1 Feel", "", ParamKind::choice, 0.0f, 2.0f, 0.0f, 1.0f, kFeels, false},
    {ParamId::lfo1Rate, "lfo1Rate", "LFO 1 Rate", "Hz", ParamKind::continuous, 0.05f, 20.0f, 0.85f, 0.0f},
    {ParamId::lfo1Speed, "lfo1Speed", "LFO 1 Speed", "", ParamKind::continuous, kSpeedMin, kSpeedMax, 1.0f, 0.0f},
    {ParamId::lfo1Phase, "lfo1Phase", "LFO 1 Phase", "°", ParamKind::continuous, 0.0f, 360.0f, 0.0f, 1.0f, kNoChoices,
     false},
    {ParamId::lfo1Swing, "lfo1Swing", "LFO 1 Swing", "%", ParamKind::continuous, kSwingMin, kSwingMax, 0.5f, 1.0f,
     kNoChoices, false},
    {ParamId::lfo1Sustain, "lfo1Sustain", "LFO 1 Sustain", "%", ParamKind::continuous, 0.0f, 1.0f, 1.0f, 1.0f,
     kNoChoices, false},
    {ParamId::lfo1Loop, "lfo1Loop", "LFO 1 Loop", "", ParamKind::toggle, 0.0f, 1.0f, 0.0f, 1.0f, kNoChoices, false},
    {ParamId::lfo1Dest, "lfo1Dest", "LFO 1 Dest", "", ParamKind::choice, 0.0f, 10.0f, 0.0f, 1.0f, kLfo1Dests, false},
    {ParamId::lfo1Amt, "lfo1Amt", "LFO 1 Depth", "%", ParamKind::continuous, -1.0f, 1.0f, 0.12f, 1.0f},
    {ParamId::lfo2Shape, "lfo2Shape", "LFO 2 Shape", "", ParamKind::choice, 0.0f, 8.0f, 1.0f, 1.0f, kLfoShapes, false},
    {ParamId::lfo2Mode, "lfo2Mode", "LFO 2 Mode", "", ParamKind::choice, 0.0f, 4.0f, 3.0f, 1.0f, kLfoModes, false},
    {ParamId::lfo2Length, "lfo2Length", "LFO 2 Length", "", ParamKind::choice, 0.0f, 10.0f, 7.0f, 1.0f, kLengths,
     false},
    {ParamId::lfo2Feel, "lfo2Feel", "LFO 2 Feel", "", ParamKind::choice, 0.0f, 2.0f, 0.0f, 1.0f, kFeels, false},
    {ParamId::lfo2Rate, "lfo2Rate", "LFO 2 Rate", "Hz", ParamKind::continuous, 0.05f, 20.0f, 2.40f, 0.0f},
    {ParamId::lfo2Speed, "lfo2Speed", "LFO 2 Speed", "", ParamKind::continuous, kSpeedMin, kSpeedMax, 1.0f, 0.0f},
    {ParamId::lfo2Phase, "lfo2Phase", "LFO 2 Phase", "°", ParamKind::continuous, 0.0f, 360.0f, 270.0f, 1.0f, kNoChoices,
     false},
    {ParamId::lfo2Swing, "lfo2Swing", "LFO 2 Swing", "%", ParamKind::continuous, kSwingMin, kSwingMax, 0.5f, 1.0f,
     kNoChoices, false},
    {ParamId::lfo2Sustain, "lfo2Sustain", "LFO 2 Sustain", "%", ParamKind::continuous, 0.0f, 1.0f, 1.0f, 1.0f,
     kNoChoices, false},
    {ParamId::lfo2Loop, "lfo2Loop", "LFO 2 Loop", "", ParamKind::toggle, 0.0f, 1.0f, 0.0f, 1.0f, kNoChoices, false},
    {ParamId::lfo2Dest, "lfo2Dest", "LFO 2 Dest", "", ParamKind::choice, 0.0f, 11.0f, 0.0f, 1.0f, kLfo2Dests, false},
    {ParamId::lfo2Amt, "lfo2Amt", "LFO 2 Depth", "%", ParamKind::continuous, -1.0f, 1.0f, 0.0f, 1.0f},

    {ParamId::phaserMix, "phaserMix", "Phaser", "%", ParamKind::continuous, 0.0f, 1.0f, 0.0f, 1.0f},
    {ParamId::phaserRate, "phaserRate", "Phaser Rate", "Hz", ParamKind::continuous, 0.05f, 6.0f, 0.42f, 0.0f},
    {ParamId::chorusMix, "chorusMix", "Chorus", "%", ParamKind::continuous, 0.0f, 1.0f, 0.22f, 1.0f},
    {ParamId::delayMix, "delayMix", "Delay", "%", ParamKind::continuous, 0.0f, 1.0f, 0.18f, 1.0f},
    {ParamId::delayTime, "delayTime", "Delay Time", "s", ParamKind::continuous, 0.04f, 1.0f, 0.375f, 0.0f},
    {ParamId::reverbMix, "reverbMix", "Reverb", "%", ParamKind::continuous, 0.0f, 1.0f, 0.22f, 1.0f},
    {ParamId::reverbDecay, "reverbDecay", "Reverb Size", "s", ParamKind::continuous, 0.2f, 8.0f, 1.98f, 0.0f},

    {ParamId::playMode, "playMode", "Voice Mode", "", ParamKind::choice, 0.0f, 6.0f, 0.0f, 1.0f, kPlayModes, false},
    {ParamId::glide, "glide", "Glide", "s", ParamKind::continuous, 0.0f, 1.5f, 0.0f, 2.5f},
    {ParamId::bendRange, "bendRange", "Bend Range", "", ParamKind::choice, 0.0f, 4.0f, 0.0f, 1.0f, kBendLabels, false},
    {ParamId::octave, "octave", "Octave", "", ParamKind::choice, 0.0f, 4.0f, 2.0f, 1.0f, kOctaveLabels, false},
    {ParamId::quality, "quality", "Oversample", "", ParamKind::choice, 0.0f, 2.0f, 1.0f, 1.0f, kQualityLabels, false},
    {ParamId::outputGain, "outputGain", "Output", "dB", ParamKind::continuous, -24.0f, 12.0f, -3.0f, 1.0f},
    {ParamId::monoSubHz, "monoSubHz", "Mono Sub", "Hz", ParamKind::continuous, 20.0f, 180.0f, 95.0f, 0.0f},

}};

// Whole banks of eight for Push and other controllers, the macros first.
static_assert(kParamCount == 88, "Valence keeps eleven banks of eight host parameters");
static_assert(static_cast<std::size_t>(ParamId::macro1) == 0, "the macros are the first bank");
static_assert(static_cast<std::size_t>(ParamId::cutoff1) == 8,
              "the eight a controller reaches for next are the second bank");

std::optional<ParamId> findParam(std::string_view key) noexcept {
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        if (kParams[i].key == key)
            return static_cast<ParamId>(i);
    }
    return std::nullopt;
}

float clampToRange(const ParamSpec& s, float real) noexcept VL_NONBLOCKING {
    return hba::core::clampParam(real, s.min, s.max, s.def, s.kind == ParamKind::continuous);
}

float toNormalised(const ParamSpec& s, float real) noexcept VL_NONBLOCKING {
    return hba::core::toNormalisedLogSkew(real, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}

float fromNormalised(const ParamSpec& s, float norm) noexcept VL_NONBLOCKING {
    return hba::core::fromNormalisedLogSkew(norm, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}

std::string formatValue(const ParamSpec& s, float real) {
    const float v = clampToRange(s, real);
    if (s.kind == ParamKind::toggle)
        return v >= 0.5f ? "On" : "Off";
    if (s.kind == ParamKind::choice) {
        const int idx = std::clamp(static_cast<int>(std::lround(v)), 0, static_cast<int>(s.choices.size()) - 1);
        return std::string(s.choices[static_cast<std::size_t>(idx)]);
    }

    char buf[48];
    if (s.id == ParamId::lfo1Speed || s.id == ParamId::lfo2Speed)
        return std::string(hba::dsp::laneSpeedLabel(static_cast<double>(v))); // the step it plays
    if (s.id == ParamId::monoSubHz && v <= 22.0f)
        return "Off";
    if (s.unit == "Hz") {
        // At least two significant figures (0.050 Hz, 0.85 Hz, 2.4 Hz). Each form holds the values it shows
        // below the next form's start, so a value that rounds up to the next form is written in that one
        // (0.0996 is "0.10 Hz", 99.96 is "100 Hz") and its text reads back to the same text.
        struct Form {
            double below, scale;
            int decimals;
            const char* format;
        };
        static constexpr std::array<Form, 6> kForms{{{0.1, 1.0, 3, "%.3f Hz"},
                                                     {1.0, 1.0, 2, "%.2f Hz"},
                                                     {100.0, 1.0, 1, "%.1f Hz"},
                                                     {1000.0, 1.0, 0, "%.0f Hz"},
                                                     {10000.0, 0.001, 2, "%.2fk Hz"},
                                                     {1.0e30, 0.001, 1, "%.1fk Hz"}}};
        const auto hz = static_cast<double>(v);
        for (const auto& form : kForms) {
            const double unit = std::pow(10.0, form.decimals);
            const double shown = std::round(hz * form.scale * unit) / unit / form.scale;
            if (shown < form.below) {
                std::snprintf(buf, sizeof buf, form.format, hz * form.scale);
                return buf;
            }
        }
    }
    if (s.unit == "s") {
        if (v < 0.0005f)
            return "Off";
        // A tenth of a millisecond below 10 ms (a 0.75 ms attack is not "1 ms"), whole ones up to a second.
        const double ms = static_cast<double>(v) * 1000.0;
        if (std::round(ms * 10.0) < 100.0)
            std::snprintf(buf, sizeof buf, "%.1f ms", ms);
        else if (std::round(ms) < 1000.0)
            std::snprintf(buf, sizeof buf, "%.0f ms", ms);
        else
            std::snprintf(buf, sizeof buf, "%.2f s", static_cast<double>(v));
        return buf;
    }
    if (s.unit == "%") {
        if (s.min < 0.0f)
            std::snprintf(buf, sizeof buf, "%+.0f%%", static_cast<double>(v * 100.0f));
        else
            std::snprintf(buf, sizeof buf, "%.0f%%", static_cast<double>(v * 100.0f));
        return buf;
    }
    if (s.unit == "dB") {
        std::snprintf(buf, sizeof buf, "%+.1f dB", static_cast<double>(v));
        return buf;
    }
    if (s.unit == "°") {
        std::snprintf(buf, sizeof buf, "%.0f°", static_cast<double>(v));
        return buf;
    }
    if (s.unit == "saws") {
        std::snprintf(buf, sizeof buf, "%.1f", static_cast<double>(v));
        return buf;
    }
    if (s.unit == "st") {
        std::snprintf(buf, sizeof buf, "%+.0f st", static_cast<double>(std::round(v)));
        return buf;
    }
    if (s.unit == "ct") {
        std::snprintf(buf, sizeof buf, "%+.1f ct", static_cast<double>(v));
        return buf;
    }
    if (s.id == ParamId::oscBalance) {
        if (std::abs(v) < 0.03f)
            return "50/50";
        if (v < 0.0f)
            std::snprintf(buf, sizeof buf, "O1:%d%%",
                          static_cast<int>(std::lround((1.0f - (v + 1.0f) * 0.5f) * 100.0f)));
        else
            std::snprintf(buf, sizeof buf, "O2:%d%%", static_cast<int>(std::lround(((v + 1.0f) * 0.5f) * 100.0f)));
        return buf;
    }
    if (s.id == ParamId::filterBalance) {
        // The louder filter's share of the output (filterBalanceShare): "F1 75%" is three quarters Filter 1.
        // Centre only where the shares round to half each.
        const double f2 = filterBalanceShare(static_cast<double>(v));
        const long percent = std::lround(100.0 * std::max(f2, 1.0 - f2));
        if (percent == 50)
            return "Center";
        std::snprintf(buf, sizeof buf, "%s %ld%%", f2 < 0.5 ? "F1" : "F2", percent);
        return buf;
    }
    std::snprintf(buf, sizeof buf, "%.2f", static_cast<double>(v));
    return buf;
}

std::optional<float> parseValueText(const ParamSpec& s, std::string_view text) {
    if (s.id == ParamId::lfo1Speed || s.id == ParamId::lfo2Speed) {
        const auto speed = hba::dsp::parseLaneSpeed(text);
        if (!speed)
            return std::nullopt;
        return clampToRange(s, static_cast<float>(*speed));
    }
    std::string t;
    for (char c : text)
        t.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    const auto first = t.find_first_not_of(" \t");
    if (first == std::string::npos)
        return std::nullopt;
    t = t.substr(first, t.find_last_not_of(" \t") - first + 1);
    const auto lower = [](std::string_view v) {
        std::string out;
        for (char c : v)
            out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        return out;
    };

    if (s.kind == ParamKind::toggle) {
        if (t == "on" || t == "1" || t == "true" || t == "yes")
            return 1.0f;
        if (t == "off" || t == "0" || t == "false" || t == "no")
            return 0.0f;
        return std::nullopt;
    }
    if (s.kind == ParamKind::choice) {
        for (std::size_t i = 0; i < s.choices.size(); ++i) {
            if (lower(s.choices[i]) == t)
                return static_cast<float>(i);
        }
        return std::nullopt;
    }
    if (t == "off" && (s.id == ParamId::monoSubHz || s.min <= 0.0f))
        return s.min;
    if (s.id == ParamId::filterBalance && t == "center")
        return 0.0f;
    if (s.id == ParamId::oscBalance) {
        // The forms the instrument writes: "50/50", "O1:65%", "O2:65%", and the editor's "70:30".
        if (t == "50/50" || t == "50:50")
            return 0.0f;
        const auto colon = t.find(':');
        if (colon != std::string::npos) {
            const auto parseTrailingPct = [](const char* start, double& out) {
                char* end = nullptr;
                out = std::strtod(start, &end);
                if (end == start || !std::isfinite(out))
                    return false;
                bool sawPct = false;
                for (const char* c = end; *c != '\0'; ++c) {
                    if (*c == ' ')
                        continue;
                    if (*c == '%' && !sawPct) {
                        sawPct = true;
                        continue;
                    }
                    return false;
                }
                return true;
            };
            std::string head = t.substr(0, colon);
            while (!head.empty() && head.back() == ' ')
                head.pop_back();
            double rightVal = 0.0;
            if (!parseTrailingPct(t.c_str() + colon + 1, rightVal))
                return std::nullopt;
            if (head == "o1")
                return clampToRange(s, static_cast<float>(1.0 - 2.0 * (rightVal / 100.0)));
            if (head == "o2")
                return clampToRange(s, static_cast<float>(2.0 * (rightVal / 100.0) - 1.0));
            double a = 0.0;
            if (!parseTrailingPct(head.c_str(), a))
                return std::nullopt;
            const double b = rightVal;
            if (a >= 0.0 && b >= 0.0 && a + b > 0.0)
                return clampToRange(s, static_cast<float>(2.0 * b / (a + b) - 1.0));
            return std::nullopt;
        }
    }
    if (s.id == ParamId::filterBalance && (t.rfind("f1", 0) == 0 || t.rfind("f2", 0) == 0)) {
        // "F1 75%": Filter 1's share of the output, as formatValue writes it.
        char* shareEnd = nullptr;
        const double share = std::strtod(t.c_str() + 2, &shareEnd) / 100.0;
        if (shareEnd == t.c_str() + 2 || !std::isfinite(share))
            return std::nullopt;
        return clampToRange(s, static_cast<float>(t[1] == '1' ? 1.0 - 2.0 * share : 2.0 * share - 1.0));
    }

    char* end = nullptr;
    const double number = std::strtod(t.c_str(), &end);
    if (end == t.c_str() || !std::isfinite(number))
        return std::nullopt;
    std::string suffix;
    for (const char* c = end; *c != '\0'; ++c) {
        if (*c != ' ')
            suffix.push_back(*c);
    }

    double v = number;
    const bool percent = s.unit == "%" || (s.unit.empty() && s.min == -1.0f && s.max == 1.0f);
    if (s.unit == "Hz") {
        if (suffix == "k" || suffix == "khz")
            v *= 1000.0;
        else if (!suffix.empty() && suffix != "hz")
            return std::nullopt;
    } else if (s.unit == "s") {
        if (suffix == "ms")
            v *= 0.001;
        else if (suffix.empty() && v > static_cast<double>(s.max)) // "350" for a decay means ms
            v *= 0.001;
        else if (!suffix.empty() && suffix != "s" && suffix != "sec")
            return std::nullopt;
    } else if (s.unit == "°") {
        if (!suffix.empty() && suffix != "°" && suffix != "deg" && suffix != "degrees")
            return std::nullopt;
    } else if (percent) {
        if (!suffix.empty() && suffix != "%")
            return std::nullopt;
        v *= 0.01;
    } else if (!suffix.empty() && lower(s.unit) != suffix && !(s.unit == "st" && suffix == "semi") &&
               !(s.unit == "ct" && suffix == "cents")) {
        return std::nullopt;
    }
    return clampToRange(s, static_cast<float>(v));
}

hba::dsp::LaneTime lfoTime(const Params& params, int lane) noexcept VL_NONBLOCKING {
    return lfoTime(params, lane, LfoTimeMods{});
}

hba::dsp::LaneTime lfoTime(const Params& params, int lane, const LfoTimeMods& mods) noexcept VL_NONBLOCKING {
    namespace dsp = hba::dsp;
    dsp::LaneTime t;
    t.mode = static_cast<LfoMode>(params.choice(lfoParam(lane, LfoField::mode)));
    t.feel = params.choice(lfoParam(lane, LfoField::feel));
    t.gridQuarters =
        dsp::kLaneLengthQuarters[static_cast<std::size_t>(params.choice(lfoParam(lane, LfoField::length)))];
    t.speed =
        dsp::laneSpeedStep(static_cast<double>(params[lfoParam(lane, LfoField::speed)]) * std::exp2(mods.speedOctaves));
    t.quarters = t.gridQuarters * dsp::laneFeelFactor(t.feel) / t.speed;
    t.hz = std::clamp(static_cast<double>(params[lfoParam(lane, LfoField::rate)]) * std::exp2(mods.rateOctaves),
                      static_cast<double>(dsp::kLaneFloorHz), kLfoMaxModHz) *
           t.speed;
    t.swing = std::clamp(static_cast<double>(params[lfoParam(lane, LfoField::swing)]) + mods.swing,
                         static_cast<double>(dsp::kLaneSwingMin), static_cast<double>(dsp::kLaneSwingMax));
    double phase = static_cast<double>(params[lfoParam(lane, LfoField::phase)]) + mods.phaseDeg;
    // Envelope reads its phase as where in the cycle it starts: a route past either end comes round.
    if (t.mode == LfoMode::oneShot)
        phase -= 360.0 * std::floor(phase / 360.0);
    t.phaseDeg = phase;
    t.sustain = static_cast<double>(params[lfoParam(lane, LfoField::sustain)]);
    t.loop = params.flag(lfoParam(lane, LfoField::loop));
    return t;
}

LfoCurves defaultLfoCurves() noexcept {
    LfoCurves out{};
    // Lane 0: Punchy neuro-wobble / swell-and-snap modulation curve
    hba::dsp::addPoint(out[0], {0.0f, -0.85f, -0.45f, hba::dsp::Segment::line});
    hba::dsp::addPoint(out[0], {0.22f, 1.0f, 0.35f, hba::dsp::Segment::line});
    hba::dsp::addPoint(out[0], {0.58f, -0.15f, -0.35f, hba::dsp::Segment::line});
    hba::dsp::addPoint(out[0], {0.78f, 0.72f, 0.45f, hba::dsp::Segment::line});

    // Lane 1: Syncopated 3-hit UK/DnB rhythmic gate-step curve
    hba::dsp::addPoint(out[1], {0.0f, 0.95f, 0.40f, hba::dsp::Segment::line});
    hba::dsp::addPoint(out[1], {0.31f, -0.90f, 0.0f, hba::dsp::Segment::hold});
    hba::dsp::addPoint(out[1], {0.375f, 0.78f, 0.45f, hba::dsp::Segment::line});
    hba::dsp::addPoint(out[1], {0.68f, -0.90f, 0.0f, hba::dsp::Segment::hold});
    hba::dsp::addPoint(out[1], {0.75f, 0.55f, 0.35f, hba::dsp::Segment::line});
    return out;
}

std::string_view modSourceName(ModSource s) noexcept {
    const auto idx = static_cast<std::size_t>(s);
    return idx < kModSourceNames.size() ? kModSourceNames[idx] : "Off";
}

std::string_view modDestName(ModDest d) noexcept {
    const auto idx = static_cast<std::size_t>(d);
    return idx < kModDestNames.size() ? kModDestNames[idx] : "Cutoff 1";
}

std::optional<ModSource> findModSource(std::string_view name) noexcept {
    for (std::size_t i = 0; i < kModSourceNames.size(); ++i) {
        if (kModSourceNames[i] == name)
            return static_cast<ModSource>(i);
    }
    return std::nullopt;
}

std::optional<ModDest> findModDest(std::string_view name) noexcept {
    for (std::size_t i = 0; i < kModDestNames.size(); ++i) {
        if (kModDestNames[i] == name)
            return static_cast<ModDest>(i);
    }
    return std::nullopt;
}

// The init patch plays the wheel and aftertouch the way Valence always has, through ordinary routes the
// player can see, change and remove: aftertouch opens both filters (+0.45 and +0.35 octave) and moves the
// wave morph (+0.25); the wheel deepens LFO 1 (+0.35). Factory presets carry their own matrices.
ModMatrix defaultModMatrix() noexcept {
    const auto amountFor = [](ModDest dest, double move) { return static_cast<float>(move / modDestInfo(dest).reach); };
    ModMatrix m{};
    m[0] = {ModSource::aftertouch, ModDest::cutoff1, amountFor(ModDest::cutoff1, 0.45), {}};
    m[1] = {ModSource::aftertouch, ModDest::cutoff2, amountFor(ModDest::cutoff2, 0.35), {}};
    m[2] = {ModSource::aftertouch, ModDest::wtMorph, amountFor(ModDest::wtMorph, 0.25), {}};
    m[3] = {ModSource::modWheel, ModDest::lfo1Amt, amountFor(ModDest::lfo1Amt, 0.35), {}};
    return m;
}

} // namespace vl
