// SPDX-License-Identifier: GPL-3.0-or-later
// Modulation as the editor sees it: which sources move a control, how far, and the gestures that set
// it up (a menu on any control, a source carried onto a control, a depth dragged in place). Nothing
// here knows about a particular page or product, so the same pieces serve every control.
#pragma once

#include "anim.h"
#include "finger_row.h"
#include "hotspot.h"
#include "text.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace hba::kit {

// "+35%"
std::string percent(float amount);

// The menu every control opens on a right-click: what moves it (depth presets, invert, remove), a source to add,
// then a value to type, its default, MIDI learn and the host's own menu.
void showControlMenu(Context& ctx, visage::Frame& anchor, int param, visage::Point at);
void showAxesMenu(Context& ctx, visage::Frame& anchor, int x, int y, visage::Point at);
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
// route it there. kNoSource in the list is the matrix itself. With fingers each source is a place of its own
// (Hotspot), a finger's square across where the row is as wide as touchWidth().
class SourceStrip final : public visage::Frame, public Live {
  public:
    SourceStrip(Context& context, std::vector<int> sources);
    ~SourceStrip() override;

    float contentWidth();
    // The width that gives every source a finger's square, one row of them: what a stage laid out for fingers offers.
    float touchWidth();
    // How far the strip reaches past its last word, in the window's pixels: the room that word's square needs there.
    void setTrail(float trail) {
        trail_ = trail;
        laidOut_ = false;
    }
    // How many rows the sources take in `width` (the window's pixels): one where they fit, else as many as they wrap
    // onto. The strip shares its height among them.
    int rowsIn(float width);
    // How tall that makes it in a narrow window, a finger's square a row: NarrowStage::sourcesHeight.
    float narrowHeight(float width);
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
        int row = 0;
        Smooth glow;
        float left = 0.0f, right = 0.0f; // what answers for it with fingers
        std::unique_ptr<Hotspot> spot;
    };
    void layout();
    int flow(float width);
    int flowForFingers(float width);
    FingerRow fingerRow() const;
    std::vector<float> measured();
    void placeSpots();
    void open(int source);
    float rowHeight() const;
    int hit(visage::Point at) const;
    bool selected(const Chip& chip) const;
    void endCarry();

    Context& context_;
    std::vector<Chip> chips_;
    Spring lineX_, lineW_;
    std::vector<Hotspot*> row_;
    bool laidOut_ = false, laidOutTouch_ = false, primed_ = false, carrying_ = false;
    int hover_ = -1, pressed_ = -1, rows_ = 1;
    visage::MouseButton button_ = visage::kMouseButtonNone;
    float downX_ = 0.0f, downY_ = 0.0f, key_ = -1.0f;
    float trail_ = 0.0f;
    float lineY_ = 0.0f; // the top of the row the open source's line is under
};

// The line drawn from a carried source to the pointer. Lay it over the whole editor.
std::unique_ptr<Panel> makeModOverlay(Context& context);

} // namespace hba::kit
