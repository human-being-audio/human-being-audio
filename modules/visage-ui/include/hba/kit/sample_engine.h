// SPDX-License-Identifier: GPL-3.0-or-later
// The pictures of the studio's sample engines, each the control of its engine: Granular's grains over the sound,
// Additive's partials over time, Spectral's measured spectrum. A product hands a picture plain data (the sound, what
// the engine reports it is playing, what its analysis made) and the ids of the parameters its handles move; the
// handles move them through kit::Model with the kit's gestures, and the values sit beside it as compact tapes. Nothing
// here names a product: a sampler's pad and a keyboard voice compose them alike.
//
// What a handle stands for comes from the engine's own law (how far apart the taps read, what Sift keeps), passed in
// as a function, so the picture draws what the engine does and never its own idea of it.
//
// Each picture is two frames: a ground redrawn only when what it shows changes (the sound, the partials, the measured
// spectrum, the values that reshape them) and the Graph over it, which draws what moves (the head, the grains
// sounding, Low and High) and holds the handles. What a picture reads every frame is small (where the head is, the
// grains); what is large (a wave, a model, a spectrum) it reads when its key changes. Place the picture where a
// page's display() would go.
#pragma once

#include "graph.h"
#include "hit.h"

#include <hba/dsp/hit_grid.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace hba::kit::engines {

// A sound's outline: each column's lowest and highest sample, -1..1, evenly across its length.
struct Wave {
    std::vector<float> low, high;
    bool empty() const { return low.empty() || low.size() != high.size(); }
};

// The sound a picture is of, every position a fraction of its length as it lies. A hit plays from `start` to `end`, so
// a sound played backwards has its start on the right.
struct Sound {
    double seconds = 0.0;
    float start = 0.0f, end = 1.0f; // the region a hit plays
    float loop = -1.0f;             // where a loop goes back to, repeating up to `end`; negative: no loop
    float head = -1.0f;             // where the engine reads now; negative while nothing sounds
    double pitch = 1.0;             // the ratio the engine moves the sound's pitch by (its Tune)
    float lo() const { return std::min(start, end); }
    float hi() const { return std::max(start, end); }
    float direction() const { return end < start ? -1.0f : 1.0f; }
    bool looped() const { return loop >= 0.0f && loop != end; }
    // A position as the engine reads it once its head is in the loop: wrapped into the loop, else as it is.
    double folded(double at) const;
};

// ---- Granular -------------------------------------------------------------------------------------------------

// A grain the engine is playing, from its report, all at the sample it sounded last.
struct Grain {
    float at = 0.0f;      // where it read, a fraction of the sound
    float seconds = 0.0f; // the seconds of the sound left in its window from there, negative toward the start
    float level = 0.0f;   // the gain it sounded at, 0..1: its window, less where a crossing or a cut fades it
    float age = 0.0f;     // where it was in its window: 0 at its birth, 1 at its end
    int taper = 0;        // its window's shape (the taper choice's index)
    int tap = 0;          // its stream: 0 the head's own, then each tap further behind it
};

// A grain sounding now as the picture draws it: the whole window it was born with, from where it began reading
// (`from`, a fraction of the sound) over `span` (negative where it reads toward the start), its taper, how far along
// it is and the gain it sounds at there.
struct GrainWindow {
    double from = 0.0, span = 0.0, age = 0.0, level = 0.0;
    int taper = 0, tap = 0;
};

struct GranularSetup {
    int size = -1;                              // a grain's length, in milliseconds
    int spacing = -1;                           // how far apart in the sound the taps read
    int taps = -1;                              // how many streams (a choice, its index + 1); -1: one
    int density = -1;                           // how many grains overlap; -1: not shown in the caption
    int taper = -1;                             // the window's shape (a choice); -1: the law's first
    std::function<Sound()> sound;               // read every frame
    std::function<std::vector<Grain>()> grains; // what sounds now, read every frame it sounds; empty while silent
    // The share of its grains each tap lays now, head first (hba::dsp::grainTapShare): 1 where it lays every grain,
    // less where the voice's budget thins it, 0 where only its attacks sound. Read every frame it sounds; unset or
    // empty, every tap lays all of its own.
    std::function<std::vector<float>()> tapShares;
    std::function<Wave()> wave; // read when `key` changes
    // Changes whenever the sound or its wave does (a new sound, its peaks arriving).
    std::function<float()> key;
    // The engine's laws: how far apart, in seconds of the sound, the taps read at `spacing` with grains `sizeSeconds`
    // long (tap k reads k of these behind the head; monotonic in spacing), and tap k's level against the head's own
    // (unset: every tap as loud).
    std::function<double(double spacing, double sizeSeconds)> tapSeconds;
    std::function<double(int tap)> tapGain;
    // How many seconds of the sound a grain `sizeSeconds` long reads at the sound's pitch (unset: `sizeSeconds`), and
    // its window at `x` (0..1) along it for a taper's index (unset: a Hann window).
    std::function<double(double sizeSeconds, double pitch)> grainSeconds;
    std::function<double(int taper, double x)> window;
};

// Where a tap reads, a fraction of the sound, its level against the head's own, and the share of its grains it lays
// as it plays now (GranularPicture::tapShare; 1 for the parameters as set).
struct TapRead {
    double at = 0.0;
    double level = 1.0;
    int tap = 0;
    double share = 1.0;
};

class GranularPicture final : public Panel {
  public:
    GranularPicture(Context& context, GranularSetup setup);
    void resized() override;
    void tick() override;
    // Reads the sound and, when its key has changed, the data drawn from it: tick() does while the picture is drawn.
    void refresh();
    Graph& graph() { return graph_; }
    // The line above the picture: what it shows as it plays now, from the parameters it was given.
    std::string caption();
    // The taps as the ground draws them: the head where it reads once every tap has begun (each begins as the head
    // passes Start by its offset, and the head stops at End), each tap behind it by the law, those that would read
    // before Start left out, head first. Once the head is in a loop every tap reads, wrapped into it.
    std::vector<TapRead> tapReads(bool played);
    // The seconds of the sound one grain reads, by the law at the sound's pitch.
    double grainSpan(bool played);
    // The window's height at `x` along a grain (0..1), by the taper the parameters choose.
    double windowAt(double x, bool played);
    // The grains sounding now, each with the window it was born with: what it has still to read is its window past
    // `age`, so its whole length is that over 1 - age, and it began that far back along the way it reads. A grain at
    // its very end, which sounds nothing, is left out.
    std::vector<GrainWindow> liveWindows();
    // The share of its grains tap `tap` lays now: what the engine reports once the tap has begun (the head is its
    // offset past Start, or reads in a loop), else 1, for a tap the head has not brought in lays none yet and is
    // thinned by nothing. 1 while nothing sounds.
    double tapShare(int tap);
    // Whether any tap that plays lays fewer than all its grains: what the caption's quiet "thinned" says.
    bool thinned();

  private:
    void paintGround(visage::Canvas& canvas);
    void paintLive(visage::Canvas& canvas, Graph& graph);
    float groundKey();
    double sizeSeconds(bool played);
    double tapSeconds(bool played);
    int taper(bool played);
    double tapGain(int tap) const;
    int taps(bool played);
    // How many tap spacings lie between Start and the Spacing handle: between the last tap and the head.
    int spacings(bool played);

    GranularSetup setup_;
    Sound sound_;
    Wave wave_;
    std::vector<float> shares_;
    float waveKey_ = -1.0e30f;
    hit::Layer& ground_;
    Graph& graph_;
};

// ---- Additive -------------------------------------------------------------------------------------------------

// One partial of the model: its frequency (Hz, 0 where it is silent) and level (0..1, re the loudest partial) at each
// of the model's frames, which lie evenly across the sound.
struct Partial {
    std::vector<float> hz, level;
};

// The model the engine plays.
struct PartialModel {
    std::vector<Partial> partials; // strongest first
    bool analysing = false;        // being made; the picture says so
    float progress = 0.0f;         // how far, 0..1, while analysing
};

struct AdditiveSetup {
    int partials = -1;                   // how many sound, strongest first
    int shift = -1;                      // Hz added to every partial
    std::function<Sound()> sound;        // read every frame
    std::function<PartialModel()> model; // read when `key` changes
    std::function<float()> key;          // changes whenever the model (or its progress) does
};

class AdditivePicture final : public Panel {
  public:
    AdditivePicture(Context& context, AdditiveSetup setup);
    void resized() override;
    void tick() override;
    // Reads the sound and, when its key has changed, the data drawn from it: tick() does while the picture is drawn.
    void refresh();
    Graph& graph() { return graph_; }
    // The line above the picture: what it shows as it plays now, from the parameters it was given.
    std::string caption();

  private:
    void paintGround(visage::Canvas& canvas);
    void paintLive(visage::Canvas& canvas, Graph& graph);
    float groundKey();
    int sounding(bool played);
    float shift(bool played);
    float pitch() const;
    bool ready() const { return !model_.analysing && !model_.partials.empty() && sound_.seconds > 0.0; }

    AdditiveSetup setup_;
    Sound sound_;
    PartialModel model_;
    float modelKey_ = -1.0e30f;
    hit::Layer& ground_;
    Graph& graph_;
};

// ---- Spectral -------------------------------------------------------------------------------------------------

// The engine's newest frame as it sounds, from its report: each band's frequency and level, dB re a full-scale sine.
struct LiveSpectrum {
    std::vector<float> hz, db;
};
// A band of the newest frame as the picture draws it beside the head: its height up the frequency axis and how far
// its level reaches, 0 at kLiveFloorDb and under, 1 at full scale.
struct LiveBand {
    float y = 0.0f, reach = 0.0f;
};
inline constexpr float kLiveFloorDb = -90.0f;

// The picture's frequencies are the ones that sound: the measured spectrum drawn up the axis by the sound's pitch,
// where Low, High, Comb and Formant act on it.
struct SpectralSetup {
    int low = -1, high = -1;      // Hz: nothing sounds below Low or above High
    int sift = -1;                // 0 keeps every bin, 1 a few peaks
    int comb = -1;                // how deep the comb cuts between a root's harmonics
    int formant = -1;             // semitones the spectrum's shape moves (hba::dsp::SpectralEnvelope)
    std::function<Sound()> sound; // read every frame
    // The sound measured as frequency over time (hba::dsp::hit::measure, then toDb: dB re its loudest cell) over
    // its whole length; null while it is being measured. Read when `key` changes.
    std::function<std::shared_ptr<const hba::dsp::hit::Cells>()> spectrum;
    std::function<float()> key; // changes whenever the measured spectrum does
    // The engine's laws, as gains on a bin's amplitude: what Sift leaves of a bin `dbUnderLoudest` (0 or less) under
    // its frame's loudest at `sift`, what Low and High leave of `hz`, and what Comb leaves of `hz` with the sound
    // played at `pitch`. Unset, Sift keeps everything, the band is cut sharp at Low and High and Comb leaves all.
    std::function<double(double dbUnderLoudest, double sift)> siftGain;
    std::function<double(double hz, double low, double high)> bandGain;
    std::function<double(double hz, double comb, double pitch)> combGain;
    std::function<LiveSpectrum()> live; // read every frame; empty while the pad is silent
    float hue = 0.0f;                   // the heat map's hue, degrees (OKLCH)
};

class SpectralPicture final : public Panel {
  public:
    SpectralPicture(Context& context, SpectralSetup setup);
    void resized() override;
    void tick() override;
    // Reads the sound and, when its key has changed, the data drawn from it: tick() does while the picture is drawn.
    void refresh();
    Graph& graph() { return graph_; }
    // The line above the picture: what it shows as it plays now, from the parameters it was given.
    std::string caption();
    // How much of the band's shade covers the height `yUnit` (0 at the foot, 1 at the top): all of it where Low and
    // High leave nothing, none where they leave everything.
    float shadeAt(float yUnit);
    // The newest frame's bands as drawn beside the head, in the report's order; empty while nothing sounds.
    std::vector<LiveBand> liveBands();
    // The measured cells as the ground draws them, what Sift leaves of each; and how much of the frequency axis they
    // are drawn higher, so that each sits at the frequency it sounds at the sound's pitch.
    const hba::dsp::hit::Cells& kept();
    float lift() const;

  private:
    void paintGround(visage::Canvas& canvas);
    void paintLive(visage::Canvas& canvas, Graph& graph);
    float groundKey();
    float shapeKey();
    Axis timeAxis() const;

    SpectralSetup setup_;
    Sound sound_;
    std::shared_ptr<const hba::dsp::hit::Cells> db_;
    float spectrumKey_ = -1.0e30f;
    float keptKey_ = -1.0f; // what `kept_` was cut for: Sift and what weighs the cells before it
    hba::dsp::hit::Cells kept_{}, weighed_{};
    visage::Gradient ramp_;
    hit::Layer& ground_;
    Graph& graph_;
};

// ---- What the pictures draw, as numbers ---------------------------------------------------------------------------

// What Sift leaves of `db`, a column read as a frame: each cell scaled by `gain` of how far under its column's loudest
// it is (0 or less, in dB), down to the floor; every cell kept whole without a law. `weighed`, where given, is the
// cells as the engine weighs them before Sift (after Low, High, Comb and Formant): how far under the loudest a cell
// is, and which is loudest, are read from it.
void siftCells(const hba::dsp::hit::Cells& db, const std::function<double(double dbUnderLoudest)>& gain,
               hba::dsp::hit::Cells& out, const hba::dsp::hit::Cells* weighed = nullptr);
// The size whose law makes a grain read `seconds` of the sound at `pitch` (the inverse of `grainSeconds`, by
// bisection over [lo, hi] seconds).
double sizeFor(const std::function<double(double, double)>& grainSeconds, double seconds, double pitch, double lo,
               double hi);
// The spacing whose law puts the taps `seconds` apart (the inverse of `tapSeconds`, by bisection over
// [lo, hi]).
double spacingFor(const std::function<double(double, double)>& tapSeconds, double seconds, double sizeSeconds,
                  double lo, double hi);
// The frame where a partial is loudest, and its frequency there (0: never sounds).
struct Peak {
    int frame = -1;
    float hz = 0.0f;
};
Peak loudest(const Partial& partial);

} // namespace hba::kit::engines
