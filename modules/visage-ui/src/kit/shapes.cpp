// SPDX-License-Identifier: GPL-3.0-or-later
// The shapes a modulator can play: the factory banks and the player's own, browsed over the page, stepped
// through from the strip under the values, saved, renamed, starred and deleted. The player's shapes and
// favourites live in the user library (one file per product), read fresh whenever they are shown, so two
// instances never overwrite each other's additions.
#include <hba/kit/anim.h>
#include <hba/kit/motion.h>
#include <hba/kit/page.h>
#include <hba/kit/text.h>

#include <hba/dsp/curve.h>
#include <hba/dsp/lane_math.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hba::kit {

namespace {

using hba::dsp::Curve;

// A shape drawn small: the cycle across, -1..1 up, `pad` inside the box. `phase` (0..1) draws a playhead.
void drawThumb(visage::Canvas& canvas, const Context& ctx, const Curve& curve, float x, float y, float w, float h,
               unsigned argb, float stroke, float pad, float phase = -1.0f) {
    visage::Path path;
    constexpr int kSamples = 72;
    for (int k = 0; k <= kSamples; ++k) {
        const float ph = static_cast<float>(k) / static_cast<float>(kSamples);
        const float v = hba::dsp::evaluate(curve, static_cast<double>(std::min(ph, 0.9999f)));
        const float px_ = x + pad + (w - 2.0f * pad) * ph;
        const float py_ = y + h * 0.5f - std::clamp(v, -1.0f, 1.0f) * (h * 0.5f - pad);
        if (k == 0)
            path.moveTo(px_, py_);
        else
            path.lineTo(px_, py_);
    }
    canvas.setColor(argb);
    canvas.stroke(path, 0.0f, 0.0f, x + w + 4.0f, y + h + 4.0f, stroke);
    if (phase >= 0.0f) {
        const float px_ = x + pad + (w - 2.0f * pad) * std::clamp(phase, 0.0f, 1.0f);
        vline(canvas, px_, y + ctx.px(2.0f), h - ctx.px(4.0f), std::max(1.0f, ctx.px(1.0f)), ctx.theme.accent);
    }
}

// A star outline or a filled star, centred at (cx, cy).
void drawStar(visage::Canvas& canvas, float cx, float cy, float r, unsigned argb, bool filled, float stroke) {
    visage::Path path;
    for (int k = 0; k < 10; ++k) {
        const float a = -1.5707963f + static_cast<float>(k) * 0.62831853f;
        const float rr = k % 2 == 0 ? r : r * 0.45f;
        const float px_ = cx + rr * std::cos(a), py_ = cy + rr * std::sin(a);
        if (k == 0)
            path.moveTo(px_, py_);
        else
            path.lineTo(px_, py_);
    }
    path.close();
    canvas.setColor(argb);
    if (filled)
        canvas.fill(path, 0.0f, 0.0f, cx + r + 2.0f, cy + r + 2.0f);
    else
        canvas.stroke(path, 0.0f, 0.0f, cx + r + 2.0f, cy + r + 2.0f, stroke);
}

// "4 bars", "1 bar", "2 beats": a shape's length in words.
std::string lengthWords(double quarters) {
    if (!(quarters > 0.0))
        return {};
    char buf[32];
    if (std::abs(quarters / 4.0 - std::round(quarters / 4.0)) < 1.0e-9) {
        const int bars = static_cast<int>(std::lround(quarters / 4.0));
        std::snprintf(buf, sizeof buf, "%d bar%s", bars, bars == 1 ? "" : "s");
    } else {
        std::snprintf(buf, sizeof buf, "%g beats", quarters);
    }
    return buf;
}

// What a modulator's strip and browser share: the library as last read, the bank in view, a passing note.
class ShapeState {
  public:
    ShapeState(Context& ctx, int lane) : ctx_(ctx), lane_(lane) {}

    int lane() const { return lane_; }
    int bank = 0; // the bank the browser shows and the strip steps through

    static int factoryCount() { return static_cast<int>(factoryBanks().size()); }
    int favouritesBank() const { return factoryCount(); }
    int userBank() const { return factoryCount() + 1; }
    int bankCount() const { return factoryCount() + 2; }

    void refresh() { library_ = ctx_.model.shapeLibrary(); }
    const ShapeLibrary& library() const { return library_; }

    std::string bankName(int b) const {
        if (b < factoryCount())
            return std::string(factoryBanks()[static_cast<std::size_t>(b)].name);
        return b == favouritesBank() ? std::string("Favourites") : std::string(kUserBank);
    }

    int bankSize(int b) const {
        if (b < factoryCount())
            return static_cast<int>(factoryBanks()[static_cast<std::size_t>(b)].shapes.size());
        if (b == userBank())
            return static_cast<int>(library_.shapes.size());
        return static_cast<int>(favourites().size());
    }

    // The shape at `i` of bank `b`, with its key; empty if there is none (a favourite since deleted).
    struct Entry {
        const Shape* shape = nullptr;
        std::string key;
        bool user = false;
    };
    Entry at(int b, int i) const {
        if (b < factoryCount()) {
            const auto& bk = factoryBanks()[static_cast<std::size_t>(b)];
            if (i < 0 || i >= static_cast<int>(bk.shapes.size()))
                return {};
            const auto& s = bk.shapes[static_cast<std::size_t>(i)];
            return {&s, shapeKey(bk.name, s.name), false};
        }
        if (b == userBank()) {
            if (i < 0 || i >= static_cast<int>(library_.shapes.size()))
                return {};
            const auto& s = library_.shapes[static_cast<std::size_t>(i)];
            return {&s, shapeKey(kUserBank, s.name), true};
        }
        const auto favs = favourites();
        if (i < 0 || i >= static_cast<int>(favs.size()))
            return {};
        return favs[static_cast<std::size_t>(i)];
    }

    // The favourites that still name a shape, in the order they were starred.
    std::vector<Entry> favourites() const {
        std::vector<Entry> out;
        for (const auto& key : library_.favourites) {
            const auto slash = key.find('/');
            if (slash == std::string::npos)
                continue;
            const std::string_view bankName = std::string_view(key).substr(0, slash);
            const std::string_view name = std::string_view(key).substr(slash + 1);
            if (bankName == kUserBank) {
                for (const auto& s : library_.shapes) {
                    if (s.name == name) {
                        out.push_back({&s, key, true});
                        break;
                    }
                }
                continue;
            }
            for (const auto& bk : factoryBanks()) {
                if (bk.name != bankName)
                    continue;
                for (const auto& s : bk.shapes) {
                    if (s.name == name) {
                        out.push_back({&s, key, false});
                        break;
                    }
                }
            }
        }
        return out;
    }

    bool isFavourite(const std::string& key) const {
        return std::find(library_.favourites.begin(), library_.favourites.end(), key) != library_.favourites.end();
    }

    // Stars or unstars a shape, on the latest library.
    void toggleFavourite(const std::string& key) {
        auto lib = ctx_.model.shapeLibrary();
        const auto it = std::find(lib.favourites.begin(), lib.favourites.end(), key);
        if (it == lib.favourites.end())
            lib.favourites.push_back(key);
        else
            lib.favourites.erase(it);
        store(std::move(lib), "COULD NOT KEEP FAVOURITES");
    }

    bool store(ShapeLibrary lib, const char* failure = "COULD NOT SAVE SHAPES") {
        if (!ctx_.model.setShapeLibrary(lib)) {
            say(failure);
            refresh();
            return false;
        }
        library_ = std::move(lib);
        return true;
    }

    // Where the shape the modulator plays sits: in the bank in view if it is there, else the first bank that
    // has it. Empty while it plays a built-in wave, or a curve that is no shape on the shelves.
    struct Found {
        int bank = -1;
        int index = -1;
    };
    std::optional<Found> playing() const {
        auto& m = ctx_.model;
        if (!m.curvePlayed(lane_))
            return std::nullopt;
        const Curve current = m.curve(lane_);
        const auto search = [&](int b) -> std::optional<Found> {
            for (int i = 0; i < bankSize(b); ++i) {
                const Entry e = at(b, i);
                if (e.shape && e.shape->curve == current)
                    return Found{b, i};
            }
            return std::nullopt;
        };
        if (auto f = search(bank))
            return f;
        for (int b = 0; b < bankCount(); ++b) {
            if (b == bank || b == favouritesBank())
                continue;
            if (auto f = search(b))
                return f;
        }
        return std::nullopt;
    }

    // Plays a shape as one undo step: the curve, the modulator switched to it, and the length it was made for.
    // Nothing changes (and no undo step is left) only when it already plays these points at this length.
    void apply(const Shape& s) {
        auto& m = ctx_.model;
        const bool samePoints = m.curvePlayed(lane_) && m.curve(lane_) == s.curve;
        const bool newLength = s.quarters > 0.0 && !lengthIs(s.quarters);
        if (samePoints && !newLength)
            return;
        if (samePoints) {
            m.beginCurveEdit(); // the length alone, as one undo step
        } else {
            m.setCurveSingleStep(lane_, s.curve);
            m.playCurve(lane_); // joins that step
        }
        if (newLength)
            m.setCurveQuarters(lane_, s.quarters); // and this
    }

    // Whether the modulator's cycle is set to `quarters` (its length times its feel; speed apart).
    bool lengthIs(double quarters) const {
        const auto t = ctx_.model.curveTime(lane_);
        return t && std::abs(t->gridQuarters * hba::dsp::laneFeelFactor(t->feel) - quarters) < 1.0e-9;
    }

    // "Shape 3", or `name` made unique among the player's shapes.
    std::string freshName(std::string name) const {
        const auto taken = [this](const std::string& n) {
            return std::any_of(library_.shapes.begin(), library_.shapes.end(),
                               [&n](const Shape& s) { return s.name == n; });
        };
        if (name.empty()) {
            int next = 1;
            for (const auto& s : library_.shapes) {
                constexpr std::string_view kPrefix = "Shape ";
                if (s.name.rfind(kPrefix, 0) != 0)
                    continue;
                int n = 0;
                const char* first = s.name.data() + kPrefix.size();
                const char* last = s.name.data() + s.name.size();
                if (const auto [end, ec] = std::from_chars(first, last, n); ec == std::errc{} && end == last)
                    next = std::max(next, n + 1);
            }
            return "Shape " + std::to_string(next);
        }
        if (!taken(name))
            return name;
        for (int k = 2;; ++k) {
            const std::string candidate = name + " " + std::to_string(k);
            if (!taken(candidate))
                return candidate;
        }
    }

    // Saves the modulator's curve as one of the player's shapes, with its length. Returns the name, or empty.
    std::string save(std::string name) {
        refresh();
        auto lib = library_;
        const std::string final = freshName(trim(std::move(name)));
        double quarters = 0.0;
        if (const auto t = ctx_.model.curveTime(lane_); t && t->tempo())
            quarters = t->gridQuarters * hba::dsp::laneFeelFactor(t->feel);
        const Curve curve = ctx_.model.curvePlayed(lane_) ? ctx_.model.curve(lane_) : ctx_.model.stockCurve(lane_);
        lib.shapes.push_back({final, curve, quarters});
        if (!store(std::move(lib)))
            return {};
        say("SAVED AS " + upper(final));
        return final;
    }

    bool rename(const std::string& from, std::string to) {
        to = trim(std::move(to));
        if (to.empty() || to == from)
            return false;
        refresh();
        auto lib = library_;
        const auto named = [&lib](const std::string& n, const std::string& except) {
            return std::any_of(lib.shapes.begin(), lib.shapes.end(),
                               [&](const Shape& s) { return s.name == n && s.name != except; });
        };
        if (!named(from, {}))
            return false;
        // Unique among the others: "Wob" taken becomes "Wob 2".
        std::string final = to;
        for (int k = 2; named(final, from); ++k)
            final = to + " " + std::to_string(k);
        for (auto& s : lib.shapes) {
            if (s.name == from)
                s.name = final;
        }
        const std::string oldKey = shapeKey(kUserBank, from), newKey = shapeKey(kUserBank, final);
        for (auto& f : lib.favourites) {
            if (f == oldKey)
                f = newKey;
        }
        return store(std::move(lib));
    }

    bool replace(const std::string& name) {
        refresh();
        auto lib = library_;
        for (auto& s : lib.shapes) {
            if (s.name == name) {
                s.curve = ctx_.model.curvePlayed(lane_) ? ctx_.model.curve(lane_) : ctx_.model.stockCurve(lane_);
                return store(std::move(lib));
            }
        }
        return false;
    }

    bool remove(const std::string& name) {
        refresh();
        auto lib = library_;
        const auto before = lib.shapes.size();
        std::erase_if(lib.shapes, [&name](const Shape& s) { return s.name == name; });
        if (lib.shapes.size() == before)
            return false;
        std::erase(lib.favourites, shapeKey(kUserBank, name));
        return store(std::move(lib));
    }

    void say(std::string note) {
        note_ = std::move(note);
        noteUntil_ = ctx_.now + 2.5;
    }
    // The passing note, while it lasts (each panel draws it, and redraws when it goes).
    std::string note() const { return ctx_.now <= noteUntil_ ? note_ : std::string(); }

    // A key for anything the shelves would draw differently: the curve, whether it plays it (or which built-in
    // wave), the library, the bank in view, the note. Hashed bit for bit.
    std::uint64_t key() const {
        auto& m = ctx_.model;
        std::uint64_t k = 1469598103934665603ULL;
        const auto mix = [&k](const void* p, std::size_t n) {
            const auto* b = static_cast<const unsigned char*>(p);
            for (std::size_t i = 0; i < n; ++i)
                k = (k ^ b[i]) * 1099511628211ULL;
        };
        const auto add = [&mix](auto v) { mix(&v, sizeof v); };
        const auto addText = [&mix, &add](const std::string& t) {
            mix(t.data(), t.size());
            add(t.size());
        };
        const Curve c = m.curve(lane_);
        add(m.curvePlayed(lane_));
        add(c.count);
        for (int i = 0; i < std::clamp(c.count, 0, hba::dsp::kMaxCurvePoints); ++i) {
            const auto& p = c.points[static_cast<std::size_t>(i)];
            add(p.x);
            add(p.y);
            add(p.tension);
            add(static_cast<int>(p.segment));
        }
        if (!m.curvePlayed(lane_))
            addText(m.stockName(lane_));
        add(library_.shapes.size());
        for (const auto& sh : library_.shapes)
            addText(sh.name);
        for (const auto& f : library_.favourites)
            addText(f);
        add(bank);
        addText(note());
        return k;
    }

    static std::string upper(std::string s) {
        for (char& ch : s)
            ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        return s;
    }
    static std::string trim(std::string s) {
        const auto first = s.find_first_not_of(" \t");
        if (first == std::string::npos)
            return {};
        return s.substr(first, s.find_last_not_of(" \t") - first + 1);
    }

  private:
    Context& ctx_;
    int lane_;
    ShapeLibrary library_;
    std::string note_;
    double noteUntil_ = 0.0;
};

// ---------------------------------------------------------------------------------------------------------
// The browser: a page-sized panel over the modulator's page.
class ShapeBrowser final : public Panel {
  public:
    ShapeBrowser(Context& ctx, std::shared_ptr<ShapeState> state, std::function<void()> close)
        : Panel(ctx), state_(std::move(state)), close_(std::move(close)) {
        setName(ctx.model.curveName(state_->lane()) + " shape browser");
    }
    void setClose(std::function<void()> close) { close_ = std::move(close); }

    void tick() override {
        if (!isDrawing()) {
            shown_ = false;
            return;
        }
        if (!shown_) { // another instance or session may have saved shapes since
            shown_ = true;
            state_->refresh();
            if (const auto f = state_->playing())
                state_->bank = f->bank;
            row_.snap(0.0f);
            if (const auto f = state_->playing(); f && f->bank == state_->bank)
                row_.snap(std::clamp(static_cast<float>(f->index / kCols - 1), 0.0f, maxRow()));
            redraw();
        }
        bool moving = row_.step(context_.dt, 0.16f, 0.95f);
        if (scrolling_ && context_.now - lastWheel_ > 0.18) {
            scrolling_ = false;
            row_.target = std::clamp(std::round(row_.target * 2.0f) * 0.5f, 0.0f, maxRow());
        }
        for (auto& g : glow_)
            moving = g.step(context_.dt, 0.05f) || moving;
        const std::uint64_t k = state_->key() ^ static_cast<std::uint64_t>(
                                                    std::llround(context_.model.curvePhase(state_->lane()) * 1.0e6f));
        if (k != drawnKey_) {
            drawnKey_ = k;
            moving = true;
        }
        if (moving)
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        const Theme& t = context_.theme;
        canvas.setColor(t.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
        const float thin = std::max(1.0f, px(0.8f));

        // Left: what this is, the bank in view, and every bank.
        caps(canvas, context_, "SHAPES  \xc2\xb7  " + upper(context_.model.curveName(state_->lane())), px(kLeftX),
             px(24.0f), px(12.0f), 0.5f);
        text(canvas, context_, state_->bankName(state_->bank), px(kLeftX - 1.0f), px(44.0f), px(kLeftW), px(40.0f),
             31.0f, 1.0f, Weight::semibold);
        for (int b = 0; b < state_->bankCount(); ++b) {
            const auto r = bankRect(b);
            const bool on = b == state_->bank;
            const bool hot = hoverBank_ == b;
            const std::string name = state_->bankName(b);
            text(canvas, context_, name, r.x, r.y, r.w, r.h, 12.0f, on ? 1.0f : (hot ? 0.85f : 0.55f),
                 on ? Weight::medium : Weight::regular);
            const float nameW = textWidth(context_, name, 12.0f, on ? Weight::medium : Weight::regular);
            text(canvas, context_, std::to_string(state_->bankSize(b)), r.x + nameW + px(6.0f), r.y, px(30.0f), r.h,
                 9.5f, 0.3f);
            if (on) {
                canvas.setColor(t.accent);
                canvas.rectangle(r.x, r.y + r.h - px(2.0f), nameW, std::max(1.0f, px(1.2f)));
            }
        }

        // Top right: Save and Done, and any passing note.
        for (int b = 0; b < 2; ++b) {
            const auto r = buttonRect(b);
            const bool hot = hoverButton_ == b;
            text(canvas, context_, b == 0 ? "Save shape" : "Done", r.x, r.y, r.w, r.h, 11.5f,
                 hot ? 1.0f : (b == 0 ? 0.95f : 0.6f), b == 0 ? Weight::medium : Weight::regular, visage::Font::kRight,
                 b == 0 ? t.accent : kInk);
        }
        if (!state_->note().empty())
            caps(canvas, context_, state_->note(), px(kCentreX), px(16.0f), px(14.0f), 0.7f);

        // The tiles.
        const int count = state_->bankSize(state_->bank);
        glow_.resize(static_cast<std::size_t>(std::max(count, 0)));
        const auto playing = state_->playing();
        const float phase = context_.model.curvePhase(state_->lane());
        canvas.saveState();
        canvas.trimClampBounds(px(kCentreX) - px(2.0f), px(kTop) - px(2.0f), px(kGridW) + px(8.0f),
                               static_cast<float>(kRows) * px(kPitch));
        for (int i = 0; i < count; ++i) {
            const auto r = tileRect(i);
            if (r.y + r.h < px(kTop) - px(2.0f) || r.y > height())
                continue;
            const auto e = state_->at(state_->bank, i);
            if (!e.shape)
                continue;
            const float g = glow_[static_cast<std::size_t>(i)].value;
            const bool on = playing && playing->bank == state_->bank && playing->index == i;
            canvas.setColor(t.inkA(0.035f + 0.045f * g + (on ? 0.035f : 0.0f)));
            canvas.roundedRectangle(r.x, r.y, r.w, px(kThumbH), px(4.0f));
            drawThumb(canvas, context_, e.shape->curve, r.x, r.y, r.w, px(kThumbH),
                      on ? t.ink : t.inkA(0.55f + 0.4f * g), px(on ? 1.5f : 1.2f), px(6.0f),
                      on && phase >= 0.0f ? phase : -1.0f);
            if (on) {
                canvas.setColor(t.accent);
                canvas.rectangle(r.x + r.w * 0.3f, r.y + px(kThumbH) - px(2.0f), r.w * 0.4f, px(1.6f));
            }
            text(canvas, context_, e.shape->name, r.x + px(2.0f), r.y + px(kThumbH) + px(2.0f), r.w - px(2.0f),
                 px(14.0f), 10.5f, on ? 1.0f : 0.7f, on ? Weight::medium : Weight::regular);
            if (e.shape->quarters > 0.0)
                caps(canvas, context_, upper(lengthWords(e.shape->quarters)), r.x + px(6.0f), r.y + px(3.0f), px(10.0f),
                     0.45f, 7.5f);
            const bool fav = state_->isFavourite(e.key);
            if (fav || g > 0.01f) {
                const float sr = px(4.6f);
                drawStar(canvas, r.x + r.w - px(10.0f), r.y + px(10.0f), sr,
                         fav ? t.accent : t.inkA(0.25f + 0.4f * (hoverStar_ == i ? 1.0f : 0.0f)), fav, thin);
            }
        }
        canvas.restoreState();
        if (count == 0) {
            const char* empty = state_->bank == state_->favouritesBank() ? "Star a shape to keep it here."
                                                                         : "Shapes you save appear here.";
            text(canvas, context_, empty, px(kCentreX), px(kTop + 20.0f), px(kGridW), px(18.0f), 12.0f, 0.45f);
        }
        // Where the view sits among the rows, when there are more than fit.
        const float rows = static_cast<float>((count + kCols - 1) / kCols);
        if (rows > static_cast<float>(kRows)) {
            const float trackH = static_cast<float>(kRows) * px(kPitch) - px(10.0f);
            const float barH = trackH * static_cast<float>(kRows) / rows;
            const float barY = px(kTop) + (trackH - barH) * (row_.value / std::max(1.0f, maxRow()));
            const float bx = px(kCentreX + kGridW) + px(6.0f);
            canvas.setColor(t.inkA(0.08f));
            canvas.rectangle(bx, px(kTop), px(2.0f), trackH);
            canvas.setColor(t.inkA(0.5f));
            canvas.rectangle(bx, barY, px(2.0f), barH);
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int tile = hitTile(e.position.x, e.position.y);
        const int star = tile >= 0 && inStar(tile, e.position.x, e.position.y) ? tile : -1;
        const int bank = hitBank(e.position.x, e.position.y);
        const int button = hitButton(e.position.x, e.position.y);
        if (tile != hoverTile_ || star != hoverStar_ || bank != hoverBank_ || button != hoverButton_) {
            hoverTile_ = tile;
            hoverStar_ = star;
            hoverBank_ = bank;
            hoverButton_ = button;
            for (std::size_t k = 0; k < glow_.size(); ++k)
                glow_[k].target = static_cast<int>(k) == tile ? 1.0f : 0.0f;
            setCursorStyle(tile >= 0 || bank >= 0 || button >= 0 ? visage::MouseCursor::Pointing
                                                                 : visage::MouseCursor::Arrow);
            redraw();
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        hoverTile_ = hoverStar_ = hoverBank_ = hoverButton_ = -1;
        for (auto& g : glow_)
            g.target = 0.0f;
        redraw();
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        if (maxRow() <= 0.0f)
            return true; // the browser covers the page: the wheel goes nowhere else
        const bool precise = e.precise_wheel_delta_y != e.wheel_delta_y;
        float delta = precise ? e.precise_wheel_delta_y * (125.0f / kPitch) : 0.0f;
        if (!precise && e.wheel_delta_y != 0.0f)
            delta = e.wheel_delta_y > 0.0f ? 0.5f : -0.5f;
        row_.target = std::clamp(row_.target - delta, 0.0f, maxRow());
        scrolling_ = true;
        lastWheel_ = context_.now;
        redraw();
        return true;
    }

    void mouseDown(const visage::MouseEvent& e) override {
        const float mx = e.position.x, my = e.position.y;
        if (const int b = hitButton(mx, my); b >= 0) {
            if (b == 0)
                saveNew();
            else if (close_)
                close_();
            return;
        }
        if (const int b = hitBank(mx, my); b >= 0) {
            if (b != state_->bank) {
                state_->bank = b;
                row_.snap(0.0f);
                glow_.clear();
                hoverTile_ = -1;
                redraw();
            }
            return;
        }
        const int i = hitTile(mx, my);
        if (i < 0)
            return;
        const auto entry = state_->at(state_->bank, i);
        if (!entry.shape)
            return;
        if (e.shouldTriggerPopup()) {
            showMenu(i, e.position);
            return;
        }
        if (inStar(i, mx, my)) {
            state_->toggleFavourite(entry.key);
            redraw();
            return;
        }
        if (e.repeat_click_count >= 2) { // the first click played it: the second closes
            if (close_)
                close_();
            return;
        }
        const Shape s = *entry.shape; // the library may be re-read below
        state_->apply(s);
        redraw();
    }

  private:
    static constexpr int kCols = 6, kRows = 3;
    static constexpr float kTop = 44.0f, kGridW = 848.0f, kThumbH = 46.0f, kPitch = 74.0f, kGap = 12.0f;

    struct Rect {
        float x, y, w, h;
    };
    static std::string upper(std::string s) { return ShapeState::upper(std::move(s)); }

    Rect bankRect(int b) const {
        const int col = b / 6, row = b % 6;
        return {px(kLeftX + static_cast<float>(col) * 142.0f), px(100.0f + static_cast<float>(row) * 26.0f), px(136.0f),
                px(20.0f)};
    }
    Rect buttonRect(int b) const { // 0 Save shape, 1 Done (right-aligned, Done last)
        return b == 1 ? Rect{px(kRightX + kRightW - 60.0f), px(14.0f), px(60.0f), px(20.0f)}
                      : Rect{px(kRightX + kRightW - 160.0f), px(14.0f), px(84.0f), px(20.0f)};
    }
    Rect tileRect(int i) const {
        const float w = (kGridW - static_cast<float>(kCols - 1) * kGap) / static_cast<float>(kCols);
        const float x = kCentreX + static_cast<float>(i % kCols) * (w + kGap);
        const float y = kTop + (static_cast<float>(i / kCols) - row_.value) * kPitch;
        return {px(x), px(y), px(w), px(kThumbH + 16.0f)};
    }
    float maxRow() const {
        const int rows = (state_->bankSize(state_->bank) + kCols - 1) / kCols;
        return static_cast<float>(std::max(0, rows - kRows));
    }
    int hitBank(float mx, float my) const {
        for (int b = 0; b < state_->bankCount(); ++b) {
            const auto r = bankRect(b);
            if (mx >= r.x && mx < r.x + r.w && my >= r.y && my < r.y + r.h + px(4.0f))
                return b;
        }
        return -1;
    }
    int hitButton(float mx, float my) const {
        for (int b = 0; b < 2; ++b) {
            const auto r = buttonRect(b);
            if (mx >= r.x && mx < r.x + r.w && my >= r.y - px(4.0f) && my < r.y + r.h + px(4.0f))
                return b;
        }
        return -1;
    }
    int hitTile(float mx, float my) const {
        if (my < px(kTop) || my > px(kTop + static_cast<float>(kRows) * kPitch))
            return -1;
        for (int i = 0; i < state_->bankSize(state_->bank); ++i) {
            const auto r = tileRect(i);
            if (mx >= r.x && mx < r.x + r.w && my >= r.y && my < r.y + r.h)
                return i;
        }
        return -1;
    }
    bool inStar(int i, float mx, float my) const {
        const auto r = tileRect(i);
        return mx >= r.x + r.w - px(22.0f) && my < r.y + px(20.0f);
    }

    void saveNew() {
        const std::string suggestion = state_->freshName({});
        const auto commit = [this](const std::string& name) {
            const std::string saved = state_->save(name);
            if (saved.empty())
                return;
            state_->bank = state_->userBank();
            row_.target = maxRow();
            redraw();
        };
        if (!context_.editText) {
            commit(suggestion);
            return;
        }
        const auto r = buttonRect(0);
        context_.editText(*this, r.x - px(120.0f), r.y - px(2.0f), px(200.0f), px(24.0f), suggestion, 12.0f, commit);
    }

    void showMenu(int i, visage::Point at) {
        const auto entry = state_->at(state_->bank, i);
        if (!entry.shape)
            return;
        visage::PopupMenu menu;
        menu.addOption(-1, entry.shape->name).enable(false);
        const bool fav = state_->isFavourite(entry.key);
        menu.addOption(1, fav ? "Remove from favourites" : "Add to favourites");
        if (entry.user) {
            menu.addOption(2, "Rename");
            menu.addOption(3, "Replace with this curve");
            menu.addOption(4, "Delete");
        }
        const std::string key = entry.key, name = entry.shape->name;
        const bool user = entry.user;
        menu.onSelection() = [this, key, name, user, i](int option) {
            if (option == 1) {
                state_->toggleFavourite(key);
            } else if (user && option == 2) {
                const auto r = tileRect(i);
                if (context_.editText)
                    context_.editText(*this, r.x, r.y + px(kThumbH), r.w, px(18.0f), name, 10.5f,
                                      [this, name](const std::string& to) {
                                          state_->rename(name, to);
                                          redraw();
                                      });
            } else if (user && option == 3) {
                if (state_->replace(name))
                    state_->say("REPLACED " + upper(name));
            } else if (user && option == 4) {
                state_->remove(name);
                row_.target = std::clamp(row_.target, 0.0f, maxRow());
            }
            redraw();
        };
        menu.show(this, at);
    }

    std::shared_ptr<ShapeState> state_;
    std::function<void()> close_;
    std::vector<Smooth> glow_;
    Spring row_;
    int hoverTile_ = -1, hoverStar_ = -1, hoverBank_ = -1, hoverButton_ = -1;
    bool shown_ = false, scrolling_ = false;
    double lastWheel_ = 0.0;
    std::uint64_t drawnKey_ = 0;
};

// ---------------------------------------------------------------------------------------------------------
// The strip: the shape playing, stepped through its bank, starred, saved, browsed.
class ShapeStrip final : public Panel {
  public:
    ShapeStrip(Context& ctx, std::shared_ptr<ShapeState> state, std::function<void()> browse)
        : Panel(ctx), state_(std::move(state)), browse_(std::move(browse)) {
        setName(ctx.model.curveName(state_->lane()) + " shape");
    }

    void tick() override {
        if (!isDrawing()) {
            shown_ = false;
            return;
        }
        if (!shown_) {
            shown_ = true;
            state_->refresh();
            redraw();
        }
        const std::uint64_t k = state_->key();
        bool moving = false;
        if (k != drawnKey_) {
            drawnKey_ = k;
            moving = true;
        }
        for (auto& g : glow_)
            moving = g.step(context_.dt, 0.05f) || moving;
        if (moving)
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        const Theme& t = context_.theme;
        const auto found = state_->playing();
        const auto& m = context_.model;
        std::string name, where;
        std::string key;
        if (found) {
            const auto e = state_->at(found->bank, found->index);
            name = e.shape ? e.shape->name : std::string();
            key = e.key;
            where = upper(state_->bankName(found->bank)) + "  " + std::to_string(found->index + 1) + " OF " +
                    std::to_string(state_->bankSize(found->bank));
        } else if (m.curvePlayed(state_->lane())) {
            name = "Drawn";
            where = "NOT SAVED";
        } else {
            name = m.stockName(state_->lane());
            if (name.empty())
                name = "Built in";
            where = "BUILT IN";
        }
        if (!state_->note().empty())
            where = state_->note();
        caps(canvas, context_, "SHAPE", 0.0f, 0.0f, px(12.0f), 0.42f, 8.5f);
        caps(canvas, context_, where, 0.0f, 0.0f, px(12.0f), 0.35f, 8.0f, visage::Font::kRight, width());

        // ‹ name ›, the star at the end.
        const float rowY = px(16.0f), rowH = px(26.0f);
        const auto arrow = [&](int which, const char* glyph) {
            const auto r = zone(which);
            text(canvas, context_, glyph, r.x, rowY, r.w, rowH, 15.0f, 0.4f + 0.55f * glow(which), Weight::regular,
                 visage::Font::kCenter);
        };
        arrow(kPrev, "\xe2\x80\xb9");
        arrow(kNext, "\xe2\x80\xba");
        const auto nameZone = zone(kName);
        text(canvas, context_, name, nameZone.x, rowY, nameZone.w, rowH, 15.0f, 0.9f + 0.1f * glow(kName),
             Weight::medium, visage::Font::kCenter);
        hline(canvas, nameZone.x, rowY + rowH + px(1.0f), nameZone.w, std::max(1.0f, px(0.8f)),
              t.inkA(0.1f + 0.15f * glow(kName)));
        if (!key.empty()) {
            const auto s = zone(kStar);
            const bool fav = state_->isFavourite(key);
            drawStar(canvas, s.x + s.w * 0.5f, rowY + rowH * 0.5f, px(5.5f),
                     fav ? t.accent : t.inkA(0.3f + 0.5f * glow(kStar)), fav, std::max(1.0f, px(0.9f)));
        }
        // Save and Browse.
        for (int b : {kSave, kBrowse}) {
            const auto r = zone(b);
            caps(canvas, context_, b == kSave ? "SAVE" : "BROWSE", r.x, r.y, r.h, 0.5f + 0.5f * glow(b), 9.0f,
                 visage::Font::kLeft, 0.0f, b == kSave ? t.accent : kInk);
        }
    }

    void mouseMove(const visage::MouseEvent& e) override { setHover(hit(e.position.x, e.position.y)); }
    void mouseExit(const visage::MouseEvent&) override { setHover(-1); }

    void mouseDown(const visage::MouseEvent& e) override {
        const int z = hit(e.position.x, e.position.y);
        if (z < 0)
            return;
        if (z == kPrev || z == kNext) {
            step(z == kNext ? 1 : -1);
        } else if (z == kName || z == kBrowse) {
            if (browse_)
                browse_();
        } else if (z == kStar) {
            if (const auto f = state_->playing()) {
                const auto entry = state_->at(f->bank, f->index);
                if (entry.shape)
                    state_->toggleFavourite(entry.key);
            }
        } else if (z == kSave) {
            const std::string suggestion = state_->freshName({});
            const auto commit = [this](const std::string& name) {
                if (!state_->save(name).empty())
                    state_->bank = state_->userBank();
                redraw();
            };
            if (context_.editText)
                context_.editText(*this, zone(kName).x, px(16.0f), zone(kName).w, px(26.0f), suggestion, 13.0f, commit);
            else
                commit(suggestion);
        }
        redraw();
    }

  private:
    enum Zone { kPrev, kName, kNext, kStar, kSave, kBrowse, kZones };
    struct Rect {
        float x, y, w, h;
    };

    Rect zone(int z) const {
        const float w = width();
        switch (z) {
        case kPrev:
            return {0.0f, px(14.0f), px(22.0f), px(30.0f)};
        case kName:
            return {px(24.0f), px(14.0f), w - px(24.0f) - px(58.0f), px(30.0f)};
        case kNext:
            return {w - px(56.0f), px(14.0f), px(22.0f), px(30.0f)};
        case kStar:
            return {w - px(26.0f), px(14.0f), px(26.0f), px(30.0f)};
        case kSave:
            return {0.0f, px(52.0f), px(48.0f), px(14.0f)};
        case kBrowse:
            return {px(64.0f), px(52.0f), px(64.0f), px(14.0f)};
        default:
            return {};
        }
    }
    int hit(float mx, float my) const {
        for (int z = 0; z < kZones; ++z) {
            const auto r = zone(z);
            if (mx >= r.x && mx < r.x + r.w && my >= r.y - px(3.0f) && my < r.y + r.h + px(3.0f))
                return z;
        }
        return -1;
    }
    float glow(int z) const { return glow_[static_cast<std::size_t>(z)].value; }
    void setHover(int z) {
        if (z == hover_)
            return;
        hover_ = z;
        for (int k = 0; k < kZones; ++k)
            glow_[static_cast<std::size_t>(k)].target = k == z ? 1.0f : 0.0f;
        setCursorStyle(z >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
        redraw();
    }

    // The previous or next shape of the bank it is in (or of the bank in view), round the end.
    void step(int by) {
        state_->refresh();
        const auto found = state_->playing();
        int b = found ? found->bank : state_->bank;
        int n = state_->bankSize(b);
        if (n == 0) {
            b = 0;
            n = state_->bankSize(0);
        }
        if (n == 0)
            return;
        const int from = found && found->bank == b ? found->index : (by > 0 ? -1 : n);
        const int i = ((from + by) % n + n) % n;
        const auto e = state_->at(b, i);
        if (!e.shape)
            return;
        state_->bank = b;
        const Shape s = *e.shape;
        state_->apply(s);
    }

    static std::string upper(std::string s) { return ShapeState::upper(std::move(s)); }

    std::shared_ptr<ShapeState> state_;
    std::function<void()> browse_;
    std::array<Smooth, kZones> glow_{};
    int hover_ = -1;
    bool shown_ = false;
    std::uint64_t drawnKey_ = 0;
};

// ---------------------------------------------------------------------------------------------------------
// The old shelf: every factory shape and the player's own as tiles, and a tile that saves the curve.
class ShapeShelf final : public Panel {
  public:
    ShapeShelf(Context& ctx, int lane) : Panel(ctx), state_(std::make_shared<ShapeState>(ctx, lane)) {
        setName(ctx.model.curveName(lane) + " shapes");
    }

    void tick() override {
        if (!isDrawing()) {
            shown_ = false;
            return;
        }
        if (!shown_) {
            shown_ = true;
            state_->refresh();
            redraw();
        }
        bool moving = row_.step(context_.dt, 0.16f, 0.95f);
        const std::uint64_t k = state_->key();
        if (k != drawnKey_) {
            drawnKey_ = k;
            moving = true;
        }
        if (moving)
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        const Theme& t = context_.theme;
        const int total = count();
        caps(canvas, context_, state_->note().empty() ? std::string("SHAPES") : "SHAPES  \xc2\xb7  " + state_->note(),
             0.0f, 0.0f, px(12.0f), 0.5f);
        const float tw = tileW(), th = px(40.0f), gap = px(6.0f), top = px(18.0f);
        const Curve current = context_.model.curve(state_->lane());
        const bool played = context_.model.curvePlayed(state_->lane());
        canvas.saveState();
        canvas.trimClampBounds(0.0f, top - px(2.0f), width(), 2.0f * (th + gap));
        for (int i = 0; i < total; ++i) {
            const float x = static_cast<float>(i % 8) * (tw + gap);
            const float y = top + (static_cast<float>(i / 8) - row_.value) * (th + gap);
            if (y + th < top - px(2.0f) || y > height())
                continue;
            if (i == total - 1) {
                canvas.setColor(t.inkA(0.3f));
                canvas.roundedRectangleBorder(x, y, tw, th, px(4.0f), std::max(1.0f, px(0.8f)));
                text(canvas, context_, "+", x, y, tw, th, 16.0f, 0.6f, Weight::regular, visage::Font::kCenter);
                continue;
            }
            const Shape& s = shapeAt(i);
            const bool on = played && s.curve == current;
            canvas.setColor(t.inkA(on ? 0.07f : 0.035f));
            canvas.roundedRectangle(x, y, tw, th, px(4.0f));
            drawThumb(canvas, context_, s.curve, x, y, tw, th, on ? t.ink : t.inkA(0.6f), px(1.2f), px(5.0f));
        }
        canvas.restoreState();
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        const float rows = static_cast<float>((count() + 7) / 8);
        row_.target =
            std::clamp(row_.target - (e.wheel_delta_y > 0.0f ? 0.5f : -0.5f), 0.0f, std::max(0.0f, rows - 2.0f));
        redraw();
        return true;
    }

    void mouseDown(const visage::MouseEvent& e) override {
        const float tw = tileW(), th = px(40.0f), gap = px(6.0f), top = px(18.0f);
        if (e.position.y < top)
            return;
        const int col = static_cast<int>(e.position.x / (tw + gap));
        const int row = static_cast<int>(std::floor((e.position.y - top) / (th + gap) + row_.value));
        const int i = row * 8 + col;
        if (col < 0 || col >= 8 || i < 0 || i >= count())
            return;
        if (i == count() - 1) {
            state_->save({});
            return;
        }
        state_->apply(shapeAt(i));
    }

  private:
    int count() const { return static_cast<int>(factoryShapes().size() + state_->library().shapes.size()) + 1; }
    const Shape& shapeAt(int i) const {
        const auto f = factoryShapes().size();
        return static_cast<std::size_t>(i) < f ? factoryShapes()[static_cast<std::size_t>(i)]
                                               : state_->library().shapes[static_cast<std::size_t>(i) - f];
    }
    float tileW() const { return (width() - px(6.0f) - 7.0f * px(6.0f)) / 8.0f; }

    std::shared_ptr<ShapeState> state_;
    Spring row_;
    bool shown_ = false;
    std::uint64_t drawnKey_ = 0;
};

} // namespace

std::unique_ptr<Panel> makeShapeBrowser(Context& context, int curve, std::function<void()> close) {
    return std::make_unique<ShapeBrowser>(context, std::make_shared<ShapeState>(context, curve), std::move(close));
}

std::unique_ptr<Panel> makeShapeStrip(Context& context, int curve, std::function<void()> browse) {
    return std::make_unique<ShapeStrip>(context, std::make_shared<ShapeState>(context, curve), std::move(browse));
}

std::unique_ptr<Panel> makeShapeShelf(Context& context, int curve) {
    return std::make_unique<ShapeShelf>(context, curve);
}

std::string saveShape(Context& context, int curve, std::string name) {
    ShapeState state(context, curve);
    return state.save(std::move(name));
}

MotionParts addMotion(Page& page, int curve, int valueSteps) {
    Context& ctx = page.context();
    const int lane = std::clamp(curve, 0, std::max(0, ctx.model.curveCount() - 1));
    auto state = std::make_shared<ShapeState>(ctx, lane);
    MotionParts parts;
    parts.editor = static_cast<Panel*>(page.adopt(makeCurveEditor(ctx, lane, valueSteps)));
    // The browser is placed last so it draws over everything on the page.
    auto* browser = new ShapeBrowser(ctx, state, nullptr);
    auto* strip = new ShapeStrip(ctx, state, [browser] {
        browser->setVisible(true);
        browser->redraw();
    });
    parts.strip = static_cast<Panel*>(page.adopt(std::unique_ptr<visage::Frame>(strip)));
    parts.browser = static_cast<Panel*>(page.adopt(std::unique_ptr<visage::Frame>(browser)));
    browser->setVisible(false);
    browser->setClose([browser] { browser->setVisible(false); }); // closing hands the page back
    page.place(*parts.editor, kCentreX, kPlotTop, kCentreW, kPlotH);
    page.place(*parts.strip, kRightX, kValueTop + 3.0f * kValuePitch, kRightW, 72.0f);
    page.place(*parts.browser, 0.0f, 0.0f, 1280.0f, 281.0f);
    return parts;
}

} // namespace hba::kit
