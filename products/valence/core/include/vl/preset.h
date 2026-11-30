// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "vl/params.h"

#include <optional>
#include <string>
#include <string_view>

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

} // namespace vl
