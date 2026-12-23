// SPDX-License-Identifier: GPL-3.0-or-later
// The About page every studio editor shows. It is a plain JUCE component that needs only JUCE, the studio mark
// (HbaStudioArt.h) and the product's identity (studio/Product.h, from hba_product), so an editor without Visage shows
// it too.
#pragma once

#include <HbaStudioArt.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <studio/Product.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>

namespace hba::host {

struct StudioAboutConfig {
    const void* wordmarkData = nullptr;
    std::size_t wordmarkSize = 0;
    const void* monogramData = nullptr;
    std::size_t monogramSize = 0;
    // UTF-8 text (juce::String's plain const char* constructor is ASCII-only).
    const char* accessibilitySuffix = "";
    const char* headline = "";
    const char* body = "";
    std::uint32_t backgroundArgb = 0xff0b0e13u;
    std::uint32_t headlineArgb = 0xffe6ebf0u;
    std::uint32_t bodyArgb = 0xffb2bbc8u;
    // A product with no logotype file draws its own here, left-aligned in the wordmark's area.
    std::function<void(juce::Graphics&, juce::Rectangle<float>)> paintWordmark;
    float wordmarkWidth = 310.0f;
    float wordmarkHeight = 60.0f;
    float iconMaxSize = 224.0f;
    float iconWidthFrac = 0.24f;
    float topPadFrac = 0.19f;
    float headlineFont = 23.0f;
    float bodyFont = 17.0f;
    float bodyMaxWidth = 480.0f;
    float bodyHeight = 84.0f;
    int bodyMaxLines = 4;
};

// The About page of an editor built on the studio kit, the same in every product: the editor's black and
// ink, the logotype (the product's mark beside its name) 54 px high at its own proportions, the mark
// beside the text. The product adds its logo, its words and its accessibility suffix.
inline StudioAboutConfig kitAboutConfig(float wordmarkAspect) {
    StudioAboutConfig cfg;
    cfg.backgroundArgb = 0xff09090bu; // hba::kit::Theme::bg
    cfg.headlineArgb = 0xfff3f1ecu;   // hba::kit::Theme::ink
    cfg.bodyArgb = 0xffa9a7a2u;
    cfg.wordmarkHeight = 54.0f;
    cfg.wordmarkWidth = 54.0f * wordmarkAspect;
    cfg.iconMaxSize = 210.0f;
    cfg.iconWidthFrac = 0.22f;
    cfg.topPadFrac = 0.17f;
    cfg.headlineFont = 21.0f;
    cfg.bodyFont = 15.5f;
    cfg.bodyMaxWidth = 560.0f;
    cfg.bodyHeight = 90.0f;
    cfg.bodyMaxLines = 4;
    return cfg;
}

// The About page every editor shows: the studio's masthead (its mark, the publisher, the product's name, version and
// license, and links to what's new, the manual and the source) above the product's own page, which the config draws.
class StudioAboutPage : public juce::Component {
  public:
    explicit StudioAboutPage(const StudioAboutConfig& config) : config_(config) {
        setComponentID("aboutSheet");
        setTitle(juce::String("About ") + product::name);
        setDescription(juce::String(product::publisher) + " / " + product::name + " " + product::version + " / " +
                       product::license);
        setWantsKeyboardFocus(true);
        setFocusContainerType(FocusContainerType::keyboardFocusContainer);
        source_.setComponentID("aboutSource");
        source_.setTitle(juce::String(product::name) + " source code on GitHub");
        manual_.setComponentID("aboutManual");
        manual_.setTitle(juce::String(product::name) + " user manual");
        whatsNew_.setComponentID("aboutChangelog");
        whatsNew_.setTitle("What's new in " + juce::String(product::name) + ": every version's changes");
        close_.setComponentID("closeAbout");
        close_.setTitle("Close");
        close_.setTooltip("Close About (Escape)");
        close_.setMouseCursor(juce::MouseCursor::PointingHandCursor);
        close_.onClick = [this] { close(); };
        addAndMakeVisible(whatsNew_);
        addAndMakeVisible(manual_);
        addAndMakeVisible(source_);
        addAndMakeVisible(close_);
        if (config_.wordmarkData != nullptr && config_.wordmarkSize > 0u)
            wordmark_ = juce::Drawable::createFromImageData(config_.wordmarkData, config_.wordmarkSize);
        if (config_.monogramData != nullptr && config_.monogramSize > 0u)
            monogram_ = juce::Drawable::createFromImageData(config_.monogramData, config_.monogramSize);
        if (config_.accessibilitySuffix != nullptr && config_.accessibilitySuffix[0] != '\0')
            setDescription(getDescription() + juce::String::fromUTF8(config_.accessibilitySuffix));
    }

    void open() {
        setVisible(true);
        toFront(false);
        if (isShowing())
            grabKeyboardFocus();
    }

    void close() {
        setVisible(false);
        if (onClosed)
            onClosed();
    }

    bool keyPressed(const juce::KeyPress& key) override {
        if (key != juce::KeyPress::escapeKey)
            return false;
        close();
        return true;
    }

    void resized() override {
        // A narrow editor shortens "Source code" rather than cover the mark.
        for (const char* sourceLabel : {"Source code", "Source"}) {
            source_.setButtonText(sourceLabel);
            auto row = getLocalBounds().removeFromTop(kMasthead).reduced(16, 10);
            close_.setBounds(row.removeFromRight(44));
            row.removeFromRight(8);
            for (Link* link : {&source_, &manual_, &whatsNew_}) {
                link->setBounds(row.removeFromRight(link->naturalWidth()));
                row.removeFromRight(4);
            }
            if (whatsNew_.getX() >= kTitleLeft)
                break;
        }
    }

    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colour(config_.backgroundArgb));
        g.setColour(juce::Colours::white.withAlpha(0.16f));
        g.fillRect(20, 63, getWidth() - 40, 1);
        auto body = getLocalBounds()
                        .toFloat()
                        .withTrimmedTop(static_cast<float>(pageTop()))
                        .reduced(static_cast<float>(getWidth()) * 0.075f, 0);
        const float iconSize = juce::jmin(config_.iconMaxSize, body.getWidth() * config_.iconWidthFrac);
        const juce::Font headlineFont{juce::FontOptions(config_.headlineFont)};
        const auto headline = juce::String::fromUTF8(config_.headline);
        const float headlineWidth = juce::GlyphArrangement::getStringWidth(headlineFont, headline);
#if JUCE_IOS
        // A phone upright gives the words the mark's room, and as many lines as they take.
        const bool wordsOnly = headlineWidth > body.getWidth() - iconSize - 32.0f;
#else
        constexpr bool wordsOnly = false;
#endif
        const auto iconArea = wordsOnly ? juce::Rectangle<float>() : body.removeFromRight(iconSize);
        if (!wordsOnly)
            body.removeFromRight(32);
        body.removeFromTop(body.getHeight() * config_.topPadFrac);
        if (monogram_ != nullptr && !wordsOnly) {
            monogram_->drawWithin(g, {iconArea.getX(), body.getY(), iconSize, iconSize},
                                  juce::RectanglePlacement::centred, 1.0f);
        }
        if (wordmark_ != nullptr || config_.paintWordmark) {
            const auto area = body.removeFromTop(config_.wordmarkHeight).withWidth(config_.wordmarkWidth);
            if (wordmark_ != nullptr) {
                wordmark_->drawWithin(g, area, juce::RectanglePlacement::xLeft, 1.0f);
            } else {
                const juce::Graphics::ScopedSaveState state(g);
                config_.paintWordmark(g, area);
            }
        }
        body.removeFromTop(20);
        g.setFont(headlineFont);
        g.setColour(juce::Colour(config_.headlineArgb));
        if (wordsOnly && headlineWidth > body.getWidth())
            g.drawFittedText(headline, body.removeFromTop(60).toNearestInt(), juce::Justification::centredLeft, 2,
                             1.0f);
        else
            g.drawText(headline, body.removeFromTop(34), juce::Justification::centredLeft);
        body.removeFromTop(12);
        g.setColour(juce::Colour(config_.bodyArgb));
        g.setFont(juce::FontOptions(config_.bodyFont));
        g.drawFittedText(juce::String::fromUTF8(config_.body),
                         body.removeFromTop(wordsOnly ? 2.5f * config_.bodyHeight : config_.bodyHeight)
                             .withWidth(juce::jmin(config_.bodyMaxWidth, body.getWidth()))
                             .toNearestInt(),
                         juce::Justification::topLeft, wordsOnly ? 3 * config_.bodyMaxLines : config_.bodyMaxLines);
    }

    void paintOverChildren(juce::Graphics& g) override {
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImage(mark_, {23.0f, 15.0f, 34.0f, 34.0f});
        const auto version = juce::String(product::name) + "  /  " + product::version + "  /  " + product::license;
        auto title = titleArea();
        if (title.getWidth() < kTitleMin) {
            // No room beside the links: the version goes under the masthead, where pageTop() leaves its line.
            g.setColour(juce::Colour(0xffa8afb8));
            g.setFont(juce::FontOptions(13.0f));
            g.drawText(version, juce::Rectangle<int>(23, kMasthead, getWidth() - 46, kVersionLine),
                       juce::Justification::centredLeft);
            return;
        }
        g.setColour(juce::Colour(0xfff3f4f6));
        g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
        g.drawText(product::publisher, title.removeFromTop(35), juce::Justification::bottomLeft);
        g.setColour(juce::Colour(0xffa8afb8));
        g.setFont(juce::FontOptions(13.0f));
        g.drawText(version, title.removeFromTop(21), juce::Justification::centredLeft);
    }

    // Where the page below the masthead starts: under the version line when the masthead has no room for it.
    int pageTop() const { return titleArea().getWidth() < kTitleMin ? kMasthead + kVersionLine : kMasthead; }

    std::function<void()> onClosed;

  private:
    static constexpr int kTitleLeft = 68, kTitleMin = 96, kMasthead = 64, kVersionLine = 22;

    juce::Rectangle<int> titleArea() const {
        return getLocalBounds().removeFromTop(kMasthead).withLeft(kTitleLeft).withRight(whatsNew_.getX() - 12);
    }

    static juce::FontOptions linkFont() { return juce::FontOptions(14.0f); }

    static void paintFocus(juce::Graphics& g, const juce::Button& button) {
        if (!button.hasKeyboardFocus(true))
            return;
        g.setColour(juce::Colour(0xff86cce9));
        g.drawRoundedRectangle(button.getLocalBounds().toFloat().reduced(2), 4, 1);
    }

    struct Close : juce::Button {
        Close() : juce::Button("Close") {}
        void paintButton(juce::Graphics& g, bool hover, bool down) override {
            const auto c = getLocalBounds().toFloat().getCentre();
            g.setColour(hover || down ? juce::Colours::white : juce::Colour(0xffb6bec8));
            g.drawLine(c.x - 6, c.y - 6, c.x + 6, c.y + 6, 1.7f);
            g.drawLine(c.x + 6, c.y - 6, c.x - 6, c.y + 6, 1.7f);
            paintFocus(g, *this);
        }
    };

    struct Link : juce::HyperlinkButton {
        Link(const char* label, const char* url) : HyperlinkButton(label, juce::URL(url)) {}
        // The label, a gap, the arrow, and the padding either side.
        int naturalWidth() const {
            const auto label = juce::GlyphArrangement::getStringWidth(juce::Font(linkFont()), getButtonText());
            return static_cast<int>(std::ceil(label)) + 6 + kArrow + 2 * kPad;
        }
        void paintButton(juce::Graphics& g, bool hover, bool down) override {
            g.setColour(hover || down ? juce::Colours::white : juce::Colour(0xffbac3cf));
            g.setFont(linkFont());
            auto area = getLocalBounds().toFloat().reduced(kPad, 0);
            auto arrow = area.removeFromRight(kArrow).getCentre();
            g.drawText(getButtonText(), area, juce::Justification::centredLeft);
            g.drawLine(arrow.x - 3, arrow.y + 3, arrow.x + 3, arrow.y - 3, 1.3f);
            g.drawLine(arrow.x - 3, arrow.y - 3, arrow.x + 3, arrow.y - 3, 1.3f);
            g.drawLine(arrow.x + 3, arrow.y - 3, arrow.x + 3, arrow.y + 3, 1.3f);
            paintFocus(g, *this);
        }
        static constexpr int kPad = 6, kArrow = 12;
    };

    StudioAboutConfig config_;
    Close close_;
    Link whatsNew_{"What's new", product::changelog};
    Link manual_{"Manual", product::manual};
    Link source_{"Source code", product::source};
    const juce::Image mark_ = juce::ImageCache::getFromMemory(HbaStudioArt::mark_png, HbaStudioArt::mark_pngSize);
    std::unique_ptr<juce::Drawable> wordmark_;
    std::unique_ptr<juce::Drawable> monogram_;
};

} // namespace hba::host
