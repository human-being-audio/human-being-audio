// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Stage.h"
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
} // namespace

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
    repaint();
}
void Stage::poll() {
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
    dragging = false;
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
    if (e.getDistanceFromDragStart() < 4 && !dragging)
        return;
    dragging = true;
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
    if (!dragging && down != none && !e.mods.isShiftDown() && !e.mods.isPopupMenu() &&
        (hit(e.position) == down || (drawing && drawing->sounds.size() >= Plot::adaptiveThreshold &&
                                     !browser.session().nearby && e.position.getDistanceFrom(project(down)) < 12.f))) {
        if (!browser.session().nearby)
            browser.pin(down, false);
        else if (e.getNumberOfClicks() > 1)
            browser.pin(down);
    }
    dragging = sliding = false;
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
    if (!Rect(28, 84, split - 56, 762).contains(project(id))) {
        browser.position(browser.session().zoom, s->point.x / kMapBounds.x, s->point.y / kMapBounds.y);
        repaint();
    }
}
void Stage::chooseKey(Id id) {
    key = id;
    keyboard = true;
    reveal(id);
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
    const bool active = state.playing == id;
    const bool motion = !browser.session().reduceMotion;
    const float halo = active && motion ? 30.f : 20.f;
    g.setGradientFill({c.withAlpha(.41f), pos, c.withAlpha(0.f), pos.translated(halo, 0), true});
    g.fillEllipse(box(pos, halo * 2, halo * 2));
    g.setColour(black);
    g.fillEllipse(box(pos, 26, 26));
    g.setColour(c);
    g.fillEllipse(box(pos, 18, 18));
    g.setColour(ink);
    g.drawEllipse(box(pos, 25, 25), 2.3f);
    if (active && motion && state.progress > 0) {
        juce::Path arc;
        arc.addCentredArc(pos.x, pos.y, 16.f, 16.f, 0, 0, juce::MathConstants<float>::twoPi * state.progress, true);
        g.strokePath(arc, juce::PathStrokeType(2, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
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
            g.setColour(ink.withAlpha(active ? .83f : session.highContrast ? .74f : .46f));
            const auto distance = src.getDistanceFrom(dst);
            if (distance < .01f)
                continue;
            const auto end = dst + (src - dst) * (std::min(radius(), distance) / distance);
            g.drawLine({src, end}, active ? 2.2f : 1.15f);
            if (drawing->sounds.size() >= Plot::adaptiveThreshold) {
                const float size = std::max(7.f, radius() * 2.f);
                g.setColour(paintFor(browser.sound(match)));
                g.fillEllipse(box(dst, size, size));
                g.setColour(ink);
                g.drawEllipse(box(dst, size, size), 1.f);
            }
        }
    const auto cursor = this->cursor();
    const auto focus = cursor != none ? cursor : pin;
    const auto* item = browser.sound(focus);
    std::array<Rect, regionNames.size() + 1> areas{};
    Id count = 0;
    // Dense family captions describe the whole map. A search may leave
    // only a stray match in a different corner of the same family.
    const bool captions = ready() && (filter.empty() || drawing->sounds.size() < Plot::adaptiveThreshold);
    if (captions)
        for (const auto& label : art->labels) {
            auto area = label.area.withCentre(transform(label.area.getCentre()));
            if (getLocalBounds().toFloat().reduced(8, 80).contains(area) &&
                !(pin != none && area.expanded(13).contains(src)) &&
                !(cursor != none && area.expanded(13).contains(project(cursor))))
                areas[count] = area;
            ++count;
        }
    if (pin != none && focus != pin)
        areas[count++] = box(src, 38, 38);
    Rect tag;
    Text name;
    if (item && !offscreen(project(focus))) {
        name = sampleLabel(item->caption(), 274, 16, medium);
        tag = captionBox(project(focus), std::min(298.f, length(name, 16, medium) + 24), std::span(areas).first(count));
    }
    if (captions)
        for (Id i = 0; i < art->labels.size(); ++i) {
            const auto& area = areas[i];
            if (area.isEmpty() || area.intersects(tag))
                continue;
            const auto group = art->labels[i].group;
            const auto c = session.highContrast ? ink : paintFor(group);
            const bool relevant = filter.empty() || dots.groups[static_cast<Id>(group)];
            const auto title = Text(regionNames[static_cast<Id>(group)]).toUpperCase();
            if (drawing->sounds.size() >= Plot::adaptiveThreshold) {
                panel(g, area, 8, header.withAlpha(.93f), c.withAlpha(.43f), 1.f);
            }
            text(g, title, area, drawing->sounds.size() >= Plot::adaptiveThreshold ? 15.f : 18.f,
                 relevant ? c : c.withAlpha(.37f), bold, Align::centred, .10f);
        }
    highlight(g, pin);
    if (state.playing != none && state.playing != pin)
        highlight(g, state.playing);
    if (cursor != none && cursor != pin && cursor != state.playing)
        highlight(g, cursor);
    if (!tag.isEmpty()) {
        panel(g, tag, 8, header.withAlpha(.96f), paintFor(item).withAlpha(.78f), 1.25f);
        text(g, name, tag.reduced(10, 0), 16, ink, medium, Align::centred);
    }
}

void Stage::orbit(Canvas& g) {
    const auto pin = browser.selected();
    const auto* ref = browser.sound(pin);
    if (!ref)
        return;
    const auto colour = paintFor(ref);
    const bool high = browser.session().highContrast;
    const bool animated = !browser.session().reduceMotion;
    const auto& hits = browser.group();
    glow(g, hub, 465, colour.withAlpha(.11f));
    // Concentric guides connect each comparison with the source at the centre.
    for (int ring = 0; ring < 4; ++ring) {
        const auto s = static_cast<float>(ring) * .17f + .4f;
        g.setColour(colour.withAlpha(.14f - static_cast<float>(ring) * .022f));
        g.drawEllipse(box(hub, 702 * s, 626 * s), 1.f);
    }
    for (Id i = 1; i < hits.size(); ++i) {
        const auto* s = browser.sound(hits[i]);
        if (!s)
            continue;
        const bool hot = hits[i] == state.hover || hits[i] == state.playing || (keyboard && hits[i] == key);
        auto from = hub, to = spoke(i);
        const float len = to.getDistanceFrom(from);
        const auto v = (to - from) / len;
        const float gap = std::abs(v.x) > .94f  ? 106.f
                          : v.y > .8f           ? 84.f
                          : std::abs(v.x) < .1f ? 42.f
                          : v.y < 0             ? 59.f
                                                : 112.f;
        g.setColour(paintFor(s).withAlpha(hot ? .88f : high ? .64f : .35f));
        g.drawLine({from + v * 118.f, to - v * gap}, hot ? 2.f : 1.f);
    }
    // Clockwise pins use the same time window as the linear wave in the rail.
    const auto position = state.playing == pin && animated ? ref->clip.wavePosition(state.progress) : -1.f;
    const auto& bins = ref->clip.wave;
    for (Id i = 0; i < bins.size(); ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(bins.size());
        const auto a = juce::MathConstants<float>::twoPi * u;
        const XY dir{std::sin(a), -std::cos(a)};
        const float h = 5 + static_cast<float>(bins[i]) * ((radialExtent - 5) / 255);
        g.setColour(u < position ? ink : colour.interpolatedWith(iris, .66f * u).withAlpha(.85f));
        g.drawLine({hub + dir * radialStart, hub + dir * (radialStart + h)}, 2.1f);
    }
    const Rect disc = box(hub, 225, 225);
    g.setGradientFill({colour.withAlpha(.20f), hub, colour.withAlpha(0.f), hub.translated(155, 0.f), true});
    g.fillEllipse(disc.expanded(42));
    const bool centerHot = pin == state.hover || pin == state.playing || (keyboard && key == pin);
    g.setGradientFill({colour.interpolatedWith(black, .79f), disc.getTopLeft(), black, hub, false});
    g.fillEllipse(disc);
    g.setColour(centerHot ? ink : colour);
    g.drawEllipse(disc, centerHot ? 2.5f : 1.6f);
    symbol(g, Shape::pin, box(hub.translated(0, -62), 23, 23), colour);
    caption(g, "Pinned", box(hub.translated(0, -34), 160, 24), colour, Align::centred);
    text(g, sampleLabel(ref->caption(), 196, 21, bold, -.02f), box(hub, 196, 34), 21, ink, bold, Align::centred, -.02f);
    playIcon(g, box(hub.translated(0, 55), 44, 44), colour, false, animated && state.playing == pin);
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
        const bool on = hot || playing;
        if (on && animated)
            glow(g, area.getCentre(), 146, c.withAlpha(.19f));
        panel(g, area, 17, on ? raised : header, c.withAlpha(on ? .98f : .21f), on ? 1.8f : 1.f);
        const auto badge = area.getTopLeft().translated(27, 28);
        text(g, Text(static_cast<int>(i)), box(badge, 28, 29), 15, c, bold, Align::centred);
        text(g, sampleLabel(s->caption(), 146, 16, medium), {badge.x + 18, badge.y - 15, 149, 30}, 16, ink, medium);
        playIcon(g, box(q.translated(-69, 0), 35, 35), on ? c : muted);
        wave(g, box(q.translated(25, 0), 126, 46), *s, c, playing ? state.progress : -1);
    }
    if (hits[1] == none && !browser.ranking())
        text(g, "No nearby sounds match", box(hub.translated(0, 195), 440, 38), 19, muted, medium, Align::centred);
}

void Stage::paint(Canvas& g) {
    g.fillAll(black);
    if (!browser.library()) {
        glow(g, centre, 480, iris.withAlpha(.1f));
        for (int i = 0; i < 9; ++i) {
            const auto delta = static_cast<float>(i) * 27;
            g.setColour(iris.withAlpha(.12f - .01f * static_cast<float>(i)));
            g.drawEllipse(box(centre, 680 + delta * 1.5f, 420 + delta), 1.f);
        }
        if (browser.scanning())
            text(g, "Preparing your map", box(centre, 680, 72), 28, ink, medium, Align::centred);
        else {
            symbol(g, Shape::map, box(centre.translated(0, -130), 56, 56), iris);
            text(g, "Bring your sounds together", box(centre.translated(0, -58), 860, 76), 40, ink, bold,
                 Align::centred, -.032f);
            text(g, "Drop a sample folder here to build a local map.", box(centre, 720, 42), 20, muted, regular,
                 Align::centred);
        }
        return;
    }
    if (browser.session().nearby)
        orbit(g);
    else
        chart(g);
    if (!browser.scanning() && browser.notice().isEmpty() &&
        (browser.session().nearby || browser.session().zoom == 1)) {
        const auto hint = browser.session().nearby       ? "Slide to listen" + middle() + "Double-click to pin"
                          : dots.drawn < browser.count() ? "Scroll to reveal more sounds" + middle() + "Click to pin"
                                                         : "Drag to explore" + middle() + "Click to pin";
        text(g, hint, {260, 888, 590, 38}, 16, muted, regular, Align::centred);
    }
    if (keyboard)
        focusRing(g, getLocalBounds().toFloat());
}
} // namespace kd::ui
