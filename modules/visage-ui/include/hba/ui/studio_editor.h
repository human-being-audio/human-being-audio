// SPDX-License-Identifier: GPL-3.0-or-later
// Visage-free public face of a studio editor: what the plugin wrapper and snapshot tools drive.
#pragma once

#include <string>

namespace visage {
class Frame;
}

namespace hba::ui {

// The window-hosting side of an editor (implemented by StudioEditorWindow).
class EditorHost {
  public:
    virtual void attach(void* parentView, int width, int height) = 0;
    virtual void detach() = 0;
    virtual visage::Frame& rootFrame() = 0;
    virtual void setSize(int width, int height) = 0;
#if defined(__linux__)
    virtual int eventFd() const = 0;
    virtual void dispatchEvents() = 0;
#endif
    virtual void renderToPng(const std::string& path, int width, int height, bool relayoutAfterWindowless) = 0;

  protected:
    virtual ~EditorHost() = default;
};

// Base of a product's pimpl'd `ui::Editor`: forwards the host-facing calls to the StudioEditorWindow the
// product's Impl owns. The product binds it with bindHost() in its constructor and calls detach() in its
// destructor (before the Impl, and the frames the window shows, are destroyed).
class StudioEditor {
  public:
    StudioEditor(const StudioEditor&) = delete;
    StudioEditor& operator=(const StudioEditor&) = delete;

    void attach(void* parentView, int width, int height) { host_->attach(parentView, width, height); }
    void detach() { host_->detach(); }
    visage::Frame& rootFrame() { return host_->rootFrame(); }
    void setSize(int width, int height) { host_->setSize(width, height); }
#if defined(__linux__)
    int eventFd() const { return host_->eventFd(); }
    void dispatchEvents() { host_->dispatchEvents(); }
#endif
    void renderToPng(const std::string& path, int width, int height) {
        host_->renderToPng(path, width, height, relayoutSnapshot_);
    }

  protected:
    StudioEditor() = default;
    ~StudioEditor() = default;

    // relayoutSnapshot: renderToPng lays the editor out again at the snapshot size before capturing.
    void bindHost(EditorHost& host, bool relayoutSnapshot) noexcept {
        host_ = &host;
        relayoutSnapshot_ = relayoutSnapshot;
    }

  private:
    EditorHost* host_ = nullptr;
    bool relayoutSnapshot_ = false;
};

} // namespace hba::ui
