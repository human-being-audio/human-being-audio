// SPDX-License-Identifier: AGPL-3.0-or-later
#include "theme.h"

#include <algorithm>
#include <cmath>

namespace lg::ui {

bool validItem(const Song& song, ItemRef item) {
    const int n = item.isBridge() ? static_cast<int>(song.bridges.size()) : static_cast<int>(song.sections.size());
    return item.index >= 0 && item.index < n;
}

// ---- Context --------------------------------------------------------------------------------------------

void Context::focusOn(ItemRef target) {
    item = target;
    follow = false;
    changed();
    setFocus(target.isBridge() ? Focus::bridge : Focus::section);
}

void Context::selectChord(ItemRef target, int span) {
    if (target != item)
        follow = false;
    item = target;
    chord = span;
    changed();
    setFocus(Focus::harmony);
}

void Context::openPart(Role role) {
    part = role;
    changed();
    setFocus(partFocus(role));
}

void Context::edit(const std::function<void(Document&)>& change) {
    model.edit(change);
    changed();
    validate(); // before anything draws: a removed section or a shorter pattern must not be indexed
}

void Context::validate() {
    const Song& s = song();
    if (!validItem(s, item)) {
        item = ItemRef::section(0);
        changed();
    }
    const auto& pattern = doc().pattern(item);
    if (chord < 0 || chord >= static_cast<int>(pattern.spans.size())) {
        chord = std::clamp(chord, 0, std::max(0, static_cast<int>(pattern.spans.size()) - 1));
        changed();
    }
    if (focus == Focus::bridge && !item.isBridge()) {
        focus = Focus::section;
        changed();
        if (onFocusChanged)
            onFocusChanged();
    }
}

void Context::sectionRemoved(int removed, int oldCount) {
    if (static_cast<int>(song().sections.size()) != oldCount - 1)
        return; // the edit did not happen (a follower ignores edits)
    const int n = oldCount;
    const int left = n - 1;
    const auto remap = [&](ItemRef r) {
        if (!r.isBridge()) {
            const int i = r.index > removed ? r.index - 1 : std::min(r.index, left - 1);
            return ItemRef::section(std::max(0, i));
        }
        if (left < 2)
            return ItemRef::section(std::min(removed, left - 1));
        // Bridge b ran from section b to b + 1. One that touched the removed section becomes the new bridge that
        // joins its neighbours, which starts at the section before it.
        int from = r.index;
        if (from == removed || (from + 1) % n == removed)
            from = (removed - 1 + n) % n;
        return ItemRef::bridge(from > removed ? from - 1 : from);
    };
    item = remap(item);
    changed();
    validate();
}

void Context::songLoaded() {
    loadsSeen = doc().loadCount();
    item = ItemRef::section(0);
    chord = 1;
    follow = true;
    changed();
    validate();
}

void Context::followTo(ItemRef playing) {
    if (!follow || playing == item || !validItem(song(), playing))
        return;
    item = playing;
    changed();
    validate();
    if (focus == Focus::bridge || focus == Focus::section)
        setFocus(playing.isBridge() ? Focus::bridge : Focus::section);
}

// ---- Colour ---------------------------------------------------------------------------------------------

namespace colour {

unsigned key(Key k, float alpha) {
    return hba::ui::colour::withAlpha(hba::kit::oklchArgb(keyHue(k), 0.62f, 0.07f), alpha);
}

unsigned keyBright(Key k, float alpha) {
    return hba::ui::colour::withAlpha(hba::kit::oklchArgb(keyHue(k), 0.78f, 0.12f), alpha);
}

unsigned mix(unsigned a, unsigned b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    const auto lerpByte = [t](unsigned x, unsigned y) {
        return static_cast<unsigned>(
            std::lround(static_cast<float>(x) + (static_cast<float>(y) - static_cast<float>(x)) * t));
    };
    return (lerpByte((a >> 24) & 0xffu, (b >> 24) & 0xffu) << 24) |
           (lerpByte((a >> 16) & 0xffu, (b >> 16) & 0xffu) << 16) |
           (lerpByte((a >> 8) & 0xffu, (b >> 8) & 0xffu) << 8) | lerpByte(a & 0xffu, b & 0xffu);
}

float hueBetween(float from, float to, float t) {
    const float delta = std::fmod(to - from + 540.0f, 360.0f) - 180.0f;
    return from + delta * t;
}

} // namespace colour

// ---- Words about the music --------------------------------------------------------------------------------

Route bridgeRoute(const Song& song, int bridge) {
    const auto& b = song.bridges[static_cast<std::size_t>(bridge)];
    return routeOrFirst(song.sections[static_cast<std::size_t>(b.from)].key,
                        song.sections[static_cast<std::size_t>(b.to)].key, b.route);
}

std::string itemName(const Song& song, ItemRef item) {
    if (!validItem(song, item))
        return {};
    if (item.isBridge())
        return std::string(bridgeRoute(song, item.index).name);
    return song.sections[static_cast<std::size_t>(item.index)].name;
}

std::string itemLetters(const Song& song, ItemRef item) {
    if (!item.isBridge())
        return sectionLetter(item.index);
    if (!validItem(song, item))
        return {};
    const auto& b = song.bridges[static_cast<std::size_t>(item.index)];
    return sectionLetter(b.from) + " " + std::string(kArrow) + " " + sectionLetter(b.to);
}

std::string numeralText(const Pattern& pattern, const Span& span) {
    if (pattern.bridge)
        return span.analysis.numeral + " " + std::string(kArrow) + " " + span.toAnalysis.numeral;
    return span.analysis.numeral;
}

std::string functionSentence(Function f) {
    switch (f) {
    case Function::home:
        return "Home: settled, the chord the loop comes back to.";
    case Function::away:
        return "Away: moves off home without pulling hard.";
    case Function::pull:
        return "Pull: tension that wants to resolve home.";
    case Function::colour:
        return "Colour: borrowed from outside the key.";
    }
    return {};
}

std::string partName(Role role) {
    const auto name = roleName(role);
    std::string out(name);
    if (!out.empty())
        out[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(out[0])));
    return out;
}

std::string styleText(const Song& song, Role role) {
    const auto& part = song.part(role);
    const auto names = styleNames(role);
    std::string out = part.style >= 0 && static_cast<std::size_t>(part.style) < names.size()
                          ? std::string(names[static_cast<std::size_t>(part.style)])
                          : std::string();
    if (part.rate != 1.0f && rateApplies(role, part.style))
        out += part.rate > 1.0f ? "  \xc2\xb7  2\xc3\x97" : "  \xc2\xb7  \xc2\xbd\xc3\x97";
    return out;
}

bool partAudible(const Song& song, Role role) {
    bool anySolo = false;
    for (const auto& p : song.parts)
        anySolo = anySolo || p.solo;
    const auto& p = song.part(role);
    return !p.mute && (!anySolo || p.solo);
}

const Span* previousSpan(Document& doc, const Pattern& pattern, int span) {
    const int n = static_cast<int>(pattern.spans.size());
    if (span < 0 || span >= n)
        return nullptr;
    if (pattern.bridge && span == 0) {
        const auto& song = doc.song();
        if (pattern.item.index < 0 || pattern.item.index >= static_cast<int>(song.bridges.size()))
            return nullptr;
        const auto& from =
            doc.pattern(ItemRef::section(song.bridges[static_cast<std::size_t>(pattern.item.index)].from));
        return from.spans.empty() ? nullptr : &from.spans.back();
    }
    if (n < 2)
        return nullptr;
    return &pattern.spans[static_cast<std::size_t>((span - 1 + n) % n)];
}

} // namespace lg::ui
