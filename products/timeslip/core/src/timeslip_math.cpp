// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tl/timeslip_math.h"

namespace tl {

namespace {
using hba::dsp::addPoint;
using hba::dsp::Curve;
using hba::dsp::CurvePoint;
using hba::dsp::Segment;

Curve makeCurve(std::initializer_list<CurvePoint> pts) noexcept HBA_NONBLOCKING {
    Curve c;
    for (const auto& pt : pts)
        addPoint(c, pt);
    return c;
}
} // namespace

Curve makeTimeMove(TimeMove move) noexcept HBA_NONBLOCKING {
    switch (move) {
    case TimeMove::clean:
        return makeCurve({{0.0f, 1.0f, 0.0f, Segment::hold}});

    case TimeMove::halfTime:
        // Slope -1 across full cycle => exact +0.5x half-speed (-12 st in Tape mode).
        return makeCurve({{0.0f, 1.0f, 0.0f, Segment::line}, {0.9999f, 0.0f, 0.0f, Segment::hold}});

    case TimeMove::halfTimeBounce:
        // Two crisp half-bar +0.5x sweeps per cycle.
        return makeCurve({
            {0.0f, 1.0f, 0.0f, Segment::line},
            {0.499f, 0.5f, 0.0f, Segment::hold},
            {0.5f, 1.0f, 0.0f, Segment::line},
            {0.9999f, 0.5f, 0.0f, Segment::hold},
        });

    case TimeMove::vinylStop:
        // Smooth concave-down parabolic deceleration from +1.0x down to 0.0x dead stop.
        return makeCurve({
            {0.0f, 1.0f, 0.35f, Segment::line},
            {0.9999f, 0.0f, 0.0f, Segment::hold},
        });

    case TimeMove::tapeBrakeEnd:
        // Clean beats 1..3, smooth turntable brake to 0x on beat 4.
        return makeCurve({
            {0.0f, 1.0f, 0.0f, Segment::hold},
            {0.75f, 1.0f, 0.35f, Segment::line},
            {0.9999f, 0.65f, 0.0f, Segment::hold},
        });

    case TimeMove::vinylSpinUp:
        // Accelerates from 0x motor start up to +1.0x live over the first half, then clean.
        return makeCurve({
            {0.0f, 1.0f, -0.35f, Segment::line},
            {0.5f, 0.5f, 0.0f, Segment::hold},
            {0.501f, 1.0f, 0.0f, Segment::hold},
        });

    case TimeMove::reverseBeat:
        // Causal -1x reverse of every quarter-note beat in real time (slope -4 over 0.25 cycle = drop of 1.0).
        return makeCurve({
            {0.0f, 1.0f, 0.0f, Segment::line},
            {0.249f, 0.0f, 0.0f, Segment::hold},
            {0.25f, 1.0f, 0.0f, Segment::line},
            {0.499f, 0.0f, 0.0f, Segment::hold},
            {0.5f, 1.0f, 0.0f, Segment::line},
            {0.749f, 0.0f, 0.0f, Segment::hold},
            {0.75f, 1.0f, 0.0f, Segment::line},
            {0.9999f, 0.0f, 0.0f, Segment::hold},
        });

    case TimeMove::reverseHalf:
        // Causal -1x reverse of each half-bar.
        return makeCurve({
            {0.0f, 1.0f, 0.0f, Segment::line},
            {0.499f, -1.0f, 0.0f, Segment::hold},
            {0.5f, 1.0f, 0.0f, Segment::line},
            {0.9999f, -1.0f, 0.0f, Segment::hold},
        });

    case TimeMove::reverseBar:
        // Plays first half clean, then sweeps backward across the whole first half at -1x.
        return makeCurve({
            {0.0f, 1.0f, 0.0f, Segment::hold},
            {0.5f, 1.0f, 0.0f, Segment::line},
            {0.9999f, -1.0f, 0.0f, Segment::hold},
        });

    case TimeMove::quarterRepeat:
        // Repeats beat 1 four times across the bar (exact causal downward staircase).
        return makeCurve({
            {0.0f, 1.0f, 0.0f, Segment::hold},
            {0.25f, 0.5f, 0.0f, Segment::hold},
            {0.5f, 0.0f, 0.0f, Segment::hold},
            {0.75f, -0.5f, 0.0f, Segment::hold},
        });

    case TimeMove::eighthStutter:
        // Live beat 1, then crisp 1/8-note beat repeats on beats 2..4.
        return makeCurve({
            {0.0f, 1.0f, 0.0f, Segment::hold},
            {0.25f, 1.0f, 0.0f, Segment::hold},
            {0.375f, 0.75f, 0.0f, Segment::hold},
            {0.5f, 1.0f, 0.0f, Segment::hold},
            {0.625f, 0.75f, 0.0f, Segment::hold},
            {0.75f, 0.5f, 0.0f, Segment::hold},
            {0.875f, 0.25f, 0.0f, Segment::hold},
        });

    case TimeMove::sixteenthRatchet:
        // Clean beats 1..2, accelerating 1/8 -> 1/16 -> 1/32 stutter roll into bar end.
        return makeCurve({
            {0.0f, 1.0f, 0.0f, Segment::hold},
            {0.5f, 1.0f, 0.0f, Segment::hold},
            {0.625f, 0.75f, 0.0f, Segment::hold},
            {0.75f, 1.0f, 0.0f, Segment::hold},
            {0.8125f, 0.875f, 0.0f, Segment::hold},
            {0.875f, 0.75f, 0.0f, Segment::hold},
            {0.9062f, 0.6875f, 0.0f, Segment::hold},
            {0.9375f, 0.625f, 0.0f, Segment::hold},
            {0.9687f, 0.5625f, 0.0f, Segment::hold},
        });

    case TimeMove::tripletChop:
        // Three-against-four triplet repeat bounce.
        return makeCurve({
            {0.0f, 1.0f, 0.0f, Segment::hold},
            {0.1667f, 0.6667f, 0.0f, Segment::hold},
            {0.3333f, 0.3333f, 0.0f, Segment::hold},
            {0.5f, 1.0f, 0.0f, Segment::hold},
            {0.6667f, 0.6667f, 0.0f, Segment::hold},
            {0.8333f, 0.3333f, 0.0f, Segment::hold},
        });

    case TimeMove::doubleTime:
        // Starts delayed by half a cycle, rises linearly at exact +2.0x (+12 st) to catch live audio twice per bar.
        return makeCurve({
            {0.0f, 0.0f, 0.0f, Segment::line},
            {0.499f, 1.0f, 0.0f, Segment::hold},
            {0.5f, 0.0f, 0.0f, Segment::line},
            {0.9999f, 1.0f, 0.0f, Segment::hold},
        });

    case TimeMove::turntableChirp:
        // Expressive DJ chirp forward-back scratches on beats 2 and 4.
        return makeCurve({
            {0.0f, 1.0f, 0.0f, Segment::hold},
            {0.25f, 0.7f, 0.0f, Segment::smooth},
            {0.3125f, 1.0f, 0.0f, Segment::smooth},
            {0.375f, 0.45f, 0.0f, Segment::smooth},
            {0.4375f, 0.9f, 0.0f, Segment::smooth},
            {0.5f, 1.0f, 0.0f, Segment::hold},
            {0.75f, 0.65f, 0.0f, Segment::smooth},
            {0.8125f, 1.0f, 0.0f, Segment::smooth},
            {0.875f, 0.3f, 0.0f, Segment::smooth},
            {0.9375f, 0.95f, 0.0f, Segment::smooth},
        });

    case TimeMove::babyScratch:
        // Classic wika-wika alternating forward/backward scratch groove across the whole bar.
        return makeCurve({
            {0.0f, 0.8f, 0.0f, Segment::smooth},
            {0.09f, 1.0f, 0.0f, Segment::smooth},
            {0.18f, 0.45f, 0.0f, Segment::smooth},
            {0.25f, 0.95f, 0.0f, Segment::smooth},
            {0.34f, 0.55f, 0.0f, Segment::smooth},
            {0.42f, 1.0f, 0.0f, Segment::smooth},
            {0.5f, 0.7f, 0.0f, Segment::smooth},
            {0.62f, 1.0f, 0.0f, Segment::smooth},
            {0.72f, 0.3f, 0.0f, Segment::smooth},
            {0.84f, 0.95f, 0.0f, Segment::smooth},
            {0.93f, 0.5f, 0.0f, Segment::smooth},
        });

    case TimeMove::backspin:
        // Clean beats 1..3, aggressive accelerating turntable spinback across beat 4.
        return makeCurve({
            {0.0f, 1.0f, 0.0f, Segment::hold},
            {0.75f, 1.0f, 0.45f, Segment::line},
            {0.9999f, -1.0f, 0.0f, Segment::hold},
        });

    case TimeMove::slowMoFreeze:
        // Clean beat 1, exact 0x freeze on beat 2, clean beat 3, exact 0x freeze on beat 4.
        return makeCurve({
            {0.0f, 1.0f, 0.0f, Segment::hold},
            {0.25f, 1.0f, 0.0f, Segment::line},
            {0.499f, 0.5f, 0.0f, Segment::hold},
            {0.5f, 1.0f, 0.0f, Segment::hold},
            {0.75f, 1.0f, 0.0f, Segment::line},
            {0.9999f, 0.5f, 0.0f, Segment::hold},
        });

    case TimeMove::pendulum:
        // Liquid sinusoidal forward/reverse swing over the bar.
        return makeCurve({
            {0.0f, 0.9f, 0.0f, Segment::smooth},
            {0.25f, 0.25f, 0.0f, Segment::smooth},
            {0.5f, 0.95f, 0.0f, Segment::smooth},
            {0.75f, 0.1f, 0.0f, Segment::smooth},
        });

    case TimeMove::staircase:
        // Descending 8-step syncopated delay shuffle.
        return makeCurve({
            {0.0f, 1.0f, 0.0f, Segment::hold},
            {0.125f, 0.75f, 0.0f, Segment::hold},
            {0.25f, 0.85f, 0.0f, Segment::hold},
            {0.375f, 0.5f, 0.0f, Segment::hold},
            {0.5f, 0.65f, 0.0f, Segment::hold},
            {0.625f, 0.25f, 0.0f, Segment::hold},
            {0.75f, 0.4f, 0.0f, Segment::hold},
            {0.875f, 0.0f, 0.0f, Segment::hold},
        });

    case TimeMove::tapeWobble:
        // Organic drifting cassette motor wow & pitch sag.
        return makeCurve({
            {0.0f, 0.92f, 0.0f, Segment::smooth},
            {0.17f, 0.74f, 0.0f, Segment::smooth},
            {0.36f, 0.96f, 0.0f, Segment::smooth},
            {0.58f, 0.62f, 0.0f, Segment::smooth},
            {0.79f, 0.88f, 0.0f, Segment::smooth},
            {0.91f, 0.72f, 0.0f, Segment::smooth},
        });

    case TimeMove::gallop:
        // Syncopated 16th-16th-8th club bounce stutter.
        return makeCurve({
            {0.0f, 1.0f, 0.0f, Segment::hold},
            {0.0625f, 0.875f, 0.0f, Segment::hold},
            {0.125f, 1.0f, 0.0f, Segment::hold},
            {0.25f, 0.75f, 0.0f, Segment::hold},
            {0.3125f, 0.625f, 0.0f, Segment::hold},
            {0.375f, 0.875f, 0.0f, Segment::hold},
            {0.5f, 1.0f, 0.0f, Segment::hold},
            {0.5625f, 0.875f, 0.0f, Segment::hold},
            {0.625f, 0.75f, 0.0f, Segment::hold},
            {0.75f, 0.5f, 0.0f, Segment::hold},
            {0.875f, 0.75f, 0.0f, Segment::hold},
        });

    case TimeMove::quarterDrop:
        // Clean beats 1..2, sudden half-time drop on beat 3, reverse snap on beat 4.
        return makeCurve({
            {0.0f, 1.0f, 0.0f, Segment::hold},
            {0.5f, 1.0f, 0.0f, Segment::line},
            {0.749f, 0.75f, 0.0f, Segment::hold},
            {0.75f, 1.0f, 0.0f, Segment::line},
            {0.9999f, 0.0f, 0.0f, Segment::hold},
        });

    case TimeMove::octaveFlick:
        // Clean downbeats with snappy +2x octave-up flicks on offbeats.
        return makeCurve({
            {0.0f, 1.0f, 0.0f, Segment::hold},
            {0.125f, 0.75f, 0.0f, Segment::line},
            {0.249f, 1.0f, 0.0f, Segment::hold},
            {0.375f, 0.75f, 0.0f, Segment::line},
            {0.499f, 1.0f, 0.0f, Segment::hold},
            {0.625f, 0.75f, 0.0f, Segment::line},
            {0.749f, 1.0f, 0.0f, Segment::hold},
            {0.875f, 0.75f, 0.0f, Segment::line},
            {0.9999f, 1.0f, 0.0f, Segment::hold},
        });

    case TimeMove::count:
        break;
    }
    return makeCurve({{0.0f, 1.0f, 0.0f, Segment::hold}});
}

Curve makeGateMove(GateMove move) noexcept HBA_NONBLOCKING {
    switch (move) {
    case GateMove::open:
        return makeCurve({{0.0f, 1.0f, 0.0f, Segment::hold}});

    case GateMove::sidechainPump:
        // Classic 4-on-the-floor quarter-note pump.
        return makeCurve({
            {0.0f, -1.0f, -0.35f, Segment::line},
            {0.18f, 1.0f, 0.0f, Segment::hold},
            {0.25f, -1.0f, -0.35f, Segment::line},
            {0.43f, 1.0f, 0.0f, Segment::hold},
            {0.5f, -1.0f, -0.35f, Segment::line},
            {0.68f, 1.0f, 0.0f, Segment::hold},
            {0.75f, -1.0f, -0.35f, Segment::line},
            {0.93f, 1.0f, 0.0f, Segment::hold},
        });

    case GateMove::trance16:
        // Iconic 16th-note rhythmic trance gate with accent variation.
        return makeCurve({
            {0.0f, 1.0f, 0.0f, Segment::hold},     {0.045f, -1.0f, 0.0f, Segment::hold},
            {0.0625f, 0.7f, 0.0f, Segment::hold},  {0.105f, -1.0f, 0.0f, Segment::hold},
            {0.125f, 1.0f, 0.0f, Segment::hold},   {0.18f, -1.0f, 0.0f, Segment::hold},
            {0.25f, 1.0f, 0.0f, Segment::hold},    {0.295f, -1.0f, 0.0f, Segment::hold},
            {0.3125f, 0.85f, 0.0f, Segment::hold}, {0.36f, -1.0f, 0.0f, Segment::hold},
            {0.375f, 1.0f, 0.0f, Segment::hold},   {0.435f, -1.0f, 0.0f, Segment::hold},
            {0.5f, 1.0f, 0.0f, Segment::hold},     {0.545f, -1.0f, 0.0f, Segment::hold},
            {0.5625f, 0.7f, 0.0f, Segment::hold},  {0.605f, -1.0f, 0.0f, Segment::hold},
            {0.625f, 1.0f, 0.0f, Segment::hold},   {0.685f, -1.0f, 0.0f, Segment::hold},
            {0.75f, 1.0f, 0.0f, Segment::hold},    {0.81f, -1.0f, 0.0f, Segment::hold},
            {0.875f, 1.0f, 0.0f, Segment::hold},   {0.935f, -1.0f, 0.0f, Segment::hold},
        });

    case GateMove::syncopated:
        // 2-step / UK garage skippy rhythmic gate.
        return makeCurve({
            {0.0f, 1.0f, 0.0f, Segment::hold},
            {0.14f, -1.0f, 0.0f, Segment::hold},
            {0.1875f, 0.9f, 0.0f, Segment::hold},
            {0.29f, -1.0f, 0.0f, Segment::hold},
            {0.375f, 1.0f, 0.0f, Segment::hold},
            {0.48f, -1.0f, 0.0f, Segment::hold},
            {0.5f, 0.8f, 0.0f, Segment::hold},
            {0.58f, -1.0f, 0.0f, Segment::hold},
            {0.6875f, 1.0f, 0.0f, Segment::hold},
            {0.80f, -1.0f, 0.0f, Segment::hold},
            {0.875f, 0.95f, 0.0f, Segment::hold},
            {0.95f, -1.0f, 0.0f, Segment::hold},
        });

    case GateMove::transformCut:
        // Razor-sharp DJ crossfader transform cuts paired with turntable scratches.
        return makeCurve({
            {0.0f, 1.0f, 0.0f, Segment::hold},    {0.24f, 1.0f, 0.0f, Segment::hold},
            {0.25f, 1.0f, 0.0f, Segment::hold},   {0.295f, -1.0f, 0.0f, Segment::hold},
            {0.3125f, 1.0f, 0.0f, Segment::hold}, {0.355f, -1.0f, 0.0f, Segment::hold},
            {0.375f, 1.0f, 0.0f, Segment::hold},  {0.42f, -1.0f, 0.0f, Segment::hold},
            {0.4375f, 1.0f, 0.0f, Segment::hold}, {0.485f, -1.0f, 0.0f, Segment::hold},
            {0.5f, 1.0f, 0.0f, Segment::hold},    {0.75f, 1.0f, 0.0f, Segment::hold},
            {0.79f, -1.0f, 0.0f, Segment::hold},  {0.8125f, 1.0f, 0.0f, Segment::hold},
            {0.855f, -1.0f, 0.0f, Segment::hold}, {0.875f, 1.0f, 0.0f, Segment::hold},
            {0.92f, -1.0f, 0.0f, Segment::hold},  {0.9375f, 1.0f, 0.0f, Segment::hold},
            {0.98f, -1.0f, 0.0f, Segment::hold},
        });

    case GateMove::offbeatSwell:
        // Smooth breathy offbeat swells on every quarter note.
        return makeCurve({
            {0.0f, -0.8f, 0.0f, Segment::smooth},
            {0.15f, 1.0f, 0.0f, Segment::smooth},
            {0.25f, -0.8f, 0.0f, Segment::smooth},
            {0.40f, 1.0f, 0.0f, Segment::smooth},
            {0.5f, -0.8f, 0.0f, Segment::smooth},
            {0.65f, 1.0f, 0.0f, Segment::smooth},
            {0.75f, -0.8f, 0.0f, Segment::smooth},
            {0.90f, 1.0f, 0.0f, Segment::smooth},
        });

    case GateMove::halfBreath:
        // Two slow cinematic swells per bar.
        return makeCurve({
            {0.0f, -0.85f, 0.0f, Segment::smooth},
            {0.28f, 1.0f, 0.0f, Segment::smooth},
            {0.5f, -0.85f, 0.0f, Segment::smooth},
            {0.78f, 1.0f, 0.0f, Segment::smooth},
        });

    case GateMove::tripletGate:
        // Rolling 6-per-bar triplet chopper.
        return makeCurve({
            {0.0f, 1.0f, 0.0f, Segment::hold},
            {0.11f, -1.0f, 0.0f, Segment::hold},
            {0.1667f, 1.0f, 0.0f, Segment::hold},
            {0.275f, -1.0f, 0.0f, Segment::hold},
            {0.3333f, 1.0f, 0.0f, Segment::hold},
            {0.44f, -1.0f, 0.0f, Segment::hold},
            {0.5f, 1.0f, 0.0f, Segment::hold},
            {0.61f, -1.0f, 0.0f, Segment::hold},
            {0.6667f, 1.0f, 0.0f, Segment::hold},
            {0.775f, -1.0f, 0.0f, Segment::hold},
            {0.8333f, 1.0f, 0.0f, Segment::hold},
            {0.94f, -1.0f, 0.0f, Segment::hold},
        });

    case GateMove::beat4Drop:
        // Full energy beats 1..3, clean fade-out on beat 4 for tape stops & fills.
        return makeCurve({
            {0.0f, 1.0f, 0.0f, Segment::hold},
            {0.75f, 1.0f, 0.25f, Segment::line},
            {0.96f, -1.0f, 0.0f, Segment::hold},
        });

    case GateMove::stutterChop:
        // Tight staccato 1/8 pulses.
        return makeCurve({
            {0.0f, 1.0f, 0.0f, Segment::hold},
            {0.085f, -1.0f, 0.0f, Segment::hold},
            {0.125f, 1.0f, 0.0f, Segment::hold},
            {0.21f, -1.0f, 0.0f, Segment::hold},
            {0.25f, 1.0f, 0.0f, Segment::hold},
            {0.335f, -1.0f, 0.0f, Segment::hold},
            {0.375f, 1.0f, 0.0f, Segment::hold},
            {0.46f, -1.0f, 0.0f, Segment::hold},
            {0.5f, 1.0f, 0.0f, Segment::hold},
            {0.585f, -1.0f, 0.0f, Segment::hold},
            {0.625f, 1.0f, 0.0f, Segment::hold},
            {0.71f, -1.0f, 0.0f, Segment::hold},
            {0.75f, 1.0f, 0.0f, Segment::hold},
            {0.835f, -1.0f, 0.0f, Segment::hold},
            {0.875f, 1.0f, 0.0f, Segment::hold},
            {0.96f, -1.0f, 0.0f, Segment::hold},
        });

    case GateMove::reverseRamp:
        // Rising reverse-envelope swell per quarter beat.
        return makeCurve({
            {0.0f, -1.0f, 0.3f, Segment::line},
            {0.24f, 1.0f, 0.0f, Segment::hold},
            {0.25f, -1.0f, 0.3f, Segment::line},
            {0.49f, 1.0f, 0.0f, Segment::hold},
            {0.5f, -1.0f, 0.3f, Segment::line},
            {0.74f, 1.0f, 0.0f, Segment::hold},
            {0.75f, -1.0f, 0.3f, Segment::line},
            {0.99f, 1.0f, 0.0f, Segment::hold},
        });

    case GateMove::dubStepper:
        // Sparse offbeat dub chord stabs.
        return makeCurve({
            {0.0f, -1.0f, 0.0f, Segment::hold},
            {0.125f, 1.0f, -0.3f, Segment::line},
            {0.24f, -1.0f, 0.0f, Segment::hold},
            {0.375f, 0.9f, -0.3f, Segment::line},
            {0.49f, -1.0f, 0.0f, Segment::hold},
            {0.625f, 1.0f, -0.3f, Segment::line},
            {0.74f, -1.0f, 0.0f, Segment::hold},
            {0.875f, 0.85f, -0.3f, Segment::line},
            {0.98f, -1.0f, 0.0f, Segment::hold},
        });

    case GateMove::count:
        break;
    }
    return makeCurve({{0.0f, 1.0f, 0.0f, Segment::hold}});
}

SlotData makeSlot(std::string_view label, TimeMove timeMove, GateMove gateMove, float pitchOffsetSt,
                  int cycleOverride) noexcept HBA_NONBLOCKING {
    SlotData s{};
    s.name.assign(label);
    s.timeCurve = makeTimeMove(timeMove);
    s.gateCurve = makeGateMove(gateMove);
    s.pitchOffsetSt = std::clamp(pitchOffsetSt, -24.0f, 24.0f);
    s.cycleOverride = cycleOverride;
    return s;
}

SlotBank defaultSlotBank() noexcept HBA_NONBLOCKING {
    return {{
        makeSlot("Half", TimeMove::halfTime, GateMove::sidechainPump),
        makeSlot("1/8 Rep", TimeMove::eighthStutter, GateMove::stutterChop),
        makeSlot("Brake", TimeMove::tapeBrakeEnd, GateMove::beat4Drop),
        makeSlot("Rev Beat", TimeMove::reverseBeat, GateMove::offbeatSwell),
        makeSlot("Chirp", TimeMove::turntableChirp, GateMove::transformCut),
        makeSlot("2x Rush", TimeMove::doubleTime, GateMove::open),
        makeSlot("Triplet", TimeMove::tripletChop, GateMove::tripletGate),
        makeSlot("Freeze", TimeMove::slowMoFreeze, GateMove::halfBreath),
        makeSlot("Ratchet", TimeMove::sixteenthRatchet, GateMove::stutterChop),
        makeSlot("Backspin", TimeMove::backspin, GateMove::beat4Drop),
        makeSlot("Trance", TimeMove::halfTimeBounce, GateMove::trance16),
        makeSlot("Clean", TimeMove::clean, GateMove::open),
    }};
}

} // namespace tl
