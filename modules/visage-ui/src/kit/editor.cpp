// SPDX-License-Identifier: GPL-3.0-or-later
#include "hba/kit/editor.h"

#include "hba/kit/shell.h"

#include <cmath>
#include <utility>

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

void EditorBase::showDeck(bool shown) { shell_->showDeck(shown); }
void EditorBase::onDeckWanted(std::function<void()> wanted) { shell_->onDeckWanted = std::move(wanted); }
bool EditorBase::hasColumn() const { return shell_->host().hasNarrow() && shell_->context().touch; }
void EditorBase::setCornerInset(float logicalPixels) { shell_->setCornerInset(logicalPixels); }
int EditorBase::heightWithoutDeck() const { return static_cast<int>(std::lround(shell_->heightWithoutDeck())); }
void EditorBase::showMenu(visage::PopupMenu& menu, visage::Frame& anchor) { shell_->showMenu(menu, anchor); }
hba::ui::MenuLook EditorBase::menuLook() const { return shell_->context().menuLook(); }
Shell& EditorBase::shell() { return *shell_; }

} // namespace hba::kit
