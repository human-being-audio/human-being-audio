// Dry 16-bar stems for effect demos in Live (172 BPM, F minor; roots F Db Eb C F Db Bb C, two bars each).
//   stem-reese.wav   Tract Form coupled-reese long notes (bass)
//   stem-fifths.wav  detuned saw fifths, long notes
//   stem-chords.wav  held four-note chord pad
//   stem-break.wav   license-clean Amen-style break from the showcase StudioDrumKit
//   stem-kick.wav    a kick tuned to F1, two-step (beats 1 and 3.5 of every bar), the key of a kick-sub lock
//   stem-sub.wav     a held F1 sine sub, lightly saturated so small speakers hear its harmonics
//   stem-lead.wav    mono saw lead on the chords' tones (E4..Ab5), a centred key for stereo parting
//   stem-hits.wav    dry mono snare on beat 3 and rim on beat 1 of every bar, nothing else: space for a reverb's tail
//   stem-stabs.wav   dry chord stabs, one beat long on beat 1 of every bar (the chords stem's chords), no room
// Built by build_stems.sh against factory/showcase. Usage: render_stems <repo-root> <out-dir> [bpm] [name ...]
// (names such as "kick sub" render only those stems).
#include "showcase_common.h"
#include "tf/engine.h"
#include <array>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <set>
#include <string>
namespace hba::showcase {
std::vector<float> renderChordStem(double bpm, int bars, const std::vector<std::array<int, 4>>& chords, double cutoffHz,
                                   double roomWet);
}
using namespace hba::showcase;

static std::vector<float> held(double bpm, int bars, const std::vector<NoteEvent>& notes, int interval, double cutoff) {
    const int frames = static_cast<int>(std::llround(4.0 * bars * 60.0 / bpm * kSr));
    std::vector<float> o(static_cast<std::size_t>(frames) * 2u, 0.0f);
    LushMpeSynth syn;
    syn.globalCutoffHz = cutoff;
    syn.resonance = 0.9;
    syn.attackSec = 0.12;
    syn.releaseSec = 0.6;
    const double spb = 60.0 / bpm * kSr;
    for (int i = 0; i < frames; ++i) {
        for (const auto& n : notes) {
            const int on = static_cast<int>(std::llround(n.startBeat * spb));
            const int off = static_cast<int>(std::llround((n.startBeat + n.durBeats) * spb));
            if (i == on) {
                syn.noteOn(1, n.note, n.vel);
                syn.noteOn(1, n.note + interval, 0.9 * n.vel);
            } else if (i == off) {
                syn.noteOff(1, n.note);
                syn.noteOff(1, n.note + interval);
            }
        }
        float l = 0, r = 0;
        syn.tick(l, r, 0.18f);
        o[static_cast<std::size_t>(i) * 2] = l;
        o[static_cast<std::size_t>(i) * 2 + 1] = r;
    }
    return o;
}

static std::vector<float> kickStem(double bpm, int bars) {
    // A kick tuned to F1 (43.65 Hz tail, swept down from 175 Hz), two-step: beats 1 and 3.5 of every bar.
    const int frames = static_cast<int>(std::llround(4.0 * bars * 60.0 / bpm * kSr));
    std::vector<float> o(static_cast<std::size_t>(frames) * 2u, 0.0f);
    const double spb = 60.0 / bpm * kSr;
    std::uint32_t rng = 0x2545f491u;
    double phase = 0.0, age = 1e9, vel = 0.0;
    for (int i = 0; i < frames; ++i) {
        const double beat = i / spb, inBar = std::fmod(beat, 4.0), prev = std::fmod((i - 1) / spb, 4.0);
        for (const double hit : {0.0, 2.5})
            if (i == 0 ? hit == 0.0 : (prev < hit && inBar >= hit) || (hit == 0.0 && inBar < prev)) {
                age = 0.0;
                phase = 0.0;
                vel = hit == 0.0 ? 1.0 : 0.94;
            }
        rng = rng * 1664525u + 1013904223u;
        const double noise = static_cast<double>(rng) / 2147483648.0 - 1.0;
        const double t = age / kSr;
        phase += (midiToHz(29.0) + 131.0 * std::exp(-t / 0.018)) / kSr;
        const double body = std::tanh(1.6 * std::sin(kTwoPi * phase) * std::exp(-t / 0.24)) / std::tanh(1.6);
        const float v = static_cast<float>(vel * (0.9 * body + 0.22 * noise * std::exp(-t / 0.003)));
        o[static_cast<std::size_t>(i) * 2] = v;
        o[static_cast<std::size_t>(i) * 2 + 1] = v;
        age += 1.0;
    }
    return o;
}

static std::vector<float> subStem(double bpm, int bars) {
    // A held F1 (43.65 Hz) sub, re-struck every two bars so its phase against the kick changes from hit to hit.
    const int frames = static_cast<int>(std::llround(4.0 * bars * 60.0 / bpm * kSr));
    std::vector<float> o(static_cast<std::size_t>(frames) * 2u, 0.0f);
    const double spb = 60.0 / bpm * kSr;
    double phase = 0.0, env = 0.0;
    for (int i = 0; i < frames; ++i) {
        const double inPair = std::fmod(i / spb, 8.0);
        if (i > 0 && inPair < std::fmod((i - 1) / spb, 8.0))
            phase = 0.0;
        const bool on = inPair < 7.75;
        env += ((on ? 1.0 : 0.0) - env) * (1.0 - std::exp(-1.0 / ((on ? 0.006 : 0.02) * kSr)));
        phase += midiToHz(29.0) / kSr;
        if (phase >= 1.0)
            phase -= 1.0;
        const float v = static_cast<float>(std::tanh(1.8 * std::sin(kTwoPi * phase)) / std::tanh(1.8) * env * 0.5);
        o[static_cast<std::size_t>(i) * 2] = v;
        o[static_cast<std::size_t>(i) * 2 + 1] = v;
    }
    return o;
}

static std::vector<float> leadStem(double bpm, int bars) {
    // Two bars per chord (Fm7, Dbmaj7, Eb, C7, Fm9, Db, Bbm, C): [beat in the pair, length, note], chord tones only.
    static const double phrase[8][6][3] = {
        {{0, 1.5, 72}, {1.5, 1, 75}, {2.5, 1.5, 72}, {4, 1, 68}, {5, 1, 72}, {6, 2, 65}},
        {{0, 1.5, 72}, {1.5, 1, 68}, {2.5, 1.5, 65}, {4, 1, 68}, {5, 1, 72}, {6, 2, 77}},
        {{0, 1.5, 70}, {1.5, 1, 67}, {2.5, 1.5, 70}, {4, 1, 75}, {5, 1, 70}, {6, 2, 67}},
        {{0, 1.5, 67}, {1.5, 1, 70}, {2.5, 1.5, 72}, {4, 1, 64}, {5, 1, 67}, {6, 2, 70}},
        {{0, 1.5, 79}, {1.5, 1, 75}, {2.5, 1.5, 72}, {4, 1, 75}, {5, 1, 79}, {6, 2, 77}},
        {{0, 1.5, 77}, {1.5, 1, 73}, {2.5, 1.5, 68}, {4, 1, 73}, {5, 1, 77}, {6, 2, 80}},
        {{0, 1.5, 77}, {1.5, 1, 73}, {2.5, 1.5, 70}, {4, 1, 73}, {5, 1, 70}, {6, 2, 65}},
        {{0, 1.5, 67}, {1.5, 1, 72}, {2.5, 1.5, 76}, {4, 1, 72}, {5, 1, 67}, {6, 1.8, 72}},
    };
    const int frames = static_cast<int>(std::llround(4.0 * bars * 60.0 / bpm * kSr));
    std::vector<float> o(static_cast<std::size_t>(frames) * 2u, 0.0f);
    LushMpeSynth syn;
    syn.globalCutoffHz = 2600.0;
    syn.resonance = 0.9;
    syn.attackSec = 0.012;
    syn.releaseSec = 0.22;
    const double spb = 60.0 / bpm * kSr;
    std::vector<std::pair<int, int>> ons, offs; // (frame, note)
    for (int pair = 0; pair < bars / 2; ++pair)
        for (const auto& n : phrase[pair % 8]) {
            const double t = 8.0 * pair + n[0];
            ons.push_back({static_cast<int>(std::llround(t * spb)), static_cast<int>(n[2])});
            offs.push_back({static_cast<int>(std::llround((t + 0.9 * n[1]) * spb)), static_cast<int>(n[2])});
        }
    for (int i = 0; i < frames; ++i) {
        for (const auto& [f, note] : offs)
            if (f == i)
                syn.noteOff(1, note);
        for (const auto& [f, note] : ons)
            if (f == i)
                syn.noteOn(1, note, 0.85);
        float l = 0, r = 0;
        syn.tick(l, r, 0.08f);
        const float m = 0.5f * (l + r);
        o[static_cast<std::size_t>(i) * 2] = m;
        o[static_cast<std::size_t>(i) * 2 + 1] = m;
    }
    return o;
}

static std::vector<float> hitsStem(double bpm, int bars) {
    // A dry mono snare (resonant body and band-passed wire noise) on beat 3 and a rim click on beat 1 of every bar:
    // no room, no other voices, so everything after a hit is the effect's.
    const int frames = static_cast<int>(std::llround(4.0 * bars * 60.0 / bpm * kSr));
    std::vector<float> o(static_cast<std::size_t>(frames) * 2u, 0.0f);
    const double spb = 60.0 / bpm * kSr;
    std::uint32_t rng = 0x51a7c3d1u;
    double snEnv = 0.0, snBody = 0.0, snPhase = 0.0, rimEnv = 0.0, rimPhase = 0.0;
    double bp1 = 0.0, bp2 = 0.0, rb1 = 0.0, rb2 = 0.0;
    const auto bandpass = [](double x, double f, double q, double& s1, double& s2) {
        const double g = std::tan(0.5 * kTwoPi * f / kSr), k = 1.0 / q, a1 = 1.0 / (1.0 + g * (g + k));
        const double v1 = a1 * (s1 + g * (x - s2)), v2 = s2 + g * v1;
        s1 = 2.0 * v1 - s1;
        s2 = 2.0 * v2 - s2;
        return k * v1;
    };
    for (int i = 0; i < frames; ++i) {
        const double inBar = std::fmod(i / spb, 4.0), prev = i ? std::fmod((i - 1) / spb, 4.0) : -1.0;
        if (prev < 2.0 && inBar >= 2.0) {
            snEnv = snBody = 1.0;
            snPhase = 0.0;
        }
        if (i == 0 || inBar < prev) {
            rimEnv = 0.62;
            rimPhase = 0.0;
        }
        rng = rng * 1664525u + 1013904223u;
        const double n = static_cast<double>(rng) / 2147483648.0 - 1.0;
        snPhase += 210.0 * (1.0 + 0.55 * snBody) / kSr;
        rimPhase += 420.0 / kSr;
        const double wire = bandpass(n, 2400.0, 1.1, bp1, bp2);
        const double body = std::sin(kTwoPi * snPhase) * snBody * 0.78;
        const double sn = std::tanh((body + (wire * 0.95 + n * 0.3) * snEnv * 0.85) * 1.35);
        const double rim = (std::sin(kTwoPi * rimPhase) * 0.45 + bandpass(n, 3200.0, 2.0, rb1, rb2) * 0.9) * rimEnv;
        const float v = static_cast<float>(sn + rim);
        o[static_cast<std::size_t>(i) * 2] = v;
        o[static_cast<std::size_t>(i) * 2 + 1] = v;
        snEnv *= std::exp(-1.0 / (0.095 * kSr));
        snBody *= std::exp(-1.0 / (0.042 * kSr));
        rimEnv *= std::exp(-1.0 / (0.022 * kSr));
    }
    return o;
}

static std::vector<float> stabsStem(double bpm, int bars, const std::array<int, 4> (&prog)[8]) {
    // One-beat chord stabs on beat 1 of every bar, two bars per chord, with the synth's room off. Darker than the
    // chords stem (1.5 kHz cutoff), so an octave or fifth shimmer above them is heard as new.
    const int frames = static_cast<int>(std::llround(4.0 * bars * 60.0 / bpm * kSr));
    std::vector<float> o(static_cast<std::size_t>(frames) * 2u, 0.0f);
    LushMpeSynth syn;
    syn.globalCutoffHz = 1500.0;
    syn.resonance = 1.0;
    syn.attackSec = 0.006;
    syn.releaseSec = 0.18;
    const double spb = 60.0 / bpm * kSr;
    for (int i = 0; i < frames; ++i) {
        const double beat = i / spb;
        const int bar = static_cast<int>(beat / 4.0);
        const auto& chord = prog[(bar / 2) % 8];
        const double inBar = beat - 4.0 * bar, prev = i ? (i - 1) / spb - 4.0 * bar : -1.0;
        if (prev < 0.0 && inBar >= 0.0)
            for (int n : chord)
                syn.noteOn(1, n, 0.85);
        if (prev < 0.9 && inBar >= 0.9)
            for (int n : chord)
                syn.noteOff(1, n);
        float l = 0, r = 0;
        syn.tick(l, r, 0.0f);
        o[static_cast<std::size_t>(i) * 2] = l;
        o[static_cast<std::size_t>(i) * 2 + 1] = r;
    }
    return o;
}

int main(int argc, char** argv) {
    if (argc < 3)
        return 2;
    const fs::path repo = argv[1], out = argv[2];
    const double bpm = argc > 3 ? std::atof(argv[3]) : 172.0;
    const std::set<std::string> only(argv + std::min(argc, 4), argv + argc);
    const auto want = [&only](const char* name) { return only.empty() || only.count(name) > 0; };
    fs::create_directories(out);
    const int roots[8] = {41, 37, 39, 36, 41, 37, 34, 36};
    std::vector<NoteEvent> line;
    for (int k = 0; k < 8; ++k)
        line.push_back({8.0 * k, k == 7 ? 7.8 : 7.6, roots[k], 0.92f, 0.0f});

    if (want("kick")) {
        auto kick = kickStem(bpm, 16);
        masterClip(kick, -16.0, -3.0);
        writeWavFloat32(out / "stem-kick.wav", kick, 48000);
    }
    if (want("sub")) {
        auto sub = subStem(bpm, 16);
        masterClip(sub, -12.0, -3.0);
        writeWavFloat32(out / "stem-sub.wav", sub, 48000);
    }
    if (want("lead")) {
        auto lead = leadStem(bpm, 16);
        masterClip(lead, -16.0, -3.0);
        writeWavFloat32(out / "stem-lead.wav", lead, 48000);
    }
    if (want("fifths")) {
        auto fifths = held(bpm, 16, line, 7, 5000.0);
        masterClip(fifths, -16.0, -3.0);
        writeWavFloat32(out / "stem-fifths.wav", fifths, 48000);
    }
    if (want("reese")) {
        auto reese = renderTractSequence(repo / "products/tract-form/presets/24-night-bus.json", bpm, 16, line,
                                         [](tf::Params& p, tf::Engine&, double) {
                                             p[tf::ParamId::sequence] = 0.0f;
                                             p[tf::ParamId::driveAmt] = 0.18f;
                                         });
        masterClip(reese, -16.0, -3.0);
        writeWavFloat32(out / "stem-reese.wav", reese, 48000);
    }
    const std::array<int, 4> prog[8] = {{53, 56, 60, 63}, {49, 56, 60, 65}, {51, 55, 58, 63}, {48, 55, 58, 64},
                                        {53, 56, 60, 67}, {49, 56, 61, 65}, {46, 53, 58, 61}, {48, 55, 60, 64}};
    if (want("hits")) {
        auto hits = hitsStem(bpm, 16);
        masterClip(hits, -24.0, -3.0);
        writeWavFloat32(out / "stem-hits.wav", hits, 48000);
    }
    if (want("stabs")) {
        auto stabs = stabsStem(bpm, 16, prog);
        masterClip(stabs, -18.0, -3.0);
        writeWavFloat32(out / "stem-stabs.wav", stabs, 48000);
    }
    if (want("chords")) {
        std::vector<std::array<int, 4>> chords;
        for (const auto& c : prog) {
            chords.push_back(c);
            chords.push_back(c);
        }
        auto pad = renderChordStem(bpm, 16, chords, 3600.0, 0.22);
        masterClip(pad, -16.0, -3.0);
        writeWavFloat32(out / "stem-chords.wav", pad, 48000);
    }
    if (want("break")) {
        auto brk = renderBreakStem(amenBreak(bpm), 16);
        masterClip(brk, -14.0, -2.0);
        writeWavFloat32(out / "stem-break.wav", brk, 48000);
    }
    return 0;
}
