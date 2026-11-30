// SPDX-License-Identifier: AGPL-3.0-or-later
// The curve shelf: a library of LFO shapes drawn as thumbnails. The factory set covers the moves a
// bass patch reaches for (pumps, wobs, gates, ramps, stutters); the user's own shapes follow, and
// the last tile saves the lane's current curve as a new one.
#include "mod.h"
#include "panels.h"

#include <hba/dsp/curve.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace vl::ui {

namespace {

using hba::dsp::Curve;
using hba::dsp::CurvePoint;
using hba::dsp::Segment;

Curve make(std::initializer_list<CurvePoint> points) {
    Curve c{};
    for (const auto& p : points)
        hba::dsp::addPoint(c, p);
    return c;
}

// A gate pattern over sixteen steps: each step that is on opens for three quarters of a step.
Curve gates(std::initializer_list<int> pattern) {
    Curve c{};
    int i = 0;
    for (int on : pattern) {
        const float x = static_cast<float>(i++) / 16.0f;
        if (on != 0) {
            hba::dsp::addPoint(c, {x, 1.0f, 0.0f, Segment::hold});
            hba::dsp::addPoint(c, {x + 0.75f / 16.0f, -1.0f, 0.0f, Segment::hold});
        }
    }
    return c;
}

std::vector<CurveShape> buildFactory() {
    constexpr auto L = Segment::line;
    constexpr auto S = Segment::smooth;
    constexpr auto H = Segment::hold;
    std::vector<CurveShape> f;
    f.push_back({"Pump", make({{0.0f, -0.85f, -0.45f, L},
                               {0.22f, 1.0f, 0.35f, L},
                               {0.58f, -0.15f, -0.35f, L},
                               {0.78f, 0.72f, 0.45f, L}})});
    f.push_back(
        {"Wob",
         make({{0.0f, -1.0f, 0.0f, S}, {0.25f, 1.0f, 0.0f, S}, {0.5f, -1.0f, 0.0f, S}, {0.75f, 0.65f, 0.0f, S}})});
    f.push_back({"Step", make({{0.0f, 0.95f, 0.4f, L},
                               {0.31f, -0.9f, 0.0f, H},
                               {0.375f, 0.78f, 0.45f, L},
                               {0.68f, -0.9f, 0.0f, H},
                               {0.75f, 0.55f, 0.35f, L}})});
    f.push_back({"Gate", make({{0.0f, 1.0f, 0.0f, H},
                               {0.18f, -1.0f, 0.0f, H},
                               {0.25f, 0.85f, 0.0f, H},
                               {0.43f, -1.0f, 0.0f, H},
                               {0.5f, 1.0f, 0.0f, H},
                               {0.68f, -1.0f, 0.0f, H},
                               {0.75f, 0.72f, 0.0f, H},
                               {0.9f, -1.0f, 0.0f, H}})});
    {
        Curve duck{};
        for (int b = 0; b < 4; ++b) { // a sidechain duck on every beat
            const float x = static_cast<float>(b) * 0.25f;
            hba::dsp::addPoint(duck, {x, -1.0f, -0.75f, L});
            hba::dsp::addPoint(duck, {x + 0.2f, 1.0f, 0.0f, H});
        }
        f.push_back({"Duck", duck});
    }
    f.push_back(
        {"Half Duck",
         make({{0.0f, -1.0f, -0.6f, L}, {0.42f, 1.0f, 0.0f, H}, {0.5f, -1.0f, -0.6f, L}, {0.92f, 1.0f, 0.0f, H}})});
    f.push_back({"Saw Up", make({{0.0f, -1.0f, 0.0f, L}, {0.97f, 1.0f, 0.0f, L}})});
    f.push_back({"Saw Down", make({{0.0f, 1.0f, 0.0f, L}, {0.97f, -1.0f, 0.0f, L}})});
    {
        Curve ramps{};
        for (int b = 0; b < 4; ++b) {
            const float x = static_cast<float>(b) * 0.25f;
            hba::dsp::addPoint(ramps, {x, -1.0f, 0.5f, L});
            hba::dsp::addPoint(ramps, {x + 0.235f, 1.0f, 0.0f, L});
        }
        f.push_back({"Ramps", ramps});
    }
    f.push_back({"Triangle", make({{0.0f, -1.0f, 0.0f, L}, {0.5f, 1.0f, 0.0f, L}})});
    f.push_back({"Sine", make({{0.0f, -1.0f, 0.0f, S}, {0.5f, 1.0f, 0.0f, S}})});
    f.push_back({"Triplets", make({{0.0f, -1.0f, 0.0f, S},
                                   {1.0f / 6.0f, 1.0f, 0.0f, S},
                                   {2.0f / 6.0f, -1.0f, 0.0f, S},
                                   {3.0f / 6.0f, 1.0f, 0.0f, S},
                                   {4.0f / 6.0f, -1.0f, 0.0f, S},
                                   {5.0f / 6.0f, 1.0f, 0.0f, S}})});
    f.push_back(
        {"Yoi",
         make({{0.0f, -1.0f, 0.8f, L}, {0.25f, 1.0f, -0.8f, L}, {0.5f, -1.0f, 0.8f, L}, {0.75f, 1.0f, -0.8f, L}})});
    f.push_back({"Dotted", make({{0.0f, 1.0f, 0.0f, H},
                                 {0.125f, -1.0f, 0.0f, H},
                                 {0.1875f, 1.0f, 0.0f, H},
                                 {0.3125f, -1.0f, 0.0f, H},
                                 {0.375f, 1.0f, 0.0f, H},
                                 {0.5f, -1.0f, 0.0f, H},
                                 {0.5625f, 1.0f, 0.0f, H},
                                 {0.6875f, -1.0f, 0.0f, H},
                                 {0.75f, 1.0f, 0.0f, H},
                                 {0.875f, -1.0f, 0.0f, H}})});
    f.push_back({"Trance", gates({1, 0, 1, 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 1, 1, 1})});
    {
        Curve stutter{}; // thirty-second chops through the first beat, then eighths
        for (int k = 0; k < 8; ++k)
            hba::dsp::addPoint(stutter, {static_cast<float>(k) / 32.0f, k % 2 == 0 ? 1.0f : -1.0f, 0.0f, H});
        for (int k = 0; k < 6; ++k)
            hba::dsp::addPoint(stutter, {0.25f + static_cast<float>(k) * 0.125f, k % 2 == 0 ? 1.0f : -1.0f, 0.0f, H});
        f.push_back({"Stutter", stutter});
    }
    f.push_back(
        {"Stairs Up",
         make({{0.0f, -1.0f, 0.0f, H}, {0.25f, -0.33f, 0.0f, H}, {0.5f, 0.33f, 0.0f, H}, {0.75f, 1.0f, 0.0f, H}})});
    f.push_back(
        {"Stairs Down",
         make({{0.0f, 1.0f, 0.0f, H}, {0.25f, 0.33f, 0.0f, H}, {0.5f, -0.33f, 0.0f, H}, {0.75f, -1.0f, 0.0f, H}})});
    f.push_back({"Random", make({{0.0f, 0.6f, 0.0f, H},
                                 {0.125f, -0.4f, 0.0f, H},
                                 {0.25f, 0.9f, 0.0f, H},
                                 {0.375f, -0.9f, 0.0f, H},
                                 {0.5f, 0.1f, 0.0f, H},
                                 {0.625f, -0.6f, 0.0f, H},
                                 {0.75f, 0.75f, 0.0f, H},
                                 {0.875f, -0.2f, 0.0f, H}})});
    f.push_back({"Bounce", make({{0.0f, 1.0f, 0.0f, S},
                                 {0.2f, -1.0f, 0.0f, S},
                                 {0.36f, 0.5f, 0.0f, S},
                                 {0.5f, -1.0f, 0.0f, S},
                                 {0.62f, 0.15f, 0.0f, S},
                                 {0.72f, -1.0f, 0.0f, S},
                                 {0.8f, -0.35f, 0.0f, S},
                                 {0.88f, -1.0f, 0.0f, H}})});
    {
        Curve spikes{};
        for (int b = 0; b < 4; ++b) {
            const float x = static_cast<float>(b) * 0.25f;
            hba::dsp::addPoint(spikes, {x, 1.0f, -0.85f, L});
            hba::dsp::addPoint(spikes, {x + 0.1f, -1.0f, 0.0f, H});
        }
        f.push_back({"Spikes", spikes});
    }
    f.push_back({"Swing", make({{0.0f, -1.0f, 0.0f, S},
                                {0.17f, 1.0f, 0.0f, S},
                                {0.25f, -1.0f, 0.0f, S},
                                {0.42f, 1.0f, 0.0f, S},
                                {0.5f, -1.0f, 0.0f, S},
                                {0.67f, 1.0f, 0.0f, S},
                                {0.75f, -1.0f, 0.0f, S},
                                {0.92f, 1.0f, 0.0f, S}})});
    f.push_back({"Tear", make({{0.0f, -1.0f, 0.0f, H},
                               {0.0625f, 1.0f, 0.0f, H},
                               {0.125f, -0.2f, 0.0f, S},
                               {0.25f, 1.0f, -0.6f, L},
                               {0.375f, -1.0f, 0.0f, H},
                               {0.4375f, 0.6f, 0.0f, H},
                               {0.5f, -1.0f, 0.0f, S},
                               {0.75f, 1.0f, 0.7f, L},
                               {0.875f, -0.5f, 0.0f, H},
                               {0.9375f, 0.9f, 0.0f, H}})});
    f.push_back({"Swell", make({{0.0f, -1.0f, 0.7f, L}, {0.85f, 1.0f, 0.0f, H}})});
    return f;
}

ParamId shapeParam(int lane) { return lane == 0 ? ParamId::lfo1Shape : ParamId::lfo2Shape; }

class ShapeShelf final : public Panel {
  public:
    ShapeShelf(Context& ctx, int lane) : Panel(ctx), lane_(std::clamp(lane, 0, kLfoLaneCount - 1)) {
        setName(lane_ == 0 ? "LFO 1 shapes" : "LFO 2 shapes");
    }

    void tick() override {
        if (!isVisible()) {
            shown_ = false;
            return;
        }
        if (!shown_) { // another instance, or another session, may have saved shapes since
            shown_ = true;
            user_ = context_.model.userCurves();
            row_.snap(std::clamp(row_.target, 0.0f, maxRow()));
            redraw();
        }
        const int match = matching();
        // A scroll settles on the nearest half row once the wheel or trackpad stops.
        if (scrolling_ && context_.now - lastWheel_ > 0.18) {
            scrolling_ = false;
            row_.target = std::clamp(std::round(row_.target * 2.0f) * 0.5f, 0.0f, maxRow());
        }
        if (!note_.empty() && context_.now > noteUntil_) {
            note_.clear();
            redraw();
        }
        bool moving = row_.step(context_.dt, 0.16f, 0.95f);
        if (match != drawnMatch_) {
            drawnMatch_ = match;
            moving = true;
        }
        for (auto& g : glow_)
            moving = g.step(context_.dt, 0.05f) || moving;
        if (moving)
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        const int total = count();
        glow_.resize(static_cast<std::size_t>(total));
        const int match = drawnMatch_;
        // Header: the shape under the pointer, else the one the lane is playing.
        std::string heading = "SHAPES";
        const int named = hover_ >= 0 ? hover_ : match;
        if (!note_.empty())
            heading += "  \xc2\xb7  " + note_;
        else if (named >= 0 && named < total - 1)
            heading += "  \xc2\xb7  " + shape(named).name;
        else if (named == total - 1)
            heading += "  \xc2\xb7  SAVE THIS CURVE";
        caps(canvas, context_, heading, 0.0f, 0.0f, px(12.0f), 0.5f);
        char range[32];
        std::snprintf(range, sizeof range, "%d factory  \xc2\xb7  %d yours", static_cast<int>(factory().size()),
                      static_cast<int>(user_.size()));
        text(canvas, context_, range, 0.0f, 0.0f, width() - px(8.0f), px(13.0f), 9.5f, 0.34f, Weight::regular,
             visage::Font::kRight);

        const float tw = tileW(), th = px(kTileH), gap = px(kGap), top = px(kTop);
        const float thin = std::max(1.0f, px(0.8f));
        canvas.saveState();
        canvas.trimClampBounds(0.0f, top - px(2.0f), width(), static_cast<float>(kRows) * (th + gap));
        for (int i = 0; i < total; ++i) {
            const float x = static_cast<float>(i % kCols) * (tw + gap);
            const float y = top + (static_cast<float>(i / kCols) - row_.value) * (th + gap);
            if (y + th < top - px(2.0f) || y > height())
                continue;
            const float g = glow_[static_cast<std::size_t>(i)].value;
            const bool add = i == total - 1;
            const bool selected = i == match;
            canvas.setColor(colour::inkA(add ? 0.0f : 0.035f + 0.045f * g + (selected ? 0.03f : 0.0f)));
            canvas.roundedRectangle(x, y, tw, th, px(4.0f));
            if (add) {
                canvas.setColor(colour::inkA(0.22f + 0.3f * g));
                canvas.roundedRectangleBorder(x, y, tw, th, px(4.0f), thin);
                const float cx = x + tw * 0.5f, cy = y + th * 0.5f, arm = px(6.0f);
                canvas.setColor(colour::inkA(0.55f + 0.4f * g));
                canvas.rectangle(cx - arm, cy - thin * 0.5f, 2.0f * arm, thin * 1.4f);
                canvas.rectangle(cx - thin * 0.7f, cy - arm, thin * 1.4f, 2.0f * arm);
                continue;
            }
            const Curve& curve = shape(i).curve;
            visage::Path path;
            const float pad = px(5.0f);
            constexpr int kSamples = 48;
            for (int k = 0; k <= kSamples; ++k) {
                const float ph = static_cast<float>(k) / static_cast<float>(kSamples);
                const float v = hba::dsp::evaluate(curve, static_cast<double>(std::min(ph, 0.9999f)));
                const float px_ = x + pad + (tw - 2.0f * pad) * ph;
                const float py_ = y + th * 0.5f - std::clamp(v, -1.0f, 1.0f) * (th * 0.5f - pad);
                if (k == 0)
                    path.moveTo(px_, py_);
                else
                    path.lineTo(px_, py_);
            }
            canvas.setColor(selected ? colour::ink : colour::inkA(0.55f + 0.4f * g));
            canvas.stroke(path, 0.0f, 0.0f, width(), height(), px(selected ? 1.5f : 1.2f));
            if (i >= static_cast<int>(factory().size())) { // one of yours: a small mark in the corner
                canvas.setColor(colour::inkA(0.45f));
                canvas.circle(x + tw - px(7.0f), y + px(4.0f), px(3.0f));
            }
            if (selected) {
                canvas.setColor(colour::accent);
                canvas.rectangle(x + tw * 0.3f, y + th - px(2.0f), tw * 0.4f, px(1.6f));
            }
        }
        canvas.restoreState();
        // Where the view sits among the rows, when there are more than fit.
        const float rows = static_cast<float>((total + kCols - 1) / kCols);
        if (rows > static_cast<float>(kRows)) {
            const float trackH = static_cast<float>(kRows) * (th + gap) - gap;
            const float barH = trackH * static_cast<float>(kRows) / rows;
            const float barY = top + (trackH - barH) * (row_.value / std::max(1.0f, maxRow()));
            canvas.setColor(colour::inkA(0.08f));
            canvas.rectangle(width() - px(2.0f), top, px(2.0f), trackH);
            canvas.setColor(colour::inkA(0.5f));
            canvas.rectangle(width() - px(2.0f), barY, px(2.0f), barH);
        }
    }

    void mouseMove(const visage::MouseEvent& e) override { setHover(hit(e.position.x, e.position.y)); }
    void mouseExit(const visage::MouseEvent&) override { setHover(-1); }

    bool mouseWheel(const visage::MouseEvent& e) override {
        if (maxRow() <= 0.0f)
            return false;
        // A notched wheel moves half a row a click; a trackpad moves the rows with the fingers.
        // Visage reports a trackpad's travel as points x 0.008, and a wheel's clicks as both values
        // alike; a row is 46 points tall.
        const bool precise = e.precise_wheel_delta_y != e.wheel_delta_y;
        float delta = precise ? e.precise_wheel_delta_y * (125.0f / (kTileH + kGap)) : 0.0f;
        if (!precise && e.wheel_delta_y != 0.0f)
            delta = e.wheel_delta_y > 0.0f ? 0.5f : -0.5f;
        row_.target = std::clamp(row_.target - delta, 0.0f, maxRow());
        scrolling_ = true;
        lastWheel_ = context_.now;
        redraw();
        return true;
    }

    void mouseDown(const visage::MouseEvent& e) override {
        const int i = hit(e.position.x, e.position.y);
        if (i < 0)
            return;
        const int total = count();
        const int userIndex = i - static_cast<int>(factory().size());
        if (e.shouldTriggerPopup()) {
            if (userIndex >= 0 && i < total - 1)
                showUserMenu(userIndex, e.position);
            return;
        }
        if (i == total - 1) {
            saveCurrent();
            return;
        }
        apply(shape(i).curve);
    }

  private:
    static constexpr int kCols = 8, kRows = 2;
    static constexpr float kTileH = 40.0f, kGap = 6.0f, kTop = 18.0f;

    static const std::vector<CurveShape>& factory() {
        static const std::vector<CurveShape> shapes = buildFactory();
        return shapes;
    }

    int count() const { return static_cast<int>(factory().size() + user_.size()) + 1; } // + the save tile
    const CurveShape& shape(int i) const {
        const auto f = factory().size();
        return static_cast<std::size_t>(i) < f ? factory()[static_cast<std::size_t>(i)]
                                               : user_[static_cast<std::size_t>(i) - f];
    }
    float tileW() const { return (width() - px(6.0f) - static_cast<float>(kCols - 1) * px(kGap)) / kCols; }
    float maxRow() const {
        const int rows = (count() + kCols - 1) / kCols;
        return static_cast<float>(std::max(0, rows - kRows));
    }

    int hit(float mx, float my) const {
        const float tw = tileW(), th = px(kTileH), gap = px(kGap), top = px(kTop);
        if (my < top || my > top + static_cast<float>(kRows) * (th + gap))
            return -1;
        const int col = static_cast<int>(mx / (tw + gap));
        const float rowF = (my - top) / (th + gap) + row_.value;
        const int row = static_cast<int>(std::floor(rowF));
        if (col < 0 || col >= kCols || mx - static_cast<float>(col) * (tw + gap) > tw ||
            (rowF - static_cast<float>(row)) * (th + gap) > th)
            return -1;
        const int i = row * kCols + col;
        return i >= 0 && i < count() ? i : -1;
    }

    void setHover(int i) {
        if (i == hover_)
            return;
        hover_ = i;
        glow_.resize(static_cast<std::size_t>(count()));
        for (std::size_t k = 0; k < glow_.size(); ++k)
            glow_[k].target = static_cast<int>(k) == i ? 1.0f : 0.0f;
        setCursorStyle(i >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
        redraw();
    }

    // The shape the lane is playing, if it is one on the shelf.
    int matching() const {
        auto& m = context_.model;
        if (!isLfoCustom(static_cast<int>(std::lround(m.get(shapeParam(lane_))))))
            return -1;
        const Curve current = m.customLfoCurve(lane_);
        for (int i = 0; i < count() - 1; ++i) {
            if (shape(i).curve == current)
                return i;
        }
        return -1;
    }

    // One undo step: the curve, and the lane switched over to it.
    void apply(const Curve& curve) {
        auto& m = context_.model;
        m.setCustomLfoCurveSingleStep(lane_, curve);
        const ParamId id = shapeParam(lane_);
        if (!isLfoCustom(static_cast<int>(std::lround(m.get(id))))) {
            m.beginJoined(id);
            m.set(id, static_cast<float>(LfoShape::syncCustom));
            m.end(id);
        }
        redraw();
    }

    // Another instance may have saved shapes since this page opened: edit the latest list.
    bool store(std::vector<CurveShape> shapes) {
        if (!context_.model.setUserCurves(shapes)) {
            note_ = "COULD NOT SAVE SHAPES";
            noteUntil_ = context_.now + 3.0;
            user_ = context_.model.userCurves();
            redraw();
            return false;
        }
        user_ = std::move(shapes);
        return true;
    }

    void saveCurrent() {
        user_ = context_.model.userCurves();
        int next = 1;
        for (const auto& s : user_) {
            // "Shape 12" -> 12; anything else (a renamed file, say) does not count.
            constexpr std::string_view kPrefix = "Shape ";
            if (s.name.rfind(kPrefix, 0) != 0)
                continue;
            int n = 0;
            const char* first = s.name.data() + kPrefix.size();
            const char* last = s.name.data() + s.name.size();
            if (const auto [end, ec] = std::from_chars(first, last, n); ec == std::errc{} && end == last)
                next = std::max(next, n + 1);
        }
        auto shapes = user_;
        shapes.push_back({"Shape " + std::to_string(next), context_.model.customLfoCurve(lane_)});
        if (!store(std::move(shapes)))
            return;
        // Bring the new tile into view.
        const float rowOfNew = static_cast<float>((count() - 2) / kCols);
        row_.target = std::clamp(std::max(row_.target, rowOfNew - static_cast<float>(kRows - 1)), 0.0f, maxRow());
        redraw();
    }

    void showUserMenu(int userIndex, visage::Point at) {
        visage::PopupMenu menu;
        menu.addOption(-1, user_[static_cast<std::size_t>(userIndex)].name).enable(false);
        menu.addOption(1, "Replace with this lane's curve");
        menu.addOption(2, "Delete");
        const std::string name = user_[static_cast<std::size_t>(userIndex)].name;
        menu.onSelection() = [this, name](int option) {
            if (option != 1 && option != 2)
                return;
            // Act on the latest list, finding the shape by name: it may have moved or gone.
            auto shapes = context_.model.userCurves();
            const auto it =
                std::find_if(shapes.begin(), shapes.end(), [&name](const CurveShape& s) { return s.name == name; });
            if (it == shapes.end()) {
                user_ = std::move(shapes);
                redraw();
                return;
            }
            if (option == 1)
                it->curve = context_.model.customLfoCurve(lane_);
            else
                shapes.erase(it);
            if (!store(std::move(shapes)))
                return;
            row_.target = std::clamp(row_.target, 0.0f, maxRow());
            hover_ = -1;
            redraw();
        };
        menu.show(this, at);
    }

    int lane_;
    std::vector<CurveShape> user_;
    std::vector<Smooth> glow_;
    Spring row_;
    int hover_ = -1, drawnMatch_ = -2;
    bool shown_ = false, scrolling_ = false;
    double lastWheel_ = 0.0, noteUntil_ = 0.0;
    std::string note_; // a passing message in the header, such as a failed save
};

} // namespace

std::unique_ptr<Panel> makeShapeShelf(Context& context, int lane) {
    return std::make_unique<ShapeShelf>(context, lane);
}

} // namespace vl::ui
