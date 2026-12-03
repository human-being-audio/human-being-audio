// SPDX-License-Identifier: AGPL-3.0-or-later
// lg-link-snapshot <out.png>: the Ligature Link satellite's editor, following a leader that plays the default song.
#include "lg/ui/link_editor.h"

#include <cstdio>
#include <string>

namespace {

class FakeLink final : public lg::ui::LinkModel {
  public:
    FakeLink() : doc_(lg::defaultSong()) {
        telemetry_.playing = true;
        telemetry_.hostPlaying = true;
        telemetry_.bpm = doc_.song().bpm;
        telemetry_.stepInItem = 22.0f;
        telemetry_.playingBars = 4;
    }
    lg::Document& document() override { return doc_; }
    int role() const override { return 2; }
    void setRole(int) override {}
    int linkGroup() const override { return 0; }
    void setLinkGroup(int) override {}
    int midiOutChannel() const override { return 1; }
    void setMidiOutChannel(int) override {}
    bool audition() const override { return false; }
    void setAudition(bool) override {}
    bool leaderFound() const override { return true; }
    std::string leaderSongName() const override { return doc_.song().name; }
    int linkedSatelliteCount() const override { return 3; }
    const lg::EngineTelemetry& telemetry() override { return telemetry_; }
    void remoteStepStyle(int) override {}
    void remoteMutate(lg::Mutation) override {}
    void remoteToggleLock() override {}
    void remoteToggleMute() override {}
    void remoteToggleSolo() override {}
    void remoteStepRegister(int) override {}
    void dragMidi(lg::ui::DragScope, lg::ItemRef) override {}

  private:
    lg::Document doc_;
    lg::EngineTelemetry telemetry_{};
};

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: lg-link-snapshot <out.png>\n");
        return 2;
    }
    FakeLink model;
    lg::ui::LinkEditor editor(model);
    editor.renderToPng(argv[1]);
    std::printf("%s\n", argv[1]);
    return 0;
}
