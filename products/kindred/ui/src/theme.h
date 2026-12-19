// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Kindred on the studio kit: ink on near-black and one light, Kindred's own OKLCH hue 298 (an orchid, in the widest
// gap left on the studio's wheel). The thirteen families are data, not chrome: only the map's dots, the pads' plates
// and the legend wear their colours, all at one lightness and chroma so no family shouts.
#pragma once

#include "kd/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/studio_context.h>
#include <hba/kit/text.h>
#include <hba/ui/theme.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace kd::ui {

using hba::kit::caps;
using hba::kit::capsWidth;
using hba::kit::hline;
using hba::kit::Key;
using hba::kit::lerp;
using hba::kit::Live;
using hba::kit::Smooth;
using hba::kit::smoothstep;
using hba::kit::tabular;
using hba::kit::text;
using hba::kit::textWidth;
using hba::kit::vline;
using hba::kit::Weight;

inline constexpr float kHue = 298.0f;

// A family's colour: thirteen hues evenly round the wheel from the kicks' red, at one lightness and chroma.
inline unsigned familyColour(int family, float alpha = 1.0f) {
    if (family < 0 || family >= kFamilyCount)
        return hba::ui::colour::withAlpha(0xffa6a39cu, alpha);
    const float hue = std::fmod(18.0f + 360.0f * static_cast<float>(family) / static_cast<float>(kFamilyCount), 360.0f);
    return hba::ui::colour::withAlpha(hba::kit::oklchArgb(hue, 0.76f, 0.135f), alpha);
}

// What the deck shows: the map's list (Browse), a pad's Sample or Envelope, the Pattern, then Motion and the kits.
enum class Focus { browse, pad, pattern, motion, library };
inline constexpr int kStationCount = 3;
static_assert(static_cast<int>(Focus::motion) == kStationCount, "the stations are the foci before Motion");
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;
// A pad's tabs, in the order the Pad page shows them; the deck makes a page of each for every pad (deck.cpp's
// PadTabSpec).
enum class PadTab { sample, envelope, engine };
inline constexpr std::array<std::string_view, 3> kPadTabNames{"Sample", "Envelope", "Engine"};
inline constexpr int kPadTabCount = static_cast<int>(kPadTabNames.size());
enum class ListTab { nearby, results, starred };

// "C1" for a pad's note.
std::string padNote(int pad);

struct Context : hba::kit::StudioContext<Model, Focus> {
    explicit Context(Model& m)
        : StudioContext(m, kHue, {.home = Focus::browse, .matrixTab = kMatrixTab, .voicing = Focus::pattern}) {
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    // The pad the deck shows and a click on the map fills (with a pad's page open), and its page's tab.
    int pad = 0;
    PadTab padTab = PadTab::sample;
    // The Browse page's list, and the variation the Pattern page edits.
    ListTab listTab = ListTab::nearby;
    int variation = 0;
    // The map's own: the sound under the pointer (kNoSound for none) and the family chip under it (-1).
    SoundId hovered = kNoSound;
    int hoveredFamily = -1;
    // A sound carried from the map onto a pad (kNoSound while nothing is), and the pad under it (-1).
    SoundId carried = kNoSound;
    int carriedOver = -1;
    visage::Point carryAt; // where it is, window pixels
    // A pad carried onto another to swap them (-1 while none is).
    int carriedPad = -1;
    // A native file drag can reach the pad through either its plate or its Sample picture.
    int filePad = -1;
    std::string fileName;
    // The pad under a window point (-1: none), which the stage answers for anything carried from the deck.
    std::function<int(visage::Point)> padAt;
    // What Tab reaches first, in this order, as the stage and the deck make them: the search, the map, the Browse
    // page's list, then the pads.
    static constexpr std::size_t kTabSearch = 0, kTabMap = 1, kTabList = 2, kTabPads = 3;
    std::array<const visage::Frame*, kTabPads + kPadCount> tabFirst{};

    void selectPad(int p, bool open) {
        pad = std::clamp(p, 0, kPadCount - 1);
        if (open)
            setFocus(Focus::pad);
    }
    // With a pad's page open, a sound clicked on the map goes onto that pad.
    bool fillsPad() const { return focus == Focus::pad; }

    // A pad heard once, as a short press: struck now and released half a second on (releaseDue), so a Gate or Loop
    // pad is heard as it plays rather than as its release alone.
    static constexpr double kAuditionSeconds = 0.5;
    void audition(int p, float velocity = 1.0f) {
        model.strike(p, velocity);
        releaseAt[static_cast<std::size_t>(p)] = now + kAuditionSeconds;
    }
    // A pad held down: struck, and released only when let go, whatever an audition left pending.
    void hold(int p, float velocity) {
        releaseAt[static_cast<std::size_t>(p)] = -1.0;
        model.strike(p, velocity);
    }
    void releaseDue() {
        for (int p = 0; p < kPadCount; ++p) {
            auto& at = releaseAt[static_cast<std::size_t>(p)];
            if (at >= 0.0 && now >= at) {
                at = -1.0;
                model.release(p);
            }
        }
    }
    ~Context() {
        for (int p = 0; p < kPadCount; ++p)
            if (releaseAt[static_cast<std::size_t>(p)] >= 0.0)
                model.release(p);
    }
    std::array<double, kPadCount> releaseAt = [] {
        std::array<double, kPadCount> a{};
        a.fill(-1.0);
        return a;
    }();

    int sourcePage(int source) const override;
    std::optional<Focus> sourceStation(int source) const override;
};

} // namespace kd::ui
