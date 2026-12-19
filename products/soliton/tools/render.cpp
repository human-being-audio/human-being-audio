// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "so/engine.h"
#include "so/preset.h"

#include <hba/core/wav.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
struct Event {
    int sample;
    int key;
    float velocity;
};

std::vector<Event> phraseEvents(const std::string& phrase, double beat) {
    std::vector<Event> events;
    auto note = [&](double start, double length, int key, float velocity) {
        events.push_back({static_cast<int>(std::lround(start * beat)), key, velocity});
        events.push_back({static_cast<int>(std::lround((start + length) * beat)), key, 0});
    };
    if (phrase == "bass") {
        note(0, 1.68, 36, .92f);
        note(1.5, .47, 43, .79f);
        note(2.25, .42, 39, .84f);
        note(3, .8, 36, .97f);
        note(4, 1.64, 32, .91f);
        note(5.5, .44, 39, .76f);
        note(6.5, .8, 34, .85f);
    } else if (phrase == "chord") {
        for (int n : {48, 55, 63, 70, 74})
            note(0, 3.75, n, .72f);
        for (int n : {44, 55, 60, 67, 72})
            note(4, 3.5, n, .68f);
    } else if (phrase == "keys") {
        for (int n : {51, 58, 65, 67})
            note(0, 1.35, n, .79f);
        note(1.5, .4, 74, .64f);
        note(1.92, .77, 72, .84f);
        for (int n : {48, 55, 62, 63, 70})
            note(2.75, 1.15, n, .7f);
        for (int n : {44, 55, 60, 67})
            note(4, 2.25, n, .83f);
        note(6.5, .45, 65, .65f);
        note(7.25, .43, 62, .78f);
    } else if (phrase == "pluck") {
        constexpr std::array<int, 12> keys{60, 67, 70, 75, 74, 67, 55, 63, 67, 74, 72, 67};
        for (std::size_t i = 0; i < keys.size(); ++i)
            note(static_cast<double>(i) * .5, .36, keys[i], i % 3 == 0 ? .91f : .74f);
    } else if (phrase == "lead") {
        note(0, .8, 67, .87f);
        note(.75, .5, 70, .78f);
        note(1.5, 1.7, 75, .88f);
        note(3, .9, 74, .81f);
        note(4.25, .7, 67, .84f);
        note(5.5, 1.9, 72, .92f);
    } else if (phrase == "solo") {
        note(0, 3, 55, .86f);
    } else {
        throw std::invalid_argument("Choose bass, chord, keys, pluck, lead or solo.");
    }
    std::stable_sort(events.begin(), events.end(), [](Event a, Event b) {
        if (a.sample != b.sample)
            return a.sample < b.sample;
        return a.velocity == 0 && b.velocity != 0;
    });
    return events;
}

double number(const std::string& s, double low, double high) {
    std::size_t consumed = 0;
    const auto n = std::stod(s, &consumed);
    if (consumed != s.size() || !std::isfinite(n) || n < low || n > high)
        throw std::invalid_argument("Invalid value " + s);
    return n;
}
} // namespace

int main(int argc, char** argv) try {
    std::string path, out, phrase = "keys";
    int rate = 48000;
    double seconds = 4.2;
    so::Transport tr{};
    tr.bpm = 128;
    tr.playing = true;
    so::Expression expression{};
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (i == argc - 1)
            throw std::invalid_argument("Missing value for " + arg);
        const std::string value = argv[++i];
        if (arg == "--preset")
            path = value;
        else if (arg == "--out")
            out = value;
        else if (arg == "--phrase")
            phrase = value;
        else if (arg == "--sr")
            rate = static_cast<int>(number(value, 22050, 192000));
        else if (arg == "--seconds")
            seconds = number(value, 0.1, 60);
        else if (arg == "--bpm")
            tr.bpm = number(value, 20, 400);
        else if (arg == "--wheel")
            expression.modWheel = static_cast<float>(number(value, 0, 1));
        else if (arg == "--pressure")
            expression.pressure = static_cast<float>(number(value, 0, 1));
        else
            throw std::invalid_argument("Unknown option " + arg);
    }
    if (path.empty() || out.empty() || path == out)
        throw std::invalid_argument("Usage: so-render --preset file.json --out file.wav [--phrase keys]");
    std::ifstream file(path);
    if (!file)
        throw std::runtime_error("Cannot open " + path);
    std::ostringstream json;
    json << file.rdbuf();
    std::string error;
    const auto p = so::parsePreset(json.str(), &error);
    if (!p)
        throw std::runtime_error(path + " " + error);

    constexpr int block = 128;
    so::Engine engine;
    engine.prepare(rate, block);
    engine.setImage(p->image.get());
    engine.setRoutes(p->routes);
    engine.setModCurves(p->curves);
    engine.setVoicing(static_cast<so::VoiceMode>(p->params.choice(so::ParamId::voiceMode)),
                      static_cast<so::GlideMode>(p->params.choice(so::ParamId::glideMode)));
    engine.prepareInput(p->params, tr);
    const auto beat = rate * 60.0 / tr.bpm;
    const auto events = phraseEvents(phrase, beat);
    auto event = events.begin();
    const int frames = static_cast<int>(std::lround(seconds * rate));
    std::vector<float> audio;
    audio.reserve(static_cast<std::size_t>(frames) * 2);
    std::array<float, block> left{}, right{};
    for (int pos = 0; pos < frames;) {
        while (event != events.end() && event->sample == pos) {
            if (event->velocity > 0)
                engine.noteOn(event->key, event->velocity);
            else
                engine.noteOff(event->key);
            ++event;
        }
        const int next = event == events.end() ? frames : std::min(frames, event->sample);
        const int count = std::min(block, next - pos);
        tr.ppq = pos / beat;
        tr.barStart = std::floor(tr.ppq / tr.barQuarters) * tr.barQuarters;
        engine.process(p->params, tr, expression, left.data(), right.data(), count);
        for (std::size_t i = 0; i < static_cast<std::size_t>(count); ++i) {
            audio.push_back(left[i]);
            audio.push_back(right[i]);
        }
        pos += count;
    }
    if (!hba::core::writeWavFloat(out, audio, 2, rate))
        throw std::runtime_error("Cannot write " + out);
    return EXIT_SUCCESS;
} catch (const std::exception& e) {
    std::cerr << "so-render: " << e.what() << '\n';
    return EXIT_FAILURE;
}
