// SPDX-License-Identifier: GPL-3.0-or-later
// A touch screen's fingers each press a control of their own (Shell::finger, as the iOS backend routes them): two
// controls move at once, each inside its own gesture, a finger that lands on a control already pressed does nothing,
// and lifting one finger leaves the other's control moving.
#include <hba/kit/controls.h>
#include <hba/kit/mod.h>
#include <hba/kit/shell.h>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using hba::kit::Context;
using Pointer = hba::kit::Shell::Pointer;

// Two parameters, and how many gestures each has open.
class PairModel final : public hba::kit::Model {
  public:
    int paramCount() const override { return 2; }
    const hba::kit::ParamInfo& param(int id) const override { return infos_[static_cast<std::size_t>(id)]; }
    float get(int id) const override { return values[static_cast<std::size_t>(id)]; }
    void begin(int id) override {
        ++open[static_cast<std::size_t>(id)];
        ++begun[static_cast<std::size_t>(id)];
    }
    void set(int id, float value) override { values[static_cast<std::size_t>(id)] = value; }
    void end(int id) override { --open[static_cast<std::size_t>(id)]; }
    std::string format(int, float) const override { return {}; }
    std::optional<float> parse(int, std::string_view) const override { return std::nullopt; }
    std::string presetName() const override { return "Init"; }
    std::vector<hba::kit::PresetInfo> presets() const override { return {}; }
    void loadPreset(int) override {}
    void stepPreset(int) override {}
    void savePreset() override {}

    std::array<float, 2> values{0.5f, 0.5f};
    std::array<int, 2> open{}, begun{};

  private:
    std::array<hba::kit::ParamInfo, 2> infos_{
        {{.key = "position", .name = "Position", .def = 0.5f}, {.key = "cutoff", .name = "Cutoff", .def = 0.5f}}};
};

struct Pair {
    PairModel model;
    Context context{model};
    hba::kit::Shell shell{context, 800.0f, 200.0f};
    hba::kit::Tape position{context, 0, "Position"};
    hba::kit::Tape cutoff{context, 1, "Cutoff"};

    Pair() {
        shell.place(&position, {40.0f, 40.0f, 300.0f, 60.0f});
        shell.place(&cutoff, {440.0f, 40.0f, 300.0f, 60.0f});
        shell.finish();
        shell.openOffscreen(800, 200);
    }
    ~Pair() { shell.release(); }

    // Past whatever a control does after a release (a tape coasts before it closes its gesture).
    void settle() { shell.advance(120); }
};

} // namespace

TEST_CASE("Two fingers move two controls at once, each in its own gesture", "[kit][touch]") {
    Pair pair;
    auto& [model, context, shell, position, cutoff] = pair;

    shell.pointer(Pointer::move, 190.0f, 70.0f);
    shell.pointer(Pointer::down, 190.0f, 70.0f);
    shell.finger(2, Pointer::down, 590.0f, 70.0f);
    CHECK(model.open == std::array{1, 1});

    // The drags alternate, as two fingers moving together arrive.
    for (int step = 1; step <= 6; ++step) {
        shell.pointer(Pointer::drag, 190.0f - 10.0f * static_cast<float>(step), 70.0f);
        shell.finger(2, Pointer::drag, 590.0f + 10.0f * static_cast<float>(step), 70.0f);
    }
    const float positionMoved = model.values[0], cutoffMoved = model.values[1];
    CHECK(positionMoved != 0.5f);
    CHECK(cutoffMoved != 0.5f);
    CHECK((positionMoved - 0.5f) * (cutoffMoved - 0.5f) < 0.0f); // dragged opposite ways, each followed its own finger

    // The first finger lifts: the second goes on moving its control, and only its control.
    shell.pointer(Pointer::up, 130.0f, 70.0f);
    shell.finger(2, Pointer::drag, 690.0f, 70.0f);
    CHECK(model.values[1] != cutoffMoved);
    const float positionLeft = model.values[0];
    shell.finger(2, Pointer::drag, 700.0f, 70.0f);
    CHECK(model.values[0] == positionLeft);

    shell.finger(2, Pointer::up, 700.0f, 70.0f);
    pair.settle();
    CHECK(model.open == std::array{0, 0});
    CHECK(model.begun == std::array{1, 1});
}

TEST_CASE("A finger that lands on a control already pressed does nothing until it lifts", "[kit][touch]") {
    Pair pair;
    auto& [model, context, shell, position, cutoff] = pair;

    shell.pointer(Pointer::move, 190.0f, 70.0f);
    shell.pointer(Pointer::down, 190.0f, 70.0f);
    shell.pointer(Pointer::drag, 170.0f, 70.0f);
    const float held = model.values[0];

    shell.finger(2, Pointer::down, 250.0f, 70.0f); // the same tape
    shell.finger(2, Pointer::drag, 320.0f, 70.0f);
    shell.finger(2, Pointer::up, 320.0f, 70.0f);
    CHECK(model.values[0] == held);
    CHECK(model.open == std::array{1, 0});
    CHECK(model.begun == std::array{1, 0});

    // And the pointer does nothing where a finger holds the control.
    shell.pointer(Pointer::up, 170.0f, 70.0f);
    pair.settle();
    shell.finger(2, Pointer::down, 590.0f, 70.0f);
    shell.pointer(Pointer::move, 640.0f, 70.0f);
    shell.pointer(Pointer::down, 640.0f, 70.0f);
    shell.pointer(Pointer::drag, 700.0f, 70.0f);
    shell.pointer(Pointer::up, 700.0f, 70.0f);
    CHECK(model.begun[1] == 1);
    shell.finger(2, Pointer::up, 590.0f, 70.0f);
    pair.settle();
    CHECK(model.open == std::array{0, 0});
}

TEST_CASE("A finger the system takes ends its control's gesture and leaves the other's open", "[kit][touch]") {
    Pair pair;
    auto& [model, context, shell, position, cutoff] = pair;

    shell.pointer(Pointer::move, 190.0f, 70.0f);
    shell.pointer(Pointer::down, 190.0f, 70.0f);
    shell.finger(2, Pointer::down, 590.0f, 70.0f);
    shell.finger(2, Pointer::drag, 620.0f, 70.0f);
    shell.finger(2, Pointer::cancel, 620.0f, 70.0f);
    pair.settle();
    CHECK(model.open == std::array{1, 0});

    shell.pointer(Pointer::up, 190.0f, 70.0f);
    pair.settle();
    CHECK(model.open == std::array{0, 0});
}

TEST_CASE("One modulation source is carried at a time", "[kit][touch]") {
    PairModel model;
    Context context(model);

    REQUIRE(hba::kit::carryStart(context, 1, {10.0f, 10.0f}));
    CHECK_FALSE(hba::kit::carryStart(context, 2, {90.0f, 10.0f})); // a second finger on another source
    CHECK(context.dragSource == 1);
    CHECK(context.dragFrom.x == 10.0f);

    hba::kit::carryCancel(context);
    CHECK(hba::kit::carryStart(context, 2, {90.0f, 10.0f}));
    hba::kit::carryCancel(context);
}
