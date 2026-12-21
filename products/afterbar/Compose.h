// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Studio.h"
#include <stop_token>
#include <functional>

namespace afterbar {
struct Usage {
    int input = 0, read = 0, written = 0, output = 0;
    double usd() const;
};
struct Route {
    std::array<int, maxLanes> from{};
    std::array<Source, maxLanes> accompaniment{}, landing{};
    std::vector<int> targets;
    struct AudioInput {
        int lane, slot;
        Source source;
        bool extra = false;
        const Clip& audio() const { return source->sound ? *source->sound : *source; }
        size_t frames() const { return audio().audio.size() - source->soundStart(); }
        double seconds() const { return double(frames()) / audio().sampleRate; }
    };
    std::vector<AudioInput> audio;
    // Every clip the request states, in the order it states them: a part's source, its landing, what it plays during
    // the bars being written, and last a recording sent beside the notes.
    struct Item {
        enum class Kind { source, landing, alongside, reference };
        int lane, slot;
        Source clip;
        Kind kind;
    };
    std::vector<Item> items;
    bool sends(int lane, const Source& source) const {
        return std::any_of(audio.begin(), audio.end(), [&](auto& a) { return a.lane == lane && a.source == source; });
    }
    // Why the request cannot be sent, and the one thing it needs, short enough for a button.
    std::string issue, need;
    std::vector<std::pair<int, int>> recordings;
    int extraLane = -1, mixLane = -1;
    int bars{};
    bool playsAlongside(Mode mode, int lane, int slot) const {
        if (lane < 0 || includes(lane))
            return false;
        return mode == Mode::part || mode == Mode::replace ||
               (accompaniment[size_t(lane)] && slot >= 2 && slot != from[size_t(lane)]);
    }
    bool includes(int lane) const { return std::find(targets.begin(), targets.end(), lane) != targets.end(); }
};
Route route(const Song&, bool band, const Source& extra = {});
// What a request could carry beside its subject, and whether it does: a part with its clips, the print that can go
// with a clip's notes, a recording that can go beside them. The subject is the clip a request for one part starts from
// or works on, which the request's own sentence names.
struct Offer {
    enum class Kind { part, print, recording };
    Kind kind;
    int lane;
    // A part's clips in the order the request states them, or the one clip a print or a recording is.
    std::vector<int> slots;
    bool on = false;
    // The request writes this part.
    bool writes = false;
    // Sound goes with it.
    bool audio = false;
    bool operator==(const Offer&) const = default;
};
std::vector<Offer> offers(const Song&, bool band, const Source& extra = {});
// The request's words in the order the model reads them, its instructions first, each recording as one line that says
// how large it is.
std::string requestText(const std::string& body);
struct Proposal {
    Source performance;
    std::string body, uploadNote;
    std::vector<int> targets;
    Grid grid;
    int bars = 0;
    double seconds = 0;
    std::array<std::vector<Bend>, maxLanes> movement;
    std::array<int, maxLanes> from{};
};
Proposal proposal(const Song& song, bool band, const Source& extra = {});
double forecast(const Song& song, bool band, bool review, const Source& extra = {});
struct Invoice {
    std::vector<Usage> calls;
    std::string warning;
    bool metered = true;
    double total() const {
        double cost = 0;
        for (auto& call : calls)
            cost += call.usd();
        return cost;
    }
};
using Submit = std::function<std::string(const std::string&)>;
struct Generation {
    Song origin;
    bool band = false;
    Source extra;
    Song write(const Song& destination, bool review, Invoice&, const Submit&) const;
};
Song discover(Source, Invoice&, const Submit&);
Song compose(const Song&, const Proposal&, bool review, Invoice&, const Submit&);
} // namespace afterbar
