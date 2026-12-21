// SPDX-License-Identifier: GPL-3.0-or-later
// Modulation as the editor sees it: which sources move a control, how far, and the gestures that set
// it up (a menu on any control, a source carried onto a control, a depth dragged in place). Nothing
// here knows about a particular page or product, so the same pieces serve every control.
#pragma once

#include "anim.h"
#include "text.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace hba::kit {

// "+35%"
std::string percent(float amount);

// The menu every control opens on a right-click: what moves it (depth presets, invert, remove), add a
// source, reset to default, show the matrix.
void showControlMenu(Context& ctx, visage::Frame& anchor, int param, visage::Point at);
// A macro's own menu: what it moves, with depth, invert and remove for each; rename; set to zero.
void showMacroMenu(Context& ctx, visage::Frame& anchor, int macroSource, visage::Point at,
                   std::function<void()> rename);

// Carrying a source onto a control (window pixels). `carryDrop` routes it to the control under the
// pointer as one undo step and ends the carry; it returns whether a route was made. One source is carried at a
// time: `carryStart` returns false, and starts nothing, while another is (a second finger on a touch screen).
bool carryStart(Context& ctx, int source, visage::Point from);
void carryMove(Context& ctx, visage::Point at);
bool carryDrop(Context& ctx);
void carryCancel(Context& ctx);

// A row of sources. Hover one to see what it moves, click to open its page, drag it onto a control to
// route it there. kNoSource in the list is the matrix itself.
class SourceStrip final : public visage::Frame, public Live {
  public:
    SourceStrip(Context& context, std::vector<int> sources);
    ~SourceStrip() override;

    float contentWidth();
    void tick() override;
    void draw(visage::Canvas& canvas) override;
    void resized() override { laidOut_ = false; }
    void mouseDown(const visage::MouseEvent& e) override;
    void mouseDrag(const visage::MouseEvent& e) override;
    void mouseUp(const visage::MouseEvent& e) override;
    void mouseMove(const visage::MouseEvent& e) override;
    void mouseExit(const visage::MouseEvent& e) override;

  private:
    struct Chip {
        int source = kNoSource; // kNoSource is the matrix itself
        std::string label;
        float x = 0.0f, w = 0.0f;
        Smooth glow;
    };
    void layout();
    int hit(float x) const;
    bool selected(const Chip& chip) const;
    void endCarry();

    Context& context_;
    std::vector<Chip> chips_;
    Spring lineX_, lineW_;
    bool laidOut_ = false, primed_ = false, carrying_ = false;
    int hover_ = -1, pressed_ = -1;
    visage::MouseButton button_ = visage::kMouseButtonNone;
    float downX_ = 0.0f, downY_ = 0.0f, key_ = -1.0f;
};

// The line drawn from a carried source to the pointer. Lay it over the whole editor.
std::unique_ptr<Panel> makeModOverlay(Context& context);

} // namespace hba::kit
