// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/Fracture.h"
#include "engine/LivePlayer.h"
#include "engine/AllocationCounter.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numbers>

using namespace livecut::engine;
using Catch::Matchers::WithinAbs;

TEST_CASE("Readonly history windows validate before exposing wrapped spans","[fracture][source]")
{
    AudioHistory history;
    REQUIRE(history.prepare(8));
    const auto epoch=history.retainedRegion().epoch;
    for(int i=0;i<12;++i)
        REQUIRE(history.append({static_cast<float>(i),-static_cast<float>(i)}));
    const SourceRegion region{epoch,4,8};
    const auto window=history.readWindow(region,2,4);
    REQUIRE(window);
    REQUIRE(window->first.size()==2);
    REQUIRE(window->second.size()==2);
    REQUIRE(window->first[0].left==6);
    REQUIRE(window->second[1].left==9);
    REQUIRE_FALSE(history.readWindow(region,-1,2));
    REQUIRE_FALSE(history.readWindow(region,0,0));
    REQUIRE_FALSE(history.readWindow(region,7,2));
    REQUIRE_FALSE(history.readWindow({epoch,0,12},0,8));
    REQUIRE_FALSE(history.readWindow({epoch,4,16},0,9));
    REQUIRE(history.reset());
    REQUIRE_FALSE(history.readWindow(region,0,1));
}

TEST_CASE("Tape discrete trajectory matches direct sums through true zero","[fracture][tape]")
{
    for(auto curve:{FractureParameters::Tape::Curve::linear,FractureParameters::Tape::Curve::smooth})
        for(auto from:{0.0,.3,1.0})
            for(auto to:{0.0,.7,1.0})
                for(int length:{1,2,3,137,8192})
                {
                    TapeTrajectory trajectory;
                    trajectory.start(from,to,length,curve);
                    double sum=0;
                    for(int frame=0;frame<length;++frame)
                    {
                        REQUIRE_THAT(trajectory.position(frame),WithinAbs(sum,1e-8));
                        REQUIRE(trajectory.speed(frame)>=0);
                        REQUIRE(trajectory.speed(frame)<=1);
                        sum+=trajectory.speed(frame);
                    }
                    const auto last=sum-trajectory.speed(length-1);
                    REQUIRE(trajectory.sourceFrames()==static_cast<std::int64_t>(std::ceil(last-1e-9))+1);
                }
    TapeTrajectory stopped;
    stopped.start(0,0,1000,FractureParameters::Tape::Curve::smooth);
    REQUIRE(stopped.sourceFrames()==1);
    REQUIRE(stopped.position(100000)==0);
}

TEST_CASE("Grain sinc tables bound fold-band response for all rate buckets","[fracture][sinc]")
{
    GrainResampler resampler;
    resampler.prepare();
    constexpr auto pi=std::numbers::pi;
    double maximum=0;
    for(int bucket=0;bucket<GrainResampler::bucketCount;++bucket)
    {
        const auto rate=std::exp2(bucket/8.0);
        REQUIRE(GrainResampler::tapsFor(rate)<=192);
        for(int phase:{0,32,128,224,256})
        {
            const auto coefficients=resampler.coefficientsFor(rate,phase);
            double dc=0;
            for(auto value:coefficients) dc+=value;
            REQUIRE_THAT(dc,WithinAbs(1,1e-6));
            for(int bin=0;bin<=128;++bin)
            {
                const auto frequency=.5/rate+(.5-.5/rate)*bin/128;
                std::complex<double> response{};
                for(std::size_t tap=0;tap<coefficients.size();++tap)
                    response+=static_cast<double>(coefficients[tap])*std::polar(1.0,-2*pi*frequency*static_cast<double>(tap));
                maximum=std::max(maximum,std::abs(response));
            }
        }
    }
    // 50dB attenuation at and beyond output Nyquist, not an alias-free claim.
    REQUIRE(maximum<std::pow(10.0,-50.0/20));
}

TEST_CASE("Grain sinc reads use complete guards and preserve stereo DC","[fracture][sinc]")
{
    AudioHistory player;
    player.prepare(2048);
    for (int i = 0; i < 2048; ++i)
        REQUIRE(player.append({.25f, -.5f}));
    const auto source = player.retainedRegion();
    GrainResampler resampler;
    resampler.prepare();
    for(double rate:{.125,1.0,1.19,2.0,4.0,8.0})
        for(double phase:{0.0,.125,.5,.875})
        {
            const auto frame=resampler.read(player,source,128+phase,rate);
            REQUIRE(frame);
            REQUIRE_THAT(frame->left,WithinAbs(.25,1e-6));
            REQUIRE_THAT(frame->right,WithinAbs(-.5,1e-6));
        }
    REQUIRE_FALSE(resampler.read(player,source,0,8));
    REQUIRE_FALSE(resampler.read(player,source,2047,8));
}

TEST_CASE("Grain transposes the ringing tail without pitching or repeating the strike", "[fracture][grain]") {
    constexpr int rate = 48000, length = rate / 2;
    LivePlayer player;
    player.prepare(length);
    FractureReader reader;
    reader.prepare(rate);
    FractureParameters p;
    p.procedure = FractureProcedure::grainCut;
    p.grain.positionSpreadMs = 0;
    p.grain.pitchSpreadCents = 0;
    p.grain.panSpread = 0;
    reader.setParameters(p);
    FractureCutContext cut;
    cut.source = player.sourceAtFrame(0);
    cut.outputFrames = length;
    cut.cut.cents = -1200;
    reader.startCut(cut);
    // 1 kHz rings through the hit. The bright stick is a separate shorter burst on the right.
    std::complex<double> fundamental{}, shifted{};
    double echo = 0;
    for (int i = 0; i < length; ++i) {
        const auto phase = 2 * std::numbers::pi * 1000 * i / rate;
        const auto tone = static_cast<float>(.4 * std::sin(phase));
        const float stick = i < 192 ? .3f : 0.0f;
        REQUIRE(player.ingestFrame(tone, stick));
        float l = 0, r = 0;
        reader.process(player, i, length, l, r);
        if (i < 192) {
            REQUIRE(l == tone);
            REQUIRE(r == stick);
        }
        if (i > 480)
            echo = std::max(echo, std::abs(static_cast<double>(r)));
        if (i >= length / 2) {
            fundamental += static_cast<double>(l) * std::polar(1.0, phase);
            shifted += static_cast<double>(l) * std::polar(1.0, phase / 2);
        }
    }
    CHECK(echo < .001);
    CHECK(std::abs(shifted) > 2 * std::abs(fundamental));
    CHECK(std::abs(shifted) > .06 * length);
}

TEST_CASE("Grain lets a syncopated snare through without flams in its tail", "[fracture][grain]") {
    constexpr int rate = 48000, length = rate / 2;
    for (unsigned seed : {1u, 7u, 43u}) {
        CAPTURE(seed);
        LivePlayer player;
        player.prepare(length);
        FractureReader reader;
        reader.prepare(rate);
        FractureParameters p;
        p.procedure = FractureProcedure::grainCut;
        p.grain.positionSpreadMs = 90;
        p.grain.density = 3;
        p.grain.pitchSpreadCents = 700;
        reader.setParameters(p);
        FractureCutContext cut;
        cut.identity.seed = seed;
        cut.source = player.sourceAtFrame(0);
        cut.outputFrames = length;
        reader.startCut(cut);
        // A stereo burst that lands between two launches, well into the slice.
        double reference = 0, error = 0, repeated = 0;
        for (int i = 0; i < length; ++i) {
            const int t = i - 7303;
            const float hit = t >= 0 && t < 240 ? static_cast<float>(.5 * std::sin(.71 * t)) : 0;
            REQUIRE(player.ingestFrame(hit, -hit));
            float l = 0, r = 0;
            reader.process(player, i, length, l, r);
            reference += hit * hit;
            if (t < 240)
                error += (l - hit) * (l - hit);
            else
                repeated += l * l;
        }
        CHECK(error < .015 * reference);
        CHECK(repeated < .001 * reference);
    }
}

TEST_CASE("Grain holds the selected pitch between grains on a sustained ring", "[fracture][grain]") {
    constexpr int rate = 48000, length = rate;
    LivePlayer player;
    player.prepare(length);
    FractureReader reader;
    reader.prepare(rate);
    FractureParameters p;
    p.procedure = FractureProcedure::grainCut;
    p.grain.panSpread = p.grain.pitchSpreadCents = 0;
    reader.setParameters(p);
    FractureCutContext cut;
    cut.source = player.sourceAtFrame(0);
    cut.outputFrames = length;
    cut.cut.cents = -1200;
    reader.startCut(cut);
    // 443 Hz doesn't fit an integer number of cycles into a hop.
    // Inverted channels also rule out relying on a mono sum for alignment.
    std::complex<double> shifted{};
    double energy = 0;
    for (int i = 0; i < length; ++i) {
        const auto phase = 2 * std::numbers::pi * 443 * i / rate;
        const auto tone = static_cast<float>(.4 * std::sin(phase));
        REQUIRE(player.ingestFrame(tone, -tone));
        float l = 0, r = 0;
        reader.process(player, i, length, l, r);
        REQUIRE(l == -r);
        if (i >= length / 2) {
            shifted += static_cast<double>(l) * std::polar(1.0, phase / 2);
            energy += l * l;
        }
    }
    // Most of the output power must be in the played note, not sidebands at the launch rate.
    CHECK(4 * std::norm(shifted) / (length * energy) > .65);
}

TEST_CASE("Grain stays causal at maximum overlap and through history wrap", "[fracture][grain][allocation]") {
    for (int rate : {8000, 44100, 96000}) {
        for (const float size : {10.0f, 160.0f}) {
            for (const float pitch : {-2400.0f, 2400.0f}) {
                CAPTURE(rate, size, pitch);
                LivePlayer player;
                player.prepare(2 * rate);
                FractureReader reader;
                reader.prepare(rate);
                FractureParameters p;
                p.procedure = FractureProcedure::grainCut;
                p.grain.sizeMs = size;
                p.grain.positionSpreadMs = 250;
                p.grain.pitchSpreadCents = 1200;
                p.grain.density = 4;
                reader.setParameters(p);
                FractureCutContext cut;
                cut.source = player.sourceAtFrame(0);
                cut.outputFrames = 2 * rate;
                cut.cut.cents = pitch;
                reader.startCut(cut);
                int n = 0;
                std::size_t allocations = 0;
                {
                    testing::AllocationCounter counter;
                    for (; n < cut.outputFrames; ++n) {
                        const auto x = static_cast<float>(.25 * std::sin(.13 * n));
                        if (!player.ingestFrame(x, -x))
                            break;
                        float l = 0, r = 0;
                        reader.process(player, n, cut.outputFrames, l, r);
                        if (!std::isfinite(l + r) || reader.diagnostics().state != FractureState::playing ||
                            reader.diagnostics().activeVoices > 4)
                            break;
                    }
                    allocations = counter.count();
                }
                CHECK(allocations == 0);
                CHECK(n == cut.outputFrames);
                CHECK(reader.diagnostics().grainsLaunched >= 48);
            }
        }
    }
}

TEST_CASE("At zero spread Grain nulls against the stereo source across arbitrary overlaps", "[fracture][grain]") {
    for (const float density : {.5f, 2.3f, 4.0f}) {
        CAPTURE(density);
        constexpr int length = 12000;
        LivePlayer player;
        player.prepare(length);
        FractureReader reader;
        reader.prepare(44100);
        FractureParameters p;
        p.procedure = FractureProcedure::grainCut;
        p.grain = {23.3f, density, 0, 0, 0};
        reader.setParameters(p);
        FractureCutContext cut;
        cut.source = player.sourceAtFrame(0);
        cut.outputFrames = length;
        reader.startCut(cut);
        for (int i = 0; i < length; ++i) {
            const float x = static_cast<float>(.35 * std::sin(.147 * i));
            const float y = static_cast<float>(.24 * std::cos(.093 * i));
            REQUIRE(player.ingestFrame(x, y));
            float l = 0, r = 0;
            reader.process(player, i, length, l, r);
            REQUIRE(l == x);
            REQUIRE(r == y);
        }
    }
}

TEST_CASE("Grain bounded overlap does not allocate or steal voices","[fracture][grain][allocation]")
{
    LivePlayer player;
    player.prepare(16000);
    const auto source=player.sourceAtFrame(0);
    for(int i=0;i<16000;++i) REQUIRE(player.ingestFrame(.5f,.5f));
    FractureReader reader;
    reader.prepare(8000);
    FractureParameters p;
    p.procedure=FractureProcedure::grainCut;
    p.grain.density=4;
    p.grain.pitchSpreadCents=0;
    p.grain.positionSpreadMs=0;
    p.grain.panSpread=0;
    reader.setParameters(p);
    FractureCutContext c;
    c.source = source;
    c.outputFrames=12000;
    c.declickFrames = 16;
    reader.startCut(c);
    std::size_t allocations=0,voices=0;
    double maximum=0;
    {
        testing::AllocationCounter counter;
        for(int i=0;i<12000;++i)
        {
            float l=0,r=0;
            reader.process(player,i,12000,l,r);
            maximum=std::max(maximum,std::max(std::abs(static_cast<double>(l)),std::abs(static_cast<double>(r))));
            voices=std::max(voices,reader.diagnostics().activeVoices);
        }
        allocations=counter.count();
    }
    REQUIRE(allocations==0);
    REQUIRE(voices<=5);
    REQUIRE(maximum<=.50001);
    REQUIRE(maximum>.49);
    REQUIRE(reader.diagnostics().state==FractureState::playing);
    REQUIRE(reader.diagnostics().cutsAdmitted==1);
    REQUIRE(reader.diagnostics().grainsLaunched>100);
}

TEST_CASE("A closed gate cancels a reverse Grain waiting for its complete source", "[fracture][grain]") {
    LivePlayer player;
    player.prepare(16000);
    FractureReader reader;
    reader.prepare(8000);
    FractureParameters p;
    p.procedure=FractureProcedure::grainCut;
    reader.setParameters(p);
    FractureCutContext c;
    c.source={player.sourceAtFrame(0).epoch,0,732};
    c.completeSource = true;
    c.reverse = true;
    c.outputFrames=100;
    reader.startCut(c);
    for(int i=0;i<800;++i)
    {
        REQUIRE(player.ingestFrame(.5f,.25f));
        float l=0,r=0;
        REQUIRE_FALSE(reader.process(player,i,100,l,r));
        REQUIRE(l==0);
        REQUIRE(r==0);
    }
    REQUIRE(reader.diagnostics().cutsAdmitted==0);
    REQUIRE(reader.diagnostics().grainsLaunched==0);
    REQUIRE(reader.diagnostics().state==FractureState::ended);
}

TEST_CASE("Tape tempo extension remains causal while transformed output budget stays frozen","[fracture][tape]")
{
    for(bool complete:{false,true})
    {
        LivePlayer player;
        player.prepare(20000);
        const auto epoch=player.sourceAtFrame(0).epoch;
        if(complete)
            for(int i=0;i<4000;++i) REQUIRE(player.ingestFrame(.5f,.25f));
        FractureReader reader;
        reader.prepare(8000);
        FractureParameters p;
        p.procedure=FractureProcedure::tapeCut;
        reader.setParameters(p);
        FractureCutContext context;
        context.outputFrames=4000;
        context.declickFrames = 16;
        context.completeSource = complete;
        context.reverse=complete;
        TapeTrajectory frozen;
        frozen.start(1,0,4000,p.tape.curve);
        context.source={epoch,0,complete?frozen.sourceFrames():20000};
        reader.startCut(context);
        double lateEnergy=0;
        for(int age=0;age<7000;++age)
        {
            if(!complete) REQUIRE(player.ingestFrame(.5f,.25f));
            if(age==2000) reader.retimeTape(age,5000);
            float l=0,r=0;
            reader.process(player,age,7000,l,r);
            if(age>=4500 && age<6000) lateEnergy+=l*l+r*r;
            REQUIRE(reader.diagnostics().state!=FractureState::sourceLost);
        }
        if(complete)
        {
            REQUIRE(lateEnergy==0);
            REQUIRE(reader.diagnostics().state==FractureState::transformBudgetExhausted);
        }
        else
        {
            REQUIRE(lateEnergy>1);
            REQUIRE(reader.diagnostics().state==FractureState::playing);
        }
    }
}

TEST_CASE("Unity Tape reproduces the existing reader envelope and stereo matrix exactly","[fracture][tape]")
{
    LivePlayer classic,source;
    classic.prepare(4000);
    source.prepare(4000);
    classic.setFadeSamples(16);
    const std::array<Cut,1> cuts{{{1,1,.2f,.8f,0}}};
    classic.startBlock(cuts,4000);
    FractureReader reader;
    reader.prepare(8000);
    FractureParameters p;
    p.procedure=FractureProcedure::tapeCut;
    p.tape.startSpeed=p.tape.endSpeed=1;
    reader.setParameters(p);
    FractureCutContext c;
    c.cut=cuts[0];
    c.source=source.sourceAtFrame(0);
    c.outputFrames=4000;
    c.declickFrames = 16;
    reader.startCut(c);
    for(int age=0;age<4000;++age)
    {
        auto left=static_cast<float>(std::sin(age*.13)),right=static_cast<float>(std::cos(age*.07));
        REQUIRE(source.ingestFrame(left,right));
        classic.process(left,right);
        float actualLeft=0,actualRight=0;
        reader.process(source,age,4000,actualLeft,actualRight);
        REQUIRE(actualLeft==left);
        REQUIRE(actualRight==right);
    }
}

TEST_CASE("Actual sinc interpolation reduces an 8x folded tone relative to linear","[fracture][sinc]")
{
    constexpr int length=4096,sourceBin=293;
    constexpr auto pi=std::numbers::pi;
    AudioHistory player;
    player.prepare(40000);
    for(int i=0;i<40000;++i)
    {
        const auto value=static_cast<float>(.1*std::sin(2*pi*sourceBin*i/length));
        REQUIRE(player.append({value, -value}));
    }
    const auto source = player.retainedRegion();
    GrainResampler resampler;
    resampler.prepare();
    const auto kernel=resampler.kernelFor(8);
    double filtered=0,linear=0;
    for(int i=0;i<length;++i)
    {
        const auto position=128.0+8*i;
        const auto a=resampler.read(player,source,position,kernel);
        const auto b = player.readFractional(source, static_cast<std::int64_t>(position), 0);
        REQUIRE(a);
        REQUIRE(b);
        filtered+=a->left*a->left;
        linear+=b->left*b->left;
    }
    REQUIRE(linear>10);
    REQUIRE(std::sqrt(filtered/linear)<std::pow(10.0,-50.0/20));
}

TEST_CASE("A quadratic brake slows as 1 - u squared and stops at exactly 0","[fracture][tape]")
{
    for(int length:{2,3,137,12000})
    {
        CAPTURE(length);
        TapeTrajectory brake;
        brake.start(1,0,length,FractureParameters::Tape::Curve::quadratic);
        double sum=0;
        for(int frame=0;frame<length;++frame)
        {
            const auto u=static_cast<double>(frame)/(length-1);
            REQUIRE_THAT(brake.speed(frame),WithinAbs(1-u*u,1e-12));
            REQUIRE_THAT(brake.position(frame),WithinAbs(sum,1e-9*std::max(1.0,sum)));
            sum+=brake.speed(frame);
        }
        REQUIRE(brake.speed(0)==1);
        REQUIRE(brake.speed(length-1)==0);
        REQUIRE(brake.position(length+50)==brake.position(length)); // stopped stays put
    }
    // A brake re-timed from part speed keeps the same shape from where it is.
    TapeTrajectory retimed;
    retimed.start(.6,0,101,FractureParameters::Tape::Curve::quadratic);
    REQUIRE_THAT(retimed.speed(50),WithinAbs(.6*(1-.25),1e-12));
    REQUIRE(retimed.speed(100)==0);
}

TEST_CASE("A catch-up winds up from still and lands exactly on the track","[fracture][tape]")
{
    for(int length:{1,2,3,3000,12000,96000})
    {
        CAPTURE(length);
        TapeTrajectory spin;
        spin.start(0,1,length,FractureParameters::Tape::Curve::catchUp);
        REQUIRE(spin.speed(0)==0);
        REQUIRE(spin.position(0)==0);
        double peak=0;
        int peakFrame=0;
        for(int frame=0;frame<=length;++frame)
        {
            CAPTURE(frame);
            const auto u=static_cast<double>(frame)/length;
            const auto position=spin.position(frame);
            // Never ahead of the newest recorded frame: frame n reads at most frame n.
            REQUIRE(position<=frame);
            REQUIRE_THAT(spin.speed(frame),WithinAbs(6*u-9*u*u+4*u*u*u,1e-12));
            REQUIRE_THAT(position,WithinAbs(length*(3*u*u-3*u*u*u+u*u*u*u),1e-9*length));
            if(frame<length)
                REQUIRE(std::abs(spin.position(frame+1)-position-spin.speed(frame))<=3.0/length+1e-9);
            if(spin.speed(frame)>peak)
            {
                peak=spin.speed(frame);
                peakFrame=frame;
            }
        }
        // It lands on the track exactly, and plays on it at speed 1.
        REQUIRE(spin.position(length)==length);
        REQUIRE(spin.speed(length)==1);
        REQUIRE(spin.position(length+777)==length+777);
        REQUIRE(spin.speed(length+777)==1);
        if(length>=3000)
        {
            REQUIRE_THAT(peak,WithinAbs(1.25,1e-6));
            REQUIRE(std::abs(peakFrame-length/2)<=1);
            REQUIRE(std::abs(spin.speed(length-1)-1)<=1e-6);
            REQUIRE(spin.position(length-1)>length-1-1e-6);
            REQUIRE(spin.sourceFrames()==length);
        }
    }
}

TEST_CASE("Prepared grain readers share identical immutable polyphase kernels", "[fracture][kernel]") {
    GrainResampler first;
    first.prepare();
    const auto initial = first.kernelFor(8.0);
    GrainResampler second;
    second.prepare();
    CHECK(second.kernelFor(8.0).coefficients == initial.coefficients);
    first.prepare();
    CHECK(first.kernelFor(8.0).coefficients == initial.coefficients);
}
