// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "st/engine.h"

#include <hba/dsp/control.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/note_stack.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace st {
namespace {
constexpr float kActiveFloor = 1.0e-4f;
constexpr double kActiveHoldSec = 0.3;
constexpr float kOnsetFloor = 0.01f;
} // namespace

struct Engine::Impl {
    double sampleRate = 48000.0;
    Ear ear;

    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();

    hba::dsp::HeldKeys notes; // the last note held is the Key source
    int activeNote = -1;
    double keySt = 0.0;   // the played note, glided, in semitones from middle C (0 before any note)
    double pitchSt = 0.0; // the heard pitch, the same way
    double heardSt = 0.0; // where it glides to: the last pitch heard
    bool everPitched = false;
    double velocity = 0.0, bend = 0.0, modWheel = 0.0, slide = 0.0, pressure = 0.0;

    double freePpq = 0.0, notePpq = 0.0, releaseNotePpq = -1.0;
    std::uint64_t freeSamples = 0, noteSamples = 0;
    std::uint32_t noteSeed = 0;
    int phase = 0; // samples since the last control tick
    std::uint64_t activeHold = 0;
    bool running = false;

    // The control tick's results, held until the next.
    ModSourceValues sources{};
    std::array<float, kModSlotCount> sends{};
    Params played = Params::defaults();
    ModConfigs liveMods{};
    hba::dsp::LaneClock tickClock{};
    hba::core::ModPlayback<Motion> modPlayback{};
    Ear::Settings hearing{};
    TelemetrySnapshot telemetry{};

    void reset() noexcept HBA_NONBLOCKING {
        ear.reset();
        notes.clear();
        activeNote = -1;
        keySt = pitchSt = heardSt = 0.0;
        everPitched = false;
        velocity = bend = modWheel = slide = pressure = 0.0;
        freePpq = notePpq = 0.0;
        releaseNotePpq = -1.0;
        freeSamples = noteSamples = 0;
        noteSeed = 0;
        phase = 0;
        activeHold = 0;
        running = false;
        sources = {};
        sends = {};
        modPlayback = {};
        telemetry = {};
        telemetry.sampleRate = static_cast<float>(sampleRate);
    }

    void noteOn(int note, float level, int channel) noexcept HBA_NONBLOCKING {
        if (note < 0 || note > 127)
            return;
        notes.press(note, channel);
        if (activeNote < 0)
            keySt = static_cast<double>(note) - kKeyRootMidi; // the first note has nothing to glide from
        activeNote = note;
        velocity = std::clamp(static_cast<double>(level), 0.0, 1.0);
        noteSamples = 0;
        notePpq = 0.0;
        releaseNotePpq = -1.0;
        ++noteSeed;
    }

    void noteOff(int note, int channel) noexcept HBA_NONBLOCKING {
        if (!notes.release(note, channel))
            return;
        if (!notes.empty())
            activeNote = notes.top();
        else
            releaseNotePpq = notePpq;
    }

    void controlTick(const Params& params, const hba::dsp::LaneClock& clock) noexcept HBA_NONBLOCKING {
        const auto at = [this](ModSource s) noexcept HBA_NONBLOCKING -> double& {
            return sources[static_cast<std::size_t>(s)];
        };
        const Heard& heard = ear.heard();
        if (heard.pitch >= 0.0f) {
            heardSt = static_cast<double>(heard.pitch) - kKeyRootMidi;
            if (!everPitched)
                pitchSt = heardSt;
            everPitched = true;
        }
        const double glideSec = static_cast<double>(params[ParamId::glide]) * 0.001 / kFollowerTimeConstants;
        const double glide = glideSec > 1.0e-5 ? hba::dsp::onePoleCoef(glideSec, kControlInterval / sampleRate) : 1.0;
        keySt += glide * ((activeNote >= 0 ? static_cast<double>(activeNote) - kKeyRootMidi : 0.0) - keySt);
        pitchSt += glide * (heardSt - pitchSt);

        at(ModSource::level) = static_cast<double>(heard.level);
        at(ModSource::low) = static_cast<double>(heard.low);
        at(ModSource::mid) = static_cast<double>(heard.mid);
        at(ModSource::high) = static_cast<double>(heard.high);
        at(ModSource::onset) = static_cast<double>(heard.onset);
        at(ModSource::bright) = static_cast<double>(heard.bright);
        at(ModSource::noise) = static_cast<double>(heard.noise);
        at(ModSource::pitch) = everPitched ? keySourceValue(kKeyRootMidi + pitchSt) : 0.0;
        at(ModSource::key) = activeNote >= 0 ? keySourceValue(kKeyRootMidi + keySt) : 0.0;
        at(ModSource::velocity) = velocity;
        at(ModSource::bend) = bend;
        at(ModSource::wheel) = modWheel;
        at(ModSource::slide) = slide;
        at(ModSource::pressure) = pressure;
        for (int k = 0; k < kMacroCount; ++k)
            at(macroSource(k)) = std::clamp(static_cast<double>(params[macroParam(k)]), 0.0, 1.0);
        double motionPlayed = 0.0;
        liveMods = runModulators(params, routes, curves, clock, sources, motionPlayed, modPlayback);
        played = Matrix::apply(params, modSums(routes, sources, sends));
        played[ParamId::motion] = static_cast<float>(motionPlayed);
        tickClock = clock;

        hearing.gain = static_cast<float>(hba::dsp::dbToGain(static_cast<double>(played[ParamId::sens])));
        hearing.lowSplitHz = played[ParamId::lowSplit];
        hearing.highSplitHz = played[ParamId::highSplit];
        hearing.riseSec = played[ParamId::rise] * 0.001f;
        hearing.fallSec = played[ParamId::fall] * 0.001f;
        hearing.onsetFallSec = played[ParamId::onsetFall] * 0.001f;
        hearing.threshold = played[ParamId::threshold];
    }

    void process(const Params& params, const Transport& transport, const float* left, const float* right,
                 int numSamples) noexcept HBA_NONBLOCKING {
        hba::dsp::ScopedFlushDenormals flush;
        if (numSamples <= 0)
            return;
        const double bpm = std::isfinite(transport.bpm) ? std::clamp(transport.bpm, 20.0, 400.0) : 120.0;
        const double start = std::isfinite(transport.ppq) ? transport.ppq : freePpq;
        const double quarters = bpm / (60.0 * sampleRate);
        float peakL = 0.0f, peakR = 0.0f;
        for (int done = 0; done < numSamples;) {
            const double ppq = transport.playing ? start + quarters * done : freePpq;
            if (phase == 0)
                controlTick(params, {ppq, notePpq, static_cast<double>(freeSamples) / sampleRate,
                                     static_cast<double>(noteSamples) / sampleRate, releaseNotePpq, noteSeed});
            const int run = std::min(numSamples - done, kControlInterval - phase);
            float runPeak = 0.0f;
            if (left != nullptr && right != nullptr) {
                ear.listen(hearing, left + done, right + done, run);
                float runL = 0.0f, runR = 0.0f;
                for (int i = done; i < done + run; ++i) {
                    runL = std::max(runL, std::isfinite(left[i]) ? std::abs(left[i]) : 0.0f);
                    runR = std::max(runR, std::isfinite(right[i]) ? std::abs(right[i]) : 0.0f);
                }
                peakL = std::max(peakL, runL);
                peakR = std::max(peakR, runR);
                runPeak = std::max(runL, runR);
            }
            const auto length = static_cast<std::uint64_t>(run);
            activeHold = runPeak > kActiveFloor ? static_cast<std::uint64_t>(kActiveHoldSec * sampleRate)
                                                : activeHold - std::min(activeHold, length);
            // Time passes while the host plays, or something is heard or held: when it all stops, so does the picture.
            running = transport.playing || activeHold > 0 || !notes.empty();
            if (running) {
                freePpq = ppq + quarters * run;
                notePpq += quarters * run;
                freeSamples += length;
                noteSamples += length;
            }
            phase = (phase + run) % kControlInterval;
            done += run;
        }
        report(peakL, peakR);
    }

    void report(float peakL, float peakR) noexcept HBA_NONBLOCKING {
        auto& t = telemetry;
        t.sampleRate = static_cast<float>(sampleRate);
        t.heard = ear.heard();
        t.active = running || t.heard.onset > kOnsetFloor;
        t.note = activeNote;
        t.noteHeld = !notes.empty();
        t.inPeakL = peakL;
        t.inPeakR = peakR;
        for (std::size_t i = 0; i < t.played.size(); ++i) {
            const auto id = static_cast<ParamId>(i);
            const auto dest = modDestFor(id);
            const double value = static_cast<double>(played[id]);
            t.played[i] = static_cast<float>(dest ? hba::core::displayValue(modDestInfo(*dest), value) : value);
        }
        for (std::size_t s = 0; s < t.source.size(); ++s)
            t.source[s] = static_cast<float>(sources[s]);
        t.route = sends;
        for (int m = 0; m < kModCount; ++m) {
            const auto mi = static_cast<std::size_t>(m);
            const auto time = hba::dsp::resolveLaneTime(liveMods, m);
            t.modTime[mi] = time;
            t.modPhase[mi] = static_cast<float>(hba::dsp::resolveLanePhase(liveMods, m, tickClock));
            t.modValue[mi] = static_cast<float>(sources[static_cast<std::size_t>(modulatorSource(m))]);
            t.modClock[mi] = time.mode == ModMode::freeRun      ? tickClock.freeSec
                             : time.mode == ModMode::freeRetrig ? tickClock.noteSec
                             : time.mode == ModMode::sync       ? tickClock.hostPpq
                                                                : tickClock.notePpq;
        }
    }
};

Engine::Engine() : impl_(std::make_unique<Impl>()) {}
Engine::~Engine() = default;

void Engine::prepare(double sampleRate) {
    impl_->sampleRate = sampleRate > 8000.0 && std::isfinite(sampleRate) ? sampleRate : 48000.0;
    impl_->ear.prepare(impl_->sampleRate);
    impl_->reset();
}
void Engine::reset() noexcept HBA_NONBLOCKING { impl_->reset(); }
void Engine::setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING { impl_->routes = routes; }
void Engine::setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { impl_->curves = curves; }
void Engine::noteOn(int midiNote, float velocity, int channel) noexcept HBA_NONBLOCKING {
    impl_->noteOn(midiNote, velocity, channel);
}
void Engine::noteOff(int midiNote, int channel) noexcept HBA_NONBLOCKING { impl_->noteOff(midiNote, channel); }
void Engine::pitchBend(float bipolar) noexcept HBA_NONBLOCKING {
    impl_->bend = std::clamp(static_cast<double>(bipolar), -1.0, 1.0);
}
void Engine::setModWheel(float norm01) noexcept HBA_NONBLOCKING {
    impl_->modWheel = std::clamp(static_cast<double>(norm01), 0.0, 1.0);
}
void Engine::setTimbre(float norm01) noexcept HBA_NONBLOCKING {
    impl_->slide = std::clamp(2.0 * static_cast<double>(norm01) - 1.0, -1.0, 1.0);
}
void Engine::setAftertouch(float norm01) noexcept HBA_NONBLOCKING {
    impl_->pressure = std::clamp(static_cast<double>(norm01), 0.0, 1.0);
}
void Engine::allNotesOff() noexcept HBA_NONBLOCKING {
    if (!impl_->notes.empty())
        impl_->releaseNotePpq = impl_->notePpq;
    impl_->notes.clear();
}
void Engine::process(const Params& params, const Transport& transport, const float* left, const float* right,
                     int numSamples) noexcept HBA_NONBLOCKING {
    impl_->process(params, transport, left, right, numSamples);
}
const TelemetrySnapshot& Engine::telemetry() const noexcept HBA_NONBLOCKING { return impl_->telemetry; }

} // namespace st
