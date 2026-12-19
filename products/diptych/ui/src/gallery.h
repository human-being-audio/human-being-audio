// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "panels.h"

#include <array>
#include <string_view>

namespace dp::ui {

inline constexpr std::array<std::string_view, 5> kBrands{"HBA-2X9", "Tract Form", "Diptych", "Nitride", "Kymogram"};
constexpr std::string_view brandName(Source source) { return kBrands[static_cast<std::size_t>(source)]; }

struct Voice {
    Source source;
    std::string_view title;
    std::string_view detail;
};

// Studio names stay short in a host. In the editor the title identifies the topology,
// and the source names a product that plays that implementation.
inline constexpr std::array<Voice, kModelCount + kInstrumentCount - 1> kVoices{{
    {Source::valence, "Low-pass 12", "State variable"},
    {Source::valence, "Low-pass 24", "Twin state variable"},
    {Source::valence, "High-pass 12", "State variable"},
    {Source::diptych, "High-pass 24", "Twin state variable"},
    {Source::valence, "Band-pass 12", "State variable"},
    {Source::tract, "Band-pass 24", "Twin state variable"},
    {Source::valence, "Notch", "Band reject"},
    {Source::tract, "Peak", "Resonant peak"},
    {Source::tract, "Allpass", "Phase rotation"},
    {Source::diptych, "Morph", "Low · band · high"},
    {Source::valence, "Ladder 6", "First pole"},
    {Source::valence, "Ladder 12", "Second pole"},
    {Source::valence, "Ladder 18", "Third pole"},
    {Source::valence, "Ladder 24", "Fourth pole"},
    {Source::tract, "Sallen-Key", "Resonant low-pass"},
    {Source::valence, "Variable LP", "6–36 dB/oct"},
    {Source::diptych, "Variable HP", "6–36 dB/oct"},
    {Source::diptych, "Variable BP", "Low-pass to band"},
    {Source::valence, "Vowel", "Formant bank"},
    {Source::valence, "Stagger 5", "Five resonances"},
    {Source::valence, "Comb+", "Positive feedback"},
    {Source::valence, "Comb−", "Negative feedback"},
    {Source::valence, "Frequency shift", "Single sideband"},
    {Source::halide, "Sine LP 24", "Sine feedback"},
    {Source::halide, "Comp LP 24", "Compensated ladder"},
    {Source::halide, "Edge LP 24", "Two ladder taps"},
    {Source::halide, "Diode 18", "Three-pole ladder"},
    {Source::halide, "Morph 12", "Low · notch · high"},
    {Source::halide, "Phase Warp", "Six allpasses"},
    {Source::vernier, "Peak Morph", "Peaks into dips"},
    {Source::vernier, "Vocal Ah-Ee", "Vowel transition"},
    {Source::vernier, "Phase Shift", "Moving notches"},
    {Source::vernier, "Wing Phaser", "Converging bands"},
    {Source::vernier, "Swept Formant", "Rising vowels"},
    {Source::vernier, "Acid 24-Notch", "Low-pass into notch"},
    {Source::vernier, "Sub Scoop", "Sub lift · mid cut"},
    {Source::vernier, "Dual Resonator", "Opposing peaks"},
    {Source::vernier, "Flange Comb", "Six moving teeth"},
    {Source::vernier, "Liquid LP-HP", "Low to high-pass"},
    {Source::vernier, "Metal Cavity", "Inharmonic peaks"},
    {Source::vernier, "Hollow Tube", "Odd harmonics"},
    {Source::vernier, "Talkbox", "Vocal peaks"},
    {Source::vernier, "Neuro Snarl", "Resonant growl"},
    {Source::vernier, "Warm Tape LP", "Soft roll-off"},
    {Source::vernier, "Allpass Warp", "Four allpasses"},
}};

inline FilterChoice selected(const Context& ctx, int filter) {
    return FilterChoice::from(choiceOf(ctx, filterParam(filter, FilterField::model)),
                              choiceOf(ctx, instrumentParam(filter)));
}
constexpr const Voice& voice(FilterChoice choice) { return kVoices[static_cast<std::size_t>(choice.index)]; }
inline const Voice& voice(const Context& ctx, int filter) { return voice(selected(ctx, filter)); }
void selectVoice(Context& ctx, int filter, FilterChoice choice);
void stepVoice(Context& ctx, int filter, int direction);
std::unique_ptr<Panel> makeSelectors(Context& ctx);
std::unique_ptr<Panel> makeGallery(Context& ctx);

} // namespace dp::ui
