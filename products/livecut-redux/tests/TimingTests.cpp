// SPDX-License-Identifier: GPL-3.0-or-later
// Timing as a host measures it, through the real plug-in: the latency reported is the delay processed, in every mode,
// at every rate and block size; dry and bypass null against the input once delayed by it; every cut lands on the
// host's grid, sample for sample, wherever the blocks fall (a mid-bar start, a loop, tempo changes, non-integer
// tempos); and an offline render in large blocks is the realtime render in small ones.
//
// The input names its own frames: the left channel is constant and the right a code of the frame, so every output
// sample says which input frame it plays (their ratio; a cut's gain scales both). A cut's first sample is silent (the
// engine's shortest envelope), so a cut is heard to start on the very sample.
#include "PluginProcessor.h"
#include "ProcessorTestSupport.h"
#include "engine/LabelledBreak.h"

#include <hba/host/parameters.h>
#include <lc/params.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace {
using P = lc::ParamId;
using livecut::engine::Cutter;

constexpr float kLevel = 0.5f;            // the left channel
constexpr std::int64_t kPeriod = 1 << 19; // frames the code repeats after (5.4 s at 96 kHz)
constexpr double kUnitsPerBar = 16.0;     // the grid the patch cuts on

float code(std::int64_t frame) {
    const auto n = static_cast<double>(((frame % kPeriod) + kPeriod) % kPeriod);
    return static_cast<float>((n + 0.5) / static_cast<double>(kPeriod) * 1.6 - 0.8);
}
// The input frame an output sample plays, the one nearest `around`; nothing for a silent sample.
std::optional<std::int64_t> decode(float left, float right, std::int64_t around) {
    if (std::abs(left) < 1.0e-4f)
        return std::nullopt;
    const auto value = static_cast<double>(right) / static_cast<double>(left) * kLevel;
    const auto n = static_cast<std::int64_t>(std::llround((value + 0.8) / 1.6 * static_cast<double>(kPeriod) - 0.5));
    const auto base = around - (((around % kPeriod) + kPeriod) % kPeriod);
    auto best = base + n;
    for (const auto candidate : {base + n - kPeriod, base + n + kPeriod})
        if (std::abs(candidate - around) < std::abs(best - around))
            best = candidate;
    return best;
}

void setParam(LivecutAudioProcessor& processor, P id, float real) {
    auto* p = processor.getParameterState().getParameter(hba::host::toJuce(lc::spec(id).key));
    REQUIRE(p != nullptr);
    p->setValueNotifyingHost(p->convertTo0to1(real));
}

// How the plug-in is set up for a run.
struct Setup {
    bool studio = false;
    bool spectral = false;
    int procedure = 0; // lc::Procedure: CutProc11, WarpCut, SQPusher, Bounce, Rush, Loops
    float mix = 1.0f;
    float spectralMix = 0.0f; // 0: Spectral's delay alone
    float smear = 0.0f;       // ms
};

std::string describe(const Setup& s) {
    static constexpr std::array<const char*, 6> names{"CutProc11", "WarpCut", "SQPusher", "Bounce", "Rush", "Loops"};
    std::ostringstream out;
    out << (s.studio ? "Studio" : "Live") << (s.spectral ? " + Spectral" : "") << ", "
        << names[static_cast<std::size_t>(s.procedure)];
    return out.str();
}

// A plain patch whose cuts read their input as it is: unity gain, centred, unpitched, gate 1, the shortest fade,
// sixteen units a bar, no Sub Anchor or limiter; Spectral at local mix 0 (its delay alone) unless the setup says.
void usePlainPatch(LivecutAudioProcessor& processor, const Setup& setup) {
    useLayoutDefaults(processor);
    setParam(processor, P::mode, setup.studio ? 1.0f : 0.0f);
    setParam(processor, P::spectral, setup.spectral ? 1.0f : 0.0f);
    setParam(processor, P::spectralMix, setup.spectralMix);
    setParam(processor, P::smear, setup.smear);
    setParam(processor, P::procedure, static_cast<float>(setup.procedure));
    setParam(processor, P::declick, 0.0f);
    setParam(processor, P::grid, 3.0f); // 16 units a bar
    setParam(processor, P::seed, 5.0f);
    setParam(processor, P::phraseMin, 1.0f);
    setParam(processor, P::phraseMax, 2.0f);
    setParam(processor, P::panMin, 0.0f);
    setParam(processor, P::panMax, 0.0f);
    setParam(processor, P::pitchMin, 0.0f);
    setParam(processor, P::pitchMax, 0.0f);
    setParam(processor, P::climb, 0.0f);
    setParam(processor, P::halftime, 0.0f);
    setParam(processor, P::rollPitch, 0.0f);
    setParam(processor, P::subAnchor, 0.0f);
    setParam(processor, P::limiter, 0.0f);
    setParam(processor, P::mix, setup.mix);
}

// The host's transport as JUCE's VST3 and AU wrappers hand it over: playing, the tempo, 4/4, the place at the block's
// first sample and its bar's start (they leave the bar count out), and the loop.
struct Head final : juce::AudioPlayHead {
    juce::Optional<PositionInfo> getPosition() const override { return info; }
    PositionInfo info;
};

// What the host plays: from `startPpq`, at the tempo `bpmAt` gives at each block's first sample. A block that would
// cross the loop's end ends on the frame the end falls in, and the next starts at the loop's start, as Live splits.
struct Timeline {
    double startPpq = 0.0;
    std::function<double(double ppq)> bpmAt = [](double) { return 120.0; };
    std::optional<std::pair<double, double>> loop;
    // The tempo moves within each block too (a ramp the host integrates): each block reports the tempo at its first
    // sample, and the next starts where the ramp has really taken the song.
    bool continuous = false;
};

struct Bench {
    Bench(double sampleRate, const Setup& s, bool nonRealtime = false) : rate(sampleRate), setup(s) {
        processor = std::make_unique<LivecutAudioProcessor>();
        usePlainPatch(*processor, setup);
        processor->setNonRealtime(nonRealtime);
        processor->setPlayHead(&head);
        processor->prepareToPlay(rate, 512);
        latency = processor->getLatencySamples();
    }

    // Plays `frames` frames, or until `enough`, in blocks of the sizes `nextBlock` gives, through processBlock (or the
    // host's bypass).
    void run(std::int64_t frames, const std::function<int()>& nextBlock, const Timeline& timeline, bool bypass = false,
             const std::function<bool()>& enough = {}) {
        auto place = timeline.startPpq;
        if (timeline.loop)
            loopEnd = timeline.loop->second;
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> buffer(2, 1);
        for (std::int64_t done = 0; done < frames && !(enough && enough());) {
            const auto bpm = timeline.bpmAt(place);
            const auto perFrame = bpm / 60.0 / rate;
            auto count = static_cast<int>(std::min<std::int64_t>(nextBlock(), frames - done));
            if (timeline.loop && place < timeline.loop->second) {
                const auto toEnd =
                    static_cast<std::int64_t>(std::ceil((timeline.loop->second - place) / perFrame - 1.0e-9));
                count = static_cast<int>(std::min<std::int64_t>(count, std::max<std::int64_t>(toEnd, 1)));
            }
            head.info.setIsPlaying(true);
            head.info.setBpm(bpm);
            head.info.setTimeSignature(juce::AudioPlayHead::TimeSignature{4, 4});
            head.info.setPpqPosition(place);
            head.info.setPpqPositionOfLastBarStart(std::floor(place / 4.0) * 4.0);
            head.info.setIsLooping(timeline.loop.has_value());
            if (timeline.loop)
                head.info.setLoopPoints(juce::AudioPlayHead::LoopPoints{timeline.loop->first, timeline.loop->second});
            buffer.setSize(2, count, false, false, true);
            auto sample = place;
            for (int i = 0; i < count; ++i) {
                buffer.setSample(0, i, kLevel);
                buffer.setSample(1, i, code(frame + i));
                const auto step = timeline.continuous ? timeline.bpmAt(sample) / 60.0 / rate : perFrame;
                ppq.push_back(sample);
                known.push_back(place + static_cast<double>(i) * perFrame);
                beatsPerFrame.push_back(perFrame);
                sample += step;
            }
            if (bypass)
                processor->processBlockBypassed(buffer, midi);
            else
                processor->processBlock(buffer, midi);
            for (int i = 0; i < count; ++i) {
                left.push_back(buffer.getSample(0, i));
                right.push_back(buffer.getSample(1, i));
            }
            const auto& cutter = processor->getCutter();
            for (; drained < cutter.playedCutCount(); ++drained)
                if (const auto cut = cutter.playedCut(drained))
                    cuts.push_back(*cut);
            frame += count;
            done += count;
            place = sample;
            if (timeline.loop && place >= timeline.loop->second - 1.0e-9)
                place = timeline.loop->first + (place - timeline.loop->second);
        }
    }

    // Mode and Spectral as a user sets them, applied while the host is stopped (the plug-in applies a latency change
    // only then, and tells the host).
    void switchTo(bool studio, bool spectral) {
        setup.studio = studio;
        setup.spectral = spectral;
        setParam(*processor, P::mode, studio ? 1.0f : 0.0f);
        setParam(*processor, P::spectral, spectral ? 1.0f : 0.0f);
        head.info.setIsPlaying(false);
        head.info.setPpqPosition(0.0);
        juce::AudioBuffer<float> stopped(2, 64);
        stopped.clear();
        juce::MidiBuffer midi;
        processor->processBlock(stopped, midi);
        processor->applyRequestedMode();
        latency = processor->getLatencySamples();
    }

    double rate;
    Setup setup;
    std::unique_ptr<LivecutAudioProcessor> processor;
    Head head;
    int latency = 0;
    std::optional<double> loopEnd;
    std::int64_t frame = 0;
    std::uint64_t drained = 0;
    // Each input frame's place on the host's timeline, the place the plug-in can know (its block's first sample's,
    // advanced at the block's tempo: the same, unless the tempo moves within a block), and its length there.
    std::vector<double> ppq, known, beatsPerFrame;
    std::vector<float> left, right;
    std::vector<Cutter::PlayedCut> cuts;
};

std::function<int()> fixed(int size) {
    return [size] { return size; };
}
// Sizes a host splitting at automation or loop points might give: anything from 1 to `most`.
std::function<int()> scattered(unsigned seed, int most) {
    auto engine = std::make_shared<std::mt19937>(seed);
    return [engine, most] { return std::uniform_int_distribution<int>(1, most)(*engine); };
}

// What a run measured, in frames.
struct Measured {
    std::size_t cuts = 0, blocks = 0, unheard = 0;
    std::size_t atLoopEnd = 0; // placed on the loop's end yet started in the pass, which the host wraps first
    double worstBlock = 0.0;   // a block's first cut from its place on the host's timeline
    double worstCut = 0.0;     // any cut from its planned place on the host's timeline
    double worstHost = 0.0;    // any cut from its place on the timeline the host really played
    std::string firstProblem;

    void problem(const std::string& what) {
        if (firstProblem.empty())
            firstProblem = what;
    }
};

// Every cut the engine started: where the host's timeline put it against where it was planned, and whether the output
// plays it there, the reported latency later, from the frame the engine read.
Measured measure(const Bench& bench) {
    Measured m;
    const auto frames = static_cast<std::int64_t>(bench.left.size());
    const auto seamless = bench.setup.procedure >= 4; // Rush and Loops join their cuts without the envelope
    // Rush's and Loops' joins crossfade for 2 ms: read the cut past them.
    const auto probe = seamless ? static_cast<std::int64_t>(std::ceil(0.0025 * bench.rate)) + 1 : 1;
    for (const auto& cut : bench.cuts) {
        const auto heard = cut.outputFrame + bench.latency;
        if (cut.outputFrame < 1 || heard + probe >= frames || cut.gateFrames <= probe)
            continue;
        const auto r = static_cast<std::size_t>(cut.outputFrame);
        const auto step = bench.beatsPerFrame[r];
        const auto planned = static_cast<double>(cut.phraseBar) * 4.0 + cut.start * 4.0 / kUnitsPerBar;
        // A cut placed on the loop's end would be nearest the pass's last frame when the end lies in that frame's later
        // half, but the host wraps before its place comes (Live's loop end is exclusive): it must not start in the
        // pass, where it would only fade out under what follows the wrap, never heard. Counted, and none may.
        if (bench.loopEnd && planned >= *bench.loopEnd - 1.0e-9 && r + 1 < bench.ppq.size() &&
            bench.ppq[r + 1] < bench.ppq[r]) {
            ++m.atLoopEnd;
            continue;
        }
        ++m.cuts;
        const auto at = static_cast<std::size_t>(heard);
        const auto startOk = seamless || [&] {
            const auto first = decode(bench.left[at], bench.right[at], cut.sourceFrame);
            return first && *first == cut.sourceFrame;
        }();
        const auto read = decode(bench.left[at + static_cast<std::size_t>(probe)],
                                 bench.right[at + static_cast<std::size_t>(probe)], cut.sourceFrame + probe);
        if (!startOk || !read || *read != cut.sourceFrame + probe) {
            ++m.unheard;
            std::ostringstream s;
            s << "the cut the engine started at frame " << cut.outputFrame << " (reading " << cut.sourceFrame
              << ") is not heard at " << heard << (read ? "" : " (silent)")
              << (read ? " (it plays frame " + std::to_string(*read - probe) + ")" : "");
            m.problem(s.str());
        }
        const auto off = (bench.known[r] - planned) / step;
        m.worstHost = std::max(m.worstHost, std::abs(bench.ppq[r] - planned) / step);
        if (cut.cut == 0) {
            const auto blockPpq = static_cast<double>(cut.phraseBar) * 4.0 + cut.blockStart * 4.0 / kUnitsPerBar;
            const auto blockOff = std::abs(bench.known[r] - blockPpq) / step;
            if (blockOff > 0.5 + 1.0e-6) {
                std::ostringstream s;
                s << "the block at unit " << cut.blockStart << " of the phrase at bar " << cut.phraseBar << " starts "
                  << (bench.known[r] - blockPpq) / step << " frames from its place";
                m.problem(s.str());
            }
            m.worstBlock = std::max(m.worstBlock, blockOff);
            ++m.blocks;
        }
        if (std::abs(off) > 0.5 + 1.0e-6) {
            std::ostringstream s;
            s << "cut " << cut.cut << " of the block at unit " << cut.blockStart << " of the phrase at bar "
              << cut.phraseBar << " starts " << off << " frames from its place";
            m.problem(s.str());
        }
        m.worstCut = std::max(m.worstCut, std::abs(off));
    }
    return m;
}

void check(const Measured& m, std::size_t fewest = 8) {
    INFO(m.firstProblem);
    INFO(m.atLoopEnd << " cut(s) on the loop's end started in the pass");
    CHECK(m.cuts >= fewest);
    CHECK(m.atLoopEnd == 0);
    CHECK(m.unheard == 0);
    CHECK(m.worstBlock <= 0.5 + 1.0e-6); // the frame nearest the block's place
    CHECK(m.worstCut <= 0.5 + 1.0e-6);   // and every cut's
}

std::int64_t seconds(double s, double rate) { return static_cast<std::int64_t>(std::llround(s * rate)); }

// What a host hears about the plug-in: each latency change, with the latency it then reports.
struct HostListener final : juce::AudioProcessorListener {
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor* processor, const ChangeDetails& details) override {
        if (details.latencyChanged)
            told.push_back(processor->getLatencySamples());
    }
    std::vector<int> told;
};

// The first frame where the output isn't the input `latency` frames later (silence before), or -1.
std::int64_t firstMismatch(const Bench& bench) {
    for (std::size_t n = 0; n < bench.left.size(); ++n) {
        const auto from = static_cast<std::int64_t>(n) - bench.latency;
        const auto left = from >= 0 ? kLevel : 0.0f;
        const auto right = from >= 0 ? code(from) : 0.0f;
        if (bench.left[n] != left || bench.right[n] != right)
            return static_cast<std::int64_t>(n);
    }
    return -1;
}

// Every cut of a 174.5 bpm run (a tempo whose grid falls between frames) in `block`-frame blocks (0: scattered sizes).
void checkSteadyGrid(double rate, int block, bool studio) {
    const auto spectral = GENERATE(false, true);
    const auto procedure = GENERATE(0, 1, 2, 3, 4, 5);
    Setup setup{studio, spectral, procedure};
    CAPTURE(rate, describe(setup), block);
    Bench bench(rate, setup, true);
    Timeline timeline;
    timeline.bpmAt = [](double) { return 174.5; };
    bench.run(seconds(3.0, rate) + bench.latency, block > 0 ? fixed(block) : scattered(11, 3000), timeline);
    check(measure(bench));
}

// Every cut through `timeline`, `secs` long, in every mode, for procedures that lay their cuts out differently: plain
// blocks, Bounce's, Rush's rolls and Loops' replays.
void checkTransport(const Timeline& timeline, double secs) {
    // 48 kHz and steady blocks are the grid tests'; a tiny odd block and scattered ones move what the host changes.
    const auto [rate, block] =
        GENERATE(Catch::Generators::table<double, int>({{44100.0, 7}, {44100.0, 0}, {96000.0, 0}}));
    const auto studio = GENERATE(false, true);
    const auto spectral = GENERATE(false, true);
    const auto procedure = GENERATE(0, 3, 4, 5);
    const Setup setup{studio, spectral, procedure};
    CAPTURE(rate, describe(setup), block);
    Bench bench(rate, setup, true);
    bench.run(seconds(secs, rate) + bench.latency, block > 0 ? fixed(block) : scattered(5, 3000), timeline);
    check(measure(bench));
}
} // namespace

// Each test case has a time limit of its own, so these four share the sweep out evenly: 96 kHz is about as many samples
// as 44.1 and 48 kHz together. A block of 0 is scattered sizes, odd and tiny.
TEST_CASE("Every cut is heard on the host's grid, the reported latency later, in every mode at 44.1 and 48 kHz",
          "[timing][grid]") {
    checkSteadyGrid(GENERATE(44100.0, 48000.0), GENERATE(4096, 0), GENERATE(false, true));
}

TEST_CASE("Every cut is heard on the host's grid, the reported latency later, in every mode at 96 kHz",
          "[timing][grid]") {
    checkSteadyGrid(96000.0, GENERATE(4096, 0), GENERATE(false, true));
}

TEST_CASE("Every cut is heard on the host's grid in one-sample blocks too, in Live", "[timing][grid]") {
    checkSteadyGrid(44100.0, 1, false);
}

TEST_CASE("Every cut is heard on the host's grid in one-sample blocks too, in Studio", "[timing][grid]") {
    checkSteadyGrid(44100.0, 1, true);
}

TEST_CASE("Cuts stay on the grid when the transport starts mid-bar", "[timing][transport]") {
    Timeline timeline;
    timeline.startPpq = 3.0 * 4.0 + 1.37;
    timeline.bpmAt = [](double) { return 172.0; };
    checkTransport(timeline, 3.0);
}

TEST_CASE("Cuts stay on the grid through Live's loop brace, which wraps mid-phrase off the frame grid",
          "[timing][transport]") {
    Timeline timeline;
    timeline.bpmAt = [](double) { return 174.5; };
    timeline.loop = std::make_pair(4.0, 13.0); // two bars and a quarter, from bar 2
    checkTransport(timeline, 6.0);
}

TEST_CASE("Cuts stay on the grid through tempo steps between non-integer tempos", "[timing][transport]") {
    Timeline timeline;
    timeline.bpmAt = [](double ppq) { return ppq < 6.3 ? 172.0 : ppq < 14.1 ? 174.5 : 140.25; };
    checkTransport(timeline, 6.0);
}

TEST_CASE("Cuts stay on the grid as the tempo ramps, a new tempo every block", "[timing][transport]") {
    Timeline timeline;
    timeline.bpmAt = [](double ppq) { return 120.0 + 3.0 * ppq; };
    checkTransport(timeline, 4.0);
}

TEST_CASE("Cuts stay on the grid the host can know as the tempo ramps within each block", "[timing][transport]") {
    // The host reports each block's tempo at its first sample and integrates the ramp across it: the next block starts
    // further on than that tempo says. Each block re-anchors the cuts to the host's place (LivePlayer::retime).
    Timeline timeline;
    timeline.bpmAt = [](double ppq) { return 120.0 + 3.0 * ppq; };
    timeline.continuous = true;
    checkTransport(timeline, 4.0);
}

TEST_CASE("A tempo step inside a block plays the phrase on, every block of it on the host's grid",
          "[timing][transport]") {
    constexpr double rate = 48000.0;
    constexpr std::int64_t stepAt = 2048 * 10 + 1024; // half way through one of the host's blocks
    constexpr std::ptrdiff_t fewest = 8;              // blocks that start after the step
    const auto to = GENERATE(100.0, 123.0, 140.0);
    const auto offset = GENERATE(0, 12000, -12000);
    const auto procedure = GENERATE(0, 3, 4, 5);
    // The blocks as they started: the phrase's bar, the unit, and how far past its place the host was, in frames.
    struct Start {
        std::int64_t bar;
        double unit, late, skipped;
        bool afterStep;
    };
    const auto play = [&](const Setup& setup, int block, bool insideBlock) {
        Bench bench(rate, setup, true);
        setParam(*bench.processor, P::syncSamples, static_cast<float>(offset));
        Timeline timeline;
        timeline.startPpq = 4.0;
        const auto step = 4.0 + static_cast<double>(stepAt) * 120.0 / 60.0 / rate - 1.0e-7;
        timeline.bpmAt = [to, step](double ppq) { return ppq < step ? 120.0 : to; };
        timeline.continuous = insideBlock;
        const auto heard = [&bench](const Cutter::PlayedCut& cut) {
            return cut.cut == 0 && cut.outputFrame >= 1 &&
                   cut.outputFrame + bench.latency < static_cast<std::int64_t>(bench.left.size());
        };
        // They come within five bars; a case ends as soon as it has them.
        bench.run(stepAt + seconds(20.0 * 60.0 / to, rate) + bench.latency, fixed(block), timeline, false, [&] {
            return std::ranges::count_if(
                       bench.cuts, [&](const auto& cut) { return heard(cut) && cut.outputFrame > stepAt; }) >= fewest;
        });
        std::vector<Start> starts;
        for (const auto& cut : bench.cuts) {
            if (!heard(cut))
                continue;
            const auto r = static_cast<std::size_t>(cut.outputFrame);
            const auto planned = static_cast<double>(cut.phraseBar) * 4.0 + cut.blockStart * 4.0 / kUnitsPerBar;
            const auto late = [&](std::size_t n) {
                return (bench.known[n] - planned) / bench.beatsPerFrame[n] - static_cast<double>(offset);
            };
            starts.push_back({cut.phraseBar, cut.blockStart, late(r), late(r - 1), cut.outputFrame > stepAt});
        }
        return starts;
    };
    // The same song, its tempo stepping between two blocks.
    const auto wanted = play(Setup{false, false, procedure}, 1024, false);
    CHECK(std::ranges::count_if(wanted, &Start::afterStep) >= fewest);
    for (const bool studio : {false, true}) {
        const Setup setup{studio, false, procedure};
        CAPTURE(to, offset, describe(setup));
        const auto starts = play(setup, 2048, true);
        CHECK(std::ranges::count_if(starts, &Start::afterStep) >= fewest);
        for (std::size_t i = 0; i < std::min(starts.size(), wanted.size()); ++i) {
            INFO("block " << i << " starts at unit " << starts[i].unit << " of the phrase at bar " << starts[i].bar
                          << ", wanted unit " << wanted[i].unit << " of the phrase at bar " << wanted[i].bar);
            REQUIRE(starts[i].bar == wanted[i].bar);
            REQUIRE(starts[i].unit == wanted[i].unit);
            // On the frame nearest its place, or the first one past it where the host's place moved over it.
            CHECK(starts[i].late >= -0.5 - 1.0e-4);
            CHECK(starts[i].skipped <= -0.5 + 1.0e-4);
        }
    }
}

TEST_CASE("Mix 0 and the host's bypass play the input exactly the reported latency later, in every mode, rate and "
          "block size",
          "[timing][latency]") {
    const auto rate = GENERATE(44100.0, 48000.0, 96000.0);
    const auto studio = GENERATE(false, true);
    const auto spectral = GENERATE(false, true);
    const auto block = GENERATE(1, 13, 4096, 0); // 0: scattered sizes
    const auto bypass = GENERATE(false, true);
    CAPTURE(rate, studio, spectral, block, bypass);
    juce::ScopedJuceInitialiser_GUI messages; // a Mode or Spectral change applies on the message thread
    // Set up in Live, then switched as a user would, stopped: the latency changes and the host is told it, once.
    Bench bench(rate, Setup{false, false, 0, 0.0f});
    REQUIRE(bench.latency == 0);
    HostListener host;
    bench.processor->addListener(&host);
    bench.switchTo(studio, spectral);
    bench.processor->removeListener(&host);
    if (studio || spectral) {
        CHECK(bench.latency >= (studio ? static_cast<int>(std::lround(0.5 * rate)) : 0) + (spectral ? 1024 : 0));
        CHECK(host.told == std::vector<int>{bench.latency});
    } else
        CHECK(host.told.empty());
    // In realtime, as Live plays: the delay processed is the latency reported, to the sample, wherever blocks fall.
    Timeline timeline;
    timeline.bpmAt = [](double) { return 174.5; };
    bench.run(seconds(0.25, rate) + bench.latency, block > 0 ? fixed(block) : scattered(3, 3000), timeline, bypass);
    CHECK(firstMismatch(bench) == -1);
}

TEST_CASE("An offline bounce in large blocks is the realtime render in small ones, sample for sample",
          "[timing][offline]") {
    // Live's export renders offline in large blocks; playback is realtime in whatever blocks the audio device asks
    // for. (A host reports its tempo once a block, so under tempo changes blocks that fall differently are different
    // timelines: the grid tests hold each to its own.) Spectral's renders are held to the same in the tests below.
    const auto rate = GENERATE(44100.0, 96000.0);
    const auto studio = GENERATE(false, true);
    const auto procedure = GENERATE(0, 3, 4, 5);
    const Setup setup{studio, false, procedure};
    CAPTURE(rate, describe(setup));
    Timeline timeline;
    timeline.bpmAt = [](double) { return 174.5; };
    Bench bounce(rate, setup, true);
    bounce.run(seconds(4.0, rate) + bounce.latency, fixed(8192), timeline);
    Bench played(rate, setup, false);
    played.run(seconds(4.0, rate) + played.latency, scattered(9, 700), timeline);
    REQUIRE(bounce.latency == played.latency);
    REQUIRE(bounce.cuts.size() > 8);
    CHECK(bounce.left == played.left);
    CHECK(bounce.right == played.right);
}

TEST_CASE("With Spectral, an offline bounce is the same in any blocks", "[timing][offline]") {
    const auto studio = GENERATE(false, true);
    const auto procedure = GENERATE(0, 5);
    const Setup setup{studio, true, procedure};
    CAPTURE(describe(setup));
    constexpr double rate = 48000.0;
    Timeline timeline;
    timeline.bpmAt = [](double) { return 174.5; };
    Bench large(rate, setup, true);
    large.run(seconds(3.0, rate) + large.latency, fixed(8192), timeline);
    Bench small(rate, setup, true);
    small.run(seconds(3.0, rate) + small.latency, scattered(13, 300), timeline);
    REQUIRE(large.cuts.size() > 4);
    CHECK(large.left == small.left);
    CHECK(large.right == small.right);
}

TEST_CASE("With Spectral, a bounce the host calls realtime but renders faster is the offline bounce, sample for sample",
          "[timing][offline][spectral]") {
    // Live's VST3 export reports realtime (JUCE's isNonRealtime() stays false) and renders as fast as it can, in
    // blocks of any size. Spectral's results must come out all the same: nothing in it may depend on how much time
    // the host leaves between blocks.
    const auto studio = GENERATE(false, true);
    const auto procedure = GENERATE(0, 5);
    // A whole buffer at once, twice Spectral's 4096-frame guard; an audio device's sizes; any size at all.
    const auto host = GENERATE(as<std::string>{}, "whole buffers", "device blocks", "any blocks");
    Setup setup{studio, true, procedure};
    setup.spectralMix = 1.0f;
    setup.smear = 300.0f; // an effect no other path makes
    CAPTURE(describe(setup), host);
    constexpr double rate = 48000.0;
    Timeline timeline;
    timeline.bpmAt = [](double) { return 174.5; };
    Bench bounce(rate, setup, true);
    bounce.run(seconds(3.0, rate) + bounce.latency, fixed(8192), timeline);

    Bench rendered(rate, setup, false);
    const auto blocks = host == "whole buffers"   ? fixed(8192)
                        : host == "device blocks" ? scattered(19, 700)
                                                  : scattered(29, 8192);
    rendered.run(seconds(3.0, rate) + rendered.latency, blocks, timeline);

    REQUIRE(bounce.latency == rendered.latency);
    REQUIRE(bounce.cuts.size() > 4);
    CHECK(firstMismatch(bounce) != -1); // the bounce is processed, not the input passed through
    CHECK(rendered.processor->getDisplayState().spectralFault.load() == livecut::spectral::Fault::none);
    CHECK(rendered.left == bounce.left);
    CHECK(rendered.right == bounce.right);
}

TEST_CASE("The phrase kept for drag-out is the heard phrase, from its bar line to the next", "[timing][capture]") {
    const auto rate = GENERATE(44100.0, 96000.0);
    const auto studio = GENERATE(false, true);
    const auto spectral = GENERATE(false, true);
    const auto procedure = GENERATE(0, 5);
    const Setup setup{studio, spectral, procedure};
    CAPTURE(rate, describe(setup));
    Bench bench(rate, setup, true);
    setParam(*bench.processor, P::phraseMax, 1.0f); // one-bar phrases
    Timeline timeline;
    timeline.bpmAt = [](double) { return 174.5; };
    bench.run(seconds(5.0, rate) + bench.latency, scattered(17, 2000), timeline);
    auto kept = bench.processor->getCaptureService().rolling().acquireLatest();
    REQUIRE(kept);
    const auto keptLeft = kept.channel(0), keptRight = kept.channel(1);
    // Where each phrase starts, in the frames the engine rendered.
    std::vector<std::int64_t> starts;
    for (const auto& cut : bench.cuts)
        if (cut.cut == 0 && cut.blockStart == 0.0)
            starts.push_back(cut.outputFrame);
    REQUIRE(starts.size() >= 2);
    // The kept phrase is one of them, heard: every sample of the output from its first frame, the latency after its
    // start, up to the next phrase's.
    std::optional<std::size_t> match;
    for (std::size_t i = 0; i + 1 < starts.size(); ++i) {
        const auto from = static_cast<std::size_t>(starts[i] + bench.latency);
        if (static_cast<std::int64_t>(keptLeft.size()) != starts[i + 1] - starts[i] ||
            from + keptLeft.size() > bench.left.size())
            continue;
        if (std::equal(keptLeft.begin(), keptLeft.end(), bench.left.begin() + static_cast<std::ptrdiff_t>(from)) &&
            std::equal(keptRight.begin(), keptRight.end(), bench.right.begin() + static_cast<std::ptrdiff_t>(from)))
            match = i;
    }
    REQUIRE(match);
    // And its first frame is the one nearest its bar line.
    const auto r = static_cast<std::size_t>(starts[*match]);
    const auto barPpq = std::round(bench.known[r] / 4.0) * 4.0;
    CHECK(std::abs(bench.known[r] - barPpq) / bench.beatsPerFrame[r] <= 0.5 + 1.0e-6);
}

// Not a check: prints the worst timing errors per scenario, in frames, for a before/after table
// (`LivecutTests "[.report]"`).
TEST_CASE("Timing report", "[.report]") {
    struct Scenario {
        const char* name;
        Timeline timeline;
        double secs;
    };
    std::vector<Scenario> scenarios(6);
    scenarios[0] = {"steady 174.5 bpm", {}, 4.0};
    scenarios[0].timeline.bpmAt = [](double) { return 174.5; };
    scenarios[1] = {"starts mid-bar, 172 bpm", {}, 4.0};
    scenarios[1].timeline.startPpq = 13.37;
    scenarios[1].timeline.bpmAt = [](double) { return 172.0; };
    scenarios[2] = {"loop brace 4-13, 174.5 bpm", {}, 9.0};
    scenarios[2].timeline.bpmAt = [](double) { return 174.5; };
    scenarios[2].timeline.loop = std::make_pair(4.0, 13.0);
    scenarios[3] = {"tempo steps 172/174.5/140.25", {}, 7.0};
    scenarios[3].timeline.bpmAt = [](double ppq) { return ppq < 6.3 ? 172.0 : ppq < 14.1 ? 174.5 : 140.25; };
    scenarios[4] = {"ramp, a tempo every block", {}, 6.0};
    scenarios[4].timeline.bpmAt = [](double ppq) { return 120.0 + 3.0 * ppq; };
    scenarios[5] = {"ramp within blocks", {}, 6.0};
    scenarios[5].timeline.bpmAt = [](double ppq) { return 120.0 + 3.0 * ppq; };
    scenarios[5].timeline.continuous = true;
    std::cout << "| Scenario (44.1 kHz, Live and Studio, all procedures, blocks 512 and scattered) | Worst block start "
                 "| Worst cut | Worst cut vs the true timeline | Cuts not heard |\n|---|---|---|---|---|\n";
    for (const auto& scenario : scenarios) {
        Measured worst;
        for (const bool studio : {false, true})
            for (int procedure = 0; procedure < 6; ++procedure)
                for (const int block : {512, 0}) {
                    Bench bench(44100.0, Setup{studio, false, procedure}, true);
                    bench.run(seconds(scenario.secs, 44100.0) + bench.latency,
                              block > 0 ? fixed(block) : scattered(5, 3000), scenario.timeline);
                    const auto m = measure(bench);
                    worst.cuts += m.cuts;
                    worst.unheard += m.unheard;
                    worst.worstBlock = std::max(worst.worstBlock, m.worstBlock);
                    worst.worstCut = std::max(worst.worstCut, m.worstCut);
                    worst.worstHost = std::max(worst.worstHost, m.worstHost);
                }
        std::cout << "| " << scenario.name << " | " << worst.worstBlock << " | " << worst.worstCut << " | "
                  << worst.worstHost << " | " << worst.unheard << " of " << worst.cuts << " |\n";
    }
}

TEST_CASE("A MIDI press just after a bar cannot launch on the previous sixteenth", "[timing][livecut3]") {
    const int block = GENERATE(64, 256, 1024);
    const bool studio = GENERATE(false, true);
    Head head;
    auto proc = std::make_unique<LivecutAudioProcessor>();
    useClassicSurface(*proc);
    setParam(*proc, P::play, 1);
    setParam(*proc, P::midiNotes, 1.0f);
    setParam(*proc, P::mode, studio ? 1.0f : 0.0f);
    proc->setPlayHead(&head);
    proc->setPlayConfigDetails(2, 2, 48000, block);
    proc->prepareToPlay(48000, block);
    head.info.setIsPlaying(true);
    head.info.setBpm(120);
    head.info.setTimeSignature(juce::AudioPlayHead::TimeSignature{4, 4});
    juce::AudioBuffer<float> buffer(2, block);
    constexpr int press = 96100;
    for (int t = 0; t < 130000; t += block) {
        head.info.setPpqPosition(t / 24000.0);
        head.info.setPpqPositionOfLastBarStart(4.0 * (t / 96000));
        juce::MidiBuffer midi;
        if (press >= t && press < t + block)
            midi.addEvent(juce::MidiMessage::noteOn(1, 36, .85f), press - t);
        buffer.clear();
        proc->processBlock(buffer, midi);
    }
    auto cut = proc->getCutter().playedCut(0);
    REQUIRE(cut);
    CHECK(cut->outputFrame == 102000);
}

TEST_CASE("Locked pad audio and the recorded take agree on every attack", "[livecut3][pads]") {
    const int block = GENERATE(64, 256, 1024);
    const int offset = GENERATE(0, 321);
    const bool studio = GENERATE(false, true);
    Head head;
    auto proc = std::make_unique<LivecutAudioProcessor>();
    setParam(*proc, P::mode, studio ? 1.f : 0.f);
    setParam(*proc, P::midiNotes, 1.f);
    setParam(*proc, P::syncSamples, static_cast<float>(offset));
    setParam(*proc, P::swing, .65f);
    setParam(*proc, P::padScatter, 1.f);
    proc->setPlayHead(&head);
    proc->setPlayConfigDetails(2, 2, 48000, block);
    proc->prepareToPlay(48000, block);
    head.info.setIsPlaying(true);
    head.info.setBpm(120);
    head.info.setTimeSignature(juce::AudioPlayHead::TimeSignature{4, 4});
    juce::AudioBuffer<float> buffer(2, block);
    std::vector<int> hits;
    for (int t = 0; t < 250000; t += block) {
        head.info.setPpqPosition(t / 24000.);
        head.info.setPpqPositionOfLastBarStart(4.0 * (t / 96000));
        juce::MidiBuffer midi;
        const int down = 96000 + offset, up = 192000 + offset;
        if (down >= t && down < t + block)
            midi.addEvent(juce::MidiMessage::noteOn(1, 37, 1.f), down - t);
        if (up >= t && up < t + block)
            midi.addEvent(juce::MidiMessage::noteOff(1, 37), up - t);
        buffer.clear();
        for (int i = 0; i < block; ++i)
            if ((t + i - offset) % 24000 == 0)
                for (int ch = 0; ch < 2; ++ch)
                    buffer.setSample(ch, i, .4f);
        proc->processBlock(buffer, midi);
        for (int i = 0; i < block; ++i)
            if (buffer.getSample(0, i) > .2f) {
                const int n = t + i - proc->getLatencySamples() - offset;
                if (n >= 0 && n < 216000)
                    hits.push_back(n);
            }
    }
    std::vector<int> expected;
    for (int n = 0; n < 216000; n += 6000)
        if (n % 24000 == 0 || (n >= 96000 && n < 192000))
            expected.push_back(n);
    CHECK(hits == expected);
    const auto v = proc->telemetry.read();
    CHECK(v.activePad == -1);
    CHECK(v.hasTake);
    CHECK(v.calibrated);
    CHECK(v.syncError == 0);
    for (auto p : v.lastTake)
        CHECK(p == 2);
    livecut::CapturedPhrase clip;
    lc::BarSummary meta;
    int count = 0;
    auto& bars = proc->getCaptureService().bars();
    REQUIRE(bars.copyLatestBars(1, clip, meta, count, false));
    CHECK(clip.size() == 96000);
    for (unsigned i = 0; i < 16; ++i)
        CHECK(clip.channels[0][6000 * i] > .2f);
}

TEST_CASE("Snare roll plays the break's snares and Kick roll its kicks, over a bass line",
          "[livecut3][pads][drumhits]") {
    using livecut::engine::testing::LabelledBreak;
    const auto kit = GENERATE(LabelledBreak::Kit::acoustic, LabelledBreak::Kit::machine, LabelledBreak::Kit::bright);
    const bool kicks = GENERATE(false, true);
    constexpr int step = 6000, bar = 16 * step, press = 3 * bar;
    // The latest snare before each bar of the roll is on a kick, and the latest kick has a snare on it.
    const LabelledBreak drums(kit, {5, "K.h.S.h.K.h.B.h."}, .12, step);
    Head head;
    auto proc = std::make_unique<LivecutAudioProcessor>();
    setParam(*proc, P::mode, 0);
    setParam(*proc, P::midiNotes, 1.f);
    setParam(*proc, P::padMove1, kicks ? 12.f : 11.f);
    proc->setPlayHead(&head);
    proc->setPlayConfigDetails(2, 2, LabelledBreak::rate, step);
    proc->prepareToPlay(LabelledBreak::rate, step);
    head.info.setIsPlaying(true);
    head.info.setBpm(120);
    head.info.setTimeSignature(juce::AudioPlayHead::TimeSignature{4, 4});
    juce::AudioBuffer<float> buffer(2, step);
    CAPTURE(static_cast<int>(kit), kicks);
    std::string rolled;
    for (int t = 0; t < press + bar; t += step) {
        head.info.setPpqPosition(t / (4. * step));
        head.info.setPpqPositionOfLastBarStart(4. * (t / bar));
        juce::MidiBuffer midi;
        if (t == press)
            midi.addEvent(juce::MidiMessage::noteOn(1, 36, 1.f), 0);
        for (int ch = 0; ch < 2; ++ch)
            std::copy_n(drums.samples.begin() + t, step, buffer.getWritePointer(ch));
        proc->processBlock(buffer, midi);
        REQUIRE(proc->getLatencySamples() == 0);
        if (t < press)
            continue;
        // The strike this sixteenth is a copy of: the one it matches best, past the splice's own fade.
        char from = '?';
        double best = .99;
        for (const auto& strike : drums.strikes) {
            double both = 0, out = 0, in = 0;
            for (int i = 200; i < 2400 && strike.at < t; ++i) {
                const double y = buffer.getSample(0, i), x = drums.samples[static_cast<std::size_t>(strike.at + i)];
                both += x * y;
                out += y * y;
                in += x * x;
            }
            if (const double match = both / std::sqrt(std::max(1.e-12, out * in)); match > best) {
                best = match;
                from = strike.drum;
            }
        }
        rolled += from;
    }
    CHECK(rolled == std::string(16, kicks ? 'K' : 'S'));
}

// A flat signal makes a click easy to measure. Every discontinuity is introduced
// by the cutter, so test the output samples rather than a scheduled fade length.
TEST_CASE("Pad splices, gates, releases and changes of surface obey Slice fades", "[livecut3][pads][fade]") {
    const int curve = GENERATE(0, 1, 2);
    const auto render = [&](float deClick, float attack, float release) {
        auto p = std::make_unique<LivecutAudioProcessor>();
        setParam(*p, P::midiNotes, 1.f);
        setParam(*p, P::declick, deClick);
        setParam(*p, P::sliceAttack, attack);
        setParam(*p, P::sliceRelease, release);
        setParam(*p, P::sliceCurve, static_cast<float>(curve));
        setParam(*p, P::padGate, .5f);
        setParam(*p, P::padMask2, 65531);
        constexpr int block = 100;
        Head head;
        p->setPlayHead(&head);
        p->setPlayConfigDetails(2, 2, 48000, block);
        p->prepareToPlay(48000, block);
        head.info.setIsPlaying(true);
        head.info.setBpm(120);
        head.info.setTimeSignature(juce::AudioPlayHead::TimeSignature{4, 4});
        juce::AudioBuffer<float> audio(2, block);
        std::vector<float> output;
        for (int t = 0; t < 60000; t += block) {
            head.info.setPpqPosition(t / 24000.);
            head.info.setPpqPositionOfLastBarStart(0.);
            juce::MidiBuffer midi;
            if (t == 6000)
                midi.addEvent(juce::MidiMessage::noteOn(1, 37, 1.f), 0);
            if (t == 30000)
                midi.addEvent(juce::MidiMessage::noteOff(1, 37), 0);
            if (t == 36000)
                midi.addEvent(juce::MidiMessage::noteOn(1, 36, 1.f), 0);
            if (t == 45000) {
                setParam(*p, P::padMode, 0);
                setParam(*p, P::play, 0);
            }
            for (int c = 0; c < 2; ++c)
                std::fill_n(audio.getWritePointer(c), block, .3f);
            p->processBlock(audio, midi);
            output.insert(output.end(), audio.getReadPointer(0), audio.getReadPointer(0) + block);
        }
        return output;
    };
    const auto maxStep = [](const auto& x) {
        float peak = 0;
        for (std::size_t i = 1; i < 46500; ++i)
            peak = std::max(peak, std::abs(x[i] - x[i - 1]));
        return peak;
    };
    const auto hard = render(0, 0, 0);
    const auto smooth = render(5, 0, 0);
    const auto shaped = render(5, 20, 35);
    CAPTURE(curve, maxStep(hard), maxStep(smooth), maxStep(shaped));
    CHECK(maxStep(hard) > .26f);
    CHECK(maxStep(smooth) < .008f);
    CHECK(maxStep(shaped) < .008f);
    CHECK(shaped[12250] < smooth[12250] - .05f);
    CHECK(shaped[14800] < smooth[14800] - .02f);
}

TEST_CASE("Pitched pad reads join cleanly on a sustained bass note", "[livecut3][pads][fade]") {
    const auto tune = GENERATE(-7.f, 0.f, 7.f, 12.f);
    for (int move = 0; move < static_cast<int>(lc::choices::padMoves.size()); ++move) {
        Head head;
        auto p = std::make_unique<LivecutAudioProcessor>();
        setParam(*p, P::declick, 4.f);
        setParam(*p, P::padMove1, static_cast<float>(move));
        setParam(*p, P::padPitch, tune);
        setParam(*p, P::play, 0);
        constexpr int block = 256;
        p->setPlayHead(&head);
        p->setPlayConfigDetails(2, 2, 48000, block);
        p->prepareToPlay(48000, block);
        head.info.setIsPlaying(true);
        head.info.setBpm(120);
        head.info.setTimeSignature(juce::AudioPlayHead::TimeSignature{4, 4});
        juce::AudioBuffer<float> audio(2, block);
        float peak = 0, previous = 0;
        int at = 0;
        for (int t = 0; t < 192000; t += block) {
            head.info.setPpqPosition(t / 24000.);
            head.info.setPpqPositionOfLastBarStart(4.0 * (t / 96000));
            juce::MidiBuffer midi;
            for (int i = 0; i < block; ++i)
                for (int c = 0; c < 2; ++c)
                    audio.setSample(c, i, static_cast<float>(.28 * std::cos(.008037 * (i + t))));
            p->processBlock(audio, midi);
            for (int i = 0; i < block; ++i) {
                const float sample = audio.getSample(0, i);
                if (t + i > 0 && std::abs(sample - previous) > peak) {
                    peak = std::abs(sample - previous);
                    at = t + i;
                }
                previous = sample;
            }
        }
        CAPTURE(tune, move, at);
        CHECK(peak < .025f);
    }
}
