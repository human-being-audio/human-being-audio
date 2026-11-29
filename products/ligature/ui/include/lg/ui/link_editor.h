// SPDX-License-Identifier: AGPL-3.0-or-later
// Compact hardware-strip UI for the Ligature Link breakout satellite plugin.
#pragma once

#include "lg/document.h"
#include "lg/engine.h"
#include "lg/ui/model.h"

#include <functional>
#include <memory>
#include <string>

namespace visage {
class Frame;
}

namespace lg::ui {

inline constexpr int kLinkDefaultWidth = 580;
inline constexpr int kLinkDefaultHeight = 192;
inline constexpr int kLinkMinWidth = 480;
inline constexpr int kLinkMinHeight = 160;

class LinkModel {
  public:
    virtual ~LinkModel() = default;

    virtual Document& document() = 0;
    virtual int role() const = 0; // 0..3: Chords, Bass, Melody, Arp
    virtual void setRole(int role) = 0;
    virtual int linkGroup() const = 0; // 0..3: Group A..D
    virtual void setLinkGroup(int group) = 0;
    virtual int midiOutChannel() const = 0; // 1..16 (default 1)
    virtual void setMidiOutChannel(int ch) = 0;
    virtual bool audition() const = 0; // false by default on satellites
    virtual void setAudition(bool on) = 0;

    virtual bool leaderFound() const = 0;
    virtual std::string leaderSongName() const = 0;
    virtual int linkedSatelliteCount() const = 0;

    virtual void refreshVisuals() {}
    virtual const EngineTelemetry& telemetry() = 0;

    // Bidirectional remote edits pushed to the active Leader in this Link Group.
    virtual void remoteStepStyle(int delta) = 0;
    virtual void remoteMutate(Mutation m) = 0;
    virtual void remoteToggleLock() = 0;
    virtual void remoteToggleMute() = 0;
    virtual void remoteToggleSolo() = 0;
    virtual void remoteStepRegister(int delta) = 0;

    // Single-part MIDI drag-out (this satellite's active role).
    virtual void dragMidi(DragScope scope, ItemRef item) = 0;
    virtual std::string exportStatus() const { return {}; }
};

class LinkEditor {
  public:
    explicit LinkEditor(LinkModel& model, std::function<void()> showAbout = {});
    ~LinkEditor();
    LinkEditor(const LinkEditor&) = delete;
    LinkEditor& operator=(const LinkEditor&) = delete;

    void attach(void* parentView, int width, int height);
    void detach();
    visage::Frame& rootFrame();
    void setSize(int width, int height);

#if defined(__linux__)
    int eventFd() const;
    void dispatchEvents();
#endif

    void renderToPng(const std::string& path, int width = kLinkDefaultWidth, int height = kLinkDefaultHeight);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lg::ui
