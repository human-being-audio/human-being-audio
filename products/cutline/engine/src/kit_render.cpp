// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "cl/kit_render.h"

#include "cl/drum_kit.h"

#include <algorithm>
#include <cmath>

namespace cl {

namespace {

constexpr double kLevelRate = 48000.0;
// A voice alone may peak no higher than this, so a whole kit of them leaves headroom.
constexpr double kMaxVoicePeakDb = -1.0;

// A small deterministic generator: the same seed draws the same kit on every platform.
class Draw {
  public:
    explicit Draw(std::uint32_t seed) : state_(seed * 0x9E3779B97F4A7C15ull + 0x632BE59BD9B4E019ull) {}
    double unit() {
        state_ += 0x9E3779B97F4A7C15ull;
        std::uint64_t z = state_;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        z ^= z >> 31;
        return static_cast<double>(z >> 11) * (1.0 / 9007199254740992.0);
    }
    double range(double lo, double hi) { return lo + (hi - lo) * unit(); }
    // Log-uniform: a pitch or a time, where an octave is an octave.
    double logRange(double lo, double hi) { return lo * std::pow(hi / lo, unit()); }
    bool chance(double p) { return unit() < p; }

  private:
    std::uint64_t state_;
};

kit::Voice drawKick(Draw& d) {
    kit::Voice v;
    v.filter = false;
    if (d.chance(0.8)) {
        v.engine = kit::Engine::oscillator;
        v.pitchHz = d.logRange(38.0, 66.0);
        v.decayMs = d.logRange(220.0, 950.0);
        v.character = d.chance(0.5) ? d.range(0.0, 0.25) : d.range(0.25, 0.7);
        v.toneA = d.chance(0.6) ? d.range(0.0, 0.12) : d.range(0.12, 0.35);
        v.toneB = d.range(0.1, 0.7);
        v.sweepSt = d.range(16.0, 40.0);
        v.sweepMs = d.logRange(5.0, 30.0);
    } else {
        v.engine = kit::Engine::resonator;
        v.pitchHz = d.logRange(45.0, 72.0);
        v.decayMs = d.logRange(300.0, 900.0);
        v.character = d.range(0.0, 0.18);
        v.toneA = d.range(0.0, 0.35);
        v.toneB = d.range(0.3, 0.8);
        v.sweepSt = d.range(10.0, 28.0);
        v.sweepMs = d.logRange(8.0, 40.0);
    }
    return v;
}

kit::Voice drawSnare(Draw& d, bool ghost) {
    kit::Voice v;
    if (d.chance(0.8)) {
        v.engine = kit::Engine::noise;
        v.pitchHz = d.logRange(150.0, 270.0);
        v.character = d.range(0.45, 0.82);
        v.toneA = d.range(0.2, 0.6);
        v.toneB = d.range(0.25, 0.8);
        v.sweepSt = d.range(3.0, 12.0);
        v.sweepMs = d.logRange(4.0, 16.0);
    } else {
        // A rim or a piccolo: the snare shell struck near its edge.
        v.engine = kit::Engine::resonator;
        v.pitchHz = d.logRange(190.0, 420.0);
        v.character = d.range(0.18, 0.36);
        v.toneA = d.range(0.5, 1.0);
        v.toneB = d.range(0.6, 1.0);
        v.sweepSt = d.range(0.0, 5.0);
        v.sweepMs = d.logRange(5.0, 20.0);
    }
    v.decayMs = ghost ? d.logRange(60.0, 170.0) : d.logRange(140.0, 420.0);
    v.pan = ghost ? d.range(-0.25, 0.25) : d.range(-0.05, 0.05);
    return v;
}

kit::Voice drawClap(Draw& d) {
    kit::Voice v;
    v.engine = kit::Engine::clap;
    v.pitchHz = d.logRange(850.0, 1900.0);
    v.decayMs = d.logRange(160.0, 480.0);
    v.character = d.range(0.2, 0.65);
    v.toneA = d.range(0.35, 0.85);
    v.toneB = d.range(0.15, 0.85);
    v.sweepMs = 10.0;
    v.pan = d.range(-0.12, 0.12);
    return v;
}

kit::Voice drawClosedHat(Draw& d) {
    kit::Voice v;
    if (d.chance(0.75)) {
        v.engine = kit::Engine::metal;
        v.pitchHz = d.logRange(300.0, 580.0);
        v.character = d.range(0.55, 0.9);
        v.toneA = d.range(0.15, 0.5);
        v.toneB = d.range(0.25, 0.65);
    } else {
        v.engine = kit::Engine::noise;
        v.pitchHz = d.logRange(300.0, 600.0);
        v.character = d.range(0.86, 1.0);
        v.toneA = 0.0;
        v.toneB = d.range(0.3, 0.75);
    }
    v.decayMs = d.logRange(28.0, 110.0);
    v.sweepMs = 10.0;
    v.pan = d.range(-0.35, 0.35);
    return v;
}

kit::Voice openFrom(Draw& d, kit::Voice hat) {
    hat.decayMs = d.logRange(260.0, 750.0);
    hat.pan = std::clamp(hat.pan + d.range(-0.05, 0.05), -1.0, 1.0);
    return hat;
}

kit::Voice drawPercA(Draw& d) {
    kit::Voice v;
    const double pick = d.unit();
    if (pick < 0.55) { // a tom, a conga, a wood block: any body
        v.engine = kit::Engine::resonator;
        v.pitchHz = d.logRange(90.0, 420.0);
        v.decayMs = d.logRange(140.0, 700.0);
        v.character = d.unit();
        v.toneA = d.unit();
        v.toneB = d.range(0.2, 0.85);
        v.sweepSt = d.chance(0.6) ? d.range(1.0, 8.0) : 0.0;
        v.sweepMs = d.logRange(10.0, 60.0);
    } else if (pick < 0.85) { // an oscillator tom
        v.engine = kit::Engine::oscillator;
        v.pitchHz = d.logRange(80.0, 240.0);
        v.decayMs = d.logRange(160.0, 600.0);
        v.character = d.range(0.0, 0.3);
        v.toneA = d.range(0.0, 0.2);
        v.toneB = d.range(0.0, 0.4);
        v.sweepSt = d.range(3.0, 14.0);
        v.sweepMs = d.logRange(10.0, 60.0);
    } else { // a shaker
        v.engine = kit::Engine::noise;
        v.pitchHz = d.logRange(200.0, 500.0);
        v.decayMs = d.logRange(60.0, 180.0);
        v.character = d.range(0.75, 0.95);
        v.toneA = 0.0;
        v.toneB = d.range(0.0, 0.3);
        v.sweepMs = 10.0;
    }
    v.pan = d.range(-0.45, 0.45);
    return v;
}

kit::Voice drawPercB(Draw& d) {
    kit::Voice v;
    const double pick = d.unit();
    if (pick < 0.5) { // a ride or a crash
        v.engine = kit::Engine::metal;
        v.pitchHz = d.logRange(260.0, 460.0);
        v.decayMs = d.logRange(900.0, 2600.0);
        v.character = d.range(0.7, 0.95);
        v.toneA = d.range(0.45, 0.9);
        v.toneB = d.range(0.35, 0.7);
    } else if (pick < 0.75) { // a cowbell
        v.engine = kit::Engine::metal;
        v.pitchHz = d.logRange(520.0, 820.0);
        v.decayMs = d.logRange(140.0, 420.0);
        v.character = d.range(0.05, 0.3);
        v.toneA = d.range(0.55, 0.9);
        v.toneB = d.range(0.0, 0.12);
    } else { // a bell, a tine, a struck bar
        v.engine = kit::Engine::resonator;
        v.pitchHz = d.logRange(300.0, 1400.0);
        v.decayMs = d.logRange(300.0, 1600.0);
        v.character = d.range(0.65, 1.0);
        v.toneA = d.unit();
        v.toneB = d.range(0.4, 1.0);
    }
    v.sweepMs = 10.0;
    v.pan = d.range(-0.45, 0.45);
    return v;
}

kit::Voice drawLane(int lane, Draw& d) {
    switch (lane) {
    case 0:
        return drawKick(d);
    case 1:
        return drawSnare(d, false);
    case 2:
        return drawSnare(d, true);
    case 3:
        return drawClap(d);
    case 4:
        return drawClosedHat(d);
    case 5:
        return openFrom(d, drawClosedHat(d));
    case 6:
        return drawPercA(d);
    default:
        return drawPercB(d);
    }
}

double clampLevel(double db) { return std::clamp(db, kit::kLevelMinDb, kit::kLevelMaxDb); }

} // namespace

HitRender renderHit(const kit::Voice& voice, double velocity, double sampleRate, double seconds) {
    HitRender out;
    out.sampleRate = sampleRate > 1000.0 ? sampleRate : 48000.0;
    const auto n = static_cast<std::size_t>(std::max(1.0, std::ceil(seconds * out.sampleRate)));
    out.left.assign(n, 0.0f);
    out.right.assign(n, 0.0f);
    DrumVoice v;
    v.start(voice, velocity, out.sampleRate, 0x2545F491u);
    for (std::size_t i = 0; i < n && v.active(); ++i) {
        double l = 0.0, r = 0.0;
        v.render(l, r);
        out.left[i] = static_cast<float>(l);
        out.right[i] = static_cast<float>(r);
    }
    return out;
}

double hitSeconds(const kit::Voice& voice) { return std::clamp(kit::tailSeconds(voice), 0.25, 3.0); }

hba::core::Level hitLevel(const kit::Voice& voice) {
    const HitRender hit = renderHit(voice, 1.0, kLevelRate, hitSeconds(voice));
    return hba::core::measureLevel(hit.left, hit.right, hit.sampleRate);
}

const std::array<float, kit::kVoiceCount>& laneLoudestDb() {
    static const std::array<float, kit::kVoiceCount> levels = [] {
        std::array<float, kit::kVoiceCount> out{};
        for (int lane = 0; lane < kit::kVoiceCount; ++lane)
            out[static_cast<std::size_t>(lane)] = hitLevel(kit::kDefaultKit[static_cast<std::size_t>(lane)]).loudestDb;
        return out;
    }();
    return levels;
}

void levelVoice(int lane, kit::Voice& voice) {
    const float target = laneLoudestDb()[static_cast<std::size_t>(std::clamp(lane, 0, kit::kVoiceCount - 1))];
    // The level moves the render linearly, so one reading sets it (two, when the clamp or the peak cap bites).
    for (int pass = 0; pass < 2; ++pass) {
        const hba::core::Level level = hitLevel(voice);
        if (!(level.loudestDb > -150.0f))
            return;
        double moveDb = static_cast<double>(target - level.loudestDb);
        moveDb = std::min(moveDb, kMaxVoicePeakDb - static_cast<double>(level.peakDb));
        voice.levelDb = clampLevel(voice.levelDb + moveDb);
    }
}

kit::Voice randomVoice(int lane, std::uint32_t seed) {
    Draw d(seed ^ (0x85EBCA6Bu * static_cast<std::uint32_t>(lane + 1)));
    kit::Voice v = drawLane(std::clamp(lane, 0, kit::kVoiceCount - 1), d);
    levelVoice(lane, v);
    return v;
}

std::array<kit::Voice, kit::kVoiceCount> randomKit(std::uint32_t seed) {
    std::array<kit::Voice, kit::kVoiceCount> kit{};
    for (int lane = 0; lane < kit::kVoiceCount; ++lane)
        kit[static_cast<std::size_t>(lane)] = randomVoice(lane, seed);
    // Hats that belong together: the open hat is the closed one let ring, three times in four.
    Draw d(seed * 2246822519u + 7u);
    if (d.chance(0.75)) {
        kit[5] = openFrom(d, kit[4]);
        levelVoice(5, kit[5]);
    }
    return kit;
}

} // namespace cl
