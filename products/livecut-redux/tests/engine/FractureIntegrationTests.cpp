// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/Cutter.h"
#include <hba/dsp/biquad.h>
#include "engine/Forecast.h"
#include "engine/PerformanceReader.h"
#include "engine/ModulationRuntime.h"
#include "engine/AllocationCounter.h"
#include "engine/PortableSignal.h"
#include "TestPrograms.h"
#include <lc/preset.h>
#include <lc/telemetry.h>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <optional>
#include <algorithm>
#include <vector>
#include <stdexcept>

using namespace livecut::engine;

namespace
{
constexpr double rate = 8000.0;

struct Bounds final : Cutter::SourceContext
{
    std::optional<Cutter::TransportBounds> sourceBoundsAt(std::int64_t frame) const noexcept HBA_NONBLOCKING override {
        if (frame < 0)
            return std::nullopt;
        return Cutter::TransportBounds { 71, 0, std::nullopt };
    }
};

void configure (Cutter& cutter)
{
    cutter.prepare (rate);
    CutParameters p;
    p.minPhraseBars = p.maxPhraseBars = 2;
    p.minPan = p.maxPan = 0;
    p.minCents = p.maxCents = 0;
    p.stutterChance = 0;
    cutter.setParameters (p);
}

StereoFrame tick (Cutter& cutter, int frame)
{
    auto l = .5f, r = .25f;
    const auto beat = frame / 4000.0;
    const auto bar = static_cast<std::int64_t> (beat / 4.0);
    cutter.process(&l, &r, 1, {120, 4}, {bar, beat - static_cast<double>(bar) * 4.0});
    return {l,r};
}
}

TEST_CASE ("Tape zero endpoints stop instead of passing held source DC", "[fracture][integration]")
{
    Cutter cutter;
    configure (cutter);
    OnsetDetector detector;
    Bounds bounds;
    cutter.setTransformSource (detector,bounds);
    FractureParameters p;
    p.procedure = FractureProcedure::tapeCut;
    p.tape.startSpeed = p.tape.endSpeed = 0;
    cutter.setFracture (p);
    double energy = 0;
    for (int i=0;i<4000;++i)
    {
        const auto output=tick(cutter,i);
        energy += output.left*output.left+output.right*output.right;
    }
    REQUIRE (energy == 0);
    REQUIRE (cutter.fractureDiagnostics().family == FractureProcedure::tapeCut);
    REQUIRE (cutter.fractureDiagnostics().cutsAdmitted == 1);
    REQUIRE (cutter.fractureDiagnostics().tapeSpeed == 0);
}

TEST_CASE ("Fracture phrase ranges accept independently automated reversed bounds", "[fracture][integration][phrase-bounds]")
{
    for (auto layout : {FractureParameters::Tape::Layout::cycle, FractureParameters::Tape::Layout::stops}) {
        Cutter ordered, reversed;
        configure (ordered);
        configure (reversed);
        FractureParameters fracture;
        fracture.procedure = FractureProcedure::tapeCut;
        fracture.tape.layout = layout;
        ordered.setFracture (fracture);
        reversed.setFracture (fracture);
        for (int maximum : { 2, 8 })
        {
            CutParameters common;
            common.minPhraseBars = 1;
            common.maxPhraseBars = maximum;
            ordered.setParameters (common);
            std::swap (common.minPhraseBars, common.maxPhraseBars);
            reversed.setParameters (common);
            bool reachedMinimum = false, reachedMaximum = false;
            for (std::uint32_t seed = 1; seed <= 64; ++seed)
            {
                ordered.reset();
                reversed.reset();
                ordered.setSeed (seed);
                reversed.setSeed (seed);
                tick (ordered, 0);
                tick (reversed, 0);
                INFO (seed);
                REQUIRE (reversed.phraseBarCount() == ordered.phraseBarCount());
                reachedMinimum |= ordered.phraseBarCount() == 1;
                reachedMaximum |= ordered.phraseBarCount() == maximum;
            }
            REQUIRE (reachedMinimum);
            REQUIRE (reachedMaximum);
        }
    }
}

TEST_CASE("Tape starts each cut on its own grid frame, including the first Live callback",
          "[fracture][tape][integration]") {
    Cutter cutter;
    configure(cutter);
    OnsetDetector detector;
    Bounds bounds;
    cutter.setTransformSource(detector, bounds);
    FractureParameters p;
    p.procedure = FractureProcedure::tapeCut;
    p.tape.cycle = FractureParameters::Tape::Cycle::halfBeat;
    cutter.setFracture(p);
    cutter.setFadeMilliseconds(0);
    // Four different attacks, two per beat: each cut replays the bar's first.
    constexpr float first = .125f;
    for (int n = 0; n < 8000; ++n) {
        const int age = n % 2000;
        float l = age < 32 ? static_cast<float>(1 + n / 2000) * first : 0.0f, r = -l;
        cutter.process(&l, &r, 1, {120, 4}, {0, n / 4000.0});
        if (age == 0) {
            CAPTURE(n);
            const auto started = static_cast<std::uint64_t>(1 + n / 2000);
            REQUIRE(cutter.fractureDiagnostics().state == FractureState::playing);
            REQUIRE(cutter.fractureDiagnostics().source.firstFrame == 0);
            REQUIRE(cutter.fractureDiagnostics().cutsAdmitted == started);
            REQUIRE(cutter.impact().diagnostics().cutsStarted == started);
            REQUIRE(l == first);
            REQUIRE(r == -first);
        }
    }
}

TEST_CASE("The Grain effect plays each new hit on its own grid frame, from the first Live callback",
          "[print][grain][integration]") {
    Cutter cutter;
    cutter.prepare(rate);
    auto p = lc::Params::defaults();
    // Phrase with no edits: Grain's figure is all that changes the track.
    p.set(lc::ParamId::gesture, 1);
    p.set(lc::ParamId::macro1, 0);
    p.set(lc::ParamId::grainMix, 1);
    p.set(lc::ParamId::grainActivity, .5f);
    apply(cutter, settingsFrom(p));
    // Four different attacks, two per beat, as Activity's half strikes them. Playing a beat's first hit twice, or a
    // hit a frame late, is audible here.
    for (int n = 0; n < 8000; ++n) {
        const float hit = static_cast<float>(1 + n / 2000) * .125f;
        float l = n % 2000 < 32 ? hit : 0.0f, r = -l;
        cutter.process(&l, &r, 1, {120, 4}, {0, n / 4000.0});
        if (n % 2000 == 0) {
            CAPTURE(n);
            CHECK(std::abs(l - hit) < 1e-6f);
            CHECK(std::abs(r + hit) < 1e-6f);
        }
    }
}

TEST_CASE("Live Tape reverses only the subdivision it has already captured", "[fracture][tape][integration]") {
    Cutter cutter;
    configure(cutter);
    OnsetDetector detector;
    Bounds bounds;
    cutter.setTransformSource(detector, bounds);
    FractureParameters p;
    p.procedure = FractureProcedure::tapeCut;
    p.tape.cycle = FractureParameters::Tape::Cycle::halfBeat;
    p.tape.startSpeed = p.tape.endSpeed = 1;
    cutter.setFracture(p);
    cutter.setFadeMilliseconds(0);
    cutter.setTransforms({false, 6, 1});
    for (int n = 0; n < 4000; ++n) {
        float l = static_cast<float>(n) / 4096, r = -l;
        cutter.process(&l, &r, 1, {120, 4}, {0, n / 4000.0});
        const float expected = static_cast<float>(n < 2000 ? n : 3999 - n) / 4096;
        REQUIRE(l == expected);
        REQUIRE(r == -expected);
    }
    CHECK(cutter.transformStats().reversed == 1);
    lc::PhraseReport report;
    cutter.reportPhrase(report);
    REQUIRE(report.cutCount >= 2);
    CHECK((report.cuts[0].flags & lc::kCutLive) != 0);
    CHECK((report.cuts[1].flags & lc::kCutLive) == 0);
    CHECK((report.cuts[1].flags & lc::kCutReversed) != 0);
    CHECK(report.cuts[1].source == 0.0f);
}

TEST_CASE ("Fracture cannot invent missing transport source context", "[fracture][integration]")
{
    Cutter cutter;
    configure(cutter);
    FractureParameters p;
    p.procedure = FractureProcedure::tapeCut;
    cutter.setFracture(p);
    for(int i=0;i<1000;++i)
    {
        const auto output=tick(cutter,i);
        REQUIRE(output.left==0);
        REQUIRE(output.right==0);
    }
    REQUIRE(cutter.fractureDiagnostics().state==FractureState::contextUnavailable);
    REQUIRE(cutter.fractureDiagnostics().cutsAdmitted==0);
}

TEST_CASE ("Frequency ring path changes the Classic wet chain", "[fracture][integration]")
{
    Cutter dry,wet;
    configure(dry);
    configure(wet);
    FrequencyParameters p;
    p.enabled=true;
    p.rateHz=137;
    wet.setFrequency(p);
    double difference=0;
    for(int i=0;i<4000;++i)
    {
        const auto a=tick(dry,i),b=tick(wet,i);
        difference += std::abs(a.left-b.left)+std::abs(a.right-b.right);
    }
    REQUIRE(difference>100);
}

TEST_CASE ("Classic family and disabled Frequency preserve exact old output", "[fracture][integration]")
{
    Cutter old,current;
    configure(old);
    configure(current);
    FractureParameters p;
    p.activity=1;
    p.grain.sizeMs=160;
    p.tape.startSpeed=0;
    current.setFracture(p);
    FrequencyParameters f;
    f.rateHz=-2000;
    current.setFrequency(f);
    for(int i=0;i<20000;++i)
    {
        const auto a=tick(old,i),b=tick(current,i);
        REQUIRE(a.left==b.left);
        REQUIRE(a.right==b.right);
    }
}

TEST_CASE ("Fracture retains source identity after original context metadata retires", "[fracture][integration][retirement]")
{
    struct RetiringBounds final : Cutter::SourceContext
    {
        std::int64_t retired=0;
        std::optional<Cutter::TransportBounds>
        sourceBoundsAt(std::int64_t frame) const noexcept HBA_NONBLOCKING override {
            if(frame<retired) return std::nullopt;
            return Cutter::TransportBounds{71,0,std::nullopt};
        }
    };
    for (auto layout : {FractureParameters::Tape::Layout::cycle, FractureParameters::Tape::Layout::stops}) {
        Cutter cutter;
        configure(cutter);
        OnsetDetector detector;
        RetiringBounds bounds;
        cutter.setTransformSource(detector,bounds);
        FractureParameters p;
        p.procedure = FractureProcedure::tapeCut;
        p.tape.layout = layout;
        cutter.setFracture(p);
        double energy=0;
        for(int i=0;i<3500;++i)
        {
            bounds.retired=i;
            const auto output=tick(cutter,i);
            energy+=output.left*output.left+output.right*output.right;
        }
        REQUIRE(cutter.fractureDiagnostics().source.firstFrame==0);
        REQUIRE(cutter.fractureDiagnostics().transportEpoch==71);
        REQUIRE(cutter.fractureDiagnostics().state==FractureState::playing);
        REQUIRE(cutter.fractureDiagnostics().cutsAdmitted==1);
        REQUIRE(energy>1);
    }
}

TEST_CASE ("Tape Alternate continues across one-cut phrases and resets on seek", "[fracture][integration][alternate]")
{
    Cutter cutter;
    configure(cutter);
    CutParameters common;
    common.minPhraseBars=common.maxPhraseBars=1;
    common.minPan=common.maxPan=0;
    cutter.setParameters(common);
    OnsetDetector detector;
    Bounds bounds;
    cutter.setTransformSource(detector,bounds);
    FractureParameters p;
    p.procedure=FractureProcedure::tapeCut;
    p.tape.cycle=FractureParameters::Tape::Cycle::fourBeats;
    p.tape.alternate=true;
    cutter.setFracture(p);
    for(int i=0;i<=32000;++i)
    {
        tick(cutter,i);
        if(i==0 || i==32000) REQUIRE(cutter.fractureDiagnostics().tapeSpeed==1);
        if(i==16000) REQUIRE(cutter.fractureDiagnostics().tapeSpeed==0);
    }
    cutter.resetRendering();
    auto l=.5f,r=.25f;
    cutter.process(&l,&r,1,{120,4},{0,0});
    REQUIRE(cutter.fractureDiagnostics().tapeSpeed==1);
}

namespace
{
struct Trace
{
    std::vector<float> left,right;
    std::vector<double> envelope,repeat;
    std::vector<std::uint64_t> cuts;
    std::size_t allocations=0;
};

Trace renderTrace(FractureParameters::Tape::Layout layout, int chunk, bool preserveOriginalContexts) {
    constexpr int length=30000;
    Cutter cutter;
    configure(cutter);
    cutter.setSwing(75);
    FractureParameters p;
    p.procedure = FractureProcedure::tapeCut;
    p.tape.alternate=true;
    p.tape.layout = layout;
    p.tape.stopDensity = 4;
    cutter.setFracture(p);
    ImpactParameters impact;
    impact.attackMs=0;
    impact.decayMs=100;
    impact.filter.enabled=true;
    impact.filter.cutoffHz=1000;
    cutter.setImpact(impact);
    FrequencyParameters frequency;
    frequency.enabled=true;
    frequency.chance=.43f;
    frequency.envelopeHz=83;
    frequency.repeatHz=-37;
    cutter.setFrequency(frequency);
    OnsetDetector detector;
    struct EpochBounds final:Cutter::SourceContext
    {
        std::int64_t first=0;
        std::uint64_t epoch=71;
        std::optional<Cutter::TransportBounds>
        sourceBoundsAt(std::int64_t frame) const noexcept HBA_NONBLOCKING override {
            if(frame<first) return std::nullopt;
            return Cutter::TransportBounds{epoch,first,std::nullopt};
        }
    } bounds;
    cutter.setTransformSource(detector,bounds);
    Trace trace;
    trace.left.resize(length);
    trace.right.resize(length);
    trace.envelope.resize(length);
    trace.repeat.resize(length);
    trace.cuts.resize(length);
    const auto beatAt=[](int frame)
    {
        if(frame<10000) return frame/4000.0;
        if(frame<22000) return 2.5+(frame-10000)*83.0/60/rate;
        return .75+(frame-22000)*83.0/60/rate;
    };
    testing::AllocationCounter counter;
    auto frame=0;
    while(frame<length)
    {
        if(frame==22000) { bounds.first=frame; ++bounds.epoch; }
        const auto event=frame<10000?10000:(frame<22000?22000:length);
        const auto contextEnd=std::min(event,frame+(preserveOriginalContexts?137:chunk));
        const auto beats=beatAt(frame);
        const auto bar=static_cast<std::int64_t>(std::floor(beats/4));
        cutter.beginRenderContext({frame<10000?120.0:83.0,4},{bar,beats-static_cast<double>(bar)*4},frame,0,nullptr);
        while(frame<contextEnd)
        {
            const auto end=std::min(contextEnd,frame+chunk);
            while(frame<end)
            {
                float left=static_cast<float>(.4*std::sin(frame*.17)),right=static_cast<float>(.3*std::cos(frame*.13));
                if(!cutter.ingestInputFrame(frame,{left,right})) throw std::runtime_error("trace ingestion failure");
                cutter.renderOne(frame,left,right,0,nullptr);
                const auto i=static_cast<std::size_t>(frame);
                trace.left[i]=left;
                trace.right[i]=right;
                trace.envelope[i]=cutter.impact().diagnostics().envelope;
                trace.repeat[i]=cutter.impact().diagnostics().repeatProgress;
                trace.cuts[i] = cutter.impact().diagnostics().cutsStarted;
                ++frame;
            }
        }
        cutter.endRenderContext(0,nullptr);
    }
    trace.allocations=counter.count();
    return trace;
}
}

TEST_CASE("Fracture exact audio survives output partition with original contexts fixed","[fracture][integration][partition]")
{
    for (auto layout : {FractureParameters::Tape::Layout::cycle, FractureParameters::Tape::Layout::stops}) {
        const auto expected = renderTrace(layout, 1, true);
        REQUIRE(expected.allocations==0);
        for(int chunk:{7,137,512})
        {
            const auto actual = renderTrace(layout, chunk, true);
            REQUIRE(actual.allocations==0);
            REQUIRE(actual.left==expected.left);
            REQUIRE(actual.right==expected.right);
            REQUIRE(actual.cuts == expected.cuts);
            REQUIRE(actual.envelope==expected.envelope);
        }
    }
}

TEST_CASE("Fracture onset clock is independent of host contexts through tempo and seek","[fracture][integration][schedule]")
{
    for (auto layout : {FractureParameters::Tape::Layout::cycle, FractureParameters::Tape::Layout::stops}) {
        const auto expected = renderTrace(layout, 1, false);
        for(int chunk:{7,137,512})
        {
            const auto actual = renderTrace(layout, chunk, false);
            REQUIRE(actual.cuts == expected.cuts);
            REQUIRE(actual.envelope==expected.envelope);
            REQUIRE(actual.repeat==expected.repeat);
        }
    }
}

namespace
{
// FNV-1a over the raw bytes of each float.
struct Fnv1a
{
    std::uint64_t value=UINT64_C(0xcbf29ce484222325);
    void add(float sample)
    {
        const auto bits=std::bit_cast<std::uint32_t>(sample);
        for(int shift=0;shift<32;shift+=8)
        {
            value^=(bits>>shift)&0xffu;
            value*=UINT64_C(0x100000001b3);
        }
    }
};

// Six bars at 8 kHz and 120 bpm of a fixed stereo input, in 333-frame host
// buffers, through a Classic Fracture family with the page's pan spread and a
// 3 ms fade.
std::uint64_t classicFractureHash(const FractureParameters& fracture)
{
    Cutter cutter;
    cutter.prepare(rate);
    CutParameters p;
    p.minPhraseBars=1;
    p.maxPhraseBars=3;
    p.minCents=-300;
    p.maxCents=200;
    cutter.setParameters(p);
    cutter.setSeed(17);
    cutter.setFadeMilliseconds(3);
    cutter.setFracture(fracture);
    OnsetDetector detector;
    Bounds bounds;
    cutter.setTransformSource(detector,bounds);
    Fnv1a hash;
    std::array<float,333> left{},right{};
    for(int frame=0;frame<96000;frame+=333)
    {
        const auto count=std::min(333,96000-frame);
        for(int i=0;i<count;++i)
        {
            left[static_cast<std::size_t>(i)]=testing::portableSignal(frame+i,0);
            right[static_cast<std::size_t>(i)]=testing::portableSignal(frame+i,1);
        }
        const auto beat=frame/4000.0;
        const auto bar=static_cast<std::int64_t>(beat/4.0);
        cutter.process(left.data(),right.data(),count,{120,4},{bar,beat-static_cast<double>(bar)*4.0});
        for(int i=0;i<count;++i)
        {
            hash.add(left[static_cast<std::size_t>(i)]);
            hash.add(right[static_cast<std::size_t>(i)]);
        }
    }
    REQUIRE(cutter.error()==Cutter::Error::none);
    return hash.value;
}
}

TEST_CASE("Classic Fracture is deterministic across runs", "[fracture][integration][pinned]") {
    FractureParameters tape;
    tape.procedure=FractureProcedure::tapeCut;
    const auto h0 = classicFractureHash(tape);
    CHECK(h0 == classicFractureHash(tape));
    tape.tape.curve=FractureParameters::Tape::Curve::linear;
    tape.tape.alternate=true;
    tape.tape.cycle=FractureParameters::Tape::Cycle::halfBeat;
    const auto h1 = classicFractureHash(tape);
    CHECK(h1 == classicFractureHash(tape));
    CHECK(h1 != h0);
    tape.tape.startSpeed=.8f;
    tape.tape.endSpeed=.2f;
    tape.tape.curve=FractureParameters::Tape::Curve::smooth;
    tape.tape.cycle=FractureParameters::Tape::Cycle::fourBeats;
    const auto h2 = classicFractureHash(tape);
    CHECK(h2 == classicFractureHash(tape));
    CHECK(h2 != h1);
    FractureParameters stops;
    stops.procedure = FractureProcedure::tapeCut;
    stops.tape.layout = FractureParameters::Tape::Layout::stops;
    stops.tape.stopDensity = 4;
    const auto h3 = classicFractureHash(stops);
    CHECK(h3 == classicFractureHash(stops));
    CHECK(h3 != h0);
}

namespace
{
// Classic Tape (0, 1), CutProc11 under the Grain effect (2), the pad's Cut, Bounce, Glitch, Suction, Filter
// and Tape (3 to 8), Classic's CutProc11, WarpCut, SQPusher and Bounce (9 to 12),
// and the pad's Rush (13) through a restart, an idle toggle and two tempo changes,
// at a tempo whose bars aren't whole samples.
std::uint64_t pinnedEventHash (int which)
{
    constexpr double hashRate = 44100.0;
    Cutter cutter;
    cutter.prepare(hashRate);
    OnsetDetector detector;
    struct EpochBounds final : Cutter::SourceContext
    {
        std::uint64_t epoch = 3;
        std::optional<Cutter::TransportBounds>
        sourceBoundsAt(std::int64_t frame) const noexcept HBA_NONBLOCKING override {
            if (frame < 0)
                return std::nullopt;
            return Cutter::TransportBounds { epoch, 0, std::nullopt };
        }
    } bounds;
    // Attack Align and Reverse (14, 15) read a prepared detector, fed each buffer before the cutter.
    const auto analysed = which == 14 || which == 15;
    if (analysed)
    {
        detector.prepare(hashRate, 8192, 3.0);
        bounds.epoch = detector.epoch();
    }
    cutter.setTransformSource (detector, bounds);
    if (which < 3)
    {
        CutParameters p;
        p.minPhraseBars = 1;
        p.maxPhraseBars = 3;
        p.minCents = -300;
        p.maxCents = 200;
        cutter.setParameters (p);
        cutter.setSeed (29);
        cutter.setFadeMilliseconds (2);
        FractureParameters f;
        if (which == 2)
            cutter.setPrint({.grainMix = 1.0f});
        else
            f.procedure = FractureProcedure::tapeCut;
        if (which == 1)
        {
            f.tape.curve = FractureParameters::Tape::Curve::linear;
            f.tape.alternate = true;
            f.tape.cycle = FractureParameters::Tape::Cycle::halfBeat;
            f.tape.startSpeed = .9f;
            f.tape.endSpeed = .1f;
        }
        cutter.setFracture (f);
    }
    else if (which < 9 || which == 13 || which == 16)
    {
        using testing::TestProgram;
        const TestProgram programs[]{TestProgram::cut,     TestProgram::bounce, TestProgram::glitch,
                                     TestProgram::suction, TestProgram::filter, TestProgram::tape};
        const auto m = testing::testProgram(which == 13   ? TestProgram::rush
                                            : which == 16 ? TestProgram::loops
                                                          : programs[which - 3],
                                            .3f, .75f);
        cutter.setProcedure (m.procedure);
        cutter.setUnitsPerBar (m.unitsPerBar);
        cutter.setSeed (m.seed);
        cutter.setParameters (m.cut);
        cutter.setCrusher (m.crusher);
        cutter.setImpact (m.impact);
        cutter.setFracture (m.fracture);
    }
    else if (analysed)
    {
        // Classic CutProc11 and WarpCut with Attack Align and Reverse, pitched and panned, at a 2 ms fade.
        CutParameters p;
        p.minPhraseBars = 1;
        p.maxPhraseBars = 2;
        p.minCents = -400;
        p.maxCents = 300;
        p.minPan = -.6f;
        p.maxPan = .5f;
        p.maxRepeats = 3;
        cutter.setProcedure (which == 14 ? Procedure::cutProc11 : Procedure::warpCut);
        cutter.setUnitsPerBar (16);
        cutter.setSeed (43);
        cutter.setParameters (p);
        cutter.setFadeMilliseconds (2.0);
        cutter.setTransforms (which == 14 ? Cutter::TransformParameters { true, 6.0, .5 } : Cutter::TransformParameters { true, 3.0, 1.0 });
    }
    else
    {
        // Classic's four procedures, pitched, panned and scaled, at fades of 0 and 2 ms.
        CutParameters p;
        p.minPhraseBars = 1;
        p.maxPhraseBars = 2;
        p.minCents = -400;
        p.maxCents = 300;
        p.minPan = -.6f;
        p.maxPan = .5f;
        p.minAmp = .4f;
        p.maxRepeats = 3;
        p.straight = which == 11;
        cutter.setProcedure (static_cast<Procedure> (which - 9));
        cutter.setUnitsPerBar (which == 10 ? 8 : 16);
        cutter.setSeed (41);
        cutter.setParameters (p);
        cutter.setFadeMilliseconds (which % 2 == 0 ? 2.0 : 0.0);
    }
    std::uint64_t hash = UINT64_C (0xcbf29ce484222325);
    const auto add = [&hash] (float sample)
    {
        const auto bits = std::bit_cast<std::uint32_t> (sample);
        for (int shift = 0; shift < 32; shift += 8)
        {
            hash ^= (bits >> shift) & 0xffu;
            hash *= UINT64_C (0x100000001b3);
        }
    };
    // Ten bars of 4/4 from 97 bpm, a bar of fractional samples, with a restart, an
    // idle toggle and two tempo changes, in 512-frame host buffers.
    double beats = 0.0, bpm = 97.0;
    std::int64_t frame = 0;
    std::array<float, 512> left {}, right {};
    bool restarted = false, idled = false, resumed = false, faster = false, slower = false;
    while (beats < 40.0)
    {
        for (std::size_t i = 0; i < left.size(); ++i)
        {
            left[i] = testing::portableSignal (frame + static_cast<std::int64_t> (i), 0);
            right[i] = testing::portableSignal (frame + static_cast<std::int64_t> (i), 1);
        }
        if (analysed)
            for (std::size_t i = 0; i < left.size(); ++i)
            {
                // Bursts every 16th, an exact power-of-two gain apart, give the detector attacks.
                if ((frame + static_cast<std::int64_t> (i)) / 3409 % 2 == 1)
                {
                    left[i] *= .125f;
                    right[i] *= .125f;
                }
            }
        if (analysed)
            for (std::size_t i = 0; i < left.size(); ++i)
                detector.process (frame + static_cast<std::int64_t> (i), left[i], right[i]);
        const auto bar = static_cast<std::int64_t> (std::floor (beats / 4.0));
        cutter.process (left.data(), right.data(), 512, { bpm, 4.0 }, { bar, beats - 4.0 * static_cast<double> (bar) });
        for (std::size_t i = 0; i < left.size(); ++i)
        {
            add (left[i]);
            add (right[i]);
        }
        frame += 512;
        beats += 512.0 * bpm / 60.0 / hashRate;
        if (! restarted && beats > 9.3) { cutter.restartAtNextUnit(); restarted = true; }
        if (! idled && beats > 16.4) { cutter.setIdle (true); idled = true; }
        if (! resumed && beats > 18.5) { cutter.setIdle (false); resumed = true; }
        if (! faster && beats > 24.7) { bpm = 103.0; faster = true; }
        if (! slower && beats > 33.2) { bpm = 91.0; slower = true; }
    }
    if (analysed)
    {
        // The pin covers transforms that were applied, not only ones that were refused.
        REQUIRE (cutter.transformStats().attackAligned > 0);
        REQUIRE (cutter.transformStats().reversed > 0);
    }
    return hash;
}
} // namespace

TEST_CASE("Classic Fracture and the built programs are deterministic through restarts, idle and tempo changes",
          "[fracture][integration][pinned]") {
    for(int which=0;which<17;++which)
    {
        CAPTURE(which);
        const auto a = pinnedEventHash(which);
        const auto b = pinnedEventHash(which);
        CHECK(a == b);
    }
}

TEST_CASE("Performance keeps the clean beats intact and plays the sixteen forecast moves",
          "[performance][integration]") {
    ForecastInput in;
    in.sampleRate = rate;
    in.params.set(lc::ParamId::gesture, 2);
    in.params.set(lc::ParamId::macro1, 1);
    in.params.set(lc::ParamId::macro2, 0);
    in.params.set(lc::ParamId::macro3, .7f);
    in.params.set(lc::ParamId::macro4, .8f);
    const auto forecast = forecastPhrase(in);
    REQUIRE(forecast.bars == 4);
    REQUIRE(forecast.blockCount == 16);
    Cutter cutter;
    cutter.prepare(rate);
    apply(cutter, settingsFrom(in.params));
    constexpr int beatFrames = 4000;
    std::vector<float> left(16 * beatFrames);
    for (std::size_t i = 0; i < left.size(); ++i)
        left[i] = static_cast<float>(.5 * std::sin(.03 * static_cast<double>(i)) *
                                     std::exp(-.001 * static_cast<double>(i % beatFrames)));
    auto right = left;
    const auto dry = left;
    cutter.process(left.data(), right.data(), static_cast<int>(left.size()), {120, 4}, {0, 0});
    lc::PhraseReport actual;
    cutter.reportPhrase(actual);
    REQUIRE(actual.blockCount == 16);
    int clean = 0, changed = 0;
    for (std::size_t i = 0; i < 16; ++i) {
        CAPTURE(i);
        const auto& block = actual.blocks[i];
        REQUIRE(block.performanceBeat == static_cast<int>(i));
        REQUIRE(block.gesture == forecast.blocks[i].gesture);
        REQUIRE(block.variant == forecast.blocks[i].variant);
        REQUIRE(block.x == forecast.blocks[i].x);
        REQUIRE(block.y == forecast.blocks[i].y);
        const auto at = static_cast<std::ptrdiff_t>(i * beatFrames);
        const bool same = std::equal(left.begin() + at, left.begin() + at + beatFrames, dry.begin() + at);
        if (block.gesture == 0) {
            REQUIRE(same);
            ++clean;
        } else if (!same) {
            ++changed;
        }
    }
    REQUIRE(clean >= 4);
    REQUIRE(changed > 0);
    REQUIRE(cutter.fractureDiagnostics().cutsAdmitted == 0);
}

TEST_CASE("Pinned Flip reshuffles just its beat without starting a grain voice", "[performance][integration]") {
    constexpr int beatFrames = 3500; // a quarter of a 7/8 bar at 120 bpm
    constexpr int frames = beatFrames * 4;
    const auto render = [](int block, bool ahead) {
        Cutter cutter;
        cutter.prepare(rate, ahead ? frames : 0);
        OnsetDetector detector;
        Bounds bounds;
        cutter.setTransformSource(detector, bounds);
        ModulationRuntime runtime;
        runtime.prepare(rate);
        cutter.setBlockSettingsSource(&runtime);
        auto params = lc::Params::defaults();
        params.set(lc::ParamId::gesture, 1);
        params.set(lc::ParamId::macro1, 0);
        params.set(pinId(1), static_cast<float>(encodePin({true, Gesture::flip, 1, 1, 1, false})));
        runtime.setParams(params);
        std::vector<float> signal(frames);
        for (int i = 0; i < frames; ++i)
            signal[static_cast<std::size_t>(i)] =
                static_cast<float>(.4 * std::sin(.031 * i) + .05 * std::cos(.147 * i));
        const auto dry = signal;
        if (ahead)
            for (int i = 0; i < frames; ++i) {
                const auto input = dry[static_cast<std::size_t>(i)];
                if (!cutter.ingestInputFrame(i, {input, -input}))
                    throw std::runtime_error("Studio pre-roll");
            }
        const Timing timing{120, 3.5};
        testing::AllocationCounter counter;
        for (int at = 0; at < frames; at += block) {
            const int n = std::min(block, frames - at);
            const double ppq = at / 4000.0;
            const Position position{0, ppq};
            runtime.beginBlock({ppq, position, timing, at}, cutter);
            apply(cutter, runtime.settings());
            cutter.beginRenderContext(timing, position, at, 0, nullptr);
            for (int i = 0; i < n; ++i) {
                auto& left = signal[static_cast<std::size_t>(at + i)];
                float right = -left;
                if (!ahead && !cutter.ingestInputFrame(at + i, {left, right}))
                    throw std::runtime_error("Live input");
                cutter.renderOne(at + i, left, right, i, nullptr);
            }
            cutter.endRenderContext(n, nullptr);
        }
        REQUIRE(counter.count() == 0);
        REQUIRE(cutter.fractureDiagnostics().cutsAdmitted == 0);
        CHECK(cutter.fractureDiagnostics().family == FractureProcedure::classic);
        CHECK(std::equal(signal.begin(), signal.begin() + beatFrames, dry.begin()));
        CHECK_FALSE(std::equal(signal.begin() + beatFrames, signal.begin() + 2 * beatFrames, dry.begin() + beatFrames));
        CHECK(std::equal(signal.begin() + 2 * beatFrames, signal.end(), dry.begin() + 2 * beatFrames));
        return signal;
    };
    REQUIRE(render(137, false) == render(512, true));
}

TEST_CASE("The performance records automated coordinates once per beat", "[performance][integration]") {
    Cutter cutter;
    cutter.prepare(rate);
    ModulationRuntime runtime;
    runtime.prepare(rate);
    cutter.setBlockSettingsSource(&runtime);
    auto params = lc::Params::defaults();
    params.set(lc::ParamId::gesture, static_cast<float>(Gesture::bounce) + 1);
    params.set(lc::ParamId::macro1, 1);
    std::array<float, 2000> l{}, r{};
    for (int half = 0; half < 8; ++half) {
        params.set(lc::ParamId::macro3, .125f * static_cast<float>(half));
        params.set(lc::ParamId::seed, static_cast<float>(1 + half));
        runtime.setParams(params);
        const Position position{0, .5 * half};
        runtime.beginBlock({position.beatsIntoBar, position, {120, 4}, 2000 * half}, cutter);
        apply(cutter, runtime.settings());
        cutter.process(l.data(), r.data(), 2000, {120, 4}, position);
    }
    lc::PhraseReport report;
    cutter.reportPhrase(report);
    REQUIRE(report.blockCount == 4);
    CHECK(cutter.phraseProcedure() == static_cast<std::uint8_t>(lc::Procedure::bounce));
    CHECK(cutter.activeSeed() == 7);
    CHECK(report.blocks[1].x == .25f);
    CHECK(report.blocks[2].x == .5f);
    CHECK(report.blocks[3].x == .75f);
}

TEST_CASE("A Tape gesture releases on the actual bar line through swing or a tempo change",
          "[performance][integration]") {
    for (const bool swung : {true, false}) {
        CAPTURE(swung);
        Cutter cutter;
        cutter.prepare(rate);
        auto p = lc::Params::defaults();
        p.set(lc::ParamId::gesture, 1);
        p.set(lc::ParamId::macro1, 0);
        p.set(lc::ParamId::swing, swung ? .75f : .5f);
        p.set(pinId(3), static_cast<float>(encodePin({true, Gesture::tape, 1, 1, 0, true})));
        apply(cutter, settingsFrom(p));
        // 7/8: the swung fourth cell starts at 2.8125 quarters. 4/4: slow the last eighth to 80 bpm.
        constexpr int first = 14000;
        std::vector<float> l(swung ? first : first + 3000);
        for (std::size_t i = 0; i < l.size(); ++i)
            l[i] = static_cast<float>(.5 * std::sin(.091 * static_cast<double>(i)));
        auto r = l;
        const auto dry = l;
        cutter.process(l.data(), r.data(), first, {120, swung ? 3.5 : 4.0}, {0, 0});
        if (!swung)
            cutter.process(l.data() + first, r.data() + first, 3000, {80, 4}, {0, 3.5});
        CHECK_FALSE(std::equal(l.end() - 100, l.end(), dry.end() - 100));
        CHECK(l.back() == dry.back());
    }
}

namespace {
double samplerError(const std::vector<float>& before, const std::vector<float>& wet, unsigned fs) {
    constexpr unsigned clock = 12000;
    const auto hold = fs / clock;
    const auto coeffs = hba::dsp::BiquadCoefs::lowpass(3600, .62, fs);
    hba::dsp::BiquadState lp;
    double peak = 0;
    for (std::size_t i = 0; i < wet.size(); ++i) {
        if (!std::isfinite(wet[i]))
            throw std::runtime_error("Sampler returned a nonfinite sample");
        const double input = before[(i / hold) * hold];
        const double expected = lp.process(coeffs, std::round(std::clamp(input, -1., 1.) * 2048.) / 2048.);
        if (i >= fs / 200) // after the mix ramp
            peak = std::max(peak, std::abs(expected - wet[i]));
    }
    return peak;
}
} // namespace

TEST_CASE("Sampler and Grain process the resequenced wet signal independently", "[print][integration]") {
    constexpr int n = 48000;
    constexpr double fs = 48000;
    std::vector<float> source(n);
    for (int i = 0; i < n; ++i)
        source[static_cast<std::size_t>(i)] = static_cast<float>(.4 * std::sin(.157 * i) + .08 * std::sin(.59 * i));
    auto render = [&](float grain, float sampler, float clock) {
        Cutter cutter;
        cutter.prepare(fs);
        auto p = lc::Params::defaults();
        p.set(lc::ParamId::gesture, 1);
        p.set(lc::ParamId::macro1, 0);
        p.set(pinId(1), static_cast<float>(encodePin({true, Gesture::flip, .58f, .6f, 1, false})));
        p.set(lc::ParamId::grainMix, grain);
        p.set(lc::ParamId::samplerMix, sampler);
        p.set(lc::ParamId::samplerClock, clock);
        apply(cutter, settingsFrom(p));
        auto left = source, right = source;
        testing::AllocationCounter allocations;
        cutter.process(left.data(), right.data(), n, {120, 4}, {0, 0});
        REQUIRE(allocations.count() == 0);
        REQUIRE(cutter.error() == Cutter::Error::none);
        if (grain == 0)
            CHECK(left == right);
        return left;
    };
    const auto edits = render(0, 0, 8000);
    CHECK(std::equal(edits.begin(), edits.begin() + 24000, source.begin()));
    CHECK_FALSE(std::equal(edits.begin() + 24000, edits.end(), source.begin() + 24000));
    const auto texture = render(1, 0, 8000);
    CHECK(std::equal(texture.begin(), texture.begin() + 384, source.begin()));
    CHECK_FALSE(std::equal(texture.begin() + 4000, texture.end(), source.begin() + 4000));
    // At 12 kHz a 48 kHz host holds each 12-bit stereo sample for exactly four frames.
    for (float grain : {0.f, 1.f}) {
        const auto wet = render(grain, 1, 12000);
        const auto& before = grain > 0 ? texture : edits;
        CHECK(samplerError(before, wet, 48000) < 1e-6);
    }
}

TEST_CASE("Every procedure feeds its edited output through the same sampler", "[print][integration]") {
    constexpr int fs = 24000;
    for (int mode = 0; mode <= static_cast<int>(lc::Procedure::tape); ++mode) {
        CAPTURE(mode);
        const auto render = [mode](float mix) {
            Cutter cutter;
            cutter.prepare(fs);
            OnsetDetector detector;
            Bounds bounds;
            cutter.setTransformSource(detector, bounds);
            auto p = lc::Params::defaults();
            p.set(lc::ParamId::procedure, static_cast<float>(mode));
            p.set(lc::ParamId::samplerMix, mix);
            p.set(lc::ParamId::samplerClock, 12000);
            apply(cutter, settingsFrom(p));
            std::vector<float> l(fs * 2);
            for (std::size_t i = 0; i < l.size(); ++i)
                l[i] = static_cast<float>(.35 * std::sin(.013 * static_cast<double>(i)) +
                                          .16 * std::cos(.72 * static_cast<double>(i)));
            auto r = l;
            cutter.process(l.data(), r.data(), static_cast<int>(l.size()), {120, 4}, {0, 0});
            REQUIRE(cutter.error() == Cutter::Error::none);
            return l;
        };
        const auto edits = render(0), wet = render(1);
        CHECK(samplerError(edits, wet, fs) < 1e-6);
    }
}

TEST_CASE("Print mixes ramp in and out and leave no old samples after bypass", "[print]") {
    PrintEffects fx;
    fx.prepare(48000);
    PrintParameters p;
    p.samplerClock = 8000;
    p.samplerMix = 1;
    p.grainMix = 1;
    fx.setParameters(p);
    bool ok = true;
    float first = 0, switchedOff = 0, after = 0;
    for (int i = 0; i < 4000; ++i) {
        if (i == 2000)
            fx.setParameters({});
        float l = i < 2000 ? .5f : 0.f;
        float r = -l;
        ok &= fx.process(l, r, {}, 1, 0, i / 24000., 1. / 24000, 4.);
        if (i == 0)
            first = l;
        if (i == 2000)
            switchedOff = l;
        if (i >= 2200)
            after = std::max(after, std::abs(l));
    }
    REQUIRE(ok);
    CHECK(first > .49f);
    CHECK(switchedOff > .4f);
    CHECK(after == 0);
}

TEST_CASE("Sampler controls follow macro routes between cuts", "[print][integration]") {
    using Id = lc::ParamId;
    Cutter cutter;
    cutter.prepare(48000);
    ModulationRuntime runtime;
    runtime.prepare(48000);
    auto params = lc::Params::defaults();
    params.set(Id::macro5, 1);
    runtime.setParams(params);
    lc::ModRoutes routes{};
    routes[0] = lc::makeRoute(lc::ModSource::macro5, Id::samplerMix, 1);
    routes[1] = lc::makeRoute(lc::ModSource::macro5, Id::samplerClock, -1);
    routes[2] = lc::makeRoute(lc::ModSource::macro5, Id::grainMix, 1);
    runtime.setRoutes(routes);
    runtime.beginBlock({0, {0, 0}, {120, 4}, 0}, cutter);
    const auto& effects = runtime.settings().print;
    CHECK(effects.samplerMix > 0);
    CHECK(effects.samplerClock < 24000);
    CHECK(effects.grainMix > 0);
}

TEST_CASE("Glitch bypass silences the sampler even when the macros are up", "[print][integration]") {
    using Id = lc::ParamId;
    const auto bypass = lc::findParam("glitchBypass");
    REQUIRE(bypass);
    auto params = lc::Params::defaults();
    params.set(*bypass, 1);
    params.set(Id::macro5, 1);
    params.set(Id::crusher, 1);
    params.set(Id::comb, 1);
    params.set(Id::shiftOn, 1);
    Cutter cutter;
    cutter.prepare(48000);
    ModulationRuntime runtime;
    runtime.prepare(48000);
    runtime.setParams(params);
    lc::ModRoutes routes{};
    routes[0] = lc::makeRoute(lc::ModSource::macro5, Id::samplerMix, 1);
    routes[1] = lc::makeRoute(lc::ModSource::macro5, Id::grainMix, 1);
    runtime.setRoutes(routes);
    runtime.beginBlock({0, {0, 0}, {120, 4}, 0}, cutter);
    const auto& settings = runtime.settings();
    CHECK(settings.print.samplerMix == 0);
    CHECK(settings.print.grainMix == 0);
    CHECK_FALSE(settings.comb.enabled);
    CHECK_FALSE(settings.crusher.enabled);
    CHECK_FALSE(settings.frequency.enabled);
}

TEST_CASE("Slice follows the rendered beat and shapes only edits in Phrase, Flip and Tape", "[slice-cursor]") {
    for (auto mode : {Gesture::phrase, Gesture::flip, Gesture::tape}) {
        CAPTURE(mode);
        Cutter flat, shaped;
        flat.prepare(rate);
        shaped.prepare(rate);
        auto p = lc::Params::defaults();
        p.set(lc::ParamId::gesture, static_cast<float>(mode) + 1);
        p.set(lc::ParamId::macro1, 1);
        p.set(lc::ParamId::macro3, .5f);
        p.set(lc::ParamId::macro4, .7f);
        apply(flat, settingsFrom(p));
        p.set(lc::ParamId::gate, .5f);
        p.set(lc::ParamId::sliceAttack, 10);
        p.set(lc::ParamId::sliceRelease, 20);
        p.set(lc::ParamId::sliceCurve, static_cast<float>(lc::SliceCurve::tight));
        apply(shaped, settingsFrom(p));
        std::vector<float> a(8000, .5f), b = a, c = a, d = a;
        flat.process(a.data(), b.data(), 8000, {120, 4}, {0, 0});
        shaped.process(c.data(), d.data(), 4000, {120, 4}, {0, 0});
        const auto clean = shaped.sliceCursor();
        REQUIRE(clean.frames == 4000);
        CHECK(clean.age == 3999);
        CHECK(clean.gateFrames == 4000);
        CHECK_FALSE(clean.shaped);
        CHECK(clean.performance);
        CHECK(clean.gesture == 0);
        CHECK(std::equal(c.begin(), c.begin() + 4000, a.begin()));
        shaped.process(c.data() + 4000, d.data() + 4000, 1, {120, 4}, {0, 1});
        const auto first = shaped.sliceCursor();
        REQUIRE(first.serial > clean.serial);
        REQUIRE(first.age == 0);
        REQUIRE(first.frames == 4000);
        CHECK(first.shaped);
        CHECK(first.gesture != 0);
        CHECK(first.gateFrames == 2000);
        CHECK(first.curve == static_cast<std::uint8_t>(lc::SliceCurve::tight));
        CHECK(first.attackFrames == 80);
        CHECK(first.releaseFrames == 160);
        shaped.process(c.data() + 4001, d.data() + 4001, 3999, {120, 4}, {0, 1.00025});
        const auto last = shaped.sliceCursor();
        CHECK(last.serial == first.serial);
        CHECK(last.age == 3999);
        CHECK(last.gateFrames == 2000);
        double error = 0;
        for (std::size_t i = 4000; i < 8000; ++i) {
            const float gain = lc::sliceEnvelope(static_cast<int>(i) - 4000, 80, 160, 2000, lc::SliceCurve::tight);
            const auto join = i < 4024
                                  ? .5f * (1 - gain) *
                                        lc::sliceReleaseRamp(static_cast<double>(i - 4000) / 24, lc::SliceCurve::smooth)
                                  : 0.f;
            error = std::max(error, std::abs(static_cast<double>(c[i] - (a[i] * gain + join))));
        }
        CHECK(error < 1e-6);
        shaped.setIdle(true);
        tick(shaped, 8000);
        CHECK(shaped.sliceCursor().frames == 0);
    }
}

TEST_CASE("Slice retimes only the remaining gate in a swung performance beat", "[slice-cursor]") {
    Cutter cutter;
    cutter.prepare(rate);
    auto p = lc::Params::defaults();
    p.set(lc::ParamId::gesture, 1);
    p.set(lc::ParamId::macro1, 1);
    p.set(lc::ParamId::swing, .75f);
    p.set(lc::ParamId::gate, .5f);
    apply(cutter, settingsFrom(p));
    std::vector<float> l(5000, .5f), r = l;
    cutter.process(l.data(), r.data(), 5000, {120, 4}, {0, 0});
    const auto first = cutter.sliceCursor();
    CHECK(first.age == 999);
    CHECK(first.frames == 4000);
    CHECK(first.gateFrames == 3000);
    CHECK(first.releaseFrames == 24);
    cutter.process(l.data(), r.data(), 4500, {80, 4}, {0, 1.25});
    auto last = cutter.sliceCursor();
    CHECK(last.serial == first.serial);
    CHECK(last.age == 5499);
    CHECK(last.frames == 5500);
    CHECK(last.gateFrames == 4000);
    CHECK(l[2999] == 0);
    CHECK(l[3000] == 0);
    cutter.resetRendering();
    CHECK(cutter.sliceCursor().frames == 0);
}

TEST_CASE("Slice reports the actual pitch-limited gate and the final sample before the next cut", "[slice-cursor]") {
    Cutter cutter;
    cutter.prepare(rate);
    cutter.setProcedure(Procedure::sqPusher);
    CutParameters p;
    p.minPhraseBars = p.maxPhraseBars = 2;
    p.minCents = p.maxCents = 2400;
    p.activity = 1;
    cutter.setParameters(p);
    cutter.setSliceEnvelope({3, 2, 0, lc::SliceCurve::linear});
    int truncated = 0;
    lc::SliceCursor previous;
    bool contiguous = true;
    for (int i = 0; i < 16000; ++i) {
        const auto output = tick(cutter, i);
        const auto now = cutter.sliceCursor();
        if (now.age == 0) {
            contiguous &= now.serial > previous.serial && (!previous.serial || previous.age == previous.frames - 1);
            if (now.repeat > 0 && now.gateFrames < now.frames) {
                ++truncated;
                REQUIRE(now.gateFrames > 0);
                CHECK(now.curve == static_cast<std::uint8_t>(lc::SliceCurve::linear));
                CHECK(now.attackFrames == 16);
                CHECK(now.releaseFrames == 24);
            }
        } else {
            contiguous &= previous.serial == now.serial && previous.age + 1 == now.age;
        }
        contiguous &= now.shaped && !now.performance && now.gateFrames <= now.frames;
        if (now.age >= now.gateFrames)
            contiguous &= output.left == 0 && output.right == 0;
        previous = now;
    }
    CHECK(truncated > 0);
    CHECK(contiguous);
}

TEST_CASE("Slice marks seamless track and motion cuts as unshaped", "[slice-cursor]") {
    for (const auto mode : {lc::Procedure::rush, lc::Procedure::loops, lc::Procedure::tape}) {
        CAPTURE(mode);
        Cutter cutter;
        cutter.prepare(rate);
        Bounds bounds;
        OnsetDetector detector;
        cutter.setTransformSource(detector, bounds);
        auto p = lc::Params::defaults();
        p.set(lc::ParamId::procedure, static_cast<float>(mode));
        p.set(lc::ParamId::tapeLayout, static_cast<float>(lc::TapeLayout::stops));
        p.set(lc::ParamId::gate, .25f);
        p.set(lc::ParamId::sliceAttack, 20);
        p.set(lc::ParamId::sliceRelease, 50);
        apply(cutter, settingsFrom(p));
        tick(cutter, 0);
        const auto now = cutter.sliceCursor();
        CHECK(now.frames > 0);
        CHECK_FALSE(now.shaped);
        CHECK(now.attackFrames == 0);
        CHECK(now.releaseFrames == 0);
        CHECK(now.gateFrames == now.frames);
        tick(cutter, 1);
        CHECK(cutter.sliceCursor().age == 1);
        tick(cutter, 16000);
        CHECK(cutter.sliceCursor().age == 0);
        CHECK(cutter.sliceCursor().serial > now.serial);
    }
}

TEST_CASE("The opening Phrase Player preset leaves every unshortened beat intact", "[slice-cursor][performance]") {
    std::ifstream file(LC_FACTORY_PRESET_DIR "/perform-phrase-player.json");
    REQUIRE(file);
    std::stringstream json;
    json << file.rdbuf();
    const auto patch = lc::parsePresetJson(json.str());
    REQUIRE(patch);
    Cutter cutter;
    cutter.prepare(rate);
    ModulationRuntime runtime;
    runtime.prepare(rate);
    runtime.setParams(patch->params);
    runtime.setRoutes(patch->routes);
    runtime.setCurves(patch->curves);
    cutter.setBlockSettingsSource(&runtime);
    PerformanceReader raw;
    raw.prepare(rate);
    constexpr int beatFrames = 4000;
    std::array<float, beatFrames> left{}, right{};
    int edited = 0;
    double peakDifference = 0;
    for (int beat = 0; beat < 16; ++beat) {
        CAPTURE(beat);
        const Position pos{beat / 4, static_cast<double>(beat % 4)};
        runtime.beginBlock({static_cast<double>(beat), pos, {120, 4}, beat * beatFrames}, cutter);
        const auto& settings = runtime.settings();
        REQUIRE(settings.cut.dutyCycle == 1);
        REQUIRE(settings.performance.enabled);
        apply(cutter, settings);
        const auto move = settings.performance.move(beat, settings.seed);
        edited += move.active ? 1 : 0;
        for (int i = 0; i < beatFrames; ++i) {
            const double t = beat * beatFrames + i;
            left[static_cast<std::size_t>(i)] = static_cast<float>(.3 * std::sin(.015 * t) + .2 * std::exp(-i * .005));
            right[static_cast<std::size_t>(i)] = static_cast<float>(.3 * std::cos(.036 * t));
        }
        const auto dryL = left, dryR = right;
        cutter.process(left.data(), right.data(), beatFrames, {120, 4}, pos);
        const auto cursor = cutter.sliceCursor();
        CHECK(cursor.shaped == move.active);
        CHECK(cursor.gateFrames == beatFrames);
        CHECK(cursor.attackFrames == 0);
        CHECK(cursor.releaseFrames == 0);
        bool unchanged = true;
        for (int i = 0; i < beatFrames; ++i) {
            const auto index = static_cast<std::size_t>(i);
            const auto expected = raw.process({dryL[index], dryR[index]}, move, i, beatFrames);
            unchanged &= left[index] == expected.left && right[index] == expected.right;
            peakDifference = std::max(peakDifference, std::abs(static_cast<double>(left[index] - dryL[index])));
        }
        CHECK(unchanged);
    }
    REQUIRE(edited > 0);
    CHECK(edited < 16);
    CHECK(peakDifference > .05);
}

TEST_CASE("A performance join removes only the gate step and leaves the next hit intact",
          "[slice-cursor][performance]") {
    for (const float gate : {0.f, .5f, 1.f}) {
        for (const bool hit : {false, true}) {
            CAPTURE(gate, hit);
            Cutter cutter;
            cutter.prepare(rate);
            auto p = lc::Params::defaults();
            p.set(lc::ParamId::gesture, 1);
            p.set(lc::ParamId::macro1, 1);
            p.set(lc::ParamId::gate, gate);
            if (gate == 1)
                p.set(lc::ParamId::sliceAttack, 10);
            p.set(pinId(3), 1); // One clean beat after two edits.
            apply(cutter, settingsFrom(p));
            std::vector<float> l(12064, .5f), r(12064, -.25f);
            if (hit) {
                std::fill(l.begin() + 11900, l.begin() + 12000, 0.f);
                std::fill(r.begin() + 11900, r.begin() + 12000, 0.f);
            }
            cutter.process(l.data(), r.data(), 12064, {120, 4}, {0, 0});
            CHECK_FALSE(cutter.sliceCursor().shaped);
            CHECK(l[4000] == l[3999]);
            CHECK(l[8000] == l[7999]);
            if (hit) {
                CHECK(l[12000] == .5f);
                CHECK(r[12000] == -.25f);
            } else {
                CHECK(l[12000] == l[11999]);
                CHECK(r[12000] == r[11999]);
                float step = 0;
                for (int at : {4000, 8000, 12000})
                    for (auto i = static_cast<std::size_t>(at); i < static_cast<std::size_t>(at + 32); ++i)
                        step = std::max(step, std::abs(l[i] - l[i - 1]));
                CHECK(step < .04f);
            }
            CHECK(l[12024] == .5f);
            CHECK(r[12024] == -.25f);
        }
    }
}

TEST_CASE("Switched performance gates follow the previous beat and forget it on a seek",
          "[slice-cursor][performance]") {
    Cutter cutter;
    cutter.prepare(rate);
    auto p = lc::Params::defaults();
    p.set(lc::ParamId::gesture, 1);
    p.set(lc::ParamId::macro1, 1);
    std::array<float, 4000> l{}, r{};
    auto play = [&](int beat, float gate) {
        p.set(lc::ParamId::gate, gate);
        apply(cutter, settingsFrom(p));
        l.fill(.5f);
        r.fill(-.25f);
        cutter.process(l.data(), r.data(), 4000, {120, 4}, {0, static_cast<double>(beat)});
    };
    play(0, 1);
    play(1, 0);
    CHECK(l.front() == .5f);
    CHECK(l.back() == 0);
    play(2, 1);
    CHECK(l.front() == 0);
    CHECK(l[24] == .5f);
    play(3, .5f);
    CHECK(l.front() == .5f);
    CHECK(l.back() == 0);
    play(0, 1);
    CHECK(l.front() == .5f);
}
