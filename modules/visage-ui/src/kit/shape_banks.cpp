// SPDX-License-Identifier: GPL-3.0-or-later
// The factory shapes, in banks. Every shape is a plain hba::dsp::Curve over one cycle; a shape made for a
// length longer than a bar (a four-bar riser, a two-bar rhythm) carries it, and playing it sets the
// modulator's length. Values run -1..1: what a route at full depth moves its destination by, either way.
#include <hba/kit/motion.h>

#include <hba/dsp/curve.h>
#include <hba/dsp/curve_ops.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace hba::kit {

namespace {

using hba::dsp::Curve;
using hba::dsp::CurvePoint;
using hba::dsp::Segment;
namespace ops = hba::dsp::curve_ops;

constexpr auto L = Segment::line;
constexpr auto S = Segment::smooth;
constexpr auto H = Segment::hold;

Curve make(std::initializer_list<CurvePoint> points) {
    Curve c{};
    for (const auto& p : points)
        hba::dsp::addPoint(c, p);
    return c;
}

// A gate pattern: one character a step ('x' open, '.' closed, '-' carries the step before on), each open
// step open for `gate` of its step.
Curve gates(std::string_view pattern, float gate = 0.75f) {
    Curve c{};
    const auto n = static_cast<float>(pattern.size());
    for (std::size_t i = 0; i < pattern.size(); ++i) {
        if (pattern[i] != 'x')
            continue;
        std::size_t len = 1;
        while (i + len < pattern.size() && pattern[i + len] == '-')
            ++len;
        const float x = static_cast<float>(i) / n;
        hba::dsp::addPoint(c, {x, 1.0f, 0.0f, H});
        const float open = (static_cast<float>(len) - 1.0f + gate) / n;
        if (x + open < 0.9999f)
            hba::dsp::addPoint(c, {x + open, -1.0f, 0.0f, H});
    }
    if (c.count == 0)
        hba::dsp::addPoint(c, {0.0f, -1.0f, 0.0f, H});
    return c;
}

// A level for each step, held (or glided, or bent toward the next).
Curve steps(std::initializer_list<float> levels, Segment segment = H, float tension = 0.0f) {
    Curve c{};
    const auto n = static_cast<float>(levels.size());
    int i = 0;
    for (float v : levels)
        hba::dsp::addPoint(c, {static_cast<float>(i++) / n, v, tension, segment});
    return c;
}

// `count` repeats of a rise from `low` to 1 bent by `tension`, each falling straight back (a pump or a duck).
Curve pumps(int count, float low, float tension, float rise = 0.85f, float hold = 0.0f) {
    Curve c{};
    const float span = 1.0f / static_cast<float>(count);
    for (int k = 0; k < count; ++k) {
        const float x = static_cast<float>(k) * span;
        hba::dsp::addPoint(c, {x, low, tension, L});
        hba::dsp::addPoint(c, {x + span * rise, 1.0f, 0.0f, hold > 0.0f ? H : L});
    }
    return c;
}

// `count` smooth swings from -1 up to `peak` and back, in one cycle.
Curve wobs(int count, float peak = 1.0f, float floor = -1.0f) {
    Curve c{};
    const float span = 1.0f / static_cast<float>(count);
    for (int k = 0; k < count; ++k) {
        hba::dsp::addPoint(c, {static_cast<float>(k) * span, floor, 0.0f, S});
        hba::dsp::addPoint(c, {(static_cast<float>(k) + 0.5f) * span, peak, 0.0f, S});
    }
    return c;
}

// Smooth swings whose length changes across the cycle: `lengths` in shares of the cycle (they are scaled
// to fill it), each a full swing down-up-down.
Curve swings(std::initializer_list<float> lengths, float peak = 1.0f) {
    float total = 0.0f;
    for (float l : lengths)
        total += l;
    Curve c{};
    float x = 0.0f;
    for (float l : lengths) {
        const float w = l / total;
        hba::dsp::addPoint(c, {x, -1.0f, 0.0f, S});
        hba::dsp::addPoint(c, {x + 0.5f * w, peak, 0.0f, S});
        x += w;
    }
    return c;
}

// A bounce: each rebound `decay` as high and `shrink` as long as the one before, falling to -1 between.
Curve bounce(int count, float decay, float shrink) {
    Curve c{};
    float total = 0.0f, w = 1.0f;
    for (int k = 0; k < count; ++k) {
        total += w;
        w *= shrink;
    }
    float x = 0.0f, h = 1.0f;
    w = 1.0f / total;
    for (int k = 0; k < count; ++k) {
        hba::dsp::addPoint(c, {x, -1.0f, -0.6f, L});
        hba::dsp::addPoint(c, {x + 0.5f * w, -1.0f + 2.0f * h, 0.6f, L});
        x += w;
        w *= shrink;
        h *= decay;
    }
    hba::dsp::addPoint(c, {std::min(x, 0.98f), -1.0f, 0.0f, H});
    return c;
}

// Repeats chopped from a run: `count` gates of `share` of the cycle each, then held closed.
Curve roll(int count, float share, float gate = 0.5f) {
    Curve c{};
    const float span = share / static_cast<float>(count);
    for (int k = 0; k < count; ++k) {
        const float x = static_cast<float>(k) * span;
        hba::dsp::addPoint(c, {x, 1.0f, 0.0f, H});
        hba::dsp::addPoint(c, {x + span * gate, -1.0f, 0.0f, H});
    }
    return c;
}

Shape shape(std::string name, Curve curve, double quarters = 0.0) { return Shape{std::move(name), curve, quarters}; }

std::vector<ShapeBank> buildBanks() {
    std::vector<ShapeBank> banks;

    { // The waves every modulator starts from, and their bent cousins.
        ShapeBank b{"Basics", {}};
        b.shapes.push_back(shape("Sine", make({{0.25f, 1.0f, 0.0f, S}, {0.75f, -1.0f, 0.0f, S}})));
        b.shapes.push_back(shape("Triangle", make({{0.0f, 0.0f}, {0.25f, 1.0f}, {0.75f, -1.0f}})));
        b.shapes.push_back(shape("Ramp Up", make({{0.0f, -1.0f}, {0.9999f, 1.0f}})));
        b.shapes.push_back(shape("Ramp Down", make({{0.0f, 1.0f}, {0.9999f, -1.0f}})));
        b.shapes.push_back(shape("Square", make({{0.0f, 1.0f, 0.0f, H}, {0.5f, -1.0f, 0.0f, H}})));
        b.shapes.push_back(shape("Pulse 25", make({{0.0f, 1.0f, 0.0f, H}, {0.25f, -1.0f, 0.0f, H}})));
        b.shapes.push_back(shape("Pulse 12", make({{0.0f, 1.0f, 0.0f, H}, {0.125f, -1.0f, 0.0f, H}})));
        b.shapes.push_back(shape("Exp Rise", make({{0.0f, -1.0f, 0.65f, L}, {0.9999f, 1.0f}})));
        b.shapes.push_back(shape("Exp Fall", make({{0.0f, 1.0f, -0.65f, L}, {0.9999f, -1.0f}})));
        b.shapes.push_back(shape("Log Rise", make({{0.0f, -1.0f, -0.65f, L}, {0.9999f, 1.0f}})));
        b.shapes.push_back(shape("Hump", make({{0.0f, -1.0f, 0.0f, S}, {0.5f, 1.0f, 0.0f, S}})));
        b.shapes.push_back(shape("Bumps", make({{0.0f, -1.0f, -0.55f, L},
                                                {0.25f, 1.0f, 0.55f, L},
                                                {0.5f, -1.0f, -0.55f, L},
                                                {0.75f, 1.0f, 0.55f, L}})));
        b.shapes.push_back(shape("Trapezoid", make({{0.0f, -1.0f}, {0.2f, 1.0f}, {0.5f, 1.0f}, {0.7f, -1.0f}})));
        b.shapes.push_back(shape("Shark Fin", make({{0.0f, -1.0f, -0.7f, L}, {0.5f, 1.0f, 0.6f, L}})));
        banks.push_back(std::move(b));
    }
    { // Sidechain moves: down on the beat, back up after it.
        ShapeBank b{"Pumps", {}};
        b.shapes.push_back(shape("Pump", make({{0.0f, -0.85f, -0.45f, L},
                                               {0.22f, 1.0f, 0.35f, L},
                                               {0.58f, -0.15f, -0.35f, L},
                                               {0.78f, 0.72f, 0.45f, L}})));
        b.shapes.push_back(shape("Duck", pumps(4, -1.0f, -0.75f, 0.8f, 1.0f)));
        b.shapes.push_back(shape("Half Duck", pumps(2, -1.0f, -0.6f, 0.84f, 1.0f)));
        b.shapes.push_back(shape("Hard Duck", pumps(4, -1.0f, -0.9f, 0.45f, 1.0f)));
        b.shapes.push_back(shape("Soft Pump", pumps(4, -0.55f, -0.35f, 0.95f)));
        b.shapes.push_back(shape("Long Pump", pumps(1, -1.0f, -0.7f, 0.92f, 1.0f)));
        b.shapes.push_back(shape("Eighth Duck", pumps(8, -1.0f, -0.7f, 0.8f, 1.0f)));
        b.shapes.push_back(shape("Offbeat Pump", make({{0.0f, 1.0f, 0.0f, L},
                                                       {0.125f, -1.0f, -0.6f, L},
                                                       {0.23f, 1.0f, 0.0f, L},
                                                       {0.375f, -1.0f, -0.6f, L},
                                                       {0.48f, 1.0f, 0.0f, L},
                                                       {0.625f, -1.0f, -0.6f, L},
                                                       {0.73f, 1.0f, 0.0f, L},
                                                       {0.875f, -1.0f, -0.6f, L},
                                                       {0.98f, 1.0f, 0.0f, L}})));
        b.shapes.push_back(shape("Breathe", make({{0.0f, -1.0f, -0.3f, S}, {0.6f, 1.0f, 0.0f, S}})));
        b.shapes.push_back(shape("Kick Pump", make({{0.0f, -1.0f, -0.8f, L},
                                                    {0.18f, 1.0f, 0.0f, H},
                                                    {0.5f, -1.0f, -0.8f, L},
                                                    {0.68f, 1.0f, 0.0f, H},
                                                    {0.75f, -0.6f, -0.6f, L},
                                                    {0.9f, 1.0f, 0.0f, H}})));
        banks.push_back(std::move(b));
    }
    { // Sixteen-step gates (and a twelve-step one in triplets).
        ShapeBank b{"Gates", {}};
        b.shapes.push_back(shape("Trance", gates("x.xx.xx.x.xx.xxx")));
        b.shapes.push_back(shape("Trance 2", gates("xx.xx.x.xx.xx.x.")));
        b.shapes.push_back(shape("Trance 3", gates("x.x.xxx.x.x.xx.x")));
        b.shapes.push_back(shape("Gate 1/8", gates("x.x.x.x.x.x.x.x.", 1.0f)));
        b.shapes.push_back(shape("Gate 1/16", gates("xxxxxxxxxxxxxxxx", 0.5f)));
        b.shapes.push_back(shape("Offbeats", gates("..x...x...x...x.", 1.5f)));
        b.shapes.push_back(shape("Dotted", gates("x--x--x--x--x--.", 0.8f)));
        b.shapes.push_back(shape("Triplets", gates("x.xx.xx.xx.x", 0.8f)));
        b.shapes.push_back(shape("Quarters", gates("x...x...x...x...", 2.5f)));
        b.shapes.push_back(shape("Chop", gates("xxx.xx.xxxx.x.xx", 0.6f)));
        b.shapes.push_back(shape("Stabs", gates("x..x..x...x..x..", 0.5f)));
        b.shapes.push_back(shape("Skip", gates("x.x...x.x.x...x.", 0.75f)));
        b.shapes.push_back(shape("Long Short", gates("x---x.x.x---x.x.", 0.9f)));
        banks.push_back(std::move(b));
    }
    { // Patterns longer than a bar: each sets the modulator to its length.
        ShapeBank b{"Rhythms", {}};
        b.shapes.push_back(shape("Two Bar Gate", gates("x.xx.x.xx.x.x.xxx.xx.x.xx.x.xx.x", 0.7f), 8.0));
        b.shapes.push_back(shape("Call Answer", gates("x.x.x.x.x--.....x.xx.xx.x--.....", 0.7f), 8.0));
        b.shapes.push_back(shape("Build", gates("x---x---x-x-x-x-x.x.x.x.xxxxxxxx", 0.7f), 8.0));
        b.shapes.push_back(shape("Bar Accent",
                                 make({{0.0f, 1.0f, -0.6f, L},
                                       {0.24f, -0.6f, 0.0f, H},
                                       {0.25f, 0.4f, -0.6f, L},
                                       {0.49f, -0.6f, 0.0f, H},
                                       {0.5f, 0.7f, -0.6f, L},
                                       {0.74f, -0.6f, 0.0f, H},
                                       {0.75f, 0.4f, -0.6f, L},
                                       {0.99f, -0.6f, 0.0f, H}}),
                                 16.0));
        b.shapes.push_back(shape("Fill", gates("x---x---x---x---x---x---x---x.xx", 0.8f), 8.0));
        b.shapes.push_back(shape("Half Time", gates("x-------....x---x-------........", 0.9f), 8.0));
        b.shapes.push_back(shape(
            "Two Bar Swell",
            make({{0.0f, -1.0f, 0.5f, L}, {0.47f, 1.0f, 0.0f, H}, {0.5f, -1.0f, 0.5f, L}, {0.97f, 1.0f, 0.0f, H}}),
            8.0));
        banks.push_back(std::move(b));
    }
    { // Wobs: a bass's filter going yoi, talking, speeding up.
        ShapeBank b{"Wobbles", {}};
        b.shapes.push_back(shape(
            "Wob",
            make({{0.0f, -1.0f, 0.0f, S}, {0.25f, 1.0f, 0.0f, S}, {0.5f, -1.0f, 0.0f, S}, {0.75f, 0.65f, 0.0f, S}})));
        b.shapes.push_back(shape("Wob 1/8", wobs(8)));
        b.shapes.push_back(shape("Wob 1/16", wobs(16)));
        b.shapes.push_back(shape("Triplet Wob", wobs(6)));
        b.shapes.push_back(shape(
            "Yoi",
            make({{0.0f, -1.0f, 0.8f, L}, {0.25f, 1.0f, -0.8f, L}, {0.5f, -1.0f, 0.8f, L}, {0.75f, 1.0f, -0.8f, L}})));
        b.shapes.push_back(shape("Talk", make({{0.0f, -1.0f, 0.0f, S},
                                               {0.08f, 0.8f, 0.0f, S},
                                               {0.25f, -0.6f, 0.0f, S},
                                               {0.33f, 1.0f, 0.0f, S},
                                               {0.5f, -1.0f, 0.0f, S},
                                               {0.58f, 0.4f, 0.0f, S},
                                               {0.66f, -0.3f, 0.0f, S},
                                               {0.75f, 1.0f, 0.0f, S},
                                               {0.9f, -0.8f, 0.0f, S}})));
        b.shapes.push_back(shape("Accelerate", swings({4.0f, 3.0f, 2.0f, 1.5f, 1.0f, 0.75f, 0.5f, 0.5f})));
        b.shapes.push_back(shape("Decelerate", swings({0.5f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f})));
        b.shapes.push_back(shape("Dub", swings({4.0f, 4.0f, 2.0f, 2.0f, 1.0f, 1.0f, 1.0f, 1.0f})));
        b.shapes.push_back(shape("Neuro", make({{0.0f, -1.0f, 0.7f, L},
                                                {0.12f, 1.0f, 0.0f, H},
                                                {0.19f, -0.4f, -0.7f, L},
                                                {0.25f, 0.6f, 0.0f, S},
                                                {0.375f, -1.0f, 0.0f, S},
                                                {0.5f, 1.0f, -0.8f, L},
                                                {0.625f, -1.0f, 0.0f, H},
                                                {0.6875f, 0.8f, 0.0f, H},
                                                {0.75f, -1.0f, 0.6f, L},
                                                {0.9375f, 1.0f, 0.0f, S}})));
        b.shapes.push_back(shape("Swing Wob", make({{0.0f, -1.0f, 0.0f, S},
                                                    {0.17f, 1.0f, 0.0f, S},
                                                    {0.25f, -1.0f, 0.0f, S},
                                                    {0.42f, 1.0f, 0.0f, S},
                                                    {0.5f, -1.0f, 0.0f, S},
                                                    {0.67f, 1.0f, 0.0f, S},
                                                    {0.75f, -1.0f, 0.0f, S},
                                                    {0.92f, 1.0f, 0.0f, S}})));
        b.shapes.push_back(shape("Growl", make({{0.0f, -1.0f, 0.0f, S},
                                                {0.0625f, 0.5f, 0.0f, S},
                                                {0.125f, -1.0f, 0.0f, S},
                                                {0.1875f, 0.5f, 0.0f, S},
                                                {0.25f, -1.0f, 0.0f, S},
                                                {0.5f, 1.0f, 0.0f, S},
                                                {0.75f, -0.2f, 0.0f, S},
                                                {0.875f, 0.9f, 0.0f, S}})));
        banks.push_back(std::move(b));
    }
    { // Builds, drops and long moves; the ones longer than a bar set the modulator's length.
        ShapeBank b{"Risers", {}};
        b.shapes.push_back(shape("Swell", make({{0.0f, -1.0f, 0.7f, L}, {0.85f, 1.0f, 0.0f, H}})));
        b.shapes.push_back(shape("Riser 2 Bars", make({{0.0f, -1.0f, 0.6f, L}, {0.9999f, 1.0f, 0.0f, H}}), 8.0));
        b.shapes.push_back(shape("Riser 4 Bars", make({{0.0f, -1.0f, 0.75f, L}, {0.9999f, 1.0f, 0.0f, H}}), 16.0));
        b.shapes.push_back(shape("Riser 8 Bars", make({{0.0f, -1.0f, 0.8f, L}, {0.9999f, 1.0f, 0.0f, H}}), 32.0));
        b.shapes.push_back(shape("Fall 2 Bars", make({{0.0f, 1.0f, -0.6f, L}, {0.9999f, -1.0f, 0.0f, H}}), 8.0));
        b.shapes.push_back(shape("Stairs Up", steps({-1.0f, -0.333f, 0.333f, 1.0f})));
        b.shapes.push_back(shape("Stairs Down", steps({1.0f, 0.333f, -0.333f, -1.0f})));
        b.shapes.push_back(shape("Build 4 Bars",
                                 steps({-1.0f, -0.75f, -0.5f, -0.25f, 0.0f, 0.25f, 0.5f, 0.625f, 0.75f, 0.8125f, 0.875f,
                                        0.9375f, 1.0f, 1.0f, 1.0f, 1.0f}),
                                 16.0));
        b.shapes.push_back(
            shape("Drop", make({{0.0f, -1.0f, 0.7f, L}, {0.75f, 1.0f, 0.0f, H}, {0.875f, -1.0f, 0.0f, H}})));
        b.shapes.push_back(
            shape("Lift", make({{0.0f, -1.0f, 0.0f, H}, {0.5f, -1.0f, -0.5f, L}, {0.9999f, 1.0f, 0.0f, H}})));
        b.shapes.push_back(shape("Tension 4 Bars",
                                 make({{0.0f, -1.0f, 0.0f, S},
                                       {0.25f, -0.4f, 0.0f, S},
                                       {0.375f, -0.8f, 0.0f, S},
                                       {0.5f, -0.1f, 0.0f, S},
                                       {0.5625f, -0.5f, 0.0f, S},
                                       {0.75f, 0.4f, 0.0f, S},
                                       {0.8125f, 0.1f, 0.0f, S},
                                       {0.9999f, 1.0f, 0.0f, H}}),
                                 16.0));
        banks.push_back(std::move(b));
    }
    { // Things dropped on a floor.
        ShapeBank b{"Bounces", {}};
        b.shapes.push_back(shape("Bounce", make({{0.0f, 1.0f, 0.0f, S},
                                                 {0.2f, -1.0f, 0.0f, S},
                                                 {0.36f, 0.5f, 0.0f, S},
                                                 {0.5f, -1.0f, 0.0f, S},
                                                 {0.62f, 0.15f, 0.0f, S},
                                                 {0.72f, -1.0f, 0.0f, S},
                                                 {0.8f, -0.35f, 0.0f, S},
                                                 {0.88f, -1.0f, 0.0f, H}})));
        b.shapes.push_back(shape("Ball", bounce(6, 0.6f, 0.7f)));
        b.shapes.push_back(shape("Elastic", bounce(5, 0.75f, 0.85f)));
        b.shapes.push_back(shape("Dead Ball", bounce(3, 0.35f, 0.55f)));
        b.shapes.push_back(shape("Ripple", make({{0.0f, 1.0f, 0.0f, S},
                                                 {0.1f, -0.8f, 0.0f, S},
                                                 {0.2f, 0.6f, 0.0f, S},
                                                 {0.3f, -0.45f, 0.0f, S},
                                                 {0.4f, 0.32f, 0.0f, S},
                                                 {0.5f, -0.22f, 0.0f, S},
                                                 {0.6f, 0.14f, 0.0f, S},
                                                 {0.7f, -0.08f, 0.0f, S},
                                                 {0.8f, 0.0f, 0.0f, H}})));
        b.shapes.push_back(shape("Spring", make({{0.0f, -1.0f, 0.0f, S},
                                                 {0.06f, 1.0f, 0.0f, S},
                                                 {0.14f, -0.5f, 0.0f, S},
                                                 {0.24f, 0.6f, 0.0f, S},
                                                 {0.36f, -0.1f, 0.0f, S},
                                                 {0.5f, 0.3f, 0.0f, S},
                                                 {0.7f, 0.15f, 0.0f, H}})));
        b.shapes.push_back(shape("Spikes", pumps(4, 1.0f, -0.85f, 0.4f, 1.0f)));
        banks.push_back(std::move(b));
    }
    { // Stutters, rolls and tears: repeats chopped faster than the beat.
        ShapeBank b{"Stutters", {}};
        {
            Curve stutter{}; // thirty-second chops through the first beat, then eighths
            for (int k = 0; k < 8; ++k)
                hba::dsp::addPoint(stutter, {static_cast<float>(k) / 32.0f, k % 2 == 0 ? 1.0f : -1.0f, 0.0f, H});
            for (int k = 0; k < 6; ++k)
                hba::dsp::addPoint(stutter,
                                   {0.25f + static_cast<float>(k) * 0.125f, k % 2 == 0 ? 1.0f : -1.0f, 0.0f, H});
            b.shapes.push_back(shape("Stutter", stutter));
        }
        b.shapes.push_back(shape("Tear", make({{0.0f, -1.0f, 0.0f, H},
                                               {0.0625f, 1.0f, 0.0f, H},
                                               {0.125f, -0.2f, 0.0f, S},
                                               {0.25f, 1.0f, -0.6f, L},
                                               {0.375f, -1.0f, 0.0f, H},
                                               {0.4375f, 0.6f, 0.0f, H},
                                               {0.5f, -1.0f, 0.0f, S},
                                               {0.75f, 1.0f, 0.7f, L},
                                               {0.875f, -0.5f, 0.0f, H},
                                               {0.9375f, 0.9f, 0.0f, H}})));
        b.shapes.push_back(shape("Roll 1/32", roll(32, 1.0f)));
        b.shapes.push_back(shape("Roll End", [] {
            Curve c = gates("x.x.x.x.x.x.....", 0.9f);
            Curve r = roll(16, 0.25f);
            for (int k = 0; k < r.count; ++k) {
                auto p = r.points[static_cast<std::size_t>(k)];
                p.x = 0.75f + p.x;
                hba::dsp::addPoint(c, p);
            }
            return c;
        }()));
        b.shapes.push_back(shape("Accel Roll", [] {
            Curve c{};
            float x = 0.0f, w = 0.125f;
            while (x < 0.98f && c.count < hba::dsp::kMaxCurvePoints - 2) {
                hba::dsp::addPoint(c, {x, 1.0f, 0.0f, H});
                hba::dsp::addPoint(c, {x + w * 0.5f, -1.0f, 0.0f, H});
                x += w;
                w = std::max(w * 0.82f, 1.0f / 64.0f);
            }
            return c;
        }()));
        b.shapes.push_back(shape("Glitch", steps({1.0f, -1.0f, 0.5f, 1.0f, -1.0f, -1.0f, 0.75f, -0.25f, 1.0f, -1.0f,
                                                  1.0f, 1.0f, -0.5f, 0.25f, -1.0f, 1.0f})));
        b.shapes.push_back(shape("Glitch 2", make({{0.0f, 1.0f, 0.0f, H},
                                                   {0.03125f, -1.0f, 0.0f, H},
                                                   {0.0625f, 1.0f, 0.0f, H},
                                                   {0.09375f, -1.0f, 0.0f, H},
                                                   {0.25f, 0.5f, 0.6f, L},
                                                   {0.375f, -1.0f, 0.0f, H},
                                                   {0.5f, 1.0f, 0.0f, H},
                                                   {0.5625f, -1.0f, 0.0f, H},
                                                   {0.625f, 1.0f, 0.0f, H},
                                                   {0.65625f, -1.0f, 0.0f, H},
                                                   {0.75f, 1.0f, -0.7f, L},
                                                   {0.9375f, -1.0f, 0.0f, H}})));
        b.shapes.push_back(shape("Chop Hold", gates("xxxxxxxx-------.", 0.5f)));
        b.shapes.push_back(shape("Repeat", gates("x.x.x.x.xxxxxxxx", 0.5f)));
        banks.push_back(std::move(b));
    }
    { // Hits spread as evenly as they go: the rhythms of the world's drums.
        ShapeBank b{"Euclidean", {}};
        const auto e = [](int hits, int steps_, int rotate = 0) {
            return std::string("E") + std::to_string(hits) + "\xc2\xb7" + std::to_string(steps_) +
                   (rotate != 0 ? std::string(" r") + std::to_string(rotate) : std::string());
        };
        for (const auto& [hits, steps_, rotate] : std::initializer_list<std::array<int, 3>>{{3, 8, 0},
                                                                                            {5, 8, 0},
                                                                                            {3, 8, 2},
                                                                                            {5, 16, 0},
                                                                                            {7, 16, 0},
                                                                                            {9, 16, 0},
                                                                                            {11, 16, 0},
                                                                                            {5, 12, 0},
                                                                                            {7, 12, 0},
                                                                                            {4, 9, 0},
                                                                                            {5, 16, 3},
                                                                                            {13, 32, 0}})
            b.shapes.push_back(
                shape(e(hits, steps_, rotate), ops::euclid(hits, steps_, rotate, 0.5f), steps_ == 32 ? 8.0 : 0.0));
        banks.push_back(std::move(b));
    }
    { // Random, but the same every time it is played.
        ShapeBank b{"Random", {}};
        b.shapes.push_back(shape("Random 8", ops::randomise(0x51u, 8, 0)));
        b.shapes.push_back(shape("Random 16", ops::randomise(0x7Bu, 16, 0)));
        b.shapes.push_back(shape("Glide 8", ops::randomise(0x2Du, 8, 1)));
        b.shapes.push_back(shape("Glide 16", ops::randomise(0x99u, 16, 1)));
        b.shapes.push_back(shape("Mixed", ops::randomise(0x1Fu, 16, 2)));
        b.shapes.push_back(shape("Mixed 2", ops::randomise(0x44u, 12, 2)));
        b.shapes.push_back(shape("Drift", ops::randomise(0xC3u, 4, 1)));
        b.shapes.push_back(shape("Long Random", ops::randomise(0xE7u, 32, 0), 8.0));
        banks.push_back(std::move(b));
    }
    return banks;
}

} // namespace

const std::vector<ShapeBank>& factoryBanks() {
    static const std::vector<ShapeBank> banks = buildBanks();
    return banks;
}

const std::vector<Shape>& factoryShapes() {
    static const std::vector<Shape> shapes = [] {
        std::vector<Shape> all;
        for (const auto& bank : factoryBanks())
            all.insert(all.end(), bank.shapes.begin(), bank.shapes.end());
        return all;
    }();
    return shapes;
}

std::string shapeKey(std::string_view bank, std::string_view name) {
    std::string key(bank);
    key += '/';
    key += name;
    return key;
}

} // namespace hba::kit
