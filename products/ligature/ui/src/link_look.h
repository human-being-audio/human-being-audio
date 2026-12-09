// SPDX-License-Identifier: AGPL-3.0-or-later
// The Ligature Link editor's colours and drawing helpers, in design pixels multiplied by the window's scale.
#pragma once

#include "lg/document.h"

#include <hba/ui/theme.h>
#include <visage/graphics.h>

#include <cstdint>
#include <string>
#include <string_view>

namespace lg::ui {
std::string itemName(const Song& song, ItemRef item);
} // namespace lg::ui

namespace lg::ui::look {

using hba::ui::Live;
using hba::ui::Weight;

namespace colour {
using hba::ui::colour::text;
using hba::ui::colour::textFaint;
using hba::ui::colour::withAlpha;

inline constexpr unsigned focusRing = 0xffdfe6ee;

unsigned role(Role r);
} // namespace colour

// Text in design pixels. CSS 600 and 700 both map to Inter SemiBold, the heaviest cut the studio embeds.
float textWidth(std::string_view text, float size, Weight weight = Weight::medium);
std::string ellipsize(std::string_view text, float size, Weight weight, float width);

// Drawing in design pixels.
struct Paint {
    visage::Canvas& canvas;
    float s = 1.0f;

    float px(float v) const { return v * s; }
    void rect(unsigned argb, float x, float y, float w, float h, float radius = 0.0f) const;
    void border(unsigned argb, float x, float y, float w, float h, float radius, float thickness = 1.0f) const;
    void hgrad(unsigned left, unsigned right, float x, float y, float w, float h, float radius = 0.0f) const;
    void hgrad(const visage::Gradient& gradient, float x, float y, float w, float h, float radius = 0.0f) const;
    void circle(unsigned argb, float cx, float cy, float radius) const;
    void ring(unsigned argb, float cx, float cy, float radius, float thickness) const;
    void line(unsigned argb, float x1, float y1, float x2, float y2, float thickness = 1.0f) const;
    void text(std::string_view str, float size, Weight weight, unsigned argb, float x, float y, float w, float h,
              visage::Font::Justification justification = visage::Font::kLeft) const;
    // Text whose baseline sits at `baseline` (CSS SVG <text y=...>).
    void textAt(std::string_view str, float size, Weight weight, unsigned argb, float x, float baseline,
                visage::Font::Justification justification = visage::Font::kLeft, float width = 600.0f) const;
    // Uppercase labels with CSS letter-spacing (em); returns the drawn width.
    float spaced(std::string_view str, float size, Weight weight, unsigned argb, float x, float baseline,
                 float spacingEm) const;
    void dragGripIcon(unsigned argb, float cx, float cy, float size) const;
};

// True when `role` is currently sounding (not muted, and either nothing is soloed or this role is soloed).
inline bool roleAudible(const Song& song, Role role) {
    bool anySolo = false;
    for (const auto& p : song.parts)
        anySolo = anySolo || p.solo;
    const auto& p = song.part(role);
    return !p.mute && (!anySolo || p.solo);
}

} // namespace lg::ui::look
