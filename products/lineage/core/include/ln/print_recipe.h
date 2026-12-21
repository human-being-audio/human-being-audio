// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What a Strata print is made from. A print is the same bytes every time its recipe is rendered over the same print,
// so the recipe is what a session, a preset and Undo keep of it.
#pragma once

#include "ln/modulation.h"
#include "ln/modulators.h"
#include "ln/params.h"

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <cstdint>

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

// How the player is holding the instrument, which opening a print leaves as it is.
constexpr bool printHolds(ParamId id) noexcept {
    switch (id) {
    case ParamId::quality:
    case ParamId::padX:
    case ParamId::padY:
    case ParamId::padTouch:
    case ParamId::padHold:
    case ParamId::touchPlay:
    case ParamId::droneNote:
        return false;
    default:
        return true;
    }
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

// printedParams as one held note at full level: what renderPrint plays.
constexpr Params heldParams(const Params& params, PrintKind kind) noexcept {
    Params p = printedParams(params, kind);
    p[ParamId::padTouch] = 0.0f;
    p[ParamId::padHold] = 0.0f;
    p[ParamId::padX] = 0.5f;
    p[ParamId::padY] = 0.5f;
    p[ParamId::octave] = 2.0f; // "0 oct": the root is the sounding note already
    p[ParamId::playMode] = static_cast<float>(PlayMode::mono);
    p[ParamId::glide] = 0.0f;
    p[ParamId::attack] = 1.0f;
    p[ParamId::sustain] = 1.0f;
    p[ParamId::ampVelocity] = 0.0f;
    return p;
}

// Whether two recipes render the same print, so an edit no print can hear (Sub Level, a macro's name) renders none.
bool printsAlike(const PrintRecipe& a, const PrintRecipe& b, PrintKind kind) noexcept;

} // namespace ln
