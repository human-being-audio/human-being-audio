// SPDX-License-Identifier: GPL-3.0-or-later
// Undo, Redo and A/B on each product's open editor (hba/host/parameter_gestures.h, hba/core/history.h), built by
// hba_product_tests against its plug-in and driven as a player edits. One edit is one step; two axes moved together
// are one step; two controls that move one parameter at once are one host gesture and one step; a burst of nudges is
// one step, even one that passes back through where it began; a press that moves
// nothing leaves Undo and Redo as they were; an edit the history leaves out records no step and removes none. Undo,
// Redo and A/B tell the host of the parameters they move, each inside its own gesture, and of no others. A route's
// depth that the host automates (hba/host/depth_automation.h) is one of them.
#include <hba/host/plugin_editor.h>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#include <cmath>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

namespace {

struct Session {
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<juce::AudioProcessor> processor{createPluginFilter()};
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    hba::kit::Model* model = nullptr;

    Session() {
        REQUIRE(processor != nullptr);
        processor->prepareToPlay(48000.0, 512);
        editor.reset(processor->createEditorAndMakeActive());
        auto* host = dynamic_cast<hba::host::KitModelHost*>(editor.get());
        INFO("The editor is not an hba::host::StudioPluginEditor over a kit model, so these tests cannot reach the "
             "model it draws.");
        REQUIRE(host != nullptr);
        model = host->kitModel();
        REQUIRE(model != nullptr);
    }
};

// Every parameter's 0..1 value, as the host holds it.
std::vector<float> hostValues(juce::AudioProcessor& processor) {
    std::vector<float> values;
    for (const auto* p : processor.getParameters())
        values.push_back(p->getValue());
    return values;
}

std::set<int> moved(const std::vector<float>& from, const std::vector<float>& to) {
    std::set<int> indices;
    for (std::size_t i = 0; i < from.size(); ++i)
        if (std::abs(from[i] - to[i]) > 1.0e-6f)
            indices.insert(static_cast<int>(i));
    return indices;
}

// What the host hears: which parameters were set, whether each was set inside a gesture, and whether every gesture
// opened was closed once.
struct HostEars final : juce::AudioProcessorListener {
    explicit HostEars(juce::AudioProcessor& p) : processor(p) { processor.addListener(this); }
    ~HostEars() override { processor.removeListener(this); }
    HostEars(const HostEars&) = delete;
    HostEars& operator=(const HostEars&) = delete;

    void audioProcessorParameterChanged(juce::AudioProcessor*, int index, float) override {
        told.insert(index);
        if (open[index] <= 0)
            ++outsideGesture;
    }
    void audioProcessorParameterChangeGestureBegin(juce::AudioProcessor*, int index) override {
        ++begun;
        ++open[index];
    }
    void audioProcessorParameterChangeGestureEnd(juce::AudioProcessor*, int index) override {
        ++ended;
        if (--open[index] < 0)
            ++unbalanced;
    }
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override {}

    bool balanced() const {
        for (const auto& [index, depth] : open)
            if (depth != 0)
                return false;
        return unbalanced == 0;
    }

    juce::AudioProcessor& processor;
    std::set<int> told;
    std::map<int, int> open;
    int begun = 0, ended = 0, outsideGesture = 0, unbalanced = 0;
};

// Runs `step` and checks the host heard exactly the parameters it moved, each inside a gesture.
template <class Step> void hostHearsWhatMoves(juce::AudioProcessor& processor, Step step) {
    const auto before = hostValues(processor);
    HostEars ears(processor);
    step();
    CHECK(ears.told == moved(before, hostValues(processor)));
    CHECK(ears.outsideGesture == 0);
    CHECK(ears.balanced());
}

float farEnd(const hba::kit::ParamInfo& info, float value) {
    return std::abs(value - info.min) > std::abs(info.max - value) ? info.min : info.max;
}

void edit(hba::kit::Model& model, int id, float value) {
    model.begin(id);
    model.set(id, value);
    model.end(id);
}

// Continuous parameters the history records, found by editing them in a session of their own.
std::vector<int> recordedParams(std::size_t wanted) {
    Session probe;
    auto& model = *probe.model;
    std::vector<int> found;
    for (int id = 0; id < model.paramCount() && found.size() < wanted; ++id) {
        const auto& info = model.param(id);
        if (info.kind != hba::kit::Kind::continuous || !(info.max > info.min))
            continue;
        const bool before = model.canUndo();
        edit(model, id, farEnd(info, model.get(id)));
        if (model.canUndo() && !before)
            found.push_back(id);
        if (model.canUndo())
            model.undo();
    }
    return found;
}

std::optional<int> unrecordedParam() {
    Session probe;
    auto& model = *probe.model;
    for (int id = 0; id < model.paramCount(); ++id) {
        const auto& info = model.param(id);
        if (!(info.max > info.min))
            continue;
        const float was = model.get(id);
        edit(model, id, farEnd(info, was));
        if (model.canUndo()) {
            model.undo(); // recorded: undone, so the next parameter's edit is judged from an empty history
            continue;
        }
        if (model.get(id) != was)
            return id;
    }
    return std::nullopt;
}

} // namespace

TEST_CASE("One edit is one step, and Undo, Redo and A/B tell the host only of what they move", "[history]") {
    const auto ids = recordedParams(1);
    if (ids.empty())
        SKIP("the product records no continuous parameter in its history");
    const int id = ids.front();
    Session s;
    auto& model = *s.model;
    auto& processor = *s.processor;
    const auto& info = model.param(id);
    INFO("parameter " << info.key);

    const float was = model.get(id);
    REQUIRE_FALSE(model.canUndo());
    edit(model, id, farEnd(info, was));
    const float now = model.get(id);
    REQUIRE(now != was);
    REQUIRE(model.canUndo());

    hostHearsWhatMoves(processor, [&] { model.undo(); });
    CHECK(model.get(id) == was);
    CHECK_FALSE(model.canUndo());
    hostHearsWhatMoves(processor, [&] { model.redo(); });
    CHECK(model.get(id) == now);

    // B starts as A: the first switch moves nothing.
    hostHearsWhatMoves(processor, [&] { model.toggleAB(); });
    CHECK(model.isSlotB());
    edit(model, id, was);
    hostHearsWhatMoves(processor, [&] { model.toggleAB(); });
    CHECK(model.get(id) == now);
    hostHearsWhatMoves(processor, [&] { model.toggleAB(); });
    CHECK(model.get(id) == was);
}

TEST_CASE("Two axes moved together are one step", "[history]") {
    const auto ids = recordedParams(2);
    if (ids.size() < 2)
        SKIP("the product records fewer than two continuous parameters in its history");
    Session s;
    auto& model = *s.model;
    const int a = ids[0], b = ids[1];
    const float wasA = model.get(a), wasB = model.get(b);
    model.beginPair(a, b);
    model.set(a, farEnd(model.param(a), wasA));
    model.set(b, farEnd(model.param(b), wasB));
    model.endPair(a, b);
    REQUIRE(model.canUndo());
    model.undo();
    CHECK(model.get(a) == wasA);
    CHECK(model.get(b) == wasB);
    CHECK_FALSE(model.canUndo());
}

TEST_CASE("Two controls moving one parameter at once are one host gesture, open until both let go", "[history]") {
    const auto ids = recordedParams(1);
    if (ids.empty())
        SKIP("the product records no continuous parameter in its history");
    const int id = ids.front();
    Session s;
    auto& model = *s.model;
    const auto& info = model.param(id);
    INFO("parameter " << info.key);
    const float was = model.get(id);
    const float away = farEnd(info, was);

    // Two fingers on a touch screen, each on a control of the same parameter: a display and the tape beside it.
    HostEars ears(*s.processor);
    model.begin(id);
    model.set(id, away);
    model.begin(id);
    CHECK(ears.begun == 1);
    model.end(id);
    CHECK(ears.ended == 0);
    model.set(id, was + (away - was) * 0.5f);
    model.end(id);
    CHECK(ears.begun == 1);
    CHECK(ears.ended == 1);
    CHECK(ears.outsideGesture == 0);
    CHECK(ears.balanced());

    REQUIRE(model.canUndo());
    model.undo();
    CHECK(model.get(id) == was);
    CHECK_FALSE(model.canUndo());
}

TEST_CASE("Closing the editor mid-drag releases each held host parameter once", "[history]") {
    const auto ids = recordedParams(2);
    if (ids.size() < 2)
        SKIP("the product records fewer than two continuous parameters in its history");
    Session s;
    HostEars ears(*s.processor);
    s.model->beginPair(ids[0], ids[1]);
    s.model->begin(ids[0]);
    s.model->set(ids[1], farEnd(s.model->param(ids[1]), s.model->get(ids[1])));
    REQUIRE(ears.begun == 2);
    REQUIRE(ears.ended == 0);
    s.editor.reset();
    CHECK(ears.ended == 2);
    CHECK(ears.outsideGesture == 0);
    CHECK(ears.balanced());
}

TEST_CASE("A burst of nudges is one step, even one that passes back through where it began", "[history]") {
    const auto ids = recordedParams(1);
    if (ids.empty())
        SKIP("the product records no continuous parameter in its history");
    const int id = ids.front();
    Session s;
    auto& model = *s.model;
    const auto& info = model.param(id);
    INFO("parameter " << info.key);
    const float was = model.get(id);
    const float away = farEnd(info, was);
    const auto nudge = [&](float to) {
        model.beginNudge(id);
        model.set(id, to);
        model.end(id);
    };
    nudge(away);
    nudge(was);
    CHECK_FALSE(model.canUndo()); // back where it began, so no step
    nudge(away);
    REQUIRE(model.canUndo());
    model.undo();
    CHECK(model.get(id) == was);
    CHECK_FALSE(model.canUndo());
}

TEST_CASE("A press that moves nothing leaves Undo and Redo as they were", "[history]") {
    const auto ids = recordedParams(1);
    if (ids.empty())
        SKIP("the product records no continuous parameter in its history");
    const int id = ids.front();
    Session s;
    auto& model = *s.model;
    INFO("parameter " << model.param(id).key);
    const float was = model.get(id);
    edit(model, id, farEnd(model.param(id), was));
    const float now = model.get(id);
    model.undo();
    REQUIRE(model.canRedo());

    model.begin(id);
    model.end(id);
    model.beginNudge(id);
    model.set(id, was);
    model.end(id);
    CHECK_FALSE(model.canUndo());
    REQUIRE(model.canRedo());
    model.redo();
    CHECK(model.get(id) == now);
}

TEST_CASE("An edit the history leaves out records no step and removes none", "[history]") {
    const auto left = unrecordedParam();
    const auto ids = recordedParams(1);
    if (!left || ids.empty())
        SKIP("the product's history records every parameter, or none");
    Session s;
    auto& model = *s.model;
    const int kept = ids.front();
    const float keptWas = model.get(kept);
    edit(model, kept, farEnd(model.param(kept), keptWas));
    const float leftWas = model.get(*left);
    edit(model, *left, farEnd(model.param(*left), leftWas));
    const float leftNow = model.get(*left);
    REQUIRE(model.canUndo());
    model.undo();
    CHECK(model.get(kept) == keptWas);
    CHECK(model.get(*left) == leftNow);
    CHECK_FALSE(model.canUndo());
}

TEST_CASE("The depth of a route the host automates is undone, redone and compared as any other", "[history][depth]") {
    Session s;
    auto& model = *s.model;
    auto* controls = model.depthControls();
    const auto destinations = model.destinations();
    if (controls == nullptr || model.routeSlots() < 1 || model.sourceCount() < 2 || destinations.empty())
        SKIP("the product has no matrix");
    const int slot = model.routeSlots() - 1;
    const auto depth = [&] { return model.route(slot).amount; };
    const auto drag = [&](std::initializer_list<float> through) {
        model.beginMatrixEdit();
        for (const float amount : through) {
            auto route = model.route(slot);
            route.amount = amount;
            model.setRoute(slot, route);
        }
        model.endMatrixEdit();
    };
    hba::kit::Route route;
    route.source = 1;
    route.dest = destinations.front();
    route.amount = 0.25f;
    model.beginMatrixEdit();
    model.setRoute(slot, route);
    model.endMatrixEdit();
    drag({0.5f});
    REQUIRE(depth() == 0.5f);
    controls->assign(0, model.depthKey(slot), "Route", depth());
    REQUIRE(model.hostHoldsDepth(slot));

    INFO("Hold `hba::host::DepthAutomation::Held depths;` in the HistorySnapshot, and fill and restore it as "
         "hba/host/studio_plugin_model.h does");
    hostHearsWhatMoves(*s.processor, [&] { drag({0.0f, -0.75f}); });
    REQUIRE(depth() == -0.75f);
    hostHearsWhatMoves(*s.processor, [&] { model.undo(); });
    CHECK(depth() == 0.5f);
    REQUIRE(model.canRedo());

    drag({1.0f, 0.5f}); // back where it began: no step, and Redo is kept
    REQUIRE(model.canRedo());
    hostHearsWhatMoves(*s.processor, [&] { model.redo(); });
    CHECK(depth() == -0.75f);

    // Before the host held it, the route played the patch's own depth.
    model.undo();
    hostHearsWhatMoves(*s.processor, [&] { model.undo(); });
    CHECK(depth() == 0.25f);
    model.redo();
    CHECK(depth() == 0.5f);
    model.redo();
    CHECK(depth() == -0.75f);

    model.toggleAB();
    drag({1.0f});
    model.toggleAB();
    CHECK(depth() == -0.75f);
    model.toggleAB();
    CHECK(depth() == 1.0f);

    // An edit of something else leaves the depth to the host, and a free slot is nobody's.
    controls->assign(0, 0, {}, 0.0f);
    REQUIRE_FALSE(model.hostHoldsDepth(slot));
    const auto held = hostValues(*s.processor);
    drag({-0.5f});
    model.undo();
    CHECK(hostValues(*s.processor) == held);
}

TEST_CASE("Returning a Motion point to its starting position preserves Redo", "[history]") {
    Session session;
    auto& model = *session.model;
    if (model.curveCount() == 0)
        SKIP("This product has no Motion curves");
    hba::dsp::Curve base{};
    base.count = 3;
    base.points[0] = {.x = 0, .y = 0};
    base.points[1] = {.x = .5f, .y = .25f};
    base.points[2] = {.x = .75f, .y = .75f};
    model.beginCurveEdit();
    model.playCurve(0);
    model.setCurve(0, base);
    model.endCurveEdit();
    REQUIRE(model.curvePlayed(0));
    REQUIRE(model.curve(0) == base);
    auto changed = base;
    changed.points[1].y = .5f;
    model.setCurveSingleStep(0, changed);
    REQUIRE(model.curve(0) == changed);
    model.undo();
    REQUIRE(model.curve(0) == base);
    REQUIRE(model.canRedo());
    model.beginCurveEdit();
    model.playCurve(0);
    model.setCurve(0, changed);
    model.setCurve(0, base);
    model.endCurveEdit();
    CHECK(model.curve(0) == base);
    REQUIRE(model.canRedo());
    model.redo();
    CHECK(model.curve(0) == changed);
    model.undo();
    CHECK(model.curve(0) == base);
}
