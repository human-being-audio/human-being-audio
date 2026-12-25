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
    {Source::hba2x9, "Low-pass 12", "State variable"},
    {Source::hba2x9, "Low-pass 24", "Twin state variable"},
    {Source::hba2x9, "High-pass 12", "State variable"},
    {Source::diptych, "High-pass 24", "Twin state variable"},
    {Source::hba2x9, "Band-pass 12", "State variable"},
    {Source::tract, "Band-pass 24", "Twin state variable"},
    {Source::hba2x9, "Notch", "Band reject"},
    {Source::tract, "Peak", "Resonant peak"},
    {Source::tract, "Allpass", "Phase rotation"},
    {Source::diptych, "Morph", "Low · band · high"},
    {Source::hba2x9, "Ladder 6", "First pole"},
    {Source::hba2x9, "Ladder 12", "Second pole"},
    {Source::hba2x9, "Ladder 18", "Third pole"},
    {Source::hba2x9, "Ladder 24", "Fourth pole"},
    {Source::tract, "Sallen-Key", "Resonant low-pass"},
    {Source::hba2x9, "Variable LP", "6–36 dB/oct"},
    {Source::diptych, "Variable HP", "6–36 dB/oct"},
    {Source::diptych, "Variable BP", "Low-pass to band"},
    {Source::hba2x9, "Vowel", "Formant bank"},
    {Source::hba2x9, "Stagger 5", "Five resonances"},
    {Source::hba2x9, "Comb+", "Positive feedback"},
    {Source::hba2x9, "Comb−", "Negative feedback"},
    {Source::hba2x9, "Frequency shift", "Single sideband"},
    {Source::nitride, "Sine LP 24", "Sine feedback"},
    {Source::nitride, "Comp LP 24", "Compensated ladder"},
    {Source::nitride, "Edge LP 24", "Two ladder taps"},
    {Source::nitride, "Diode 18", "Three-pole ladder"},
    {Source::nitride, "Morph 12", "Low · notch · high"},
    {Source::nitride, "Phase Warp", "Six allpasses"},
    {Source::kymogram, "Peak Morph", "Peaks into dips"},
    {Source::kymogram, "Vocal Ah-Ee", "Vowel transition"},
    {Source::kymogram, "Phase Shift", "Moving notches"},
    {Source::kymogram, "Wing Phaser", "Converging bands"},
    {Source::kymogram, "Swept Formant", "Rising vowels"},
    {Source::kymogram, "Acid 24-Notch", "Low-pass into notch"},
    {Source::kymogram, "Sub Scoop", "Sub lift · mid cut"},
    {Source::kymogram, "Dual Resonator", "Opposing peaks"},
    {Source::kymogram, "Flange Comb", "Six moving teeth"},
    {Source::kymogram, "Liquid LP-HP", "Low to high-pass"},
    {Source::kymogram, "Metal Cavity", "Inharmonic peaks"},
    {Source::kymogram, "Hollow Tube", "Odd harmonics"},
    {Source::kymogram, "Talkbox", "Vocal peaks"},
    {Source::kymogram, "Neuro Snarl", "Resonant growl"},
    {Source::kymogram, "Warm Tape LP", "Soft roll-off"},
    {Source::kymogram, "Allpass Warp", "Four allpasses"},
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
std::unique_ptr<visage::Frame> makeGalleryCover(Context& ctx, int filter);

} // namespace dp::ui
