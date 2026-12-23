// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// JSON session header, main stereo bus and (Phase Weld only) stereo sidechain, all interleaved f32.
#include <bn/engine.h>
#include <bn/preset.h>
#include <cd/engine.h>
#include <cd/preset.h>
#include <cn/engine.h>
#include <cn/preset.h>
#include <co/engine.h>
#include <co/preset.h>
#include <cr/engine.h>
#include <cr/preset.h>
#include <dp/engine.h>
#include <dp/preset.h>
#include <nlohmann/json.hpp>
#include <pf/engine.h>
#include <pf/preset.h>
#include <pv/engine.h>
#include <pv/preset.h>
#include <rm/engine.h>
#include <rm/preset.h>

#include <algorithm>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <vector>

namespace {
using Json = nlohmann::json;
using Bus = std::vector<float>;
constexpr int block = 64;
constexpr double rate = 48000.0;

Bus input(int frames) {
    Bus data(2 * frames);
    if (!std::cin.read(reinterpret_cast<char*>(data.data()), data.size() * sizeof(float)))
        throw std::runtime_error("Send complete stereo buses");
    return data;
}

template <typename Engine, typename Patch> Bus process(const Json& request, const Patch& patch) {
    if (!patch)
        throw std::runtime_error("Could not parse the factory patch");
    auto params = patch->params;
    auto e = std::make_unique<Engine>();
    if constexpr (std::is_same_v<Engine, pv::Engine>) {
        params.set(pv::ParamId::demo, 0.0f);
        e->setParams(params);
        e->prepare(rate, block, pv::qualityFactor(params));
        e->setCurves(patch->curves);
        e->setChords(patch->chords);
    } else {
        e->prepare(rate, block);
        e->setModCurves(patch->curves);
    }
    e->setRoutes(patch->routes);
    if constexpr (std::is_same_v<Engine, pf::Engine>)
        e->setImprint(patch->imprint);
    if constexpr (std::is_same_v<Engine, bn::Engine>)
        e->setLutCurve(patch->lutCurve);
    if constexpr (std::is_same_v<Engine, bn::Engine> || std::is_same_v<Engine, cd::Engine>)
        e->setParams(params);

    int latency = e->latencySamples();
    if constexpr (std::is_same_v<Engine, cr::Engine>)
        latency = cr::Engine::latencySamplesFor(params, rate);
    const int beat = request.at("beatSamples");
    if (beat <= 0)
        throw std::runtime_error("Send a positive number of samples per quarter note");
    const double bpm = rate * 60.0 / beat;
    const int frames = request.at("frames");
    const auto src = input(frames);
    const auto key = std::is_same_v<Engine, cd::Engine> ? input(frames) : Bus{};
    const auto& chords = request.at("chords");
    struct Change {
        int sample;
        rm::ParamId id;
        float value;
    };
    std::vector<Change> changes;
    if constexpr (std::is_same_v<Engine, rm::Engine>) {
        for (const auto& event : request.at("automation")) {
            const int sample = event.at(0);
            if (sample < 0 || sample >= frames || sample % block ||
                (!changes.empty() && sample < changes.back().sample))
                throw std::runtime_error("Order automation at 64-sample block boundaries");
            changes.push_back({sample, rm::findParam(event.at(1).get<std::string>()).value(), event.at(2)});
        }
    }
    auto next = changes.begin();
    Bus out(2 * frames);
    for (int at = 0; at < frames + latency; at += block) {
        const int count = std::min(block, frames + latency - at);
        const double ppq = static_cast<double>(at) / beat;
        float l[block]{}, r[block]{}, left[block]{}, right[block]{}, scL[block]{}, scR[block]{};
        for (int i = 0; i < count && at + i < frames; ++i) {
            const int index = 2 * (at + i);
            left[i] = l[i] = src[index];
            right[i] = r[i] = src[index + 1];
            if constexpr (std::is_same_v<Engine, cd::Engine>) {
                scL[i] = key[index];
                scR[i] = key[index + 1];
            }
        }
        if constexpr (std::is_same_v<Engine, bn::Engine>) {
            e->process(l, r, left, right, count, {bpm, ppq, true, true}, {});
        } else if constexpr (std::is_same_v<Engine, cd::Engine>) {
            e->process(l, r, left, right, count, {bpm, ppq, true, true}, {}, scL, scR);
        } else if constexpr (std::is_same_v<Engine, pv::Engine>) {
            e->setTransport({bpm, ppq, true});
            if (at % (4 * beat) == 0 && at < frames) {
                e->allNotesOff();
                for (int note : chords.at(at / (4 * beat)))
                    e->noteOn(note, 0.9f);
            }
            if (patch->name == "Endless Cloud" && at == 8 * beat) {
                params.set(pv::ParamId::freeze, 1.0f);
                e->setParams(params);
            }
            e->process(l, r, nullptr, nullptr, left, right, count);
        } else {
            if constexpr (std::is_same_v<Engine, rm::Engine>) {
                while (next != changes.end() && next->sample == at) {
                    params[next->id] = next->value;
                    ++next;
                }
            }
            e->process(params, {bpm, ppq, true}, left, right, count);
        }
        for (int i = std::max(0, latency - at); i < count; ++i) {
            const int index = 2 * (at + i - latency);
            out[index] = left[i];
            out[index + 1] = right[i];
        }
    }
    return out;
}

Bus insert(const Json& request) {
    const auto& product = request.at("product");
    const auto patch = request.at("preset").dump();
    if (product == "backplane")
        return process<bn::Engine>(request, bn::parsePreset(patch));
    if (product == "phase-weld")
        return process<cd::Engine>(request, cd::parsePreset(patch));
    if (product == "resolvent")
        return process<cn::Engine>(request, cn::parsePreset(patch));
    if (product == "orbit-tension")
        return process<co::Engine>(request, co::parsePreset(patch));
    if (product == "peak-mantle")
        return process<cr::Engine>(request, cr::parsePreset(patch));
    if (product == "diptych")
        return process<dp::Engine>(request, dp::parsePreset(patch));
    if (product == "pole-field")
        return process<pf::Engine>(request, pf::parsePreset(patch));
    if (product == "prism-vein")
        return process<pv::Engine>(request, pv::parsePresetJson(patch));
    if (product == "sendust")
        return process<rm::Engine>(request, rm::parsePreset(patch));
    throw std::runtime_error("No insert registered for this product");
}
} // namespace

int main() try {
    std::string line;
    std::getline(std::cin, line);
    auto output = insert(Json::parse(line));
    std::cout.write(reinterpret_cast<const char*>(output.data()), output.size() * sizeof(float));
    return std::cout ? 0 : 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
