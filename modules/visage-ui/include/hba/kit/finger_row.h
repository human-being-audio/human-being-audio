// SPDX-License-Identifier: GPL-3.0-or-later
// Words side by side as fingers press them (a TokenStrip's, a SourceStrip's): each word's place on the row and the
// cell round it that answers, the cells meeting one another so no finger lands between two. A short word's cell is a
// finger's square across and the words stand apart for it; a row without the width for that gives its short words
// all the same, narrower cell.
#pragma once

#include <hba/ui/touch_router.h>

#include <algorithm>
#include <cstddef>
#include <vector>

namespace hba::kit {

struct FingerCell {
    float x = 0.0f;                  // where its word starts: 0 for the row's first
    float left = 0.0f, right = 0.0f; // what answers for it
};

struct FingerRow {
    float gap = 0.0f;                           // between two words drawn as close as they go
    float lead = hba::ui::TouchRouter::kSquare; // how far left of the first word a finger can land
    bool leadInside = false;                    // the first cell's part left of its word is part of the row's width

    // The cells of `words` (how wide each is drawn), none narrower than `least`.
    std::vector<FingerCell> cells(const std::vector<float>& words, float least) const {
        std::vector<FingerCell> cells;
        cells.reserve(words.size());
        for (const float word : words) {
            const float across = std::max(word + gap, least), pad = 0.5f * (across - word);
            const float left = cells.empty() ? -std::min(pad, lead) : cells.back().right;
            cells.push_back({cells.empty() ? 0.0f : left + pad, left, left + across});
        }
        return cells;
    }
    // From the row's start to the last word's end.
    float extent(const std::vector<float>& words, float least = hba::ui::TouchRouter::kSquare) const {
        if (words.empty())
            return 0.0f;
        const auto laid = cells(words, least);
        return laid.back().x + words.back() - (leadInside ? laid.front().left : 0.0f);
    }
    // The cells in a row `width` across: as near a finger's square each as it lets them be.
    std::vector<FingerCell> fit(const std::vector<float>& words, float width) const {
        float least = hba::ui::TouchRouter::kSquare;
        if (extent(words, least) > width) {
            float low = 0.0f;
            for (int i = 0; i < 16; ++i) {
                const float middle = 0.5f * (low + least);
                (extent(words, middle) > width ? least : low) = middle;
            }
            least = low;
        }
        return cells(words, least);
    }
};

} // namespace hba::kit
