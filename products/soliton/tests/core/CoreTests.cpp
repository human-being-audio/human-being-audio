// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "so/preset.h"
#include <catch2/catch_test_macros.hpp>
#include <set>

TEST_CASE("Eight banks of eight are addressable, starting with the macro bank") {
    std::set<std::string_view> keys;
    for (std::size_t i = 0; i < so::kParams.size(); ++i) {
        const auto& row = so::kParams[i];
        CAPTURE(row.key);
        REQUIRE(keys.insert(row.key).second);
        REQUIRE(row.automatable == (i < 64));
        if (i < 8)
            CHECK(row.id == so::macroParam(static_cast<int>(i)));
        else if (i < 64)
            CHECK(so::Matrix::destFor(row.id).has_value());
        for (int step = 0; step <= 100; ++step) {
            const float x = so::fromNormalized(row, static_cast<float>(step) * .01f);
            CHECK(std::abs(so::fromNormalized(row, so::toNormalized(row, x)) - x) <= 2.e-6f * (row.max - row.min));
        }
    }
}

TEST_CASE("Presets reject bad embedded sources and invalid via controls") {
    using namespace so;
    Preset p;
    p.routes[0] = {
        .source = ModSource::macro1, .dest = *Matrix::destFor(ParamId::prism), .amount = .43f, .via = ModSource::wheel};
    auto text = serializePreset(p);
    const auto parsed = parsePreset(text);
    REQUIRE(parsed);
    CHECK(parsed->routes == p.routes);
    std::string reason;
    CHECK_FALSE(parsePreset(text.substr(0, text.rfind('}')) + R"(,"image":"bad"})", &reason));
    CHECK_FALSE(reason.empty());
    const auto pos = text.find("Wheel");
    REQUIRE(pos != std::string::npos);
    text.replace(pos, 5, "Unknown");
    CHECK_FALSE(parsePreset(text));
}
