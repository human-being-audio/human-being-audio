// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "fake_model.h"

#include "kd/telemetry.h"
#include "kd/ui/engine_laws.h"

#include <hba/core/motion.h>
#include <hba/dsp/lane_math.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <sstream>
#include <system_error>

namespace kd::ui {

namespace {

std::uint64_t splitmix(std::uint64_t& state) {
    std::uint64_t z = (state += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}
float unit(std::uint64_t& state) { return static_cast<float>(splitmix(state) >> 40) / static_cast<float>(1ull << 24); }
float gauss(std::uint64_t& state) {
    const float u = std::max(unit(state), 1.0e-6f), v = unit(state);
    return std::sqrt(-2.0f * std::log(u)) * std::cos(2.0f * std::numbers::pi_v<float> * v);
}

struct FamilyPlan {
    int count;
    float x, y;          // where the family sits on the map
    float spread;        // how far it spreads
    float minS, maxS;    // its lengths, seconds
    float attack, decay; // the shape its peaks are drawn with (seconds, a share of the length)
    float noise;         // 0 tonal .. 1 noise
    const char* noun;    // "Kick" in "Kick 014"
    const char* folder;
};

// Six hundred sounds: the drums on the left, pitched sounds on the right, near families near each other.
constexpr std::array<FamilyPlan, kFamilyCount> kPlan{{
    {72, 0.16f, 0.62f, 0.075f, 0.25f, 0.9f, 0.002f, 0.35f, 0.15f, "Kick", "Drums/Kicks"},
    {64, 0.30f, 0.34f, 0.07f, 0.2f, 0.6f, 0.001f, 0.45f, 0.65f, "Snare", "Drums/Snares"},
    {30, 0.40f, 0.20f, 0.05f, 0.2f, 0.5f, 0.004f, 0.4f, 0.85f, "Clap", "Drums/Claps"},
    {80, 0.20f, 0.18f, 0.08f, 0.05f, 0.6f, 0.0005f, 0.3f, 0.95f, "Hat", "Drums/Hats"},
    {28, 0.30f, 0.72f, 0.05f, 0.3f, 1.0f, 0.002f, 0.55f, 0.25f, "Tom", "Drums/Toms"},
    {70, 0.46f, 0.50f, 0.085f, 0.1f, 0.8f, 0.001f, 0.35f, 0.55f, "Perc", "Percussion"},
    {48, 0.42f, 0.84f, 0.06f, 0.5f, 2.0f, 0.004f, 0.7f, 0.05f, "Bass", "Bass"},
    {60, 0.68f, 0.70f, 0.08f, 0.8f, 4.0f, 0.03f, 0.85f, 0.1f, "Synth", "Synths/Leads"},
    {24, 0.82f, 0.36f, 0.045f, 1.5f, 5.0f, 0.003f, 0.9f, 0.02f, "Piano", "Keys/Piano"},
    {16, 0.88f, 0.56f, 0.035f, 1.0f, 4.0f, 0.002f, 0.92f, 0.02f, "Harp", "Strings/Harp"},
    {28, 0.74f, 0.16f, 0.05f, 0.8f, 3.0f, 0.06f, 0.8f, 0.2f, "Wind", "Winds"},
    {36, 0.62f, 0.38f, 0.06f, 0.8f, 3.5f, 0.003f, 0.85f, 0.08f, "Guitar", "Guitar"},
    {44, 0.62f, 0.88f, 0.06f, 0.6f, 3.0f, 0.001f, 0.8f, 0.03f, "Mallet", "Pitched/Mallets"},
}};

// Each pad's role: the family its sounds come from.
constexpr std::array<int, kPadCount> kPadFamily{0, 1, 2, 3, 3, 4, 5, 6, 7};

std::string lower(std::string s) {
    for (auto& c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// A point's place along a Hilbert curve over the map: sounds that sit together sit together in "Map order".
std::uint32_t hilbert(float x, float y) {
    constexpr std::uint32_t n = 1024;
    auto px = static_cast<std::uint32_t>(std::clamp(x, 0.0f, 0.9999f) * n);
    auto py = static_cast<std::uint32_t>(std::clamp(y, 0.0f, 0.9999f) * n);
    std::uint32_t d = 0;
    for (std::uint32_t s = n / 2; s > 0; s /= 2) {
        const std::uint32_t rx = (px & s) > 0 ? 1 : 0, ry = (py & s) > 0 ? 1 : 0;
        d += s * s * ((3 * rx) ^ ry);
        if (ry == 0) {
            if (rx == 1) {
                px = n - 1 - px;
                py = n - 1 - py;
            }
            std::swap(px, py);
        }
    }
    return d;
}

Variation grooveFourFloor() {
    Variation v{};
    for (int s = 0; s < kSteps; s += 4)
        v[0][static_cast<std::size_t>(s)] = 112;
    v[1][4] = v[1][12] = 104;
    v[2][12] = 90;
    for (int s = 0; s < kSteps; s += 2)
        v[3][static_cast<std::size_t>(s)] = s % 4 == 0 ? 70 : 96;
    v[4][14] = 88;
    v[6][3] = 64;
    v[6][11] = 72;
    return v;
}
Variation grooveTwoStep() {
    Variation v{};
    v[0][0] = 120;
    v[0][10] = 100;
    v[1][4] = v[1][12] = 110;
    for (const int s : {2, 6, 7, 10, 14})
        v[3][static_cast<std::size_t>(s)] = 84;
    v[4][15] = 70;
    v[6][9] = 76;
    return v;
}
Variation grooveHalfTime() {
    Variation v{};
    v[0][0] = 118;
    v[0][7] = 92;
    v[1][8] = 112;
    for (int s = 0; s < kSteps; s += 2)
        v[3][static_cast<std::size_t>(s)] = 80;
    v[5][14] = 90;
    v[5][15] = 70;
    v[7][0] = 100;
    return v;
}
Variation grooveBroken() {
    Variation v{};
    for (const int s : {0, 3, 6, 10})
        v[0][static_cast<std::size_t>(s)] = 108;
    v[1][4] = v[1][12] = 104;
    v[2][13] = 80;
    for (int s = 1; s < kSteps; s += 2)
        v[3][static_cast<std::size_t>(s)] = 76;
    v[6][2] = v[6][9] = 70;
    v[8][0] = 96;
    return v;
}

} // namespace

FakeModel::FakeModel() {
    mpe = [this] { return mpeOn_; };
    setMpe = [this](bool on) { mpeOn_ = on; };
    buildLibrary();
    maps_ = {{"studio", "Studio", {"Samples/Drums", "Samples/One shots"}, 600, true},
             {"field", "Field Recordings", {"Field"}, 600, false},
             {"tape", "Tape Hits", {"Tape Hits", "Archive/Tape"}, 600, false}};
    grooves_ = {{"Four on the floor", grooveFourFloor()},
                {"Two step", grooveTwoStep()},
                {"Half time", grooveHalfTime()},
                {"Broken", grooveBroken()}};
    pattern_.variations[0] = grooveFourFloor();
    pattern_.variations[1] = grooveBroken();
    fillKit(1);
    for (int p = 0; p < kPadCount; ++p) { // the first kit's models are made already
        analysed_[static_cast<std::size_t>(p)] = pads_[static_cast<std::size_t>(p)].sound;
        analysisStarted_[static_cast<std::size_t>(p)] = -1.0e9;
    }
    refilter();
    refreshVisuals();
}

void FakeModel::buildLibrary() {
    std::uint64_t rng = 0x5eedf00dull;
    const auto revision = map_.revision;
    map_ = {};
    map_.revision = revision + 1;
    map_.name = "Studio";
    sounds_.clear();
    for (int f = 0; f < kFamilyCount; ++f) {
        const auto& plan = kPlan[static_cast<std::size_t>(f)];
        // Each family in a few clumps, as a real library falls into kinds.
        std::array<std::pair<float, float>, 3> clumps{};
        for (auto& c : clumps)
            c = {plan.x + gauss(rng) * plan.spread * 0.6f, plan.y + gauss(rng) * plan.spread * 0.6f};
        for (int i = 0; i < plan.count; ++i) {
            const auto& c = clumps[static_cast<std::size_t>(splitmix(rng) % clumps.size())];
            MapSound s;
            s.x = std::clamp(c.first + gauss(rng) * plan.spread * 0.55f, 0.02f, 0.98f);
            s.y = std::clamp(c.second + gauss(rng) * plan.spread * 0.55f, 0.02f, 0.98f);
            s.family = static_cast<std::uint8_t>(f);
            s.seconds = plan.minS + (plan.maxS - plan.minS) * unit(rng) * unit(rng);
            char name[48];
            std::snprintf(name, sizeof name, "%s %03d", plan.noun, i + 1);
            s.name = name;
            s.folder = plan.folder;
            if (f == 3) { // the hats: closed ones short, open ones long
                const bool open = s.seconds > 0.25f;
                s.name = std::string(open ? "Open Hat " : "Closed Hat ") + std::string(name + 4);
                s.folder = std::string(plan.folder) + (open ? "/Open" : "/Closed");
            }
            map_.sounds.push_back(std::move(s));
            Sound extra;
            for (auto& v : extra.features)
                v = unit(rng);
            extra.seed = static_cast<std::uint32_t>(splitmix(rng));
            extra.attack = plan.attack * (0.5f + unit(rng));
            extra.decay = std::clamp(plan.decay * (0.6f + 0.8f * unit(rng)), 0.08f, 0.98f);
            extra.body = unit(rng);
            extra.noise = std::clamp(plan.noise + gauss(rng) * 0.1f, 0.0f, 1.0f);
            sounds_.push_back(extra);
        }
    }
    starred_.assign(map_.sounds.size(), 0);
    for (const SoundId s : {3u, 17u, 90u, 150u, 233u, 402u, 511u})
        if (s < starred_.size())
            starred_[s] = 1;
    starredCount_ = static_cast<int>(std::count(starred_.begin(), starred_.end(), 1));
}

void FakeModel::refilter() {
    const auto n = map_.sounds.size();
    shown_.assign(n, 0);
    counts_ = {};
    std::vector<std::string> words;
    {
        std::istringstream in(lower(browse_.query));
        for (std::string w; in >> w;)
            words.push_back(w);
    }
    results_.clear();
    for (std::size_t i = 0; i < n; ++i) {
        const auto& s = map_.sounds[i];
        if (browse_.starredOnly && starred_[i] == 0)
            continue;
        const std::string hay =
            lower(s.name + " " + s.folder + " " + std::string(kFamilyNames[static_cast<std::size_t>(s.family)]));
        const bool match = std::all_of(words.begin(), words.end(),
                                       [&](const std::string& w) { return hay.find(w) != std::string::npos; });
        if (!match)
            continue;
        ++counts_[s.family];
        if ((browse_.families & familyBit(s.family)) == 0)
            continue;
        shown_[i] = 1;
        results_.push_back(static_cast<SoundId>(i));
    }
    const auto& sounds = map_.sounds;
    switch (browse_.sort) {
    case SortBy::map:
        std::stable_sort(results_.begin(), results_.end(), [&](SoundId a, SoundId b) {
            return hilbert(sounds[a].x, sounds[a].y) < hilbert(sounds[b].x, sounds[b].y);
        });
        break;
    case SortBy::name:
        std::stable_sort(results_.begin(), results_.end(),
                         [&](SoundId a, SoundId b) { return sounds[a].name < sounds[b].name; });
        break;
    case SortBy::family:
        std::stable_sort(results_.begin(), results_.end(), [&](SoundId a, SoundId b) {
            return sounds[a].family != sounds[b].family ? sounds[a].family < sounds[b].family
                                                        : sounds[a].name < sounds[b].name;
        });
        break;
    case SortBy::length:
        std::stable_sort(results_.begin(), results_.end(),
                         [&](SoundId a, SoundId b) { return sounds[a].seconds < sounds[b].seconds; });
        break;
    }
}

void FakeModel::setBrowse(const BrowseState& state) {
    if (state == browse_)
        return;
    browse_ = state;
    refilter();
}

void FakeModel::star(SoundId sound, bool on) {
    if (sound >= starred_.size())
        return;
    starred_[sound] = on ? 1 : 0;
    starredCount_ = static_cast<int>(std::count(starred_.begin(), starred_.end(), 1));
    if (browse_.starredOnly)
        refilter();
}

void FakeModel::pin(SoundId sound, bool play) {
    if (sound >= map_.sounds.size())
        return;
    if (pinned_ != sound) {
        history_.resize(std::min(history_.size(), historyAt_ + 1));
        history_.push_back(sound);
        historyAt_ = history_.size() - 1;
        pinned_ = sound;
    }
    if (play)
        listen(sound);
}

bool FakeModel::stepPinned(int delta) {
    const auto at = static_cast<long>(historyAt_) + delta;
    if (history_.empty() || at < 0 || at >= static_cast<long>(history_.size()))
        return false;
    historyAt_ = static_cast<std::size_t>(at);
    pinned_ = history_[historyAt_];
    listen(pinned_);
    return true;
}

double FakeModel::distance(SoundId a, SoundId b, Match match) const {
    const auto& sa = map_.sounds[a];
    const auto& sb = map_.sounds[b];
    const auto& fa = sounds_[a].features;
    const auto& fb = sounds_[b].features;
    const double dx = sa.x - sb.x, dy = sa.y - sb.y, place = std::sqrt(dx * dx + dy * dy);
    const auto f = [&](std::size_t i) { return static_cast<double>(std::abs(fa[i] - fb[i])); };
    switch (match) {
    case Match::attack:
        return place * 0.6 + 0.12 * f(0) + 0.05 * std::abs(std::log(sounds_[a].attack / sounds_[b].attack));
    case Match::body:
        return place * 0.6 + 0.12 * f(1) + 0.1 * std::abs(sounds_[a].body - sounds_[b].body);
    case Match::tail:
        return place * 0.5 + 0.1 * f(2) + 0.08 * std::abs(std::log(sa.seconds / sb.seconds));
    case Match::variety:
        return place * 0.4 + 0.2 * f(3) + (sa.family == sb.family ? 0.0 : 0.3);
    case Match::instrument:
        return place + (sa.family == sb.family ? 0.0 : 1.0) + 0.05 * f(4);
    case Match::overall:
    default:
        return place + 0.04 * (f(0) + f(1) + f(2));
    }
}

std::vector<Neighbour> FakeModel::nearby() const {
    std::vector<Neighbour> out;
    if (pinned_ >= map_.sounds.size())
        return out;
    for (std::size_t i = 0; i < map_.sounds.size(); ++i)
        if (shown_[i] != 0 && static_cast<SoundId>(i) != pinned_)
            out.push_back({static_cast<SoundId>(i),
                           static_cast<float>(distance(pinned_, static_cast<SoundId>(i), browse_.match))});
    const std::size_t keep = std::min<std::size_t>(24, out.size());
    std::partial_sort(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(keep), out.end(),
                      [](const Neighbour& a, const Neighbour& b) { return a.distance < b.distance; });
    out.resize(keep);
    return out;
}

void FakeModel::listen(SoundId sound) {
    if (sound >= map_.sounds.size())
        return;
    listening_ = sound;
    listenedAt_ = now_;
}

// A sound's peaks as its family would draw them: a strike that falls away, noise or a tone, with its own wobble.
Peaks FakeModel::soundPeaks(SoundId sound) const {
    if (sound >= map_.sounds.size())
        return {};
    if (const auto it = peaks_.find(sound); it != peaks_.end())
        return it->second;
    const auto& s = map_.sounds[sound];
    const auto& x = sounds_[sound];
    constexpr int kBins = 256;
    Peaks p;
    p.seconds = s.seconds;
    p.minMax.resize(2 * kBins);
    std::uint64_t rng = x.seed;
    const float tau = std::max(0.01f, x.decay * s.seconds * 0.4f);
    for (int i = 0; i < kBins; ++i) {
        const float t = s.seconds * static_cast<float>(i) / static_cast<float>(kBins);
        const float rise = x.attack > 0.0f ? std::min(1.0f, t / x.attack) : 1.0f;
        float env = rise * std::exp(-t / tau);
        if (s.family == 1 || s.family == 2) // a snare's or a clap's second burst
            env += 0.35f * std::exp(-std::abs(t - s.seconds * 0.04f) / (tau * 0.3f));
        if (s.family == 10 || s.family == 7) // winds and pads swell
            env = std::min(1.0f, t / std::max(0.05f, s.seconds * 0.2f)) * std::exp(-t / (s.seconds * 1.2f));
        const float jitter = x.noise * (0.55f + 0.45f * unit(rng)) + (1.0f - x.noise) * 0.92f;
        const float lift = (1.0f - x.noise) * 0.08f * std::sin(static_cast<float>(i) * 0.21f + x.body * 6.0f);
        const float a = std::clamp(env * jitter, 0.0f, 1.0f);
        p.minMax[static_cast<std::size_t>(2 * i)] = -a * (0.82f + 0.18f * unit(rng)) + lift;
        p.minMax[static_cast<std::size_t>(2 * i + 1)] = a * (0.82f + 0.18f * unit(rng)) + lift;
    }
    peaks_[sound] = p;
    return p;
}

PadSound FakeModel::padFrom(SoundId sound) const {
    PadSound p;
    if (sound >= map_.sounds.size())
        return p;
    const auto& s = map_.sounds[sound];
    p.sound = sound;
    p.name = s.name;
    p.family = s.family;
    p.seconds = s.seconds;
    p.frames = static_cast<double>(s.seconds) * 48000.0;
    return p;
}

SoundId FakeModel::pickNear(int family, SoundId around, std::uint32_t& seed) const {
    std::vector<std::pair<double, SoundId>> pool;
    for (std::size_t i = 0; i < map_.sounds.size(); ++i) {
        if (map_.sounds[i].family != family || static_cast<SoundId>(i) == around)
            continue;
        const double d = around < map_.sounds.size() ? distance(around, static_cast<SoundId>(i), Match::overall) : 0.0;
        pool.emplace_back(d, static_cast<SoundId>(i));
    }
    if (pool.empty())
        return around;
    std::sort(pool.begin(), pool.end());
    std::uint64_t rng = seed;
    seed = static_cast<std::uint32_t>(splitmix(rng));
    const std::size_t span = around < map_.sounds.size() ? std::min<std::size_t>(8, pool.size()) : pool.size();
    return pool[static_cast<std::size_t>(splitmix(rng) % span)].second;
}

void FakeModel::fillKit(std::uint32_t seed) {
    if (map_.sounds.empty())
        return;
    for (int p = 0; p < kPadCount; ++p) {
        auto& pad = pads_[static_cast<std::size_t>(p)];
        if (pad.locked)
            continue;
        SoundId pick = pickNear(kPadFamily[static_cast<std::size_t>(p)], kNoSound, seed);
        if (p == 3 || p == 4) { // closed and open hats by length
            for (int tries = 0; tries < 40; ++tries) {
                const float s = map_.sounds[pick].seconds;
                if ((p == 3 && s <= 0.25f) || (p == 4 && s > 0.25f))
                    break;
                pick = pickNear(3, kNoSound, seed);
            }
        }
        const bool locked = pad.locked;
        pad = padFrom(pick);
        pad.locked = locked;
    }
}

bool FakeModel::assign(int pad, SoundId sound) {
    auto& p = pads_[static_cast<std::size_t>(pad)];
    if (p.locked || sound >= map_.sounds.size())
        return false;
    p = padFrom(sound);
    return true;
}

void FakeModel::clearPad(int pad) {
    auto& p = pads_[static_cast<std::size_t>(pad)];
    if (!p.locked)
        p = {};
}

void FakeModel::swapPads(int a, int b) {
    std::swap(pads_[static_cast<std::size_t>(a)], pads_[static_cast<std::size_t>(b)]);
    for (int f = 0; f < kPadFieldCount; ++f) {
        const auto pa = padParam(a, static_cast<PadField>(f)), pb = padParam(b, static_cast<PadField>(f));
        const float va = params_[pa];
        params_.set(pa, params_[pb]);
        params_.set(pb, va);
    }
    for (auto& variation : pattern_.variations)
        std::swap(variation[static_cast<std::size_t>(a)], variation[static_cast<std::size_t>(b)]);
}

void FakeModel::pastePad(int pad) {
    auto& p = pads_[static_cast<std::size_t>(pad)];
    if (p.locked || clipboard_.empty())
        return;
    p = clipboard_;
    p.locked = false;
}

void FakeModel::newKit() {
    std::uint32_t seed = ++rolls_ * 2654435761u;
    for (int p = 0; p < kPadCount; ++p) {
        auto& pad = pads_[static_cast<std::size_t>(p)];
        if (pad.locked)
            continue;
        const SoundId pick = pickNear(kPadFamily[static_cast<std::size_t>(p)], pad.sound, seed);
        pad = padFrom(pick);
    }
}

// A render takes a moment, as the offline print does.
void FakeModel::renderExport(ExportKind kind) {
    const auto k = static_cast<std::size_t>(kind);
    exports_[k] = ExportState::working;
    exportDue_[k] = now_ + 0.3;
}

void FakeModel::rollPad(int pad) {
    auto& p = pads_[static_cast<std::size_t>(pad)];
    if (p.locked)
        return;
    std::uint32_t seed = ++rolls_ * 2246822519u;
    p = padFrom(pickNear(kPadFamily[static_cast<std::size_t>(pad)], p.sound, seed));
}

void FakeModel::strike(int pad, float velocity) {
    const auto i = static_cast<std::size_t>(pad);
    if (pads_[i].empty())
        return;
    velocity_[i] = std::clamp(velocity, 0.0f, 1.0f);
    held_[i] = true;
    visuals_.padLevel[i] = velocity_[i];
    visuals_.padPosition[i] = static_cast<float>(playedRegion(pad).start);
}

void FakeModel::release(int pad) { held_[static_cast<std::size_t>(pad)] = false; }

void FakeModel::setPlaying(bool playing) {
    if (playing && !playing_)
        ppq_ = 0.0;
    playing_ = playing;
    free_ = playing && !hostRunning_;
    if (!playing)
        visuals_.step = -1;
}

void FakeModel::refreshVisuals() {
    constexpr double dt = 1.0 / 60.0;
    now_ += dt;
    followScan();
    auto& v = visuals_;
    const bool host = params_.on(ParamId::followHost);
    v.bpm = host ? 120.0 : static_cast<double>(params_[ParamId::tempo]);
    const bool following = host && hostPresent_;
    const bool run = playing_ && (!following || hostRunning_ || free_);
    v.armed = playing_;
    v.playing = run;
    v.withHost = run && following && hostRunning_;
    v.hostPlaying = hostRunning_;
    if (!run)
        v.step = -1;
    if (run) {
        const double before = ppq_;
        ppq_ += dt * v.bpm / 60.0;
        const int stepBefore = static_cast<int>(std::floor(before * 4.0));
        const int stepNow = static_cast<int>(std::floor(ppq_ * 4.0));
        const int bar = stepNow / kSteps;
        int variation = 0;
        switch (pattern_.chain) {
        case Chain::a:
            variation = 0;
            break;
        case Chain::b:
            variation = 1;
            break;
        case Chain::ab:
            variation = bar % 2;
            break;
        case Chain::aaab:
            variation = bar % 4 == 3 ? 1 : 0;
            break;
        }
        v.variation = variation;
        v.step = stepNow % kSteps;
        if (stepNow != stepBefore || before == 0.0)
            for (int p = 0; p < kPadCount; ++p) {
                const auto vel = pattern_.variations[static_cast<std::size_t>(variation)][static_cast<std::size_t>(p)]
                                                    [static_cast<std::size_t>(v.step)];
                if (vel > 0) {
                    strike(p, static_cast<float>(vel) / 127.0f);
                    held_[static_cast<std::size_t>(p)] = false;
                }
            }
    }
    v.ppq = ppq_;

    // Each pad's play head and level, as its region plays at its speed.
    const Params played = playedParams();
    for (int p = 0; p < kPadCount; ++p) {
        const auto i = static_cast<std::size_t>(p);
        if (v.padPosition[i] < 0.0f && v.padLevel[i] < 0.002f) {
            v.padLevel[i] = 0.0f;
            continue;
        }
        const Region r = playedRegion(p);
        const auto& pad = pads_[i];
        const double speed = readSpeed(padEngine(played, p), padTune(played, p), padSpeed(played, p)).step;
        if (pad.empty()) // cleared while it played: as the engine, its voice stops
            v.padPosition[i] = -1.0f;
        if (v.padPosition[i] >= 0.0f && pad.seconds > 0.0) {
            double at = static_cast<double>(v.padPosition[i]) + dt * speed / pad.seconds;
            if (padMode(played, p) == PadMode::loop && held_[i] && at >= r.end)
                at = r.loop + std::fmod(at - r.loop, std::max(1.0e-3, r.end - r.loop));
            v.padPosition[i] = at >= r.end ? -1.0f : static_cast<float>(at);
        }
        const bool sustaining = held_[i] && padMode(played, p) != PadMode::oneShot;
        if (!sustaining)
            v.padLevel[i] *= v.padPosition[i] >= 0.0f ? 0.94f : 0.8f;
    }
    if (listening_ != kNoSound && now_ - listenedAt_ > map_.sounds[listening_].seconds + 0.15)
        listening_ = kNoSound;
    for (std::size_t k = 0; k < exports_.size(); ++k)
        if (exports_[k] == ExportState::working && now_ >= exportDue_[k])
            exports_[k] = ExportState::ready;
    followAnalysis();

    // The modulators and the matrix, as the engine runs them.
    ModSourceValues sources = restingSources(params_);
    float strongest = 0.0f;
    for (int p = 0; p < kPadCount; ++p)
        strongest = std::max(strongest, v.padLevel[static_cast<std::size_t>(p)]);
    v.sounding = run || strongest > 0.01f;
    hba::dsp::LaneClock clock;
    clock.hostPpq = ppq_;
    clock.notePpq = ppq_;
    clock.freeSec = now_;
    clock.noteSec = now_;
    const auto live = hba::core::runModulators<MotionTraits>(params_, routes_, curves_, clock, sources);
    sources[static_cast<std::size_t>(ModSource::env)] = strongest;
    sources[static_cast<std::size_t>(ModSource::vel)] = *std::max_element(velocity_.begin(), velocity_.end());
    const Params moved = Kit::rest(params_, routes_, sources);
    for (int id = 0; id < kParamCount; ++id)
        v.played[static_cast<std::size_t>(id)] = moved[static_cast<ParamId>(id)];
    for (int s = 0; s < kModSourceCount; ++s)
        v.source[static_cast<std::size_t>(s)] = static_cast<float>(sources[static_cast<std::size_t>(s)]);
    for (int m = 0; m < kModCount; ++m) {
        const auto i = static_cast<std::size_t>(m);
        const auto time = hba::core::modTime<MotionTraits>(params_, m);
        const bool free = time.mode == hba::dsp::LaneMode::freeRun || time.mode == hba::dsp::LaneMode::freeRetrig;
        v.modTime[i] = time;
        v.modClock[i] = free ? now_ : ppq_;
        v.modPhase[i] = static_cast<float>(free ? hba::dsp::lanePhaseHz(now_, time.hz, time.phaseDeg)
                                                : hba::dsp::lanePhase(ppq_, time.quarters, time.phaseDeg));
        v.modSend[i] = live[i].on ? static_cast<float>(sources[static_cast<std::size_t>(modulatorSource(m))]) : 0.0f;
    }
    const float peak = strongest * 0.9f;
    v.peakDbLeft = v.peakDbRight = peak > 1.0e-4f ? 20.0f * std::log10(peak) : -100.0f;
}

// The factory's kits are recipes (each pad's family, filled from the open map), the player's are saved kits that
// name their sounds: Old Laptop's last three are not in this map.
constexpr int kRecipes = 5;
constexpr std::array<SoundId, kPadCount> kBasement{12, 47, 88, 131, 140, 205, 266, 301, 377};
constexpr std::array<SoundId, kPadCount> kOldLaptop{19, 52, 93, 127, 152, 218, kNoSound, kNoSound, kNoSound};

std::vector<PresetInfo> FakeModel::presets() const {
    std::vector<PresetInfo> list;
    for (const auto* name : {"Init", "Dusty Boom", "Glass Garage", "Night Bus", "Tin Room"})
        list.push_back({name, "Kits", "", "Recipe"});
    list.push_back({"Basement Take", "Saved"});
    list.push_back({"Old Laptop", "Saved", "", "3 missing", true});
    return list;
}

void FakeModel::loadPreset(int index) {
    const auto list = presets();
    preset_ = std::clamp(index, 0, static_cast<int>(list.size()) - 1);
    name_ = list[static_cast<std::size_t>(preset_)].name;
    for (const auto& s : kParams)
        if (presetCarries(s.id))
            params_[s.id] = s.def;
    routes_ = defaultRoutes();
    pattern_.variations[0] = grooves_[static_cast<std::size_t>(preset_) % grooves_.size()].steps;
    if (preset_ < kRecipes) { // a recipe fills what the player has not locked
        fillKit(static_cast<std::uint32_t>(preset_) * 7919u + 1u);
        return;
    }
    const auto& sounds = preset_ == kRecipes ? kBasement : kOldLaptop;
    std::vector<int> empty;
    for (int p = 0; p < kPadCount; ++p) {
        const SoundId s = sounds[static_cast<std::size_t>(p)];
        pads_[static_cast<std::size_t>(p)] = s == kNoSound ? PadSound{} : padFrom(s);
        if (s == kNoSound)
            empty.push_back(p + 1);
    }
    if (!empty.empty()) {
        std::string pads;
        for (std::size_t i = 0; i < empty.size(); ++i)
            pads += (i == 0 ? "" : i + 1 == empty.size() ? " and " : ", ") + std::to_string(empty[i]);
        scan_.notice = name_ + ": " + std::to_string(empty.size()) + " of its sounds are not in this map, so pads " +
                       pads + " are empty.";
    }
}

void FakeModel::stepPreset(int delta) {
    const int n = static_cast<int>(presets().size());
    loadPreset(((preset_ + delta) % n + n) % n);
}

// A first run: no map made yet, so no sounds and an empty kit.
void FakeModel::startEmpty() {
    maps_.clear();
    const auto revision = map_.revision;
    map_ = {};
    map_.revision = revision + 1;
    sounds_.clear();
    starred_.clear();
    starredCount_ = 0;
    history_.clear();
    historyAt_ = 0;
    pinned_ = listening_ = kNoSound;
    pads_ = {};
    analysed_.fill(kNoSound);
    refilter();
    refreshVisuals();
}

bool FakeModel::loadFile(const std::string& path) {
    if (path == "kit:offline") {
        map_.offlineRoots = {true};
        maps_[0].offline = 2;
        maps_[0].folders = {"[Offline] /Volumes/Studio/Drums", "[Offline] /Volumes/Studio/Hits"};
        pads_[0].unavailable = true;
        pads_[1].unavailable = true;
        scan_.notice = "Pads 1, 2 are silent. Folder offline. Reconnect /Volumes/Studio/Drums.";
        scan_.retry = true;
        return true;
    }
    if (path == "library:empty") {
        startEmpty();
        return true;
    }
    // The open map's data damaged on disk: found by Map Again, or as a project opens, which then shows no sounds.
    if (path == "map:damaged" || path == "project:damaged") {
        if (path == "project:damaged") {
            const auto maps = maps_;
            startEmpty();
            maps_ = maps;
        }
        scan_.notice = "Damaged local map data. Rebuild from the original folders.";
        scan_.rebuild = true;
        return true;
    }
    // A host whose transport the pattern follows; "host:waiting" is a session recalled armed while the host is stopped.
    if (path == "host:stopped" || path == "host:running" || path == "host:waiting") {
        hostPresent_ = true;
        hostRunning_ = path == "host:running";
        playing_ = path == "host:waiting";
        return true;
    }
    const auto list = presets();
    for (std::size_t i = 0; i < list.size(); ++i)
        if (path == "kit:" + list[i].name) {
            loadPreset(static_cast<int>(i));
            return true;
        }
    return false;
}

// "pad.3.sound", "pad.3.locked", "pinned", "listening", "results", "zoom", "pin.inView", "pattern.0.1.4" (variation,
// pad, step), "playing", "armed", "withHost", "starred", "families", "chain".
std::optional<float> FakeModel::value(const std::string& key) const {
    const auto number = [](std::string_view s) { return std::atoi(std::string(s).c_str()); };
    if (key == "pinned")
        return pinned_ == kNoSound ? -1.0f : static_cast<float>(pinned_);
    if (key == "listening")
        return listening_ == kNoSound ? -1.0f : static_cast<float>(listening_);
    if (key == "results")
        return static_cast<float>(results_.size());
    if (key == "zoom")
        return view_.zoom;
    if (key == "pin.inView") { // 1 when the pinned sound lies inside what the map shows
        if (pinned_ >= map_.sounds.size())
            return 0.0f;
        float x0 = 1.0f, y0 = 1.0f, x1 = 0.0f, y1 = 0.0f;
        for (const auto& s : map_.sounds) {
            x0 = std::min(x0, s.x);
            y0 = std::min(y0, s.y);
            x1 = std::max(x1, s.x);
            y1 = std::max(y1, s.y);
        }
        const auto& s = map_.sounds[pinned_];
        const float u = (s.x - x0) / (x1 - x0), v = (s.y - y0) / (y1 - y0), half = 0.5f / view_.zoom;
        return std::abs(u - view_.x) <= half && std::abs(v - view_.y) <= half ? 1.0f : 0.0f;
    }
    if (key == "playing")
        return visuals_.playing ? 1.0f : 0.0f;
    if (key == "armed")
        return playing_ ? 1.0f : 0.0f;
    if (key == "withHost")
        return visuals_.withHost ? 1.0f : 0.0f;
    if (key == "starred")
        return static_cast<float>(starredCount_);
    if (key == "families")
        return static_cast<float>(browse_.families);
    if (key == "starredOnly")
        return browse_.starredOnly ? 1.0f : 0.0f;
    if (key == "match")
        return static_cast<float>(browse_.match);
    if (key == "chain")
        return static_cast<float>(pattern_.chain);
    if (key == "maps")
        return static_cast<float>(maps_.size());
    if (key == "scanning") // how far the mapping under way has come, -1 when none is
        return scan_.scanning ? scan_.done : -1.0f;
    if (key == "notice")
        return scan_.notice.empty() ? 0.0f : 1.0f;
    if (key == "rebuild") // 1 when the notice offers it
        return scan_.rebuild ? 1.0f : 0.0f;
    if (key == "dragOut") // the pad last dragged out of the window, -1 for none
        return static_cast<float>(draggedOut_);
    if (key == "exportDragged") // the export last dragged out: 0 MIDI, 1 WAV, 2 the kit's folder; -1 for none
        return static_cast<float>(draggedExport_);
    for (const auto& [name, kind] :
         {std::pair{"export.midi", ExportKind::midi}, std::pair{"export.wav", ExportKind::wav},
          std::pair{"export.kit", ExportKind::kit}})
        if (key == name) // 0 idle, 1 rendering, 2 ready, 3 failed
            return static_cast<float>(exports_[static_cast<std::size_t>(kind)]);
    if (key.starts_with("map.open.")) // 1 when the map with this id is the one open
        for (const auto& m : maps_)
            if (m.id == key.substr(9))
                return m.open ? 1.0f : 0.0f;
    if (key.starts_with("pad.")) {
        const auto dot = key.find('.', 4);
        if (dot == std::string::npos)
            return std::nullopt;
        const int p = number(std::string_view(key).substr(4, dot - 4));
        if (p < 0 || p >= kPadCount)
            return std::nullopt;
        const auto field = key.substr(dot + 1);
        const auto& pad = pads_[static_cast<std::size_t>(p)];
        if (field == "unavailable")
            return pad.unavailable ? 1.0f : 0.0f;
        if (field == "sound")
            return pad.sound == kNoSound ? -1.0f : static_cast<float>(pad.sound);
        if (field == "locked")
            return pad.locked ? 1.0f : 0.0f;
        if (field == "family")
            return static_cast<float>(pad.family);
        if (field == "level")
            return visuals_.padLevel[static_cast<std::size_t>(p)];
        if (field == "analysing") { // how far Additive's model is made, 0..1; -1 when it is
            const auto m = padPartials(p);
            return m.analysing ? m.progress : -1.0f;
        }
        return std::nullopt;
    }
    if (key.starts_with("pattern.")) {
        // pattern.V.P.S: variation, pad, step.
        std::array<int, 3> at{};
        const char* c = key.data() + 8;
        const char* end = key.data() + key.size();
        for (std::size_t n = 0; n < at.size(); ++n) {
            const auto [next, error] = std::from_chars(c, end, at[n]);
            if (error != std::errc{} || (n + 1 < at.size() ? (next == end || *next != '.') : next != end))
                return std::nullopt;
            c = next + 1;
        }
        const auto [v, p, s] = at;
        if (v < 0 || v >= kVariations || p < 0 || p >= kPadCount || s < 0 || s >= kSteps)
            return std::nullopt;
        return static_cast<float>(
            pattern_.variations[static_cast<std::size_t>(v)][static_cast<std::size_t>(p)][static_cast<std::size_t>(s)]);
    }
    return std::nullopt;
}

// ---- What the engines report, stood in for

namespace {

namespace engines = hba::kit::engines;

// How long a sound's partial model takes to make.
constexpr double kAnalysisSeconds = 0.8;

// Each family's partials: its lowest pitch across `body` (Hz), how far the pitch falls at the hit (a ratio over it),
// and whether they stand as a struck body's modes or as harmonics.
struct Voicing {
    float lowHz, highHz, drop;
    bool struck;
};
constexpr std::array<Voicing, kFamilyCount> kVoicing{{
    {42.0f, 70.0f, 3.0f, false},    // kicks: a sine that falls
    {160.0f, 240.0f, 0.4f, true},   // snares
    {900.0f, 1400.0f, 0.0f, true},  // claps
    {3200.0f, 6000.0f, 0.0f, true}, // hats
    {80.0f, 180.0f, 1.0f, true},    // toms
    {300.0f, 900.0f, 0.2f, true},   // percussion
    {40.0f, 80.0f, 0.0f, false},    // bass
    {110.0f, 330.0f, 0.0f, false},  // synths
    {130.0f, 520.0f, 0.0f, false},  // piano
    {196.0f, 784.0f, 0.0f, false},  // harp
    {220.0f, 660.0f, 0.0f, false},  // winds
    {82.0f, 330.0f, 0.0f, false},   // guitar
    {262.0f, 1047.0f, 0.0f, true},  // mallets
}};

constexpr int kModelFrames = 120;
constexpr int kModelPartials = 40;

} // namespace

const std::vector<engines::Partial>& FakeModel::partialsOf(SoundId sound) const {
    if (const auto it = partials_.find(sound); it != partials_.end())
        return it->second;
    auto& out = partials_[sound];
    if (sound >= map_.sounds.size())
        return out;
    const auto& s = map_.sounds[sound];
    const auto& x = sounds_[sound];
    const auto& v = kVoicing[s.family];
    std::uint64_t rng = x.seed ^ 0x9e3779b97f4a7c15ull;
    const float f0 = v.lowHz + (v.highHz - v.lowHz) * x.body;
    const float tau = std::max(0.01f, x.decay * s.seconds * 0.4f); // the peaks' own fall (soundPeaks)
    const bool swell = s.family == 10 || s.family == 7;
    std::vector<std::pair<float, engines::Partial>> built;
    for (int k = 0; k < kModelPartials; ++k) {
        const auto kf = static_cast<float>(k);
        const float ratio = v.struck ? 1.0f + 0.62f * std::pow(kf, 0.9f) * (1.0f + 0.05f * gauss(rng))
                                     : (kf + 1.0f) * (1.0f + (s.family == 8 ? 0.0004f * kf * kf : 0.0f));
        const float hz0 = f0 * ratio;
        if (hz0 > 18000.0f)
            break;
        const float weight = 1.0f / std::pow(kf + 1.0f, v.struck ? 0.6f : 1.0f) * (0.6f + 0.4f * unit(rng));
        const float fall = tau / (1.0f + 0.12f * kf);
        engines::Partial p;
        p.hz.resize(kModelFrames);
        p.level.resize(kModelFrames);
        float peak = 0.0f;
        for (int f = 0; f < kModelFrames; ++f) {
            const float t = s.seconds * (static_cast<float>(f) + 0.5f) / static_cast<float>(kModelFrames);
            const float rise = x.attack > 0.0f ? std::min(1.0f, t / x.attack) : 1.0f;
            const float env =
                swell ? std::min(1.0f, t / std::max(0.05f, s.seconds * 0.2f)) * std::exp(-t / (s.seconds * 1.2f))
                      : rise * std::exp(-t / fall);
            const float bend = 1.0f + v.drop * std::exp(-t / 0.03f);
            const float vibrato = swell ? 1.0f + 0.004f * std::sin(2.0f * std::numbers::pi_v<float> * 5.5f * t) : 1.0f;
            p.hz[static_cast<std::size_t>(f)] = hz0 * bend * vibrato;
            p.level[static_cast<std::size_t>(f)] = weight * env;
            peak = std::max(peak, weight * env);
        }
        built.emplace_back(peak, std::move(p));
    }
    std::stable_sort(built.begin(), built.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    const float loudest = built.empty() ? 1.0f : std::max(1.0e-9f, built.front().first);
    for (auto& [peak, p] : built) {
        for (auto& l : p.level)
            l /= loudest;
        out.push_back(std::move(p));
    }
    return out;
}

void FakeModel::followAnalysis() {
    for (int p = 0; p < kPadCount; ++p) {
        const auto i = static_cast<std::size_t>(p);
        if (pads_[i].sound != analysed_[i]) {
            analysed_[i] = pads_[i].sound;
            analysisStarted_[i] = now_;
            ++analysisRevision_;
        } else if (now_ - analysisStarted_[i] < kAnalysisSeconds + 0.05) {
            ++analysisRevision_; // its progress
        }
    }
}

engines::PartialModel FakeModel::padPartials(int pad) const {
    const auto i = static_cast<std::size_t>(std::clamp(pad, 0, kPadCount - 1));
    engines::PartialModel m;
    if (pads_[i].sound >= map_.sounds.size())
        return m;
    const double since = now_ - analysisStarted_[i];
    if (pads_[i].sound != analysed_[i] || since < kAnalysisSeconds) {
        m.analysing = true;
        m.progress = pads_[i].sound != analysed_[i] ? 0.0f : static_cast<float>(since / kAnalysisSeconds);
        return m;
    }
    m.partials = partialsOf(pads_[i].sound);
    return m;
}

std::shared_ptr<const hba::dsp::hit::Cells> FakeModel::padSpectrum(int pad) const {
    const SoundId sound = pads_[static_cast<std::size_t>(std::clamp(pad, 0, kPadCount - 1))].sound;
    if (sound >= map_.sounds.size())
        return nullptr;
    if (const auto it = spectra_.find(sound); it != spectra_.end())
        return it->second;
    // The same partials as Additive's model, and the noisy part its recipe has, played and measured.
    const auto& s = map_.sounds[sound];
    const auto& x = sounds_[sound];
    constexpr double kRate = 48000.0;
    const auto frames = static_cast<std::size_t>(static_cast<double>(s.seconds) * kRate);
    std::vector<float> audio(frames, 0.0f);
    for (const auto& p : partialsOf(sound)) {
        double phase = 0.0;
        for (std::size_t n = 0; n < frames; ++n) {
            const double at = static_cast<double>(n) / static_cast<double>(frames) * kModelFrames - 0.5;
            const auto f = static_cast<std::size_t>(std::clamp(at, 0.0, static_cast<double>(kModelFrames - 2)));
            const double w = std::clamp(at - static_cast<double>(f), 0.0, 1.0);
            const double hz = p.hz[f] + (p.hz[f + 1] - p.hz[f]) * w;
            const double level = p.level[f] + (p.level[f + 1] - p.level[f]) * w;
            phase += hz / kRate;
            audio[n] += static_cast<float>(0.2 * (1.0 - x.noise) * level * std::sin(2.0 * std::numbers::pi * phase));
        }
    }
    std::uint64_t rng = x.seed;
    const float tau = std::max(0.01f, x.decay * s.seconds * 0.4f);
    for (std::size_t n = 0; n < frames; ++n) {
        const float t = static_cast<float>(static_cast<double>(n) / kRate);
        const float rise = x.attack > 0.0f ? std::min(1.0f, t / x.attack) : 1.0f;
        audio[n] += 0.5f * x.noise * rise * std::exp(-t / tau) * (2.0f * unit(rng) - 1.0f);
    }
    hba::dsp::hit::Cells power{};
    hba::dsp::hit::measure(audio, audio, kRate, static_cast<double>(s.seconds), power, nullptr);
    auto db = std::make_shared<hba::dsp::hit::Cells>();
    hba::dsp::hit::toDb(power, static_cast<double>(*std::max_element(power.begin(), power.end())), *db);
    spectra_[sound] = db;
    return db;
}

engines::LiveSpectrum FakeModel::padLevels(int pad) const {
    const auto i = static_cast<std::size_t>(std::clamp(pad, 0, kPadCount - 1));
    const float head = visuals_.padPosition[i];
    const auto db = padSpectrum(pad);
    if (head < 0.0f || !db || padEngine(params_, pad) != PadEngine::spectral)
        return {};
    namespace grid = hba::dsp::hit;
    const int column =
        std::clamp(static_cast<int>(std::sqrt(head) * static_cast<float>(grid::kColumns)), 0, grid::kColumns - 1);
    engines::LiveSpectrum out;
    for (int b = 0; b < static_cast<int>(kd::kReportBands); ++b) {
        const auto hz = static_cast<float>(20.0 * std::pow(1000.0, static_cast<double>(b) / (kd::kReportBands - 1)));
        const float unitUp = std::log(hz / grid::kLowHz) / std::log(grid::kHighHz / grid::kLowHz);
        const int row = std::clamp(static_cast<int>(unitUp * grid::kRows), 0, grid::kRows - 1);
        out.hz.push_back(hz);
        out.db.push_back((*db)[static_cast<std::size_t>(column * grid::kRows + row)] - 6.0f);
    }
    return out;
}

std::vector<engines::Grain> FakeModel::padGrains(int pad) const {
    const auto i = static_cast<std::size_t>(std::clamp(pad, 0, kPadCount - 1));
    const float head = visuals_.padPosition[i];
    const PadSound& s = pads_[i];
    if (head < 0.0f || !(s.seconds > 0.0) || padEngine(params_, pad) != PadEngine::granular)
        return {};
    // The grains that overlap now: one starts every Size / Density, each born where the head was then, each tap
    // further behind it, none before Start, and read on at the sound's pitch since. Each reports its window there, as
    // the engine's do; the picture draws its tap's gain. A tap the stand-in budget thins lays as few.
    const Params played = playedParams();
    const auto at = [&](PadField f) { return static_cast<double>(played[padParam(pad, f)]); };
    const double size = at(PadField::size) * 0.001, hop = size / std::max(1.0, at(PadField::density));
    const Reading reading = readSpeed(PadEngine::granular, padTune(played, pad), padSpeed(played, pad));
    const int taps = 1 + played.choice(padParam(pad, PadField::taps));
    const int taper = played.choice(padParam(pad, PadField::taper));
    const double apart = laws::tapSeconds(at(PadField::spacing), size) / s.seconds;
    const auto shares = padTapShares(pad);
    std::vector<engines::Grain> out;
    const auto started = static_cast<long long>(std::floor(now_ / hop));
    for (long long j = 0; static_cast<double>(j) * hop < size; ++j) {
        const double ago = now_ - static_cast<double>(started - j) * hop;
        if (ago >= size)
            continue;
        std::uint64_t rng = static_cast<std::uint64_t>(started - j) * 0x9e3779b97f4a7c15ull + i;
        const double jitter = at(PadField::jitter) * 0.05 * (2.0 * static_cast<double>(unit(rng)) - 1.0);
        const double from = static_cast<double>(head) - ago * reading.step / s.seconds + jitter;
        const double laid = static_cast<double>(unit(rng));
        for (int k = 0; k < taps; ++k) {
            const double born = from - apart * k;
            if (born < playedRegion(pad).start || laid >= shares[static_cast<std::size_t>(k)])
                continue;
            out.push_back({.at = static_cast<float>(born + ago * reading.pitch / s.seconds),
                           .seconds = static_cast<float>((size - ago) * reading.pitch),
                           .level = static_cast<float>(laws::grainWindow(taper, ago / size)),
                           .age = static_cast<float>(ago / size),
                           .taper = taper,
                           .tap = k});
        }
    }
    return out;
}

std::vector<float> FakeModel::padTapShares(int pad) const {
    const auto i = static_cast<std::size_t>(std::clamp(pad, 0, kPadCount - 1));
    if (visuals_.padPosition[i] < 0.0f || padEngine(params_, pad) != PadEngine::granular)
        return {};
    // A stand-in for a voice's cost: a grain reading a sound played higher weighs more frames.
    const Params played = playedParams();
    const double density = std::clamp(static_cast<double>(played[padParam(pad, PadField::density)]),
                                      hba::dsp::kGrainDensityMin, hba::dsp::kGrainDensityMax);
    const int taps = 1 + played.choice(padParam(pad, PadField::taps));
    const double pitch = readSpeed(PadEngine::granular, padTune(played, pad), padSpeed(played, pad)).pitch;
    std::vector<float> out(kReportTaps, 0.0f);
    for (int k = 0; k < taps; ++k)
        out[static_cast<std::size_t>(k)] = static_cast<float>(hba::dsp::grainTapShare(
            hba::dsp::grainTapDensity(k, taps, density, 40.0 * std::max(1.0, pitch), hba::dsp::kGrainWorkAt48k),
            density));
    return out;
}

MapEntry* FakeModel::mapNamed(const std::string& id) {
    for (auto& m : maps_)
        if (m.id == id)
            return &m;
    return nullptr;
}

void FakeModel::startScan(const std::string& id) {
    dismissNotice();
    scan_.scanning = true;
    scan_.done = 0.0f;
    scan_.stage = "Reading";
    scan_.map = id;
}

void FakeModel::followScan() {
    constexpr float kScanSeconds = 3.0f;
    if (!scan_.scanning)
        return;
    scan_.done = std::min(1.0f, scan_.done + 1.0f / (60.0f * kScanSeconds));
    scan_.stage = scan_.done < 0.35f ? "Reading" : scan_.done < 0.8f ? "Listening" : "Placing";
    if (scan_.done < 1.0f)
        return;
    scan_.scanning = false;
    if (map_.sounds.empty()) { // the first map of a first run
        buildLibrary();
        refilter();
    }
    if (auto* m = mapNamed(scan_.map)) {
        m->sounds = static_cast<int>(map_.sounds.size());
        scan_.notice = "2 files in " + m->name + " could not be read and are left out.";
        openMap(m->id);
    }
    scan_.map.clear();
}

void FakeModel::chooseFolder() {
    if (scan_.scanning)
        return;
    const std::string id = "folder" + std::to_string(++foldersChosen_);
    maps_.push_back({id, "New Folder", {"New Folder"}, 0, false});
    startScan(id);
}

void FakeModel::rescan() {
    for (const auto& m : maps_)
        if (m.open)
            refreshMap(m.id);
}

void FakeModel::refreshMap(const std::string& id) {
    if (!scan_.scanning && mapNamed(id) != nullptr)
        startScan(id);
}

void FakeModel::rebuildMap() {
    if (scan_.rebuild)
        rescan();
}

void FakeModel::openMap(const std::string& id) {
    const auto* chosen = mapNamed(id);
    if (chosen == nullptr || chosen->sounds == 0)
        return;
    for (auto& m : maps_)
        m.open = m.id == id;
    map_.name = chosen->name;
    ++map_.revision;
}

void FakeModel::removeMap(const std::string& id) {
    std::erase_if(maps_, [&](const MapEntry& m) { return m.id == id && !m.open && scan_.map != id; });
}

void FakeModel::cancelScan() {
    if (!scan_.scanning)
        return;
    scan_.scanning = false;
    std::erase_if(maps_, [&](const MapEntry& m) { return m.id == scan_.map && m.sounds == 0; });
    scan_.map.clear();
}

} // namespace kd::ui
