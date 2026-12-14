// SPDX-License-Identifier: GPL-3.0-or-later
// The preset library: tabs for everything, favourites and each category; a search where every word
// must match the name, category or extra search terms; a star on each preset; arrow keys move through what is shown.
// Each preset can carry a fingerprint: a strip of band levels measured from the product's own engine.
#pragma once

#include "context.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace hba::kit {

inline constexpr int kPrintBands = 24;
using Print = std::array<float, kPrintBands>; // 0..1 per band, lowest first

struct LibraryPrints {
    // On the editor's thread: a key for preset `index`'s content and a job that measures it, run on a
    // worker thread (so it must own what it needs). False when the preset cannot be measured.
    std::function<bool(int index, std::uint64_t& key, std::function<Print()>& job)> prepare;
    // The colour of band position t (0 = lowest).
    std::function<unsigned(float t)> colour;
};

std::unique_ptr<Panel> makeLibrary(Context& context, LibraryPrints prints = {});

// Fingerprints the open libraries have yet to draw: a script's `still` waits for them, as they land in their own time.
int unshownPrints();

// A fingerprint from rendered audio: 4096 samples, 40 Hz .. 20 kHz in 24 logarithmic bands, each
// relative to the loudest (so the print shows shape, not level) with a 54 dB floor. Run it on a worker.
// Which 4096 samples a print reads: a held sound's settled end, or a one-shot's hit (whose end is tail
// or silence).
enum class PrintFrom { end, start };
Print measurePrint(const std::vector<float>& left, const std::vector<float>& right, double sampleRate,
                   PrintFrom from = PrintFrom::end);

} // namespace hba::kit
