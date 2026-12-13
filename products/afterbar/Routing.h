// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

namespace afterbar {
struct Routing {
    const char *host, *audio, *midi, *output, *tracks;
};
inline constexpr Routing guides[] = {
    {"Ableton Live 12", "In Live, place Afterbar after your instrument or on a playing audio track.",
     "In Live, route MIDI To the track with Afterbar, then choose Afterbar in the lower menu.",
     "On a separate instrument track, set MIDI From to the Afterbar track, then Afterbar. Set Monitor to In and press "
     "Play.",
     "Live merges internal MIDI channels. Drag all MIDI to empty space in Arrangement View for separate parts."},
    {"REAPER", "In the track FX chain, place Afterbar after the instrument or on a track with an audio item.",
     "Place Afterbar first in the FX chain of a track playing a MIDI item. For a controller, arm the track and enable "
     "monitoring.",
     "Put the receiving instrument after Afterbar in the same FX chain. Start playback. Afterbar consumes incoming "
     "notes.",
     "For separate tracks, create sends from Afterbar's track. Set Audio to None and select the source MIDI channel "
     "for each send."},
    {"FL Studio", "Route the source to a Mixer insert and load Afterbar in an effect slot after the sound source.",
     "Add a MIDI Out channel. Match its Port to the Input port in Afterbar's wrapper settings. Play the pattern.",
     "Match Afterbar's wrapper Output port to the receiving instrument's Input port. Use a different port for MIDI "
     "input.",
     "Use a separate MIDI channel for each part. Drag individual MIDI clips to their instruments to keep the parts "
     "editable."},
    {"Other VST3 hosts",
     "Load Afterbar on an audio track or after an instrument. Check for input on the stereo meters.",
     "Route MIDI to the Afterbar effect and check the incoming note. If your host has no MIDI input for effects, "
     "import a MIDI file.",
     "Choose Afterbar as a MIDI source on an instrument track. Enable monitoring and start playback if your host "
     "supports VST3 MIDI output.",
     "Drag all MIDI for a Type 1 file, or drag a single clip to an instrument. Assign a distinct OUT channel to each "
     "part."},
    {"Standalone",
     "Choose an input in Audio/MIDI Settings and untick Mute audio input. The mic stays out of the speaker mix.",
     "Enable your controller in Audio/MIDI Settings. Set the tempo and meter. Choose a count-in, then arm.",
     "Select a MIDI output in Audio/MIDI Settings. Focus or All starts looping at the project tempo. Off stops it.",
     "Use separate MIDI channels on the receiving instrument, or save all parts in one MIDI file."}};
inline constexpr int standaloneGuide = int(std::size(guides)) - 1;
inline int hostGuide() {
    const juce::PluginHostType host;
    if (host.isReaper())
        return 1;
    if (host.isFruityLoops())
        return 2;
    return 0;
}
} // namespace afterbar
