// SPDX-License-Identifier: GPL-3.0-or-later
// hba::kit::TypedModel on a small product: the int forwarding, the values at rest and their cache, storing through the
// routes, and the Motion modulators' follow chains.
#include <hba/kit/snapshot_gestures.h>
#include <hba/kit/typed_model.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <charconv>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace tp {

using hba::core::ModScale;
using hba::core::Unit;

enum class ParamKind : std::uint8_t { continuous, toggle, choice };

struct ParamSpec {
    std::string_view key;
    std::string_view name;
    ParamKind kind = ParamKind::continuous;
    float min = 0.0f;
    float max = 1.0f;
    float def = 0.0f;
    float skew = 1.0f;
    Unit unit = Unit::none;
    std::span<const std::string_view> choices{};
    ModScale mod = ModScale::none;
    float modReach = 0.0f;
};

enum class ModField : std::uint8_t {
    on,
    rate,
    phase,
    depth,
    shape,
    follow,
    ratio,
    mode,
    hz,
    sustain,
    loop,
    feel,
    speed,
    swing,
    count
};
inline constexpr int kLanes = 3;
inline constexpr int kFields = static_cast<int>(ModField::count);

// Macro 1, Gain (linear), Cutoff (logarithmic), Angle (degrees, wrapping), Flag, Motion, then the lanes' fields.
enum class ParamId : std::uint8_t {
    macro1,
    gain,
    cutoff,
    angle,
    flag,
    motion,
    lanes,
    count = lanes + kLanes * kFields
};
inline constexpr int kParamCount = static_cast<int>(ParamId::count);

constexpr ParamId modParam(int lane, ModField field) noexcept {
    return static_cast<ParamId>(static_cast<int>(ParamId::lanes) + lane * kFields + static_cast<int>(field));
}

inline constexpr std::array<std::string_view, 9> kShapes{"Sine",  "Triangle", "Ramp Up", "Ramp Down", "Square",
                                                         "Steps", "Custom",   "Drift",   "ADSR"};
inline constexpr std::array<std::string_view, 4> kFollow{"Own", "Mod 1", "Mod 2", "Mod 3"};

inline constexpr std::array<ParamSpec, kParamCount> kParams = [] {
    std::array<ParamSpec, kParamCount> t{};
    t[0] = {"macro1", "Macro 1", ParamKind::continuous, 0.0f, 1.0f, 0.0f};
    t[1] = {"gain", "Gain", ParamKind::continuous, -24.0f, 24.0f, 0.0f, 1.0f, Unit::dB, {}, ModScale::linear, 12.0f};
    t[2] = {"cutoff", "Cutoff", ParamKind::continuous, 20.0f, 20000.0f, 1000.0f, 0.0f,
            Unit::hz, {},       ModScale::octaves,     3.0f};
    t[3] = {"angle",       "Angle", ParamKind::continuous, 0.0f, 360.0f, 0.0f, 1.0f,
            Unit::degrees, {},      ModScale::wrap,        90.0f};
    t[4] = {"flag", "Flag", ParamKind::toggle, 0.0f, 1.0f, 0.0f};
    t[5] = {"motion", "Motion", ParamKind::continuous, 0.0f, 1.0f, 1.0f};
    for (int lane = 0; lane < kLanes; ++lane) {
        const auto at = [&](ModField f) -> ParamSpec& { return t[static_cast<std::size_t>(modParam(lane, f))]; };
        at(ModField::on) = {"modOn", "On", ParamKind::toggle, 0.0f, 1.0f, 1.0f};
        at(ModField::rate) = {"modRate", "Rate", ParamKind::choice, 0.0f, 10.0f, 4.0f};
        at(ModField::phase) = {"modPhase", "Phase", ParamKind::continuous, 0.0f, 360.0f, 0.0f, 1.0f, Unit::degrees};
        at(ModField::depth) = {"modDepth", "Depth", ParamKind::continuous, 0.0f, 1.0f, 0.5f, 1.0f,
                               Unit::none, {},      ModScale::linear,      1.0f};
        at(ModField::shape) = {"modShape", "Shape", ParamKind::choice, 0.0f, 8.0f, 0.0f, 1.0f, Unit::none, kShapes};
        at(ModField::follow) = {"modFollow", "Follow", ParamKind::choice, 0.0f, 3.0f, 0.0f, 1.0f, Unit::none, kFollow};
        at(ModField::ratio) = {"modRatio", "Ratio", ParamKind::choice, 0.0f, 6.0f, 3.0f};
        at(ModField::mode) = {"modMode", "Mode", ParamKind::choice, 0.0f, 4.0f, 0.0f};
        at(ModField::hz) = {"modHz", "Hz", ParamKind::continuous, 0.01f, 20.0f, 1.0f, 0.0f, Unit::hz};
        at(ModField::sustain) = {"modSustain", "Sustain", ParamKind::continuous, 0.0f, 1.0f, 1.0f};
        at(ModField::loop) = {"modLoop", "Loop", ParamKind::toggle, 0.0f, 1.0f, 0.0f};
        at(ModField::feel) = {"modFeel", "Feel", ParamKind::choice, 0.0f, 2.0f, 0.0f};
        at(ModField::speed) = {"modSpeed", "Speed", ParamKind::continuous, 0.25f, 4.0f, 1.0f, 0.0f,
                               Unit::none, {},      ModScale::octaves,     2.0f};
        at(ModField::swing) = {"modSwing", "Swing", ParamKind::continuous, 0.0f, 1.0f, 0.0f};
    }
    return t;
}();

enum class ModSource : std::uint8_t { off, macro1, mod1, mod2, mod3, count };
struct SourceSpec {
    std::string_view name;
    std::string_view tag;
    bool bipolar = false;
};
inline constexpr std::array<SourceSpec, 5> kSources{
    {{"Off", ""}, {"Macro 1", "M1"}, {"Mod 1", "1", true}, {"Mod 2", "2", true}, {"Mod 3", "3", true}}};

using Matrix = hba::core::ModMatrix<ParamId, ModSource, kParams, kSources, 4>;
// A matrix on a wider destination index (past 256 destinations) reads back the same tables.
using WideMatrix = hba::core::ModMatrix<ParamId, ModSource, kParams, kSources, 4, hba::core::KeepDests, std::uint16_t>;
static_assert(&hba::kit::detail::MatrixTables<WideMatrix>::params == &kParams &&
                  &hba::kit::detail::MatrixTables<WideMatrix>::sources == &kSources,
              "the studio kit reads a product's tables whatever index its matrix takes");

struct Params {
    std::array<float, kParamCount> values{};
    float& operator[](ParamId id) { return values[static_cast<std::size_t>(id)]; }
    float operator[](ParamId id) const { return values[static_cast<std::size_t>(id)]; }
    int choice(ParamId id) const { return static_cast<int>(std::lround((*this)[id])); }
    bool on(ParamId id) const { return (*this)[id] >= 0.5f; }
};

std::string formatValue(const ParamSpec&, float real) { return std::to_string(static_cast<int>(std::lround(real))); }
std::optional<float> parseValueText(const ParamSpec&, std::string_view text) {
    int v = 0;
    if (std::from_chars(text.data(), text.data() + text.size(), v).ec != std::errc{})
        return std::nullopt;
    return static_cast<float>(v);
}

inline constexpr std::array<hba::core::ParamHelp, 1> kHelp{{{"gain", "How loud it plays."}}};

struct Motion {
    using Matrix = tp::Matrix;
    static constexpr int count = kLanes;
    static constexpr auto& rates = hba::dsp::kLaneLengthQuarters;
    static constexpr ParamId scale = ParamId::motion;
    using Field = ModField;
    static constexpr ModSource source(int lane) noexcept { return static_cast<ModSource>(2 + lane); }
};

int restRuns = 0;

struct Kit {
    using Matrix = tp::Matrix;
    using Params = tp::Params;
    using Motion = tp::Motion;
    static constexpr auto& help = kHelp;
    static constexpr int macros = 1;
    static constexpr bool via = true;
    static void engrave(const hba::kit::Engrave<ParamId>& engrave) { engrave(ParamId::gain, 6.0f, 1.0f); }
    static Params rest(const Params& set, const Matrix::Routes& routes, const Matrix::SourceValues& sources) {
        ++restRuns;
        return Matrix::apply(set, Matrix::sums(routes, sources));
    }
};

class Model : public hba::kit::TypedModel<Model, Kit> {
  public:
    Model() {
        for (std::size_t i = 0; i < kParams.size(); ++i)
            values.values[i] = kParams[i].def;
    }

    using TypedModel::begin;
    using TypedModel::beginJoined;
    using TypedModel::end;
    using TypedModel::get;
    using TypedModel::invalidateRest;
    using TypedModel::set;

    float get(ParamId id) const override { return values[id]; }
    void begin(ParamId id) override {
        lastBegun = id;
        ++begins;
    }
    void beginJoined(ParamId id) override {
        lastBegun = id;
        ++joins;
    }
    void set(ParamId id, float real) override { values[id] = real; }
    void end(ParamId id) override { lastEnded = id; }
    ModRoute modRoute(int slot) const override { return routes[static_cast<std::size_t>(slot)]; }
    void setModRoute(int slot, const ModRoute& r) override { routes[static_cast<std::size_t>(slot)] = r; }
    bool sounding() const override { return false; }
    std::string presetName() const override { return "Init"; }
    std::vector<hba::kit::PresetInfo> presets() const override { return {}; }
    void loadPreset(int) override {}
    void stepPreset(int) override {}
    void savePreset() override {}

    float reportedSource(int) const { return 0.0f; }
    float reportedPlayed(ParamId id) const { return values[id]; }
    hba::kit::LaneReport reportedLane(int) const { return {}; }
    ModSourceValues sourcesAtRest(const Params& set) const {
        ModSourceValues s{};
        s[static_cast<std::size_t>(ModSource::macro1)] = static_cast<double>(set[ParamId::macro1]);
        return s;
    }
    hba::dsp::Curve modCurve(int lane) const { return curves[static_cast<std::size_t>(lane)]; }
    void setModCurve(int lane, const hba::dsp::Curve& c) { curves[static_cast<std::size_t>(lane)] = c; }

    Params values{};
    ModRoutes routes{};
    std::array<hba::dsp::Curve, kLanes> curves{hba::dsp::curves::sine(), hba::dsp::curves::triangle(),
                                               hba::dsp::curves::rampUp()};
    ParamId lastBegun{};
    ParamId lastEnded{};
    int begins = 0;
    int joins = 0;
};

} // namespace tp

namespace {

using tp::ModField;
using tp::ModSource;
using tp::ParamId;

hba::kit::ParamInfo range(float min, float max, float skew = 1.0f) {
    hba::kit::ParamInfo p;
    p.min = min;
    p.max = max;
    p.skew = skew;
    return p;
}

TEST_CASE("Snapshot gestures can join parameter pairs, curves and matrix edits", "[kit][snapshot]") {
    hba::kit::SnapshotGestures<tp::Model> model;
    hba::kit::Model& kit = model;
    constexpr auto gain = static_cast<int>(ParamId::gain);
    constexpr auto cutoff = static_cast<int>(ParamId::cutoff);

    kit.beginPair(gain, cutoff);
    CHECK(model.openGestures() == 2);
    kit.endPair(gain, cutoff);
    kit.beginCurveEdit();
    kit.beginJoined(gain);
    kit.end(gain);
    CHECK(model.openGestures() == 1);
    kit.endCurveEdit();
    kit.beginMatrixEdit();
    kit.beginJoined(cutoff);
    CHECK(model.openGestures() == 2);
    kit.endMatrixEdit();
    kit.end(cutoff);
    CHECK(model.openGestures() == 0);
}

// As the plug-in model counts them (hba/host/parameter_gestures.h): two fingers on two handles of one graph can hold
// one parameter twice, and it stays open until the last lets go.
TEST_CASE("Snapshot gestures count the controls holding a parameter", "[kit][snapshot]") {
    hba::kit::SnapshotGestures<tp::Model> model;
    hba::kit::Model& kit = model;
    constexpr auto gain = static_cast<int>(ParamId::gain);

    kit.begin(gain);
    kit.begin(gain);
    CHECK(model.openGestures() == 1);
    kit.end(gain);
    CHECK(model.openGestures() == 1);
    kit.end(gain);
    CHECK(model.openGestures() == 0);
}

TEST_CASE("Snapshot gestures must close on the same parameter or matrix they opened", "[kit][snapshot]") {
    hba::kit::SnapshotGestures<tp::Model> model;
    hba::kit::Model& kit = model;
    constexpr auto gain = static_cast<int>(ParamId::gain);
    constexpr auto cutoff = static_cast<int>(ParamId::cutoff);

    SECTION("Ending another parameter does not close the first") {
        kit.begin(gain);
        kit.end(cutoff);
        CHECK(model.openGestures() == 2);
        kit.end(gain);
    }
    SECTION("A matrix edit cannot end a parameter") {
        kit.begin(gain);
        kit.endMatrixEdit();
        kit.end(gain);
    }
    SECTION("Ending before beginning is a fault") { kit.end(gain); }
    SECTION("Two holds of one parameter cannot be closed by three ends") {
        kit.begin(gain);
        kit.beginJoined(gain);
        kit.end(gain);
        kit.end(gain);
        kit.end(gain);
    }
    SECTION("The matrix cannot end before beginning") { kit.endMatrixEdit(); }
    SECTION("The matrix cannot be opened twice") {
        kit.beginMatrixEdit();
        kit.beginMatrixEdit();
        kit.endMatrixEdit();
        kit.endMatrixEdit();
    }
    SECTION("An invalid parameter cannot index the gesture table") { kit.begin(tp::kParamCount); }
    kit.beginNudge(gain);
    kit.end(gain);
    CHECK(model.openGestures() > 0);
}

TEST_CASE("throughRoutes finds the stored value that plays the target, either way the routes run") {
    const auto p = range(0.0f, 10.0f);
    const auto up = [](double v) { return 2.0 * v + 1.0; };
    const auto down = [](double v) { return 30.0 - 3.0 * v; };
    for (const double target : {1.5, 7.0, 20.0}) {
        const auto stored = hba::kit::throughRoutes(p, target, up);
        REQUIRE(stored);
        CHECK(up(*stored) == Catch::Approx(target).margin(1.0e-5));
    }
    for (const double target : {2.0, 15.0, 29.0}) {
        const auto stored = hba::kit::throughRoutes(p, target, down);
        REQUIRE(stored);
        CHECK(down(*stored) == Catch::Approx(target).margin(1.0e-5));
    }
    // Monotonic in the target: a higher target never stores a lower value on a rising map.
    float last = -1.0f;
    for (double target = 1.0; target <= 21.0; target += 0.5) {
        const float stored = *hba::kit::throughRoutes(p, target, up);
        CHECK(stored >= last);
        last = stored;
    }
}

TEST_CASE("throughRoutes clamps a target out of reach to the nearer end, and leaves a held value alone") {
    const auto p = range(0.0f, 10.0f);
    const auto up = [](double v) { return v + 5.0; };
    const auto down = [](double v) { return 5.0 - v; };
    CHECK(*hba::kit::throughRoutes(p, -100.0, up) == 0.0f);
    CHECK(*hba::kit::throughRoutes(p, 100.0, up) == 10.0f);
    CHECK(*hba::kit::throughRoutes(p, -100.0, down) == 10.0f);
    CHECK(*hba::kit::throughRoutes(p, 100.0, down) == 0.0f);
    CHECK_FALSE(hba::kit::throughRoutes(p, 3.0, [](double) { return 4.0; }));
}

TEST_CASE("throughRoutes bisects a logarithmic range in log") {
    const auto p = range(20.0f, 20000.0f, 0.0f);
    const auto octaveUp = [](double v) { return 2.0 * v; };
    const auto stored = hba::kit::throughRoutes(p, 1000.0, octaveUp);
    REQUIRE(stored);
    CHECK(*stored == Catch::Approx(500.0f).epsilon(1.0e-5));
}

TEST_CASE("TypedModel forwards the kit's int calls to the product's typed ones") {
    tp::Model m;
    hba::kit::Model& kit = m;
    CHECK(kit.paramCount() == tp::kParamCount);
    kit.begin(static_cast<int>(ParamId::gain));
    CHECK(m.lastBegun == ParamId::gain);
    kit.set(static_cast<int>(ParamId::gain), 3.0f);
    CHECK(m.values[ParamId::gain] == 3.0f);
    CHECK(kit.get(static_cast<int>(ParamId::gain)) == 3.0f);
    kit.end(static_cast<int>(ParamId::gain));
    CHECK(m.lastEnded == ParamId::gain);
    kit.beginPair(static_cast<int>(ParamId::gain), static_cast<int>(ParamId::cutoff));
    CHECK(m.begins == 2);
    CHECK(m.joins == 1);
    CHECK(m.lastBegun == ParamId::cutoff);

    CHECK(kit.param(static_cast<int>(ParamId::gain)).key == "gain");
    CHECK(kit.param(static_cast<int>(ParamId::gain)).description == "How loud it plays.");
    CHECK(kit.param(static_cast<int>(ParamId::gain)).major == 6.0f);
    CHECK(kit.param(static_cast<int>(ParamId::flag)).kind == hba::kit::Kind::toggle);
    CHECK(kit.param(-5).key == "macro1");
    CHECK(kit.param(10000).key == tp::kParams.back().key);
    CHECK(kit.format(static_cast<int>(ParamId::gain), 4.2f) == "4");
    CHECK(kit.parse(static_cast<int>(ParamId::gain), "7") == 7.0f);

    CHECK(kit.sourceCount() == 5);
    CHECK(kit.source(static_cast<int>(ModSource::macro1)).macro == 0);
    CHECK(kit.source(static_cast<int>(ModSource::mod2)).macro == -1);
    CHECK(kit.macroParam(0) == static_cast<int>(ParamId::macro1));
    CHECK(kit.macroSource(0) == static_cast<int>(ModSource::macro1));

    // A route round-trips through the kit's ints, its via kept.
    hba::kit::Route r{static_cast<int>(ModSource::mod1), static_cast<int>(ParamId::cutoff), 0.5f};
    r.via = static_cast<int>(ModSource::macro1);
    kit.setRoute(0, r);
    const auto back = kit.route(0);
    CHECK(back.source == r.source);
    CHECK(back.dest == r.dest);
    CHECK(back.amount == 0.5f);
    CHECK(back.via == r.via);
    CHECK(kit.reach(static_cast<int>(ParamId::cutoff)) == Catch::Approx(3.0 / std::log2(1000.0)).epsilon(1.0e-5));
    CHECK(kit.reach(static_cast<int>(ParamId::flag)) == 0.0f);
}

TEST_CASE("restParams is worked out again only when a value, a route or a source at rest changes") {
    tp::Model m;
    tp::restRuns = 0;
    (void)m.restParams();
    (void)m.restParams();
    (void)m.wiredKey();
    CHECK(tp::restRuns == 1);

    m.values[ParamId::gain] = 2.0f;
    (void)m.restParams();
    CHECK(tp::restRuns == 2);

    const float keyBefore = m.wiredKey();
    m.routes[0] = tp::Matrix::route(ModSource::macro1, ParamId::gain, 1.0f);
    m.values[ParamId::macro1] = 0.5f;
    CHECK(m.restParams()[ParamId::gain] == Catch::Approx(2.0f + 6.0f));
    CHECK(tp::restRuns == 3);
    CHECK(m.wiredKey() != keyBefore);
    CHECK(m.played(static_cast<int>(ParamId::gain)) == Catch::Approx(8.0f));

    m.invalidateRest();
    (void)m.restParams();
    CHECK(tp::restRuns == 4);
}

TEST_CASE("throughRoutes stores the value that plays the target at rest, and turns a wrapping one") {
    tp::Model m;
    m.routes[0] = tp::Matrix::route(ModSource::macro1, ParamId::gain, 1.0f);
    m.values[ParamId::macro1] = 0.5f; // adds 6 dB
    CHECK(m.throughRoutes(ParamId::gain, 10.0) == Catch::Approx(4.0f).margin(1.0e-4));
    CHECK(m.throughRoutes(ParamId::gain, 100.0) == 24.0f);

    m.routes[1] = tp::Matrix::route(ModSource::macro1, ParamId::angle, 1.0f);
    // The macro at 0.5 turns the angle by 45 degrees: 30 played is 345 stored.
    CHECK(m.throughRoutes(ParamId::angle, 30.0) == Catch::Approx(345.0f).margin(1.0e-3));
}

TEST_CASE("A modulator plays its leader's shape, and one in a follow cycle plays its own") {
    tp::Model m;
    hba::kit::Model& kit = m;
    // Mod 3 follows Mod 2, which plays its own: Mod 3 draws and edits Mod 2's curve.
    m.values[tp::modParam(2, ModField::follow)] = 2.0f;
    CHECK(kit.curve(2) == m.curves[1]);
    CHECK_FALSE(kit.setCurveQuarters(2, 1.0));
    kit.setCurve(2, hba::dsp::curves::square());
    CHECK(m.curves[1] == hba::dsp::curves::square());
    CHECK(m.curves[2] == hba::dsp::curves::rampUp());

    // Mod 1 and Mod 2 follow each other: each resolves to itself, and Mod 3, following into the cycle, to itself.
    m.values[tp::modParam(0, ModField::follow)] = 2.0f;
    m.values[tp::modParam(1, ModField::follow)] = 1.0f;
    CHECK(kit.curve(0) == m.curves[0]);
    CHECK(kit.curve(1) == m.curves[1]);
    CHECK(kit.curve(2) == m.curves[2]);

    // Playing the drawn curve switches the leader's shape inside the edit already begun.
    m.values[tp::modParam(1, ModField::follow)] = 0.0f;
    m.values[tp::modParam(2, ModField::follow)] = 2.0f;
    kit.playCurve(2);
    CHECK(m.lastBegun == tp::modParam(1, ModField::shape));
    CHECK(m.joins == 1);
    CHECK(kit.curvePlayed(2));
    CHECK(kit.stockName(2) == "Custom");
}

TEST_CASE("A modulator's depth is its depth times Motion, and nothing when it is off") {
    tp::Model m;
    hba::kit::Model& kit = m;
    m.values[tp::modParam(0, ModField::depth)] = 0.8f;
    m.values[ParamId::motion] = 0.5f;
    CHECK(kit.curveDepth(0) == Catch::Approx(0.4f));
    m.values[tp::modParam(0, ModField::on)] = 0.0f;
    CHECK(kit.curveDepth(0) == 0.0f);
    CHECK(kit.curveCount() == tp::kLanes);
    CHECK(kit.curveName(1) == "Mod 2");
}

TEST_CASE("A macro that only sets how a silent modulator runs is out of play") {
    tp::Model m;
    const hba::kit::Model& kit = m;
    CHECK(kit.macroInPlay(0)); // empty, not out of play

    m.routes[0] = tp::Matrix::route(ModSource::macro1, tp::modParam(0, ModField::speed), 0.5f);
    m.routes[1] = tp::Matrix::route(ModSource::mod1, ParamId::cutoff, 0.5f);
    m.values[ParamId::motion] = 1.0f;
    m.values[tp::modParam(0, ModField::depth)] = 0.5f;
    CHECK(kit.macroInPlay(0));

    SECTION("its Depth is at zero") {
        m.values[tp::modParam(0, ModField::depth)] = 0.0f;
        CHECK_FALSE(kit.macroInPlay(0));
        // Until something that moves by itself can raise it.
        m.routes[2] = tp::Matrix::route(ModSource::mod2, tp::modParam(0, ModField::depth), 0.5f);
        CHECK(kit.macroInPlay(0));
    }
    SECTION("it is switched off") {
        m.values[tp::modParam(0, ModField::on)] = 0.0f;
        CHECK_FALSE(kit.macroInPlay(0));
    }
    SECTION("Motion is at zero") {
        m.values[ParamId::motion] = 0.0f;
        CHECK_FALSE(kit.macroInPlay(0));
    }
    SECTION("nothing takes it") {
        m.routes[1] = {};
        CHECK_FALSE(kit.macroInPlay(0));
        // Until a modulator that follows its clock is sent somewhere.
        m.values[tp::modParam(1, ModField::follow)] = 1.0f;
        m.routes[1] = tp::Matrix::route(ModSource::mod2, ParamId::cutoff, 0.5f);
        CHECK(kit.macroInPlay(0));
    }
    SECTION("but it moves a sound as well, or scales a route") {
        m.values[tp::modParam(0, ModField::depth)] = 0.0f;
        m.routes[2] = tp::Matrix::route(ModSource::macro1, ParamId::gain, 0.1f);
        CHECK(kit.macroInPlay(0));
        m.routes[2] = tp::Matrix::route(ModSource::mod2, ParamId::gain, 0.1f);
        m.routes[2].via = ModSource::macro1;
        CHECK(kit.macroInPlay(0));
    }
}

} // namespace
