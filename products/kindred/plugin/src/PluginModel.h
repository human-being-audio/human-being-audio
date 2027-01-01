// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The editor's model over the processor and its Browser: the parameters, Undo, Redo, A/B, the kits and the matrix
// through the shared StudioPluginModel; the map, the pads, the pattern and the files a drag hands out through the
// Browser, converted to the editor's plain data once a frame.
#pragma once

#include "Browser.h"
#include "Processor.h"
#include "kd/ui/model.h"

#include <hba/host/studio_plugin_model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace kd {

class PluginModel final : public hba::host::StudioPluginModel<ui::Model, Processor, ParamId> {
  public:
    explicit PluginModel(Processor& processor);
    ~PluginModel() override;

    void refreshVisuals() override;
    const ui::Visuals& visuals() const override { return visuals_; }

    // The map and the browser.
    const ui::MapData& map() const override { return map_; }
    const ui::BrowseState& browse() const override { return browse_; }
    void setBrowse(const ui::BrowseState& state) override;
    std::span<const std::uint8_t> shown() const override;
    const std::vector<ui::SoundId>& results() const override { return results_; }
    std::array<int, ui::kFamilyCount> familyCounts() const override;
    std::uint64_t browseRevision() const override { return browser_.revision(); }
    bool starred(ui::SoundId sound) const override { return browser_.starred(sound); }
    void star(ui::SoundId sound, bool on) override { browser_.star(sound, on); }
    int starredCount() const override { return static_cast<int>(browser_.starredCount()); }
    ui::SoundId pinned() const override { return toSound(browser_.selected()); }
    void pin(ui::SoundId sound, bool play) override;
    bool stepPinned(int delta) override;
    std::vector<ui::Neighbour> nearby() const override;
    void listen(ui::SoundId sound) override;
    void stopListening() override { browser_.stopListening(); }
    ui::SoundId listening() const override { return toSound(browser_.playing()); }
    ui::Peaks soundPeaks(ui::SoundId sound) const override;
    ui::MapView mapView() const override;
    void setMapView(const ui::MapView& view) override;
    void revealSound(ui::SoundId sound) override;
    void copySoundPath(ui::SoundId sound) override;
    void dragSoundOut(ui::SoundId sound) override;

    ui::ScanStatus scan() const override;
    void dismissNotice() override { browser_.clearNotice(); }
    void rebuildMap() override { browser_.rebuild(); }
    void retrySamples() override { browser_.retrySamples(); }
    void chooseFolder() override;
    void rescan() override { browser_.rescan(); }
    std::vector<ui::MapEntry> maps() const override;
    void openMap(const std::string& id) override { browser_.openMap(juce::String::fromUTF8(id.c_str())); }
    void refreshMap(const std::string& id) override { browser_.refreshMap(juce::String::fromUTF8(id.c_str())); }
    void removeMap(const std::string& id) override;
    void cancelScan() override { browser_.cancel(); }

    // The pads.
    ui::PadSound padSound(int pad) const override;
    ui::Peaks padPeaks(int pad) const override;
    std::uint64_t peaksRevision() const override { return peaksRevision_; }
    std::vector<hba::kit::engines::Grain> padGrains(int pad) const override;
    std::vector<float> padTapShares(int pad) const override;
    hba::kit::engines::PartialModel padPartials(int pad) const override;
    std::shared_ptr<const hba::dsp::hit::Cells> padSpectrum(int pad) const override;
    hba::kit::engines::LiveSpectrum padLevels(int pad) const override;
    std::uint64_t analysisRevision() const override { return analysisRevision_; }
    bool assign(int pad, ui::SoundId sound) override;
    bool assignFile(int pad, const std::string& path) override;
    void chooseSample(int pad) override;
    int takeDroppedPad() override;
    void clearPad(int pad) override { browser_.clearPad(padId(pad)); }
    void lockPad(int pad, bool locked) override { browser_.lockPad(padId(pad), locked); }
    void swapPads(int a, int b) override { browser_.swapPads(padId(a), padId(b)); }
    void copyPad(int pad) override { browser_.copyPad(padId(pad)); }
    bool canPaste() const override { return browser_.canPaste(); }
    void pastePad(int pad) override { browser_.pastePad(padId(pad)); }
    void newKit() override { browser_.roll(); }
    void rollPad(int pad) override { browser_.roll(padId(pad)); }
    void strike(int pad, float velocity) override;
    void release(int pad) override;
    void askPadPrint(int pad) override;
    void dragPadOut(int pad) override;

    // The pattern and the transport.
    const ui::Pattern& pattern() const override { return pattern_; }
    void setPattern(const ui::Pattern& pattern) override;
    void beginPatternEdit() override {
        openEdit(patternEdit_);
        browser_.joinKitEdits(true);
    }
    void endPatternEdit() override {
        browser_.joinKitEdits(false);
        closeEdit(patternEdit_);
    }
    const std::vector<ui::Groove>& grooves() const override { return grooves_; }
    void setPlaying(bool playing) override {
        processor_.sampler.beat(playing);
        processor_.updateHostDisplay(juce::AudioProcessor::ChangeDetails{}.withNonParameterStateChanged(true));
    }

    ui::ExportState exportState(ui::ExportKind kind) const override;
    void renderExport(ui::ExportKind kind) override;
    void renderKit(const juce::File& kits);
    void dragExport(ui::ExportKind kind) override;

    void savePreset() override { savePresetAs("My Kit"); }
    // A factory kit is a recipe; a saved kit whose sounds are in no open map says how many it would leave silent.
    std::vector<hba::kit::PresetInfo> presets() const override;

  protected:
    Processor::HistorySnapshot captureSnapshot() const override;
    void applySnapshot(const Processor::HistorySnapshot& snapshot) override;

  private:
    static constexpr std::size_t kPeakBins = 256;
    static ui::SoundId toSound(Id id) { return id == none ? ui::kNoSound : static_cast<ui::SoundId>(id); }
    static Id padId(int pad) { return pad >= 0 && pad < kPadCount ? static_cast<Id>(pad) : none; }
    void follow();
    juce::File kitFolder() const;

    Browser& browser_;
    std::uint64_t dropTicket_ = 0;
    ui::Visuals visuals_{};
    ui::MapData map_;
    const Library* mapped_ = nullptr;
    ui::BrowseState browse_;
    std::vector<ui::SoundId> results_;
    const Id* resultsAt_ = nullptr;
    std::size_t resultsSize_ = 0;
    std::uint64_t browserRevision_ = ~0ull;
    mutable std::vector<std::uint8_t> allShown_;
    ui::Pattern pattern_;
    bool patternEdit_ = false; // open, from a press to its release
    std::vector<ui::Groove> grooves_;
    struct PadPicture {
        const void* source = nullptr;
        ui::Peaks peaks;
    };
    mutable std::array<PadPicture, kPadCount> padPictures_{};
    std::uint64_t peaksRevision_ = 1;
    // The grains each pad's newest voice played in the last block the editor read.
    std::array<std::array<GrainMark, kReportGrains>, kPadCount> grains_{};
    std::array<std::uint8_t, kPadCount> grainCount_{};
    std::array<std::array<float, kReportTaps>, kPadCount> tapShare_{};
    // The newest frame each pad's newest voice sounded under Spectral in the last block the editor read.
    std::array<std::array<float, kReportBands>, kPadCount> spectralLevel_{};
    std::array<bool, kPadCount> spectralLive_{};
    // Each pad's Additive picture, kept until its clip, its model's progress or a row its law reads changes.
    struct PartialPicture {
        std::uint64_t signature = 0, drawn = ~0ull;
        hba::kit::engines::PartialModel model;
    };
    mutable std::array<PartialPicture, kPadCount> partialPictures_{};
    std::uint64_t analysisRevision_ = 1;
    std::uint64_t partialSignature(std::size_t pad) const;
    std::unique_ptr<juce::FileChooser> chooser_;
    // The kit's folder last exported, and the kit it holds: a later edit makes it out of date.
    juce::File kitExport_;
    bool kitFolderFailed_ = false;
    std::optional<std::uint64_t> exported_;
};

} // namespace kd
