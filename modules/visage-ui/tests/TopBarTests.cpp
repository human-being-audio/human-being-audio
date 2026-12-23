// SPDX-License-Identifier: GPL-3.0-or-later
// The top bar in the wide layout (hba/kit/top_bar.h). With fingers its buttons keep a finger's width while the design
// around them shrinks to an iPad's, so what stands beside them has to make room: nothing in the bar may lie over
// anything else, and each control must still be one a finger can press. What the bar only draws (the preset's number
// and category, the CPU figure, the meter and the peak's read-out) is no frame, so it is found where it is drawn: in
// the pixels a change of its value changes. With a pointer the bar stands where the design has it.
#include <hba/core/mutate.h>
#include <hba/kit/shell.h>
#include <hba/kit/text.h>
#include <hba/kit/top_bar.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using hba::kit::PresetInfo;

// One preset at a place in its bank, one parameter Mutate moves, and an edit to undo and redo: every control the bar
// can show.
class BarModel final : public hba::kit::Model {
  public:
    explicit BarModel(PresetInfo preset) : preset_(std::move(preset)) {
        drive_.key = "drive";
        drive_.name = "Drive";
        drive_.mutate = 0.5f;
    }
    int paramCount() const override { return 1; }
    const hba::kit::ParamInfo& param(int) const override { return drive_; }
    float get(int) const override { return 0.0f; }
    void begin(int) override {}
    void set(int, float) override {}
    void end(int) override {}
    std::string format(int, float) const override { return {}; }
    std::optional<float> parse(int, std::string_view) const override { return std::nullopt; }
    std::string presetName() const override { return preset_.name; }
    std::vector<PresetInfo> presets() const override {
        std::vector<PresetInfo> bank(before_, PresetInfo{.name = nameBefore_, .category = "Another"});
        bank.push_back(preset_);
        return bank;
    }
    int selectedPresetIndex() const override { return selected; }
    void loadPreset(int) override {}
    void stepPreset(int) override {}
    void savePreset() override {}
    bool canUndo() const override { return true; }
    bool canRedo() const override { return true; }

    // Both leave the bar's layout as it is: a number has three digits, and letters turned round are as wide.
    void moveTo(std::size_t before) {
        before_ = before;
        ++presetScan().revision;
    }
    void turnCategoryRound() {
        std::reverse(preset_.category.begin(), preset_.category.end());
        ++presetScan().revision;
    }
    void nameBefore(std::string name) {
        nameBefore_ = std::move(name);
        ++presetScan().revision;
    }

    int selected = -1;

  private:
    PresetInfo preset_;
    std::size_t before_ = 0;
    std::string nameBefore_ = "Another";
    hba::kit::ParamInfo drive_{};
};

// From left to right, in the window's logical pixels.
struct Span {
    std::string name;
    float left = 0.0f, right = 0.0f;
};

// The columns that differ between two pictures of the editor, nothing where none does.
std::optional<Span> changed(std::string name, const visage::Screenshot& before, const visage::Screenshot& after,
                            float display) {
    int left = before.width(), right = -1;
    for (int y = 0; y < before.height(); ++y)
        for (int x = 0; x < before.width(); ++x) {
            const auto at = 4 * static_cast<std::ptrdiff_t>(y * before.width() + x);
            if (!std::equal(before.data() + at, before.data() + at + 3, after.data() + at)) {
                left = std::min(left, x);
                right = std::max(right, x);
            }
        }
    if (right < 0)
        return std::nullopt;
    return Span{std::move(name), static_cast<float>(left) / display, static_cast<float>(right + 1) / display};
}

// The bar as a plug-in's editor opens it, CPU figure and size button included, at a window's width.
class Bar {
  public:
    struct Look {
        std::string wordmark = "nitride";
        PresetInfo preset{.name = "Init", .category = "Init"};
        bool touch = true;
        float cornerInset = 0.0f;
    };

    Bar(const Look& look, float width) : model_(look.preset), context_(model_) {
        model_.cpuLoad = [this] { return load_; };
        model_.editorScale = [width] { return static_cast<double>(width / kDesignWidth); };
        model_.openEditorSizeMenu = [](visage::Frame&) {};
        context_.touch = look.touch;
        hba::kit::TopBarConfig config;
        config.wordmark = look.wordmark;
        config.meter = [this] { return peaks_; };
        bar_.emplace(context_, std::move(config));
        // Under the bar, the room a finger reaches into.
        shell_.place(&*bar_, {0.0f, 0.0f, kDesignWidth, 56.0f});
        shell_.finish();
        shell_.setDisplayScale(kDisplay);
        shell_.setCornerInset(look.cornerInset);
        shell_.openOffscreen(static_cast<int>(width),
                             static_cast<int>(std::lround(width * kDesignHeight / kDesignWidth)));
        shell_.advance(2); // the size button shows from the first tick
    }
    ~Bar() { shell_.release(); }
    Bar(const Bar&) = delete;
    Bar& operator=(const Bar&) = delete;

    float px(float design) const { return context_.px(design); }

    // By what each is named, up to a value the name goes on to say ("Mutate amount, 50%").
    std::vector<Span> controls() const {
        std::vector<Span> spans;
        for (const visage::Frame* child : bar_->children())
            if (child->isVisible())
                spans.push_back(
                    {child->name().substr(0, child->name().find(',')), child->x(), child->x() + child->width()});
        return spans;
    }

    float textW(std::string_view text) const { return hba::kit::textWidth(context_, text, 11.0f); }

    // Where what the bar only draws is, and nothing for what it leaves out. Each at its widest, and the levels only
    // rise: a peak falls back slowly.
    std::vector<Span> readings() {
        const auto peaks = [this](float left, float right) {
            peaks_.peakDbLeft = left;
            peaks_.peakDbRight = right;
            shell_.advance(1);
            return shell_.screenshot();
        };
        std::vector<Span> spans;
        const auto add = [&spans](std::optional<Span> span) {
            if (span)
                spans.push_back(std::move(*span));
        };
        const auto silent = peaks(-96.0f, -96.0f), faint = peaks(-88.8f, -88.8f);
        const auto oneSide = peaks(0.0f, -88.8f), full = peaks(0.0f, 0.0f);
        add(changed("read-out", silent, faint, kDisplay));
        add(changed("meter", oneSide, full, kDisplay));
        model_.moveTo(887);
        const auto numbered = peaks(0.0f, 0.0f);
        add(changed("number", full, numbered, kDisplay));
        model_.turnCategoryRound();
        const auto turned = peaks(0.0f, 0.0f);
        add(changed("category", numbered, turned, kDisplay));
        load_ = 1.0f;
        shell_.advance(40); // the figure is read twice a second
        auto cpu = changed("CPU", turned, shell_.screenshot(), kDisplay);
        if (cpu)
            cpu->right += textW("%"); // the sign it ends with stands where it did
        add(std::move(cpu));
        return spans;
    }

    // The bar with its preset second in the bank, after one named `first`, and the row `selected` chosen.
    visage::Screenshot second(std::string first, int selected) {
        model_.moveTo(1);
        model_.nameBefore(std::move(first));
        return select(selected);
    }
    visage::Screenshot select(int row) {
        model_.selected = row;
        shell_.advance(1);
        return shell_.screenshot();
    }
    bool same(const visage::Screenshot& a, const visage::Screenshot& b) const {
        return !changed({}, a, b, kDisplay).has_value();
    }

    // The peak's bar and read-out this long after a reading of `peakDb` that lasts one frame.
    visage::Screenshot after(double seconds, float peakDb) {
        peaks_.peakDbLeft = peakDb;
        shell_.advance(1);
        peaks_.peakDbLeft = -20.0f;
        shell_.advance(static_cast<int>(seconds * 60.0));
        return shell_.screenshot();
    }

    // The menu a right-click opens on the control so named.
    hba::kit::Shell& menuOf(std::string_view name) {
        const auto spans = controls();
        const auto at = std::find_if(spans.begin(), spans.end(), [name](const Span& s) { return s.name == name; });
        REQUIRE(at != spans.end());
        const float x = 0.5f * (at->left + at->right) / context_.scale;
        shell_.setPointerState(false, true);
        shell_.pointer(hba::kit::Shell::Pointer::down, x, 28.0f);
        shell_.pointer(hba::kit::Shell::Pointer::up, x, 28.0f);
        shell_.setPointerState(false, false);
        return shell_;
    }
    float mutateAmount() const { return model_.mutateAmount(); }

    // How much of the bar's middle, from left to right, a finger presses each control from.
    float pressedAcross(std::string_view name) {
        constexpr float kStep = 0.5f;
        float across = 0.0f;
        for (float x = kStep * 0.5f; x < shell_.rootFrame().width(); x += kStep) {
            const auto* control = shell_.host().touch().aim({x, bar_->height() * 0.5f}).control;
            if (control != nullptr && control->name().substr(0, control->name().find(',')) == name)
                across += kStep;
        }
        return across;
    }

  private:
    static constexpr float kDesignWidth = 1280.0f, kDesignHeight = 160.0f;
    static constexpr float kDisplay = 2.0f;

    BarModel model_;
    hba::kit::Context context_;
    float load_ = 0.0f;
    hba::kit::TopBarConfig::Meter peaks_;
    hba::kit::Shell shell_{context_, kDesignWidth, kDesignHeight};
    std::optional<hba::kit::TopBar> bar_;
};

const Span& named(const std::vector<Span>& spans, std::string_view name) {
    const auto at = std::find_if(spans.begin(), spans.end(), [name](const Span& s) { return s.name == name; });
    INFO("no '" << name << "' in the top bar");
    REQUIRE(at != spans.end());
    return *at;
}

// What lies over what, or past an edge of the bar.
std::vector<std::string> overlaps(std::vector<Span> spans, float from, float to) {
    std::sort(spans.begin(), spans.end(), [](const Span& a, const Span& b) { return a.left < b.left; });
    std::vector<std::string> found;
    constexpr float kRounding = 0.01f;
    for (std::size_t i = 0; i < spans.size(); ++i) {
        if (spans[i].left < from - kRounding || spans[i].right > to + kRounding)
            found.push_back(spans[i].name + " past the bar's edge");
        for (std::size_t j = i + 1; j < spans.size(); ++j)
            if (spans[j].left < spans[i].right - kRounding)
                found.push_back(spans[i].name + " and " + spans[j].name);
    }
    return found;
}

// The iPads' widths in points, upright and on their sides, between the narrowest the wide layout is shown at
// (hba::ui::kNarrowBelow) and past where the design gives a finger its width by itself.
constexpr float kWidths[] = {hba::ui::kNarrowBelow, 744.0f, 820.0f, 834.0f, 1024.0f, 1210.0f, 1376.0f, 1500.0f};

const PresetInfo kShort{.name = "Init", .category = "Init"};
const PresetInfo kLong{.name = "Cathedral of Rust and Glass at the End of Time", .category = "Acoustic & Reference"};

// The studio's shortest and longest names, and a window whose own controls take its corner.
std::vector<Bar::Look> looks(bool touch) {
    std::vector<Bar::Look> all;
    for (const PresetInfo& preset : {kShort, kLong}) {
        all.push_back({.wordmark = "nitride", .preset = preset, .touch = touch});
        all.push_back({.wordmark = "livecut redux", .preset = preset, .touch = touch});
        all.push_back({.wordmark = "livecut redux", .preset = preset, .touch = touch, .cornerInset = 80.0f});
    }
    return all;
}

} // namespace

TEST_CASE("With fingers, nothing in the top bar lies over anything else", "[kit][touch]") {
    for (const auto& look : looks(true))
        for (const float width : kWidths) {
            CAPTURE(look.wordmark, look.preset.name, look.cornerInset, width);
            Bar bar(look, width);
            auto spans = bar.controls();
            REQUIRE(spans.size() == 11);
            const auto readings = bar.readings();
            named(readings, "meter");
            named(readings, "read-out");
            // The CPU figure only reads: it gives way where the window's own controls leave the preset's name no room.
            if (look.cornerInset == 0.0f)
                named(readings, "CPU");
            // The number and the category give way before it, on an iPad narrower than this alone.
            if (width >= 1024.0f) {
                named(readings, "number");
                named(readings, "category");
            }
            spans.insert(spans.end(), readings.begin(), readings.end());
            CHECK(overlaps(spans, look.cornerInset, width) == std::vector<std::string>{});
        }
}

TEST_CASE("With fingers, every control in the top bar is one a finger can press", "[kit][touch]") {
    for (const auto& look : looks(true))
        for (const float width : kWidths) {
            CAPTURE(look.wordmark, look.preset.name, look.cornerInset, width);
            Bar bar(look, width);
            for (const Span& control : bar.controls()) {
                CAPTURE(control.name);
                CHECK(bar.pressedAcross(control.name) >= hba::ui::TouchRouter::kTarget - 0.5f);
            }
        }
}

TEST_CASE("With a pointer, the top bar stands where the design has it", "[kit]") {
    for (const auto& look : looks(false))
        for (const float width : {896.0f, 1024.0f, 1280.0f, 1920.0f}) {
            if (look.cornerInset > 0.0f)
                continue;
            CAPTURE(look.wordmark, look.preset.name, width);
            Bar bar(look, width);
            const auto controls = bar.controls();
            const auto at = [&](std::string_view name, float left, float right) {
                CAPTURE(name);
                CHECK(std::abs(named(controls, name).left - bar.px(left)) < 0.01f);
                CHECK(std::abs(named(controls, name).right - bar.px(right)) < 0.01f);
            };
            at("Mutate amount", 956.0f, 988.0f);
            at("A", 1000.0f, 1022.0f);
            at("B", 1024.0f, 1046.0f);
            at("Undo", 1054.0f, 1092.0f);
            at("Redo", 1098.0f, 1136.0f);
            at("Editor size", 1240.0f, 1278.0f);

            // The preset at the bar's centre, or as far left of it as what is on its right leaves it.
            const Span name = named(controls, "Preset"), previous = named(controls, "Previous preset");
            const Span next = named(controls, "Next preset"), wordmark = named(controls, "About " + look.wordmark);
            CHECK(std::abs(wordmark.left - bar.px(58.0f)) < 0.01f);
            CHECK(std::abs(named(controls, "Mutate").right - bar.px(956.0f)) < 0.01f);
            CHECK(std::abs(name.left - previous.left - bar.px(74.0f)) < 0.01f);
            CHECK(std::abs(previous.right - previous.left - bar.px(28.0f)) < 0.01f);
            CHECK(std::abs(next.left - name.right - bar.textW(look.preset.category) - bar.px(22.0f)) < 0.01f);
            CHECK(std::abs(next.right - next.left - bar.px(28.0f)) < 0.01f);
            CHECK(previous.left >= wordmark.right + bar.px(14.0f) - 0.01f);
            const float centre = (name.left + name.right) * 0.5f;
            if (look.preset.name == kShort.name)
                CHECK(std::abs(centre - width * 0.5f) < 0.01f);
            else
                CHECK(centre < width * 0.5f);

            const auto readings = bar.readings();
            CHECK(next.right <= named(readings, "CPU").left - bar.px(14.0f) + 1.0f);
            CHECK(overlaps({previous, name, next, named(readings, "number"), named(readings, "category")}, 0.0f,
                           width) == std::vector<std::string>{});
            // Drawn on the display's pixels.
            CHECK(std::abs(named(readings, "meter").left - bar.px(1150.0f)) <= 1.0f);
            CHECK(std::abs(named(readings, "meter").right - bar.px(1202.0f)) <= 1.0f);
            CHECK(std::abs(named(readings, "read-out").right - bar.px(1232.0f)) <= 1.0f);
            CHECK(named(readings, "CPU").right <= named(controls, "Mutate").left);
        }
}

TEST_CASE("Of two presets by one name, the top bar numbers the one selected", "[kit]") {
    Bar bar({.preset = {.name = "Warm", .category = "User"}, .touch = false}, 1280.0f);
    const auto alone = bar.second("Another", -1);
    const auto players = bar.second("Warm", 1);
    CHECK(bar.same(alone, players));
    const auto factory = bar.select(0);
    CHECK_FALSE(bar.same(factory, players));
    CHECK(bar.same(alone, bar.select(1)));
}

TEST_CASE("Mutate's amount lists every step and marks the one set", "[kit]") {
    Bar bar({.touch = false}, 1280.0f);
    for (const float amount : hba::core::kMutateAmounts) {
        const std::string step = std::to_string(std::lround(amount * 100.0f)) + "%";
        INFO(step);
        for (const float other : hba::core::kMutateAmounts)
            CHECK(bar.menuOf("Mutate amount").offers(std::to_string(std::lround(other * 100.0f)) + "%") == true);
        REQUIRE(bar.menuOf("Mutate amount").choose(step));
        CHECK(bar.mutateAmount() == amount);
        CHECK(bar.menuOf("Mutate amount").marked() == std::vector<std::string>{step});
    }
}

TEST_CASE("An infinite reading leaves the top bar's meter", "[kit]") {
    Bar bar({.touch = false}, 1280.0f);
    const auto quiet = bar.after(1.0, -20.0f);
    CHECK(bar.same(quiet, bar.after(4.0, std::numeric_limits<float>::infinity())));
}
