// SPDX-License-Identifier: AGPL-3.0-or-later
#include "score.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace lg::ui {

namespace {

std::uint64_t mixKey(std::uint64_t h, std::uint64_t v) {
    h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
    return h;
}
std::uint64_t bitsOf(double d) { return std::bit_cast<std::uint64_t>(d); }
std::uint64_t bitsOf(float f) { return std::bit_cast<std::uint32_t>(f); }

bool pinned(const Song& song, ItemRef item, Role role, float start, int pitch) {
    for (const auto& p : song.pins)
        if (p.item == item && p.role == role && std::abs(p.start - start) < 0.01f && p.pitch == pitch)
            return true;
    return false;
}

} // namespace

Score::Score() : compiled_(std::make_unique<CompiledPattern>()) {}
Score::~Score() = default;

std::uint64_t Score::contextKey(Context& ctx, ItemRef item) const {
    const PlayContext c = ctx.model.playContext(item);
    std::uint64_t h =
        mixKey(ctx.doc().revision(), static_cast<std::uint64_t>(item.index) * 2u + (item.isBridge() ? 1u : 0u));
    h = mixKey(h, bitsOf(c.passStart));
    h = mixKey(h, bitsOf(c.passBeats));
    h = mixKey(h, bitsOf(c.bpm));
    h = mixKey(h, static_cast<std::uint64_t>(c.holdPass));
    h = mixKey(h, static_cast<std::uint64_t>(shownFit(ctx, item)));
    for (float m : c.macros)
        h = mixKey(h, bitsOf(m));
    return h;
}

std::uint64_t Score::key(Context& ctx, ItemRef item) { return contextKey(ctx, item); }

const std::vector<ScoreNote>& Score::notes(Context& ctx, ItemRef item) {
    const std::uint64_t k = contextKey(ctx, item);
    if (k != builtKey_ || item != builtItem_) {
        rebuild(ctx, item);
        builtKey_ = k;
        builtItem_ = item;
    }
    return notes_;
}

void Score::rebuild(Context& ctx, ItemRef item) {
    Document& doc = ctx.doc();
    const Song& song = doc.song();
    const int fit = shownFit(ctx, item);
    const Pattern& pattern = doc.pattern(item, fit);
    // The engine plays the pattern compiled; so does the picture.
    if (doc.patternRevision() != patternRevision_ || item != builtItem_ || fit != builtFit_) {
        compilePattern(pattern, *compiled_);
        patternRevision_ = doc.patternRevision();
        builtFit_ = fit;
    }
    const PlayContext c = ctx.model.playContext(item);
    notes_.clear();
    notes_.reserve(static_cast<std::size_t>(compiled_->count));
    for (int i = 0; i < compiled_->count; ++i) {
        const auto& n = compiled_->notes[static_cast<std::size_t>(i)];
        // A held bridge from its third pass plays long chord and arp hits twice (lg::heldDouble), as drawn here.
        const bool doubled = heldDouble(n, c.holdPass);
        const WrittenNote w = doubled ? heldFirst(*compiled_, i, c.passStart) : writtenNote(*compiled_, i, c.passStart);
        if (doubled) {
            const PlayedNote second = playNote(song.play, heldSecond(*compiled_, i, c.passStart), c);
            ScoreNote r;
            r.on = static_cast<float>((second.on - c.passStart) * 4.0);
            r.off = static_cast<float>((second.off - c.passStart) * 4.0);
            r.writtenOn = heldSecondStep(n);
            r.writtenOff = n.end;
            r.pitch = second.pitch;
            r.writtenPitch = n.pitch;
            r.velocity = second.velocity;
            r.writtenVelocity = n.velocity;
            r.role = static_cast<Role>(std::clamp(static_cast<int>(n.role), 0, kRoleCount - 1));
            r.span = n.span;
            notes_.push_back(r);
        }
        const PlayedNote p = playNote(song.play, w, c);
        ScoreNote s;
        s.on = static_cast<float>((p.on - c.passStart) * 4.0);
        s.off = static_cast<float>((p.off - c.passStart) * 4.0);
        s.writtenOn = n.start;
        s.writtenOff = doubled ? static_cast<float>((w.end - c.passStart) * 4.0) : n.end;
        s.pitch = p.pitch;
        s.writtenPitch = n.pitch;
        s.velocity = p.velocity;
        s.writtenVelocity = n.velocity;
        s.role = static_cast<Role>(std::clamp(static_cast<int>(n.role), 0, kRoleCount - 1));
        s.span = n.span;
        s.pinned = pinned(song, item, s.role, n.start, n.pitch);
        notes_.push_back(s);
    }
}

std::pair<int, int> Score::range(Context& ctx, ItemRef item, Role role) {
    int lo = 127, hi = 0;
    for (const auto& n : notes(ctx, item)) {
        if (n.role != role)
            continue;
        lo = std::min({lo, n.pitch, n.writtenPitch});
        hi = std::max({hi, n.pitch, n.writtenPitch});
    }
    if (lo > hi)
        return {60, 72};
    return {lo, hi};
}

int shownFit(const Context& ctx, ItemRef item) {
    const auto& t = ctx.model.telemetry();
    if (!item.isBridge() || !t.playing || t.performance.item != item || !validItem(ctx.song(), item))
        return 0;
    const int bars = itemBars(ctx.song(), item);
    const int fit = t.performance.fit;
    if (fit <= 0 || fit >= bars)
        return 0;
    return std::clamp(fit, 1, std::min(bars, kMaxBridgeSqueezeBars));
}

const Pattern& shownPattern(Context& ctx, ItemRef item) { return ctx.doc().pattern(item, shownFit(ctx, item)); }

Score& scoreOf(Context& ctx) {
    if (!ctx.score)
        ctx.score = std::make_shared<Score>();
    return *ctx.score;
}

} // namespace lg::ui
