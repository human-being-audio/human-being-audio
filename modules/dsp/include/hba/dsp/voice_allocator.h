// SPDX-License-Identifier: GPL-3.0-or-later
// Which voice a new note takes. Every instrument asks the same questions in the same order: is a voice already
// playing this note, is one free, and which one would be missed least. What counts as the same note, as free and as
// cheap to steal is the product's own, passed in as callables over its voices.
#pragma once

#include <hba/dsp/nonblocking.h>

#include <cstddef>
#include <iterator>
#include <tuple>

namespace hba::dsp {

template <typename T> constexpr bool costBelow(const T& a, const T& b) noexcept HBA_NONBLOCKING { return a < b; }

// Element by element: MSVC's tuple < goes through <=>, which calls a function the nonblocking check cannot see.
template <std::size_t I = 0, typename... T>
constexpr bool costBelow(const std::tuple<T...>& a, const std::tuple<T...>& b) noexcept HBA_NONBLOCKING {
    if constexpr (I == sizeof...(T)) {
        return false;
    } else {
        if (std::get<I>(a) < std::get<I>(b))
            return true;
        if (std::get<I>(b) < std::get<I>(a))
            return false;
        return costBelow<I + 1>(a, b);
    }
}

// The first free voice, else the one with the lowest steal cost, the first of equals (a tuple ranks by its first
// element, then its second...). `voices` is an indexable range and not empty.
template <typename Voices, typename Free, typename Cost>
std::size_t chooseVoice(const Voices& voices, Free&& isFree, Cost&& stealCost) noexcept HBA_NONBLOCKING {
    const std::size_t count = std::size(voices);
    for (std::size_t i = 0; i < count; ++i) {
        if (isFree(voices[i]))
            return i;
    }
    std::size_t best = 0;
    auto bestCost = stealCost(voices[0]);
    for (std::size_t i = 1; i < count; ++i) {
        auto cost = stealCost(voices[i]);
        if (costBelow(cost, bestCost)) {
            best = i;
            bestCost = cost;
        }
    }
    return best;
}

// The first voice already playing the note (a repeated note keeps its voice), else as above.
template <typename Voices, typename Same, typename Free, typename Cost>
std::size_t chooseVoice(const Voices& voices, Same&& playsNote, Free&& isFree,
                        Cost&& stealCost) noexcept HBA_NONBLOCKING {
    const std::size_t count = std::size(voices);
    for (std::size_t i = 0; i < count; ++i) {
        if (playsNote(voices[i]))
            return i;
    }
    return chooseVoice(voices, isFree, stealCost);
}

} // namespace hba::dsp
