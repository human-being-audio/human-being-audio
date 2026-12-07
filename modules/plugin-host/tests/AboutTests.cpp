// SPDX-License-Identifier: GPL-3.0-or-later
// The About page every editor shares (modules/studio-ui/StudioAbout.h), built by hba_product_tests against each
// product's plug-in.
#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>
#include <studio/Product.h>

#include <algorithm>
#include <memory>

namespace {
// Whether anything as bright as the masthead's grey text is drawn in `area`.
bool drawnIn(const juce::Image& shot, juce::Rectangle<int> area) {
    area = area.getIntersection(shot.getBounds());
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
            if (shot.getPixelAt(x, y).getBrightness() > 0.45f)
                return true;
    return false;
}
} // namespace

TEST_CASE("About links to the product's changelog on the site, in reach of the keyboard and a screen reader",
          "[about]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    REQUIRE(processor != nullptr);
    processor->prepareToPlay(48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> editor(processor->createEditorAndMakeActive());
    REQUIRE(editor != nullptr);
    auto* sheet = editor->findChildWithID("aboutSheet");
    REQUIRE(sheet != nullptr);
    sheet->setBounds(0, 0, 1100, 700);

    auto* whatsNew = dynamic_cast<juce::HyperlinkButton*>(sheet->findChildWithID("aboutChangelog"));
    auto* manual = dynamic_cast<juce::HyperlinkButton*>(sheet->findChildWithID("aboutManual"));
    REQUIRE(whatsNew != nullptr);
    REQUIRE(manual != nullptr);
    // At the installed version: the page reads the fragment and says whether a newer one is out (web/lib/changelog.ts).
    // toString(true) is what the click sends the browser, the fragment included.
    CHECK(whatsNew->getURL().toString(true) == juce::String("https://humanbeingaudio.com/plugins/") +
                                                   hba::product::slug + "/changelog#" + hba::product::version);
    CHECK(whatsNew->getButtonText() == "What's new");
    CHECK(whatsNew->getTitle().contains(hba::product::name));

    // In the masthead beside Manual, clear of the studio mark (x 23 to 57) and of every other control, each label
    // whole: at the narrowest About any editor shows (Ligature Link's, 580 wide, at 70 %), at a 1280-wide editor's
    // 70 % and at its 200 %.
    for (const int width : {406, 896, 2560}) {
        INFO("About " << width << " wide");
        sheet->setBounds(0, 0, width, 700);
        CHECK(whatsNew->getBottom() <= 64);
        CHECK(whatsNew->getRight() <= manual->getX());
        CHECK(whatsNew->getX() >= 64);
        // The version is always drawn: beside the mark where the masthead has room, else on its own line under it.
        sheet->setVisible(true);
        const juce::Image shot = sheet->createComponentSnapshot(sheet->getLocalBounds(), true, 1.0f);
        const bool beside = drawnIn(shot, {68, 37, std::max(0, whatsNew->getX() - 12 - 68), 17});
        const bool under = drawnIn(shot, {23, 66, width - 46, 18});
        CHECK(beside != under);
        if (width == 406)
            CHECK(under);
        for (auto* child : sheet->getChildren()) {
            if (auto* link = dynamic_cast<juce::HyperlinkButton*>(child)) {
                const auto label =
                    juce::GlyphArrangement::getStringWidth(juce::Font(juce::FontOptions(14.0f)), link->getButtonText());
                CHECK(static_cast<float>(link->getWidth()) >= label + 24.0f);
            }
            for (auto* other : sheet->getChildren())
                if (other != child && other->isVisible() && child->isVisible())
                    CHECK_FALSE(child->getBounds().intersects(other->getBounds()));
        }
    }
    sheet->setBounds(0, 0, 1100, 700);

    // Tab reaches it from the sheet, and a screen reader reads it as a link by its title.
    CHECK(whatsNew->getWantsKeyboardFocus());
    CHECK(whatsNew->isAccessible());
    const auto order = sheet->createKeyboardFocusTraverser()->getAllComponents(sheet);
    CHECK(std::find(order.begin(), order.end(), whatsNew) != order.end());

    // Set HBA_ABOUT_PNG to a path to look at the page.
    if (const auto path = juce::SystemStats::getEnvironmentVariable("HBA_ABOUT_PNG", {}); path.isNotEmpty()) {
        sheet->setVisible(true);
        const juce::Image shot = sheet->createComponentSnapshot(sheet->getLocalBounds(), true, 2.0f);
        juce::FileOutputStream out{juce::File(path)};
        out.setPosition(0);
        out.truncate();
        juce::PNGImageFormat().writeImageToStream(shot, out);
    }
}
