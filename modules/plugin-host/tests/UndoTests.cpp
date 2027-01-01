// SPDX-License-Identifier: GPL-3.0-or-later
// Undo, Redo and A/B on each product's open editor (hba/host/parameter_gestures.h, hba/core/history.h), built by
// hba_product_tests against its plug-in and driven as a player edits. One edit is one step; two axes moved together
// are one step; two controls that move one parameter at once are one host gesture and one step; a burst of nudges is
// one step, even one that passes back through where it began; a press that moves
// nothing leaves Undo and Redo as they were; an edit the history leaves out records no step and removes none. Undo,
// Redo and A/B tell the host of the parameters they move, each inside its own gesture, and of no others. A route's
// depth that the host automates (hba/host/depth_automation.h) is one of them.
#include <hba/host/message_thread.h>
#include <hba/host/plugin_editor.h>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#include <cmath>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <thread>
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

TEST_CASE("Undo pressed while a control is held leaves the host one gesture and the drag its undo step", "[history]") {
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
    const auto dragOn = [&] { model.set(id, was + (away - was) * 0.5f); };

    // Cmd+Z with the mouse still down, or a second finger on Undo, Redo or A/B.
    HostEars ears(*s.processor);
    model.begin(id);
    float from = was; // the sound the rest of the drag starts from
    SECTION("Undo") {
        model.set(id, away);
        model.undo();
        CHECK(model.get(id) == was);
    }
    SECTION("Undo before the drag has moved anything") {
        model.undo();
        CHECK_FALSE(model.canRedo());
    }
    SECTION("Redo") { model.redo(); }
    SECTION("A/B") {
        model.set(id, away);
        model.toggleAB(); // B starts as A
        from = away;
    }
    dragOn();
    model.end(id);
    CHECK(ears.begun == 1);
    CHECK(ears.ended == 1);
    CHECK(ears.outsideGesture == 0);
    CHECK(ears.balanced());

    REQUIRE(model.canUndo());
    model.undo();
    CHECK(model.get(id) == from);
    CHECK_FALSE(model.canUndo());
}

TEST_CASE("Undo pressed while a route or a curve is dragged leaves the rest of the drag its undo step", "[history]") {
    Session s;
    auto& model = *s.model;
    if (model.routeSlots() < 1 || model.sourceCount() < 2 || model.destinations().empty())
        SKIP("the product has no matrix");
    const int slot = model.routeSlots() - 1;
    const auto drag = [&](float amount) {
        hba::kit::Route route;
        route.source = 1;
        route.dest = model.destinations().front();
        route.amount = amount;
        model.setRoute(slot, route);
    };
    model.beginMatrixEdit();
    drag(0.25f);
    model.endMatrixEdit();
    model.beginMatrixEdit();
    drag(0.5f);
    model.undo();
    CHECK(model.route(slot).amount == 0.25f);
    drag(0.75f);
    model.endMatrixEdit();
    model.undo();
    CHECK(model.route(slot).amount == 0.25f);
    CHECK(model.canUndo());

    if (model.curveCount() == 0)
        return;
    const auto was = model.curve(0);
    auto once = was, twice = was;
    once.points[0].y = was.points[0].y < 0.5f ? 0.75f : 0.25f;
    twice.points[0].y = 0.5f;
    model.beginCurveEdit();
    model.setCurve(0, once);
    model.undo();
    CHECK(model.curve(0) == was);
    model.setCurve(0, twice);
    model.endCurveEdit();
    REQUIRE(model.curve(0) != was);
    model.undo();
    CHECK(model.curve(0) == was);
}

TEST_CASE("A matrix or curve edit that never closes, or closes twice, leaves every other edit its own undo step",
          "[history]") {
    Session s;
    auto& model = *s.model;
    const auto ids = recordedParams(1);
    if (ids.empty() || model.routeSlots() < 1 || model.sourceCount() < 2 || model.destinations().empty())
        SKIP("the product has no matrix, or records no continuous parameter in its history");
    const int id = ids.front(), slot = model.routeSlots() - 1;
    const float was = model.get(id), away = farEnd(model.param(id), was);
    const auto drag = [&](float amount) {
        hba::kit::Route route;
        route.source = 1;
        route.dest = model.destinations().front();
        route.amount = amount;
        model.setRoute(slot, route);
    };
    SECTION("the release was lost") {
        model.beginMatrixEdit();
        drag(0.25f);
        model.beginMatrixEdit();
        drag(0.5f);
        model.endMatrixEdit();
        edit(model, id, away);
        model.undo();
        CHECK(model.get(id) == was);
        CHECK(model.route(slot).amount == 0.5f);
        REQUIRE(model.canUndo());
        if (model.curveCount() > 0) {
            const auto shape = model.curve(0);
            auto moved = shape;
            moved.points[0].y = shape.points[0].y < 0.5f ? 0.75f : 0.25f;
            model.beginCurveEdit();
            model.beginCurveEdit();
            model.setCurve(0, moved);
            model.endCurveEdit();
            edit(model, id, away);
            model.undo();
            CHECK(model.get(id) == was);
            CHECK(model.curve(0) != shape);
        }
    }
    SECTION("the release came twice, the second inside a drag of another control") {
        model.beginMatrixEdit();
        drag(0.25f);
        model.endMatrixEdit();
        model.begin(id);
        model.set(id, was + (away - was) * 0.5f);
        model.endMatrixEdit();
        model.endCurveEdit();
        model.set(id, away);
        model.end(id);
        model.undo();
        CHECK(model.get(id) == was); // one drag, one step
        CHECK(model.route(slot).amount == 0.25f);
    }
}

TEST_CASE("An edit begun while a flicked control still glides is a step of its own", "[history]") {
    const auto ids = recordedParams(2);
    if (ids.size() < 2)
        SKIP("the product records fewer than two continuous parameters in its history");
    Session s;
    auto& model = *s.model;
    const int flicked = ids[0], next = ids[1];
    INFO("flicked " << model.param(flicked).key << ", then edited " << model.param(next).key);
    const float was = model.get(flicked), nextWas = model.get(next);
    const float away = farEnd(model.param(flicked), was);

    HostEars ears(*s.processor);
    model.begin(flicked);
    model.set(flicked, was + (away - was) * 0.5f);
    model.glide(flicked); // the hand lets go, and the control moves on
    CHECK(model.gliding(flicked));
    model.set(flicked, away);
    CHECK(ears.ended == 0);
    SECTION("a drag") { edit(model, next, farEnd(model.param(next), nextWas)); }
    SECTION("a nudge") {
        model.beginNudge(next);
        model.set(next, farEnd(model.param(next), nextWas));
        model.end(next);
    }
    CHECK_FALSE(model.gliding(flicked)); // its control stops there
    CHECK(ears.begun == 2);
    CHECK(ears.balanced());

    REQUIRE(model.canUndo());
    model.undo();
    CHECK(model.get(next) == nextWas);
    CHECK(model.get(flicked) == away);
    REQUIRE(model.canUndo());
    model.undo();
    CHECK(model.get(flicked) == was);
    CHECK_FALSE(model.canUndo());
}

TEST_CASE("A control the history leaves out, held meanwhile, leaves another's edit its undo step", "[history]") {
    const auto left = unrecordedParam();
    const auto ids = recordedParams(1);
    if (!left || ids.empty())
        SKIP("the product's history records every parameter, or none");
    Session s;
    auto& model = *s.model;
    const int id = ids.front();
    INFO("held " << model.param(*left).key << ", edited " << model.param(id).key);
    const float was = model.get(id);
    model.begin(*left); // a finger holds a pad while another turns a knob
    edit(model, id, farEnd(model.param(id), was));
    CHECK(model.canUndo());
    edit(model, id, was + (farEnd(model.param(id), was) - was) * 0.5f);
    model.end(*left);
    REQUIRE(model.canUndo());
    model.undo();
    CHECK(model.get(id) == farEnd(model.param(id), was));
    REQUIRE(model.canUndo());
    model.undo();
    CHECK(model.get(id) == was);
}

TEST_CASE("A session starts with no undo step and no preset picked, both reset on the message thread", "[history]") {
    const auto ids = recordedParams(1);
    if (ids.empty())
        SKIP("the product records no continuous parameter in its history");
    Session s;
    auto& model = *s.model;
    juce::MemoryBlock session;
    s.processor->getStateInformation(session);
    const auto load = [&] { s.processor->setStateInformation(session.getData(), static_cast<int>(session.getSize())); };

    edit(model, ids.front(), farEnd(model.param(ids.front()), model.get(ids.front())));
    if (!model.presets().empty())
        model.loadPreset(0);
    REQUIRE(model.canUndo());
    SECTION("loaded on the message thread") { load(); }
    SECTION("loaded on a thread of the host's") {
        std::thread(load).join();
        INFO("The open editor reads the history on the message thread, so no other thread may clear it.");
        CHECK(model.canUndo());
        CHECK(hba::host::runMessageThreadUntil([&] { return !model.canUndo(); }));
    }
    CHECK_FALSE(model.canUndo());
    CHECK_FALSE(model.canRedo());
    CHECK_FALSE(model.isSlotB());
    CHECK(model.selectedPresetIndex() == -1);
}

TEST_CASE("A session loaded while a control is dragged leaves nothing of the old sound to undo", "[history]") {
    const auto ids = recordedParams(1);
    if (ids.empty())
        SKIP("the product records no continuous parameter in its history");
    Session s;
    auto& model = *s.model;
    const int id = ids.front();
    juce::MemoryBlock session;
    s.processor->getStateInformation(session);
    const float was = model.get(id);
    model.begin(id);
    model.set(id, farEnd(model.param(id), was));
    model.undo();
    s.processor->setStateInformation(session.getData(), static_cast<int>(session.getSize()));
    model.set(id, farEnd(model.param(id), was));
    model.end(id);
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

TEST_CASE("A preset during a drag leaves the rest of the drag its own undo step", "[history][preset-drag]") {
    const auto ids = recordedParams(1);
    Session s;
    auto& model = *s.model;
    if (ids.empty() || model.presets().size() < 2)
        SKIP("needs a recorded parameter and two presets");
    const int id = ids.front();
    const auto& info = model.param(id);
    model.loadPreset(0);
    const float start = model.get(id);
    model.begin(id);
    model.set(id, farEnd(info, start));
    const float before = model.get(id);
    SECTION("Load") { model.loadPreset(1); }
    SECTION("Step") { model.stepPreset(1); }
    const float loaded = model.get(id);
    const auto name = model.presetName();
    model.set(id, farEnd(info, loaded));
    model.end(id);
    const float finish = model.get(id);
    REQUIRE(finish != loaded);
    model.undo();
    CHECK(model.presetName() == name);
    CHECK(model.get(id) == loaded);
    model.undo();
    CHECK(model.get(id) == before);
    model.undo();
    CHECK(model.get(id) == start);
    model.redo();
    model.redo();
    CHECK(model.get(id) == loaded);
    model.redo();
    CHECK(model.get(id) == finish);
}
