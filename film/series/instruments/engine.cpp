// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Offline score host. Input is a JSON performance and optional stereo float32, output is interleaved stereo float32.
#include <cl/engine.h>
#include <cl/preset.h>
#include <vt/engine.h>
#include <vt/preset.h>
#include <dt/engine.h>
#include <dt/preset.h>
#include <hl/engine.h>
#include <hl/preset.h>
#include <ln/engine.h>
#include <ln/preset.h>
#include <rc/engine.h>
#include <rc/preset.h>
#include <sb/engine.h>
#include <sb/preset.h>
#include <tf/engine.h>
#include <tf/preset.h>
#include <tg/engine.h>
#include <tg/preset.h>
#include <ts/engine.h>
#include <ts/preset.h>
#include <vl/engine.h>
#include <vl/preset.h>
#include <vn/engine.h>
#include <vn/preset.h>

#include <nlohmann/json.hpp>
#include <algorithm>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <vector>

namespace {
using Json = nlohmann::json;
using Audio = std::vector<float>;
constexpr int rate = 48000, beat = 16800, block = 96;
constexpr double bpm = 60.0 * rate / beat;

struct Note {
    int frame, pitch;
    float level;
};
struct Point {
    double beat;
    float value;
};
template <class Id> struct Lane {
    Id id;
    std::vector<Point> points;
    float read(double at) const {
        for (std::size_t i = 1; i < points.size(); ++i) {
            const auto& a = points[i - 1];
            const auto& b = points[i];
            if (at < b.beat)
                return std::lerp(a.value, b.value, std::clamp((at - a.beat) / (b.beat - a.beat), 0., 1.));
        }
        return points.back().value;
    }
};

template <class Id> float convert(Id id, float norm) {
    if constexpr (requires { fromNormalised(spec(id), norm); })
        return fromNormalised(spec(id), norm);
    else
        return fromNormalized(spec(id), norm);
}

template <class Engine, class Patch, class Find> Audio play(const Json& request, const Patch& patch, Find find) {
    if (!patch)
        throw std::runtime_error("Product rejected this preset");
    auto ptr = std::make_unique<Engine>();
    auto& engine = *ptr;
    auto params = patch->params;
    if constexpr (std::is_same_v<Engine, dt::Engine> || std::is_same_v<Engine, sb::Engine> ||
                  std::is_same_v<Engine, ln::Engine> ||
                  std::is_same_v<Engine, tg::Engine> || std::is_same_v<Engine, vl::Engine>)
        engine.prepare(rate, block, 4);
    else
        engine.prepare(rate, block);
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
        else if constexpr (std::is_same_v<Engine, cl::Engine>) {
            engine.setMotionCurves(patch->curves);
            engine.setGroove(cl::GrooveState(patch->bank));
            params[cl::ParamId::audition] = 1;
        } else
            engine.setModCurves(patch->curves);
    }
    if constexpr (std::is_same_v<Engine, tg::Engine>) {
        engine.setSceneMatrix(patch->matrix);
        params[tg::ParamId::padHold] = 1;
    }
    if constexpr (std::is_same_v<Engine, ln::Engine>) {
        if (patch->autoPrint || params[ln::ParamId::genMix] > .01f) {
            auto bake = params;
            for (int i = 0; i < ln::kMacroCount; ++i)
                bake[ln::macroParam(i)] = 0;
            auto printed = ln::Engine::renderPrint(bake, patch->routes, patch->curves, rate, bpm, patch->printRoot);
            for (int i = 0; i < patch->printStacks; ++i)
                printed = ln::Engine::renderPrint(bake, patch->routes, patch->curves, rate, bpm, patch->printRoot,
                                                  &printed, true);
            if (!printed.valid())
                throw std::runtime_error("Invalid Strata print");
            engine.publishPrint(printed);
        }
    }
    if constexpr (std::is_same_v<Engine, vt::Engine>) {
        engine.setFreeCurves(patch->freeCurves);
        engine.setVoicing(static_cast<vt::VoiceMode>(params.choice(vt::ParamId::voiceMode)),
                          static_cast<vt::GlideMode>(params.choice(vt::ParamId::glideMode)));
    }
    if constexpr (std::is_same_v<Engine, hl::Engine>)
        engine.setVoicing(static_cast<hl::VoiceMode>(params.choice(hl::ParamId::voiceMode)),
                          static_cast<hl::GlideMode>(params.choice(hl::ParamId::glideMode)));

    if constexpr (std::is_same_v<Engine, tf::Engine>) {
        engine.setFseq(patch->sequence);
        engine.prepareInput(params, {bpm, 0., true});
    }
    int latency = 0;
    if constexpr (requires { engine.setOversamplingOverride(2); }) {
        engine.setOversamplingOverride(2);
        latency = Engine::latencyForOversampling(2);
    } else if constexpr (requires { engine.latencySamples(); })
        latency = engine.latencySamples();
    auto midi = std::make_unique<cl::MidiEventBuffer>();
    std::vector<Note> notes;
    for (auto& row : request.at("events"))
        notes.push_back({row.at(0), row.at(1), row.at(2)});
    auto next = notes.begin();
    using Id = typename decltype(find(""))::value_type;
    std::vector<Lane<Id>> lanes;
    for (const auto& [key, rows] : request.at("lanes").items()) {
        auto id = find(key);
        if (!id)
            throw std::runtime_error("Unknown control " + key);
        Lane<Id> lane{*id, {}};
        for (auto& p : rows)
            lane.points.push_back({p.at(0), p.at(1)});
        if (lane.points.empty())
            throw std::runtime_error("Empty lane " + key);
        lanes.push_back(std::move(lane));
    }
    const int frames = request.at("frames");
    Audio audio(2 * frames);
    if constexpr (std::is_same_v<Engine, rc::Engine>)
        if (!std::cin.read(reinterpret_cast<char*>(audio.data()), audio.size() * sizeof(float)))
            throw std::runtime_error("Hitglide needs a stereo input");

    for (int at = 0; at < frames + latency;) {
        const double ppq = static_cast<double>(at) / beat;
        for (const auto& lane : lanes)
            params[lane.id] = convert(lane.id, lane.read(ppq));
        if constexpr (std::is_same_v<Engine, vn::Engine>)
            engine.setNoteParams(params);
        while (next != notes.end() && next->frame == at) {
            const auto [frame, pitch, level] = *next++;
            if constexpr (std::is_same_v<Engine, cl::Engine>) {
                if (level == 0)
                    engine.inputNoteOff(pitch);
                else
                    engine.inputNoteOn(pitch, static_cast<int>(level * 127));
            } else if (level == 0)
                engine.noteOff(pitch);
            else if constexpr (std::is_same_v<Engine, dt::Engine>)
                engine.triggerMidi(pitch, level);
            else if constexpr (std::is_same_v<Engine, sb::Engine>)
                engine.noteOn(pitch, level, params);
            else if constexpr (std::is_same_v<Engine, rc::Engine>)
                engine.noteOn(pitch);
            else
                engine.noteOn(pitch, level);
        }
        const int n = std::min({block, frames + latency - at, next == notes.end() ? block : next->frame - at});
        if (n <= 0)
            throw std::runtime_error("MIDI out of sequence");
        float left[block]{}, right[block]{};
        if constexpr (std::is_same_v<Engine, rc::Engine>)
            for (int i = 0; i < n && at + i < frames; ++i) {
                left[i] = audio[2 * (at + i)];
                right[i] = audio[2 * (at + i) + 1];
            }
        if constexpr (std::is_same_v<Engine, cl::Engine>) {
            midi->clear();
            engine.process(params, {bpm, ppq, true}, *midi, left, right, n);
        } else if constexpr (requires { engine.setOversamplingOverride(2); })
            engine.process(params, {bpm, ppq, true}, {}, left, right, n);
        else
            engine.process(params, {bpm, ppq, true}, left, right, n);
        for (int i = std::max(0, latency - at); i < n; ++i) {
            audio[2 * (at + i - latency)] = left[i];
            audio[2 * (at + i - latency) + 1] = right[i];
        }
        at += n;
    }
    return audio;
}

Audio render(const Json& r) {
    const auto& slug = r.at("product");
    auto text = r.at("preset").dump();
    if (slug == "kick-stencil")
        return play<dt::Engine>(r, dt::parsePreset(text), dt::findParam);
    if (slug == "strike-body")
        return play<sb::Engine>(r, sb::parsePresetJson(text), [](auto key) -> std::optional<sb::ParamId> {
            const auto* row = sb::findParam(key);
            if (!row)
                return std::nullopt;
            return row->id;
        });
    if (slug == "cutline")
        return play<cl::Engine>(r, cl::parsePreset(text), cl::findParam);
    if (slug == "hitglide")
        return play<rc::Engine>(r, rc::parsePreset(text), rc::findParam);
    if (slug == "tract-form")
        return play<tf::Engine>(r, tf::parsePreset(text), tf::findParam);
    if (slug == "subprint")
        return play<ln::Engine>(r, ln::parsePreset(text), ln::findParam);
    if (slug == "torus-glide")
        return play<tg::Engine>(r, tg::parsePresetJson(text), tg::findParam);
    if (slug == "hba-g96")
        return play<ts::Engine>(r, ts::parsePreset(text), ts::findParam);
    if (slug == "nitride")
        return play<hl::Engine>(r, hl::parsePreset(text), hl::findParam);
    if (slug == "kymogram")
        return play<vn::Engine>(r, vn::parsePreset(text), vn::findParam);
    if (slug == "vitrelith")
        return play<vt::Engine>(r, vt::parsePreset(text), vt::findParam);
    if (slug == "hba-2x9")
        return play<vl::Engine>(r, vl::parsePreset(text), vl::findParam);
    throw std::runtime_error("Register the instrument in engine.cpp");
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
