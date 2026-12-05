// SPDX-License-Identifier: AGPL-3.0-or-later
#include "theme.h"

#include <catch2/catch_test_macros.hpp>

#include <fstream>
#include <regex>
#include <sstream>
#include <string>

TEST_CASE("Strike Body's light is the hue its website card uses", "[ui]") {
    std::ifstream file(SB_CATALOG_FILE);
    REQUIRE(file.is_open());
    std::stringstream text;
    text << file.rdbuf();
    const std::string catalog = text.str();
    std::smatch hue;
    REQUIRE(std::regex_search(catalog, hue, std::regex(R"re("strike-body":\s*\{[^}]*?\bhue:\s*(\d+))re")));
    INFO("kHue in ui/src/theme.h and the strike-body hue in web/lib/catalog.mjs name one light: change them together");
    CHECK(sb::ui::kHue == static_cast<float>(std::stoi(hue[1].str())));
}
