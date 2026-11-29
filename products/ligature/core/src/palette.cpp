// SPDX-License-Identifier: AGPL-3.0-or-later
#include "lg/palette.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <string>

namespace lg {

namespace {

using Q = Quality;

const std::vector<Progression>& library() {
    static const std::vector<Progression> kLibrary{
        // Minor
        {"Garage minor", "Garage", Mode::minor, {{0, Q::m9}, {8, Q::maj9}, {5, Q::m9}, {7, Q::d7b9}}},
        {"Future garage", "Garage", Mode::minor, {{0, Q::m9}, {7, Q::m7}, {8, Q::maj9}, {5, Q::m9}}},
        {"m9 planing", "House", Mode::minor, {{0, Q::m9}, {10, Q::m9}, {8, Q::m9}, {10, Q::m9}}},
        {"Dorian vamp", "House", Mode::minor, {{0, Q::m9}, {5, Q::d9}, {0, Q::m9}, {5, Q::d13}}},
        {"Liquid lift", "DnB", Mode::minor, {{0, Q::m9}, {8, Q::maj9}, {3, Q::maj9}, {10, Q::six9}}},
        {"Epic minor", "Trance", Mode::minor, {{0, Q::m9}, {8, Q::maj9}, {3, Q::maj9}, {10, Q::d9}}},
        {"Andalusian", "Pop", Mode::minor, {{0, Q::m9}, {10, Q::d9}, {8, Q::maj9}, {7, Q::d7b9}}},
        {"Neo-soul turn", "Neo-soul", Mode::minor, {{5, Q::m9}, {7, Q::d7b9}, {0, Q::m11}, {8, Q::maj9}}},
        {"Afro minor", "Afro", Mode::minor, {{0, Q::m9}, {5, Q::m9}, {10, Q::d9}, {3, Q::maj9}}},
        {"Drill", "Drill", Mode::minor, {{0, Q::min}, {8, Q::maj7}, {7, Q::d7b9}, {0, Q::m6}}},
        {"Lo-fi ii-V-i", "Lo-fi", Mode::minor, {{2, Q::hdim}, {7, Q::d7b9}, {0, Q::m9}, {0, Q::m9}}},
        {"Phrygian pulse", "Techno", Mode::minor, {{0, Q::m9}, {1, Q::maj9}, {0, Q::m9}, {10, Q::d9}}},
        // Expanded Minor library
        {"Midnight 2-step", "Garage", Mode::minor, {{0, Q::m11}, {3, Q::maj9}, {8, Q::maj9}, {7, Q::m7}}},
        {"Deep velvet", "House", Mode::minor, {{0, Q::m9}, {5, Q::m11}, {8, Q::maj9}, {10, Q::six9}}},
        {"Berlin hypnosis", "Techno", Mode::minor, {{0, Q::m7}, {1, Q::maj7}, {10, Q::m7}, {0, Q::m9}}},
        {"Liquid horizon", "DnB", Mode::minor, {{8, Q::maj9}, {10, Q::add9}, {0, Q::m9}, {3, Q::maj9}}},
        {"Outrun minor", "Synthwave", Mode::minor, {{0, Q::m9}, {8, Q::maj9}, {10, Q::add9}, {5, Q::m9}}},
        {"Velvet Rhodes", "Neo-soul", Mode::minor, {{0, Q::m11}, {10, Q::d13}, {8, Q::maj9}, {7, Q::d7b9}}},
        {"Rainy tape", "Lo-fi", Mode::minor, {{5, Q::m9}, {10, Q::d13}, {3, Q::maj9}, {8, Q::maj9}}},
        {"Lagos sunset", "Afro", Mode::minor, {{0, Q::m9}, {8, Q::maj9}, {5, Q::m9}, {10, Q::add9}}},
        {"Noir jazz", "Jazz", Mode::minor, {{0, Q::m6}, {2, Q::hdim}, {7, Q::d7b9}, {0, Q::m9}}},
        {"Hans lift", "Cinematic", Mode::minor, {{0, Q::min}, {8, Q::maj}, {3, Q::maj}, {10, Q::maj}}},
        // Major
        {"Axis", "Pop", Mode::major, {{0, Q::maj9}, {7, Q::add9, 11}, {9, Q::m9}, {5, Q::maj9}}},
        {"Sad axis", "Pop", Mode::major, {{9, Q::m9}, {5, Q::maj9}, {0, Q::maj9}, {7, Q::add9}}},
        {"Doo-wop", "Pop", Mode::major, {{0, Q::maj9}, {9, Q::m9}, {5, Q::maj9}, {7, Q::d9}}},
        {"Royal road", "City pop", Mode::major, {{5, Q::maj9}, {7, Q::d13}, {4, Q::m7}, {9, Q::m9}}},
        {"City pop", "City pop", Mode::major, {{5, Q::maj9}, {4, Q::m7}, {9, Q::m9}, {2, Q::d9}}},
        {"Garage major", "Garage", Mode::major, {{2, Q::m9}, {7, Q::d13}, {0, Q::maj9}, {9, Q::m9}}},
        {"Mixolydian", "House", Mode::major, {{0, Q::add9}, {10, Q::maj9}, {5, Q::maj9}, {0, Q::add9}}},
        {"Creep", "Pop", Mode::major, {{0, Q::maj9}, {4, Q::d9}, {5, Q::maj9}, {5, Q::m6}}},
        {"Lydian float", "Ambient", Mode::major, {{0, Q::maj9s11}, {2, Q::add9}, {0, Q::maj9s11}, {2, Q::d9}}},
        {"Minor plagal", "Ambient", Mode::major, {{0, Q::maj9}, {4, Q::m7}, {5, Q::maj9}, {5, Q::m6}}},
        {"Gospel lift", "Neo-soul", Mode::major, {{5, Q::maj9}, {4, Q::m7}, {2, Q::m9}, {7, Q::sus4}}},
        {"Pachelbel",
         "Pop",
         Mode::major,
         {{0, Q::maj9}, {7, Q::add9}, {9, Q::m9}, {4, Q::m7}, {5, Q::maj9}, {0, Q::maj9}, {5, Q::maj9}, {7, Q::d9}}},
        // Expanded Major library
        {"Sunlit house", "House", Mode::major, {{5, Q::maj9}, {7, Q::six9}, {9, Q::m11}, {7, Q::add9, 11}}},
        {"Liquid sunrise", "DnB", Mode::major, {{5, Q::maj9}, {9, Q::m9}, {7, Q::add9}, {0, Q::maj9}}},
        {"Sunday soul", "Neo-soul", Mode::major, {{2, Q::m11}, {7, Q::d13}, {0, Q::maj9}, {4, Q::d7b9}}},
        {"Warm nostalgia", "Lo-fi", Mode::major, {{0, Q::maj9}, {4, Q::m7}, {2, Q::m9}, {7, Q::d13}}},
        {"Neon drive", "Synthwave", Mode::major, {{9, Q::m9}, {5, Q::maj9}, {0, Q::add9}, {7, Q::sus4}}},
        {"Amapiano glow", "Afro", Mode::major, {{5, Q::maj9}, {2, Q::m9}, {9, Q::m9}, {7, Q::d13}}},
        {"Autumn jazz", "Jazz", Mode::major, {{2, Q::m9}, {7, Q::d13}, {0, Q::maj9}, {9, Q::d7b9}}},
        {"Widescreen", "Cinematic", Mode::major, {{0, Q::add9}, {5, Q::maj9}, {9, Q::m9}, {7, Q::sus4}}},
        {"Euphoric rise", "Trance", Mode::major, {{9, Q::m7}, {5, Q::maj7}, {0, Q::add9}, {7, Q::add9}}},
        {"Floating glass", "Ambient", Mode::major, {{5, Q::maj9s11}, {0, Q::six9}, {2, Q::m11}, {7, Q::sus4}}},
    };
    return kLibrary;
}

struct PaletteRng {
    std::uint32_t a;
    double operator()() noexcept {
        a += 0x6D2B79F5u;
        std::uint32_t t = (a ^ (a >> 15u)) * (1u | a);
        t = (t + ((t ^ (t >> 7u)) * (61u | t))) ^ t;
        return static_cast<double>(t ^ (t >> 14u)) / 4294967296.0;
    }
};

struct FuncChord {
    Chord chord;
    int func = 0; // 0 = Tonic, 1 = Predominant, 2 = Dominant, 3 = Colour/Borrowed
};

std::vector<FuncChord> functionalPool(Key k, bool includeColour) {
    const int T = k.tonic;
    std::vector<FuncChord> pool;
    if (k.mode == Mode::minor) {
        // Tonic
        pool.push_back({makeChord(T, Q::m9), 0});
        pool.push_back({makeChord(T, Q::m11), 0});
        pool.push_back({makeChord(T, Q::m7), 0});
        pool.push_back({makeChord(T + 3, Q::maj9), 0});
        pool.push_back({makeChord(T + 8, Q::maj9), 0});
        // Predominant
        pool.push_back({makeChord(T + 5, Q::m9), 1});
        pool.push_back({makeChord(T + 5, Q::m11), 1});
        pool.push_back({makeChord(T + 8, Q::maj7), 1});
        pool.push_back({makeChord(T + 2, Q::hdim), 1});
        // Dominant / Pull
        pool.push_back({makeChord(T + 10, Q::d9), 2});
        pool.push_back({makeChord(T + 10, Q::add9), 2});
        pool.push_back({makeChord(T + 7, Q::m7), 2});
        pool.push_back({makeChord(T + 7, Q::d7b9), 2});
        pool.push_back({makeChord(T + 7, Q::sus4), 2});
        if (includeColour) {
            pool.push_back({makeChord(T + 5, Q::d9), 3});   // Dorian IV9
            pool.push_back({makeChord(T + 1, Q::maj9), 3}); // Phrygian bII
            pool.push_back({makeChord(T + 10, Q::m9), 3});  // m9 planing bvii
            pool.push_back({makeChord(T, Q::m6), 3});
        }
    } else {
        // Tonic
        pool.push_back({makeChord(T, Q::maj9), 0});
        pool.push_back({makeChord(T, Q::add9), 0});
        pool.push_back({makeChord(T, Q::six9), 0});
        pool.push_back({makeChord(T + 9, Q::m9), 0});
        pool.push_back({makeChord(T + 4, Q::m7), 0});
        // Predominant
        pool.push_back({makeChord(T + 5, Q::maj9), 1});
        pool.push_back({makeChord(T + 2, Q::m9), 1});
        pool.push_back({makeChord(T + 2, Q::m11), 1});
        pool.push_back({makeChord(T + 5, Q::add9), 1});
        // Dominant / Pull
        pool.push_back({makeChord(T + 7, Q::d13), 2});
        pool.push_back({makeChord(T + 7, Q::d9), 2});
        pool.push_back({makeChord(T + 7, Q::add9, 4.0f, T + 11), 2}); // V/3
        pool.push_back({makeChord(T + 7, Q::sus4), 2});
        pool.push_back({makeChord(T + 10, Q::maj9), 2}); // Mixolydian bVII
        if (includeColour) {
            pool.push_back({makeChord(T + 5, Q::m6), 3});   // minor plagal iv6
            pool.push_back({makeChord(T + 8, Q::maj9), 3}); // borrowed bVI
            pool.push_back({makeChord(T + 4, Q::d9), 3});   // V/vi
            pool.push_back({makeChord(T + 2, Q::d9), 3});   // V/V
            pool.push_back({makeChord(T, Q::maj9s11), 3});  // Lydian tonic
        }
    }
    return pool;
}

float scoreMelodyFit(const Chord& c, const std::array<float, 12>& weights) {
    float totalW = 0.0f;
    for (float w : weights)
        totalW += w;
    if (totalW <= 1e-4f)
        return 0.0f;
    const auto tones = chordPcs(c);
    float score = 0.0f;
    for (int pc = 0; pc < 12; ++pc) {
        const float w = weights[static_cast<std::size_t>(pc)];
        if (w <= 1e-4f)
            continue;
        if (std::find(tones.begin(), tones.end(), pc) != tones.end()) {
            score += 4.5f * w;
        } else {
            bool rubs = false;
            for (int ct : tones)
                if (mod12(pc - ct) == 1 || mod12(ct - pc) == 1)
                    rubs = true;
            score += (rubs ? -6.5f : 1.8f) * w;
        }
    }
    return score / totalW;
}

float transitionBonus(int prevFunc, int curFunc) {
    // Classic functional harmonic gravity: T -> PD/D, PD -> D/T, D -> T, Colour -> any
    static constexpr float kTable[4][4] = {
        {0.4f, 2.2f, 1.8f, 1.4f}, // from Tonic
        {1.2f, 0.5f, 2.6f, 1.4f}, // from Predominant
        {2.8f, 0.4f, 0.3f, 1.2f}, // from Dominant
        {2.0f, 1.6f, 2.0f, 0.4f}, // from Colour
    };
    return kTable[std::clamp(prevFunc, 0, 3)][std::clamp(curFunc, 0, 3)];
}

int chordFunc(const Chord& c, Key k) {
    const auto a = analyze(c, k);
    switch (a.function) {
    case Function::home:
        return 0;
    case Function::away:
        return 1;
    case Function::pull:
        return 2;
    case Function::colour:
        return 3;
    }
    return 0;
}

} // namespace

std::vector<PaletteEntry> neighbourhoodForChords(Key k, const std::vector<Chord>& chords, int index) {
    std::vector<PaletteEntry> out;
    if (chords.empty())
        return out;
    const int n = static_cast<int>(chords.size());
    const int i = std::clamp(index, 0, n - 1);
    const Chord& c = chords[static_cast<std::size_t>(i)];
    const Chord& prev = chords[static_cast<std::size_t>((i - 1 + n) % n)];
    const Chord& next = chords[static_cast<std::size_t>((i + 1) % n)];
    const int lvl = std::clamp(levelOf(c), 1, 2);
    const int T = k.tonic;

    std::vector<Chord> inner;
    for (int d = 0; d < 7; ++d) {
        const Chord x = diatonic(k, d, lvl);
        if (x.root != c.root)
            inner.push_back(x);
    }
    if (k.mode == Mode::minor)
        for (auto& x : inner)
            if (x.root == mod12(T + 7))
                x = makeChord(T + 7, Q::d7b9); // harmonic V

    std::vector<Chord> mid =
        k.mode == Mode::major
            ? std::vector<Chord>{makeChord(T + 5, Q::m9), makeChord(T + 8, Q::maj9), makeChord(T + 10, Q::d9),
                                 makeChord(T + 3, Q::maj9), makeChord(T + 2, Q::hdim)}
            : std::vector<Chord>{makeChord(T + 5, Q::d9), makeChord(T + 1, Q::maj9), makeChord(T, Q::maj9),
                                 makeChord(T + 2, Q::m9), makeChord(T + 11, Q::dim7)};
    mid.push_back(makeChord(next.root + 7, Q::d7b9)); // dominant of the next chord
    mid.push_back(makeChord(next.root + 1, Q::d9));   // its tritone substitute

    const int r = c.root;
    const auto fam = qualityInfo(c.quality).family;
    const bool isMin = fam == Family::min || fam == Family::hdim || fam == Family::dim;
    const Q same = isMin ? Q::m9 : Q::maj9;
    const std::vector<Chord> outside{makeChord(r, isMin ? Q::maj9 : Q::m9),                       // P
                                     isMin ? makeChord(r - 4, Q::maj9) : makeChord(r + 4, Q::m9), // L
                                     isMin ? makeChord(r + 3, Q::maj9) : makeChord(r - 3, Q::m9), // R
                                     makeChord(r + 4, same),
                                     makeChord(r - 4, same), // chromatic mediants
                                     makeChord(r + 3, same),
                                     makeChord(r - 3, same),
                                     isMin ? makeChord(r + 4, Q::maj9) : makeChord(r + 8, Q::m9), // hexatonic pole
                                     makeChord(r, Q::q4),
                                     makeChord(r + 6, same)};

    std::set<std::string> seen{chordName(c)};
    const auto add = [&](const std::vector<Chord>& list, Ring ring, int limit) {
        int count = 0;
        for (const auto& x : list) {
            if (count >= limit)
                break;
            if (!seen.insert(chordName(x)).second)
                continue;
            Chord placed = x;
            placed.beats = c.beats;
            out.push_back({placed, ring, static_cast<int>(sharedPcs(x, prev).size()),
                           static_cast<int>(sharedPcs(x, next).size())});
            ++count;
        }
    };
    add(inner, Ring::inKey, kRingSize[0]);
    add(mid, Ring::borrowed, kRingSize[1]);
    add(outside, Ring::outside, kRingSize[2]);
    return out;
}

std::vector<PaletteEntry> neighbourhood(const Section& section, int index) {
    return neighbourhoodForChords(section.key, section.chords, index);
}

std::optional<Chord> identifyChord(std::uint16_t heldMask, int lowestPc) {
    int held = 0;
    for (int b = 0; b < 12; ++b)
        held += (heldMask >> b) & 1u;
    if (held < 3)
        return std::nullopt;
    int bestScore = -1000;
    Chord best;
    for (int q = 0; q < static_cast<int>(Quality::count); ++q) {
        const auto quality = static_cast<Quality>(q);
        if (quality == Quality::q4)
            continue;
        for (int root = 0; root < 12; ++root) {
            const std::uint16_t tpl = pcMask(makeChord(root, quality));
            int hits = 0, extra = 0, missing = 0;
            for (int b = 0; b < 12; ++b) {
                const bool in = ((heldMask >> b) & 1u) != 0u, want = ((tpl >> b) & 1u) != 0u;
                hits += in && want ? 1 : 0;
                extra += in && !want ? 1 : 0;
                missing += !in && want ? 1 : 0;
            }
            // Every held note should be explained; a missing fifth or ninth costs less than a wrong note.
            const int score = hits * 4 - extra * 5 - missing * 2 + (root == mod12(lowestPc) ? 2 : 0) -
                              static_cast<int>(qualityInfo(quality).intervalCount) / 4;
            if (score > bestScore) {
                bestScore = score;
                best = makeChord(root, quality, 4.0f, mod12(lowestPc) != root ? lowestPc : -1);
            }
        }
    }
    return best;
}

std::span<const Progression> progressions() { return library(); }

std::vector<const Progression*> progressionsFor(Mode mode) {
    std::vector<const Progression*> out;
    for (const auto& p : library())
        if (p.mode == mode)
            out.push_back(&p);
    return out;
}

std::vector<Chord> realise(const Progression& p, Key key, int bars) {
    std::vector<Chord> out;
    const int count = static_cast<int>(p.chords.size());
    const float total = static_cast<float>(bars * 4);
    float at = 0.0f;
    for (int i = 0; i < count; ++i) {
        const auto& pc = p.chords[static_cast<std::size_t>(i)];
        // Share the bars evenly on the quarter-note grid; the last chord takes whatever is left.
        const float end =
            i == count - 1 ? total : std::round(total * static_cast<float>(i + 1) / static_cast<float>(count));
        const float beats = std::max(1.0f, end - at);
        out.push_back(makeChord(key.tonic + pc.interval, pc.quality, beats,
                                pc.bassInterval >= 0 ? key.tonic + pc.bassInterval : -1));
        at += beats;
        if (at >= total)
            break;
    }
    return out;
}

Chord mutateSingleChord(const Section& section, int index, std::uint32_t seed,
                        const std::array<float, 12>* slotWeights) {
    if (section.chords.empty())
        return makeChord(section.key.tonic, section.key.mode == Mode::major ? Quality::maj9 : Quality::m9);
    const int n = static_cast<int>(section.chords.size());
    const int i = std::clamp(index, 0, n - 1);
    const Chord& cur = section.chords[static_cast<std::size_t>(i)];
    const Chord& prev = section.chords[static_cast<std::size_t>((i - 1 + n) % n)];
    const Chord& next = section.chords[static_cast<std::size_t>((i + 1) % n)];
    const auto pool = functionalPool(section.key, true);
    PaletteRng rng{seed * 2654435761u ^ static_cast<std::uint32_t>(i * 7919 + section.key.tonic * 97 + 17)};

    Chord best = cur;
    float bestScore = -1e9f;
    const int prevFunc = chordFunc(prev, section.key);
    const int nextFunc = chordFunc(next, section.key);
    for (const auto& fc : pool) {
        if (fc.chord.root == cur.root && fc.chord.quality == cur.quality)
            continue;
        float score = transitionBonus(prevFunc, fc.func) + transitionBonus(fc.func, nextFunc) * 0.8f;
        score += static_cast<float>(sharedPcs(fc.chord, prev).size()) * 0.45f;
        score += static_cast<float>(sharedPcs(fc.chord, next).size()) * 0.45f;
        if (n > 1 && fc.chord.root == prev.root && fc.chord.quality == prev.quality)
            score -= 5.0f;
        if (n > 1 && fc.chord.root == next.root && fc.chord.quality == next.quality)
            score -= 4.5f;
        if (slotWeights != nullptr)
            score += scoreMelodyFit(fc.chord, *slotWeights) * 1.4f;
        score += static_cast<float>(rng() * 3.8);
        if (score > bestScore) {
            bestScore = score;
            best = fc.chord;
        }
    }
    best.beats = cur.beats;
    best.style = cur.style;
    best.inversion = cur.inversion;
    best.locked = cur.locked;
    return best;
}

std::vector<Chord> mutateSectionChords(const Section& section, int depth, std::uint32_t seed,
                                       const SlotPitchWeights* slotWeights) {
    if (section.chords.empty())
        return {};
    std::vector<Chord> out = section.chords;
    const int n = static_cast<int>(out.size());
    bool anyUnlocked = false;
    for (const auto& c : out)
        anyUnlocked = anyUnlocked || !c.locked;
    if (!anyUnlocked)
        return out;

    PaletteRng rng{seed * 2246822519u ^
                   static_cast<std::uint32_t>(section.key.tonic * 131 + static_cast<int>(section.key.mode) * 997 +
                                              depth * 3571 + 42)};
    const bool allowColour = depth >= 2 || rng() < 0.45;
    const auto pool = functionalPool(section.key, allowColour);

    // Optional fresh progression archetype on Rewrite when NO chords are locked and no locked melody constrains slots.
    const bool allUnlocked = std::all_of(out.begin(), out.end(), [](const Chord& c) { return !c.locked; });
    bool hasWeights = false;
    if (slotWeights != nullptr)
        for (const auto& w : *slotWeights)
            for (float v : w)
                hasWeights = hasWeights || v > 1e-4f;

    if (depth >= 2 && allUnlocked && !hasWeights && rng() < 0.35) {
        const auto progs = progressionsFor(section.key.mode);
        if (!progs.empty()) {
            const int pick = static_cast<int>(std::floor(rng() * static_cast<double>(progs.size())));
            auto fresh = realise(*progs[static_cast<std::size_t>(pick)], section.key, section.bars);
            // Only accept if it actually differs from the current chords.
            bool differs = fresh.size() != out.size();
            for (std::size_t i = 0; !differs && i < fresh.size(); ++i)
                differs = fresh[i].root != out[i].root || fresh[i].quality != out[i].quality;
            if (differs)
                return fresh;
        }
    }

    // Functional-arc templates for 4-slot progressions (0=T, 1=PD, 2=D, 3=Colour) so generated ideas feel deliberate.
    static constexpr std::array<std::array<int, 4>, 6> kArcs{{
        {0, 1, 2, 0}, // classic cadence
        {0, 0, 1, 2}, // building turnaround
        {1, 2, 0, 0}, // soulful plagal/ii-V opening
        {0, 3, 1, 2}, // borrowed colour lift
        {0, 2, 1, 2}, // pop/electronic push-pull
        {1, 0, 3, 2}, // modern emotional arc
    }};
    const auto& arc = kArcs[static_cast<std::size_t>(std::floor(rng() * static_cast<double>(kArcs.size())))];

    for (int i = 0; i < n; ++i) {
        auto& slot = out[static_cast<std::size_t>(i)];
        if (slot.locked)
            continue;

        // Nudge keeps half the slots intact and varies colour/extensions/relative subs gently.
        if (depth == 0) {
            if (n > 2 && rng() < 0.45)
                continue;
            const auto a = analyze(slot, section.key);
            if (rng() < 0.55 && a.diatonic && a.degree >= 0) {
                const int lvl = static_cast<int>(std::floor(rng() * 4.0));
                const Chord d = diatonic(section.key, a.degree, lvl, slot.beats);
                slot.quality = d.quality;
                slot.family = d.family;
                continue;
            }
        }

        const Chord& prev = out[static_cast<std::size_t>((i - 1 + n) % n)];
        const Chord& next = out[static_cast<std::size_t>((i + 1) % n)];
        const int prevFunc = chordFunc(prev, section.key);
        const bool nextLocked = (i + 1 < n) && out[static_cast<std::size_t>(i + 1)].locked;
        const int wantFunc = arc[static_cast<std::size_t>(i % 4)];

        const std::array<float, 12>* w = (slotWeights != nullptr && static_cast<std::size_t>(i) < slotWeights->size())
                                             ? &(*slotWeights)[static_cast<std::size_t>(i)]
                                             : nullptr;

        Chord best = slot;
        float bestScore = -1e9f;
        for (const auto& fc : pool) {
            float score = 0.0f;
            if (i > 0)
                score += transitionBonus(prevFunc, fc.func);
            else if (fc.func == 0 || fc.func == 1)
                score += 1.6f; // strong opening on Tonic or Predominant
            if (fc.func == wantFunc)
                score += 1.5f;
            if (i == n - 1 && (fc.func == 2 || fc.func == 1))
                score += 1.1f; // turnaround energy into loop restart
            if (nextLocked) {
                score += transitionBonus(fc.func, chordFunc(next, section.key)) * 1.2f;
                score += static_cast<float>(sharedPcs(fc.chord, next).size()) * 0.5f;
            }
            if (i > 0)
                score += static_cast<float>(sharedPcs(fc.chord, prev).size()) * 0.4f;
            // Avoid repeating the exact same chord twice in a row unless forced by weights.
            if (i > 0 && fc.chord.root == prev.root && fc.chord.quality == prev.quality)
                score -= 5.5f;
            if (nextLocked && fc.chord.root == next.root && fc.chord.quality == next.quality)
                score -= 5.0f;
            // Encourage freshness vs. what was already in this slot.
            if (fc.chord.root == slot.root && fc.chord.quality == slot.quality)
                score -= (depth == 0 ? 1.5f : 3.2f);
            // Secondary dominant / leading pull into a locked next chord.
            if (nextLocked && mod12(fc.chord.root - next.root) == 7 &&
                qualityInfo(fc.chord.quality).family == Family::dom)
                score += 1.8f;
            if (w != nullptr)
                score += scoreMelodyFit(fc.chord, *w) * 1.8f;
            score += static_cast<float>(rng() * (depth == 0 ? 2.4 : depth == 1 ? 3.8 : 4.6));
            if (score > bestScore) {
                bestScore = score;
                best = fc.chord;
            }
        }
        best.beats = slot.beats;
        best.style = slot.style;
        best.inversion = 0;
        best.locked = false;
        slot = best;
    }
    return out;
}

Chord solveChordForTension(const Section& section, int index, float targetTension, std::uint32_t seed,
                           const std::array<float, 12>* slotWeights) {
    if (section.chords.empty())
        return makeChord(section.key.tonic, section.key.mode == Mode::major ? Quality::maj9 : Quality::m9);
    const int n = static_cast<int>(section.chords.size());
    const int i = std::clamp(index, 0, n - 1);
    const Chord& cur = section.chords[static_cast<std::size_t>(i)];
    const Chord& prev = section.chords[static_cast<std::size_t>((i - 1 + n) % n)];
    const Chord& next = section.chords[static_cast<std::size_t>((i + 1) % n)];
    const float want = std::clamp(targetTension, 0.05f, 0.98f);

    // Build rich candidate pool spanning triad -> 11+ plus colour/borrowed/secondary dominant chords so every
    // tension value across 0.1..0.95 has a crisp, distinct harmonic target.
    std::vector<Chord> candidates;
    const auto base = functionalPool(section.key, true);
    for (const auto& fc : base)
        candidates.push_back(fc.chord);
    for (int d = 0; d < 7; ++d)
        for (int lvl = 0; lvl <= 3; ++lvl)
            candidates.push_back(diatonic(section.key, d, lvl));
    const int T = section.key.tonic;
    candidates.push_back(makeChord(T + 7, Quality::d7b9));
    candidates.push_back(makeChord(T + 11, Quality::dim7));
    candidates.push_back(makeChord(T + 1, Quality::d9));
    candidates.push_back(makeChord(next.root + 7, Quality::d7b9));

    PaletteRng rng{seed * 2654435761u ^ static_cast<std::uint32_t>(i * 7919 + T * 131 + 19)};
    Chord best = cur;
    float bestScore = -1e9f;
    for (const auto& cand : candidates) {
        const auto a = analyze(cand, section.key);
        const float t = tension(cand, a);
        const float err = std::abs(t - want);
        float score = -err * 18.0f;
        score += static_cast<float>(sharedPcs(cand, prev).size()) * 0.35f;
        score += static_cast<float>(sharedPcs(cand, next).size()) * 0.35f;
        if (n > 1 && cand.root == prev.root && cand.quality == prev.quality)
            score -= 2.2f;
        if (n > 1 && cand.root == next.root && cand.quality == next.quality)
            score -= 1.8f;
        if (slotWeights != nullptr)
            score += scoreMelodyFit(cand, *slotWeights) * 0.85f;
        // Prefer diatonic resolutions for lower tensions, allow colour/dominants smoothly as tension climbs.
        if (want < 0.45f && a.diatonic)
            score += 0.9f;
        score += static_cast<float>(rng() * 0.35);
        if (score > bestScore) {
            bestScore = score;
            best = cand;
        }
    }
    best.beats = cur.beats;
    best.style = cur.style;
    best.inversion = cur.inversion;
    best.locked = cur.locked;
    return best;
}

std::vector<Chord> mutateBridgeChordList(Key fromKey, Key toKey, const std::vector<Chord>& current,
                                         std::uint32_t seed) {
    if (current.empty())
        return {};
    std::vector<Chord> out = current;
    const int n = static_cast<int>(out.size());
    const auto poolFrom = functionalPool(fromKey, true);
    const auto poolTo = functionalPool(toKey, true);
    PaletteRng rng{seed * 2246822519u ^ static_cast<std::uint32_t>(fromKey.tonic * 97 + toKey.tonic * 313 + 7)};
    const int T = toKey.tonic;

    for (int i = 0; i < n; ++i) {
        auto& slot = out[static_cast<std::size_t>(i)];
        if (slot.locked)
            continue;
        const bool arrivalHalf = i >= n / 2;
        const auto& pool = arrivalHalf ? poolTo : poolFrom;
        const bool isLast = i == n - 1;
        Chord best = slot;
        float bestScore = -1e9f;
        for (const auto& fc : pool) {
            if (fc.chord.root == slot.root && fc.chord.quality == slot.quality)
                continue;
            float score = 0.0f;
            if (isLast) {
                // Final bridge chord should pull cleanly toward the destination tonic (V, Vsus4, bVII, bII, vii dim).
                const int rel = mod12(fc.chord.root - T);
                if (rel == 7 || rel == 10 || rel == 1 || rel == 11)
                    score += 3.2f;
                if (fc.func == 2)
                    score += 2.0f;
            } else if (fc.func == 1 || fc.func == 3) {
                score += 1.6f; // pre-dominant / colour motion in the setup half
            }
            if (i > 0) {
                score += static_cast<float>(sharedPcs(fc.chord, out[static_cast<std::size_t>(i - 1)]).size()) * 0.55f;
                if (fc.chord.root == out[static_cast<std::size_t>(i - 1)].root &&
                    fc.chord.quality == out[static_cast<std::size_t>(i - 1)].quality)
                    score -= 4.0f;
            }
            score += static_cast<float>(rng() * 3.4);
            if (score > bestScore) {
                bestScore = score;
                best = fc.chord;
            }
        }
        best.beats = slot.beats;
        best.style = slot.style;
        best.inversion = 0;
        best.locked = false;
        slot = best;
    }
    return out;
}

} // namespace lg
