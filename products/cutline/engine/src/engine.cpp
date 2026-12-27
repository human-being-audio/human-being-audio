// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "engine_impl.h"
#include "cl/keys.h"
#include "cl/pad_programs.h"

#include <hba/dsp/denormals.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/transport_run.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace cl {

namespace {

int toMidi7Bit(double bipolar) noexcept HBA_NONBLOCKING {
    return std::clamp(static_cast<int>(std::lround((bipolar * 0.5 + 0.5) * 127.0)), 0, 127);
}

int toMidi7BitUni(double uni01) noexcept HBA_NONBLOCKING {
    return std::clamp(static_cast<int>(std::lround(std::clamp(uni01, 0.0, 1.0) * 127.0)), 0, 127);
}

int toPitchBend14(double semitones, double rangeSemitones) noexcept HBA_NONBLOCKING {
    const double norm = std::clamp(semitones / std::max(1.0, rangeSemitones), -1.0, 1.0);
    return std::clamp(static_cast<int>(std::lround(8192.0 + norm * 8191.0)), 0, 16383);
}

int sampleOffsetOf(double eventBeat, double windowStart, double beatsPerSample,
                   int numSamples) noexcept HBA_NONBLOCKING {
    const int raw = static_cast<int>(std::floor((eventBeat - windowStart) / beatsPerSample + 1.0e-7));
    return std::clamp(raw, 0, numSamples - 1);
}

double quantizeStepBeats(Quantize q) noexcept HBA_NONBLOCKING {
    switch (q) {
    case Quantize::instant:
        return 0.0;
    case Quantize::sixteenth:
        return 0.25;
    case Quantize::quarter:
        return 1.0;
    case Quantize::oneBar:
        return 4.0;
    }
    return 0.25;
}

} // namespace

void Engine::Impl::prepare(double sr) {
    sampleRate = sr > 1000.0 ? sr : 48000.0;
    djGlide = std::exp(-1.0 / (0.030 * sampleRate));
    stabs.prepare(sampleRate);
    kit.prepare(sampleRate);
    // A host may prepare again with notes of ours still on at the instrument: the next block ends them.
    const auto sounding = active;
    const auto struck = strikes;
    const bool played = wasPlaying;
    reset();
    active = sounding;
    strikes = struck;
    wasPlaying = played;
    releaseAtNextBlock();
}

void Engine::Impl::strikeKit(int lane, int velocity, int offset, double semitones) noexcept HBA_NONBLOCKING {
    if (lane < 0 || lane >= kit::kVoiceCount)
        return;
    hitRandom = hitRandom * 1664525u + 1013904223u;
    const double random = static_cast<double>(hitRandom >> 8) / static_cast<double>(1u << 24) * 2.0 - 1.0;
    const double v = static_cast<double>(std::clamp(velocity, 1, 127)) / 127.0;
    const kit::Voice voice = voiceAtHit(asSet, routes, mod.sources, lane, v, random);
    queueKit(lane, semitones != 0.0 ? keys::transposed(voice, semitones) : voice, v, offset);
}

void Engine::Impl::queueKit(int lane, const kit::Voice& voice, double velocity, int delay) noexcept HBA_NONBLOCKING {
    if (kitHitCount >= kMaxKitHits)
        return;
    // Kept in time order: a later hit goes after every hit at or before its sample.
    int at = kitHitCount++;
    while (at > 0 && kitHits[static_cast<std::size_t>(at - 1)].delay > delay) {
        kitHits[static_cast<std::size_t>(at)] = kitHits[static_cast<std::size_t>(at - 1)];
        --at;
    }
    kitHits[static_cast<std::size_t>(at)] = {std::max(0, delay), lane, asSet.choice(voiceOutputParam(lane)), velocity,
                                             voice};
}

void Engine::Impl::queueStab(int note, int velocity, int offset) noexcept HBA_NONBLOCKING {
    if (stabEventCount >= kMaxStabEvents) {
        // A note-on is lost, never a note-off: the last event ends every note instead.
        if (velocity == 0)
            stabEvents.back() = {std::max(stabEvents.back().offset, offset), kEveryStab, 0};
        return;
    }
    int at = stabEventCount++;
    while (at > 0 && stabEvents[static_cast<std::size_t>(at - 1)].offset > offset) {
        stabEvents[static_cast<std::size_t>(at)] = stabEvents[static_cast<std::size_t>(at - 1)];
        --at;
    }
    stabEvents[static_cast<std::size_t>(at)] = {offset, note, velocity};
}

void Engine::Impl::clearDedupe() noexcept HBA_NONBLOCKING {
    lastCc74 = lastCc1 = lastCc11 = lastCc71 = lastPressure = -1;
    if (lastBend != kBendCentre)
        lastBend = -1;
}

// Brings the instrument Cutline bent back to pitch, once.
void Engine::Impl::centreBend(MidiEventBuffer& outMidi) noexcept HBA_NONBLOCKING {
    if (lastBend != kBendCentre && outMidi.push(MidiEvent::pitchBend(0, 1, kBendCentre)))
        lastBend = kBendCentre;
}

void Engine::Impl::reset() noexcept HBA_NONBLOCKING {
    for (auto& slot : active)
        slot.active = false;
    kitHitCount = 0;
    stabEventCount = 0;
    keyEventCount = 0;
    for (auto& r : rollKeys)
        r.note = -1;
    djPosition = 0.0;
    djLeft.reset();
    djRight.reset();
    blockHitCount = 0;
    sentCount = 0;
    physicalHeld.clear();
    held.clear();
    latched.clear();
    lastEffectiveHeld.clear();
    sustainDown = false;
    wasSlicerLatch = false;
    midiPadHeld = 0;
    lastMidiPadProg = -1;
    for (auto& c : captured)
        c.active = false;
    capturedCount = 0;
    capturedWrite = 0;
    barsHeard = 0;
    heardPpq = 0.0;
    currentScene = 0;
    pendingSceneIdx = -1;
    sceneSwitchBeat = 0.0;
    prevScene = 0;
    sceneFromBeat = std::numeric_limits<double>::lowest();
    activeProg = 0;
    pendingProg = -1;
    engaged = false;
    pendingEngage = false;
    padSwitchBeat = 0.0;
    repeatAnchor = 0.0;
    repeatBar = 0;
    repeatFill = false;
    fillLatch = {};
    swingLatch = {};
    for (auto& strike : strikes)
        strike = {};
    lastMotion = {};
    motionPlayback = {};
    mod = {};
    slicerKey = {};
    slicerPlanData.noteCount = 0;
    bumpSlicerPlanRevision();
    wasPlaying = false;
    expectedNextPpq = 0.0;
    run = {};
    loop = {};
    passNow = passHeard = 0;
    passesBehind = 0;
    nextWindowStart = 0.0;
    lastBlockRate = 0.0;
    lastTransportPpq = 0.0;
    lastEngineMode = EngineMode::drum;
    lastSlicerStyle = SlicerStyle::stabChop;
    pos = {};
    lastLanePpq = 0.0;
    for (auto& x : laneFlashes)
        x = 0.0f;
    playingState = false;
    clearDedupe();
    stabs.reset();
    kit.reset();
    hitRandom = 0x9E3779B9u;
}

const HeldNotes& Engine::Impl::effectiveHeld(const Params& params) const noexcept HBA_NONBLOCKING {
    return params.on(ParamId::slicerLatch) ? latched : held;
}

void Engine::Impl::flushAllActive(MidiEventBuffer& outMidi, int sampleOffset) noexcept HBA_NONBLOCKING {
    for (auto& slot : active) {
        if (!slot.active)
            continue;
        outMidi.pushCritical(MidiEvent::noteOff(sampleOffset, slot.channel, slot.note));
        slot.active = false;
    }
    queueStab(kEveryStab, 0, sampleOffset);
}

// Returns whether the note-on was sent.
bool Engine::Impl::triggerNote(std::int8_t noteNum, int velocity, double absEndBeat, int offset,
                               MidiEventBuffer& outMidi) noexcept HBA_NONBLOCKING {
    const std::uint8_t ch = 1;
    for (auto& slot : active) {
        if (slot.active && slot.channel == ch && slot.note == noteNum) {
            outMidi.pushCritical(MidiEvent::noteOff(offset, ch, slot.note));
            queueStab(slot.note, 0, offset);
            slot.active = false;
        }
    }
    endStrikesOn(noteNum, offset, outMidi); // a struck lane on this pitch ends here, not later in this note
    int chosen = -1;
    for (int i = 0; i < kMaxActiveNotes; ++i) {
        if (!active[static_cast<std::size_t>(i)].active) {
            chosen = i;
            break;
        }
    }
    if (chosen < 0) {
        chosen = 0;
        for (int i = 1; i < kMaxActiveNotes; ++i) {
            if (active[static_cast<std::size_t>(i)].absEndBeat < active[static_cast<std::size_t>(chosen)].absEndBeat)
                chosen = i;
        }
        auto& victim = active[static_cast<std::size_t>(chosen)];
        outMidi.pushCritical(MidiEvent::noteOff(offset, victim.channel, victim.note));
        queueStab(victim.note, 0, offset);
        victim.active = false;
    }

    // A note-on respects the buffer's note-off reserve. When it does not fit, the note is not started at all, so
    // every note that did start still has room for its note-off.
    const int clampedVel = std::clamp(velocity, 1, 127);
    if (!outMidi.push(MidiEvent::noteOn(offset, ch, noteNum, clampedVel)))
        return false;

    auto& slot = active[static_cast<std::size_t>(chosen)];
    slot.active = true;
    slot.channel = ch;
    slot.note = noteNum;
    slot.absEndBeat = absEndBeat;
    return true;
}

// Lights a hit's lane and sounds it on the onboard kit, or on the stab synth in MIDI Slicer mode.
void Engine::Impl::soundHit(const BlockHit& hit, int velocity, int offset) noexcept HBA_NONBLOCKING {
    const int clampedVel = std::clamp(velocity, 1, 127);
    float& flash = laneFlashes[static_cast<std::size_t>(hit.lane)];
    flash = std::max(flash, static_cast<float>(clampedVel) / 127.0f);
    if (!auditionEnabled)
        return;
    if (hit.drum)
        strikeKit(hit.lane, clampedVel, offset, static_cast<double>(hit.semitones));
    else
        queueStab(hit.note, clampedVel, offset);
}

// Lists a note-on that was sent, where it sounds on the pattern's clock, for the PLAY surface.
void Engine::Impl::recordSent(const Block& b, const BlockHit& hit, int offset, int velocity) noexcept HBA_NONBLOCKING {
    if (sentCount >= static_cast<int>(sent.size()))
        return;
    const double patternBeat = (hit.beat - hit.origin) * hit.rate;
    const double inBar = patternBeat - std::floor(patternBeat / 4.0) * 4.0;
    SentNote& s = sent[static_cast<std::size_t>(sentCount++)];
    s.ppq = loop.place(b.hostStart + static_cast<double>(offset) * b.beatsPerSample);
    s.beatInBar = static_cast<float>(std::clamp(inBar, 0.0, 4.0));
    s.rate = static_cast<float>(hit.rate);
    s.seq = 0;
    s.sampleOffset = offset;
    s.note = hit.note;
    s.lane = hit.drum ? hit.lane : static_cast<std::int8_t>(-1);
    s.velocity = static_cast<std::uint8_t>(std::clamp(velocity, 1, 127));
}

// Whether host position `ppq` is in another bar than the one heard last: over a bar line, or back round a loop.
bool Engine::Impl::startsBar(double ppq) const noexcept HBA_NONBLOCKING {
    return ppq < heardPpq - hba::dsp::TransportRun::kBackBeats || std::floor(ppq / 4.0) > std::floor(heardPpq / 4.0);
}

void Engine::Impl::recordClipNoteOn(int midiNote, int vel, double ppq) noexcept HBA_NONBLOCKING {
    const double safePpq = ppq >= 0.0 ? ppq : lastTransportPpq;
    const double barBeat = safePpq - std::floor(safePpq / 4.0) * 4.0;
    // The block this note belongs to has not been played yet: a bar that starts in it counts already.
    const std::int64_t bar = barsHeard + (startsBar(safePpq) ? 1 : 0);
    for (auto& c : captured) {
        if (c.active && bar - c.bar >= 2)
            c.active = false;
    }
    auto& slot = captured[static_cast<std::size_t>(capturedWrite)];
    slot.barBeat = std::clamp(barBeat, 0.0, 3.99);
    slot.durBeats = 0.25;
    slot.note = static_cast<std::int8_t>(std::clamp(midiNote, 0, 127));
    slot.vel = static_cast<std::uint8_t>(std::clamp(vel, 1, 127));
    slot.bar = bar;
    slot.active = true;
    slot.open = true;
    capturedWrite = (capturedWrite + 1) % kMaxCapturedEvents;

    int cnt = 0;
    for (const auto& c : captured) {
        if (c.active)
            ++cnt;
    }
    capturedCount = cnt;
}

void Engine::Impl::recordClipNoteOff(int midiNote, double ppq) noexcept HBA_NONBLOCKING {
    const double safePpq = ppq >= 0.0 ? ppq : lastTransportPpq;
    const double barBeat = safePpq - std::floor(safePpq / 4.0) * 4.0;
    // A note-off closes only the newest still-held capture of its pitch, not every earlier note of that pitch.
    for (int k = 1; k <= kMaxCapturedEvents; ++k) {
        auto& c = captured[static_cast<std::size_t>((capturedWrite - k + kMaxCapturedEvents) % kMaxCapturedEvents)];
        if (!c.active || !c.open || c.note != midiNote)
            continue;
        c.open = false;
        double d = barBeat - c.barBeat;
        if (d <= 0.01)
            d += 4.0;
        if (d > 0.02 && d < 3.9)
            c.durBeats = d;
        break;
    }
}

void Engine::Impl::emitContinuousAt(const Params& params, double tickBeat, int offset, MidiEventBuffer& outMidi,
                                    bool padOn, float padX, float padY) noexcept HBA_NONBLOCKING {
    // The modulators as the block plays them (their routes applied at its start), read at this tick.
    std::array<double, kMotionCount> sends{};
    for (int m = 0; m < kMotionCount; ++m)
        sends[static_cast<std::size_t>(m)] =
            motionSendAt(mod, params, curves, m, tickBeat, &motionPlayback, static_cast<double>(offset) / sampleRate);

    auto targetOn = [&](MotionSend t) noexcept HBA_NONBLOCKING {
        for (int m = 0; m < kMotionCount; ++m) {
            if (motionSendOf(params, m) == t)
                return true;
        }
        return false;
    };

    const auto xyCc = static_cast<PadCcMode>(std::clamp(params.choice(ParamId::padCcMode), 0, 3));
    const bool xyDrivesCc74 = padOn && (xyCc == PadCcMode::cc74AndCc1 || xyCc == PadCcMode::cc74AndVel);
    const bool xyDrivesCc1 = padOn && (xyCc == PadCcMode::cc74AndCc1 || xyCc == PadCcMode::cc1AndAt);
    const bool xyDrivesAt = padOn && (xyCc == PadCcMode::cc1AndAt);

    // CC74 Slide (Brightness)
    if (xyDrivesCc74 || targetOn(MotionSend::cc74)) {
        const double val01 = xyDrivesCc74
                                 ? static_cast<double>(padY)
                                 : (std::clamp(motionSum(params, sends, MotionSend::cc74), -1.0, 1.0) * 0.5 + 0.5);
        const int v = toMidi7BitUni(val01);
        if (lastCc74 != v) {
            if (outMidi.push(MidiEvent::controlChange(offset, 1, 74, v)))
                lastCc74 = v;
        }
        stabs.setBrightness(val01);
    }

    // CC1 Mod Wheel
    if (xyDrivesCc1 || targetOn(MotionSend::cc1)) {
        const double val01 = xyDrivesCc1
                                 ? static_cast<double>(padX)
                                 : (std::clamp(motionSum(params, sends, MotionSend::cc1), -1.0, 1.0) * 0.5 + 0.5);
        const int v = toMidi7BitUni(val01);
        if (lastCc1 != v) {
            if (outMidi.push(MidiEvent::controlChange(offset, 1, 1, v)))
                lastCc1 = v;
        }
        stabs.setDrive(val01);
    }

    auto emitAuxCc = [&](MotionSend target, int ccNum, int& cache) noexcept HBA_NONBLOCKING {
        if (!targetOn(target))
            return;
        const double val = std::clamp(motionSum(params, sends, target), -1.0, 1.0);
        const int v = toMidi7Bit(val);
        if (cache != v) {
            if (outMidi.push(MidiEvent::controlChange(offset, 1, ccNum, v)))
                cache = v;
        }
    };
    emitAuxCc(MotionSend::cc11, 11, lastCc11);
    emitAuxCc(MotionSend::cc71, 71, lastCc71);

    // Channel Pressure (Aftertouch)
    if (xyDrivesAt || targetOn(MotionSend::pressure)) {
        const double val01 = xyDrivesAt
                                 ? static_cast<double>(padY)
                                 : (std::clamp(motionSum(params, sends, MotionSend::pressure), -1.0, 1.0) * 0.5 + 0.5);
        const int v = toMidi7BitUni(val01);
        if (lastPressure != v) {
            if (outMidi.push(MidiEvent::channelPressure(offset, 1, v)))
                lastPressure = v;
        }
        stabs.setPressure(val01);
    }

    // Pitch bend goes out only while a modulator sends to it: up to two semitones either way, on a 12-semitone bend.
    if (targetOn(MotionSend::pitchBend)) {
        const double st = motionSum(params, sends, MotionSend::pitchBend) * 2.0;
        const int pb = toPitchBend14(st, 12.0);
        if (std::abs(pb - lastBend) >= 16) {
            if (outMidi.push(MidiEvent::pitchBend(offset, 1, pb)))
                lastBend = pb;
        }
        stabs.setPitchScoop(st);
    } else {
        stabs.setPitchScoop(0.0);
    }
}

int Engine::Impl::evalVelBias(const Params& params, double /*beat*/, bool padOn,
                              float padY) const noexcept HBA_NONBLOCKING {
    // XY to CC's "CC74 + Vel" mode: the pad's Y leans every note it plays harder or softer.
    const auto xyCc = static_cast<PadCcMode>(std::clamp(params.choice(ParamId::padCcMode), 0, 3));
    if (padOn && xyCc == PadCcMode::cc74AndVel)
        return static_cast<int>(std::lround((padY - 0.5f) * 44.0f));
    return 0;
}

const Pattern& Engine::Impl::pattern() const noexcept HBA_NONBLOCKING {
    return groove.bank.scenes[static_cast<std::size_t>(std::clamp(currentScene, 0, kSceneCount - 1))];
}

const Pattern& Engine::Impl::patternOf(const Block& b) const noexcept HBA_NONBLOCKING {
    return groove.bank.scenes[static_cast<std::size_t>(b.scene)];
}

int Engine::Impl::passAt(double windowBeat) const noexcept HBA_NONBLOCKING {
    if (!loop.on() || windowBeat >= loop.start || passesBehind == 0)
        return loop.pass(windowBeat);
    return std::max(static_cast<int>(std::floor((windowBeat - loop.start + kBeatEps) / loop.length())), -passesBehind);
}

double Engine::Impl::placeAt(double windowBeat) const noexcept HBA_NONBLOCKING {
    const int pass = passAt(windowBeat);
    return pass < 0 ? windowBeat - pass * loop.length() : loop.place(windowBeat);
}

double Engine::Impl::nextStepAt(double windowBeat, double step) const noexcept HBA_NONBLOCKING {
    const auto stepFrom = [step](double beat) noexcept HBA_NONBLOCKING {
        return std::ceil((beat - 1.0e-6) / step) * step;
    };
    const double place = placeAt(windowBeat);
    const double due = stepFrom(place);
    if (!loop.on() || due < loop.end - kBeatEps)
        return windowBeat + (due - place);
    const double turn = windowBeat + (loop.end - place);
    const double after = stepFrom(loop.start);
    return after < loop.end - kBeatEps ? turn + (after - loop.start) : turn;
}

// The host went back `beats`: what was counted on past that is counted from where it now is.
void Engine::Impl::goBack(double beats) noexcept HBA_NONBLOCKING {
    nextWindowStart -= beats;
    sceneSwitchBeat -= beats;
    sceneFromBeat -= beats;
    padSwitchBeat -= beats;
    for (auto& slot : active)
        slot.absEndBeat -= beats;
}

// True when bar `absBar` plays its fill. The whole decision, the schedule or fillNow, is latched once per bar, at
// the first block that reaches the earliest moment a hit in `pat`'s fill window could start (a full early nudge,
// lane offset and flam before the window). Before that moment only the schedule is reported: no fill-window hit can
// sound yet, so the bar resolves to the same notes whichever way the latch will fall. After it, changing Fill
// or the scene cannot half-apply the fill. A change of the effective rate moves the playhead to a different bar,
// so process() clears the latches then and the decision is made afresh.
bool Engine::Impl::fillActiveFor(const Pattern& pat, std::int64_t absBar, std::int64_t pass, bool fillNow,
                                 int everyBars, double scaledEnd, double beatsPerMs) noexcept HBA_NONBLOCKING {
    for (const FillLatch& latch : fillLatch)
        if (latch.bar == absBar && latch.pass == pass)
            return latch.on;
    const bool scheduled = fillScheduled(absBar, everyBars);
    const double samplePoint = static_cast<double>(absBar) * 4.0 +
                               static_cast<double>(fillWindowStart(pat.fill)) * 0.25 - maxEarlyBeats(beatsPerMs);
    if (scaledEnd < samplePoint)
        return scheduled;
    fillLatch[static_cast<std::size_t>(nextFillLatch)] = {absBar, pass, scheduled || fillNow};
    nextFillLatch = (nextFillLatch + 1) % kLatchedBars;
    return scheduled || fillNow;
}

const Engine::Impl::SwingLatch* Engine::Impl::swingLatched(std::int64_t absBar, std::int64_t pass,
                                                           double rate) const noexcept HBA_NONBLOCKING {
    for (const SwingLatch& latch : swingLatch)
        if (latch.bar == absBar && latch.pass == pass && latch.rate == rate)
            return &latch;
    return nullptr;
}

// The Swing bar `absBar` plays with: latched at the first block that could start one of its hits (a full early nudge,
// lane offset and flam before the bar), so every hit of a bar is timed with one Swing. Before that moment no hit of the
// bar can sound, and it follows Swing as set. Keyed by bar and rate (the Rate pad's bars are other bars), and cleared
// with the fill latches on a jump.
double Engine::Impl::swingFor(std::int64_t absBar, std::int64_t pass, double swing, double scaledEnd, double beatsPerMs,
                              double rate) noexcept HBA_NONBLOCKING {
    if (const SwingLatch* latch = swingLatched(absBar, pass, rate))
        return latch->swing;
    if (scaledEnd >= static_cast<double>(absBar) * 4.0 - maxEarlyBeats(beatsPerMs)) {
        swingLatch[static_cast<std::size_t>(nextSwingLatch)] = {absBar, pass, rate, swing};
        nextSwingLatch = (nextSwingLatch + 1) % kLatchedBars;
    }
    return swing;
}

// The scene that plays a step whose grid time (window clock, host beats) is `gridBeat`.
int Engine::Impl::sceneAtGrid(double gridBeat) const noexcept HBA_NONBLOCKING {
    if (pendingSceneIdx >= 0 && gridBeat >= sceneSwitchBeat - kBeatEps)
        return pendingSceneIdx;
    if (gridBeat < sceneFromBeat - kBeatEps)
        return prevScene;
    return currentScene;
}

void Engine::Impl::pushDrumHit(const Block& b, const Pattern& pat, int lane, double hostBeat, double hostDur,
                               int velocity, double semitones) noexcept HBA_NONBLOCKING {
    if (blockHitCount >= kMaxBlockHits)
        return;
    BlockHit& hit = blockHits[static_cast<std::size_t>(blockHitCount++)];
    hit.beat = hostBeat + b.origin;
    hit.durBeats = hostDur;
    hit.rate = b.rate;
    hit.origin = b.origin;
    hit.note = effectiveLaneMidiNote(b.noteMap, lane, pat.lanes[static_cast<std::size_t>(lane)].midiNote);
    hit.lane = static_cast<std::int8_t>(lane);
    hit.velocity = hit.strike = static_cast<std::uint8_t>(std::clamp(velocity, 1, 127));
    hit.mergedInto = -1;
    hit.sent = false;
    hit.drum = true;
    hit.padOn = b.padOn;
    hit.semitones = static_cast<float>(semitones);
}

// The pattern itself: resolve every bar that can reach into this block, and keep the hits that start in it. Near a
// scene switch, each scene involved is resolved, and a hit is kept only from the scene that owns its step's grid time.
// Round the host's loop, each pass plays the steps whose grid time the loop holds: its first ones can sound before the
// host is back at its start, its last ones after. A step from before the loop plays on the song's way in alone, and one
// from beyond its end never.
void Engine::Impl::playPattern(const Block& b) noexcept HBA_NONBLOCKING {
    const Params& params = *b.params;
    const int everyBars = kFillEveryBars[static_cast<std::size_t>(std::clamp(params.choice(ParamId::fillEvery), 0, 4))];
    const double swingNow = static_cast<double>(params[ParamId::swing]);
    const double early = maxEarlyBeats(b.beatsPerMs);
    const double late = maxLateBeats(b.beatsPerMs);
    // The pads that thin the kit: Rate's Y, Drop's zones, and Roll, whose lane plays the roll instead.
    const auto keepsLane = [&](int lane) noexcept HBA_NONBLOCKING {
        if (!b.padOn)
            return true;
        switch (b.program) {
        case PadProgram::rate:
            return pads::rateKeepsLane(b.padY, lane);
        case PadProgram::drop:
            return pads::dropKeepsLane(b.padX, lane);
        case PadProgram::roll:
            return lane != pads::rollLane(b.padY);
        default:
            return true;
        }
    };
    // Silent before beat 0: of the hits that start before it, only bar 0's own early hits play. A hit of an earlier
    // bar that lands at or after beat 0 (late Swing, nudge or offset on its last step) still plays.
    const double silentBefore = kTimelineStart * b.rate;

    // The scenes that can own a step with a hit in this block. A step at grid time g starts its hits no earlier than
    // g - early and no later than g + one step + late.
    const double reachStart = b.windowStart - (late + 0.25) / b.rate;
    const double reachEnd = b.windowEnd + early / b.rate;
    std::array<int, 3> scenes{currentScene, -1, -1};
    int sceneCount = 1;
    const auto addScene = [&](int scene) noexcept HBA_NONBLOCKING {
        for (int i = 0; i < sceneCount; ++i)
            if (scenes[static_cast<std::size_t>(i)] == scene)
                return;
        scenes[static_cast<std::size_t>(sceneCount++)] = scene;
    };
    if (sceneFromBeat > reachStart)
        addScene(prevScene);
    if (pendingSceneIdx >= 0 && sceneSwitchBeat < reachEnd)
        addScene(pendingSceneIdx);

    const auto playPass = [&](int ahead, int scene) noexcept HBA_NONBLOCKING {
        Block part = b;
        part.origin = ahead * loop.length();
        part.pass = passNow + ahead;
        const double scaledStart = (b.windowStart - part.origin) * b.rate;
        const double scaledEnd = (b.windowEnd - part.origin) * b.rate;
        const auto firstBar = static_cast<std::int64_t>(std::floor((scaledStart - late) / 4.0));
        const auto lastBar = static_cast<std::int64_t>(std::floor((scaledEnd + early) / 4.0));
        const auto inPass = [&](double grid) noexcept HBA_NONBLOCKING {
            return !loop.on() ||
                   (grid < loop.end - kBeatEps && (grid >= loop.start - kBeatEps || ahead == -passesBehind));
        };
        const Pattern& pat = groove.bank.scenes[static_cast<std::size_t>(scene)];
        const DensityMap& map = groove.maps[static_cast<std::size_t>(scene)];
        const int bars = patternBars(pat);
        for (std::int64_t bar = firstBar; bar <= lastBar && bar < firstBar + kMaxBarsPerBlock; ++bar) {
            const double barGrid = static_cast<double>(bar) * 4.0 / b.rate;
            if (loop.on() && barGrid >= loop.end) // no step of it is played, so nothing is latched for it
                break;
            const bool fill = fillActiveFor(pat, bar, part.pass, b.fillNow, everyBars, scaledEnd, b.beatsPerMs);
            const HitTiming timing{swingFor(bar, part.pass, swingNow, scaledEnd, b.beatsPerMs, b.rate),
                                   static_cast<double>(params[ParamId::gateLen]), b.beatsPerMs};
            ResolvedBar resolved;
            resolveBar(pat, map, floorMod(bar, bars), {b.density, b.dynamics, fill, b.velocity}, resolved);
            if (fill && b.padOn && b.program == PadProgram::fill)
                pads::shapeFill(resolved, fillWindowStart(pat.fill), b.padX, b.padY);
            forEachHit(
                pat, resolved, static_cast<double>(bar) * 4.0, timing, [&](const Hit& h) noexcept HBA_NONBLOCKING {
                    if (h.beat < scaledStart - kBeatEps || h.beat >= scaledEnd - kBeatEps)
                        return;
                    if (bar < 0 && h.beat < silentBefore - kBeatEps)
                        return;
                    const double grid = (static_cast<double>(bar) * 4.0 + static_cast<double>(h.step) * 0.25) / b.rate;
                    if (!inPass(grid) || sceneAtGrid(grid + part.origin) != scene)
                        return;
                    if (!keepsLane(h.lane))
                        return;
                    pushDrumHit(part, pat, h.lane, h.beat / b.rate, h.durBeats / b.rate, h.velocity);
                });
        }
    };

    int first = 0, last = 0;
    if (loop.on()) {
        first = std::clamp(static_cast<int>(std::floor((reachStart - loop.start) / loop.length())), -passesBehind, 0);
        last = std::max(0, static_cast<int>(std::floor((reachEnd - loop.start) / loop.length())));
    }
    for (int si = 0; si < sceneCount; ++si)
        for (int ahead = first; ahead <= last && ahead < first + kMaxPassesPerBlock; ++ahead)
            playPass(ahead, std::clamp(scenes[static_cast<std::size_t>(si)], 0, kSceneCount - 1));
}

void Engine::Impl::pushNoteHit(const Block& b, int note, int voice, double hostBeat, double hostDur,
                               int velocity) noexcept HBA_NONBLOCKING {
    if (blockHitCount >= kMaxBlockHits)
        return;
    BlockHit& hit = blockHits[static_cast<std::size_t>(blockHitCount++)];
    hit.beat = hostBeat + b.origin;
    hit.durBeats = hostDur;
    hit.rate = b.rate;
    hit.origin = b.origin;
    hit.note = static_cast<std::int8_t>(std::clamp(note, 0, 127));
    hit.lane = static_cast<std::int8_t>(std::clamp(voice, 0, 7));
    hit.velocity = hit.strike = static_cast<std::uint8_t>(std::clamp(velocity, 1, 127));
    hit.mergedInto = -1;
    hit.sent = false;
    hit.drum = false;
    hit.padOn = b.padOn;
    hit.semitones = 0.0f;
}

// Recompiles the slicer phrase only when something it depends on changed. The values it is compiled with are the ones
// latched when phrase cycle `cycle` began.
void Engine::Impl::ensureSlicerPlan(const Block& b, std::int64_t cycle) noexcept HBA_NONBLOCKING {
    const Params& played = *b.params;
    if (cycle != slicerCycle) {
        slicerCycle = cycle;
        slicerParams = played;
        slicerBpm = b.bpm;
    }
    // The choices that say what plays follow at once; the values that move notes in time wait for the next cycle.
    slicerParams[ParamId::slicerStyle] = played[ParamId::slicerStyle];
    slicerParams[ParamId::scene] = played[ParamId::scene];
    const SlicerInputs now = slicerInputs(slicerParams, b.scene, lastEffectiveHeld, slicerBpm, grooveRevision);
    if (now.sameAs(slicerKey))
        return;
    compileSlicer(slicerParams, groove, b.scene, lastEffectiveHeld, slicerBpm, slicerPlanData);
    slicerKey = now;
    bumpSlicerPlanRevision();
}

// The compiled phrase, looping at the pattern's length.
void Engine::Impl::playSlicer(const Block& b) noexcept HBA_NONBLOCKING {
    const double phraseBeats = std::max(1.0, static_cast<double>(patternSteps(patternOf(b))) * 0.25);
    const double scaledEnd = b.windowEnd * b.rate;
    double scan = b.windowStart * b.rate;
    for (int pass = 0; pass < 3 && scan < scaledEnd - kBeatEps; ++pass) {
        const double origin = std::floor(scan / phraseBeats) * phraseBeats;
        ensureSlicerPlan(b, static_cast<std::int64_t>(std::llround(origin / phraseBeats)));
        const double phraseEnd = origin + phraseBeats;
        const double subEnd = std::min(scaledEnd, phraseEnd);
        for (int i = 0; i < slicerPlanData.noteCount; ++i) {
            const SlicerNote& n = slicerPlanData.notes[static_cast<std::size_t>(i)];
            const double at = origin + n.beat;
            if (at < scan - kBeatEps || at >= subEnd - kBeatEps)
                continue;
            pushNoteHit(b, n.note, n.voice, at / b.rate, std::min(n.durBeats, phraseEnd - at) / b.rate, n.velocity);
        }
        scan = subEnd;
    }
}

// Clip Slice: replays the notes captured from the MIDI input, bar by bar, with Swing.
// While Repeat is engaged it loops the captured notes inside the Repeat window instead, from the Repeat anchor, as
// the drum and slicer Repeat do. A block can straddle a bar line (or a Repeat cycle), so every bar and cycle the
// block touches is visited: working from the block's start alone would skip a note that sits exactly on the boundary.
void Engine::Impl::playClip(const Block& b) noexcept HBA_NONBLOCKING {
    const double swingNow = static_cast<double>((*b.params)[ParamId::swing]);
    double swing = swingNow; // each bar's latched Swing, below; Repeat's loop keeps the one it began with
    const double scaledStart = b.windowStart * b.rate;
    const double scaledEnd = b.windowEnd * b.rate;
    const auto emitAt = [&](const CapturedEvent& ev, double gridBeat) noexcept HBA_NONBLOCKING {
        const double at = swingBeat(gridBeat, swing);
        if (at < scaledStart - kBeatEps || at >= scaledEnd - kBeatEps)
            return;
        pushNoteHit(b, ev.note, 0, at / b.rate, std::max(0.04, ev.durBeats / b.rate), static_cast<int>(ev.vel));
    };

    if (b.padOn && b.program == PadProgram::repeat) {
        swing = repeatSwing;
        const double window = pads::repeatWindowBeats(b.padX);
        const double anchorInBar = repeatAnchor - std::floor(repeatAnchor / 4.0) * 4.0;
        const double sliceStart = std::min(anchorInBar, 4.0 - window); // keep the slice inside its bar
        // Swing delays a position by at most kMaxSwingBeats, so a cycle can reach this block from that far before it.
        const auto first = std::max<std::int64_t>(
            0, static_cast<std::int64_t>(std::floor((scaledStart - kMaxSwingBeats - repeatAnchor) / window)));
        const auto last = static_cast<std::int64_t>(std::floor((scaledEnd - repeatAnchor) / window));
        for (std::int64_t cycle = first; cycle <= last && cycle < first + 64; ++cycle) {
            const double origin = repeatAnchor + static_cast<double>(cycle) * window;
            for (const auto& ev : captured) {
                if (ev.active && ev.barBeat >= sliceStart && ev.barBeat < sliceStart + window)
                    emitAt(ev, origin + (ev.barBeat - sliceStart));
            }
        }
        return;
    }

    const auto firstBar = static_cast<std::int64_t>(std::floor(scaledStart / 4.0));
    const auto lastBar = static_cast<std::int64_t>(std::floor((scaledEnd - kBeatEps) / 4.0));
    for (std::int64_t bar = firstBar; bar <= lastBar && bar < firstBar + kMaxBarsPerBlock; ++bar) {
        // swingBeat is periodic over half a beat, so swinging the absolute beat equals swinging the bar beat.
        const double barOrigin = static_cast<double>(bar) * 4.0;
        swing = swingFor(bar, b.pass, swingNow, scaledEnd, b.beatsPerMs, b.rate);
        for (const auto& ev : captured) {
            if (ev.active)
                emitAt(ev, barOrigin + ev.barBeat);
        }
    }
}

// Plays the parts of `b` one source after another: each pass round the host's loop, and each side of a scene switch, is
// a stretch of its own. The song landing on the loop's start is a jump back to it for the slicer's phrase and for
// Repeat, which loops from there. Silent before beat 0.
template <typename Play> void Engine::Impl::forEachStretch(const Block& b, Play&& play) noexcept HBA_NONBLOCKING {
    double at = b.windowStart;
    for (int guard = 0; guard < kMaxPassesPerBlock && at < b.windowEnd - kBeatEps; ++guard) {
        const int ahead = passAt(at);
        double until = b.windowEnd;
        if (loop.on())
            until = std::min(until, loop.end + ahead * loop.length());
        if (sceneFromBeat > at + kBeatEps)
            until = std::min(until, sceneFromBeat);
        Block part = b;
        part.origin = ahead * loop.length();
        part.pass = passNow + ahead;
        part.scene = std::clamp(sceneAtGrid(at), 0, kSceneCount - 1);
        part.windowStart = std::max(at - part.origin, kTimelineStart);
        part.windowEnd = until - part.origin;
        if (part.pass != passHeard) {
            passHeard = part.pass;
            slicerCycle = std::numeric_limits<std::int64_t>::min();
            if (b.padOn && b.program == PadProgram::repeat)
                beginRepeat(
                    part.windowStart, part.pass, b.rate, b.fillNow,
                    kFillEveryBars[static_cast<std::size_t>(std::clamp(b.params->choice(ParamId::fillEvery), 0, 4))]);
        }
        if (part.windowEnd > part.windowStart)
            play(part);
        at = until;
    }
}

// One part of a block: a pad program, the pattern, or in MIDI Slicer mode the phrase or the captured clip.
// Silent before beat 0: every source but the pattern plays only the part of the block from kTimelineStart on
// (forEachStretch). The pattern sees the whole block, because bar 0's early hits start before beat 0; it drops the
// earlier bars' hits there.
// Roll plays over the pattern: its lane rolls and the other lanes keep playing. Density, Rate, Drop's lane zones and
// Fill change how the pattern plays (playPattern and makeBlock). In MIDI Slicer mode Density and Fill do nothing.
void Engine::Impl::playBlock(const Block& b) noexcept HBA_NONBLOCKING {
    if (b.windowEnd <= b.windowStart)
        return;
    const bool silent = b.padOn && b.program == PadProgram::drop && pads::dropIsSilence(b.padX);
    if (!b.isDrum) {
        const auto style = static_cast<SlicerStyle>(std::clamp(b.params->choice(ParamId::slicerStyle), 0, 4));
        forEachStretch(b, [&](const Block& part) noexcept HBA_NONBLOCKING {
            if (b.padOn && b.program == PadProgram::roll)
                playRoll(part);
            else if (style == SlicerStyle::clipSlice) {
                if (!silent)
                    playClip(part); // loops inside the Repeat window itself while Repeat is engaged
            } else if (b.padOn && b.program == PadProgram::repeat)
                playRepeat(part);
            else if (!silent)
                playSlicer(part);
        });
        return;
    }
    if (b.padOn && b.program == PadProgram::roll) {
        playPattern(b); // without the rolled lane
        forEachStretch(b, [&](const Block& part) noexcept HBA_NONBLOCKING { playRoll(part); });
    } else if (b.padOn && b.program == PadProgram::repeat) {
        forEachStretch(b, [&](const Block& part) noexcept HBA_NONBLOCKING { playRepeat(part); });
    } else if (!silent) {
        playPattern(b);
    }
}

// Releases every active note that ends at or before `beat` (strictly before it when `strict`).
void Engine::Impl::releaseEndingBy(const Block& b, double beat, bool strict,
                                   MidiEventBuffer& outMidi) noexcept HBA_NONBLOCKING {
    for (auto& slot : active) {
        if (!slot.active || (strict ? slot.absEndBeat >= beat : slot.absEndBeat > beat))
            continue;
        const int offset = sampleOffsetOf(slot.absEndBeat, b.rawStart, b.beatsPerSample, b.numSamples);
        outMidi.pushCritical(MidiEvent::noteOff(offset, slot.channel, slot.note));
        queueStab(slot.note, 0, offset);
        slot.active = false;
    }
}

// Sorts this block's hits by time (stable, so equal times keep lane order) and starts them. Note-offs are sent in
// the same time order: a note that ends after a hit starts is still active when the hit retriggers it, so its
// note-off comes before the new note-on rather than cutting it. `silenceAt` (Drop's silence zone committing in this
// block; the double maximum when none) releases everything still sounding at that beat, after the hits before it have
// started. A hit before the block's first sample (the window can start there, after tempo or Shift automation) is
// sent on that sample and keeps its full length from there.
void Engine::Impl::emitBlockHits(const Block& b, double silenceAt, MidiEventBuffer& outMidi) noexcept HBA_NONBLOCKING {
    // A silence is requested whenever silenceAt is given, even when it lands on (or within kBeatEps past) the block's
    // end, where the pad commits too; the flush offset then clamps to the block's last sample.
    bool silencePending = silenceAt != std::numeric_limits<double>::max();
    const int silenceOffset =
        silencePending ? sampleOffsetOf(silenceAt, b.rawStart, b.beatsPerSample, b.numSamples) : b.numSamples;
    const auto silenceNow = [&]() noexcept HBA_NONBLOCKING {
        releaseEndingBy(b, silenceAt, true, outMidi);
        flushAllActive(outMidi, silenceOffset);
        silencePending = false;
    };
    for (int i = 1; i < blockHitCount; ++i) {
        const BlockHit key = blockHits[static_cast<std::size_t>(i)];
        int j = i - 1;
        while (j >= 0 && blockHits[static_cast<std::size_t>(j)].beat > key.beat) {
            blockHits[static_cast<std::size_t>(j + 1)] = blockHits[static_cast<std::size_t>(j)];
            --j;
        }
        blockHits[static_cast<std::size_t>(j + 1)] = key;
    }
    // Two hits of one MIDI note at one sample (lanes can share a note) become one note: the louder velocity and the
    // longer length. Otherwise the host would see note-on, note-off, note-on at the same sample. The onboard kit plays
    // by lane, so each lane's drum still sounds, at its own velocity.
    const auto offsetOf = [&](const BlockHit& h) noexcept HBA_NONBLOCKING {
        return sampleOffsetOf(h.beat, b.rawStart, b.beatsPerSample, b.numSamples);
    };
    for (int i = 1; i < blockHitCount; ++i) {
        BlockHit& hit = blockHits[static_cast<std::size_t>(i)];
        const int offset = offsetOf(hit);
        for (int j = i - 1; j >= 0; --j) {
            BlockHit& kept = blockHits[static_cast<std::size_t>(j)];
            if (offsetOf(kept) != offset)
                break;
            if (kept.note != hit.note)
                continue;
            if (hit.strike > 0 && kept.strike > 0 && (!hit.drum || kept.lane == hit.lane)) {
                kept.strike = std::max(kept.strike, hit.strike);
                hit.strike = 0; // one sound: a lane's own two hits, or a chord's note doubled
            }
            if (kept.velocity == 0)
                continue;
            kept.velocity = std::max(kept.velocity, hit.velocity);
            kept.durBeats = std::max(kept.beat + kept.durBeats, hit.beat + hit.durBeats) - kept.beat;
            hit.velocity = 0;
            hit.mergedInto = j;
            break;
        }
    }
    for (int i = 0; i < blockHitCount; ++i) {
        BlockHit& hit = blockHits[static_cast<std::size_t>(i)];
        const int offset = offsetOf(hit);
        const int bias = evalVelBias(*b.params, hit.beat, hit.padOn, b.padY);
        if (hit.velocity == 0) {
            if (hit.strike > 0 && blockHits[static_cast<std::size_t>(hit.mergedInto)].sent)
                soundHit(hit, static_cast<int>(hit.strike) + bias, offset);
            continue;
        }
        if (silencePending && hit.beat >= silenceAt - kBeatEps)
            silenceNow();
        else if (silencePending && offset >= silenceOffset)
            continue; // it would start on the sample the silence lands on, and be cut there
        releaseEndingBy(b, hit.beat, false, outMidi);
        const int velocity = static_cast<int>(hit.velocity) + bias;
        const double onBeat = std::max(hit.beat, b.rawStart);
        hit.sent = triggerNote(hit.note, velocity, onBeat + std::max(0.03, hit.durBeats), offset, outMidi);
        if (hit.sent) {
            soundHit(hit, static_cast<int>(hit.strike) + bias, offset);
            recordSent(b, hit, offset, velocity);
        }
    }
    if (silencePending)
        silenceNow();
    releaseEndingBy(b, b.windowEnd - kBeatEps, true, outMidi);
    blockHitCount = 0;
}

void Engine::Impl::process(const Params& input, const Transport& transport, MidiEventBuffer& outMidi, float* left,
                           float* right, int numSamples, const AuxOutputs* aux) noexcept HBA_NONBLOCKING {
    hba::dsp::ScopedFlushDenormals ftz;
    outMidi.clear();
    sentCount = 0;
    if (numSamples <= 0)
        return;

    // The routes, read at the block's start: everything below plays the parameters as they move them.
    motionPlayback.startBlock(static_cast<double>(numSamples) / sampleRate);
    readModulation(input, routes, curves, transport.ppq, lastMotion, mod, controls, &motionPlayback);
    asSet = input;
    lastMotion = mod.motion;
    const Params& params = mod.played;
    auditionEnabled = params.on(ParamId::audition) && left != nullptr;
    playStrikes(params, outMidi);
    playKeys(params, transport, numSamples);

    const float flashDecay = static_cast<float>(std::exp(-static_cast<double>(numSamples) / (0.115 * sampleRate)));
    for (auto& f : laneFlashes)
        f = (f * flashDecay < 0.005f) ? 0.0f : (f * flashDecay);

    const double bpm = std::clamp(transport.bpm, 20.0, 400.0);
    const double beatsPerSample = bpm / 60.0 / sampleRate;
    const auto rateIdx = static_cast<std::size_t>(std::clamp(params.choice(ParamId::seqRate), 0, 2));
    const double baseRate = kSeqRateMultipliers[rateIdx];
    const auto mode = static_cast<EngineMode>(std::clamp(params.choice(ParamId::engineMode), 0, 1));
    const auto slicerStyle = static_cast<SlicerStyle>(std::clamp(params.choice(ParamId::slicerStyle), 0, 4));
    const auto quant = static_cast<Quantize>(std::clamp(params.choice(ParamId::sceneQuantize), 0, 3));
    const bool isDrum = (mode == EngineMode::drum);
    const int everyBars = kFillEveryBars[static_cast<std::size_t>(std::clamp(params.choice(ParamId::fillEvery), 0, 4))];

    const bool latchNow = params.on(ParamId::slicerLatch);
    if (wasSlicerLatch && !latchNow)
        latched = held;
    wasSlicerLatch = latchNow;
    lastEffectiveHeld = effectiveHeld(params);

    // What the pad surface is asked to do: touch, hold, or C4-F4 (60-65) when Pad MIDI is on.
    const bool midiPadActive = isDrum && params.on(ParamId::padMidi) && (midiPadHeld != 0u);
    const int reqProg = (midiPadActive && lastMidiPadProg >= 0)
                            ? std::clamp(lastMidiPadProg, 0, kPerfPadCount - 1)
                            : std::clamp(params.choice(ParamId::padProgram), 0, kPerfPadCount - 1);
    const bool reqEngaged = params.on(ParamId::padTouch) || params.on(ParamId::padHold) || midiPadActive;
    const float padX = std::clamp(params[ParamId::padX], 0.0f, 1.0f);
    const float padY = std::clamp(params[ParamId::padY], 0.0f, 1.0f);
    const int reqScene = std::clamp(params.choice(ParamId::scene), 0, kSceneCount - 1);

    const double rawPpq = transport.ppq; // may be negative during host pre-roll
    lastTransportPpq = rawPpq;
    lastLanePpq = rawPpq;
    playingState = transport.playing;

    // One clock for playback and switching: window time is the transport minus Shift, so the pattern's grid as it
    // sounds. The window follows the transport below beat 0 too, but nothing plays there except bar 0's own early
    // hits (kTimelineStart).
    const double shiftBeats = static_cast<double>(params[ParamId::shiftMs]) * 1.0e-3 * (bpm / 60.0);
    const double rawStart = rawPpq - shiftBeats;

    // A start, a jump or a loop the host said nothing of breaks the transport's continuity. Back round the loop it did
    // report, the song plays on.
    const int turns = wasPlaying ? loop.turns(rawPpq, expectedNextPpq) : 0;
    const double wentBack = turns * loop.length();
    const bool restarted = wasPlaying && loop.restarted(rawPpq, expectedNextPpq);
    const bool moved = run.moved(rawPpq - (expectedNextPpq - wentBack), bpm, transport.blockSeconds) && !restarted;
    const bool continuous = transport.playing && wasPlaying && !moved;
    if (continuous && turns > 0) {
        goBack(wentBack);
        passNow += turns;
        passesBehind = std::min(passesBehind + turns, kMaxPassesPerBlock);
    }
    const auto playedLoop = transport.playing ? transport.loop.from(rawPpq) : hba::dsp::SongLoop{};
    if (!continuous || !(playedLoop == loop))
        passesBehind = 0;
    loop = playedLoop;
    // While the transport is continuous, a block's window starts where the last one ended, so under tempo or Shift
    // automation every pattern instant belongs to exactly one block. Sample offsets stay relative to the block's own
    // start (rawStart) and clamp into it.
    const double windowStart = continuous ? nextWindowStart : rawStart;
    const double windowEnd = std::max(windowStart, rawStart + static_cast<double>(numSamples) * beatsPerSample);

    // A pad that starts sounding at window beat `beat`. Returns true when it silences what is sounding (Drop's
    // silence zone, the leftmost quarter of X); the caller does that in time order.
    const auto beginPad = [&](int program, double beat) noexcept HBA_NONBLOCKING {
        if (static_cast<PadProgram>(program) == PadProgram::repeat)
            beginRepeat(placeAt(beat), passNow + passAt(beat), baseRate, params.on(ParamId::fillNow), everyBars);
        return static_cast<PadProgram>(program) == PadProgram::drop && pads::dropIsSilence(padX);
    };

    // Scene switching: at once when stopped or when Scene Quantize is Instant (the boundary is the block's start),
    // otherwise on the next Scene Quantize step.
    const double qStep = quantizeStepBeats(quant);
    if (!transport.playing || qStep <= 0.0) {
        if (reqScene != currentScene) {
            prevScene = currentScene;
            currentScene = reqScene;
            sceneFromBeat = windowStart;
        }
        pendingSceneIdx = -1;
    } else if (reqScene != currentScene && reqScene != pendingSceneIdx) {
        pendingSceneIdx = reqScene;
        sceneSwitchBeat = nextStepAt(windowStart, qStep);
    } else if (reqScene == currentScene) {
        pendingSceneIdx = -1;
    }

    // Pad switching: at once when stopped; while playing, release at once and engage on the next 1/16.
    if (!transport.playing) {
        const bool newlyEngaged = reqEngaged && (!engaged || reqProg != activeProg);
        activeProg = reqProg;
        engaged = reqEngaged;
        pendingProg = -1;
        pendingEngage = false;
        if (newlyEngaged && beginPad(activeProg, windowStart))
            flushAllActive(outMidi, 0);
    } else {
        if (!reqEngaged) {
            engaged = false; // release at once, so letting go on beat 1 is tight
            pendingEngage = false;
            pendingProg = -1;
            activeProg = reqProg;
        } else if (!engaged || reqProg != activeProg) {
            if (!pendingEngage || pendingProg != reqProg) {
                pendingEngage = true;
                pendingProg = reqProg;
                padSwitchBeat = nextStepAt(windowStart, pads::kPadQuantizeBeats);
            }
        } else {
            pendingEngage = false;
            pendingProg = -1;
        }
    }

    if (mode != lastEngineMode || slicerStyle != lastSlicerStyle) {
        flushAllActive(outMidi, 0);
        clearDedupe();
        lastEngineMode = mode;
        lastSlicerStyle = slicerStyle;
    }
    if (!isDrum && slicerStyle != SlicerStyle::clipSlice && lastEffectiveHeld.count == 0)
        flushAllActive(outMidi, 0);

    const auto makeBlock = [&](bool padOn, int prog, double from, double to) noexcept HBA_NONBLOCKING {
        Block part;
        part.params = &params;
        part.hostStart = rawPpq;
        part.rawStart = rawStart;
        part.windowStart = from;
        part.windowEnd = to;
        part.beatsPerSample = beatsPerSample;
        part.numSamples = numSamples;
        part.program = static_cast<PadProgram>(std::clamp(prog, 0, kPerfPadCount - 1));
        part.padOn = padOn;
        part.rate = baseRate * ((padOn && part.program == PadProgram::rate) ? pads::rateMultiplier(padX) : 1.0);
        part.beatsPerMs = bpm / 60000.0 * part.rate;
        part.noteMap = static_cast<NoteMap>(std::clamp(params.choice(ParamId::noteMap), 0, kNoteMapCount - 1));
        // The Fill pad is fillNow; the Density pad replaces Density and Dynamics. Neither applies to MIDI Slicer.
        const bool drumPad = padOn && isDrum;
        part.fillNow = params.on(ParamId::fillNow) || (drumPad && part.program == PadProgram::fill);
        const bool densityPad = drumPad && part.program == PadProgram::density;
        part.density = densityPad ? padX : std::clamp(params[ParamId::density], 0.0f, 1.0f);
        part.dynamics = densityPad ? padY : std::clamp(params[ParamId::dynamics], 0.0f, 1.0f);
        part.velocity = std::clamp(params[ParamId::velocity], 0.0f, 2.0f);
        part.bpm = bpm;
        part.isDrum = isDrum;
        part.scene = std::clamp(currentScene, 0, kSceneCount - 1);
        part.padX = padX;
        part.padY = padY;
        return part;
    };

    // Position telemetry, on the window clock: the step of the pattern that is sounding. Before beat 0 the playhead
    // waits on bar 0, step 0.
    const auto updatePosition = [&](const Block& part, bool fillLive) noexcept HBA_NONBLOCKING {
        const double scaled = std::max(placeAt(windowStart), kTimelineStart) * part.rate;
        const auto absBar = static_cast<std::int64_t>(std::floor(scaled / 4.0));
        const double inBar = std::clamp(scaled - static_cast<double>(absBar) * 4.0, 0.0, 4.0);
        pos.absBar = absBar;
        pos.barInPattern = floorMod(absBar, patternBars(pattern()));
        pos.stepInBar = std::clamp(static_cast<int>(std::floor(inBar * 4.0)), 0, kStepsPerBar - 1);
        pos.fillLive = fillLive;
        pos.density = part.density;
        pos.dynamics = part.dynamics;
        pos.velocity = part.velocity;
        const SwingLatch* bar = swingLatched(absBar, passNow + passAt(windowStart), part.rate);
        pos.swing = bar != nullptr ? static_cast<float>(bar->swing) : params[ParamId::swing];
        pos.rate = static_cast<float>(part.rate);
        pos.beatInBar = static_cast<float>(inBar);
        pos.fillPad = part.padOn && part.isDrum && part.program == PadProgram::fill;
        pos.padX = part.padX;
        pos.padY = part.padY;
    };

    if (!transport.playing) {
        if (wasPlaying)
            flushAllActive(outMidi, 0);
        wasPlaying = false;
        centreBend(outMidi);
        updatePosition(makeBlock(engaged, activeProg, windowStart, windowEnd), false);
        endStrikes(numSamples, outMidi);
        outMidi.sort();
        renderAuditionAudio(params, left, right, numSamples, aux);
        return;
    }

    // A start or a jump: nothing carries over from before it, and a held Repeat loops from here.
    if (!continuous) {
        flushAllActive(outMidi, 0);
        clearDedupe();
        fillLatch = {};
        swingLatch = {};
        slicerCycle = std::numeric_limits<std::int64_t>::min();
        prevScene = currentScene;
        sceneFromBeat = std::numeric_limits<double>::lowest();
        passHeard = passNow + passAt(windowStart);
        if (engaged && static_cast<PadProgram>(activeProg) == PadProgram::repeat)
            beginRepeat(placeAt(windowStart), passHeard, baseRate, params.on(ParamId::fillNow), everyBars);
        // Pending switches fall on the next step after the new position, not on the beat they were due before.
        if (pendingSceneIdx >= 0 && qStep > 0.0)
            sceneSwitchBeat = nextStepAt(windowStart, qStep);
        if (pendingEngage)
            padSwitchBeat = nextStepAt(windowStart, pads::kPadQuantizeBeats);
    }
    if (startsBar(transport.ppq)) {
        ++barsHeard;
        heardPpq = transport.ppq;
    } else {
        heardPpq = std::max(heardPpq, transport.ppq);
    }
    wasPlaying = true;
    expectedNextPpq = transport.ppq + static_cast<double>(numSamples) * beatsPerSample;
    nextWindowStart = windowEnd;

    // Commit quantized scene and pad switches on their boundary.
    if (pendingSceneIdx >= 0 && windowEnd >= sceneSwitchBeat - kBeatEps) {
        prevScene = currentScene;
        currentScene = pendingSceneIdx;
        sceneFromBeat = sceneSwitchBeat;
        pendingSceneIdx = -1;
    }
    const bool engagedBefore = engaged;
    const int progBefore = activeProg;
    double padAt = windowStart; // where the pad takes over, when it commits in this block
    bool padCommitted = false;
    double silenceAt = std::numeric_limits<double>::max(); // where Drop silences what is sounding
    if (pendingEngage && windowEnd >= padSwitchBeat - kBeatEps) {
        activeProg = pendingProg >= 0 ? pendingProg : reqProg;
        engaged = true;
        pendingEngage = false;
        pendingProg = -1;
        padAt = std::max(windowStart, padSwitchBeat);
        padCommitted = true;
        if (beginPad(activeProg, padSwitchBeat))
            silenceAt = padAt;
    }

    const Block b = makeBlock(engaged, activeProg, windowStart, windowEnd);
    const auto syncRate = [&](double rate) noexcept HBA_NONBLOCKING {
        // The fill latches are keyed by bar in rate-scaled time, so a bar decided at one rate says nothing about the
        // bar with the same number at another.
        if (rate != lastBlockRate) {
            fillLatch = {};
            lastBlockRate = rate;
        }
    };

    // This block's notes, then every note-off in time order. When a pad commits inside the block, what played
    // before it (the pattern, or the previous program) keeps the part of the block before the switch point.
    blockHitCount = 0;
    if (padCommitted && padAt > windowStart) {
        const Block pre = makeBlock(engagedBefore, progBefore, windowStart, padAt);
        syncRate(pre.rate);
        playBlock(pre);
        const Block post = makeBlock(true, activeProg, padAt, windowEnd);
        syncRate(post.rate);
        playBlock(post);
    } else {
        syncRate(b.rate);
        playBlock(b);
    }
    {
        const double place = placeAt(windowStart);
        const auto absBar = static_cast<std::int64_t>(std::floor(place * b.rate / 4.0));
        updatePosition(b, isDrum && place >= kTimelineStart &&
                              fillActiveFor(pattern(), absBar, passNow + passAt(windowStart), b.fillNow, everyBars,
                                            (place + windowEnd - windowStart) * b.rate, b.beatsPerMs));
    }
    passHeard = passNow + passAt(windowEnd - 2.0 * kBeatEps);
    emitBlockHits(b, silenceAt, outMidi);

    bool bends = false;
    for (int m = 0; m < kMotionCount; ++m)
        bends = bends || motionSendOf(params, m) == MotionSend::pitchBend;
    // Late, the end of the loop's last pass sounds before its first beat does again.
    const double ccStart = passesBehind > 0 ? windowStart : kTimelineStart;
    if (!bends || windowEnd <= ccStart)
        centreBend(outMidi);

    // Continuous CC, expression lanes and XY -> CC, from beat 0 on.
    const auto thinIdx = static_cast<std::size_t>(std::clamp(params.choice(ParamId::ccThinMs), 0, 3));
    const double tickBeats = kCcThinMsValues[thinIdx] * 1.0e-3 * (bpm / 60.0);
    const double ccFrom = std::max(windowStart, ccStart);
    std::int64_t tickIdx = static_cast<std::int64_t>(std::ceil((ccFrom - kBeatEps) / tickBeats));
    for (int iter = 0; iter < 128; ++iter) {
        const double tickBeat = static_cast<double>(tickIdx) * tickBeats;
        if (tickBeat >= windowEnd - kBeatEps)
            break;
        if (tickBeat >= ccFrom - kBeatEps) {
            const int offset = sampleOffsetOf(tickBeat, rawStart, beatsPerSample, numSamples);
            const bool tickPadOn = (padCommitted && tickBeat < padAt - kBeatEps) ? engagedBefore : engaged;
            emitContinuousAt(params, placeAt(tickBeat), offset, outMidi, tickPadOn, padX, padY);
        }
        ++tickIdx;
    }

    endStrikes(numSamples, outMidi);
    outMidi.sort();

    renderAuditionAudio(params, left, right, numSamples, aux);
}

// The lanes struck from the editor: a note-on at the block's first sample, its note-off 120 ms later (counted in
// samples, so it ends while the transport is stopped too), and the audition kit's hit.
void Engine::Impl::playStrikes(const Params& params, MidiEventBuffer& outMidi) noexcept HBA_NONBLOCKING {
    const auto noteMap = static_cast<NoteMap>(std::clamp(params.choice(ParamId::noteMap), 0, kNoteMapCount - 1));
    const int scene = std::clamp(params.choice(ParamId::scene), 0, kSceneCount - 1);
    const Pattern& pat = groove.bank.scenes[static_cast<std::size_t>(scene)];
    for (int lane = 0; lane < kDrumLaneCount; ++lane) {
        Strike& strike = strikes[static_cast<std::size_t>(lane)];
        if (strike.pendingVelocity <= 0)
            continue;
        const int velocity = std::clamp(strike.pendingVelocity, 1, 127);
        strike.pendingVelocity = 0;
        const auto note = static_cast<std::int8_t>(
            effectiveLaneMidiNote(noteMap, lane, pat.lanes[static_cast<std::size_t>(lane)].midiNote));
        // Whatever sounds lets go first: this lane's last strike (its note may have been another), another lane's
        // strike on this note, or the sequencer's note on it (its own note-off would cut the strike short).
        if (strike.samplesLeft >= 0) {
            outMidi.pushCritical(MidiEvent::noteOff(0, 1, strike.note));
            strike.samplesLeft = -1;
        }
        endStrikesOn(note, 0, outMidi);
        for (auto& slot : active) {
            if (slot.active && slot.channel == 1 && slot.note == note) {
                outMidi.pushCritical(MidiEvent::noteOff(0, 1, slot.note));
                queueStab(slot.note, 0, 0);
                slot.active = false;
            }
        }
        strike.note = note;
        if (outMidi.push(MidiEvent::noteOn(0, 1, strike.note, velocity))) {
            strike.samplesLeft = static_cast<int>(std::lround(0.12 * sampleRate));
            if (auditionEnabled)
                strikeKit(lane, velocity);
            laneFlashes[static_cast<std::size_t>(lane)] = static_cast<float>(velocity) / 127.0f;
        }
    }
}

// A struck note sounding on `note` ends at `offset`, or earlier if its 120 ms run out first in this block.
void Engine::Impl::endStrikesOn(std::int8_t note, int offset, MidiEventBuffer& outMidi) noexcept HBA_NONBLOCKING {
    for (auto& strike : strikes) {
        if (strike.samplesLeft < 0 || strike.note != note)
            continue;
        outMidi.pushCritical(MidiEvent::noteOff(std::min(offset, strike.samplesLeft), 1, strike.note));
        strike.samplesLeft = -1;
    }
}

// The struck notes' 120 ms, counted after the block's hits had their say (samplesLeft runs from the block's start).
void Engine::Impl::endStrikes(int numSamples, MidiEventBuffer& outMidi) noexcept HBA_NONBLOCKING {
    for (auto& strike : strikes) {
        if (strike.samplesLeft < 0)
            continue;
        if (strike.samplesLeft < numSamples) {
            outMidi.pushCritical(MidiEvent::noteOff(strike.samplesLeft, 1, strike.note));
            strike.samplesLeft = -1;
        } else {
            strike.samplesLeft -= numSamples;
        }
    }
}

void Engine::Impl::releaseAll(MidiEventBuffer& outMidi) noexcept HBA_NONBLOCKING {
    outMidi.clear();
    sentCount = 0;
    blockHitCount = 0;
    flushAllActive(outMidi, 0);
    centreBend(outMidi);
    for (auto& strike : strikes) { // a struck pad's note ends here too
        if (strike.samplesLeft >= 0)
            outMidi.pushCritical(MidiEvent::noteOff(0, 1, strike.note));
        strike = {};
    }
    // Notes played in while bypassed are not played when Cutline comes back, and no key rolls on.
    keyEventCount = 0;
    for (auto& r : rollKeys)
        r.note = -1;
    clearAudio();
    wasPlaying = false; // the next block is a fresh start, not the continuation of the bypassed one
}

void Engine::Impl::clearAudio() noexcept HBA_NONBLOCKING {
    kitHitCount = 0;
    stabEventCount = 0;
    djPosition = 0.0;
    djLeft.reset();
    djRight.reset();
    stabs.reset();
    kit.reset();
}

void Engine::Impl::releaseAtNextBlock() noexcept HBA_NONBLOCKING {
    for (auto& strike : strikes) {
        strike.pendingVelocity = 0;
        strike.samplesLeft = std::min(strike.samplesLeft, 0);
    }
    expectedNextPpq = std::numeric_limits<double>::lowest(); // no block carries on from the last one
}

void Engine::Impl::silence() noexcept HBA_NONBLOCKING {
    releaseAtNextBlock();
    clearAudio();
    controls = {};
}

void Engine::Impl::renderAuditionAudio(const Params& params, float* left, float* right, int numSamples,
                                       const AuxOutputs* aux) noexcept HBA_NONBLOCKING {
    int nextStab = 0;
    const auto playStabs = [&](int until) noexcept HBA_NONBLOCKING {
        for (; nextStab < stabEventCount; ++nextStab) {
            const StabEvent& e = stabEvents[static_cast<std::size_t>(nextStab)];
            if (e.offset > until)
                return;
            if (e.note == kEveryStab)
                stabs.allNotesOff();
            else if (e.velocity > 0)
                stabs.noteOn(e.note, e.velocity);
            else
                stabs.noteOff(e.note);
        }
    };
    if (left == nullptr || numSamples <= 0) {
        playStabs(numSamples);
        stabEventCount = 0;
        return;
    }
    for (int i = 0; i < numSamples; ++i)
        left[i] = 0.0f;
    if (right != nullptr)
        for (int i = 0; i < numSamples; ++i)
            right[i] = 0.0f;
    if (aux != nullptr) {
        for (const auto& bus : *aux) {
            if (bus.left != nullptr)
                for (int i = 0; i < numSamples; ++i)
                    bus.left[i] = 0.0f;
            if (bus.right != nullptr)
                for (int i = 0; i < numSamples; ++i)
                    bus.right[i] = 0.0f;
        }
    }
    const bool enabled = params.on(ParamId::audition);
    const double targetGain = enabled ? hba::dsp::dbToGain(static_cast<double>(params[ParamId::auditionGain])) : 0.0;
    if (enabled || !stabs.isSilent()) {
        for (int i = 0; i < numSamples; ++i) {
            playStabs(i);
            float l = 0.0f, r = 0.0f;
            stabs.renderSampleLinear(targetGain, l, r);
            left[i] = right != nullptr ? l : l + r;
            if (right != nullptr)
                right[i] = r;
        }
    }
    playStabs(numSamples);
    stabEventCount = 0;
    // The kit, each hit started on its own sample. A mono output takes the kit's left and right summed, then halves
    // both.
    const BusSettings bus = busOf(params);
    float* const kitRight = right != nullptr ? right : left;
    const auto auxAt = [aux](int offset) noexcept HBA_NONBLOCKING {
        AuxOutputs sliced{};
        if (aux != nullptr) {
            for (std::size_t b = 0; b < sliced.size(); ++b) {
                const auto& dst = (*aux)[b];
                if (dst.left != nullptr && dst.right != nullptr)
                    sliced[b] = {dst.left + offset, dst.right + offset};
            }
        }
        return sliced;
    };
    int from = 0, taken = 0;
    for (; taken < kitHitCount; ++taken) {
        const KitHit& h = kitHits[static_cast<std::size_t>(taken)];
        if (h.delay >= numSamples)
            break;
        if (h.delay > from) {
            if (aux != nullptr) {
                const AuxOutputs sliced = auxAt(from);
                kit.render(bus, targetGain, left + from, kitRight + from, h.delay - from, &sliced);
            } else {
                kit.render(bus, targetGain, left + from, kitRight + from, h.delay - from);
            }
            from = h.delay;
        }
        if (enabled)
            kit.trigger(h.lane, h.voice, h.velocity, h.output);
    }
    if (aux != nullptr) {
        const AuxOutputs sliced = auxAt(from);
        kit.render(bus, targetGain, left + from, kitRight + from, numSamples - from, &sliced);
    } else {
        kit.render(bus, targetGain, left + from, kitRight + from, numSamples - from);
    }
    for (int i = taken; i < kitHitCount; ++i) {
        KitHit& later = kitHits[static_cast<std::size_t>(i - taken)];
        later = kitHits[static_cast<std::size_t>(i)];
        later.delay -= numSamples;
    }
    kitHitCount -= taken;

    // Drop's Y: the DJ filter, gliding to where Y is while Drop is engaged in Drums mode, and back to open when it
    // is not. Open, it is not in the path at all.
    const bool dropping = engaged && static_cast<PadProgram>(activeProg) == PadProgram::drop &&
                          params.choice(ParamId::engineMode) == static_cast<int>(EngineMode::drum);
    const double target = dropping ? pads::dropFilterPosition(params[ParamId::padY]) : 0.0;
    if (target != 0.0 || std::abs(djPosition) > 1.0e-4) {
        hba::dsp::SvfCoefs coefs{};
        for (int i = 0; i < numSamples; ++i) {
            djPosition = target + (djPosition - target) * djGlide;
            if ((i & 15) == 0)
                coefs = hba::dsp::SvfCoefs::make(pads::dropFilterHz(djPosition), pads::kDropQ, sampleRate);
            const double wet = std::min(1.0, std::abs(djPosition) * 25.0);
            const auto shape = [&](hba::dsp::SvfState& state, float x) noexcept HBA_NONBLOCKING {
                const double in = static_cast<double>(x);
                const double out = djPosition < 0.0 ? state.lowpass(coefs, in) : state.highpass(coefs, in);
                return static_cast<float>(in + wet * (out - in));
            };
            left[i] = shape(djLeft, left[i]);
            if (right != nullptr)
                right[i] = shape(djRight, right[i]);
        }
        if (target == 0.0 && std::abs(djPosition) <= 1.0e-4) {
            djPosition = 0.0;
            djLeft.reset();
            djRight.reset();
        }
    }
    if (right == nullptr)
        for (int i = 0; i < numSamples; ++i)
            left[i] *= 0.5f;
}

// The notes played in this block, as the Keys mode plays them in Drums mode (Pad MIDI's C4 to F4 excepted), then the
// Roll keys held: each rolls on from its last hit, at its rate at the tempo now.
void Engine::Impl::playKeys(const Params& params, const Transport& transport, int numSamples) noexcept HBA_NONBLOCKING {
    const auto keysMode = static_cast<KeysMode>(std::clamp(params.choice(ParamId::keysMode), 0, 5));
    const bool isDrum = params.choice(ParamId::engineMode) == static_cast<int>(EngineMode::drum);
    const KeysMode playing = isDrum ? keysMode : KeysMode::off;
    if (playing != lastKeysMode || playing != KeysMode::roll)
        for (auto& r : rollKeys)
            r.note = -1;
    lastKeysMode = playing;
    const int lane = std::clamp(params.choice(ParamId::keysLane), 0, kit::kVoiceCount - 1);
    const bool padNotes = params.on(ParamId::padMidi);
    const auto playsPad = [padNotes](int note) noexcept HBA_NONBLOCKING {
        return padNotes && note >= 60 && note < 60 + kPerfPadCount;
    };
    for (auto& r : rollKeys)
        if (playsPad(r.note)) // Pad MIDI turned on under a held key
            r.note = -1;
    const double bpm = std::clamp(transport.bpm, 20.0, 400.0);
    const double beatsPerSample = bpm / 60.0 / sampleRate;
    const auto noteMap = static_cast<NoteMap>(std::clamp(params.choice(ParamId::noteMap), 0, kNoteMapCount - 1));
    const Pattern& pat = pattern();

    const auto flash = [this](int l, int velocity) noexcept HBA_NONBLOCKING {
        float& f = laneFlashes[static_cast<std::size_t>(l)];
        f = std::max(f, static_cast<float>(velocity) / 127.0f);
    };
    const auto strikeVoice = [&](int l, const kit::Voice& voice, int velocity, int offset) noexcept HBA_NONBLOCKING {
        if (!auditionEnabled)
            return;
        queueKit(l, voice, static_cast<double>(std::clamp(velocity, 1, 127)) / 127.0, offset);
        flash(l, velocity);
    };
    // The Keys lane as this hit plays it, through its routes, like a hit of the pattern's.
    const auto laneVoice = [&](int velocity) noexcept HBA_NONBLOCKING {
        hitRandom = hitRandom * 1664525u + 1013904223u;
        const double random = static_cast<double>(hitRandom >> 8) / static_cast<double>(1u << 24) * 2.0 - 1.0;
        const double v = static_cast<double>(std::clamp(velocity, 1, 127)) / 127.0;
        return voiceAtHit(asSet, routes, mod.sources, lane, v, random);
    };

    // Each Roll key's hits due before `until`, a sample of this block: a key event plays after the hits before it,
    // so a release mid-block keeps them whatever the host's buffer size.
    const auto rollUntil = [&](double until) noexcept HBA_NONBLOCKING {
        for (auto& r : rollKeys) {
            if (r.note < 0)
                continue;
            const double step = keys::rollBeats(r.note) / beatsPerSample;
            for (int guard = 0; guard < 256 && r.next < until; ++guard) {
                strikeVoice(lane, laneVoice(r.velocity), r.velocity, static_cast<int>(std::max(0.0, r.next)));
                r.next += step;
            }
        }
    };

    for (int i = 0; i < keyEventCount; ++i) {
        const KeyEvent& e = keyEvents[static_cast<std::size_t>(i)];
        const int offset = std::clamp(e.offset, 0, std::max(0, numSamples - 1));
        rollUntil(static_cast<double>(offset));
        if (playing == KeysMode::off || playsPad(e.note))
            continue;
        if (e.velocity <= 0) {
            for (auto& r : rollKeys)
                if (r.note == e.note)
                    r.note = -1;
            continue;
        }
        switch (playing) {
        case KeysMode::off:
            break;
        case KeysMode::lanes:
            for (int l = 0; l < kDrumLaneCount; ++l)
                if (effectiveLaneMidiNote(noteMap, l, pat.lanes[static_cast<std::size_t>(l)].midiNote) == e.note) {
                    if (auditionEnabled)
                        strikeKit(l, e.velocity, offset);
                    flash(l, e.velocity);
                }
            break;
        case KeysMode::pitch:
            strikeVoice(lane, keys::transposed(laneVoice(e.velocity), keys::semitones(e.note)), e.velocity, offset);
            break;
        case KeysMode::rnd:
            strikeVoice(lane, keys::varied(laneVoice(e.velocity), e.note), e.velocity, offset);
            break;
        case KeysMode::flam: {
            const int grace = std::max(1, static_cast<int>(std::lround(e.velocity * keys::kFlamGrace)));
            const int spacing = static_cast<int>(std::lround(keys::flamMs(e.note) * 1.0e-3 * sampleRate));
            strikeVoice(lane, laneVoice(grace), grace, offset);
            strikeVoice(lane, laneVoice(e.velocity), e.velocity, offset + spacing);
            break;
        }
        case KeysMode::roll: {
            strikeVoice(lane, laneVoice(e.velocity), e.velocity, offset);
            // The next hit: on the roll's grid while the transport plays, a step after this one when it is stopped.
            const double step = keys::rollBeats(e.note);
            double next = static_cast<double>(offset) + step / beatsPerSample;
            if (transport.playing) {
                const double at = transport.loop.from(transport.ppq)
                                      .place(transport.ppq + static_cast<double>(offset) * beatsPerSample);
                const double grid = std::floor(at / step + 1.0e-6) * step + step;
                next = static_cast<double>(offset) + (grid - at) / beatsPerSample;
            }
            RollKey* slot = &rollKeys[0];
            for (auto& r : rollKeys) {
                if (r.note == e.note || r.note < 0) {
                    slot = &r;
                    break;
                }
            }
            *slot = {e.note, e.velocity, next};
            break;
        }
        }
    }
    keyEventCount = 0;

    rollUntil(static_cast<double>(numSamples));
    for (auto& r : rollKeys)
        if (r.note >= 0)
            r.next -= static_cast<double>(numSamples);
}

Engine::Engine() : impl_(std::make_unique<Impl>()) { impl_->prepare(48000.0); }
Engine::~Engine() = default;

void Engine::prepare(double sampleRate, int /*maxBlockSize*/) { impl_->prepare(sampleRate); }
double Engine::auditionTailSeconds(const Params& params, const ModRoutes& routes) noexcept {
    const auto [low, high] = ModMatrix::ends(params, routes);
    double longest = StabSynth::tailSeconds();
    for (int lane = 0; lane < kit::kVoiceCount; ++lane)
        for (const Params* end : {&low, &high})
            longest = std::max(longest, kit::tailSeconds(readVoice(*end, lane)));
    return longest + DrumKit::kBusRingSeconds;
}
void Engine::reset() noexcept HBA_NONBLOCKING { impl_->reset(); }
void Engine::setMotionCurves(const MotionCurves& curves) noexcept HBA_NONBLOCKING { impl_->curves = curves; }
void Engine::setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING { impl_->routes = routes; }
void Engine::strikeLane(int lane, int velocity) noexcept HBA_NONBLOCKING {
    if (lane >= 0 && lane < kDrumLaneCount)
        impl_->strikes[static_cast<std::size_t>(lane)].pendingVelocity = std::clamp(velocity, 1, 127);
}
void Engine::setGroove(const GrooveState& groove) noexcept HBA_NONBLOCKING {
    impl_->groove = groove;
    ++impl_->grooveRevision;
}
GrooveState& Engine::grooveStorage() noexcept HBA_NONBLOCKING { return impl_->groove; }
void Engine::grooveChanged() noexcept HBA_NONBLOCKING { ++impl_->grooveRevision; }

void Engine::inputNoteOn(int midiNote, int velocity, double ppq, int offset) noexcept HBA_NONBLOCKING {
    if (impl_->keyEventCount < kMaxKeyEvents)
        impl_->keyEvents[static_cast<std::size_t>(impl_->keyEventCount++)] = {midiNote, std::max(1, velocity), offset};
    if (midiNote >= 60 && midiNote < 60 + kPerfPadCount) {
        const int p = midiNote - 60;
        impl_->midiPadHeld |= static_cast<std::uint8_t>(1u << static_cast<unsigned>(p));
        impl_->lastMidiPadProg = p;
    }
    if (impl_->held.count == 0)
        impl_->latched.clear();
    impl_->physicalHeld.push(midiNote, velocity);
    impl_->held.push(midiNote, velocity);
    impl_->latched.push(midiNote, velocity);
    impl_->recordClipNoteOn(midiNote, velocity, ppq);
}

void Engine::inputNoteOff(int midiNote, double ppq, int offset) noexcept HBA_NONBLOCKING {
    if (impl_->keyEventCount < kMaxKeyEvents) {
        impl_->keyEvents[static_cast<std::size_t>(impl_->keyEventCount++)] = {midiNote, 0, offset};
    } else { // a full block still ends the key: its queued note-ons become note-offs, and its roll stops
        for (int i = 0; i < impl_->keyEventCount; ++i)
            if (impl_->keyEvents[static_cast<std::size_t>(i)].note == midiNote)
                impl_->keyEvents[static_cast<std::size_t>(i)].velocity = 0;
        for (auto& r : impl_->rollKeys)
            if (r.note == midiNote)
                r.note = -1;
    }
    if (midiNote >= 60 && midiNote < 60 + kPerfPadCount) {
        const int p = midiNote - 60;
        impl_->midiPadHeld = static_cast<std::uint8_t>(impl_->midiPadHeld & ~(1u << static_cast<unsigned>(p)));
        if (impl_->midiPadHeld == 0u) {
            impl_->lastMidiPadProg = -1;
        } else if (impl_->lastMidiPadProg == p) {
            for (int i = 0; i < kPerfPadCount; ++i) {
                if ((impl_->midiPadHeld & (1u << static_cast<unsigned>(i))) != 0u) {
                    impl_->lastMidiPadProg = i;
                    break;
                }
            }
        }
    }
    impl_->physicalHeld.remove(midiNote);
    if (!impl_->sustainDown)
        impl_->held.remove(midiNote);
    impl_->recordClipNoteOff(midiNote, ppq);
}

void Engine::inputSustain(bool down) noexcept HBA_NONBLOCKING {
    impl_->sustainDown = down;
    if (!down)
        impl_->held = impl_->physicalHeld;
}

void Engine::inputModWheel(int value) noexcept HBA_NONBLOCKING {
    impl_->controls.modWheel = static_cast<double>(std::clamp(value, 0, 127)) / 127.0;
}

void Engine::inputPitchBend(int value14) noexcept HBA_NONBLOCKING {
    impl_->controls.pitchBend = static_cast<double>(std::clamp(value14, 0, 16383) - 8192) / 8192.0;
}

void Engine::inputControls(const PlayedControls& controls) noexcept HBA_NONBLOCKING { impl_->controls = controls; }

void Engine::inputAllNotesOff() noexcept HBA_NONBLOCKING {
    impl_->physicalHeld.clear();
    impl_->held.clear();
    impl_->latched.clear();
    impl_->midiPadHeld = 0;
    impl_->lastMidiPadProg = -1;
    impl_->sustainDown = false;
    impl_->keyEventCount = 0; // a note-on earlier in the block would start a roll nothing ends
    for (auto& r : impl_->rollKeys)
        r.note = -1;
}

void Engine::process(const Params& params, const Transport& transport, MidiEventBuffer& outMidi, float* left,
                     float* right, int numSamples) noexcept HBA_NONBLOCKING {
    impl_->process(params, transport, outMidi, left, right, numSamples);
}

void Engine::process(const Params& params, const Transport& transport, MidiEventBuffer& outMidi, float* left,
                     float* right, int numSamples, const AuxOutputs& aux) noexcept HBA_NONBLOCKING {
    impl_->process(params, transport, outMidi, left, right, numSamples, &aux);
}

void Engine::releaseAll(MidiEventBuffer& outMidi) noexcept HBA_NONBLOCKING { impl_->releaseAll(outMidi); }

void Engine::silence() noexcept HBA_NONBLOCKING {
    inputAllNotesOff();
    impl_->silence();
}

std::span<const SentNote> Engine::sentNotes() const noexcept HBA_NONBLOCKING {
    return {impl_->sent.data(), static_cast<std::size_t>(impl_->sentCount)};
}

PlayPosition Engine::position() const noexcept HBA_NONBLOCKING { return impl_->pos; }
const SlicerPlan& Engine::slicerPlan() const noexcept HBA_NONBLOCKING { return impl_->slicerPlanData; }
std::uint32_t Engine::slicerPlanRevision() const noexcept HBA_NONBLOCKING { return impl_->slicerPlanRevision; }
HeldNotes Engine::activeHeldNotes() const noexcept HBA_NONBLOCKING { return impl_->lastEffectiveHeld; }
int Engine::activeScene() const noexcept HBA_NONBLOCKING { return impl_->currentScene; }
int Engine::pendingScene() const noexcept HBA_NONBLOCKING { return impl_->pendingSceneIdx; }
int Engine::activePadProgram() const noexcept HBA_NONBLOCKING { return impl_->activeProg; }
int Engine::pendingPadProgram() const noexcept HBA_NONBLOCKING { return impl_->pendingProg; }
bool Engine::padEngaged() const noexcept HBA_NONBLOCKING { return impl_->engaged; }
std::uint8_t Engine::midiPadMask() const noexcept HBA_NONBLOCKING { return impl_->midiPadHeld; }
int Engine::capturedClipCount() const noexcept HBA_NONBLOCKING { return impl_->capturedCount; }
double Engine::hostPpq() const noexcept HBA_NONBLOCKING { return impl_->lastLanePpq; }
const ModReading& Engine::modulation() const noexcept HBA_NONBLOCKING { return impl_->mod; }
std::array<float, kDrumLaneCount> Engine::laneHitFlashes() const noexcept HBA_NONBLOCKING { return impl_->laneFlashes; }
bool Engine::isPlaying() const noexcept HBA_NONBLOCKING { return impl_->playingState; }

std::uint64_t Engine::activeNotesLowMask() const noexcept HBA_NONBLOCKING {
    std::uint64_t mask = 0;
    for (const auto& s : impl_->active) {
        if (s.active && s.note >= 0 && s.note < 64)
            mask |= (std::uint64_t{1} << static_cast<unsigned>(s.note));
    }
    return mask;
}

std::uint64_t Engine::activeNotesHighMask() const noexcept HBA_NONBLOCKING {
    std::uint64_t mask = 0;
    for (const auto& s : impl_->active) {
        if (s.active && s.note >= 64)
            mask |= (std::uint64_t{1} << static_cast<unsigned>(s.note - 64));
    }
    return mask;
}

} // namespace cl
