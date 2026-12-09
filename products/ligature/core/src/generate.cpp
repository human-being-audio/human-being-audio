// SPDX-License-Identifier: AGPL-3.0-or-later
#include "lg/generate.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <string_view>

namespace lg {

namespace {

// mulberry32: small, fast and identical on every platform.
struct Rng {
    std::uint32_t a;
    double operator()() noexcept {
        a += 0x6D2B79F5u;
        std::uint32_t t = (a ^ (a >> 15u)) * (1u | a);
        t = (t + ((t ^ (t >> 7u)) * (61u | t))) ^ t;
        return static_cast<double>(t ^ (t >> 14u)) / 4294967296.0;
    }
};

std::uint32_t fnv1a(std::string_view s) noexcept {
    std::uint32_t h = 2166136261u;
    for (const char ch : s) {
        h ^= static_cast<std::uint8_t>(ch);
        h *= 16777619u;
    }
    return h;
}

constexpr std::array<std::string_view, kRoleCount> kRoleKeys{"chords", "bass", "melody", "arp"};

struct Item {
    int bars = 4;
    bool bridge = false;
    bool dropBreath = false;
    BridgeChoreo choreo{};
    Key key;
    Key toKey;
    RouteId route = RouteId::backdoor;
    std::vector<Chord> chords;
    int leadSection = 0;    // the section whose closing voicing the first chord leads from
    int targetSection = -1; // for bridges: the section we are resolving into
    Chord targetChord{};
    bool hasTarget = false;
};

Item resolve(const Song& song, ItemRef ref, int barsOverride) {
    Item it;
    if (!ref.isBridge()) {
        const auto& s = song.sections[static_cast<std::size_t>(ref.index)];
        it.bars = s.bars;
        it.key = s.key;
        it.toKey = s.key;
        it.chords = s.chords;
        it.leadSection = ref.index;
        return it;
    }
    const auto& b = song.bridges[static_cast<std::size_t>(ref.index)];
    const auto& from = song.sections[static_cast<std::size_t>(b.from)];
    const auto& to = song.sections[static_cast<std::size_t>(b.to)];
    const Route r = routeOrFirst(from.key, to.key, b.route);
    it.bridge = true;
    it.bars = barsOverride > 0 ? barsOverride : b.bars;
    it.key = from.key;
    it.toKey = to.key;
    it.route = r.id;
    it.choreo = b.customChoreo ? b.choreo : r.defaultChoreo;
    it.dropBreath = b.dropBreath >= 0 ? (b.dropBreath > 0) : r.defaultDropBreath;
    it.leadSection = b.from;
    it.targetSection = b.to;
    if (!to.chords.empty()) {
        it.targetChord = to.chords.front();
        it.hasTarget = true;
    }
    if (!b.customChords.empty()) {
        const float scale = static_cast<float>(it.bars) / static_cast<float>(std::max(1, b.bars));
        for (auto c : b.customChords) {
            c.beats = std::max(0.25f, c.beats * scale);
            it.chords.push_back(c);
        }
    } else {
        it.chords = routeChordsForLength(r.id, from.key, to.key, it.bars);
    }
    return it;
}

std::vector<Span> spansOf(const std::vector<Chord>& chords, int total) {
    std::vector<Span> out;
    float s = 0.0f;
    for (const auto& c : chords) {
        if (s >= static_cast<float>(total) - 1e-4f)
            break;
        Span sp;
        sp.chord = c;
        sp.start = s;
        sp.dur = std::min(c.beats * 4.0f, static_cast<float>(total) - s);
        out.push_back(sp);
        s += c.beats * 4.0f;
    }
    return out;
}

int spanIndexAt(const std::vector<Span>& spans, float step) noexcept {
    for (int i = static_cast<int>(spans.size()) - 1; i >= 0; --i)
        if (spans[static_cast<std::size_t>(i)].start <= step)
            return i;
    return 0;
}

bool hasInterval(const Chord& c, int interval) {
    const auto& q = qualityInfo(c.quality);
    for (std::size_t i = 0; i < q.intervalCount; ++i)
        if (q.intervals[i] == interval)
            return true;
    return false;
}

// Tracks rhythmic & harmonic activity across already-generated (and locked) roles so companion parts interlock
// cleanly instead of colliding on every 16th note.
struct ActivityMap {
    int totalSteps = 64;
    std::array<std::vector<float>, kRoleCount> onset;
    std::array<std::vector<float>, kRoleCount> sustain;
    std::array<std::vector<std::uint16_t>, kRoleCount> pcMaskAt;

    explicit ActivityMap(int steps) : totalSteps(std::max(1, steps)) {
        for (int r = 0; r < kRoleCount; ++r) {
            onset[static_cast<std::size_t>(r)].assign(static_cast<std::size_t>(totalSteps), 0.0f);
            sustain[static_cast<std::size_t>(r)].assign(static_cast<std::size_t>(totalSteps), 0.0f);
            pcMaskAt[static_cast<std::size_t>(r)].assign(static_cast<std::size_t>(totalSteps), 0u);
        }
    }

    void record(const Note& n) {
        const auto r = static_cast<std::size_t>(n.role);
        const int s0 = std::clamp(static_cast<int>(std::floor(n.start + 0.05f)), 0, totalSteps - 1);
        const int s1 = std::clamp(static_cast<int>(std::ceil(n.start + n.dur - 0.05f)), s0 + 1, totalSteps);
        onset[r][static_cast<std::size_t>(s0)] = std::max(onset[r][static_cast<std::size_t>(s0)], n.velocity);
        const std::uint16_t bit = static_cast<std::uint16_t>(1u << static_cast<unsigned>(mod12(n.pitch)));
        for (int st = s0; st < s1; ++st) {
            sustain[r][static_cast<std::size_t>(st)] = std::max(sustain[r][static_cast<std::size_t>(st)], n.velocity);
            pcMaskAt[r][static_cast<std::size_t>(st)] |= bit;
        }
    }

    float roleOnset(Role role, float step) const noexcept {
        const int st = std::clamp(static_cast<int>(std::floor(step + 0.05f)), 0, totalSteps - 1);
        return onset[static_cast<std::size_t>(role)][static_cast<std::size_t>(st)];
    }

    float roleSustain(Role role, float step) const noexcept {
        const int st = std::clamp(static_cast<int>(std::floor(step + 0.05f)), 0, totalSteps - 1);
        return sustain[static_cast<std::size_t>(role)][static_cast<std::size_t>(st)];
    }

    std::uint16_t activePcs(Role role, float step) const noexcept {
        const int st = std::clamp(static_cast<int>(std::floor(step + 0.05f)), 0, totalSteps - 1);
        return pcMaskAt[static_cast<std::size_t>(role)][static_cast<std::size_t>(st)];
    }

    float barDensity(Role role, int bar) const noexcept {
        const int s0 = std::clamp(bar * kStepsPerBar, 0, totalSteps);
        const int s1 = std::clamp((bar + 1) * kStepsPerBar, s0, totalSteps);
        if (s1 <= s0)
            return 0.0f;
        int hits = 0;
        for (int st = s0; st < s1; ++st)
            if (onset[static_cast<std::size_t>(role)][static_cast<std::size_t>(st)] > 0.05f)
                ++hits;
        return static_cast<float>(hits) / static_cast<float>(s1 - s0);
    }
};

struct MotifDNA {
    struct Hit {
        float barStep = 0.0f; // 0..16 within bar
        float dur = 2.0f;
        int interval = 0; // signed semitone delta from previous hit
    };
    std::vector<Hit> bar0;
    std::vector<Hit> bar1;
    int meanPitch = 70;
    bool valid() const noexcept { return !bar0.empty(); }
};

struct Ctx {
    const Item& it;
    const std::vector<Span>& spans;
    const PartSettings& ps;
    std::vector<Note>& notes;
    const ActivityMap& activity;
    const std::vector<Pin>& rolePins;
    const std::vector<std::uint32_t>& barSeedOverride; // per bar (0 = none)
    std::uint32_t baseHash = 0;
    Rng& rr; // rhythm
    Rng& rp; // pitch
    float modalBrightness = 0.5f;
    float energy = 0.55f;
    bool hocketArp = false;
    bool contraryMotion = false;
    const MotifDNA* dna = nullptr;
    int total() const noexcept { return it.bars * kStepsPerBar; }
    const Span& at(float step) const noexcept { return spans[static_cast<std::size_t>(spanIndexAt(spans, step))]; }

    // Per-bar deterministic RNGs when a bar has a surgical bar override seed.
    Rng barRngR(int bar) const noexcept {
        const std::uint32_t ov = (bar >= 0 && static_cast<std::size_t>(bar) < barSeedOverride.size())
                                     ? barSeedOverride[static_cast<std::size_t>(bar)]
                                     : 0u;
        return Rng{baseHash ^ (ps.seedR * 7919u) ^ (static_cast<std::uint32_t>(bar + 1) * 2654435761u) ^
                   (ov * 1597334677u)};
    }
    Rng barRngP(int bar) const noexcept {
        const std::uint32_t ov = (bar >= 0 && static_cast<std::size_t>(bar) < barSeedOverride.size())
                                     ? barSeedOverride[static_cast<std::size_t>(bar)]
                                     : 0u;
        return Rng{(baseHash * 3u) ^ (ps.seedP * 104729u) ^ (static_cast<std::uint32_t>(bar + 1) * 2246822519u) ^
                   (ov * 3266489917u)};
    }
    bool hasBarOverride(int bar) const noexcept {
        return bar >= 0 && static_cast<std::size_t>(bar) < barSeedOverride.size() &&
               barSeedOverride[static_cast<std::size_t>(bar)] != 0u;
    }

    // Per-bar RNG state so successive steps inside loops advance RNG state without losing bar-override isolation.
    std::vector<Rng> barRngsR{};
    std::vector<Rng> barRngsP{};
    std::vector<bool> barInitR{};
    std::vector<bool> barInitP{};

    Rng& rngR(int bar) {
        if (!hasBarOverride(bar))
            return rr;
        const auto idx = static_cast<std::size_t>(bar);
        if (barRngsR.size() <= idx) {
            barRngsR.resize(idx + 1, Rng{0u});
            barInitR.resize(idx + 1, false);
        }
        if (!barInitR[idx]) {
            barRngsR[idx] = barRngR(bar);
            barInitR[idx] = true;
        }
        return barRngsR[idx];
    }
    Rng& rngP(int bar) {
        if (!hasBarOverride(bar))
            return rp;
        const auto idx = static_cast<std::size_t>(bar);
        if (barRngsP.size() <= idx) {
            barRngsP.resize(idx + 1, Rng{0u});
            barInitP.resize(idx + 1, false);
        }
        if (!barInitP[idx]) {
            barRngsP[idx] = barRngP(bar);
            barInitP[idx] = true;
        }
        return barRngsP[idx];
    }
};

// Euclidean rhythm E(pulses, steps) via Bjorklund/Bresenham distribution, rotated by `rot`.
std::vector<bool> euclideanMask(int pulses, int steps, int rot) {
    steps = std::max(1, steps);
    pulses = std::clamp(pulses, 0, steps);
    std::vector<bool> mask(static_cast<std::size_t>(steps), false);
    if (pulses == 0)
        return mask;
    int bucket = 0;
    for (int i = 0; i < steps; ++i) {
        bucket += pulses;
        if (bucket >= steps) {
            bucket -= steps;
            const int idx = ((i + rot) % steps + steps) % steps;
            mask[static_cast<std::size_t>(idx)] = true;
        }
    }
    return mask;
}

void genChords(Ctx& x) {
    struct Hit {
        float s, d, v;
        int span;
        std::uint8_t mode = 0; // 0 = full, 1 = lower half, 2 = upper half, 3 = down-strum, 4 = up-strum, 5 = bloom
    };
    std::vector<Hit> hits;
    const auto& ps = x.ps;
    const int total = x.total();
    const int n = static_cast<int>(x.spans.size());

    struct PatStep {
        float s, d, v;
        std::uint8_t mode = 0;
    };

    switch (ps.style) {
    case 0: // Hold
        for (int i = 0; i < n; ++i)
            hits.push_back({x.spans[static_cast<std::size_t>(i)].start, x.spans[static_cast<std::size_t>(i)].dur - 0.3f,
                            0.78f, i});
        break;
    case 3: // Push: each chord lands an 8th early
        for (int i = 0; i < n; ++i) {
            const auto& sp = x.spans[static_cast<std::size_t>(i)];
            const float s0 = i > 0 ? sp.start - 2.0f : sp.start;
            const bool rehit = sp.dur >= 16.0f && ps.density > 0.5f;
            const float e = rehit ? sp.start + 10.0f : sp.start + sp.dur - (i < n - 1 ? 2.0f : 0.0f);
            hits.push_back({s0, e - s0 - 0.3f, 0.84f, i});
            if (rehit)
                hits.push_back({sp.start + 10.0f, 3.5f, 0.62f, i});
        }
        break;
    case 5: // Swell: staggered rolled entry + soft mid-bar bloom on long chords
        for (int i = 0; i < n; ++i) {
            const auto& sp = x.spans[static_cast<std::size_t>(i)];
            const bool split = sp.dur >= 16.0f && ps.density > 0.55f;
            const float firstDur = split ? 8.0f : sp.dur;
            hits.push_back({sp.start, firstDur - 0.3f, 0.74f, i, 5});
            if (split)
                hits.push_back({sp.start + 8.0f, sp.dur - 8.3f, 0.66f, i, 2});
        }
        break;
    case 11: { // Arp Comp: gentle rolling broken chord accompaniment
        const float stepLen = 2.0f / ps.rate;
        int idx = 0;
        int lastSpan = -1;
        for (float t = 0.0f; t < static_cast<float>(total) - 1e-4f; t += stepLen) {
            const int bar = static_cast<int>(t) / kStepsPerBar;
            Rng& localR = x.rngR(bar);
            const int si = spanIndexAt(x.spans, t + 0.01f);
            if (si != lastSpan) {
                idx = 0;
                lastSpan = si;
            }
            const auto& sp = x.spans[static_cast<std::size_t>(si)];
            if (sp.voicing.empty())
                continue;
            const float melHere = x.activity.roleOnset(Role::melody, t);
            if (idx > 0 && melHere > 0.6f && localR() > static_cast<double>(ps.density)) {
                ++idx;
                continue;
            }
            const int vn = static_cast<int>(sp.voicing.size());
            // Musical piano pattern: low -> mid -> high -> mid ...
            const int cycle = vn >= 4 ? (idx % 6) : (idx % std::max(1, vn));
            const int pick = vn >= 4 ? (cycle == 0   ? 0
                                        : cycle == 1 ? 1
                                        : cycle == 2 ? 2
                                        : cycle == 3 ? 3
                                        : cycle == 4 ? 2
                                                     : 1)
                                     : cycle;
            const int pitch = sp.voicing[static_cast<std::size_t>(std::clamp(pick, 0, vn - 1))] + 12 * ps.reg;
            const float vel = (idx == 0 ? 0.78f : (idx % 2 == 0 ? 0.66f : 0.56f)) * (melHere > 0.5f ? 0.88f : 1.0f);
            const float dur = std::min(stepLen * 1.65f, sp.start + sp.dur - t - 0.1f);
            if (dur >= 0.25f)
                x.notes.push_back({t, dur, pitch, vel, Role::chords, 0, si});
            ++idx;
        }
        return;
    }
    default: {
        static const std::vector<PatStep> kStabs{{2, 1.2f, .84f}, {6, 1.2f, .70f}, {10, 1.2f, .84f}, {14, 1.2f, .70f}};
        static const std::vector<PatStep> kTwoStep{
            {0, 2.0f, .88f}, {3, 1.0f, .62f}, {6, 2.0f, .80f}, {10, 2.5f, .85f}, {13, 1.5f, .62f}};
        static const std::vector<PatStep> kPulse{{0, 1.4f, .86f}, {2, 1.4f, .60f},  {4, 1.4f, .78f},  {6, 1.4f, .60f},
                                                 {8, 1.4f, .86f}, {10, 1.4f, .60f}, {12, 1.4f, .78f}, {14, 1.4f, .60f}};
        static const std::vector<PatStep> kHouse{
            {0, 2.2f, .88f}, {3, 1.6f, .76f}, {6, 2.2f, .82f}, {11, 1.6f, .68f}, {14, 1.5f, .78f}};
        static const std::vector<PatStep> kNeoSoul{
            {0, 5.5f, .84f, 0}, {7, 1.6f, .58f, 2}, {10, 3.2f, .76f, 0}, {14, 1.5f, .64f, 2}};
        static const std::vector<PatStep> kFunk{{0, 1.2f, .88f, 0},  {2, 0.9f, .56f, 2},  {7, 1.2f, .80f, 0},
                                                {10, 1.1f, .74f, 0}, {12, 1.0f, .62f, 2}, {15, 0.8f, .72f, 2}};
        static const std::vector<PatStep> kBroken{{0, 3.5f, .82f, 1}, {4, 1.8f, .66f, 2},  {6, 1.6f, .60f, 2},
                                                  {8, 3.5f, .78f, 1}, {12, 1.8f, .68f, 2}, {14, 1.5f, .62f, 2}};
        static const std::vector<PatStep> kStrum{
            {0, 4.5f, .86f, 3}, {6, 2.8f, .68f, 4}, {10, 3.2f, .80f, 3}, {14, 1.6f, .64f, 4}};

        const auto& pat = ps.style == 1   ? kStabs
                          : ps.style == 2 ? kTwoStep
                          : ps.style == 4 ? kPulse
                          : ps.style == 6 ? kHouse
                          : ps.style == 7 ? kNeoSoul
                          : ps.style == 8 ? kFunk
                          : ps.style == 9 ? kBroken
                                          : kStrum;
        const float glen = 16.0f / ps.rate;
        for (float g = 0.0f; g < static_cast<float>(total); g += glen) {
            const int bar = static_cast<int>(g) / kStepsPerBar;
            Rng& localR = x.rngR(bar);
            for (const auto& p : pat) {
                const float t = g + p.s / ps.rate;
                if (t >= static_cast<float>(total))
                    continue;
                const float melHere = x.activity.roleOnset(Role::melody, t);
                const double keepBias = melHere > 0.65f ? 0.14 : 0.25;
                if (p.v < 0.76f && localR() > static_cast<double>(ps.density) + keepBias)
                    continue;
                const int si = spanIndexAt(x.spans, t + 0.01f);
                const auto& sp = x.spans[static_cast<std::size_t>(si)];
                const float vel = p.v * (melHere > 0.65f ? 0.90f : 1.0f);
                hits.push_back({t, std::min(p.d / ps.rate, sp.start + sp.dur - t - 0.05f), vel, si, p.mode});
            }
        }
        // On a bridge with offbeat Stabs, anchor each new harmony right on its downbeat so the turn into the next key
        // is immediately clear, trimmed safely ahead of the first stab.
        if (x.it.bridge && ps.style == 1) {
            for (int si = 0; si < n; ++si) {
                const auto& sp = x.spans[static_cast<std::size_t>(si)];
                float nextStart = sp.start + sp.dur;
                bool hasStart = false;
                for (const auto& h : hits) {
                    if (h.span != si)
                        continue;
                    if (std::abs(h.s - sp.start) < 0.05f)
                        hasStart = true;
                    else if (h.s > sp.start)
                        nextStart = std::min(nextStart, h.s);
                }
                const float dur = std::min(1.6f / ps.rate, nextStart - sp.start - 0.05f);
                if (!hasStart && dur >= 0.35f)
                    hits.push_back({sp.start, dur, 0.86f, si, 0});
            }
        }
    }
    }

    // Prevent any two hits in the same chord span from overlapping each other's ringing notes.
    std::stable_sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.s < b.s; });
    for (std::size_t i = 0; i + 1 < hits.size(); ++i) {
        if (hits[i].mode == 1 && hits[i + 1].mode == 2)
            continue; // broken left/right hands can ring cleanly across each other
        if (hits[i].s + hits[i].d > hits[i + 1].s - 0.06f)
            hits[i].d = std::max(0.25f, hits[i + 1].s - hits[i].s - 0.06f);
    }

    for (const auto& h : hits) {
        const auto& sp = x.spans[static_cast<std::size_t>(h.span)];
        if (sp.voicing.empty())
            continue;
        const int bar = static_cast<int>(h.s) / kStepsPerBar;
        Rng& localP = x.rngP(bar);
        Rng& localR = x.rngR(bar);
        const float melBusy = x.activity.barDensity(Role::melody, bar);
        const bool lift = !x.it.bridge && h.mode == 0 && melBusy < 0.30f && localP() < 0.14 &&
                          sp.voicing.back() + 12 + 12 * ps.reg <= 76;
        const bool thin =
            !x.it.bridge && h.mode == 0 && localP() < (melBusy > 0.30f ? 0.28 : 0.14) && sp.voicing.size() > 3;

        const std::size_t vn = sp.voicing.size();
        const std::size_t half = std::max<std::size_t>(1, vn / 2);
        for (std::size_t k = 0; k < vn; ++k) {
            if (thin && k == 0)
                continue;
            if (h.mode == 1 && k >= half)
                continue;
            if (h.mode == 2 && k < half && vn > 2)
                continue;
            float offset = 0.0f;
            float velScale = 1.0f;
            if (h.mode == 3) { // down-strum
                offset = static_cast<float>(k) * 0.14f;
                velScale = 0.90f + 0.04f * static_cast<float>(k);
            } else if (h.mode == 4) { // up-strum
                offset = static_cast<float>(vn - 1 - k) * 0.12f;
                velScale = 0.84f + 0.04f * static_cast<float>(vn - 1 - k);
            } else if (h.mode == 5) { // bloom swell
                offset = static_cast<float>(k) * 0.25f;
                velScale = 0.85f + 0.05f * static_cast<float>(k);
            }
            const float start = h.s + offset;
            const float dur = std::max(0.25f, std::min(h.d - offset, static_cast<float>(total) - start - 0.02f));
            if (start >= static_cast<float>(total) - 0.05f)
                continue;
            x.notes.push_back({start, dur, sp.voicing[k] + 12 * ps.reg,
                               std::clamp(h.v * velScale * static_cast<float>(0.93 + localR() * 0.07), 0.15f, 1.0f),
                               Role::chords, 0, h.span});
        }
        if (lift)
            x.notes.push_back(
                {h.s, std::max(0.3f, h.d), sp.voicing.back() + 12 + 12 * ps.reg, h.v * 0.50f, Role::chords, 0, h.span});
    }
}

void genBass(Ctx& x) {
    const auto& ps = x.ps;
    const int total = x.total();
    const int n = static_cast<int>(x.spans.size());
    const int targetBass = x.it.bridge && x.it.hasTarget
                               ? bassPitch(x.it.targetChord.bass >= 0 ? x.it.targetChord.bass : x.it.targetChord.root)
                               : -1;
    const std::size_t startIdx = x.notes.size();

    const auto thirdInterval = [](const Chord& c) {
        return hasInterval(c, 3) ? 3 : hasInterval(c, 4) ? 4 : hasInterval(c, 5) ? 5 : 7;
    };
    const auto fifthInterval = [](const Chord& c) { return hasInterval(c, 6) && !hasInterval(c, 7) ? 6 : 7; };
    const auto seventhInterval = [](const Chord& c) {
        return hasInterval(c, 10) ? 10 : hasInterval(c, 11) ? 11 : hasInterval(c, 9) ? 9 : 7;
    };

    const auto approachPitch = [&](const Span& sp, int i, int root) {
        const bool lastBridgeSpan = x.it.bridge && i == n - 1 && targetBass >= 0;
        const auto& nx = x.spans[static_cast<std::size_t>((i + 1) % n)];
        const int nb = (lastBridgeSpan ? targetBass : nx.bass) + 12 * ps.reg;
        if (mod12(nb - root) == 0)
            return root + fifthInterval(sp.chord);
        const auto tones = chordPcs(sp.chord);
        const auto clashes = [&](int cand) {
            const int pc = mod12(cand);
            if (std::find(tones.begin(), tones.end(), pc) != tones.end())
                return false;
            for (int ct : tones)
                if (mod12(pc - ct) == 1 || mod12(ct - pc) == 1)
                    return true;
            return false;
        };
        const int cands[4] = {nb - 2, nb + 2, nb - 1, nb + 1};
        int best = root + fifthInterval(sp.chord);
        int bestDist = 1000;
        for (int cand : cands) {
            while (cand < root - 5)
                cand += 12;
            while (cand > root + 11)
                cand -= 12;
            if (clashes(cand))
                continue;
            const int dist = std::abs(cand - nb) * 2 + std::abs(cand - root);
            if (dist < bestDist) {
                bestDist = dist;
                best = cand;
            }
        }
        return best;
    };

    const auto pushMono = [&](float s, float d, int p, float v, int spanIdx) {
        if (s >= static_cast<float>(total) - 0.05f)
            return;
        if (x.notes.size() > startIdx) {
            auto& prev = x.notes.back();
            if (prev.start + prev.dur > s - 0.06f)
                prev.dur = std::max(0.25f, s - prev.start - 0.06f);
        }
        const float clampedDur = std::max(0.35f, std::min(d, static_cast<float>(total) - s - 0.04f));
        x.notes.push_back({s, clampedDur, std::clamp(p, 24, 64), std::clamp(v, 0.15f, 1.0f), Role::bass, 0, spanIdx});
    };

    const auto hit = [&](float s, float d, char kind, float v) {
        const int i = spanIndexAt(x.spans, s + 0.01f);
        const auto& sp = x.spans[static_cast<std::size_t>(i)];
        const bool lastBridgeSpan = x.it.bridge && i == n - 1 && targetBass >= 0;
        const auto& nx = x.spans[static_cast<std::size_t>((i + 1) % n)];
        const int root = sp.bass + 12 * ps.reg;
        const int bar = static_cast<int>(s) / kStepsPerBar;
        Rng& localP = x.rngP(bar);

        int p = root;
        if (kind == 'o') {
            p = x.it.bridge ? root + fifthInterval(sp.chord) : root + 12;
        } else if (kind == 'f') {
            p = root + fifthInterval(sp.chord);
        } else if (kind == 't') {
            p = root + thirdInterval(sp.chord);
        } else if (kind == '7') {
            p = root + seventhInterval(sp.chord);
        } else if (kind == 'a') {
            const bool approaching = sp.start + sp.dur - s <= 4.5f && (lastBridgeSpan || &nx != &sp);
            p = approaching ? approachPitch(sp, i, root) : root + fifthInterval(sp.chord);
        }
        if (kind != 'r' && kind != 't' && kind != '7' && !x.it.bridge && localP() < 0.18)
            p = root + (kind == 'o' ? fifthInterval(sp.chord) : 12);
        pushMono(s, std::min(d, sp.start + sp.dur - s - 0.05f), p, v, i);
    };

    if (ps.style == 0) { // Anchor
        for (const auto& sp : x.spans) {
            const int bar = static_cast<int>(sp.start) / kStepsPerBar;
            Rng& localR = x.rngR(bar);
            Rng& localP = x.rngP(bar);
            static constexpr std::array<float, 4> kAt{10, 12, 14, 6};
            const float at = kAt[static_cast<std::size_t>(std::floor(localR() * 4.0))];
            const bool hasLift = sp.dur >= 16.0f && ps.density > 0.55f;
            hit(sp.start, hasLift ? at - 0.1f : sp.dur - 0.5f, 'r', 0.94f);
            if (hasLift)
                hit(sp.start + at, std::min(2.0f, sp.dur - at - 0.1f), localP() < 0.5 ? 'o' : 'f', 0.72f);
        }
        return;
    }

    if (ps.style == 5) { // Halftime: spacious, heavy sub drop with dramatic breath + late approach
        for (const auto& sp : x.spans) {
            const int bar = static_cast<int>(sp.start) / kStepsPerBar;
            Rng& localR = x.rngR(bar);
            const float firstDur = sp.dur >= 16.0f ? 8.5f : sp.dur - 0.4f;
            hit(sp.start, firstDur, 'r', 0.96f);
            if (sp.dur >= 14.0f && ps.density > 0.35f) {
                const float mid = localR() < 0.5 ? 10.0f : 11.0f;
                hit(sp.start + mid, 2.5f, 'r', 0.84f);
                if (ps.density > 0.6f)
                    hit(sp.start + 14.0f, 1.8f, 'a', 0.74f);
            }
        }
        return;
    }

    if (ps.style == 10) { // Walking: smooth quarter-note jazz/neo-soul walking bass connecting roots
        const float beatLen = 4.0f / ps.rate;
        int prevPitch = -1;
        for (float t = 0.0f; t < static_cast<float>(total) - 1e-4f; t += beatLen) {
            const int si = spanIndexAt(x.spans, t + 0.01f);
            const auto& sp = x.spans[static_cast<std::size_t>(si)];
            const int root = sp.bass + 12 * ps.reg;
            const bool isSpanStart = std::abs(t - sp.start) < 0.1f;
            const bool isLastBeat = (sp.start + sp.dur - t) <= beatLen * 1.15f;
            const int bar = static_cast<int>(t) / kStepsPerBar;
            Rng& localP = x.rngP(bar);

            int p = root;
            if (isSpanStart) {
                p = root;
            } else if (isLastBeat) {
                p = approachPitch(sp, si, root);
            } else {
                const int beatInSpan = static_cast<int>(std::floor((t - sp.start) / beatLen + 0.1f));
                const int cands[3] = {root + thirdInterval(sp.chord), root + fifthInterval(sp.chord),
                                      root + seventhInterval(sp.chord)};
                int chosen = cands[static_cast<std::size_t>(beatInSpan % 3)];
                if (localP() < 0.35)
                    chosen = cands[static_cast<std::size_t>((beatInSpan + 1) % 3)];
                if (prevPitch >= 0 && std::abs(chosen - 12 - prevPitch) < std::abs(chosen - prevPitch) &&
                    chosen - 12 >= 31)
                    chosen -= 12;
                p = chosen;
            }
            prevPitch = p;
            const float vel = isSpanStart ? 0.90f : (isLastBeat ? 0.76f : 0.80f);
            pushMono(t, beatLen * 0.88f, p, vel, si);
        }
        return;
    }

    struct P {
        float s, d;
        char k;
        float v;
    };
    static const std::vector<P> kGarage{
        {0, 2.5f, 'r', .94f}, {3, 1.0f, 'o', .64f}, {6, 2.0f, 'r', .82f}, {10, 2.5f, 'r', .86f}, {14, 1.5f, 'a', .72f}};
    static const std::vector<P> kOffbeat{
        {2, 1.6f, 'r', .90f}, {6, 1.6f, 'o', .75f}, {10, 1.6f, 'r', .90f}, {14, 1.6f, 'o', .75f}};
    static const std::vector<P> kRolling{{0, 1.5f, 'r', .94f},  {2, 1.0f, 'o', .64f}, {3, 1.0f, 'r', .72f},
                                         {6, 1.5f, 'f', .82f},  {8, 1.0f, 'r', .86f}, {10, 1.0f, 'o', .64f},
                                         {11, 1.0f, 'r', .72f}, {14, 1.5f, 'a', .76f}};
    static const std::vector<P> kSubPulse{
        {0, 3.2f, 'r', .94f}, {4, 3.0f, 'r', .78f}, {8, 3.2f, 'r', .88f}, {12, 3.0f, 'f', .74f}};
    static const std::vector<P> kPedal{{0, 1.6f, 'r', .92f},  {2, 1.5f, 'r', .66f}, {4, 1.6f, 'r', .82f},
                                       {6, 1.5f, 'r', .64f},  {8, 1.6f, 'r', .88f}, {10, 1.5f, 'r', .66f},
                                       {12, 1.6f, 'r', .80f}, {14, 1.5f, 'a', .72f}};
    static const std::vector<P> kOctave{{0, 1.5f, 'r', .94f},  {2, 1.4f, 'o', .76f}, {4, 1.5f, 'r', .86f},
                                        {6, 1.4f, 'o', .74f},  {8, 1.5f, 'r', .90f}, {10, 1.4f, 'o', .76f},
                                        {12, 1.5f, 'r', .84f}, {14, 1.4f, 'a', .78f}};
    static const std::vector<P> kFunk{{0, 1.6f, 'r', .95f}, {3, 0.9f, 'o', .74f},  {6, 1.2f, '7', .68f},
                                      {7, 0.9f, 'r', .60f}, {10, 1.8f, 'f', .84f}, {12, 1.2f, 'r', .82f},
                                      {15, 0.9f, 'a', .74f}};
    static const std::vector<P> kAcid{{0, 0.85f, 'r', .94f}, {1, 0.75f, 'o', .66f}, {3, 1.1f, 'r', .84f},
                                      {6, 0.85f, '7', .78f}, {8, 0.85f, 'r', .90f}, {9, 0.75f, 'f', .64f},
                                      {11, 1.1f, 'o', .82f}, {14, 1.2f, 'a', .76f}};
    static const std::vector<P> kBounce{{0, 2.2f, 'r', .94f}, {3, 1.8f, 'f', .78f},  {6, 1.6f, 't', .74f},
                                        {8, 2.0f, 'r', .88f}, {11, 1.8f, 'f', .76f}, {14, 1.5f, 'a', .78f}};

    const auto& pat = ps.style == 1   ? kGarage
                      : ps.style == 2 ? kOffbeat
                      : ps.style == 3 ? kRolling
                      : ps.style == 4 ? kSubPulse
                      : ps.style == 6 ? kPedal
                      : ps.style == 7 ? kOctave
                      : ps.style == 8 ? kFunk
                      : ps.style == 9 ? kAcid
                                      : kBounce;
    const float glen = 16.0f / ps.rate;
    for (float g = 0.0f; g < static_cast<float>(total); g += glen) {
        const int bar = static_cast<int>(g) / kStepsPerBar;
        Rng& localR = x.rngR(bar);
        for (const auto& p : pat) {
            const float t = g + p.s / ps.rate;
            if (t >= static_cast<float>(total))
                continue;
            if (p.v < 0.80f && localR() > static_cast<double>(ps.density) + 0.30)
                continue;
            hit(t, p.d / ps.rate, p.k, p.v);
        }
    }
}

// Melody: Motif grammar + Narmour leap recovery + phrase arc + pin landmarks.

using Cell = std::vector<std::array<float, 2>>;
const std::array<Cell, 8>& melodyCells() {
    // Hit-songwriting rhythmic cells with real negative space (breathing room between hooks).
    static const std::array<Cell, 8> kCells{{
        {{0, 3}, {3, 3}, {6, 5}},           // Syncopated 3-note pop hook + 5-step breath
        {{0, 6}, {6, 2}, {8, 4}},           // Vocal anthem call + 4-step space
        {{2, 2}, {4, 4}, {10, 2}, {12, 3}}, // Offbeat house/R&B pocket with mid-bar breath
        {{0, 2}, {3, 2}, {6, 4}, {14, 2}},  // Catchy 3-note motif + upbeat pickup
        {{0, 5}, {6, 3}, {10, 4}},          // Expressive 3-note lyric arc
        {{0, 2}, {2, 2}, {4, 6}},           // Classic double-hit pop hook + long hold + breath
        {{4, 3}, {7, 3}, {10, 4}},          // Late-entry soulful vocal answer
        {{0, 6}, {8, 5}},                   // Spacious two-note soaring top-line
    }};
    return kCells;
}

std::vector<int> scalePcs(Key k) {
    std::vector<int> out;
    for (int iv : scaleIntervals(k.mode))
        out.push_back(mod12(k.tonic + iv));
    return out;
}

std::vector<int> modalScalePcs(Key k, float brightness) {
    const int idx = moodModeIndex(k.mode, brightness);
    if (idx < 0)
        return scalePcs(k);
    // Six-mode brightness spectrum: Phrygian (dark) -> Aeolian -> Dorian -> Mixolydian -> Ionian -> Lydian (bright).
    static constexpr std::array<std::array<int, 7>, 6> kModes{{
        {0, 1, 3, 5, 7, 8, 10}, // 0: Phrygian (darkest)
        {0, 2, 3, 5, 7, 8, 10}, // 1: Aeolian
        {0, 2, 3, 5, 7, 9, 10}, // 2: Dorian
        {0, 2, 4, 5, 7, 9, 10}, // 3: Mixolydian
        {0, 2, 4, 5, 7, 9, 11}, // 4: Ionian
        {0, 2, 4, 6, 7, 9, 11}, // 5: Lydian (brightest)
    }};
    std::vector<int> out;
    for (int iv : kModes[static_cast<std::size_t>(idx)])
        out.push_back(mod12(k.tonic + iv));
    return out;
}

std::vector<int> pentatonicPcs(Key k) {
    static constexpr std::array<int, 5> kMaj{0, 2, 4, 7, 9};
    static constexpr std::array<int, 5> kMin{0, 3, 5, 7, 10};
    const auto& ivs = k.mode == Mode::major ? kMaj : kMin;
    std::vector<int> out;
    for (int iv : ivs)
        out.push_back(mod12(k.tonic + iv));
    return out;
}

bool contains(const std::vector<int>& v, int pc) { return std::find(v.begin(), v.end(), mod12(pc)) != v.end(); }

// The key's scale bent to the chord: chord tones + safe tensions (no minor-2nd rub against any chord tone).
std::vector<int> chordScale(const std::vector<int>& scale, const std::vector<int>& chordTones) {
    std::vector<int> out;
    for (int c : chordTones)
        if (!contains(out, c))
            out.push_back(mod12(c));
    for (int pc : scale) {
        if (contains(out, pc))
            continue;
        bool rubs = false;
        for (int c : chordTones)
            rubs = rubs || mod12(pc - c) == 1 || mod12(c - pc) == 1;
        if (!rubs)
            out.push_back(mod12(pc));
    }
    return out;
}

int stepScale(int p, int n, const std::vector<int>& scale) {
    if (scale.empty() || n == 0)
        return p;
    int q = p;
    const int dir = n > 0 ? 1 : -1;
    for (int k = 0; k < std::abs(n); ++k) {
        for (int guard = 0; guard < 12; ++guard) {
            q += dir;
            if (contains(scale, q))
                break;
        }
    }
    return q;
}

int nearestPc(int p, const std::vector<int>& pcs) {
    for (int d = 0; d < 7; ++d) {
        if (contains(pcs, p + d))
            return p + d;
        if (contains(pcs, p - d))
            return p - d;
    }
    return p;
}

void genMelody(Ctx& x) {
    const auto& ps = x.ps;
    const int total = x.total(), bars = x.it.bars;
    const auto& cells = melodyCells();
    const int ci = static_cast<int>(std::floor(x.rr() * static_cast<double>(cells.size())));
    const int ci2 = (ci + 1 + static_cast<int>(std::floor(x.rr() * static_cast<double>(cells.size() - 1)))) %
                    static_cast<int>(cells.size());

    // Singable lead register (E4..A5 at reg 0): floats clearly above chords without piercing into C6..E6.
    const int lo = 64 + 12 * ps.reg, hi = 81 + 12 * ps.reg;
    const int mid = (lo + hi) / 2;

    // Real songwriting Motif Fingerprints: scale-degree offsets relative to each chord's anchor tone (including
    // intentional repeated notes like real vocal/synth hooks, instead of aimless up-down walks!).
    static constexpr std::array<std::array<int, 6>, 6> kMotifs{{
        {0, 0, 1, 0, -1, 0}, // 0: Pop repeated-note earworm hook
        {0, 1, 2, 1, 0, -1}, // 1: Singing vocal arch
        {0, 3, 2, 1, 0, 0},  // 2: Expressive leap-and-stepwise-fall
        {1, 0, -1, 0, 1, 0}, // 3: Modern House / Soul pendulum
        {-1, 0, 1, 2, 2, 1}, // 4: Rising anthem lift
        {2, 1, 0, -1, 0, 0}, // 5: Soulful descent & settle
    }};
    const int motifIdx = static_cast<int>(std::floor(x.rp() * static_cast<double>(kMotifs.size())));
    auto motif = kMotifs[static_cast<std::size_t>(std::clamp(motifIdx, 0, 5))];
    // Small deterministic personality tweak on note 3/4 so Mutate generates fresh hooks without losing structure.
    if (x.rp() < 0.35)
        motif[2] = std::clamp(motif[2] + (x.rp() < 0.5 ? -1 : 1), -2, 3);
    if (x.rp() < 0.35)
        motif[3] = std::clamp(motif[3] + (x.rp() < 0.5 ? -1 : 1), -2, 3);

    // For Ostinato (style 7), build a compact scale-degree offset sequence anchored relative to each chord's 3rd/5th.
    std::array<int, 5> ostinatoSteps{};
    for (int k = 0; k < 5; ++k)
        ostinatoSteps[static_cast<std::size_t>(k)] =
            static_cast<int>(std::floor(x.rp() * 5.0)) - 2; // -2..+2 scale steps

    int cur = mid;
    int lastSpanBass = x.spans.empty() ? 36 : x.spans.front().bass;
    const float dens = x.it.bridge ? std::clamp(ps.density * 0.78f, 0.25f, 0.90f) : ps.density;
    const auto fromPenta = pentatonicPcs(x.it.key);
    const auto toPenta = pentatonicPcs(x.it.toKey);
    const auto fromScale = (ps.style == 5) ? fromPenta : modalScalePcs(x.it.key, x.modalBrightness);
    const auto toScale = (ps.style == 5) ? toPenta : modalScalePcs(x.it.toKey, x.modalBrightness);
    const std::size_t startIdx = x.notes.size();

    // Song DNA: if deriving Melody from Section A, transform Section A's rhythmic + contour motif with Chorus lift!
    if (x.dna != nullptr && x.dna->valid() && !x.it.bridge) {
        const int liftCenter = std::clamp(x.dna->meanPitch + 5, lo + 2, hi - 2);
        cur = liftCenter;
        for (int b = 0; b < bars; ++b) {
            const auto& srcBar = (b % 2 == 1 && !x.dna->bar1.empty()) ? x.dna->bar1 : x.dna->bar0;
            const bool climaxBar = (bars >= 4 && b == 2);
            const bool cadenceBar = (bars >= 2 && b == bars - 1);
            for (std::size_t j = 0; j < srcBar.size(); ++j) {
                const auto& h = srcBar[j];
                if (cadenceBar && h.barStep >= 10.0f)
                    continue;
                const float t = static_cast<float>(b * kStepsPerBar) + h.barStep;
                if (t >= static_cast<float>(total))
                    continue;
                const int si = spanIndexAt(x.spans, t + 0.01f);
                const auto& sp = x.spans[static_cast<std::size_t>(si)];
                const auto ct = chordPcs(sp.chord);
                const auto scale = ps.style == 5 ? fromScale : chordScale(fromScale, ct);
                const int stepDir = h.interval > 1 ? 1 : (h.interval < -1 ? -1 : 0);
                int target =
                    (j == 0 && b == 0) ? liftCenter : stepScale(cur, stepDir + (climaxBar && j == 1 ? 1 : 0), scale);
                const bool strong =
                    (static_cast<int>(h.barStep) % 8 == 0) || h.dur >= 3.5f || (cadenceBar && j + 1 == srcBar.size());
                if (strong)
                    target = nearestPc(target, ct);
                else
                    target = nearestPc(target, scale);
                while (target < lo)
                    target += 12;
                while (target > hi)
                    target -= 12;
                if (x.notes.size() > startIdx) {
                    auto& prev = x.notes.back();
                    if (prev.start + prev.dur > t - 0.12f)
                        prev.dur = std::max(0.25f, t - prev.start - 0.12f);
                }
                const float dur = cadenceBar && j + 1 == srcBar.size()
                                      ? std::min(6.0f, static_cast<float>(total) - t - 0.2f)
                                      : std::max(0.5f, std::min(h.dur, static_cast<float>(total) - t - 0.12f));
                const float vel = (strong ? 0.88f : 0.74f) * (climaxBar ? 1.05f : 1.0f);
                x.notes.push_back({t, dur, target, std::min(1.0f, vel), Role::melody, 0, si});
                cur = target;
            }
        }
        return;
    }

    // Rate sets how long a melody cell lasts: a bar at 1, half a bar at 2, two bars at 0.5. Each cell is a phrase
    // unit, and at the default rate the units are the bars.
    const float unitLen = static_cast<float>(kStepsPerBar) / ps.rate;
    const int units = std::max(1, static_cast<int>(std::ceil(static_cast<float>(total) / unitLen - 0.001f)));
    for (int b = 0; b < units; ++b) {
        const float unitStart = static_cast<float>(b) * unitLen;
        const int bar = std::min(bars - 1, static_cast<int>(unitStart) / kStepsPerBar);
        const int lastBar = std::min(bars - 1, static_cast<int>(unitStart + unitLen - 0.01f) / kStepsPerBar);
        // A phrase longer than a bar takes a new take of any bar it covers, so every bar's take changes it.
        bool barOv = false;
        Rng ovR{0u};
        Rng ovP{0u};
        for (int k = bar; k <= lastBar; ++k) {
            if (!x.hasBarOverride(k))
                continue;
            ovR.a = (barOv ? ovR.a : 0u) ^ x.barRngR(k).a;
            ovP.a = (barOv ? ovP.a : 0u) ^ x.barRngP(k).a;
            barOv = true;
        }
        Rng& localR = barOv ? ovR : x.rr;
        Rng& localP = barOv ? ovP : x.rp;

        char form = 'A';
        if (units == 1)
            form = 'C';
        else if (units == 2)
            form = b == 0 ? 'A' : 'C';
        else
            form = "AXBC"[b % 4];

        const int barCi = barOv ? static_cast<int>(std::floor(localR() * static_cast<double>(cells.size()))) : ci;
        const int barCi2 =
            barOv ? (barCi + 1 + static_cast<int>(std::floor(localR() * static_cast<double>(cells.size() - 1)))) %
                        static_cast<int>(cells.size())
                  : ci2;

        Cell cell = form == 'B' ? cells[static_cast<std::size_t>(barCi2)] : cells[static_cast<std::size_t>(barCi)];

        // Style-specific rhythmic phrasing
        switch (ps.style) {
        case 1: // Hook: short memorable cell with breathing space
            cell.resize(
                std::max<std::size_t>(2, static_cast<std::size_t>(std::ceil(static_cast<double>(cell.size()) * 0.58))));
            break;
        case 2: { // Answer: call in bar 1/3 first half, answer in bar 2/4 second half
            Cell c;
            const auto& src =
                (b % 2 == 0) ? cells[static_cast<std::size_t>(barCi)] : cells[static_cast<std::size_t>(barCi2)];
            for (const auto& e : src)
                if (b % 2 == 0 ? e[0] < 8.0f : e[0] >= 4.0f)
                    c.push_back(e);
            cell = c.empty() ? Cell{{b % 2 == 0 ? 0.0f : 6.0f, 4.0f}} : std::move(c);
            break;
        }
        case 3: // Lyrical: singing sustained vocal-style lines
            cell = (b % 2 == 0) ? Cell{{0, 5}, {5, 3}, {8, 6}} : Cell{{2, 4}, {6, 4}, {10, 5}};
            break;
        case 4: // Top-Line: vocal-ready sparse strong beats + pickup
            cell = (b % 2 == 0) ? Cell{{0, 4}, {6, 2}, {8, 5}, {14, 2}} : Cell{{0, 6}, {8, 4}, {12, 3}};
            break;
        case 5: // Pentatonic: crisp riff phrasing
            cell = (b % 2 == 0) ? Cell{{0, 2}, {2, 2}, {5, 3}, {8, 2}, {10, 2}, {14, 2}}
                                : Cell{{0, 2}, {3, 2}, {6, 2}, {8, 4}, {12, 2}};
            break;
        case 6: // Syncopated: offbeat garage/funk lead weaving around downbeats
            cell = (b % 2 == 0) ? Cell{{2, 2}, {5, 2}, {7, 3}, {11, 2}, {14, 2}}
                                : Cell{{1, 2}, {3, 3}, {7, 2}, {10, 2}, {13, 3}};
            break;
        case 7: // Ostinato: hypnotic repeating rhythmic cell
            cell = {{0, 2.5f}, {3, 2.5f}, {6, 2.5f}, {9, 2.5f}, {12, 3.0f}};
            break;
        case 8: // Cascade: flowing arpeggiated 8th runs with rest on beat 4
            cell = {{0, 2}, {2, 2}, {4, 2}, {6, 2}, {8, 2}, {10, 4}};
            break;
        case 9: // Echo: crisp 3-note call in beats 1-2, softer rhythmic echo in beats 3-4
            cell = {{0, 2}, {2, 2}, {4, 3}, {8, 2}, {10, 2}, {12, 3}};
            break;
        default: // 0: Motif
            break;
        }

        if (form == 'C' && ps.style != 7 && ps.style != 9) { // Cadence bar: opening idea + resting long note on beat 3
            Cell c;
            for (const auto& e : cell)
                if (e[0] < 8.0f && e[0] + e[1] <= 8.5f)
                    c.push_back(e);
            c.push_back({8.0f, 7.0f});
            cell = std::move(c);
        }

        // Phrase apex target & Long-Bridge 4-Act Dramatic Arc:
        // On 4/8/16-bar bridges, melody opens intimate in Act 0 and climbs across Acts 1 -> 2 -> 3!
        int phraseCenter = mid;
        if (x.it.bridge && bars >= 4) {
            const int act = std::clamp((b * 4) / units, 0, 3);
            static constexpr std::array<int, 4> kBridgeArc{-3, 0, 3, 5};
            phraseCenter = std::clamp(mid + kBridgeArc[static_cast<std::size_t>(act)], lo + 2, hi - 2);
        } else {
            phraseCenter = form == 'B' ? std::min(hi - 2, mid + 4) : (form == 'C' ? mid - 1 : mid);
        }

        // Bar-level chord anchor: each bar sequences the SAME motif relative to its chord's sweet chord tone
        // (3rd/5th/root)!
        const int barSpanIdx = spanIndexAt(x.spans, unitStart + 0.01f);
        const auto& barSp = x.spans[static_cast<std::size_t>(barSpanIdx)];
        const auto barCt = chordPcs(barSp.chord);
        int barAnchor = nearestPc(phraseCenter, barCt);
        if (x.contraryMotion && barSp.bass != lastSpanBass) {
            const int bassDir = barSp.bass > lastSpanBass ? 1 : -1;
            barAnchor = nearestPc(std::clamp(cur - bassDir * 3, lo + 2, hi - 2), barCt);
        }
        lastSpanBass = barSp.bass;
        barAnchor = std::clamp(barAnchor, lo + 2, hi - 2);

        for (std::size_t j = 0; j < cell.size(); ++j) {
            const float s = cell[j][0], d = cell[j][1];
            if (form != 'C' && dens < 0.45f && (j % 2 == 1) && ps.style != 9)
                continue;
            if (dens < 0.25f && j > 1)
                continue;
            const float t = unitStart + s / ps.rate;
            if (t >= static_cast<float>(total))
                continue;

            // Interlocking awareness: if Chords hit heavily right on a weak passing step, occasionally yield for space.
            const bool isStrongBeat = (static_cast<int>(s) % 8 == 0) || d >= 4.0f || (form == 'C' && s == 8.0f);
            if (!isStrongBeat && form != 'C' && ps.style != 7 && ps.style != 9 &&
                x.activity.roleOnset(Role::chords, t) > 0.80f && dens < 0.68f && localR() < 0.24)
                continue;

            const int si = spanIndexAt(x.spans, t + 0.01f);
            const auto& sp = x.spans[static_cast<std::size_t>(si)];
            const auto ct = chordPcs(sp.chord);
            const bool secondHalf = x.it.bridge && t >= static_cast<float>(total) / 2.0f;
            const auto& baseKeyScale = secondHalf ? toScale : fromScale;
            const auto& basePenta = secondHalf ? toPenta : fromPenta;
            // Pentatonic + Chord-tone singing scale keeps neutral melodies catchy; shifting Mood opens the modal scale
            // for every non-Pentatonic style (matching param_help).
            const bool moodShifted = moodModeIndex((secondHalf ? x.it.toKey : x.it.key).mode, x.modalBrightness) >= 0;
            const auto singScale = chordScale(basePenta, ct);
            const auto scale =
                (ps.style == 5 || (!moodShifted && (ps.style == 0 || ps.style == 1 || ps.style == 3 || ps.style == 4)))
                    ? singScale
                    : chordScale(baseKeyScale, ct);

            // Check if a pinned melody note sits nearby ahead so we steer smoothly into it!
            const Pin* upcomingPin = nullptr;
            for (const auto& pin : x.rolePins) {
                if (pin.start > t + 0.2f && pin.start - t <= 4.5f) {
                    if (upcomingPin == nullptr || pin.start < upcomingPin->start)
                        upcomingPin = &pin;
                }
            }

            int p = barAnchor;
            if (ps.style == 7) { // Ostinato: snap repeating degree offsets cleanly to active chord
                const int anchor = nearestPc(phraseCenter, ct);
                const int off = ostinatoSteps[j % ostinatoSteps.size()] + (form == 'B' ? 1 : 0);
                p = stepScale(anchor, off, scale);
            } else if (ps.style == 8) { // Cascade: sweeping arpeggio steps through chord tones
                const bool descend = (b % 2 == 0);
                if (j == 0)
                    p = nearestPc(descend ? hi - 2 : lo + 3, ct);
                else
                    p = stepScale(cur, descend ? -1 : 1, ct.size() >= 3 ? ct : scale);
            } else if (ps.style == 9 && j >= 3 && x.notes.size() >= startIdx + 3) {
                // Echo: mirror the call phrase from earlier in the bar, softened and optionally shifted a step
                const int callPitch = x.notes[x.notes.size() - 3].pitch;
                p = nearestPc(callPitch + (form == 'B' ? 2 : 0), scale);
            } else {
                // Structured Motif Transposition (A -> A' -> B -> C):
                // Every bar projects the SAME hook degree-offsets onto its chord's anchor so the listener hears
                // a cohesive, memorable melody rather than random note drift!
                int degOff = motif[j % motif.size()];
                if (barOv)
                    degOff = std::clamp(static_cast<int>(std::round((localP() - 0.45) * 4.0)), -2, 3);
                if (form == 'X' && j + 1 == cell.size())
                    degOff += (degOff >= 0 ? -1 : 1); // gentle answer inflection at end of Bar 2
                else if (form == 'B' && j == 1)
                    degOff = std::min(3, degOff + 1); // peak apex lift in Bar 3
                else if (form == 'C' && j + 1 == cell.size())
                    degOff = 0; // clean tonic/chord-tone resolution on Bar 4 cadence!

                // Re-anchor smoothly if chord changed mid-bar
                const int localAnchor = (si == barSpanIdx) ? barAnchor : nearestPc(phraseCenter, ct);
                if (upcomingPin != nullptr) {
                    const int stepDir = upcomingPin->pitch > cur ? 1 : (upcomingPin->pitch < cur ? -1 : 0);
                    p = stepScale(cur, stepDir, scale);
                } else {
                    p = stepScale(localAnchor, degOff, scale);
                }
            }

            const bool bridgeCadence = x.it.bridge && b == units - 1 && j + 1 == cell.size() && x.it.hasTarget;
            if (bridgeCadence) {
                const auto targetCt = chordPcs(x.it.targetChord);
                int best = nearestPc(cur, ct);
                int bestCost = 1000;
                for (int cand = lo; cand <= hi; ++cand) {
                    if (!contains(ct, cand))
                        continue;
                    int toTarget = 12;
                    for (int tc : targetCt)
                        toTarget = std::min(toTarget, std::min(mod12(tc - cand), mod12(cand - tc)));
                    const int cost = toTarget * 4 + std::abs(cand - phraseCenter);
                    if (cost < bestCost) {
                        bestCost = cost;
                        best = cand;
                    }
                }
                p = best;
            } else if (isStrongBeat || (ps.style == 4 && !moodShifted) || !contains(scale, p)) {
                p = nearestPc(p, ct);
            }

            // Guarantee zero semitone rub against any chord tone (even on passing tones!).
            {
                const int pc = mod12(p);
                bool rubsChord = false;
                if (!contains(ct, pc)) {
                    for (int cpc : ct)
                        if (mod12(pc - cpc) == 1 || mod12(cpc - pc) == 1)
                            rubsChord = true;
                }
                if (rubsChord)
                    p = nearestPc(p, ct);
            }

            // Avoid any minor-2nd clash against an active locked/generated bass note on the same step!
            const std::uint16_t bassMask = x.activity.activePcs(Role::bass, t);
            if (bassMask != 0u) {
                const int pc = mod12(p);
                const bool bassRub =
                    ((bassMask >> mod12(pc + 1)) & 1u) != 0u || ((bassMask >> mod12(pc - 1)) & 1u) != 0u;
                if (bassRub && !contains(ct, pc))
                    p = nearestPc(p, ct);
            }

            while (p < lo)
                p += 12;
            while (p > hi)
                p -= 12;

            cur = p;

            if (x.notes.size() > startIdx) {
                auto& prev = x.notes.back();
                if (prev.start + prev.dur > t - 0.12f)
                    prev.dur = std::max(0.25f, t - prev.start - 0.12f);
            }

            float vel = isStrongBeat ? 0.86f : 0.70f;
            if (ps.style == 9 && j >= 3)
                vel *= 0.68f; // softer echo answer
            else if (ps.style == 3)
                vel = isStrongBeat ? 0.80f : 0.72f; // silky legato balance

            const float dur = std::max(0.5f, std::min(d / ps.rate - 0.2f, static_cast<float>(total) - t));
            x.notes.push_back({t, dur, p, vel, Role::melody, 0, si});
        }
    }
}

void genArp(Ctx& x) {
    const auto& ps = x.ps;
    const int total = x.total();

    if (ps.style == 2) { // Counter: smooth voice-led guide tones (3rds & 7ths)
        int prev = -1;
        for (int i = 0; i < static_cast<int>(x.spans.size()); ++i) {
            const auto& sp = x.spans[static_cast<std::size_t>(i)];
            const auto& c = sp.chord;
            const int third = mod12(c.root + (hasInterval(c, 3) ? 3 : hasInterval(c, 4) ? 4 : 5));
            int sevI = -1;
            for (int iv : {10, 11, 9})
                if (sevI < 0 && hasInterval(c, iv))
                    sevI = iv;
            const std::array<int, 2> g{third, sevI >= 0 ? mod12(c.root + sevI) : mod12(c.root + 7)};
            const auto pick = [&](int pc, int ref) {
                int best = -1;
                for (int m = 60 + 12 * ps.reg; m <= 74 + 12 * ps.reg; ++m)
                    if (mod12(m) == pc && (best < 0 || std::abs(m - ref) < std::abs(best - ref)))
                        best = m;
                return best;
            };
            const int bar = static_cast<int>(sp.start) / kStepsPerBar;
            Rng& localR = x.rngR(bar);
            Rng& localP = x.rngP(bar);
            const int ref = prev >= 0 ? prev : 67 + 12 * ps.reg;
            const int a = pick(localP() < 0.5 ? g[0] : g[1], ref);
            const int b2 = pick(mod12(a) == g[0] ? g[1] : g[0], a);
            static constexpr std::array<float, 4> kSplit{0.5f, 0.75f, 0.375f, 0.625f};
            const float at =
                std::max(1.0f, std::round(sp.dur * kSplit[static_cast<std::size_t>(std::floor(localR() * 4.0))]));
            x.notes.push_back(
                {sp.start, std::max(0.5f, (ps.density > 0.35f ? at : sp.dur) - 0.3f), a, 0.64f, Role::arp, 0, i});
            if (ps.density > 0.35f && at < sp.dur) {
                x.notes.push_back({sp.start + at, std::max(0.5f, sp.dur - at - 0.3f), b2, 0.54f, Role::arp, 0, i});
                prev = b2;
            } else {
                prev = a;
            }
        }
        return;
    }

    const auto buildPool = [&](int si, bool twoOctaves) {
        std::vector<int> pool;
        for (int p : x.spans[static_cast<std::size_t>(si)].voicing)
            pool.push_back(p + 12 + 12 * ps.reg);
        std::sort(pool.begin(), pool.end());
        if (twoOctaves && !pool.empty()) {
            const std::size_t baseN = pool.size();
            for (std::size_t k = 0; k < std::min<std::size_t>(3, baseN); ++k)
                if (pool[k] + 12 <= 96)
                    pool.push_back(pool[k] + 12);
        }
        return pool;
    };

    if (ps.style == 9) { // Harp: wide two-octave sweeping glissando at chord entry + airy sparkle
        const float stepLen = 0.5f / ps.rate;
        for (int si = 0; si < static_cast<int>(x.spans.size()); ++si) {
            const auto& sp = x.spans[static_cast<std::size_t>(si)];
            const auto pool = buildPool(si, true);
            if (pool.empty())
                continue;
            const int bar = static_cast<int>(sp.start) / kStepsPerBar;
            Rng& localR = x.rngR(bar);
            for (std::size_t k = 0; k < pool.size(); ++k) {
                const float t = sp.start + static_cast<float>(k) * stepLen;
                if (t >= sp.start + sp.dur - 0.2f || t >= static_cast<float>(total))
                    break;
                const float dur = std::min(4.0f, sp.start + sp.dur - t - 0.1f);
                const float vel = 0.56f + 0.24f * (static_cast<float>(k) /
                                                   static_cast<float>(std::max<std::size_t>(1, pool.size() - 1)));
                x.notes.push_back({t, std::max(0.4f, dur), pool[k], vel, Role::arp, 0, si});
            }
            if (sp.dur >= 12.0f && ps.density > 0.45f) {
                // Airy mid-span descending sparkle
                const float midT = sp.start + 8.0f;
                for (int k = 0; k < 3; ++k) {
                    const float t = midT + static_cast<float>(k) * (2.0f / ps.rate);
                    if (t >= sp.start + sp.dur - 0.3f || t >= static_cast<float>(total))
                        break;
                    if (localR() > static_cast<double>(ps.density) + 0.3)
                        continue;
                    const int idx = std::max(0, static_cast<int>(pool.size()) - 1 - k);
                    x.notes.push_back({t, 1.4f, pool[static_cast<std::size_t>(idx)], 0.54f, Role::arp, 0, si});
                }
            }
        }
        return;
    }

    if (ps.style == 5) { // Euclidean: Bjorklund E(k, 16) hypnotic pulse cycling chord tones
        const int pulses = std::clamp(static_cast<int>(std::lround(4.0f + ps.density * 7.0f)), 3, 12);
        const int rot = static_cast<int>(std::floor(x.rr() * 4.0)) * 2;
        const auto mask = euclideanMask(pulses, 16, rot);
        const float stepLen = 1.0f / ps.rate;
        int idx = 0, last = -1;
        for (float t = 0.0f; t < static_cast<float>(total) - 1e-4f; t += stepLen) {
            const int st = static_cast<int>(std::floor(t * ps.rate + 0.01f)) % 16;
            if (!mask[static_cast<std::size_t>(st)])
                continue;
            const int si = spanIndexAt(x.spans, t + 0.01f);
            if (si != last) {
                idx = 0;
                last = si;
            }
            const auto pool = buildPool(si, true);
            if (pool.empty())
                continue;
            const float melHere = x.activity.roleOnset(Role::melody, t);
            const int pitch = pool[static_cast<std::size_t>(idx) % pool.size()];
            const float vel = (st == 0 ? 0.78f : 0.62f) * (melHere > 0.6f ? 0.76f : 1.0f);
            x.notes.push_back({t, stepLen * 0.75f, pitch, vel, Role::arp, 0, si});
            ++idx;
        }
        return;
    }

    if (ps.style == 6) { // Poly 3:4: dotted-8th (3-step) polymetric cycle rolling across 4/4 bars
        const float stepLen = 3.0f / ps.rate;
        int idx = 0;
        for (float t = 0.0f; t < static_cast<float>(total) - 1e-4f; t += stepLen) {
            const int bar = static_cast<int>(t) / kStepsPerBar;
            Rng& localR = x.rngR(bar);
            if (idx > 0 && localR() > static_cast<double>(ps.density) + 0.35) {
                ++idx;
                continue;
            }
            const int si = spanIndexAt(x.spans, t + 0.01f);
            const auto pool = buildPool(si, true);
            if (pool.empty())
                continue;
            const float melHere = x.activity.roleOnset(Role::melody, t);
            const int pitch = pool[static_cast<std::size_t>(idx) % pool.size()];
            const float vel = (idx % 3 == 0 ? 0.78f : 0.60f) * (melHere > 0.6f ? 0.78f : 1.0f);
            x.notes.push_back(
                {t, std::min(stepLen * 0.72f, static_cast<float>(total) - t - 0.05f), pitch, vel, Role::arp, 0, si});
            ++idx;
        }
        return;
    }

    if (ps.style == 7) { // Gate: classic trance/synthwave rhythmic dyad pulse
        static constexpr std::array<float, 8> kGateSteps{0, 2, 3, 6, 8, 10, 11, 14};
        const float glen = 16.0f / ps.rate;
        for (float g = 0.0f; g < static_cast<float>(total); g += glen) {
            const int bar = static_cast<int>(g) / kStepsPerBar;
            Rng& localR = x.rngR(bar);
            for (std::size_t k = 0; k < kGateSteps.size(); ++k) {
                const float t = g + kGateSteps[k] / ps.rate;
                if (t >= static_cast<float>(total))
                    continue;
                if (k % 2 == 1 && localR() > static_cast<double>(ps.density) + 0.25)
                    continue;
                const int si = spanIndexAt(x.spans, t + 0.01f);
                const auto pool = buildPool(si, false);
                if (pool.empty())
                    continue;
                const float melHere = x.activity.roleOnset(Role::melody, t);
                const float vel = (k == 0 || k == 4 ? 0.72f : 0.56f) * (melHere > 0.6f ? 0.78f : 1.0f);
                const float dur = 0.85f / ps.rate;
                // Upper dyad keeps trance gate airy without fighting chords' lower midrange.
                const std::size_t startV = pool.size() > 2 ? pool.size() - 2 : 0;
                for (std::size_t v = startV; v < pool.size(); ++v)
                    x.notes.push_back({t, dur, pool[v], vel, Role::arp, 0, si});
            }
        }
        return;
    }

    // Classic & Harmonic stepped arps: 0=Up 16ths, 1=Pluck 8ths, 3=Pendulum, 4=Cascade, 8=Alberti
    const int shape = static_cast<int>(std::floor(x.rp() * 3.0));
    const auto order = [shape](int n, int style) {
        std::vector<int> o(static_cast<std::size_t>(n));
        std::iota(o.begin(), o.end(), 0);
        if (style == 4) { // Cascade: always top-down
            std::reverse(o.begin(), o.end());
        } else if (style == 3) { // Pendulum: smooth up then down without endpoint repeat
            for (int k = n - 2; k >= 1; --k)
                o.push_back(k);
        } else if (style == 8) { // Alberti: low, high, mid, high
            if (n >= 3)
                o = {0, n - 1, n / 2, n - 1};
        } else if (style == 0) {
            if (shape == 2)
                std::reverse(o.begin(), o.end());
            else if (shape == 1)
                for (int k = n - 2; k >= 1; --k)
                    o.push_back(k);
        }
        return o;
    };

    const bool sixteenth = (ps.style == 0 || ps.style == 4);
    int idx = 0, last = -1;
    for (float t = 0.0f; t < static_cast<float>(total) - 1e-6f;) {
        const float r = sixteenth ? ps.rate : ps.rate * 0.5f;
        const float len = 1.0f / r;
        const int si = spanIndexAt(x.spans, t + 0.01f);
        if (si != last) {
            idx = 0;
            last = si;
        }
        const auto pool = buildPool(si, ps.style == 3 || ps.style == 4);
        if (pool.empty()) {
            t += len;
            continue;
        }
        const int n = static_cast<int>(pool.size());
        const int bar = static_cast<int>(t) / kStepsPerBar;
        Rng& localR = x.rngR(bar);
        int p = pool[0];
        float v = 0.62f;
        if (ps.style == 1) { // Pluck 8ths
            const std::array<int, 4> k{n - 1, std::max(0, n - 2), std::min(1, n - 1), std::max(0, n - 2)};
            p = pool[static_cast<std::size_t>(k[static_cast<std::size_t>(idx % 4)])];
            v = (idx % 2) != 0 ? 0.76f : 0.58f;
        } else {
            const auto ord = order(n, ps.style);
            p = pool[static_cast<std::size_t>(ord[static_cast<std::size_t>(idx) % ord.size()])];
            v = idx % static_cast<int>(ord.size()) == 0 ? 0.78f : 0.56f;
        }
        ++idx;

        // Interlocking hocketing: yield cleanly during Melody notes/sustains when Hocket is on, and bloom in rests!
        const float melHere = x.activity.roleOnset(Role::melody, t);
        const float melSust = x.activity.roleSustain(Role::melody, t);
        if (x.hocketArp && t > 0.1f && (melHere > 0.15f || melSust > 0.55f)) {
            t += len;
            continue;
        }
        const double dropChance = (1.0 - static_cast<double>(ps.density)) * 0.5 + (melHere > 0.75f ? 0.22 : 0.0);
        if (!(localR() < dropChance)) {
            const float boost = (x.hocketArp && melSust < 0.05f) ? 1.14f : 1.0f;
            const float vel = std::min(1.0f, v * boost * (melHere > 0.6f ? 0.78f : 1.0f));
            x.notes.push_back({t, len * 0.70f, p, vel, Role::arp, 0, si});
        }
        t += len;
    }
}

// Groove & Expression lane: Accent (>), Rest/Drop (gate), Fill/Pickup (fill), and 1/32 / 1/64 Rolls (r32/r64).

void applyGroove(std::vector<Note>& notes, const StutterCells& cells, const std::vector<Span>& spans,
                 std::uint8_t roleMask, bool isSlamRoute, int melReg, int totalSteps) {
    if (cells.empty())
        return;

    std::vector<Note> out;
    std::vector<Note> fills;
    out.reserve(notes.size() * 2);

    for (const auto& n : notes) {
        const bool affected = isSlamRoute || ((roleMask & (1u << static_cast<unsigned>(n.role))) != 0u);
        if (!affected) {
            out.push_back(n);
            continue;
        }
        std::vector<Note> segs{n};
        for (const auto& [cellStep, type] : cells) {
            if (type == Stutter::none)
                continue;
            const float c = static_cast<float>(cellStep);
            if (type == Stutter::accent) {
                for (auto& m : segs) {
                    if (m.start >= c - 0.1f && m.start < c + 1.0f) {
                        m.velocity = std::min(1.0f, m.velocity * 1.24f);
                        m.flags = static_cast<std::uint8_t>(m.flags | kNoteStutter);
                    }
                }
                continue;
            }
            if (type == Stutter::fill) {
                // Fill adds a musical pickup / grace anticipation on the second half of the step (c + 0.5)
                // without chopping sustained chord beds into buzz.
                continue;
            }
            if (n.role == Role::bass && type != Stutter::gate)
                continue;
            std::vector<Note> next;
            for (const auto& m : segs) {
                const float ms = m.start, me = m.start + m.dur;
                if (me <= c || ms >= c + 1.0f) {
                    next.push_back(m);
                    continue;
                }
                if (ms < c) {
                    auto head = m;
                    head.dur = c - ms;
                    next.push_back(head);
                }
                const int k = type == Stutter::r32 ? 2 : type == Stutter::r64 ? 4 : 0;
                bool any = false;
                for (int j = 0; j < k; ++j) {
                    const float rs = c + static_cast<float>(j) / static_cast<float>(k);
                    if (rs < ms - 1e-4f || rs >= me - 1e-4f)
                        continue;
                    auto r = m;
                    r.start = rs;
                    r.dur = std::min(0.8f / static_cast<float>(k), me - rs);
                    r.velocity = m.velocity * (0.62f + 0.38f * static_cast<float>(j) / static_cast<float>(k));
                    r.flags = static_cast<std::uint8_t>(r.flags | kNoteStutter);
                    next.push_back(r);
                    any = true;
                }
                if (k > 0 && !any) {
                    auto r = m;
                    r.start = std::max(ms, c);
                    r.dur = std::min(me, c + 1.0f) - r.start;
                    r.flags = static_cast<std::uint8_t>(r.flags | kNoteStutter);
                    next.push_back(r);
                }
                if (me > c + 1.0f) {
                    auto tail = m;
                    tail.start = c + 1.0f;
                    tail.dur = me - c - 1.0f;
                    tail.velocity = m.velocity * 0.8f;
                    next.push_back(tail);
                }
            }
            segs = std::move(next);
        }
        for (auto& s : segs)
            if (s.dur > 0.05f)
                out.push_back(s);
    }

    for (const auto& [cellStep, type] : cells) {
        if (type != Stutter::fill || cellStep < 0 || cellStep >= totalSteps)
            continue;
        const float c = static_cast<float>(cellStep);
        const int si = spanIndexAt(spans, c + 0.01f);
        if (spans.empty())
            continue;
        const auto& sp = spans[static_cast<std::size_t>(si)];
        const auto& nextSp = spans[(static_cast<std::size_t>(si) + 1u) % spans.size()];

        // Melody / Bass pickup: tasteful step into next note or chord tone on the exact 1/32 pickup grid (c + 0.5).
        for (Role role : {Role::melody, Role::bass, Role::arp}) {
            if (!isSlamRoute && (roleMask & (1u << static_cast<unsigned>(role))) == 0u)
                continue;
            // Only add a pickup if this role actually has notes in the pattern!
            const Note* nextNote = nullptr;
            const Note* prevNote = nullptr;
            bool rolePresent = false;
            for (const auto& m : out) {
                if (m.role != role)
                    continue;
                rolePresent = true;
                if (m.start >= c + 0.5f && (nextNote == nullptr || m.start < nextNote->start))
                    nextNote = &m;
                if (m.start <= c && (prevNote == nullptr || m.start > prevNote->start))
                    prevNote = &m;
            }
            if (!rolePresent)
                continue;
            // Trim any note of the same role ringing through the pickup slot so monophonic parts stay clean.
            const float pickStart = c + 0.5f;
            if (pickStart >= static_cast<float>(totalSteps) - 0.1f)
                continue;
            if (role == Role::melody || role == Role::bass) {
                for (auto& m : out) {
                    if (m.role == role && m.start < pickStart && m.start + m.dur > pickStart - 0.05f)
                        m.dur = std::max(0.2f, pickStart - m.start - 0.05f);
                }
            }
            int pitch = 60;
            float vel = 0.72f;
            if (role == Role::bass) {
                const int targetP = nextNote != nullptr ? nextNote->pitch : nextSp.bass;
                pitch = targetP + (targetP > sp.bass ? -2 : 2);
                if (std::abs(pitch - targetP) == 0)
                    pitch = sp.bass + 7;
                vel = 0.76f;
            } else if (role == Role::melody) {
                const int melLo = 64 + 12 * melReg;
                const int melHi = 81 + 12 * melReg;
                const int refP =
                    nextNote != nullptr ? nextNote->pitch : (prevNote != nullptr ? prevNote->pitch : 72 + 12 * melReg);
                const auto ct = chordPcs(sp.chord);
                pitch = nearestPc(refP - 2, ct);
                if (pitch == refP || pitch < melLo || pitch > melHi)
                    pitch = nearestPc(refP + 2, ct);
                while (pitch > melHi)
                    pitch -= 12;
                while (pitch < melLo)
                    pitch += 12;
                pitch = std::clamp(pitch, melLo, melHi);
                vel = 0.74f;
            } else {
                // Arp pickup: airy top chord tone grace
                pitch = sp.voicing.empty() ? 72 : sp.voicing.back() + 12;
                vel = 0.64f;
            }
            const float dur =
                nextNote != nullptr ? std::min(0.45f, std::max(0.25f, nextNote->start - pickStart - 0.04f)) : 0.45f;
            const int clampedPitch = role == Role::melody ? std::clamp(pitch, 64 + 12 * melReg, 81 + 12 * melReg)
                                                          : std::clamp(pitch, 28, 96);
            fills.push_back({pickStart, dur, clampedPitch, vel, role, kNoteStutter, si});
        }
    }

    for (auto& f : fills)
        out.push_back(f);
    notes = std::move(out);
}

// Deterministic Humanize micro-feel. (Swing is not written into the notes: it plays live, in lg::playNote.)
void applyFeel(std::vector<Note>& notes, float humanize, std::uint32_t seed, int totalSteps) {
    if (humanize <= 1e-4f)
        return;

    const float humAmt = std::clamp(humanize, 0.0f, 1.0f);
    const float maxT = static_cast<float>(std::max(1, totalSteps));

    for (std::size_t i = 0; i < notes.size(); ++i) {
        auto& n = notes[i];
        float delta = 0.0f;

        if (humAmt > 1e-4f) {
            Rng r{seed ^ static_cast<std::uint32_t>(i * 2654435761u + static_cast<std::uint32_t>(n.pitch) * 7919u +
                                                    static_cast<std::uint32_t>(n.role) * 97u)};
            float tJit = static_cast<float>((r() - 0.5) * 0.14) * humAmt;
            const float vJit = static_cast<float>((r() - 0.5) * 0.22) * humAmt;
            if (n.role == Role::chords) {
                // Keep all voices of a chord onset simultaneous so Strum, Chord Audition, Harmony
                // keyboard, and voice-leading continue to group the full chord.
                const auto onsetKey = static_cast<std::uint32_t>(std::lround(n.start * 1000.0f));
                Rng cr{seed ^ (onsetKey * 2654435761u + static_cast<std::uint32_t>(n.role) * 97u)};
                tJit = static_cast<float>((cr() - 0.5) * 0.14) * humAmt;
            }
            // Keep bar-1 downbeat crisp so loops never drag past the wrap point.
            if (n.start > 0.1f)
                delta += tJit;
            n.velocity = std::clamp(n.velocity + vJit, 0.15f, 1.0f);
        }

        const float newStart = std::clamp(n.start + delta, 0.0f, std::max(0.0f, maxT - 0.08f));
        n.dur = std::max(0.12f, std::min(n.dur, maxT - newStart - 0.02f));
        n.start = newStart;
    }

    // Re-trim monophonic roles (Bass & Melody) so humanized notes never overlap.
    std::stable_sort(notes.begin(), notes.end(), [](const Note& a, const Note& b) { return a.start < b.start; });
    for (Role monoRole : {Role::bass, Role::melody}) {
        Note* prev = nullptr;
        for (auto& n : notes) {
            if (n.role != monoRole)
                continue;
            if (prev != nullptr && prev->start + prev->dur > n.start - 0.04f)
                prev->dur = std::max(0.12f, n.start - prev->start - 0.04f);
            prev = &n;
        }
    }
}

StutterCells routeCells(const Item& it) {
    StutterCells cells;
    if (!it.bridge || it.route != RouteId::slam)
        return cells;
    const int L = it.bars * kStepsPerBar;
    const std::array<std::pair<Stutter, int>, 8> kTail{{{Stutter::r32, 8},
                                                        {Stutter::r32, 7},
                                                        {Stutter::r64, 6},
                                                        {Stutter::r64, 5},
                                                        {Stutter::gate, 4},
                                                        {Stutter::gate, 3},
                                                        {Stutter::gate, 2},
                                                        {Stutter::gate, 1}}};
    for (const auto& [type, back] : kTail)
        cells[L - back] = type;
    return cells;
}

// Extracts Section A's melody fingerprint (bar 1 & bar 2 rhythm + signed contour + mean register) for Song DNA.
MotifDNA extractMotifDNA(const Song& song) {
    MotifDNA dna;
    if (song.sections.empty())
        return dna;
    const Pattern patA = buildPattern(song, ItemRef::section(0));
    int pitchSum = 0;
    int pitchCount = 0;
    int prevPitch = -1;
    for (const auto& n : patA.notes) {
        if (n.role != Role::melody)
            continue;
        pitchSum += n.pitch;
        ++pitchCount;
        const int bar = static_cast<int>(std::floor(n.start)) / kStepsPerBar;
        const float barStep = n.start - static_cast<float>(bar * kStepsPerBar);
        const int iv = prevPitch >= 0 ? (n.pitch - prevPitch) : 0;
        prevPitch = n.pitch;
        if (bar == 0 && dna.bar0.size() < 8)
            dna.bar0.push_back({barStep, n.dur, iv});
        else if (bar == 1 && dna.bar1.size() < 8)
            dna.bar1.push_back({barStep, n.dur, iv});
    }
    if (pitchCount > 0)
        dna.meanPitch = pitchSum / pitchCount;
    return dna;
}

// Applies Sidechain / Kick-Groove Duck or Lock to Bass notes while keeping Bass strictly monophonic.
void applyKickPocket(std::vector<Note>& notes, const std::vector<Span>& spans, KickMode mode, std::uint16_t kickMask,
                     int reg, int totalSteps) {
    if (mode == KickMode::off || kickMask == 0u || spans.empty())
        return;

    if (mode == KickMode::duck) {
        for (auto& n : notes) {
            if (n.role != Role::bass || (n.flags & kNotePinned) != 0)
                continue;
            const int st = static_cast<int>(std::lround(n.start)) % kStepsPerBar;
            if (((kickMask >> static_cast<unsigned>(st)) & 1u) != 0u) {
                // Push kick-colliding Bass cleanly into the offbeat syncopated pocket (+2 steps, or +1 if +2 is also a
                // kick).
                const int shift = (((kickMask >> static_cast<unsigned>((st + 2) % 16)) & 1u) == 0u) ? 2 : 1;
                const float ns = n.start + static_cast<float>(shift);
                if (ns < static_cast<float>(totalSteps) - 0.5f) {
                    n.start = ns;
                    n.dur = std::max(0.4f, std::min(n.dur, static_cast<float>(totalSteps) - ns - 0.08f));
                }
            }
        }
    } else if (mode == KickMode::lock) {
        // Reinforce every kick step with a tight root Bass lock (keeping any pinned bass notes).
        std::vector<Note> kept;
        kept.reserve(notes.size() + 32);
        for (const auto& n : notes)
            if (n.role != Role::bass || (n.flags & kNotePinned) != 0)
                kept.push_back(n);
        for (int s = 0; s < totalSteps; ++s) {
            if (((kickMask >> static_cast<unsigned>(s % kStepsPerBar)) & 1u) == 0u)
                continue;
            const float st = static_cast<float>(s);
            bool pinnedHere = false;
            for (const auto& n : kept)
                if (n.role == Role::bass && std::abs(n.start - st) < 0.25f)
                    pinnedHere = true;
            if (pinnedHere)
                continue;
            const int si = spanIndexAt(spans, st + 0.01f);
            const auto& sp = spans[static_cast<std::size_t>(si)];
            const int pitch = std::clamp(sp.bass + 12 * reg, 24, 64);
            const float vel = (s % 16 == 0) ? 0.96f : (s % 8 == 0 ? 0.88f : 0.82f);
            kept.push_back({st, 2.2f, pitch, vel, Role::bass, 0, si});
        }
        notes = std::move(kept);
    }

    // Re-trim monophonic Bass so notes never overlap after duck/lock.
    std::stable_sort(notes.begin(), notes.end(), [](const Note& a, const Note& b) { return a.start < b.start; });
    Note* prev = nullptr;
    for (auto& n : notes) {
        if (n.role != Role::bass)
            continue;
        if (prev != nullptr && prev->start + prev->dur > n.start - 0.05f)
            prev->dur = std::max(0.25f, n.start - prev->start - 0.05f);
        prev = &n;
    }
}

// Universal Partner Hocketing across ALL Arp styles: yields/shifts Arp notes away from Melody onsets and
// blooms Arp velocity cleanly inside Melody rests so Arp & Melody interlock like call-and-response.
void applyHocketArp(std::vector<Note>& notes, const std::vector<Span>& spans, int totalSteps) {
    ActivityMap melMap(totalSteps);
    for (const auto& n : notes)
        if (n.role == Role::melody)
            melMap.record(n);

    auto melHitsNear = [&](float st) {
        if (melMap.roleOnset(Role::melody, st) > 0.15f)
            return true;
        for (const auto& m : notes)
            if (m.role == Role::melody && std::abs(m.start - st) < 0.55f)
                return true;
        return false;
    };

    std::vector<Note> out;
    out.reserve(notes.size());
    for (auto n : notes) {
        if (n.role != Role::arp || (n.flags & kNotePinned) != 0) {
            out.push_back(n);
            continue;
        }
        const float melSust = melMap.roleSustain(Role::melody, n.start);
        if (melHitsNear(n.start)) {
            // Try nudging the Arp note into a nearby Melody rest (+1 or +2 steps) within the same chord span.
            bool placed = false;
            const int origSpan = spanIndexAt(spans, n.start + 0.01f);
            for (const float shift : {1.0f, 2.0f, -1.0f}) {
                const float ns = n.start + shift;
                if (ns < 0.0f || ns >= static_cast<float>(totalSteps) - 0.25f)
                    continue;
                if (spanIndexAt(spans, ns + 0.01f) != origSpan)
                    continue;
                if (!melHitsNear(ns) && melMap.roleSustain(Role::melody, ns) < 0.40f) {
                    n.start = ns;
                    n.dur = std::min(n.dur, static_cast<float>(totalSteps) - ns - 0.08f);
                    n.velocity = std::min(1.0f, n.velocity * 1.06f);
                    placed = true;
                    break;
                }
            }
            if (!placed)
                continue; // clean hocket yield — let Melody own this beat!
        } else if (melSust < 0.05f) {
            // Bloom into Melody's rests.
            n.velocity = std::min(1.0f, n.velocity * 1.12f);
        } else {
            // Soften subtly while Melody sustains overhead.
            n.velocity = std::max(0.25f, n.velocity * 0.84f);
        }
        out.push_back(n);
    }
    notes = std::move(out);
}

// Applies 4-lane x 4-quarter Bridge Choreography (Play / Build / Fill / Drop) + Pre-Drop Breath on bridge patterns!
void applyBridgeChoreography(std::vector<Note>& notes, const std::vector<Span>& spans, const Item& it, int melReg,
                             int totalSteps) {
    if (!it.bridge || totalSteps <= 0 || spans.empty())
        return;

    const float qLen = static_cast<float>(totalSteps) / 4.0f;
    const auto quarterOf = [qLen](float step) noexcept {
        return std::clamp(static_cast<int>(std::floor((step + 0.02f) / std::max(1.0f, qLen))), 0, 3);
    };

    // Fast path: if all 16 cells are Play and dropBreath is false, the notes are left exactly as generated.
    bool anyActive = it.dropBreath;
    for (int r = 0; r < kRoleCount && !anyActive; ++r)
        for (int q = 0; q < 4 && !anyActive; ++q)
            if (it.choreo[static_cast<std::size_t>(r)][static_cast<std::size_t>(q)] != BridgeRoleMode::play)
                anyActive = true;
    if (!anyActive)
        return;

    std::vector<Note> out;
    std::vector<Note> extras;
    out.reserve(notes.size() * 2);

    // Pre-Drop Breath window: the final beat (4 steps) on 1-bar bridges, the final 6 steps on longer ones.
    const float breathStart = it.dropBreath ? static_cast<float>(totalSteps) - (totalSteps >= 32 ? 6.0f : 4.0f)
                                            : static_cast<float>(totalSteps) + 1.0f;

    for (auto n : notes) {
        const auto rIdx = static_cast<std::size_t>(n.role);
        const int q0 = quarterOf(n.start);
        const auto mode = it.choreo[rIdx][static_cast<std::size_t>(q0)];

        // 1. DROP: silence this role cleanly in dropped quarters (and during Pre-Drop Breath for Bass & Chords).
        const bool inBreathDrop =
            it.dropBreath && (n.role == Role::bass || n.role == Role::chords) && n.start >= breathStart - 0.05f;
        if (mode == BridgeRoleMode::drop || inBreathDrop)
            continue;

        // Trim ringing notes cleanly before a subsequent DROP quarter or Pre-Drop Breath!
        float endLimit = n.start + n.dur;
        for (int q = q0 + 1; q < 4; ++q) {
            if (it.choreo[rIdx][static_cast<std::size_t>(q)] == BridgeRoleMode::drop) {
                endLimit = std::min(endLimit, static_cast<float>(q) * qLen - 0.08f);
                break;
            }
        }
        if (it.dropBreath && (n.role == Role::bass || n.role == Role::chords) && endLimit > breathStart - 0.08f)
            endLimit = breathStart - 0.08f;
        n.dur = endLimit - n.start;
        if (n.dur < 0.15f)
            continue;

        // 2. BUILD: progressive crescendo + upper-register blooming across quarters 1..3.
        if (mode == BridgeRoleMode::build) {
            const float prog = static_cast<float>(q0) / 3.0f; // 0 .. 1
            n.velocity = std::clamp(n.velocity * (0.86f + 0.28f * prog), 0.20f, 1.0f);
            if (n.role == Role::chords && q0 >= 2 && n.pitch + 12 <= 84) {
                // Open the chord upward with a luminous octave bloom on the peak build quarters
                const auto& sp =
                    spans[static_cast<std::size_t>(std::clamp(n.span, 0, static_cast<int>(spans.size()) - 1))];
                if (!sp.voicing.empty() && n.pitch == sp.voicing.back()) {
                    auto bloom = n;
                    bloom.pitch = std::min(88, n.pitch + 12);
                    bloom.velocity = std::clamp(n.velocity * 0.72f, 0.2f, 0.92f);
                    extras.push_back(bloom);
                }
            }
        }

        out.push_back(n);
    }

    // 3. FILL: generate crisp ascending pickup / turnaround figures in quarters marked FILL!
    const auto targetPcs = it.hasTarget ? chordPcs(it.targetChord) : chordPcs(spans.back().chord);
    for (int r = 0; r < kRoleCount; ++r) {
        const Role role = static_cast<Role>(r);
        if (role == Role::chords)
            continue;
        // Only synthesize fills if this role isn't turned off / muted (had notes originally, or melody/arp in
        // SoloFill).
        bool hadRole = false;
        for (const auto& orig : notes)
            if (orig.role == role) {
                hadRole = true;
                break;
            }
        if (!hadRole)
            continue;
        for (int q = 0; q < 4; ++q) {
            if (it.choreo[static_cast<std::size_t>(r)][static_cast<std::size_t>(q)] != BridgeRoleMode::fill)
                continue;
            const float qs = static_cast<float>(q) * qLen;
            const float qe = qs + qLen;
            const int si = spanIndexAt(spans, qe - 0.5f);
            const auto& sp = spans[static_cast<std::size_t>(si)];
            const auto ct = chordPcs(sp.chord);
            if (role == Role::melody || role == Role::arp) {
                const float fillWindow = role == Role::melody ? std::min(6.0f, qLen) : std::min(4.0f, qLen);
                const float fillStart = std::max(qs, qe - fillWindow);
                // Melody takes an expressive 8th-note singing pickup (2-3 notes) instead of a rapid 16th scale run.
                const float stepInc = role == Role::melody ? 2.0f : 1.0f;
                const int lo = role == Role::melody ? (64 + 12 * melReg) : 56;
                const int hi = role == Role::melody ? (81 + 12 * melReg) : 88;
                const int baseOct = role == Role::arp ? 72 : (68 + 12 * melReg);
                int p = nearestPc(baseOct, ct);
                while (p > hi)
                    p -= 12;
                while (p < lo)
                    p += 12;
                const auto scale = chordScale(scalePcs(it.toKey), ct);
                int k = 0;
                for (float t = fillStart; t < qe - 0.2f; t += stepInc) {
                    const bool last = (t + stepInc >= qe - 0.2f);
                    p = last ? nearestPc(p + 2, targetPcs) : stepScale(p, 1, scale);
                    while (p > hi)
                        p -= 12;
                    while (p < lo)
                        p += 12;
                    p = std::clamp(p, lo, hi);
                    const float vel = std::clamp(0.68f + 0.09f * static_cast<float>(k), 0.5f, 0.94f);
                    // Clear overlapping non-fill notes of same role on this pickup slot
                    std::erase_if(out, [&](const Note& m) {
                        return m.role == role && m.start >= t - 0.1f && m.start < t + stepInc - 0.05f;
                    });
                    extras.push_back({t, stepInc * 0.88f, p, vel, role, kNoteStutter, si});
                    ++k;
                }
            } else if (role == Role::bass) {
                // Crisp 2-step ascending turnaround pickup into Section B root!
                const float fillStart = std::max(qs, qe - 2.0f);
                const int targetRoot =
                    it.hasTarget ? bassPitch(it.targetChord.bass >= 0 ? it.targetChord.bass : it.targetChord.root)
                                 : sp.bass;
                std::erase_if(out, [&](const Note& m) {
                    return m.role == Role::bass && m.start >= fillStart - 0.1f && m.start < qe;
                });
                extras.push_back(
                    {fillStart, 0.9f, std::clamp(targetRoot - 2, 28, 56), 0.78f, Role::bass, kNoteStutter, si});
                if (fillStart + 1.0f < qe - 0.1f)
                    extras.push_back({fillStart + 1.0f, 0.9f, std::clamp(targetRoot - 1, 28, 56), 0.88f, Role::bass,
                                      kNoteStutter, si});
            }
        }
    }

    // Add rhythmic build momentum on Arp in the third and fourth quarters where they are marked Build.
    for (int q = 2; q < 4; ++q) {
        if (it.choreo[static_cast<std::size_t>(Role::arp)][static_cast<std::size_t>(q)] != BridgeRoleMode::build)
            continue;
        bool arpActive = false;
        for (const auto& orig : notes)
            if (orig.role == Role::arp) {
                arpActive = true;
                break;
            }
        if (!arpActive)
            continue;
        const float qs = static_cast<float>(q) * qLen;
        const float qe = qs + qLen;
        // Third quarter: 8ths on bridges of 4 bars or more, 16ths on shorter ones. Fourth quarter: 16ths, except on
        // 8- and 16-bar bridges, which pulse 8ths through their final bar only.
        const float stepGrid = (it.bars >= 4 && q == 2) ? 2.0f : (it.bars >= 8 ? 2.0f : 1.0f);
        const float activeStart = (it.bars >= 8 && q == 3) ? std::max(qs, qe - 16.0f) : qs;
        for (float t = activeStart; t < qe - 0.1f; t += stepGrid) {
            bool already = false;
            for (const auto& m : out)
                if (m.role == Role::arp && std::abs(m.start - t) < 0.25f)
                    already = true;
            if (already)
                continue;
            const int si = spanIndexAt(spans, t + 0.01f);
            const auto& sp = spans[static_cast<std::size_t>(si)];
            if (sp.voicing.empty())
                continue;
            const int idx = static_cast<int>(std::lround(t / stepGrid)) % static_cast<int>(sp.voicing.size());
            const int pitch = std::min(92, sp.voicing[static_cast<std::size_t>(idx)] + 12);
            const float prog = (t - activeStart) / std::max(1.0f, qe - activeStart);
            extras.push_back({t, stepGrid * 0.72f, pitch, 0.58f + 0.28f * prog, Role::arp, 0, si});
        }
    }

    for (auto& e : extras)
        out.push_back(e);
    notes = std::move(out);
}

} // namespace

int Pattern::spanAt(float step) const noexcept { return spanIndexAt(spans, step); }

std::vector<Chord> itemChords(const Song& song, ItemRef item, int barsOverride) {
    return resolve(song, item, barsOverride).chords;
}

std::vector<int> closingLead(const Song& song, int section) {
    const auto& s = song.sections[static_cast<std::size_t>(section)];
    std::vector<int> lead;
    for (const auto& sp : spansOf(s.chords, s.bars * kStepsPerBar))
        lead = voiceChord(sp.chord, lead.empty() ? nullptr : &lead, song.voiceLead).lead;
    return lead;
}

Pattern buildPattern(const Song& song, ItemRef item, int barsOverride,
                     const std::array<PartSettings, kRoleCount>* partsOverride) {
    const Item it = resolve(song, item, barsOverride);
    const bool full = barsOverride <= 0 || !item.isBridge() ||
                      barsOverride == song.bridges[static_cast<std::size_t>(item.index)].bars;
    Pattern pat;
    pat.item = item;
    pat.bars = it.bars;
    pat.bridge = it.bridge;
    pat.dropBreath = it.dropBreath;
    pat.key = it.key;
    pat.toKey = it.toKey;
    pat.route = it.route;
    const int total = it.bars * kStepsPerBar;
    pat.spans = spansOf(it.chords, total);

    std::vector<int> lead = closingLead(song, it.leadSection);
    std::vector<int> targetLead;
    if (it.bridge && it.targetSection >= 0 && it.targetSection < static_cast<int>(song.sections.size()) &&
        it.hasTarget) {
        const auto targetPrev = closingLead(song, it.targetSection);
        targetLead = voiceChord(it.targetChord, targetPrev.empty() ? nullptr : &targetPrev, song.voiceLead).lead;
    }
    const std::size_t spanCount = pat.spans.size();
    for (std::size_t si = 0; si < spanCount; ++si) {
        auto& sp = pat.spans[si];
        const double toWeight =
            it.bridge && !targetLead.empty()
                ? (spanCount <= 1 ? 0.75 : 0.35 + 0.65 * static_cast<double>(si) / static_cast<double>(spanCount - 1))
                : 0.0;
        const auto v = voiceChord(sp.chord, lead.empty() ? nullptr : &lead, song.voiceLead,
                                  toWeight > 0.0 ? &targetLead : nullptr, toWeight);
        sp.voicing = v.notes;
        lead = v.lead;
        sp.bass = bassPitch(sp.chord.bass >= 0 ? sp.chord.bass : sp.chord.root);
        sp.analysis = analyze(sp.chord, it.key);
        if (it.bridge) {
            sp.toAnalysis = analyze(sp.chord, it.toKey);
            sp.pivot = isPivot(sp.chord, it.key, it.toKey);
        } else {
            sp.toAnalysis = sp.analysis;
        }
        sp.tension = tension(sp.chord, sp.analysis);
    }

    const auto& parts = partsOverride != nullptr ? *partsOverride : song.parts;
    const std::string key = itemKey(song, item);

    std::array<std::vector<Pin>, kRoleCount> pinsByRole;
    std::array<std::vector<std::uint32_t>, kRoleCount> barOverrides;
    for (int r = 0; r < kRoleCount; ++r)
        barOverrides[static_cast<std::size_t>(r)].assign(static_cast<std::size_t>(it.bars), 0u);
    if (full && partsOverride == nullptr) {
        for (const auto& pin : song.pins)
            if (pin.item == item)
                pinsByRole[static_cast<std::size_t>(pin.role)].push_back(pin);
        for (const auto& bs : song.barSeeds)
            if (bs.item == item && bs.bar >= 0 && bs.bar < it.bars)
                barOverrides[static_cast<std::size_t>(bs.role)][static_cast<std::size_t>(bs.bar)] = bs.seed;
    }

    // Song DNA: if this section derives its Melody motif from Section A, extract Section A's DNA once.
    MotifDNA motifDna;
    const bool useDna = !item.isBridge() && item.index > 0 && item.index < static_cast<int>(song.sections.size()) &&
                        song.sections[static_cast<std::size_t>(item.index)].deriveFromA && partsOverride == nullptr;
    if (useDna)
        motifDna = extractMotifDNA(song);

    // Energy scales density around its neutral 0.55; within 0.02 of neutral it changes nothing.
    const float energyDelta = std::abs(song.energy - 0.55f) > 0.02f ? (song.energy - 0.55f) : 0.0f;

    // Generate LOCKED parts first (as rhythmic/harmonic anchors), then UNLOCKED parts in musical order
    // (Bass -> Chords -> Melody -> Arp) so unlocked layers interlock naturally around locked layers!
    ActivityMap activity(total);
    std::vector<Role> genOrder;
    constexpr std::array<Role, 4> kAnchorOrder{Role::bass, Role::chords, Role::melody, Role::arp};
    for (const Role role : kAnchorOrder)
        if (parts[static_cast<std::size_t>(role)].locked)
            genOrder.push_back(role);
    for (const Role role : kAnchorOrder)
        if (!parts[static_cast<std::size_t>(role)].locked)
            genOrder.push_back(role);

    for (const Role role : genOrder) {
        auto ps = parts[static_cast<std::size_t>(role)];
        if (styleIsOff(role, ps.style))
            continue;
        if (energyDelta != 0.0f)
            ps.density = std::clamp(ps.density + energyDelta * 0.38f, 0.08f, 1.0f);
        const std::size_t beforeCount = pat.notes.size();
        const std::uint32_t h = fnv1a(key + std::string(kRoleKeys[static_cast<std::size_t>(role)]));
        Rng rr{h ^ (ps.seedR * 7919u)};
        Rng rp{(h * 3u) ^ (ps.seedP * 104729u)};
        Ctx x{it,
              pat.spans,
              ps,
              pat.notes,
              activity,
              pinsByRole[static_cast<std::size_t>(role)],
              barOverrides[static_cast<std::size_t>(role)],
              h,
              rr,
              rp,
              song.modalBrightness,
              song.energy,
              song.hocketArp,
              song.contraryMotion,
              (useDna && role == Role::melody && motifDna.valid()) ? &motifDna : nullptr};
        switch (role) {
        case Role::chords:
            genChords(x);
            break;
        case Role::bass:
            genBass(x);
            if (song.kickMode != KickMode::off && !it.bridge)
                applyKickPocket(pat.notes, pat.spans, song.kickMode, song.kickMask, ps.reg, total);
            break;
        case Role::melody:
            genMelody(x);
            break;
        case Role::arp:
            genArp(x);
            break;
        default:
            break;
        }
        // Apply pins for this role right away so downstream unlocked roles also see the pinned notes!
        if (!pinsByRole[static_cast<std::size_t>(role)].empty()) {
            for (const auto& pin : pinsByRole[static_cast<std::size_t>(role)]) {
                std::erase_if(pat.notes, [&](const Note& n) {
                    return n.role == pin.role && n.start < pin.start + pin.dur && n.start + n.dur > pin.start;
                });
                pat.notes.push_back({pin.start, pin.dur, pin.pitch, 0.9f, pin.role, kNotePinned,
                                     spanIndexAt(pat.spans, pin.start + 0.01f)});
            }
        }
        if (energyDelta != 0.0f) {
            const float velMul = 1.0f + energyDelta * 0.28f;
            for (std::size_t idx = beforeCount; idx < pat.notes.size(); ++idx)
                pat.notes[idx].velocity = std::clamp(pat.notes[idx].velocity * velMul, 0.18f, 1.0f);
        }
        for (std::size_t idx = beforeCount; idx < pat.notes.size(); ++idx)
            activity.record(pat.notes[idx]);
    }

    const int melReg = parts[static_cast<std::size_t>(Role::melody)].reg;
    if (it.bridge)
        applyBridgeChoreography(pat.notes, pat.spans, it, melReg, total);

    pat.cells = routeCells(it);
    const bool hasSlamCells = !pat.cells.empty();
    if (full) {
        const auto& userCells = itemStutter(song, item);
        for (const auto& [step, cell] : userCells)
            pat.cells[step] = cell;
    }
    applyGroove(pat.notes, pat.cells, pat.spans, song.grooveMask, hasSlamCells, melReg, total);
    if (song.hocketArp)
        applyHocketArp(pat.notes, pat.spans, total);
    applyFeel(pat.notes, song.humanize, fnv1a(key) ^ song.harmonySeed, total);

    std::erase_if(pat.notes, [](const Note& n) { return n.pitch < 0 || n.pitch > 127 || !(n.dur > 0.0f); });
    std::stable_sort(pat.notes.begin(), pat.notes.end(),
                     [](const Note& a, const Note& b) { return a.start < b.start; });

    // Final overlap sanitizer: guarantees monophonic roles (Melody, Bass) never overlap themselves and polyphonic
    // roles (Chords, Arp) never strike a pitch that is still sounding — even under Humanize, Swing, Fills & Builds.
    {
        std::vector<Note> clean;
        clean.reserve(pat.notes.size());
        std::array<int, kRoleCount> lastMono{-1, -1, -1, -1};
        std::array<std::array<int, 128>, kRoleCount> lastPitch{};
        for (auto& arr : lastPitch)
            arr.fill(-1);

        for (auto n : pat.notes) {
            const auto r = static_cast<std::size_t>(n.role);
            const auto p = static_cast<std::size_t>(std::clamp(n.pitch, 0, 127));
            if (n.role == Role::melody || n.role == Role::bass) {
                const int prevIdx = lastMono[r];
                if (prevIdx >= 0) {
                    auto& prev = clean[static_cast<std::size_t>(prevIdx)];
                    if (n.start - prev.start < 0.08f)
                        continue; // drop near-simultaneous duplicate onset on mono line
                    if (prev.start + prev.dur > n.start - 0.01f)
                        prev.dur = std::max(0.05f, n.start - prev.start - 0.02f);
                }
                lastMono[r] = static_cast<int>(clean.size());
                clean.push_back(n);
            } else {
                const int prevIdx = lastPitch[r][p];
                if (prevIdx >= 0) {
                    auto& prev = clean[static_cast<std::size_t>(prevIdx)];
                    if (n.start - prev.start < 0.06f) {
                        prev.velocity = std::max(prev.velocity, n.velocity);
                        prev.dur = std::max(prev.dur, n.dur);
                        continue;
                    }
                    if (prev.start + prev.dur > n.start - 0.01f)
                        prev.dur = std::max(0.05f, n.start - prev.start - 0.02f);
                }
                lastPitch[r][p] = static_cast<int>(clean.size());
                clean.push_back(n);
            }
        }
        std::erase_if(clean, [](const Note& n) { return n.dur < 0.04f; });
        pat.notes = std::move(clean);
    }
    return pat;
}

float scorePartCandidate(const Pattern& candidate, Role role, const Pattern* previous) {
    std::vector<const Note*> notes;
    for (const auto& n : candidate.notes)
        if (n.role == role)
            notes.push_back(&n);
    if (notes.empty())
        return -10.0f;

    float score = 0.0f;
    // 1. Freshness compared to previous pattern (prevents stagnant "nothing changed" mutations).
    if (previous != nullptr) {
        std::vector<const Note*> prevNotes;
        for (const auto& n : previous->notes)
            if (n.role == role)
                prevNotes.push_back(&n);
        int matches = 0;
        for (const auto* n : notes) {
            for (const auto* p : prevNotes) {
                if (std::abs(n->start - p->start) < 0.25f && n->pitch == p->pitch) {
                    ++matches;
                    break;
                }
            }
        }
        const float similarity =
            static_cast<float>(matches) / static_cast<float>(std::max<std::size_t>(1, notes.size()));
        if (similarity > 0.85f)
            score -= 6.0f;
        else if (similarity < 0.65f)
            score += 2.0f;
    }

    // 2. Melodic contour & harmonic alignment
    if (role == Role::melody) {
        int stepwise = 0;
        int leaps = 0;
        int repeats = 0;
        int maxRun = 1;
        int run = 1;
        int strongChordHits = 0;
        int strongTotal = 0;
        for (std::size_t i = 0; i < notes.size(); ++i) {
            const auto* n = notes[i];
            if (i > 0) {
                const int diff = std::abs(n->pitch - notes[i - 1]->pitch);
                if (diff == 0) {
                    ++repeats;
                    ++run;
                    maxRun = std::max(maxRun, run);
                } else {
                    run = 1;
                    if (diff <= 3)
                        ++stepwise;
                    else if (diff <= 7)
                        ++leaps;
                    else
                        score -= 1.2f; // awkward giant jump
                }
            }
            const int st = static_cast<int>(std::lround(n->start));
            if (st % 8 == 0 || n->dur >= 3.0f) {
                ++strongTotal;
                const int si = candidate.spanAt(n->start + 0.01f);
                if (si >= 0 && static_cast<std::size_t>(si) < candidate.spans.size()) {
                    const auto ct = chordPcs(candidate.spans[static_cast<std::size_t>(si)].chord);
                    if (contains(ct, n->pitch))
                        ++strongChordHits;
                }
            }
        }
        const float transitions = static_cast<float>(std::max<std::size_t>(1, notes.size() - 1));
        const float stepRatio = static_cast<float>(stepwise) / transitions;
        const float leapRatio = static_cast<float>(leaps) / transitions;
        // Sweet spot: ~60% stepwise, ~20-30% tasteful leaps, avoid monotonic pitch ruts.
        score += 4.0f - std::abs(stepRatio - 0.62f) * 5.0f;
        score += 2.0f - std::abs(leapRatio - 0.24f) * 4.0f;
        if (maxRun >= 4)
            score -= 3.5f;
        if (repeats > static_cast<int>(notes.size()) / 2)
            score -= 2.5f;
        if (strongTotal > 0)
            score += 3.0f * (static_cast<float>(strongChordHits) / static_cast<float>(strongTotal));
    }

    // 3. Rhythmic interlocking: reward notes sitting in open pockets rather than slamming on top of other parts.
    int collisions = 0;
    for (const auto* n : notes) {
        for (const auto& o : candidate.notes) {
            if (o.role == role || o.role == Role::chords)
                continue;
            if (std::abs(o.start - n->start) < 0.15f) {
                ++collisions;
                if (mod12(o.pitch - n->pitch) == 1 || mod12(n->pitch - o.pitch) == 1)
                    score -= 2.5f; // minor-2nd clash!
            }
        }
    }
    const float colRatio = static_cast<float>(collisions) / static_cast<float>(notes.size());
    if (role == Role::arp || role == Role::melody)
        score += (1.0f - std::min(1.0f, colRatio)) * 2.5f;

    return score;
}

int moodModeIndex(Mode mode, float brightness) noexcept {
    if (std::abs(brightness - 0.5f) <= 0.04f)
        return -1; // the key's own scale
    if (mode == Mode::minor) {
        if (brightness < 0.24f)
            return 0; // Phrygian
        if (brightness < 0.58f)
            return 1; // Aeolian
        if (brightness < 0.84f)
            return 2; // Dorian
        return 3;     // Mixolydian lift
    }
    if (brightness < 0.22f)
        return 2; // Dorian shadow
    if (brightness < 0.44f)
        return 3; // Mixolydian warm
    if (brightness < 0.76f)
        return 4; // Ionian
    return 5;     // Lydian shimmer
}

} // namespace lg
