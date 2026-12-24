// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "pv/engine.h"

#include <hba/dsp/denormals.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/loop_math.h>
#include <hba/dsp/oscillator.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <utility>

namespace pv {

namespace {

constexpr double kTwoPi = 2.0 * std::numbers::pi;

int sanitizeOversamplingFactor(int factor) noexcept HBA_NONBLOCKING {
    return (factor == 1 || factor == 2 || factor == 4) ? factor : 2;
}

constexpr double kSlowLiftSeconds = 0.36;

// The frame's work is done strip by strip, each step a pass over the strip with no branch or library call in its way,
// so that every pass vectorises: bin by bin, a frame at 192 kHz outlasted a block of 128 samples.
constexpr std::size_t kStrip = 64;
using Strip = std::array<double, kStrip>;
using StripF = std::array<float, kStrip>;

// Calls pass(k, count) for the bins [1, bins - 1) a strip at a time, k its first bin.
template <typename Pass> void forEachStrip(int bins, Pass&& pass) noexcept HBA_NONBLOCKING {
    const auto last = static_cast<std::size_t>(std::max(bins - 1, 1));
    for (std::size_t k = 1; k < last; k += kStrip)
        pass(k, std::min(kStrip, last - k));
}

// How many bins either side of one the auto-tame compares it with: wider as the frequency rises.
constexpr int kTameReach = 14;
int tameReach(double hz) noexcept HBA_NONBLOCKING {
    return std::clamp(static_cast<int>(2.0 + hz * 0.0018), 3, kTameReach);
}

using Shaper = hba::dsp::ShaperModel;
constexpr std::array<Shaper, 11> kGritModels{Shaper::tube, Shaper::sine,      Shaper::fold,     Shaper::buchla,
                                             Shaper::clip, Shaper::parabolic, Shaper::asymSoft, Shaper::asymTube,
                                             Shaper::wrap, Shaper::rectifier, Shaper::bounce};

hba::dsp::ShaperModel mapGritType(int choice) noexcept HBA_NONBLOCKING {
    return kGritModels[static_cast<std::size_t>(std::clamp(choice, 0, 10))];
}

// Whether a control that shapes the wet ahead of the level matcher moved at once by kMatchJump of its travel or more.
// Freeze is not one: it holds the matcher.
bool colourJumps(const Params& from, const Params& to) noexcept HBA_NONBLOCKING {
    for (const auto& s : kParamSpecs) {
        const bool shapes = s.section == Section::colour || s.section == Section::engine ||
                            s.section == Section::vowel || s.section == Section::tame;
        if (!shapes || s.id == ParamId::color || s.id == ParamId::freeze || from[s.id] == to[s.id])
            continue;
        if (std::abs(toNormalised(s, to[s.id]) - toNormalised(s, from[s.id])) >= kMatchJump)
            return true;
    }
    return false;
}

// A bin's last frame turned by its centre frequency's advance over one hop (a quarter of the frame): k * pi / 2.
void rotateQuarter(int k, float re, float im, float& outRe, float& outIm) noexcept HBA_NONBLOCKING {
    switch (k & 3) {
    case 1:
        outRe = -im;
        outIm = re;
        break;
    case 2:
        outRe = -re;
        outIm = -im;
        break;
    case 3:
        outRe = im;
        outIm = -re;
        break;
    default:
        outRe = re;
        outIm = im;
        break;
    }
}

// One side of the Vocoder over a strip: the carrier's phase, drawn toward the body's by Morph, at the carrier's
// magnitude times `gain`, drawn toward its geometric mean with the body's.
void vocode(const float* carrierRe, const float* carrierIm, const float* bodyRe, const float* bodyIm,
            const StripF& noiseMask, const Strip& gain, double morph, std::size_t count, Strip& outRe,
            Strip& outIm) noexcept HBA_NONBLOCKING {
    using hba::dsp::loop::magnitude;
    for (std::size_t j = 0; j < count; ++j) {
        const double cRe = carrierRe[j] * noiseMask[j];
        const double cIm = carrierIm[j] * noiseMask[j];
        const double mRe = bodyRe[j];
        const double mIm = bodyIm[j];
        const double cMag = magnitude(cRe, cIm);
        const double mMag = magnitude(mRe, mIm);
        const double voc = cMag * gain[j];
        const double geom = std::sqrt(mMag * voc);
        const double mag = (1.0 - morph) * voc + morph * geom;
        const double pr = (1.0 - 0.5 * morph) * cRe / (cMag + 1.0e-9) + 0.5 * morph * mRe / (mMag + 1.0e-9);
        const double pi = (1.0 - 0.5 * morph) * cIm / (cMag + 1.0e-9) + 0.5 * morph * mIm / (mMag + 1.0e-9);
        const double norm = 1.0 / std::max(magnitude(pr, pi), 1.0e-9);
        outRe[j] = mag * (pr * norm);
        outIm[j] = mag * (pi * norm);
    }
}

// The tail's strip from bin `first` on, turned by how far the carrier's phase came since the last frame, whose carrier
// this one's replaces. A bin whose carrier is silent turns by its centre's quarter turns.
void turnTail(const float* carrierRe, const float* carrierIm, float* previousRe, float* previousIm, const float* tailRe,
              const float* tailIm, std::size_t first, std::size_t count, StripF& outRe,
              StripF& outIm) noexcept HBA_NONBLOCKING {
    StripF uRe, uIm, mag;
    for (std::size_t j = 0; j < count; ++j) {
        uRe[j] = carrierRe[j] * previousRe[j] + carrierIm[j] * previousIm[j];
        uIm[j] = carrierIm[j] * previousRe[j] - carrierRe[j] * previousIm[j];
        mag[j] = hba::dsp::loop::magnitude(uRe[j], uIm[j]);
    }
    for (std::size_t j = 0; j < count; ++j) {
        outRe[j] = (tailRe[j] * uRe[j] - tailIm[j] * uIm[j]) / mag[j];
        outIm[j] = (tailRe[j] * uIm[j] + tailIm[j] * uRe[j]) / mag[j];
    }
    for (std::size_t j = 0; j < count; ++j) {
        if (mag[j] > 1.0e-20f)
            continue;
        rotateQuarter(static_cast<int>(first + j), tailRe[j], tailIm[j], outRe[j], outIm[j]);
    }
    std::copy_n(carrierRe, count, previousRe);
    std::copy_n(carrierIm, count, previousIm);
}

double dbFs(float magnitude) noexcept HBA_NONBLOCKING {
    return 20.0 * std::log10(std::max(static_cast<double>(magnitude), 1.0e-6));
}

} // namespace

struct Engine::Buffers {
    ModalBank lattice;
    CombBank combs;
    ModeTable modes;
    CombTable combTable;
    std::array<double, kMaxModes> modeTame{};
    std::array<float, kBarkBands> latticeTameDb{};

    static constexpr std::size_t kNumBins = Stft::kMaxBins;
    Stft stft;
    std::array<float, kNumBins> tailReL{}, tailImL{}, tailReR{}, tailImR{};
    std::array<float, kNumBins> cloudL{}, cloudR{};
    std::array<float, kNumBins> mask{}, inMag{}, tameSmooth{}, retention{};
    // Bin k's magnitude before the auto-tame is at k + kTameReach, with silence around the bins it plays.
    std::array<float, kNumBins + 2 * static_cast<std::size_t>(kTameReach)> preTame{};
    std::array<int, kNumBins> bandLo{};
    std::array<float, kNumBins> bandFrac{};
    std::array<double, kMaxVocoderBands> envMain{}, envCarr{}, bandGain{};
    std::array<float, kBarkBands> stftTameDb{};
    // The Vocoder's carrier in the last frame (its phase advance turns the tail, so a ring keeps the carrier's
    // pitch), and the Freeze engine's partials' running phases (each partial and its octave).
    std::array<float, kNumBins> prevCarrReL{}, prevCarrImL{}, prevCarrReR{}, prevCarrImR{};
    std::array<double, kMaxModes> partialPhase{}, octavePhase{};

    // What the frame needs of each bin that its frequency alone decides.
    std::array<double, kNumBins> binDampOctaves{}, binTiltOctaves{}, binTameOctaves{}, binSpinTurn{}, binSpinStart{};
    std::array<double, kNumBins> binNeighbours{}; // how many bins the auto-tame compares this one with
    std::array<std::uint8_t, kNumBins> binBark{}, binReach{};
    void prepareBins(double binHz, int bins) noexcept {
        for (int k = 0; k < bins; ++k) {
            const auto u = static_cast<std::size_t>(k);
            const double hz = binHz * static_cast<double>(k);
            binDampOctaves[u] = dampOctaves(std::max(hz, 1.0));
            binTiltOctaves[u] = std::log2(std::max(hz, 1.0) / 1000.0);
            binTameOctaves[u] = tameOctaves(hz);
            binSpinTurn[u] = kTwoPi * spinRatio(k);
            binSpinStart[u] = spinStart(k);
            binBark[u] = static_cast<std::uint8_t>(barkBandOf(hz));
            const int reach = tameReach(hz);
            binReach[u] = static_cast<std::uint8_t>(reach);
            int neighbours = 0;
            for (int j = std::max(1, k - reach); j <= std::min(bins - 2, k + reach); ++j)
                neighbours += std::abs(j - k) > 1 ? 1 : 0;
            binNeighbours[u] = static_cast<double>(neighbours);
        }
    }

    hba::dsp::RealFft<kAnalysisSize> fft;
    std::array<float, kAnalysisSize> window{}, ringIn{}, ringOut{}, timeIn{}, timeOut{}, scratchRe{}, scratchIm{};
    std::array<float, kAnalysisSize / 2 + 1> inRe{}, inIm{}, outRe{}, outIm{};
};

Engine::Engine() : buf_(std::make_unique<Buffers>()) {}
Engine::~Engine() = default;

int Engine::gritLatencySamples(int oversamplingFactor) {
    const int factor = sanitizeOversamplingFactor(oversamplingFactor);
    if (factor == 1)
        return 1; // the ADAA2 shaper's one-sample register at the base rate
    hba::dsp::Oversampler os;
    os.prepare(factor);
    return static_cast<int>(std::lround(os.latencyExact() + 1.0 / static_cast<double>(factor)));
}

void Engine::prepare(double sampleRate, int maxBlockSize, int oversamplingFactor) {
    sampleRate_ = std::max(sampleRate, 8000.0);
    invSr_ = 1.0 / sampleRate_;
    maxBlockSize_ = std::max(1, maxBlockSize);

    buf_->lattice.prepare(sampleRate_);
    buf_->combs.prepare(sampleRate_);
    buf_->stft.prepare(spectralFftSize(sampleRate_));
    buf_->prepareBins(sampleRate_ / static_cast<double>(buf_->stft.fftSize()), buf_->stft.fftSize() / 2 + 1);
    buf_->fft.prepare(kAnalysisSize);
    for (int i = 0; i < kAnalysisSize; ++i)
        buf_->window[static_cast<std::size_t>(i)] = static_cast<float>(
            0.5 * (1.0 - std::cos(kTwoPi * static_cast<double>(i) / static_cast<double>(kAnalysisSize))));

    shield_.prepare(sampleRate_);
    for (auto* d :
         {&subDelayL_, &subDelayR_, &transDelayL_, &transDelayR_, &bodyDelayL_, &bodyDelayR_, &wetDelayL_, &wetDelayR_})
        d->prepare(buf_->stft.latencySamples());
    spectralWeight_.prepare(buf_->stft.latencySamples());

    preparedOsFactor_ = sanitizeOversamplingFactor(oversamplingFactor);
    // The latency mode is read here only, as the oversampling is: a host hears of a new latency when it re-prepares.
    zeroLatency_ = static_cast<LatencyMode>(params_.choice(ParamId::latencyMode)) == LatencyMode::zero;
    gritLatency_ = gritLatencySamples(preparedOsFactor_);
    // hba::dsp::Oversampler has no 1x mode; at 1x these stay idle and the grit runs at the base rate.
    for (auto* os : {&osL_, &osR_, &alignOsL_, &alignOsR_})
        os->prepare(std::max(2, preparedOsFactor_));

    dcL_.prepare(12.0, sampleRate_);
    dcR_.prepare(12.0, sampleRate_);

    demoSnareCoefs_ = hba::dsp::SvfCoefs::make(1850.0, 1.4, sampleRate_);
    demoKickDecay_ = std::exp(-invSr_ / 0.055);
    demoSnareDecay_ = std::exp(-invSr_ / 0.068);
    demoHatDecay_ = std::exp(-invSr_ / 0.018);

    smCoef_ = hba::dsp::onePoleCoef(0.008, invSr_);
    switchSamples_ = static_cast<int>(std::lround(0.005 * sampleRate_));
    airCoef_ = hba::dsp::onePoleCoef(0.008, invSr_ * kControlStride);
    weightCoef_ = hba::dsp::onePoleCoef(0.012, invSr_);
    gateCoef_ = hba::dsp::onePoleCoef(0.020, invSr_);
    matchCoef_ = hba::dsp::onePoleCoef(0.05, invSr_);
    matchFallCoef_ = hba::dsp::onePoleCoef(kMatchStartSeconds, invSr_);
    powCoef_ = hba::dsp::onePoleCoef(kMatchSeconds, invSr_);
    fastCoef_ = hba::dsp::onePoleCoef(kMatchFastSeconds, invSr_);
    rmsAttack_ = hba::dsp::onePoleCoef(0.005, invSr_);
    rmsRelease_ = hba::dsp::onePoleCoef(0.12, invSr_);
    grRelease_ = hba::dsp::onePoleCoef(0.065, invSr_);
    frozenCoef_ = hba::dsp::onePoleCoef(0.02, invSr_);
    scDecayCoef_ = hba::dsp::onePoleCoef(0.0208, invSr_);
    combEnvCoef_ = hba::dsp::onePoleCoef(0.0104, invSr_);

    reset();
}

// What the effect holds of its input: the banks, the STFT and its frames, the delays, splits, oversamplers, shaper
// and followers. The chord, the notes and the clocks stay.
void Engine::clearAudio() noexcept HBA_NONBLOCKING {
    auto& b = *buf_;
    b.lattice.reset();
    b.combs.reset();
    for (auto& x : b.modeTame)
        x = 1.0;
    for (auto& x : b.latticeTameDb)
        x = 0.0f;
    b.stft.reset();
    clearTail();
    for (auto* a : {&b.cloudL, &b.cloudR, &b.mask, &b.inMag})
        for (auto& x : *a)
            x = 0.0f;
    for (auto& x : b.preTame)
        x = 0.0f;
    for (auto& x : b.tameSmooth)
        x = 1.0f;
    for (auto& x : b.retention)
        x = 0.0f;
    for (auto& x : b.stftTameDb)
        x = 0.0f;
    for (auto* a : {&b.prevCarrReL, &b.prevCarrImL, &b.prevCarrReR, &b.prevCarrImR})
        for (auto& x : *a)
            x = 0.0f;
    for (auto& x : b.ringIn)
        x = 0.0f;
    for (auto& x : b.ringOut)
        x = 0.0f;
    analysePos_ = 0;
    analyseHop_ = 0;

    splitL_.reset();
    splitR_.reset();
    wetHpL_.reset();
    wetHpR_.reset();
    splitHz_ = -1.0;
    shield_.reset();
    for (auto* d :
         {&subDelayL_, &subDelayR_, &transDelayL_, &transDelayR_, &bodyDelayL_, &bodyDelayR_, &wetDelayL_, &wetDelayR_})
        d->clear();
    for (auto& s : combTame_)
        s.reset();
    combEnv_ = 0.0;
    for (auto& side : formantState_)
        for (auto& s : side)
            s.reset();

    stftRunning_ = false; // the first spectral sample starts it as an engine change does
    latticeRunning_ = combRunning_ = false;
    freezeFade_ = 0.0f;
    frozenFade_ = 0.0;
    freezeCaptured_ = false;
    prevFreeze_ = false;
    vocoderBands_ = -1;
    engineWeight_ = {0.0, 0.0, 0.0, 0.0};
    engineWeight_[static_cast<std::size_t>(activeEngine())] = 1.0;
    for (int i = 0; i <= spectralWeight_.delay(); ++i)
        spectralWeight_.process(engineWeight_[2] + engineWeight_[3]);

    inputRms_ = sidechainRms_ = 0.0;
    dryPow_ = matchPow_ = wetPow_ = dryFast_ = 0.0;
    prevTransient_ = 0.0;

    for (auto* os : {&osL_, &osR_, &alignOsL_, &alignOsR_})
        os->reset();
    alignZ1L_ = alignZ1R_ = 0.0;
    shaperL_.reset();
    shaperR_.reset();
    airL_.reset();
    airR_.reset();
    dcL_.reset();
    dcR_.reset();
    grEnv_ = 1.0;
    controlCountdown_ = 0;
}

// The Vocoder's spectral tail: emptied when the Vocoder stops sounding, so a later Freeze takes in only what sounds.
void Engine::clearTail() noexcept HBA_NONBLOCKING {
    auto& b = *buf_;
    const auto bins = static_cast<std::size_t>(b.stft.fftSize() / 2 + 1);
    for (auto* a : {&b.tailReL, &b.tailImL, &b.tailReR, &b.tailImR})
        for (std::size_t k = 0; k < bins; ++k)
            (*a)[k] = 0.0f;
}

void Engine::reset() noexcept HBA_NONBLOCKING {
    clearAudio();
    auto& b = *buf_;
    b.modes = {};
    b.combTable = {};
    for (std::size_t m = 0; m < b.partialPhase.size(); ++m) {
        b.partialPhase[m] = 2.399963229728653 * static_cast<double>(m); // golden-angle starts: no partials in phase
        b.octavePhase[m] = 1.1 * static_cast<double>(m);
    }
    for (auto* s : {&smInput_, &smOutput_, &smSub_, &smColor_, &smShield_, &smGrit_, &smSplit_, &smTalk_, &smMidiGate_,
                    &smMatch_})
        s->reset();
    subMono_.snap(params_.flag(ParamId::subMono) ? 1.0 : 0.0);
    shaperFrom_ = shaperTo_ = mapGritType(params_.choice(ParamId::gritType));
    shaperMix_.snap(1.0);
    smMatch_.snap(1.0);
    matchEngine_.reset();
    matchWindow_ = kMatchSeconds;
    smMidiGate_.snap(1.0);
    smInput_.snap(hba::dsp::dbToGain(static_cast<double>(params_[ParamId::inputDb])));
    smOutput_.snap(hba::dsp::dbToGain(static_cast<double>(params_[ParamId::outputDb])));
    smSub_.snap(hba::dsp::dbToGain(static_cast<double>(params_[ParamId::subLevelDb])));
    smColor_.snap(static_cast<double>(params_[ParamId::color]));
    smShield_.snap(static_cast<double>(params_[ParamId::shield]));
    smGrit_.snap(static_cast<double>(params_[ParamId::grit]));
    smSplit_.snap(static_cast<double>(params_[ParamId::subLockHz]));
    smTalk_.snap(static_cast<double>(params_[ParamId::talk]));

    control_ = {};
    control_.played = params_;
    smAirDb_.snap(static_cast<double>(params_[ParamId::airDb]));
    control_.airEnd = hba::dsp::BiquadCoefs::highShelf(7600.0, 0.72, smAirDb_.value(), sampleRate_);
    members_.clear();
    strings_ = {};
    playingStrings_ = false;
    voices_ = {};
    for (auto& x : voiceLog2_)
        x = 0.0;
    noteCount_ = 0;
    lastStep_ = -1;
    lastSlot_ = -1;
    lastMidiMask_ = 0;
    random_ = 0.0;
    chordChanges_ = 0;
    midiChord_ = false;

    hostPpq_ = notePpq_ = noteSec_ = freeSec_ = 0.0;
    modPlayback_ = {};
    releasePpq_ = -1.0;
    hitCount_ = 0;
    lastHitSample_ = -1;
    samples_ = 0;
    spinCycles_ = 0.0;
    for (auto& x : carrierPhase_)
        x = 0.0;
    for (auto& x : carrierOctavePhase_)
        x = 0.25;
    noise_.seed(0x2468ACE1u);
    jitter_.seed(0x13579BDFu);
    shapePrimed_ = false;

    demoPhase1_ = 0.0;
    demoPhase2_ = 0.37;
    demoPhaseSub_ = demoStepPhase_ = 0.0;
    demoStep_ = 0;
    demoKickEnv_ = demoKickPhase_ = demoSnareEnv_ = demoHatEnv_ = 0.0;
    demoReeseL_.reset();
    demoReeseR_.reset();
    demoSnare_.reset();
    demoRng_.seed(0x50524953u);

    telemetry_ = {};
    telemetry_.sampleRate = static_cast<float>(sampleRate_);
    telemetry_.latencySamples = latencySamples();
    for (auto& x : telemetry_.inSpectrum)
        x = kSpectrumFloorDb;
    for (auto& x : telemetry_.outSpectrum)
        x = kSpectrumFloorDb;
    telemetry_.played = params_.values;
}

void Engine::setParams(const Params& params) noexcept HBA_NONBLOCKING {
    colourJumped_ = colourJumped_ || colourJumps(params_, params);
    params_ = params;
}

void Engine::setChords(const Chords& chords) noexcept HBA_NONBLOCKING {
    for (int s = 0; s < kChordSlots; ++s)
        chords_[static_cast<std::size_t>(s)] = sanitised(chords[static_cast<std::size_t>(s)]);
}

int Engine::latencySamples() const noexcept HBA_NONBLOCKING {
    return (zeroLatency_ ? 0 : buf_->stft.latencySamples()) + gritLatency_;
}

double Engine::tailSeconds(const Params& params, const ModRoutes& routes, bool mpe) const noexcept {
    const auto mode = static_cast<EngineMode>(params.choice(ParamId::engine));
    if (params.flag(ParamId::freeze) || params.flag(ParamId::demo))
        return std::numeric_limits<double>::infinity();

    const auto reach = [&](ParamId id, bool highest) {
        const double base = static_cast<double>(params[id]);
        const auto dest = modDestFor(id);
        if (!dest)
            return base;
        const auto [low, high] = hba::core::modSumBounds(routes, *dest, kModSources);
        return hba::core::applyModulation(modDestInfo(*dest), base, highest ? high : low);
    };
    const auto liftDb = [](double gain) { return 20.0 * std::log10(std::max(gain, 1.0)); };

    // What the chain can lift a full-scale input by ahead of the -90 dBFS it rings down to: the input gain, the
    // colour over the dry body (the level matcher's whole range, which also covers a resonance ringing up past it),
    // the grit's small-signal gain, the air and the output.
    const double grit = std::clamp(reach(ParamId::grit, true), 0.0, 1.0);
    const double gritGain = (1.0 - grit) + grit * (1.0 + 5.2 * grit) / (1.0 + 1.15 * grit);
    const double totalLiftDb = std::max(0.0, reach(ParamId::inputDb, true)) + kMatchRangeDb + liftDb(gritGain) +
                               std::max(0.0, reach(ParamId::airDb, true)) +
                               std::max(0.0, reach(ParamId::outputDb, true));
    // Decay is the time to -60 dB of the longest resonance (Damp only shortens the top), the spectral engines'
    // bins and the Freeze engine's cloud included; the Comb's slowest mode, under its note, rings a little past it.
    const double longestT60 =
        0.001 * reach(ParamId::decay, true) + (mode == EngineMode::comb ? kCombUnderNoteSeconds : 0.0);
    // Hold keeps the last finger pressure after note-off. Otherwise the lift envelope silences it.
    const bool latched = mpe && params.flag(ParamId::hold);
    const double t60 = latched ? std::max(longestT60, kFreezeT60Seconds) : longestT60;
    const double ringSeconds = t60 * (90.0 + totalLiftDb) / 60.0 + (mpe ? kSlowLiftSeconds : 0.0);
    // A spectral engine's frame holds a sample for one window past the latency.
    const bool spectral = !zeroLatency_ && (mode == EngineMode::vocoder || mode == EngineMode::freeze);
    const double frameSeconds =
        static_cast<double>(latencySamples() + (spectral ? buf_->stft.fftSize() : 0)) / sampleRate_;
    // After the resonance, the wet's LR4 high-pass at Sub Lock (time constant sqrt(2)/w), the vowel's lowest formant
    // (Q 6, down to 150 Hz) and the 12 Hz DC blocker ring on; the 3 covers their peaks and the LR4's doubled poles.
    const double nepers = (90.0 + totalLiftDb) / 20.0 * std::log(10.0);
    const double splitTau = std::sqrt(2.0) / (kTwoPi * reach(ParamId::subLockHz, false));
    const double formantTau = reach(ParamId::talk, true) > 1.0e-4 ? 2.0 * 6.0 / (kTwoPi * 150.0) : 0.0;
    const double dcTau = 1.0 / (kTwoPi * 12.0);
    const double filterRing = (splitTau + formantTau + dcTau) * (nepers + 3.0);
    // The grit's half-bands and the air shelf settle within this.
    constexpr double kGuardSeconds = 0.05;
    return frameSeconds + ringSeconds + filterRing + kGuardSeconds;
}

EngineMode Engine::activeEngine() const noexcept HBA_NONBLOCKING {
    const auto mode = static_cast<EngineMode>(params_.choice(ParamId::engine));
    // Zero latency has no STFT: the spectral engines fall back to the Lattice.
    return zeroLatency_ && (mode == EngineMode::vocoder || mode == EngineMode::freeze) ? EngineMode::lattice : mode;
}

void Engine::registerHit() noexcept HBA_NONBLOCKING {
    notePpq_ = 0.0;
    noteSec_ = 0.0;
    releasePpq_ = -1.0;
    ++hitCount_;
    lastHitSample_ = samples_;
}

void Engine::noteOn(int midiNote, float velocity) noexcept HBA_NONBLOCKING {
    if (midiNote < 0 || midiNote >= 128)
        return;
    const auto idx = static_cast<std::size_t>(midiNote);
    const bool hold = params_.flag(ParamId::hold);
    if (heldCount_ == 0) {
        registerHit();
        if (hold) {
            for (auto& x : latched_)
                x = 0;
            latchedCount_ = 0;
        }
    }
    if (held_[idx] == 0u) {
        held_[idx] = 1u;
        ++heldCount_;
    }
    if (sustained_[idx] != 0u) {
        sustained_[idx] = 0u;
        sustainedCount_ = std::max(0, sustainedCount_ - 1);
    }
    if (hold && latched_[idx] == 0u) {
        latched_[idx] = 1u;
        ++latchedCount_;
    }
    velocity_ = std::clamp(static_cast<double>(velocity), 0.0, 1.0);
    controlCountdown_ = 0;
}

void Engine::noteOff(int midiNote) noexcept HBA_NONBLOCKING {
    if (midiNote < 0 || midiNote >= 128)
        return;
    const auto idx = static_cast<std::size_t>(midiNote);
    if (held_[idx] != 0u) {
        held_[idx] = 0u;
        heldCount_ = std::max(0, heldCount_ - 1);
        if (sustainDown_ && sustained_[idx] == 0u) {
            sustained_[idx] = 1u;
            ++sustainedCount_;
        }
        if (heldCount_ == 0 && sustainedCount_ == 0)
            releasePpq_ = notePpq_;
    }
    controlCountdown_ = 0;
}

void Engine::setSustainPedal(bool down) noexcept HBA_NONBLOCKING {
    members_.sustain(1, down);
    sustainDown_ = down;
    if (!down && sustainedCount_ > 0) {
        for (auto& x : sustained_)
            x = 0;
        sustainedCount_ = 0;
        if (heldCount_ == 0)
            releasePpq_ = notePpq_;
    }
    controlCountdown_ = 0;
}

void Engine::setPitchBend(float semitones) noexcept HBA_NONBLOCKING {
    bendSt_ = std::isfinite(semitones) ? std::clamp(static_cast<double>(semitones), -48.0, 48.0) : 0.0;
}

void Engine::setModWheel(float norm01) noexcept HBA_NONBLOCKING {
    wheel_ = std::isfinite(norm01) ? std::clamp(static_cast<double>(norm01), 0.0, 1.0) : 0.0;
}

void Engine::setPressure(float norm01) noexcept HBA_NONBLOCKING {
    pressure_ = std::isfinite(norm01) ? std::clamp(static_cast<double>(norm01), 0.0, 1.0) : 0.0;
}

void Engine::resetControllers() noexcept HBA_NONBLOCKING {
    members_.reset(1);
    setSustainPedal(false);
    bendSt_ = 0.0;
    wheel_ = 0.0;
    pressure_ = 0.0;
}

void Engine::allNotesOff() noexcept HBA_NONBLOCKING {
    members_.clear();
    strings_ = {};
    if (playingStrings_ || heldCount_ + sustainedCount_ > 0)
        releasePpq_ = notePpq_; // the notes are let go: an Envelope modulator plays its release
    for (auto& x : held_)
        x = 0;
    for (auto& x : sustained_)
        x = 0;
    for (auto& x : latched_)
        x = 0;
    heldCount_ = sustainedCount_ = latchedCount_ = 0;
    sustainDown_ = false;
    controlCountdown_ = 0;
}

// A string owns its filter memories until its lift dies away. Sorting by bent pitch here would
// swap two still ringing strings as soon as the fingers crossed.
bool Engine::updateStrings(const Params& played, double bendSt, int octave, bool hold) noexcept HBA_NONBLOCKING {
    const auto& fingers = members_.fingers();
    const double dt = static_cast<double>(kControlStride) / sampleRate_;
    const double follow = 1.0 - std::exp(-dt / 0.009);
    const double pitch = 1.0 - std::exp(-dt / 0.003);
    bool changed = false;
    bool continuing = false;
    for (const auto& s : strings_) {
        const auto& f = fingers[s.member];
        continuing = continuing || (s.strike && s.strike == f.strike && f.active);
    }
    if (hold && !continuing && members_.active())
        strings_ = {};
    for (std::size_t i = 0; i < fingers.size(); ++i) {
        const auto& f = fingers[i];
        if (!f.active)
            continue;
        String* slot = nullptr;
        for (auto& s : strings_) {
            if (s.strike && s.member == i) {
                slot = &s;
                break;
            }
            if (!s.strike && !slot)
                slot = &s;
        }
        if (!slot || slot->strike == f.strike)
            continue;
        *slot = {f.strike, i, 0.0};
        changed = true;
    }
    if (changed) {
        if (!continuing)
            registerHit();
        random_ = chordRandomLevel(++chordChanges_);
    }

    int span = 0, lowest = 128;
    std::uint16_t mask = 0;
    for (std::size_t u = 0; u < strings_.size(); ++u) {
        auto& s = strings_[u];
        auto& v = voices_.voice[u];
        const auto& f = fingers[s.member];
        if (!s.strike || s.strike != f.strike) {
            v = {v.hz > 0.0 ? v.hz : 440.0, 0, 0};
            s = {};
            continue;
        }
        const bool fresh = s.envelope == 0;
        if (f.active || hold) {
            s.envelope += follow * (1.0 - s.envelope);
        } else {
            s.envelope *= std::exp(-6.0 * dt / (kSlowLiftSeconds - 0.32 * f.lift));
            if (s.envelope < 0.0025) {
                v = {v.hz, 0, 0};
                s = {};
                continue;
            }
        }
        mask = static_cast<std::uint16_t>(mask | (1u << (f.note % 12)));
        lowest = std::min(lowest, f.note);
        notes_[u] = f.note + 12 * octave;
        span = static_cast<int>(u + 1);
        if (fresh) {
            v = {};
            voiceLog2_[u] = 0.0;
        }
        v.level = s.envelope;
        v.velocityGain = 0.25 + 0.75 * f.velocity;
        v.pressure += follow * (f.pressure - v.pressure);
        v.slide += follow * (f.slide - v.slide);
    }
    if (!span) {
        playingStrings_ = false;
        releasePpq_ = notePpq_;
        voices_ = {};
        return false;
    }
    chordNow_.root = static_cast<std::uint8_t>(lowest % 12);
    chordNow_.mask = mask;
    voices_.rootNote = lowest + 12 * octave;
    voices_.count = span;
    midiChord_ = playingStrings_ = true;
    const auto tuning = static_cast<Tuning>(params_.choice(ParamId::tuning));
    std::array<int, kMaxVoices> pair{};
    pair[0] = voices_.rootNote;
    for (int i = 0; i < span; ++i) {
        const auto u = static_cast<std::size_t>(i);
        if (!strings_[u].strike)
            continue;
        const auto& f = fingers[strings_[u].member];
        pair[1] = notes_[u];
        const double detune = i == 0 ? 0.0 : (i % 2 ? 1.0 : -1.0) * played[ParamId::detune];
        const double shift = played[ParamId::shift] + bendSt + f.bend;
        const auto target = chordVoices(pair, 2, shift, tuning, detune, sampleRate_).voice[1];
        const double t = std::log2(target.hz);
        auto& logHz = voiceLog2_[u];
        logHz += (logHz == 0.0 ? 1.0 : pitch) * (t - logHz);
        voices_.voice[u].hz = std::exp2(logHz);
        voices_.voice[u].side = i == 0 ? 0.0f : (i % 2 ? 0.8f : -0.8f);
    }
    return true;
}

void Engine::updateChord(const Params& played, double bendSt) noexcept HBA_NONBLOCKING {
    const bool hold = params_.flag(ParamId::hold);
    if (!hold && prevHold_) {
        for (auto& x : latched_)
            x = 0;
        latchedCount_ = 0;
    } else if (hold && !prevHold_ && (heldCount_ + sustainedCount_) > 0) {
        for (auto& x : latched_)
            x = 0;
        latchedCount_ = 0;
        for (std::size_t n = 0; n < 128; ++n)
            if (held_[n] != 0u || sustained_[n] != 0u) {
                latched_[n] = 1u;
                ++latchedCount_;
            }
    }
    prevHold_ = hold;

    const auto source = static_cast<ChordSource>(params_.choice(ParamId::chordSource));
    const bool useLatched = hold && latchedCount_ > 0;
    const int midiCount = useLatched ? latchedCount_ : (heldCount_ + sustainedCount_);
    const int octave = params_.choice(ParamId::octave) - 2;
    control_.midiWaiting = false;
    if ((playingStrings_ || members_.active()) && updateStrings(played, bendSt, octave, hold))
        return;

    std::array<int, kMaxVoices> notes{};
    int count = 0;
    bool changed = false;
    if (source != ChordSource::progression && midiCount > 0) {
        std::uint16_t mask = 0;
        int lowest = -1;
        for (int n = 0; n < 128 && count < kMaxVoices; ++n) {
            const auto nu = static_cast<std::size_t>(n);
            const bool on = useLatched ? latched_[nu] != 0u : (held_[nu] != 0u || sustained_[nu] != 0u);
            if (!on)
                continue;
            if (lowest < 0)
                lowest = n;
            notes[static_cast<std::size_t>(count++)] = n + 12 * octave;
            mask = static_cast<std::uint16_t>(mask | (1u << (n % 12)));
        }
        chordNow_.root = static_cast<std::uint8_t>(lowest % 12);
        chordNow_.mask = mask;
        // A new chord: other pitches, or other notes of the same ones.
        std::uint16_t key = mask;
        for (int i = 0; i < count; ++i)
            key =
                static_cast<std::uint16_t>(key ^ static_cast<std::uint16_t>(notes[static_cast<std::size_t>(i)] * 131));
        changed = !midiChord_ || key != lastMidiMask_;
        lastMidiMask_ = key;
        midiChord_ = true;
    } else if (source == ChordSource::midi) {
        // MIDI only and nothing held: the colour waits, the voices stay where they were.
        control_.midiWaiting = true;
        midiChord_ = false;
        return;
    } else {
        place_ = progressionAt(chords_, params_.choice(ParamId::progression), params_.choice(ParamId::chord), hostPpq_);
        chordNow_ = chords_[static_cast<std::size_t>(place_.slot)];
        if (chordNow_.empty())
            chordNow_ = defaultChords()[0];
        count = chordNotes(chordNow_, octave, notes);
        changed = midiChord_ || place_.step != lastStep_ || place_.slot != lastSlot_;
        lastStep_ = place_.step;
        lastSlot_ = place_.slot;
        midiChord_ = false;
    }
    if (changed) {
        ++chordChanges_;
        random_ = chordRandomLevel(chordChanges_);
    }
    noteCount_ = count;
    notes_ = notes;

    const Voices target = chordVoices(notes, count, static_cast<double>(played[ParamId::shift]) + bendSt,
                                      static_cast<Tuning>(params_.choice(ParamId::tuning)),
                                      static_cast<double>(played[ParamId::detune]), sampleRate_);
    // The glide: 90% of the way in Glide (a one-pole on log frequency, stepped each control tick).
    const double glide = static_cast<double>(played[ParamId::glideMs]) * 0.001;
    const double coef =
        glide <= 1.0e-4
            ? 1.0
            : 1.0 - std::exp(-std::numbers::ln10 * static_cast<double>(kControlStride) / (glide * sampleRate_));
    for (int i = 0; i < target.count; ++i) {
        const auto u = static_cast<std::size_t>(i);
        const double t = std::log2(target.voice[u].hz);
        if (i >= voices_.count || voiceLog2_[u] <= 0.0)
            voiceLog2_[u] = t;
        else
            voiceLog2_[u] += coef * (t - voiceLog2_[u]);
        voices_.voice[u].hz = std::exp2(voiceLog2_[u]);
        voices_.voice[u].side = target.voice[u].side;
        voices_.voice[u].level = voices_.voice[u].velocityGain = 1.0;
        voices_.voice[u].pressure = voices_.voice[u].slide = 0.0;
    }
    for (int i = target.count; i < kMaxVoices; ++i)
        voiceLog2_[static_cast<std::size_t>(i)] = 0.0;
    voices_.count = target.count;
    voices_.rootNote = target.rootNote;
}

void Engine::updateLatticeTame(const Params& played) noexcept HBA_NONBLOCKING {
    auto& b = *buf_;
    const double tame = static_cast<double>(played[ParamId::tame]);
    const double select = static_cast<double>(played[ParamId::tameSelect]);
    const double focus = static_cast<double>(played[ParamId::tameFocusHz]);
    const double period = static_cast<double>(kControlStride) * invSr_;
    const double attack = 1.0 - std::exp(-period / 0.009);
    const double release = 1.0 - std::exp(-period / 0.03);
    const int count = b.modes.count;

    std::array<double, kBarkBands> bandPow{}, bandCount{}, num{}, den{};
    std::array<double, kMaxModes> pow{};
    for (int i = 0; i < count; ++i) {
        const auto u = static_cast<std::size_t>(i);
        const Mode& m = b.modes.mode[u];
        if (m.gainL == 0.0 && m.gainR == 0.0)
            continue;
        pow[u] = b.lattice.power(i) * 0.5 * (m.gainL * m.gainL + m.gainR * m.gainR);
        const auto band = static_cast<std::size_t>(barkBandOf(m.hz));
        bandPow[band] += pow[u];
        bandCount[band] += 1.0;
    }
    for (int i = 0; i < count; ++i) {
        const auto u = static_cast<std::size_t>(i);
        const Mode& m = b.modes.mode[u];
        double target = 1.0;
        if (tame > 0.005 && pow[u] > 1.0e-14) {
            const int band = barkBandOf(m.hz);
            double others = 0.0, n = 0.0;
            for (int nb = std::max(0, band - 1); nb <= std::min(kBarkBands - 1, band + 1); ++nb) {
                others += bandPow[static_cast<std::size_t>(nb)];
                n += bandCount[static_cast<std::size_t>(nb)];
            }
            others -= pow[u];
            n -= 1.0;
            const double neighbour = n > 0.5 ? others / n : pow[u];
            const double ratio = std::sqrt(pow[u] / std::max(neighbour, 1.0e-14));
            target = tameTarget(ratio, select, tame, tameFocusWeight(m.hz, focus));
        }
        double& g = b.modeTame[u];
        g += (target < g ? attack : release) * (target - g);
        if (pow[u] > 0.0) {
            const auto band = static_cast<std::size_t>(barkBandOf(m.hz));
            num[band] += pow[u] * g * g;
            den[band] += pow[u];
        }
    }
    for (std::size_t band = 0; band < static_cast<std::size_t>(kBarkBands); ++band)
        b.latticeTameDb[band] = den[band] > 1.0e-14
                                    ? static_cast<float>(-10.0 * std::log10(std::max(num[band] / den[band], 1.0e-6)))
                                    : 0.0f;
}

void Engine::updateControl(bool hasSidechain) noexcept HBA_NONBLOCKING {
    auto& c = control_;
    auto& s = c.sources;
    for (auto& x : s)
        x = 0.0;
    s[static_cast<std::size_t>(ModSource::input)] = levelSource(inputRms_);
    s[static_cast<std::size_t>(ModSource::sidechain)] = hasSidechain ? levelSource(sidechainRms_) : 0.0;
    s[static_cast<std::size_t>(ModSource::transient)] = shield_.mask();
    s[static_cast<std::size_t>(ModSource::velocity)] = velocity_;
    s[static_cast<std::size_t>(ModSource::key)] = keySourceValue(static_cast<double>(voices_.rootNote));
    s[static_cast<std::size_t>(ModSource::wheel)] = wheel_;
    s[static_cast<std::size_t>(ModSource::pressure)] = pressure_;
    s[static_cast<std::size_t>(ModSource::random)] = random_;
    for (int k = 0; k < kMacroCount; ++k)
        s[static_cast<std::size_t>(macroSource(k))] = std::clamp(static_cast<double>(params_[macroParam(k)]), 0.0, 1.0);
    for (int m = 0; m < kModCount; ++m)
        s[static_cast<std::size_t>(modulatorSource(m))] = c.modSends[static_cast<std::size_t>(m)];

    // Pass 1: the routes (the modulators' last sends among them) move the modulators' own settings.
    c.clock = {hostPpq_, notePpq_, freeSec_, noteSec_, releasePpq_, hitCount_};
    c.mods = runModulators(params_, routes_, curves_, c.clock, s, modPlayback_);
    for (int m = 0; m < kModCount; ++m) {
        const auto mi = static_cast<std::size_t>(m);
        c.modSends[mi] = s[static_cast<std::size_t>(modulatorSource(m))];
        c.modPhase[mi] = static_cast<float>(hba::dsp::resolveLanePhase(c.mods, m, c.clock));
    }
    // Pass 2: every route.
    c.played = applySums(params_, modSums(routes_, s, c.sends));
    const Params& p = c.played;

    updateChord(p, bendSt_);

    // The colour engines' shapes, from the same functions the editor draws with.
    auto& b = *buf_;
    // The resonators' shape, smoothed over ~8 ms between ticks: a value a route or a macro jumps (a hit routed to
    // Decay) glides there rather than stepping a ringing mode's damping and level.
    LatticeShape shape = latticeShape(p, spinCycles_);
    {
        const double a = shapePrimed_ ? 1.0 - std::exp(-static_cast<double>(kControlStride) * invSr_ / 0.008) : 1.0;
        auto& sm = shapeSmooth_;
        // While Freeze holds the ring, Decay and Damp wait: the ring the modes hold keeps the level it rang at
        // (pv/resonator.h Mode::kOut), and takes them up again, gliding, when it is let go.
        const double ring = shape.frozen && shapePrimed_ ? 0.0 : a;
        sm.decayLog += ring * (std::log(shape.decayMs) - sm.decayLog);
        sm.damp += ring * (shape.damp - sm.damp);
        sm.tilt += a * (shape.tiltDb - sm.tilt);
        sm.partials += a * (shape.partials - sm.partials);
        sm.stretch += a * (shape.stretch - sm.stretch);
        sm.width += a * (shape.width - sm.width);
        sm.spin += a * (shape.spin - sm.spin);
        shapePrimed_ = true;
        shape.decayMs = std::exp(sm.decayLog);
        shape.damp = sm.damp;
        shape.tiltDb = sm.tilt;
        shape.partials = sm.partials;
        shape.stretch = sm.stretch;
        shape.width = sm.width;
        shape.spin = sm.spin;
    }
    // A time-domain engine not playing (nor fading out) is left alone: it was cleared when it went quiet, and takes
    // its modes or loops afresh, from silence, when it is chosen again.
    const EngineMode active = activeEngine();
    const bool needLattice = active == EngineMode::lattice || engineWeight_[0] > kEngineAudible;
    const bool needModes = needLattice || active != EngineMode::comb || stftRunning_;
    if (needModes)
        buildModes(voices_, shape, sampleRate_, b.modes);
    if (needLattice) {
        updateLatticeTame(p);
        b.lattice.setModes(b.modes, b.modeTame, kControlStride);
    }
    if (active == EngineMode::comb || engineWeight_[1] > kEngineAudible) {
        buildCombs(voices_, shape, sampleRate_, b.combTable);
        b.combs.set(b.combTable, combDriveGain(static_cast<double>(p[ParamId::drive])), kControlStride);
    }
    c.carrierWeight = voices_.weight(0.35);
    for (int v = 0; v < voices_.count; ++v) {
        const auto u = static_cast<std::size_t>(v);
        c.carrierPan[u] = panGains(0.6 * static_cast<double>(voices_.voice[u].side));
    }

    const Formants f =
        vowelFormants(static_cast<double>(p[ParamId::vowel]), static_cast<double>(p[ParamId::size]), sampleRate_);
    for (std::size_t i = 0; i < 3; ++i) {
        c.formant[i] = hba::dsp::SvfCoefs::make(f[i].hz, f[i].q, sampleRate_);
        c.formantGain[i] = f[i].gain;
    }
    c.combTameCutDb = combTameCutDb(static_cast<double>(p[ParamId::tame]), combEnv_);
    c.combTame = hba::dsp::BiquadCoefs::peak(static_cast<double>(p[ParamId::tameFocusHz]),
                                             combTameQ(static_cast<double>(p[ParamId::tameSelect])), -c.combTameCutDb,
                                             sampleRate_);
    // Air's shelf glides over ~8 ms, its coefficients in a straight line from tick to tick: a stable biquad moved so
    // stays stable, and a step in them would click.
    const double airDb = static_cast<double>(p[ParamId::airDb]);
    c.air = c.airEnd;
    if (std::abs(smAirDb_.step(airDb, airCoef_) - airDb) < 1.0e-4)
        smAirDb_.snap(airDb);
    c.airEnd = hba::dsp::BiquadCoefs::highShelf(7600.0, 0.72, smAirDb_.value(), sampleRate_);
    constexpr double kPerSample = 1.0 / kControlStride;
    c.airStep = {(c.airEnd.b0 - c.air.b0) * kPerSample, (c.airEnd.b1 - c.air.b1) * kPerSample,
                 (c.airEnd.b2 - c.air.b2) * kPerSample, (c.airEnd.a1 - c.air.a1) * kPerSample,
                 (c.airEnd.a2 - c.air.a2) * kPerSample};
    c.targetInGain = hba::dsp::dbToGain(static_cast<double>(p[ParamId::inputDb]));
    c.targetOutGain = hba::dsp::dbToGain(static_cast<double>(p[ParamId::outputDb]));
    c.targetSubGain = hba::dsp::dbToGain(static_cast<double>(p[ParamId::subLevelDb]));
    c.targetCeilingGain = hba::dsp::dbToGain(static_cast<double>(p[ParamId::ceilingDb]));
    c.targetColor = static_cast<double>(p[ParamId::color]);
    c.targetGrit = static_cast<double>(p[ParamId::grit]);
    c.targetTalk = static_cast<double>(p[ParamId::talk]);
    c.frozen = p.flag(ParamId::freeze);

    // The matcher's target: the wet at the dry body's loudness, learnt while the dry plays; held while the input is
    // quiet or falling away (a tail rings for its Decay) and while Freeze holds the ring (pv/resonator.h).
    if (matchEngine_ && (matchEngine_ != active || colourJumped_)) {
        if (matchWindow_ >= kMatchHeardSeconds)
            matchCeiling_ = c.matchTarget;
        matchWindow_ = kMatchStartSeconds;
    }
    matchEngine_ = active;
    colourJumped_ = false;
    const double gate = std::pow(10.0, kMatchGateDb / 10.0);
    const bool playing = dryPow_ > gate && dryFast_ > dryPow_ * std::pow(10.0, kMatchFallDb / 10.0);
    if (holdMatch_) {
        c.matchTarget = 1.0;
    } else if (playing && !c.frozen && wetPow_ > 1.0e-14) {
        const double range = std::pow(10.0, kMatchRangeDb / 20.0);
        c.matchTarget = std::clamp(std::sqrt(matchPow_ / wetPow_), 1.0 / range, range);
        if (matchWindow_ < kMatchHeardSeconds)
            c.matchTarget = std::min(c.matchTarget, matchCeiling_);
        matchWindow_ =
            std::min(matchWindow_ + kMatchGrowth * static_cast<double>(kControlStride) * invSr_, kMatchSeconds);
    }
    c.matchPowCoef = matchWindow_ < kMatchSeconds ? hba::dsp::onePoleCoef(matchWindow_, invSr_) : powCoef_;
    c.matchCoef = matchWindow_ < kMatchHeardSeconds && c.matchTarget < smMatch_.value() ? matchFallCoef_ : matchCoef_;

    spinCycles_ += static_cast<double>(p[ParamId::spinRate]) * static_cast<double>(kControlStride) * invSr_;
    if (spinCycles_ > 1.0e6)
        spinCycles_ -= std::floor(spinCycles_);
}

void Engine::processFrame(Stft::FrameBuffers& fb) noexcept HBA_NONBLOCKING {
    using hba::dsp::loop::magnitude;
    auto& b = *buf_;
    const Params& p = control_.played;
    const int bins = fb.numBins;
    const double binHz = sampleRate_ / static_cast<double>(fb.fftSize);
    const double hopSeconds = static_cast<double>(fb.hopSize) * invSr_;
    const auto mode = static_cast<EngineMode>(params_.choice(ParamId::engine));
    const bool freezeToggle = control_.frozen;
    // While fading Freeze out into Lattice/Comb, engineWeight_[3] >= engineWeight_[2] keeps the spectral
    // path in Freeze mode rather than transiently injecting Vocoder audio.
    const bool cloudEngine =
        (mode == EngineMode::freeze) || (mode != EngineMode::vocoder && engineWeight_[3] >= engineWeight_[2]);
    const bool wantFrozen = freezeToggle || cloudEngine;
    stftFrames_ = std::min(stftFrames_ + 1, fb.fftSize / fb.hopSize);
    const bool windowFull = stftFrames_ == fb.fftSize / fb.hopSize;
    if (stftCutIn_ && !windowFull) {
        // The input's cut-off start in the window is a click to the ear, and one the tail and the cloud would ring on
        // with. The full windows after it overlap into a fade of their own.
        for (float* a : {fb.reL, fb.imL, fb.reR, fb.imR})
            for (int k = 0; k < bins; ++k)
                a[k] = 0.0f;
        return;
    }
    const float shimmer = static_cast<float>(p[ParamId::shimmer]);
    const double decayMs = static_cast<double>(p[ParamId::decay]);
    const double damp = static_cast<double>(p[ParamId::damp]);

    // Each bin's retention per hop for its T60 (Decay, shortened by Damp above 200 Hz; a minute when frozen).
    if (freezeToggle) {
        const float frozenRet = static_cast<float>(std::pow(10.0, -3.0 * hopSeconds / kFreezeT60Seconds));
        for (int k = 0; k < bins; ++k)
            b.retention[static_cast<std::size_t>(k)] = frozenRet;
    } else {
        for (int k = 0; k < bins; ++k) {
            const auto u = static_cast<std::size_t>(k);
            const double t60 = binT60Seconds(b.binDampOctaves[u], decayMs, damp);
            b.retention[u] = static_cast<float>(hba::dsp::loop::exp10(-3.0 * hopSeconds / t60));
        }
    }

    // The chord's partials as a mask: a narrow bell at every Lattice mode, as loud as the mode.
    for (int k = 0; k < bins; ++k)
        b.mask[static_cast<std::size_t>(k)] = 0.002f;
    double loudest = 1.0e-9;
    for (int i = 0; i < b.modes.count; ++i) {
        const Mode& m = b.modes.mode[static_cast<std::size_t>(i)];
        loudest = std::max(loudest, 0.5 * (m.gainL + m.gainR));
    }
    for (int i = 0; i < b.modes.count; ++i) {
        const Mode& m = b.modes.mode[static_cast<std::size_t>(i)];
        const double gain = 0.5 * (m.gainL + m.gainR) / loudest;
        if (gain <= 1.0e-4)
            continue;
        // The partial, and its octave with Shimmer.
        for (int octave = 1; octave <= 2; ++octave) {
            const double g = octave == 1 ? gain : gain * 0.55 * static_cast<double>(shimmer);
            if (g <= 1.0e-4)
                continue;
            const double centre = m.hz * octave / binHz;
            const int lo = std::max(1, static_cast<int>(std::floor(centre)) - 2);
            const int hi = std::min(bins - 2, static_cast<int>(std::ceil(centre)) + 2);
            for (int k = lo; k <= hi; ++k) {
                const double d = static_cast<double>(k) - centre;
                auto& mk = b.mask[static_cast<std::size_t>(k)];
                mk = std::min(1.5f, mk + static_cast<float>(g * std::exp(-d * d / (2.0 * 0.55 * 0.55))));
            }
        }
    }

    for (int k = 0; k < bins; ++k)
        b.inMag[static_cast<std::size_t>(k)] =
            0.5f * (magnitude(fb.reL[k], fb.imL[k]) + magnitude(fb.reR[k], fb.imR[k]));

    // Freeze: crossfaded over ~25 ms; a latch captures what is there (or still ringing), the Freeze engine follows
    // the input as a cloud that lets go at the decay's pace.
    freezeFade_ += 0.25f * ((wantFrozen ? 1.0f : 0.0f) - freezeFade_);
    if (!wantFrozen && freezeFade_ < 0.002f) {
        freezeFade_ = 0.0f;
        freezeCaptured_ = false;
    }
    const bool latchedNow = freezeToggle && !prevFreeze_;
    if (wantFrozen) {
        if (latchedNow || !freezeCaptured_) {
            const bool cloudRings = cloudEngine && freezeCaptured_;
            for (int k = 0; k < bins; ++k) {
                const auto u = static_cast<std::size_t>(k);
                const float ringL = cloudRings ? b.cloudL[u] : magnitude(b.tailReL[u], b.tailImL[u]);
                const float ringR = cloudRings ? b.cloudR[u] : magnitude(b.tailReR[u], b.tailImR[u]);
                b.cloudL[u] = std::max(magnitude(fb.reL[k], fb.imL[k]), ringL);
                b.cloudR[u] = std::max(magnitude(fb.reR[k], fb.imR[k]), ringR);
            }
            // Just after a restart the window is part empty: a latch goes on taking frames until it is full.
            freezeCaptured_ = !freezeToggle || windowFull;
        } else if (cloudEngine && !freezeToggle) {
            for (int k = 0; k < bins; ++k) {
                const auto u = static_cast<std::size_t>(k);
                const float r = b.retention[u];
                const float mL = magnitude(fb.reL[k], fb.imL[k]);
                const float mR = magnitude(fb.reR[k], fb.imR[k]);
                b.cloudL[u] = mL > b.cloudL[u] ? 0.45f * mL + 0.55f * b.cloudL[u] : r * b.cloudL[u] + (1.0f - r) * mL;
                b.cloudR[u] = mR > b.cloudR[u] ? 0.45f * mR + 0.55f * b.cloudR[u] : r * b.cloudR[u] + (1.0f - r) * mR;
            }
        }
    }
    prevFreeze_ = freezeToggle;

    // The Vocoder: the body's band envelopes laid on the carrier, with a spectral tail of the decay's length.
    const bool vocoded = freezeFade_ < 0.998f && fb.hasSidechain;
    if (!vocoded && cloudEngine)
        clearTail();
    if (vocoded) {
        const int bands = std::clamp(static_cast<int>(std::lround(p[ParamId::bands])), 8, kMaxVocoderBands);
        if (bands != vocoderBands_) {
            vocoderBands_ = bands;
            for (int k = 0; k < bins; ++k) {
                const double hz = std::max(binHz * static_cast<double>(k), 1.0);
                int lo = 0;
                for (int band = 0; band < bands - 1; ++band)
                    if (vocoderBandWeight(band + 1, bands, hz, sampleRate_) > 0.0) {
                        lo = band;
                        break;
                    }
                if (vocoderBandWeight(bands - 1, bands, hz, sampleRate_) >= 1.0)
                    lo = bands - 1;
                b.bandLo[static_cast<std::size_t>(k)] = lo;
                b.bandFrac[static_cast<std::size_t>(k)] =
                    lo < bands - 1 ? static_cast<float>(vocoderBandWeight(lo + 1, bands, hz, sampleRate_)) : 0.0f;
            }
        }
        const auto carrier = static_cast<Carrier>(params_.choice(ParamId::carrier));
        const bool tuneNoise = carrier == Carrier::noise;
        for (auto& x : b.envMain)
            x = 0.0;
        for (auto& x : b.envCarr)
            x = 0.0;
        forEachStrip(bins, [&](std::size_t first, std::size_t count) noexcept HBA_NONBLOCKING {
            const float* sReL = fb.scReL + first;
            const float* sImL = fb.scImL + first;
            const float* sReR = fb.scReR + first;
            const float* sImR = fb.scImR + first;
            Strip carrierMag;
            for (std::size_t j = 0; j < count; ++j)
                carrierMag[j] = 0.5 * (magnitude(sReL[j], sImL[j]) + magnitude(sReR[j], sImR[j]));
            for (std::size_t j = 0; j < count; ++j) {
                const std::size_t u = first + j;
                const double m2 = static_cast<double>(b.inMag[u]) * static_cast<double>(b.inMag[u]);
                const double cm = carrierMag[j] * static_cast<double>(tuneNoise ? b.mask[u] : 1.0f);
                const auto lo = static_cast<std::size_t>(b.bandLo[u]);
                const double frac = static_cast<double>(b.bandFrac[u]);
                b.envMain[lo] += (1.0 - frac) * m2;
                b.envCarr[lo] += (1.0 - frac) * cm * cm;
                if (frac > 0.0 && lo + 1 < static_cast<std::size_t>(bands)) {
                    b.envMain[lo + 1] += frac * m2;
                    b.envCarr[lo + 1] += frac * cm * cm;
                }
            }
        });
        const double maxGain = std::pow(10.0, kVocoderMaxGainDb / 20.0);
        for (int band = 0; band < bands; ++band) {
            const auto u = static_cast<std::size_t>(band);
            b.bandGain[u] =
                b.envCarr[u] > 1.0e-12 ? std::clamp(std::sqrt(b.envMain[u] / b.envCarr[u]), 0.0, maxGain) : 0.0;
        }
        const double morph = static_cast<double>(p[ParamId::morph]);
        const double tiltDb = static_cast<double>(p[ParamId::carrierTilt]);
        const bool hasTilt = std::abs(tiltDb) > 1.0e-6;
        forEachStrip(bins, [&](std::size_t first, std::size_t count) noexcept HBA_NONBLOCKING {
            Strip gain;
            for (std::size_t j = 0; j < count; ++j) {
                const std::size_t u = first + j;
                const auto lo = static_cast<std::size_t>(b.bandLo[u]);
                const double frac = static_cast<double>(b.bandFrac[u]);
                gain[j] = (1.0 - frac) * b.bandGain[lo] +
                          (frac > 0.0 && lo + 1 < static_cast<std::size_t>(bands) ? frac * b.bandGain[lo + 1] : 0.0);
            }
            if (hasTilt)
                for (std::size_t j = 0; j < count; ++j)
                    gain[j] *= hba::dsp::loop::exp10(tiltDb * b.binTiltOctaves[first + j] / 20.0);
            StripF noiseMask, ring, fresh;
            for (std::size_t j = 0; j < count; ++j)
                noiseMask[j] = tuneNoise ? b.mask[first + j] : 1.0f;
            // The tail: last frame turned by the carrier's own phase advance in this bin (so a ring keeps the
            // carrier's pitch, not the bin's centre), ringing down at the bin's T60; new energy in at sqrt(1 - r^2),
            // so noise keeps its power and a steady tone rings up.
            for (std::size_t j = 0; j < count; ++j) {
                ring[j] = b.retention[first + j];
                fresh[j] = std::sqrt(std::max(0.0f, 1.0f - ring[j] * ring[j]));
            }
            const auto side = [&](const float* carrierRe, const float* carrierIm, float* re, float* im,
                                  float* previousRe, float* previousIm, float* tailRe,
                                  float* tailIm) noexcept HBA_NONBLOCKING {
                Strip voicedRe, voicedIm;
                StripF turnedRe, turnedIm;
                vocode(carrierRe, carrierIm, re, im, noiseMask, gain, morph, count, voicedRe, voicedIm);
                turnTail(carrierRe, carrierIm, previousRe, previousIm, tailRe, tailIm, first, count, turnedRe,
                         turnedIm);
                for (std::size_t j = 0; j < count; ++j) {
                    tailRe[j] = ring[j] * turnedRe[j] + fresh[j] * static_cast<float>(voicedRe[j]);
                    tailIm[j] = ring[j] * turnedIm[j] + fresh[j] * static_cast<float>(voicedIm[j]);
                }
                for (std::size_t j = 0; j < count; ++j) {
                    re[j] = tailRe[j];
                    im[j] = tailIm[j];
                }
            };
            side(fb.scReL + first, fb.scImL + first, fb.reL + first, fb.imL + first, &b.prevCarrReL[first],
                 &b.prevCarrImL[first], &b.tailReL[first], &b.tailImL[first]);
            side(fb.scReR + first, fb.scImR + first, fb.reR + first, fb.imR + first, &b.prevCarrReR[first],
                 &b.prevCarrImR[first], &b.tailReR[first], &b.tailImR[first]);
        });
    }

    // Width and Spin on the live (Vocoder) frame: each bin's side scaled by Width (0.5 as it was), then the pair
    // turned by its own spin. The frozen partials below carry their own place, as the Lattice's modes do.
    const double width = static_cast<double>(p[ParamId::width]);
    const double spin = static_cast<double>(p[ParamId::spin]);
    const double live = vocoded ? static_cast<double>(1.0f - freezeFade_) : 0.0;
    forEachStrip(bins, [&](std::size_t first, std::size_t count) noexcept HBA_NONBLOCKING {
        float* outReL = fb.reL + first;
        float* outImL = fb.imL + first;
        float* outReR = fb.reR + first;
        float* outImR = fb.imR + first;
        Strip lRe, lIm, rRe, rIm;
        const auto widen = [&](const float* left, const float* right, Strip& l, Strip& r) noexcept HBA_NONBLOCKING {
            for (std::size_t j = 0; j < count; ++j) {
                const double mid = 0.5 * (left[j] + right[j]);
                const double sideways = (left[j] - right[j]) * width;
                l[j] = mid + sideways;
                r[j] = mid - sideways;
            }
        };
        widen(outReL, outReR, lRe, rRe);
        widen(outImL, outImR, lIm, rIm);
        if (spin > 0.0) {
            Strip cosine, sine;
            for (std::size_t j = 0; j < count; ++j) {
                const double turn = b.binSpinTurn[first + j] * spinCycles_ + b.binSpinStart[first + j];
                const double angle = 0.25 * std::numbers::pi * spin * hba::dsp::loop::sin(turn);
                cosine[j] = hba::dsp::loop::cosQuarter(angle);
                sine[j] = hba::dsp::loop::sinQuarter(angle);
            }
            const auto turnPair = [&](Strip& l, Strip& r) noexcept HBA_NONBLOCKING {
                for (std::size_t j = 0; j < count; ++j) {
                    const double left = cosine[j] * l[j] - sine[j] * r[j];
                    const double right = sine[j] * l[j] + cosine[j] * r[j];
                    l[j] = left;
                    r[j] = right;
                }
            };
            turnPair(lRe, rRe);
            turnPair(lIm, rIm);
        }
        for (std::size_t j = 0; j < count; ++j) {
            outReL[j] = static_cast<float>(live * lRe[j]);
            outImL[j] = static_cast<float>(live * lIm[j]);
            outReR[j] = static_cast<float>(live * rRe[j]);
            outImR[j] = static_cast<float>(live * rIm[j]);
        }
    });

    // The frozen cloud, sung on the chord's partials at their exact frequencies: each Lattice mode (and its octave,
    // with Shimmer) written into the frame as a steady sine through the analysis window's transform
    // (pv/resonator.h hannBinKernel), as loud as what the cloud holds at that frequency, panned as the mode is. Its
    // phase runs at the partial's frequency with a little walk, so the cloud breathes without leaving the pitch.
    if (freezeFade_ > 0.002f) {
        double loudestSide = 1.0e-12;
        for (int i = 0; i < b.modes.count; ++i) {
            const Mode& m = b.modes.mode[static_cast<std::size_t>(i)];
            loudestSide = std::max(loudestSide, std::max(m.gainL, m.gainR));
        }
        const double hopSecondsF = static_cast<double>(fb.hopSize) * invSr_;
        const auto cloudAt = [&](const std::array<float, Buffers::kNumBins>& cloud, double c) {
            const int k0 = std::clamp(static_cast<int>(std::floor(c)), 0, bins - 2);
            const double frac = std::clamp(c - static_cast<double>(k0), 0.0, 1.0);
            return (1.0 - frac) * static_cast<double>(cloud[static_cast<std::size_t>(k0)]) +
                   frac * static_cast<double>(cloud[static_cast<std::size_t>(k0 + 1)]);
        };
        const auto write = [&](double c, double phase, double aL, double aR) {
            const double cp = std::cos(phase), sp = std::sin(phase);
            const int lo = std::max(1, static_cast<int>(std::floor(c)) - 2);
            const int hi = std::min(bins - 2, static_cast<int>(std::floor(c)) + 3);
            for (int k = lo; k <= hi; ++k) {
                double kr = 0.0, ki = 0.0;
                hannBinKernel(static_cast<double>(k), c, fb.fftSize, kr, ki);
                const double vr = kr * cp - ki * sp, vi = kr * sp + ki * cp;
                fb.reL[k] += static_cast<float>(aL * vr);
                fb.imL[k] += static_cast<float>(aL * vi);
                fb.reR[k] += static_cast<float>(aR * vr);
                fb.imR[k] += static_cast<float>(aR * vi);
            }
        };
        const double fade = static_cast<double>(freezeFade_);
        for (int i = 0; i < b.modes.count; ++i) {
            const auto u = static_cast<std::size_t>(i);
            const Mode& m = b.modes.mode[u];
            const double advance = kTwoPi * m.hz * hopSecondsF;
            b.partialPhase[u] = std::fmod(b.partialPhase[u] + advance + 0.12 * jitter_.nextBipolar(), kTwoPi);
            b.octavePhase[u] = std::fmod(b.octavePhase[u] + 2.0 * advance + 0.12 * jitter_.nextBipolar(), kTwoPi);
            if (m.gainL == 0.0 && m.gainR == 0.0)
                continue;
            const double c = m.hz / binHz;
            if (c < 2.0 || c > static_cast<double>(bins - 4))
                continue;
            const double wL = m.gainL / loudestSide, wR = m.gainR / loudestSide;
            const double levelL = cloudAt(b.cloudL, c), levelR = cloudAt(b.cloudR, c);
            write(c, b.partialPhase[u], fade * levelL * wL, fade * levelR * wR);
            if (shimmer > 0.001f && 2.0 * c < static_cast<double>(bins - 4))
                write(2.0 * c, b.octavePhase[u], fade * 0.55 * static_cast<double>(shimmer) * levelL * wL,
                      fade * 0.55 * static_cast<double>(shimmer) * levelR * wR);
        }
    }

    // The Bark auto-tame: a bin standing above its neighbours (a window that widens with frequency) is cut, the more
    // the nearer the focus; fast down, slow back. Its cut per Bark band is reported by energy.
    const double tame = static_cast<double>(p[ParamId::tame]);
    const double select = static_cast<double>(p[ParamId::tameSelect]);
    const double focus = static_cast<double>(p[ParamId::tameFocusHz]);
    float* preTame = b.preTame.data() + kTameReach;
    for (int k = 1; k < bins - 1; ++k)
        preTame[k] = 0.5f * (magnitude(fb.reL[k], fb.imL[k]) + magnitude(fb.reR[k], fb.imR[k]));
    const double focusOctaves = tameFocusOctaves(focus);
    std::array<double, kBarkBands> num{}, den{};
    for (int first = 1; first < bins - 1;) {
        // Neighbouring bins reach as far as each other for most of the spectrum.
        const auto fu = static_cast<std::size_t>(first);
        const int reach = b.binReach[fu];
        std::size_t count = 1;
        while (count < kStrip && first + static_cast<int>(count) < bins - 1 && b.binReach[fu + count] == reach)
            ++count;
        const float* pre = preTame + first;
        Strip target;
        if (tame > 0.005) {
            Strip around{};
            for (int offset = -reach; offset <= reach; ++offset) {
                if (std::abs(offset) <= 1)
                    continue;
                const float* neighbour = pre + offset;
                for (std::size_t j = 0; j < count; ++j)
                    around[j] += static_cast<double>(neighbour[j]);
            }
#pragma clang loop vectorize(enable)
            for (std::size_t j = 0; j < count; ++j) {
                const double average = around[j] / b.binNeighbours[fu + j];
                const double weight = binTameFocusWeight(b.binTameOctaves[fu + j] - focusOctaves);
                target[j] = tameTarget(static_cast<double>(pre[j]) / (average + 1.0e-5), select, tame, weight);
            }
        } else {
            for (std::size_t j = 0; j < count; ++j)
                target[j] = 1.0;
        }
        float* smooth = b.tameSmooth.data() + first;
        for (std::size_t j = 0; j < count; ++j) {
            const auto to = static_cast<float>(target[j]);
            smooth[j] += (to < smooth[j] ? 0.45f : 0.16f) * (to - smooth[j]);
        }
        for (float* part : {fb.reL + first, fb.imL + first, fb.reR + first, fb.imR + first})
            for (std::size_t j = 0; j < count; ++j)
                part[j] *= smooth[j];
        for (std::size_t j = 0; j < count; ++j) {
            const double pw = static_cast<double>(pre[j]) * static_cast<double>(pre[j]);
            const double g = static_cast<double>(smooth[j]);
            const auto band = static_cast<std::size_t>(b.binBark[fu + j]);
            num[band] += pw * g * g;
            den[band] += pw;
        }
        first += static_cast<int>(count);
    }
    for (std::size_t band = 0; band < static_cast<std::size_t>(kBarkBands); ++band)
        b.stftTameDb[band] = den[band] > 1.0e-14
                                 ? static_cast<float>(-10.0 * std::log10(std::max(num[band] / den[band], 1.0e-6)))
                                 : 0.0f;

    fb.reL[0] = fb.imL[0] = fb.reR[0] = fb.imR[0] = 0.0f;
    fb.reL[bins - 1] = fb.imL[bins - 1] = fb.reR[bins - 1] = fb.imR[bins - 1] = 0.0f;
    telemetry_.frozen = wantFrozen;
}

// The Vocoder's carrier when it is not the sidechain: the chord's voices as band-limited saws or pulses, or noise
// (which the frame tunes to the partials).
double Engine::carrierSample(double& right) noexcept HBA_NONBLOCKING {
    const auto carrier = static_cast<Carrier>(params_.choice(ParamId::carrier));
    if (carrier == Carrier::noise) {
        right = noise_.nextBipolar() * 0.25;
        return noise_.nextBipolar() * 0.25;
    }
    double l = 0.0, r = 0.0;
    const double weight = control_.carrierWeight;
    // Shimmer: each voice's octave too (the frame's spectral tail never feeds back on itself).
    const double octave = 0.6 * static_cast<double>(control_.played[ParamId::shimmer]);
    for (int v = 0; v < voices_.count; ++v) {
        const auto u = static_cast<std::size_t>(v);
        const auto& voice = voices_.voice[u];
        if (voice.level == 0.0)
            continue;
        const double inc = std::min(voices_.voice[u].hz * invSr_, 0.45);
        double& ph = carrierPhase_[u];
        ph += inc;
        ph -= std::floor(ph);
        double x = carrier == Carrier::pulse ? hba::dsp::polyBlepPulse(ph, inc, 0.5) : hba::dsp::polyBlepSaw(ph, inc);
        const double upper = octave + std::abs(voice.slide);
        x *= 1.0 + std::min(0.0, voice.slide) * 0.85;
        if (upper > 0.001 && 2.0 * inc < 0.45) {
            double& ph2 = carrierOctavePhase_[u];
            ph2 += 2.0 * inc;
            ph2 -= std::floor(ph2);
            x += (octave + voice.slide) * (carrier == Carrier::pulse ? hba::dsp::polyBlepPulse(ph2, 2.0 * inc, 0.5)
                                                                     : hba::dsp::polyBlepSaw(ph2, 2.0 * inc));
        }
        x *= voice.gain() * (1.0 + voice.pressure);
        const PanGains& pan = control_.carrierPan[u];
        l += x * weight * pan.left;
        r += x * weight * pan.right;
    }
    right = r;
    return l;
}

void Engine::analyse(float inSample, float outSample) noexcept HBA_NONBLOCKING {
    auto& b = *buf_;
    constexpr int kMask = kAnalysisSize - 1;
    b.ringIn[static_cast<std::size_t>(analysePos_)] = inSample;
    b.ringOut[static_cast<std::size_t>(analysePos_)] = outSample;
    analysePos_ = (analysePos_ + 1) & kMask;
    if (++analyseHop_ < kAnalysisHop)
        return;
    analyseHop_ = 0;
    for (int i = 0; i < kAnalysisSize; ++i) {
        const auto idx = static_cast<std::size_t>((analysePos_ + i) & kMask);
        const float w = b.window[static_cast<std::size_t>(i)];
        b.timeIn[static_cast<std::size_t>(i)] = b.ringIn[idx] * w;
        b.timeOut[static_cast<std::size_t>(i)] = b.ringOut[idx] * w;
    }
    b.fft.forwardStereo(b.timeIn.data(), b.timeOut.data(), b.inRe.data(), b.inIm.data(), b.outRe.data(), b.outIm.data(),
                        b.scratchRe.data(), b.scratchIm.data());
    // A full-scale sine's bin reads N/4 with the Hann window: scale by 4/N to read 0 dBFS.
    constexpr float kScale = 4.0f / static_cast<float>(kAnalysisSize);
    const double binHz = sampleRate_ / static_cast<double>(kAnalysisSize);
    constexpr int kBins = kAnalysisSize / 2 + 1;
    const auto magAt = [&](const auto& re, const auto& im, int k) {
        const auto u = static_cast<std::size_t>(std::clamp(k, 0, kBins - 1));
        return std::hypot(re[u], im[u]) * kScale;
    };
    for (int col = 0; col < kSpectrumBins; ++col) {
        const double centre = spectrumBinHz(col);
        const double lo = centre * std::exp2(-1.0 / 24.0) / binHz;
        const double hi = centre * std::exp2(1.0 / 24.0) / binHz;
        float in = 0.0f, out = 0.0f;
        if (centre >= 0.5 * sampleRate_) {
            in = out = 0.0f;
        } else if (hi - lo < 1.0) {
            const double at = centre / binHz;
            const int k0 = static_cast<int>(std::floor(at));
            const float frac = static_cast<float>(at - static_cast<double>(k0));
            in = magAt(b.inRe, b.inIm, k0) * (1.0f - frac) + magAt(b.inRe, b.inIm, k0 + 1) * frac;
            out = magAt(b.outRe, b.outIm, k0) * (1.0f - frac) + magAt(b.outRe, b.outIm, k0 + 1) * frac;
        } else {
            for (int k = static_cast<int>(std::ceil(lo)); k <= static_cast<int>(std::floor(hi)); ++k) {
                in = std::max(in, magAt(b.inRe, b.inIm, k));
                out = std::max(out, magAt(b.outRe, b.outIm, k));
            }
        }
        telemetry_.inSpectrum[static_cast<std::size_t>(col)] = static_cast<float>(dbFs(in));
        telemetry_.outSpectrum[static_cast<std::size_t>(col)] = static_cast<float>(dbFs(out));
    }
    ++telemetry_.spectrumFrame;
}

void Engine::synthesizeDemoSample(double& outL, double& outR) noexcept HBA_NONBLOCKING {
    const double bpm = std::clamp(transport_.bpm, 60.0, 220.0);
    demoStepPhase_ += (bpm / 60.0) * 4.0 * invSr_;
    if (demoStepPhase_ >= 1.0) {
        demoStepPhase_ -= 1.0;
        demoStep_ = (demoStep_ + 1) & 15;
        if (demoStep_ == 0 || demoStep_ == 10) {
            demoKickEnv_ = 1.0;
            demoKickPhase_ = 0.0;
        }
        if (demoStep_ == 4 || demoStep_ == 12)
            demoSnareEnv_ = 1.0;
        if ((demoStep_ & 1) == 0 || demoStep_ == 15)
            demoHatEnv_ = (demoStep_ & 1) ? 0.55 : 0.85;
    }
    const double baseHz = (demoStep_ >= 12) ? 48.999 : 43.654;
    demoPhase1_ += baseHz * 1.007 * invSr_;
    demoPhase2_ += baseHz * 0.993 * invSr_;
    demoPhaseSub_ += baseHz * invSr_;
    demoPhase1_ -= std::floor(demoPhase1_);
    demoPhase2_ -= std::floor(demoPhase2_);
    demoPhaseSub_ -= std::floor(demoPhaseSub_);
    const double saw1 = 2.0 * demoPhase1_ - 1.0;
    const double saw2 = 2.0 * demoPhase2_ - 1.0;
    const double sweepHz = 520.0 + 1650.0 * (0.5 + 0.5 * std::sin(freeSec_ * 2.2));
    const auto reese = hba::dsp::SvfCoefs::make(sweepHz, 1.35, sampleRate_);
    const double fL = std::tanh(demoReeseL_.lowpass(reese, 0.55 * saw1 + 0.45 * saw2) * 2.1);
    const double fR = std::tanh(demoReeseR_.lowpass(reese, 0.45 * saw1 + 0.55 * saw2) * 2.1);
    const double sub = std::sin(kTwoPi * demoPhaseSub_) * 0.42;
    double kick = 0.0;
    if (demoKickEnv_ > 1.0e-4) {
        demoKickPhase_ += kTwoPi * (46.0 + 210.0 * demoKickEnv_ * demoKickEnv_) * invSr_;
        kick = std::sin(demoKickPhase_) * demoKickEnv_ * 0.58;
        demoKickEnv_ *= demoKickDecay_;
    }
    const double wn = demoRng_.nextBipolar();
    double snare = 0.0;
    if (demoSnareEnv_ > 1.0e-4) {
        snare = demoSnare_.bandpass(demoSnareCoefs_, wn) * demoSnareEnv_ * 0.72;
        demoSnareEnv_ *= demoSnareDecay_;
    }
    double hat = 0.0;
    if (demoHatEnv_ > 1.0e-4) {
        hat = wn * demoHatEnv_ * 0.16;
        demoHatEnv_ *= demoHatDecay_;
    }
    outL = (fL * 0.34 + sub * 0.35 + kick + snare + hat) * 0.58;
    outR = (fR * 0.34 + sub * 0.35 + kick + snare * 0.92 - hat * 0.85) * 0.58;
}

void Engine::process(const float* inL, const float* inR, const float* sidechainL, const float* sidechainR, float* outL,
                     float* outR, int numSamples) noexcept HBA_NONBLOCKING {
    hba::dsp::ScopedFlushDenormals flush;
    if (numSamples <= 0 || outL == nullptr || outR == nullptr)
        return;
    auto& b = *buf_;
    const Params& set = params_;
    const bool zeroLatency = zeroLatency_;
    const EngineMode active = activeEngine();
    const double subMono = set.flag(ParamId::subMono) ? 1.0 : 0.0;
    if (subMono != subMono_.target)
        subMono_.to(subMono, switchSamples_);
    const bool demoOn = set.flag(ParamId::demo);
    const bool limitOn = set.flag(ParamId::limitOn);
    const auto gritShaper = mapGritType(set.choice(ParamId::gritType));
    const auto carrier = static_cast<Carrier>(set.choice(ParamId::carrier));
    const bool hasSc = sidechainL != nullptr && sidechainR != nullptr;

    const double bpm = std::clamp(transport_.bpm, 20.0, 999.0);
    const double ppqPerSample = (bpm / 60.0) * invSr_;
    if (transport_.playing)
        hostPpq_ = transport_.ppq;

    const double smCoef = smCoef_;
    const double weightCoef = weightCoef_;
    const double gateCoef = gateCoef_;
    const double powCoef = powCoef_;
    const double fastCoef = fastCoef_;
    const double rmsAttack = rmsAttack_;
    const double rmsRelease = rmsRelease_;
    const double grRelease = grRelease_;
    const double frozenCoef = frozenCoef_;
    const double scDecay = 1.0 - scDecayCoef_;
    const double combEnvCoef = combEnvCoef_;
    const double hitHoldSamples = 0.08 * sampleRate_;

    float inPeakL = 0.0f, inPeakR = 0.0f, peakL = 0.0f, peakR = 0.0f;
    double minGr = 1.0;
    bool heard = false;

    std::array<float, hba::dsp::kMaxOversampling> osL{}, osR{}, alL{}, alR{};

    for (int i = 0; i < numSamples; ++i) {
        if (controlCountdown_ <= 0) {
            updateControl(hasSc && sidechainRms_ > 1.0e-4);
            controlCountdown_ = kControlStride;
        }
        --controlCountdown_;
        Control& ctl = control_;
        const Params& p = ctl.played;

        hostPpq_ += ppqPerSample;
        notePpq_ += ppqPerSample;
        freeSec_ += invSr_;
        noteSec_ += invSr_;
        ++samples_;

        const double inGain = smInput_.step(ctl.targetInGain, smCoef);
        const double outGain = smOutput_.step(ctl.targetOutGain, smCoef);
        const double subGain = smSub_.step(ctl.targetSubGain, smCoef);
        const double midiGate = smMidiGate_.step(ctl.midiWaiting ? 0.0 : 1.0, gateCoef);
        const double color = smColor_.step(ctl.targetColor, smCoef) * midiGate;
        const double shieldAmt = smShield_.step(static_cast<double>(p[ParamId::shield]), smCoef);
        const double grit = smGrit_.step(ctl.targetGrit, smCoef);
        const double splitHz = smSplit_.step(static_cast<double>(p[ParamId::subLockHz]), smCoef);
        const double talk = smTalk_.step(ctl.targetTalk, smCoef);
        const double mono = subMono_.next();
        const double match = smMatch_.step(ctl.matchTarget, ctl.matchCoef);
        for (int e = 0; e < kEngineCount; ++e) {
            auto& w = engineWeight_[static_cast<std::size_t>(e)];
            w += weightCoef * ((e == static_cast<int>(active) ? 1.0 : 0.0) - w);
        }
        const double wLattice = engineWeight_[0], wComb = engineWeight_[1];
        const double wSpectral = engineWeight_[2] + engineWeight_[3];

        double xL = (inL != nullptr && std::isfinite(inL[i])) ? static_cast<double>(inL[i]) * inGain : 0.0;
        double xR = (inR != nullptr && std::isfinite(inR[i])) ? static_cast<double>(inR[i]) * inGain : 0.0;
        if (demoOn) {
            double dL = 0.0, dR = 0.0;
            synthesizeDemoSample(dL, dR);
            xL += dL;
            xR += dR;
        }
        inPeakL = std::max(inPeakL, static_cast<float>(std::abs(xL)));
        inPeakR = std::max(inPeakR, static_cast<float>(std::abs(xR)));
        const double inPow = 0.5 * (xL * xL + xR * xR);
        const double inRms = std::sqrt(inPow);
        inputRms_ += (inRms > inputRms_ ? rmsAttack : rmsRelease) * (inRms - inputRms_);

        double scL = 0.0, scR = 0.0;
        if (hasSc) {
            scL = std::isfinite(sidechainL[i]) ? static_cast<double>(sidechainL[i]) : 0.0;
            scR = std::isfinite(sidechainR[i]) ? static_cast<double>(sidechainR[i]) : 0.0;
            const double rms = std::sqrt(0.5 * (scL * scL + scR * scR));
            sidechainRms_ += (rms > sidechainRms_ ? rmsAttack : rmsRelease) * (rms - sidechainRms_);
        } else {
            sidechainRms_ *= scDecay;
        }

        // 1. The sub crossover (LR4).
        if (std::abs(splitHz - splitHz_) > 1.0e-4) {
            splitCoefs_ = hba::dsp::butterworth(splitHz, sampleRate_);
            splitHz_ = splitHz;
        }
        double subL = 0.0, highL = 0.0, subR = 0.0, highR = 0.0;
        splitL_.process(splitCoefs_, xL, subL, highL);
        splitR_.process(splitCoefs_, xR, subR, highR);
        if (mono > 0.0) {
            const double m = 0.5 * (subL + subR);
            subL = mono * m + (1.0 - mono) * subL;
            subR = mono * m + (1.0 - mono) * subR;
        }
        subL *= subGain;
        subR *= subGain;

        // 2. The shield: hits pass, the body is coloured (trans + body == high, exactly).
        double transL = 0.0, transR = 0.0, bodyL = 0.0, bodyR = 0.0;
        (void)shield_.process(highL, highR, shieldAmt, static_cast<double>(p[ParamId::shieldSens]), transL, transR,
                              bodyL, bodyR);
        const double raw = shield_.mask();
        if (raw > 0.5 && prevTransient_ <= 0.5 && !playingStrings_ && heldCount_ + sustainedCount_ == 0 &&
            (lastHitSample_ < 0 || static_cast<double>(samples_ - lastHitSample_) > hitHoldSamples)) {
            registerHit();
            releasePpq_ = 0.0; // a hit is let go at once: an Envelope modulator plays its release from it
        }
        prevTransient_ = raw;

        // 3. The colour, excited by everything above Sub Lock: the hits ring the chord too (and still pass dry).
        const double excite = 0.5 * (highL + highR);
        frozenFade_ += frozenCoef * ((ctl.frozen ? 1.0 : 0.0) - frozenFade_);
        const double feed = excite * (1.0 - frozenFade_);
        double tdL = 0.0, tdR = 0.0;
        if (wLattice > kEngineAudible) {
            double l = 0.0, r = 0.0;
            b.lattice.process(feed, l, r);
            tdL += wLattice * l;
            tdR += wLattice * r;
            latticeRunning_ = true;
        } else if (latticeRunning_) { // faded out: its ring must not come back when it is chosen again
            b.lattice.reset();
            latticeRunning_ = false;
        }
        if (wComb <= kEngineAudible && combRunning_) {
            b.combs.reset();
            combRunning_ = false;
        }
        if (wComb > kEngineAudible) {
            combRunning_ = true;
            double l = 0.0, r = 0.0;
            b.combs.process(feed, l, r);
            l = hba::dsp::softClip(l, 0.95, 1.85);
            r = hba::dsp::softClip(r, 0.95, 1.85);
            combEnv_ += combEnvCoef * (std::max(std::abs(l), std::abs(r)) - combEnv_);
            l = combTame_[0].process(ctl.combTame, l);
            r = combTame_[1].process(ctl.combTame, r);
            tdL += wComb * l;
            tdR += wComb * r;
        }

        double wetL = tdL, wetR = tdR;
        double dryL = bodyL, dryR = bodyR;
        double bypassL = subL + transL, bypassR = subR + transR;
        if (!zeroLatency) {
            bypassL = subDelayL_.process(subL) + transDelayL_.process(transL);
            bypassR = subDelayR_.process(subR) + transDelayR_.process(transR);
            dryL = bodyDelayL_.process(bodyL);
            dryR = bodyDelayR_.process(bodyR);
            wetL = wetDelayL_.process(tdL);
            wetR = wetDelayR_.process(tdR);

            const double wHeard = spectralWeight_.process(wSpectral);
            const bool runStft = wSpectral > kEngineAudible || wHeard > kEngineAudible;
            if (runStft && !stftRunning_) {
                // Back from the time-domain engines: the STFT's buffers and tails are stale.
                b.stft.reset();
                stftFrames_ = 0;
                stftCutIn_ = wHeard <= kEngineAudible;
                clearTail();
                if (!ctl.frozen)
                    freezeCaptured_ = false;
                freezeFade_ = (active == EngineMode::freeze || ctl.frozen) ? 1.0f : 0.0f;
            }
            stftRunning_ = runStft;
            if (runStft) {
                double cL = 0.0, cR = 0.0;
                const bool useSc = carrier == Carrier::sidechain && hasSc && sidechainRms_ > 1.0e-4;
                if (useSc) {
                    cL = scL;
                    cR = scR;
                } else {
                    cL = carrierSample(cR);
                }
                float sL = 0.0f, sR = 0.0f;
                b.stft.processSample(static_cast<float>(highL), static_cast<float>(highR), static_cast<float>(cL),
                                     static_cast<float>(cR), true, sL, sR,
                                     [this](Stft::FrameBuffers& fb) noexcept { processFrame(fb); });
                wetL += wHeard * static_cast<double>(sL);
                wetR += wHeard * static_cast<double>(sR);
            } else if (!ctl.frozen) {
                freezeCaptured_ = prevFreeze_ = false; // let go on another engine: the next latch takes a new cloud
            }
        } else {
            stftRunning_ = false;
        }

        // 4. The vowel, the colour held above Sub Lock, and the level matcher.
        if (talk > 1.0e-4) {
            double fL = 0.0, fR = 0.0;
            for (std::size_t f = 0; f < 3; ++f) {
                fL += ctl.formantGain[f] * formantState_[0][f].bandpass(ctl.formant[f], wetL);
                fR += ctl.formantGain[f] * formantState_[1][f].bandpass(ctl.formant[f], wetR);
            }
            wetL += talk * (fL - wetL);
            wetR += talk * (fR - wetR);
        }
        wetL = wetHpL_.process(splitCoefs_, wetL);
        wetR = wetHpR_.process(splitCoefs_, wetR);
        const double dryNow = 0.5 * (dryL * dryL + dryR * dryR);
        dryPow_ += powCoef * (dryNow - dryPow_);
        dryFast_ += fastCoef * (dryNow - dryFast_);
        matchPow_ += ctl.matchPowCoef * (dryNow - matchPow_);
        wetPow_ += ctl.matchPowCoef * (0.5 * (wetL * wetL + wetR * wetR) - wetPow_);
        wetL *= match;
        wetR *= match;

        double midL = (1.0 - color) * dryL + color * wetL;
        double midR = (1.0 - color) * dryR + color * wetR;

        // 5. Grit on the coloured body (oversampled ADAA2); the sub and hits take the same trip so they stay aligned.
        const bool shapeOn = grit > 1.0e-4;
        if (gritShaper != shaperTo_ && (shaperMix_.remaining == 0 || !shapeOn)) { // one during a fade waits for its end
            shaperFrom_ = std::exchange(shaperTo_, gritShaper);
            shaperMix_.snap(shapeOn ? 0.0 : 1.0);
            shaperMix_.to(1.0, switchSamples_);
        }
        const double shaperMix = shaperMix_.next();
        const double driveGain = 1.0 + grit * 5.2;
        const double invComp = 1.0 / (1.0 + grit * 1.15);
        const auto gritSample = [&](hba::dsp::MultiShaperAdaa2& shaper, double x) noexcept {
            if (!shapeOn)
                return shaper.bypass(x);
            double dry = 0.0;
            const double s = shaper.process(x, driveGain, 0.06 * grit, shaperFrom_, shaperTo_, shaperMix, dry);
            return dry * (1.0 - grit) + s * invComp * grit;
        };
        if (preparedOsFactor_ <= 1) {
            midL = gritSample(shaperL_, midL);
            midR = gritSample(shaperR_, midR);
            bypassL = std::exchange(alignZ1L_, bypassL);
            bypassR = std::exchange(alignZ1R_, bypassR);
        } else {
            osL_.up(static_cast<float>(midL), osL.data());
            osR_.up(static_cast<float>(midR), osR.data());
            alignOsL_.up(static_cast<float>(bypassL), alL.data());
            alignOsR_.up(static_cast<float>(bypassR), alR.data());
            for (int os = 0; os < preparedOsFactor_; ++os) {
                const auto idx = static_cast<std::size_t>(os);
                osL[idx] = static_cast<float>(gritSample(shaperL_, static_cast<double>(osL[idx])));
                osR[idx] = static_cast<float>(gritSample(shaperR_, static_cast<double>(osR[idx])));
                alL[idx] = static_cast<float>(std::exchange(alignZ1L_, static_cast<double>(alL[idx])));
                alR[idx] = static_cast<float>(std::exchange(alignZ1R_, static_cast<double>(alR[idx])));
            }
            midL = static_cast<double>(osL_.down(osL.data()));
            midR = static_cast<double>(osR_.down(osR.data()));
            bypassL = static_cast<double>(alignOsL_.down(alL.data()));
            bypassR = static_cast<double>(alignOsR_.down(alR.data()));
        }

        // 6. Air on the coloured body, then everything back together, the output level and the ceiling.
        ctl.air.b0 += ctl.airStep.b0;
        ctl.air.b1 += ctl.airStep.b1;
        ctl.air.b2 += ctl.airStep.b2;
        ctl.air.a1 += ctl.airStep.a1;
        ctl.air.a2 += ctl.airStep.a2;
        midL = airL_.process(ctl.air, midL);
        midR = airR_.process(ctl.air, midR);
        double yL = dcL_.process((bypassL + midL) * outGain);
        double yR = dcR_.process((bypassR + midR) * outGain);
        if (limitOn) {
            const double ceiling = ctl.targetCeilingGain;
            const double inst = hba::dsp::softClipLinked(yL, yR, ceiling * 0.78, ceiling);
            grEnv_ = inst < grEnv_ ? inst : grEnv_ + grRelease * (inst - grEnv_);
            minGr = std::min(minGr, grEnv_);
        } else {
            yL = hba::dsp::softGuard(yL, 2.5, 4.0);
            yR = hba::dsp::softGuard(yR, 2.5, 4.0);
            grEnv_ += grRelease * (1.0 - grEnv_);
        }
        const float fL = std::isfinite(yL) ? static_cast<float>(yL) : 0.0f;
        const float fR = std::isfinite(yR) ? static_cast<float>(yR) : 0.0f;
        outL[i] = fL;
        outR[i] = fR;
        peakL = std::max(peakL, std::abs(fL));
        peakR = std::max(peakR, std::abs(fR));
        heard = heard || inPow > 1.0e-7 || std::abs(fL) > 3.0e-4 || std::abs(fR) > 3.0e-4;
        analyse(static_cast<float>(0.5 * (xL + xR)), 0.5f * (fL + fR));
    }

    const Control& c = control_;
    auto& t = telemetry_;
    t.sampleRate = static_cast<float>(sampleRate_);
    t.latencySamples = latencySamples();
    t.tameDb = active == EngineMode::lattice
                   ? b.latticeTameDb
                   : (active == EngineMode::comb ? std::array<float, kBarkBands>{} : b.stftTameDb);
    if (active == EngineMode::comb)
        for (int band = 0; band < kBarkBands; ++band)
            t.tameDb[static_cast<std::size_t>(band)] = static_cast<float>(
                -20.0 * std::log10(std::max(combTameGain(c.combTame, barkCentreHz(band), sampleRate_), 1.0e-6)));
    t.voiceHz = {};
    t.voiceCount = 0;
    for (int i = 0; i < voices_.count; ++i) {
        const auto& v = voices_.voice[static_cast<std::size_t>(i)];
        if (v.level <= 0.0)
            continue;
        const auto u = static_cast<std::size_t>(t.voiceCount++);
        t.voiceHz[u] = static_cast<float>(v.hz);
        t.playedVoices[u] = v;
    }
    t.rootNote = voices_.rootNote;
    t.chord = chordNow_;
    t.slot = place_.slot;
    t.nextSlot = place_.next;
    t.slotPhase = static_cast<float>(place_.phase);
    t.progressing = !midiChord_ && set.choice(ParamId::progression) != static_cast<int>(Progression::hold);
    t.midiChord = midiChord_;
    t.midiWaiting = c.midiWaiting;
    t.spinCycles = spinCycles_;
    t.inPeakL = inPeakL;
    t.inPeakR = inPeakR;
    t.peakL = peakL;
    t.peakR = peakR;
    t.gainReductionDb = static_cast<float>(std::max(0.0, -hba::dsp::gainToDb(std::clamp(minGr, 1.0e-3, 1.0))));
    t.matchDb = static_cast<float>(hba::dsp::gainToDb(std::max(smMatch_.value(), 1.0e-6)));
    t.crest = static_cast<float>(shield_.ratio());
    t.shieldMask = static_cast<float>(shield_.mask() * std::clamp(smShield_.value(), 0.0, 1.0));
    t.sidechainConnected = hasSc;
    t.sidechainHeard = hasSc && sidechainRms_ > 1.0e-4;
    if (active == EngineMode::lattice || active == EngineMode::comb)
        t.frozen = c.frozen;
    t.sounding = heard || demoOn;
    for (std::size_t i = 0; i < kParamCount; ++i) {
        const auto id = static_cast<ParamId>(i);
        float v = c.played.values[i];
        if (const auto d = modDestFor(id))
            v = static_cast<float>(hba::core::displayValue(modDestInfo(*d), static_cast<double>(v)));
        t.played[i] = v;
    }
    for (std::size_t s = 0; s < c.sources.size(); ++s)
        t.source[s] = static_cast<float>(c.sources[s]);
    t.route = c.sends;
    for (int m = 0; m < kModCount; ++m) {
        const auto mi = static_cast<std::size_t>(m);
        t.modValue[mi] = static_cast<float>(c.modSends[mi]);
        t.modPhase[mi] = c.modPhase[mi];
        const auto time = hba::dsp::resolveLaneTime(c.mods, m);
        t.modTime[mi] = time;
        t.modClock[mi] = time.mode == ModMode::freeRun      ? c.clock.freeSec
                         : time.mode == ModMode::freeRetrig ? c.clock.noteSec
                         : time.mode == ModMode::sync       ? c.clock.hostPpq
                                                            : c.clock.notePpq;
    }
}

} // namespace pv
