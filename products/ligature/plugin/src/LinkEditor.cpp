// SPDX-License-Identifier: AGPL-3.0-or-later
#include "LinkEditor.h"

#include "lg/midi_file.h"

#include <embedded/lg_brand.h>
#include <hba/host/external_file_drag.h>
#include <hba/host/offline_export.h>
#include <hba/host/parameters.h>

#include <algorithm>
#include <span>

namespace lg {

void LinkPluginModel::remoteStepStyle(int delta) {
    processor_.sendRemote({RemoteAction::stepStyle, static_cast<std::uint8_t>(processor_.role()),
                           static_cast<std::int16_t>(delta >= 0 ? 1 : -1), 0.0f});
}

void LinkPluginModel::remoteMutate(Mutation m) {
    processor_.sendRemote(
        {RemoteAction::mutate, static_cast<std::uint8_t>(processor_.role()), static_cast<std::int16_t>(m), 0.0f});
}

void LinkPluginModel::remoteToggleLock() {
    processor_.sendRemote({RemoteAction::toggleLock, static_cast<std::uint8_t>(processor_.role()), 0, 0.0f});
}

void LinkPluginModel::remoteToggleMute() {
    processor_.sendRemote({RemoteAction::toggleMute, static_cast<std::uint8_t>(processor_.role()), 0, 0.0f});
}

void LinkPluginModel::remoteToggleSolo() {
    processor_.sendRemote({RemoteAction::toggleSolo, static_cast<std::uint8_t>(processor_.role()), 0, 0.0f});
}

void LinkPluginModel::remoteStepRegister(int delta) {
    processor_.sendRemote({RemoteAction::stepRegister, static_cast<std::uint8_t>(processor_.role()),
                           static_cast<std::int16_t>(delta >= 0 ? 1 : -1), 0.0f});
}

void LinkPluginModel::dragMidi(ui::DragScope scope, ItemRef item) {
    if (dragSource_ == nullptr)
        return;
    auto& doc = processor_.document();
    const Role r = static_cast<Role>(std::clamp(processor_.role(), 0, kRoleCount - 1));
    const double bpm = telemetry_.playing ? telemetry_.bpm : doc.song().bpm;
    std::vector<std::uint8_t> bytes;
    std::string name = doc.song().name;
    // The part as the follower plays it: with its leader's macros.
    const MacroValues macros = telemetry_.performance.macros;
    if (scope == ui::DragScope::song) {
        bytes = songMidiFile(doc, r, bpm, 2, &macros);
        name += " - Full Song";
    } else {
        bytes = itemMidiFile(doc, item, r, bpm, &macros);
        name += " - " +
                (item.isBridge()
                     ? std::string(routeOrFirst(doc.song()
                                                    .sections[static_cast<std::size_t>(
                                                        doc.song().bridges[static_cast<std::size_t>(item.index)].from)]
                                                    .key,
                                                doc.song()
                                                    .sections[static_cast<std::size_t>(
                                                        doc.song().bridges[static_cast<std::size_t>(item.index)].to)]
                                                    .key,
                                                doc.song().bridges[static_cast<std::size_t>(item.index)].route)
                                       .name)
                     : doc.song()
                           .sections[static_cast<std::size_t>(
                               std::clamp(item.index, 0, static_cast<int>(doc.song().sections.size()) - 1))]
                           .name);
    }
    name += " - " + std::string(roleName(r));
    const auto file =
        hba::host::writeTempMidiFile("Ligature", juce::File::createLegalFileName(hba::host::toJuce(name)) + ".mid",
                                     std::span<const std::uint8_t>(bytes.data(), bytes.size()));
    if (!file.existsAsFile()) {
        status_ = "Could not write the MIDI file";
        return;
    }
    status_.clear();
    hba::host::dragExternalFile(file, dragSource_);
}

namespace {
hba::host::StudioAboutConfig makeLinkAboutConfig() {
    hba::host::StudioAboutConfig cfg;
    cfg.wordmarkData = ui::brand::ligature_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::ligature_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::ligature_mark_on_dark_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::ligature_mark_on_dark_svg.size);
    cfg.accessibilitySuffix = ". Breakout MIDI satellite for Ligature.";
    cfg.headline = "Ligature Link — Satellite MIDI Out";
    cfg.body = "Syncs sample-accurately to your Ligature Lead instance over shared memory and outputs one dedicated "
               "part on MIDI Channel 1, with live remote controls and instant drag-and-drop MIDI.";
    cfg.backgroundArgb = 0xff09090bu;
    cfg.wordmarkWidth = 200.0f;
    cfg.wordmarkHeight = 36.0f;
    cfg.headlineFont = 16.0f;
    cfg.bodyFont = 12.0f;
    cfg.bodyHeight = 56.0f;
    cfg.bodyMaxLines = 3;
    return cfg;
}
} // namespace

LinkPluginEditor::LinkPluginEditor(LinkProcessor& processor)
    : StudioPluginEditor(processor, ui::kLinkMinWidth, ui::kLinkMinHeight, ui::kLinkDefaultWidth,
                         ui::kLinkDefaultHeight, 0xff09090bu, makeLinkAboutConfig()) {}

} // namespace lg
