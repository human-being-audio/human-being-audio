// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// One-sentence musician-facing reference help for every Sistrum parameter.
#pragma once

#include "ss/params.h"

#include <hba/core/param_help.h>

#include <array>
#include <string_view>

namespace ss {

inline constexpr std::array<hba::core::ParamHelp, kParamCount> kParamHelp = [] {
    std::array<hba::core::ParamHelp, kParamCount> h{};
    for (std::size_t i = 0; i < kParamCount; ++i)
        h[i].key = kParams[i].key;
    auto set = [&](ParamId id, std::string_view text) { h[static_cast<std::size_t>(id)].text = text; };

    set(ParamId::macro1, "Sweeps Macro 1 across its assigned destinations in the modulation matrix.");
    set(ParamId::macro2, "Sweeps Macro 2 across its assigned destinations in the modulation matrix.");
    set(ParamId::macro3, "Sweeps Macro 3 across its assigned destinations in the modulation matrix.");
    set(ParamId::macro4, "Sweeps Macro 4 across its assigned destinations in the modulation matrix.");
    set(ParamId::macro5, "Sweeps Macro 5 across its assigned destinations in the modulation matrix.");
    set(ParamId::macro6, "Sweeps Macro 6 across its assigned destinations in the modulation matrix.");
    set(ParamId::macro7, "Sweeps Macro 7 across its assigned destinations in the modulation matrix.");
    set(ParamId::macro8, "Sweeps Macro 8 across its assigned destinations in the modulation matrix.");

    set(ParamId::metalBank, "Selects the six-oscillator inharmonic tuning bank for the analog metallic matrix.");
    set(ParamId::metalLogic,
        "Chooses how the six metallic oscillators combine: sum, XOR logic, ring pairs, CMOS mux, or cross-FM.");
    set(ParamId::metalFreq, "Sets the fundamental tuning of the six-oscillator analog metallic cluster.");
    set(ParamId::metalSpread, "Compresses or expands the frequency spacing across the six metallic oscillators.");
    set(ParamId::metalDetune,
        "Adds analog component tolerance detune and subtle thermal pitch drift to the metallic bank.");
    set(ParamId::metalBpFreq, "Tunes the resonant analog bandpass filter sculpting the metallic matrix spectrum.");
    set(ParamId::metalBpQ, "Sets the resonance focus of the metallic matrix bandpass resonator.");
    set(ParamId::metalLevel, "Sets the mix level of the six-oscillator analog metallic matrix.");

    set(ParamId::plateAlloy,
        "Selects the 24-mode cymbal alloy geometry: B20 bronze, B8 sheet, titanium, trash plate, or bell dome.");
    set(ParamId::platePitch, "Sets the fundamental resonant pitch of the 24-mode physical cymbal plate.");
    set(ParamId::plateStrike,
        "Moves the virtual stick impact radially from the central bell dome across the bow to the rim edge.");
    set(ParamId::plateStretch,
        "Warps the upper modal ratios to model hand-hammering stiffness and lathing dispersion.");
    set(ParamId::plateShimmer,
        "Controls nonlinear energy transfer from low bending modes into shimmering high-frequency cymbal wash.");
    set(ParamId::plateRivets, "Adds stochastic brass sizzle-rivet bounces excited by the vibrating cymbal plate.");
    set(ParamId::plateDecay, "Sets the natural ringing decay time of the open 24-mode bronze cymbal plate.");
    set(ParamId::clutchOpen,
        "Opens or closes the physical hi-hat foot clutch from tight closed through half-open slosh to wide open.");
    set(ParamId::plateLevel, "Sets the mix level of the 24-mode physical bronze cymbal plate.");

    set(ParamId::shakerModel,
        "Selects the physical shaker body model: egg shaker, cabasa, tambourine, maraca, rainstick, or glass grit.");
    set(ParamId::shakerDensity,
        "Controls the stochastic particle count and micro-collision density inside the shaker chamber.");
    set(ParamId::shakerTone, "Tunes the resonant grain and housing center frequency of the granular shaker.");
    set(ParamId::shakerRes, "Sets the cavity resonance Q and metallic jingle ring of the shaker housing.");
    set(ParamId::shakerFlick, "Adds a natural wrist rebound back-flick following the primary forward shaker throw.");
    set(ParamId::shakerDecay, "Sets the gesture burst duration of each granular shaker throw.");
    set(ParamId::shakerLevel, "Sets the mix level of the stochastic granular shaker engine.");

    set(ParamId::stickType,
        "Selects the physical stick tip exciter: wood tip, nylon tip, brush wire, rod click, or rim clack.");
    set(ParamId::stickLevel, "Sets the transient level of the stick tip impact at hit onset.");
    set(ParamId::stickHardness, "Adjusts stick tip brightness and contact crispness from soft felt to hard nylon.");
    set(ParamId::airLevel, "Sets the level of the sculpted high-frequency air and sizzle noise layer.");
    set(ParamId::airColor, "Tilts the air noise layer from dark brushed wash to crisp top-end sheen.");
    set(ParamId::hpCutoff, "Sets the cutoff frequency of the resonant master high-pass cleanup filter.");
    set(ParamId::hpRes, "Adds resonant knee emphasis at the master high-pass cutoff for punchy hi-hat presence.");
    set(ParamId::toneTilt,
        "Tilts the overall spectral balance around 2.2 kHz for warm bronze body or bright studio air.");

    set(ParamId::closedDecay, "Sets the amplitude decay time for tight closed hi-hat and short metallic ticks.");
    set(ParamId::openDecay, "Sets the amplitude decay time for open hi-hats, crashes, rides, and long washes.");
    set(ParamId::attackMs, "Shapes the hit onset time from razor-sharp transient snap to brushed swell.");
    set(ParamId::chokeMs, "Sets how rapidly a closed hi-hat or pedal chick physically damps an open cymbal ring.");
    set(ParamId::velToOpen, "Scales how strongly hit velocity opens the hi-hat clutch and excites bronze shimmer.");
    set(ParamId::velToBright, "Scales how strongly hit velocity brightens stick hardness and metallic filter focus.");

    set(ParamId::grooveMode,
        "Selects top-loop sequencer behavior: Off for live MIDI, Top-Loop while held, or Latch Loop.");
    set(ParamId::grooveRate, "Sets the tempo-synced step grid division for the four-lane micro-groove sequencer.");
    set(ParamId::grooveSwing, "Shifts off-beat steps later for classic club, house, and UK garage swing feel.");
    set(ParamId::grooveHuman, "Applies subtle deterministic micro-timing and velocity drift across looping bars.");
    set(ParamId::grooveHatLen, "Sets the polymetric step loop length for the Hi-Hat lane.");
    set(ParamId::grooveShkLen, "Sets the polymetric step loop length for the Shaker lane.");
    set(ParamId::grooveCymLen, "Sets the polymetric step loop length for the Cymbal lane.");
    set(ParamId::grooveMetLen, "Sets the polymetric step loop length for the Metallic Perc lane.");
    set(ParamId::grooveChoke, "Enables automatic physical choking of open hi-hat steps by subsequent closed steps.");

    set(ParamId::drive, "Drives the antiderivative analog console saturator for crisp harmonic glue and warmth.");
    set(ParamId::crunch, "Engages vintage 12-bit drum-sampler clock reduction and quantization grit.");
    set(ParamId::transPunch, "Enhances or softens initial transient attack snap across all synthesized percussion.");
    set(ParamId::roomMix, "Blends the modulated stereo studio overhead drum room.");
    set(ParamId::roomSize, "Adjusts the reflection size and decay of the studio overhead drum room.");
    set(ParamId::stereoWidth, "Controls stereo Haas spread and modal/bead panorama width.");
    set(ParamId::pitchTune, "Transposes the entire metallic matrix and cymbal plate tuning in semitones.");
    set(ParamId::motion, "Scales the depth of all four Motion curve modulators across the matrix.");
    set(ParamId::outputGain, "Sets the master output level trim in decibels.");

    set(ParamId::midiMap,
        "Selects MIDI note mapping: GM Kit drum layout, Chromatic pitch tracking, or Single audition.");
    set(ParamId::bendRange, "Sets the pitch-bend range in semitones.");
    set(ParamId::quality,
        "Sets oversampling quality for live playback; bounce quality can run higher on offline render.");
    set(ParamId::panSpread, "Spreads individual top-loop lanes and modal partials across the stereo field.");
    set(ParamId::limit, "Engages the transparent soft output safety limiter.");
    set(ParamId::ceiling, "Sets the maximum output ceiling when the safety limiter is active.");
    set(ParamId::touchPlay, "Allows clicking or dragging the 3D cymbal surface to audition hits directly.");

    set(ParamId::mod1Speed, "Multiplies the playback speed of Motion lane 1.");
    set(ParamId::mod2Speed, "Multiplies the playback speed of Motion lane 2.");
    set(ParamId::mod3Speed, "Multiplies the playback speed of Motion lane 3.");
    set(ParamId::mod4Speed, "Multiplies the playback speed of Motion lane 4.");

    for (int m = 0; m < kModCount; ++m) {
        set(modParam(m, ModField::on), "Turns this Motion modulator on or off.");
        set(modParam(m, ModField::rate), "Sets this Motion lane's tempo-synced bar length.");
        set(modParam(m, ModField::phase), "Offsets the starting phase of this Motion lane.");
        set(modParam(m, ModField::depth), "Scales the output depth of this Motion lane.");
        set(modParam(m, ModField::shape), "Selects the waveform or drawn curve played by this Motion lane.");
        set(modParam(m, ModField::follow), "Optionally locks this Motion lane's timing to another lane.");
        set(modParam(m, ModField::ratio), "Sets the clock multiplier or divider when following another Motion lane.");
        set(modParam(m, ModField::mode),
            "Selects how this Motion lane runs: Sync, Retrig, Envelope, Free, or Free Retrig.");
        set(modParam(m, ModField::hz), "Sets the free-running frequency of this Motion lane in hertz.");
        set(modParam(m, ModField::sustain), "Sets the sustain hold level when this Motion lane runs in Envelope mode.");
        set(modParam(m, ModField::loop), "Repeats the envelope curve continuously while a note is held.");
        set(modParam(m, ModField::feel), "Applies Straight, Triplet, or Dotted timing feel to this Motion lane.");
        set(modParam(m, ModField::swing), "Applies rhythmic swing offset to this Motion lane's phase.");
    }
    return h;
}();

constexpr std::string_view paramHelp(ParamId id) noexcept { return kParamHelp[static_cast<std::size_t>(id)].text; }

} // namespace ss
