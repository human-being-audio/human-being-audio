// SPDX-License-Identifier: GPL-3.0-or-later
// Every kind of the kit's controls under a wheel: a notch of a mouse is one step, and a trackpad's stream of small
// events moves them by how far the fingers went.
#include <hba/kit/graph.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>
#include <hba/kit/pads.h>
#include <hba/kit/shell.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using Catch::Approx;
using hba::kit::Kind;
using Pointer = hba::kit::Shell::Pointer;

enum Param { kChoice, kAmount, kParams };

// A list of twenty and an amount, one source with twenty routes, and twenty rows of saved shapes.
class WheelModel final : public hba::kit::Model {
  public:
    WheelModel() {
        for (int i = 0; i < 20; ++i)
            names_.push_back("Name " + std::to_string(i));
        for (const auto& name : names_)
            choices_.push_back(name);
        infos_[kChoice].key = "choice";
        infos_[kChoice].name = "Choice";
        infos_[kChoice].kind = Kind::choice;
        infos_[kChoice].max = 19.0f;
        infos_[kChoice].choices = choices_;
        infos_[kAmount].key = "amount";
        infos_[kAmount].name = "Amount";
        for (int i = 0; i < 160; ++i) {
            hba::kit::Shape shape;
            shape.name = "Saved " + std::to_string(i);
            shape.curve.count = 2;
            shape.curve.points[1] = {.x = 1.0f, .y = 0.005f * static_cast<float>(i)};
            saved.push_back(shape);
        }
    }
    int paramCount() const override { return kParams; }
    const hba::kit::ParamInfo& param(int id) const override { return infos_[static_cast<std::size_t>(id)]; }
    float get(int id) const override { return values[static_cast<std::size_t>(id)]; }
    void begin(int) override {}
    void set(int id, float value) override { values[static_cast<std::size_t>(id)] = value; }
    void end(int) override {}
    std::string format(int, float) const override { return {}; }
    std::optional<float> parse(int, std::string_view) const override { return std::nullopt; }
    std::string presetName() const override { return "Init"; }
    std::vector<hba::kit::PresetInfo> presets() const override { return {}; }
    void loadPreset(int) override {}
    void stepPreset(int) override {}
    void savePreset() override {}

    int sourceCount() const override { return 2; }
    hba::kit::SourceInfo source(int id) const override {
        return id == 0 ? hba::kit::SourceInfo{.name = "Off", .tag = "-"}
                       : hba::kit::SourceInfo{.name = "LFO", .tag = "LFO"};
    }
    float reach(int) const override { return 0.5f; }
    int routeSlots() const override { return 20; }
    hba::kit::Route route(int) const override { return {.source = 1, .dest = kAmount, .amount = 0.5f}; }

    int curveCount() const override { return 1; }
    hba::dsp::Curve curve(int) const override { return played; }
    void setCurve(int, const hba::dsp::Curve& curve) override { played = curve; }
    std::vector<hba::kit::Shape> userShapes() const override { return saved; }
    hba::kit::ShapeLibrary shapeLibrary() const override { return {saved, {}}; }

    std::array<float, kParams> values{10.0f, 0.5f};
    std::vector<hba::kit::Shape> saved;
    hba::dsp::Curve played{};

  private:
    std::vector<std::string> names_;
    std::vector<std::string_view> choices_;
    std::array<hba::kit::ParamInfo, kParams> infos_{};
};

// A window of one frame, and the wheel over its middle.
struct Bench {
    WheelModel model;
    hba::kit::Context context{model};
    hba::kit::Shell shell{context, 1280.0f, 330.0f};
    float x = 640.0f, y = 165.0f;

    ~Bench() { shell.release(); }
    void show(visage::Frame& frame) {
        shell.place(&frame, {0.0f, 0.0f, 1280.0f, 330.0f});
        shell.finish();
        shell.openOffscreen(1280, 330);
        shell.advance(2);
        shell.pointer(Pointer::move, x, y);
    }
    void notch(float lines) { shell.pointer(Pointer::wheel, x, y, false, lines); }
    void swipe(int events, float points) {
        for (int i = 0; i < events; ++i)
            shell.trackpad(x, y, points);
    }
    // A mouse steps `read` by one a notch, whichever way; a trackpad's twelve events of a point leave it, and as many
    // of three points, 36, are one step more.
    template <class Read> void checkSteps(Read read) {
        const int start = read();
        notch(1.0f);
        const int step = read() - start;
        CHECK(std::abs(step) == 1);
        notch(-1.0f);
        CHECK(read() == start);
        swipe(12, 1.0f);
        CHECK(read() == start);
        shell.pointer(Pointer::move, -10.0f, -10.0f); // off it, which drops what is left of a step
        shell.pointer(Pointer::move, x, y);
        swipe(12, 3.0f);
        CHECK(read() == start + step);
    }
};

class PlainAmount final : public hba::kit::ParamFrame {
  public:
    explicit PlainAmount(hba::kit::Context& context) : ParamFrame(context, kAmount) {}
    void tick() override {}

  private:
    void paint(visage::Canvas&) override {}
};

} // namespace

TEST_CASE("A choice steps once a notch and by a trackpad's travel, on every control that shows one", "[kit][wheel]") {
    Bench bench;
    const auto choice = [&] { return static_cast<int>(bench.model.values[kChoice]); };
    SECTION("a dropdown") {
        hba::kit::Chooser control(bench.context, kChoice, "Choice");
        bench.show(control);
        bench.checkSteps(choice);
    }
    SECTION("a row of words") {
        hba::kit::TokenRow control(bench.context, kChoice);
        bench.show(control);
        bench.checkSteps(choice);
    }
    SECTION("a tape") {
        hba::kit::Tape control(bench.context, kChoice);
        bench.show(control);
        bench.checkSteps(choice);
    }
    SECTION("a dropdown of the session's") {
        int picked = 10;
        hba::kit::SessionChooser control(
            bench.context, "Choice", [] { return 20; }, [](int i) { return std::to_string(i); }, [&] { return picked; },
            [&](int i) { picked = i; });
        bench.show(control);
        bench.checkSteps([&] { return picked; });
    }
}

TEST_CASE("A value moves a hundredth a notch and in proportion to a trackpad's travel", "[kit][wheel]") {
    Bench bench;
    const auto check = [&] {
        const auto& amount = bench.model.values[kAmount];
        bench.notch(1.0f);
        CHECK(amount == Approx(0.51f));
        bench.notch(-1.0f);
        CHECK(amount == Approx(0.5f));
        bench.swipe(12, 1.0f);
        CHECK(amount == Approx(0.5f + 12.0f * 0.032f * 0.01f));
    };
    SECTION("on a control") {
        PlainAmount control(bench.context);
        bench.show(control);
        check();
    }
    SECTION("on a display's handle") {
        hba::kit::Graph graph(bench.context);
        hba::kit::Graph::Handle handle;
        handle.x = kAmount;
        graph.addHandle(std::move(handle));
        bench.show(graph);
        check();
    }
}

TEST_CASE("The list of a source's routes scrolls a row a notch and by a trackpad's travel", "[kit][wheel]") {
    Bench bench;
    bench.context.mapSource = 1;
    bench.context.mapSlot = 0;
    const auto page = hba::kit::makeResponsesPage(bench.context);
    bench.x = 100.0f;
    bench.y = 148.0f; // its first row, which names the route a click there selects
    bench.show(*page);
    const auto first = [&] {
        bench.shell.pointer(Pointer::down, bench.x, bench.y);
        bench.shell.pointer(Pointer::up, bench.x, bench.y);
        bench.shell.advance(2);
        return bench.context.mapSlot;
    };
    bench.notch(-1.0f);
    CHECK(first() == 1);
    bench.checkSteps(first);
}

TEST_CASE("The shelf of shapes scrolls half a row a notch and by a trackpad's travel", "[kit][wheel]") {
    Bench bench;
    const auto shelf = hba::kit::makeShapeShelf(bench.context, 0);
    bench.y = 30.0f; // its first row of tiles
    bench.show(*shelf);
    const auto row = [&] {
        bench.shell.advance(120);
        bench.shell.pointer(Pointer::down, bench.x, bench.y);
        bench.shell.pointer(Pointer::up, bench.x, bench.y);
        for (std::size_t i = 0; i < bench.model.saved.size(); ++i)
            if (bench.model.saved[i].curve == bench.model.played)
                return static_cast<int>(i) / 8;
        return -1;
    };
    for (int i = 0; i < 30; ++i)
        bench.notch(-1.0f);
    const int start = row();
    REQUIRE(start > 0);
    bench.swipe(12, -1.0f); // a fifth of a row, from a whole one
    CHECK(row() == start);
    bench.swipe(50, -1.0f);
    CHECK(row() == start + 1);
}
