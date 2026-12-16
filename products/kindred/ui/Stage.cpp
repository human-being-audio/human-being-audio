// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Stage.h"
#include "Card.h"
#include "Legend.h"
#include "SoundMenu.h"
#include <cmath>

namespace kd::ui {
namespace {
constexpr XY centre{centerX, centerY};
constexpr XY hub{560, 448};
constexpr float radialStart = 120.f, radialExtent = 66.f, radialTarget = radialStart + radialExtent + 2;
XY spoke(Id slot) {
    if (!slot)
        return hub;
    const float a = static_cast<float>(slot - 1) * juce::MathConstants<float>::pi * .25f;
    return hub.translated(std::sin(a) * 351, -std::cos(a) * 313);
}

Rect box(XY c, float w, float h) { return {c.x - w * .5f, c.y - h * .5f, w, h}; }
bool offscreen(XY p) { return p.x < -14 || p.y < -14 || p.x > split + 14 || p.y > height - top + 14; }
constexpr double cardDelay = 250;
} // namespace

Rect Stage::mapArea() { return {0, 0, split, height - top - Legend::height}; }
Rect Stage::cardArea() const {
    if (card == none || !browser.sound(card) || browser.session().nearby)
        return {};
    const auto at = project(card);
    if (!mapArea().reduced(4).contains(at))
        return {};
    const std::array<XY, 1> pin{project(browser.selected())};
    return cardPlace(at, radius() + 8, mapArea().reduced(12),
                     card == browser.selected() ? std::span<const XY>{} : std::span<const XY>(pin));
}
void Stage::showCard(Id id) {
    if (card == id)
        return;
    repaint(cardArea().expanded(2).getSmallestIntegerContainer());
    card = id;
    repaint(cardArea().expanded(2).getSmallestIntegerContainer());
}

Stage::Stage(Browser& b, Highlight& hi)
    : browser(b), state(hi), artist([this](const Request& job) { return paintMap(job); }) {
    setComponentID("field");
    setName("Sound map");
    setTitle("Sound map");
    setDescription(browser.standalone()
                       ? "Arrows audition sounds. Enter pins the current sound. Space plays the reference."
                       : "Arrows audition sounds. Enter pins the current sound. Click a waveform to preview it.");
    setWantsKeyboardFocus(true);
    setOpaque(true);
}
std::unique_ptr<juce::AccessibilityHandler> Stage::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(
        *this, juce::AccessibilityRole::button,
        juce::AccessibilityActions().addAction(juce::AccessibilityActionType::press, [this] {
            if (key != none)
                browser.pin(key);
            else
                browser.playSlot(0);
        }));
}

auto Stage::paintMap(const Request& job) -> std::shared_ptr<const Result> {
    auto out = std::make_shared<Result>();
    out->ticket = job.ticket;
    std::erase_if(recent, [&](const auto& entry) {
        const auto data = entry->source.lock();
        if (data == job.data)
            out->art = entry;
        return !data || data == job.data;
    });
    if (!out->art)
        out->art = std::make_shared<Artwork>(job.data, job.plot);
    recent.insert(recent.begin(), out->art);
    if (recent.size() > 3)
        recent.pop_back();
    if (!job.mask.empty())
        out->matches = out->art->plot->arrange(job.mask);
    return out;
}

void Stage::refresh() {
    const bool newSource = browser.library() != drawing;
    if (newSource) {
        drawing = browser.library();
        art.reset();
        plot.reset();
        if (drawing && drawing->sounds.size() < Plot::adaptiveThreshold)
            plot = std::make_shared<Plot>(*drawing);
        state.hover = none;
        down = last = key = none;
        pinned = browser.selected();
    }
    const auto mask = browser.visibility();
    if (newSource || !showing(mask)) {
        filter.assign(mask.begin(), mask.end());
        matches.clear();
        camera.reset();
        if (drawing)
            artist.request({browser.snapshot(), plot, filter, ++requested});
    }
    const bool changed = pinned != browser.selected();
    const bool nearby = browser.session().nearby;
    pinned = browser.selected();
    if (key == none || !browser.visible(key) || changed || wasNearby != nearby)
        key = pinned;
    if (changed || (wasNearby && !nearby))
        reveal(pinned);
    wasNearby = nearby;
    if (!browser.visible(state.hover))
        state.hover = none;
    if (card != none && (newSource || !browser.visible(card)))
        card = none;
    repaint();
}
void Stage::poll() {
    if (!keyboard && state.hover != none && card != state.hover && !dragging &&
        juce::Time::getMillisecondCounterHiRes() - hoverSince >= cardDelay)
        showCard(state.hover);
    if (!drawing || ready())
        return;
    auto snapshot = artist.latest();
    if (snapshot && snapshot->ticket == requested && snapshot->art->source.lock().get() == drawing) {
        art = snapshot->art;
        completed = requested;
        plot = art->plot;
        matches = snapshot->matches;
        camera.reset();
        repaint();
    }
}

XY Stage::transform(XY p) const {
    const auto& s = browser.session();
    return centre + (p - centre - XY{s.x * kMapBounds.x * worldScale, s.y * kMapBounds.y * worldScale}) * s.zoom;
}
XY Stage::project(Id id) const {
    const auto* item = browser.sound(id);
    return item ? transform(local(*item)) : centre;
}
float Stage::radius() const {
    const auto* data = browser.library();
    if (!data)
        return 5;
    const float zoom = browser.session().zoom;
    const float n = static_cast<float>(data->sounds.size());
    return std::clamp(5.1f * std::sqrt(512.f / std::max(350.f, n)) * std::pow(zoom, .76f),
                      browser.session().highContrast ? 1.6f : .95f, 7.6f);
}

Id Stage::hit(XY p) const {
    const auto* lib = browser.library();
    if (!lib)
        return none;
    if (browser.session().nearby) {
        if (p.getDistanceFrom(hub) <= radialTarget)
            return browser.selected();
        for (Id i = 1; i < kBankSize; ++i)
            if (box(spoke(i).translated(0, -19), 210, 117).contains(p))
                return browser.group()[i];
        return none;
    }
    if (!plot || drawing != lib || (lib->sounds.size() >= Plot::adaptiveThreshold && !ready()))
        return none;
    const float zoom = browser.session().zoom;
    const auto pin = browser.selected();
    if (lib->sounds.size() >= Plot::adaptiveThreshold) {
        // These large marks are painted above the level of detail. Ordinary
        // pointer hover must never acquire a sticky target.
        for (const auto id : {keyboard ? key : none, dragging ? none : state.playing, pin})
            if (browser.sound(id) && p.getDistanceFrom(project(id)) < 12.f)
                return id;
    }
    const float tolerance = lib->sounds.size() >= Plot::adaptiveThreshold ? std::max(5.5f, radius() * 1.2f)
                                                                          : std::max(9.f, radius() * 1.85f);
    auto hit = plot->hit((p - transform({})) / zoom, tolerance / zoom, filter, pin, zoom, matches);
    // The pinned sound's immediate neighbours are drawn above the overview.
    if (lib->sounds.size() >= Plot::adaptiveThreshold) {
        float best = hit == none ? tolerance : project(hit).getDistanceFrom(p);
        for (const auto id : browser.group()) {
            if (id == none || !browser.visible(id))
                continue;
            const float distance = p.getDistanceFrom(project(id));
            if (distance < best) {
                hit = id;
                best = distance;
            }
        }
    }
    return hit;
}

void Stage::hover(Id id) {
    if (state.hover == id)
        return;
    const Id prior = state.hover;
    state.hover = id;
    hoverSince = juce::Time::getMillisecondCounterHiRes();
    if (!keyboard)
        showCard(none);
    browser.anticipate(id);
    if (onHover)
        onHover(prior);
    // Highlighting changes the whole connecting line and the position of labels.
    repaint();
}
void Stage::mouseMove(const juce::MouseEvent& e) {
    const auto id = hit(e.position);
    hover(id);
    setMouseCursor(id == none ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);
}
void Stage::mouseExit(const juce::MouseEvent&) { hover(none); }
void Stage::mouseDown(const juce::MouseEvent& e) {
    down = last = hit(e.position);
    keyboard = false;
    dragging = carrying = false;
    if (e.mods.isPopupMenu()) {
        const auto id = down;
        down = none;
        if (id != none) {
            hover(id);
            showSoundMenu(browser, id, *this, Rect{e.position.x, e.position.y, 1, 1});
        }
        return;
    }
    sliding = browser.session().nearby || e.mods.isShiftDown() || down != none;
    const auto& s = browser.session();
    origin = {s.x, s.y};
    hover(down);
    if (down != none) {
        key = down;
        browser.listen(down, !s.nearby);
    }
}
void Stage::mouseDrag(const juce::MouseEvent& e) {
    if (carrying || (e.getDistanceFromDragStart() < 4 && !dragging))
        return;
    if (!dragging && e.mods.isAltDown() && down != none) {
        carrying = true;
        dragSound(browser, down, *this);
        return;
    }
    dragging = true;
    showCard(none);
    if (sliding) {
        const auto id = hit(e.position);
        hover(id);
        if (id != none && id != last)
            browser.listen(id);
        last = id;
        return;
    }
    const float scale = worldScale * browser.session().zoom;
    const auto delta = e.position - e.getMouseDownPosition().toFloat();
    browser.position(browser.session().zoom, origin.x - delta.x / (kMapBounds.x * scale),
                     origin.y - delta.y / (kMapBounds.y * scale));
    setMouseCursor(juce::MouseCursor::DraggingHandCursor);
    repaint();
}
void Stage::mouseUp(const juce::MouseEvent& e) {
    if (!dragging && !carrying && down != none && !e.mods.isShiftDown() && !e.mods.isPopupMenu() &&
        (hit(e.position) == down || (drawing && drawing->sounds.size() >= Plot::adaptiveThreshold &&
                                     !browser.session().nearby && e.position.getDistanceFrom(project(down)) < 12.f))) {
        if (!browser.session().nearby)
            browser.pin(down, false);
        else if (e.getNumberOfClicks() > 1)
            browser.pin(down);
    }
    dragging = sliding = carrying = false;
    down = none;
    mouseMove(e);
}

void Stage::zoom(float factor) {
    if (!browser.library() || browser.session().nearby || factor <= 0 || !std::isfinite(factor))
        return;
    const Id anchor = keyboard && key != none ? key : browser.selected();
    reveal(anchor);
    zoom(factor, project(anchor));
}
void Stage::zoom(float factor, XY around) {
    if (!browser.library() || browser.session().nearby || factor <= 0 || !std::isfinite(factor))
        return;
    const auto s = browser.session();
    const float z = std::clamp(s.zoom * factor, 1.f, 64.f);
    if (z == 1.f)
        return fit();
    const auto shift = (around - centre) * ((1.f / s.zoom - 1.f / z) / worldScale);
    browser.position(z, s.x + shift.x / kMapBounds.x, s.y + shift.y / kMapBounds.y);
    hover(none);
    repaint();
}
void Stage::fit() {
    browser.position(1, 0, 0);
    hover(none);
    repaint();
}
void Stage::mouseMagnify(const juce::MouseEvent& e, float factor) { zoom(factor, e.position); }
void Stage::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) {
    if (browser.session().nearby || !browser.library())
        return;
    const auto& s = browser.session();
    if (wheel.isSmooth && !e.mods.isCommandDown() && s.zoom > 1.f) {
        browser.position(s.zoom, s.x - .45f * wheel.deltaX / s.zoom, s.y - .55f * wheel.deltaY / s.zoom);
        hover(none);
        repaint();
    } else
        zoom(std::exp(wheel.deltaY * 1.35f), e.position);
}

void Stage::reveal(Id id) {
    const auto* s = browser.sound(id);
    if (!s || browser.session().nearby)
        return;
    if (!mapArea().reduced(28).contains(project(id))) {
        browser.position(browser.session().zoom, s->point.x / kMapBounds.x, s->point.y / kMapBounds.y);
        repaint();
    }
}
void Stage::chooseKey(Id id) {
    key = id;
    keyboard = true;
    reveal(id);
    showCard(id);
    if (auto* item = browser.sound(id)) {
        setTitle("Sound map" + middle() + item->details());
        if (auto* h = getAccessibilityHandler())
            h->notifyAccessibilityEvent(juce::AccessibilityEvent::titleChanged);
    }
    repaint();
}
void Stage::step(int dx, int dy) {
    const auto* lib = browser.library();
    if (!lib)
        return;
    if (browser.session().nearby) {
        const auto& slots = browser.group();
        const auto slot = std::find(slots.begin(), slots.end(), key);
        int i = slot == slots.end() ? 0 : static_cast<int>(slot - slots.begin());
        for (int n = 0; n < kBankSize; ++n) {
            i = (i + dx + dy + kBankSize) % kBankSize;
            if (slots[static_cast<Id>(i)] != none) {
                chooseKey(slots[static_cast<Id>(i)]);
                browser.listen(key);
                return;
            }
        }
        return;
    }
    const auto from = project(key);
    Id candidate = none;
    float score = std::numeric_limits<float>::max();
    for (Id i = 0; i < lib->sounds.size(); ++i) {
        if (!browser.visible(i) || i == key)
            continue;
        const auto delta = project(i) - from;
        const float front = static_cast<float>(dx) * delta.x + static_cast<float>(dy) * delta.y;
        if (front <= 0.f)
            continue;
        const float side = static_cast<float>(dy) * delta.x - static_cast<float>(dx) * delta.y;
        const float quality = front + side * side * 2.2f / front;
        if (quality < score) {
            candidate = i;
            score = quality;
        }
    }
    if (candidate != none) {
        chooseKey(candidate);
        browser.listen(candidate);
    }
}
void Stage::focusGained(FocusChangeType cause) {
    if (cause == focusChangedByTabKey)
        chooseKey(key != none ? key : browser.selected());
}
void Stage::focusLost(FocusChangeType) {
    keyboard = false;
    showCard(state.hover != none && card == state.hover ? card : none);
    repaint();
}
bool Stage::keyPressed(const juce::KeyPress& k) {
    if (k == juce::KeyPress::leftKey)
        step(-1, 0);
    else if (k == juce::KeyPress::rightKey)
        step(1, 0);
    else if (k == juce::KeyPress::upKey)
        step(0, -1);
    else if (k == juce::KeyPress::downKey)
        step(0, 1);
    else if (k == juce::KeyPress::returnKey && key != none)
        browser.pin(key);
    else
        return false;
    return true;
}
} // namespace kd::ui

namespace kd::ui {
void Stage::refreshPlayback(Id previous) {
    if (previous != state.playing)
        return repaint();
    const auto& session = browser.session();
    for (auto id : {previous, state.playing, state.hover}) {
        if (id == none)
            continue;
        if (session.nearby) {
            auto it = std::find(browser.group().begin(), browser.group().end(), id);
            if (it == browser.group().end())
                continue;
            const auto slot = static_cast<Id>(it - browser.group().begin());
            repaint(box(spoke(slot), slot ? 246.f : 2 * radialTarget, slot ? 220.f : 2 * radialTarget)
                        .getSmallestIntegerContainer());
        } else
            repaint(box(project(id), 72, 72).getSmallestIntegerContainer());
    }
}

void Stage::highlight(Canvas& g, Id id) {
    const auto* sound = browser.sound(id);
    if (!sound)
        return;
    const auto pos = project(id);
    const auto c = paintFor(sound);
    const bool pin = id == browser.selected();
    const bool hot = id == state.hover || (keyboard && id == key);
    const bool active = state.playing == id;
    const float r = std::max(radius(), 4.f) + (hot ? 2.f : 1.f);
    g.setColour(ground);
    g.fillEllipse(box(pos, 2 * r + 3, 2 * r + 3));
    g.setColour(c);
    g.fillEllipse(box(pos, 2 * r, 2 * r));
    if (pin)
        ring(g, pos, r + 5, ink, 1.5f);
    else if (hot)
        ring(g, pos, r + 4, c, 1.f);
    if (active) {
        // The pulse ring follows the audition: it opens and fades as the sound plays out.
        const bool motion = !browser.session().reduceMotion;
        const float t = motion && state.progress >= 0 ? std::clamp(state.progress, 0.f, 1.f) : .4f;
        ring(g, pos, r + 7 + 16 * t, (pin ? ink : c).withAlpha(.85f * (1 - t) + .1f), 1.f);
    }
}

void Stage::rings(Canvas& g) {
    const auto& starred = browser.starredResults();
    if (starred.empty())
        return;
    const float r = std::max(radius(), 3.f) + 3.5f;
    const auto bounds = mapArea().expanded(r);
    for (const auto id : starred) {
        if (id == browser.selected())
            continue;
        const auto at = project(id);
        if (bounds.contains(at))
            ring(g, at, r, ink.withAlpha(.7f), 1.f);
    }
}

void Stage::chart(Canvas& g) {
    if (!plot || drawing != browser.library() || (drawing->sounds.size() >= Plot::adaptiveThreshold && !ready())) {
        if (dots.image.isValid() && art)
            g.drawImage(dots.image, getLocalBounds().toFloat());
        return;
    }
    const auto& session = browser.session();
    const auto pin = browser.selected();
    const auto originXY = transform({});
    const int scale = g.getInternalContext().getPhysicalPixelScaleFactor() > 1.f ? 2 : 1;
    const Camera current{originXY, session.zoom, radius(), session.highContrast, scale};
    if (!camera || current != *camera) {
        const auto lines = ready() ? std::span<const Contour>(art->contours) : std::span<const Contour>{};
        plot->drawDots(dots, current, filter, lines, ready() ? art->density : juce::Image{}, matches);
        camera = current;
    }
    g.setOpacity(1.f);
    g.drawImageTransformed(dots.image, juce::AffineTransform::scale(1.f / static_cast<float>(scale)));
    const auto src = project(pin);
    if (pin != none)
        for (Id i = 1; i < kBankSize; ++i) {
            const auto match = browser.group()[i];
            if (match == none)
                continue;
            const auto dst = project(match);
            const bool active = match == state.playing || match == state.hover;
            g.setColour(ink.withAlpha(active ? .7f : session.highContrast ? .5f : .22f));
            const auto distance = src.getDistanceFrom(dst);
            if (distance < .01f)
                continue;
            const auto end = dst + (src - dst) * (std::min(radius(), distance) / distance);
            g.drawLine({src, end}, 1.f);
            if (drawing->sounds.size() >= Plot::adaptiveThreshold) {
                const float size = std::max(7.f, radius() * 2.f);
                g.setColour(paintFor(browser.sound(match)));
                g.fillEllipse(box(dst, size, size));
            }
        }
    rings(g);
    const auto cursor = this->cursor();
    // Dense family captions describe the whole map. A search may leave
    // only a stray match in a different corner of the same family.
    const bool captions = ready() && (filter.empty() || drawing->sounds.size() < Plot::adaptiveThreshold);
    const auto shown = cardArea();
    if (captions)
        for (const auto& label : art->labels) {
            auto area = label.area.withCentre(transform(label.area.getCentre()));
            if (!mapArea().reduced(8).contains(area) || area.intersects(shown) ||
                (pin != none && area.expanded(10).contains(src)) ||
                (cursor != none && area.expanded(10).contains(project(cursor))))
                continue;
            const auto group = label.group;
            const auto c = session.highContrast ? ink : paintFor(group);
            const bool relevant = filter.empty() || dots.groups[static_cast<Id>(group)];
            caps(g, regionNames[static_cast<Id>(group)], area, relevant ? c : c.withAlpha(.3f), Align::centred,
                 labelSize);
        }
    highlight(g, pin);
    if (state.playing != none && state.playing != pin)
        highlight(g, state.playing);
    if (cursor != none && cursor != pin && cursor != state.playing)
        highlight(g, cursor);
    if (const auto* item = browser.sound(card); item && !shown.isEmpty())
        drawCard(g, shown, *item);
}

void Stage::orbit(Canvas& g) {
    const auto pin = browser.selected();
    const auto* ref = browser.sound(pin);
    if (!ref)
        return;
    const auto colour = paintFor(ref);
    const bool animated = !browser.session().reduceMotion;
    const auto& hits = browser.group();
    for (Id i = 1; i < hits.size(); ++i) {
        const auto* s = browser.sound(hits[i]);
        if (!s)
            continue;
        const bool hot = hits[i] == state.hover || hits[i] == state.playing || (keyboard && hits[i] == key);
        auto from = hub, to = spoke(i).translated(0, -19);
        const auto v = (to - from) / to.getDistanceFrom(from);
        const auto cell = box(to, 210, 117);
        // Stop each spoke at its cell's edge.
        float end = to.getDistanceFrom(from);
        for (float t = end; t > 0; t -= 2)
            if (!cell.contains(from + v * t)) {
                end = t;
                break;
            }
        g.setColour(hot ? hairlineStrong : hairline);
        g.drawLine({from + v * (radialTarget + 6), from + v * end}, 1.f);
    }
    // Clockwise pins use the same time window as the linear wave in the rail.
    const auto position = state.playing == pin && animated ? ref->clip.wavePosition(state.progress) : -1.f;
    const auto& bins = ref->clip.wave;
    for (Id i = 0; i < bins.size(); ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(bins.size());
        const auto a = juce::MathConstants<float>::twoPi * u;
        const XY dir{std::sin(a), -std::cos(a)};
        const float h = 4 + static_cast<float>(bins[i]) * ((radialExtent - 4) / 255);
        g.setColour(u < position ? ink : colour.withAlpha(.9f));
        g.drawLine({hub + dir * radialStart, hub + dir * (radialStart + h)}, 1.5f);
    }
    const Rect disc = box(hub, 225, 225);
    const bool centerHot = pin == state.hover || pin == state.playing || (keyboard && key == pin);
    g.setColour(centerHot ? colour : colour.withAlpha(.55f));
    g.drawEllipse(disc.reduced(.75f), 1.5f);
    const float used = capsWidth("PINNED");
    const auto word = Text(familyNames[static_cast<Id>(family(*ref))]).toUpperCase();
    const float total = used + 8 + capsWidth(word);
    const float x = hub.x - total * .5f;
    caps(g, "Pinned", {x, hub.y - 52, used + 2, 18});
    caps(g, word, {x + used + 8, hub.y - 52, capsWidth(word) + 2, 18}, colour);
    text(g, sampleLabel(ref->caption(), 180, 20, bold, -.02f), box(hub.translated(0, -10), 186, 30), 20, ink, bold,
         Align::centred, -.02f);
    const auto play = box(hub.translated(0, 40), 36, 36);
    g.setColour(centerHot ? ink : colour);
    g.drawEllipse(play.reduced(.75f), 1.5f);
    symbol(g, state.playing == pin ? Shape::stop : Shape::play, play.withSizeKeepingCentre(14, 14),
           centerHot ? ink : colour);
    for (Id i = 1; i < hits.size(); ++i) {
        const auto id = hits[i];
        const auto* s = browser.sound(id);
        if (!s)
            continue;
        const auto q = spoke(i);
        const bool playing = state.playing == id;
        const bool hot = state.hover == id || (keyboard && key == id);
        const auto c = paintFor(s);
        const auto area = box(q.translated(0, -19), 210, 117);
        panel(g, area, 4, playing ? pressedWash : hot ? hoverWash : ground, hot || playing ? hairlineStrong : hairline);
        auto inner = area.reduced(14, 12);
        auto head = inner.removeFromTop(18);
        text(g, Text(static_cast<int>(i)), head.removeFromLeft(18), type::small, hot || playing ? ink : tertiary,
             medium);
        const float d = browser.distance(i);
        if (d >= 0)
            text(g, Text(std::clamp(juce::roundToInt((1 - d) * 100), 0, 100)) + "%", head.removeFromRight(40),
                 type::small, tertiary, regular, Align::centredRight);
        if (browser.starred(id))
            symbol(g, Shape::starred, head.removeFromRight(16).withSizeKeepingCentre(12, 12), secondary);
        text(g, sampleLabel(s->caption(), inner.getWidth(), type::body, medium), inner.removeFromTop(22), type::body,
             ink, medium);
        caps(g, familyNames[static_cast<Id>(family(*s))], inner.removeFromTop(16), c);
        inner.removeFromTop(6);
        wave(g, inner, *s, c, playing ? state.progress : -1);
    }
    if (hits[1] == none && !browser.ranking())
        text(g, "No nearby sounds match", box(hub.translated(0, 195), 440, 38), type::body, secondary, regular,
             Align::centred);
}

void Stage::paint(Canvas& g) {
    g.fillAll(ground);
    if (!browser.library()) {
        if (browser.scanning())
            text(g, "Preparing your map", box(centre, 680, 40), type::title, ink, bold, Align::centred, -.02f);
        else {
            const auto at = centre.translated(0, -40);
            text(g, "Bring your sounds together", box(at.translated(0, -40), 760, 44), type::title, ink, bold,
                 Align::centred, -.02f);
            text(g, "Drop a sample folder here to build a local map.", box(at, 720, 28), type::body, secondary, regular,
                 Align::centred);
        }
        return;
    }
    if (browser.session().nearby)
        orbit(g);
    else {
        chart(g);
        // The legend's strip: the map stops at a hairline above it.
        const auto foot = mapArea().getBottom();
        g.setColour(ground);
        g.fillRect(Rect{0, foot, split, static_cast<float>(getHeight()) - foot});
        rule(g, 0, foot, split);
    }
    if (keyboard)
        focusRing(g, getLocalBounds().toFloat());
}
} // namespace kd::ui
