// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ss/engine.h"

#include "cymbal_plate.h"
#include "groove_runtime.h"
#include "metallic_matrix.h"
#include "shaker_engine.h"
#include "tone_bus.h"

#include <hba/core/motion.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/last_value.h>
#include <hba/dsp/member_notes.h>
#include <hba/dsp/note_stack.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/random.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace ss {

namespace {

inline constexpr int kAudition = hba::dsp::MemberNotes::kAudition;

enum class VoiceRole : std::uint8_t {
    closedHat = 0,
    pedalChick = 1,
    openHat = 2,
    cymbal = 3,
    shaker = 4,
    metalPerc = 5
};

struct Finger {
    double bend = 0.0;
    double pressure = 0.0;
    double slide = 0.0;
    double foot = -1.0;
};

// Ringing hits keep their last pitch and colour when a controller recycles a member.
// Palm contact dissipates energy permanently, so releasing pressure cannot revive a tail.
struct Contact {
    bool down = true;
    bool deferred = false;
    double keyPressure = 0.0;
    double lift = 0.0;
    double damping = 1.0;
    double tuning = 1.0;
    double bright = 1.0;
    double lowL = 0.0;
    double lowR = 0.0;
    Finger felt{};
    int plateCountdown = 0;

    void tune() noexcept HBA_NONBLOCKING {
        tuning = std::exp2(felt.bend / 12.0);
        bright = std::exp2(felt.slide * 0.8);
    }

    bool advance(const Finger& target, double follow, double dt) noexcept HBA_NONBLOCKING {
        bool retune = false;
        if (down) {
            const double delta = target.bend - felt.bend;
            felt.bend += follow * delta;
            felt.slide += follow * (target.slide - felt.slide);
            felt.pressure += follow * (std::max(target.pressure, keyPressure) - felt.pressure);
            if (std::abs(delta) > 0.0001 && --plateCountdown <= 0) {
                plateCountdown = 32;
                retune = true;
            }
            tune();
        } else {
            felt.pressure *= 1.0 - follow;
        }
        const double stop = deferred ? 0.0 : lift;
        damping *= std::exp(-dt * (100.0 * felt.pressure * felt.pressure + 78.0 * stop * stop));
        return retune;
    }
};

// The half-band filters remember the samples before, so every voice needs its own.
struct MetalDecimation {
    hba::dsp::Decimator dec2L{}, dec2R{}, dec4L{}, dec4R{};
    void prepare() {
        dec2L.prepare(2);
        dec2R.prepare(2);
        dec4L.prepare(4);
        dec4R.prepare(4);
    }
    void reset() noexcept HBA_NONBLOCKING {
        dec2L.reset();
        dec2R.reset();
        dec4L.reset();
        dec4R.reset();
    }
};

struct Voice {
    bool active = false;
    bool choking = false;
    bool fromGroove = false;
    VoiceRole role = VoiceRole::closedHat;
    int midiNote = 42;
    int channel = 1;
    Contact contact{};
    MetalDecimation decimation{};
    std::uint64_t age = 0;

    float velocity = 0.85f;
    float pitchMult = 1.0f;
    float openOverride = -1.0f; // >= 0 overrides clutchOpen for this hit (e.g. Open Hat or Seq step!)
    float strikeOverride = -1.0f;
    float voicePan = 0.0f;
    float voiceRnd = 0.0f;

    double env = 0.0;
    double attackRamp = 0.0;
    double chokeGain = 1.0;
    double chickEnv = 0.0;
    hba::dsp::LastValue<> openness{};
    hba::dsp::LastExp bodyDecay{};
    double mutedSec = 0.0;
    double airLp = 0.0;
    double airPrev = 0.0;
    double chickHp = 0.0;
    bool plateDirty = true;
    bool plateSounds = false;
    bool metalSounds = false;
    double metalHz = 0.0;
    double metalBandHz = 0.0;

    dsp::MetallicMatrix metal{};
    dsp::CymbalPlate plate{};
    dsp::ShakerEngine shaker{};
    dsp::StickExciter stick{};
    std::uint32_t rng = 0x4129b7d3u;

    void reset(std::uint32_t seed) noexcept HBA_NONBLOCKING {
        active = false;
        choking = false;
        fromGroove = false;
        env = 0.0;
        attackRamp = 0.0;
        chokeGain = 1.0;
        chickEnv = 0.0;
        airLp = 0.0;
        airPrev = 0.0;
        chickHp = 0.0;
        plateDirty = true;
        rng = seed ? seed : 0x4129b7d3u;
        decimation.reset();
        channel = 1;
        age = 0;
        metal.reset(seed ^ 0x1111u);
        plate.reset(seed ^ 0x2222u);
        shaker.reset(seed ^ 0x3333u);
        stick.reset(seed ^ 0x4444u);
    }

    double nextWhite() noexcept HBA_NONBLOCKING {
        rng = rng * 1664525u + 1013904223u;
        return (static_cast<double>(rng >> 8) * (1.0 / 8388608.0)) - 1.0;
    }
};

// Lightweight zero-allocation 48-band high-end Goertzel spectrum analyzer (200 Hz .. 19.5 kHz)
struct HighEndSpectrum {
    static constexpr int kWinSize = 256;
    std::array<float, kWinSize> ring{};
    std::array<float, kTelemetrySpecBins> smoothed{};
    std::array<double, kTelemetrySpecBins> binCos{};
    std::array<double, kWinSize> hann{};
    int writePos = 0;
    int hopCount = 0;

    void prepare(double sampleRate) noexcept HBA_NONBLOCKING {
        const double safeFs = std::max(sampleRate, 8000.0);
        const double fMin = 200.0;
        const double fMax = std::min(19500.0, safeFs * 0.44);
        for (int b = 0; b < kTelemetrySpecBins; ++b) {
            const double t = static_cast<double>(b) / static_cast<double>(kTelemetrySpecBins - 1);
            const double hz = fMin * std::pow(fMax / fMin, t);
            const double w = law::kTwoPi * hz / safeFs;
            binCos[static_cast<std::size_t>(b)] = 2.0 * std::cos(w);
        }
        for (int i = 0; i < kWinSize; ++i)
            hann[static_cast<std::size_t>(i)] = 0.5 - 0.5 * std::cos(law::kTwoPi * static_cast<double>(i) / kWinSize);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (int i = 0; i < kWinSize; ++i)
            ring[static_cast<std::size_t>(i)] = 0.0f;
        for (int b = 0; b < kTelemetrySpecBins; ++b)
            smoothed[static_cast<std::size_t>(b)] = 0.0f;
        writePos = 0;
        hopCount = 0;
    }

    void push(float mono) noexcept HBA_NONBLOCKING {
        ring[static_cast<std::size_t>(writePos)] = mono;
        writePos = (writePos + 1) & (kWinSize - 1);
        if (++hopCount >= 128) {
            hopCount = 0;
            analyze();
        }
    }

    void analyze() noexcept HBA_NONBLOCKING {
        std::array<double, kWinSize> frame{};
        for (int i = 0; i < kWinSize; ++i)
            frame[static_cast<std::size_t>(i)] =
                static_cast<double>(ring[static_cast<std::size_t>((writePos + i) & (kWinSize - 1))]) *
                hann[static_cast<std::size_t>(i)];
        for (int b = 0; b < kTelemetrySpecBins; ++b) {
            const double coeff = binCos[static_cast<std::size_t>(b)];
            double s1 = 0.0;
            double s2 = 0.0;
            for (const double x : frame) {
                const double s0 = x + coeff * s1 - s2;
                s2 = s1;
                s1 = s0;
            }
            const double power = std::max(0.0, s1 * s1 + s2 * s2 - coeff * s1 * s2);
            const double mag = std::sqrt(power) / (static_cast<double>(kWinSize) * 0.25);
            const double db = 20.0 * std::log10(mag + 1.0e-5);
            const float norm = static_cast<float>(std::clamp((db + 62.0) / 58.0, 0.0, 1.0));
            auto& sm = smoothed[static_cast<std::size_t>(b)];
            sm = norm > sm ? (sm + 0.55f * (norm - sm)) : (sm * 0.80f + norm * 0.20f);
        }
    }
};

} // namespace

struct Engine::Impl {
    double sampleRate = 48000.0;
    int maxBlockSize = 512;
    int osOverride = 0;
    std::uint64_t nextAge = 1;
    std::uint32_t masterRng = 0x5173c0deu;

    Params cachedParams{};
    ModRoutes routes{};
    ModCurves curves = defaultModCurves();
    GroovePattern groove = defaultGroovePattern();
    hba::dsp::LaneClock modClock{};
    hba::core::ModPlayback<MotionTraits> modPlayback{};
    ModSourceValues modSources{};
    Matrix::Sums lastSums{};

    float liveP(ParamId id) const noexcept HBA_NONBLOCKING {
        return static_cast<float>(Matrix::moved(cachedParams, lastSums, id));
    }

    void refreshStaticSums() noexcept HBA_NONBLOCKING {
        for (int m = 0; m < kMacroCount; ++m)
            modSources[static_cast<std::size_t>(macroSource(m))] = cachedParams[macroParam(m)];
        lastSums = Matrix::sums(routes, modSources);
    }

    std::array<Voice, kMaxVoices> voices{};
    dsp::GrooveRuntime grooveSeq{};

    // Master tone, transient shaper, ADAA1 drive, 12-bit crunch, stereo Haas & overhead room
    dsp::TptHighpass hpL{};
    dsp::TptHighpass hpR{};
    dsp::ShelvingTilt tiltL{};
    dsp::ShelvingTilt tiltR{};
    dsp::AdaaConsoleDrive driveL{};
    dsp::AdaaConsoleDrive driveR{};
    dsp::VintageClockCrunch crunch{};
    dsp::OverheadRoom room{};

    // Transient shaper & transparent stereo-linked peak limiter envelopes
    double transFast = 0.0;
    double transSlow = 0.0;
    double limEnv = 0.0;
    // Subtle micro-Haas stereo buffer (up to 64 samples)
    static constexpr int kHaasLen = 64;
    std::array<double, kHaasLen> haasR{};
    int haasIdx = 0;

    std::array<Finger, 17> fingers{};
    hba::dsp::MemberPedals pedals{};
    hba::dsp::MemberNotes members{};
    hba::dsp::HeldKeys heldKeys{}; // every key but a member's, all on channel 1
    bool lanesHeld = false; // a key started the lanes and has not let them go

    // Touch Play surface state
    bool touchActive = false;
    float touchStrike = 0.58f;
    float touchClutch = 0.18f;
    double touchRetrigTimer = 0.0;

    // Visual telemetry trackers
    HighEndSpectrum spec{};
    float chokeFlash = 0.0f;
    float lastStrikePos = 0.58f;
    float lastClutchGap = 0.18f;
    int lastLane = 0;
    Telemetry telem{};

    void prepare(double sr, int maxBlock) {
        sampleRate = std::max(sr, 8000.0);
        maxBlockSize = std::max(maxBlock, 64);
        for (auto& v : voices)
            v.decimation.prepare();
        room.prepare(sampleRate);
        spec.prepare(sampleRate);
        reset();
    }

    // Sends the Envelope lanes past their sustain point once the last key played is let go.
    void releaseLanesIfIdle() noexcept HBA_NONBLOCKING {
        if (lanesHeld && heldKeys.empty() && !touchActive && members.top().note < 0) {
            modClock.releasePpq = modClock.notePpq;
            lanesHeld = false;
        }
    }

    void reset() noexcept HBA_NONBLOCKING {
        nextAge = 1;
        lanesHeld = false;
        heldKeys.clear();
        touchActive = false;
        touchRetrigTimer = 0.0;
        chokeFlash = 0.0f;
        modClock = hba::dsp::LaneClock{};
        modPlayback = {};
        for (int i = 0; i < kModSourceCount; ++i)
            modSources[static_cast<std::size_t>(i)] = 0.0f;
        for (int i = 0; i < kMaxVoices; ++i)
            voices[static_cast<std::size_t>(i)].reset(0x51730000u + static_cast<std::uint32_t>(i) * 7919u);
        grooveSeq.reset();
        hpL.reset();
        hpR.reset();
        tiltL.reset();
        tiltR.reset();
        driveL.reset();
        driveR.reset();
        crunch.reset();
        room.reset();
        transFast = 0.0;
        transSlow = 0.0;
        limEnv = 0.0;
        for (int i = 0; i < kHaasLen; ++i)
            haasR[static_cast<std::size_t>(i)] = 0.0;
        haasIdx = 0;
        fingers = {};
        pedals = {};
        members.clear();
        spec.reset();
        telem = Telemetry{};
    }

    int chooseVoice(VoiceRole role) noexcept HBA_NONBLOCKING {
        // 1. Reuse free voice
        for (int i = 0; i < kMaxVoices; ++i) {
            if (!voices[static_cast<std::size_t>(i)].active)
                return i;
        }
        // 2. Prefer stealing the quietest voice of the same role
        int bestIdx = 0;
        double bestScore = 1.0e9;
        for (int i = 0; i < kMaxVoices; ++i) {
            const auto& v = voices[static_cast<std::size_t>(i)];
            const double sameBonus = (v.role == role) ? 0.45 : 1.0;
            const double score = v.env * v.contact.damping * sameBonus + (v.choking ? -0.5 : 0.0);
            if (score < bestScore) {
                bestScore = score;
                bestIdx = i;
            }
        }
        return bestIdx;
    }

    // The fingers of an MPE controller, a channel each, play one kit. The loop and auditions stay out of it.
    static bool sameHands(int a, int b) noexcept HBA_NONBLOCKING { return (a > 1) == (b > 1); }

    void chokeOpenHats(int channel) noexcept HBA_NONBLOCKING {
        bool chokedAny = false;
        for (auto& v : voices) {
            if (v.active && sameHands(v.channel, channel) &&
                (v.role == VoiceRole::openHat || (v.role == VoiceRole::closedHat && v.openOverride > 0.35f))) {
                v.choking = true;
                chokedAny = true;
            }
        }
        if (chokedAny)
            chokeFlash = 1.0f;
    }

    // Physical single-hand shaker continuity: when a new shaker stroke starts, smoothly reverse-damp any prior
    // shaker voice over ~18 ms so fast 16th-note grooves breathe cleanly instead of stacking overlapping noise beds!
    void dampPreviousShakers(int channel) noexcept HBA_NONBLOCKING {
        for (auto& v : voices) {
            if (v.active && sameHands(v.channel, channel) && v.role == VoiceRole::shaker)
                v.shaker.beginHandReversal();
        }
    }

    void fireVoice(VoiceRole role, int midiNote, float velocity, int channel, float openOverride, float strikeOverride,
                   bool doChoke, float pitchRatio = 1.0f, bool fromGroove = false) noexcept HBA_NONBLOCKING {
        if (doChoke)
            chokeOpenHats(channel);
        if (role == VoiceRole::shaker)
            dampPreviousShakers(channel);

        const int idx = chooseVoice(role);
        auto& v = voices[static_cast<std::size_t>(idx)];
        masterRng = masterRng * 1664525u + 1013904223u;
        const float rnd = (static_cast<float>((masterRng >> 8) & 0xffffu) / 32768.0f) - 1.0f;

        if (v.age && (v.channel > 1 || channel > 1))
            v.reset(masterRng);
        v.active = true;
        v.choking = false;
        v.fromGroove = fromGroove;
        v.role = role;
        v.midiNote = midiNote;
        v.channel = std::clamp(channel, kAudition, 16);
        v.contact = {};
        if (v.channel > 1) {
            v.contact.felt = fingers[static_cast<std::size_t>(v.channel)];
            v.contact.tune();
        }
        v.age = nextAge++;
        v.velocity = std::clamp(velocity, 0.05f, 1.0f);
        v.pitchMult = std::clamp(pitchRatio, 0.25f, 4.0f);
        v.openOverride = openOverride;
        v.strikeOverride = strikeOverride;
        v.voiceRnd = rnd;
        v.env = 1.0;
        v.attackRamp = 0.0;
        v.chokeGain = 1.0;
        v.mutedSec = 0.0;
        v.chickEnv = (role == VoiceRole::pedalChick) ? static_cast<double>(v.velocity) : 0.0;
        v.airLp = 0.0;
        v.airPrev = 0.0;
        v.chickHp = 0.0;
        v.plateDirty = true;

        // Distinct subtle stereo seating per kit voice role (scaled by panSpread)
        switch (role) {
        case VoiceRole::closedHat:
        case VoiceRole::pedalChick:
        case VoiceRole::openHat:
            v.voicePan = -0.22f + rnd * 0.08f;
            lastLane = 0;
            break;
        case VoiceRole::shaker:
            v.voicePan = 0.28f + rnd * 0.14f;
            lastLane = 1;
            break;
        case VoiceRole::cymbal:
            v.voicePan = 0.16f + rnd * 0.22f;
            lastLane = 2;
            break;
        case VoiceRole::metalPerc:
            v.voicePan = -0.34f + rnd * 0.16f;
            lastLane = 3;
            break;
        }

        const auto alloy = static_cast<PlateAlloy>(cachedParams.choice(ParamId::plateAlloy));
        const auto stickT = static_cast<StickType>(cachedParams.choice(ParamId::stickType));
        const double liveClutch = static_cast<double>(liveP(ParamId::clutchOpen));
        const double liveStrike = static_cast<double>(liveP(ParamId::plateStrike));
        const double clutchDelta = liveClutch - static_cast<double>(cachedParams[ParamId::clutchOpen]);
        const double strikeDelta = liveStrike - static_cast<double>(cachedParams[ParamId::plateStrike]);
        const double effClutch =
            (openOverride >= 0.0f) ? std::clamp(static_cast<double>(openOverride) + clutchDelta, 0.0, 1.0) : liveClutch;
        const double nominalStrike = (strikeOverride >= 0.0f)
                                         ? std::clamp(static_cast<double>(strikeOverride) + strikeDelta, 0.0, 1.0)
                                         : liveStrike;
        const double effStrike = std::clamp(nominalStrike + 0.48 * v.contact.felt.slide, 0.0, 1.0);
        const double effHard = std::clamp(static_cast<double>(liveP(ParamId::stickHardness)) +
                                              static_cast<double>(liveP(ParamId::velToBright)) *
                                                  (static_cast<double>(v.velocity) - 0.5) * 0.5,
                                          0.0, 1.0);

        lastStrikePos = static_cast<float>(effStrike);
        lastClutchGap = static_cast<float>(effClutch);

        // Excite physical plate, stick, and shaker engines cleanly tailored to the triggered role!
        if (role != VoiceRole::shaker) {
            v.stick.strike(stickT, v.velocity, effHard);
            const double plateVel = (role == VoiceRole::cymbal)
                                        ? std::min(1.0, v.velocity * 1.10)
                                        : (role == VoiceRole::pedalChick ? v.velocity * 0.60 : v.velocity);
            v.plate.strike(alloy, effStrike, plateVel, effHard, effClutch, stickT == StickType::brushWire);
        } else {
            v.stick.reset(v.rng ^ 0x4444u);
        }
        const float liveShkLvl = liveP(ParamId::shakerLevel);
        // In 4-lane Top-Loops, only the dedicated SHK lane triggers the shaker so hats & rides stay crisp and
        // un-smeared!
        if (role == VoiceRole::shaker || (!fromGroove && role != VoiceRole::cymbal && liveShkLvl > 0.02f)) {
            const double shkVel = (role == VoiceRole::shaker) ? v.velocity : (v.velocity * 0.78);
            v.shaker.trigger(shkVel, static_cast<double>(liveP(ParamId::shakerDecay)),
                             static_cast<double>(liveP(ParamId::shakerFlick)));
        } else {
            v.shaker.silence();
        }
    }

    void dispatchMidiNote(int midiNote, float velocity, int channel) noexcept HBA_NONBLOCKING {
        const auto mapMode = static_cast<MidiMapMode>(cachedParams.choice(ParamId::midiMap));
        if (mapMode == MidiMapMode::singleKit) {
            const float c = cachedParams[ParamId::clutchOpen];
            fireVoice(c >= 0.42f ? VoiceRole::openHat : VoiceRole::closedHat, midiNote, velocity, channel, -1.0f, -1.0f,
                      c < 0.42f, 1.0f);
            return;
        }
        if (mapMode == MidiMapMode::chromatic) {
            const float ratio = std::exp2(static_cast<float>(midiNote - 60) / 12.0f);
            const float c = cachedParams[ParamId::clutchOpen];
            fireVoice(c >= 0.42f ? VoiceRole::openHat : VoiceRole::closedHat, midiNote, velocity, channel, -1.0f, -1.0f,
                      c < 0.42f, ratio);
            return;
        }

        // Standard GM / Ableton Live Drum Rack top-kit mapping!
        switch (midiNote) {
        case 42: // F#1 Closed Hat
        case 60: // C3 Closed Hat
            fireVoice(VoiceRole::closedHat, midiNote, velocity, channel,
                      std::min(0.24f, cachedParams[ParamId::clutchOpen] * 0.45f), -1.0f, true, 1.0f);
            break;
        case 44: // G#1 Pedal Chick
        case 62: // D3 Pedal Chick
            fireVoice(VoiceRole::pedalChick, midiNote, velocity, channel, 0.06f, 0.72f, true, 1.0f);
            break;
        case 46: // A#1 Open Hat
        case 64: // E3 Open Hat
            fireVoice(VoiceRole::openHat, midiNote, velocity, channel,
                      std::max(0.76f, cachedParams[ParamId::clutchOpen]), 0.68f, false, 1.0f);
            break;
        case 49: // C#2 Crash 1
        case 57: // A2 Crash 2
        case 65: // F3 Crash
            fireVoice(VoiceRole::cymbal, midiNote, velocity, channel, 0.96f, 0.88f, false,
                      midiNote == 57 ? 1.14f : 1.0f);
            break;
        case 51: // D#2 Ride Bow
        case 59: // B2 Ride 2
        case 67: // G3 Ride
            fireVoice(VoiceRole::cymbal, midiNote, velocity, channel, 0.86f, 0.48f, false, 1.06f);
            break;
        case 53: // F2 Ride Bell
        case 68: // G#3 Ride Bell
            fireVoice(VoiceRole::cymbal, midiNote, velocity, channel, 0.88f, 0.08f, false, 1.24f);
            break;
        case 55: // G2 Splash
            fireVoice(VoiceRole::cymbal, midiNote, velocity, channel, 0.72f, 0.78f, false, 1.48f);
            break;
        case 54: // F#2 Tambourine
        case 69: // A3 Cabasa
        case 70: // A#3 Maracas / Shaker
        case 58: // A#2 Shaker alt
            fireVoice(VoiceRole::shaker, midiNote, velocity, channel, 0.35f, 0.50f, false, 1.0f);
            break;
        case 56: // G#2 Cowbell / Industrial Metal
        case 61: // C#3 Metal Perc
        case 63: // D#3 Metal Tick
        case 66: // F#3 Metal Clank
            fireVoice(VoiceRole::metalPerc, midiNote, velocity, channel, 0.28f, 0.26f, false,
                      std::exp2(static_cast<float>(midiNote - 61) / 12.0f));
            break;
        default: {
            // Other keys play chromatically around C4 (60) so melodies & tuned metal work effortlessly!
            const float ratio = std::exp2(static_cast<float>(midiNote - 60) / 12.0f);
            const float c = cachedParams[ParamId::clutchOpen];
            fireVoice(c >= 0.42f ? VoiceRole::openHat : VoiceRole::closedHat, midiNote, velocity, channel, -1.0f, -1.0f,
                      c < 0.42f, ratio);
            break;
        }
        }
    }

    void dispatchGrooveTrigger(const dsp::GrooveTrigger& t) noexcept HBA_NONBLOCKING {
        if (t.lane == 0) {
            const VoiceRole role = (t.open >= kGrooveOpenHat) ? VoiceRole::openHat : VoiceRole::closedHat;
            fireVoice(role, role == VoiceRole::openHat ? 46 : 42, t.vel, 1, t.open, 0.45f + 0.42f * t.open, t.chokeOpen,
                      1.0f, true);
        } else if (t.lane == 1) {
            fireVoice(VoiceRole::shaker, 70, t.vel, 1, t.open, 0.50f, false, 0.92f + 0.24f * t.open, true);
        } else if (t.lane == 2) {
            fireVoice(VoiceRole::cymbal, 51, t.vel, 1, std::max(0.62f, t.open), 0.16f + 0.72f * t.open, false, 1.0f,
                      true);
        } else {
            fireVoice(VoiceRole::metalPerc, 56, t.vel, 1, t.open * 0.65f, 0.22f + 0.40f * t.open, false,
                      0.82f + 0.42f * t.open, true);
        }
    }
};

Engine::Engine() : impl_(std::make_unique<Impl>()) {}
Engine::~Engine() = default;

void Engine::prepare(double sampleRate, int maxBlockSize) { impl_->prepare(sampleRate, maxBlockSize); }
void Engine::reset() noexcept HBA_NONBLOCKING { impl_->reset(); }
void Engine::syncParams(const Params& params) noexcept HBA_NONBLOCKING {
    impl_->cachedParams = params;
    impl_->refreshStaticSums();
}
void Engine::setModWheel(float position) noexcept HBA_NONBLOCKING {
    impl_->modSources[static_cast<std::size_t>(ModSource::wheel)] = std::clamp(position, 0.0f, 1.0f);
    impl_->refreshStaticSums();
}
void Engine::setModRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING {
    impl_->routes = routes;
    impl_->refreshStaticSums();
}
void Engine::setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { impl_->curves = curves; }
void Engine::setGroove(const GroovePattern& groove) noexcept HBA_NONBLOCKING { impl_->groove = groove; }
void Engine::setOversamplingOverride(int factor) noexcept HBA_NONBLOCKING { impl_->osOverride = factor; }

void Engine::noteOn(int midiNote, float velocity, int channel) noexcept HBA_NONBLOCKING {
    if (impl_->heldKeys.empty() && impl_->members.top().note < 0) {
        impl_->modClock.notePpq = 0.0;
        impl_->modClock.noteSec = 0.0;
        impl_->modClock.releasePpq = -1.0;
        impl_->modClock.seed += 1u;
        impl_->lanesHeld = true;
    }
    if (channel > 1 && channel <= 16) {
        impl_->members.push(midiNote, channel, velocity);
        impl_->dispatchMidiNote(midiNote, velocity, channel);
    } else {
        impl_->heldKeys.press(midiNote, 1);
        if (impl_->cachedParams.choice(ParamId::grooveMode) == static_cast<int>(GrooveMode::off))
            impl_->dispatchMidiNote(midiNote, velocity, 1);
    }
}

void Engine::noteOff(int midiNote, int channel, float lift) noexcept HBA_NONBLOCKING {
    if (channel > 1) {
        if (!impl_->members.release(midiNote, channel))
            return;
        for (auto& v : impl_->voices) {
            if (!v.active || v.channel != channel || v.midiNote != midiNote || !v.contact.down)
                continue;
            v.contact.down = false;
            v.contact.deferred = impl_->pedals.holds(channel);
            v.contact.lift = std::clamp(static_cast<double>(lift), 0.0, 1.0);
        }
    } else {
        impl_->heldKeys.release(midiNote, 1);
    }
    impl_->releaseLanesIfIdle();
}

void Engine::allNotesOff(int member) noexcept HBA_NONBLOCKING {
    if (!member) {
        impl_->heldKeys.clear();
        if (!impl_->touchActive)
            impl_->grooveSeq.reset();
    }
    impl_->members.clearMidi(member);
    for (auto& v : impl_->voices) {
        // Touch Play's own hits, and the loop while it holds it, are the editor's.
        const bool audition = v.channel == kAudition || (v.fromGroove && impl_->touchActive);
        if (member ? v.channel == member : !audition) {
            v.choking = true;
            v.contact.down = false;
            if (v.channel > 1) {
                v.contact.deferred = false;
                v.contact.lift = 1.0;
            }
        }
    }
    impl_->releaseLanesIfIdle();
}

void Engine::setSustain(bool down, int member) noexcept HBA_NONBLOCKING {
    if (!impl_->pedals.set(down, member))
        return;
    for (auto& v : impl_->voices)
        if (v.contact.deferred && !impl_->pedals.holds(v.channel))
            v.contact.deferred = false;
}

void Engine::resetControllers(int member) noexcept HBA_NONBLOCKING {
    if (member < 0 || member > 16)
        return;
    impl_->fingers[static_cast<std::size_t>(member ? member : 1)] = {};
    setSustain(false, member);
    for (auto& v : impl_->voices)
        if (v.channel == member)
            v.contact.keyPressure = 0.0;
}

void Engine::setChannelPitchBend(int channel, float semitones) noexcept HBA_NONBLOCKING {
    if (channel > 1 && channel <= 16)
        impl_->fingers[static_cast<std::size_t>(channel)].bend = std::clamp(semitones, -48.f, 48.f);
}
void Engine::setChannelPressure(int channel, float pressure) noexcept HBA_NONBLOCKING {
    if (channel > 1 && channel <= 16)
        impl_->fingers[static_cast<std::size_t>(channel)].pressure = std::clamp(pressure, 0.f, 1.f);
}
void Engine::setNotePressure(int channel, int midiNote, float pressure) noexcept HBA_NONBLOCKING {
    for (auto& v : impl_->voices)
        if (v.active && v.contact.down && v.channel == channel && v.midiNote == midiNote)
            v.contact.keyPressure = std::clamp(pressure, 0.f, 1.f);
}
void Engine::setChannelSlide(int channel, float slide) noexcept HBA_NONBLOCKING {
    if (channel > 0 && channel <= 16)
        impl_->fingers[static_cast<std::size_t>(channel)].slide = std::clamp(slide, -1.f, 1.f);
}
void Engine::setChannelFoot(int channel, float open) noexcept HBA_NONBLOCKING {
    if (channel > 1 && channel <= 16)
        impl_->fingers[static_cast<std::size_t>(channel)].foot = std::clamp(open, 0.f, 1.f);
}

void Engine::triggerHit(int lane, float velocity, float openOverride) noexcept HBA_NONBLOCKING {
    const int l = std::clamp(lane, 0, kGrooveLanes - 1);
    if (l == 0) {
        const float op = (openOverride >= 0.0f) ? openOverride : impl_->cachedParams[ParamId::clutchOpen];
        const bool isCymbalPreset = (op >= 0.85f && impl_->cachedParams[ParamId::plateLevel] >= 0.82f &&
                                     impl_->cachedParams[ParamId::metalLevel] < 0.65f);
        if (isCymbalPreset) {
            impl_->fireVoice(VoiceRole::cymbal, 51, velocity, 1, openOverride, -1.0f, false, 1.0f);
        } else {
            const VoiceRole role = (op >= 0.42f) ? VoiceRole::openHat : VoiceRole::closedHat;
            impl_->fireVoice(role, role == VoiceRole::openHat ? 46 : 42, velocity, 1, openOverride, -1.0f,
                             role == VoiceRole::closedHat, 1.0f);
        }
    } else if (l == 1) {
        impl_->fireVoice(VoiceRole::shaker, 70, velocity, 1, openOverride, -1.0f, false, 1.0f);
    } else if (l == 2) {
        impl_->fireVoice(VoiceRole::cymbal, 51, velocity, 1, std::max(0.80f, openOverride), -1.0f, false, 1.0f);
    } else {
        impl_->fireVoice(VoiceRole::metalPerc, 56, velocity, 1, openOverride, -1.0f, false, 1.0f);
    }
}

void Engine::triggerPedalChick(float velocity) noexcept HBA_NONBLOCKING {
    impl_->fireVoice(VoiceRole::pedalChick, 44, velocity, 1, 0.06f, 0.72f, true, 1.0f);
}

void Engine::setTouchPlayState(bool active, float strikePos, float clutchOpen) noexcept HBA_NONBLOCKING {
    const bool wasActive = impl_->touchActive;
    impl_->touchActive = active;
    impl_->touchStrike = std::clamp(strikePos, 0.0f, 1.0f);
    impl_->touchClutch = std::clamp(clutchOpen, 0.0f, 1.0f);
    if (active && !wasActive) {
        const VoiceRole role = (impl_->touchClutch >= 0.42f) ? VoiceRole::openHat : VoiceRole::closedHat;
        impl_->fireVoice(role, role == VoiceRole::openHat ? 46 : 42, 0.88f, kAudition, impl_->touchClutch,
                         impl_->touchStrike, role == VoiceRole::closedHat, 1.0f);
        impl_->touchRetrigTimer = 0.14;
    }
    impl_->releaseLanesIfIdle();
}

void Engine::process(const Params& params, const Transport& transport, const Expression& expr, float* outL, float* outR,
                     int numSamples) noexcept HBA_NONBLOCKING {
    hba::dsp::ScopedFlushDenormals noDenormals;
    if (numSamples <= 0 || !outL || !outR)
        return;

    auto& d = *impl_;
    d.cachedParams = params;

    const double sr = d.sampleRate;
    const double invSr = 1.0 / sr;
    const double noiseScale = hba::dsp::noiseRateScale(sr);
    // The pedal chick's noise is its own one-sample difference at 48 kHz: this pole keeps that high-pass where it is.
    const double chickPole = (sr - 48000.0) / (sr + 48000.0);
    const double safeBpm = std::clamp(transport.bpm, kMinBpm, kMaxBpm);
    const double ppqPerSample = (safeBpm / 60.0) * invSr;

    const int qIdx = params.choice(ParamId::quality);
    const int osFactor = (d.osOverride == 1 || d.osOverride == 2 || d.osOverride == 4)
                             ? d.osOverride
                             : kQualityFactors[static_cast<std::size_t>(std::clamp(qIdx, 0, 2))];
    const double osSr = sr * static_cast<double>(osFactor);

    // Update Touch Play repeating audition while dragging/holding the 3D cymbal disc (when not driving a groove loop)
    const auto gModeEarly = static_cast<GrooveMode>(params.choice(ParamId::grooveMode));
    if (d.touchActive && gModeEarly == GrooveMode::off) {
        d.touchRetrigTimer -= static_cast<double>(numSamples) * invSr;
        if (d.touchRetrigTimer <= 0.0) {
            const VoiceRole role = (d.touchClutch >= 0.42f) ? VoiceRole::openHat : VoiceRole::closedHat;
            d.fireVoice(role, role == VoiceRole::openHat ? 46 : 42, 0.78f, kAudition, d.touchClutch, d.touchStrike,
                        role == VoiceRole::closedHat, 1.0f);
            d.touchRetrigTimer = 0.16 + 0.22 * static_cast<double>(d.touchClutch);
        }
    }

    // Advance 4 shared Motion curve modulators once per block
    const double blockPpq = static_cast<double>(numSamples) * ppqPerSample;
    const double blockSec = static_cast<double>(numSamples) * invSr;
    if (transport.playing)
        d.modClock.hostPpq = transport.ppq;
    else
        d.modClock.hostPpq += blockPpq;
    d.modClock.freeSec += blockSec;
    d.modClock.notePpq += blockPpq;
    d.modClock.noteSec += blockSec;

    // Populate live matrix sources
    float maxEnv = 0.0f;
    float maxShimmer = 0.0f;
    float maxShaker = 0.0f;
    float maxVel = 0.0f;
    float lastKey = 0.0f;
    float lastRnd = 0.0f;
    std::uint64_t newestAge = 0;
    for (const auto& v : d.voices) {
        if (!v.active)
            continue;
        maxEnv = std::max(maxEnv, static_cast<float>(v.env));
        maxShimmer = std::max(maxShimmer, static_cast<float>(v.plate.shimmerLp * 3.5));
        maxShaker = std::max(maxShaker, static_cast<float>(v.shaker.activitySmooth));
        if (v.age >= newestAge) {
            newestAge = v.age;
            maxVel = v.velocity;
            lastKey = std::clamp(static_cast<float>(v.midiNote - 60) / 36.0f, -1.0f, 1.0f);
            lastRnd = v.voiceRnd;
        }
    }
    const float liveClutch = (expr.footPedal >= 0.0f) ? std::clamp(expr.footPedal, 0.0f, 1.0f) : d.lastClutchGap;
    d.modSources[static_cast<std::size_t>(ModSource::clutch)] = liveClutch;
    d.modSources[static_cast<std::size_t>(ModSource::plateEnv)] = std::clamp(maxShimmer, 0.0f, 1.0f);
    d.modSources[static_cast<std::size_t>(ModSource::shaker)] = std::clamp(maxShaker, 0.0f, 1.0f);
    d.modSources[static_cast<std::size_t>(ModSource::hitEnv)] = std::clamp(maxEnv, 0.0f, 1.0f);
    d.modSources[static_cast<std::size_t>(ModSource::key)] = lastKey;
    d.modSources[static_cast<std::size_t>(ModSource::vel)] = maxVel;
    d.modSources[static_cast<std::size_t>(ModSource::bend)] = std::clamp(expr.pitchBend, -1.0f, 1.0f);
    d.modSources[static_cast<std::size_t>(ModSource::wheel)] = std::clamp(expr.modWheel, 0.0f, 1.0f);
    d.modSources[static_cast<std::size_t>(ModSource::slide)] = d.fingers[1].slide;
    d.modSources[static_cast<std::size_t>(ModSource::pressure)] = std::clamp(expr.aftertouch, 0.0f, 1.0f);
    d.modSources[static_cast<std::size_t>(ModSource::voiceRnd)] = lastRnd;
    for (int m = 0; m < kMacroCount; ++m)
        d.modSources[static_cast<std::size_t>(macroSource(m))] = params[macroParam(m)];

    double liveMotion = params[ParamId::motion];
    const auto liveMods = hba::core::runModulators<MotionTraits>(params, d.routes, d.curves, d.modClock, d.modSources,
                                                                 liveMotion, &d.modPlayback);
    const auto sums = Matrix::sums(d.routes, d.modSources);
    d.lastSums = sums;

    auto M = [&](ParamId id) noexcept HBA_NONBLOCKING -> double {
        return static_cast<double>(Matrix::moved(params, sums, id));
    };

    // Resolve modulated parameters for this block
    const auto metalBank = static_cast<MetalBank>(params.choice(ParamId::metalBank));
    const auto metalLogic = static_cast<MetalLogic>(params.choice(ParamId::metalLogic));
    const double kitTuneMult = std::exp2(
        (M(ParamId::pitchTune) +
         static_cast<double>(expr.pitchBend) *
             static_cast<double>(kBendSemitones[static_cast<std::size_t>(params.choice(ParamId::bendRange))])) /
        12.0);
    const double metalBaseHz = M(ParamId::metalFreq) * kitTuneMult;
    const double metalSpread = M(ParamId::metalSpread);
    const double metalDetune = M(ParamId::metalDetune);
    const double metalBpFreq = std::clamp(M(ParamId::metalBpFreq), 400.0, std::min(18000.0, sr * 0.43));
    const double metalBpQ = M(ParamId::metalBpQ);
    const double metalLevel = M(ParamId::metalLevel);

    const auto plateAlloy = static_cast<PlateAlloy>(params.choice(ParamId::plateAlloy));
    const double platePitchHz = M(ParamId::platePitch) * kitTuneMult;
    const double plateStretch = M(ParamId::plateStretch);
    const double plateShimmer = M(ParamId::plateShimmer);
    const double plateRivets = M(ParamId::plateRivets);
    const double plateDecayMs = M(ParamId::plateDecay);
    const double baseClutch =
        (expr.footPedal >= 0.0f) ? std::clamp(static_cast<double>(expr.footPedal), 0.0, 1.0) : M(ParamId::clutchOpen);
    const double plateLevel = M(ParamId::plateLevel);

    const auto shakerModel = static_cast<ShakerModel>(params.choice(ParamId::shakerModel));
    const double shakerDensity = M(ParamId::shakerDensity);
    const double shakerToneHz =
        std::clamp(M(ParamId::shakerTone) * std::pow(kitTuneMult, 0.65), 800.0, std::min(17000.0, sr * 0.42));
    const double shakerRes = M(ParamId::shakerRes);
    const double shakerDecayMs = M(ParamId::shakerDecay);
    const double shakerLevel = M(ParamId::shakerLevel);

    const auto stickType = static_cast<StickType>(params.choice(ParamId::stickType));
    const double stickLevel = M(ParamId::stickLevel);
    const double stickHard = M(ParamId::stickHardness);
    const double airLevel = M(ParamId::airLevel);
    const double airColor = M(ParamId::airColor);
    const double hpCutoff = std::clamp(M(ParamId::hpCutoff), 60.0, std::min(14000.0, sr * 0.43));
    const double hpRes = M(ParamId::hpRes);
    const double toneTilt = M(ParamId::toneTilt);

    const double closedDecayMs = M(ParamId::closedDecay);
    const double openDecayMs = M(ParamId::openDecay);
    const double attackMs = M(ParamId::attackMs);
    const double chokeMs = M(ParamId::chokeMs);
    const double velToOpen = M(ParamId::velToOpen);
    const double velToBright = M(ParamId::velToBright);

    const double driveAmt = M(ParamId::drive);
    const double crunchAmt = M(ParamId::crunch);
    const double transPunch = M(ParamId::transPunch);
    const double roomMix = M(ParamId::roomMix);
    const double roomSize = M(ParamId::roomSize);
    const double stereoWidth = M(ParamId::stereoWidth);
    const double panSpread = M(ParamId::panSpread);
    const double outLinear = std::pow(10.0, M(ParamId::outputGain) / 20.0);
    const bool limitOn = params.on(ParamId::limit);
    const double ceilLin = std::pow(10.0, static_cast<double>(params[ParamId::ceiling]) / 20.0);

    const auto gMode = static_cast<GrooveMode>(params.choice(ParamId::grooveMode));
    const int gRate = params.choice(ParamId::grooveRate);
    const double gSwing = M(ParamId::grooveSwing);
    const double gHuman = M(ParamId::grooveHuman);
    const std::array<int, kGrooveLanes> gLens{
        static_cast<int>(std::lround(params[ParamId::grooveHatLen])),
        static_cast<int>(std::lround(params[ParamId::grooveShkLen])),
        static_cast<int>(std::lround(params[ParamId::grooveCymLen])),
        static_cast<int>(std::lround(params[ParamId::grooveMetLen])),
    };
    const bool gChoke = params.on(ParamId::grooveChoke);
    const bool shouldRunGroove =
        (gMode == GrooveMode::latchLoop) ||
        (gMode == GrooveMode::topLoop && (!d.heldKeys.empty() || d.touchActive || transport.playing));

    const double follow = 1.0 - std::exp(-invSr / 0.003);
    const double colourPole = 1.0 - std::exp(-law::kTwoPi * 3600.0 * invSr);
    const double chickDecay = std::exp(-invSr / 0.011);
    const double airCut = std::clamp(4500.0 * std::exp2(airColor * 1.7), 900.0, sr * 0.42);
    const double airG = 1.0 - std::exp(-law::kTwoPi * airCut * invSr);
    const double attackStep = invSr / std::max(0.00015, attackMs * 0.001);
    const double chokeDecayCoeff = std::exp(-invSr / std::max(0.002, chokeMs * 0.001));
    const double transFastA = 1.0 - std::exp(-invSr / 0.0018);
    const double transSlowA = 1.0 - std::exp(-invSr / 0.032);
    const double limAtkA = 1.0 - std::exp(-invSr / 0.00018);
    const double limRelA = 1.0 - std::exp(-invSr / 0.048);
    const int haasDelay = std::clamp(static_cast<int>(std::lround(0.00045 * sr * std::max(0.0, stereoWidth - 1.0))), 0,
                                     Impl::kHaasLen - 2);

    float blockPeakL = 0.0f;
    float blockPeakR = 0.0f;
    float blockShimmer = 0.0f;
    float blockRivet = 0.0f;
    float blockShaker = 0.0f;

    for (auto& v : d.voices)
        v.plateDirty = true;

    std::array<float, 4> osBufL{};
    std::array<float, 4> osBufR{};

    d.grooveSeq.loopStart = transport.loopStart;
    d.grooveSeq.loopEnd = transport.loopEnd;
    for (int n = 0; n < numSamples; ++n) {
        const double samplePpq = transport.ppqAfter(static_cast<double>(n) * ppqPerSample);
        d.grooveSeq.tickSample(
            sr, safeBpm, samplePpq, transport.playing, shouldRunGroove, d.groove, gRate, gSwing, gHuman, gLens, gChoke,
            [&](const dsp::GrooveTrigger& t) noexcept HBA_NONBLOCKING { d.dispatchGrooveTrigger(t); });

        double mixL = 0.0;
        double mixR = 0.0;

        for (auto& v : d.voices) {
            if (!v.active)
                continue;

            const double clutchDelta = baseClutch - static_cast<double>(params[ParamId::clutchOpen]);
            auto& hand = v.contact;
            const auto& target = d.fingers[static_cast<std::size_t>(v.channel)];
            if (v.channel > 1 && hand.advance(target, follow, invSr))
                v.plateDirty = true;
            double effClutch =
                std::clamp((v.openOverride >= 0.0f ? (static_cast<double>(v.openOverride) + clutchDelta) : baseClutch) +
                               velToOpen * (static_cast<double>(v.velocity) - 0.5) * 0.35,
                           0.0, 1.0);
            if (v.channel > 1 && (v.role == VoiceRole::closedHat || v.role == VoiceRole::openHat)) {
                if (hand.felt.foot < 0.0)
                    hand.felt.foot = effClutch;
                if (hand.down)
                    hand.felt.foot += follow * ((target.foot >= 0.0 ? target.foot : effClutch) - hand.felt.foot);
                effClutch = hand.felt.foot;
            }
            const double velBright = 1.0 + velToBright * (static_cast<double>(v.velocity) - 0.5) * 0.65;

            // Role-dependent decay time & clean acoustic lane separation!
            double decayMs =
                closedDecayMs +
                (openDecayMs - closedDecayMs) *
                    v.openness([](double at) noexcept HBA_NONBLOCKING { return std::pow(at, 1.35); }, effClutch);
            double wMetal = metalLevel;
            double wPlate = plateLevel;
            double wShaker = v.fromGroove ? 0.0 : shakerLevel;
            double wStick = stickLevel;
            double wAir = airLevel;

            if (v.role == VoiceRole::pedalChick) {
                decayMs = std::min(decayMs, 45.0);
                wMetal *= 0.72;
                wPlate *= 0.58;
                wAir = std::max(wAir, 0.45);
                wStick *= 0.30;
                wShaker = 0.0;
            } else if (v.role == VoiceRole::shaker) {
                decayMs = std::max(decayMs, shakerDecayMs * 1.85);
                wMetal = 0.0;
                wPlate = 0.0;
                wShaker = v.fromGroove ? ((shakerLevel > 0.005) ? (0.10 + 0.76 * shakerLevel) : 0.0)
                                       : std::max(0.76, shakerLevel * 1.10);
                wStick = 0.0;
                wAir = 0.0;
            } else if (v.role == VoiceRole::cymbal) {
                decayMs = std::max(openDecayMs, plateDecayMs);
                wPlate = v.fromGroove ? ((plateLevel > 0.005) ? (0.18 + 0.92 * plateLevel) : 0.0)
                                      : std::max(0.76, plateLevel * 1.05);
                wMetal *= 0.14;
                wShaker = 0.0;
                wStick *= 0.88;
                wAir *= 0.16;
            } else if (v.role == VoiceRole::metalPerc) {
                decayMs = std::clamp(closedDecayMs * 1.45, 28.0, 300.0);
                wMetal = v.fromGroove ? ((metalLevel > 0.005) ? (0.18 + 0.92 * metalLevel) : 0.0)
                                      : std::max(0.72, metalLevel * 1.05);
                wPlate *= 0.36;
                wShaker = 0.0;
                wStick = std::max(0.42, wStick * 0.92);
                wAir *= 0.25;
            }

            // Advance smooth onset ramp, amplitude decay & physical hi-hat choke!
            v.attackRamp = std::min(1.0, v.attackRamp + attackStep);
            const double envDecay = v.bodyDecay(-invSr / std::max(0.005, decayMs * 0.00042));
            v.env *= envDecay;
            if (v.choking)
                v.chokeGain *= chokeDecayCoeff;
            v.chickEnv *= chickDecay;

            const double amp = v.attackRamp * v.env * v.chokeGain * static_cast<double>(v.velocity);
            bool ended = hand.damping < 1.e-6;
            if (v.env * v.chokeGain < 1.0e-5) {
                const bool plateRings = v.plate.shimmerLp >= 1.0e-4 || v.plate.tankEnergy >= 1.0e-5;
                const bool shakerRings = v.shaker.isActive();
                // A layer at zero level stands still and would hold the voice for good. The wait keeps one that a
                // route is gating.
                v.mutedSec =
                    ((plateRings && wPlate > 0.002) || (shakerRings && wShaker > 0.002)) ? 0.0 : v.mutedSec + invSr;
                ended = ended || v.mutedSec > ((plateRings || shakerRings) ? 0.25 : 0.0);
            }
            if (ended) {
                v.active = false;
                continue;
            }

            // 1. Stick tip transient (base rate)
            const double stickSig = v.stick.tick(sr, stickType, std::clamp(stickHard * velBright, 0.0, 1.0));

            // 2. Sculpted high-frequency Air / Sizzle + Pedal Chick air-cushion puff
            const double white = v.nextWhite() * noiseScale;
            v.airLp += airG * (white - v.airLp);
            const double airShaped =
                (airColor >= 0.0) ? (white - v.airLp * (0.82 - 0.35 * airColor)) : (v.airLp * 1.35);
            v.chickHp = (1.0 + chickPole) * (white - v.airPrev) + chickPole * v.chickHp;
            const double chickPuff = (v.chickEnv > 1.0e-4) ? (v.chickHp * v.chickEnv * 0.85) : 0.0;
            v.airPrev = white;

            // 3. Oversampled 6-Oscillator Schmitt-Trigger Metallic Matrix (1x / 2x / 4x!)
            double metL = 0.0;
            double metR = 0.0;
            v.metalSounds = wMetal > 0.002;
            if (v.metalSounds) {
                const double vMetalHz = metalBaseHz * static_cast<double>(v.pitchMult) * hand.tuning;
                const double vBpHz = std::clamp(metalBpFreq * velBright * hand.bright * (0.78 + 0.32 * effClutch),
                                                400.0, std::min(18000.0, sr * 0.43));
                v.metalHz = vMetalHz;
                v.metalBandHz = vBpHz;
                if (osFactor == 1) {
                    const auto mOut = v.metal.tick(sr, metalBank, metalLogic, vMetalHz, metalSpread, metalDetune, vBpHz,
                                                   metalBpQ, panSpread);
                    metL = mOut.l;
                    metR = mOut.r;
                } else {
                    for (int k = 0; k < osFactor; ++k) {
                        const auto mOut = v.metal.tick(osSr, metalBank, metalLogic, vMetalHz, metalSpread, metalDetune,
                                                       vBpHz, metalBpQ, panSpread);
                        osBufL[static_cast<std::size_t>(k)] = static_cast<float>(mOut.l);
                        osBufR[static_cast<std::size_t>(k)] = static_cast<float>(mOut.r);
                    }
                    auto& down = v.decimation;
                    if (osFactor == 2) {
                        metL = static_cast<double>(down.dec2L.process(osBufL.data()));
                        metR = static_cast<double>(down.dec2R.process(osBufR.data()));
                    } else {
                        metL = static_cast<double>(down.dec4L.process(osBufL.data()));
                        metR = static_cast<double>(down.dec4R.process(osBufR.data()));
                    }
                }
            }

            // 4. Hand-Hammered Cast-Bronze Cymbal Plate (6 Stereo Chaotic Cross-FM Pairs + 16 Bronze Body Bands)
            double pltL = 0.0;
            double pltR = 0.0;
            v.plateSounds = wPlate > 0.002;
            if (v.plateSounds) {
                if (v.plateDirty) {
                    v.plate.prepareBlock(sr, plateAlloy, platePitchHz * static_cast<double>(v.pitchMult) * hand.tuning,
                                         plateStretch, plateDecayMs, effClutch, plateShimmer, v.chokeGain, panSpread);
                    v.plateDirty = false;
                }
                const auto pOut = v.plate.tick(plateRivets, v.chokeGain, stickSig * 0.45, panSpread);
                pltL = pOut.l;
                pltR = pOut.r;
                blockShimmer = std::max(blockShimmer, static_cast<float>(pOut.shimmer));
                blockRivet = std::max(blockRivet, static_cast<float>(pOut.rivet));
            }

            // 5. Stochastic PhISEM Granular Shaker Engine
            double shkL = 0.0;
            double shkR = 0.0;
            if (wShaker > 0.002) {
                const auto sOut = v.shaker.tick(
                    sr, shakerModel, std::clamp(shakerDensity + 0.32 * hand.felt.slide, 0.0, 1.0),
                    shakerToneHz * velBright * hand.bright * hand.tuning, shakerRes, shakerDecayMs, panSpread);
                shkL = sOut.l;
                shkR = sOut.r;
                blockShaker = std::max(blockShaker, static_cast<float>(sOut.activity));
            }

            // Sum voice layers with natural studio headroom & stereo seating
            double vL = metL * wMetal * amp + pltL * wPlate * v.attackRamp + shkL * wShaker * v.chokeGain +
                        stickSig * wStick * 0.52 * static_cast<double>(v.velocity) +
                        (airShaped * wAir * 0.36 * amp + chickPuff * 0.72);
            double vR = metR * wMetal * amp + pltR * wPlate * v.attackRamp + shkR * wShaker * v.chokeGain +
                        stickSig * wStick * 0.52 * static_cast<double>(v.velocity) +
                        (airShaped * wAir * 0.36 * amp + chickPuff * 0.72);

            if (v.channel > 1) {
                // Sliding across an already vibrating plate changes the balance of its upper modes.
                hand.lowL += colourPole * (vL - hand.lowL);
                hand.lowR += colourPole * (vR - hand.lowR);
                const double colour = 0.76 * hand.felt.slide;
                vL = (vL + colour * (vL - 1.45 * hand.lowL)) * hand.damping;
                vR = (vR + colour * (vR - 1.45 * hand.lowR)) * hand.damping;
            }
            const double pan = std::clamp(static_cast<double>(v.voicePan) * panSpread, -0.75, 0.75);
            mixL += vL * (1.0 - pan * 0.5);
            mixR += vR * (1.0 + pan * 0.5);
        }

        // Studio bus headroom trim so 4 simultaneous top-loop lanes enter Tone/Drive/Crunch cleanly without overload!
        mixL *= 0.46;
        mixR *= 0.46;

        // Master Tone Bus: Exact TPT SVF High-Pass + 2.2 kHz Pivot Shelving Tilt EQ
        double yL = d.tiltL.tick(d.hpL.tick(mixL, hpCutoff, hpRes, sr), toneTilt, sr);
        double yR = d.tiltR.tick(d.hpR.tick(mixR, hpCutoff, hpRes, sr), toneTilt, sr);

        // Fast dual-envelope Transient Shaper (crisp stick snap vs silky brushed softness!)
        if (std::abs(transPunch) > 1.0e-4) {
            const double envIn = std::max(std::abs(yL), std::abs(yR));
            d.transFast += transFastA * (envIn - d.transFast);
            d.transSlow += transSlowA * (envIn - d.transSlow);
            const double delta = std::clamp((d.transFast - d.transSlow) * 4.5, 0.0, 1.0);
            const double tGain = std::clamp(1.0 + transPunch * 0.85 * delta, 0.35, 2.0);
            yL *= tGain;
            yR *= tGain;
        }

        // ADAA1 Console Drive & Vintage 12-Bit Filtered DAC Crunch
        yL = d.driveL.tick(yL, driveAmt);
        yR = d.driveR.tick(yR, driveAmt);
        d.crunch.process(yL, yR, crunchAmt, sr);

        // Studio Overhead Drum Room (with 2-stage diffusion, 180 Hz HPF & 0% idle sleep!)
        d.room.process(yL, yR, roomMix, roomSize, sr);

        // Micro-Haas & M/S Stereo Width
        d.haasR[static_cast<std::size_t>(d.haasIdx)] = yR;
        if (haasDelay > 0) {
            int rIdx = d.haasIdx - haasDelay;
            if (rIdx < 0)
                rIdx += Impl::kHaasLen;
            yR = yR * 0.65 + d.haasR[static_cast<std::size_t>(rIdx)] * 0.35;
        }
        d.haasIdx = (d.haasIdx + 1) & (Impl::kHaasLen - 1);

        const double mid = 0.5 * (yL + yR);
        const double side = 0.5 * (yL - yR) * stereoWidth;
        yL = (mid + side) * outLinear * 1.42;
        yR = (mid - side) * outLinear * 1.42;

        // Transparent stereo-linked envelope peak limiter (zero high-frequency memoryless waveshaper IMD!)
        if (limitOn) {
            const double pk = std::max(std::abs(yL), std::abs(yR));
            d.limEnv += (pk > d.limEnv ? limAtkA : limRelA) * (pk - d.limEnv);
            if (d.limEnv > ceilLin) {
                const double gr = ceilLin / std::max(d.limEnv, 1.0e-6);
                yL *= gr;
                yR *= gr;
            }
            const double postPk = std::max(std::abs(yL), std::abs(yR));
            if (postPk > ceilLin) {
                const double s = ceilLin / postPk;
                yL *= s;
                yR *= s;
            }
        }

        const float fL = std::isfinite(yL) ? static_cast<float>(yL) : 0.0f;
        const float fR = std::isfinite(yR) ? static_cast<float>(yR) : 0.0f;
        outL[n] = fL;
        outR[n] = fR;
        blockPeakL = std::max(blockPeakL, std::abs(fL));
        blockPeakR = std::max(blockPeakR, std::abs(fR));
        d.spec.push(0.5f * (fL + fR));
    }

    // Advance shaker particle physics & populate lock-free UI telemetry snapshot!
    const float dtSec = static_cast<float>(numSamples) * static_cast<float>(invSr);
    int activeCount = 0;
    const Voice* newestShaker = nullptr;
    std::uint64_t newestShkAge = 0;
    std::uint64_t newestPlateAge = 0;
    std::uint64_t newestMetalAge = 0;
    d.telem.effectiveBpHz = static_cast<float>(metalBpFreq);
    d.telem.metalHz = static_cast<float>(metalBaseHz);
    d.telem.plateRings = false;
    for (auto& level : d.telem.plateBands)
        level = 0.0f;

    for (auto& v : d.voices) {
        if (!v.active)
            continue;
        ++activeCount;
        v.shaker.stepParticleVisuals(dtSec);
        if (v.age >= newestShkAge) {
            newestShkAge = v.age;
            newestShaker = &v;
        }
        if (v.metalSounds && v.age >= newestMetalAge) {
            newestMetalAge = v.age;
            d.telem.effectiveBpHz = static_cast<float>(v.metalBandHz);
            d.telem.metalHz = static_cast<float>(v.metalHz);
        }
        if (!v.plateSounds || v.role == VoiceRole::shaker)
            continue;
        for (int b = 0; b < law::kPlateBands; ++b) {
            auto& level = d.telem.plateBands[static_cast<std::size_t>(b)];
            level = std::max(level, static_cast<float>(v.plate.bandLevel(b) * v.chokeGain));
        }
        if (v.age >= newestPlateAge) {
            newestPlateAge = v.age;
            d.telem.plateRings = true;
            d.telem.plate = v.plate.hit;
        }
    }

    d.chokeFlash *= std::exp(-dtSec * 9.0f);
    d.telem.active = (activeCount > 0 || blockPeakL > 1.0e-4f || blockPeakR > 1.0e-4f || shouldRunGroove);
    d.telem.activeVoices = activeCount;
    d.telem.sampleRate = static_cast<float>(sr);
    d.telem.peakL = blockPeakL;
    d.telem.peakR = blockPeakR;
    d.telem.clutchGap = static_cast<float>(std::clamp(baseClutch, 0.0, 1.0));
    d.telem.shimmerGlow = blockShimmer;
    d.telem.rivetSpark = blockRivet;
    d.telem.shakerEnergy = blockShaker;
    d.telem.chokeFlash = d.chokeFlash;
    d.telem.effectiveHpHz = static_cast<float>(hpCutoff);
    d.telem.lastStrikePos = d.lastStrikePos;
    d.telem.lastLane = d.lastLane;
    d.telem.stepPos = d.grooveSeq.activeDisplayStep;
    for (int m = 0; m < kModCount; ++m) {
        const auto um = static_cast<std::size_t>(m);
        const auto lt = hba::dsp::resolveLaneTime(liveMods, m);
        d.telem.modTime[um] = lt;
        d.telem.modValues[um] = static_cast<float>(d.modSources[static_cast<std::size_t>(modulatorSource(m))]);
        d.telem.modPhases[um] = static_cast<float>(hba::dsp::laneTimePhase(lt, d.modClock));
        d.telem.modClock[um] =
            static_cast<float>(lt.tempo() ? (lt.restarts() ? d.modClock.notePpq : d.modClock.hostPpq)
                                          : (lt.restarts() ? d.modClock.noteSec : d.modClock.freeSec));
    }
    for (int s = 0; s < kModSourceCount; ++s)
        d.telem.source[static_cast<std::size_t>(s)] = static_cast<float>(d.modSources[static_cast<std::size_t>(s)]);
    for (int o = 0; o < law::kMetalOscCount; ++o) {
        const auto uo = static_cast<std::size_t>(o);
        d.telem.metalAmps[uo] = static_cast<float>(
            std::clamp(metalLevel * (0.25 + 0.75 * static_cast<double>(blockPeakL + blockPeakR)), 0.0, 1.0));
    }
    d.telem.spectrum = d.spec.smoothed;
    if (newestShaker != nullptr) {
        d.telem.particleX = newestShaker->shaker.px;
        d.telem.particleY = newestShaker->shaker.py;
        d.telem.particleAmp = newestShaker->shaker.pAmp;
    } else {
        for (int i = 0; i < kTelemetryParticles; ++i)
            d.telem.particleAmp[static_cast<std::size_t>(i)] *= 0.85f;
    }
    for (std::size_t i = 0; i < kParamCount; ++i)
        d.telem.played[i] = static_cast<float>(Matrix::moved(params, sums, static_cast<ParamId>(i)));
}

const Telemetry& Engine::telemetry() const noexcept HBA_NONBLOCKING { return impl_->telem; }

double Engine::tailSeconds(const Params& params, const ModRoutes& routes) const noexcept HBA_NONBLOCKING {
    // Latch mode keeps launching the 4-lane top-loop with no MIDI input until stopped.
    if (static_cast<GrooveMode>(params.choice(ParamId::grooveMode)) == GrooveMode::latchLoop)
        return std::numeric_limits<double>::infinity();
    const auto [low, high] = Matrix::ends(params, routes);
    const auto most = [&](ParamId id) noexcept {
        return std::max(static_cast<double>(low[id]), static_cast<double>(high[id]));
    };
    // Each layer's 60 dB drop with the clutch wide open, where it rings longest, in its own decay times.
    const double decaySec = std::max(2.9 * most(ParamId::openDecay),
                                     std::max(3.45 * most(ParamId::plateDecay), 1.92 * most(ParamId::shakerDecay))) *
                            0.001;
    const double roomSec =
        (most(ParamId::roomMix) > 0.005) ? (0.4 + 2.4 * std::clamp(most(ParamId::roomSize), 0.0, 1.0)) : 0.0;
    return decaySec + roomSec + 0.25;
}

// ---------------------------------------------------------------------------
// Deterministic Empirical Probe Entry Points (<= 0.05 dB TruthTests!)
// ---------------------------------------------------------------------------
void Engine::measureMetalBpBlock(double cutoffHz, double q, double sampleRate, const double* in, double* out,
                                 int numSamples) noexcept {
    dsp::TptBandpass bp{};
    for (int i = 0; i < numSamples; ++i)
        out[i] = bp.tick(in[i], cutoffHz, q, sampleRate);
}

void Engine::measureMasterToneBlock(double hpCutoffHz, double hpRes01, double tilt, double sampleRate, const double* in,
                                    double* out, int numSamples) noexcept {
    dsp::TptHighpass hp{};
    dsp::ShelvingTilt tl{};
    for (int i = 0; i < numSamples; ++i)
        out[i] = tl.tick(hp.tick(in[i], hpCutoffHz, hpRes01, sampleRate), tilt, sampleRate);
}

void Engine::measureConsoleDriveBlock(double drive01, const double* in, double* out, int numSamples) noexcept {
    dsp::AdaaConsoleDrive drv{};
    for (int i = 0; i < numSamples; ++i)
        out[i] = drv.tick(in[i], drive01);
}

} // namespace ss
