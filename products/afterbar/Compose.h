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
    std::array<Source, maxLanes> accompaniment{};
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
