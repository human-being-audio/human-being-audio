// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "map.h"

#include <hba/kit/text.h>
#include <hba/ui/controls.h>

#include <visage/ui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <string>
#include <vector>

namespace kd::ui {

MapView heldView(MapView view) {
    view.zoom = std::isfinite(view.zoom) ? std::clamp(view.zoom, 1.0f, kMaxZoom) : 1.0f;
    const float half = 0.5f / view.zoom;
    view.x = std::isfinite(view.x) ? std::clamp(view.x, half, 1.0f - half) : 0.5f;
    view.y = std::isfinite(view.y) ? std::clamp(view.y, half, 1.0f - half) : 0.5f;
    return view;
}

namespace {

// The sounds in buckets over their bounding box, so the sound under the pointer is found among its neighbours, not
// all of them: a library of a hundred thousand answers a hover as quickly as one of a hundred.
class Buckets {
  public:
    static constexpr int kCells = 64;

    // Rebuilt when the map's revision changes.
    void build(const MapData& map) {
        if (map.revision == revision_ && built_)
            return;
        revision_ = map.revision;
        built_ = true;
        float x0 = 1.0f, y0 = 1.0f, x1 = 0.0f, y1 = 0.0f;
        for (const auto& s : map.sounds) {
            x0 = std::min(x0, s.x);
            y0 = std::min(y0, s.y);
            x1 = std::max(x1, s.x);
            y1 = std::max(y1, s.y);
        }
        if (map.sounds.empty() || !(x1 > x0) || !(y1 > y0)) {
            x0 = y0 = 0.0f;
            x1 = y1 = 1.0f;
        }
        minX = x0;
        minY = y0;
        spanX = x1 - x0;
        spanY = y1 - y0;
        start_.assign(kCells * kCells + 1, 0);
        ids_.assign(map.sounds.size(), 0);
        std::vector<std::uint32_t> cellOf(map.sounds.size());
        for (std::size_t i = 0; i < map.sounds.size(); ++i) {
            cellOf[i] = cell(unitX(map.sounds[i].x), unitY(map.sounds[i].y));
            ++start_[cellOf[i] + 1];
        }
        for (std::size_t c = 1; c < start_.size(); ++c)
            start_[c] += start_[c - 1];
        std::vector<std::uint32_t> fill(start_.begin(), start_.end() - 1);
        for (std::size_t i = 0; i < map.sounds.size(); ++i)
            ids_[fill[cellOf[i]]++] = static_cast<SoundId>(i);
    }

    float unitX(float x) const { return (x - minX) / spanX; }
    float unitY(float y) const { return (y - minY) / spanY; }

    // Every sound in the cells that touch [u0, u1] x [v0, v1] (unit coordinates).
    template <class F> void visit(float u0, float v0, float u1, float v1, F&& f) const {
        if (start_.empty())
            return;
        const auto at = [](float u) { return std::clamp(static_cast<int>(std::floor(u * kCells)), 0, kCells - 1); };
        const int cx0 = at(u0), cx1 = at(u1), cy0 = at(v0), cy1 = at(v1);
        for (int cy = cy0; cy <= cy1; ++cy)
            for (int cx = cx0; cx <= cx1; ++cx) {
                const auto c = static_cast<std::size_t>(cy * kCells + cx);
                for (std::uint32_t i = start_[c]; i < start_[c + 1]; ++i)
                    f(ids_[i]);
            }
    }

    float minX = 0.0f, minY = 0.0f, spanX = 1.0f, spanY = 1.0f;

  private:
    static std::uint32_t cell(float u, float v) {
        const int cx = std::clamp(static_cast<int>(std::floor(u * kCells)), 0, kCells - 1);
        const int cy = std::clamp(static_cast<int>(std::floor(v * kCells)), 0, kCells - 1);
        return static_cast<std::uint32_t>(cy * kCells + cx);
    }

    std::uint64_t revision_ = 0;
    bool built_ = false;
    std::vector<std::uint32_t> start_;
    std::vector<SoundId> ids_;
};

constexpr float kInset = 14.0f;     // design pixels between the plot's edge and the outermost sounds
constexpr float kPickRadius = 9.0f; // how near the pointer must come to a sound
constexpr float kCardW = 236.0f;

enum MenuItem { wholeMap = 1, stop, chooseFolder, rescan };

class SoundMap final : public visage::Frame, public Live {
  public:
    SoundMap(Context& ctx, MapHooks hooks) : ctx_(ctx), hooks_(std::move(hooks)) {
        setName("Sound map");
        setAcceptsKeystrokes(true);
        ctx_.live.push_back(this);
    }
    ~SoundMap() override { std::erase(ctx_.live, static_cast<Live*>(this)); }

    void tick() override {
        if (!isDrawing())
            return;
        // A pin made anywhere (the list, a pad's Show in Map, the keys) is revealed once; a pan afterwards is the
        // player's own.
        if (const SoundId pinned = ctx_.model.pinned(); pinned != revealed_) {
            revealed_ = pinned;
            reveal(pinned);
        }
        const auto key = drawKey();
        const bool moving = ctx_.model.listening() != kNoSound || ctx_.model.visuals().sounding;
        if (key != drawn_ || moving)
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        drawn_ = drawKey();
        const auto& t = ctx_.theme;
        const auto& map = ctx_.model.map();
        buckets_.build(map);
        const MapFrame f = mapFrame();

        drawLattice(canvas, f);
        if (map.sounds.empty()) {
            drawEmpty(canvas);
            drawFocus(canvas);
            return;
        }

        const auto shown = ctx_.model.shown();
        const SoundId pinned = ctx_.model.pinned();
        const auto near = pinned != kNoSound ? ctx_.model.nearby() : std::vector<Neighbour>{};
        std::vector<std::uint8_t> isNear(map.sounds.size(), 0);
        for (const auto& n : near)
            if (n.sound < isNear.size())
                isNear[n.sound] = 1;

        const float r = dotRadius(f);
        const float cull = px(24.0f);
        const auto visible = [&](visage::Point p) {
            return p.x > -cull && p.y > -cull && p.x < width() + cull && p.y < height() + cull;
        };

        // What the search and the filters hide: faint, so the shape of the whole library stays.
        canvas.setColor(t.inkA(0.075f));
        for (std::size_t i = 0; i < map.sounds.size(); ++i) {
            if (i < shown.size() && shown[i] != 0)
                continue;
            const auto p = f.toScreen(map.sounds[i].x, map.sounds[i].y);
            if (visible(p))
                canvas.circle(p.x - r * 0.6f, p.y - r * 0.6f, r * 1.2f);
        }

        // The pinned sound's kin, joined to it.
        visage::Point pin{};
        const bool hasPin = pinned < map.sounds.size();
        if (hasPin) {
            pin = f.toScreen(map.sounds[pinned].x, map.sounds[pinned].y);
            const float th = std::max(1.0f, px(1.0f));
            for (std::size_t k = 0; k < near.size(); ++k) {
                const auto* s = ctx_.model.sound(near[k].sound);
                if (s == nullptr)
                    continue;
                const auto q = f.toScreen(s->x, s->y);
                const float fade =
                    1.0f - 0.6f * static_cast<float>(k) / static_cast<float>(std::max<std::size_t>(near.size(), 1));
                canvas.setColor(t.inkA(0.22f * fade));
                canvas.segment(pin.x, pin.y, q.x, q.y, th, true);
            }
        }

        // Every sound shown, in its family's colour. With a sound pinned the rest step back; with a family under the
        // pointer in the legend, the others do.
        const int lit = ctx_.hoveredFamily;
        for (std::size_t i = 0; i < map.sounds.size(); ++i) {
            if (i >= shown.size() || shown[i] == 0)
                continue;
            const auto& s = map.sounds[i];
            const auto p = f.toScreen(s.x, s.y);
            if (!visible(p))
                continue;
            float alpha = 0.92f;
            if (hasPin && isNear[i] == 0 && static_cast<SoundId>(i) != pinned)
                alpha = 0.5f;
            if (lit >= 0 && s.family != lit)
                alpha = 0.14f;
            canvas.setColor(familyColour(s.family, alpha));
            const float rr = isNear[i] != 0 ? r * 1.25f : r;
            if (map.offline(static_cast<SoundId>(i)))
                drawCross(canvas, p.x, p.y, rr, std::max(px(1.0f), 1.0f), familyColour(s.family, alpha * .52f));
            else
                canvas.circle(p.x - rr, p.y - rr, rr * 2.0f);
        }

        if (hasPin) {
            const float ring = r + px(5.5f);
            canvas.setColor(t.ink);
            canvas.ring(pin.x - ring, pin.y - ring, ring * 2.0f, std::max(1.0f, px(1.5f)));
            canvas.setColor(familyColour(map.sounds[pinned].family));
            if (map.offline(pinned))
                drawCross(canvas, pin.x, pin.y, r * 1.5f, px(1.5f), t.alert);
            else
                canvas.circle(pin.x - r * 1.5f, pin.y - r * 1.5f, r * 3.0f);
        }

        drawListening(canvas, f, r);
        drawKit(canvas, f, r);

        if (hovered_ < map.sounds.size() && ctx_.carried == kNoSound) {
            const auto p = f.toScreen(map.sounds[hovered_].x, map.sounds[hovered_].y);
            const float hr = r * 1.9f;
            canvas.setColor(familyColour(map.sounds[hovered_].family));
            if (map.offline(hovered_))
                drawCross(canvas, p.x, p.y, hr, px(1.5f), t.alert);
            else
                canvas.circle(p.x - hr, p.y - hr, hr * 2.0f);
            canvas.setColor(t.ink);
            canvas.ring(p.x - hr - px(2.0f), p.y - hr - px(2.0f), (hr + px(2.0f)) * 2.0f, std::max(1.0f, px(1.0f)));
            drawCard(canvas, p);
        }
        drawFocus(canvas);
    }

    void mouseMove(const visage::MouseEvent& e) override { setHovered(soundAt(e.position)); }
    void mouseExit(const visage::MouseEvent&) override { setHovered(kNoSound); }

    void mouseDown(const visage::MouseEvent& e) override {
        if (pressed_ != kNoSound || panning_) // a second button while one carries or pans
            return;
        pressed_ = soundAt(e.position);
        press_ = e.position;
        moved_ = false;
        if (e.shouldTriggerPopup()) {
            panning_ = false;
            openMenu(pressed_, e.position);
            pressed_ = kNoSound;
            return;
        }
        panning_ = pressed_ == kNoSound;
        button_ = e.button_id;
        viewAtPress_ = ctx_.model.mapView();
        if (panning_ && e.repeatClickCount() >= 2) {
            ctx_.model.setMapView({});
            panning_ = false;
        }
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        const float dx = e.position.x - press_.x, dy = e.position.y - press_.y;
        if (std::hypot(dx, dy) > px(4.0f))
            moved_ = true;
        if (panning_) {
            if (!moved_)
                return;
            const MapFrame f = mapFrame();
            MapView v = viewAtPress_;
            v.x -= dx / (f.plotW * v.zoom);
            v.y -= dy / (f.plotH * v.zoom);
            ctx_.model.setMapView(heldView(v));
            return;
        }
        if (pressed_ == kNoSound || !moved_)
            return;
        ctx_.carried = pressed_;
        ctx_.carryAt = e.windowPosition();
        if (const auto* top = topParentFrame(); top != nullptr) {
            const auto w = e.windowPosition();
            if (w.x < 0.0f || w.y < 0.0f || w.x > top->width() || w.y > top->height()) {
                const SoundId out = pressed_;
                endCarry();
                pressed_ = kNoSound;
#if defined(__linux__)
                hba::ui::releasePointerForFileDrag(*this, e); // Visage's X11 grab would keep the drag from starting
#endif
                ctx_.model.dragSoundOut(out);
                return;
            }
        }
        ctx_.carriedOver = hooks_.padAt ? hooks_.padAt(e.windowPosition()) : -1;
        setHovered(kNoSound);
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if ((pressed_ == kNoSound && !panning_) || (e.button_id != button_ && !e.isCancelled()))
            return;
        const SoundId pressed = pressed_;
        const bool carried = ctx_.carried != kNoSound;
        const int over = ctx_.carriedOver;
        endCarry();
        pressed_ = kNoSound;
        panning_ = false;
        if (e.isCancelled() || pressed == kNoSound)
            return;
        if (carried) {
            if (over >= 0 && hooks_.drop)
                hooks_.drop(over, pressed);
            return;
        }
        if (!moved_)
            click(pressed);
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        const bool precise = e.precise_wheel_delta_y != e.wheel_delta_y;
        const float notches = precise ? e.precise_wheel_delta_y * 4.0f : e.wheel_delta_y;
        if (notches == 0.0f || ctx_.model.map().sounds.empty())
            return false;
        const MapFrame f = mapFrame();
        const auto under = f.toUnit(e.position);
        MapView v = ctx_.model.mapView();
        const float zoom = std::clamp(v.zoom * std::exp2(notches * 0.25f), 1.0f, kMaxZoom);
        // The point under the pointer stays under it.
        v.x = under.x - (under.x - v.x) * v.zoom / zoom;
        v.y = under.y - (under.y - v.y) * v.zoom / zoom;
        v.zoom = zoom;
        ctx_.model.setMapView(heldView(v));
        return true;
    }

    // The arrows pin the nearest shown sound that way and play it, Return puts the pinned sound on the pad, Escape
    // stops a sound playing; S stars the pinned sound.
    bool keyPress(const visage::KeyEvent& key) override {
        using visage::KeyCode;
        const auto code = key.keyCode();
        if (code == KeyCode::Left || code == KeyCode::Right || code == KeyCode::Up || code == KeyCode::Down ||
            code == KeyCode::Return)
            focusCue_.keyboardUsed();
        switch (code) {
        case KeyCode::Left:
            return step(-1.0f, 0.0f);
        case KeyCode::Right:
            return step(1.0f, 0.0f);
        case KeyCode::Up:
            return step(0.0f, -1.0f);
        case KeyCode::Down:
            return step(0.0f, 1.0f);
        case KeyCode::Return: {
            const SoundId p = ctx_.model.pinned();
            if (p == kNoSound)
                return false;
            if (ctx_.model.assign(ctx_.pad, p))
                ctx_.audition(ctx_.pad);
            return true;
        }
        case KeyCode::Escape:
            if (ctx_.model.listening() == kNoSound)
                return false;
            ctx_.model.stopListening();
            return true;
        case KeyCode::S: { // the pinned sound, once the keys are in use here: after a click alone a letter is the
                           // host's
            const SoundId p = ctx_.model.pinned();
            if (focusCue_.byClick || key.isMainModifier() || key.isRepeat() || p == kNoSound)
                return false;
            ctx_.model.star(p, !ctx_.model.starred(p));
            return true;
        }
        default:
            return false;
        }
    }
    void focusChanged(bool focused, bool clicked) override {
        focusCue_.changed(focused, clicked);
        redraw();
    }

  private:
    float px(float v) const { return ctx_.px(v); }

    void drawFocus(visage::Canvas& canvas) const {
        if (focusCue_.visible)
            hba::ui::drawKeyboardFocus(canvas, *this, ctx_.scale);
    }

    MapFrame mapFrame() const {
        MapFrame f;
        f.minX = buckets_.minX;
        f.minY = buckets_.minY;
        f.spanX = buckets_.spanX;
        f.spanY = buckets_.spanY;
        f.plotX = px(kInset);
        f.plotY = px(kInset);
        f.plotW = std::max(1.0f, width() - 2.0f * px(kInset));
        f.plotH = std::max(1.0f, height() - 2.0f * px(kInset));
        f.view = heldView(ctx_.model.mapView());
        return f;
    }

    float dotRadius(const MapFrame& f) const {
        const float grow = 1.0f + 0.32f * std::log2(f.view.zoom);
        return px(2.5f) * std::min(grow, 2.4f);
    }

    std::uint64_t drawKey() const {
        const auto& m = ctx_.model;
        Key k;
        const auto& b = m.browse();
        k(m.map().revision)(m.map().sounds.size())(b.query)(b.families)(b.starredOnly)(b.match)(m.starredCount());
        k(m.results().size())(m.browseRevision())(m.pinned())(m.listening())(m.peaksRevision())(
            hovered_)(ctx_.hoveredFamily)(ctx_.carried);
        const auto v = m.mapView();
        k(v.zoom)(v.x)(v.y)(ctx_.pad)(ctx_.focus)(width())(height())(ctx_.scale)(focusCue_.visible);
        for (int p = 0; p < kPadCount; ++p)
            k(m.padSound(p).sound);
        const auto scan = m.scan();
        k(scan.scanning)(std::round(scan.done * 200.0f));
        return k.value();
    }

    SoundId soundAt(visage::Point p) {
        const auto& map = ctx_.model.map();
        buckets_.build(map);
        if (map.sounds.empty())
            return kNoSound;
        const MapFrame f = mapFrame();
        const float radius = std::max(px(kPickRadius), dotRadius(f) * 2.0f);
        const auto a = f.toUnit({p.x - radius, p.y - radius}), b = f.toUnit({p.x + radius, p.y + radius});
        const auto shown = ctx_.model.shown();
        SoundId best = kNoSound;
        float bestD = radius * radius;
        buckets_.visit(a.x, a.y, b.x, b.y, [&](SoundId id) {
            if (id >= shown.size() || shown[id] == 0)
                return;
            const auto q = f.toScreen(map.sounds[id].x, map.sounds[id].y);
            const float d = (q.x - p.x) * (q.x - p.x) + (q.y - p.y) * (q.y - p.y);
            if (d < bestD) {
                bestD = d;
                best = id;
            }
        });
        return best;
    }

    void setHovered(SoundId id) {
        if (id == hovered_)
            return;
        hovered_ = id;
        ctx_.hovered = id;
        redraw();
    }

    void click(SoundId id) {
        if (ctx_.fillsPad()) {
            ctx_.model.pin(id, false);
            if (ctx_.model.assign(ctx_.pad, id))
                ctx_.audition(ctx_.pad);
            return;
        }
        ctx_.model.pin(id, true);
    }

    void endCarry() {
        ctx_.carried = kNoSound;
        ctx_.carriedOver = -1;
    }

    // The arrow keys walk the map: to the nearest shown sound that way from the pinned one, pinned and played. The
    // view follows when it leaves the plot.
    bool step(float dx, float dy) {
        const auto& map = ctx_.model.map();
        if (map.sounds.empty())
            return false;
        const MapFrame f = mapFrame();
        const SoundId from = ctx_.model.pinned();
        const visage::Point o = from < map.sounds.size() ? f.toScreen(map.sounds[from].x, map.sounds[from].y)
                                                         : visage::Point{width() * 0.5f, height() * 0.5f};
        const auto shown = ctx_.model.shown();
        SoundId best = kNoSound;
        float bestScore = 0.0f;
        for (std::size_t i = 0; i < map.sounds.size(); ++i) {
            if (i >= shown.size() || shown[i] == 0 || static_cast<SoundId>(i) == from)
                continue;
            const auto q = f.toScreen(map.sounds[i].x, map.sounds[i].y);
            const float vx = q.x - o.x, vy = q.y - o.y, d = std::hypot(vx, vy);
            if (!(d > 0.0f))
                continue;
            const float along = (vx * dx + vy * dy) / d; // the cosine of its angle from the direction
            if (along < 0.5f)
                continue;
            const float score = d * (1.0f + 2.0f * (1.0f - along));
            if (best == kNoSound || score < bestScore) {
                best = static_cast<SoundId>(i);
                bestScore = score;
            }
        }
        if (best == kNoSound)
            return true;
        ctx_.model.pin(best, true);
        reveal(best);
        return true;
    }

    // A sound outside the view comes into it, centred, at the zoom the player chose.
    void reveal(SoundId sound) {
        const auto& map = ctx_.model.map();
        if (sound >= map.sounds.size())
            return;
        buckets_.build(map);
        const MapFrame f = mapFrame();
        const auto q = f.toScreen(map.sounds[sound].x, map.sounds[sound].y);
        if (q.x >= f.plotX && q.y >= f.plotY && q.x <= f.plotX + f.plotW && q.y <= f.plotY + f.plotH)
            return;
        MapView v = f.view;
        v.x = buckets_.unitX(map.sounds[sound].x);
        v.y = buckets_.unitY(map.sounds[sound].y);
        ctx_.model.setMapView(heldView(v));
    }

    void openMenu(SoundId id, visage::Point at) {
        if (id != kNoSound) {
            showSoundMenu(ctx_, id, *this, at);
            return;
        }
        auto& m = ctx_.model;
        visage::PopupMenu menu;
        menu.addOption(MenuItem::wholeMap, "Show Whole Map").enable(m.mapView() != MapView{});
        menu.addOption(MenuItem::stop, "Stop Listening").enable(m.listening() != kNoSound);
        menu.addOption(MenuItem::chooseFolder, "Map a Folder\u2026");
        menu.addOption(MenuItem::rescan, "Map Again").enable(!m.map().sounds.empty());
        menu.onSelection() = [this](int item) {
            auto& model = ctx_.model;
            switch (item) {
            case MenuItem::wholeMap:
                model.setMapView({});
                break;
            case MenuItem::stop:
                model.stopListening();
                break;
            case MenuItem::chooseFolder:
                model.chooseFolder();
                break;
            case MenuItem::rescan:
                model.rescan();
                break;
            default:
                break;
            }
        };
        ctx_.showMenu(menu, *this, at);
    }

    // A quiet lattice so a zoomed view shows where it moved: lines every eighth of the whole map.
    void drawLattice(visage::Canvas& canvas, const MapFrame& f) const {
        const float th = std::max(1.0f, px(1.0f));
        const unsigned line = ctx_.theme.inkA(0.035f);
        for (int i = 1; i < 8; ++i) {
            const float u = static_cast<float>(i) / 8.0f;
            const auto p = f.toScreen(f.minX + u * f.spanX, f.minY + u * f.spanY);
            if (p.x > 0.0f && p.x < width())
                vline(canvas, std::round(p.x), 0.0f, height(), th, line);
            if (p.y > 0.0f && p.y < height())
                hline(canvas, 0.0f, std::round(p.y), width(), th, line);
        }
    }

    void drawEmpty(visage::Canvas& canvas) const {
        const auto scan = ctx_.model.scan();
        const float cy = height() * 0.5f;
        text(canvas, ctx_, scan.scanning ? "Mapping your sounds" : "No sounds mapped yet", 0.0f, cy - px(24.0f),
             width(), px(22.0f), 15.0f, 0.9f, Weight::medium, visage::Font::kCenter);
        const std::string sub = scan.scanning
                                    ? scan.stage + "  " + std::to_string(std::lround(scan.done * 100.0f)) + "%"
                                    : "Choose a folder: every sound in it is heard and placed by how it sounds.";
        text(canvas, ctx_, sub, 0.0f, cy + px(2.0f), width(), px(18.0f), 11.5f, 0.5f, Weight::regular,
             visage::Font::kCenter);
    }

    void drawListening(visage::Canvas& canvas, const MapFrame& f, float r) const {
        const auto* s = ctx_.model.sound(ctx_.model.listening());
        if (s == nullptr)
            return;
        const auto p = f.toScreen(s->x, s->y);
        for (int k = 0; k < 2; ++k) {
            const float phase = static_cast<float>(std::fmod(ctx_.now * 1.25 + 0.5 * k, 1.0));
            const float rr = r * 1.5f + px(18.0f) * phase;
            canvas.setColor(familyColour(s->family, 0.55f * (1.0f - phase)));
            canvas.ring(p.x - rr, p.y - rr, rr * 2.0f, std::max(1.0f, px(1.2f)));
        }
    }

    // The kit on the map: each pad's sound carries its number, lit while the pad sounds.
    void drawKit(visage::Canvas& canvas, const MapFrame& f, float r) const {
        const auto& t = ctx_.theme;
        const auto& v = ctx_.model.visuals();
        std::array<visage::Point, kPadCount> placed{};
        for (int p = 0; p < kPadCount; ++p) {
            const PadSound ps = ctx_.model.padSound(p);
            const auto* s = ctx_.model.sound(ps.sound);
            if (s == nullptr) {
                placed[static_cast<std::size_t>(p)] = {-1.0e6f, -1.0e6f};
                continue;
            }
            auto q = f.toScreen(s->x, s->y);
            const float badge = px(8.0f);
            visage::Point at{q.x + r + badge * 0.55f, q.y - r - badge * 0.55f};
            for (int o = 0; o < p; ++o) // two pads on one sound: step the second badge along
                if (std::hypot(placed[static_cast<std::size_t>(o)].x - at.x,
                               placed[static_cast<std::size_t>(o)].y - at.y) < badge * 1.6f)
                    at.x += badge * 2.1f;
            placed[static_cast<std::size_t>(p)] = at;
            const float level = std::clamp(v.padLevel[static_cast<std::size_t>(p)], 0.0f, 1.0f);
            if (level > 0.01f) {
                const float glow = r * 2.0f + px(10.0f) * level;
                canvas.setColor(familyColour(s->family, 0.35f * level));
                canvas.circle(q.x - glow, q.y - glow, glow * 2.0f);
            }
            const bool selected = p == ctx_.pad && ctx_.focus == Focus::pad;
            canvas.setColor(t.bgA(0.92f));
            canvas.circle(at.x - badge, at.y - badge, badge * 2.0f);
            canvas.setColor(selected ? t.accent : t.inkA(0.55f + 0.45f * level));
            canvas.ring(at.x - badge, at.y - badge, badge * 2.0f, std::max(1.0f, px(1.0f)));
            tabular(canvas, ctx_, std::to_string(p + 1), at.x - badge, at.y - badge, badge * 2.0f, 9.0f,
                    selected ? 1.0f : 0.85f, Weight::semibold, visage::Font::kCenter, badge * 2.0f,
                    selected ? t.accent : hba::kit::kInk);
        }
    }

    void drawCard(visage::Canvas& canvas, visage::Point at) const {
        const float w = px(kCardW), h = soundCardHeight(ctx_), gap = px(14.0f);
        float x = at.x + gap, y = at.y + gap * 0.6f;
        if (x + w > width() - px(4.0f))
            x = at.x - gap - w;
        if (y + h > height() - px(4.0f))
            y = at.y - gap * 0.6f - h;
        x = std::clamp(x, px(4.0f), std::max(px(4.0f), width() - w - px(4.0f)));
        y = std::clamp(y, px(4.0f), std::max(px(4.0f), height() - h - px(4.0f)));
        drawSoundCard(canvas, ctx_, hovered_, x, y, w);
    }

    Context& ctx_;
    MapHooks hooks_;
    Buckets buckets_;
    hba::ui::FocusVisibility focusCue_;
    std::uint64_t drawn_ = 0;
    SoundId hovered_ = kNoSound, pressed_ = kNoSound;
    visage::Point press_{};
    MapView viewAtPress_{};
    SoundId revealed_ = kNoSound;
    visage::MouseButton button_ = visage::kMouseButtonNone;
    bool panning_ = false, moved_ = false;
};

// The families as a list beside the map: each one's dot, name and how many the search lets through. A click hides
// or shows it, Alt-click shows it alone; All shows every family, Starred only the starred.
class FamilyLegend final : public visage::Frame, public Live {
  public:
    static constexpr float kRowH = 19.0f;
    static constexpr int kAll = -1, kStarred = kFamilyCount;

    explicit FamilyLegend(Context& ctx) : ctx_(ctx) {
        setName("Families");
        ctx_.live.push_back(this);
    }
    ~FamilyLegend() override { std::erase(ctx_.live, static_cast<Live*>(this)); }

    void tick() override {
        if (isDrawing() && drawKey() != drawn_)
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        drawn_ = drawKey();
        const auto& t = ctx_.theme;
        const auto& b = ctx_.model.browse();
        const auto counts = ctx_.model.familyCounts();
        int total = 0;
        for (const int c : counts)
            total += c;
        const float rowH = px(kRowH), countW = px(36.0f);
        const float textX = px(16.0f);
        for (int row = 0; row < rows(); ++row) {
            const int which = row - 1;
            const float y = rowY(row);
            const bool hot = which == hot_;
            if (hot) {
                canvas.setColor(t.inkA(0.045f));
                canvas.roundedRectangle(0.0f, y, width(), rowH, px(3.0f));
            }
            std::string name;
            int count = 0;
            bool on = true;
            if (which == kAll) {
                name = "All";
                count = total;
                on = b.families == kAllFamilies && !b.starredOnly;
            } else if (which == kStarred) {
                name = "Starred";
                count = ctx_.model.starredCount();
                on = b.starredOnly;
            } else {
                name = std::string(kFamilyNames[static_cast<std::size_t>(which)]);
                count = counts[static_cast<std::size_t>(which)];
                on = (b.families & familyBit(which)) != 0;
            }
            const float cy = y + rowH * 0.5f, dot = px(3.4f);
            if (which >= 0 && which < kFamilyCount) {
                const unsigned colour = familyColour(which, on ? 1.0f : 0.5f);
                canvas.setColor(colour);
                if (on)
                    canvas.circle(px(4.0f), cy - dot, dot * 2.0f);
                else
                    canvas.ring(px(4.0f), cy - dot, dot * 2.0f, std::max(1.0f, px(1.0f)));
            } else if (which == kStarred) {
                drawStar(canvas, px(4.0f) + dot, cy, dot * 1.25f, on ? t.accent : t.inkA(0.45f));
            }
            const float alpha = on ? (hot ? 1.0f : 0.86f) : (hot ? 0.6f : 0.36f);
            text(canvas, ctx_, name, textX, y, width() - textX - countW, rowH, 11.0f, alpha,
                 which == kAll ? Weight::medium : Weight::regular);
            tabular(canvas, ctx_, std::to_string(count), width() - countW, y, rowH, 10.0f, alpha * 0.7f,
                    Weight::regular, visage::Font::kRight, countW - px(4.0f));
            if (which == kAll)
                hline(canvas, 0.0f, y + rowH + px(3.0f), width(), std::max(1.0f, px(1.0f)), t.inkA(0.07f));
            if (which == kStarred - 1)
                hline(canvas, 0.0f, y + rowH + px(3.0f), width(), std::max(1.0f, px(1.0f)), t.inkA(0.07f));
        }
    }

    void mouseMove(const visage::MouseEvent& e) override { setHot(rowAt(e.position.y)); }
    void mouseExit(const visage::MouseEvent&) override { setHot(kNone); }

    void mouseDown(const visage::MouseEvent& e) override {
        const int which = rowAt(e.position.y);
        if (which == kNone)
            return;
        BrowseState b = ctx_.model.browse();
        if (which == kAll) {
            b.families = kAllFamilies;
            b.starredOnly = false;
        } else if (which == kStarred) {
            b.starredOnly = !b.starredOnly;
        } else if (e.isAltDown() || b.families == kAllFamilies) {
            // From all of them, or with Alt: this family alone (Alt again on it alone shows them all).
            b.families = (e.isAltDown() && b.families == familyBit(which)) ? kAllFamilies : familyBit(which);
        } else {
            b.families ^= familyBit(which);
            if (b.families == 0)
                b.families = kAllFamilies;
        }
        ctx_.model.setBrowse(b);
    }

  private:
    static constexpr int kNone = -2;
    float px(float v) const { return ctx_.px(v); }
    static int rows() { return kFamilyCount + 2; }
    float rowY(int row) const {
        float y = static_cast<float>(row) * px(kRowH);
        if (row >= 1)
            y += px(7.0f);
        if (row >= rows() - 1)
            y += px(7.0f);
        return y;
    }
    int rowAt(float y) const {
        for (int row = 0; row < rows(); ++row)
            if (y >= rowY(row) && y < rowY(row) + px(kRowH))
                return row - 1;
        return kNone;
    }
    void setHot(int which) {
        if (which == hot_)
            return;
        hot_ = which;
        ctx_.hoveredFamily = which >= 0 && which < kFamilyCount ? which : -1;
        redraw();
    }
    std::uint64_t drawKey() const {
        Key k;
        const auto& b = ctx_.model.browse();
        k(b.families)(b.starredOnly)(b.query)(ctx_.model.starredCount())(ctx_.model.map().revision)(hot_);
        k(ctx_.model.results().size())(ctx_.model.browseRevision())(width())(ctx_.scale);
        return k.value();
    }
    static void drawStar(visage::Canvas& canvas, float cx, float cy, float r, unsigned colour) {
        visage::Path star;
        for (int i = 0; i < 10; ++i) {
            const float a = std::numbers::pi_v<float> * (static_cast<float>(i) / 5.0f - 0.5f);
            const float rr = i % 2 == 0 ? r : r * 0.45f;
            const float x = cx + rr * std::cos(a), y = cy + rr * std::sin(a);
            if (i == 0)
                star.moveTo(x, y);
            else
                star.lineTo(x, y);
        }
        star.close();
        canvas.setColor(colour);
        canvas.fill(star);
    }

    Context& ctx_;
    std::uint64_t drawn_ = 0;
    int hot_ = kNone;
};

} // namespace

std::unique_ptr<visage::Frame> makeSoundMap(Context& context, MapHooks hooks) {
    return std::make_unique<SoundMap>(context, std::move(hooks));
}

std::unique_ptr<visage::Frame> makeFamilyLegend(Context& context) { return std::make_unique<FamilyLegend>(context); }

} // namespace kd::ui
