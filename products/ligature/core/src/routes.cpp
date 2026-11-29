// SPDX-License-Identifier: AGPL-3.0-or-later
#include "lg/routes.h"

#include <algorithm>
#include <array>

namespace lg {

namespace {

constexpr std::array<std::string_view, static_cast<std::size_t>(RouteId::count)> kIds{
    "pedal", "pivot", "backdoor", "dominant", "neapolitan", "dim7",    "hexatonic", "slam",       "lift",
    "strip", "riser", "gospel",   "halftime", "solofill",   "middle8", "breakdown", "linecliche", "epicmod"};

constexpr std::array<std::string_view, 4> kModeIds{"play", "build", "fill", "drop"};

using M = BridgeRoleMode;

constexpr BridgeChoreo makeChoreo(std::array<M, 4> chords, std::array<M, 4> bass, std::array<M, 4> melody,
                                  std::array<M, 4> arp) noexcept {
    // Role enum order: 0=chords, 1=bass, 2=melody, 3=arp
    return {chords, bass, melody, arp};
}

constexpr BridgeChoreo kAllPlay =
    makeChoreo({M::play, M::play, M::play, M::play}, {M::play, M::play, M::play, M::play},
               {M::play, M::play, M::play, M::play}, {M::play, M::play, M::play, M::play});

constexpr BridgeChoreo kLiftChoreo =
    makeChoreo({M::play, M::play, M::build, M::build}, {M::play, M::play, M::build, M::drop},
               {M::play, M::build, M::build, M::fill}, {M::drop, M::play, M::build, M::fill});

constexpr BridgeChoreo kStripChoreo =
    makeChoreo({M::play, M::play, M::drop, M::drop}, {M::drop, M::drop, M::drop, M::drop},
               {M::play, M::play, M::build, M::fill}, {M::play, M::drop, M::drop, M::fill});

constexpr BridgeChoreo kRiserChoreo =
    makeChoreo({M::play, M::build, M::build, M::drop}, {M::play, M::build, M::build, M::drop},
               {M::drop, M::build, M::build, M::fill}, {M::play, M::build, M::build, M::fill});

constexpr BridgeChoreo kGospelChoreo =
    makeChoreo({M::play, M::build, M::build, M::build}, {M::play, M::play, M::build, M::fill},
               {M::play, M::play, M::build, M::fill}, {M::drop, M::play, M::play, M::fill});

constexpr BridgeChoreo kHalftimeChoreo =
    makeChoreo({M::play, M::play, M::build, M::drop}, {M::play, M::drop, M::play, M::drop},
               {M::play, M::play, M::play, M::fill}, {M::drop, M::drop, M::play, M::fill});

constexpr BridgeChoreo kSoloFillChoreo =
    makeChoreo({M::play, M::drop, M::drop, M::drop}, {M::play, M::drop, M::drop, M::drop},
               {M::play, M::build, M::fill, M::fill}, {M::drop, M::play, M::fill, M::fill});

// Dedicated Long-Bridge 4-act choreographies:
// Middle-8: open emotional verse-departure -> harmonic explore -> full lift -> cadence & drop breath
constexpr BridgeChoreo kMiddle8Choreo =
    makeChoreo({M::play, M::play, M::build, M::build}, {M::drop, M::play, M::build, M::drop},
               {M::play, M::play, M::build, M::fill}, {M::drop, M::drop, M::play, M::fill});

// Club Breakdown -> Build: Bars 1-4 (Q0-Q1) strip bass/arp for deep space; Bars 5-8 (Q2-Q3) climb + drop breath!
constexpr BridgeChoreo kBreakdownChoreo =
    makeChoreo({M::play, M::play, M::build, M::build}, {M::drop, M::drop, M::build, M::drop},
               {M::play, M::build, M::build, M::fill}, {M::drop, M::play, M::build, M::fill});

// Chromatic Descent: intimate walking bass + lush chords -> builds into expressive fill
constexpr BridgeChoreo kLineClicheChoreo =
    makeChoreo({M::play, M::play, M::build, M::build}, {M::play, M::play, M::play, M::build},
               {M::drop, M::play, M::build, M::fill}, {M::drop, M::play, M::play, M::fill});

// Cinematic Key Journey: spacious departure -> pivot glow -> rising lift -> dramatic arrival
constexpr BridgeChoreo kEpicModChoreo =
    makeChoreo({M::play, M::play, M::build, M::build}, {M::drop, M::play, M::build, M::drop},
               {M::play, M::play, M::build, M::fill}, {M::drop, M::play, M::build, M::fill});

Chord withBeats(Chord c, float beats, int bass = -1) {
    c.beats = beats;
    if (bass >= 0)
        c.bass = mod12(bass);
    return c;
}

Chord styledChord(int root, Quality q, float beats, int bass = -1, VoicingStyle style = VoicingStyle::drop2) {
    Chord c = makeChord(root, q, beats, bass);
    c.style = style;
    return c;
}

bool isSameOrRelative(Key from, Key to) noexcept {
    if (from == to)
        return true;
    if (from.mode == Mode::minor && to.mode == Mode::major && mod12(from.tonic + 3) == mod12(to.tonic))
        return true;
    if (from.mode == Mode::major && to.mode == Mode::minor && mod12(from.tonic + 9) == mod12(to.tonic))
        return true;
    return false;
}

std::vector<Chord> scaleChordsToBeats(std::vector<Chord> list, float targetBeats) {
    if (list.empty())
        return list;
    float sum = 0.0f;
    for (const auto& c : list)
        sum += std::max(0.25f, c.beats);
    const float k = targetBeats / std::max(0.25f, sum);
    float acc = 0.0f;
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (i + 1 == list.size()) {
            list[i].beats = std::max(0.5f, targetBeats - acc);
        } else {
            list[i].beats = std::max(0.5f, list[i].beats * k);
            acc += list[i].beats;
        }
    }
    return list;
}

std::vector<Route> arrangementRoutesFor(Key to) {
    const int T = to.tonic;
    const bool maj = to.mode == Mode::major;
    std::vector<Route> rs;

    // 1. Middle-8 Journey (Signature 4/8/16-bar songwriting bridge — listed first for long-bridge inspiration!)
    if (maj) {
        rs.push_back({RouteId::middle8,
                      "Middle-8 Journey",
                      "Full songwriting bridge: departs to IV, colours through V/vi & vi, climbs via #iv°7 to a "
                      "soaring dominant pull. Shines at 4, 8, or 16 bars.",
                      1,
                      true,
                      true,
                      kMiddle8Choreo,
                      {styledChord(T + 5, Quality::maj7, 2.0f), styledChord(T + 4, Quality::d7, 2.0f),
                       styledChord(T + 9, Quality::m7, 2.0f), styledChord(T + 7, Quality::sus4, 2.0f)}});
    } else {
        rs.push_back({RouteId::middle8,
                      "Middle-8 Journey",
                      "Full emotional minor bridge: opens onto bVI & bVII, explores i/b7 & iv, then climbs into a "
                      "dramatic Vsus4 pull. Shines at 4, 8, or 16 bars.",
                      1,
                      true,
                      true,
                      kMiddle8Choreo,
                      {styledChord(T + 8, Quality::maj7, 2.0f), styledChord(T + 10, Quality::add9, 2.0f),
                       styledChord(T + 5, Quality::m7, 2.0f), styledChord(T + 7, Quality::sus4, 2.0f)}});
    }

    // 2. Club Breakdown -> Build (Signature electronic 8/16-bar atmospheric strip -> full riser!)
    if (maj) {
        rs.push_back({RouteId::breakdown,
                      "Breakdown → Build",
                      "First half strips Bass & Arp for wide open breathing space; second half climbs back with "
                      "rising tension and a crisp Pre-Drop Breath.",
                      1,
                      true,
                      true,
                      kBreakdownChoreo,
                      {styledChord(T + 9, Quality::m7, 2.0f, -1, VoicingStyle::open),
                       styledChord(T + 5, Quality::maj7, 2.0f, -1, VoicingStyle::open),
                       styledChord(T + 2, Quality::m7, 2.0f), styledChord(T + 7, Quality::sus4, 2.0f)}});
    } else {
        rs.push_back({RouteId::breakdown,
                      "Breakdown → Build",
                      "First half strips Bass & Arp over wide atmospheric bVI -> iv chords; second half locks back in "
                      "and ramps straight into a Pre-Drop Breath.",
                      1,
                      true,
                      true,
                      kBreakdownChoreo,
                      {styledChord(T + 8, Quality::maj7, 2.0f, -1, VoicingStyle::open),
                       styledChord(T + 5, Quality::m7, 2.0f, -1, VoicingStyle::open),
                       styledChord(T + 10, Quality::add9, 2.0f), styledChord(T + 7, Quality::sus4, 2.0f)}});
    }

    // 3. Chromatic Descent (Line-Cliché bass walk — iconic Beatles / Film / Soul / Synthwave bridge!)
    if (maj) {
        rs.push_back({RouteId::linecliche,
                      "Chromatic Descent",
                      "Hypnotic descending bass line (I -> I/7 -> I7/b7 -> IV/6 -> iv -> Vsus4) that builds deep "
                      "bittersweet pull across 4, 8, or 16 bars.",
                      2,
                      true,
                      false,
                      kLineClicheChoreo,
                      {styledChord(T, Quality::maj7, 2.0f, T + 11), styledChord(T, Quality::d7, 2.0f, T + 10),
                       styledChord(T + 5, Quality::m6, 2.0f, T + 9), styledChord(T + 7, Quality::sus4, 2.0f)}});
    } else {
        rs.push_back({RouteId::linecliche,
                      "Chromatic Descent",
                      "Classic descending chromatic line (i -> i/7 -> i7/b7 -> IV/6 -> bVI -> Vsus4) — cinematic and "
                      "immediately recognizable at 4, 8, or 16 bars.",
                      2,
                      true,
                      false,
                      kLineClicheChoreo,
                      {styledChord(T, Quality::min, 2.0f, T + 11), styledChord(T, Quality::m7, 2.0f, T + 10),
                       styledChord(T + 8, Quality::maj7, 2.0f), styledChord(T + 7, Quality::sus4, 2.0f)}});
    }

    // 4. Pre-Chorus Lift: ascending bass walk opening into the Chorus with a crisp pre-drop bass pocket
    if (maj) {
        rs.push_back(
            {RouteId::lift,
             "Pre-Chorus Lift",
             "Ascending stepwise bass (ii -> I/3 -> IV -> Vsus4) opens the voicing while Bass drops before beat 1.",
             1,
             true,
             true,
             kLiftChoreo,
             {styledChord(T + 2, Quality::m7, 2.0f), styledChord(T, Quality::add9, 2.0f, T + 4),
              styledChord(T + 5, Quality::maj7, 2.0f), styledChord(T + 7, Quality::sus4, 2.0f)}});
    } else {
        rs.push_back(
            {RouteId::lift,
             "Pre-Chorus Lift",
             "Stepwise bass rise (iv -> i/5 -> bVI -> Vsus4) blooms upward while Bass drops on the final beat.",
             1,
             true,
             true,
             kLiftChoreo,
             {styledChord(T + 5, Quality::m7, 2.0f), styledChord(T, Quality::m7, 2.0f, T + 7),
              styledChord(T + 8, Quality::maj7, 2.0f), styledChord(T + 7, Quality::sus4, 2.0f)}});
    }

    // 5. Strip-Back Break: intimate breakdown pulling Bass out and leaving vocal/melodic air
    if (maj) {
        rs.push_back({RouteId::strip,
                      "Strip-Back Break",
                      "Bass drops out completely while warm open chords breathe and Melody takes an intimate pickup.",
                      1,
                      true,
                      true,
                      kStripChoreo,
                      {styledChord(T + 9, Quality::m7, 3.0f, -1, VoicingStyle::open),
                       styledChord(T + 5, Quality::maj7, 3.0f, -1, VoicingStyle::open),
                       styledChord(T + 7, Quality::sus4, 2.0f)}});
    } else {
        rs.push_back(
            {RouteId::strip,
             "Strip-Back Break",
             "Bass cuts out completely while pads float on bVI -> iv -> Vsus4 so the return hits twice as hard.",
             1,
             true,
             true,
             kStripChoreo,
             {styledChord(T + 8, Quality::maj7, 3.0f, -1, VoicingStyle::open),
              styledChord(T + 5, Quality::m7, 3.0f, -1, VoicingStyle::open), styledChord(T + 7, Quality::sus4, 2.0f)}});
    }

    // 6. Pedal Riser + Drop Pocket: dominant bass pedal tension building straight into a dramatic pre-drop breath
    if (maj) {
        rs.push_back(
            {RouteId::riser,
             "Pedal Riser",
             "Upper harmonies swell over a locked dominant pedal, escalating energy before a sharp pre-drop breath.",
             2,
             true,
             true,
             kRiserChoreo,
             {styledChord(T + 5, Quality::maj7, 2.0f, T + 7), styledChord(T + 2, Quality::m7, 2.0f, T + 7),
              styledChord(T + 7, Quality::sus4, 2.0f), styledChord(T + 7, Quality::d13, 2.0f)}});
    } else {
        rs.push_back(
            {RouteId::riser,
             "Pedal Riser",
             "Locked dominant pedal ratchets tension across iv/5 -> bVI/5 -> Vsus4 -> V7 with a pre-drop pocket.",
             2,
             true,
             true,
             kRiserChoreo,
             {styledChord(T + 5, Quality::m7, 2.0f, T + 7), styledChord(T + 8, Quality::maj7, 2.0f, T + 7),
              styledChord(T + 7, Quality::sus4, 2.0f), styledChord(T + 7, Quality::d7, 2.0f)}});
    }

    // 7. Gospel Turnaround: lush chromatic walk-up through #iv dim7
    if (maj) {
        rs.push_back({RouteId::gospel,
                      "Gospel Turnaround",
                      "Chromatic walk-up (IV -> #iv°7 -> I/5 -> V13) with warm upper extensions and expressive fill.",
                      3,
                      true,
                      false,
                      kGospelChoreo,
                      {styledChord(T + 5, Quality::maj7, 2.0f), styledChord(T + 6, Quality::dim7, 2.0f),
                       styledChord(T, Quality::maj7, 2.0f, T + 7), styledChord(T + 7, Quality::d13, 2.0f)}});
    } else {
        rs.push_back({RouteId::gospel,
                      "Gospel Turnaround",
                      "Soulful chromatic bass climb (iv7 -> #iv°7 -> i/5 -> V7b9) that pulls irresistibly home.",
                      3,
                      true,
                      false,
                      kGospelChoreo,
                      {styledChord(T + 5, Quality::m7, 2.0f), styledChord(T + 6, Quality::dim7, 2.0f),
                       styledChord(T, Quality::m7, 2.0f, T + 7), styledChord(T + 7, Quality::d7b9, 2.0f)}});
    }

    // 8. Half-Time Breath: wide cinematic suspension before impact
    rs.push_back({RouteId::halftime,
                  "Half-Time Breath",
                  "Spacious suspension where low end breathes on half-time accents before dropping cleanly.",
                  2,
                  true,
                  true,
                  kHalftimeChoreo,
                  {maj ? styledChord(T + 5, Quality::maj7, 4.0f, -1, VoicingStyle::open)
                       : styledChord(T + 8, Quality::maj7, 4.0f, -1, VoicingStyle::open),
                   styledChord(T + 7, Quality::sus4, 4.0f, -1, VoicingStyle::open)}});

    // 9. Solo Melodic Fill: rhythm section clears out early so Melody & Arp carry the turnaround alone
    rs.push_back(
        {RouteId::solofill,
         "Solo Melodic Fill",
         "Chords and Bass hit early then drop out completely, handing the spotlight to a solo Melody & Arp fill.",
         3,
         true,
         true,
         kSoloFillChoreo,
         {maj ? styledChord(T + 2, Quality::m7, 4.0f) : styledChord(T + 5, Quality::m7, 4.0f),
          maj ? styledChord(T + 7, Quality::d13, 4.0f) : styledChord(T + 7, Quality::d7, 4.0f)}});

    return rs;
}

std::vector<Route> modulationRoutesFor(Key from, Key to) {
    const int T = to.tonic;
    const bool toMaj = to.mode == Mode::major;
    std::vector<Route> rs;

    // Signature Long-Bridge Key Journey (4/8/16-bar smooth narrative modulation!)
    rs.push_back({RouteId::epicmod,
                  "Cinematic Key Journey",
                  "Multi-stage bridge that departs the old key gracefully, pivots through shared harmony, and builds "
                  "into the new key's dominant. Built for 4, 8, or 16 bars.",
                  2,
                  false,
                  true,
                  kEpicModChoreo,
                  {styledChord(T + 8, Quality::maj7, 3.0f, -1, VoicingStyle::open),
                   styledChord(T + (toMaj ? 2 : 5), Quality::m7, 2.5f), styledChord(T + 7, Quality::sus4, 2.5f)}});

    int pedal = -1;
    if (inScale(from, T))
        pedal = mod12(T);
    else if (inScale(from, T + 7))
        pedal = mod12(T + 7);
    if (pedal >= 0) {
        rs.push_back(
            {RouteId::pedal,
             "Common tone",
             "The bass holds a note both keys share while the chords change above it.",
             1,
             false,
             false,
             kAllPlay,
             {withBeats(diatonic(from, 0, 2), 4.0f, pedal), withBeats(makeChord(T + 5, Quality::m6), 4.0f, pedal)}});
    }

    for (int d : {3, 1, 5, 2, 4, 6}) {
        const Chord c = diatonic(to, d, 2);
        const auto a = analyze(c, from);
        if (a.diatonic && a.degree >= 0 &&
            qualityInfo(diatonic(from, a.degree, 2).quality).family == qualityInfo(c.quality).family) {
            rs.push_back({RouteId::pivot,
                          "Pivot chord",
                          "A chord that belongs to both keys becomes the hinge.",
                          1,
                          false,
                          false,
                          kAllPlay,
                          {withBeats(c, 4.0f), withBeats(makeChord(T + 7, Quality::d9), 4.0f)}});
            break;
        }
    }

    rs.push_back({RouteId::backdoor,
                  "Backdoor",
                  "bVI and bVII borrowed from the new key's minor side walk into its tonic.",
                  2,
                  false,
                  false,
                  kAllPlay,
                  {withBeats(makeChord(T + 8, Quality::maj9), 4.0f), withBeats(makeChord(T + 10, Quality::d9), 4.0f)}});

    const Chord ii = toMaj ? makeChord(T + 2, Quality::m9) : makeChord(T + 2, Quality::hdim);
    const Chord V = toMaj ? makeChord(T + 7, Quality::d13) : makeChord(T + 7, Quality::d7b9);
    rs.push_back({RouteId::dominant,
                  "ii-V",
                  "A ii-V of the new key. The classic, and the least surprising.",
                  2,
                  false,
                  false,
                  kAllPlay,
                  {withBeats(ii, 4.0f), withBeats(V, 4.0f)}});

    rs.push_back({RouteId::neapolitan,
                  "Neapolitan",
                  "bII of the new key moves to its dominant. Dark and cinematic.",
                  3,
                  false,
                  false,
                  kAllPlay,
                  {withBeats(makeChord(T + 1, Quality::maj9), 4.0f), withBeats(makeChord(T + 7, Quality::sus4), 2.0f),
                   withBeats(makeChord(T + 7, Quality::d7b9), 2.0f)}});

    rs.push_back({RouteId::dim7,
                  "Diminished pivot",
                  "A diminished seventh can resolve to four keys; this one resolves to the new tonic.",
                  3,
                  false,
                  false,
                  kAllPlay,
                  {withBeats(makeChord(T + 11, Quality::dim7), 4.0f), withBeats(ii, 2.0f), withBeats(V, 2.0f)}});

    const Chord pole = from.mode == Mode::minor ? withBeats(makeChord(from.tonic + 4, Quality::maj9), 8.0f)
                                                : withBeats(makeChord(from.tonic + 8, Quality::m9), 8.0f);
    rs.push_back({RouteId::hexatonic,
                  "Hexatonic pole",
                  "The home chord jumps to its hexatonic pole: no shared notes, but every voice moves one semitone. "
                  "The film-score move.",
                  4,
                  false,
                  false,
                  kAllPlay,
                  {pole}});

    rs.push_back({RouteId::slam,
                  "Stutter slam",
                  "The new dominant, stuttered, then a hard cut onto the downbeat.",
                  5,
                  false,
                  true,
                  kAllPlay,
                  {withBeats(V, 8.0f)}});
    return rs;
}

// Generates a genuine 8-bar (32-beat) multi-act harmonic journey for any route.
std::vector<Chord> eightBarChords(RouteId id, Key from, Key to) {
    const int F = from.tonic;
    const bool fMaj = from.mode == Mode::major;
    const int T = to.tonic;
    const bool maj = to.mode == Mode::major;
    constexpr VoicingStyle kOpen = VoicingStyle::open;
    constexpr VoicingStyle kD2 = VoicingStyle::drop2;

    switch (id) {
    case RouteId::middle8:
        if (maj) {
            // Iconic 8-bar pop/soul Middle-8: IV -> V/vi -> vi -> V/V -> IV -> #iv°7 -> I/5 -> V13sus4
            return {
                styledChord(T + 5, Quality::maj7, 4.0f, -1, kOpen), styledChord(T + 4, Quality::d7, 4.0f, -1, kD2),
                styledChord(T + 9, Quality::m7, 4.0f, -1, kOpen),   styledChord(T + 2, Quality::d9, 4.0f, -1, kD2),
                styledChord(T + 5, Quality::maj7, 4.0f, -1, kD2),   styledChord(T + 6, Quality::dim7, 4.0f, -1, kD2),
                styledChord(T, Quality::add9, 4.0f, T + 7, kOpen),  styledChord(T + 7, Quality::sus4, 4.0f, -1, kOpen),
            };
        }
        // Minor Middle-8: bVI -> bVII -> i -> i/b7 -> bVI -> iv -> ii°7 -> Vsus4/V7
        return {
            styledChord(T + 8, Quality::maj7, 4.0f, -1, kOpen), styledChord(T + 10, Quality::add9, 4.0f, -1, kOpen),
            styledChord(T, Quality::m7, 4.0f, -1, kD2),         styledChord(T + 7, Quality::m7, 4.0f, T + 10, kD2),
            styledChord(T + 8, Quality::maj7, 4.0f, -1, kD2),   styledChord(T + 5, Quality::m7, 4.0f, -1, kD2),
            styledChord(T + 2, Quality::hdim, 4.0f, -1, kD2),   styledChord(T + 7, Quality::sus4, 4.0f, -1, kOpen),
        };

    case RouteId::breakdown:
        if (maj) {
            return {
                styledChord(T + 9, Quality::m7, 4.0f, -1, kOpen),  styledChord(T + 5, Quality::maj7, 4.0f, -1, kOpen),
                styledChord(T, Quality::add9, 4.0f, T + 4, kOpen), styledChord(T + 7, Quality::add9, 4.0f, -1, kOpen),
                styledChord(T + 2, Quality::m7, 4.0f, -1, kD2),    styledChord(T + 5, Quality::maj7, 4.0f, -1, kD2),
                styledChord(T + 7, Quality::sus4, 4.0f, -1, kD2),  styledChord(T + 7, Quality::d13, 4.0f, -1, kD2),
            };
        }
        return {
            styledChord(T + 8, Quality::maj7, 4.0f, -1, kOpen),  styledChord(T + 5, Quality::m7, 4.0f, -1, kOpen),
            styledChord(T + 10, Quality::add9, 4.0f, -1, kOpen), styledChord(T, Quality::m7, 4.0f, -1, kOpen),
            styledChord(T + 8, Quality::maj7, 4.0f, -1, kD2),    styledChord(T + 5, Quality::m7, 4.0f, -1, kD2),
            styledChord(T + 7, Quality::sus4, 4.0f, -1, kD2),    styledChord(T + 7, Quality::d7, 4.0f, -1, kD2),
        };

    case RouteId::linecliche:
        if (maj) {
            return {
                styledChord(T, Quality::maj7, 4.0f, T, kOpen),     styledChord(T, Quality::maj7, 4.0f, T + 11, kD2),
                styledChord(T, Quality::d7, 4.0f, T + 10, kD2),    styledChord(T + 5, Quality::maj7, 4.0f, T + 9, kD2),
                styledChord(T + 5, Quality::m6, 4.0f, T + 8, kD2), styledChord(T, Quality::add9, 4.0f, T + 7, kOpen),
                styledChord(T + 2, Quality::d9, 4.0f, -1, kD2),    styledChord(T + 7, Quality::sus4, 4.0f, -1, kOpen),
            };
        }
        return {
            styledChord(T, Quality::min, 4.0f, T, kOpen),          styledChord(T, Quality::min, 4.0f, T + 11, kD2),
            styledChord(T, Quality::m7, 4.0f, T + 10, kD2),        styledChord(T + 5, Quality::d7, 4.0f, T + 9, kD2),
            styledChord(T + 8, Quality::maj7, 4.0f, T + 8, kD2),   styledChord(T + 5, Quality::m7, 4.0f, -1, kD2),
            styledChord(T + 7, Quality::sus4, 4.0f, T + 7, kOpen), styledChord(T + 7, Quality::d7, 4.0f, T + 7, kD2),
        };

    case RouteId::epicmod: {
        // True 8-bar modulation: Bars 1-2 depart old key -> Bars 3-4 pivot -> Bars 5-6 climb in new key -> Bars 7-8 V
        // pull
        const Chord d1 = fMaj ? styledChord(F + 5, Quality::maj7, 4.0f, -1, kOpen)
                              : styledChord(F + 8, Quality::maj7, 4.0f, -1, kOpen);
        const Chord d2 =
            fMaj ? styledChord(F + 9, Quality::m7, 4.0f, -1, kOpen) : styledChord(F + 5, Quality::m7, 4.0f, -1, kOpen);
        return {
            d1,
            d2,
            styledChord(T + 8, Quality::maj7, 4.0f, -1, kOpen),
            styledChord(T + 5, Quality::m7, 4.0f, -1, kD2),
            styledChord(T + (maj ? 5 : 8), Quality::maj7, 4.0f, -1, kD2),
            styledChord(T + (maj ? 2 : 2), maj ? Quality::m7 : Quality::hdim, 4.0f, -1, kD2),
            styledChord(T + 7, Quality::sus4, 4.0f, -1, kOpen),
            styledChord(T + 7, maj ? Quality::d13 : Quality::d7b9, 4.0f, -1, kD2),
        };
    }

    case RouteId::lift:
        if (maj) {
            return {
                styledChord(T + 9, Quality::m7, 4.0f, -1, kOpen),   styledChord(T + 5, Quality::maj7, 4.0f, -1, kOpen),
                styledChord(T, Quality::add9, 4.0f, T + 4, kD2),    styledChord(T + 7, Quality::sus4, 4.0f, -1, kD2),
                styledChord(T + 2, Quality::m7, 4.0f, -1, kD2),     styledChord(T, Quality::add9, 4.0f, T + 4, kD2),
                styledChord(T + 5, Quality::maj7, 4.0f, -1, kOpen), styledChord(T + 7, Quality::sus4, 4.0f, -1, kOpen),
            };
        }
        return {
            styledChord(T + 8, Quality::maj7, 4.0f, -1, kOpen),  styledChord(T + 10, Quality::add9, 4.0f, -1, kOpen),
            styledChord(T + 5, Quality::m7, 4.0f, -1, kD2),      styledChord(T, Quality::m7, 4.0f, T + 7, kD2),
            styledChord(T + 5, Quality::m7, 4.0f, -1, kD2),      styledChord(T + 8, Quality::maj7, 4.0f, -1, kOpen),
            styledChord(T + 10, Quality::add9, 4.0f, -1, kOpen), styledChord(T + 7, Quality::sus4, 4.0f, -1, kOpen),
        };

    case RouteId::riser:
        return {
            styledChord(T + (maj ? 5 : 8), Quality::maj7, 4.0f, T + 7, kOpen),
            styledChord(T + (maj ? 2 : 5), Quality::m7, 4.0f, T + 7, kOpen),
            styledChord(T + (maj ? 5 : 8), Quality::maj7, 4.0f, T + 7, kD2),
            styledChord(T + 7, Quality::sus4, 4.0f, T + 7, kD2),
            styledChord(T + (maj ? 5 : 5), maj ? Quality::maj7 : Quality::m7, 4.0f, T + 7, kD2),
            styledChord(T + (maj ? 2 : 8), maj ? Quality::m7 : Quality::maj7, 4.0f, T + 7, kD2),
            styledChord(T + 7, Quality::sus4, 4.0f, T + 7, kOpen),
            styledChord(T + 7, maj ? Quality::d13 : Quality::d7, 4.0f, T + 7, kD2),
        };

    case RouteId::gospel:
        return {
            styledChord(T + (maj ? 9 : 8), maj ? Quality::m7 : Quality::maj7, 4.0f, -1, kOpen),
            styledChord(T + (maj ? 2 : 5), Quality::m7, 4.0f, -1, kD2),
            styledChord(T + 7, Quality::sus4, 4.0f, -1, kD2),
            styledChord(T, maj ? Quality::maj7 : Quality::m7, 4.0f, T + (maj ? 4 : 3), kD2),
            styledChord(T + 5, maj ? Quality::maj7 : Quality::m7, 4.0f, -1, kD2),
            styledChord(T + 6, Quality::dim7, 4.0f, -1, kD2),
            styledChord(T, maj ? Quality::maj7 : Quality::m7, 4.0f, T + 7, kOpen),
            styledChord(T + 7, maj ? Quality::d13 : Quality::d7b9, 4.0f, -1, kD2),
        };

    default: {
        // For all remaining routes (strip, halftime, solofill, backdoor, dominant, neapolitan, pedal, pivot, dim7,
        // hexatonic, slam): pair a spacious 4-bar departure in `from`/`to` with the route's signature 4-bar resolution!
        const Route base = routeOrFirst(from, to, id);
        std::vector<Chord> out;
        out.push_back(fMaj ? styledChord(F + 5, Quality::maj7, 4.0f, -1, kOpen)
                           : styledChord(F + 8, Quality::maj7, 4.0f, -1, kOpen));
        out.push_back(fMaj ? styledChord(F + 9, Quality::m7, 4.0f, -1, kOpen)
                           : styledChord(F + 5, Quality::m7, 4.0f, -1, kOpen));
        out.push_back(maj ? styledChord(T + 5, Quality::maj7, 4.0f, -1, kD2)
                          : styledChord(T + 8, Quality::maj7, 4.0f, -1, kD2));
        out.push_back(maj ? styledChord(T + 2, Quality::m7, 4.0f, -1, kD2)
                          : styledChord(T + 5, Quality::m7, 4.0f, -1, kD2));
        const auto tail = scaleChordsToBeats(base.chords, 16.0f);
        out.insert(out.end(), tail.begin(), tail.end());
        return scaleChordsToBeats(std::move(out), 32.0f);
    }
    }
}

} // namespace

std::string_view routeIdString(RouteId id) noexcept { return kIds[static_cast<std::size_t>(id)]; }

std::optional<RouteId> routeFromString(std::string_view s) noexcept {
    for (std::size_t i = 0; i < kIds.size(); ++i)
        if (kIds[i] == s)
            return static_cast<RouteId>(i);
    return std::nullopt;
}

std::string_view bridgeRoleModeString(BridgeRoleMode m) noexcept { return kModeIds[static_cast<std::size_t>(m)]; }

std::optional<BridgeRoleMode> bridgeRoleModeFromString(std::string_view s) noexcept {
    for (std::size_t i = 0; i < kModeIds.size(); ++i)
        if (kModeIds[i] == s)
            return static_cast<BridgeRoleMode>(i);
    return std::nullopt;
}

bool routeIsArrangement(RouteId id) noexcept {
    return id == RouteId::lift || id == RouteId::strip || id == RouteId::riser || id == RouteId::gospel ||
           id == RouteId::halftime || id == RouteId::solofill || id == RouteId::middle8 || id == RouteId::breakdown ||
           id == RouteId::linecliche;
}

std::vector<Route> routesFor(Key from, Key to) {
    auto arr = arrangementRoutesFor(to);
    auto mod = modulationRoutesFor(from, to);
    std::vector<Route> rs;
    rs.reserve(arr.size() + mod.size());
    if (isSameOrRelative(from, to)) {
        rs.insert(rs.end(), std::make_move_iterator(arr.begin()), std::make_move_iterator(arr.end()));
        rs.insert(rs.end(), std::make_move_iterator(mod.begin()), std::make_move_iterator(mod.end()));
    } else {
        rs.insert(rs.end(), std::make_move_iterator(mod.begin()), std::make_move_iterator(mod.end()));
        rs.insert(rs.end(), std::make_move_iterator(arr.begin()), std::make_move_iterator(arr.end()));
    }
    return rs;
}

Route routeOrFirst(Key from, Key to, RouteId wanted) {
    auto rs = routesFor(from, to);
    for (auto& r : rs)
        if (r.id == wanted)
            return r;
    return rs.front();
}

std::vector<Chord> routeChordsForLength(RouteId id, Key from, Key to, int bars) {
    const int b = std::clamp(bars, 1, 16);
    const float targetBeats = static_cast<float>(b * 4);
    const Route base = routeOrFirst(from, to, id);

    // 1-2 bars: tight focused turnaround from the route's core chords.
    if (b <= 2)
        return scaleChordsToBeats(base.chords, targetBeats);

    // 4 bars: 4-5 distinct chords (use the second half / focused arc of the 8-bar journey for rich harmonic motion,
    // or a full 4-chord progression for 2-chord routes!).
    if (b <= 4) {
        if (base.chords.size() >= 4)
            return scaleChordsToBeats(base.chords, targetBeats);
        const auto eight = eightBarChords(base.id, from, to);
        std::vector<Chord> four;
        if (eight.size() >= 8) {
            // Take Act 1 opener + pivot + Act 3/4 climax so 4 bars tells a complete mini-story!
            four = {eight[0], eight[2], eight[5], eight[7]};
            for (auto& c : four)
                c.beats = 4.0f;
            return scaleChordsToBeats(std::move(four), targetBeats);
        }
        return scaleChordsToBeats(base.chords, targetBeats);
    }

    // 8 bars: full 8-chord multi-act Middle-8 / Breakdown / Journey!
    if (b <= 8)
        return scaleChordsToBeats(eightBarChords(base.id, from, to), targetBeats);

    // 16 bars: epic 4-act extended bridge (Acts 1-2 spacious 8-bar exploration -> Acts 3-4 escalated 8-bar climb!)
    auto part1 = eightBarChords(base.id, from, to);
    auto part2 = eightBarChords(base.id, from, to);
    // Give Part 1 wide open voicings and keep its bar 8 softer (suspended instead of hard cadence),
    // then let Part 2 escalate voicings & tension right into the final beat-1 drop!
    for (auto& c : part1)
        c.style = VoicingStyle::open;
    if (part1.size() >= 8) {
        part1.back() = to.mode == Mode::major ? styledChord(to.tonic + 5, Quality::maj7, 4.0f, -1, VoicingStyle::open)
                                              : styledChord(to.tonic + 10, Quality::add9, 4.0f, -1, VoicingStyle::open);
    }
    for (auto& c : part2)
        c.style = VoicingStyle::drop2;
    std::vector<Chord> sixteen;
    sixteen.reserve(part1.size() + part2.size());
    sixteen.insert(sixteen.end(), part1.begin(), part1.end());
    sixteen.insert(sixteen.end(), part2.begin(), part2.end());
    return scaleChordsToBeats(std::move(sixteen), targetBeats);
}

} // namespace lg
