// SPDX-License-Identifier: GPL-3.0-or-later
// Unified Human Being Audio web showcase renderer.
// Links the pure C++20 engines (LivecutEngine, tf_engine, pf_engine, cl_engine, tg_engine, sb_engine, pv_engine,
// ln_engine) to render 48 composed, parameter-automated, record-ready musical clips (6 per product) at 48 kHz stereo
// float WAV + catalog metadata JSON.

#include "showcase_common.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string_view>

namespace hba::showcase {
namespace {

// The products the showcase renders, in order. factory/quality/native.py's SHOWCASE_PRODUCTS names the same slugs
// (test_native.py checks it against this table and CMakeLists.txt).
struct ShowcaseProduct {
    std::string_view slug;
    void (*render)(const fs::path& repoRoot, const fs::path& outDir);
};

constexpr ShowcaseProduct kProducts[] = {
    {"livecut-redux", renderLivecutClips},  {"tract-form", renderTractFormClips},
    {"pole-field", renderPoleFieldClips},   {"cutline", renderCutlineClips},
    {"torus-glide", renderTorusGlideClips}, {"strike-body", renderStrikeBodyClips},
    {"prism-vein", renderPrismVeinClips},   {"lineage", renderLineageClips},
    {"diptych", renderDiptychClips},
};

} // namespace
} // namespace hba::showcase

int main(int argc, char** argv) {
    using namespace hba::showcase;
    if (argc < 3 || argc > 4) {
        std::cerr << "usage: studio-showcase <repo-root> <out-wav-dir> [product]\n";
        return 2;
    }
    const fs::path repoRoot = argv[1];
    const fs::path outDir = argv[2];
    const std::string_view onlyProduct = (argc == 4) ? std::string_view(argv[3]) : std::string_view{};
    fs::create_directories(outDir);

    try {
        if (onlyProduct.empty()) {
            std::cout << "Rendering Human Being Audio Studio Showcase (48 clips)...\n";
            for (const auto& product : kProducts)
                product.render(repoRoot, outDir);
        } else {
            std::cout << "Rendering Human Being Audio Showcase (" << onlyProduct << ")...\n";
            const auto* product = std::find_if(std::begin(kProducts), std::end(kProducts),
                                               [&](const ShowcaseProduct& p) { return p.slug == onlyProduct; });
            if (product == std::end(kProducts)) {
                std::cerr << "ERROR: unknown showcase product '" << onlyProduct << "'\n";
                return 2;
            }
            product->render(repoRoot, outDir);
        }

        nlohmann::ordered_json arr = nlohmann::ordered_json::array();
        for (const auto& c : manifest()) {
            arr.push_back({
                {"product", c.product},
                {"id", c.id},
                {"title", c.title},
                {"tag", c.tag},
                {"bpm", c.bpm},
                {"key", c.key},
                {"note", c.note},
                {"wav", c.wavPath},
            });
        }
        std::ofstream mf(outDir / "raw-manifest.json");
        mf << arr.dump(2) << "\n";
        std::cout << "Rendered " << manifest().size() << " clips -> " << outDir << "\n";
    } catch (const std::exception& e) {
        std::cerr << "ERROR: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
