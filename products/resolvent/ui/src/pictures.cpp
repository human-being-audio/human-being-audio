// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "pictures.h"

#include <hba/core/note_name.h>
#include <hba/kit/page.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/pitch.h>
#include <hba/dsp/svf_response.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <numeric>

namespace cn::ui {

float gridHz(int index) {
    const float u = static_cast<float>(std::clamp(index, 0, kCurvePoints - 1)) / static_cast<float>(kCurvePoints - 1);
    return kFreqAxis.value(u);
}

float mapPitch(int index) {
    const float u = static_cast<float>(std::clamp(index, 0, kMapPoints - 1)) / static_cast<float>(kMapPoints - 1);
    return kMapLow + u * (kMapHigh - kMapLow);
}

std::string hzText(double hz) {
    char buf[32];
    if (hz >= 1000.0)
        std::snprintf(buf, sizeof buf, "%.2f kHz", hz / 1000.0);
    else
        std::snprintf(buf, sizeof buf, "%.0f Hz", hz);
    return buf;
}

std::string pct(double v) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d%%", static_cast<int>(std::lround(v * 100.0)));
    return buf;
}

std::string noteText(double midi) {
    const int note = static_cast<int>(std::lround(midi));
    const double cents = 100.0 * (midi - note);
    std::string out = hba::core::midiNoteName(note, false);
    if (std::abs(cents) >= 1.0) {
        char buf[16];
        std::snprintf(buf, sizeof buf, " %+.0f\xc2\xa2", cents);
        out += buf;
    }
    return out;
}

std::string pitchClassText(int pitchClass) {
    return std::string(choices::root[static_cast<std::size_t>(((pitchClass % 12) + 12) % 12)]);
}

float spectrumAt(const std::array<float, Visuals::kSpectrumBands>& bands, float hz) {
    // The host's analyser: kSpectrumBands bands from 20 Hz to 20 kHz, each read at its middle.
    const float pos = std::log(std::max(hz, 1.0f) / kAnalysisLowHz) / std::log(kAnalysisHighHz / kAnalysisLowHz) *
                          static_cast<float>(Visuals::kSpectrumBands) -
                      0.5f;
    const int i0 = std::clamp(static_cast<int>(std::floor(pos)), 0, Visuals::kSpectrumBands - 1);
    const int i1 = std::min(i0 + 1, Visuals::kSpectrumBands - 1);
    const float f = std::clamp(pos - static_cast<float>(i0), 0.0f, 1.0f);
    return bands[static_cast<std::size_t>(i0)] * (1.0f - f) + bands[static_cast<std::size_t>(i1)] * f;
}

float binsAt(const std::array<float, kSpectrumBins>& bins, float hz) {
    // The engine's spectrum: kSpectrumBins bands across the pictures' axis, each read at its middle.
    const float pos = kFreqAxis.unit(hz) * static_cast<float>(kSpectrumBins) - 0.5f;
    const int i0 = std::clamp(static_cast<int>(std::floor(pos)), 0, kSpectrumBins - 1);
    const int i1 = std::min(i0 + 1, kSpectrumBins - 1);
    const float f = std::clamp(pos - static_cast<float>(i0), 0.0f, 1.0f);
    return bins[static_cast<std::size_t>(i0)] * (1.0f - f) + bins[static_cast<std::size_t>(i1)] * f;
}

// The target in a few words: "A Minor", "C2 harmonics", "Held: C E G", "Sidechain".
std::string targetLine(const Context& ctx) {
    const auto& e = ctx.model.visuals().engine;
    const auto target = static_cast<Target>(choiceOf(ctx, ParamId::target));
    if (target == Target::sidechain)
        return e.toneCount > 0 ? "Sidechain  " + std::to_string(e.toneCount) + " tones" : std::string("Sidechain");
    if (e.lowestHeld >= 0) {
        if (target == Target::harmonics)
            return "Harmonics of " + noteText(e.lowestHeld);
        std::string held = "Held:";
        for (int pc = 0; pc < 12; ++pc)
            if (((e.heldClasses >> pc) & 1u) != 0u)
                held += " " + pitchClassText(pc);
        return held;
    }
    const int root = choiceOf(ctx, ParamId::root);
    if (target == Target::harmonics)
        return "Harmonics of " + pitchClassText(root) + std::to_string(choiceOf(ctx, ParamId::octave) + 1);
    return notesLine(ctx);
}

std::string notesLine(const Context& ctx) {
    const int root = choiceOf(ctx, ParamId::root);
    if (choiceOf(ctx, ParamId::notes) < choices::kCustomNotes)
        return pitchClassText(root) + " " + hba::kit::choiceName(ctx, static_cast<int>(ParamId::notes));
    const std::uint16_t set = law::customSet(ctx.model.get(ParamId::customNotes));
    std::string out = "Custom:";
    for (int step = 0; step < 12; ++step)
        if (((set >> step) & 1u) != 0u)
            out += " " + pitchClassText(root + step);
    return out;
}

std::string playsText(const Pictures& p, float pitch) {
    const auto& col = p.map[static_cast<std::size_t>(std::clamp(
        static_cast<int>(std::lround(kMapAxis.unit(pitch) * static_cast<float>(kMapPoints - 1))), 0, kMapPoints - 1))];
    std::array<std::size_t, law::kMaxShares> order{};
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::stable_sort(order.begin(), order.begin() + col.count,
                     [&](std::size_t a, std::size_t b) { return col.share[a] > col.share[b]; });
    std::string out = noteText(static_cast<double>(pitch)) + " plays";
    for (int i = 0; i < col.count && i < 3; ++i) {
        const std::size_t s = order[static_cast<std::size_t>(i)];
        out += (i == 0 ? " " : ", ") + noteText(col.pitch[s]);
        if (col.count > 1)
            out += " " + pct(col.share[s]);
    }
    return out;
}

Pictures Pictured::compute(const Params& p, law::Held held, double bendSt, double sr, double bpm,
                           const TelemetrySnapshot* heard) {
    Pictures out;
    out.target = static_cast<Target>(p.choice(ParamId::target));
    out.classes = law::targetClasses(p, held);
    out.rootClass = law::targetRootClass(p, held);
    out.pivotHz = law::pivotHz(p, held);
    out.bendSt = bendSt;
    out.expressive = heard != nullptr && heard->expressive;
    const double top = std::min(0.46 * sr, 20000.0);
    if (out.target == Target::sidechain || out.expressive) {
        out.tones.count = 0;
        if (heard != nullptr)
            for (int i = 0; i < heard->toneCount; ++i)
                out.tones.add(heard->tone[static_cast<std::size_t>(i)].hz,
                              heard->tone[static_cast<std::size_t>(i)].weight);
    } else {
        law::targetTones(p, held, bendSt, top, out.tones);
    }
    const bool guard = p.flag(ParamId::guard);
    const auto guardHz = static_cast<double>(p[ParamId::guardHz]);
    if (guard && out.target != Target::sidechain)
        law::keepAboveGuard(out.tones, guardHz, sr);

    out.morph = std::clamp(static_cast<double>(p[ParamId::morph]), 0.0, 1.0);
    out.reach = std::max(static_cast<double>(p[ParamId::reach]), 0.05);
    out.shift = static_cast<double>(p[ParamId::shift]);
    out.stretch = static_cast<double>(p[ParamId::stretch]);
    for (int i = 0; i < kMapPoints; ++i) {
        const double m = static_cast<double>(mapPitch(i));
        const double hz = hba::dsp::midiToHz(m);
        auto& col = out.map[static_cast<std::size_t>(i)];
        if (guard && !law::aboveGuard(hz, guardHz, sr)) {
            col.count = 1;
            col.pitch[0] = static_cast<float>(m);
            col.share[0] = 1.0f;
            continue;
        }
        const auto shares = law::sharesOf(hz, out.tones, out.reach);
        col.count = shares.count;
        for (int s = 0; s < shares.count; ++s) {
            const auto& sh = shares.share[static_cast<std::size_t>(s)];
            const double toward = law::semitonesBetween(hz, static_cast<double>(sh.hz));
            const double ratio = law::playedRatio(hz, toward, out.morph, out.shift, out.stretch, out.pivotHz);
            // Shift or Stretch can carry a share under the guard, where the engine drops it.
            const double kept = guard ? law::guardKeeps(hz, hz * ratio, guardHz, sr) : 1.0;
            col.pitch[static_cast<std::size_t>(s)] = static_cast<float>(m + 12.0 * std::log2(ratio));
            col.share[static_cast<std::size_t>(s)] = static_cast<float>(sh.energy * kept);
        }
    }

    {
        // The root's lane in the octave the Field's Root handle rides (C5..B5), where its partial lands.
        const double lane = hba::dsp::midiToHz(72.0 + out.rootClass);
        double base = lane, nearest = 1.0e9;
        for (int i = 0; i < out.tones.count; ++i) {
            const auto hz = static_cast<double>(out.tones.tone[static_cast<std::size_t>(i)].hz);
            if (const double d = std::abs(law::semitonesBetween(lane, hz)); d < nearest) {
                nearest = d;
                base = hz;
            }
        }
        out.stackBaseHz = base;
        out.bloomSec = static_cast<double>(p[ParamId::bloom]) * 0.001;
        out.strumSec = static_cast<double>(p[ParamId::strum]) * 0.001;
        out.driftCents = static_cast<double>(p[ParamId::drift]);
        const double stack = static_cast<double>(p[ParamId::stack]);
        const auto& voicing = law::kVoicings[static_cast<std::size_t>(
            std::clamp(p.choice(ParamId::voicing), 0, static_cast<int>(law::kVoicings.size()) - 1))];
        const int octaves = p.choice(ParamId::stackRegister) - 1;
        out.voices[0] = {0.0, 1.0, 0.0, 0.0, 0};
        out.voiceCount = 1;
        if (stack > 0.0 && out.tones.count > 0) {
            for (int v = 0; v < voicing.count; ++v) {
                const double hz =
                    law::voiceHz(base, voicing.semitones[static_cast<std::size_t>(v)] + 12.0 * octaves, out.tones);
                bool taken = hz <= 0.0;
                for (int k = 1; k < out.voiceCount && !taken; ++k)
                    taken = std::abs(out.voices[static_cast<std::size_t>(k)].semitones -
                                     law::semitonesBetween(base, hz)) < 1.0e-6;
                if (taken)
                    continue;
                out.voices[static_cast<std::size_t>(out.voiceCount++)] = {
                    law::semitonesBetween(base, hz), 0.0, law::voicePan(v + 1, static_cast<double>(p[ParamId::spread])),
                    law::strumAt(v + 1, out.strumSec), v + 1};
            }
        }
        // As the mover plays them: each its weight (and Shade), over all the weights' energy.
        if (out.voiceCount > 1) {
            const double partial = law::stackPartialWeight(stack), voice = law::stackVoiceWeight(stack);
            double energy = partial * partial;
            for (int k = 1; k < out.voiceCount; ++k)
                energy += voice * voice;
            const double each = 1.0 / std::sqrt(energy);
            out.voices[0].level = partial * each;
            for (int k = 1; k < out.voiceCount; ++k) {
                auto& v = out.voices[static_cast<std::size_t>(k)];
                v.level = voice * law::shadeGain(v.semitones, static_cast<double>(p[ParamId::shade])) * each;
            }
        }
    }

    out.echoSeconds = law::playedEchoSeconds(p.choice(ParamId::echoTime), bpm, sr);
    out.send = std::clamp(static_cast<double>(p[ParamId::echo]), 0.0, 1.0);
    out.feedback = std::clamp(static_cast<double>(p[ParamId::feedback]), 0.0, 0.9);
    out.echoTilt = std::clamp(static_cast<double>(p[ParamId::echoTilt]), -12.0, 12.0);
    out.climb = static_cast<double>(p[ParamId::climb]);
    out.ping = std::clamp(static_cast<double>(p[ParamId::pingPong]), 0.0, 1.0);
    // The loop as the engine runs it (engine.cpp, echoSample) for a centred sound of unit level: Ping-Pong sends the
    // mono sum (L + R) / sqrt 2 to the left only, and crosses what goes round; each pass is Feedback's level, Echo
    // Tilt's slope (law::echoTiltDb, the louder end at 0 dB) and Climb. With no send the repeats are drawn as they
    // would sound at full send, for their shape.
    const double send = out.send > 1.0e-6 ? out.send : 1.0;
    const double p1 = out.ping;
    double l = send * ((1.0 - p1) + p1 * std::sqrt(2.0));
    double r = send * (1.0 - p1);
    const double slope = -std::abs(out.echoTilt);
    const auto toDb = [](double g) { return hba::dsp::gainToDb(std::max(std::abs(g), 1.0e-12)); };
    // Where the root's partial is heard on each repeat. The echo is fed the main path's move of it (Morph toward
    // its largest share, then Shift and Stretch); every pass then resolves it toward its target by Resolve and climbs
    // by Climb (engine.cpp, echoFrame).
    const double resolve = std::clamp(static_cast<double>(p[ParamId::resolve]), 0.0, 1.0);
    const auto moved = [&](double hz, double morph, double shiftSt, double stretch) {
        const auto shares = law::sharesOf(hz, out.tones, out.reach);
        double toward = 0.0, largest = -1.0;
        for (int s = 0; s < shares.count; ++s)
            if (const auto& sh = shares.share[static_cast<std::size_t>(s)]; sh.share > largest) {
                largest = sh.share;
                toward = law::semitonesBetween(hz, static_cast<double>(sh.hz));
            }
        return hz * law::playedRatio(hz, toward, morph, shiftSt, stretch, out.pivotHz);
    };
    out.echoInHz = moved(out.stackBaseHz, out.morph, out.shift, out.stretch);
    double repeatHz = moved(out.echoInHz, resolve, out.climb, 0.0);
    out.repeatCount = 0;
    for (int k = 1; k <= kMaxRepeats; ++k) {
        Repeat rep;
        rep.seconds = out.echoSeconds * k;
        rep.leftDb = toDb(l);
        rep.rightDb = toDb(r);
        rep.louderDb = std::max(rep.leftDb, rep.rightDb);
        rep.quieterDb = rep.louderDb + slope * k;
        rep.pitchSt = law::semitonesBetween(out.echoInHz, repeatHz);
        rep.side = rep.leftDb > rep.rightDb + 1.0 ? 1 : rep.rightDb > rep.leftDb + 1.0 ? 2 : 0;
        if (rep.louderDb < static_cast<double>(kRepeatFloorDb))
            break;
        out.repeats[static_cast<std::size_t>(out.repeatCount++)] = rep;
        repeatHz = moved(repeatHz, resolve, out.climb, 0.0);
        const double nl = out.feedback * ((1.0 - p1) * l + p1 * r);
        const double nr = out.feedback * ((1.0 - p1) * r + p1 * l);
        l = nl;
        r = nr;
    }

    out.guard = p.flag(ParamId::guard);
    out.sampleRate = sr;
    out.guardHz = law::clampGuardHz(static_cast<double>(p[ParamId::guardHz]), sr);
    out.guardSplitHz = law::guardSplitHz(out.guardHz, sr);
    out.tilt = std::clamp(static_cast<double>(p[ParamId::tilt]), -12.0, 12.0);
    for (int i = 0; i < kCurvePoints; ++i) {
        const double mag = std::abs(hba::dsp::response::tiltResponse(static_cast<double>(gridHz(i)), out.tilt, sr));
        out.tiltDb[static_cast<std::size_t>(i)] = static_cast<float>(hba::dsp::gainToDb(std::max(mag, 1.0e-6)));
    }
    return out;
}

void Pictured::refresh() {
    const Params played = ctx_.model.playedParams();
    const Params& rest = ctx_.model.restParams();
    const auto& e = ctx_.model.visuals().engine;
    const double sr = ctx_.model.sampleRate();
    const double bpm = std::clamp(static_cast<double>(e.bpm), 20.0, 999.0);
    const law::Held held = e.lowestHeld >= 0 ? law::Held{e.heldClasses, e.lowestHeld} : law::Held{};
    const bool heard = e.expressive || static_cast<Target>(played.choice(ParamId::target)) == Target::sidechain;
    Key k;
    for (float v : played.values)
        k(v);
    for (float v : rest.values)
        k(v);
    k(sr)(bpm)(static_cast<double>(held.classes))(static_cast<double>(held.lowest))(e.bendSemitones);
    k(e.expressive ? 1.0 : 0.0);
    if (heard) {
        k(static_cast<double>(e.toneCount));
        for (int i = 0; i < e.toneCount; ++i)
            k(std::round(e.tone[static_cast<std::size_t>(i)].hz * 4.0f))(e.tone[static_cast<std::size_t>(i)].weight);
    }
    const std::uint64_t h = k.value();
    if (valid_ && h == lastHash_)
        return;
    lastHash_ = h;
    key_ = k.asFloat();
    now_ = compute(played, held, static_cast<double>(e.bendSemitones), sr, bpm, &e);
    rest_ = compute(rest, held, static_cast<double>(e.bendSemitones), sr, bpm, &e);
    valid_ = true;
}

void TargetHand::grab(const Pictures& now) {
    root_ = ((now.rootClass % 12) + 12) % 12;
    set_ = static_cast<std::uint16_t>(law::rotateClasses(now.classes, 12 - root_) | 1u);
}

void TargetHand::write(ParamId id, float value) {
    auto& m = ctx_.model;
    if (m.get(id) == value)
        return;
    bool begun = false;
    for (int i = 0; i < opened_; ++i)
        begun = begun || open_[static_cast<std::size_t>(i)] == id;
    if (!begun && opened_ < static_cast<int>(open_.size())) {
        if (opened_ == 0)
            m.begin(id);
        else
            m.beginJoined(id);
        open_[static_cast<std::size_t>(opened_++)] = id;
    }
    m.set(id, value);
}

void TargetHand::notes(int root, std::uint16_t set) {
    set = static_cast<std::uint16_t>((set & 0x0fffu) | 1u);
    ctx_.model.letGoOfHeld();
    write(ParamId::root, static_cast<float>(((root % 12) + 12) % 12));
    // A named set leaves Custom Notes as it was: choosing Custom again brings back the player's own.
    const int choice = law::notesChoiceOf(set);
    if (choice == choices::kCustomNotes)
        write(ParamId::customNotes, static_cast<float>(set));
    write(ParamId::notes, static_cast<float>(choice));
}

void TargetHand::fundamental(int midi) {
    ctx_.model.letGoOfHeld();
    const int note = std::clamp(midi, 24, 83);
    write(ParamId::root, static_cast<float>(note % 12));
    write(ParamId::octave, static_cast<float>(note / 12 - 2));
}

void TargetHand::finish() {
    for (int i = opened_ - 1; i >= 0; --i)
        ctx_.model.end(open_[static_cast<std::size_t>(i)]);
    opened_ = 0;
}

void TargetHand::toggle(const Pictures& now, int pitchClass) {
    const int pc = ((pitchClass % 12) + 12) % 12;
    if (now.target == Target::harmonics) {
        const int octave = std::clamp(choiceOf(ctx_, ParamId::octave), 0, 4);
        fundamental(12 * (octave + 2) + pc);
    } else if (now.target == Target::notes) {
        grab(now);
        const int step = ((pc - root_) % 12 + 12) % 12;
        if (step != 0)
            notes(root_, static_cast<std::uint16_t>(set_ ^ (1u << static_cast<unsigned>(step))));
    }
    finish();
}

std::string keyNameOf(const Pictures& now, int pitchClass) {
    const int pc = ((pitchClass % 12) + 12) % 12;
    const std::string n = pitchClassText(pc);
    switch (now.target) {
    case Target::notes:
        if (pc == now.rootClass)
            return n + ", the root";
        return ((now.classes >> pc) & 1u) != 0u ? n + ", in the target. Takes it out" : n + ". Puts it in the target";
    case Target::harmonics:
        return pc == now.rootClass ? n + ", the fundamental" : n + ". Makes it the fundamental";
    default:
        return n + ". The sidechain sets the target";
    }
}

const Pictures& Pictured::now() {
    refresh();
    return now_;
}

const Pictures& Pictured::rest() {
    refresh();
    return rest_;
}

float Pictured::key() {
    refresh();
    return key_;
}

} // namespace cn::ui
