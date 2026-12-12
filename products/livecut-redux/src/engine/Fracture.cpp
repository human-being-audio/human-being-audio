// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/Fracture.h"
#include "engine/RealtimeAssert.h"
#include "engine/LivePlayer.h"

#include <hba/dsp/extrema_ola.h>

#include <algorithm>
#include <bit>
#include <cassert>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace livecut::engine
{
namespace
{
constexpr auto pi = std::numbers::pi;
}

double fractureDraw(const CutIdentity& id, std::uint64_t tag, std::uint64_t ordinal) noexcept HBA_NONBLOCKING {
    auto result = mix64(id.seed + UINT64_C(0x9e3779b97f4a7c15));
    const auto add = [&result](std::uint64_t value) noexcept { result = mix64(result ^ mix64(value)); };
    add (static_cast<std::uint64_t> (id.phraseBar));
    add (std::bit_cast<std::uint64_t> (std::fpclassify(id.blockStartUnits)==FP_ZERO ? 0.0 : id.blockStartUnits));
    add (std::bit_cast<std::uint64_t> (std::fpclassify(id.cutStartUnits)==FP_ZERO ? 0.0 : id.cutStartUnits));
    add (id.cutIndex);
    add (id.cutCount);
    return static_cast<double>(mix64(result ^ tag ^ mix64(ordinal)) >> 11) * 0x1p-53;
}

void TapeTrajectory::start(double a, double b, int length, FractureParameters::Tape::Curve shape,
                           double startPhase) noexcept HBA_NONBLOCKING {
    landing = false;
    LC_ASSERT(std::isfinite(a) && a >= 0 && a <= 1 && std::isfinite(b) && b >= 0 && b <= 1);
    LC_ASSERT(std::isfinite(startPhase) && startPhase >= 0 && startPhase < 1);
    from = a;
    to = b;
    frames = std::max (length,1);
    curve = shape;
    phase = shape == FractureParameters::Tape::Curve::quadratic ? startPhase : 0.0;
}

bool TapeTrajectory::canLand(double lag, double speed, int length) noexcept HBA_NONBLOCKING {
    return 4.0 * std::max (lag, 0.0) + std::max (length, 1) * (1.0 - speed) >= 0.0;
}

void TapeTrajectory::land(double lag, double speed, int length) noexcept HBA_NONBLOCKING {
    LC_ASSERT(canLand(lag, speed, length));
    from = 0.0;
    to = 1.0;
    frames = std::max (length, 1);
    curve = FractureParameters::Tape::Curve::catchUp;
    phase = 0.0;
    landing = true;
    landLag = std::max (lag, 0.0);
    // lag (1) = a + b, and the speed 1 - d lag / dn = 1 + (3a + 4b) / frames at w = 1.
    landA = 4.0 * landLag + frames * (1.0 - speed);
    landB = landLag - landA;
}

double TapeTrajectory::phaseAt(int frame) const noexcept HBA_NONBLOCKING {
    const auto u = frames == 1 ? (frame <= 0 ? 0.0 : 1.0) : std::clamp (static_cast<double> (frame) / (frames - 1), 0.0, 1.0);
    return phase + (1.0 - phase) * u;
}

double TapeTrajectory::speed(int frame) const noexcept HBA_NONBLOCKING {
    if (landing)
    {
        const auto w = 1.0 - std::clamp (static_cast<double> (frame) / frames, 0.0, 1.0);
        return std::max (0.0, 1.0 + w * w * (3.0 * landA + 4.0 * landB * w) / frames);
    }
    if (curve == FractureParameters::Tape::Curve::catchUp)
    {
        const auto w = 1.0 - std::clamp (static_cast<double> (frame) / frames, 0.0, 1.0);
        return from + (to - from) * (1.0 + w * w * (3.0 - 4.0 * w));
    }
    if (frames == 1)
        return frame <= 0 ? from : to;
    const auto u = std::clamp (static_cast<double> (frame) / (frames-1),0.0,1.0);
    const auto along = phase + (1.0 - phase) * u;
    const auto shape = curve == FractureParameters::Tape::Curve::linear ? u
                     : curve == FractureParameters::Tape::Curve::quadratic ? along*along : u*u*(3-2*u);
    return std::clamp (from + (to-from)*shape,0.0,1.0);
}

double TapeTrajectory::position(int frame) const noexcept HBA_NONBLOCKING {
    if (landing)
    {
        // Relative to where it was re-timed: the frames played, less the lag left, plus the lag it had.
        const auto n = static_cast<double> (std::clamp (frame, 0, frames));
        const auto w = 1.0 - n / frames;
        const auto lag = std::max (0.0, w * w * w * (landA + landB * w));
        return n - lag + landLag + std::max (frame - frames, 0);
    }
    if (curve == FractureParameters::Tape::Curve::catchUp)
    {
        // n - n w^3 is the integral 3u^2 - 3u^3 + u^4 scaled to frames, written so
        // that rounding can never put it ahead of frame n.
        const auto n = static_cast<double> (std::clamp (frame, 0, frames));
        const auto w = 1.0 - n / frames;
        return from * n + (to - from) * (n - n * w * w * w) + std::max (frame - frames, 0) * to;
    }
    const auto n = static_cast<double> (std::clamp (frame,0,frames));
    if (frames == 1)
        return n*from + std::max (frame-frames,0)*to;
    const auto d = static_cast<double> (frames-1);
    const auto sum1 = n*(n-1)/2;
    const auto sum2 = n*(n-1)*(2*n-1)/6;
    const auto sum3 = sum1*sum1;
    // From a phase p, the quadratic sums (p + q k)^2 with q = (1 - p) / d.
    const auto q = (1.0 - phase) / d;
    const auto shapeSum = curve == FractureParameters::Tape::Curve::linear ? sum1/d
                        : curve == FractureParameters::Tape::Curve::quadratic
                            ? (phase == 0.0 ? sum2/(d*d) : n*phase*phase + 2.0*phase*q*sum1 + q*q*sum2)
                        : 3*sum2/(d*d)-2*sum3/(d*d*d);
    return std::max (0.0,n*from+(to-from)*shapeSum) + std::max (frame-frames,0)*to;
}

std::int64_t TapeTrajectory::sourceFrames() const noexcept HBA_NONBLOCKING {
    return static_cast<std::int64_t> (std::ceil (position (frames-1)))+1;
}

namespace
{
constexpr double beatTolerance = 1.0e-9;
constexpr std::uint64_t tapeStopTag = 0x5441504553544f50ULL; // "TAPESTOP"

std::int64_t floorMod(std::int64_t value, std::int64_t divisor) noexcept HBA_NONBLOCKING {
    return ((value % divisor) + divisor) % divisor;
}

bool isBarLine(double beat, double beatsPerBar) noexcept HBA_NONBLOCKING { return beat >= beatsPerBar - beatTolerance; }

// The candidate end before (bar, beat): the whole beat before it, or the bar line before that.
void previousEnd(std::int64_t& bar, double& beat, double beatsPerBar) noexcept HBA_NONBLOCKING {
    const auto whole = std::ceil (beat - beatTolerance) - 1.0;
    if (whole >= 1.0 - beatTolerance)
        beat = whole;
    else
    {
        --bar;
        beat = beatsPerBar;
    }
}
} // namespace

int tapeStopLevel(std::int64_t bar, double beat, double beatsPerBar) noexcept HBA_NONBLOCKING {
    if (isBarLine (beat, beatsPerBar))
        return floorMod (bar + 1, 4) == 0 ? 0 : floorMod (bar + 1, 2) == 0 ? 1 : 2;
    return std::llround (beat) % 2 == 0 ? 3 : 4;
}

bool tapeStopEnds(std::uint32_t seed, double density, std::int64_t bar, double beat,
                  double beatsPerBar) noexcept HBA_NONBLOCKING {
    const auto level = tapeStopLevel (bar, beat, beatsPerBar);
    const auto chance = std::clamp (density + 1.0 - level, 0.0, 1.0);
    const auto at = isBarLine (beat, beatsPerBar) ? beatsPerBar : static_cast<double> (std::llround (beat));
    return fractureDraw ({ seed, bar, 0.0, at, 0, 1 }, tapeStopTag) < chance;
}

double tapeStopBeats(const FractureParameters::Tape& tape, std::uint32_t seed, std::int64_t bar, double beat,
                     double beatsPerBar) noexcept HBA_NONBLOCKING {
    auto gap = 2.0 * beatsPerBar;
    auto earlierBar = bar;
    auto earlierBeat = beat;
    auto distance = 0.0;
    while (true)
    {
        const auto fromBar = earlierBar;
        const auto fromBeat = earlierBeat;
        previousEnd (earlierBar, earlierBeat, beatsPerBar);
        distance += fromBar == earlierBar ? fromBeat - earlierBeat : fromBeat;
        if (distance >= 2.0 * beatsPerBar - beatTolerance)
            break;
        if (tapeStopEnds (seed, tape.stopDensity, earlierBar, earlierBeat, beatsPerBar))
        {
            gap = distance;
            break;
        }
    }
    return std::min(static_cast<double>(tape.stopBeats), std::min(beatsPerBar, gap / 2.0));
}

bool layOutTapeStops(const FractureParameters::Tape& tape, std::uint32_t seed, std::int64_t bar, double fromBeat,
                     double beatsPerBar, double unitsPerBeat, double blockUnits, bool spinUpFirst,
                     CutList& cuts) noexcept HBA_NONBLOCKING {
    LC_ASSERT(tape.stopBeats > 0.0f);
    cuts.clear();
    const auto end = fromBeat + blockUnits / unitsPerBeat;
    auto at = fromBeat;
    auto done = 0.0;
    const auto add = [&] (TapeMotion motion, double until)
    {
        Cut cut;
        cut.units = (until - at) * unitsPerBeat;
        cut.tape = motion;
        cuts.push_back (cut);
        done += cut.units;
        at = until;
    };

    if (spinUpFirst)
        add (TapeMotion::spinUp, std::min (fromBeat + tapeSpinUpBeats, end));
    auto endsInStop = false;
    for (auto beat = std::floor (fromBeat + beatTolerance) + 1.0; ; beat += 1.0)
    {
        const auto stopEnd = std::min (beat, beatsPerBar);
        if (stopEnd > end + beatTolerance)
            break;
        // Room for a play, the stop and its spin-up, and the block's last play.
        if (cuts.size() + 4 > maxCutsPerBlock)
            break;
        if (tapeStopEnds (seed, tape.stopDensity, bar, stopEnd, beatsPerBar))
        {
            const auto stopStart = stopEnd - tapeStopBeats (tape, seed, bar, stopEnd, beatsPerBar);
            // A stop with no length (a stopBeats of 0) is no stop at all.
            if (stopStart >= at - beatTolerance && stopStart < stopEnd - beatTolerance)
            {
                if (stopStart > at + beatTolerance)
                    add (TapeMotion::play, stopStart);
                add (TapeMotion::stop, stopEnd);
                if (stopEnd < end - beatTolerance)
                    add (TapeMotion::spinUp, std::min (stopEnd + tapeSpinUpBeats, end));
                else
                    endsInStop = true;
            }
        }
        if (stopEnd >= beatsPerBar - beatTolerance)
            break;
    }
    if (at < end - beatTolerance)
        add (TapeMotion::play, end);
    // The last cut takes the exact remainder, so the cuts sum to the block.
    cuts.back().units += blockUnits - done;
    return endsInStop;
}

TapeCurve tapeCurveFor(const FractureParameters::Tape& tape, TapeMotion motion,
                       std::uint64_t ordinal) noexcept HBA_NONBLOCKING {
    using Curve = FractureParameters::Tape::Curve;
    switch (motion)
    {
        case TapeMotion::play: return { 1.0, 1.0, Curve::linear };
        case TapeMotion::stop: return { 1.0, 0.0, Curve::quadratic };
        case TapeMotion::spinUp: return { 0.0, 1.0, Curve::catchUp };
        case TapeMotion::cycle: break;
    }
    double start = tape.startSpeed, end = tape.endSpeed;
    if (tape.alternate && (ordinal % 2) != 0)
        std::swap (start, end);
    return { start, end, tape.curve };
}

int GrainResampler::bucketFor(double rate) noexcept HBA_NONBLOCKING {
    LC_ASSERT(std::isfinite(rate) && rate >= 0.125 - 1e-9 && rate <= 8.0 + 1e-9);
    return std::clamp (static_cast<int> (std::ceil (8*std::log2 (std::max (1.0,rate))-1e-12)),0,bucketCount-1);
}

int GrainResampler::tapsFor(double rate) noexcept HBA_NONBLOCKING {
    const auto bucketRate = std::exp2 (bucketFor (rate)/8.0);
    return std::max (32,2*static_cast<int> (std::ceil (12*bucketRate-1e-12)));
}

struct GrainResampler::KernelBank {
    KernelBank();
    std::array<std::size_t, bucketCount> offsets{};
    std::vector<float> coefficients;
};

GrainResampler::KernelBank::KernelBank() {

    std::size_t total = 0;
    for (int b=0;b<bucketCount;++b)
        total += static_cast<std::size_t> ((phaseCount+1)*tapsFor (std::exp2(b/8.0)));
    coefficients.reserve (total);
    for (int b=0;b<bucketCount;++b)
    {
        offsets[static_cast<std::size_t>(b)] = coefficients.size();
        const auto rate = std::exp2 (b/8.0);
        const auto taps = tapsFor(rate);
        const auto cutoff = 0.4/rate;
        for (int p=0;p<=phaseCount;++p)
        {
            const auto fraction = static_cast<double>(p)/phaseCount;
            const auto start = coefficients.size();
            auto sum = 0.0;
            for (int j=0;j<taps;++j)
            {
                const auto x = j-(taps/2-1)-fraction;
                const auto window = .42+.5*std::cos(pi*x/(taps/2))+.08*std::cos(2*pi*x/(taps/2));
                const auto sinc = std::abs(x)<1e-12 ? 2*cutoff : std::sin(2*pi*cutoff*x)/(pi*x);
                coefficients.push_back(static_cast<float>(sinc*window));
                sum += sinc*window;
            }
            for (auto i=start;i<coefficients.size();++i)
                coefficients[i]=static_cast<float>(coefficients[i]/sum);
        }
    }
}

void GrainResampler::prepare() {
    // The table depends only on the fixed phase and rate buckets. First-use construction stays off the audio thread.
    static const KernelBank kernels;
    bank = &kernels;
}

std::span<const float> GrainResampler::coefficientsFor(double rate, int phase) const noexcept HBA_NONBLOCKING {
    LC_ASSERT(phase >= 0 && phase <= phaseCount && bank != nullptr);
    const auto taps=tapsFor(rate);
    return {bank->coefficients.data() + bank->offsets[static_cast<std::size_t>(bucketFor(rate))] +
                static_cast<std::size_t>(phase * taps),
            static_cast<std::size_t>(taps)};
}

GrainResampler::Kernel GrainResampler::kernelFor(double rate) const noexcept HBA_NONBLOCKING {
    LC_ASSERT(bank != nullptr);
    const auto taps=tapsFor(rate);
    return {bank->coefficients.data() + bank->offsets[static_cast<std::size_t>(bucketFor(rate))], taps, taps / 2 - 1};
}

std::optional<StereoFrame> GrainResampler::read(const AudioHistory& history, SourceRegion source, double position,
                                                double rate) const noexcept HBA_NONBLOCKING {
    return read(history, source, position, kernelFor(rate));
}

std::optional<StereoFrame> GrainResampler::read(const AudioHistory& history, SourceRegion source, double position,
                                                Kernel kernel) const noexcept HBA_NONBLOCKING {
    if (!std::isfinite(position) || position<0 || position>=static_cast<double>(source.frameCount))
        return std::nullopt;
    const auto index=static_cast<std::int64_t>(position);
    const auto phase=(position-static_cast<double>(index))*phaseCount;
    const auto row=static_cast<int>(phase);
    const auto mix=static_cast<float>(phase-row);
    const auto* a=kernel.coefficients+row*kernel.taps;
    const auto* b=a+kernel.taps;
    const auto window = history.readWindow(source, index - kernel.leftGuard, static_cast<std::size_t>(kernel.taps));
    if(!window)
        return std::nullopt;
    StereoFrame out {};
    auto tap=std::size_t{0};
    const auto accumulate=[&](std::span<const StereoFrame> frames)
    {
        for(const auto& sample:frames)
        {
            const auto coefficient=a[tap]+mix*(b[tap]-a[tap]);
            out.left+=coefficient*sample.left;
            out.right+=coefficient*sample.right;
            ++tap;
        }
    };
    accumulate(window->first);
    accumulate(window->second);
    return out;
}

void FractureReader::prepare (double rate)
{
    assert(std::isfinite(rate) && rate>=1000 && rate<=384000);
    sampleRate=rate;
    resampler.prepare();
    transient.prepare(rate);
    lowCoef = 1 - std::exp(-2 * pi * 210.0 / rate);
    strikeFrames = static_cast<int>(std::ceil(.008 * rate));
    // An 8x voice gains seven frames per tick. A slower one loses at most one.
    const auto capacity =
        std::ceil(.250 * rate) + std::ceil(.006 * rate) + 7 * std::ceil(.160 * rate) + GrainResampler::maximumTaps;
    if (!tails.prepare(static_cast<std::size_t>(capacity)))
        throw std::length_error("Grain history exceeds the supported sample rate");
    reset();
}

void FractureReader::reset() noexcept HBA_NONBLOCKING {
    state={};
    voices={};
    admitted=false;
    firstReady=-1;
    nextGrain=0;
}

void FractureReader::setParameters(const FractureParameters& p) noexcept HBA_NONBLOCKING {
    parameters=p;
    if(p.procedure==FractureProcedure::classic)
    {
        state.family=p.procedure;
        state.state=FractureState::off;
        state.activeVoices=0;
        voices={};
    }
}

void FractureReader::startCut(const FractureCutContext& cut) noexcept HBA_NONBLOCKING {
    context=cut;
    state.family=parameters.procedure;
    state.source=cut.source;
    state.transportEpoch=cut.transportEpoch;
    state.activeVoices=0;
    state.tapeSpeed=0;
    state.state=parameters.procedure==FractureProcedure::classic ? FractureState::off : FractureState::waiting;
    voices={};
    admitted=false;
    firstReady=-1;
    nextGrain=0;
    tapeSegmentAge=0;
    nextAge=0;
    tapeBase=0;
    cutPan = panMatrix(cut.cut.pan, cut.cut.amp);
    if (parameters.procedure == FractureProcedure::grainCut) {
        if (!tails.reset()) {
            fail(FractureState::capacityError);
            return;
        }
        transient.reset();
        lowL = lowR = 0;
        grainFrames = std::max(2, static_cast<int>(std::lround(parameters.grain.sizeMs * sampleRate / 1000)));
        spreadFrames = static_cast<int>(std::lround(parameters.grain.positionSpreadMs * sampleRate / 1000));
        // Reserve one millisecond of pitched audio plus its FIR support before
        // starting the tail clock. An extreme pitch never queues overdue grains.
        const auto fastest = std::exp2((cut.cut.cents + parameters.grain.pitchSpreadCents) / 1200.0);
        const int lead = GrainResampler::tapsFor(fastest) - 1 +
                         static_cast<int>(std::ceil(std::max(0.0, fastest - 1.0) * .001 * sampleRate));
        tailStart =
            std::max(lead, static_cast<int>(std::lround(static_cast<double>(grainFrames) / parameters.grain.density)));
        due = 0;
        direction = fractureDraw(cut.identity, 0x475049544348ULL) < .5 ? -1.0f : 1.0f;
        return;
    }
    const auto speeds = tapeCurveFor (parameters.tape, cut.cut.tape, context.ordinal);
    tape.start (speeds.from, speeds.to, cut.outputFrames, speeds.curve);
}

void FractureReader::fail(FractureState reason) noexcept HBA_NONBLOCKING {
    state.state=reason;
    state.activeVoices=0;
    voices={};
}

void FractureReader::retimeTape(int age, int remainingFrames) noexcept HBA_NONBLOCKING {
    const auto speeds = tapeCurveFor (parameters.tape, context.cut.tape, context.ordinal);
    if (parameters.procedure != FractureProcedure::tapeCut || context.completeSource)
        return;
    const auto position=tapeBase+tape.position(age-tapeSegmentAge);
    const auto speed=tape.speed(age-tapeSegmentAge);
    const auto phase=tape.phaseAt(age-tapeSegmentAge);
    if (speeds.curve == FractureParameters::Tape::Curve::catchUp)
    {
        // A spin-up lands on the track at the cut's new end, from the lag and
        // speed it has now. A motion reads from the frame it starts on, so the
        // track is at `age`. A longer cut it can't land in without reading ahead
        // keeps its frames, lands sooner and plays on at speed 1.
        const auto lag = static_cast<double> (age) - position;
        const auto frames = std::max (remainingFrames, 1);
        if (! TapeTrajectory::canLand (lag, speed, frames))
            return;
        tapeBase=position;
        tapeSegmentAge=age;
        tape.land (lag, speed, frames);
        return;
    }
    tapeBase=position;
    tapeSegmentAge=age;
    // A brake carries on along its curve from where it is, over the new length.
    if (speeds.curve == FractureParameters::Tape::Curve::quadratic && phase < 1.0)
        tape.start (speeds.from, speeds.to, remainingFrames, speeds.curve, phase);
    else
        tape.start (speed, speeds.to, remainingFrames, speeds.curve);
}

std::optional<TapeTail> FractureReader::tail() const noexcept HBA_NONBLOCKING {
    if (parameters.procedure != FractureProcedure::tapeCut || context.cut.tape == TapeMotion::cycle
        || state.state != FractureState::playing)
        return std::nullopt;
    TapeTail tail;
    tail.source = context.source;
    tail.trajectory = tape;
    tail.base = tapeBase;
    tail.age = nextAge;
    tail.segmentAge = tapeSegmentAge;
    tail.pan = cutPan;
    return tail;
}

bool FractureReader::motionUnfinished() const noexcept HBA_NONBLOCKING {
    if (parameters.procedure != FractureProcedure::tapeCut || state.state != FractureState::playing
        || nextAge >= context.outputFrames)
        return false;
    // A stop with only its silent last frame left has nothing to fade.
    return context.cut.tape == TapeMotion::spinUp
        || (context.cut.tape == TapeMotion::stop && tape.speed (nextAge - tapeSegmentAge) > 0.0);
}

bool TapeTail::next(const LivePlayer& player, float& left, float& right) noexcept HBA_NONBLOCKING {
    const auto local = age - segmentAge;
    const auto speed = trajectory.speed (local);
    const auto position = base + trajectory.position (local);
    ++age;
    left = right = 0.0f;
    if (speed <= 0)
        return true;
    const auto frame = player.readSourceFrame (source, position);
    if (! frame)
        return false;
    const auto gain = static_cast<float> (std::sqrt (std::min (speed, 1.0)));
    left = gain * (pan.ll * frame->left + pan.rl * frame->right);
    right = gain * (pan.lr * frame->left + pan.rr * frame->right);
    return true;
}

namespace {
// WSOLA on the part of the overlap already recorded. For equal playback
// speeds the same displacement aligns the entire splice. A stereo dot product
// also works on side-only audio, and the two channels can never drift apart.
int matchTail(const AudioHistory& history, int reference, int target, int latest, int radius,
              int guard) noexcept HBA_NONBLOCKING {
    constexpr int taps = 32;
    const int stride = std::max(1, radius / (2 * taps));
    const int past = (taps - 1) * stride;
    const auto region = history.retainedRegion();
    const int first = static_cast<int>(region.firstFrame);
    const int lo = std::max(first + std::max(guard, past), target - radius);
    const int hi = std::min(latest, target + radius);
    if (reference < first + past || reference >= first + region.frameCount || hi <= lo)
        return target;
    const auto data = history.readWindow(region, 0, static_cast<std::size_t>(region.frameCount));
    LC_ASSERT(data);
    const auto at = [&](int i) {
        const auto index = static_cast<std::size_t>(i - first);
        return index < data->first.size() ? data->first[index] : data->second[index - data->first.size()];
    };
    auto best = target;
    auto score = .65;
    const auto probe = [&](int pos) {
        double xy = 0, xx = 0, yy = 0;
        for (int k = 0; k <= past; k += stride) {
            const auto a = at(reference - k);
            const auto b = at(pos - k);
            xy += a.left * b.left + a.right * b.right;
            xx += a.left * a.left + a.right * a.right;
            yy += b.left * b.left + b.right * b.right;
        }
        const auto correlation = xy / std::sqrt(xx * yy + 1e-24);
        if (correlation > score) {
            score = correlation;
            best = pos;
        }
    };
    const int coarse = std::max(1, (hi - lo) / 32);
    for (int pos = lo; pos <= hi; pos += coarse)
        probe(pos);
    for (int step = coarse; step > 1;) {
        step = (step + 1) / 2;
        const int centre = best;
        probe(std::max(lo, centre - step));
        probe(std::min(hi, centre + step));
    }
    return best;
}
} // namespace

bool FractureReader::launch(int age) noexcept HBA_NONBLOCKING {
    auto chosen = std::find_if(voices.begin(), voices.end(), [](const Voice& v) { return !v.active; });
    if (chosen == voices.end()) {
        fail(FractureState::capacityError);
        return false;
    }
    // A centred strike, then a four-step figure around the cut's pitch. The seed
    // chooses which way it leans. Both channels follow the same read head.
    const auto& p = parameters.grain;
    const auto step = direction * p.steps[nextGrain % p.steps.size()];
    auto& v = *chosen;
    const auto cents = nextGrain == 0 ? 0.0 : context.cut.cents + step * p.pitchSpreadCents;
    v.rate = std::exp2(cents / 1200);
    v.kernel = resampler.kernelFor(v.rate);
    v.length = grainFrames;
    // Reserve the sinc guards and the distance a rising grain will catch up.
    // Early grains end at the write head even when asked to climb three octaves.
    const bool unity = v.rate == 1.0;
    const int room = age - (unity ? 0 : v.kernel.taps - 1);
    LC_ASSERT(room >= 0);
    const auto advance = std::max(0.0, v.rate - 1.0);
    if (advance * (v.length - 1) > room)
        v.length = 1 + static_cast<int>(room / advance);
    const int spare = std::max(0, room - static_cast<int>(std::ceil((v.length - 1) * advance)));
    // Alternate a throw from the body of the hit with a shorter answer.
    const int reach = std::min(spreadFrames, std::max(0, spare - strikeFrames));
    const int scatter = static_cast<int>(p.reach(step) * static_cast<float>(reach));
    const int latest = spare + (unity ? 0 : v.kernel.leftGuard);
    v.sourceOffset = latest - scatter;
    if (!unity || scatter != 0) {
        const Voice* previous = nullptr;
        for (const auto& other : voices)
            if (other.active && (!previous || other.age < previous->age))
                previous = &other;
        if (previous && previous->rate == v.rate) {
            const auto reference = static_cast<int>(std::lround(previous->sourceOffset + previous->age * v.rate));
            v.sourceOffset = matchTail(tails, reference, latest - scatter, latest, static_cast<int>(.006 * sampleRate),
                                       unity ? 0 : v.kernel.leftGuard);
        }
    }
    v.age = 0;
    v.active = true;
    const float pan = std::clamp(context.cut.pan + step * p.panSpread, -1.0f, 1.0f);
    v.pan = panMatrix(pan, context.cut.amp);
    due = tailStart + static_cast<int>(std::lround(static_cast<double>(nextGrain) * grainFrames / p.density));
    ++nextGrain;
    ++state.grainsLaunched;
    return true;
}

bool FractureReader::playGrains(StereoFrame input, int age, float& left, float& right) noexcept HBA_NONBLOCKING {
    // Record only the upper body. The attack and bass play once, and a later
    // ghost note closes the return as well as staying out of subsequent grains.
    double tl, tr, bl, br;
    constexpr double sensitivity = .3;
    const auto mask = transient.process(input.left, input.right, 1, sensitivity, tl, tr, bl, br);
    // Close both the recorder and return on the crest. The smoothed mask
    // holds them back through the rest of the strike.
    const auto protect = std::max(mask * mask, hba::dsp::TransientSplit::maskTarget(transient.ratio(), sensitivity));
    const auto open =
        lc::sliceAttackRamp(static_cast<double>(age - strikeFrames) / strikeFrames, lc::SliceCurve::smooth);
    const auto amount = static_cast<float>(open * (1 - protect));
    lowL += lowCoef * (input.left - lowL);
    lowR += lowCoef * (input.right - lowR);
    const StereoFrame band{amount * static_cast<float>(input.left - lowL),
                           amount * static_cast<float>(input.right - lowR)};
    if (!tails.append(band)) {
        fail(FractureState::capacityError);
        return false;
    }
    if (age >= due && !launch(age))
        return false;
    const auto region = tails.retainedRegion();
    const auto refL = cutPan.ll * band.left + cutPan.rl * band.right;
    const auto refR = cutPan.lr * band.left + cutPan.rr * band.right;
    float sum = 0, power = 0, deltaL = 0, deltaR = 0;
    state.activeVoices = 0;
    for (auto& v : voices) {
        if (!v.active)
            continue;
        const auto pos = v.sourceOffset + v.age * v.rate - static_cast<double>(region.firstFrame);
        const auto sample = v.rate == 1.0 ? tails.read(region, static_cast<std::int64_t>(pos))
                                          : resampler.read(tails, region, pos, v.kernel);
        if (!sample) {
            fail(FractureState::sourceLost);
            return false;
        }
        const float w = static_cast<float>(hba::dsp::adaptiveGrainWindow(static_cast<double>(v.age) / v.length, .5));
        deltaL += w * (v.pan.ll * sample->left + v.pan.rl * sample->right - refL);
        deltaR += w * (v.pan.lr * sample->left + v.pan.rr * sample->right - refR);
        sum += w;
        power += w * w;
        v.active = ++v.age < v.length;
        state.activeVoices += v.active ? 1 : 0;
    }
    const float mix = amount / std::max(1.0f, sum);
    const auto lift = std::min(1.0f, static_cast<float>(spreadFrames) / static_cast<float>(grainFrames));
    // Coherent grains need unity-sum windows. A wider spread moves partway
    // towards power normalization to keep unrelated tails audible.
    const auto compensation = lift * (.12f + .4f * (sum / std::sqrt(std::max(.5f, power)) - 1));
    deltaL += compensation * (deltaL + sum * refL);
    deltaR += compensation * (deltaR + sum * refR);
    left = cutPan.ll * input.left + cutPan.rl * input.right + mix * deltaL;
    right = cutPan.lr * input.left + cutPan.rr * input.right + mix * deltaR;
    return true;
}

bool FractureReader::process(const LivePlayer& player, int age, int soundingFrames, float& left,
                             float& right) noexcept HBA_NONBLOCKING {
    left=right=0;
    if(state.state==FractureState::sourceLost || state.state==FractureState::capacityError || state.state==FractureState::contextUnavailable
       || state.state==FractureState::ended || state.state==FractureState::transformBudgetExhausted)
        return false;
    if(age>=soundingFrames || soundingFrames<=0)
    {
        fail(FractureState::ended);
        return false;
    }
    if (context.completeSource && age >= context.outputFrames) {
        fail(FractureState::transformBudgetExhausted);
        return false;
    }
    const auto grain=parameters.procedure==FractureProcedure::grainCut;
    if (context.completeSource && !player.sourceAvailable(context.source)) {
        const auto retained=player.retainedSource();
        if(admitted || retained.epoch!=context.source.epoch || context.source.firstFrame<retained.firstFrame)
            fail(FractureState::sourceLost);
        return false;
    }
    auto first=false;
    if(!admitted)
    {
        admitted=true;
        first=true;
        firstReady=age;
        ++state.cutsAdmitted;
    }
    state.state=FractureState::playing;
    if(grain)
    {
        const auto position = context.reverse ? context.source.frameCount - 1 - age : age;
        const auto frame = player.readSourceFrame(context.source, static_cast<double>(position));
        if (!frame) {
            fail(FractureState::sourceLost);
            return false;
        }
        const int edge = std::min(context.declickFrames, static_cast<int>(std::ceil(.0003 * sampleRate)));
        const auto gain =
            lc::sliceEnvelope(age, std::max(context.attackFrames, edge),
                              std::max(context.releaseFrames, context.declickFrames), soundingFrames, context.curve);
        if (!playGrains(*frame, age - firstReady, left, right))
            return false;
        left *= gain;
        right *= gain;
    }
    else
    {
        nextAge = age + 1;
        const auto local=age-tapeSegmentAge;
        const auto position=tapeBase+tape.position(local);
        state.tapeSpeed=tape.speed(local);
        // A real stop produces silence without a stale-source/DC read.
        if(state.tapeSpeed<=0)
            return first;
        const auto coordinate=context.reverse?static_cast<double>(context.source.frameCount-1)-position:position;
        const auto frame=player.readSourceFrame(context.source,coordinate);
        if(!frame)
        {
            fail(FractureState::sourceLost);
            return false;
        }
        // A motion joins its neighbours without a seam, so it has no fade, and a
        // spin-up's overshoot bends the pitch, never the level.
        const auto cycleEnv =
            lc::sliceEnvelope(age, std::max(context.attackFrames, context.declickFrames),
                              std::max(context.releaseFrames, context.declickFrames), soundingFrames, context.curve);
        const auto gain = context.cut.tape == TapeMotion::cycle
                              ? static_cast<float>(std::sqrt(state.tapeSpeed)) * cycleEnv
                              : static_cast<float>(std::sqrt(std::min(state.tapeSpeed, 1.0)));
        left = gain * (cutPan.ll * frame->left + cutPan.rl * frame->right);
        right = gain * (cutPan.lr * frame->left + cutPan.rr * frame->right);
    }
    return first;
}

} // namespace livecut::engine
