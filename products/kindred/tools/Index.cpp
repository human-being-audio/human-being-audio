// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Maps.h"
#include <juce_events/juce_events.h>
#include <algorithm>
#include <chrono>
#include <iostream>
#include <nlohmann/json.hpp>

int main(int argc, char** argv) {
    const juce::ScopedJuceInitialiser_GUI gui;
    using Clock = std::chrono::steady_clock;
    using Json = nlohmann::json;
    if (argc < 4) {
        std::cerr << "kd-index CATALOG ingest FOLDER | build NAME FOLDERS... | open NAME [REPEATS] | refresh NAME | "
                     "qualify NAME | dump NAME\n";
        return 1;
    }
    auto start = Clock::now();
    auto now = [&] { return std::chrono::duration<double, std::milli>(Clock::now() - start).count(); };
    auto progress = [&](kd::Stage stage, std::size_t n, std::size_t count) {
        std::cout << Json{{"ms", now()}, {"stage", static_cast<int>(stage)}, {"n", n}, {"count", count}} << std::endl;
    };
    const auto arg = [&](int i) { return juce::String::fromUTF8(argv[i]); };
    const auto command = arg(2), name = arg(3);
    try {
        const kd::Maps maps{juce::File(arg(1))};
        if (command == "ingest") {
            const auto s = maps.ingest(juce::File(name), {}, progress);
            if (!s)
                return 2;
            std::cout << Json{{"ms", now()},
                              {"files", s->files.size()},
                              {"hits", s->hits},
                              {"failures", s->issues.size()},
                              {"sourceBytes", s->bytes}}
                      << std::endl;
            return 0;
        }
        auto log = [&](const std::shared_ptr<kd::Library>& lib) {
            const auto elapsed = now();
            if (!lib)
                throw std::runtime_error("Cancelled.");
            Json roles;
            for (const auto& s : lib->sounds) {
                auto& v = roles[s.role().toStdString()];
                v = v.is_null() ? 1 : v.get<int>() + 1;
            }
            std::cout << Json{{"ms", elapsed},
                              {"name", lib->mapName.toStdString()},
                              {"id", lib->mapId.toStdString()},
                              {"sounds", lib->sounds.size()},
                              {"roles", roles},
                              {"hits", lib->hits},
                              {"shotChecks", std::count_if(lib->audio.begin(), lib->audio.end(),
                                                           [](const auto& a) { return a.oneShot >= 0.f; })},
                              {"duplicates", lib->duplicates},
                              {"failures", lib->failures}}
                      << std::endl;
        };
        kd::MapInfo info;
        info.name = name;
        if (command == "build") {
            for (int i = 4; i < argc; ++i)
                info.roots.emplace_back(arg(i));
            log(maps.build(info, {}, progress));
            return 0;
        }
        for (const auto& m : maps.list())
            if (m.name == name)
                info = m;
        if (info.id.isEmpty())
            throw std::invalid_argument("Unknown map.");
        if (command == "dump") {
            const auto lib = maps.open(info.id);
            auto sounds = Json::array();
            for (const auto& s : lib->sounds)
                sounds.push_back({{"path", s.path.getFullPathName().toStdString()},
                                  {"title", s.title.toStdString()},
                                  {"digest", juce::String::toHexString(s.clip.digest.data(),
                                                                       static_cast<int>(s.clip.digest.size()), 0)
                                                 .toStdString()},
                                  {"role", s.role().toStdString()},
                                  {"x", s.point.x},
                                  {"y", s.point.y}});
            std::cout << sounds << std::endl;
        } else if (command == "qualify")
            log(maps.qualify(info.id));
        else if (command == "refresh")
            log(maps.build(info, {}, progress, kd::Update::refresh));
        else if (command == "open") {
            const auto repeats = argc > 4 ? arg(4).getIntValue() : 1;
            if (repeats <= 0)
                throw std::invalid_argument("Invalid repeat count.");
            for (int i = 0; i < repeats; ++i) {
                start = Clock::now();
                log(maps.open(info.id));
            }
        } else
            throw std::invalid_argument("Invalid command.");
    } catch (const std::exception& e) {
        std::cerr << e.what() << std::endl;
        return 3;
    }
}
