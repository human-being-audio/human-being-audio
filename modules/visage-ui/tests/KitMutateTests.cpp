// SPDX-License-Identifier: GPL-3.0-or-later
// The kit's Mutate (hba::kit::Model::mutate) on a small model: what it moves, how it reaches the host, and the level
// limit it keeps.
#include <hba/kit/model.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace {

using hba::kit::Kind;
using hba::kit::ParamInfo;

constexpr std::array<std::string_view, 4> kShapes{"Sine", "Saw", "Square", "Noise"};

// Drive (marked), Cutoff (logarithmic, marked), Shape (a choice, marked), Output (unmarked) and Aligned, which only
// finishMutation writes: it follows Drive, as Strike Body's alignment follows its layers.
std::array<ParamInfo, 5> table(float driveShare = 0.5f) {
    std::array<ParamInfo, 5> t{};
    t[0] = {.key = "drive", .name = "Drive", .min = 0.0f, .max = 1.0f, .def = 0.5f, .mutate = driveShare};
    t[1] = {.key = "cutoff",
            .name = "Cutoff",
            .min = 20.0f,
            .max = 20000.0f,
            .def = 1000.0f,
            .skew = 0.0f,
            .mutate = 0.25f};
    t[2] = {.key = "shape",
            .name = "Shape",
            .kind = Kind::choice,
            .min = 0.0f,
            .max = 3.0f,
            .def = 0.0f,
            .choices = kShapes,
            .mutate = 1.0f};
    t[3] = {.key = "output", .name = "Output", .min = -24.0f, .max = 6.0f, .def = 0.0f};
    t[4] = {.key = "aligned", .name = "Aligned", .min = 0.0f, .max = 1.0f, .def = 0.0f};
    return t;
}

class FakeModel final : public hba::kit::Model {
  public:
    explicit FakeModel(std::array<ParamInfo, 5> params = table()) : params_(params) {
        for (std::size_t i = 0; i < params_.size(); ++i)
            values[i] = params_[i].def;
    }

    int paramCount() const override { return static_cast<int>(params_.size()); }
    const ParamInfo& param(int id) const override { return params_[static_cast<std::size_t>(id)]; }
    float get(int id) const override { return values[static_cast<std::size_t>(id)]; }
    void begin(int id) override {
        ++boundaries;
        beginJoined(id);
    }
    void beginJoined(int id) override {
        ++open;
        ++begins;
        inGesture[static_cast<std::size_t>(id)] = true;
    }
    void set(int id, float real) override {
        if (!inGesture[static_cast<std::size_t>(id)])
            ++unbracketed;
        values[static_cast<std::size_t>(id)] = real;
    }
    void end(int id) override {
        --open;
        inGesture[static_cast<std::size_t>(id)] = false;
    }
    std::string format(int, float real) const override { return std::to_string(real); }
    std::optional<float> parse(int, std::string_view) const override { return std::nullopt; }
    std::string presetName() const override { return "Init"; }
    std::vector<hba::kit::PresetInfo> presets() const override { return {}; }
    void loadPreset(int) override {}
    void stepPreset(int) override {}
    void savePreset() override {}

    // Drive sets the level: 30 dB across its travel, so a full-amount draw can break the limit either way. The first
    // `refuse` variations measured play 20 dB louder, which the limit always refuses.
    std::optional<hba::core::Level> mutateLevel(std::span<const float> v) const override {
        ++renders;
        if (!measures)
            return std::nullopt;
        const bool asIs = std::equal(v.begin(), v.end(), values.begin(), values.end());
        asIsRenders += asIs ? 1 : 0;
        float db = -20.0f + 30.0f * (v[0] - 0.5f);
        if (!asIs && refuse > 0) {
            --refuse;
            db += 20.0f;
        }
        return hba::core::Level{db, db + 6.0f, db + 2.0f};
    }
    void finishMutation(std::span<float> v) const override { v[4] = v[0]; }
    void mutated() override {
        ++mutatedCalls;
        openAtMutated = open;
    }

    std::array<float, 5> values{};
    std::array<bool, 5> inGesture{};
    int boundaries = 0, begins = 0, open = 0, unbracketed = 0, mutatedCalls = 0, openAtMutated = -1;
    mutable int renders = 0, asIsRenders = 0, refuse = 0;
    bool measures = true;

  private:
    std::array<ParamInfo, 5> params_;
};

float levelDb(const FakeModel& m) { return -20.0f + 30.0f * (m.values[0] - 0.5f); }

} // namespace

TEST_CASE("Mutate moves only what the table marks, as one undo step with a gesture for each value", "[kit][mutate]") {
    FakeModel m;
    REQUIRE(m.mutates());
    m.values[3] = -6.0f;
    int made = 0, shapes = 0;
    for (std::uint32_t seed = 1; seed <= 200; ++seed) {
        const auto before = m.values;
        const int boundaries = m.boundaries;
        if (!m.mutate(seed))
            continue;
        ++made;
        CHECK(m.boundaries == boundaries + 1); // one step, however many values it moves
        CHECK(m.open == 0);
        CHECK(m.unbracketed == 0);
        CHECK(m.values[3] == -6.0f);       // unmarked: exactly as it was
        CHECK(m.values[4] == m.values[0]); // what the product finishes is made with it
        CHECK(m.openAtMutated == 0);       // mutated() runs once every gesture has closed
        CHECK(m.values[2] == std::round(m.values[2]));
        CHECK(m.values[1] >= 20.0f);
        CHECK(m.values[1] <= 20000.0f);
        shapes += m.values[2] != before[2] ? 1 : 0;
    }
    CHECK(made > 150);
    CHECK(m.mutatedCalls == made);
    CHECK(shapes > 0);
}

TEST_CASE("Mutate keeps every variation within the studio's level limit, or makes none", "[kit][mutate]") {
    FakeModel m;
    m.setMutateAmount(1.0f);
    int made = 0;
    for (std::uint32_t seed = 1; seed <= 300; ++seed) {
        m.values = FakeModel{}.values;
        const float before = levelDb(m);
        const int boundaries = m.boundaries;
        if (m.mutate(seed)) {
            ++made;
            CHECK(levelDb(m) <= before + hba::core::kMutateMaxRiseDb + 1.0e-4f);
            CHECK(levelDb(m) >= before - hba::core::kMutateMaxFallDb - 1.0e-4f);
        } else {
            CHECK(m.boundaries == boundaries); // nothing made, nothing to undo
        }
    }
    CHECK(made > 250);
}

TEST_CASE("A press draws again when the level limit refuses a variation", "[kit][mutate]") {
    FakeModel m;
    m.setMutateAmount(1.0f);
    int made = 0;
    for (int press = 0; press < 100; ++press) {
        m.values = FakeModel{}.values;
        made += m.mutate() ? 1 : 0;
    }
    CHECK(made == 100);

    // Every candidate of the first draw refused: the press is made by a later draw, and the sound as it is was
    // measured once for all of them.
    FakeModel redrawn;
    redrawn.setMutateAmount(1.0f);
    redrawn.refuse = 1 + hba::core::kMutatePullBacks;
    REQUIRE(redrawn.mutate());
    CHECK(redrawn.refuse == 0);
    CHECK(redrawn.asIsRenders == 1);
    CHECK(redrawn.boundaries == 1);

    // Every draw refused: nothing made, nothing to undo, nothing struck.
    FakeModel refused;
    refused.refuse = 1000;
    CHECK_FALSE(refused.mutate());
    CHECK(refused.asIsRenders == 1);
    CHECK(refused.boundaries == 0);
    CHECK(refused.mutatedCalls == 0);
    CHECK(refused.values == FakeModel{}.values);
}

TEST_CASE("Draws from one sound measure it once, and make the variations their seeds make alone", "[kit][mutate]") {
    FakeModel shared, alone;
    shared.setMutateAmount(1.0f);
    alone.setMutateAmount(1.0f);
    const auto start = shared.values;
    hba::kit::Model::MutateBefore before;
    int made = 0;
    for (std::uint32_t seed = 1; seed <= 50; ++seed) {
        shared.values = start;
        alone.values = start;
        const bool drawn = shared.mutate(seed, before);
        CHECK(drawn == alone.mutate(seed));
        CHECK(shared.values == alone.values);
        made += drawn ? 1 : 0;
    }
    CHECK(made > 25);
    CHECK(shared.asIsRenders == 1);
    CHECK(alone.asIsRenders == 50);
}

TEST_CASE("Mutate varies unmeasured where the product cannot render, and does nothing at amount zero",
          "[kit][mutate]") {
    FakeModel m;
    m.measures = false;
    m.setMutateAmount(1.0f);
    CHECK(m.mutate(7u));
    CHECK(m.boundaries == 1);

    FakeModel still;
    still.setMutateAmount(0.0f);
    CHECK_FALSE(still.mutate(7u));
    CHECK_FALSE(still.mutate());
    CHECK(still.boundaries == 0);
    CHECK(still.renders == 0);
}

TEST_CASE("The Mutate amount stays within 0..1 and a model with nothing marked offers no Mutate", "[kit][mutate]") {
    FakeModel m;
    CHECK(m.mutateAmount() == Catch::Approx(hba::core::kMutateDefaultAmount));
    m.setMutateAmount(3.0f);
    CHECK(m.mutateAmount() == 1.0f);
    m.setMutateAmount(-1.0f);
    CHECK(m.mutateAmount() == 0.0f);
    m.setMutateAmount(std::nanf(""));
    CHECK(m.mutateAmount() == Catch::Approx(hba::core::kMutateDefaultAmount));

    auto none = table();
    for (auto& p : none)
        p.mutate = 0.0f;
    FakeModel plain(none);
    CHECK_FALSE(plain.mutates());
    CHECK_FALSE(plain.mutate());
    CHECK(plain.begins == 0);
    CHECK(plain.renders == 0);
}
