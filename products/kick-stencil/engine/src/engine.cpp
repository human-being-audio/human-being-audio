// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "dt/engine.h"

#include "body_shaper.h"
#include "dt/kick.h"
#include "dt/shaper.h"

#include <hba/core/modulation.h>
#include <hba/core/smf.h>
#include <hba/dsp/adaa.h>
#include <hba/dsp/allpass.h>
#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/harmonic_phase.h>
#include <hba/dsp/lane_math.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/random.h>
#include <hba/dsp/sample_exchange.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/transport_run.h>
#include <hba/dsp/voice_allocator.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <limits>
#include <mutex>
#include <vector>

namespace dt {

namespace {

using engine_detail::BodyShaper;
using kick::kHarmonicPartials;
using kick::kMembraneModes;

inline constexpr int kMaxVoices = 4;
// With all kMaxVoices busy, the oldest fades out over kStealFadeMs while the new hit plays on one of these.
inline constexpr int kReleaseVoices = 2;
inline constexpr double kStealFadeMs = 2.0;
inline constexpr int kDisperserPairs = kick::kDisperserPairs;
inline constexpr int kScRingSize = 4096;
// The Sub-Link root finder reads its ring at about 48 kHz whatever the host rate (it decimates above it), so
// its 30..140 Hz search fits the ring at every rate.
inline constexpr double kScRingRate = 48000.0;
// The cavity's feedback delay is half a period at Cavity tune: at the lowest tune that is fs / 90 samples.
inline constexpr double kCavityMinTwiceHz = 90.0;
// Meter ballistics: held peaks fall this fast whatever the rate or block size.
inline constexpr double kPeakFallDbPerSec = 20.0;
inline constexpr double kGrFallDbPerSec = 40.0;
// The macros glide to a new value over this time constant, so a macro move never steps a level.
inline constexpr double kMacroSmoothSec = 0.010;
// The phase rotator's angle glides with this time constant (100 samples at 48 kHz).
inline constexpr double kRotateSmoothSec = 100.0 / 48000.0;

// The click as the audio thread plays it: resampled to the engine's rate with its offset applied (resampleClick),
// so a voice reads its n-th sample n samples into the hit.
struct ClickSlot {
    std::array<float, ClickSample::kMaxSamples> mono{};
    int length = 0;
    float polarity = 1.0f;
};

// What a voice reads its click sample from.
struct ClickView {
    const float* mono = nullptr;
    int length = 0;
    float polarity = 1.0f;

    static ClickView of(const ClickSlot& slot) noexcept HBA_NONBLOCKING {
        return {slot.mono.data(), slot.length, slot.polarity};
    }
};

// The active routes, sorted by when their destination is read. Routes to destinations read every sample (per
// voice) or by the bus go through a map table per slot; routes to destinations read at the hit are sampled
// exactly (hba::dsp::mapSource) when the hit starts.
struct Modulation {
    struct Active {
        std::uint8_t slot = 0;
        std::uint8_t source = 0;
        std::uint8_t local = 0; // index into the destinations of its timing
    };
    struct Group {
        std::array<Active, kModSlotCount> routes{};
        std::array<std::uint8_t, kModSlotCount> dests{}; // ModDest indices
        int routeCount = 0;
        int destCount = 0;

        void clear() noexcept HBA_NONBLOCKING { routeCount = destCount = 0; }
        void add(std::uint8_t slot, std::uint8_t source, std::uint8_t dest) noexcept HBA_NONBLOCKING {
            int local = 0;
            while (local < destCount && dests[static_cast<std::size_t>(local)] != dest)
                ++local;
            if (local == destCount)
                dests[static_cast<std::size_t>(destCount++)] = dest;
            routes[static_cast<std::size_t>(routeCount++)] = {slot, source, static_cast<std::uint8_t>(local)};
        }
    };

    ModRoutes routes{};
    hba::core::ModMapTables<kModSlotCount> tables{};
    Group all;    // every active route, for the hit
    Group sample; // routes to destinations read every sample
    Group bus;    // routes to destinations the bus reads
    bool usesEnv1 = false, usesEnv2 = false, usesLfo = false;
    bool routesDisperserTune = false, routesRotate = false;

    void set(const ModRoutes& r) noexcept HBA_NONBLOCKING {
        routes = r;
        tables.build(routes, kModSources);
        all.clear();
        sample.clear();
        bus.clear();
        usesEnv1 = usesEnv2 = usesLfo = false;
        routesDisperserTune = routesRotate = false;
        for (std::size_t s = 0; s < routes.size(); ++s) {
            const auto& route = routes[s];
            if (!route.active() || static_cast<std::size_t>(route.dest) >= kModDests.size())
                continue;
            const auto slot = static_cast<std::uint8_t>(s);
            const auto source = static_cast<std::uint8_t>(route.source);
            const auto dest = static_cast<std::uint8_t>(route.dest);
            const auto& info = kModDests[dest];
            all.add(slot, source, dest);
            if (info.timing == ModTiming::sample)
                sample.add(slot, source, dest);
            else if (info.timing == ModTiming::block)
                bus.add(slot, source, dest);
            usesEnv1 = usesEnv1 || route.source == ModSource::env1;
            usesEnv2 = usesEnv2 || route.source == ModSource::env2;
            usesLfo = usesLfo || route.source == ModSource::lfo;
            routesDisperserTune = routesDisperserTune || info.param == ParamId::disperseHz;
            routesRotate = routesRotate || info.param == ParamId::phaseRotate;
        }
    }

    // `out` (a copy of `base`) with every routed destination moved, the sends exact: for the hit.
    void applyAll(Params& out, const Params& base, const ModSourceValues& src) const noexcept HBA_NONBLOCKING {
        if (all.routeCount == 0)
            return;
        std::array<double, kModSlotCount> sums{};
        for (int r = 0; r < all.routeCount; ++r) {
            const auto& a = all.routes[static_cast<std::size_t>(r)];
            sums[a.local] += routeSend(routes[a.slot], src);
        }
        write(out, base, all, sums);
    }

    // `out`'s destinations of `group` moved from `base`, the sends through the map tables: per sample.
    void apply(const Group& group, Params& out, const Params& base,
               const ModSourceValues& src) const noexcept HBA_NONBLOCKING {
        if (group.routeCount == 0)
            return;
        std::array<double, kModSlotCount> sums{};
        for (int r = 0; r < group.routeCount; ++r) {
            const auto& a = group.routes[static_cast<std::size_t>(r)];
            sums[a.local] += hba::core::routeSendTable(routes[a.slot], tables[a.slot], src[a.source]);
        }
        write(out, base, group, sums);
    }

  private:
    static void write(Params& out, const Params& base, const Group& group,
                      const std::array<double, kModSlotCount>& sums) noexcept HBA_NONBLOCKING {
        for (int d = 0; d < group.destCount; ++d) {
            const auto& info = kModDests[group.dests[static_cast<std::size_t>(d)]];
            const double moved = hba::core::applyModulation(info, static_cast<double>(base[info.param]),
                                                            sums[static_cast<std::size_t>(d)]);
            out[info.param] = static_cast<float>(hba::core::displayValue(info, moved));
        }
    }
};

// What a voice is started with besides its parameters.
struct HitContext {
    const hba::dsp::PreparedEnvelope* pitchCurve = nullptr;
    const ComposePattern* pattern = nullptr;
    const Modulation* mod = nullptr;
    const ModCurves* curves = nullptr;
    double wheel = 0.0;
    double lfo = 0.0;                                        // the LFO's send at the hit
    const std::array<double, kMacroCount>* macros = nullptr; // the macros' values at the hit
};

struct Voice {
    bool active = false;
    bool subActive = false;
    int midiNote = 36;
    int slotIndex = 0;
    std::uint64_t age = 0;

    double timeSec = 0.0;
    double lengthSec = 0.145;
    double baseHz = 52.0;
    double endY = 0.19;
    double sweepOctaves = 5.0;
    double velocity = 1.0;
    double force = 1.0;
    double tight = 0.0;
    double clickScale = 1.0;
    double driveScale = 1.0;
    double levelScale = 1.0;

    // The voice's parameters as played (sample destinations moved by its routes), its hit's (every
    // destination moved at the hit), and its sources.
    Params played = Params::defaults();
    Params hit = Params::defaults();
    ModSourceValues src{};

    double phaseRad = 0.0;
    double startPhaseRad = 0.0;
    std::array<double, kHarmonicPartials> harmPhases{};
    std::array<double, kMembraneModes> modePhases{};

    double fmCarrierPhase = 0.0;
    double fmModPhase = 0.0;

    double chokeGain = 1.0;
    double chokeStep = 0.0;
    bool choking = false;

    // Split Sub: a newer hit fades this voice's sub out (body and impact ring on) instead of cutting it.
    double subGain = 1.0;
    double subFadeStep = 0.0;
    bool subFading = false;

    int clickRead = 0; // samples into the hit, for the click sample
    hba::dsp::Lcg32 rng{0x51A7E123u};
    hba::dsp::Lcg32 rngR{0x9E3779B9u};
    hba::dsp::TwinTResonator twinT;
    hba::dsp::SvfState beaterFilter;
    hba::dsp::SvfState noiseFilterL;
    hba::dsp::SvfState noiseFilterR;
    hba::dsp::SvfState cavityFilter;
    hba::dsp::SvfState boxFilter;
    double cachedCavHz = -1.0;
    double cachedCavQ = -1.0;
    hba::dsp::SvfCoefs cachedCavCoefs{};
    double cachedBoxHz = -1.0;
    double cachedBoxDb = -1.0;
    hba::dsp::SvfCoefs cachedBoxCoefs{};
    double cachedBoxBellGain = 1.0;
    double cachedBeaterHz = -1.0;
    hba::dsp::SvfCoefs cachedBeaterCoefs{};
    double cachedNoiseHz = -1.0;
    double cachedNoiseQ = -1.0;
    hba::dsp::SvfCoefs cachedNoiseCoefs{};

    // Sized in prepare() for the rate: half a period at the lowest Cavity tune.
    std::vector<double> cavityDelay;
    int cavityPos = 0;

    void prepare(double fs) {
        cavityDelay.assign(static_cast<std::size_t>(std::ceil(fs / kCavityMinTwiceHz)) + 4u, 0.0);
        reset(fs);
    }

    int cavitySize() const noexcept HBA_NONBLOCKING { return static_cast<int>(cavityDelay.size()); }

    void reset(double fs) noexcept HBA_NONBLOCKING {
        active = false;
        subActive = false;
        choking = false;
        chokeGain = 1.0;
        subGain = 1.0;
        subFadeStep = 0.0;
        subFading = false;
        timeSec = 0.0;
        phaseRad = 0.0;
        fmCarrierPhase = 0.0;
        fmModPhase = 0.0;
        for (auto& x : modePhases)
            x = 0.0;
        for (auto& x : cavityDelay)
            x = 0.0;
        cavityPos = 0;
        twinT.prepare(fs);
        beaterFilter.reset();
        noiseFilterL.reset();
        noiseFilterR.reset();
        cavityFilter.reset();
        boxFilter.reset();
        cachedCavHz = cachedCavQ = -1.0;
        cachedBoxHz = cachedBoxDb = -1.0;
        cachedBeaterHz = -1.0;
        cachedNoiseHz = cachedNoiseQ = -1.0;
    }

    void beginChoke(double fs, double ms = 1.2) noexcept HBA_NONBLOCKING {
        if (!active || choking)
            return;
        choking = true;
        const double samples = std::max(8.0, fs * ms * 0.001);
        chokeStep = chokeGain / samples;
    }

    void beginSubFade(double fs, double ms = 1.2) noexcept HBA_NONBLOCKING {
        if (!active || !subActive || subFading)
            return;
        subFading = true;
        subFadeStep = subGain / std::max(8.0, fs * ms * 0.001);
    }

    // The envelopes' sends at the voice's time.
    void updateEnvelopes(const Params& p, const ModCurves& curves, bool env1, bool env2) noexcept HBA_NONBLOCKING {
        if (env1)
            src[static_cast<std::size_t>(ModSource::env1)] = envSend(p, curves, 0, timeSec);
        if (env2)
            src[static_cast<std::size_t>(ModSource::env2)] = envSend(p, curves, 1, timeSec);
    }

    // `key`: struck by a MIDI note, which Chromatic plays at its pitch. `draw` picks what Random sends.
    void trigger(double fs, const Params& p, const HitContext& ctx, int note, bool key, int slot, float vel,
                 std::uint64_t triggerId, std::uint64_t draw, std::uint32_t randSeed) noexcept HBA_NONBLOCKING {
        reset(fs);
        active = true;
        subActive = true;
        midiNote = note;
        slotIndex = std::clamp(slot, 0, kKitSlots - 1);
        age = triggerId;

        const double v = std::clamp(static_cast<double>(vel), 0.05, 1.0);
        velocity = v;

        // The hit's sources, then every destination moved by them: what this hit plays.
        src = {};
        src[static_cast<std::size_t>(ModSource::velocity)] = v;
        src[static_cast<std::size_t>(ModSource::note)] = noteSourceValue(note);
        src[static_cast<std::size_t>(ModSource::random)] =
            static_cast<double>(
                hba::dsp::laneHash(static_cast<std::uint32_t>(draw) * 0x9e3779b9u ^ static_cast<std::uint32_t>(note))) /
                2147483647.5 -
            1.0;
        src[static_cast<std::size_t>(ModSource::wheel)] = ctx.wheel;
        src[static_cast<std::size_t>(ModSource::lfo)] = ctx.lfo;
        for (int k = 0; k < kMacroCount; ++k)
            src[static_cast<std::size_t>(macroSource(k))] = (*ctx.macros)[static_cast<std::size_t>(k)];
        updateEnvelopes(p, *ctx.curves, true, true);
        hit = p;
        ctx.mod->applyAll(hit, p, src);
        played = hit;
        const Params& h = hit;
        const auto& pitchCurve = *ctx.pitchCurve;
        const auto& pat = *ctx.pattern;

        force = static_cast<double>(h[ParamId::force]);
        tight = static_cast<double>(h[ParamId::tight]);

        const auto& slA = pat.slots[static_cast<std::size_t>(slotIndex)];
        const auto& slB = pat.slots[static_cast<std::size_t>((slotIndex + 1) % kKitSlots)];
        const double morph = static_cast<double>(h[ParamId::slotMorph]);
        const double slTune = slA.tuneOffsetSt + (slB.tuneOffsetSt - slA.tuneOffsetSt) * morph;
        const double slLen = slA.lengthScale + (slB.lengthScale - slA.lengthScale) * morph;
        clickScale = slA.clickScale + (slB.clickScale - slA.clickScale) * morph;
        driveScale = slA.driveScale + (slB.driveScale - slA.driveScale) * morph;
        levelScale = slA.levelScale + (slB.levelScale - slA.levelScale) * morph;

        // Un-humanized hits are repeatable: the seed is fixed unless humanize > 0.
        const double hum = static_cast<double>(h[ParamId::humanize]);
        rng = hba::dsp::Lcg32{hum > 1.0e-4 ? (randSeed ^ 0x51A7E123u) : 0x51A7E123u};
        rngR = hba::dsp::Lcg32{hum > 1.0e-4 ? (randSeed ^ 0x9E3779B9u) : 0x9E3779B9u};
        const double humPitch = hum > 1.0e-4 ? (rng.nextBipolar() * 0.004 * hum) : 0.0;
        const double humLen = hum > 1.0e-4 ? (1.0 + rng.nextBipolar() * 0.03 * hum) : 1.0;

        // Tune moved by the slot's offset, and in Chromatic by a key's distance from C1 (MIDI 36)
        const bool transposes = key && h.choice(ParamId::keyTrack) == static_cast<int>(KeyTrackMode::chromatic);
        const double semiOffset = (transposes ? static_cast<double>(note - 36) : 0.0) + slTune;
        baseHz = kick::baseHz(static_cast<double>(h[ParamId::tuneHz]), semiOffset, humPitch);
        lengthSec = kick::hitLengthSec(static_cast<double>(h[ParamId::lengthMs]), slLen, humLen, tight);

        const int lastNode = std::clamp(pitchCurve.curve().count, 1, hba::dsp::kMaxEnvNodes) - 1;
        endY = static_cast<double>(pitchCurve.curve().nodes[static_cast<std::size_t>(lastNode)].y);
        sweepOctaves = kick::sweepOctaves(static_cast<double>(h[ParamId::pitchDepth]),
                                          static_cast<double>(h[ParamId::punchAmt]), force);

        startPhaseRad = static_cast<double>(h[ParamId::startPhase]) * (hba::dsp::kPi / 180.0);
        phaseRad = startPhaseRad;

        if (h.flag(ParamId::zeroCross))
            lengthSec = kick::zeroCrossLengthSec(pitchCurve, lengthSec, baseHz, endY, sweepOctaves, startPhaseRad);

        // Precompute Schroeder / Peak-Min harmonic crest phases once at trigger
        const std::array<double, kHarmonicPartials> hAmps{
            1.0,
            static_cast<double>(h[ParamId::harm2]),
            static_cast<double>(h[ParamId::harm3]),
            static_cast<double>(h[ParamId::harm4]),
            static_cast<double>(h[ParamId::harm5]),
            static_cast<double>(h[ParamId::harm6]),
        };
        const int hMode = h.choice(ParamId::headroomMode);
        if (hMode == static_cast<int>(HeadroomMode::schroeder)) {
            // The partials are summed as sin(k * (phase - start) + harmPhases[k]): a sine basis.
            harmPhases = hba::dsp::schroederOrZeroPhasesSine(hAmps, startPhaseRad);
        } else if (hMode == static_cast<int>(HeadroomMode::peakMin)) {
            harmPhases = hba::dsp::optimizeCrestPhases(hAmps, startPhaseRad);
        } else {
            for (auto& x : harmPhases)
                x = startPhaseRad;
        }

        twinT.prepare(fs);
        twinT.trigger(kick::twinTStrike(force), startPhaseRad);
        clickRead = 0;
    }

    struct Bands {
        double sub = 0.0;
        double body = 0.0;
        double clickL = 0.0;
        double clickR = 0.0;
        double envAmp = 0.0;
    };

    // `noiseScale` holds the noise's level at the host rate (hba::dsp::noiseRateScale).
    Bands renderSample(double fs, const Params& p, const hba::dsp::PreparedEnvelope& pitchCurve,
                       const hba::dsp::PreparedEnvelope& ampCurve, const ClickView& clickSlot,
                       double noiseScale) noexcept HBA_NONBLOCKING {
        Bands out{};
        if (!active)
            return out;

        const double dt = 1.0 / fs;
        const double u0 = timeSec / lengthSec;
        const double u1 = std::min(1.0, (timeSec + dt) / lengthSec);
        const double timeMs = timeSec * 1000.0;

        if (u0 >= 1.0) {
            active = false;
            subActive = false;
            return out;
        }

        // Analytical phase integration across [u0, u1]
        const double dCycles = kick::pitchCycles(pitchCurve, u0, u1, baseHz, endY, sweepOctaves) * lengthSec;
        const double instHz = kick::pitchHz(pitchCurve, u0, baseHz, endY, sweepOctaves);

        double amp =
            kick::envelope(ampCurve, timeSec, lengthSec, startPhaseRad, static_cast<double>(p[ParamId::envAttack]),
                           static_cast<double>(p[ParamId::envPunch]), static_cast<double>(p[ParamId::envTail]));
        amp = amp * velocity * levelScale;

        if (choking) {
            chokeGain -= chokeStep;
            if (chokeGain <= 0.0) {
                active = false;
                subActive = false;
                return out;
            }
            amp *= chokeGain;
        }
        out.envAmp = amp;

        // Berger tension glide: the pitch rises with the level (Membrane strongly, the other cores slightly).
        const int topo = p.choice(ParamId::coreTopology);
        const auto core = static_cast<CoreTopology>(topo);
        const double tens = static_cast<double>(p[ParamId::tension]);
        const double bergerMult = kick::bergerGlide(core, tens, amp);
        const double dPhi = hba::dsp::kTwoPi * dCycles * bergerMult;

        const double boxHz = static_cast<double>(p[ParamId::boxCutHz]);
        const double boxDb = kick::boxCutDepthDb(static_cast<double>(p[ParamId::boxCutDb]), tight);
        const bool boxZeroPh = p.flag(ParamId::boxZeroPhase);
        const double zeroPhDip = boxZeroPh ? kick::zeroPhaseDip(instHz, boxHz, boxDb) : 1.0;

        const double pureSin = std::sin(phaseRad);
        const double sweepWeight = kick::sweepWeight(instHz, baseHz);

        double subSig = 0.0;
        double bodySig = 0.0;

        if (core == CoreTopology::sine) {
            subSig = pureSin * (1.0 - 0.45 * sweepWeight);
            bodySig = pureSin * (0.45 * sweepWeight) * zeroPhDip;
        } else if (core == CoreTopology::twinT) {
            const double ttOut =
                twinT.process(instHz * bergerMult, kick::twinTDecaySec(lengthSec), kick::twinTDrive(tens));
            // Anchor pure sub phase while preserving Twin-T analog warmth & punch
            subSig = 0.70 * pureSin + 0.30 * ttOut;
            bodySig =
                (0.55 * ttOut * sweepWeight + 0.25 * std::sin(2.0 * phaseRad + harmPhases[1]) * std::exp(-u0 * 3.5)) *
                zeroPhDip;
        } else if (core == CoreTopology::harmonic) {
            subSig = pureSin;
            const std::array<double, kHarmonicPartials> hAmps{
                0.0,
                static_cast<double>(p[ParamId::harm2]),
                static_cast<double>(p[ParamId::harm3]),
                static_cast<double>(p[ParamId::harm4]),
                static_cast<double>(p[ParamId::harm5]),
                static_cast<double>(p[ParamId::harm6]),
            };
            const double tilt = static_cast<double>(p[ParamId::harmTilt]);
            double hSum = pureSin * (0.35 * sweepWeight) * zeroPhDip;
            for (std::size_t k = 1; k < kHarmonicPartials; ++k) {
                const double a = hAmps[k];
                if (a <= 1.0e-5)
                    continue;
                const double kNum = static_cast<double>(k + 1);
                const double pHz = instHz * kNum;
                if (pHz >= kick::kPartialLimit * fs)
                    continue;
                const double decayEnv = kick::harmonicDecay(static_cast<int>(k + 1), u0, tilt);
                const double dip = boxZeroPh ? kick::zeroPhaseDip(pHz, boxHz, boxDb) : 1.0;
                hSum += a * decayEnv * dip * std::sin(kNum * (phaseRad - startPhaseRad) + harmPhases[k]);
            }
            bodySig = hSum;
        } else { // Membrane: Berger tension + fundamental and 5 stiff Bessel overtones
            subSig = pureSin;
            double mSum = pureSin * (0.35 * sweepWeight) * zeroPhDip;
            for (int m = 1; m < kMembraneModes; ++m) {
                const double mHz = instHz * kick::membraneRatio(m, tens);
                if (mHz >= kick::kPartialLimit * fs)
                    continue;
                auto& modePhase = modePhases[static_cast<std::size_t>(m)];
                modePhase += hba::dsp::kTwoPi * mHz * dt;
                const double mDecay = std::exp(-timeSec / kick::membraneDecaySec(m));
                const double dip = boxZeroPh ? kick::zeroPhaseDip(mHz, boxHz, boxDb) : 1.0;
                mSum += kick::membraneLevel(m, tens) * mDecay * dip * std::sin(modePhase);
            }
            bodySig = mSum;
        }

        // Helmholtz Cavity Port Resonator (active whenever cavityQ > 0 on any topology)
        const double cavAmt = static_cast<double>(p[ParamId::cavityQ]);
        if (cavAmt > 0.01 && !cavityDelay.empty()) {
            const double cavHz = static_cast<double>(p[ParamId::cavityHz]);
            const double cavQ = kick::cavityQ(cavAmt);
            if (cavHz != cachedCavHz || cavQ != cachedCavQ) {
                cachedCavCoefs = hba::dsp::SvfCoefs::make(cavHz, cavQ, fs);
                cachedCavHz = cavHz;
                cachedCavQ = cavQ;
            }
            const int size = cavitySize();
            const int delaySamples = std::clamp(static_cast<int>(fs / std::max(45.0, cavHz * 2.0)), 8, size - 2);
            const int readIdx = (cavityPos - delaySamples + size) % size;
            const double backPress = cavityDelay[static_cast<std::size_t>(readIdx)] * kick::cavityFeedback(cavAmt);
            const double cavIn = (subSig + bodySig) * amp + backPress;
            const double cavOut = cavityFilter.bandpass(cachedCavCoefs, cavIn);
            cavityDelay[static_cast<std::size_t>(cavityPos)] = std::tanh(cavOut);
            cavityPos = (cavityPos + 1) % size;
            bodySig += cavOut * kick::cavityMix(cavAmt);
        }

        // Minimum-phase SVF Box-Cut when zero-phase dip is switched off
        if (!boxZeroPh && boxDb > 0.05) {
            if (boxHz != cachedBoxHz) {
                cachedBoxCoefs = hba::dsp::SvfCoefs::make(boxHz, kick::kBoxQ, fs);
                cachedBoxHz = boxHz;
            }
            if (boxDb != cachedBoxDb) {
                cachedBoxBellGain = hba::dsp::dbToGain(-boxDb);
                cachedBoxDb = boxDb;
            }
            const double bp = boxFilter.bandpass(cachedBoxCoefs, bodySig);
            bodySig += (cachedBoxBellGain - 1.0) * bp;
        }

        phaseRad += dPhi;

        if (subFading) {
            subGain -= subFadeStep;
            if (subGain <= 0.0) {
                subGain = 0.0;
                subFading = false;
                subActive = false;
            }
        }
        out.sub = subActive ? (subSig * amp * subGain) : 0.0;
        out.body = bodySig * amp;

        const double clickAmt = static_cast<double>(p[ParamId::clickAmt]) * clickScale * force;
        // Each layer ends on its own: the beater after five time constants, the FM and noise at their decay times
        // (-60 dB), the click sample at the impact window; the hit's end closes them all (kick::impactClosure).
        if (clickAmt > 1.0e-4) {
            const double bHard = static_cast<double>(p[ParamId::beaterHard]);
            const int bType = p.choice(ParamId::beaterType);

            double beater = 0.0;
            const double bDecayMs = kick::beaterTauMs(bHard);
            if (timeMs < bDecayMs * 5.0) {
                const double envB = std::exp(-timeMs / bDecayMs);
                const double tSec = timeSec;
                switch (bType) {
                case static_cast<int>(BeaterType::felt):
                    beater = std::sin(hba::dsp::kTwoPi * (140.0 + 420.0 * bHard) * tSec) * envB * 0.9;
                    break;
                case static_cast<int>(BeaterType::wood):
                    beater = (std::sin(hba::dsp::kTwoPi * 720.0 * tSec) +
                              0.55 * std::sin(hba::dsp::kTwoPi * 1680.0 * tSec)) *
                             envB * 0.72;
                    break;
                case static_cast<int>(BeaterType::plastic):
                    beater = (std::sin(hba::dsp::kTwoPi * 1950.0 * tSec) +
                              0.6 * std::sin(hba::dsp::kTwoPi * 4200.0 * tSec)) *
                             std::exp(-timeMs / (0.8 + (1.0 - bHard) * 3.0)) * 0.75;
                    break;
                case static_cast<int>(BeaterType::leather):
                    beater = (std::sin(hba::dsp::kTwoPi * 360.0 * tSec) + 0.4 * rng.nextBipolar() * noiseScale) * envB *
                             0.85;
                    break;
                case static_cast<int>(BeaterType::metal):
                    beater = (std::sin(hba::dsp::kTwoPi * 2650.0 * tSec) +
                              0.65 * std::sin(hba::dsp::kTwoPi * 4370.0 * tSec) +
                              0.4 * std::sin(hba::dsp::kTwoPi * 6890.0 * tSec)) *
                             std::exp(-timeMs / (1.8 + (1.0 - bHard) * 8.0)) * 0.55;
                    break;
                case static_cast<int>(BeaterType::dirac):
                default: {
                    // Single-cycle sine click, 0.45..1.85 ms wide (shorter with Hardness)
                    const double widthMs = 0.45 + (1.0 - bHard) * 1.4;
                    if (timeMs < widthMs)
                        beater = std::sin(hba::dsp::kTwoPi * (timeMs / widthMs)) * 1.15;
                    break;
                }
                }
                const double bHz = kick::beaterFilterHz(static_cast<double>(p[ParamId::beaterTone]), fs);
                if (bHz != cachedBeaterHz) {
                    cachedBeaterCoefs = hba::dsp::SvfCoefs::make(bHz, kick::kBeaterQ, fs);
                    cachedBeaterHz = bHz;
                }
                beater = beaterFilter.lowpass(cachedBeaterCoefs, beater);
            }

            // Phase-locked 2-op transient FM knock, for its decay time (to -60 dB)
            double fmSig = 0.0;
            const double fmDepth = static_cast<double>(p[ParamId::fmDepth]);
            if (fmDepth > 1.0e-4) {
                const double fmTime = static_cast<double>(p[ParamId::fmDecayMs]);
                if (timeMs < fmTime) {
                    const double fmEnv = std::exp(-timeMs / kick::decayTau(fmTime));
                    const double cHz = std::clamp(instHz * kick::fmCarrierRatio(fmEnv), 60.0, 0.42 * fs);
                    const double mHz = std::clamp(cHz * static_cast<double>(p[ParamId::fmRatio]), 60.0, 0.44 * fs);
                    const double idx = 4.8 * fmDepth * fmEnv;
                    fmSig = std::sin(fmCarrierPhase + idx * std::sin(fmModPhase)) * fmEnv * fmDepth * 0.72;
                    fmCarrierPhase += hba::dsp::kTwoPi * cHz * dt;
                    fmModPhase += hba::dsp::kTwoPi * mHz * dt;
                }
            }

            // Filtered noise (LP / BP / HP with upper-band stereo air), for its decay time (to -60 dB)
            double nL = 0.0;
            double nR = 0.0;
            const double nLvl = static_cast<double>(p[ParamId::noiseLevel]);
            if (nLvl > 1.0e-4) {
                const double nTime = static_cast<double>(p[ParamId::noiseDecayMs]);
                if (timeMs < nTime) {
                    const double nEnv = std::exp(-timeMs / kick::decayTau(nTime));
                    const double nHz = kick::noiseFilterHz(static_cast<double>(p[ParamId::noiseHz]), fs);
                    const double nQ = kick::noiseFilterQ(static_cast<double>(p[ParamId::noiseQ]));
                    if (nHz != cachedNoiseHz || nQ != cachedNoiseQ) {
                        cachedNoiseCoefs = hba::dsp::SvfCoefs::make(nHz, nQ, fs);
                        cachedNoiseHz = nHz;
                        cachedNoiseQ = nQ;
                    }
                    const int nMode = p.choice(ParamId::noiseMode);
                    const double rawL = rng.nextBipolar();
                    const double airW = static_cast<double>(p[ParamId::airWidth]);
                    const double rawR = rawL * (1.0 - airW) + rngR.nextBipolar() * airW;
                    double fL = 0.0;
                    double fR = 0.0;
                    if (nMode == static_cast<int>(NoiseMode::lp)) {
                        fL = noiseFilterL.lowpass(cachedNoiseCoefs, rawL);
                        fR = noiseFilterR.lowpass(cachedNoiseCoefs, rawR);
                    } else if (nMode == static_cast<int>(NoiseMode::hp)) {
                        fL = noiseFilterL.highpass(cachedNoiseCoefs, rawL);
                        fR = noiseFilterR.highpass(cachedNoiseCoefs, rawR);
                    } else {
                        fL = noiseFilterL.bandpass(cachedNoiseCoefs, rawL);
                        fR = noiseFilterR.bandpass(cachedNoiseCoefs, rawR);
                    }
                    nL = fL * nEnv * nLvl * 0.85 * noiseScale;
                    nR = fR * nEnv * nLvl * 0.85 * noiseScale;
                }
            }

            // Optional user click WAV (lock-free read): already at the engine's rate, one sample per sample.
            double wavClick = 0.0;
            const double wavMix = static_cast<double>(p[ParamId::clickWavMix]);
            if (clickSlot.mono != nullptr && clickRead < clickSlot.length && wavMix > 1.0e-4 &&
                timeMs < ClickSample::kWindowSeconds * 1000.0)
                wavClick =
                    static_cast<double>(clickSlot.mono[clickRead]) * static_cast<double>(clickSlot.polarity) * wavMix;

            const double monoClick = beater + fmSig + wavClick;
            const double envScale =
                velocity * levelScale * (choking ? chokeGain : 1.0) * kick::impactClosure(lengthSec - timeSec);
            out.clickL = (monoClick + nL) * clickAmt * envScale;
            out.clickR = (monoClick + nR) * clickAmt * envScale;
        }

        ++clickRead;
        timeSec += dt;
        return out;
    }
};

// The tempo the clocks run at: the host's, or 172 BPM where there is none.
inline double tempo(double bpm) noexcept HBA_NONBLOCKING {
    return bpm > 0.0 ? std::clamp(bpm, kMinBpm, kMaxBpm) : 172.0;
}

// The phase rotator's smoothing per sample at `fs`.
inline double rotateSmoothCoef(double fs) noexcept { return hba::dsp::onePoleCoef(kRotateSmoothSec, 1.0 / fs); }

} // namespace

struct Engine::Impl {
    double fs = 48000.0;
    int osFactor = 4;
    double noiseScale = 1.0;

    hba::dsp::PreparedEnvelope pitchCurve{hba::dsp::defaultKickPitchCurve()};
    hba::dsp::PreparedEnvelope ampCurve{hba::dsp::defaultKickAmpCurve()};
    ComposePattern pattern = defaultComposePattern();
    ModCurves modCurves = defaultModCurves();
    Modulation mod;

    std::array<Voice, kMaxVoices + kReleaseVoices> voices{};
    std::uint64_t triggerCounter = 0;
    // The hits in one pass of a loop render, once its first pass has played: each pass then draws the same random
    // values, so a tail is the same at both ends of the file. 0: every hit draws its own.
    std::uint64_t hitsPerPass = 0;
    std::uint32_t randSeed = 0x13579BDFu;

    hba::dsp::SampleExchange<ClickSlot> clicks;
    // The click as loaded, kept to resample again when the rate changes. Its lock serializes the exchange's producer
    // (publishClickSample, clearClickSample and prepare, none of them on the audio thread).
    std::mutex clickLock;
    ClickSample clickSource;
    double clickFs = 48000.0;

    // The kept click, resampled to the engine's rate, into the exchange (or an empty slot). Under clickLock.
    void publishClickLocked() {
        auto& slot = clicks.writable();
        const std::vector<float> played = resampleClick(clickSource, clickFs);
        const auto n = std::min(played.size(), slot.mono.size());
        std::copy_n(played.begin(), n, slot.mono.begin());
        slot.length = static_cast<int>(n);
        slot.polarity = clickSource.polarity >= 0.0f ? 1.0f : -1.0f;
        clicks.publish();
    }

    // Up to 16x HIIR Oversampled ADAA2 Body Shaper (mono — body + sub are strictly mono)
    BodyShaper shaper;

    // Master PhaseRotator (0..360 deg) + 8-stage Allpass Disperser
    hba::dsp::PhaseRotator rotL, rotR;
    std::array<hba::dsp::AllpassPair, kDisperserPairs> dispL{}, dispR{};
    double dispSetHz = -1.0;
    bool rotating = false, dispersing = false;

    void clearRotator() noexcept HBA_NONBLOCKING {
        rotL.reset();
        rotR.reset();
    }
    void clearDisperser() noexcept HBA_NONBLOCKING {
        for (auto& ap : dispL)
            ap.reset();
        for (auto& ap : dispR)
            ap.reset();
    }

    // True-peak meter (4x oversampled) on the kick bus
    hba::dsp::TruePeakDetector truePeak;

    // Context Sequencer + Built-in Reference Sub-Bass state
    double internalPpq = 0.0;
    int lastSeqStep = -1;
    int lastRatchetSub = -1;
    bool wasRunning = false; // RUN in the previous process() call
    bool wasPlaying = false; // host transport state of the previous process() call
    hba::dsp::TransportRun run;
    double expectedPpq = 0.0; // where the last block led the host's position to
    double heardPpq = 0.0;    // the furthest of it the sequencer has played
    hba::dsp::SongLoop loop{}; // the host's, as the last block had it
    int passHeard = 0;         // the pass round it the sequencer has played, counted from the block's first
    double refBassPhase = 0.0;
    double refBassDuck = 1.0;

    // Modulators' clocks and the global sources
    long long samplesSinceHit = 0;
    double quartersSinceHit = 0.0;
    hba::dsp::LanePlayback lfoPlayback{};
    long long freeSamples = 0;
    std::array<double, kMacroCount> macros{};
    double macroCoef = 1.0;
    double wheel = 0.0;
    double lfoNow = 0.0;
    double lfoPhaseNow = 0.0;
    // The sources the bus follows: the newest voice's (held once it ends).
    ModSourceValues busSrc{};
    Params bus = Params::defaults();
    int newestVoice = -1;

    // Sub-Link Sidechain capture & live scope ring (decimated to about 48 kHz)
    std::array<float, kScRingSize> scLowRing{};
    int scDecimation = 1;
    int scDecimationPhase = 0;
    // The kick leaves latencySamples() late, so the scope compares it with the sidechain delayed as much.
    std::array<double, 8> scAlignDelay{};
    int scAlignPos = 0;
    int scRingPos = 0;
    int scRootCountdown = 0; // samples until the next YIN root estimate (UI-only, so ~20 per second is plenty)
    hba::dsp::SvfState scLowpass;

    // Trigger-synced 256-point oscilloscope capture (~180 ms window)
    bool scopeCapturing = false;
    HitReport captureHit{}; // the hit the running capture follows
    int scopeSampleIdx = 0;
    int scopeWindowSamples = 8640; // ~180 ms @ 48 kHz
    std::array<float, kScopePoints> capKick{};
    std::array<float, kScopePoints> capSc{};
    double capPeakKick = 0.0;
    double capPeakSum = 0.0;
    double capDot = 0.0;
    double capKickSq = 0.0;
    double capScSq = 0.0;

    // Smoothed controls (snapped to their targets on the first block after a reset)
    double phaseCos = 1.0;
    double phaseSin = 0.0;
    double rotateCoef = 0.01;
    bool snapControls = true;

    TelemetrySnapshot tel{};

    Impl() { mod.set(defaultRoutes()); }

    void prepare(double sampleRate, int /*maxBlockSize*/, int factor) {
        fs = std::max(8000.0, sampleRate);
        osFactor = (factor == 16) ? 16 : ((factor == 8) ? 8 : ((factor == 2) ? 2 : 4));
        noiseScale = hba::dsp::noiseRateScale(fs);
        macroCoef = hba::dsp::onePoleCoef(kMacroSmoothSec, 1.0 / fs);
        rotateCoef = rotateSmoothCoef(fs);
        scDecimation = std::max(1, static_cast<int>(std::lround(fs / kScRingRate)));
        scopeWindowSamples = std::max(kScopePoints, static_cast<int>(std::round(fs * kScopeWindowSec)));
        shaper.prepare(osFactor, fs);
        rotL.prepare(fs);
        rotR.prepare(fs);
        for (auto& v : voices)
            v.prepare(fs);
        scLowpass.reset();
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        wheel = 0.0;
        for (auto& v : voices)
            v.reset(fs);
        shaper.reset();
        clearRotator();
        clearDisperser();
        rotating = dispersing = false;
        dispSetHz = -1.0;
        truePeak.reset();
        for (auto& x : scLowRing)
            x = 0.0f;
        scRingPos = 0;
        scDecimationPhase = 0;
        for (auto& x : scAlignDelay)
            x = 0.0;
        scAlignPos = 0;
        snapControls = true;
        scRootCountdown = 0;
        scLowpass.reset();
        scopeCapturing = false;
        scopeSampleIdx = 0;
        internalPpq = 0.0;
        lastSeqStep = -1;
        lastRatchetSub = -1;
        wasRunning = false;
        wasPlaying = false;
        refBassPhase = 0.0;
        refBassDuck = 1.0;
        samplesSinceHit = 0;
        quartersSinceHit = 0.0;
        freeSamples = 0;
        lfoPlayback = {};
        triggerCounter = 0;
        hitsPerPass = 0;
        randSeed = 0x13579BDFu;
        lfoNow = 0.0;
        lfoPhaseNow = 0.0;
        busSrc = {};
        newestVoice = -1;
        tel = {};
    }

    // Which random values the newest hit takes.
    std::uint64_t draw() const noexcept HBA_NONBLOCKING {
        return hitsPerPass > 0 ? (triggerCounter - 1) % hitsPerPass + 1 : triggerCounter;
    }

    hba::dsp::LaneClock clockAt(double hostPpq) const noexcept HBA_NONBLOCKING {
        hba::dsp::LaneClock clock;
        clock.hostPpq = hostPpq;
        clock.notePpq = quartersSinceHit;
        clock.noteSec = static_cast<double>(samplesSinceHit) / fs;
        clock.freeSec = static_cast<double>(freeSamples) / fs;
        clock.seed = static_cast<std::uint32_t>(draw());
        return clock;
    }

    void startVoice(const Params& p, int midiNote, bool key, int slotIndex, float velocity,
                    std::array<hba::dsp::LaneConfig, 1>& lfoLanes, const std::array<hba::dsp::Curve, 1>& lfoCurves,
                    double hostPpq) noexcept HBA_NONBLOCKING {
        const int choke = p.choice(ParamId::chokeMode);

        if (choke == static_cast<int>(ChokeMode::mono)) {
            // Choke all sounding voices over 1.2 ms, then take the first free voice (else the oldest)
            for (auto& v : voices)
                v.beginChoke(fs, 1.2);
        } else if (choke == static_cast<int>(ChokeMode::splitSub)) {
            // Fade the sub of older voices out over 1.2 ms while their body and click/air tails ring on
            for (auto& v : voices)
                v.beginSubFade(fs, 1.2);
        }
        int busy = 0;
        Voice* oldest = nullptr;
        for (auto& v : voices) {
            if (!v.active || v.choking)
                continue;
            ++busy;
            if (oldest == nullptr || v.age < oldest->age)
                oldest = &v;
        }
        if (busy >= kMaxVoices)
            oldest->beginChoke(fs, kStealFadeMs);
        // A free voice, else the one furthest into its fade.
        const std::size_t chosen = hba::dsp::chooseVoice(
            voices, [](const Voice& v) { return !v.active; },
            [](const Voice& v) { return v.choking ? v.chokeGain : 2.0; });

        ++triggerCounter;
        randSeed = randSeed * 1664525u + 1013904223u;
        samplesSinceHit = 0;
        quartersSinceHit = 0.0;
        // The LFO at the hit (a Retrig LFO restarts here).
        lfoNow = lfoPlayback.send(lfoLanes, lfoCurves, 0, clockAt(hostPpq), 1.0);
        HitContext ctx;
        ctx.pitchCurve = &pitchCurve;
        ctx.pattern = &pattern;
        ctx.mod = &mod;
        ctx.curves = &modCurves;
        ctx.wheel = wheel;
        ctx.lfo = lfoNow;
        ctx.macros = &macros;
        auto& voice = voices[chosen];
        voice.trigger(fs, p, ctx, midiNote, key, slotIndex, velocity, triggerCounter, draw(), randSeed);
        newestVoice = static_cast<int>(chosen);

        // Start trigger-synced oscilloscope capture window when the hit leaves the oversampler
        scopeCapturing = true;
        scopeSampleIdx = -shaper.latencySamples();
        for (auto& x : capKick)
            x = 0.0f;
        for (auto& x : capSc)
            x = 0.0f;
        capPeakKick = 0.0;
        capPeakSum = 0.0;
        capDot = 0.0;
        capKickSq = 0.0;
        capScSq = 0.0;
        refBassDuck = 0.0;

        auto& hit = tel.hit;
        hit.baseHz = static_cast<float>(voice.baseHz);
        hit.startHz = static_cast<float>(kick::pitchHz(pitchCurve, 0.0, voice.baseHz, voice.endY, voice.sweepOctaves));
        hit.lengthMs = static_cast<float>(voice.lengthSec * 1000.0);
        hit.sweepOctaves = static_cast<float>(voice.sweepOctaves);
        hit.force = static_cast<float>(voice.force);
        hit.velocity = static_cast<float>(voice.velocity);
        hit.boxCutDepthDb =
            static_cast<float>(kick::boxCutDepthDb(static_cast<double>(voice.hit[ParamId::boxCutDb]), voice.tight));
        hit.slot = voice.slotIndex;
        hit.note = midiNote;
        hit.key = key;
        ++hit.count;
        captureHit = hit; // the scopes this hit starts are published with it
    }

    // Lightweight YIN fundamental detector over scLowRing (30..140 Hz) at the ring's rate, strictly
    // [[clang::nonblocking]]
    float estimateSidechainRootHz() const noexcept HBA_NONBLOCKING {
        constexpr int kWin = 1024;
        const double ringFs = fs / static_cast<double>(scDecimation);
        const int minLag = std::max(8, static_cast<int>(ringFs / 140.0));
        const int maxLag = std::min(kScRingSize - kWin - 1, static_cast<int>(ringFs / 30.0));
        if (maxLag <= minLag)
            return 0.0f;

        double energy = 0.0;
        for (int i = 0; i < kWin; i += 4) {
            const float s = scLowRing[static_cast<std::size_t>((scRingPos - 1 - i + kScRingSize) % kScRingSize)];
            energy += static_cast<double>(s) * static_cast<double>(s);
        }
        if (energy < 1.0e-4)
            return 0.0f;

        double bestCmn = 1.0;
        int bestLag = 0;
        double runningSum = 0.0;
        bool inValley = false;
        double prevCmn = 1.0;
        for (int lag = minLag; lag <= maxLag; lag += 2) {
            double diff = 0.0;
            for (int i = 0; i < kWin; i += 4) {
                const int idxA = (scRingPos - 1 - i + kScRingSize) % kScRingSize;
                const int idxB = (idxA - lag + kScRingSize) % kScRingSize;
                const double d = static_cast<double>(scLowRing[static_cast<std::size_t>(idxA)]) -
                                 static_cast<double>(scLowRing[static_cast<std::size_t>(idxB)]);
                diff += d * d;
            }
            runningSum += diff;
            const double cmn =
                (runningSum > 1.0e-12) ? (diff * static_cast<double>((lag - minLag) / 2 + 1) / runningSum) : 1.0;
            if (cmn < bestCmn) {
                bestCmn = cmn;
                bestLag = lag;
            }
            if (cmn < 0.14 && lag > minLag + 8) {
                inValley = true;
            } else if (inValley && cmn > prevCmn) {
                break;
            }
            if (inValley && cmn > bestCmn + 0.01)
                break;
            prevCmn = cmn;
        }
        if (bestLag <= 0 || bestCmn > 0.35)
            return 0.0f;
        return static_cast<float>(ringFs / static_cast<double>(bestLag));
    }

    // Queued trigger requests (supports triggerMidi/triggerSlot before process() runs with params). A request
    // names its MIDI note, whether a key played it and its kit slot; a slot of -1 is the key mode's (Kit: the
    // note's, Chromatic: the active one).
    struct PendingTrig {
        int note = 36;
        bool key = false;
        int slot = -1;
        float velocity = kFullVelocity;
    };
    std::array<PendingTrig, 8> pendingTrigs{};
    int pendingCount = 0;

    void enqueueTrigger(int note, bool key, int slot, float vel) noexcept HBA_NONBLOCKING {
        if (pendingCount < static_cast<int>(pendingTrigs.size()))
            pendingTrigs[static_cast<std::size_t>(pendingCount++)] = {note, key, slot, vel};
    }

    // The newest voice's index among the sounding ones, or -1.
    int newestActive() const noexcept HBA_NONBLOCKING {
        int best = -1;
        std::uint64_t age = 0;
        for (std::size_t i = 0; i < voices.size(); ++i) {
            const auto& v = voices[i];
            if (v.active && (best < 0 || v.age > age)) {
                best = static_cast<int>(i);
                age = v.age;
            }
        }
        return best;
    }

    // Every parameter as played, the sources' and routes' levels and the modulators' phases, for the editor.
    void report(const Params& p) noexcept HBA_NONBLOCKING {
        // The newest sounding voice (the one the bus follows), else the last hit.
        const int sounding = newestActive();
        const int newest = sounding >= 0 ? sounding : newestVoice;
        ModSourceValues src{};
        double env1Phase = 1.0, env2Phase = 1.0;
        if (newest >= 0) {
            const auto& v = voices[static_cast<std::size_t>(newest)];
            src = v.src;
            // A voice that has ended rests at its envelopes' ends.
            const double t = v.active ? v.timeSec : 1.0e9;
            env1Phase = envPhase(t, static_cast<double>(p[ParamId::env1Time]));
            env2Phase = envPhase(t, static_cast<double>(p[ParamId::env2Time]));
            src[static_cast<std::size_t>(ModSource::env1)] = envSend(p, modCurves, 0, t);
            src[static_cast<std::size_t>(ModSource::env2)] = envSend(p, modCurves, 1, t);
        }
        src[static_cast<std::size_t>(ModSource::wheel)] = wheel;
        src[static_cast<std::size_t>(ModSource::lfo)] = lfoNow;
        for (int k = 0; k < kMacroCount; ++k)
            src[static_cast<std::size_t>(macroSource(k))] = macros[static_cast<std::size_t>(k)];

        const auto sums = modSums(mod.routes, src, tel.route);
        for (std::size_t s = 0; s < src.size(); ++s)
            tel.source[s] = static_cast<float>(src[s]);
        tel.played = p.values;
        for (std::size_t d = 0; d < kModDests.size(); ++d) {
            const auto& info = kModDests[d];
            const auto i = static_cast<std::size_t>(info.param);
            if (info.timing == ModTiming::hit && newest >= 0)
                tel.played[i] = voices[static_cast<std::size_t>(newest)].hit.values[i];
            else
                tel.played[i] = static_cast<float>(hba::core::displayValue(
                    info, hba::core::applyModulation(info, static_cast<double>(p.values[i]), sums[d])));
        }
        tel.sinceHit = triggerCounter > 0 ? static_cast<float>(static_cast<double>(samplesSinceHit) / fs) : -1.0f;
        tel.modPhase = {static_cast<float>(env1Phase), static_cast<float>(env2Phase), static_cast<float>(lfoPhaseNow)};
    }

    void process(const Params& p, const Transport& tr, float* left, float* right, int numSamples, const float* scL,
                 const float* scR) noexcept HBA_NONBLOCKING {
        hba::dsp::ScopedFlushDenormals noDenormals;

        const bool seqOn = p.flag(ParamId::seqRun);
        const int seqLen = p.choice(ParamId::seqSteps) == 1 ? 32 : 16;
        const int seqRateIdx = p.choice(ParamId::seqRate);
        const double stepsPerBeat = (seqRateIdx == 0) ? 4.0 : (seqRateIdx == 1 ? 6.0 : 8.0);
        const double ppqPerSample = (tempo(tr.bpm) / 60.0) / fs;
        const double swing = static_cast<double>(p[ParamId::seqSwing]);
        const int refMode = p.choice(ParamId::refBassMode);

        // The modulators and macros as set this block.
        std::array<hba::dsp::LaneConfig, 1> lfoLanes{lfoConfig(p)};
        const std::array<hba::dsp::Curve, 1> lfoCurves{modCurves[static_cast<std::size_t>(Modulator::lfo)]};
        if (snapControls) {
            for (int k = 0; k < kMacroCount; ++k)
                macros[static_cast<std::size_t>(k)] = std::clamp(static_cast<double>(p[macroParam(k)]), 0.0, 1.0);
        }
        for (auto& v : voices)
            if (v.active)
                v.played = p;
        bus = p;

        // The internal clock runs whether or not the pattern does. A playing host keeps its own place, and sets the
        // clock.
        if (seqOn && !wasRunning && !tr.playing) {
            internalPpq = 0.0;
            lastSeqStep = -1;
            lastRatchetSub = -1;
        }
        wasRunning = seqOn;

        // Flush pending MIDI/slot triggers with current parameter snapshot
        const double startPpq = tr.playing ? tr.ppq : internalPpq;
        for (int t = 0; t < pendingCount; ++t) {
            const auto& pt = pendingTrigs[static_cast<std::size_t>(t)];
            int slot = pt.slot;
            if (slot < 0)
                slot = (p.choice(ParamId::keyTrack) == static_cast<int>(KeyTrackMode::kit))
                           ? std::clamp(pt.note - 36, 0, kKitSlots - 1)
                           : p.choice(ParamId::activeSlot);
            startVoice(p, pt.note, pt.key, slot, pt.velocity, lfoLanes, lfoCurves, startPpq);
        }
        pendingCount = 0;

        clicks.pull();
        const ClickView clickView = ClickView::of(clicks.current());

        const double rotDeg = static_cast<double>(p[ParamId::phaseRotate]);
        const double rotRad = rotDeg * (hba::dsp::kPi / 180.0);
        double targetCos = std::cos(rotRad);
        double targetSin = std::sin(rotRad);
        bool useRot = kick::rotatorActive(static_cast<double>(p[ParamId::phaseRotate]));
        bool snapRotate = snapControls;
        const int scAlignLatency = std::min(static_cast<int>(scAlignDelay.size()) - 1, shaper.latencySamples());

        if (!mod.routesDisperserTune && static_cast<double>(p[ParamId::disperseAmt]) > 1.0e-4)
            setDisperser(static_cast<double>(p[ParamId::disperseHz]));

        // A host that starts, loops or locates can land on the very step that fired last: forget it, or it would be
        // skipped. A jump of whole patterns lands where the pattern would have gone on to.
        // Positions in the block are counted on past the end of the host's loop, and each new pass forgets the step
        // too.
        double heardUpTo = std::numeric_limits<double>::lowest();
        const int turns = tr.playing && wasPlaying ? loop.turns(tr.ppq, expectedPpq) : 0;
        const double wentBack = turns * loop.length();
        const bool restarted = tr.playing && wasPlaying && loop.restarted(tr.ppq, expectedPpq);
        const auto playedLoop = tr.playing ? tr.loop.from(tr.ppq) : hba::dsp::SongLoop{};
        passHeard = playedLoop == loop ? passHeard - turns : 0;
        loop = playedLoop;
        if (tr.playing) {
            const double ahead = tr.ppq - (expectedPpq - wentBack);
            const double patternBeats = static_cast<double>(seqLen) / stepsPerBeat;
            const double wholePatterns = std::round(ahead / patternBeats) * patternBeats;
            const bool moved = run.moved(ahead, tempo(tr.bpm), tr.blockSeconds) && !restarted;
            if (wasPlaying && !moved) {
                heardUpTo = heardPpq - wentBack;
            } else if (wasPlaying && std::abs(ahead - wholePatterns) <= hba::dsp::TransportRun::kBackBeats) {
                heardUpTo = heardPpq + wholePatterns;
                passHeard = 0;
            } else {
                passHeard = 0;
                lastSeqStep = -1;
                lastRatchetSub = -1;
            }
            expectedPpq = tr.ppq + ppqPerSample * static_cast<double>(numSamples);
            internalPpq = loop.place(expectedPpq); // where the pattern goes on from if the host stops here
            heardPpq = std::max(heardUpTo, expectedPpq - ppqPerSample);
        }
        wasPlaying = tr.playing;

        const auto scLpCoefs = hba::dsp::SvfCoefs::make(180.0, 0.707, fs);
        const double refDuckCoef = hba::dsp::onePoleCoef(0.045, 1.0 / fs);
        const bool perSample = mod.sample.routeCount > 0;
        const bool perBus = mod.bus.routeCount > 0;
        if (numSamples > 0)
            snapControls = false;

        float blockPeakL = 0.0f;
        float blockPeakR = 0.0f;
        float blockGrDb = 0.0f;
        double blockTruePeak = 0.0;
        double scEnergy = 0.0;

        for (int i = 0; i < numSamples; ++i) {
            const double countedPpq = tr.playing ? (tr.ppq + ppqPerSample * static_cast<double>(i)) : internalPpq;
            const double curPpq = tr.playing ? loop.place(countedPpq) : countedPpq;
            if (!tr.playing)
                internalPpq += ppqPerSample;

            // The global sources: the macros glide to where they are set
            for (int k = 0; k < kMacroCount; ++k) {
                auto& m = macros[static_cast<std::size_t>(k)];
                m += (std::clamp(static_cast<double>(p[macroParam(k)]), 0.0, 1.0) - m) * macroCoef;
            }

            const bool heard = countedPpq < heardUpTo;
            if (const int pass = tr.playing ? loop.pass(countedPpq) : 0; !heard && pass != passHeard) {
                passHeard = pass;
                lastSeqStep = -1;
                lastRatchetSub = -1;
            }
            if (heard) {
                // The tempo fell inside the last block, so the host has stepped back over what has played.
            } else if (curPpq < 0.0) {
                // A count-in or pre-roll: silent, and beat 0's step is still to come.
                lastSeqStep = -1;
                lastRatchetSub = -1;
                tel.currentSeqStep = -1;
            } else if (seqOn) {
                const double rawStep = std::fmod(curPpq * stepsPerBeat, static_cast<double>(seqLen));
                const int baseIdx = static_cast<int>(std::floor(rawStep)) % seqLen;
                double frac = rawStep - std::floor(rawStep);
                int trigStep = baseIdx;
                if ((baseIdx & 1) == 1) {
                    if (frac < swing)
                        trigStep = -1; // waiting for swung onset
                    else
                        frac = (frac - swing) / std::max(0.05, 1.0 - swing);
                }

                if (trigStep >= 0) {
                    const auto& st = pattern.steps[static_cast<std::size_t>(trigStep)];
                    const int ratchet = std::clamp<int>(st.ratchet, 1, 3);
                    const int subIdx = std::min(ratchet - 1, static_cast<int>(frac * static_cast<double>(ratchet)));
                    if (trigStep != lastSeqStep || subIdx != lastRatchetSub) {
                        lastSeqStep = trigStep;
                        lastRatchetSub = subIdx;
                        tel.currentSeqStep = trigStep;
                        if (st.velocity > 0) {
                            const float rVel = static_cast<float>(st.velocity) / 127.0f *
                                               (subIdx == 0 ? 1.0f : (0.82f - 0.08f * static_cast<float>(subIdx)));
                            startVoice(p, 36 + static_cast<int>(st.slot), false, static_cast<int>(st.slot), rVel,
                                       lfoLanes, lfoCurves, curPpq);
                        }
                    }
                }
            } else {
                tel.currentSeqStep = -1;
            }

            if (mod.usesLfo || i == 0 || i == numSamples - 1) {
                const auto clock = clockAt(curPpq);
                lfoNow = lfoPlayback.send(lfoLanes, lfoCurves, 0, clock, 1.0);
                lfoPhaseNow = hba::dsp::resolveLanePhase(lfoLanes, 0, clock);
            }

            double sumSub = 0.0;
            double sumBody = 0.0;
            double sumClickL = 0.0;
            double sumClickR = 0.0;
            double maxEnvAmp = 0.0;
            double activeDriveScale = 1.0;

            for (auto& v : voices) {
                if (!v.active)
                    continue;
                if (perSample) {
                    v.src[static_cast<std::size_t>(ModSource::wheel)] = wheel;
                    v.src[static_cast<std::size_t>(ModSource::lfo)] = lfoNow;
                    for (int k = 0; k < kMacroCount; ++k)
                        v.src[static_cast<std::size_t>(macroSource(k))] = macros[static_cast<std::size_t>(k)];
                    v.updateEnvelopes(p, modCurves, mod.usesEnv1, mod.usesEnv2);
                    mod.apply(mod.sample, v.played, p, v.src);
                }
                const auto b = v.renderSample(fs, v.played, pitchCurve, ampCurve, clickView, noiseScale);
                sumSub += b.sub;
                sumBody += b.body;
                sumClickL += b.clickL;
                sumClickR += b.clickR;
                if (b.envAmp > maxEnvAmp) {
                    maxEnvAmp = b.envAmp;
                    activeDriveScale = v.driveScale;
                }
            }

            // The bus: its destinations follow the newest voice's sources
            if (perBus) {
                const int newest = newestActive();
                if (newest >= 0) {
                    auto& v = voices[static_cast<std::size_t>(newest)];
                    if (!perSample) {
                        v.src[static_cast<std::size_t>(ModSource::wheel)] = wheel;
                        v.src[static_cast<std::size_t>(ModSource::lfo)] = lfoNow;
                        for (int k = 0; k < kMacroCount; ++k)
                            v.src[static_cast<std::size_t>(macroSource(k))] = macros[static_cast<std::size_t>(k)];
                        v.updateEnvelopes(p, modCurves, mod.usesEnv1, mod.usesEnv2);
                    }
                    busSrc = v.src;
                } else {
                    if (mod.usesEnv1)
                        busSrc[static_cast<std::size_t>(ModSource::env1)] = envSend(p, modCurves, 0, 1.0e9);
                    if (mod.usesEnv2)
                        busSrc[static_cast<std::size_t>(ModSource::env2)] = envSend(p, modCurves, 1, 1.0e9);
                    busSrc[static_cast<std::size_t>(ModSource::wheel)] = wheel;
                    busSrc[static_cast<std::size_t>(ModSource::lfo)] = lfoNow;
                    for (int k = 0; k < kMacroCount; ++k)
                        busSrc[static_cast<std::size_t>(macroSource(k))] = macros[static_cast<std::size_t>(k)];
                }
                mod.apply(mod.bus, bus, p, busSrc);
                // Set whenever the disperser plays (its amount may be routed up from 0): unchanged tunes are skipped.
                if (static_cast<double>(bus[ParamId::disperseAmt]) > 1.0e-4)
                    setDisperser(static_cast<double>(bus[ParamId::disperseHz]));
                if (mod.routesRotate) {
                    const double deg = static_cast<double>(bus[ParamId::phaseRotate]);
                    targetCos = std::cos(deg * (hba::dsp::kPi / 180.0));
                    targetSin = std::sin(deg * (hba::dsp::kPi / 180.0));
                    useRot = kick::rotatorActive(deg);
                }
            }

            const double subDry = sumSub * static_cast<double>(bus[ParamId::subLevel]);
            const double bodyDry = sumBody * static_cast<double>(bus[ParamId::bodyLevel]);
            const double clickLvl = static_cast<double>(bus[ParamId::clickLevel]);
            const double glue = static_cast<double>(bus[ParamId::shaperGlue]);
            const double effDrive = std::clamp(static_cast<double>(bus[ParamId::drive]) * activeDriveScale, 0.0, 1.0);

            // Phase-Native 3-Band Shaping: mono Body (plus optional Glue share of Sub) through oversampled ADAA2,
            // the rest of the sub and the impact layer through the matched dry paths.
            const double intoShaper = bodyDry + subDry * glue;
            const double shaped = shaper.shape(intoShaper, maxEnvAmp, effDrive, p.choice(ParamId::shaperType));
            const double subRest = subDry * (1.0 - glue);

            double outL = BodyShaper::passThrough(shaper.dryL, subRest + sumClickL * clickLvl) + shaped;
            double outR = BodyShaper::passThrough(shaper.dryR, subRest + sumClickR * clickLvl) + shaped;

            if (snapRotate) {
                phaseCos = targetCos;
                phaseSin = targetSin;
                snapRotate = false;
            } else {
                phaseCos += (targetCos - phaseCos) * rotateCoef;
                phaseSin += (targetSin - phaseSin) * rotateCoef;
            }
            // The rotator and the disperser come back in empty, not with what they held when they left.
            if (useRot && !rotating)
                clearRotator();
            rotating = useRot;
            if (useRot) {
                outL = rotL.processCosSin(outL, phaseCos, phaseSin);
                outR = rotR.processCosSin(outR, phaseCos, phaseSin);
            }

            const double dispAmt = static_cast<double>(bus[ParamId::disperseAmt]);
            const bool disperse = dispAmt > 1.0e-4;
            if (disperse && !dispersing)
                clearDisperser();
            dispersing = disperse;
            if (disperse) {
                double dL = outL;
                double dR = outR;
                for (int k = 0; k < kDisperserPairs; ++k) {
                    dL = dispL[static_cast<std::size_t>(k)].process(dL);
                    dR = dispR[static_cast<std::size_t>(k)].process(dR);
                }
                outL = outL * (1.0 - dispAmt) + dL * dispAmt;
                outR = outR * (1.0 - dispAmt) + dR * dispAmt;
            }

            // Output gain + the safety ceiling (memoryless C^2 soft clip, linked)
            const double outGain = hba::dsp::dbToGain(static_cast<double>(bus[ParamId::outputDb]));
            outL *= outGain;
            outR *= outGain;
            const auto ceil = kick::ceiling(static_cast<double>(bus[ParamId::ceilingDb]), p.flag(ParamId::limitOn));
            const double g = hba::dsp::softClipLinked(outL, outR, ceil.knee, ceil.bound);
            if (p.flag(ParamId::limitOn) && g < 0.9999)
                blockGrDb = std::max(blockGrDb, static_cast<float>(-hba::dsp::gainToDb(std::max(1.0e-4, g))));

            // True-peak & level metering on kick bus (before optional reference bass)
            blockTruePeak = std::max(blockTruePeak, truePeak.process(outL, outR));

            double scSample = 0.0;
            if (scL != nullptr && scR != nullptr) {
                // A sample that is not a number would stay in the low-pass, and no root be read again: it is silence.
                const auto finite = [](float x) noexcept { return std::isfinite(x) ? static_cast<double>(x) : 0.0; };
                const double scIn = 0.5 * (finite(scL[i]) + finite(scR[i]));
                const double scLow = scLowpass.lowpass(scLpCoefs, scIn);
                if (++scDecimationPhase >= scDecimation) {
                    scDecimationPhase = 0;
                    scLowRing[static_cast<std::size_t>(scRingPos)] = static_cast<float>(scLow);
                    scRingPos = (scRingPos + 1) % kScRingSize;
                }
                scEnergy += scIn * scIn;
                const auto delaySize = static_cast<int>(scAlignDelay.size());
                scAlignDelay[static_cast<std::size_t>(scAlignPos)] = scIn;
                scSample =
                    scAlignDelay[static_cast<std::size_t>((scAlignPos - scAlignLatency + delaySize) % delaySize)];
                scAlignPos = (scAlignPos + 1) % delaySize;
            }

            if (scopeCapturing && scopeSampleIdx < 0) {
                ++scopeSampleIdx;
            } else if (scopeCapturing) {
                captureScope(0.5 * (outL + outR), scSample);
            }

            // Optional built-in Reference Sub-Bass audition loop (locked to kick Tune Hz)
            if (refMode != static_cast<int>(RefBassMode::off) && (seqOn || tr.playing)) {
                const double refHz = static_cast<double>(p[ParamId::tuneHz]);
                refBassPhase += hba::dsp::kTwoPi * refHz / fs;
                if (refBassPhase >= hba::dsp::kTwoPi)
                    refBassPhase -= hba::dsp::kTwoPi;

                // Ducking envelope: drops to 0 on a kick trigger and recovers with a 45 ms time constant
                refBassDuck += (1.0 - refBassDuck) * refDuckCoef;
                double gate = 1.0;
                const double beatFrac = hba::dsp::frac(curPpq);
                if (refMode == static_cast<int>(RefBassMode::tech132))
                    gate = (beatFrac > 0.35 && beatFrac < 0.92) ? 1.0 : 0.15;
                else if (refMode == static_cast<int>(RefBassMode::half140))
                    gate = (4.0 * hba::dsp::frac(curPpq * 0.25) > 0.4) ? 0.9 : 0.1;

                const double refSub =
                    (0.75 * std::sin(refBassPhase) + 0.14 * std::sin(2.0 * refBassPhase)) * 0.34 * refBassDuck * gate;
                outL = hba::dsp::softClip(outL + refSub, 0.90, 1.0);
                outR = hba::dsp::softClip(outR + refSub, 0.90, 1.0);
            }

            left[i] = static_cast<float>(outL);
            right[i] = static_cast<float>(outR);
            blockPeakL = std::max(blockPeakL, std::abs(left[i]));
            blockPeakR = std::max(blockPeakR, std::abs(right[i]));

            ++samplesSinceHit;
            quartersSinceHit += ppqPerSample;
            ++freeSamples;
        }

        // Block-level telemetry: held peaks fall at a fixed rate whatever the block size and host rate.
        const double blockSec = static_cast<double>(numSamples) / fs;
        const float blockTpDb = static_cast<float>(hba::dsp::gainToDb(std::max(1.0e-4, blockTruePeak)));
        tel.truePeakDb = std::max(blockTpDb, tel.truePeakDb - static_cast<float>(kPeakFallDbPerSec * blockSec));
        const auto peakFall = static_cast<float>(hba::dsp::dbToGain(-kPeakFallDbPerSec * blockSec));
        tel.peakL = std::max(blockPeakL, tel.peakL * peakFall);
        tel.peakR = std::max(blockPeakR, tel.peakR * peakFall);
        tel.limiterGrDb =
            std::max(blockGrDb, std::max(0.0f, tel.limiterGrDb - static_cast<float>(kGrFallDbPerSec * blockSec)));
        int activeCount = 0;
        for (const auto& v : voices)
            if (v.active)
                ++activeCount;
        tel.activeVoices = activeCount;
        tel.sounding = activeCount > 0;

        const bool hasScAudio = scL != nullptr && (scEnergy / std::max(1, numSamples) > 1.0e-7);
        tel.scActive = hasScAudio;
        // YIN costs ~10^5 multiply-adds and only feeds the UI, so run it once per ~50 ms of audio, not every call
        // (renderMidiBlock calls process() once per MIDI segment).
        scRootCountdown = std::max(0, scRootCountdown - numSamples);
        if (hasScAudio && scRootCountdown == 0) {
            tel.scRootHz = estimateSidechainRootHz();
            scRootCountdown = static_cast<int>(0.05 * fs);
        }
        report(p);
    }

    void setDisperser(double hz) noexcept HBA_NONBLOCKING {
        if (hz == dispSetHz)
            return;
        dispSetHz = hz;
        for (int k = 0; k < kDisperserPairs; ++k) {
            const double f = kick::disperserStageHz(hz, k);
            dispL[static_cast<std::size_t>(k)].setFreq(f, fs);
            dispR[static_cast<std::size_t>(k)].setFreq(f, fs);
        }
    }

    void captureScope(double kickMono, double scSample) noexcept HBA_NONBLOCKING {
        const double sumMono = kickMono + scSample;
        const int bin = std::min(kScopePoints - 1, (scopeSampleIdx * kScopePoints) / std::max(1, scopeWindowSamples));
        // Keep signed peak sample per bin for crisp waveform rendering
        if (std::abs(kickMono) >= std::abs(capKick[static_cast<std::size_t>(bin)]))
            capKick[static_cast<std::size_t>(bin)] = static_cast<float>(kickMono);
        if (std::abs(scSample) >= std::abs(capSc[static_cast<std::size_t>(bin)]))
            capSc[static_cast<std::size_t>(bin)] = static_cast<float>(scSample);

        capPeakKick = std::max(capPeakKick, std::abs(kickMono));
        capPeakSum = std::max(capPeakSum, std::abs(sumMono));
        capDot += kickMono * scSample;
        capKickSq += kickMono * kickMono;
        capScSq += scSample * scSample;
        ++scopeSampleIdx;

        if (scopeSampleIdx >= scopeWindowSamples) {
            scopeCapturing = false;
            tel.kickScope = capKick;
            tel.scScope = capSc;
            tel.scopeHit = captureHit;
            if (capKickSq > 1.0e-6 && capScSq > 1.0e-6) {
                tel.scCorrelation = static_cast<float>(std::clamp(capDot / std::sqrt(capKickSq * capScSq), -1.0, 1.0));
                tel.scPeakDeltaDb = static_cast<float>(
                    hba::dsp::gainToDb(std::max(1.0e-4, capPeakSum) / std::max(1.0e-4, capPeakKick)));
            }
        }
    }
};

Engine::Engine() : impl_(std::make_unique<Impl>()) { impl_->prepare(48000.0, 512, 4); }
Engine::~Engine() = default;

void Engine::prepare(double sampleRate, int maxBlockSize, int oversamplingFactor) {
    impl_->prepare(sampleRate, maxBlockSize, oversamplingFactor);
    const double newRate = impl_->fs;
    const std::lock_guard<std::mutex> lock(impl_->clickLock);
    const double before = impl_->clickFs;
    impl_->clickFs = newRate;
    if (impl_->clickSource.valid() && newRate != before) // the click again, at the new rate
        impl_->publishClickLocked();
}

void Engine::reset() noexcept HBA_NONBLOCKING { impl_->reset(); }

void Engine::triggerMidi(int midiNote, float velocity) noexcept HBA_NONBLOCKING {
    impl_->enqueueTrigger(std::clamp(midiNote, 0, 127), true, -1, velocity);
}

// A slot is struck on MIDI note 36 + its index (a pad, Strike or the sequencer), which the Note source reads and
// Chromatic does not transpose by.
void Engine::triggerSlot(int slotIndex, float velocity) noexcept HBA_NONBLOCKING {
    const int slot = std::clamp(slotIndex, 0, kKitSlots - 1);
    impl_->enqueueTrigger(36 + slot, false, slot, velocity);
}

void Engine::noteOff(int) noexcept HBA_NONBLOCKING {
    // Kicks complete their natural analytical zero-crossing envelope cleanly.
}

void Engine::allNotesOff() noexcept HBA_NONBLOCKING {
    for (auto& v : impl_->voices)
        v.beginChoke(impl_->fs, 2.0);
}

void Engine::setModWheel(float value) noexcept HBA_NONBLOCKING { impl_->wheel = std::clamp(value, 0.0f, 1.0f); }

void Engine::setPatch(const Patch& patch) noexcept HBA_NONBLOCKING {
    setCurves(patch.pitchCurve, patch.ampCurve);
    setPattern(patch.pattern);
    setRoutes(patch.routes);
    setModCurves(patch.curves);
}

void Engine::setCurves(const hba::dsp::EnvelopeCurve& pitchCurve,
                       const hba::dsp::EnvelopeCurve& ampCurve) noexcept HBA_NONBLOCKING {
    if (!(impl_->pitchCurve.curve() == pitchCurve))
        impl_->pitchCurve.prepare(pitchCurve);
    if (!(impl_->ampCurve.curve() == ampCurve))
        impl_->ampCurve.prepare(ampCurve);
}

void Engine::setPattern(const ComposePattern& pattern) noexcept HBA_NONBLOCKING { impl_->pattern = pattern; }

void Engine::setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING {
    if (!(impl_->mod.routes == routes))
        impl_->mod.set(routes);
}

void Engine::setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { impl_->modCurves = curves; }

void Engine::publishClickSample(const ClickSample& sample) {
    if (!sample.valid()) {
        clearClickSample();
        return;
    }
    ClickSample kept = sample;
    kept.offsetSamples = std::max(kept.offsetSamples, -kept.maxDelaySamples());
    const std::lock_guard<std::mutex> lock(impl_->clickLock);
    impl_->clickSource = std::move(kept);
    impl_->publishClickLocked();
}

void Engine::clearClickSample() {
    const std::lock_guard<std::mutex> lock(impl_->clickLock);
    impl_->clickSource = {};
    impl_->clicks.writable().length = 0;
    impl_->clicks.publish();
}

void Engine::process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                     const float* sidechainL, const float* sidechainR) noexcept HBA_NONBLOCKING {
    impl_->process(params, transport, left, right, numSamples, sidechainL, sidechainR);
}

int Engine::latencySamples() const noexcept HBA_NONBLOCKING { return impl_->shaper.latencySamples(); }
double Engine::latencyExact() const noexcept HBA_NONBLOCKING { return impl_->shaper.os.latencyExact(); }
int Engine::oversamplingFactor() const noexcept HBA_NONBLOCKING { return impl_->osFactor; }
const TelemetrySnapshot& Engine::telemetry() const noexcept HBA_NONBLOCKING { return impl_->tel; }

int ClickSample::maxDelaySamples() const noexcept {
    return static_cast<int>(std::floor(effectiveRate() * kMaxDelaySeconds));
}

std::size_t ClickSample::playableSamples() const noexcept {
    return static_cast<std::size_t>(
        std::min<double>(ClickSample::kMaxSamples, std::floor(effectiveRate() * kPlayableSeconds)));
}

void ClickSample::trimToPlayable() {
    if (mono.empty())
        return;
    const double rate = effectiveRate();
    if (mono.size() > playableSamples())
        mono.resize(playableSamples());
    const std::size_t fade = std::min(mono.size(), static_cast<std::size_t>(std::ceil(rate * kFadeOutSeconds)));
    if (fade == 0)
        return;
    // Raised-cosine fade ending on an exact zero at the last sample.
    const std::size_t first = mono.size() - fade;
    for (std::size_t i = 0; i < fade; ++i) {
        const double w = static_cast<double>(fade - 1 - i) / static_cast<double>(std::max<std::size_t>(1, fade - 1));
        mono[first + i] *= static_cast<float>(0.5 - 0.5 * std::cos(hba::dsp::kPi * w));
    }
    offsetSamples = std::clamp(offsetSamples, -maxDelaySamples(), static_cast<int>(mono.size()) - 1);
}

namespace {
// The modified Bessel function of the first kind, order 0 (its power series), for the Kaiser window.
double besselI0(double x) {
    double sum = 1.0, term = 1.0;
    const double q = 0.25 * x * x;
    for (int k = 1; k < 200; ++k) {
        term *= q / (static_cast<double>(k) * static_cast<double>(k));
        sum += term;
        if (term < sum * 1.0e-17)
            break;
    }
    return sum;
}
} // namespace

std::vector<float> resampleClick(const ClickSample& sample, double rate) {
    if (!sample.valid() || !(rate > 0.0))
        return {};
    const double src = sample.effectiveRate();
    const double ratio = src / rate; // source samples per output sample
    const auto& in = sample.mono;
    const auto inLen = static_cast<long>(in.size());
    const double offset = static_cast<double>(sample.offsetSamples);
    // From the hit's first sample to the click's last, in output samples.
    const double span = (static_cast<double>(inLen) - offset) / ratio;
    if (span <= 0.0)
        return {};
    const auto wanted = static_cast<std::size_t>(std::ceil(span)) + 1u;
    const auto outLen = std::min<std::size_t>(wanted, ClickSample::kMaxSamples);
    std::vector<float> out(outLen, 0.0f);

    if (src == rate) { // a shift by whole samples
        for (std::size_t n = 0; n < outLen; ++n) {
            const long k = static_cast<long>(n) + sample.offsetSamples;
            if (k >= 0 && k < inLen)
                out[n] = in[static_cast<std::size_t>(k)];
        }
    } else {
        // A Kaiser-windowed sinc, in source samples: the passband ends at 0.9 x the lower Nyquist and the stopband
        // (kStopDb down) starts at it.
        constexpr double kStopDb = 100.0;
        const double lower = std::min(1.0, 1.0 / ratio); // the lower Nyquist, in source Nyquists
        const double cutoff = 0.5 * lower * 0.95;        // cycles per source sample: half amplitude
        const double transition = 0.5 * lower * 0.10;    // cycles per source sample
        const double beta = 0.1102 * (kStopDb - 8.7);
        const double half = std::ceil((kStopDb - 8.0) / (2.285 * hba::dsp::kTwoPi * transition) * 0.5);
        // The kernel tabulated at kSteps points per source sample over [0, half], read linearly between them.
        constexpr int kSteps = 512;
        const auto tableLen = static_cast<std::size_t>(half * kSteps) + 2u;
        std::vector<double> table(tableLen, 0.0);
        const double i0Beta = besselI0(beta);
        for (std::size_t j = 0; j < tableLen; ++j) {
            const double x = static_cast<double>(j) / kSteps;
            const double t = x / half;
            if (t > 1.0)
                break;
            const double window = besselI0(beta * std::sqrt(1.0 - t * t)) / i0Beta;
            const double sinc = x == 0.0 ? 2.0 * cutoff : std::sin(hba::dsp::kTwoPi * cutoff * x) / (hba::dsp::kPi * x);
            table[j] = sinc * window;
        }
        const auto kernel = [&table](double d) {
            const double at = std::abs(d) * kSteps;
            const auto j = static_cast<std::size_t>(at);
            if (j + 1 >= table.size())
                return 0.0;
            const double f = at - static_cast<double>(j);
            return table[j] + (table[j + 1] - table[j]) * f;
        };
        for (std::size_t n = 0; n < outLen; ++n) {
            const double pos = offset + static_cast<double>(n) * ratio; // where in the source this sample reads
            const long lo = std::max(0L, static_cast<long>(std::ceil(pos - half)));
            const long hi = std::min(inLen - 1, static_cast<long>(std::floor(pos + half)));
            double acc = 0.0;
            for (long k = lo; k <= hi; ++k)
                acc += static_cast<double>(in[static_cast<std::size_t>(k)]) * kernel(pos - static_cast<double>(k));
            out[n] = static_cast<float>(acc);
        }
    }

    // Cut at kMaxSamples (a host rate above ~340 kHz): faded out as a trimmed click is.
    if (outLen < wanted) {
        const auto fade = std::min(outLen, static_cast<std::size_t>(std::ceil(rate * ClickSample::kFadeOutSeconds)));
        const std::size_t first = outLen - fade;
        for (std::size_t i = 0; i < fade; ++i) {
            const double w =
                static_cast<double>(fade - 1 - i) / static_cast<double>(std::max<std::size_t>(1, fade - 1));
            out[first + i] *= static_cast<float>(0.5 - 0.5 * std::cos(hba::dsp::kPi * w));
        }
    }
    return out;
}

float Engine::solveSubLinkPhase(const Params& params, const Patch& patch,
                                const std::array<float, kScopePoints>& sidechainScope, const HitReport& hit,
                                float* outBestCorr) {
    double scNormSq = 0.0;
    for (float s : sidechainScope)
        scNormSq += static_cast<double>(s) * static_cast<double>(s);
    if (scNormSq < 1.0e-6) {
        if (outBestCorr)
            *outBestCorr = 0.0f;
        return params[ParamId::startPhase];
    }

    constexpr double kFs = 24000.0;
    constexpr int kWinSamples = static_cast<int>(kFs * kScopeWindowSec);
    float bestAngle = params[ParamId::startPhase];
    double bestCorr = -2.0;

    // One engine for every candidate angle, reset between them (a fresh Engine zero-fills ~800 KB).
    Engine eng;
    eng.prepare(kFs, 256, 2);
    eng.setPatch(patch);
    // The captured hit as it was struck: its slot, its note, whether a key played it and its velocity.
    const int slot = std::clamp(hit.slot, 0, kKitSlots - 1);
    const int note = std::clamp(hit.note, 0, 127);
    const float velocity = std::clamp(hit.velocity, 0.05f, 1.0f);
    // Like the live scope, start the window when the hit leaves the oversampler.
    const int latency = eng.latencySamples();
    const int total = kWinSamples + latency;
    Params trial = previewParameters(params);
    std::array<float, kScopePoints> kBins{};
    std::array<float, 256> bufL{}, bufR{};

    auto evalAngle = [&](float deg) -> double {
        trial[ParamId::startPhase] = std::fmod(deg + 360.0f, 360.0f);
        eng.reset();
        eng.impl_->enqueueTrigger(note, hit.key, slot, velocity);
        kBins.fill(0.0f);
        for (int pos = 0; pos < total; pos += 256) {
            const int n = std::min(256, total - pos);
            eng.process(trial, {172.0, 0.0, false}, bufL.data(), bufR.data(), n);
            for (int i = 0; i < n; ++i) {
                const int t = pos + i - latency;
                if (t < 0)
                    continue;
                const int bin = std::min(kScopePoints - 1, (t * kScopePoints) / kWinSamples);
                const float m = 0.5f * (bufL[static_cast<std::size_t>(i)] + bufR[static_cast<std::size_t>(i)]);
                if (std::abs(m) >= std::abs(kBins[static_cast<std::size_t>(bin)]))
                    kBins[static_cast<std::size_t>(bin)] = m;
            }
        }

        double dot = 0.0;
        double kSq = 0.0;
        double sSq = 0.0;
        // Weight strictly over the sub-body overlap zone (after initial 20 ms pitch chirp, where kick is audible!)
        constexpr std::size_t kSubStartBin = kScopePoints / 8; // ~22 ms
        for (std::size_t i = kSubStartBin; i < kScopePoints; ++i) {
            const double k = static_cast<double>(kBins[i]);
            if (std::abs(k) < 0.04)
                continue;
            const double s = static_cast<double>(sidechainScope[i]);
            dot += k * s;
            kSq += k * k;
            sSq += s * s;
        }
        return (kSq > 1.0e-8 && sSq > 1.0e-8) ? (dot / std::sqrt(kSq * sSq)) : -1.0;
    };

    for (int a = 0; a < 360; a += 15) {
        const double c = evalAngle(static_cast<float>(a));
        if (c > bestCorr) {
            bestCorr = c;
            bestAngle = static_cast<float>(a);
        }
    }
    const float coarse = bestAngle;
    for (int d = -14; d <= 14; d += 2) {
        const float ang = std::fmod(coarse + static_cast<float>(d) + 360.0f, 360.0f);
        const double c = evalAngle(ang);
        if (c > bestCorr) {
            bestCorr = c;
            bestAngle = ang;
        }
    }
    if (outBestCorr)
        *outBestCorr = static_cast<float>(bestCorr);
    return bestAngle;
}

void Engine::autoAlignClick(const Params& params, const Patch& patch, ClickSample& sample) {
    if (!sample.valid())
        return;
    const double rate = sample.effectiveRate();

    // The sample's main peak: largest |x| within its first 20 ms
    const int searchN = std::min<int>(static_cast<int>(sample.mono.size()), static_cast<int>(rate * 0.020));
    int clickPeakIdx = 0;
    float clickPeakVal = 0.0f;
    for (int i = 0; i < searchN; ++i) {
        if (std::abs(sample.mono[static_cast<std::size_t>(i)]) > std::abs(clickPeakVal)) {
            clickPeakVal = sample.mono[static_cast<std::size_t>(i)];
            clickPeakIdx = i;
        }
    }

    // The core's first peak: render the active slot's sub + body (no impact layer) for its first 8 ms at the
    // sample's own rate, so the offset comes out in sample frames. The shaper and the dry click path share
    // one latency, so the un-shaped core peaks where the output does relative to the click.
    Params core = previewParameters(params);
    core[ParamId::clickAmt] = 0.0f;
    const int slot = core.choice(ParamId::activeSlot);
    const hba::dsp::PreparedEnvelope pitchEnv{patch.pitchCurve};
    const hba::dsp::PreparedEnvelope ampEnv{patch.ampCurve};
    Modulation mod;
    mod.set(patch.routes);
    std::array<double, kMacroCount> macros{};
    for (int k = 0; k < kMacroCount; ++k)
        macros[static_cast<std::size_t>(k)] = std::clamp(static_cast<double>(core[macroParam(k)]), 0.0, 1.0);
    HitContext ctx;
    ctx.pitchCurve = &pitchEnv;
    ctx.pattern = &patch.pattern;
    ctx.mod = &mod;
    ctx.curves = &patch.curves;
    ctx.macros = &macros;
    Voice voice;
    voice.prepare(rate);
    voice.trigger(rate, core, ctx, 36 + slot, false, slot, kFullVelocity, 1, 1, 0x51A7E123u);
    const double subLvl = static_cast<double>(voice.hit[ParamId::subLevel]);
    const double bodyLvl = static_cast<double>(voice.hit[ParamId::bodyLevel]);
    const int window = std::max(4, sample.maxDelaySamples());
    std::vector<double> y(static_cast<std::size_t>(window) + 1u, 0.0);
    double maxAbs = 0.0;
    for (auto& v : y) {
        mod.apply(mod.sample, voice.played, core, voice.src);
        const auto b =
            voice.renderSample(rate, voice.played, pitchEnv, ampEnv, ClickView{}, hba::dsp::noiseRateScale(rate));
        v = b.sub * subLvl + b.body * bodyLvl;
        maxAbs = std::max(maxAbs, std::abs(v));
        voice.updateEnvelopes(core, patch.curves, mod.usesEnv1, mod.usesEnv2);
    }
    int corePeakIdx = 0;
    double corePeakVal = 0.0;
    for (int i = 0; i <= window; ++i) {
        if (std::abs(y[static_cast<std::size_t>(i)]) > std::abs(corePeakVal)) {
            corePeakIdx = i;
            corePeakVal = y[static_cast<std::size_t>(i)];
        }
    }
    if (maxAbs > 1.0e-9) {
        for (int i = 0; i < window; ++i) {
            const double a = std::abs(y[static_cast<std::size_t>(i)]);
            const double prev = i > 0 ? std::abs(y[static_cast<std::size_t>(i - 1)]) : 0.0;
            if (a >= 0.5 * maxAbs && a >= prev && a >= std::abs(y[static_cast<std::size_t>(i + 1)])) {
                corePeakIdx = i;
                corePeakVal = y[static_cast<std::size_t>(i)];
                break;
            }
        }
    }

    // Read the sample's peak on the core's peak; a click peaking before the core's is delayed (negative offset).
    sample.offsetSamples =
        std::clamp(clickPeakIdx - corePeakIdx, -sample.maxDelaySamples(), static_cast<int>(sample.mono.size()) - 1);
    sample.polarity = (corePeakVal * static_cast<double>(clickPeakVal) < 0.0) ? -1.0f : 1.0f;
}

void Engine::renderOffline(const Params& params, const Patch& patch, const ClickSample* click, double sampleRate,
                           double bpm, bool renderPatternLoop, int slotIndex, std::vector<float>& outLeft,
                           std::vector<float>& outRight, const std::function<bool()>& cancelled, double fixedSeconds,
                           float velocity, float wheel) {
    const double fs = std::max(22050.0, sampleRate);
    Engine eng;
    eng.prepare(fs, 256, kBounceOversampling);
    eng.setPatch(patch);
    eng.setModWheel(wheel);
    if (click != nullptr && click->valid())
        eng.publishClickSample(*click);

    Params p = params;
    p[ParamId::humanize] = 0.0f;
    p[ParamId::refBassMode] = 0.0f;

    const int latency = eng.latencySamples();
    int totalFrames = 0;
    int leadIn = 0; // frames of the loop played before the pass that is kept
    std::array<float, 256> firstL{}, firstR{};
    int startPos = 0;
    if (renderPatternLoop) {
        p[ParamId::seqRun] = 1.0f;
        const int steps = p.choice(ParamId::seqSteps) == 1 ? 32 : 16;
        const int rateIdx = p.choice(ParamId::seqRate);
        const double stepsPerBeat = (rateIdx == 0) ? 4.0 : (rateIdx == 1 ? 6.0 : 8.0);
        const double beats = static_cast<double>(steps) / stepsPerBeat;
        const double sec = beats * (60.0 / tempo(bpm));
        totalFrames = std::max(4096, static_cast<int>(std::round((fixedSeconds > 0.0 ? fixedSeconds : sec) * fs)));
        // As many passes before the kept one as the longest hit rings into: one, unless the pattern is shorter.
        leadIn = totalFrames * static_cast<int>(std::ceil(kick::kLongestHitSec * fs / totalFrames));
    } else {
        p[ParamId::seqRun] = 0.0f;
        eng.triggerSlot(slotIndex, velocity);
        if (fixedSeconds > 0.0) {
            totalFrames = std::max(1, static_cast<int>(std::round(fixedSeconds * fs)));
        } else {
            if (cancelled && cancelled()) {
                outLeft.clear();
                outRight.clear();
                return;
            }
            // Render the first block on this engine to learn the hit's own length (as its routes play it) + 45 ms tail.
            eng.process(p, {bpm, 0.0, false}, firstL.data(), firstR.data(), 256);
            const double tailSec = static_cast<double>(eng.telemetry().hit.lengthMs) * 0.001 + 0.045;
            totalFrames = std::max(2048, static_cast<int>(std::ceil(tailSec * fs)));
            startPos = 256;
        }
    }

    // Render `latency` extra frames and drop that many from the front, so the hit starts at sample 0.
    const int rendered = leadIn + totalFrames + latency;
    outLeft.assign(static_cast<std::size_t>(rendered), 0.0f);
    outRight.assign(static_cast<std::size_t>(rendered), 0.0f);
    if (startPos > 0) {
        std::copy(firstL.begin(), firstL.end(), outLeft.begin());
        std::copy(firstR.begin(), firstR.end(), outRight.begin());
    }
    const double ppqPerSample = (tempo(bpm) / 60.0) / fs;

    for (int pos = startPos, n = 0; pos < rendered; pos += n) {
        if (cancelled && cancelled()) {
            outLeft.clear();
            outRight.clear();
            return;
        }
        n = std::min(256, rendered - pos);
        int beatAt = pos;
        if (renderPatternLoop) { // each pass plays from beat 0, as a host looping the pattern plays it
            beatAt = pos % totalFrames;
            n = std::min(n, totalFrames - beatAt);
            if (beatAt == 0)
                eng.impl_->freeSamples = 0;
            if (pos == totalFrames)
                eng.impl_->hitsPerPass = eng.impl_->triggerCounter;
        }
        Transport tr{bpm, ppqPerSample * static_cast<double>(beatAt), renderPatternLoop};
        eng.process(p, tr, outLeft.data() + pos, outRight.data() + pos, n);
    }
    outLeft.erase(outLeft.begin(), outLeft.begin() + leadIn + latency);
    outRight.erase(outRight.begin(), outRight.begin() + leadIn + latency);
}

std::vector<std::uint8_t> Engine::encodePatternMidi(const Params& params, const ComposePattern& pattern, double bpm) {
    constexpr int kPpq = 960;
    const int steps = params.choice(ParamId::seqSteps) == 1 ? 32 : 16;
    const int rateIdx = params.choice(ParamId::seqRate);
    const double stepsPerBeat = (rateIdx == 0) ? 4.0 : (rateIdx == 1 ? 6.0 : 8.0);
    const double ticksPerStep = static_cast<double>(kPpq) / stepsPerBeat;
    const double swing = static_cast<double>(params[ParamId::seqSwing]);

    std::vector<hba::core::SmfEvent> events;
    events.reserve(static_cast<std::size_t>(steps) * 4u);

    for (int i = 0; i < steps; ++i) {
        const auto& st = pattern.steps[static_cast<std::size_t>(i)];
        if (st.velocity == 0)
            continue;
        // A swung (odd) step starts `swing` into the step and squeezes its ratchets into the rest of it; each
        // repeat is softer (x0.74, x0.66).
        const bool swung = (i & 1) == 1;
        const double swingTicks = swung ? (swing * ticksPerStep) : 0.0;
        const double stepSpan = swung ? std::max(0.05, 1.0 - swing) : 1.0;
        const int ratchet = std::clamp<int>(st.ratchet, 1, 3);
        const double subStepTicks = ticksPerStep * stepSpan / static_cast<double>(ratchet);
        const std::uint8_t note = static_cast<std::uint8_t>(36 + std::clamp<int>(st.slot, 0, kKitSlots - 1));

        for (int r = 0; r < ratchet; ++r) {
            const auto startTick =
                static_cast<std::uint32_t>(std::max(0.0, std::round(static_cast<double>(i) * ticksPerStep + swingTicks +
                                                                    static_cast<double>(r) * subStepTicks)));
            // 60% of the spacing, at least 24 ticks, but always ending before the next repeat of the same note.
            const auto durTick = static_cast<std::uint32_t>(
                std::max(1.0, std::round(std::min(std::max(24.0, subStepTicks * 0.6), subStepTicks * 0.9))));
            const float velScale = r == 0 ? 1.0f : (0.82f - 0.08f * static_cast<float>(r));
            const auto vel = static_cast<std::uint8_t>(
                std::clamp(static_cast<int>(std::round(static_cast<float>(st.velocity) * velScale)), 1, 127));
            events.push_back(hba::core::SmfEvent::msg(startTick, 1, 0x90u, note, vel));
            events.push_back(hba::core::SmfEvent::msg(startTick + durTick, 0, 0x80u, note, 0u));
        }
    }

    const auto totalTicks = static_cast<std::uint32_t>(std::round(static_cast<double>(steps) * ticksPerStep));
    return hba::core::encodeSmfType0(std::move(events), static_cast<std::uint16_t>(kPpq), bpm, totalTicks);
}

} // namespace dt
