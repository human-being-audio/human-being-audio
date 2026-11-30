// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "vl/params.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vl {

struct Preset {
    std::string name = "Init HyperSaw";
    std::string category = "Leads";
    Params params;
    LfoCurves curves = defaultLfoCurves();
    ModMatrix modMatrix = defaultModMatrix();
};

std::optional<Preset> parsePreset(std::string_view json, std::string* error = nullptr);
std::string serialisePreset(const Preset& preset);

// A named LFO shape on the curve shelf.
struct CurveShape {
    std::string name;
    hba::dsp::Curve curve;
};

// The user's saved shapes, as a small JSON file. Entries that do not parse are skipped, so one bad
// shape never costs the rest.
std::vector<CurveShape> parseCurveShapes(std::string_view json);
std::string serialiseCurveShapes(const std::vector<CurveShape>& shapes);

} // namespace vl
