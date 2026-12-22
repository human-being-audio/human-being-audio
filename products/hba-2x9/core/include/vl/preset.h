// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <hba/core/user_library.h>

#include "vl/params.h"

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vl {

struct Preset {
    std::string name = "Init Saw Stack";
    std::string category = "Leads";
    Params params;
    LfoCurves curves = defaultLfoCurves();
    ModMatrix modMatrix = defaultModMatrix();
    std::array<std::string, kMacroCount> macroNames{}; // empty: the editor names a macro after what it moves
};

using MacroNames = std::array<std::string, kMacroCount>;

std::optional<Preset> parsePreset(std::string_view json, std::string* error = nullptr);
std::string serialisePreset(const Preset& preset);

// The matrix's response maps as the session keeps them, beside its routes: a JSON array with one entry per
// slot, [] for a straight one. Empty when every map is (nothing to keep). Parsing sets each slot's map and
// leaves a missing or unreadable entry straight, so older sessions load as they were.
std::string serialiseMatrixMaps(const ModMatrix& matrix);
void parseMatrixMaps(std::string_view json, ModMatrix& matrix);

// A named LFO shape on the curve shelf, and the JSON the user's favourites and saved shapes are kept in:
// the studio's shared user library (hba/core/user_library.h).
using CurveShape = hba::core::NamedCurve;
using hba::core::parseNameList;
using hba::core::serialiseNameList;
inline std::vector<CurveShape> parseCurveShapes(std::string_view json) { return hba::core::parseNamedCurves(json); }
inline std::string serialiseCurveShapes(const std::vector<CurveShape>& shapes) {
    return hba::core::serialiseNamedCurves(shapes);
}

} // namespace vl
