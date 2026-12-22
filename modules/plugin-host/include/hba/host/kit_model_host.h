// SPDX-License-Identifier: GPL-3.0-or-later
// What a plug-in's editor (hba/host/plugin_editor.h) tells the code that is handed only its component: the dialogs
// opened over it, and the tests every product runs.
#pragma once

#include <hba/ui/menu_look.h>

namespace hba::kit {
class Model;
}

namespace hba::host {

class KitModelHost {
  public:
    // The kit model an open editor draws, or null for an editor drawn from another model. The tests every product runs
    // (modules/plugin-host/tests) reach it through this and edit as a player does.
    virtual hba::kit::Model* kitModel() = 0;
    // The look of the menus and dialogs that editor opens.
    virtual hba::ui::MenuLook menuLook() const = 0;

  protected:
    ~KitModelHost() = default;
};

} // namespace hba::host
