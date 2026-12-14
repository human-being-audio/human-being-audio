// SPDX-License-Identifier: GPL-3.0-or-later
#include "showcase_common.h"
#include "tf/engine.h"
#include "tf/preset.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <stdexcept>
#include <vector>

namespace hba::showcase {

std::vector<float> renderTractSequence(const fs::path& presetPath, double bpm, int bars,
                                       const std::vector<NoteEvent>& notes,
                                       std::function<void(tf::Params&, tf::Engine&, double prog)> automate) {
    const auto parsed = tf::parsePreset(readTextFile(presetPath));
    if (!parsed) throw std::runtime_error("Bad TF preset: " + presetPath.string());
    tf::Params params = parsed->params;

    tf::Engine engine;
    engine.prepare(kSr, kBlock);
    engine.setOversamplingOverride(4);
    engine.setFseq(parsed->sequence);
    engine.setModCurves(parsed->curves);
    engine.setRoutes(parsed->routes);
    engine.prepareInput(params, {bpm, 0., true});
    tf::Expression expression;
    expression.hasMasterBendSt = true;

    const double totalBeats = 4.0 * bars;
    const int totalFrames = static_cast<int>(std::llround((totalBeats * 60.0 / bpm) * kSr));
    const int latency = tf::Engine::latencyForOversampling(4);
    const double beatsPerSample = bpm / 60.0 / kSr;

    std::vector<float> out(static_cast<std::size_t>(totalFrames) * 2u, 0.0f);
    std::vector<float> bufL(kBlock), bufR(kBlock);
    struct Event {
        int frame;
        const NoteEvent* key;
        bool on;
    };
    std::vector<Event> events;
    const auto frameAt = [beatsPerSample](double beat) { return static_cast<int>(std::lround(beat / beatsPerSample)); };
    for (const auto& key : notes) {
        events.push_back({frameAt(key.startBeat), &key, true});
        events.push_back({frameAt(key.startBeat + key.durBeats), &key, false});
    }
    std::stable_sort(events.begin(), events.end(),
                     [](const auto& a, const auto& b) { return a.frame == b.frame ? a.on < b.on : a.frame < b.frame; });
    auto next = events.begin();
    const NoteEvent* bend = nullptr;
    const int renderFrames = totalFrames + latency;
    for (int pos = 0; pos < renderFrames;) {
        const double beat = static_cast<double>(pos) * beatsPerSample;
        const double prog = std::min(1.0, static_cast<double>(pos) / totalFrames);
        while (next != events.end() && next->frame == pos) {
            const auto& key = *next->key;
            if (next->on) {
                engine.noteOn(key.note, key.vel);
                if (key.bendEndSt != 0.0f)
                    bend = &key;
            } else {
                engine.noteOff(key.note);
                if (bend == &key)
                    bend = nullptr;
            }
            ++next;
        }
        expression.masterBendSt = 0.0f;
        if (bend) {
            const double rel = (beat - bend->startBeat) / bend->durBeats;
            expression.masterBendSt = static_cast<float>(bend->bendEndSt * smoothStep((rel - 0.35) / 0.65));
        }
        const int end = next == events.end() ? renderFrames : std::min(renderFrames, next->frame);
        const int n = std::min(kBlock, end - pos);
        if (automate) automate(params, engine, prog);

        engine.process(params, {bpm, beat, true}, expression, bufL.data(), bufR.data(), n);
        for (int i = std::max(0, latency - pos); i < n; ++i) {
            out[static_cast<std::size_t>(pos + i - latency) * 2u] = bufL[i];
            out[static_cast<std::size_t>(pos + i - latency) * 2u + 1u] = bufR[i];
        }
        pos += n;
    }
    return out;
}

void renderTractFormClips(const fs::path& repoRoot, const fs::path& outDir) {
    const auto bank = repoRoot / "products/tract-form/presets";
    const std::vector<NoteEvent> bass{{0, 7.95, 41}, {8, 3.95, 39}, {12, 1.95, 44}, {14, 1.93, 41}};
    const auto vowels = [](tf::Params& p, tf::Engine&, double t) {
        p[tf::ParamId::macro1] = static_cast<float>(0.28 * (1.0 - std::cos(kTwoPi * t)));
    };
    emitClip(outDir, "tract-form", "01-mouthprint", "Mouthprint", "Neurofunk", 172, "F Minor",
             "Listen to the vowel change on the first long F. The Giant macro lowers the formants.",
             renderTractSequence(bank / "00-mouthprint.json", 172, 4, bass, vowels), -17.0);

    emitClip(outDir, "tract-form", "02-jungle-telegraph", "Jungle Telegraph", "Jungle", 166, "F Minor",
             "One held key plays the riff. The last two bars move the whole pattern up and back.",
             renderTractSequence(bank / "56-jungle-telegraph.json", 166, 4,
                                 {{0, 7.97, 41}, {8, 3.97, 44}, {12, 3.97, 41}}, {}),
             -15.0);

    const std::array<std::array<int, 4>, 4> chords{
        {{53, 56, 60, 63}, {51, 55, 58, 62}, {49, 53, 56, 60}, {48, 51, 55, 58}}};
    std::vector<NoteEvent> keys;
    for (int bar = 0; bar < 4; ++bar)
        for (const int key : chords[bar])
            keys.push_back({4.0 * bar, 3.94, key, 0.83f});

    emitClip(outDir, "tract-form", "03-prism-runner", "Prism Runner", "Synthwave", 112, "F Minor",
             "Four chords descend a bar at a time while the arpeggiator walks up through their notes.",
             renderTractSequence(bank / "72-prism-runner.json", 112, 4, keys, {}), -18.5);
    emitClip(outDir, "tract-form", "04-wrong-number", "Wrong Number", "Tech house", 126, "F Minor",
             "Short gates and swung sixteenths leave gaps between the low notes.",
             renderTractSequence(bank / "60-wrong-number.json", 126, 4, {{0, 7.97, 41}, {8, 7.97, 41}}, {}), -15.0);
    emitClip(outDir, "tract-form", "05-mirage-fm", "Mirage FM", "Dreamwave", 94, "F Minor",
             "Hold F for the first two bars and let the pattern play the melody. Move to D-flat for the answer.",
             renderTractSequence(bank / "86-mirage-fm.json", 94, 4, {{0, 7.97, 41}, {8, 7.97, 37}}, {}), -15.0);
    emitClip(outDir, "tract-form", "06-snow-choir", "Snow Choir", "Choir", 88, "F Minor",
             "The same four chords as Prism Runner, played together in a slow swell.",
             renderTractSequence(bank / "12-snow-choir.json", 88, 4, keys, {}), -18.0);
}

} // namespace hba::showcase
