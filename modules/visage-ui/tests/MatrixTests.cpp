// SPDX-License-Identifier: GPL-3.0-or-later
// The matrix in the wide layout (hba/kit/motion.h: makeMatrixEditor), a press on each part of a row: what a click, a
// drag and a finger leave in the matrix, and in how many undo steps. And the response editor's (hba/kit/mapping.h).
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>
#include <hba/kit/page.h>
#include <hba/kit/shell.h>

#include <hba/ui/touch_router.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <array>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using hba::kit::kNoSource;
using hba::kit::Route;
using Pointer = hba::kit::Shell::Pointer;

// A host's hold on one route's depth, which it moves as it likes.
struct HeldDepth final : hba::core::DepthControls {
    hba::core::DepthTarget key = 0;
    float depth = 0.0f;
    int moves = 0;
    hba::core::DepthTarget target(int index) const override { return index == 0 ? key : 0; }
    std::string label(int) const override { return {}; }
    void assign(int, hba::core::DepthTarget held, const std::string&, float amount) override {
        key = held;
        depth = amount;
    }
    float amount(int) const override { return depth; }
    void move(int, float to) override {
        depth = to;
        ++moves;
    }
    void finish() override {}
};

// Three sources, three destinations and a page of routes, each scaled by a second source where it names one.
class RoutesModel final : public hba::kit::Model {
  public:
    int paramCount() const override { return static_cast<int>(infos_.size()); }
    const hba::kit::ParamInfo& param(int id) const override { return infos_[static_cast<std::size_t>(id)]; }
    float get(int) const override { return 0.5f; }
    void begin(int) override {}
    void set(int, float) override {}
    void end(int) override {}
    std::string format(int, float) const override { return {}; }
    std::optional<float> parse(int, std::string_view) const override { return std::nullopt; }
    std::string presetName() const override { return "Init"; }
    std::vector<hba::kit::PresetInfo> presets() const override { return {}; }
    void loadPreset(int) override {}
    void stepPreset(int) override {}
    void savePreset() override {}

    int sourceCount() const override { return static_cast<int>(sources_.size()); }
    hba::kit::SourceInfo source(int id) const override { return sources_[static_cast<std::size_t>(id)]; }
    float reach(int) const override { return 0.5f; }
    int routeSlots() const override { return static_cast<int>(routes.size()); }
    bool routesVia() const override { return true; }
    Route route(int slot) const override {
        Route shown = routes[static_cast<std::size_t>(slot)];
        shown.amount = playedDepth(depthKey(slot), shown.amount);
        return shown;
    }
    void setRoute(int slot, const Route& to) override {
        auto& kept = routes[static_cast<std::size_t>(slot)];
        Route next = to;
        editDepth(slot, kept, next);
        kept = next;
    }
    hba::core::DepthControls* depthControls() const override { return &held; }
    hba::core::DepthTarget depthKey(int slot) const override {
        return hba::core::depthTarget(slot, routes[static_cast<std::size_t>(slot)]);
    }
    void beginMatrixEdit() override {
        if (open++ == 0)
            before_ = routes;
    }
    void endMatrixEdit() override {
        if (--open == 0 && before_ != routes)
            ++steps;
    }

    std::vector<Route> routes = std::vector<Route>(8);
    mutable HeldDepth held;
    int open = 0, steps = 0;

  private:
    std::vector<Route> before_;
    std::array<hba::kit::ParamInfo, 3> infos_{
        {{.key = "a", .name = "Alpha"}, {.key = "b", .name = "Beta"}, {.key = "c", .name = "Gamma"}}};
    std::array<hba::kit::SourceInfo, 4> sources_{{{.name = "Off", .tag = "-"},
                                                  {.name = "LFO 1", .tag = "LFO1"},
                                                  {.name = "LFO 2", .tag = "LFO2"},
                                                  {.name = "Env", .tag = "ENV"}}};
};

struct Matrix {
    RoutesModel model;
    hba::kit::Context context{model};
    hba::kit::Shell shell{context, 800.0f, 480.0f};
    std::unique_ptr<hba::kit::Panel> panel = hba::kit::makeMatrixEditor(context);

    Matrix() {
        shell.place(panel.get(), {0.0f, 0.0f, 800.0f, 480.0f});
        shell.finish();
        shell.openOffscreen(800, 480);
        shell.advance(2);
    }
    ~Matrix() { shell.release(); }
};

// The Responses page in a window as wide as its design.
struct Responses {
    RoutesModel model;
    hba::kit::Context context{model};
    hba::kit::Shell shell{context, 1280.0f, 330.0f};
    std::unique_ptr<hba::kit::Panel> panel = hba::kit::makeResponsesPage(context);

    Responses() {
        shell.place(panel.get(), {0.0f, 0.0f, 1280.0f, 330.0f});
        shell.finish();
        shell.openOffscreen(1280, 330);
        shell.advance(2);
    }
    ~Responses() { shell.release(); }
};

// Where the first row's parts are: a source, what scales it, a destination and the middle of its bar.
constexpr float kRow = 16.0f, kSource = 40.0f, kVia = 95.0f, kDest = 160.0f, kBar = 275.0f;

} // namespace

TEST_CASE("A bar clicked on an empty route leaves it empty, and one dragged gives it a source", "[kit][matrix]") {
    Matrix matrix;
    auto& [model, context, shell, panel] = matrix;

    shell.pointer(Pointer::move, kBar, kRow);
    shell.pointer(Pointer::down, kBar, kRow);
    shell.pointer(Pointer::up, kBar, kRow);
    CHECK(model.routes[0] == Route{});
    CHECK(model.steps == 0);
    CHECK(model.open == 0);

    shell.advance(60); // apart from the click, or it is a double-click
    shell.pointer(Pointer::down, kBar, kRow);
    shell.pointer(Pointer::drag, kBar, kRow + 4.0f); // straight down: no depth yet
    CHECK(model.routes[0] == Route{});
    shell.pointer(Pointer::drag, kBar + 10.0f, kRow);
    shell.pointer(Pointer::drag, kBar + 20.0f, kRow);
    shell.pointer(Pointer::up, kBar + 20.0f, kRow);
    CHECK(model.routes[0].source == 1);
    CHECK(model.routes[0].dest == 0);
    CHECK(model.routes[0].amount > 0.0f);
    CHECK(model.steps == 1);
    CHECK(model.open == 0);
}

TEST_CASE("A finger held on a route's names opens the list a tap opens, and changes nothing", "[kit][matrix][touch]") {
    Matrix matrix;
    auto& [model, context, shell, panel] = matrix;
    shell.setTouch(true);
    shell.advance(2);
    const Route before{.source = 2, .dest = 1, .amount = 0.5f, .via = 1};
    struct Name {
        float x;
        const char* option;
        Route chosen;
    };
    const auto name = GENERATE_COPY(Name{kSource, "Env", {.source = 3, .dest = 1, .amount = 0.5f, .via = 1}},
                                    Name{kDest, "Gamma", {.source = 2, .dest = 2, .amount = 0.5f, .via = 1}},
                                    Name{kVia, "Scaled by Env", {.source = 2, .dest = 1, .amount = 0.5f, .via = 3}});
    const auto press = [&](double seconds) {
        shell.finger(1, Pointer::down, name.x, kRow);
        shell.advance(static_cast<int>(seconds * 60.0) + 1);
        CHECK(model.routes[0] == before);
        shell.finger(1, Pointer::up, name.x, kRow);
        CHECK(model.routes[0] == before);
        CHECK(model.steps == 0);
        CHECK(model.open == 0);
    };
    INFO("choosing " << name.option);

    for (const double seconds : {hba::ui::TouchRouter::kHoldSeconds * 1.5, 0.1}) {
        INFO("held for " << seconds << " s");
        model.routes[0] = before;
        model.steps = 0;
        press(seconds);
        CHECK(shell.choose(name.option));
        CHECK(model.routes[0] == name.chosen);
        CHECK(model.steps == 1);
        shell.finger(2, Pointer::down, 5.0f, 475.0f); // closes the menu
        shell.finger(2, Pointer::up, 5.0f, 475.0f);
        shell.advance(60);
    }
}

TEST_CASE("A right-click steps a route's names back and clears what scales it", "[kit][matrix]") {
    Matrix matrix;
    auto& [model, context, shell, panel] = matrix;
    model.routes[0] = {.source = 2, .dest = 1, .amount = 0.5f, .via = 3};
    shell.setPointerState(false, true);
    for (const float x : {kSource, kDest, kVia}) {
        shell.pointer(Pointer::move, x, kRow);
        shell.pointer(Pointer::down, x, kRow);
        shell.pointer(Pointer::up, x, kRow);
    }
    CHECK(model.routes[0] == Route{.source = 1, .dest = 0, .amount = 0.5f, .via = kNoSource});
    CHECK(model.steps == 3);
}

TEST_CASE("A bar dragged while the host moves its depth goes on from where the host put it", "[kit][matrix]") {
    Matrix matrix;
    auto& [model, context, shell, panel] = matrix;
    const Route patch{.source = 2, .dest = 1, .amount = 0.1f};
    model.routes[0] = patch;
    model.held.assign(0, model.depthKey(0), "Depth", 0.2f);

    shell.pointer(Pointer::move, kBar, kRow);
    shell.pointer(Pointer::down, kBar, kRow);
    shell.pointer(Pointer::drag, kBar + 4.0f, kRow);
    const float step = model.held.depth - 0.2f;
    CHECK(step > 0.0f);
    model.held.depth = -0.4f; // the host's automation
    shell.pointer(Pointer::drag, kBar + 8.0f, kRow);
    CHECK(std::abs(model.held.depth - (-0.4f + step)) < 1.0e-4f);
    CHECK(model.held.moves == 2);

    // A preset loaded under the finger is still not dragged.
    model.routes[0].dest = 2;
    shell.pointer(Pointer::drag, kBar + 12.0f, kRow);
    CHECK(model.routes[0] == Route{.source = 2, .dest = 2, .amount = patch.amount});
    CHECK(model.held.moves == 2);
    shell.pointer(Pointer::up, kBar + 12.0f, kRow);
    CHECK(model.open == 0);
    CHECK(model.steps == 1);
}

TEST_CASE("A route's response and depth keep the hand while the host moves the depth", "[kit][matrix]") {
    Responses page;
    auto& [model, context, shell, panel] = page;
    const Route patch{.source = 2, .dest = 1, .amount = 0.1f};
    model.routes[0] = patch;
    model.held.assign(0, model.depthKey(0), "Depth", 0.2f);
    context.mapSource = 2;
    context.mapSlot = 0;
    shell.advance(2);

    SECTION("its depth dragged") {
        const visage::Point bar{1090.0f, 48.0f};
        shell.pointer(Pointer::move, bar.x, bar.y);
        shell.pointer(Pointer::down, bar.x, bar.y);
        shell.pointer(Pointer::drag, bar.x + 4.0f, bar.y);
        const float step = model.held.depth - 0.2f;
        CHECK(step > 0.0f);
        model.held.depth = -0.4f; // the host's automation
        shell.pointer(Pointer::drag, bar.x + 8.0f, bar.y);
        CHECK(std::abs(model.held.depth - (-0.4f + step)) < 1.0e-4f);
        CHECK(model.held.moves == 2);

        // A preset loaded under the pointer is still not dragged.
        model.routes[0].dest = 2;
        shell.pointer(Pointer::drag, bar.x + 12.0f, bar.y);
        CHECK(model.routes[0] == Route{.source = 2, .dest = 2, .amount = patch.amount});
        CHECK(model.held.moves == 2);
        shell.pointer(Pointer::up, bar.x + 12.0f, bar.y);
    }
    SECTION("its curve drawn") {
        const visage::Point plot{hba::kit::kCentreX + 309.0f, 145.0f};
        shell.pointer(Pointer::move, plot.x, plot.y + 26.0f);
        shell.pointer(Pointer::down, plot.x, plot.y + 26.0f); // a point added
        shell.pointer(Pointer::up, plot.x, plot.y + 26.0f);
        const auto added = model.routes[0].map;
        REQUIRE_FALSE(added.empty());
        shell.advance(60);

        shell.pointer(Pointer::down, plot.x, plot.y + 26.0f);
        shell.pointer(Pointer::drag, plot.x, plot.y + 52.0f);
        const auto once = model.routes[0].map;
        CHECK_FALSE(once == added);
        model.held.depth = -0.4f;
        shell.pointer(Pointer::drag, plot.x, plot.y + 78.0f);
        CHECK_FALSE(model.routes[0].map == once);
        shell.pointer(Pointer::up, plot.x, plot.y + 78.0f);
        CHECK(model.held.depth == -0.4f);
        CHECK(model.held.moves == 0);
    }
    CHECK(model.open == 0);
    CHECK(model.routes[0].amount == patch.amount); // the patch keeps its own
}
