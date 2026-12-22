// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/host/kit_menu.h>

#include <catch2/catch_test_macros.hpp>

TEST_CASE("A JUCE menu becomes the kit's with every option in place", "[host][menu]") {
    juce::PopupMenu keys;
    keys.addItem(2, juce::String::fromUTF8("Caf\xc3\xa9 Keys"));
    keys.addItem(3, "Halide Grand", true, true);
    juce::PopupMenu menu;
    menu.addSubMenu("Keys", keys, true, juce::Image(), true);
    menu.addSeparator();
    menu.addItem(9, "Mutate", false);

    const auto kit = hba::host::kitMenu(menu);
    REQUIRE(kit.size() == 3);
    REQUIRE(kit.options()[0].size() == 2);
    CHECK(kit.options()[0].name().toUtf8() == "Keys");
    CHECK(kit.options()[0].selected());
    CHECK(kit.options()[0].options()[0].name().toUtf8() == "Caf\xc3\xa9 Keys");
    CHECK(kit.options()[0].options()[0].id() == 2);
    CHECK(kit.options()[0].options()[1].selected());
    CHECK(kit.options()[1].isBreak());
    CHECK(kit.options()[2].id() == 9);
    CHECK_FALSE(kit.options()[2].enabled());
}
