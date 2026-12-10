// SPDX-License-Identifier: GPL-3.0-or-later
// Shared JUCE AudioProcessorEditor + About overlay hosting an embedded VisageSurface.
#pragma once

#include <HbaStudioArt.h>
#include <hba/host/accessible_controls.h>
#include <hba/host/editor_scale.h>
#include <hba/host/preset_library.h>
#include <hba/host/visage_surface.h>
#include <hba/kit/model.h>
#include <hba/ui/editor_size.h>
#include <hba/ui/preset_menu.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <studio/Product.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <type_traits>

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
        // A narrow editor (Ligature Link's at its smallest) shortens "Source code" rather than cover the mark.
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
        auto iconArea = body.removeFromRight(iconSize);
        body.removeFromRight(32);
        body.removeFromTop(body.getHeight() * config_.topPadFrac);
        if (monogram_ != nullptr) {
            monogram_->drawWithin(g, {iconArea.getX(), body.getY(), iconSize, iconSize},
                                  juce::RectanglePlacement::centred, 1.0f);
        }
        if (wordmark_ != nullptr) {
            wordmark_->drawWithin(g, body.removeFromTop(config_.wordmarkHeight).withWidth(config_.wordmarkWidth),
                                  juce::RectanglePlacement::xLeft, 1.0f);
        }
        body.removeFromTop(20);
        g.setFont(juce::FontOptions(config_.headlineFont));
        g.setColour(juce::Colour(config_.headlineArgb));
        g.drawText(juce::String::fromUTF8(config_.headline), body.removeFromTop(34), juce::Justification::centredLeft);
        body.removeFromTop(12);
        g.setColour(juce::Colour(config_.bodyArgb));
        g.setFont(juce::FontOptions(config_.bodyFont));
        g.drawFittedText(juce::String::fromUTF8(config_.body),
                         body.removeFromTop(config_.bodyHeight)
                             .withWidth(juce::jmin(config_.bodyMaxWidth, body.getWidth()))
                             .toNearestInt(),
                         juce::Justification::topLeft, config_.bodyMaxLines);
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

// The kit model an open editor draws, or null for an editor drawn from another model. The tests every product runs
// (modules/plugin-host/tests) reach it through this and edit as a player does.
class KitModelHost {
  public:
    virtual hba::kit::Model* kitModel() = 0;

  protected:
    ~KitModelHost() = default;
};

// Message thread only. ModelT is built from the processor, supplies presets(), isSlotB(), savePreset(), copyAB()
// and loadPreset(index), and takes the host's preset menu (openHostPresetMenu); a kit model also takes the size
// hooks (editorScale, openEditorSizeMenu) its top bar offers. ViewT, the product's ui::Editor, is built from (model,
// showAbout callback) and supplies rootFrame(), attach(nativeHandle, width, height), detach() and setSize(width,
// height), plus eventFd() and dispatchEvents() on Linux; it forwards them to the hba::ui::StudioEditorWindow it hosts
// (a kit editor's Shell::host()), which implements every one.
//
// The editor is drawn at `design` and shown at a scale (hba/ui/editor_size.h). It opens at the scale the session
// saved, else at the product's size for new instances, else at the largest step up to 100 % that fits the screen;
// whichever it is, never larger than that screen holds. A size the player picks from the menu goes into the session
// and becomes the product's size for new instances; one they drag the corner to goes into the session.
template <typename ProcessorT, typename ModelT, typename ViewT>
class StudioPluginEditor : public juce::AudioProcessorEditor, public KitModelHost {
  public:
    StudioPluginEditor(ProcessorT& owner, hba::ui::EditorDesign design, std::uint32_t backgroundArgb,
                       const StudioAboutConfig& about)
        : AudioProcessorEditor(owner), model_(owner), sessionHooked_(hookSession(model_, owner)),
          view_(model_, [this] { showAbout(); }), controls_(view_.rootFrame(), owner), about_(about),
          backgroundArgb_(backgroundArgb), session_(sessionTree(owner)), design_(design.extent),
          scaleDefault_(owner.getName()) {
#if JUCE_WINDOWS
        nativeHost_.onNativeResize = [this](int width, int height) {
            if (width <= 0 || height <= 0)
                return;
            if (attachedTo_ != nullptr)
                view_.setSize(width, height);
            else
                attachWhenOnScreen();
        };
#endif
        nativeHost_.setComponentID("instrumentSurface");
        addAndMakeVisible(nativeHost_);
        addAndMakeVisible(controls_);
        addChildComponent(about_);
        model_.openHostPresetMenu = [this](visage::Frame& anchor) { openPresetMenu(anchor); };
        about_.onClosed = [this] {
            controls_.setVisible(true);
            nativeHost_.setVisible(true);
            attachWhenOnScreen();
        };
        if constexpr (requires { model_.setDragSource(this); })
            model_.setDragSource(this);
        if constexpr (requires { model_.openEditorSizeMenu; }) {
            model_.editorScale = [this] { return scale(); };
            model_.openEditorSizeMenu = [this](visage::Frame& anchor) { openSizeMenu(anchor); };
        }
        static_assert(
            !requires { owner.presets; } || requires { owner.programs.select(0); },
            "Declare a public `hba::host::HostPrograms programs{*this, presets};` right after the "
            "processor's presets (hba/host/host_programs.h): the host's program list and the library's "
            "file actions come from it.");
        if constexpr (requires {
                          owner.programs.select(0);
                          model_.presetFiles;
                      }) {
            programRoute_.emplace(owner.programs, [this](int index) { model_.loadPreset(index); });
            presetLibrary_.emplace(owner.programs, model_, *this);
        }
        setOpaque(true);
        setResizable(true, true);
        const auto smallest = hba::ui::scaledExtent(design_, hba::ui::kMinEditorScale);
        const auto largest = hba::ui::scaledExtent(design_, hba::ui::kMaxEditorScale);
        setResizeLimits(smallest.width, smallest.height, largest.width, largest.height);
        getConstrainer()->setFixedAspectRatio(static_cast<double>(design_.width) / static_cast<double>(design_.height));
        showAtScale(openingScale());
        settingSize_ = false;
    }

    ~StudioPluginEditor() override {
#if JUCE_WINDOWS
        nativeHost_.onNativeResize = {};
#endif
        if constexpr (requires { model_.openEditorSizeMenu; }) {
            model_.editorScale = {};
            model_.openEditorSizeMenu = {};
        }
        presetLibrary_.reset();
        programRoute_.reset();
        detachView();
    }

    hba::kit::Model* kitModel() override {
        if constexpr (std::is_base_of_v<hba::kit::Model, ModelT>)
            return &model_;
        else
            return nullptr;
    }

    void paint(juce::Graphics& g) override { g.fillAll(juce::Colour(backgroundArgb_)); }

    void resized() override {
        nativeHost_.setBounds(getLocalBounds());
        controls_.setBounds(getLocalBounds());
        about_.setBounds(getLocalBounds());
#if !JUCE_WINDOWS
        if (attachedTo_ != nullptr)
            view_.setSize(getWidth(), getHeight());
#endif
        // Any size not set here is the player's: a corner drag, or the host's window edge.
        // A host that ignores the size limits (a 0 x 0 window) leaves the kept size as it was.
        if (!settingSize_ && hba::ui::isEditorScale(scale()))
            setSessionEditorScale(session_, scale());
    }

    // The scale the editor is shown at: 1 is its design size.
    double scale() const { return static_cast<double>(getWidth()) / static_cast<double>(design_.width); }

    void parentHierarchyChanged() override { attachWhenOnScreen(); }

    void showAbout() {
        if (about_.isVisible())
            return;
        controls_.setVisible(false);
        nativeHost_.setVisible(false);
        about_.open();
    }

  protected:
    // The work area (the screen less its system bars) of the screen around `point`, in the editor's logical pixels.
    static hba::ui::EditorExtent workAreaAround(juce::Point<float> point) {
        const auto& displays = juce::Desktop::getInstance().getDisplays();
        const auto* display = displays.getDisplayForPoint(point);
        if (display == nullptr)
            display = displays.getPrimaryDisplay();
        if (display == nullptr)
            return hba::ui::kSmallestWorkArea;
        const auto area = display->userBounds.toNearestInt();
        return {area.getWidth(), area.getHeight()};
    }

    // The editor opens where the player just double-clicked the plug-in, so on the screen under the pointer.
    double openingScale() const {
        const auto workArea = workAreaAround(juce::Desktop::getInstance().getMainMouseSource().getScreenPosition());
        auto kept = sessionEditorScale(session_);
        if (!kept)
            kept = scaleDefault_.get();
        if (kept && hba::ui::fitsWorkArea(hba::ui::scaledExtent(design_, *kept), workArea))
            return *kept;
        return hba::ui::openingPercent(design_, workArea) / 100.0;
    }

    void showAtScale(double s) {
        const auto extent = hba::ui::scaledExtent(design_, s);
        const juce::ScopedValueSetter<bool> setting(settingSize_, true);
        setSize(extent.width, extent.height);
    }

    void chooseScale(double s) {
        showAtScale(s);
        setSessionEditorScale(session_, s);
        scaleDefault_.set(s);
    }

    void openSizeMenu(visage::Frame& anchor) {
        juce::PopupMenu menu;
        const int now = juce::roundToInt(scale() * 100.0);
        for (std::size_t i = 0; i < hba::ui::kEditorScalePercents.size(); ++i) {
            const int percent = hba::ui::kEditorScalePercents[i];
            menu.addItem(static_cast<int>(i) + 1, juce::String(percent) + "%", true, percent == now);
        }
        const auto area = controlBounds(anchor, view_.rootFrame(), getWidth());
        menu.showMenuAsync(
            juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(localAreaToGlobal(area)),
            [editor = juce::Component::SafePointer<StudioPluginEditor>(this)](int selection) {
                if (!editor || selection <= 0)
                    return;
                editor->chooseScale(hba::ui::kEditorScalePercents[static_cast<std::size_t>(selection - 1)] / 100.0);
            });
    }

    // A product's own preset-level items (starting points), between the presets and Mutate: added with ids
    // from firstId up, and handed back to presetAction as id - firstId.
    virtual void addPresetActions(juce::PopupMenu& /*menu*/, int /*firstId*/) {}
    virtual void presetAction(int /*index*/) {}

    void openPresetMenu(visage::Frame& anchor) {
        // Item ids: preset index + 1 (JUCE reserves 0 for "dismissed"), then count + 1 / count + 2, Mutate at
        // count + 3, then the product's actions.
        juce::PopupMenu menu;
        const auto presets = model_.presets();
        const int count = static_cast<int>(presets.size());
        hba::ui::forEachPresetGroup(presets, [&](const auto& category, std::size_t first, std::size_t last) {
            juce::PopupMenu group;
            for (std::size_t i = first; i < last; ++i)
                group.addItem(static_cast<int>(i) + 1, juce::String::fromUTF8(presets[i].name.c_str()));
            menu.addSubMenu(juce::String::fromUTF8(category.c_str()), group);
        });
        menu.addSeparator();
        const int mutateId = count + 3;
        const int actionsAt = count + 4;
        addPresetActions(menu, actionsAt);
        if constexpr (requires { model_.mutates(); })
            if (model_.mutates())
                menu.addItem(mutateId, "Mutate");
        menu.addSeparator(); // JUCE drops it when no action went in
        menu.addItem(count + 1, hba::ui::kSaveUserPresetLabel);
        menu.addItem(count + 2, hba::ui::copyABMenuLabel(model_.isSlotB()));
        const auto area = controlBounds(anchor, view_.rootFrame(), getWidth());
        menu.showMenuAsync(
            juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(localAreaToGlobal(area)),
            [editor = juce::Component::SafePointer<StudioPluginEditor>(this), count, mutateId,
             actionsAt](int selection) {
                if (!editor || selection == 0)
                    return;
                if (selection == count + 1)
                    editor->model_.savePreset();
                else if (selection == count + 2)
                    editor->model_.copyAB();
                else if (selection == mutateId) {
                    if constexpr (requires { editor->model_.mutate(); })
                        editor->model_.mutate();
                } else if (selection >= actionsAt)
                    editor->presetAction(selection - actionsAt);
                else
                    editor->model_.loadPreset(selection - 1);
            });
    }

    void attachWhenOnScreen() {
        auto* peer = getPeer();
        if (peer == nullptr) {
            detachView();
            return;
        }
        if (about_.isVisible())
            return;
        auto* nativeView = nativeHost_.nativeHandle(peer);
        if (nativeView == attachedTo_)
            return;

        detachView();
        if (nativeView == nullptr)
            return;
#if JUCE_WINDOWS
        // The host can request a different VST3 scale from the desktop DPI.
        const auto bounds = nativeHost_.clientBounds();
        if (bounds.isEmpty())
            return;
        view_.attach(nativeView, bounds.getWidth(), bounds.getHeight());
#else
        view_.attach(nativeView, getWidth(), getHeight());
#endif
        attachedTo_ = nativeView;
#if JUCE_MAC || JUCE_WINDOWS
        if (dynamic_cast<juce::FileDragAndDropTarget*>(this) != nullptr)
            nativeHost_.useHostFileDropTarget();
#endif
#if JUCE_LINUX
        // The embedded Visage window owns a separate X11 connection.
        if (const int fd = view_.eventFd(); fd >= 0)
            juce::LinuxEventLoop::registerFdCallback(fd, [this](int) { view_.dispatchEvents(); });
#endif
    }

    void detachView() {
#if JUCE_LINUX
        if (const int fd = view_.eventFd(); fd >= 0)
            juce::LinuxEventLoop::unregisterFdCallback(fd);
#endif
        view_.detach();
        attachedTo_ = nullptr;
    }

    // What a kit model reads from the processor itself, wired before the view is built so its pages see it: the
    // on-render Quality (hba/host/render_quality.h), MPE (hba/host/mpe.h) and the CPU use (hba/host/cpu_load.h). The
    // hooks hold the processor, which outlives the editor.
    static bool hookSession(ModelT& model, ProcessorT& owner) {
        if constexpr (requires {
                          model.setRenderQuality;
                          owner.renderQuality.set(0);
                      }) {
            model.renderQuality = [&owner] { return owner.renderQuality.step(); };
            model.setRenderQuality = [&owner](int step) { owner.renderQuality.set(step); };
        }
        if constexpr (requires {
                          model.setMpe;
                          owner.mpe.set(true);
                      }) {
            model.mpe = [&owner] { return owner.mpe.on(); };
            model.setMpe = [&owner](bool on) { owner.mpe.set(on); };
        }
        if constexpr (requires {
                          model.cpuLoad;
                          owner.cpuLoad.load();
                      })
            model.cpuLoad = [&owner] { return owner.cpuLoad.load(); };
        return true;
    }

    ModelT model_;
    bool sessionHooked_ = false;
    // While the editor is open a program the host picks loads as a pick in the library does (one undo step), and
    // the library's file actions are on offer.
    std::optional<ProgramRoute> programRoute_;
    std::optional<PresetLibrary> presetLibrary_;
    VisageSurface nativeHost_; // The embedded renderer must be destroyed before its native parent.
    ViewT view_;
    AccessibleControls controls_;
    StudioAboutPage about_;
    void* attachedTo_ = nullptr;
    std::uint32_t backgroundArgb_ = 0xff0b0e13u;
    juce::ValueTree& session_; // the processor's own tree, which a reloaded session replaces in place
    hba::ui::EditorExtent design_;
    EditorScaleDefault scaleDefault_;
    bool settingSize_ = true; // until the constructor has shown the editor at its opening scale

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StudioPluginEditor)
};

} // namespace hba::host
