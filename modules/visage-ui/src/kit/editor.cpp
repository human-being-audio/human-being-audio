// SPDX-License-Identifier: GPL-3.0-or-later
#include "hba/kit/editor.h"

#include "hba/kit/shell.h"

namespace hba::kit {

void EditorBase::attach(void* parentView, int width, int height) { shell_->host().attach(parentView, width, height); }
void EditorBase::detach() { shell_->host().detach(); }
void EditorBase::setSize(int width, int height) { shell_->host().setSize(width, height); }
visage::Frame& EditorBase::rootFrame() { return shell_->rootFrame(); }

#if defined(__linux__)
int EditorBase::eventFd() const { return shell_->host().eventFd(); }
void EditorBase::dispatchEvents() { shell_->host().dispatchEvents(); }
#endif

void EditorBase::renderToPng(const std::string& path) { renderToPng(path, defaultWidth_, defaultHeight_); }
void EditorBase::renderToPng(const std::string& path, int width, int height) {
    shell_->renderToPng(path, width, height);
}

Shell& EditorBase::shell() { return *shell_; }

} // namespace hba::kit
