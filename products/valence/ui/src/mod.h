// SPDX-License-Identifier: AGPL-3.0-or-later
// Modulation as the editor sees it: which sources move a control, how far, and the gestures that
// set it up (a menu on any control, a source carried onto a control, a depth dragged in place).
// Nothing here knows about a particular page, so the same pieces serve every control.
#pragma once

#include "panels.h"

#include <optional>
#include <vector>

namespace vl::ui {

// One source acting on a control. `slot` is its matrix slot, or -1 for a source wired in by its
// own page (an LFO's destination, the filter envelope), which is shown but edited there.
struct Route {
    ModSource source = ModSource::off;
    float amount = 0.0f; // -1..1
    int slot = -1;
};

std::optional<ModDest> destFor(ParamId id);
// How far a full-depth route moves the control, as a fraction of its whole range.
float destReach(ModDest dest);
// The section a destination belongs to, for grouped menus.
const char* destGroup(ModDest dest);
const char* sourceTag(ModSource source);
// True for sources that swing both ways about the control's value (LFOs, slide, key position).
bool sourceBipolar(ModSource source);
// The matrix slot holding exactly this route, or -1.
int findRoute(Model& model, ModSource source, ModDest dest);
// The deck page that edits a source (the matrix for those without one of their own).
MotionTab sourcePage(ModSource source);
// Where a source stands right now, -1..1, for the sources the engine reports. False otherwise.
bool sourceLive(Model& model, ModSource source, float& value);

std::vector<Route> routesTo(Model& model, ParamId id);
bool sourceMoves(Model& model, ModSource source, ParamId id);
int routeCount(Model& model, ModSource source);
// The matrix slot routing `source` to `dest`, creating it at `amount` if there is room. -1 if full.
int ensureRoute(Model& model, ModSource source, ModDest dest, float amount = 0.35f);

// The menu every control opens on a right-click: what moves it, add or remove a source, reset.
void showControlMenu(Context& ctx, visage::Frame& anchor, ParamId id, visage::Point at);
// A macro's own menu: what it moves, with depth, invert and remove for each.
void showMacroMenu(Context& ctx, visage::Frame& anchor, ModSource macro, visage::Point at,
                   std::function<void()> rename);

// Carrying a source onto a control (window pixels). `carryDrop` routes it to the control under the
// pointer as one undo step and ends the carry; it returns whether a route was made.
void carryStart(Context& ctx, ModSource source, visage::Point from);
void carryMove(Context& ctx, visage::Point at);
bool carryDrop(Context& ctx);
void carryCancel(Context& ctx);

bool isMacro(ModSource source);
ParamId macroParam(ModSource source);

// The row of sources above the bench. Hover one to see what it moves, click to open it, drag it
// onto a control to route it there.
class SourceStrip final : public visage::Frame, public Live {
  public:
    explicit SourceStrip(Context& context);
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
        ModSource source = ModSource::off; // off is the matrix itself
        const char* label = "";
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
    float downX_ = 0.0f, downY_ = 0.0f, key_ = -1.0f;
};

std::unique_ptr<Panel> makeModOverlay(Context& context); // the line drawn while a source is carried

} // namespace vl::ui
