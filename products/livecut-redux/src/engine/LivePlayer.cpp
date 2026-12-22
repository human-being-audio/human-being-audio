// SPDX-License-Identifier: GPL-3.0-or-later
//
// Ported from Livecut, Copyright 2003-2004 Remy Muller.

#include "engine/LivePlayer.h"
#include "engine/RealtimeAssert.h"
#include "engine/Primitives.h"
#include "engine/TransformSpan.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <stdexcept>

namespace livecut::engine
{

namespace {
// A place this close to exactly half a frame is a tie. The host's position carries rounding that depends on its
// buffer size (a few millionths of a frame at worst); within this the earlier frame always takes the cut, so every
// buffer size plays the same frames.
constexpr double tieFrames = 1.0e-4;

// The frame nearest `frames` frames on, the earlier at a tie: the frame a block starting there would start on
// (Cutter::reached).
int nearestFrame(double frames) noexcept HBA_NONBLOCKING {
    return static_cast<int>(std::ceil(frames - 0.5 - tieFrames));
}
} // namespace

int playableSamples(int length, double rate, int recorded, int capacity) noexcept HBA_NONBLOCKING {
    const auto readable = [&] (int t)
    {
        const auto index = static_cast<std::int64_t> (static_cast<double> (t) * rate);
        const auto available = std::min<std::int64_t> (capacity, std::int64_t { recorded } + t + 1);
        return index + 1 < available;
    };

    // The read head moves at `rate` while the recording advances one sample at
    // a time into a finite buffer, so once a sample is unreadable every later
    // one is too: bisect for the first unreadable sample.
    auto low = 0;
    auto high = length;

    while (low < high)
    {
        const auto middle = low + (high - low) / 2;

        if (readable (middle))
            low = middle + 1;
        else
            high = middle;
    }

    return low;
}

void LivePlayer::prepare(int newCapacity, std::size_t retainedFrames, double sampleRate) {
    capacity = newCapacity;
    for (auto& voice : *voices)
        voice.prepare(sampleRate, capacity);
    voiceCut = {};
    rendering.reset();
    // A block may repeat its first eight seconds for the entire eight-bar
    // phrase. Every supported bar <=8s, so 8*capacity frames plus two interpolation
    // guards retain its origin until its last output frame, even with swing.
    if (! history.prepare (retainedFrames != 0 ? retainedFrames : 8 * static_cast<std::size_t> (capacity) + 2))
        throw std::runtime_error ("Cannot prepare source history");
    sourceError = false;
    transform.reset();
    playingCount = 0;
    current = 0;
    position = 0;
}

void LivePlayer::setFadeSamples(int samples) noexcept HBA_NONBLOCKING {
    setSliceEnvelope(samples, 0, 0, lc::SliceCurve::smooth);
}

void LivePlayer::setSliceEnvelope(int declick, int attack, int release, lc::SliceCurve curve) noexcept HBA_NONBLOCKING {
    declickSamples = std::max(declick, 0);
    attackSamples = std::max(attack, 0);
    releaseSamples = std::max(release, 0);
    envelopeCurve = curve;
}

int LivePlayer::playableFor(const PlayingCut& cut, int soundingLength) const noexcept HBA_NONBLOCKING {
    // A live cut reading slower than the recording never catches up with it.
    if (cut.pitched && cut.start == 0 && cut.rate < 1.0)
        return soundingLength;

    return cut.pitched ? playableSamples (soundingLength, cut.rate, std::min (cut.start, capacity), capacity)
                       : soundingLength;
}

void LivePlayer::startBlock(std::span<const Cut> cuts, double newSamplesPerUnit) noexcept HBA_NONBLOCKING {
    startBlock (cuts, newSamplesPerUnit, sourceForNextFrame());
}

void LivePlayer::startBlock(std::span<const Cut> cuts, double newSamplesPerUnit, SourceRegion newSource,
                            double lead) noexcept HBA_NONBLOCKING {
    source = newSource;
    ++blocks;
    transform.reset();
    LC_ASSERT(cuts.size() <= maxCutsPerBlock);
    playingCount = 0;
    current = 0;
    position = 0;
    exactRetime = false;
    samplesPerUnit = newSamplesPerUnit;
    // The first cut starts on this frame, however far within half a frame its place is.
    lead = std::clamp(lead, -0.5 / samplesPerUnit, 0.5 / samplesPerUnit);
    retimedUnits = lead;
    retimedPosition = 0;

    auto units = 0.0;
    auto start = 0;

    for (std::size_t i = 0; i < cuts.size(); ++i)
    {
        const auto& cut = cuts[i];
        units += cut.units;
        const auto end = nearestFrame((units - lead) * samplesPerUnit);
        const auto size = end - start;

        if (size > 0)
        {
            LC_ASSERT(size <= capacity);
            PlayingCut playingCut;
            playingCut.requested = cut;
            playingCut.index = i;
            playingCut.start = start;
            playingCut.size = size;
            playingCut.units = cut.units;
            playingCut.logicalStart = units - cut.units;
            playingCut.gate = cut.gate;
            const auto ratio = std::pow(2.0, cut.cents / 1200.0);
            playingCut.stretched = cut.read != CutRead::tape;
            playingCut.pitched = !playingCut.stretched && tapePitched(cut, i);
            playingCut.rate = cut.read == CutRead::half ? 0.5 : playingCut.pitched ? ratio : 1.0;
            playingCut.pitchRatio = playingCut.stretched ? ratio : 1.0;
            playingCut.playable = playableFor (playingCut, std::min (static_cast<int> (std::lround (size * cut.gate)), size));
            playingCut.soundingFrames = std::min (static_cast<int> (std::lround (size * cut.gate)), size);

            const auto pan = panMatrix(cut.pan, cut.amp);
            playingCut.leftToLeft = pan.ll;
            playingCut.leftToRight = pan.lr;
            playingCut.rightToLeft = pan.rl;
            playingCut.rightToRight = pan.rr;

            if (playingCount < maxCutsPerBlock)
                playing[playingCount++] = playingCut;
        }

        start = end;
    }
}

void LivePlayer::setSamplesPerUnit(double newSamplesPerUnit) noexcept HBA_NONBLOCKING {
    relayout(newSamplesPerUnit, std::nullopt);
}

void LivePlayer::retime(double newSamplesPerUnit, double unitsIntoBlock) noexcept HBA_NONBLOCKING {
    relayout(newSamplesPerUnit, unitsIntoBlock);
}

void LivePlayer::relayout(double newSamplesPerUnit, std::optional<double> unitsIntoBlock) noexcept HBA_NONBLOCKING {
    const auto unchanged = std::abs (newSamplesPerUnit - samplesPerUnit) <= 1.0e-9 * samplesPerUnit;
    const auto exactElapsed = retimedUnits + (position - retimedPosition) / samplesPerUnit;
    // The host's place for the next frame, in the current cut's units, where it disagrees with the count.
    std::optional<double> hostElapsed;
    if (exactRetime && unitsIntoBlock && current < playingCount) {
        const auto said = *unitsIntoBlock - playing[current].logicalStart;
        if (std::abs(said - exactElapsed) * newSamplesPerUnit > 1.0e-3)
            hostElapsed = said;
    }

    // An unchanged tempo the host agrees with re-times nothing: the exact count keeps its last stretch, so how often
    // a host's buffers re-time the block (each render context does) never moves a cut by a rounding.
    if (unchanged && !hostElapsed)
        return;
    if (current >= playingCount) {
        samplesPerUnit = newSamplesPerUnit;
        return;
    }

    // Lay out the rest of the block again in units from the current sample, each
    // cut on the frame nearest its place, so the cuts still add up to the block.
    ++layouts;
    auto& now = playing[current];
    const auto elapsedUnits = hostElapsed ? *hostElapsed : exactRetime ? exactElapsed : position / samplesPerUnit;
    if (exactRetime)
    {
        retimedUnits = elapsedUnits;
        retimedPosition = position;
    }
    const auto samplesFromCutStart = [&](double unitsFromNow) {
        return position + nearestFrame(std::max(unitsFromNow, 0.0) * newSamplesPerUnit);
    };

    const auto soundingUnitsLeft = now.gate * now.units - elapsedUnits;

    if (soundingUnitsLeft > 0.0)
        now.playable = playableFor (now, samplesFromCutStart (soundingUnitsLeft));
    now.soundingFrames = samplesFromCutStart (soundingUnitsLeft);

    auto unitsFromNow = now.units - elapsedUnits;
    auto end = samplesFromCutStart (unitsFromNow);
    now.size = end;

    for (auto i = current + 1; i < playingCount; ++i) {
        auto& cut = playing[i];
        unitsFromNow += cut.units;
        const auto nextEnd = samplesFromCutStart (unitsFromNow);
        cut.start = now.start + end;
        cut.size = nextEnd - end;
        cut.playable = playableFor (cut, std::min (static_cast<int> (std::lround (cut.size * cut.gate)), cut.size));
        cut.soundingFrames = std::min (static_cast<int> (std::lround (cut.size * cut.gate)), cut.size);
        LC_ASSERT(cut.size <= capacity);
        end = nextEnd;
    }

    samplesPerUnit = newSamplesPerUnit;
    skipFinishedCuts();
}

bool LivePlayer::holdCutStart(double unitsIntoBlock, bool readOn) noexcept HBA_NONBLOCKING {
    if (current >= playingCount || position != 0 || playing[current].logicalStart < unitsIntoBlock)
        return false;
    // The cut that played the frame before: past any a faster tempo shrank to nothing.
    auto before = current;
    while (before > 0 && playing[before - 1].size == 0)
        --before;
    if (before == 0)
        return false;
    --before;
    auto& heard = playing[before];
    // Its count at its end: the held cut's, plus its own length.
    retimedUnits += heard.units;
    retimedPosition = heard.size;
    position = heard.size;
    const auto runsOn = readOn && !heard.requested.fade && !heard.transformed && heard.soundingFrames >= heard.size &&
                        heard.playable >= heard.size;
    ++heard.size;
    if (runsOn) {
        ++heard.soundingFrames;
        heard.playable = playableFor(heard, heard.soundingFrames);
    }
    for (auto i = before + 1; i <= current; ++i)
        ++playing[i].start;
    auto& held = playing[current];
    held.size = std::max(held.size - 1, 0);
    held.soundingFrames = std::min(held.soundingFrames, held.size);
    held.playable = std::min(held.playable, held.size);
    current = before;
    return true;
}

void LivePlayer::skipFinishedCuts() noexcept HBA_NONBLOCKING {
    // A faster tempo can shrink what's left of a cut, or a whole cut, to nothing.
    while (current < playingCount && position >= playing[current].size) {
        // Exact: the next cut starts on a whole frame, a fraction of a frame off its place. Carry that into its
        // count, so a re-time inside it lays the rest of the block out from where the block really is.
        const auto carried =
            exactRetime ? retimedUnits + (position - retimedPosition) / samplesPerUnit - playing[current].units : 0.0;
        ++current;
        position = 0;
        retimedUnits = carried;
        retimedPosition = 0;
        transform.reset();
    }
}

SourceRegion LivePlayer::sourceAtFrame(std::int64_t frame) const noexcept HBA_NONBLOCKING {
    return { history.retainedRegion().epoch, frame, capacity };
}

SourceRegion LivePlayer::sourceForNextFrame() const noexcept HBA_NONBLOCKING {
    const auto retained = history.retainedRegion();
    return sourceAtFrame (retained.firstFrame + retained.frameCount);
}

void LivePlayer::resetRendering() noexcept HBA_NONBLOCKING {
    transform.reset();
    playingCount = 0;
    current = 0;
    position = 0;
    retimedUnits = 0.0;
    retimedPosition = 0;
    sourceError = false;
}

void LivePlayer::resetSource() noexcept HBA_NONBLOCKING {
    sourceError = !history.reset();
    rendering.reset();
}

bool LivePlayer::ingestFrame(float left, float right) noexcept HBA_NONBLOCKING {
    if (! history.append ({ left, right }))
        sourceError = true;
    return ! sourceError;
}

std::optional<StereoFrame> LivePlayer::readSourceFrame(double relativeFrame) const noexcept HBA_NONBLOCKING {
    if (! std::isfinite (relativeFrame) || relativeFrame < 0.0 || relativeFrame >= static_cast<double> (source.frameCount))
        return std::nullopt;
    const auto index = static_cast<std::int64_t> (relativeFrame);
    // Validate the double fraction before cubic interpolation; a value below one can round to float 1.0.
    return history.readCubic(source, index, relativeFrame - static_cast<double>(index));
}

std::optional<StereoFrame> LivePlayer::readSourceFrame(SourceRegion region,
                                                       double relativeFrame) const noexcept HBA_NONBLOCKING {
    if (! std::isfinite (relativeFrame) || relativeFrame < 0.0 || relativeFrame >= static_cast<double> (region.frameCount))
        return std::nullopt;
    const auto index = static_cast<std::int64_t> (relativeFrame);
    return history.readCubic(region, index, relativeFrame - static_cast<double>(index));
}

void LivePlayer::process(float& left, float& right) noexcept HBA_NONBLOCKING {
    ingestFrame (left, right);
    renderFrame (left, right);
}

void LivePlayer::advanceToUnits(double logicalUnits) noexcept HBA_NONBLOCKING {
    while (current < playingCount && logicalUnits >= playing[current].logicalStart + playing[current].units) {
        ++current;
        position = 0;
        retimedUnits = 0.0;
        retimedPosition = 0;
        transform.reset();
    }
}

int LivePlayer::currentSoundingFrames() const noexcept HBA_NONBLOCKING {
    return current < playingCount ? playing[current].soundingFrames : 0;
}

void LivePlayer::markCurrentTransformDecided() noexcept HBA_NONBLOCKING {
    if (current < playingCount && position == 0)
        playing[current].transformDecided = true;
}

bool LivePlayer::setCurrentTransform(SourceRegion completeFixedSpan, bool reverse) noexcept HBA_NONBLOCKING {
    if (current >= playingCount || position != 0 || playing[current].transformDecided || sourceError ||
        completeFixedSpan.frameCount > capacity || !sourceAvailable(completeFixedSpan))
        return false;
    auto& cut = playing[current];
    const auto required = requiredSourceFrames (cut.soundingFrames, cut.rate, capacity);
    if (! required || completeFixedSpan.frameCount < *required)
        return false;
    transform = Transform { completeFixedSpan, cut.rate, cut.soundingFrames, reverse };
    cut.transformDecided = true;
    cut.transformed = true;
    return true;
}

bool LivePlayer::sourceAvailable(SourceRegion completeFixedSpan) const noexcept HBA_NONBLOCKING {
    return history.isAvailable (completeFixedSpan);
}

SourceRegion LivePlayer::retainedSource() const noexcept HBA_NONBLOCKING { return history.retainedRegion(); }

void LivePlayer::retimeMusicalCut(int samplesToEnd, int samplesToGate,
                                  std::int64_t renderedExclusiveEnd) noexcept HBA_NONBLOCKING {
    if (current >= playingCount)
        return;
    auto& cut = playing[current];
    cut.size = position + std::max (samplesToEnd, 1);
    const auto sounding = position + std::max (samplesToGate, 0);
    const auto progress = renderedExclusiveEnd - source.firstFrame;
    const auto recordedAtStart = static_cast<int> (std::clamp<std::int64_t> (progress - position - 1, 0, capacity));
    cut.playable = cut.pitched ? (cut.start == 0 && cut.rate < 1.0 ? sounding : playableSamples (sounding, cut.rate, recordedAtStart, capacity))
                               : std::min (sounding, capacity);
    cut.soundingFrames = sounding;
}

std::optional<LivePlayer::Tail> LivePlayer::tail() const noexcept HBA_NONBLOCKING {
    if (transform)
        return std::nullopt;
    return tail (current, position);
}

std::optional<LivePlayer::Tail> LivePlayer::tail(std::size_t index, int from) const noexcept HBA_NONBLOCKING {
    if (index >= playingCount || playing[index].playable < std::min(from + 1, playing[index].size))
        return std::nullopt;
    const auto& cut = playing[index];
    Tail tail;
    tail.source = source;
    tail.rate = cut.rate;
    tail.stretched = cut.stretched ? serialOf(index) : 0;
    tail.position = static_cast<double> (from) * tail.rate;
    tail.ll = cut.leftToLeft;
    tail.lr = cut.leftToRight;
    tail.rl = cut.rightToLeft;
    tail.rr = cut.rightToRight;
    return tail;
}

bool LivePlayer::Tail::next(LivePlayer& player, float& left, float& right) noexcept HBA_NONBLOCKING {
    left = right = 0.0f;
    if (ll == 0.0f && lr == 0.0f && rl == 0.0f && rr == 0.0f)
        return true;
    std::optional<StereoFrame> frame;
    if (stretched == 0)
        frame = player.readSourceFrame(source, position);
    else if (auto* voice = player.voicePlaying(stretched))
        frame = voice->next(player.history, player.recordedEnd());
    if (! frame)
        return false;
    position += rate;
    left = ll * frame->left + rl * frame->right;
    right = lr * frame->left + rr * frame->right;
    return true;
}

void LivePlayer::advanceFrame(bool advanceBySamples) noexcept HBA_NONBLOCKING {
    if (current >= playingCount)
        return;
    ++position;
    if (advanceBySamples)
        skipFinishedCuts();
}

LivePlayer::Envelope LivePlayer::currentEnvelope() const noexcept HBA_NONBLOCKING {
    if (current >= playingCount)
        return {};
    const auto& cut = playing[current];
    Envelope env;
    env.frames = transform ? std::min(std::min(cut.soundingFrames, cut.size), transform->outputFrames) : cut.playable;
    if (!cut.requested.fade)
        return env;
    env.curve = envelopeCurve;
    env.attack = attackSamples;
    env.release = releaseSamples;
    if (!crossfadeBoundaries || transform) {
        env.attack = std::max(env.attack, declickSamples);
        env.release = std::max(env.release, declickSamples);
    } else if (env.frames < cut.size) {
        // Gated or pitch-truncated cuts end in silence before the next cut.
        env.release = std::max(env.release, declickSamples);
    }
    return env;
}

std::int64_t LivePlayer::recordedEnd() const noexcept HBA_NONBLOCKING {
    const auto retained = history.retainedRegion();
    const auto end = retained.firstFrame + retained.frameCount;
    return rendering ? std::min(end, *rendering + 1) : end;
}

StretchVoice* LivePlayer::voicePlaying(std::uint64_t serial) noexcept HBA_NONBLOCKING {
    for (std::size_t i = 0; i < voices->size(); ++i)
        if (voiceCut[i] == serial)
            return &(*voices)[i];
    return nullptr;
}

// The next frame of a stretched cut. It takes the voice the cut before it isn't fading out on.
std::optional<StereoFrame> LivePlayer::readStretched() noexcept HBA_NONBLOCKING {
    const auto serial = serialOf(current);
    auto* voice = voicePlaying(serial);
    if (voice == nullptr) {
        lastVoice = (lastVoice + 1) % voices->size();
        voiceCut[lastVoice] = serial;
        voice = &(*voices)[lastVoice];
        const auto& cut = playing[current];
        StretchVoice::Read read{source, position * cut.rate, cut.rate, cut.pitchRatio, cut.start == 0 && !transform};
        if (transform) {
            read.source = transform->source;
            if (transform->reverse) {
                read.from = static_cast<double>(transform->source.frameCount - 1) - read.from;
                read.speed = -read.speed;
            }
        }
        voice->start(read);
    }
    return voice->next(history,
                       transform ? transform->source.firstFrame + transform->source.frameCount : recordedEnd());
}

void LivePlayer::renderFrame(float& left, float& right, bool advanceBySamples) noexcept HBA_NONBLOCKING {
    if (current >= playingCount) {
        left = 0.0f;
        right = 0.0f;
        return;
    }

    const auto& cut = playing[current];
    auto outLeft = 0.0f;
    auto outRight = 0.0f;
    const auto env = currentEnvelope();

    if (position < env.frames) {
        float inLeft;
        float inRight;

        std::optional<StereoFrame> frame;
        if (cut.stretched)
            frame = readStretched();
        else if (transform) {
            if (const auto coordinate = readCoordinate (position, transform->rate, transform->source.frameCount, transform->reverse);
                coordinate && sourceAvailable (transform->source))
                frame = history.readCubic(transform->source, coordinate->index, coordinate->fraction);
        } else {
            frame = readSourceFrame(static_cast<double>(position) * cut.rate);
        }
        if (! frame)
        {
            sourceError = true;
            left = right = 0.0f;
            return;
        }
        inLeft = frame->left;
        inRight = frame->right;

        const float envelope = lc::sliceEnvelope(position, env.attack, env.release, env.frames, env.curve);
        outLeft = envelope * (cut.leftToLeft * inLeft + cut.rightToLeft * inRight);
        outRight = envelope * (cut.leftToRight * inLeft + cut.rightToRight * inRight);
    }

    left = outLeft;
    right = outRight;
    ++position;
    if (advanceBySamples)
        skipFinishedCuts();
}

} // namespace livecut::engine
