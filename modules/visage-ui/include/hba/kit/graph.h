// SPDX-License-Identifier: GPL-3.0-or-later
// A display you play. The product draws what its parameters do (a filter's response, a shaper's
// transfer, a waveform, a stereo field); the kit gives it the grid, the light and the hand: handles
// that each move one or two parameters. A handle sits where its parameters are set (a ring) and, while
// modulation plays them, a dot shows where they are played. Drag a handle, or press anywhere in the
// plot and the nearest one comes; Shift is fine; double-click resets; right-click opens its
// modulation; the wheel steps it; hovering names it with its values; a carried source lands on it.
// Traces are drawn with Visage's GPU graph lines, so a live curve costs one draw, not a path.
#pragma once

#include "controls.h"
#include "mod.h"

#include <hba/ui/touch_router.h>

#include <visage/graphics.h>

#include <functional>
#include <string>
#include <vector>

namespace hba::kit {

// One axis of a plot: where a value sits across it (0..1), linear or logarithmic.
struct Axis {
    float min = 0.0f, max = 1.0f;
    bool log = false;
    // Square-root spacing from min: a hit's first milliseconds, a short glide, get room (ignored when log).
    bool root = false;
    float unit(float value) const;
    float value(float unit) const;
};

// A line of the grid, in the axis' own units, with an optional label.
struct GridLine {
    float at = 0.0f;
    std::string label;
    bool major = false;
};

class Graph final : public visage::Frame, public Live, public hba::ui::TakesFingers {
  public:
    struct Handle {
        std::string name; // "Cutoff": shown with the values while hovered or held
        int x = -1, y = -1;
        // Where a value sits across (or up) the plot, 0..1. Empty: the parameter's normalised value.
        std::function<float(float)> xUnit, yUnit;
        // Back from 0..1 to a value, for a handle that follows the pointer. Empty: from normalised.
        std::function<float(float)> xValue, yValue;
        // Where modulation plays the parameters right now, in their own units. Empty: not shown.
        std::function<float()> liveX, liveY;
        // The position on an axis that has no parameter.
        float fixedX = 0.5f, fixedY = 0.5f;
        // The handle goes where the pointer is (a frequency on a plot). False: a drag moves it by how
        // far the pointer travels, for a position that only stands for a value (drive, Q).
        bool follow = true;
        // A handle placed by the product instead (a point on a vowel chart, the peak of a curve), from
        // the values as set or as played, in plot units. With `pick` it follows the pointer and `pick`
        // sets the values from where it is; without, a drag moves x and y by how far the pointer goes.
        std::function<visage::Point(bool played)> place;
        std::function<void(visage::Point unit)> pick;
        // Moved only by a press on it: a press elsewhere on the plot leaves it where it is and brings the nearest
        // other handle, if any (for a picture people click to read, or a handle beside the one a click means).
        bool grabOnly = false;
        // Whether it is there at all (a split that does nothing while its switch is off). Empty: always.
        std::function<bool()> shown;
    };

    // Parts of the picture the player drags that are not one handle each (a lane among many, one band of a set),
    // for the product to move as it means: `at` names the part at a point in plot units (-1: none there). A press on
    // a part, away from the handles, calls `press`, then `drag` with every point the pointer goes to (in plot units,
    // kept inside the plot), then `release`, also on a cancelled press and when the graph goes away mid-drag; the
    // product opens and ends its own gestures. A press on a part never brings a handle. Opt-in: none by default.
    struct Parts {
        std::function<int(visage::Point unit)> at;
        std::function<void(int part, visage::Point unit)> press;
        std::function<void(visage::Point unit)> drag;
        std::function<void()> release;
    };

    explicit Graph(Context& context);
    ~Graph() override;

    std::size_t addHandle(Handle handle);
    void setParts(Parts parts) { parts_ = std::move(parts); }
    // The part under the pointer, and the part held (-1: none), for the picture to light.
    int hoveredPart() const { return partHover_; }
    int heldPart() const { return partHeld_; }

    // Draws the picture inside plot(), under the handles. Called on every redraw.
    std::function<void(visage::Canvas&, Graph&)> onPaint;
    // A number that changes whenever the picture must be redrawn: a choice it draws, the note.
    // The handles' parameters and their live values are watched already.
    std::function<float()> watch;
    // True while the picture moves on its own (a meter, a live trace): it redraws every frame.
    std::function<bool()> animate;
    // What is under the pointer, in a few words with its numbers ("Shell mode 3  412 Hz  rings 0.84 s"), for a
    // pointer over the plot and away from the handles: the picture explains itself. Empty: nothing to say there.
    std::function<std::string(visage::Point unit)> describe;

    // Keep captions and scales inert on pads whose empty plot is itself a control.
    // A handle on the boundary can still be grabbed by its visible outer half, and by a finger from its whole reach.
    bool plotOnly = false;

    // Space around the plot for labels, in design pixels.
    void setInsets(float left, float top, float right, float bottom);

    Context& context() { return ctx_; }
    const Context& context() const { return ctx_; }
    float px(float design) const { return ctx_.px(design); }
    float plotX() const { return px(insetL_); }
    float plotY() const { return px(insetT_); }
    float plotW() const { return std::max(1.0f, width() - px(insetL_ + insetR_)); }
    float plotH() const { return std::max(1.0f, height() - px(insetT_ + insetB_)); }
    float toX(float unit) const { return plotX() + unit * plotW(); }
    float toY(float unit) const { return plotY() + (1.0f - unit) * plotH(); }
    // Where a Trace draws a value `unit` up the plot: no further past its edge than the trace's glow runs. A handle
    // placed on a curve through this sits on the line drawn where the curve leaves the plot.
    float traceUnit(float unit) const;
    // Whether the routes are playing anything right now (a note sounds).
    bool sounding() const { return ctx_.model.sounding(); }
    // A handle's position in plot units: where its parameters are set, or where they are played.
    visage::Point unitOf(std::size_t handle, bool played = false) const;
    // How lit a handle is: 1 while held, less while hovered.
    float glow(std::size_t handle) const;
    // Whether a handle is held (a drag in progress): a picture whose axes follow the values holds them still.
    bool held() const { return !holds_.empty() || partHeld_ >= 0; }

    void tick() override;
    void draw(visage::Canvas& canvas) override;
    void mouseDown(const visage::MouseEvent& e) override;
    void mouseDrag(const visage::MouseEvent& e) override;
    void mouseUp(const visage::MouseEvent& e) override;
    void mouseMove(const visage::MouseEvent& e) override;
    void mouseExit(const visage::MouseEvent& e) override;
    bool mouseWheel(const visage::MouseEvent& e) override;
    // A touch screen's fingers, a handle each, so two handles move at once (the mouse is finger 0).
    bool fingerDown(int finger, const visage::MouseEvent& e) override;
    void fingerDrag(int finger, const visage::MouseEvent& e) override;
    void fingerUp(int finger, const visage::MouseEvent& e) override;

  private:
    // A handle held by a finger, or by the mouse (finger 0).
    struct Hold {
        int finger = 0;
        int handle = -1;
        bool open = false; // its gesture is open (from its first move, so a click alone leaves no undo step)
        visage::MouseButton button = visage::kMouseButtonNone;
        float pointerX = 0.0f, pointerY = 0.0f; // where the drag has taken the handle (fine drags lag the pointer)
        float lastX = 0.0f, lastY = 0.0f;
        JumpPress jump; // brings the handle to the pointer
    };
    Hold* holdOf(int finger);
    void jumpTo(Hold& hold, visage::Point at);
    bool holds(int handle) const;
    bool press(int finger, const visage::MouseEvent& e);
    void drag(int finger, const visage::MouseEvent& e);
    void release(int finger, bool cancelled);
    float unitAlong(const Handle& h, bool horizontal, bool played) const;
    // How near a handle a press takes hold of it, in the window's pixels: with fingers, half a finger's target.
    float handleReach() const;
    // The nearest handle within reach, leaving out handles another finger holds.
    int nearest(float x, float y, float reach, bool bringable = false) const;
    bool isShown(std::size_t index) const { return !handles_[index].shown || handles_[index].shown(); }
    int primary(const Handle& h) const { return h.x >= 0 ? h.x : h.y; }
    bool takesSource(const Handle& h) const;
    // Whether a source dropped at x, y goes to this handle: the nearest within reach of those that take one.
    bool landsOn(std::size_t index, float x, float y) const;
    // Whether a parameter the handle moves plays (Model::inPlay): one that moves none always shows whole.
    bool inPlay(const Handle& h) const;
    void moveTo(Handle& h, float ux, float uy);
    void nudge(int id, float delta);
    void open(Hold& hold);
    void finish(Hold& hold);
    float key() const;
    void drawHandles(visage::Canvas& canvas);
    bool inPlot(float x, float y) const;
    visage::Point unitAt(float x, float y) const;
    int partAt(float x, float y) const;
    void releasePart();

    Context& ctx_;
    std::vector<Handle> handles_;
    std::vector<Smooth> glow_;
    float insetL_ = 0.0f, insetT_ = 0.0f, insetR_ = 0.0f, insetB_ = 0.0f;
    int hover_ = -1;
    std::vector<Hold> holds_;
    Parts parts_;
    int partHover_ = -1, partHeld_ = -1, partFinger_ = -1;
    std::string description_; // what `describe` says about the place under the pointer
    float describeX_ = 0.0f, describeY_ = 0.0f;
    int jumpedHandle_ = -1; // the last press brought this handle to the pointer: a double-click resets it
    visage::MouseButton partButton_ = visage::kMouseButtonNone;
    float drawnKey_ = -1.0e30f;
};

// A trace across a plot: values evenly spaced from its left edge to its right, drawn in light (the
// product's accent, with a glow and a fill), in ink, as the faint ghost of where a modulated curve
// sits at rest, or as a shade with no line (a spectrum behind a curve).
class Trace {
  public:
    enum class Look { light, ink, ghost, shade };

    // Takes `n` values mapped from lo..hi to the plot's bottom..top (values outside run off the plot).
    void set(const float* values, std::size_t n, float lo, float hi);
    template <class Array> void set(const Array& values, float lo, float hi) {
        set(values.data(), values.size(), lo, hi);
    }
    // `fill` is where the fill runs to, 0..1 up the plot (below 0: no fill).
    void draw(visage::Canvas& canvas, const Graph& graph, Look look = Look::light, float fill = -1.0f,
              float presence = 1.0f);
    // The light look in another colour than the product's accent (a second voice on one plot); 0: the accent.
    void setTint(unsigned argb) { tint_ = argb; }
    bool empty() const { return units_.empty(); }
    float at(float unitX) const; // the trace's height (0..1) at a position across the plot

  private:
    std::vector<float> units_;
    visage::GraphData data_;
    unsigned tint_ = 0;
};

// Which of an axis's labels are drawn, each given as its left edge and width, in order along the axis: both ends
// stay, as they say the axis's span, and an inner label that would come within `gap` of a kept one is left out (on an
// axis that crowds its first lines together, a hit's square-root time, or where text keeps its floor at small sizes).
struct LabelSpan {
    float left = 0.0f, width = 0.0f;
};
std::vector<bool> keptLabels(const std::vector<LabelSpan>& spans, float gap);
// The grid behind a plot: hairlines at each line, labels along the bottom and left edges.
void drawGrid(visage::Canvas& canvas, const Graph& graph, const Axis& x, const std::vector<GridLine>& xs, const Axis& y,
              const std::vector<GridLine>& ys);
// What a picture says about the place under the pointer (Graph::describe), drawn beside the pointer at (x, y) and
// kept inside a frame `width` wide (and `height` tall, if given) clear of the points in `avoid` (the handles): for a
// product's own pictures that explain themselves the same way.
void drawDescription(visage::Canvas& canvas, const Context& ctx, const std::string& said, float x, float y, float width,
                     float height = 0.0f, const std::vector<visage::Point>& avoid = {});
// Where drawDescription puts it: above and right of the pointer, else below, else to its left, whichever first
// covers none of `avoid`.
visage::Bounds descriptionBounds(const Context& ctx, const std::string& said, float x, float y, float width,
                                 float height = 0.0f, const std::vector<visage::Point>& avoid = {});
// A caption over a plot, at its top left, in the deck's small capitals.
void drawCaption(visage::Canvas& canvas, const Graph& graph, const std::string& caption);
// Frequency lines for a log plot from `lo` to `hi` Hz: 50, 100, 200, 500, 1k ... labelled.
std::vector<GridLine> frequencyLines(float lo, float hi);

// A handle moving parameter `x` across and `y` up (-1: that axis has none), whose dot follows where the
// routes play them, for the parameters the product reports (Model::reportsPlayed).
Graph::Handle handle(Model& model, std::string name, int x, int y);
template <ParamEnum E> Graph::Handle handle(Model& model, std::string name, E x, E y) {
    return handle(model, std::move(name), static_cast<int>(x), static_cast<int>(y));
}
template <ParamEnum E> Graph::Handle handleX(Model& model, std::string name, E x) {
    return handle(model, std::move(name), static_cast<int>(x), -1);
}
template <ParamEnum E> Graph::Handle handleY(Model& model, std::string name, E y) {
    return handle(model, std::move(name), -1, static_cast<int>(y));
}

} // namespace hba::kit
