// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ChordStore.h"

namespace pv {

namespace {
const juce::Identifier kChordsProp{"chords"};
} // namespace

ChordStore::ChordStore(juce::AudioProcessorValueTreeState& state) : state_(state) { set(defaultChords()); }

void ChordStore::set(const Chords& chords) {
    Chords clean = chords;
    for (auto& c : clean)
        c = sanitised(c);
    mailbox_.set(clean);
    state_.state.setProperty(kChordsProp, juce::String(serialiseChordsJson(clean)), nullptr);
    revision_.fetch_add(1, std::memory_order_release);
}

void ChordStore::reloadFromState() {
    Chords chords = defaultChords();
    if (state_.state.hasProperty(kChordsProp))
        if (const auto parsed = parseChordsJson(state_.state.getProperty(kChordsProp).toString().toStdString()))
            chords = *parsed;
    mailbox_.set(chords);
    revision_.fetch_add(1, std::memory_order_release);
}

} // namespace pv
