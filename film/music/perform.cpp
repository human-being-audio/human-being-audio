// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Offline host for the score. Receive one JSON line and optional interleaved stereo f32, return stereo f32.
#include <ap/engine.h>
#include <ap/preset.h>
#include <dt/engine.h>
#include <dt/preset.h>
#include <engine/Cutter.h>
#include <engine/EngineSettings.h>
#include <engine/ModulationRuntime.h>
#include <lc/preset.h>
#include <ln/engine.h>
#include <ln/preset.h>
#include <nlohmann/json.hpp>
#include <sb/engine.h>
#include <sb/preset.h>
#include <tf/engine.h>
#include <tf/preset.h>
#include <vl/engine.h>
#include <vl/preset.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>

namespace {
using Audio = std::vector<float>;
using Json = nlohmann::json;
constexpr double rate = 48000.0;
constexpr double beat = 16800.0;
constexpr double bpm = rate * 60.0 / beat;
constexpr int block = 64;

struct Event {
    int frame, pitch;
    float velocity;
};

Audio input(int frames) {
    Audio src(2 * frames);
    if (!std::cin.read(reinterpret_cast<char*>(src.data()), src.size() * sizeof(float)))
        throw std::runtime_error("Send stereo PCM for every requested frame");
    return src;
}

template <class Engine, class Patch> Audio play(const Json& request, const Patch& patch, const Audio& src = {}) {
    if (!patch)
        throw std::runtime_error("Check the preset against the product parser");
    auto ptr = std::make_unique<Engine>();
    auto& engine = *ptr;
    auto params = patch->params;
    if constexpr (std::is_same_v<Engine, ap::Engine> || std::is_same_v<Engine, tf::Engine>)
        engine.prepare(rate, block);
    else
        engine.prepare(rate, block, 4);
    if constexpr (std::is_same_v<Engine, dt::Engine>)
        engine.setPatch(patch->patch());
    else if constexpr (std::is_same_v<Engine, vl::Engine>) {
        engine.setCustomLfoCurves(patch->curves);
        engine.setModMatrix(patch->modMatrix);
        engine.setPlayMode(static_cast<vl::PlayMode>(params.choice(vl::ParamId::playMode)));
    } else {
        engine.setRoutes(patch->routes);
        if constexpr (std::is_same_v<Engine, sb::Engine>)
            engine.setCurves(patch->curves);
        else
            engine.setModCurves(patch->curves);
    }
    std::vector<Event> events;
    for (const auto& item : request.at("events"))
        events.push_back({item.at(0), item.at(1), item.at(2)});
    auto next = events.begin();
    const int frames = request.at("frames");
    int latency;
    if constexpr (std::is_same_v<Engine, tf::Engine>) {
        engine.setFseq(patch->sequence);
        engine.setOversamplingOverride(4);
        engine.prepareInput(params, {bpm, 0., true});
        latency = Engine::latencyForOversampling(4);
    } else {
        latency = engine.latencySamples();
    }
    Audio out(2 * frames);
    for (int at = 0; at < frames + latency;) {
        while (next != events.end() && next->frame == at) {
            const auto [frame, pitch, level] = *next++;
            if (level == 0)
                engine.noteOff(pitch);
            else if constexpr (std::is_same_v<Engine, dt::Engine>)
                engine.triggerMidi(pitch, level);
            else if constexpr (std::is_same_v<Engine, sb::Engine>)
                engine.noteOn(pitch, level, params);
            else if constexpr (std::is_same_v<Engine, ap::Engine>)
                engine.noteOn(pitch);
            else
                engine.noteOn(pitch, level);
        }
        const double ppq = at / beat;
        const auto wave = static_cast<float>(0.5 - 0.5 * std::cos(ppq * 3.141592653589793));
        if constexpr (std::is_same_v<Engine, tf::Engine>)
            params[tf::ParamId::throat] = 0.07f + 0.88f * wave;
        if constexpr (std::is_same_v<Engine, ln::Engine>)
            params[ln::ParamId::filt2Hz] = 430.0f + 2500.0f * wave;
        const int count = std::min({block, frames + latency - at, next == events.end() ? block : next->frame - at});
        if (count <= 0)
            throw std::runtime_error("Sort MIDI events by increasing frame");
        float left[block]{}, right[block]{};
        for (int i = 0; i < count && 2 * (at + i) < static_cast<int>(src.size()); ++i) {
            left[i] = src[2 * (at + i)];
            right[i] = src[2 * (at + i) + 1];
        }
        if constexpr (std::is_same_v<Engine, tf::Engine>)
            engine.process(params, {bpm, ppq, true}, {}, left, right, count);
        else
            engine.process(params, {bpm, ppq, true}, left, right, count);
        for (int i = std::max(0, latency - at); i < count; ++i) {
            out[2 * (at + i - latency)] = left[i];
            out[2 * (at + i - latency) + 1] = right[i];
        }
        at += count;
    }
    return out;
}

// Print the Cutter's wet bus. The film uses CutProc11 and WarpCut in Live mode.
Audio slice(const lc::PresetData& preset, int frames) {
    using namespace livecut::engine;
    auto audio = input(frames);
    auto cutter = std::make_unique<Cutter>();
    auto runtime = std::make_unique<ModulationRuntime>();
    cutter->prepare(rate);
    runtime->prepare(rate);
    cutter->setBlockSettingsSource(runtime.get());
    runtime->setRoutes(preset.routes);
    runtime->setCurves(preset.curves);
    auto params = preset.params;
    const Timing timing{bpm, 4.0};
    for (int at = 0; at < frames; at += block) {
        const int count = std::min(block, frames - at);
        const double ppq = at / beat;
        const auto bar = static_cast<std::int64_t>(ppq / 4.0);
        const Position position{bar, ppq - 4.0 * bar};
        params.set(lc::macroParam(0), std::min(1.0f, 0.22f + static_cast<float>(ppq / 19.0)));
        runtime->setParams(params);
        runtime->beginBlock({ppq, position, timing, at}, *cutter);
        apply(*cutter, runtime->settings());
        cutter->beginRenderContext(timing, position, at, 0, nullptr);
        for (int i = 0; i < count; ++i) {
            auto& l = audio[2 * (at + i)];
            auto& r = audio[2 * (at + i) + 1];
            cutter->ingestInputFrame(at + i, {l, r});
            cutter->renderOne(at + i, l, r, i, nullptr);
        }
        cutter->endRenderContext(count, nullptr);
        if (cutter->error() != Cutter::Error::none)
            throw std::runtime_error("Livecut stopped while slicing the drum bus");
    }
    return audio;
}

Audio render(const Json& request) {
    const auto& product = request.at("product");
    const auto text = request.at("preset").dump();
    if (product == "kick-stencil")
        return play<dt::Engine>(request, dt::parsePreset(text));
    if (product == "strike-body")
        return play<sb::Engine>(request, sb::parsePresetJson(text));
    if (product == "tract-form")
        return play<tf::Engine>(request, tf::parsePreset(text));
    if (product == "subprint")
        return play<ln::Engine>(request, ln::parsePreset(text));
    if (product == "hba-2x9")
        return play<vl::Engine>(request, vl::parsePreset(text));
    if (product == "lumenverb")
        return play<ap::Engine>(request, ap::parsePreset(text), input(request.at("frames")));
    if (product == "livecut-redux")
        return slice(lc::parsePresetJson(text).value(), request.at("frames"));
    throw std::runtime_error("Add this product's engine to perform.cpp");
}
} // namespace

int main() try {
    std::string line;
    std::getline(std::cin, line);
    const auto audio = render(Json::parse(line));
    std::cout.write(reinterpret_cast<const char*>(audio.data()), audio.size() * sizeof(float));
    return std::cout ? 0 : 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
