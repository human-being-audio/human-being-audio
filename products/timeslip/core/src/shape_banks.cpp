// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tl/shape_banks.h"

#include "tl/timeslip_math.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <initializer_list>

namespace tl {
namespace {
using hba::dsp::addPoint;
using hba::dsp::Curve;
using hba::dsp::Segment;

struct Shape {
    std::string_view name;
    Curve curve;
};

struct Bank {
    std::string_view name;
    std::array<Shape, kShapesPerBank> shapes;
};

using Shelf = std::array<Bank, kShapeBanks>;

Bank originals(std::string_view name, bool gate, int start) {
    static_assert(kTimeMoveCount == 2 * kShapesPerBank && kGateMoveCount == kShapesPerBank);
    Bank bank{name, {}};
    for (std::size_t i = 0; i < bank.shapes.size(); ++i) {
        const auto j = static_cast<std::size_t>(start) + i;
        bank.shapes[i] = gate ? Shape{kGateMoveNames[j], makeGateMove(static_cast<GateMove>(j))}
                              : Shape{kTimeMoveNames[j], makeTimeMove(static_cast<TimeMove>(j))};
    }
    return bank;
}

// One step is a sixteenth of the cycle unless the phrase uses its own division.
struct Cue {
    float step;
    float lag = 0;
    float speed = 1;
};

void readHead(Curve& curve, float start, float end, float lag, float speed) {
    if (speed == 1.0f) {
        addPoint(curve, {start, 1 - 2 * lag, 0, Segment::hold});
        return;
    }
    // A fast head must start far enough back to catch the input without passing it.
    const float delay = std::max(lag, (speed - 1) * (end - start));
    const float last = end - 0.0002f;
    addPoint(curve, {start, 1 - 2 * delay});
    addPoint(curve, {last, 1 - 2 * (delay + (1 - speed) * (last - start)), 0, Segment::hold});
}

Curve cut(std::initializer_list<Cue> cues, float division = 16) {
    Curve curve;
    for (auto p = cues.begin(); p != cues.end(); ++p) {
        const float end = p + 1 == cues.end() ? 1 : (p + 1)->step / division;
        readHead(curve, p->step / division, end, p->lag / division, p->speed);
    }
    return curve;
}

struct Note {
    float step;
    int semitones;
};

Curve tune(std::initializer_list<Note> notes) {
    Curve curve;
    for (auto p = notes.begin(); p != notes.end(); ++p) {
        const float end = p + 1 == notes.end() ? 1 : (p + 1)->step / 16;
        readHead(curve, p->step / 16, end, 0, std::exp2(static_cast<float>(p->semitones) / 12));
    }
    return curve;
}

struct Knot {
    float step;
    float value;
};

Curve contour(std::initializer_list<Knot> knots, float start, float scale) {
    Curve curve;
    for (const auto& point : knots)
        addPoint(curve, {point.step / 16, start + point.value * scale, 0, Segment::smooth});
    return curve;
}

Curve motion(std::initializer_list<Knot> knots) { return contour(knots, 1, -2.0f / 16); }
Curve swell(std::initializer_list<Knot> knots) { return contour(knots, -1, 2); }

const Shelf& timeShelf() {
    static const Shelf shelf{{
        originals("Classics", false, 0),
        originals("Deck", false, kShapesPerBank),
        {"Breaks",
         {{
             {"Ghost Snare", cut({{0}, {5.5f, 1.5f}, {6}, {13.25f, 1.25f}, {14}})},
             {"Double Kick", cut({{0}, {1.5f, 1.5f}, {2}, {7, 7}, {8}, {10, 2}, {11}})},
             {"Jungle Turn", cut({{0}, {6, 2}, {7, 3, -1}, {8}, {10, 6}, {11}, {13, 1}, {14, 2}, {15, 3, 2}})},
             {"Snare Ladder",
              cut({{0}, {8, 4}, {10, 6}, {11, 7}, {12}, {13, 1}, {14, 2}, {14.5f, 2.5f}, {15, 3}, {15.5f, 3.5f}})},
             {"Flip Flop", cut({{0, 8}, {4, 4}, {8, 0}, {12, 8}})},
             {"Choke Roll", cut({{0}, {3, 0, 0}, {4}, {8, 4, .5f}, {10, 6}, {11, 7}, {12}, {15, 0, 0}})},
             {"Late Crash", cut({{0, 1}, {3, 0, 2}, {4}, {8, 0, .75f}, {12, 0, -1}})},
             {"Half Fill", cut({{0}, {8, 0, .5f}, {12}, {13, 1, .5f}, {14, 2, -1}, {15, 3}})},
             {"Needle Skip", cut({{0}, {3, 3}, {6}, {9, 3}, {12, 6}, {15, 3}})},
             {"Drag Triplet", cut({{0}, {6, 0, .5f}, {9}, {10, 1, .75f}, {11, 2, .5f}}, 12)},
             {"Countercut", cut({{0}, {2, 0, -1}, {4}, {7, 0, 2}, {8, 4}, {10}, {12, 0, -.5f}, {14, 0, 2}})},
             {"Snare Chase", cut({{0}, {5, 1}, {7, 3}, {8}, {11, 7}, {12}, {13.5f, 1.5f}, {14.5f, 2.5f}, {15, 3}})},
         }}},
        {"Garage",
         {{
             {"Two Step", cut({{0}, {3, 3}, {4}, {7, 1}, {9, 3}, {11}, {14, 2}, {15}})},
             {"Skip Back", cut({{0}, {2.5f, .5f}, {3.5f}, {6.5f, 2.5f}, {7}, {11, 3}, {12}, {15, 1}})},
             {"Swing Twin",
              cut({{0}, {1.25f, 1.25f}, {2}, {5.25f, 1.25f}, {6}, {9.25f, 1.25f}, {10}, {13.25f, 1.25f}, {14}})},
             {"Hat Lift", cut({{0}, {2, 0, 2}, {3}, {6, 0, 1.5f}, {7}, {10, 0, 2}, {11}, {14, 0, 1.5f}})},
             {"Pocket", cut({{0}, {2, .25f}, {4}, {6, .375f}, {8}, {10, .25f}, {12}, {14, .5f}, {15.5f}})},
             {"Shunt", cut({{0}, {3, 2}, {5, 1}, {7}, {9, 2}, {11, 1}, {13}, {15, 3}})},
             {"Low Bounce", cut({{0, 0, .5f}, {2}, {4, 0, .5f}, {5.5f}, {8}, {10, 2, .5f}, {12}, {14, 0, .5f}})},
             {"Shuffle", cut({{0}, {2, 2}, {3}, {5, 2}, {6, 3}, {8}, {9, 3}, {11, 2}}, 12)},
             {"Back Seat", cut({{0}, {4, 0, .75f}, {5}, {6.25f, 2.25f}, {8}, {12, 0, .75f}, {13, 1}, {15}})},
             {"Heel Toe", cut({{0}, {1, 1, -1}, {2, 0, 2}, {3}, {7, 0, -1}, {8}, {10, 0, 2}, {11}, {14, 2, -1}, {15}})},
             {"Stagger", cut({{0},
                              {2.25f, 2.25f},
                              {3.5f},
                              {5.25f, 1.25f},
                              {6},
                              {7.5f, 3.5f},
                              {8},
                              {10.5f, 2.5f},
                              {11},
                              {14.25f, 2.25f}})},
             {"After Hours",
              cut({{0, 0, .75f}, {3, 0, 1.75f}, {4}, {7, 1}, {8, 0, .75f}, {11}, {13, 1, .5f}, {15, 0, 2}})},
         }}},
        {"Crossbeats",
         {{
             {"Three Two", cut({{0}, {2, 2}, {4, 4}, {6}, {9, 3}}, 12)},
             {"Five Over", cut({{0}, {1, 1}, {2, 2}, {3, 3}, {4, 4}}, 5)},
             {"Seven Over", cut({{0}, {1, 1}, {2}, {3, 1}, {4, 2}, {5}, {6, 1}}, 7)},
             {"Tresillo", cut({{0}, {6, 6}, {12, 4}})},
             {"Clave", cut({{0}, {3, 3}, {6, 2}, {10, 2}, {12}})},
             {"Hemiola", cut({{0, 0, .75f}, {4, 0, .75f}, {8, 0, .75f}}, 12)},
             {"3 3 2", cut({{0}, {3, 3}, {6, 0, -1}, {8}, {11, 3}, {14, 0, -1}})},
             {"5 5 6", cut({{0, 0, .5f}, {5, 5}, {10, 0, 1.5f}})},
             {"Half Triplet", cut({{0, 0, .5f}, {1, 0, .5f}, {2, 0, .5f}, {3, 0, .5f}, {4, 0, .5f}, {5, 0, .5f}}, 6)},
             {"Five Reverse", cut({{0, 0, -1}, {1, 0, -1}, {2, 0, -1}, {3, 0, -1}, {4, 0, -1}}, 5)},
             {"Seven Freeze", cut({{0}, {1, 0, 0}, {2}, {3, 0, 0}, {4}, {5, 0, 0}, {6, 1}}, 7)},
             {"Metric Turn", cut({{0}, {4, 4}, {8, 0, -1}, {12}, {15, 3}, {18, 6}, {21, 0, 2}}, 24)},
         }}},
        {"Scratch",
         {{
             {"Cradle", motion({{0, 0}, {3, 3.5f}, {5, 1}, {8, 4.5f}, {10, 0}, {13, 2}, {15, 0}})},
             {"Tear", motion({{0, 0}, {3, 4}, {4, 4}, {6, 1}, {7, 1}, {8, 0}, {10, 3}, {11, 3}, {13, 0}})},
             {"Orbit", motion({{0, 4}, {2, 0}, {5, 6}, {7, 2}, {8, 4}, {10, 0}, {13, 4}, {15, 2}})},
             {"Scribble", motion({{0, 0},
                                  {4, 0},
                                  {4.5f, 1},
                                  {5, 0},
                                  {5.5f, 1},
                                  {6, 0},
                                  {6.5f, .75f},
                                  {7, 0},
                                  {12, 0},
                                  {12.5f, 1},
                                  {13, 0},
                                  {13.5f, 1},
                                  {14, 0},
                                  {15, 1}})},
             {"Flare", motion({{0, 0}, {2, 4}, {4, 1}, {5, 3}, {6, 1.5f}, {8, 4}, {10, 0}, {12, 4}, {14, 0}})},
             {"Drag Snap", motion({{0, 0}, {4, 5}, {6.5f, .5f}, {7, 1.5f}, {8, 0}, {12, 3}, {14, 0}})},
             {"Half Crab", motion({{0, 0}, {8, 0}, {10, 4}, {12, 0}, {13, 2}, {14, .5f}, {15, 2}})},
             {"Joystick", motion({{0, 2}, {1, 0}, {4, 5}, {5, 4}, {6, 6}, {8, 2}, {11, 6}, {14, 0}})},
             {"Kickback", cut({{0, 0, -1}, {1, 2, 3}, {2}, {8, 0, -1}, {9, 2, 3}, {10}, {15, 0, -1}})},
             {"Zip", cut({{0}, {3, 0, 3}, {4}, {7.5f, 0, 4}, {8}, {11, 0, 3}, {12}, {14, 0, 2}, {15, 0, 3}})},
             {"Brake Catch", motion({{0, 0}, {7, 0}, {12, 4.5f}, {14.5f, 0}, {15, .5f}})},
             {"Rewind", cut({{0}, {10, 0, -1}, {13, 6, -2}, {15, 12, -3}})},
         }}},
        {"Pitch",
         {{
             {"Up a Fifth", tune({{0, 7}})},
             {"Down Fourth", tune({{0, -5}})},
             {"Minor Rise", tune({{0, 0}, {4, 3}, {8, 7}, {12, 10}})},
             {"Penta Skip", tune({{0, 0}, {2, 7}, {5, 2}, {7, 9}, {10, 4}, {13, 12}})},
             {"Octave Dive", tune({{0, 12}, {4, 0}, {8, -12}, {12, -24}})},
             {"Fifth Chase", tune({{0, 0}, {3, 7}, {4, 0}, {6, 7}, {8, 0}, {11, 7}, {12, 0}, {14, 19}})},
             {"Bass Answer", tune({{0, 0}, {6, -5}, {8, -12}, {14, -17}})},
             {"Chromatic", tune({{0, 0}, {8, 1}, {9, 2}, {10, 3}, {11, 4}, {12, 5}, {13, 6}, {14, 7}, {15, 8}})},
             {"Major Arc", tune({{0, 0}, {3, 4}, {6, 7}, {8, 12}, {10, 7}, {13, 4}})},
             {"Harmonics", tune({{0, 0}, {4, 12}, {8, 19}, {12, 24}})},
             {"Up a Third", tune({{0, 4}})},
             {"Call Back", tune({{0, 0}, {2, 3}, {4, 5}, {6, 7}, {8, -5}, {10, -7}, {12, -9}, {14, -12}})},
         }}},
        {"Drift",
         {{
             {"Micro Wow", motion({{0, .01f}, {8, .045f}})},
             {"Capstan", motion({{0, .03f}, {2, .07f}, {5, .01f}, {9, .08f}, {12, .03f}, {14, .06f}})},
             {"Soft Lean", motion({{0, 0}, {11, .32f}, {15, 0}})},
             {"Shiver",
              motion({{0, 0}, {4, 0}, {5, .18f}, {6, .02f}, {7, .16f}, {8, 0}, {12, 0}, {13, .12f}, {14, 0}})},
             {"Late Hats", motion({{0, 0}, {2, .19f}, {4, 0}, {6, .22f}, {8, 0}, {10, .19f}, {12, 0}, {14, .12f}})},
             {"Pitch Tide", motion({{0, .75f}, {5, 0}, {9, 1}, {13, .25f}})},
             {"Flinch", motion({{0, .05f}, {3, .05f}, {3.5f, .35f}, {4, .05f}, {11, .05f}, {11.5f, .22f}, {12, .05f}})},
             {"Pendulum Air", motion({{0, 0}, {3, 1.5f}, {8, 0}, {13, 1.5f}})},
             {"Drift Left", motion({{0, .9f}, {12, 0}, {14, 0}})},
             {"Aftertouch", motion({{0, 0}, {6, 0}, {7, .32f}, {8, 0}, {14, 0}, {15, .6f}})},
             {"Halo", motion({{0, .25f}, {4, .05f}, {6, .36f}, {10, .05f}, {12, .3f}})},
             {"False Start", motion({{0, 0}, {1, .8f}, {3, 0}, {7, 0}, {8.5f, .5f}, {9.5f, 0}})},
         }}},
    }};
    return shelf;
}

struct Hit {
    float step;
    float length;
    float gain = 1;
};

Curve pulses(std::initializer_list<Hit> hits, float division = 16, float floor = 0) {
    Curve curve;
    const float low = 2 * floor - 1;
    if (hits.begin()->step > 0)
        addPoint(curve, {0, low, 0, Segment::hold});
    for (const auto& hit : hits) {
        addPoint(curve, {hit.step / division, 2 * hit.gain - 1, 0, Segment::hold});
        const float end = hit.step + hit.length;
        if (end < division)
            addPoint(curve, {end / division, low, 0, Segment::hold});
    }
    return curve;
}

struct Dip {
    float step;
    float recovery;
    float floor;
    float bend = 0;
};

Curve duck(std::initializer_list<Dip> dips) {
    Curve curve;
    if (dips.begin()->step > 0)
        addPoint(curve, {0, 1, 0, Segment::hold});
    for (const auto& dip : dips) {
        addPoint(curve, {dip.step / 16, 2 * dip.floor - 1, dip.bend, Segment::line});
        addPoint(curve, {(dip.step + dip.recovery) / 16, 1, 0, Segment::hold});
    }
    return curve;
}

const Shelf& gateShelf() {
    static const Shelf shelf{{
        originals("Classics", true, 0),
        {"Accents",
         {{
             {"Triple Tap",
              pulses({{0, .8f}, {1, .45f, .65f}, {2, .6f, .85f}, {3, .8f}, {4, .45f, .65f}, {5, .6f, .85f}}, 6)},
             {"Chase", swell({{0, .35f}, {6, .8f}, {7.5f, 1}, {8, .1f}, {15, 1}})},
             {"Chirp Cuts", pulses({{0, 3.8f},
                                    {4, .8f},
                                    {5, .4f},
                                    {6, .25f},
                                    {7, .75f},
                                    {8, 3.8f},
                                    {12, .4f},
                                    {13, .7f},
                                    {14, .25f},
                                    {15, .5f}})},
             {"Baby Cuts", pulses({{0, 1.25f},
                                   {2, .75f},
                                   {3, .8f},
                                   {4, 2},
                                   {6.5f, .75f},
                                   {8, 1.5f},
                                   {10, .75f},
                                   {11.5f, 1},
                                   {13, 1.2f},
                                   {15, .6f}})},
             {"Spin Fade", swell({{0, 1}, {11, 1}, {12, .9f}, {13, 1}, {15.5f, .05f}})},
             {"Hold Breath", swell({{0, 1}, {3, .2f}, {4, .5f}, {7, 1}, {10, .45f}, {12, .1f}, {15, 1}})},
             {"Swing Door", swell({{0, .3f}, {3, 1}, {5, .3f}, {8, .95f}, {11, .2f}, {13.5f, 1}})},
             {"Stepping", pulses({{0, 1.5f},
                                  {2, 1.5f, .85f},
                                  {4, 1.5f, .7f},
                                  {6, 1.5f, .55f},
                                  {8, 1.5f, .4f},
                                  {10, 1.5f, .55f},
                                  {12, 1.5f, .7f},
                                  {14, 1.5f, .85f}})},
             {"Flutter", swell({{0, 1},
                                {1, .6f},
                                {2, 1},
                                {4, .8f},
                                {5, 1},
                                {7, .3f},
                                {8, 1},
                                {10, .6f},
                                {11, 1},
                                {12, .7f},
                                {13, 1},
                                {15, .45f}})},
             {"Canter", pulses({{0, .8f},
                                {1, .6f, .55f},
                                {2, 1.7f},
                                {4, .8f},
                                {5, .6f, .6f},
                                {6, 1.7f},
                                {8, .8f},
                                {9, .6f, .5f},
                                {10, 1.7f},
                                {12, .8f},
                                {14, 1.5f}})},
             {"Drop In", pulses({{0, 7}, {8, 3.25f}, {12, 1.5f}, {14, .5f}, {15, .5f}}, 16, .15f)},
             {"Flicker",
              pulses({{2, .5f}, {3, .5f, .7f}, {6, 1.75f}, {10, .7f}, {11, .5f, .6f}, {14, 1.5f}}, 16, .45f)},
         }}},
        {"Breaks",
         {{
             {"Ghost Hit",
              pulses({{0, 3.8f}, {4, 1}, {5.5f, .45f, .45f}, {6, 5.75f}, {12, 1}, {13.25f, .5f, .55f}, {14, 1.75f}}, 16,
                     .2f)},
             {"Double Hit",
              pulses({{0, 1}, {1.5f, .4f, .8f}, {2, 4.5f}, {7, .85f}, {8, 1.25f}, {10, .55f, .9f}, {11, 4.75f}}, 16,
                     .18f)},
             {"Jungle Gate", pulses({{0, 3.75f},
                                     {4, 1.7f},
                                     {6, .75f},
                                     {7, .45f, .7f},
                                     {8, 1.75f},
                                     {10, .5f},
                                     {11, .75f, .8f},
                                     {12, .8f},
                                     {13, .5f, .5f},
                                     {14, .7f, .75f},
                                     {15, .85f}})},
             {"Drum Roll", pulses({{0, 7.5f},
                                   {8, 1.2f},
                                   {10, .7f, .6f},
                                   {11, .7f, .8f},
                                   {12, .8f},
                                   {13, .7f},
                                   {14, .3f, .6f},
                                   {14.5f, .3f, .75f},
                                   {15, .3f, .9f},
                                   {15.5f, .3f}})},
             {"Pass Back", pulses({{0, 3.5f}, {4, 3.5f, .65f}, {8, 3.5f}, {12, 3.5f, .4f}})},
             {"Choke", pulses({{0, 3}, {4, 3.5f}, {8, 1.25f}, {10, .5f}, {11, .5f}, {12, 3}})},
             {"Crash Out", pulses({{1, 2.5f}, {4, 7.8f}, {12, 2.5f}}, 16, .32f)},
             {"Half Open",
              pulses({{0, 7.85f}, {8, 3.5f, .6f}, {12, .85f}, {13, .6f, .55f}, {14, .7f, .75f}, {15, .5f}})},
             {"Skip Accent", pulses({{0, 2.25f}, {3, 2, .55f}, {6, 2.1f}, {9, 2, .65f}, {12, 2.5f}, {15, .6f, .8f}})},
             {"Triplet Drag", pulses({{0, 5.5f}, {6, 2.5f}, {9, .7f}, {10, .65f, .72f}, {11, .4f, .58f}}, 12, .18f)},
             {"Counterbeat",
              pulses({{2, 1.5f}, {4, 2.8f, .5f}, {7, .75f}, {8, 1.75f}, {10, 1.5f, .65f}, {12, 1.8f}, {14, 1.5f}}, 16,
                     .28f)},
             {"Chase Tail", pulses({{0, 4.75f},
                                    {5, .7f, .7f},
                                    {7, .55f, .95f},
                                    {8, 2.8f},
                                    {11, .75f},
                                    {12, .8f},
                                    {13.5f, .7f, .65f},
                                    {14.5f, .4f, .78f},
                                    {15, .8f}})},
         }}},
        {"Garage",
         {{
             {"Two Step",
              pulses({{0, 1.6f}, {3, .7f, .6f}, {4, 1.7f}, {7, .8f}, {9, 1.35f, .82f}, {12, 1.5f}, {14, .75f, .5f}})},
             {"Pocket Skip", pulses({{0, 1.3f},
                                     {2.5f, .7f, .7f},
                                     {4, 1.2f},
                                     {6.5f, .55f},
                                     {8, .8f},
                                     {11, .6f},
                                     {12, 1.5f},
                                     {15, .5f, .6f}})},
             {"Loose Twins", pulses({{0, .8f},
                                     {1.25f, .6f, .65f},
                                     {4, .8f},
                                     {5.25f, .6f, .65f},
                                     {8, .8f},
                                     {9.25f, .6f, .8f},
                                     {12, .8f},
                                     {13.25f, .6f, .65f}})},
             {"Open Hats", pulses({{2, .8f}, {6, .9f}, {10, .75f}, {14, 1.8f}}, 16, .15f)},
             {"Pocket Dip", duck({{2, 1, .4f}, {6, 1.25f, .4f}, {10, 1, .45f}, {14, 1.5f, .35f}})},
             {"Shunted", pulses({{0, 2.5f},
                                 {3, 1.5f},
                                 {5, .75f},
                                 {7, 1.5f, .75f},
                                 {9, .75f},
                                 {11, 1.6f},
                                 {13, 1.2f, .65f},
                                 {15, .7f}})},
             {"Low Push", pulses({{0, 1.8f}, {4, 1.35f, .8f}, {8, 1.5f}, {10, 1.5f, .7f}, {14, 1.7f}}, 16, .25f)},
             {"Shuffle", pulses({{0, 1.5f},
                                 {2, .7f, .7f},
                                 {3, 1.5f},
                                 {5, .65f, .7f},
                                 {6, 1.5f},
                                 {8, .6f, .65f},
                                 {9, 1.5f},
                                 {11, .4f, .9f}},
                                12)},
             {"Backbeat", pulses({{4, 1.4f}, {6.25f, .6f, .55f}, {12, 1.8f}, {14.5f, .8f, .7f}}, 16, .2f)},
             {"Heel Toe", pulses({{0, .75f},
                                  {1, .45f, .65f},
                                  {2, .7f},
                                  {4, 1.8f},
                                  {7, .55f},
                                  {8, 1.6f},
                                  {10, .7f},
                                  {12, 1.4f},
                                  {14, .6f}})},
             {"Stagger", pulses({{0, 1.4f},
                                 {2.25f, .7f, .75f},
                                 {4, .8f},
                                 {5.25f, .75f},
                                 {7.5f, .4f},
                                 {8, 2},
                                 {10.5f, .6f, .6f},
                                 {12, 1.7f},
                                 {14.25f, .7f}})},
             {"Night Bus", swell({{0, .95f},
                                  {2, .25f},
                                  {3, 1},
                                  {6, .1f},
                                  {7, .75f},
                                  {8, 1},
                                  {10, .15f},
                                  {12, .95f},
                                  {13, .5f},
                                  {15, 1}})},
         }}},
        {"Crossbeats",
         {{
             {"Three Two", pulses({{0, 1.6f}, {2, 1.6f, .7f}, {4, 1.6f, .8f}, {6, 2.3f}, {9, 2.3f, .85f}}, 12)},
             {"Five Over", pulses({{0, .6f}, {1, .6f, .65f}, {2, .6f, .8f}, {3, .6f}, {4, .6f, .7f}}, 5)},
             {"Seven Over",
              pulses({{0, .65f}, {1, .65f, .65f}, {2, .65f}, {3, .65f, .7f}, {4, .65f, .5f}, {5, .65f}, {6, .65f, .7f}},
                     7)},
             {"Tresillo", pulses({{0, 4}, {6, 4}, {12, 3}})},
             {"Clave", pulses({{0, 1.5f}, {3, 1.5f}, {6, 1.5f}, {10, 1.5f}, {12, 1.5f}})},
             {"Hemiola",
              swell({{0, 1}, {8.0f / 3, .15f}, {16.0f / 3, 1}, {8, .15f}, {32.0f / 3, 1}, {40.0f / 3, .15f}})},
             {"3 3 2", pulses({{0, 2.4f}, {3, 2.2f}, {6, 1.5f}, {8, 2.4f}, {11, 2.2f}, {14, 1.5f}})},
             {"5 5 6", pulses({{0, 3.75f}, {5, 3.75f}, {10, 4.5f}})},
             {"Six Off", pulses({{1, .8f}, {3, .8f, .8f}, {5, .8f}, {7, .8f, .8f}, {9, .8f}, {11, .8f, .8f}}, 12)},
             {"Five Cuts", pulses({{0, .9f}, {1, .45f}, {2, .9f}, {3, .45f}, {4, .8f}}, 5)},
             {"Seven Cuts", pulses({{0, 1.5f}, {2, 1.5f}, {4, 1.5f}, {6, .75f}}, 7)},
             {"Metric Turn", pulses({{0, 3}, {4, 3}, {8, 3}, {12, 2.2f}, {15, 2.2f}, {18, 2.2f}, {21, 2.2f}}, 24)},
         }}},
        {"Cuts",
         {{
             {"Cradle", pulses({{0, 2.2f}, {3, 1.5f}, {5, 2.3f}, {8, 1.5f}, {10, 2.5f}, {13, 1.5f}})},
             {"Tear", pulses({{0, 2.8f}, {4, 1.8f}, {7, .75f}, {8, 1.7f}, {11, 1.7f}, {13, 2.5f}})},
             {"Orbit",
              pulses({{0, .7f}, {1, .75f}, {2, 2.75f}, {5, 1.75f}, {8, .7f}, {9, .75f}, {10, 2.75f}, {13, 1.75f}})},
             {"Scribble", pulses({{0, 3.8f},
                                  {4, .38f},
                                  {4.5f, .38f},
                                  {5, .38f},
                                  {5.5f, .38f},
                                  {6, .38f},
                                  {6.5f, .38f},
                                  {7, 4.8f},
                                  {12, .3f},
                                  {12.5f, .3f},
                                  {13, .3f},
                                  {13.5f, .3f},
                                  {14, 1.5f}})},
             {"Flare", pulses({{0, .9f},
                               {1.2f, 1.6f},
                               {3.1f, 1.3f},
                               {4.65f, .9f},
                               {5.75f, 1.15f},
                               {7.15f, 1.7f},
                               {9.15f, 1.7f},
                               {11.15f, 1.7f},
                               {13.15f, 2.65f}})},
             {"Snap Shut", pulses({{0, 3.75f}, {5, 1.25f}, {6.75f, .35f}, {7.5f, 4.2f}, {12.5f, 1}, {14.25f, .55f}})},
             {"Crab", pulses({{0, 7.75f},
                              {8, .32f},
                              {8.5f, .32f},
                              {9, .32f},
                              {9.5f, .32f},
                              {10, 1.75f},
                              {12, .32f},
                              {12.5f, .32f},
                              {13, .32f},
                              {13.5f, .32f},
                              {14, 1.25f}})},
             {"Joystick", pulses({{0, .85f},
                                  {1, 2.6f},
                                  {4, .65f},
                                  {5, .8f},
                                  {6, 1.7f},
                                  {8, 1.5f},
                                  {10, .7f},
                                  {11, 2.7f},
                                  {14, 1.5f}})},
             {"Kickback", pulses({{0, .85f}, {1, .7f}, {2, 5.5f}, {8, .85f}, {9, .7f}, {10, 4.5f}, {15, .85f}})},
             {"Zip", pulses({{3, .8f}, {7.5f, .45f}, {11, .75f}, {14, .85f}, {15, .65f}}, 16, .3f)},
             {"Catch", pulses({{0, 6.8f}, {7, 3.5f}, {12, 2.25f}, {14.5f, .35f}, {15, .85f}})},
             {"End Roll", pulses({{0, 9.75f},
                                  {10, 1.5f},
                                  {12, .7f},
                                  {13, .7f},
                                  {14, .32f},
                                  {14.5f, .32f},
                                  {15, .14f},
                                  {15.25f, .14f},
                                  {15.5f, .14f},
                                  {15.75f, .14f}})},
         }}},
        {"Swells",
         {{
             {"Fifth Wave", swell({{0, .25f}, {5, 1}, {8, .25f}, {13, 1}})},
             {"Fall Away", swell({{0, .7f}, {1, 1}, {13, .05f}})},
             {"Climb", swell({{0, .2f}, {3, .5f}, {4, .35f}, {7, .7f}, {8, .5f}, {11, .85f}, {12, .65f}, {15, 1}})},
             {"Skip Rise",
              swell({{0, .5f}, {1, .2f}, {3, .7f}, {4, .15f}, {6, .8f}, {9, .25f}, {12, .9f}, {13, .35f}, {15, 1}})},
             {"Downpour",
              swell({{0, 1}, {3.5f, .15f}, {4, .85f}, {7.5f, .15f}, {8, .7f}, {11.5f, .15f}, {12, .5f}, {15.5f, .1f}})},
             {"Echo Peak", swell({{0, 1},
                                  {2, .1f},
                                  {3, .7f},
                                  {5, .1f},
                                  {6, .6f},
                                  {7, .2f},
                                  {8, 1},
                                  {10, .1f},
                                  {11, .65f},
                                  {13, .2f},
                                  {14, .7f},
                                  {15, .25f}})},
             {"Bass Bloom", swell({{0, .8f}, {5, .3f}, {7.5f, .05f}, {10, 1}, {14, .8f}})},
             {"Stair Rise", swell({{0, .75f},
                                   {7, .25f},
                                   {8, .5f},
                                   {9, .4f},
                                   {10, .65f},
                                   {11, .55f},
                                   {12, .8f},
                                   {13, .7f},
                                   {14, .95f},
                                   {15, 1}})},
             {"Arch", swell({{0, .05f}, {8, 1}})},
             {"Bell", swell({{0, .2f}, {.4f, 1}, {4, .5f}, {8, .25f}, {15, .05f}})},
             {"Soft Third", swell({{0, .6f}, {6, 1}, {9, .95f}, {13, .6f}})},
             {"Answer", swell({{0, .3f}, {1, 1}, {7, .05f}, {8, .2f}, {11, .8f}, {15, .25f}})},
         }}},
        {"Ducks",
         {{
             {"Micro Dip",
              duck({{0, 1.5f, .82f, -.1f}, {4, 1.5f, .82f, -.1f}, {8, 1.5f, .82f, -.1f}, {12, 1.5f, .82f, -.1f}})},
             {"Pump Pair", duck({{0, 2.5f, .25f}, {3, .75f, .6f}, {8, 2.5f, .25f}, {11, .75f, .6f}})},
             {"Long Return", duck({{0, 13, .1f, .15f}})},
             {"Flutter Dip", duck({{4, .65f, .5f},
                                   {5, .65f, .65f},
                                   {6, .65f, .75f},
                                   {12, .65f, .35f},
                                   {13, .65f, .55f},
                                   {14, .65f, .75f}})},
             {"Offbeat Dip",
              duck({{2, 1.5f, .15f, .3f}, {6, 1.5f, .15f, .3f}, {10, 1.5f, .15f, .3f}, {14, 1.5f, .15f, .3f}})},
             {"Deep Breath", duck({{0, 7, .05f, -.25f}, {8, 7, .05f, -.25f}})},
             {"Anticipate", duck({{3, 1, .1f, .5f}, {11, 1, .1f, .5f}})},
             {"Double Dip", duck({{0, 1, .1f}, {1.5f, 2.5f, .4f, .25f}, {8, 1, .1f}, {9.5f, 2.5f, .4f, .25f}})},
             {"Slow Lift",
              duck({{0, 3.8f, .25f, .45f}, {4, 3.8f, .25f, .45f}, {8, 3.8f, .25f, .45f}, {12, 3.8f, .25f, .45f}})},
             {"Late Pump", duck({{6, 1.8f, .18f, -.2f}, {14, 1.8f, .18f, -.2f}})},
             {"Off Centre", duck({{0, 2.4f, .35f}, {3, 1.75f, .6f}, {6, 3, .2f}, {10, 1.5f, .5f}, {12, 2, .35f}})},
             {"False Start", duck({{0, 1, .1f}, {1.25f, 1.5f, .35f}, {7, 2, .25f}, {9.25f, 1, .6f}})},
         }}},
    }};
    return shelf;
}

const Bank& lookupBank(bool gate, int bank) {
    const auto& shelf = gate ? gateShelf() : timeShelf();
    return shelf[static_cast<std::size_t>(bank >= 0 && bank < kShapeBanks ? bank : 0)];
}

const Shape& lookupShape(bool gate, int index) {
    if (index < 0 || index >= kShapeCount)
        index = 0;
    return lookupBank(gate, index / kShapesPerBank).shapes[static_cast<std::size_t>(index % kShapesPerBank)];
}

} // namespace

std::string_view bankName(bool gate, int bank) noexcept { return lookupBank(gate, bank).name; }
std::string_view shapeName(bool gate, int index) noexcept { return lookupShape(gate, index).name; }
hba::dsp::Curve bankShape(bool gate, int index) noexcept { return lookupShape(gate, index).curve; }

} // namespace tl
