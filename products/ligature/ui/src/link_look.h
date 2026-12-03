// SPDX-License-Identifier: AGPL-3.0-or-later
// The Ligature Link editor's colours and drawing helpers, in design pixels multiplied by the window's scale.
#pragma once

#include "lg/document.h"

#include <hba/ui/theme.h>
#include <visage/graphics.h>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace lg::ui::look {

using hba::ui::Live;
using hba::ui::Weight;

namespace colour {
using hba::ui::colour::edge;
using hba::ui::colour::panel;
using hba::ui::colour::raised;
using hba::ui::colour::text;
using hba::ui::colour::textDim;
using hba::ui::colour::textFaint;
using hba::ui::colour::track;
using hba::ui::colour::window;
using hba::ui::colour::withAlpha;

inline constexpr unsigned white = 0xffffffff;
inline constexpr unsigned cell = 0xff0d1218;     // lane wells
inline constexpr unsigned rule = 0xff131a22;     // the line under the top bar
inline constexpr unsigned ink = 0xff0a0d12;      // dark text on bright fills
inline constexpr unsigned buttonOn = 0xff1c2530; // a toggle that is on
inline constexpr unsigned buttonOnEdge = 0xff34414f;
inline constexpr unsigned buttonPressed = 0xff222d3a;
inline constexpr unsigned toggleOffFill = 0xff11171f;
inline constexpr unsigned focusRing = 0xffdfe6ee;

// oklch(L C h / alpha) as ARGB.
unsigned oklch(float lightness, float chroma, float hueDegrees, float alpha = 1.0f);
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
    // A path built in design pixels, stroked.
    void stroke(const visage::Path& designPath, unsigned argb, float thickness, std::vector<float> dash = {}) const;
    void text(std::string_view str, float size, Weight weight, unsigned argb, float x, float y, float w, float h,
              visage::Font::Justification justification = visage::Font::kLeft) const;
    // Text whose baseline sits at `baseline` (CSS SVG <text y=...>).
    void textAt(std::string_view str, float size, Weight weight, unsigned argb, float x, float baseline,
                visage::Font::Justification justification = visage::Font::kLeft, float width = 600.0f) const;
    // Uppercase labels with CSS letter-spacing (em); returns the drawn width.
    float spaced(std::string_view str, float size, Weight weight, unsigned argb, float x, float baseline,
                 float spacingEm) const;
    // Draws `fn` clipped to a rectangle (CSS overflow: hidden on a straight edge).
    template <typename Fn> void clipped(float x, float y, float w, float h, Fn&& fn) const {
        canvas.saveState();
        canvas.trimClampBounds(px(x), px(y), px(w), px(h));
        fn();
        canvas.restoreState();
    }
    void dragGripIcon(unsigned argb, float cx, float cy, float size) const;
};

// Words the editor shows about the music.
std::string itemName(const Song& song, ItemRef item);    // "Verse", or a bridge's route name
Route bridgeRoute(const Song& song, int bridge);

// True when `role` is currently sounding (not muted, and either nothing is soloed or this role is soloed).
inline bool roleAudible(const Song& song, Role role) {
    bool anySolo = false;
    for (const auto& p : song.parts)
        anySolo = anySolo || p.solo;
    const auto& p = song.part(role);
    return !p.mute && (!anySolo || p.solo);
}

} // namespace lg::ui::look
