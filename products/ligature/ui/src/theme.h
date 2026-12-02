// SPDX-License-Identifier: AGPL-3.0-or-later
// Ligature's look and what the editor is looking at. The studio's ink on near-black and one light, Ligature's own
// hue (OKLCH 295, its website card's). Keys carry a quiet tint from their place on the circle of fifths, so a
// bridge's key turn shows. The context adds to the kit's: the item in focus (a section or a bridge), the chord and
// part selected, whether the focus follows what plays, and which deck page shows.
#pragma once

#include "lg/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/context.h>
#include <hba/kit/text.h>

#include <functional>
#include <memory>
#include <string>

namespace lg::ui {

class Score;

using hba::kit::caps;
using hba::kit::capsWidth;
using hba::kit::hline;
using hba::kit::lerp;
using hba::kit::Live;
using hba::kit::Smooth;
using hba::kit::tabular;
using hba::kit::text;
using hba::kit::textWidth;
using hba::kit::vline;
using hba::kit::Weight;

inline constexpr float kHue = 295.0f;

// The deck's pages: what the song plays live, the focused section or bridge, the selected chord, each part, the
// groove, then Motion and the library.
enum class Focus { perform, section, bridge, harmony, chords, bass, melody, arp, groove, motion, library };
inline constexpr int kStationCount = 9; // perform .. groove
// The Motion tabs: the two modulators, the matrix, the responses.
inline constexpr int kMatrixTab = kMotionCount;
inline constexpr int kResponsesTab = kMotionCount + 1;

constexpr Focus partFocus(Role r) { return static_cast<Focus>(static_cast<int>(Focus::chords) + static_cast<int>(r)); }
constexpr bool isPartFocus(Focus f) { return f >= Focus::chords && f <= Focus::arp; }
constexpr Role focusRole(Focus f) { return static_cast<Role>(static_cast<int>(f) - static_cast<int>(Focus::chords)); }

struct Context : hba::kit::Context {
    explicit Context(Model& m) : hba::kit::Context(m), model(m), loadsSeen(m.document().loadCount()) {
        theme.accent = hba::kit::oklchArgb(kHue);
        selectedSource = static_cast<int>(ModSource::macro1); // what Alt-drag sets until another is picked
    }

    Model& model;
    Focus focus = Focus::harmony;
    Focus beforeLibrary = Focus::harmony;
    int motionTab = 0;
    std::function<void()> onFocusChanged;

    ItemRef item = ItemRef::section(0); // the section or bridge the stage shows
    int chord = 1;                      // the selected chord (span) of `item`
    Role part = Role::chords;           // the part last opened
    bool follow = true;                 // the stage follows what plays
    bool pencil = false;                // the melody lane takes a drawn contour (the Melody page's Draw)
    bool dragging = false;              // a drag on the stage edits its item: Follow waits until it ends
    std::uint64_t revision = 1;         // bumped by every change to the above
    std::uint64_t loadsSeen = 0;        // Document::loadCount() when the view last reset for a new song
    std::shared_ptr<Score> score;       // the notes as played, shared by the stage and the pages (score.h)

    Document& doc() const { return model.document(); }
    const Song& song() const { return model.document().song(); }
    void changed() { ++revision; }

    void setFocus(Focus f) {
        if (f == focus)
            return;
        focus = f;
        if (isPartFocus(f))
            part = focusRole(f);
        changed();
        if (onFocusChanged)
            onFocusChanged();
    }
    void toggleLibrary() {
        if (focus == Focus::library) {
            setFocus(beforeLibrary);
        } else {
            beforeLibrary = focus;
            setFocus(Focus::library);
        }
    }
    void setMotion(int tab) {
        if (focus == Focus::motion && tab == motionTab)
            return;
        motionTab = tab;
        focus = Focus::motion;
        changed();
        if (onFocusChanged)
            onFocusChanged();
    }

    // A manual choice of item: Follow turns off, and its page shows.
    void focusOn(ItemRef target);
    void selectChord(ItemRef target, int span);
    void openPart(Role role);
    void edit(const std::function<void(Document&)>& change);
    // Keeps the item and the chord inside the song after it changes shape.
    void validate();
    // After section `removed` of `oldCount` is deleted: later items move down, so the view keeps its place.
    void sectionRemoved(int removed, int oldCount);
    // A new song arrived (a preset, the host's state): back to section A, its second chord, Follow on.
    void songLoaded();
    // Follow: the stage moves to the playing item.
    void followTo(ItemRef playing);
};

// ---- Colour ---------------------------------------------------------------------------------------------
namespace colour {
// A key's quiet tint (its hue from the circle of fifths), and the same at the studio's accent strength.
unsigned key(Key k, float alpha = 1.0f);
unsigned keyBright(Key k, float alpha = 1.0f);
unsigned mix(unsigned a, unsigned b, float t);
// Hue between two keys' hues, the short way round the circle.
float hueBetween(float from, float to, float t);
} // namespace colour

// ---- Words about the music --------------------------------------------------------------------------------
inline constexpr std::string_view kArrow = "\xe2\x86\x92";
std::string itemName(const Song& song, ItemRef item);    // "Verse", or a bridge's route name
std::string itemLetters(const Song& song, ItemRef item); // "A", "A -> B"
Route bridgeRoute(const Song& song, int bridge);
std::string numeralText(const Pattern& pattern, const Span& span); // "VImaj9", or "bVI -> IV" in a bridge
std::string functionSentence(Function f);                          // "Home: settled, where the loop returns."
std::string partName(Role role);                                   // "Chords"
std::string styleText(const Song& song, Role role);                // "Stabs", "Motif · 2x"
bool partAudible(const Song& song, Role role);                     // not muted, and soloed if anything is
const Span* previousSpan(Document& doc, const Pattern& pattern, int span);
bool validItem(const Song& song, ItemRef item);

} // namespace lg::ui
