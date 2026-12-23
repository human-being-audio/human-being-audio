// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/kit/controls.h>
#include <hba/kit/finger_row.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/learn.h>

#include <hba/core/param_math.h>
#include <hba/kit/mod.h>

#include <cmath>
#include <cstdio>

namespace hba::kit {

namespace {
constexpr float kDragRange = 190.0f; // design px of vertical travel for the full range
constexpr float kFine = 0.1f;

float niceStep(float x) {
    const float p = std::pow(10.0f, std::floor(std::log10(std::max(x, 1.0e-6f))));
    const float m = x / p;
    return (m <= 1.0f ? 1.0f : m <= 2.0f ? 2.0f : m <= 5.0f ? 5.0f : 10.0f) * p;
}

// "2.40 kHz" -> {"2.40", "kHz"}; "75%" -> {"75", "%"}; "Center" -> {"Center", ""}.
std::pair<std::string, std::string> splitValue(const std::string& s) {
    if (s.empty())
        return {s, {}};
    const bool numeric = std::isdigit(static_cast<unsigned char>(s[0])) != 0 || s[0] == '+' || s[0] == '-';
    if (!numeric)
        return {s, {}};
    if (const auto space = s.find(' '); space != std::string::npos)
        return {s.substr(0, space), s.substr(space + 1)};
    if (s.back() == '%')
        return {s.substr(0, s.size() - 1), "%"};
    return {s, {}};
}

std::string trimNumber(float v, int decimals) {
    char buf[24];
    std::snprintf(buf, sizeof buf, "%.*f", decimals, static_cast<double>(v));
    return buf;
}
} // namespace

ParamFrame::ParamFrame(Context& context, int id) : context_(context), id_(id), info_(context.model.param(id)) {
    setName(std::string(info_.name));
    setAcceptsKeystrokes(true);
    context_.live.push_back(this);
    // On the event lists rather than in the handlers, so a control that overrides a handler still shows and hides
    // its hover text. A bool list answers with its last callback, so wheel and keys wrap the handler instead.
    onMouseEnter() += [this](const visage::MouseEvent&) { context_.hoverTip(*this, id_, info_.description); };
    onMouseMove() += [this](const visage::MouseEvent&) { context_.hoverTip(*this, id_, info_.description); };
    onMouseExit() += [this](const visage::MouseEvent&) { context_.leaveTip(*this); };
    onMouseDown() += [this](const visage::MouseEvent&) { context_.hideTip(); };
    onMouseWheel().set([this](const visage::MouseEvent& e) {
        context_.hideTip();
        return mouseWheel(e);
    });
    onKeyPress().set([this](const visage::KeyEvent& e) {
        context_.hideTip();
        return keyPress(e);
    });
}

ParamFrame::~ParamFrame() {
    if (dragging_) {
        dragging_ = false;
        context_.model.end(id_);
    }
    context_.leaveTip(*this);
    std::erase(context_.live, static_cast<Live*>(this));
}

float ParamFrame::normalised() const {
    return hba::core::toNormalisedLogSkew(value(), info_.min, info_.max, info_.def, info_.skew,
                                          info_.kind == Kind::continuous);
}

float ParamFrame::fromNormal(float n) const {
    return hba::core::fromNormalisedLogSkew(n, info_.min, info_.max, info_.def, info_.skew,
                                            info_.kind == Kind::continuous);
}

float ParamFrame::clampReal(float real) const {
    return hba::core::clampParam(real, info_.min, info_.max, info_.def, info_.kind == Kind::continuous);
}

void ParamFrame::tick() {
    const auto learned = learnKey(context_);
    if (value() != drawn_ || learned != learnDrawn_)
        redraw();
    learnDrawn_ = learned;
}

void ParamFrame::draw(visage::Canvas& canvas) {
    drawn_ = value();
    paint(canvas);
    if (focusCue_.visible)
        hba::ui::drawKeyboardFocus(canvas, *this, context_.scale);
}

void ParamFrame::focusChanged(bool focused, bool clicked) {
    focusCue_.changed(focused, clicked);
    redraw();
}

void ParamFrame::keyboardUsed() {
    if (!focusCue_.visible) {
        focusCue_.keyboardUsed();
        redraw();
    }
}

bool ParamFrame::keyPress(const visage::KeyEvent& key) {
    if (key.isMainModifier())
        return false;
    using Key = visage::KeyCode;
    const auto code = key.keyCode();
    // The keyboard's right-click: the control's menu (modulation, MIDI learn, reset) at its centre.
    if (code == Key::Return && key.isShiftDown()) {
        if (!dragging_ && !key.isRepeat()) {
            keyboardUsed();
            showControlMenu(context_, *this, id_, {width() * 0.5f, height() * 0.5f});
        }
        return true;
    }
    if (code == Key::Return && !focusCue_.byClick && stepped()) {
        if (!dragging_ && !key.isRepeat()) {
            keyboardUsed();
            if (info_.kind == Kind::toggle)
                commit(value() >= 0.5f ? 0.0f : 1.0f);
            else
                showMenu();
        }
        return true;
    }
    if (code != Key::Left && code != Key::Right && code != Key::Up && code != Key::Down)
        return false;
    const float direction = code == Key::Left || code == Key::Down ? -1.0f : 1.0f;
    nudge(direction * 0.01f * (key.isShiftDown() ? 0.1f : 1.0f));
    keyboardUsed();
    return true;
}

void ParamFrame::mouseEnter(const visage::MouseEvent&) {
    hovered_ = true;
    redraw();
}

void ParamFrame::mouseExit(const visage::MouseEvent&) {
    hovered_ = false;
    redraw();
}

std::optional<visage::MouseEvent> LiftedPress::pull(const visage::MouseEvent& e) {
    if (!press_ ||
        std::hypot(e.position.x - press_->position.x, e.position.y - press_->position.y) <= hba::ui::TouchRouter::kSlop)
        return std::nullopt;
    return std::exchange(press_, std::nullopt);
}

std::optional<visage::MouseEvent> LiftedPress::lift(const visage::Frame& frame, const visage::MouseEvent& e) {
    const auto press = std::exchange(press_, std::nullopt);
    if (!press || e.isCancelled())
        return std::nullopt;
    const auto at = e.position;
    const bool inside = at.x >= 0.0f && at.y >= 0.0f && at.x < frame.width() && at.y < frame.height();
    const bool still = std::hypot(at.x - press->position.x, at.y - press->position.y) <= hba::ui::TouchRouter::kSlop;
    return inside || still ? press : std::nullopt;
}

bool DraggedPress::keep(const Context& context, const visage::MouseEvent& e) {
    if (!context.touch)
        return false;
    press_ = e;
    from_ = e.position.y;
    dragging_ = false;
    return true;
}

std::optional<float> DraggedPress::drag(const visage::MouseEvent& e) {
    if (!press_)
        return std::nullopt;
    dragging_ = dragging_ || std::hypot(e.position.x - press_->position.x, e.position.y - press_->position.y) >
                                 hba::ui::TouchRouter::kSlop;
    if (!dragging_)
        return std::nullopt;
    return e.position.y - std::exchange(from_, e.position.y);
}

bool JumpPress::rests(visage::Point at) {
    waits_ = waits_ && std::hypot(at.x - from_.x, at.y - from_.y) <= hba::ui::TouchRouter::kSlop;
    return waits_;
}

std::optional<visage::MouseEvent> DraggedPress::lift(const visage::MouseEvent& e) {
    const auto press = std::exchange(press_, std::nullopt);
    return dragging_ || e.isCancelled() ? std::nullopt : press;
}

void ParamFrame::mouseDown(const visage::MouseEvent& e) {
    if (dragging_)
        return; // a second button mid-drag must not open the gesture twice
    if (e.shouldTriggerPopup())
        return showControlMenu(context_, *this, id_, e.position);
    if (stepped()) {
        if (!press_.keep(context_, e))
            choose(e);
        return;
    }
    if (e.repeatClickCount() >= 2)
        return commit(info_.def);
    startDrag(e);
}

void ParamFrame::startDrag(const visage::MouseEvent& press) {
    dragging_ = true;
    button_ = press.button_id;
    dragPosition_ = normalised();
    lastY_ = press.position.y;
    context_.model.begin(id_);
    redraw();
}

void ParamFrame::mouseDrag(const visage::MouseEvent& e) {
    if (!dragging_)
        return;
    const float step = (lastY_ - e.position.y) / context_.px(180.0f) * (e.isShiftDown() ? 0.1f : 1.0f);
    lastY_ = e.position.y;
    dragPosition_ = std::clamp(dragPosition_ + step, 0.0f, 1.0f);
    context_.model.set(id_, fromNormal(dragPosition_));
    redraw();
}

void ParamFrame::choose(const visage::MouseEvent& press) {
    if (press.repeatClickCount() >= 2)
        return commit(info_.def);
    if (info_.kind != Kind::toggle)
        return showMenu();
    commit(value() >= 0.5f ? 0.0f : 1.0f);
}

void ParamFrame::mouseUp(const visage::MouseEvent& e) {
    if (const auto press = press_.lift(*this, e))
        return choose(*press);
    if (!dragging_ || (e.button_id != button_ && !e.isCancelled()))
        return;
    dragging_ = false;
    button_ = visage::kMouseButtonNone;
    context_.model.end(id_);
    redraw();
}

bool ParamFrame::mouseWheel(const visage::MouseEvent& e) {
    if (e.wheel_delta_y == 0.0f)
        return false;
    const float direction = e.wheel_delta_y > 0.0f ? 1.0f : -1.0f;
    nudge(direction * 0.01f * (e.isShiftDown() ? 0.1f : 1.0f));
    return true;
}

void ParamFrame::commit(float real) {
    if (dragging_)
        return;
    context_.model.begin(id_);
    context_.model.set(id_, clampReal(real));
    context_.model.end(id_);
    redraw();
}

void ParamFrame::nudge(float normalisedDelta) {
    if (dragging_)
        return;
    const float target = stepped() ? std::round(value()) + (normalisedDelta > 0.0f ? 1.0f : -1.0f)
                                   : fromNormal(std::clamp(normalised() + normalisedDelta, 0.0f, 1.0f));
    context_.model.beginNudge(id_);
    context_.model.set(id_, clampReal(target));
    context_.model.end(id_);
    redraw();
}

void ParamFrame::showMenu() {
    visage::PopupMenu menu;
    const int now = static_cast<int>(std::lround(value()));
    for (int i = 0; i < static_cast<int>(info_.choices.size()); ++i)
        menu.addOption(i, std::string(info_.choices[static_cast<std::size_t>(i)])).select(i == now);
    menu.onSelection() = [this](int index) { commit(static_cast<float>(index)); };
    context_.showMenu(menu, *this);
}

void TokenStrip::layout(const Context& context, float width, std::optional<float> room, std::optional<float> tall) {
    const float across = room.value_or(width);
    if (tall && context.touch && *tall != tall_)
        dirty_ = true;
    tall_ = tall.value_or(tall_);
    if (!dirty_ && width == laidOutWidth_ && across == laidOutRoom_ && context.touch == laidOutTouch_ &&
        context.scale == laidOutScale_ && context.displayScale() == laidOutDisplay_)
        return;
    dirty_ = false;
    laidOutWidth_ = width;
    laidOutRoom_ = across;
    laidOutTouch_ = context.touch;
    rowPitch_ = context.touch ? std::max(context.px(pitch_), hba::ui::TouchRouter::kSquare) : context.px(pitch_);
    laidOutScale_ = context.scale;
    laidOutDisplay_ = context.displayScale();
    cells_.assign(items_.size(), Cell{});
    glow_.resize(items_.size());
    const float gap = context.px(gap_);
    float x = 0.0f, y = 0.0f;
    int row = 0;
    for (std::size_t i = 0; i < items_.size(); ++i) {
        const float w = textWidth(context, items_[i], size_, Weight::medium);
        if (x > 0.0f && x + w > width + 0.5f) {
            x = 0.0f;
            y += rowPitch_;
            ++row;
        }
        cells_[i] = {.x = x, .y = y, .w = w, .row = row};
        x += w + gap;
    }
    if (context.touch) {
        // A frame set for the pointer's rows keeps its last one inside.
        if (row > 0 && tall_ > 0.0f)
            rowPitch_ = std::clamp((tall_ - context.px(size_ + 10.0f)) / static_cast<float>(row), context.px(pitch_),
                                   rowPitch_);
        for (auto& c : cells_)
            c.y = static_cast<float>(c.row) * rowPitch_;
        spread(gap, across);
    }
    primed_ = false;
}

void TokenStrip::spread(float gap, float room) {
    for (std::size_t first = 0; first < cells_.size();) {
        std::vector<float> words;
        for (std::size_t i = first; i < cells_.size() && cells_[i].row == cells_[first].row; ++i)
            words.push_back(cells_[i].w);
        for (const FingerCell& finger : FingerRow{.gap = gap}.fit(words, room)) {
            auto& c = cells_[first++];
            c.x = finger.x;
            c.left = finger.left;
            c.right = finger.right;
        }
    }
}

float TokenStrip::contentHeight(const Context& context) const {
    float last = cells_.empty() ? 0.0f : cells_.back().y;
    if (laidOutTouch_ && !cells_.empty())
        last = static_cast<float>(cells_.back().row) * std::max(context.px(pitch_), hba::ui::TouchRouter::kSquare);
    return last + context.px(size_ + 10.0f);
}

int TokenStrip::hit(float x, float y) const {
    if (laidOutTouch_) {
        if (cells_.empty())
            return -1;
        const float line = laidOutScale_ * (size_ + 10.0f);
        const int row =
            std::clamp(static_cast<int>(std::floor((y - 0.5f * line) / rowPitch_ + 0.5f)), 0, cells_.back().row);
        for (std::size_t i = 0; i < cells_.size(); ++i)
            if (cells_[i].row == row && x < cells_[i].right) // left of the first word is the first word's
                return static_cast<int>(i);
        return -1;
    }
    const float gapHalf = laidOutScale_ * gap_ * 0.5f;
    const float rowH = laidOutScale_ * pitch_;
    for (std::size_t i = 0; i < cells_.size(); ++i) {
        const auto& c = cells_[i];
        if (x >= c.x - gapHalf && x < c.x + c.w + gapHalf && y >= c.y - laidOutScale_ * 3.0f && y < c.y + rowH)
            return static_cast<int>(i);
    }
    return -1;
}

visage::Bounds TokenStrip::after(const Context& context) const {
    const float rowH = context.px(size_ + 6.0f);
    if (cells_.empty())
        return {0.0f, 0.0f, 0.0f, rowH};
    const auto& c = cells_.back();
    return {c.x + c.w + context.px(gap_), c.y, 0.0f, rowH};
}

visage::Bounds TokenStrip::cell(int index) const {
    if (index < 0 || static_cast<std::size_t>(index) >= cells_.size())
        return {};
    const auto& c = cells_[static_cast<std::size_t>(index)];
    if (laidOutTouch_)
        return {c.left, c.y + 0.5f * (laidOutScale_ * (size_ + 10.0f) - rowPitch_), c.right - c.left, rowPitch_};
    const float gapHalf = laidOutScale_ * gap_ * 0.5f, lift = laidOutScale_ * 3.0f;
    return {c.x - gapHalf, c.y - lift, c.w + 2.0f * gapHalf, laidOutScale_ * pitch_ + lift};
}

bool TokenStrip::step(const Context& context, int selected) {
    // The first step after a (re)layout snaps everything into place: that must reach the screen,
    // because the frame may already have been painted with unprimed state.
    bool moving = !primed_;
    for (std::size_t i = 0; i < glow_.size(); ++i) {
        const int idx = static_cast<int>(i);
        glow_[i].target = idx == selected ? 1.0f : (idx == hover_ ? 0.78f : 0.38f);
        if (!primed_)
            glow_[i].snap(glow_[i].target);
        moving = glow_[i].step(context.dt, 0.05f) || moving;
    }
    if (selected >= 0 && selected < static_cast<int>(cells_.size())) {
        const auto& c = cells_[static_cast<std::size_t>(selected)];
        lineX_.target = c.x;
        lineW_.target = c.w;
        lineY_.target = c.y;
        if (!primed_ || std::abs(lineY_.value - c.y) > 0.5f) { // never slide diagonally across rows
            lineX_.snap(c.x);
            lineW_.snap(c.w);
            lineY_.snap(c.y);
        }
        moving = lineX_.step(context.dt, 0.2f, 0.82f, 0.05f) || moving;
        moving = lineW_.step(context.dt, 0.2f, 0.9f, 0.05f) || moving;
    }
    primed_ = true;
    return moving;
}

void TokenStrip::draw(visage::Canvas& canvas, const Context& context, int selected, float dim) const {
    const float rowH = context.px(size_ + 6.0f);
    for (std::size_t i = 0; i < items_.size() && i < cells_.size(); ++i) {
        const auto& c = cells_[i];
        const bool on = static_cast<int>(i) == selected;
        const float a = (i < glow_.size() ? glow_[i].value : 0.38f) * dim;
        text(canvas, context, items_[i], c.x, c.y, c.w + context.px(8.0f), rowH, size_, a,
             on ? Weight::medium : Weight::regular);
    }
    if (selected >= 0 && selected < static_cast<int>(cells_.size())) {
        // Straight after a relayout the springs still hold the old geometry: draw at the cell itself.
        const auto& c = cells_[static_cast<std::size_t>(selected)];
        const float lx = primed_ ? lineX_.value : c.x, lw = primed_ ? lineW_.value : c.w,
                    ly = primed_ ? lineY_.value : c.y;
        canvas.setColor(context.theme.inkA(dim));
        canvas.rectangle(lx, ly + context.px(size_ + 7.0f), std::max(0.0f, lw), std::max(1.0f, context.px(1.2f)));
    }
}

Tape::Tape(Context& context, int id, std::string label) : ParamFrame(context, id), label_(std::move(label)) {
    const auto& s = info();
    if (label_.empty())
        label_ = std::string(s.name);
    log_ = s.skew == 0.0f && s.min > 0.0f;
    if (log_) {
        designPx_ = 96.0f; // per octave
    } else {
        // Percentages and the two unit-less balances (-1..1) read as whole numbers on the scale.
        mul_ = s.unit == "%" || (s.unit.empty() && s.min == -1.0f && s.max == 1.0f) ? 100.0f : 1.0f;
        const float span = (s.max - s.min) * mul_ * 0.53f;
        designPx_ = 340.0f / span;
        major_ = niceStep(span / 5.3f);
        // Minor ticks on round numbers: 20 splits into 5s, 10 into 2s, 50 into 10s.
        const float mantissa = major_ / std::pow(10.0f, std::floor(std::log10(major_)));
        minor_ = major_ / (std::abs(mantissa - 2.0f) < 0.01f ? 4.0f : 5.0f);
        // The product's own engraving, where the range alone would read badly (semitones in octaves).
        if (s.major > 0.0f) {
            major_ = s.major;
            minor_ = s.minor > 0.0f ? s.minor : s.major / 5.0f;
        }
        if (s.pxPerUnit > 0.0f)
            designPx_ = s.pxPerUnit;
    }
    isDest_ = context_.model.reach(id) > 0.0f;
    if (isDest_)
        context_.modTargets.push_back({this, id, {}});
    context_.settlers.push_back(this);
}

Tape::~Tape() {
    cancelPress();
    std::erase(context_.settlers, static_cast<Context::Settler*>(this));
    context_.eraseModTargets(this);
    if (context_.hoverParam == static_cast<int>(id()))
        context_.hoverParam = -1;
}

float Tape::railWidth() const {
    return compact_ ? std::max(context_.px(40.0f), width() - context_.px(4.0f))
                    : context_.px(std::max(40.0f, labelWidth_ - 30.0f));
}

float Tape::readoutWidth() const { return compact_ ? width() : context_.px(labelWidth_); }

float Tape::railNorm(float real) const {
    const auto& s = info();
    const float n =
        log_ ? std::log(std::max(real, s.min) / s.min) / std::log(s.max / s.min) : (real - s.min) / (s.max - s.min);
    return std::clamp(n, 0.0f, 1.0f);
}

float Tape::railReal(float norm) const {
    const auto& s = info();
    const float n = std::clamp(norm, 0.0f, 1.0f);
    return clampReal(log_ ? s.min * std::pow(s.max / s.min, n) : s.min + (s.max - s.min) * n);
}

namespace {
// The ladder a logarithmic scale is marked with, per decade: close enough to dial in, round enough to read.
constexpr std::array<float, 10> kLogSteps{1.0f, 1.2f, 1.5f, 2.0f, 2.5f, 3.0f, 4.0f, 5.0f, 6.0f, 8.0f};
} // namespace

std::vector<float> Tape::snapPoints() const {
    const auto& s = info();
    std::vector<float> out;
    if (grid_) {
        for (const auto& t : grid_())
            out.push_back(t.value);
        if (!out.empty()) {
            std::sort(out.begin(), out.end());
            return out;
        }
    }
    if (log_) {
        for (float e = std::floor(std::log10(s.min)); e <= std::ceil(std::log10(s.max)); e += 1.0f) {
            for (float m : kLogSteps) {
                const float v = m * std::pow(10.0f, e);
                if (v >= s.min * 0.999f && v <= s.max * 1.001f)
                    out.push_back(v);
            }
        }
        if (out.empty() || out.front() > s.min * 1.001f)
            out.insert(out.begin(), s.min);
        if (out.back() < s.max * 0.999f)
            out.push_back(s.max);
        return out;
    }
    const float lo = toTape(s.min), hi = toTape(s.max);
    for (float t = std::ceil(lo / minor_ - 1.0e-4f) * minor_; t <= hi + 1.0e-4f; t += minor_)
        out.push_back(clampReal(t / mul_));
    if (out.empty() || out.front() > s.min + 1.0e-6f)
        out.insert(out.begin(), s.min);
    if (out.back() < s.max - 1.0e-6f)
        out.push_back(s.max);
    return out;
}

float Tape::snap(float real) const {
    const auto points = snapPoints();
    if (points.empty())
        return real;
    const auto far = [this](float a, float b) {
        return log_ ? std::abs(std::log(std::max(a, 1.0e-6f) / std::max(b, 1.0e-6f))) : std::abs(a - b);
    };
    float best = points.front();
    for (float p : points) {
        if (far(p, real) < far(best, real))
            best = p;
    }
    return best;
}

void Tape::stepGrid(int direction) {
    const auto points = snapPoints();
    if (points.empty())
        return;
    const float now = value();
    float next = now;
    if (direction > 0) {
        const auto it = std::upper_bound(points.begin(), points.end(), now + std::abs(now) * 1.0e-4f + 1.0e-6f);
        next = it != points.end() ? *it : points.back();
    } else {
        const auto it = std::lower_bound(points.begin(), points.end(), now - std::abs(now) * 1.0e-4f - 1.0e-6f);
        next = it != points.begin() ? *std::prev(it) : points.front();
    }
    if (next == now)
        return;
    context_.settle(id());
    context_.model.beginNudge(id());
    context_.model.set(id(), next);
    context_.model.end(id());
    redraw();
}

bool Tape::onReadout(float x, float y) const {
    // Above the rail, which starts at 34.
    return x < readoutWidth() - context_.px(10.0f) && y > context_.px(12.0f) && y < context_.px(33.0f);
}

// A value of named steps (a synced rate's note values, a choice read on a scale) is chosen from a list of them,
// not typed: the click opens the list with the step that plays ticked. One undo step.
bool Tape::chooseStep() {
    std::vector<GridTick> steps = grid_ ? grid_() : std::vector<GridTick>{};
    if (steps.empty() && info().kind == Kind::choice) {
        for (std::size_t i = 0; i < info().choices.size(); ++i)
            steps.push_back({static_cast<float>(i), std::string(info().choices[i])});
    }
    // A numeric grid with no names supplies snap points only. Its readout still takes typed values.
    if (std::none_of(steps.begin(), steps.end(), [](const GridTick& t) { return !t.label.empty(); }))
        return false;
    const float now = value();
    std::size_t current = 0;
    for (std::size_t i = 1; i < steps.size(); ++i)
        if (std::abs(steps[i].value - now) < std::abs(steps[current].value - now))
            current = i;
    visage::PopupMenu menu;
    for (std::size_t i = 0; i < steps.size(); ++i)
        menu.addOption(static_cast<int>(i), steps[i].label).select(i == current);
    menu.onSelection() = [this, steps](int index) {
        if (index < 0 || index >= static_cast<int>(steps.size()))
            return;
        context_.settle(id());
        context_.model.begin(id());
        context_.model.set(id(), steps[static_cast<std::size_t>(index)].value);
        context_.model.end(id());
        redraw();
    };
    context_.showMenu(menu, *this);
    return true;
}

void Tape::typeValue() {
    if (!context_.editText)
        return;
    context_.editText(*this, -context_.px(7.0f), context_.px(10.0f), readoutWidth() - context_.px(4.0f),
                      context_.px(24.0f), drawnText_, 15.0f, [this](const std::string& typed) {
                          std::optional<float> real;
                          if (grid_) { // a named step: "1/8", "2 Bars"
                              const auto fold = [](std::string v) {
                                  for (auto& c : v)
                                      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                                  return v;
                              };
                              for (const auto& t : grid_()) {
                                  if (!t.label.empty() && fold(t.label) == fold(typed))
                                      real = t.value;
                              }
                          }
                          if (!real)
                              real = context_.model.parse(id(), typed);
                          if (!real)
                              return; // unreadable: leave the value as it was
                          context_.settle(id());
                          context_.model.begin(id());
                          context_.model.set(id(), *real);
                          context_.model.end(id());
                          redraw();
                      });
}

float Tape::modKey() const {
    auto& m = context_.model;
    float key = static_cast<float>(context_.hoverSource) * 7.0f + (context_.dragSource != kNoSource ? 0.5f : 0.0f) +
                (depthDrag_ ? 0.25f : 0.0f);
    if (const auto* landing = context_.landingTarget(); landing != nullptr && landing->frame == this)
        key += 100.0f;
    // Routes wired on their sources' own pages can reach controls that are not matrix destinations.
    key += m.wiredKey();
    if (!isDest_)
        return key;
    for (int i = 0; i < m.routeSlots(); ++i) {
        const Route slot = m.route(i);
        if (slot.source != kNoSource && slot.dest == id())
            key += static_cast<float>(i + 1) * 13.0f + static_cast<float>(slot.source) * 3.0f + slot.amount * 31.0f;
    }
    return key;
}

float Tape::toTape(float real) const {
    const auto& s = info();
    return log_ ? std::log2(std::max(real, s.min) / s.min) : real * mul_;
}

float Tape::fromTape(float tape) const {
    const auto& s = info();
    return clampReal(log_ ? s.min * std::exp2(tape) : tape / mul_);
}

float Tape::pxPerUnit() const { return context_.px(designPx_); }

std::string Tape::tickLabel(float tape) const {
    const auto& s = info();
    if (tickProvider_)
        return tickProvider_(fromTape(tape));
    if (log_) {
        const float v = s.min * std::exp2(tape);
        char buf[24];
        if (s.unit == "s") {
            if (v < 0.9995f)
                std::snprintf(buf, sizeof buf, "%gms", static_cast<double>(std::round(v * 1000.0f)));
            else
                std::snprintf(buf, sizeof buf, "%gs", static_cast<double>(std::round(v * 10.0f) / 10.0f));
        } else if (v >= 999.5f) {
            std::snprintf(buf, sizeof buf, "%gk", static_cast<double>(std::round(v / 100.0f) / 10.0f));
        } else {
            std::snprintf(buf, sizeof buf, "%g", static_cast<double>(std::round(v * 10.0f) / 10.0f));
        }
        return buf;
    }
    const int decimals = major_ >= 1.0f ? 0 : (major_ >= 0.1f ? 1 : 2);
    std::string out = trimNumber(std::abs(tape) < 1.0e-4f ? 0.0f : tape, decimals);
    if (s.min < 0.0f && tape > 1.0e-4f)
        out.insert(out.begin(), '+');
    return out;
}

void Tape::endGesture() {
    if (!dragging_ && !coasting_)
        return;
    dragging_ = false;
    coasting_ = false;
    velocity_ = 0.0f;
    context_.model.end(id());
}

bool Tape::mouseWheel(const visage::MouseEvent& e) {
    if (dragging_ || depthDrag_)
        return true; // the hand is on it already
    endGesture();    // a wheel notch during a flick must not nest inside the open gesture
    if (e.isShiftDown())
        return ParamFrame::mouseWheel(e);
    // One tick per notch; a trackpad moves a tick per stretch of travel.
    // A notch is about 1; touchpads (and Windows, which reports no separate precise delta) send
    // fractions, which add up.
    const bool precise = e.precise_wheel_delta_y != e.wheel_delta_y;
    wheelAccum_ += precise ? e.precise_wheel_delta_y * 4.0f : e.wheel_delta_y;
    while (std::abs(wheelAccum_) >= 1.0f) {
        stepGrid(wheelAccum_ > 0.0f ? 1 : -1);
        wheelAccum_ -= wheelAccum_ > 0.0f ? 1.0f : -1.0f;
    }
    return true;
}

bool Tape::keyPress(const visage::KeyEvent& key) {
    // Only an arrow nudge needs the gesture closed first. Bare modifiers arrive as key presses
    // too, and Shift mid-drag (fine control, crossing the centre notch) must not drop the drag.
    using Key = visage::KeyCode;
    const auto code = key.keyCode();
    const bool arrow = code == Key::Left || code == Key::Right || code == Key::Up || code == Key::Down;
    if (arrow && !key.isMainModifier())
        endGesture();
    if (arrow && !key.isMainModifier() && !key.isShiftDown() && !dragging_) {
        stepGrid(code == Key::Right || code == Key::Up ? 1 : -1);
        return true;
    }
    if (code == Key::Return && key.isShiftDown() && !key.isMainModifier()) {
        if (dragging_ || depthDrag_)
            return true;
        if (coasting_)
            endGesture();
        return ParamFrame::keyPress(key);
    }
    if (code == Key::Return && !key.isRepeat() && !dragging_) {
        if (!chooseStep())
            typeValue();
        return true;
    }
    return ParamFrame::keyPress(key);
}

void Tape::mouseEnter(const visage::MouseEvent& e) {
    ParamFrame::mouseEnter(e);
    context_.hoverParam = static_cast<int>(id());
    setCursorStyle(visage::MouseCursor::HorizontalResize);
}

void Tape::mouseExit(const visage::MouseEvent& e) {
    ParamFrame::mouseExit(e);
    if (context_.hoverParam == static_cast<int>(id()))
        context_.hoverParam = -1;
    setCursorStyle(visage::MouseCursor::Arrow);
}

void Tape::mouseDown(const visage::MouseEvent& e) {
    if (dragging_ || depthDrag_)
        return; // a second button during a drag must not open the gesture twice
    if (coasting_)
        endGesture();
    if (e.shouldTriggerPopup()) {
        showControlMenu(context_, *this, id(), e.position);
        return;
    }
    const bool wasRailClick = railJumped_;
    railJumped_ = false;
    if (e.isAltDown() && isDest_ && context_.selectedSource != kNoSource) {
        // Alt-drag sets how far the selected source moves this control, routing it here if need be.
        auto& m = context_.model;
        // The selected source's route to this control, or a free slot for one: one matrix edit, closed on
        // release, whether it creates the route or only changes its depth.
        depthSlot_ = m.findRoute(context_.selectedSource, id());
        const bool fresh = depthSlot_ < 0;
        for (int i = 0; fresh && i < m.routeSlots() && depthSlot_ < 0; ++i) {
            if (m.route(i).source == kNoSource)
                depthSlot_ = i;
        }
        if (depthSlot_ < 0)
            return; // every slot is in use
        m.beginMatrixEdit();
        if (fresh)
            m.setRoute(depthSlot_, Route{context_.selectedSource, id(), 0.0f});
        createdRoute_ = fresh;
        depthRoute_ = m.route(depthSlot_);
        depthDrag_ = true;
        button_ = e.button_id;
        lastX_ = e.position.x;
        lastY_ = e.position.y;
        redraw();
        return;
    }
    if (e.repeatClickCount() >= 2) {
        if (wasRailClick) {
            // The first click of this double-click already moved the value: the reset joins
            // that step, so one Undo goes back to where it was before either.
            context_.model.beginJoined(id());
            context_.model.set(id(), info().def);
            context_.model.end(id());
            redraw();
        } else {
            commit(info().def);
        }
        return;
    }
    dragging_ = true;
    button_ = e.button_id;
    velocity_ = 0.0f;
    pulled_ = 0.0f;
    dragTape_ = toTape(value());
    lastX_ = e.position.x;
    lastY_ = e.position.y;
    pressX_ = e.position.x;
    pressY_ = e.position.y;
    readoutPress_ = onReadout(e.position.x, e.position.y);
    context_.model.begin(id());
    // On the rail the value goes straight to where the pointer is.
    railDrag_ = e.position.x <= railWidth() + context_.px(4.0f) && e.position.y >= context_.px(34.0f);
    if (railDrag_ && !railPress_.keep(context_, e.position))
        toRail(e.position.x, e.isShiftDown());
    redraw();
}

void Tape::toRail(float x, bool free) {
    const float real = railReal(x / railWidth());
    context_.model.set(id(), free ? real : snap(real));
}

void Tape::mouseDrag(const visage::MouseEvent& e) {
    const float fine = e.isShiftDown() ? kFine : 1.0f;
    const float dx = e.position.x - lastX_;
    const float dy = e.position.y - lastY_;
    if (depthDrag_) {
        lastX_ = e.position.x;
        lastY_ = e.position.y;
        Route slot = context_.model.route(depthSlot_);
        if (slot.source != depthRoute_.source || slot.dest != depthRoute_.dest) {
            depthDrag_ = false; // the matrix was replaced underneath (a preset, an undo): let go
            button_ = visage::kMouseButtonNone;
            context_.model.endMatrixEdit();
            redraw();
            return;
        }
        slot.amount = std::clamp(slot.amount + (dx - dy) / context_.px(170.0f) * fine, -1.0f, 1.0f);
        context_.model.setRoute(depthSlot_, slot);
        redraw();
        return;
    }
    if (!dragging_)
        return;
    if (readoutPress_ && std::hypot(e.position.x - pressX_, e.position.y - pressY_) < context_.px(3.0f))
        return; // still a click on the number: nothing moves until it is clearly a drag
    lastX_ = e.position.x;
    lastY_ = e.position.y;
    if (railDrag_) {
        if (!railPress_.rests(e.position))
            toRail(e.position.x, e.isShiftDown());
        redraw();
        return;
    }

    const auto& s = info();
    const float lo = toTape(s.min), hi = toTape(s.max);
    // Sideways the tape follows the pointer one-to-one; vertically the full range is one hand-span.
    // The un-snapped position is kept separately so a detent can never trap small movements.
    // A compact tape has no scale to pull, so sideways is like the rail under it: right is up.
    const float pulled = (compact_ ? dx : -dx) / pxPerUnit() * fine;
    dragTape_ = std::clamp(dragTape_ + pulled - dy / context_.px(kDragRange) * (hi - lo) * fine, lo, hi);
    float real = fromTape(dragTape_);
    if (!e.isShiftDown())
        real = snap(real); // the index lands on a tick; Shift moves freely between them
    context_.model.set(id(), real);

    if (std::abs(dx) > std::abs(dy))
        pulled_ += pulled;
    else
        pulled_ = velocity_ = 0.0f;
    redraw();
}

void Tape::cancelPress() {
    button_ = visage::kMouseButtonNone;
    readoutPress_ = railDrag_ = railJumped_ = false;
    railPress_ = {};
    if (depthDrag_) {
        depthDrag_ = false;
        if (createdRoute_ && context_.model.route(depthSlot_) == depthRoute_)
            context_.model.setRoute(depthSlot_, Route{});
        context_.model.endMatrixEdit();
    }
    endGesture();
}

void Tape::mouseUp(const visage::MouseEvent& e) {
    if (e.isCancelled()) {
        cancelPress();
        redraw();
        return;
    }
    if (e.button_id != button_)
        return;
    coastFree_ = e.isShiftDown();
    if (depthDrag_) {
        depthDrag_ = false;
        button_ = visage::kMouseButtonNone;
        // A depth dragged back to nothing leaves no route behind.
        const Route slot = context_.model.route(depthSlot_);
        if (slot.source == depthRoute_.source && slot.dest == depthRoute_.dest && std::abs(slot.amount) < 0.005f)
            context_.model.setRoute(depthSlot_, Route{});
        context_.model.endMatrixEdit();
        redraw();
        return;
    }
    if (!dragging_)
        return;
    dragging_ = false;
    button_ = visage::kMouseButtonNone;
    const bool onRail = railDrag_;
    railDrag_ = false;
    const bool typed = readoutPress_ && std::hypot(lastX_ - pressX_, lastY_ - pressY_) < context_.px(3.0f);
    readoutPress_ = false;
    if (typed) { // a click, not a drag, on the number: type a value
        velocity_ = 0.0f;
        context_.model.end(id());
        if (!chooseStep())
            typeValue();
        return;
    }
    railJumped_ = onRail;
    if (onRail && railPress_.lift(false))
        toRail(railPress_.from().x, e.isShiftDown());
    const float limit = context_.px(2600.0f) / pxPerUnit();
    velocity_ = std::clamp(velocity_, -limit, limit);
    if (!onRail && !compact_ && std::abs(velocity_) * pxPerUnit() > context_.px(340.0f)) {
        coasting_ = true; // the gesture stays open until the tape comes to rest
        coastValue_ = value();
        return;
    }
    velocity_ = 0.0f;
    context_.model.end(id());
    redraw();
}

void Tape::tick() {
    if (!isDrawing()) {
        if (dragging_ || coasting_ || depthDrag_)
            cancelPress();
        primed_ = false;
        return;
    }
    bool moving = false;
    const bool firstTick = !primed_;
    if (dragging_) {
        // Speed is measured per frame, so a hand that stops before letting go leaves no momentum.
        velocity_ = lerp(velocity_, pulled_ / std::max(context_.dt, 1.0f / 240.0f), 0.6f);
        pulled_ = 0.0f;
    }
    if (coasting_ && value() != coastValue_) {
        // Something else moved the parameter (a preset, undo, automation, another control): let go.
        endGesture();
    }
    if (coasting_) {
        // The glide runs on an unsnapped position and lands each frame on a tick, so it steps
        // through them and comes to rest on one.
        const auto& range = info();
        dragTape_ = std::clamp(dragTape_ + velocity_ * context_.dt, toTape(range.min), toTape(range.max));
        const float real = coastFree_ ? fromTape(dragTape_) : snap(fromTape(dragTape_));
        context_.model.set(id(), real);
        coastValue_ = value();
        velocity_ *= std::exp2(-context_.dt / 0.09f);
        const auto& s = info();
        if (std::abs(velocity_) * pxPerUnit() < context_.px(14.0f) || real <= s.min || real >= s.max)
            endGesture();
        moving = true;
    }

    const float target = toTape(value());
    if (!primed_ || dragging_ || coasting_) {
        moving = moving || !primed_;
        shown_.snap(target);
        primed_ = true;
    } else {
        shown_.target = target;
        moving = shown_.step(context_.dt, 0.26f, 0.9f, 0.002f) || moving;
    }

    hover_.target = active() || dragging_ ? 1.0f : 0.0f;
    grab_.target = dragging_ || coasting_ ? 1.0f : 0.0f;
    moving = hover_.step(context_.dt, 0.05f) || moving;
    moving = grab_.step(context_.dt, 0.06f) || moving;

    if (live_) {
        const float lv = toTape(live_());
        if (std::abs(lv - drawnLive_) * pxPerUnit() > 0.4f)
            moving = true;
    }
    if (textProvider_ && textProvider_(value()) != drawnText_)
        moving = true;
    if (const float key = modKey(); key != modKey_) {
        modKey_ = key;
        moving = true;
    }
    // In the hand it is always fully present, whatever the mode says.
    presence_.target = relevant() || dragging_ || coasting_ || active() ? 1.0f : kOutOfPlay;
    if (firstTick)
        presence_.value = presence_.target;
    presence_.step(context_.dt, 0.07f);
    if (firstTick || std::abs(presence_.value - shownPresence_) > 0.004f) {
        shownPresence_ = presence_.value > 0.996f ? 1.0f : presence_.value;
        setAlphaTransparency(shownPresence_);
        moving = true;
    }
    if (moving)
        redraw();
    ParamFrame::tick();
}

void Tape::paint(visage::Canvas& canvas) {
    const auto& ctx = context_;
    const auto& s = info();
    const float w = width();
    const float hov = hover_.value;

    // Label, then the sources moving this control. A hovered source lights its own tag.
    const auto routes = ctx.model.routesTo(id());
    const std::string heading = depthDrag_ ? std::string(ctx.model.source(ctx.selectedSource).tag) + "  DEPTH" : label_;
    float tagX = caps(canvas, ctx, heading, 0.0f, ctx.px(1.0f), ctx.px(12.0f), lerp(0.5f, 0.85f, hov)) + ctx.px(9.0f);
    if (!depthDrag_) {
        const float tagLimit = readoutWidth() - ctx.px(8.0f);
        // The controller that moves it comes first: a source the player brings from outside.
        if (const float mw = learnMarkWidth(ctx, id()); mw > 0.0f && tagX + mw <= tagLimit)
            tagX += drawLearnMark(canvas, ctx, id(), tagX, ctx.px(1.5f), ctx.px(12.0f)) + ctx.px(7.0f);
        std::size_t drawn = 0;
        for (const RouteView& r : routes) {
            const std::string tag(ctx.model.source(r.source).tag);
            const float tw = capsWidth(ctx, tag, 8.0f);
            const std::size_t after = routes.size() - drawn - 1; // the "+N" for those after this one must fit too
            const float more = after > 0 ? ctx.px(7.0f) + capsWidth(ctx, "+" + std::to_string(after), 8.0f) : 0.0f;
            if (tagX + tw + more > tagLimit)
                break;
            const bool lit = ctx.hoverSource == r.source;
            caps(canvas, ctx, tag, tagX, ctx.px(1.5f), ctx.px(12.0f), lit ? 1.0f : 0.5f, 8.0f, visage::Font::kLeft,
                 0.0f, lit ? ctx.theme.accent : ctx.theme.ink);
            tagX += tw + ctx.px(7.0f);
            ++drawn;
        }
        if (drawn < routes.size())
            caps(canvas, ctx, "+" + std::to_string(routes.size() - drawn), tagX, ctx.px(1.5f), ctx.px(12.0f), 0.5f,
                 8.0f);
    }
    drawnText_ = textProvider_ ? textProvider_(value()) : text();
    if (depthDrag_) {
        char depth[16];
        std::snprintf(depth, sizeof depth, "%+d%%",
                      static_cast<int>(std::lround(ctx.model.route(depthSlot_).amount * 100.0f)));
        drawnText_ = depth;
    }
    // A signed read-out at rest is just zero: "+0" or "-0" reads as a value that is not there.
    const bool signedZero = !drawnText_.empty() && (drawnText_[0] == '+' || drawnText_[0] == '-') &&
                            drawnText_.size() > 1 && drawnText_[1] == '0' &&
                            drawnText_.find_first_of("123456789") == std::string::npos;
    const std::string shownText = signedZero ? drawnText_.substr(1) : drawnText_;
    const auto [number, unit] = splitValue(shownText);
    const float numSize = lerp(19.0f, 20.5f, grab_.value); // the read-out swells a touch while held
    const float numW =
        tabular(canvas, ctx, number, 0.0f, ctx.px(11.0f) - ctx.px(0.75f) * grab_.value, ctx.px(24.0f), numSize, 1.0f);
    if (!unit.empty())
        hba::kit::text(canvas, ctx, unit, numW + ctx.px(5.0f), ctx.px(18.0f), ctx.px(60.0f), ctx.px(14.0f), 10.5f,
                       0.45f);

    // The rail: where the value sits in its whole range, and how far each source reaches from it.
    // Click or drag it to go straight to a value.
    {
        const float rw = railWidth(), ry = ctx.px(42.0f), rh = std::max(1.5f, ctx.px(2.0f));
        const float thin = std::max(1.0f, ctx.px(0.8f));
        const float pos = railNorm(value());
        const float origin = s.min < 0.0f && s.max > 0.0f ? railNorm(0.0f) : 0.0f;
        canvas.setColor(ctx.theme.inkA(lerp(0.13f, 0.22f, hov)));
        canvas.rectangle(0.0f, ry, rw, rh);
        canvas.setColor(ctx.theme.inkA(lerp(0.7f, 0.95f, hov)));
        canvas.rectangle(rw * std::min(origin, pos), ry, std::max(thin, rw * std::abs(pos - origin)), rh);
        vline(canvas, rw * railNorm(s.def), ry - ctx.px(2.0f), ctx.px(2.0f), thin, ctx.theme.inkA(0.4f));
        // Three rows of reach between the read-out's digits (down to 30) and the rail.
        int row = 0;
        for (const RouteView& r : routes) {
            if (r.slot < 0 || !isDest_ || row >= 3)
                continue; // a source wired on its own page keeps its own scale: named above, not drawn here
            // A source that swings both ways reaches both ways; the rest push one way from the value. A route
            // with a response reaches as far as its curve goes, either way.
            const float swing = r.amount * ctx.model.reach(id());
            float lo = ctx.model.source(r.source).bipolar ? -1.0f : 0.0f, hi = 1.0f;
            if (const auto& map = ctx.model.route(r.slot).map; !map.empty()) {
                lo = hi = hba::dsp::evaluateMap(map, 0.0f);
                for (int k = 1; k <= 32; ++k) {
                    const float v = hba::dsp::evaluateMap(map, static_cast<float>(k) / 32.0f);
                    lo = std::min(lo, v);
                    hi = std::max(hi, v);
                }
            }
            if (ctx.model.route(r.slot).via > kNoSource) { // scaled by a second source: down to nothing
                lo = std::min(lo, 0.0f);
                hi = std::max(hi, 0.0f);
            }
            const auto railEnd = [&](float v) {
                if (const auto m = ctx.model.moved(id(), value(), r.amount * v))
                    return railNorm(*m);
                return std::clamp(pos + swing * v, 0.0f, 1.0f);
            };
            const float far = railEnd(hi), near = railEnd(lo);
            const bool lit = ctx.hoverSource == r.source || (depthDrag_ && r.slot == depthSlot_);
            const float yy = ry - ctx.px(3.0f) - ctx.px(3.0f) * static_cast<float>(row++);
            canvas.setColor(lit ? ctx.theme.accent : ctx.theme.inkA(0.62f));
            canvas.rectangle(rw * std::min(near, far), yy, std::max(thin, rw * std::abs(far - near)),
                             std::max(1.0f, ctx.px(1.4f)));
            for (float end : {near, far}) {
                if (end != pos)
                    canvas.rectangle(rw * end - thin * 0.5f, yy - ctx.px(1.5f), thin, ctx.px(4.4f));
            }
        }
        if (live_) {
            const float lv = live_();
            drawnLive_ = toTape(lv); // a compact tape draws the live value only here
            const float lx = rw * railNorm(lv);
            const float d = ctx.px(4.0f);
            canvas.setColor(ctx.theme.bg);
            canvas.circle(lx - d * 0.8f, ry + rh * 0.5f - d * 0.8f, d * 1.6f);
            canvas.setColor(ctx.theme.ink);
            canvas.circle(lx - d * 0.5f, ry + rh * 0.5f - d * 0.5f, d);
        }
        canvas.setColor(ctx.theme.accent);
        canvas.rectangle(rw * pos - ctx.px(0.8f), ry - ctx.px(2.5f), ctx.px(1.6f), rh + ctx.px(4.0f));
    }

    // A carried source can land here: say so, and say when it is about to.
    if (isDest_ && ctx.dragSource != kNoSource) {
        const auto* target = ctx.landingTarget();
        const bool landing = target != nullptr && target->frame == this;
        canvas.setColor(landing ? ctx.theme.accent : ctx.theme.inkA(0.2f));
        canvas.roundedRectangleBorder(-ctx.px(1.0f), -ctx.px(1.0f), w + ctx.px(2.0f), height() + ctx.px(2.0f),
                                      ctx.px(5.0f), ctx.px(landing ? 1.4f : 1.0f));
    }

    if (compact_)
        return;

    const float xw = ctx.px(labelWidth_);
    const float ww = std::max(ctx.px(40.0f), w - xw);
    const float xi = xw + ww * 0.5f;
    const float base = ctx.px(37.0f);
    const float ppu = pxPerUnit();
    const float centre = shown_.value;
    const float lo = toTape(s.min), hi = toTape(s.max);
    const float half = ww * 0.5f / ppu;
    const float line = std::max(1.0f, ctx.px(0.8f));
    const auto edge = [&](float x) { return smoothstep(std::min(x - xw, xw + ww - x) / (0.2f * ww)); };

    // Baseline runs only where the scale exists, so the ends of the range are visible.
    const float bx0 = std::max(xw, xi + (lo - centre) * ppu);
    const float bx1 = std::min(xw + ww, xi + (hi - centre) * ppu);
    if (bx1 > bx0) {
        const unsigned mid = ctx.theme.inkA(lerp(0.22f, 0.34f, hov));
        const unsigned clear = ctx.theme.inkA(0.0f);
        const float fade = 0.2f * ww;
        const float a = std::clamp((bx0 - xw) / fade, 0.0f, 1.0f), b = std::clamp((xw + ww - bx1) / fade, 0.0f, 1.0f);
        canvas.setColor(visage::Brush::linear(visage::Gradient(hba::ui::colour::lerpArgb(clear, mid, a), mid, mid,
                                                               hba::ui::colour::lerpArgb(clear, mid, b)),
                                              {bx0, 0.0f}, {bx1, 0.0f}));
        canvas.rectangle(bx0, base, bx1 - bx0, line);
    }

    const auto drawTick = [&](float tape, bool major, const std::string* named = nullptr) {
        const float x = xi + (tape - centre) * ppu;
        if (x < xw || x > xw + ww)
            return;
        const float a = edge(x);
        const float len = ctx.px(major ? 11.0f : 5.0f);
        canvas.setColor(ctx.theme.inkA((major ? lerp(0.7f, 0.95f, hov) : lerp(0.34f, 0.5f, hov)) * a));
        canvas.rectangle(x - line * 0.5f, base - len, major ? std::max(1.0f, ctx.px(1.0f)) : line, len);
        if (major && std::abs(x - xi) > ctx.px(17.0f)) {
            const float lw = ctx.px(48.0f);
            hba::kit::text(canvas, ctx, named != nullptr ? *named : tickLabel(tape), x - lw * 0.5f,
                           base - ctx.px(27.0f), lw, ctx.px(12.0f), 9.5f, lerp(0.6f, 0.85f, hov) * a, Weight::regular,
                           visage::Font::kCenter);
        }
    };

    // Every tick drawn is a value the scale snaps to.
    const auto named = grid_ ? grid_() : std::vector<GridTick>{};
    if (!named.empty()) {
        for (const auto& t : named)
            drawTick(toTape(t.value), true, &t.label);
    } else if (log_) {
        const float eLo = std::floor(std::log10(s.min)), eHi = std::ceil(std::log10(s.max));
        for (float e = eLo; e <= eHi; e += 1.0f) {
            for (float m : kLogSteps) {
                const float v = m * std::pow(10.0f, e);
                if (v < s.min * 0.999f || v > s.max * 1.001f)
                    continue;
                drawTick(std::log2(v / s.min), m == 1.0f || m == 2.0f || m == 5.0f);
            }
        }
    } else {
        const float first = std::ceil(std::max(lo, centre - half) / minor_ - 1.0e-4f) * minor_;
        const float last = std::min(hi, centre + half);
        for (float t = first; t <= last + 1.0e-4f; t += minor_) {
            const float ratio = t / major_;
            drawTick(t, std::abs(ratio - std::round(ratio)) < 1.0e-3f);
        }
    }

    // Live modulation: a span from where the value is set to where it is right now.
    if (live_) {
        drawnLive_ = toTape(live_());
        const float span = std::clamp((drawnLive_ - centre) * ppu, -ww * 0.5f, ww * 0.5f);
        if (std::abs(span) > ctx.px(1.5f)) {
            canvas.setColor(ctx.theme.inkA(0.9f));
            canvas.rectangle(std::min(xi, xi + span), base + ctx.px(3.0f), std::abs(span), ctx.px(2.0f));
            canvas.rectangle(xi + span - line * 0.5f, base - ctx.px(1.0f), line, ctx.px(7.0f));
        }
    }

    const float grab = grab_.value;
    if (hov > 0.01f) {
        canvas.setColor(ctx.theme.accentA(0.22f * hov + 0.18f * grab));
        canvas.rectangle(xi - ctx.px(2.5f), ctx.px(2.0f), ctx.px(5.0f), base + ctx.px(5.0f));
    }
    const float iw = ctx.px(lerp(1.4f, 2.0f, grab));
    canvas.setColor(ctx.theme.accent);
    canvas.rectangle(xi - iw * 0.5f, ctx.px(1.0f), iw, base + ctx.px(7.0f));
    const float tri = ctx.px(lerp(4.0f, 5.0f, grab));
    canvas.triangle(xi - tri, 0.0f, xi + tri, 0.0f, xi, tri * 1.25f);
}

TokenRow::TokenRow(Context& context, int id, float designSize, float designGap, float designPitch)
    : ParamFrame(context, id) {
    std::vector<std::string> items;
    for (auto c : info().choices)
        items.emplace_back(c);
    strip_.setItems(std::move(items));
    strip_.setStyle(designSize, designGap, designPitch);
}

float TokenRow::preferredHeight(float width) {
    strip_.layout(context_, width);
    return strip_.contentHeight(context_);
}

void TokenRow::resized() { strip_.layout(context_, width(), {}, height()); }

void TokenRow::tick() {
    if (!isDrawing())
        return;
    strip_.layout(context_, width(), {}, height());
    if (strip_.step(context_, static_cast<int>(std::lround(value()))) || relevant() != drawnRelevant_)
        redraw();
    ParamFrame::tick();
}

void TokenRow::mouseDown(const visage::MouseEvent& e) {
    if (e.shouldTriggerPopup())
        return showControlMenu(context_, *this, id(), e.position);
    if (!press_.keep(context_, e))
        pickAt(e.position);
}

void TokenRow::mouseUp(const visage::MouseEvent& e) {
    if (const auto press = press_.lift(*this, e))
        pickAt(press->position);
}

void TokenRow::pickAt(visage::Point at) {
    const int idx = strip_.hit(at.x, at.y);
    if (idx >= 0 && idx != static_cast<int>(std::lround(value())))
        commit(static_cast<float>(idx));
}

void TokenRow::mouseMove(const visage::MouseEvent& e) {
    const int idx = strip_.hit(e.position.x, e.position.y);
    if (idx != strip_.hover()) {
        strip_.setHover(idx);
        setCursorStyle(idx >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
        redraw();
    }
}

void TokenRow::mouseExit(const visage::MouseEvent& e) {
    ParamFrame::mouseExit(e);
    strip_.setHover(-1);
    setCursorStyle(visage::MouseCursor::Arrow);
}

void TokenRow::paint(visage::Canvas& canvas) {
    drawnRelevant_ = relevant();
    strip_.draw(canvas, context_, static_cast<int>(std::lround(value())), drawnRelevant_ ? 1.0f : 0.35f);
    if (const float mw = learnMarkWidth(context_, id()); mw > 0.0f) {
        const auto at = strip_.after(context_);
        drawLearnMark(canvas, context_, id(), std::min(at.x(), width() - mw), at.y(), at.height());
    }
}

ChoiceRow::ChoiceRow(Context& context, std::function<std::vector<std::string>()> items, std::function<int()> selected,
                     std::function<void(int)> pick, float designSize, float designGap, float designPitch)
    : context_(context), items_(std::move(items)), selected_(std::move(selected)), pick_(std::move(pick)) {
    strip_.setStyle(designSize, designGap, designPitch);
    refresh();
    context_.live.push_back(this);
}

ChoiceRow::~ChoiceRow() { std::erase(context_.live, static_cast<Live*>(this)); }

void ChoiceRow::pickAt(int index) {
    if (index >= 0 && pick_ && (!selected_ || index != selected_()))
        pick_(index);
}

void ChoiceRow::refresh() {
    auto now = items_ ? items_() : std::vector<std::string>{};
    if (now == shown_)
        return;
    shown_ = now;
    strip_.setItems(std::move(now));
    strip_.layout(context_, width());
    // The hotspots read their names as they tick: only a change in how many there are rebuilds them (and takes the
    // keyboard off the row).
    if (spots_.size() != shown_.size()) {
        for (auto& spot : spots_)
            removeChild(spot.get());
        spots_.clear();
        row_.clear();
        for (std::size_t i = 0; i < shown_.size(); ++i) {
            const int index = static_cast<int>(i);
            auto spot = std::make_unique<Hotspot>(
                context_,
                [this, index] {
                    const auto at = static_cast<std::size_t>(index);
                    const std::string& name = at < shown_.size() ? shown_[at] : std::string();
                    return selected_ && selected_() == index ? name + ", selected" : name;
                },
                [this, index] { pickAt(index); });
            spot->setRow(&row_);
            addChild(spot.get());
            row_.push_back(spot.get());
            spots_.push_back(std::move(spot));
        }
    }
    placeSpots();
    redraw();
}

void ChoiceRow::placeSpots() {
    for (std::size_t i = 0; i < spots_.size(); ++i) {
        const auto cell = strip_.cell(static_cast<int>(i));
        // A finger's cell reaches past the row, which takes the press: its place is the part over the row.
        spots_[i]->setBounds(context_.touch ? cell.intersection(localBounds()) : cell);
    }
}

float ChoiceRow::preferredHeight(float width) {
    refresh();
    strip_.layout(context_, width);
    return strip_.contentHeight(context_);
}

void ChoiceRow::resized() {
    strip_.layout(context_, width(), {}, height());
    placeSpots();
}

void ChoiceRow::tick() {
    if (!isDrawing())
        return;
    refresh();
    strip_.layout(context_, width(), {}, height());
    placeSpots();
    for (auto& spot : spots_)
        spot->sync();
    if (strip_.step(context_, selected_ ? selected_() : -1))
        redraw();
}

void ChoiceRow::draw(visage::Canvas& canvas) { strip_.draw(canvas, context_, selected_ ? selected_() : -1); }

void ChoiceRow::mouseDown(const visage::MouseEvent& e) {
    if (e.shouldTriggerPopup())
        return;
    pickAt(strip_.hit(e.position.x, e.position.y));
}

void ChoiceRow::mouseMove(const visage::MouseEvent& e) {
    const int idx = strip_.hit(e.position.x, e.position.y);
    if (idx != strip_.hover()) {
        strip_.setHover(idx);
        setCursorStyle(idx >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
        redraw();
    }
}

void ChoiceRow::mouseExit(const visage::MouseEvent&) {
    strip_.setHover(-1);
    setCursorStyle(visage::MouseCursor::Arrow);
    redraw();
}

Toggle::Toggle(Context& context, int id, std::string label) : ParamFrame(context, id), label_(std::move(label)) {}

void Toggle::tick() {
    if (!isDrawing()) {
        primed_ = false;
        return;
    }
    knob_.target = value() >= 0.5f ? 1.0f : 0.0f;
    if (!primed_) {
        knob_.snap(knob_.target);
        primed_ = true;
        redraw();
    }
    hover_.target = active() ? 1.0f : 0.0f;
    const bool a = knob_.step(context_.dt, 0.2f, 0.78f);
    const bool b = hover_.step(context_.dt, 0.05f);
    if (a || b || relevant() != drawnRelevant_)
        redraw();
    ParamFrame::tick();
}

void Toggle::paint(visage::Canvas& canvas) {
    const auto& ctx = context_;
    drawnRelevant_ = relevant();
    const float dim = drawnRelevant_ ? 1.0f : 0.35f;
    const float k = std::clamp(knob_.value, -0.15f, 1.15f);
    const float on = std::clamp(k, 0.0f, 1.0f);
    const float pw = ctx.px(24.0f), ph = ctx.px(13.0f);
    const float y = (height() - ph) * 0.5f;
    canvas.setColor(ctx.theme.inkA(on * dim));
    canvas.roundedRectangle(0.0f, y, pw, ph, ph * 0.5f);
    canvas.setColor(ctx.theme.inkA(lerp(0.42f + 0.25f * hover_.value, 1.0f, on) * dim));
    canvas.roundedRectangleBorder(0.0f, y, pw, ph, ph * 0.5f, std::max(1.0f, ctx.px(0.9f)));
    const float d = ctx.px(8.8f);
    const float kx = lerp(ctx.px(2.1f), pw - d - ctx.px(2.1f), k);
    canvas.setColor(hba::ui::colour::lerpArgb(ctx.theme.inkA((0.55f + 0.3f * hover_.value) * dim), ctx.theme.bg, on));
    canvas.circle(kx, y + (ph - d) * 0.5f, d);
    hba::kit::text(canvas, ctx, label_, ctx.px(34.0f), 0.0f, width() - ctx.px(34.0f), height(), 12.0f,
                   lerp(0.45f + 0.25f * hover_.value, 0.92f, on) * dim);
    if (const float mw = learnMarkWidth(ctx, id()); mw > 0.0f) {
        const float x = ctx.px(34.0f) + textWidth(ctx, label_, 12.0f) + ctx.px(8.0f);
        drawLearnMark(canvas, ctx, id(), std::min(x, width() - mw), 0.0f, height());
    }
}

TabRow::TabRow(Context& context, std::vector<std::string> items, std::function<int()> selected,
               std::function<void(int)> onSelect, float designSize, float designGap)
    : context_(context), selected_(std::move(selected)), onSelect_(std::move(onSelect)) {
    strip_.setItems(std::move(items));
    strip_.setStyle(designSize, designGap, 24.0f);
    setAcceptsKeystrokes(true);
    context_.live.push_back(this);
}

TabRow::~TabRow() { std::erase(context_.live, static_cast<Live*>(this)); }

void TabRow::tick() {
    if (!isDrawing())
        return;
    strip_.layout(context_, across(), width(), height());
    const int sel = selected_ ? selected_() : -1;
    if (strip_.step(context_, sel) || sel != drawn_)
        redraw();
}

void TabRow::draw(visage::Canvas& canvas) {
    drawn_ = selected_ ? selected_() : -1;
    strip_.draw(canvas, context_, drawn_);
    if (focusCue_.visible)
        hba::ui::drawKeyboardFocus(canvas, *this, context_.scale);
}

void TabRow::mouseDown(const visage::MouseEvent& e) {
    const int idx = strip_.hit(e.position.x, e.position.y);
    if (idx >= 0 && onSelect_)
        onSelect_(idx);
}

bool TabRow::keyPress(const visage::KeyEvent& key) {
    if (key.isMainModifier() || focusCue_.byClick || !onSelect_)
        return false;
    const int n = static_cast<int>(strip_.items().size());
    if (n <= 1)
        return false;
    const int cur = std::clamp(selected_ ? selected_() : 0, 0, n - 1);
    using Key = visage::KeyCode;
    const auto code = key.keyCode();
    if (code == Key::Left || code == Key::Up) {
        onSelect_((cur + n - 1) % n);
        return true;
    }
    if (code == Key::Right || code == Key::Down || code == Key::Space || code == Key::Return) {
        onSelect_((cur + 1) % n);
        return true;
    }
    return false;
}

void TabRow::mouseMove(const visage::MouseEvent& e) {
    const int idx = strip_.hit(e.position.x, e.position.y);
    if (idx != strip_.hover()) {
        strip_.setHover(idx);
        setCursorStyle(idx >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
        redraw();
    }
}

void TabRow::mouseExit(const visage::MouseEvent&) {
    strip_.setHover(-1);
    setCursorStyle(visage::MouseCursor::Arrow);
    redraw();
}

TextButton::TextButton(Context& context, std::string label, std::function<void()> onClick, float designSize)
    : context_(context), label_(std::move(label)), onClick_(std::move(onClick)), size_(designSize) {
    setName(label_);
    setAcceptsKeystrokes(true);
    context_.live.push_back(this);
}

TextButton::~TextButton() { std::erase(context_.live, static_cast<Live*>(this)); }

void TextButton::setLabel(std::string label) {
    if (label == label_)
        return;
    if (name() == label_) // a name set apart from the label ("Preset") is kept
        setName(label);
    label_ = std::move(label);
    redraw();
}

void TextButton::setEnabled(bool enabled) {
    if (enabled == enabled_)
        return;
    enabled_ = enabled;
    setAcceptsKeystrokes(enabled);
    redraw();
}

void TextButton::setActive(bool active) {
    if (active == active_)
        return;
    active_ = active;
    redraw();
}

void TextButton::tick() {
    hover_.target = hovered_ && enabled_ ? 1.0f : 0.0f;
    press_.target = 0.0f;
    const bool a = hover_.step(context_.dt, 0.05f);
    const bool b = press_.step(context_.dt, 0.09f);
    if (a || b)
        redraw();
}

void TextButton::setLook(Look look) {
    if (look == look_)
        return;
    look_ = look;
    redraw();
}

void TextButton::draw(visage::Canvas& canvas) {
    if (look_ != Look::text) {
        const auto& t = context_.theme;
        const float h = hover_.value * (enabled_ ? 1.0f : 0.0f), r = context_.px(5.0f);
        const float line = std::max(1.0f, context_.px(1.0f));
        if (look_ == Look::primary && enabled_) {
            canvas.setColor(t.accentA((0.16f + 0.1f * h) * (1.0f - 0.4f * press_.value)));
            canvas.roundedRectangle(0.0f, 0.0f, width(), height(), r);
            canvas.setColor(t.accentA(0.75f + 0.25f * h));
        } else {
            canvas.setColor(t.inkA(enabled_ ? 0.22f + 0.2f * h : 0.1f));
        }
        canvas.roundedRectangleBorder(0.0f, 0.0f, width(), height(), r, line);
        const float a = (enabled_ ? lerp(0.85f, 1.0f, h) : 0.3f) * (1.0f - 0.25f * press_.value);
        const float inset = context_.px(10.0f), chevron = menu_ ? context_.px(14.0f) : 0.0f;
        text(canvas, context_, label_, inset, 0.0f, width() - 2.0f * inset - chevron, height(), size_, a,
             Weight::medium, just_);
        if (menu_) {
            const float cx = width() - inset - context_.px(3.5f), cy = height() * 0.5f;
            const float th = context_.px(1.2f);
            canvas.setColor(t.inkA(0.5f + 0.4f * h));
            canvas.segment(cx - context_.px(3.5f), cy - context_.px(2.0f), cx, cy + context_.px(2.0f), th, true);
            canvas.segment(cx, cy + context_.px(2.0f), cx + context_.px(3.5f), cy - context_.px(2.0f), th, true);
        }
        if (focusCue_.visible)
            hba::ui::drawKeyboardFocus(canvas, *this, context_.scale);
        return;
    }
    const float rest = !enabled_ ? 0.18f : (active_ ? 1.0f : 0.42f);
    const float a = lerp(rest, 1.0f, hover_.value) * (1.0f - 0.35f * press_.value);
    text(canvas, context_, label_, 0.0f, 0.0f, width(), height(), size_, a, active_ ? Weight::medium : weight_, just_);
    if (focusCue_.visible)
        hba::ui::drawKeyboardFocus(canvas, *this, context_.scale);
}

void TextButton::mouseEnter(const visage::MouseEvent&) {
    hovered_ = true;
    if (enabled_)
        setCursorStyle(visage::MouseCursor::Pointing);
}

void TextButton::mouseExit(const visage::MouseEvent&) {
    hovered_ = false;
    setCursorStyle(visage::MouseCursor::Arrow);
}

void TextButton::mouseDown(const visage::MouseEvent& e) {
    if (!enabled_)
        return;
    if (e.shouldTriggerPopup() || e.isRightButton()) {
        if (onRight_)
            onRight_();
        return;
    }
    // A button with a second action acts on release: a finger held on it opens that action instead, and the
    // cancelled release a hold sends must leave the first undone.
    if (onRight_) {
        armed_ = true;
        finger_.keep(context_, e);
        press_.snap(1.0f);
        redraw();
        return;
    }
    activate();
}

void TextButton::mouseUp(const visage::MouseEvent& e) {
    const bool armed = std::exchange(armed_, false);
    const bool lifted = context_.touch ? finger_.lift(*this, e).has_value()
                                       : !e.isCancelled() && e.position.x >= 0.0f && e.position.y >= 0.0f &&
                                             e.position.x < width() && e.position.y < height();
    if (armed && lifted)
        activate();
}

void TextButton::activate() {
    if (!enabled_)
        return;
    press_.snap(1.0f);
    redraw();
    if (onClick_)
        onClick_();
}

// Return or Space presses it; with Shift, its secondary action (what a right-click opens).
bool TextButton::keyPress(const visage::KeyEvent& key) {
    if (!enabled_ || key.isMainModifier() || focusCue_.byClick) // after a click, Space is the host's
        return false;
    if (key.keyCode() != visage::KeyCode::Return && key.keyCode() != visage::KeyCode::Space)
        return false;
    if (!key.isRepeat()) {
        if (key.isShiftDown() && onRight_)
            onRight_();
        else
            activate();
    }
    return true;
}

EnvGraph::EnvGraph(Context& context, std::array<int, 4> adsr, std::function<float()> liveLevel)
    : context_(context), ids_(adsr), live_(std::move(liveLevel)) {
    context_.live.push_back(this);
}

EnvGraph::~EnvGraph() {
    finishDrag();
    std::erase(context_.live, static_cast<Live*>(this));
}

void EnvGraph::finishDrag() {
    if (drag_ < 0)
        return;
    if (drag_ == 0)
        context_.model.end(ids_[0]);
    else
        context_.model.endPair(ids_[drag_ == 1 ? 1 : 3], ids_[2]);
    drag_ = -1;
}

float EnvGraph::timeNorm(int id) const {
    const auto& s = context_.model.param(id);
    return hba::core::toNormalisedLogSkew(context_.model.get(id), s.min, s.max, s.def, s.skew, true);
}

EnvGraph::Geometry EnvGraph::geometry() const {
    Geometry g{};
    g.x0 = context_.px(4.0f);
    g.y0 = context_.px(6.0f);
    g.w = width() - context_.px(8.0f);
    g.h = height() - context_.px(12.0f);
    const float seg = 0.27f * g.w;
    g.xa = g.x0 + g.w * 0.015f + seg * timeNorm(ids_[0]);
    g.xd = g.xa + g.w * 0.03f + seg * timeNorm(ids_[1]);
    g.xr = g.x0 + g.w;
    g.xs = g.xr - g.w * 0.03f - seg * timeNorm(ids_[3]);
    g.ys = g.y0 + g.h * (1.0f - std::clamp(context_.model.get(ids_[2]), 0.0f, 1.0f));
    return g;
}

int EnvGraph::nodeAt(float x, float y) const {
    const Geometry g = geometry();
    const float reach = context_.px(11.0f);
    const std::array<std::pair<float, float>, 3> nodes{{{g.xa, g.y0}, {g.xd, g.ys}, {g.xs, g.ys}}};
    int best = -1;
    float bestD = reach * reach;
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        const float dx = x - nodes[i].first, dy = y - nodes[i].second;
        const float d = dx * dx + dy * dy;
        if (d < bestD) {
            bestD = d;
            best = static_cast<int>(i);
        }
    }
    return best;
}

void EnvGraph::tick() {
    if (!isDrawing())
        return;
    bool moving = false;
    for (std::size_t i = 0; i < nodeGlow_.size(); ++i) {
        const int idx = static_cast<int>(i);
        nodeGlow_[i].target = idx == drag_ ? 1.0f : (idx == hover_ ? 0.6f : 0.0f);
        moving = nodeGlow_[i].step(context_.dt, 0.05f) || moving;
    }
    for (std::size_t i = 0; i < ids_.size(); ++i)
        moving = moving || context_.model.get(ids_[i]) != drawn_[i];
    if (live_ && std::abs(live_() - drawnLive_) > 0.004f)
        moving = true;
    const bool plays = std::ranges::any_of(ids_, [this](int id) { return context_.model.inPlay(id); });
    presence_.target = plays || drag_ >= 0 || hover_ >= 0 ? 1.0f : kOutOfPlay;
    if (presence_.step(context_.dt, 0.07f)) {
        setAlphaTransparency(presence_.value > 0.996f ? 1.0f : presence_.value);
        moving = true;
    }
    if (moving)
        redraw();
}

void EnvGraph::draw(visage::Canvas& canvas) {
    const auto& ctx = context_;
    for (std::size_t i = 0; i < ids_.size(); ++i)
        drawn_[i] = ctx.model.get(ids_[i]);
    const Geometry g = geometry();
    const float bottom = g.y0 + g.h;
    const float line = std::max(1.0f, ctx.px(0.7f));

    for (int k = 0; k <= 4; ++k)
        vline(canvas, g.x0 + g.w * static_cast<float>(k) / 4.0f, g.y0, g.h, line, ctx.theme.inkA(0.07f));
    hline(canvas, g.x0, bottom, g.w, line, ctx.theme.inkA(0.25f));

    visage::Path path;
    path.moveTo(g.x0, bottom);
    path.lineTo(g.xa, g.y0);
    path.quadraticTo(g.xa + (g.xd - g.xa) * 0.22f, g.ys, g.xd, g.ys);
    path.lineTo(g.xs, g.ys);
    path.quadraticTo(g.xs + (g.xr - g.xs) * 0.22f, bottom, g.xr, bottom);
    visage::Path area = path;
    area.close();
    canvas.setColor(visage::Brush::vertical(visage::Gradient(ctx.theme.inkA(0.085f), ctx.theme.inkA(0.01f))));
    canvas.fill(area, 0.0f, 0.0f, width(), height());
    canvas.setColor(ctx.theme.ink);
    canvas.stroke(path, 0.0f, 0.0f, width(), height(), ctx.px(1.4f));

    if (live_) {
        drawnLive_ = std::clamp(live_(), 0.0f, 1.0f);
        if (drawnLive_ > 0.004f) {
            const float y = g.y0 + g.h * (1.0f - drawnLive_);
            hline(canvas, g.x0, y, g.w, line, ctx.theme.accentA(0.55f));
            canvas.setColor(ctx.theme.accent);
            const float d = ctx.px(5.0f);
            canvas.circle(g.x0 - d * 0.5f, y - d * 0.5f, d);
        }
    }

    const std::array<std::pair<float, float>, 3> nodes{{{g.xa, g.y0}, {g.xd, g.ys}, {g.xs, g.ys}}};
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        const float glow = nodeGlow_[i].value;
        const float r = ctx.px(lerp(3.4f, 5.0f, glow));
        if (glow > 0.01f) {
            canvas.setColor(ctx.theme.inkA(0.14f * glow));
            canvas.circle(nodes[i].first - r * 2.2f, nodes[i].second - r * 2.2f, r * 4.4f);
        }
        canvas.setColor(hba::ui::colour::lerpArgb(ctx.theme.bg, ctx.theme.ink, glow));
        canvas.circle(nodes[i].first - r, nodes[i].second - r, 2.0f * r);
        canvas.setColor(ctx.theme.ink);
        canvas.ring(nodes[i].first - r, nodes[i].second - r, 2.0f * r, ctx.px(1.3f));
    }
}

void EnvGraph::mouseDown(const visage::MouseEvent& e) {
    if (drag_ >= 0)
        return; // a second button mid-drag must not open the gesture twice
    const int node = nodeAt(e.position.x, e.position.y);
    if (node < 0)
        return;
    if (e.shouldTriggerPopup()) {
        if (node == 0)
            return showControlMenu(context_, *this, ids_[0], e.position);
        return showAxesMenu(context_, *this, ids_[node == 1 ? 1 : 3], ids_[2], e.position);
    }
    drag_ = node;
    button_ = e.button_id;
    for (int id : ids_)
        context_.settle(id); // a tape still gliding on one of these lets go first
    lastX_ = e.position.x;
    lastY_ = e.position.y;
    if (drag_ == 0)
        context_.model.begin(ids_[0]);
    else
        context_.model.beginPair(ids_[drag_ == 1 ? 1 : 3], ids_[2]);
    redraw();
}

void EnvGraph::mouseDrag(const visage::MouseEvent& e) {
    if (drag_ < 0)
        return;
    const Geometry g = geometry();
    const float fine = e.isShiftDown() ? kFine : 1.0f;
    const float dn = (e.position.x - lastX_) / (0.27f * g.w) * fine;
    const float dv = -(e.position.y - lastY_) / g.h * fine;
    lastX_ = e.position.x;
    lastY_ = e.position.y;
    const auto nudgeTime = [&](int id, float delta) {
        const auto& s = context_.model.param(id);
        const float n = hba::core::toNormalisedLogSkew(context_.model.get(id), s.min, s.max, s.def, s.skew, true);
        context_.model.set(
            id, hba::core::fromNormalisedLogSkew(std::clamp(n + delta, 0.0f, 1.0f), s.min, s.max, s.def, s.skew, true));
    };
    if (drag_ == 0) {
        nudgeTime(ids_[0], dn);
    } else {
        nudgeTime(ids_[drag_ == 1 ? 1 : 3], drag_ == 1 ? dn : -dn);
        context_.model.set(ids_[2], std::clamp(context_.model.get(ids_[2]) + dv, 0.0f, 1.0f));
    }
    redraw();
}

void EnvGraph::mouseUp(const visage::MouseEvent& e) {
    if (drag_ < 0 || (e.button_id != button_ && !e.isCancelled()))
        return; // only the button that started the drag ends it
    finishDrag();
    redraw();
}

void EnvGraph::mouseMove(const visage::MouseEvent& e) {
    const int idx = nodeAt(e.position.x, e.position.y);
    if (idx != hover_) {
        hover_ = idx;
        setCursorStyle(idx >= 0 ? visage::MouseCursor::Dragging : visage::MouseCursor::Arrow);
        redraw();
    }
}

void EnvGraph::mouseExit(const visage::MouseEvent&) {
    hover_ = -1;
    setCursorStyle(visage::MouseCursor::Arrow);
    redraw();
}

} // namespace hba::kit
