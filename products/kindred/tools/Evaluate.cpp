// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Use the production decoder, index, classes and search for a folder of blinded numeric samples.
// Export IDs, predictions and geometry only. Refuse a pre-existing result, skips or non-numeric filenames.
#include "Library.h"
#include <juce_events/juce_events.h>
#include <nlohmann/json.hpp>
#include <iostream>
#include <fstream>
#include <filesystem>
#include <chrono>
#include <set>

int main(int argc, char** argv) {
    const juce::ScopedJuceInitialiser_GUI gui;
    using Clock = std::chrono::steady_clock;
    try {
        if (argc != 3)
            throw std::invalid_argument("kd-evaluate <numbered folder> <new output file>");
        const auto cwd = juce::File::getCurrentWorkingDirectory();
        const auto root = cwd.getChildFile(juce::String::fromUTF8(argv[1]));
        const auto outfile = cwd.getChildFile(juce::String::fromUTF8(argv[2]));
        if (!root.isDirectory() || outfile.exists())
            throw std::invalid_argument("Invalid input or output in use");
        const auto cache = outfile.getParentDirectory().getChildFile(outfile.getFileNameWithoutExtension() + "-index");
        auto start = Clock::now();
        const auto lib = kd::scan(root, cache, {}, {});
        const double ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        if (!lib || lib->sounds.empty() || !lib->issues.empty() || !lib->notice.isEmpty())
            throw std::runtime_error("Blinded folder contained unsupported files or duplicates, or index failed");
        nlohmann::json rows = nlohmann::json::array();
        std::set<std::string> unique;
        auto id = [&](std::size_t i) { return lib->sounds[i].path.getFileNameWithoutExtension().toStdString(); };
        for (std::size_t i = 0; i < lib->sounds.size(); ++i) {
            const auto name = id(i);
            if (name.empty() || name.find_first_not_of("0123456789") != std::string::npos ||
                !unique.insert(name).second)
                throw std::invalid_argument("Expected a unique numeric ID for each sound");
            const auto& s = lib->sounds[i];
            nlohmann::json matching;
            for (int mode = 0; mode < 6; ++mode) {
                std::vector<std::string> hits;
                for (auto hit : lib->nearby(i, static_cast<kd::Match>(mode)))
                    hits.push_back(id(hit.index));
                matching.push_back(hits);
            }
            rows.push_back({{"id", name},
                            {"x", s.point.x},
                            {"y", s.point.y},
                            {"file", lib->audio[i].category},
                            {"library", s.scores},
                            {"oneShot", lib->audio[i].oneShot},
                            {"kitScore", lib->sounds[i].clip.kitScore(lib->audio[i].oneShot)},
                            {"ranked", matching}});
        }
        std::ofstream out(std::filesystem::path(outfile.getFullPathName().toStdString()));
        out << nlohmann::json{{"rows", rows}, {"cached", lib->hits}, {"scan_ms", ms}}.dump() << std::endl;
        if (!out)
            throw std::runtime_error("Failed writing output");
        std::cout << lib->sounds.size() << " indexed, " << lib->hits << " cached. Scan time " << ms << " ms\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
