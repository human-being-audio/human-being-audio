// SPDX-License-Identifier: GPL-3.0-or-later
// The kit's model (hba/kit/model.h) over a product's own tables, written once: a product's editor model derives from
// TypedModel<Model, Kit> and supplies only what is its own.
//
//   struct Kit {
//       using Matrix = dp::Matrix;         // hba::core::ModMatrix: the parameter table, the sources, the routes
//       using Params = dp::Params;         // values by ParamId (`values`, operator[])
//       static constexpr auto& help = kParamHelp;
//       static constexpr int macros = kMacroCount;    // sources and parameters from macro1 on
//   // Optional:
//       using Motion = dp::Motion;         // the Motion modulators, as hba/core/motion.h describes them
//       static constexpr bool via = true;  // the engine scales a route by its via source
//       static constexpr std::array<std::string_view, N> tags{...};      // else the source table's `tag`
//       static std::string_view unit(Unit);                               // else hba::core::unitSymbol
//       static void engrave(const hba::kit::Engrave<ParamId>&);           // scales with ticks of their own
//       static Params rest(const Params& set, const ModRoutes&, const ModSourceValues&);  // what plays at rest
//   };
//
// The product's Model then names what the engine reported (read only while sounding()):
//   float reportedSource(int source) const;      // a source's level
//   float reportedPlayed(ParamId) const;         // a destination as played
//   hba::kit::LaneReport reportedLane(int) const;              // with a Motion: a modulator
//   ModSourceValues sourcesAtRest(const Params& set) const;    // with a rest: the sources with nothing coming in
// and, with a Motion, its drawn curves: modCurve(int) and setModCurve(int, const Curve&).
//
// With a rest, a control's live dot, the Motion modulators' time and every picture read the values the routes play
// at rest (restParams) while nothing sounds, and a handle stores through the routes (throughRoutes); without one, the
// values as set.
#pragma once

#include <hba/core/hash.h>
#include <hba/core/matrix.h>
#include <hba/core/motion.h>
#include <hba/core/param_help.h>
#include <hba/core/value_text.h>
#include <hba/dsp/curve.h>
#include <hba/dsp/lane_math.h>
#include <hba/kit/model.h>
#include <hba/ui/movement_edit.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hba::kit {

// Gives a scale ticks of its own (ParamInfo::major, minor and pxPerUnit, in display units).
template <typename ParamId> class Engrave {
  public:
    explicit Engrave(std::span<ParamInfo> table) noexcept : table_(table) {}
    void operator()(ParamId id, float major, float minor, float pxPerUnit = 0.0f) const noexcept {
        auto& p = table_[static_cast<std::size_t>(id)];
        p.major = major;
        p.minor = minor;
        p.pxPerUnit = pxPerUnit;
    }

  private:
    std::span<ParamInfo> table_;
};

// A Motion modulator as the engine reported it: its phase (0..1), its clock (Model::curveClock), what it sends and
// its time as it plays.
struct LaneReport {
    float phase = 0.0f;
    double clock = 0.0;
    float send = 0.0f;
    hba::dsp::LaneTime time{};
};

// The value to store in `p` so that what plays, `at(stored)`, is `target`, where what plays rises (or falls) with what
// is stored: the end nearest a target out of reach, and nothing when what is stored moves nothing.
template <typename At> std::optional<float> throughRoutes(const ParamInfo& p, double target, At&& at) {
    const auto lo = static_cast<double>(p.min), hi = static_cast<double>(p.max);
    const double fLo = at(lo), fHi = at(hi);
    if (!(std::abs(fHi - fLo) > 1.0e-7 * std::max(1.0, std::abs(fHi))))
        return std::nullopt;
    const bool up = fHi > fLo;
    if (target <= std::min(fLo, fHi))
        return up ? p.min : p.max;
    if (target >= std::max(fLo, fHi))
        return up ? p.max : p.min;
    const bool log = p.log();
    const auto toU = [log](double v) { return log ? std::log(v) : v; };
    const auto fromU = [log](double u) { return log ? std::exp(u) : u; };
    double a = toU(lo), b = toU(hi);
    for (int i = 0; i < 52; ++i) {
        const double m = 0.5 * (a + b);
        if ((at(fromU(m)) < target) == up)
            a = m;
        else
            b = m;
    }
    return static_cast<float>(std::clamp(fromU(0.5 * (a + b)), lo, hi));
}

namespace detail {

// The parameter and source tables a ModMatrix was built from.
template <typename M> struct MatrixTables;
template <typename P, typename S, const auto& kParamTable, const auto& kSourceTable, std::size_t kSlots, typename A,
          typename I>
struct MatrixTables<hba::core::ModMatrix<P, S, kParamTable, kSourceTable, kSlots, A, I>> {
    static constexpr const auto& params = kParamTable;
    static constexpr const auto& sources = kSourceTable;
};

template <typename Product>
concept HasMotion = requires { typename Product::Motion; };

template <typename Product>
concept Rests = requires(const typename Product::Params& p, const typename Product::Matrix::Routes& r,
                         const typename Product::Matrix::SourceValues& s) {
    { Product::rest(p, r, s) } -> std::convertible_to<typename Product::Params>;
};

} // namespace detail

template <typename Self, typename Product> class TypedModel : public Model {
  public:
    using Matrix = typename Product::Matrix;

  private:
    using ProductTables = detail::MatrixTables<Matrix>;
    static constexpr int kParamTotal = static_cast<int>(ProductTables::params.size());
    static constexpr int kSourceTotal = static_cast<int>(ProductTables::sources.size());
    static constexpr bool kRests = detail::Rests<Product>;

  public:
    using ParamId = typename Matrix::ParamId;
    using Params = typename Product::Params;
    using ModSource = typename Matrix::Source;
    using ModRoute = typename Matrix::Route;
    using ModRoutes = typename Matrix::Routes;
    using ModSourceValues = typename Matrix::SourceValues;

    using Model::begin;
    using Model::beginJoined;
    using Model::beginNudge;
    using Model::beginPair;
    using Model::end;
    using Model::endPair;
    using Model::format;
    using Model::get;
    using Model::param;
    using Model::set;

    virtual float get(ParamId id) const = 0;
    virtual void begin(ParamId id) = 0;
    // A discrete step (wheel notch, arrow key): a burst on one control is one undo step.
    virtual void beginNudge(ParamId id) { begin(id); }
    // A second parameter's gesture inside an edit already begun: no undo step of its own.
    virtual void beginJoined(ParamId id) { begin(id); }
    virtual void beginPair(ParamId a, ParamId b) {
        begin(a);
        beginJoined(b);
    }
    virtual void set(ParamId id, float real) = 0;
    virtual void end(ParamId id) = 0;
    virtual void endPair(ParamId a, ParamId b) {
        end(a);
        end(b);
    }

    // The matrix: a matrix edit is one undo step (beginMatrixEdit, set slots, endMatrixEdit).
    virtual ModRoute modRoute(int slot) const = 0;
    virtual void setModRoute(int slot, const ModRoute& route) = 0;

    int paramCount() const final { return kParamTotal; }
    const ParamInfo& param(int id) const final { return paramTable()[static_cast<std::size_t>(tableId(id))]; }
    float get(int id) const final { return get(static_cast<ParamId>(id)); }
    void begin(int id) final { begin(static_cast<ParamId>(id)); }
    void beginNudge(int id) final { beginNudge(static_cast<ParamId>(id)); }
    void beginJoined(int id) final { beginJoined(static_cast<ParamId>(id)); }
    void beginPair(int a, int b) final { beginPair(static_cast<ParamId>(a), static_cast<ParamId>(b)); }
    void set(int id, float real) final { set(static_cast<ParamId>(id), real); }
    void end(int id) final { end(static_cast<ParamId>(id)); }
    void endPair(int a, int b) final { endPair(static_cast<ParamId>(a), static_cast<ParamId>(b)); }

    std::string format(int id, float real) const override { return formatValue(tableSpec(id), real); }
    std::optional<float> parse(int id, std::string_view text) const override {
        const auto& s = tableSpec(id);
        if constexpr (requires { parseValueText(s, text); })
            return parseValueText(s, text);
        else
            return parseValue(s, text);
    }

    int sourceCount() const final { return kSourceTotal; }
    SourceInfo source(int s) const override {
        const auto i = static_cast<std::size_t>(std::clamp(s, 0, kSourceTotal - 1));
        const auto& src = ProductTables::sources[i];
        SourceInfo info;
        info.name = src.name;
        if constexpr (requires { Product::tags[i]; })
            info.tag = Product::tags[i];
        else
            info.tag = src.tag;
        info.bipolar = src.bipolar;
        const int k = s - static_cast<int>(ModSource::macro1);
        info.macro = k >= 0 && k < Product::macros ? k : -1;
        return info;
    }
    bool sourceLevel(int s, float& value) const override {
        if (s <= 0 || s >= kSourceTotal || isMacro(s))
            return false;
        value = self().reportedSource(s);
        return sounding();
    }

    float reach(int p) const override {
        const auto dest = Matrix::destFor(tableId(p));
        if (!dest)
            return 0.0f;
        const auto& info = Matrix::destInfo(*dest);
        const ParamInfo& range = param(static_cast<int>(info.param));
        const double span = info.scale == hba::core::ModScale::octaves
                                ? std::log2(static_cast<double>(range.max) / static_cast<double>(range.min))
                                : static_cast<double>(range.max - range.min);
        return span > 0.0 ? std::max(1.0e-6f, static_cast<float>(info.reach / span)) : 1.0e-6f;
    }
    // Where the engine takes the value: octave destinations sit on power-skewed rails, so a share of the range in
    // octaves is not a share of the rail. Unwrapped (a phase pushed past 360 degrees stays past it), so the rail
    // clamps the bar at its end.
    std::optional<float> moved(int p, float base, float sum) const override {
        const auto dest = Matrix::destFor(tableId(p));
        if (!dest)
            return std::nullopt;
        return static_cast<float>(
            hba::core::applyModulation(Matrix::destInfo(*dest), static_cast<double>(base), static_cast<double>(sum)));
    }

    int routeSlots() const final { return static_cast<int>(ModRoutes{}.size()); }
    bool routesVia() const final { return kCarriesVia; }
    // An empty slot shows the destination picked for it before its source, if one was.
    hba::core::DepthTarget depthKey(int slot) const override { return hba::core::depthTarget(slot, modRoute(slot)); }
    Route route(int slot) const override {
        const ModRoute r = routeNow(slot);
        if (r.source == ModSource::off && r.dest == typename Matrix::Dest{})
            return {kNoSource, -1, r.amount, r.map};
        return {static_cast<int>(r.source), static_cast<int>(Matrix::destInfo(r.dest).param), r.amount, r.map,
                kCarriesVia && r.scaled() ? static_cast<int>(r.via) : kNoSource};
    }
    void setRoute(int slot, const Route& route) override {
        const auto dest = route.dest >= 0 ? Matrix::destFor(tableId(route.dest)) : std::nullopt;
        if (route.source == kNoSource && !dest) {
            setModRoute(slot, ModRoute{});
            return;
        }
        if (!dest)
            return;
        ModRoute r{static_cast<ModSource>(route.source), *dest, route.amount, route.map};
        if (kCarriesVia && route.via > kNoSource && route.via < kSourceTotal)
            r.via = static_cast<ModSource>(route.via);
        this->editDepth(slot, modRoute(slot), r);
        setModRoute(slot, r);
    }

    bool reportsPlayed(int id) const override { return Matrix::destFor(tableId(id)).has_value(); }
    // While something sounds, what the engine reports; at rest, what the routes play with nothing coming in, or with
    // no rest, the value as set. A rest steps the modulators' speeds itself; without one they are stepped here, so a
    // speed's dot sits on the step heard.
    float played(int id) override {
        const ParamId pid = tableId(id);
        if constexpr (kRests) {
            if (!Matrix::destFor(pid))
                return get(pid);
            return sounding() ? self().reportedPlayed(pid) : restParams()[pid];
        } else {
            const float value = sounding() ? self().reportedPlayed(pid) : get(pid);
            if constexpr (requires { LaneField::speed; }) {
                for (int m = 0; m < kLaneTotal; ++m)
                    if (pid == modParam(m, LaneField::speed))
                        return static_cast<float>(hba::dsp::laneSpeedStep(static_cast<double>(value)));
            }
            return value;
        }
    }
    float effective(ParamId id) { return played(static_cast<int>(id)); }

    int macroCount() const final { return Product::macros; }
    int macroParam(int k) const final {
        return static_cast<int>(ParamId::macro1) + std::clamp(k, 0, Product::macros - 1);
    }
    int macroSource(int k) const final {
        return static_cast<int>(ModSource::macro1) + std::clamp(k, 0, Product::macros - 1);
    }

    // A macro whose routes all set how modulators run, while none of those can send anything (their Depth is at zero,
    // say), changes nothing heard. A macro with no routes is empty, not out of play.
    bool macroInPlay(int k) const override {
        if constexpr (detail::HasMotion<Product>) {
            const int source = macroSource(k);
            bool routed = false;
            for (int slot = 0; slot < routeSlots(); ++slot) {
                const Route r = route(slot);
                if (r.via == source)
                    return true;
                if (r.source != source || r.amount == 0.0f)
                    continue;
                const int lane = laneRunBy(tableId(r.dest));
                if (lane < 0 || laneHeard(lane))
                    return true;
                routed = true;
            }
            return !routed;
        } else {
            return Model::macroInPlay(k);
        }
    }

    int curveCount() const override {
        if constexpr (detail::HasMotion<Product>)
            return kLaneTotal;
        else
            return Model::curveCount();
    }
    std::string curveName(int index) const override {
        if constexpr (detail::HasMotion<Product>)
            return "Mod " + std::to_string(index + 1);
        else
            return Model::curveName(index);
    }
    // A modulator that follows another plays its leader's shape: its page draws and edits that one.
    hba::dsp::Curve curve(int index) const override {
        if constexpr (detail::HasMotion<Product>)
            return self().modCurve(laneOwner(index));
        else
            return Model::curve(index);
    }
    void setCurve(int index, const hba::dsp::Curve& c) override {
        if constexpr (detail::HasMotion<Product>)
            mutableSelf().setModCurve(laneOwner(index), c);
        else
            Model::setCurve(index, c);
    }
    bool curvePlayed(int index) const override {
        if constexpr (detail::HasMotion<Product>)
            return laneShape(laneOwner(index)) == hba::dsp::LaneWaveform::custom;
        else
            return Model::curvePlayed(index);
    }
    // Switches the modulator (its leader, when it follows one) to its drawn curve inside the edit already begun, so
    // one Undo takes back both.
    void playCurve(int index) override {
        if constexpr (detail::HasMotion<Product>) {
            if (curvePlayed(index))
                return;
            const ParamId id = modParam(laneOwner(index), LaneField::shape);
            beginJoined(id);
            set(id, static_cast<float>(hba::dsp::LaneWaveform::custom));
            end(id);
        } else {
            Model::playCurve(index);
        }
    }
    // The modulators keep their clocks while nothing plays (so a note lands in phase), but with no note there is
    // nothing to show: no playhead, which also keeps a silent editor from repainting every frame.
    float curvePhase(int index) const override {
        if constexpr (detail::HasMotion<Product>)
            return sounding() ? self().reportedLane(std::clamp(index, 0, kLaneTotal - 1)).phase : -1.0f;
        else
            return Model::curvePhase(index);
    }
    // While something sounds, the time as the engine played it (routes moving its speed and swing included); silent,
    // the time the controls set, through the routes at rest.
    std::optional<hba::dsp::LaneTime> curveTime(int index) const override {
        if constexpr (detail::HasMotion<Product>) {
            if (index < 0 || index >= kLaneTotal)
                return std::nullopt;
            if (sounding())
                return self().reportedLane(index).time;
            // A product that reads its modulators from its parameters itself (its own modConfigs) is read through it.
            if constexpr (requires(const Params& p) { modConfigs(p); })
                return hba::dsp::resolveLaneTime(modConfigs(restOrSet()), index);
            else
                return hba::core::modTime<typename Product::Motion>(restOrSet(), index);
        } else {
            return Model::curveTime(index);
        }
    }
    bool curveClock(int index, double& clock) const override {
        if constexpr (detail::HasMotion<Product>) {
            if (!sounding() || index < 0 || index >= kLaneTotal)
                return false;
            clock = self().reportedLane(index).clock;
            return true;
        } else {
            return Model::curveClock(index, clock);
        }
    }
    bool curveSend(int index, float& value) const override {
        if constexpr (detail::HasMotion<Product>) {
            if (!sounding() || index < 0 || index >= kLaneTotal)
                return false;
            value = self().reportedLane(index).send;
            return true;
        } else {
            return Model::curveSend(index, value);
        }
    }
    // What the modulator sends at the top of its shape, as played: its depth, times Motion where one scales them all.
    float curveDepth(int index) const override {
        if constexpr (detail::HasMotion<Product>) {
            if (index < 0 || index >= kLaneTotal)
                return 0.0f;
            if constexpr (requires { LaneField::on; })
                if (get(modParam(index, LaneField::on)) < 0.5f)
                    return 0.0f;
            auto& model = mutableSelf();
            const float depth = model.played(static_cast<int>(modParam(index, LaneField::depth)));
            if constexpr (requires { Product::Motion::scale; })
                return depth * model.played(static_cast<int>(Product::Motion::scale));
            else
                return depth;
        } else {
            return Model::curveDepth(index);
        }
    }
    std::string stockName(int index) const override {
        if constexpr (detail::HasMotion<Product>) {
            const auto names = param(static_cast<int>(modParam(laneOwner(index), LaneField::shape))).choices;
            return names.empty()
                       ? std::string{}
                       : std::string(names[static_cast<std::size_t>(std::clamp(
                             static_cast<int>(laneShape(laneOwner(index))), 0, static_cast<int>(names.size()) - 1))]);
        } else {
            return Model::stockName(index);
        }
    }
    // The built-in shape it plays (its leader's, when it follows one), from the same function the engine plays. Drift
    // has no single cycle to draw.
    bool stockValue(int index, double phase, float& value) const override {
        if constexpr (detail::HasMotion<Product>) {
            const int leader = laneOwner(index);
            const auto shape = laneShape(leader);
            if (shape == hba::dsp::LaneWaveform::drift)
                return false;
            value = shape == hba::dsp::LaneWaveform::custom
                        ? hba::dsp::evaluate(self().modCurve(leader), phase)
                        : static_cast<float>(hba::dsp::laneWaveform(shape, phase, leader));
            return true;
        } else {
            return Model::stockValue(index, phase, value);
        }
    }
    hba::dsp::Curve stockCurve(int index) const override {
        if constexpr (detail::HasMotion<Product>) {
            const int leader = laneOwner(index);
            using hba::dsp::LaneWaveform;
            using hba::dsp::Segment;
            switch (const auto shape = laneShape(leader)) {
            case LaneWaveform::adsr: // the shared ADSR cycle: up in a tenth, down to 0.6 by 0.3, held, released to 0
                return hba::dsp::curves::make(
                    {{0.0f, 0.0f}, {0.1f, 1.0f}, {0.3f, 0.6f}, {0.7f, 0.6f}, {0.9999f, 0.0f, 0.0f, Segment::line}});
            case LaneWaveform::drift:
            case LaneWaveform::custom:
                return self().modCurve(leader);
            default:
                return hba::ui::edit::startingCurve(shape, leader);
            }
        } else {
            return Model::stockCurve(index);
        }
    }
    // A shape made for a length sets the modulator to it, joining the edit already begun: the nearest length and feel
    // that make it exactly. A follower's length is its leader's over its ratio: not its to set.
    bool setCurveQuarters(int index, double quarters) override {
        if constexpr (detail::HasMotion<Product>) {
            if (index < 0 || index >= kLaneTotal || laneOwner(index) != index)
                return false;
            return setRateAndFeel(quarters, Product::Motion::rates, static_cast<int>(modParam(index, LaneField::rate)),
                                  static_cast<int>(modParam(index, LaneField::feel)));
        } else {
            return Model::setCurveQuarters(index, quarters);
        }
    }

    // Changes with the values the routes play at rest, so a control or a picture redraws when a macro or a route moves
    // what it shows.
    float wiredKey() const override {
        if constexpr (kRests)
            return static_cast<float>(restHash() % 1000003ull);
        else
            return Model::wiredKey();
    }

    // Every parameter as set, and the matrix's routes as the engine plays them.
    Params setValues() const {
        Params p = blankParams();
        for (int i = 0; i < kParamTotal; ++i)
            p.values[static_cast<std::size_t>(i)] = get(static_cast<ParamId>(i));
        return p;
    }
    ModRoutes routesNow() const {
        ModRoutes routes{};
        for (std::size_t slot = 0; slot < routes.size(); ++slot)
            routes[slot] = routeNow(static_cast<int>(slot));
        return routes;
    }
    ModRoute routeNow(int slot) const {
        ModRoute r = modRoute(slot);
        r.amount = this->playedDepth(hba::core::depthTarget(slot, r), r.amount);
        return r;
    }

    // Every parameter as the engine plays it: while something sounds, what it reports; at rest, restParams() (or the
    // values as set). Every picture draws from these.
    Params playedParams() const {
        if (sounding()) {
            Params p = blankParams();
            for (int i = 0; i < kParamTotal; ++i)
                p.values[static_cast<std::size_t>(i)] = self().reportedPlayed(static_cast<ParamId>(i));
            return p;
        }
        return restOrSet();
    }

    // At rest: the values the routes play with nothing coming in (Kit::rest, from sourcesAtRest). Where a handle's
    // ring sits, and what it stores through. Worked out again when a value, a route or a source at rest changes, or
    // after invalidateRest().
    const Params& restParams() const
        requires kRests
    {
        const Params set = setValues();
        const ModRoutes routes = routesNow();
        const ModSourceValues sources = self().sourcesAtRest(set);
        if (rest_.valid && set.values == rest_.set.values && routes == rest_.routes && sources == rest_.sources)
            return rest_.played;
        rest_.set = set;
        rest_.routes = routes;
        rest_.sources = sources;
        rest_.played = Product::rest(set, routes, sources);
        hba::core::Fnv1a h;
        for (float v : rest_.played.values)
            h.add(v);
        rest_.hash = h.value();
        rest_.valid = true;
        return rest_.played;
    }

    // The value to store for `id` so that it plays `target` at rest, through the routes: the nearest it can reach when
    // the target is out of reach, and the value as it is when nothing stored there plays.
    float throughRoutes(ParamId id, double target) const
        requires kRests
    {
        const ParamInfo& p = param(static_cast<int>(id));
        Params set = setValues();
        const ModRoutes routes = routesNow();
        const ModSourceValues sources = self().sourcesAtRest(set);
        const auto at = [&](double v) {
            set[id] = static_cast<float>(v);
            return static_cast<double>(Product::rest(set, routes, sources)[id]);
        };
        // A wrapping value turns by what the routes add, around the circle: store the target less that turn.
        if (const auto dest = Matrix::destFor(id); dest && Matrix::destInfo(*dest).scale == hba::core::ModScale::wrap) {
            const double span = static_cast<double>(p.max - p.min);
            const double turn = at(static_cast<double>(p.min)) - static_cast<double>(p.min);
            const double stored = std::fmod(std::fmod(target - turn - static_cast<double>(p.min), span) + span, span);
            return static_cast<float>(static_cast<double>(p.min) + stored);
        }
        return hba::kit::throughRoutes(p, target, at).value_or(get(id));
    }

  protected:
    // A new frame: what the routes play at rest is worked out again when next asked.
    void invalidateRest() const
        requires kRests
    {
        rest_.valid = false;
    }
    // A hash of the values the routes play at rest.
    std::uint64_t restHash() const
        requires kRests
    {
        (void)restParams();
        return rest_.hash;
    }

  private:
    template <typename P> struct FieldOf {
        using type = void;
    };
    template <typename P>
        requires detail::HasMotion<P>
    struct FieldOf<P> {
        using type = typename P::Motion::Field;
    };
    using LaneField = typename FieldOf<Product>::type;

    static constexpr int laneTotal() {
        if constexpr (detail::HasMotion<Product>)
            return Product::Motion::count;
        else
            return 0;
    }
    static constexpr int kLaneTotal = laneTotal();

    static constexpr bool carriesVia() {
        if constexpr (requires { Product::via; })
            return Product::via;
        else
            return false;
    }
    static constexpr bool kCarriesVia = carriesVia();

    static ParamId tableId(int id) noexcept { return static_cast<ParamId>(std::clamp(id, 0, kParamTotal - 1)); }
    static const auto& tableSpec(int id) noexcept {
        return ProductTables::params[static_cast<std::size_t>(tableId(id))];
    }

    static const std::array<ParamInfo, static_cast<std::size_t>(kParamTotal)>& paramTable() {
        static const auto table = [] {
            std::array<ParamInfo, static_cast<std::size_t>(kParamTotal)> t{};
            for (std::size_t i = 0; i < t.size(); ++i) {
                const auto& s = ProductTables::params[i];
                using SpecKind = decltype(s.kind);
                auto& p = t[i];
                p.key = s.key;
                p.name = s.name;
                p.kind = s.kind == SpecKind::toggle   ? Kind::toggle
                         : s.kind == SpecKind::choice ? Kind::choice
                                                      : Kind::continuous;
                p.min = s.min;
                p.max = s.max;
                p.def = s.def;
                p.skew = s.skew;
                if constexpr (requires { Product::unit(s.unit); })
                    p.unit = Product::unit(s.unit);
                else
                    p.unit = hba::core::unitSymbol(s.unit);
                p.choices = s.choices;
                p.description = hba::core::describe(Product::help, s.key);
                if constexpr (requires { s.mutate; })
                    p.mutate = s.mutate;
            }
            if constexpr (requires { Product::engrave(std::declval<const Engrave<ParamId>&>()); })
                Product::engrave(Engrave<ParamId>(t));
            return t;
        }();
        return table;
    }

    const Self& self() const { return static_cast<const Self&>(*this); }
    // The kit reads the played values through const functions; reading them changes nothing.
    Self& mutableSelf() const { return const_cast<Self&>(static_cast<const Self&>(*this)); }

    // The modulator whose shape a modulator plays: itself, or the leader it follows, as the engine resolves it.
    int laneOwner(int index) const {
        if constexpr (requires { LaneField::follow; }) {
            std::array<hba::dsp::LaneConfig, static_cast<std::size_t>(kLaneTotal)> lanes{};
            for (int m = 0; m < kLaneTotal; ++m)
                lanes[static_cast<std::size_t>(m)].follow =
                    static_cast<int>(std::lround(get(modParam(m, LaneField::follow))));
            return hba::dsp::resolveLaneSource(lanes, index);
        } else {
            return std::clamp(index, 0, kLaneTotal - 1);
        }
    }
    // The modulator whose running (not its level) `id` sets, or -1.
    static int laneRunBy(ParamId id) {
        for (int m = 0; m < kLaneTotal; ++m) {
            const auto is = [id, m](LaneField field) { return id == modParam(m, field); };
            if constexpr (requires { LaneField::speed; })
                if (is(LaneField::speed))
                    return m;
            if constexpr (requires { LaneField::swing; })
                if (is(LaneField::swing))
                    return m;
            if constexpr (requires { LaneField::phase; })
                if (is(LaneField::phase))
                    return m;
            if constexpr (requires { LaneField::hz; })
                if (is(LaneField::hz))
                    return m;
        }
        return -1;
    }
    // Whether a modulator, or one that shares its clock by following, can send anything through the routes now.
    bool laneHeard(int lane) const {
        const int owner = laneOwner(lane);
        for (int m = 0; m < kLaneTotal; ++m)
            if (laneOwner(m) == owner && laneSends(m))
                return true;
        return false;
    }
    bool laneSends(int lane) const {
        if constexpr (requires { LaneField::on; })
            if (get(modParam(lane, LaneField::on)) < 0.5f)
                return false;
        if constexpr (requires { Product::Motion::scale; })
            if (!canLeaveZero(Product::Motion::scale))
                return false;
        if (!canLeaveZero(modParam(lane, LaneField::depth)))
            return false;
        const int source = static_cast<int>(Product::Motion::source(lane));
        for (int slot = 0; slot < routeSlots(); ++slot)
            if (const Route r = route(slot); r.via == source || (r.source == source && r.amount != 0.0f))
                return true;
        return false;
    }
    // Whether `id` is above or below zero now, or something other than a macro at rest could move it there.
    bool canLeaveZero(ParamId id) const {
        if (get(id) != 0.0f || mutableSelf().played(static_cast<int>(id)) != 0.0f)
            return true;
        for (int slot = 0; slot < routeSlots(); ++slot) {
            const Route r = route(slot);
            if (r.source == kNoSource || r.dest != static_cast<int>(id) || r.amount == 0.0f)
                continue;
            const int k = r.source - macroSource(0);
            if (k < 0 || k >= macroCount() || get(macroParam(k)) != 0.0f)
                return true;
        }
        return false;
    }
    hba::dsp::LaneWaveform laneShape(int lane) const {
        return static_cast<hba::dsp::LaneWaveform>(
            std::clamp(static_cast<int>(std::lround(get(modParam(lane, LaneField::shape)))), 0,
                       static_cast<int>(hba::dsp::LaneWaveform::adsr)));
    }

    static Params blankParams() {
        if constexpr (requires { Params::defaults(); })
            return Params::defaults();
        else
            return Params{};
    }

    Params restOrSet() const {
        if constexpr (kRests)
            return restParams();
        else
            return setValues();
    }
    struct Rest {
        Params set{};
        ModRoutes routes{};
        ModSourceValues sources{};
        Params played{};
        std::uint64_t hash = 0;
        bool valid = false;
    };
    mutable Rest rest_{};
};

} // namespace hba::kit
