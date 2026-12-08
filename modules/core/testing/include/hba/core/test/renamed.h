// SPDX-License-Identifier: GPL-3.0-or-later
// What a product's tests of its renamed labels share; no plug-in ships it.
#pragma once

#include <hba/core/preset_json.h>

#include <string>
#include <string_view>

namespace hba::core::test {

// `json` as a release before `renamed` wrote it: each `key`, at any depth, that holds `renamed.is` holds
// `renamed.was`. The number of values changed.
inline int restoreOldLabel(Json& json, std::string_view key, const Renamed& renamed) {
    int changed = 0;
    if (json.is_object()) {
        for (auto& [k, v] : json.items()) {
            if (k == key && v.is_string() && v.get_ref<const std::string&>() == renamed.is) {
                v = std::string(renamed.was);
                ++changed;
            } else {
                changed += restoreOldLabel(v, key, renamed);
            }
        }
    } else if (json.is_array()) {
        for (auto& v : json)
            changed += restoreOldLabel(v, key, renamed);
    }
    return changed;
}

} // namespace hba::core::test
