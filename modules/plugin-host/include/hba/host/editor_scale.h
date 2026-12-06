// SPDX-License-Identifier: GPL-3.0-or-later
// Where an editor's size is kept: in the session, as a property of the state tree every product saves whole and
// replaces whole on reload, and as the product's size for new instances, in a settings file per product and per
// user (~/Library/Application Support/Human Being Audio/<Product>.settings on macOS, the roaming AppData folder on
// Windows, ~/.config on Linux). Both hold the scale: 1 is the design size. Message thread only.
#pragma once

#include <hba/ui/editor_size.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <optional>

namespace hba::host {

inline const juce::Identifier kEditorScaleProperty{"editorScale"};

// The state tree a product saves and restores: its AudioProcessorValueTreeState's.
template <typename ProcessorT> juce::ValueTree& sessionTree(ProcessorT& processor) {
    if constexpr (requires { processor.state.state; })
        return processor.state.state;
    else
        return processor.getParameterState().state;
}

inline std::optional<double> sessionEditorScale(const juce::ValueTree& tree) {
    if (!tree.hasProperty(kEditorScaleProperty))
        return std::nullopt;
    const double scale = tree.getProperty(kEditorScaleProperty);
    return hba::ui::isEditorScale(scale) ? std::optional<double>(scale) : std::nullopt;
}

inline void setSessionEditorScale(juce::ValueTree& tree, double scale) {
    tree.setProperty(kEditorScaleProperty, scale, nullptr);
}

class EditorScaleDefault {
  public:
    explicit EditorScaleDefault(juce::String product) : product_(std::move(product)) {}

    std::optional<double> get() const {
        if (!file().existsAsFile())
            return std::nullopt;
        juce::PropertiesFile settings(options());
        const double scale = settings.getDoubleValue(kKey, 0.0);
        return hba::ui::isEditorScale(scale) ? std::optional<double>(scale) : std::nullopt;
    }

    // False if the file could not be written: the size still holds for this session.
    bool set(double scale) const {
        juce::PropertiesFile settings(options());
        settings.setValue(kKey, scale);
        return settings.saveIfNeeded();
    }

    juce::File file() const { return options().getDefaultFile(); }

  private:
    static constexpr const char* kKey = "editorScale";

    juce::PropertiesFile::Options options() const {
        juce::PropertiesFile::Options o;
        o.applicationName = juce::File::createLegalFileName(product_);
#if JUCE_LINUX || JUCE_BSD
        o.folderName = ".config/Human Being Audio";
#else
        o.folderName = "Human Being Audio";
#endif
        o.filenameSuffix = "settings";
        o.osxLibrarySubFolder = "Application Support";
        o.millisecondsBeforeSaving = -1;
        return o;
    }

    juce::String product_;
};

} // namespace hba::host
