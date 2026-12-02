// SPDX-License-Identifier: AGPL-3.0-or-later
#include "lg/document.h"

#include <algorithm>
#include <cmath>

namespace lg {

namespace {

bool validSection(const Song& s, int i) { return i >= 0 && i < static_cast<int>(s.sections.size()); }
bool validBridge(const Song& s, int i) { return i >= 0 && i < static_cast<int>(s.bridges.size()); }
bool validChord(const Song& s, int section, int index) {
    return validSection(s, section) && index >= 0 &&
           index < static_cast<int>(s.sections[static_cast<std::size_t>(section)].chords.size());
}
bool validItem(const Song& s, ItemRef r) { return r.isBridge() ? validBridge(s, r.index) : validSection(s, r.index); }

constexpr std::array<std::string_view, 4> kDefaultNames{"Verse", "Chorus", "Bridge", "Drop"};

// Collects weighted pitch classes per chord slot from locked Melody/Bass parts and pinned notes so Harmony mutation
// can intelligently reharmonize AROUND the user's locked melodic ideas!
SlotPitchWeights lockedWeightsFor(const Song& song, int section) {
    if (!validSection(song, section))
        return {};
    const auto& sec = song.sections[static_cast<std::size_t>(section)];
    SlotPitchWeights weights(sec.chords.size());
    const bool melLocked = song.part(Role::melody).locked && !styleIsOff(Role::melody, song.part(Role::melody).style);
    const bool bassLocked = song.part(Role::bass).locked;
    const ItemRef ref = ItemRef::section(section);

    if (melLocked || bassLocked) {
        const auto pat = buildPattern(song, ref);
        for (const auto& n : pat.notes) {
            if ((n.role == Role::melody && melLocked) || (n.role == Role::bass && bassLocked)) {
                const int si = pat.spanAt(n.start + 0.01f);
                if (si >= 0 && static_cast<std::size_t>(si) < weights.size()) {
                    const float w = (n.role == Role::melody ? 1.5f : 1.0f) * (0.5f + std::min(4.0f, n.dur) * 0.25f);
                    weights[static_cast<std::size_t>(si)][static_cast<std::size_t>(mod12(n.pitch))] += w;
                }
            }
        }
    }
    // Pinned notes always count as melodic/bass anchors even if the whole lane isn't locked!
    for (const auto& pin : song.pins) {
        if (pin.item != ref || (pin.role != Role::melody && pin.role != Role::bass))
            continue;
        float at = 0.0f;
        for (std::size_t i = 0; i < sec.chords.size(); ++i) {
            const float durSteps = sec.chords[i].beats * 4.0f;
            if (pin.start >= at - 0.05f && pin.start < at + durSteps) {
                weights[i][static_cast<std::size_t>(mod12(pin.pitch))] += 2.2f;
                break;
            }
            at += durSteps;
        }
    }
    return weights;
}

// Evaluates up to `kTries` candidate seeds and picks the highest-scoring musical variation for `role`.
void pickBestPartSeeds(Song& s, ItemRef item, Role role, Mutation m, const Pattern* previous) {
    auto& p = s.part(role);
    const std::uint32_t origR = p.seedR;
    const std::uint32_t origP = p.seedP;
    constexpr int kTries = 6;
    float bestScore = -1e9f;
    std::uint32_t bestR = origR;
    std::uint32_t bestP = origP;

    for (int k = 1; k <= kTries; ++k) {
        p.seedP = (m != Mutation::twist) ? (origP + static_cast<std::uint32_t>(k * 3 - 2)) : origP;
        p.seedR = (m != Mutation::nudge) ? (origR + static_cast<std::uint32_t>(k * 5 - 4)) : origR;
        const auto cand = buildPattern(s, item);
        const float sc = scorePartCandidate(cand, role, previous);
        if (sc > bestScore) {
            bestScore = sc;
            bestR = p.seedR;
            bestP = p.seedP;
        }
    }
    p.seedR = bestR;
    p.seedP = bestP;
}

} // namespace

std::string_view mutationName(Mutation m) noexcept {
    switch (m) {
    case Mutation::nudge:
        return "Nudge";
    case Mutation::twist:
        return "Twist";
    case Mutation::rewrite:
        return "Rewrite";
    }
    return "";
}

VoicingStyle energyVoicing(float energy) noexcept {
    return energy < 0.28f   ? VoicingStyle::shell
           : energy < 0.48f ? VoicingStyle::close
           : energy < 0.74f ? VoicingStyle::drop2
                            : VoicingStyle::open;
}

Document::Document() : Document(defaultSong()) {}

Document::Document(Song song) : song_(std::move(song)) { normalise(song_); }

template <typename Fn> void Document::change(Fn&& fn, bool undoable) {
    endGroup();
    gesture_ = -1;
    if (undoable)
        pushHistory();
    fn(song_);
    normalise(song_);
    changed();
}

void Document::changed() {
    ++revision_;
    ++patternRevision_;
    cache_.clear();
}

namespace {
constexpr int kChordEdgeTag = kParamCount + kMotionCount;
constexpr int kTensionTag = kChordEdgeTag + 1;
} // namespace

void Document::pushHistory() {
    history_.push(song_);
    ++steps_;
}

void Document::beginGroup() noexcept {
    groupOpen_ = true;
    groupStepTaken_ = false;
    gesture_ = -1;
}

void Document::endGroup() noexcept {
    groupOpen_ = false;
    groupStepTaken_ = false;
}

bool Document::stepFor(int tag) noexcept {
    if (groupOpen_) {
        gesture_ = -1;
        if (groupStepTaken_)
            return false;
        groupStepTaken_ = true;
        return true;
    }
    return takeGesture(tag);
}

bool Document::takeGesture(int tag) noexcept {
    if (gesture_ != tag)
        return false;
    gesture_ = -1;
    return true;
}

const Pattern& Document::pattern(ItemRef item, int fit) {
    if (!validItem(song_, item))
        item = ItemRef::section(0);
    const int full = itemBars(song_, item);
    const int key = item.isBridge() && fit > 0 && fit < full ? fit : 0;
    auto it = cache_.find({item, key});
    if (it == cache_.end())
        it = cache_.emplace(std::make_pair(item, key), buildPattern(song_, item, key)).first;
    return it->second;
}

Pattern Document::previewTake(ItemRef item, Role role, int take) const {
    auto parts = song_.parts;
    for (int r = 0; r < kRoleCount; ++r) {
        auto& p = parts[static_cast<std::size_t>(r)];
        if (static_cast<Role>(r) == role) {
            p.seedR += static_cast<std::uint32_t>(take * 13);
            p.seedP += static_cast<std::uint32_t>(take * 7);
        } else {
            p.style = static_cast<int>(styleNames(static_cast<Role>(r)).size()) - 1;
            if (!styleIsOff(static_cast<Role>(r), p.style))
                p.mute = true;
        }
    }
    auto pat = buildPattern(song_, validItem(song_, item) ? item : ItemRef::section(0), 0, &parts);
    std::erase_if(pat.notes, [role](const Note& n) { return n.role != role; });
    return pat;
}

std::vector<PaletteEntry> Document::palette(int section, int index) const {
    return palette(ItemRef::section(section), index);
}

std::vector<PaletteEntry> Document::palette(ItemRef item, int index) const {
    if (!item.isBridge()) {
        if (!validSection(song_, item.index))
            return {};
        return neighbourhood(song_.sections[static_cast<std::size_t>(item.index)], index);
    }
    if (!validBridge(song_, item.index))
        return {};
    const auto& b = song_.bridges[static_cast<std::size_t>(item.index)];
    const auto chords = itemChords(song_, item);
    const Key destKey = song_.sections[static_cast<std::size_t>(b.to)].key;
    return neighbourhoodForChords(destKey, chords, index);
}

std::vector<Route> Document::routes(int bridge) const {
    if (!validBridge(song_, bridge))
        return {};
    const auto& b = song_.bridges[static_cast<std::size_t>(bridge)];
    return routesFor(song_.sections[static_cast<std::size_t>(b.from)].key,
                     song_.sections[static_cast<std::size_t>(b.to)].key);
}

void Document::load(Song song, bool undoable) {
    ++loads_;
    change([&](Song& s) { s = std::move(song); }, undoable);
    if (!undoable)
        history_.clearHistory();
}

void Document::mirror(Song song) {
    change([&](Song& s) { s = std::move(song); }, false);
    history_.clearHistory();
}

void Document::undo() {
    endGroup();
    gesture_ = -1;
    if (auto s = history_.undo(song_)) {
        song_ = std::move(*s);
        changed();
    }
}

void Document::redo() {
    endGroup();
    gesture_ = -1;
    if (auto s = history_.redo(song_)) {
        song_ = std::move(*s);
        changed();
    }
}

void Document::toggleAB() {
    endGroup();
    gesture_ = -1;
    song_ = history_.toggleAB(song_);
    changed();
}

void Document::copyAB() { history_.copyActiveToOther(song_); }

void Document::replaceChord(int section, int index, const Chord& chord) {
    if (!validChord(song_, section, index))
        return;
    change([&](Song& s) {
        auto& c = s.sections[static_cast<std::size_t>(section)].chords[static_cast<std::size_t>(index)];
        c.root = chord.root;
        c.quality = chord.quality;
        c.bass = chord.bass;
        c.family = chord.family;
    });
}

void Document::setVoicingStyle(int section, int index, VoicingStyle style) {
    if (!validChord(song_, section, index))
        return;
    change([&](Song& s) {
        s.sections[static_cast<std::size_t>(section)].chords[static_cast<std::size_t>(index)].style = style;
    });
}

bool Document::stepInversion(int section, int index, int delta) {
    if (!validChord(song_, section, index))
        return false;
    const auto& c = song_.sections[static_cast<std::size_t>(section)].chords[static_cast<std::size_t>(index)];
    const int next = std::clamp(c.inversion + delta, -2, 2);
    if (next == c.inversion)
        return false;
    change([&](Song& s) {
        s.sections[static_cast<std::size_t>(section)].chords[static_cast<std::size_t>(index)].inversion = next;
    });
    return true;
}

void Document::setLevel(int section, int index, int level) {
    if (!validChord(song_, section, index))
        return;
    change([&](Song& s) {
        auto& sec = s.sections[static_cast<std::size_t>(section)];
        auto& c = sec.chords[static_cast<std::size_t>(index)];
        const auto a = analyze(c, sec.key);
        const bool harmonicV =
            sec.key.mode == Mode::minor && a.degree == 4 && (c.family == Family::dom || c.family == Family::maj);
        if (a.diatonic && a.degree >= 0 && !harmonicV) {
            const auto d = diatonic(sec.key, a.degree, level);
            c.quality = d.quality;
            c.family = d.family;
        } else if (hasLadder(c.family)) {
            c.quality = ladder(c.family, level);
        }
    });
}

void Document::setVoiceLead(bool on) {
    if (song_.voiceLead != on)
        change([&](Song& s) { s.voiceLead = on; });
}

void Document::toggleChordLock(int section, int index) {
    if (!validChord(song_, section, index))
        return;
    change([&](Song& s) {
        auto& c = s.sections[static_cast<std::size_t>(section)].chords[static_cast<std::size_t>(index)];
        c.locked = !c.locked;
    });
}

void Document::toggleHarmonyLock() {
    change([&](Song& s) { s.harmonyLocked = !s.harmonyLocked; });
}

void Document::mutateChord(int section, int index) {
    if (!validChord(song_, section, index))
        return;
    const auto weights = lockedWeightsFor(song_, section);
    change([&](Song& s) {
        auto& sec = s.sections[static_cast<std::size_t>(section)];
        ++s.harmonySeed;
        const std::array<float, 12>* w =
            static_cast<std::size_t>(index) < weights.size() ? &weights[static_cast<std::size_t>(index)] : nullptr;
        sec.chords[static_cast<std::size_t>(index)] = mutateSingleChord(sec, index, s.harmonySeed, w);
    });
}

void Document::mutateHarmony(int section, Mutation m) {
    if (!validSection(song_, section))
        return;
    const auto weights = lockedWeightsFor(song_, section);
    change([&](Song& s) {
        auto& sec = s.sections[static_cast<std::size_t>(section)];
        ++s.harmonySeed;
        sec.chords = mutateSectionChords(sec, static_cast<int>(m), s.harmonySeed, &weights);
    });
}

void Document::resizeChordBoundary(int section, int leftIndex, float newLeftBeats, bool gestureStart) {
    if (gestureStart)
        gesture_ = kChordEdgeTag; // the step is taken at the drag's first real change
    if (!validSection(song_, section))
        return;
    auto& sec = song_.sections[static_cast<std::size_t>(section)];
    if (leftIndex < 0 || leftIndex + 1 >= static_cast<int>(sec.chords.size()))
        return;
    const auto li = static_cast<std::size_t>(leftIndex);
    const float pairTotal = sec.chords[li].beats + sec.chords[li + 1].beats;
    if (pairTotal < 2.0f)
        return;
    const float snapped = std::clamp(std::round(newLeftBeats), 1.0f, pairTotal - 1.0f);
    if (std::abs(snapped - sec.chords[li].beats) < 0.01f)
        return;
    if (stepFor(kChordEdgeTag))
        pushHistory();
    sec.chords[li].beats = snapped;
    sec.chords[li + 1].beats = pairTotal - snapped;
    changed();
}

bool Document::splitChord(int section, int index) {
    if (!validChord(song_, section, index))
        return false;
    const auto& sec = song_.sections[static_cast<std::size_t>(section)];
    if (sec.chords.size() >= 16 || sec.chords[static_cast<std::size_t>(index)].beats < 2.0f)
        return false;
    change([&](Song& s) {
        auto& chords = s.sections[static_cast<std::size_t>(section)].chords;
        auto& c = chords[static_cast<std::size_t>(index)];
        const float firstHalf = std::floor(c.beats * 0.5f);
        const float secondHalf = c.beats - firstHalf;
        Chord copy = c;
        c.beats = firstHalf;
        copy.beats = secondHalf;
        copy.locked = false;
        chords.insert(chords.begin() + index + 1, copy);
    });
    return true;
}

bool Document::mergeChordWithNext(int section, int index) {
    if (!validSection(song_, section))
        return false;
    const auto& sec = song_.sections[static_cast<std::size_t>(section)];
    if (index < 0 || index + 1 >= static_cast<int>(sec.chords.size()))
        return false;
    change([&](Song& s) {
        auto& chords = s.sections[static_cast<std::size_t>(section)].chords;
        chords[static_cast<std::size_t>(index)].beats += chords[static_cast<std::size_t>(index + 1)].beats;
        chords.erase(chords.begin() + index + 1);
    });
    return true;
}

void Document::setChordTension(int section, int index, float targetTension, bool gestureStart) {
    if (gestureStart)
        gesture_ = kTensionTag; // the step is taken at the drag's first real change
    if (!validChord(song_, section, index))
        return;
    const auto weights = lockedWeightsFor(song_, section);
    const std::array<float, 12>* w =
        static_cast<std::size_t>(index) < weights.size() ? &weights[static_cast<std::size_t>(index)] : nullptr;
    const Chord solved = solveChordForTension(song_.sections[static_cast<std::size_t>(section)], index, targetTension,
                                              song_.harmonySeed, w);
    auto& cur = song_.sections[static_cast<std::size_t>(section)].chords[static_cast<std::size_t>(index)];
    if (solved.root == cur.root && solved.quality == cur.quality)
        return;
    if (stepFor(kTensionTag))
        pushHistory();
    cur.root = solved.root;
    cur.quality = solved.quality;
    cur.bass = solved.bass;
    cur.family = solved.family;
    changed();
}

namespace {
std::vector<Chord>& ensureBridgeCustomChords(Song& s, int bridge) {
    auto& b = s.bridges[static_cast<std::size_t>(bridge)];
    if (b.customChords.empty())
        b.customChords = itemChords(s, ItemRef::bridge(bridge));
    return b.customChords;
}
} // namespace

void Document::replaceItemChord(ItemRef item, int index, const Chord& chord) {
    if (!item.isBridge()) {
        replaceChord(item.index, index, chord);
        return;
    }
    if (!validBridge(song_, item.index))
        return;
    change([&](Song& s) {
        auto& chords = ensureBridgeCustomChords(s, item.index);
        if (index < 0 || index >= static_cast<int>(chords.size()))
            return;
        auto& c = chords[static_cast<std::size_t>(index)];
        c.root = chord.root;
        c.quality = chord.quality;
        c.bass = chord.bass;
        c.family = chord.family;
    });
}

void Document::setItemVoicingStyle(ItemRef item, int index, VoicingStyle style) {
    if (!item.isBridge()) {
        setVoicingStyle(item.index, index, style);
        return;
    }
    if (!validBridge(song_, item.index))
        return;
    change([&](Song& s) {
        auto& chords = ensureBridgeCustomChords(s, item.index);
        if (index >= 0 && index < static_cast<int>(chords.size()))
            chords[static_cast<std::size_t>(index)].style = style;
    });
}

bool Document::stepItemInversion(ItemRef item, int index, int delta) {
    if (!item.isBridge())
        return stepInversion(item.index, index, delta);
    if (!validBridge(song_, item.index))
        return false;
    const auto curList = itemChords(song_, item);
    if (index < 0 || index >= static_cast<int>(curList.size()))
        return false;
    const int next = std::clamp(curList[static_cast<std::size_t>(index)].inversion + delta, -2, 2);
    if (next == curList[static_cast<std::size_t>(index)].inversion)
        return false;
    change([&](Song& s) {
        auto& chords = ensureBridgeCustomChords(s, item.index);
        if (index >= 0 && index < static_cast<int>(chords.size()))
            chords[static_cast<std::size_t>(index)].inversion = next;
    });
    return true;
}

void Document::setItemLevel(ItemRef item, int index, int level) {
    if (!item.isBridge()) {
        setLevel(item.index, index, level);
        return;
    }
    if (!validBridge(song_, item.index))
        return;
    change([&](Song& s) {
        const Key destKey =
            s.sections[static_cast<std::size_t>(s.bridges[static_cast<std::size_t>(item.index)].to)].key;
        auto& chords = ensureBridgeCustomChords(s, item.index);
        if (index < 0 || index >= static_cast<int>(chords.size()))
            return;
        auto& c = chords[static_cast<std::size_t>(index)];
        const auto a = analyze(c, destKey);
        if (a.diatonic && a.degree >= 0) {
            const auto d = diatonic(destKey, a.degree, level);
            c.quality = d.quality;
            c.family = d.family;
        } else if (hasLadder(c.family)) {
            c.quality = ladder(c.family, level);
        }
    });
}

void Document::toggleItemChordLock(ItemRef item, int index) {
    if (!item.isBridge()) {
        toggleChordLock(item.index, index);
        return;
    }
    if (!validBridge(song_, item.index))
        return;
    change([&](Song& s) {
        auto& chords = ensureBridgeCustomChords(s, item.index);
        if (index >= 0 && index < static_cast<int>(chords.size()))
            chords[static_cast<std::size_t>(index)].locked = !chords[static_cast<std::size_t>(index)].locked;
    });
}

void Document::mutateItemChord(ItemRef item, int index) {
    if (!item.isBridge()) {
        mutateChord(item.index, index);
        return;
    }
    if (!validBridge(song_, item.index))
        return;
    change([&](Song& s) {
        const auto& b = s.bridges[static_cast<std::size_t>(item.index)];
        const Key destKey = s.sections[static_cast<std::size_t>(b.to)].key;
        auto& chords = ensureBridgeCustomChords(s, item.index);
        if (index < 0 || index >= static_cast<int>(chords.size()))
            return;
        ++s.harmonySeed;
        Section tmp;
        tmp.key = destKey;
        tmp.bars = b.bars;
        tmp.chords = chords;
        chords[static_cast<std::size_t>(index)] = mutateSingleChord(tmp, index, s.harmonySeed, nullptr);
    });
}

void Document::setStyle(Role role, int style) {
    change([&](Song& s) { s.part(role).style = style; });
}

void Document::stepStyle(Role role, int delta) {
    const int n = static_cast<int>(styleNames(role).size());
    if (n <= 0)
        return;
    change([&](Song& s) {
        auto& st = s.part(role).style;
        st = ((st + delta) % n + n) % n;
    });
}

void Document::setDensity(Role role, float density, bool gestureStart) {
    if (gestureStart)
        pushHistory();
    song_.part(role).density = std::clamp(density, 0.0f, 1.0f);
    changed();
}

void Document::setRegister(Role role, int reg) {
    change([&](Song& s) { s.part(role).reg = reg; });
}

void Document::setRate(Role role, float rate) {
    change([&](Song& s) { s.part(role).rate = rate; });
}

void Document::mutate(Role role, Mutation m, ItemRef focus) {
    const ItemRef item = validItem(song_, focus) ? focus : ItemRef::section(0);
    const Pattern prev = pattern(item);
    change([&](Song& s) {
        std::erase_if(s.barSeeds, [&](const BarSeed& bs) { return bs.item == item && bs.role == role; });
        pickBestPartSeeds(s, item, role, m, &prev);
    });
}

void Document::globalMutate(ItemRef focus, Mutation m, bool alsoRollStyles) {
    const ItemRef item = validItem(song_, focus) ? focus : ItemRef::section(0);
    const Pattern prev = pattern(item);
    const SlotPitchWeights weights = !item.isBridge() ? lockedWeightsFor(song_, item.index) : SlotPitchWeights{};

    change([&](Song& s) {
        ++s.harmonySeed;

        // 1. Mutate unlocked Harmony (staying strictly in section's key, adapting to locked Melody/Bass/Pins!)
        if (!s.harmonyLocked) {
            if (!item.isBridge() && validSection(s, item.index)) {
                auto& sec = s.sections[static_cast<std::size_t>(item.index)];
                sec.chords = mutateSectionChords(sec, static_cast<int>(m), s.harmonySeed, &weights);
            } else if (item.isBridge() && validBridge(s, item.index)) {
                auto& b = s.bridges[static_cast<std::size_t>(item.index)];
                const auto rs = routesFor(s.sections[static_cast<std::size_t>(b.from)].key,
                                          s.sections[static_cast<std::size_t>(b.to)].key);
                if (rs.size() > 1) {
                    const std::size_t idx = static_cast<std::size_t>(s.harmonySeed) % rs.size();
                    b.route = rs[idx].id == b.route ? rs[(idx + 1) % rs.size()].id : rs[idx].id;
                }
            }
        }

        // 2. Optionally roll unlocked parts' shapes/styles (skipping Off styles so parts don't vanish unexpectedly)
        if (alsoRollStyles) {
            for (const Role role : {Role::bass, Role::chords, Role::melody, Role::arp}) {
                auto& p = s.part(role);
                if (p.locked || p.mute || styleIsOff(role, p.style))
                    continue;
                const auto names = styleNames(role);
                const int activeCount = (!names.empty() && names.back() == "Off") ? static_cast<int>(names.size()) - 1
                                                                                  : static_cast<int>(names.size());
                if (activeCount > 1) {
                    const std::uint32_t h =
                        (s.harmonySeed * 2654435761u) ^ (static_cast<std::uint32_t>(role) * 7919u) ^ p.seedR;
                    int nextStyle = static_cast<int>(h % static_cast<std::uint32_t>(activeCount));
                    if (nextStyle == p.style)
                        nextStyle = (nextStyle + 1) % activeCount;
                    p.style = nextStyle;
                }
            }
        }

        // 3. Mutate every unlocked active part in interlocking anchor order using Best-of-6 scoring.
        for (const Role role : {Role::bass, Role::chords, Role::melody, Role::arp}) {
            auto& p = s.part(role);
            if (p.locked || p.mute || styleIsOff(role, p.style))
                continue;
            std::erase_if(s.barSeeds, [&](const BarSeed& bs) { return bs.item == item && bs.role == role; });
            pickBestPartSeeds(s, item, role, m, &prev);
        }
    });
}

void Document::mutateBar(ItemRef item, Role role, int bar) {
    if (!validItem(song_, item) || bar < 0 || bar >= itemBars(song_, item))
        return;
    const Pattern prev = pattern(item);
    change([&](Song& s) {
        auto it = std::find_if(s.barSeeds.begin(), s.barSeeds.end(),
                               [&](const BarSeed& bs) { return bs.item == item && bs.role == role && bs.bar == bar; });
        std::uint32_t base = it != s.barSeeds.end() ? it->seed : 0u;
        if (it == s.barSeeds.end()) {
            s.barSeeds.push_back({item, role, bar, 1u});
            it = std::prev(s.barSeeds.end());
        }
        float bestScore = -1e9f;
        std::uint32_t bestSeed = base + 1u;
        for (int k = 1; k <= 6; ++k) {
            it->seed = base + static_cast<std::uint32_t>(k * 3 - 2);
            const auto cand = buildPattern(s, item);
            const float sc = scorePartCandidate(cand, role, &prev);
            if (sc > bestScore) {
                bestScore = sc;
                bestSeed = it->seed;
            }
        }
        it->seed = bestSeed;
    });
}

void Document::pinBar(ItemRef item, Role role, int bar) {
    if (!validItem(song_, item) || role == Role::chords || bar < 0 || bar >= itemBars(song_, item))
        return;
    const auto pat = pattern(item);
    const float s0 = static_cast<float>(bar * kStepsPerBar);
    const float s1 = s0 + static_cast<float>(kStepsPerBar);
    change([&](Song& s) {
        for (const auto& n : pat.notes) {
            if (n.role != role || n.start < s0 - 0.01f || n.start >= s1 - 0.01f)
                continue;
            const bool exists = std::any_of(s.pins.begin(), s.pins.end(), [&](const Pin& p) {
                return p.item == item && p.role == role && std::abs(p.start - n.start) < 0.01f && p.pitch == n.pitch;
            });
            if (!exists)
                s.pins.push_back({item, role, n.start, n.dur, n.pitch});
        }
    });
}

void Document::clearBarPins(ItemRef item, Role role, int bar) {
    if (!validItem(song_, item) || bar < 0 || bar >= itemBars(song_, item))
        return;
    const float s0 = static_cast<float>(bar * kStepsPerBar);
    const float s1 = s0 + static_cast<float>(kStepsPerBar);
    change([&](Song& s) {
        std::erase_if(s.pins, [&](const Pin& p) {
            return p.item == item && p.role == role && p.start >= s0 - 0.01f && p.start < s1 - 0.01f;
        });
    });
}

void Document::clearBarSeeds(ItemRef item, Role role) {
    change([&](Song& s) {
        std::erase_if(s.barSeeds, [&](const BarSeed& bs) { return bs.item == item && bs.role == role; });
    });
}

void Document::applyTake(Role role, int take) {
    change([&](Song& s) {
        auto& p = s.part(role);
        p.seedR += static_cast<std::uint32_t>(take * 13);
        p.seedP += static_cast<std::uint32_t>(take * 7);
    });
}

void Document::toggleMute(Role role) {
    change([&](Song& s) { s.part(role).mute = !s.part(role).mute; });
}

void Document::toggleSolo(Role role) {
    change([&](Song& s) { s.part(role).solo = !s.part(role).solo; });
}

void Document::togglePartLock(Role role) {
    change([&](Song& s) { s.part(role).locked = !s.part(role).locked; });
}

void Document::unlockAll() {
    change([&](Song& s) {
        s.harmonyLocked = false;
        for (auto& sec : s.sections)
            for (auto& c : sec.chords)
                c.locked = false;
        for (auto& p : s.parts)
            p.locked = false;
    });
}

void Document::setMidiChannel(Role role, int channel) {
    change([&](Song& s) { s.part(role).midiChannel = std::clamp(channel, 0, 16); });
}

void Document::resetMidiChannels() {
    change([&](Song& s) {
        for (auto& p : s.parts)
            p.midiChannel = 0;
    });
}

void Document::togglePin(ItemRef item, const Note& note) {
    if (!validItem(song_, item) || note.role == Role::chords)
        return;
    change([&](Song& s) {
        auto it = std::find_if(s.pins.begin(), s.pins.end(), [&](const Pin& p) {
            return p.item == item && p.role == note.role && std::abs(p.start - note.start) < 0.01f &&
                   p.pitch == note.pitch;
        });
        if (it != s.pins.end())
            s.pins.erase(it);
        else
            s.pins.push_back({item, note.role, note.start, note.dur, note.pitch});
    });
}

void Document::clearPins(ItemRef item, Role role) {
    change([&](Song& s) { std::erase_if(s.pins, [&](const Pin& p) { return p.item == item && p.role == role; }); });
}

int Document::pinCount(ItemRef item, Role role) const {
    return static_cast<int>(std::count_if(song_.pins.begin(), song_.pins.end(),
                                          [&](const Pin& p) { return p.item == item && p.role == role; }));
}

void Document::cycleStutter(ItemRef item, int step) {
    if (!validItem(song_, item) || step < 0 || step >= itemBars(song_, item) * kStepsPerBar)
        return;
    change([&](Song& s) {
        auto& cells = itemStutter(s, item);
        const auto it = cells.find(step);
        const Stutter cur = it == cells.end() ? Stutter::none : it->second;
        // Musical cycle: Off -> Accent -> Rest (gate) -> Fill -> Roll 1/32 -> Off
        const Stutter next = cur == Stutter::none     ? Stutter::accent
                             : cur == Stutter::accent ? Stutter::gate
                             : cur == Stutter::gate   ? Stutter::fill
                             : cur == Stutter::fill   ? Stutter::r32
                                                      : Stutter::none;
        if (next == Stutter::none)
            cells.erase(step);
        else
            cells[step] = next;
    });
}

void Document::setGrooveCell(ItemRef item, int step, Stutter cell) {
    if (!validItem(song_, item) || step < 0 || step >= itemBars(song_, item) * kStepsPerBar)
        return;
    change([&](Song& s) {
        auto& cells = itemStutter(s, item);
        if (cell == Stutter::none)
            cells.erase(step);
        else
            cells[step] = cell;
    });
}

void Document::clearGroove(ItemRef item) {
    if (!validItem(song_, item))
        return;
    change([&](Song& s) { itemStutter(s, item).clear(); });
}

void Document::applyGroovePreset(ItemRef item, int presetIndex) {
    if (!validItem(song_, item))
        return;
    change([&](Song& s) {
        const int bars = itemBars(s, item);
        auto& cells = itemStutter(s, item);
        cells.clear();
        for (int b = 0; b < bars; ++b) {
            const int base = b * kStepsPerBar;
            if (presetIndex == 0) { // UKG Pocket
                cells[base + 6] = Stutter::accent;
                cells[base + 14] = Stutter::accent;
                if (b == bars - 1)
                    cells[base + 15] = Stutter::fill;
            } else if (presetIndex == 1) { // Funk Breaks
                cells[base + 0] = Stutter::accent;
                cells[base + 7] = Stutter::gate;
                cells[base + 10] = Stutter::accent;
                if (b % 2 == 1)
                    cells[base + 14] = Stutter::fill;
            } else if (presetIndex == 2) { // Syncopated Drop
                cells[base + 4] = Stutter::gate;
                cells[base + 6] = Stutter::accent;
                cells[base + 12] = Stutter::accent;
                if (b == bars - 1) {
                    cells[base + 13] = Stutter::gate;
                    cells[base + 14] = Stutter::fill;
                }
            } else if (presetIndex == 3) { // Turnaround Fill
                if (b == bars - 1) {
                    cells[base + 12] = Stutter::accent;
                    cells[base + 13] = Stutter::r32;
                    cells[base + 14] = Stutter::fill;
                } else {
                    cells[base + 14] = Stutter::accent;
                }
            }
        }
    });
}

void Document::toggleGrooveRole(Role role) {
    change([&](Song& s) { s.grooveMask ^= static_cast<std::uint8_t>(1u << static_cast<unsigned>(role)); });
}

void Document::setGrooveMask(std::uint8_t mask) {
    change([&](Song& s) { s.grooveMask = static_cast<std::uint8_t>(mask & 0x0Fu); });
}

void Document::setHumanize(float humanize, bool gestureStart) {
    if (gestureStart)
        pushHistory();
    song_.humanize = std::clamp(humanize, 0.0f, 1.0f);
    changed();
}

void Document::applyMelodyContour(ItemRef item, const std::vector<std::pair<float, int>>& strokes) {
    if (!validItem(song_, item) || strokes.empty())
        return;
    const Pattern pat = pattern(item);
    const int total = std::max(1, pat.totalSteps());
    if (pat.spans.empty())
        return;

    // Sample the drawn contour on clean musical 8th-note / syncopated slots across the stroke's span.
    float minS = static_cast<float>(total), maxS = 0.0f;
    for (const auto& [st, _] : strokes) {
        minS = std::min(minS, st);
        maxS = std::max(maxS, st);
    }
    const int slotStart = std::clamp(static_cast<int>(std::floor(minS / 2.0f)) * 2, 0, total - 2);
    const int slotEnd = std::clamp(static_cast<int>(std::ceil((maxS + 0.1f) / 2.0f)) * 2, slotStart + 2, total);

    const auto snapPitch = [&](int rawPitch, float step, bool strong) {
        const int si = pat.spanAt(step + 0.01f);
        const auto& sp = pat.spans[static_cast<std::size_t>(std::clamp(si, 0, static_cast<int>(pat.spans.size()) - 1))];
        const auto ct = chordPcs(sp.chord);
        std::vector<int> allowed = ct;
        if (!strong) {
            for (int iv : scaleIntervals(pat.key.mode)) {
                const int pc = mod12(pat.key.tonic + iv);
                bool rubs = false;
                for (int c : ct)
                    if (mod12(pc - c) == 1 || mod12(c - pc) == 1)
                        rubs = true;
                if (!rubs && std::find(allowed.begin(), allowed.end(), pc) == allowed.end())
                    allowed.push_back(pc);
            }
        }
        int best = std::clamp(rawPitch, 52, 88);
        int bestDist = 100;
        for (int d = 0; d <= 6; ++d) {
            for (int cand : {rawPitch + d, rawPitch - d}) {
                if (cand < 52 || cand > 88)
                    continue;
                if (std::find(allowed.begin(), allowed.end(), mod12(cand)) != allowed.end() && d < bestDist) {
                    bestDist = d;
                    best = cand;
                }
            }
        }
        return best;
    };

    change([&](Song& s) {
        // Replace melody pins within the sketched horizontal range so re-sketching feels fluid and direct.
        std::erase_if(s.pins, [&](const Pin& p) {
            return p.item == item && p.role == Role::melody && p.start >= static_cast<float>(slotStart) - 0.1f &&
                   p.start < static_cast<float>(slotEnd) - 0.05f;
        });
        int lastPitch = -1;
        for (int st = slotStart; st < slotEnd; st += 2) {
            // Find nearest stroke sample to this 8th-note slot
            const float center = static_cast<float>(st) + 0.5f;
            float bestD = 1e9f;
            int rawPitch = 69;
            for (const auto& [sx, sp] : strokes) {
                const float d = std::abs(sx - center);
                if (d < bestD) {
                    bestD = d;
                    rawPitch = sp;
                }
            }
            if (bestD > 2.2f)
                continue;
            const bool strong = (st % 8 == 0);
            const int pitch = snapPitch(rawPitch, static_cast<float>(st), strong);
            // Tie repeated consecutive pitches into a clean sustained note instead of machine-gunning 8ths!
            if (pitch == lastPitch && !s.pins.empty() && s.pins.back().item == item &&
                s.pins.back().role == Role::melody &&
                std::abs((s.pins.back().start + s.pins.back().dur) - static_cast<float>(st)) < 0.5f &&
                s.pins.back().dur < 6.0f) {
                s.pins.back().dur = std::min(6.0f, s.pins.back().dur + 2.0f);
                continue;
            }
            s.pins.push_back({item, Role::melody, static_cast<float>(st), 1.85f, pitch});
            lastPitch = pitch;
        }
        // Make sure Melody is audible if it was Off when the user drew a melody!
        if (styleIsOff(Role::melody, s.part(Role::melody).style))
            s.part(Role::melody).style = 0;
    });
}

void Document::moveOrAddPin(ItemRef item, Role role, float oldStart, int oldPitch, float newStart, int newPitch,
                            float newDur, bool snapToScale, bool gestureStart) {
    if (!validItem(song_, item) || role == Role::chords)
        return;
    const Pattern pat = pattern(item);
    const int total = std::max(1, pat.totalSteps());
    const float clampedStart = std::clamp(std::round(newStart * 2.0f) * 0.5f, 0.0f, static_cast<float>(total) - 0.5f);
    const float clampedDur = std::clamp(newDur, 0.5f, static_cast<float>(total) - clampedStart);
    int pitch = std::clamp(newPitch, role == Role::bass ? 28 : 48, role == Role::bass ? 60 : 92);

    if (snapToScale && !pat.spans.empty()) {
        const int si = pat.spanAt(clampedStart + 0.01f);
        const auto& sp = pat.spans[static_cast<std::size_t>(std::clamp(si, 0, static_cast<int>(pat.spans.size()) - 1))];
        const auto ct = chordPcs(sp.chord);
        std::vector<int> allowed = ct;
        for (int iv : scaleIntervals(pat.key.mode)) {
            const int pc = mod12(pat.key.tonic + iv);
            if (std::find(allowed.begin(), allowed.end(), pc) == allowed.end())
                allowed.push_back(pc);
        }
        for (int d = 0; d <= 6; ++d) {
            if (std::find(allowed.begin(), allowed.end(), mod12(pitch + d)) != allowed.end()) {
                pitch += d;
                break;
            }
            if (std::find(allowed.begin(), allowed.end(), mod12(pitch - d)) != allowed.end()) {
                pitch -= d;
                break;
            }
        }
    }

    if (gestureStart)
        pushHistory();
    auto it = std::find_if(song_.pins.begin(), song_.pins.end(), [&](const Pin& p) {
        return p.item == item && p.role == role && std::abs(p.start - oldStart) < 0.15f && p.pitch == oldPitch;
    });
    if (it != song_.pins.end()) {
        it->start = clampedStart;
        it->pitch = pitch;
        it->dur = clampedDur;
    } else {
        song_.pins.push_back({item, role, clampedStart, clampedDur, pitch});
    }
    changed();
}

void Document::setMoodEnergy(float brightness, float energy, bool gestureStart) {
    if (gestureStart)
        pushHistory();
    const float b = std::clamp(brightness, 0.0f, 1.0f);
    const float e = std::clamp(energy, 0.0f, 1.0f);
    const VoicingStyle oldStyle = energyVoicing(song_.energy);
    const VoicingStyle newStyle = energyVoicing(e);
    song_.modalBrightness = b;
    song_.energy = e;
    if (newStyle != oldStyle) {
        for (auto& sec : song_.sections)
            for (auto& c : sec.chords)
                if (!c.locked)
                    c.style = newStyle;
    }
    changed();
}

void Document::toggleDeriveFromA(int section) {
    if (!validSection(song_, section) || section == 0)
        return;
    change([&](Song& s) {
        auto& sec = s.sections[static_cast<std::size_t>(section)];
        sec.deriveFromA = !sec.deriveFromA;
    });
}

void Document::toggleHocketArp() {
    change([&](Song& s) { s.hocketArp = !s.hocketArp; });
}

void Document::toggleContraryMotion() {
    change([&](Song& s) { s.contraryMotion = !s.contraryMotion; });
}

void Document::setKickMode(KickMode mode) {
    change([&](Song& s) { s.kickMode = mode; });
}

void Document::setKickMask(std::uint16_t mask) {
    change([&](Song& s) { s.kickMask = mask; });
}

void Document::importMelodyRiffAndHarmonize(int section, const std::vector<Pin>& riffNotes) {
    if (!validSection(song_, section) || riffNotes.empty())
        return;
    const ItemRef ref = ItemRef::section(section);
    change([&](Song& s) {
        // 1. Replace Melody pins in this section with the captured riff & lock Melody!
        std::erase_if(s.pins, [&](const Pin& p) { return p.item == ref && p.role == Role::melody; });
        for (auto pin : riffNotes) {
            pin.item = ref;
            pin.role = Role::melody;
            s.pins.push_back(pin);
        }
        if (styleIsOff(Role::melody, s.part(Role::melody).style))
            s.part(Role::melody).style = 0;
        s.part(Role::melody).locked = true;

        // 2. Reharmonize Chords around the captured melody riff using weighted pitch-class scoring!
        if (!s.harmonyLocked) {
            const auto weights = lockedWeightsFor(s, section);
            ++s.harmonySeed;
            auto& sec = s.sections[static_cast<std::size_t>(section)];
            sec.chords = mutateSectionChords(sec, 2, s.harmonySeed, &weights);
        }
        // 3. Interlock unlocked Bass, Chords & Arp around the new harmony + locked melody riff!
        for (const Role role : {Role::bass, Role::chords, Role::arp}) {
            auto& p = s.part(role);
            if (p.locked || p.mute || styleIsOff(role, p.style))
                continue;
            pickBestPartSeeds(s, ref, role, Mutation::twist, nullptr);
        }
    });
}

void Document::setRoute(int bridge, RouteId route) {
    if (validBridge(song_, bridge))
        change([&](Song& s) {
            auto& b = s.bridges[static_cast<std::size_t>(bridge)];
            b.route = route;
            b.customChords.clear();
            b.customChoreo = false;
            b.dropBreath = -1;
        });
}

void Document::setBridgeBars(int bridge, int bars) {
    if (validBridge(song_, bridge))
        change([&](Song& s) {
            auto& b = s.bridges[static_cast<std::size_t>(bridge)];
            const int nb = std::clamp(bars, 1, kMaxBridgeBars);
            const float k = static_cast<float>(nb) / static_cast<float>(b.bars);
            for (auto& p : s.pins)
                if (p.item == ItemRef::bridge(bridge)) {
                    p.start *= k;
                    p.dur *= k;
                }
            for (auto& c : b.customChords)
                c.beats *= k;
            StutterCells cells;
            for (const auto& [step, cell] : b.stutter) {
                const int ns = static_cast<int>(std::lround(static_cast<float>(step) * k));
                if (ns >= 0 && ns < nb * kStepsPerBar)
                    cells[ns] = cell;
            }
            b.stutter = std::move(cells);
            b.bars = nb;
        });
}

void Document::cycleBridgeChoreo(int bridge, Role role, int quarter) {
    if (!validBridge(song_, bridge) || quarter < 0 || quarter >= 4)
        return;
    change([&](Song& s) {
        auto& b = s.bridges[static_cast<std::size_t>(bridge)];
        if (!b.customChoreo) {
            b.choreo = effectiveBridgeChoreo(s, bridge);
            b.customChoreo = true;
        }
        auto& cell = b.choreo[static_cast<std::size_t>(role)][static_cast<std::size_t>(quarter)];
        cell = static_cast<BridgeRoleMode>((static_cast<int>(cell) + 1) % 4);
    });
}

void Document::setBridgeChoreo(int bridge, Role role, int quarter, BridgeRoleMode mode) {
    if (!validBridge(song_, bridge) || quarter < 0 || quarter >= 4)
        return;
    change([&](Song& s) {
        auto& b = s.bridges[static_cast<std::size_t>(bridge)];
        if (!b.customChoreo) {
            b.choreo = effectiveBridgeChoreo(s, bridge);
            b.customChoreo = true;
        }
        b.choreo[static_cast<std::size_t>(role)][static_cast<std::size_t>(quarter)] = mode;
    });
}

void Document::resetBridgeChoreo(int bridge) {
    if (!validBridge(song_, bridge))
        return;
    change([&](Song& s) {
        auto& b = s.bridges[static_cast<std::size_t>(bridge)];
        b.customChoreo = false;
        b.dropBreath = -1;
    });
}

void Document::setBridgeDropBreath(int bridge, bool on) {
    if (!validBridge(song_, bridge))
        return;
    change([&](Song& s) { s.bridges[static_cast<std::size_t>(bridge)].dropBreath = on ? 1 : 0; });
}

void Document::mutateBridgeChords(int bridge) {
    if (!validBridge(song_, bridge))
        return;
    change([&](Song& s) {
        auto& b = s.bridges[static_cast<std::size_t>(bridge)];
        auto& chords = ensureBridgeCustomChords(s, bridge);
        ++s.harmonySeed;
        chords = mutateBridgeChordList(s.sections[static_cast<std::size_t>(b.from)].key,
                                       s.sections[static_cast<std::size_t>(b.to)].key, chords, s.harmonySeed);
    });
}

void Document::resetBridgeChords(int bridge) {
    if (!validBridge(song_, bridge))
        return;
    change([&](Song& s) { s.bridges[static_cast<std::size_t>(bridge)].customChords.clear(); });
}

void Document::setSectionKey(int section, Key key) {
    if (!validSection(song_, section))
        return;
    change([&](Song& s) {
        auto& sec = s.sections[static_cast<std::size_t>(section)];
        const Key old = sec.key;
        if (key.mode != old.mode)
            for (auto& c : sec.chords) {
                const auto a = analyze(c, old);
                if (a.diatonic && a.degree >= 0) {
                    const auto d = diatonic({old.tonic, key.mode}, a.degree, levelOf(c), c.beats);
                    c.root = d.root;
                    c.quality = d.quality;
                    c.family = d.family;
                    c.bass = -1; // a slash bass from the old mode (B under Gm7) is not in the new one
                }
            }
        const int d = key.tonic - old.tonic;
        const int shortWay = mod12(d + 6) - 6; // pins move the short way round
        for (auto& c : sec.chords) {
            c.root = mod12(c.root + d);
            if (c.bass >= 0)
                c.bass = mod12(c.bass + d);
        }
        for (auto& p : s.pins)
            if (p.item == ItemRef::section(section))
                p.pitch += shortWay;
        sec.key = {mod12(key.tonic), key.mode};
    });
}

void Document::setSectionBars(int section, int bars) {
    if (!validSection(song_, section))
        return;
    change([&](Song& s) {
        auto& sec = s.sections[static_cast<std::size_t>(section)];
        const int nb = std::clamp(bars, 1, kMaxSectionBars);
        const float k = static_cast<float>(nb) / static_cast<float>(sec.bars);
        std::vector<Chord> src(sec.chords.begin(),
                               sec.chords.begin() + std::min<std::ptrdiff_t>(4, std::ssize(sec.chords)));
        for (auto& c : src)
            c.beats = static_cast<float>(nb * 4) / static_cast<float>(src.size());
        sec.chords = src;
        for (auto& p : s.pins)
            if (p.item == ItemRef::section(section)) {
                p.start *= k;
                p.dur *= k;
            }
        StutterCells cells;
        for (const auto& [step, cell] : sec.stutter) {
            const int ns = static_cast<int>(std::lround(static_cast<float>(step) * k));
            if (ns < nb * kStepsPerBar)
                cells[ns] = cell;
        }
        sec.stutter = cells;
        sec.bars = nb;
    });
}

void Document::loadProgression(int section, const Progression& progression) {
    if (!validSection(song_, section))
        return;
    change([&](Song& s) {
        auto& sec = s.sections[static_cast<std::size_t>(section)];
        sec.chords = realise(progression, sec.key, sec.bars);
    });
}

void Document::setSectionName(int section, std::string name) {
    if (validSection(song_, section))
        change([&](Song& s) { s.sections[static_cast<std::size_t>(section)].name = std::move(name); });
}

bool Document::addSection() {
    if (song_.sections.size() >= static_cast<std::size_t>(kMaxSections))
        return false;
    change([&](Song& s) {
        const auto& first = s.sections.front();
        Section sec;
        const std::size_t n = s.sections.size();
        sec.name = std::string(kDefaultNames[std::min<std::size_t>(n, kDefaultNames.size() - 1)]);
        // A contrasting key: the first section's relative, or its subdominant when that is taken.
        Key key = first.key.mode == Mode::minor ? Key{mod12(first.key.tonic + 3), Mode::major}
                                                : Key{mod12(first.key.tonic + 9), Mode::minor};
        if (std::any_of(s.sections.begin(), s.sections.end(), [&](const Section& x) { return x.key == key; }))
            key = {mod12(first.key.tonic + 5), first.key.mode};
        sec.key = key;
        sec.bars = 4;
        const auto list = progressionsFor(key.mode);
        sec.chords = realise(*list[n % list.size()], key, sec.bars);
        s.sections.push_back(sec);
    });
    return true;
}

bool Document::removeSection(int section) {
    if (!validSection(song_, section) || song_.sections.size() <= 1)
        return false;
    change([&](Song& s) {
        s.sections.erase(s.sections.begin() + section);
        const auto remap = [section](int x) { return x > section ? x - 1 : x; };
        // Pins and bar seeds move with their bridge and go when it does (see normaliseBridges), so map each
        // surviving bridge's old index to its index in `kept` rather than dropping everything on a bridge.
        std::vector<Bridge> kept;
        std::vector<int> keptIndex(s.bridges.size(), -1);
        for (std::size_t i = 0; i < s.bridges.size(); ++i) {
            auto b = s.bridges[i];
            if (b.from != section && b.to != section) {
                b.from = remap(b.from);
                b.to = remap(b.to);
                keptIndex[i] = static_cast<int>(kept.size());
                kept.push_back(b);
            }
        }
        s.bridges = kept;
        const auto keptBridge = [&](int old) {
            return old >= 0 && static_cast<std::size_t>(old) < keptIndex.size()
                       ? keptIndex[static_cast<std::size_t>(old)]
                       : -1;
        };
        const auto gone = [&](const ItemRef& item) {
            return item.isBridge() ? keptBridge(item.index) < 0 : item.index == section;
        };
        const auto moved = [&](const ItemRef& item) {
            return item.isBridge() ? keptBridge(item.index) : remap(item.index);
        };
        std::erase_if(s.pins, [&](const Pin& p) { return gone(p.item); });
        for (auto& p : s.pins)
            p.item.index = moved(p.item);
        std::erase_if(s.barSeeds, [&](const BarSeed& bs) { return gone(bs.item); });
        for (auto& bs : s.barSeeds)
            bs.item.index = moved(bs.item);
    });
    return true;
}

void Document::setParam(ParamId id, float value, bool gestureStart) {
    const int i = static_cast<int>(id);
    if (i < kHostParamCount || i >= kParamCount)
        return;
    const int tag = i;
    if (gestureStart)
        gesture_ = tag;
    // The value as the song would hold it, to tell a change from none.
    Song probe;
    probe.parts = song_.parts;
    probe.play = song_.play;
    setSongParam(probe, id, value);
    const float now = songParam(song_, id);
    const float next = songParam(probe, id);
    if (now == next)
        return;
    const bool step = stepFor(tag);
    if (isPlayParam(id)) {
        if (step)
            pushHistory();
        setPlayValue(song_.play, id, next);
        playChanged();
        return;
    }
    const int part = partOf(id);
    if (part >= 0 && id == partParam(part, PartField::density)) {
        setDensity(static_cast<Role>(part), next, step);
        return;
    }
    switch (id) {
    case ParamId::energy:
        setMoodEnergy(song_.modalBrightness, next, step);
        return;
    case ParamId::mood:
        setMoodEnergy(next, song_.energy, step);
        return;
    case ParamId::humanize:
        setHumanize(next, step);
        return;
    default:
        break;
    }
    if (step)
        pushHistory();
    setSongParam(song_, id, next);
    normalise(song_);
    changed();
}

void Document::beginModEdit() {
    modEditOpen_ = true;
    modEditStepTaken_ = false;
}

void Document::setModRoute(int slot, const ModRoute& route) {
    if (slot < 0 || slot >= kModSlotCount)
        return;
    ModRoute r = route;
    r.amount = std::isfinite(r.amount) ? std::clamp(r.amount, -1.0f, 1.0f) : 0.0f;
    const int source = static_cast<int>(r.source);
    const int dest = static_cast<int>(r.dest);
    if (source < 0 || source >= kModSourceCount || dest < 0 || dest >= kParamCount || !isDestination(r.dest)) {
        r.source = ModSource::off;
        r.dest = ParamId::chordsVelocity;
    }
    auto& current = song_.play.matrix[static_cast<std::size_t>(slot)];
    if (current == r)
        return;
    if (!modEditOpen_ || !modEditStepTaken_) {
        pushHistory();
        modEditStepTaken_ = modEditOpen_;
    }
    current = r;
    playChanged();
}

void Document::endModEdit() {
    modEditOpen_ = false;
    modEditStepTaken_ = false;
}

void Document::setMotionCurve(int motion, const hba::dsp::Curve& curve, bool gestureStart) {
    if (motion < 0 || motion >= kMotionCount)
        return;
    const int tag = kParamCount + motion;
    if (gestureStart)
        gesture_ = tag;
    auto& current = song_.play.motion[static_cast<std::size_t>(motion)].curve;
    if (current == curve)
        return;
    if (stepFor(tag))
        pushHistory();
    current = curve;
    playChanged();
}

void Document::setMacroName(int k, std::string name) {
    if (k < 0 || k >= kMacroCount || song_.macroNames[static_cast<std::size_t>(k)] == name)
        return;
    pushHistory();
    song_.macroNames[static_cast<std::size_t>(k)] = std::move(name);
    playChanged();
}

void Document::setBpm(double bpm) {
    change([&](Song& s) { s.bpm = bpm; });
}

void Document::setName(std::string name) {
    change([&](Song& s) { s.name = std::move(name); });
}

} // namespace lg
