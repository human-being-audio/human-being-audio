// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What a Strata print is made from. A print is the same bytes every time its recipe is rendered over the same print,
// so the recipe is what a session, a preset and Undo keep of it.
#pragma once

#include "ln/modulation.h"
#include "ln/modulators.h"
#include "ln/params.h"

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

namespace ln {

inline constexpr int kDefaultPrintRoot = 29; // F1 (43.65 Hz)

// A sound: what a preset, an undo step and a print's recipe each hold of the controls.
struct Patch {
    Params params = Params::defaults();
    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    MacroNames macroNames = defaultMacroNames();
    bool operator==(const Patch&) const = default;
};

struct PrintRecipe : Patch {
    double sampleRate = 48000.0;
    double bpm = 172.0;
    int root = kDefaultPrintRoot; // the note the first print sounds; a print over another keeps the note below it
    bool operator==(const PrintRecipe&) const = default;
};

// The first print of a chain records the oscillators; every later one records the print below it, re-sculpted.
enum class PrintKind : std::uint8_t { first, stacked };

// Whether a setting can change a print. The voicing, the amp envelope, the pad, the sub, the output and how the live
// sound reads its print never do. The oscillators reach only the first print (Tone reaches every one, as Filter 1's
// slope), and the Strata only those over another.
constexpr bool printHears(ParamId id, PrintKind kind) noexcept HBA_NONBLOCKING {
    switch (id) {
    case ParamId::genMix:
    case ParamId::subLevel:
    case ParamId::subWarmth:
    case ParamId::subPhase:
    case ParamId::strataPitch:
    case ParamId::strataFine:
    case ParamId::strataSplit:
    case ParamId::strataBlend:
    case ParamId::strataRoute:
    case ParamId::strataKeytrack:
    case ParamId::glide:
    case ParamId::glideMode:
    case ParamId::attack:
    case ParamId::decay:
    case ParamId::sustain:
    case ParamId::release:
    case ParamId::ampVelocity:
    case ParamId::padX:
    case ParamId::padY:
    case ParamId::padProgram:
    case ParamId::padTouch:
    case ParamId::padHold:
    case ParamId::touchPlay:
    case ParamId::droneNote:
    case ParamId::playMode:
    case ParamId::bendRange:
    case ParamId::octave:
    case ParamId::outputGain:
    case ParamId::quality:
        return false;
    case ParamId::coreMode:
    case ParamId::unison:
    case ParamId::detune:
        return kind == PrintKind::first;
    case ParamId::strataPos:
    case ParamId::strataSpan:
    case ParamId::strataFade:
    case ParamId::strataDir:
    case ParamId::postDrive:
    case ParamId::postTone:
    case ParamId::grainLen:
    case ParamId::grainOverlap:
    case ParamId::grainStretch:
    case ParamId::grainShape:
    case ParamId::grainSpray:
    case ParamId::grainReverse:
    case ParamId::grainSpread:
    case ParamId::grainSync:
        return kind == PrintKind::stacked;
    default:
        return true;
    }
}

// Whether a setting belongs to a print at all: those that do not stay with the live sound while a print is open.
constexpr bool printHolds(ParamId id) noexcept HBA_NONBLOCKING {
    return printHears(id, PrintKind::first) || printHears(id, PrintKind::stacked);
}

// The settings a print fixes whatever the patch says: no sub (the live engine adds its own, locked in phase), unity
// gain, and the print below it at its own pitch, so a stack never transposes twice.
constexpr Params printedParams(Params p, PrintKind kind) noexcept HBA_NONBLOCKING {
    p[ParamId::subLevel] = 0.0f;
    p[ParamId::outputGain] = 0.0f;
    if (kind == PrintKind::first) {
        p[ParamId::genMix] = 0.0f;
        p[ParamId::strataRoute] = static_cast<float>(StrataRoute::parallel);
        return p;
    }
    p[ParamId::genMix] = 1.0f;
    p[ParamId::strataRoute] = static_cast<float>(StrataRoute::resculpt);
    p[ParamId::strataKeytrack] = 1.0f;
    p[ParamId::strataPitch] = 0.0f;
    p[ParamId::strataFine] = 0.0f;
    // Low-mid weight and stereo phase survive several generations of these at most.
    p[ParamId::subSplit] = std::min(p[ParamId::subSplit], 75.0f);
    p[ParamId::width] = std::min(p[ParamId::width], 0.65f);
    return p;
}

constexpr bool printFixes(ParamId id) noexcept HBA_NONBLOCKING {
    return id == ParamId::subLevel || id == ParamId::genMix || id == ParamId::strataPitch ||
           id == ParamId::strataFine || id == ParamId::outputGain;
}

// The routes without those that would move what a print fixes.
constexpr ModRoutes printedRoutes(ModRoutes routes) noexcept HBA_NONBLOCKING {
    for (auto& route : routes)
        if (route.active() && printFixes(modDestInfo(route.dest).param))
            route = {};
    return routes;
}

// What renderPrint plays: printedParams as one held note at full level, with every setting it cannot hear at rest.
constexpr Params heldParams(Params p, PrintKind kind) noexcept {
    for (std::size_t i = 0; i < kParams.size(); ++i)
        if (const auto id = static_cast<ParamId>(i); !printHears(id, kind))
            p[id] = kParams[i].def;
    p = printedParams(p, kind);
    p[ParamId::octave] = 2.0f; // "0 oct": the root is the sounding note already
    p[ParamId::playMode] = static_cast<float>(PlayMode::mono);
    p[ParamId::glide] = 0.0f;
    p[ParamId::attack] = 1.0f;
    p[ParamId::sustain] = 1.0f;
    p[ParamId::ampVelocity] = 0.0f;
    p[ParamId::padX] = 0.5f;
    p[ParamId::padY] = 0.5f;
    return p;
}

// An open print played on its own: what it records, under the player's own voicing, envelope and pad.
constexpr Params soloParams(Params print, const Params& live, PrintKind kind) noexcept HBA_NONBLOCKING {
    for (std::size_t i = 0; i < kParams.size(); ++i)
        if (const auto id = static_cast<ParamId>(i); !printHolds(id))
            print[id] = live[id];
    return printedParams(print, kind);
}

// How long a print is: whole bars at its tempo, in samples at its rate, up to what a print can hold.
inline constexpr int kMaxPrintSamples = 12 * 96000;
struct PrintLength {
    double sampleRate;
    double bpm;
    int bars;
    int samples;
};
PrintLength printLength(const PrintRecipe& recipe) noexcept;

// "GEN 3 · F1 · 2b": what a print is called wherever it is shown.
std::string printLabel(int generation, int root, const Params& params);

// Whether two recipes render the same print, so an edit it cannot hear (Sub Level, a macro's name) renders none.
bool printsAlike(const PrintRecipe& a, const PrintRecipe& b, PrintKind kind) noexcept;

} // namespace ln
