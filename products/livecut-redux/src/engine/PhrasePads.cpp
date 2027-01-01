// SPDX-License-Identifier: GPL-3.0-or-later
#include "PhrasePads.h"
#include "Cutter.h"
#include <algorithm>
#include <cmath>

namespace livecut::engine {
namespace {
unsigned draw(unsigned x) noexcept HBA_NONBLOCKING {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    return x ^ (x >> 16);
}
float noise(unsigned x) noexcept HBA_NONBLOCKING { return static_cast<float>(draw(x) & 65535u) / 32767.5f - 1.f; }
StereoFrame blend(StereoFrame a, StereoFrame b, float t) noexcept HBA_NONBLOCKING {
    return {a.left + (b.left - a.left) * t, a.right + (b.right - a.right) * t};
}
bool due(int quantize, int index, bool bar) noexcept HBA_NONBLOCKING {
    return quantize == 0 || (quantize == 1 && index % 2 == 0) || (quantize == 2 && index % 4 == 0) ||
           (quantize == 3 && bar);
}
} // namespace

void PhrasePads::prepare(double rate) noexcept HBA_NONBLOCKING {
    sr = rate;
    seam = std::max(1, static_cast<int>(std::round(.001 * sr)));
    ramp = 1.f / static_cast<float>(seam);
    feel.prepare(sr);
    reset(0);
}

void PhrasePads::reset(std::int64_t frame) noexcept HBA_NONBLOCKING {
    if (recording && recordedFrames > 0 && std::abs(4. * framesPerBeat - recordedFrames) <= 1.01)
        finishBar();
    recording = false;
    recordedFrames = 0;
    first = frame;
    hasClock = false;
    repeats = 0;
    active = queued = manual = cursor = lastKey = lastMove = lastIndex = lastSub = -1;
    lastStrike = 0;
    release = editing = false;
    mix = 0;
    wasEditing = join = outputValid = naturalAttack = false;
    crossLeft = 0;
    lastOutput = outgoing = {};
    confidence = observations = 0;
    lastOnset = -1;
    feel.reset();
    played = {};
}

void PhrasePads::resync(std::int64_t frame) noexcept HBA_NONBLOCKING {
    if (settings.choice(P::padTrigger) != 1) {
        reset(frame);
        return;
    }
    latchedFrom = latchOrigin();
    const int latched = release ? -1 : manual, waiting = queued, key = lastKey;
    const unsigned strike = lastStrike;
    reset(frame);
    manual = latched;
    queued = waiting;
    lastKey = key;
    lastStrike = strike;
}

void PhrasePads::resumeLatch(const PhrasePads& source) noexcept HBA_NONBLOCKING {
    if (!source.on || source.settings.choice(P::padTrigger) != 1 || source.release || source.manual < 0)
        return;
    configure(source.settings);
    manual = source.manual;
    latchedFrom = source.latchOrigin();
    strength = source.strength;
    lastKey = source.lastKey;
    lastStrike = source.lastStrike;
}

void PhrasePads::letGo() noexcept HBA_NONBLOCKING {
    queued = manual = active = lastKey = -1;
    editing = release = false;
}

void PhrasePads::finishBar() noexcept HBA_NONBLOCKING {
    bool useful = false;
    for (int i : played)
        useful |= i > 0;
    if (recording && useful) {
        previous = played;
        hasTake = true;
    }
    played = {};
    recordedFrames = 0;
}

void PhrasePads::configure(const lc::Params& p) noexcept HBA_NONBLOCKING {
    const bool enabledNow = p.flag(P::padMode);
    if (settings.whole(P::syncSamples) != p.whole(P::syncSamples)) {
        confidence = observations = offset = 0;
        feel.forget();
    }
    if (on != enabledNow || settings.choice(P::padTrigger) != p.choice(P::padTrigger) ||
        settings.choice(P::play) != p.choice(P::play)) {
        join = outputValid && (enabledNow || on);
        active = queued = manual = lastKey = cursor = -1;
        lastStrike = 0;
        release = editing = false;
        mix = 0;
        recording = hasClock = false;
        repeats = 0;
        played = {};
    }
    on = enabledNow;
    settings = p;
    autoPad = p.choice(P::play) == 0 ? p.choice(P::padDefault) : -1;
    length = 4 << p.choice(P::padLength);
    const auto frames = [this, &p](P id) noexcept HBA_NONBLOCKING {
        return static_cast<int>(std::round(p[id] * sr * .001));
    };
    attackFrames = frames(P::sliceAttack);
    releaseFrames = frames(P::sliceRelease);
    declickFrames = frames(P::declick);
    curve = static_cast<lc::SliceCurve>(p.choice(P::sliceCurve));
    ramp = 1.f / static_cast<float>(std::max(1, declickFrames));
    depth = p[P::padDepth];
    gate = (.12f + .88f * p[P::padGate]) * p[P::gate];
    decay = p[P::padDecay];
    pitch = std::exp2(static_cast<double>(p[P::padPitch]) / 12.);
    stretch = 1. - .94 * static_cast<double>(p[P::padStretch]);
}

// Separate a persistent error against quarter clicks from the per-step
// deviations of a groove. Neither estimate moves a locked clock on its own.
void PhrasePads::analyse(StereoFrame input, std::int64_t frame, double beat, double step) noexcept HBA_NONBLOCKING {
    const auto hit = feel.process(input, frame, beat, kSteps);
    if (!hit)
        return;
    lastOnset = frame;
    if (hit->step % 4 != 0 || std::abs(hit->error) >= .12)
        return;
    offsets[static_cast<std::size_t>(observations % 4)] = static_cast<int>(std::round(hit->error / step));
    observations = (observations + 1) % 8;
    confidence = std::min(4, confidence + 1);
    if (confidence < 4)
        return;
    int earliest = offsets[0], latest = offsets[0];
    for (const int late : offsets) {
        earliest = std::min(earliest, late);
        latest = std::max(latest, late);
    }
    if (latest - earliest <= seam * 2)
        offset = (latest + earliest) / 2;
    else
        confidence = 3;
}

void PhrasePads::launch(int pad, float velocity, int index, std::int64_t frame) noexcept HBA_NONBLOCKING {
    active = pad;
    phase = 0;
    strength = velocity;
    cursor = pad >= 0 ? 0 : -1;
    anchor = padStart = frame;
    lastMove = lastSub = -1;
    if (pad >= 0) {
        // A trigger just before a downbeat must not steal the tail of a
        // different hit. Use the latest attack, with the previous beat as fallback.
        anchor = std::max(first, frame - static_cast<std::int64_t>(std::round(framesPerBeat)));
        if (lastOnset >= first && static_cast<double>(frame - lastOnset) < framesPerBeat * 2.)
            anchor = lastOnset;
        if (index == 0 && frame == first)
            anchor = frame;
    }
}

void PhrasePads::clock(int index, std::int64_t frame, bool bar, const PadInput& key) noexcept HBA_NONBLOCKING {
    if (bar) {
        finishBar();
    }
    const int trigger = settings.choice(P::padTrigger);
    if (queued >= 0 && due(settings.choice(P::padLaunch), index, bar)) {
        manual = queued;
        queued = -1;
        launch(manual, queuedVelocity, index, frame);
        release = trigger == 0 && key.pad < 0;
    } else if (manual >= 0 &&
               ((trigger == 2 && phase >= length) || (release && due(settings.choice(P::padRelease), index, bar)))) {
        manual = -1;
        release = false;
        launch(autoPad, 1, index, frame);
    } else if (manual >= 0 && active < 0) {
        launch(manual, strength, index, frame);
        phase = (index - latchedFrom) & (length - 1);
    } else if (manual < 0 && (active != autoPad || bar)) {
        launch(autoPad, 1, index, frame);
        phase = index % length;
    } else if (phase >= length) {
        launch(active, strength, index, frame);
    }
    if (active < 0) {
        cursor = -1;
        editing = false;
        return;
    }
    cursor = phase % length;
    ++phase;
    const int protect = settings.choice(P::padProtect);
    const bool safe =
        (protect == 1 && index < 4) || (protect == 2 && (index / 4) % 2 == 1) || (protect == 3 && index % 4 == 0);
    editing = !safe && (settings.whole(lc::padMask(active)) & (1 << cursor)) != 0;
    played[static_cast<std::size_t>(index)] = active + 1;
    if (editing) {
        choose(index, frame);
    } else
        lastMove = -1;
}

void PhrasePads::choose(int index, std::int64_t frame) noexcept HBA_NONBLOCKING {
    action = settings.choice(lc::padMove(active));
    const unsigned seed = static_cast<unsigned>(settings.whole(P::seed)) + static_cast<unsigned>(index + active * 17);
    const int interval = action == 8                                                                                ? 4
                         : (action == 0 || (action == 2 && cursor % std::min(length, 8) < std::min(length, 8) / 2)) ? 2
                                                                                                                    : 1;
    const bool continuous = action == 5 || action == 6 || action == 13 || action == 14 || action == 15;
    if (action == lastMove && cursor > 0 && (continuous || cursor % interval != 0))
        return;
    lastMove = action;
    start = frame;
    origin = anchor;
    lastSub = -1;
    window = std::max<std::int64_t>(1, static_cast<std::int64_t>(std::round(framesPerBeat * interval * .25)));
    if (continuous)
        window = std::max<std::int64_t>(1, static_cast<std::int64_t>(std::round(framesPerBeat * 2)));
    speed = pitch;
    accent = strength;
    if (settings.choice(P::padClock) == 2)
        accent *= 1.f - settings[P::padScatter] * .3f * std::abs(noise(seed + 42));
    if (action == 3 || action == 10)
        origin = frame - window;
    if (action == 5 || action == 6)
        origin = std::max(first, frame - window);
    if (action == 4 || action == 7 || action == 11 || action == 12) {
        // Shuffle and Answer keep the bar's kicks on one and three and its snares on two and four.
        const Drums wanted = action == 11 || (action != 12 && index % 8 == 4) ? only(Drum::snare)
                             : action == 12 || index % 8 == 0                 ? only(Drum::kick)
                                                                              : kEveryDrum;
        const int skip = action == 4   ? static_cast<int>(draw(seed) % 5u)
                         : action == 7 ? (cursor % 4 == 3 ? 0 : cursor % 3)
                                       : 0;
        const auto take = [&](Drums allowed) noexcept HBA_NONBLOCKING {
            int count = 0;
            for (std::size_t i = 0; i < DrumHits::kHits; ++i) {
                const auto& hit = feel.drums.recent(i);
                if (!hit.held() || hit.at < first || static_cast<double>(frame - hit.at) > framesPerBeat * 8.)
                    break;
                if (hit.at >= frame || (allowed & only(feel.drums.drum(hit))) == 0)
                    continue;
                origin = hit.at;
                if (++count > skip)
                    break;
            }
            return count > 0;
        };
        // A layer may only be a kick under a loud hat, so it stands in for a snare or a kick when there is no other.
        if (!take(wanted))
            take(only(Drum::layered));
    }
    // A faster read cannot run ahead of incoming audio. Fall back to the matching
    // attack in the previous beat until a whole interval is available.
    const bool needsHistory = speed > 1. || continuous;
    if (needsHistory && frame - origin < window)
        origin =
            std::min(frame - window, std::max(first, origin - static_cast<std::int64_t>(std::round(framesPerBeat))));
    if (origin < first) {
        editing = false;
        lastMove = -1;
        return;
    }
    lastRead = 0;
}

StereoFrame PhrasePads::read(const Cutter& c, double pos) const noexcept HBA_NONBLOCKING {
    const auto size = static_cast<double>(window);
    const double wrapped = std::max(0., pos - std::floor(pos / size) * size);
    const auto n = static_cast<std::int64_t>(wrapped);
    const auto a = c.rawInputFrame(origin + n);
    if (!a)
        return {};
    const auto f = static_cast<float>(wrapped - static_cast<double>(n));
    // The final fractional position belongs to the outgoing side. Interpolating
    // across the wrap here would start the next attack before joinOutput.
    auto sample = *a;
    if (f >= .00001f && n + 1 < window)
        sample = blend(*a, c.rawInputFrame(origin + n + 1).value_or(*a), f);
    // Grain taps cross the seam independently. Crossfade each to the audio
    // leading into its next lap, before combining their overlapping windows.
    if (action == 5 || action == 6 || action == 13 || action == 14) {
        const double lead = std::min(.5 * size, declickFrames * speed);
        const double remaining = size - wrapped;
        if (remaining < lead) {
            const auto before = origin + n - window;
            const auto edge = c.rawInputFrame(origin).value_or(*a);
            const auto next =
                blend(c.rawInputFrame(before).value_or(edge), c.rawInputFrame(before + 1).value_or(edge), f);
            sample = blend(sample, next, lc::sliceAttackRamp(1. - remaining / lead, curve));
        }
    }
    return sample;
}

StereoFrame PhrasePads::sound(const Cutter& source, std::int64_t frame) noexcept HBA_NONBLOCKING {
    const double elapsed = static_cast<double>(frame - start);
    double duration = static_cast<double>(window);
    if (action == 9 || (action == 2 && cursor % std::min(length, 8) >= std::min(length, 8) * 3 / 4))
        duration = framesPerBeat * .125;
    const int sub = static_cast<int>(elapsed / duration);
    if (sub != lastSub) {
        join = true;
        lastSub = sub;
        // Preserve a clean hit with silence on both sides of the splice.
        // A sustained waveform, a reversal or a jump in pitch gets the full join.
        const auto prior = source.rawInputFrame(origin > first ? origin - 1 : frame - 1).value_or(StereoFrame{});
        naturalAttack = action != 3 && action != 10 && action != 15 && std::abs(prior.left) < .003f &&
                        std::abs(prior.right) < .003f;
    }
    const double t = elapsed - duration * sub;
    double pos = t * speed;
    if (action == 3)
        pos = duration - 1. - pos;
    if (action == 10)
        pos = duration - 1. - pos * (1. - .48 * t / duration);
    StereoFrame sample{};
    if (action == 5 || action == 6 || action == 13 || action == 14) {
        // Two complementary overlapping windows. Pitch sets the sample
        // increment within each grain, travel only changes its anchor.
        const double hop = static_cast<double>(seam) * (action == 13 ? 11 : 32);
        const double travel = action == 5 ? .5 : action == 14 ? 0. : stretch;
        const int grain = static_cast<int>(elapsed / hop);
        const double local = elapsed - hop * grain;
        const auto tap = [&](int which) noexcept HBA_NONBLOCKING {
            const double jitter = action == 13 ? noise(static_cast<unsigned>(which) + 125u) * hop * 2. : 0.;
            return read(source, which * hop * travel + (elapsed - which * hop) * speed + jitter);
        };
        sample =
            blend(tap(grain - 1), tap(grain), static_cast<float>(.5 - .5 * std::cos(std::numbers::pi * local / hop)));
        if (elapsed < hop)
            sample = blend(read(source, elapsed * speed), sample, static_cast<float>(elapsed / hop));
    } else if (action == 15) {
        const double period = sr / 110.;
        for (int i = 1; i <= 5; ++i) {
            const double partialPhase = std::fmod(pos * i, period);
            const auto voice = read(source, partialPhase);
            const float weight =
                .16f * static_cast<float>(1. - std::cos(2. * std::numbers::pi * partialPhase / period));
            sample.left += voice.left * weight;
            sample.right += voice.right * weight;
        }
    } else {
        const double period = static_cast<double>(window);
        const double wrapped = pos - std::floor(pos / period) * period;
        if (!join && std::abs(wrapped - lastRead) > period * .5) {
            join = true;
            naturalAttack = false;
        }
        lastRead = wrapped;
        sample = read(source, pos);
    }
    const int sounding = static_cast<int>(std::round(duration * gate));
    // Decay follows the pad cycle even when a single long grain spans several
    // steps. Keep it continuous through the step boundaries.
    const double progress = std::clamp(static_cast<double>(frame - padStart) * 4. / (framesPerBeat * length), 0., 1.);
    const float g =
        accent * (1.f - decay * static_cast<float>(progress)) *
        lc::sliceEnvelope(static_cast<int>(t), attackFrames, std::max(declickFrames, releaseFrames), sounding, curve);
    return {sample.left * g, sample.right * g};
}

// Join after the effects and the dry/wet selection. The held outgoing level
// gives the next signal a continuous starting sample, even at a pad release,
// a mask rest, a protected beat or a change back to the classic cutter.
void PhrasePads::joinOutput(float& left, float& right) noexcept HBA_NONBLOCKING {
    if (join) {
        crossLength = declickFrames;
        const bool quiet = std::abs(lastOutput.left) < .003f && std::abs(lastOutput.right) < .003f;
        crossLeft = outputValid && !(naturalAttack && quiet) ? crossLength : 0;
        outgoing = lastOutput;
        join = false;
        naturalAttack = false;
    }
    if (crossLeft > 0) {
        const float a = lc::sliceAttackRamp(1. - static_cast<double>(crossLeft) / crossLength, curve);
        left = outgoing.left + a * (left - outgoing.left);
        right = outgoing.right + a * (right - outgoing.right);
        --crossLeft;
    }
    lastOutput = {left, right};
    outputValid = true;
}

void PhrasePads::render(const Cutter& source, StereoFrame dry, std::int64_t frame, double beat, double step,
                        double meter, const PadInput& key) noexcept HBA_NONBLOCKING {
    if (!(step > 0 && meter > 0 && std::isfinite(beat)))
        return;
    framesPerBeat = 1. / step;
    if (!on) {
        wasEditing = false;
        return;
    }
    analyse(dry, frame, beat, step);
    if (key.pad >= 0 && (lastKey != key.pad || lastStrike != key.strike)) {
        if (settings.choice(P::padTrigger) == 1 && (queued == key.pad || (queued < 0 && manual == key.pad))) {
            queued = -1;
            release = true;
        } else {
            queued = key.pad;
            release = false;
            queuedVelocity = .7f + .3f * key.velocity;
        }
    } else if (key.pad < 0 && lastKey >= 0 && settings.choice(P::padTrigger) == 0)
        release = true;
    lastKey = key.pad;
    lastStrike = key.strike;
    const int nominal = static_cast<int>(std::floor((beat + .5 * step) * 4.));
    const int index = nominal & 15;
    const auto target = [&](int idx) noexcept HBA_NONBLOCKING {
        if (idx % 4 == 0)
            return 0.;
        if (settings.choice(P::padClock) == 1)
            return feel.timing().late[static_cast<std::size_t>(idx & 15)] * settings[P::padGroove];
        if (settings.choice(P::padClock) == 2) {
            const auto shift = (static_cast<double>(settings[P::swing]) - .5) * (idx % 4 == 2 ? 1. : .5);
            const auto scatter =
                .06 * noise(static_cast<unsigned>(settings.whole(P::seed) + idx)) * settings[P::padScatter];
            // Full swing starts an off-beat eighth where the next sixteenth is straight, the latest a step is found.
            return std::min(shift + scatter, .25);
        }
        return 0.;
    };
    const double at = beat - .25 * nominal + .5 * step;
    int tick = nominal;
    if (at < target(index))
        --tick;
    else if (at >= .25 + target(index + 1) && .25 * (nominal + 1) < meter)
        ++tick;
    const bool bar = hasClock ? tick == 0 && lastIndex != 0 : beat < step * .500001;
    if (repeats <= 0 && (tick != lastIndex || !hasClock)) {
        const bool boundary = bar || (hasClock && tick != lastIndex) || std::abs(at - .5 * step) < step * .500001;
        lastIndex = tick;
        if (boundary && tick >= 0) {
            clock(tick & 15, frame, bar, key);
            if (bar)
                recording = std::abs(meter - 4.) < .000001;
        }
        hasClock = true;
    }
    repeats = std::max(0., repeats - step);
    if (recording)
        ++recordedFrames;
    if (wasEditing != editing) {
        join = true;
        if (!editing)
            naturalAttack = lastOnset == frame;
    }
    wasEditing = editing;
    const float want = editing ? std::clamp(depth + key.pressure * (1.f - depth) + .2f * key.slide, 0.f, 1.f) : 0.f;
    if (!editing || frame == start)
        mix = want;
    else
        mix += std::clamp(want - mix, -ramp, ramp);
    wet = editing ? sound(source, frame) : dry;
}
} // namespace livecut::engine
