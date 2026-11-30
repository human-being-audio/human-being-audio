// Dry 16-bar stems for effect demos in Live (172 BPM, F minor; roots F Db Eb C F Db Bb C, two bars each).
//   stem-reese.wav   Tract Form coupled-reese long notes (bass)
//   stem-fifths.wav  detuned saw fifths, long notes
//   stem-chords.wav  held four-note chord pad
//   stem-break.wav   license-clean Amen-style break from the showcase StudioDrumKit
// Built by build_stems.sh against factory/showcase. Usage: render_stems <repo-root> <out-dir> [bpm]
#include "showcase_common.h"
#include "tf/engine.h"
#include <array>
#include <cmath>
#include <cstdlib>
#include <functional>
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

int main(int argc, char** argv) {
    if (argc < 3)
        return 2;
    const fs::path repo = argv[1], out = argv[2];
    const double bpm = argc > 3 ? std::atof(argv[3]) : 172.0;
    fs::create_directories(out);
    const int roots[8] = {41, 37, 39, 36, 41, 37, 34, 36};
    std::vector<NoteEvent> line;
    for (int k = 0; k < 8; ++k)
        line.push_back({8.0 * k, k == 7 ? 7.8 : 7.6, roots[k], 0.92f, 0.0f});

    auto fifths = held(bpm, 16, line, 7, 5000.0);
    masterClip(fifths, -16.0, -3.0);
    writeWavFloat32(out / "stem-fifths.wav", fifths, 48000);

    auto reese = renderTractSequence(repo / "products/tract-form/presets/coupled-reese.json", bpm, 16, line,
                                     [](tf::Params& p, tf::Engine&, double) {
                                         p[tf::ParamId::tract] = 0.0f;
                                         p[tf::ParamId::drive] = 0.18f;
                                     });
    masterClip(reese, -16.0, -3.0);
    writeWavFloat32(out / "stem-reese.wav", reese, 48000);

    const std::array<int, 4> prog[8] = {{53, 56, 60, 63}, {49, 56, 60, 65}, {51, 55, 58, 63}, {48, 55, 58, 64},
                                        {53, 56, 60, 67}, {49, 56, 61, 65}, {46, 53, 58, 61}, {48, 55, 60, 64}};
    std::vector<std::array<int, 4>> chords;
    for (const auto& c : prog) {
        chords.push_back(c);
        chords.push_back(c);
    }
    auto pad = renderChordStem(bpm, 16, chords, 3600.0, 0.22);
    masterClip(pad, -16.0, -3.0);
    writeWavFloat32(out / "stem-chords.wav", pad, 48000);

    auto brk = renderBreakStem(amenBreak(bpm), 16);
    masterClip(brk, -14.0, -2.0);
    writeWavFloat32(out / "stem-break.wav", brk, 48000);
    return 0;
}
