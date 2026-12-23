// SPDX-License-Identifier: GPL-3.0-or-later
// Shared JUCE AudioProcessorEditor + About overlay hosting an embedded VisageSurface.
#pragma once

#include <hba/host/about_page.h>
#include <hba/host/accessible_controls.h>
#include <hba/host/editor_dock.h>
#include <hba/host/editor_scale.h>
#include <hba/host/juce_menu.h>
#include <hba/host/kit_menu.h>
#include <hba/host/kit_model_host.h>
#include <hba/host/preset_library.h>
#include <hba/host/tuning.h>
#include <hba/host/visage_surface.h>
#include <hba/kit/model.h>
#include <hba/ui/editor_size.h>
#include <hba/ui/menu.h>
#include <hba/ui/preset_menu.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <type_traits>
#include <utility>

namespace hba::host {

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
#if JUCE_IOS && defined(HBA_EDITOR_DOCK)
        dock_ = makeEditorDock(owner);
        if (dock_ != nullptr) {
            dock_->onShareChanged = [this] { resized(); };
            addAndMakeVisible(*dock_);
        }
#endif
        addChildComponent(about_);
        model_.openHostPresetMenu = [this](visage::Frame& anchor) { openPresetMenu(anchor); };
        if constexpr (std::is_base_of_v<hba::kit::Model, ModelT>)
            model_.hostParameterMenu = [this](std::string_view key) { return parameterMenu(key); };
        about_.onClosed = [this] {
            controls_.setVisible(true);
            nativeHost_.setVisible(true);
            if (dock_ != nullptr)
                dock_->setVisible(true);
            attachWhenOnScreen();
        };
        if constexpr (requires { model_.setDragSource(this); })
            model_.setDragSource(this);
#if !JUCE_IOS // there the app's window or a host's view decides the size
        if constexpr (requires { model_.openEditorSizeMenu; }) {
            model_.editorScale = [this] { return scale(); };
            model_.openEditorSizeMenu = [this](visage::Frame& anchor) { openSizeMenu(anchor); };
        }
#endif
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
        if constexpr (requires {
                          owner.tuning.reset();
                          model_.tuning;
                      }) {
            tuningFiles_.emplace(owner.tuning, model_, *this);
        }
        setOpaque(true);
#if JUCE_IOS
        // The app's window or a host's view decides the editor's area, and JUCE's AUv3 wrapper offers a host only
        // the view sizes these limits accept: all of them. surfaceArea() shows the design whole inside the area.
        setResizable(true, false);
        setResizeLimits(1, 1, 16384, 16384);
        if constexpr (requires { view_.setCornerInset(0.0f); })
            nativeHost_.onLayout = [this] { view_.setCornerInset(nativeHost_.cornerInset()); };
        screenRegions_.onChange = [this] { resized(); };
        addAndMakeVisible(screenRegions_);
#else
        setResizable(true, true);
        const auto smallest = hba::ui::scaledExtent(design_, hba::ui::kMinEditorScale);
        const auto largest = hba::ui::scaledExtent(design_, hba::ui::kMaxEditorScale);
        setResizeLimits(smallest.width, smallest.height, largest.width, largest.height);
        getConstrainer()->setFixedAspectRatio(static_cast<double>(design_.width) / static_cast<double>(design_.height));
#endif
        showAtScale(openingScale());
        settingSize_ = false;
    }

    ~StudioPluginEditor() override {
#if JUCE_WINDOWS
        nativeHost_.onNativeResize = {};
#elif JUCE_IOS
        nativeHost_.onLayout = {};
        screenRegions_.onChange = {};
#endif
        if constexpr (requires { model_.openEditorSizeMenu; }) {
            model_.editorScale = {};
            model_.openEditorSizeMenu = {};
        }
        if constexpr (std::is_base_of_v<hba::kit::Model, ModelT>)
            model_.hostParameterMenu = {};
        tuningFiles_.reset();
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

    hba::ui::MenuLook menuLook() const override { return view_.menuLook(); }

    void paint(juce::Graphics& g) override { g.fillAll(juce::Colour(backgroundArgb_)); }

    void resized() override {
#if JUCE_IOS
        screenRegions_.setBounds(getLocalBounds());
#endif
        if (dock_ != nullptr) {
            const auto share = dockShare();
            if constexpr (requires { view_.showDeck(true); })
                view_.showDeck(!share.deckAway);
            auto docked = share.dock + clearArea().getPosition();
#if JUCE_IOS
            docked = screenRegions_.widened(docked);
#endif
            dock_->setBounds(docked);
        }
        const auto surface = surfaceArea();
        nativeHost_.setBounds(surface);
        controls_.setBounds(surface);
        about_.setBounds(clearArea());
#if !JUCE_WINDOWS
        if (attachedTo_ != nullptr)
            view_.setSize(surface.getWidth(), surface.getHeight());
#endif
#if JUCE_IOS
        // Every size here is the host's, so none is kept as the player's. A host can also give the editor its
        // first area only once it is on screen.
        if (attachedTo_ == nullptr)
            attachWhenOnScreen();
#else
        // Any size not set here is the player's: a corner drag, or the host's window edge.
        // A host that ignores the size limits (a 0 x 0 window) leaves the kept size as it was.
        if (!settingSize_ && hba::ui::isEditorScale(scale()))
            setSessionEditorScale(session_, scale());
#endif
    }

    // The scale the editor is shown at: 1 is its design size.
    double scale() const { return static_cast<double>(surfaceArea().getWidth()) / static_cast<double>(design_.width); }

    // Where the design is drawn in the editor: all of it on a desktop, where the editor is always the design at some
    // scale. iOS gives the editor an area of any shape, and the design is shown in the middle of the part an app's dock
    // (hba/host/editor_dock.h) gives it of what the system leaves clear: whole, with its deck away where the dock asks
    // for that, or as the product's narrow column, which fills the part's height and scrolls.
    juce::Rectangle<int> surfaceArea() const {
#if JUCE_IOS
        const auto share = dockShare();
        const auto area = share.editor + clearArea().getPosition();
        const auto shown = partShownIn(area, share.deckAway).extent;
        return area.withSizeKeepingCentre(shown.width, shown.height);
#else
        return getLocalBounds();
#endif
    }

    // The part of the editor clear of what an iPhone or iPad covers: all of it on a desktop.
    juce::Rectangle<int> clearArea() const {
#if JUCE_IOS
        return screenRegions_.clearArea();
#else
        return getLocalBounds();
#endif
    }

    // Whether the product has a narrow column: only on iOS, where an area of any shape is given.
    bool hasColumn() const {
#if JUCE_IOS
        if constexpr (requires { view_.hasColumn(); })
            return view_.hasColumn();
#endif
        return false;
    }
    hba::ui::EditorPart partShownIn(juce::Rectangle<int> area, bool deckAway) const {
        const hba::ui::EditorExtent shown{design_.width, deckAway ? heightWithoutDeck() : design_.height};
        // Taller than wide, a screen shows the design across it however small, over as much of the keys as is left.
        const auto clear = clearArea();
        const bool needsDeck = !deckAway && clear.getWidth() > clear.getHeight();
        return hba::ui::partShown(shown, {area.getWidth(), area.getHeight()}, hasColumn(),
                                  needsDeck ? leastWithDeck() : hba::ui::kNarrowBelow);
    }
    float leastWithDeck() const { return hba::ui::kDeckMinScale * static_cast<float>(design_.width); }

    // The design's height with its deck away: the whole design's where the editor has no deck to put away.
    int heightWithoutDeck() const {
        if constexpr (requires { view_.heightWithoutDeck(); })
            return view_.heightWithoutDeck();
        else
            return design_.height;
    }

    EditorDock::Share dockShare() const {
        const auto clear = clearArea();
        const auto all = clear.withZeroOrigin();
        if (dock_ == nullptr)
            return {.editor = all};
        const auto across = [&](int designHeight) {
            return juce::roundToInt(static_cast<double>(all.getWidth()) * designHeight / design_.width);
        };
        EditorDock::Area area{.width = all.getWidth(),
                              .height = all.getHeight(),
                              .whole = across(design_.height),
                              .withoutDeck = across(heightWithoutDeck()),
                              .narrow =
                                  hba::ui::partShown(design_, {all.getWidth(), all.getHeight()}, hasColumn()).column,
                              .deck = !hasColumn() || static_cast<float>(all.getWidth()) >= leastWithDeck(),
                              .column = hasColumn()};
#if JUCE_IOS
        area.fold = (screenRegions_.fold() - clear.getPosition()).getIntersection(all);
#endif
        return dock_->shareOf(area);
    }

    hba::kit::Model::HostMenu parameterMenu(std::string_view key) {
        auto* context = getHostContext();
        if (context == nullptr)
            return {};
        const auto* parameter = controls_.findParameter(key);
        if (parameter == nullptr)
            return {};
        std::shared_ptr<juce::HostProvidedContextMenu> menu = context->getContextMenuForParameter(parameter);
        if (!menu || menu->getEquivalentPopupMenu().getNumItems() == 0)
            return {};
        const juce::Component::SafePointer<StudioPluginEditor> editor(this);
        return [editor, menu, at = getMouseXYRelative()] {
            juce::MessageManager::callAsync([editor, menu, at] {
                if (editor != nullptr)
                    menu->showNativeMenu(editor->getLocalBounds().getConstrainedPoint(at));
            });
        };
    }

    // A control's place in the editor, for a menu to open beside.
    juce::Rectangle<int> anchorArea(visage::Frame& anchor) {
        const auto surface = surfaceArea();
        return controlBounds(anchor, view_.rootFrame(), surface.getWidth()) + surface.getPosition();
    }

    void parentHierarchyChanged() override { attachWhenOnScreen(); }

    void showAbout() {
        if (about_.isVisible())
            return;
        controls_.setVisible(false);
        nativeHost_.setVisible(false);
        if (dock_ != nullptr)
            dock_->setVisible(false);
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
#if JUCE_IOS
        // The size a host is told the editor would like: an extension has no pointer and no screen of its own to
        // fit, and the host gives the editor its area whatever it asks for.
        return 1.0;
#else
        const auto workArea = workAreaAround(juce::Desktop::getInstance().getMainMouseSource().getScreenPosition());
        auto kept = sessionEditorScale(session_);
        if (!kept)
            kept = scaleDefault_.get();
        if (kept && hba::ui::fitsWorkArea(hba::ui::scaledExtent(design_, *kept), workArea))
            return *kept;
        return hba::ui::openingPercent(design_, workArea) / 100.0;
#endif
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
        showDesktopMenu(menu, anchor, [editor = juce::Component::SafePointer<StudioPluginEditor>(this)](int selection) {
            if (!editor || selection <= 0)
                return;
            editor->chooseScale(hba::ui::kEditorScalePercents[static_cast<std::size_t>(selection - 1)] / 100.0);
        });
    }

    // A menu in a window of its own beside one of the editor's controls, drawn as the menus inside the editor are.
    void showDesktopMenu(juce::PopupMenu& menu, visage::Frame& anchor, std::function<void(int)> onSelection) {
        const auto beside = localAreaToGlobal(anchorArea(anchor));
        showJuceMenu(menu, menuLook(),
                     juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(beside),
                     std::move(onSelection));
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
        const int loaded = model_.selectedPresetIndex();
        hba::ui::forEachPresetGroup(presets, [&](const auto& category, const auto& indices) {
            juce::PopupMenu group;
            bool holdsLoaded = false;
            for (const std::size_t i : indices) {
                const bool isLoaded = static_cast<int>(i) == loaded;
                holdsLoaded = holdsLoaded || isLoaded;
                group.addItem(static_cast<int>(i) + 1, juce::String::fromUTF8(presets[i].name.c_str()), true, isLoaded);
            }
            menu.addSubMenu(juce::String::fromUTF8(category.c_str()), group, true, juce::Image(), holdsLoaded);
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
        const auto choose = [editor = juce::Component::SafePointer<StudioPluginEditor>(this), count, mutateId,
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
        };
#if JUCE_IOS
        auto shown = kitMenu(menu);
        shown.onSelection() = choose;
        view_.showMenu(shown, anchor);
#else
        showDesktopMenu(menu, anchor, choose);
#endif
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
        const auto surface = surfaceArea();
#if JUCE_IOS
        if (surface.isEmpty())
            return;
#endif
        view_.attach(nativeView, surface.getWidth(), surface.getHeight());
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
        // Let go of the Visage window while it is there: JUCE unmaps and reparents the client it holds, and an X error
        // over a window already destroyed ends a host that has no error handler of its own.
        nativeHost_.removeClient();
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
                          model.tuning;
                          owner.tuning.activeLabel();
                      }) {
            model.tuning.label = [&owner] { return owner.tuning.activeLabel(); };
            model.tuning.status = [&owner] { return owner.tuning.statusSummary(); };
            model.tuning.hasCustom = [&owner] { return owner.tuning.hasLocalScala(); };
            model.tuning.mtsOnline = [&owner] { return owner.tuning.hasMtsMaster(); };
            model.tuning.reset = [&owner] { owner.tuning.reset(); };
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
    std::optional<TuningFiles> tuningFiles_;
    VisageSurface nativeHost_; // The embedded renderer must be destroyed before its native parent.
    ViewT view_;
    AccessibleControls controls_;
    std::unique_ptr<EditorDock> dock_;
#if JUCE_IOS
    ScreenRegions screenRegions_;
#endif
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
