/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "navbar.h"
#include "base_viewmodel.h"
#include "keys.h"
#include "services.h"
#include "titlebar.h"
#include "lvgl.h"
#include "i18n.h"

#include <memory>
#include <string>

namespace app {
class AssetManager;
}

namespace screen {

class BaseScreen {
public:
    BaseScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets, services::Services& services);
    virtual ~BaseScreen();

    BaseScreen(const BaseScreen&) = delete;
    BaseScreen& operator=(const BaseScreen&) = delete;

    void init();
    lv_obj_t* root() const;

    // Keys not used by the global shortcuts arrive here. Return true when used.
    // ESC that is not used here takes the user back to the home launcher.
    virtual bool handle_key(uint32_t key, bool long_pressed);

    // True while the user is typing into a text field. Otherwise plain
    // F/X/Z/C are turned into arrow keys before handle_key() sees them.
    virtual bool text_entry_active() const { return false; }

    // Short hints for the bottom bar (up to four).
    virtual view::KeyHints hints() const;
    // Rows for the help popup (up to five). Defaults to hints().
    virtual view::KeyHints help() const;
    // Badge shown in the help popup, e.g. tr(i18n::tr("HOME")).
    virtual std::string help_badge() const;

protected:
    virtual void build_content(lv_obj_t* content) = 0;

    // Call after hints() would return something different.
    void refresh_hints();

    viewmodel::BaseViewModel& view_model();
    app::AssetManager& assets();
    services::Services& services();

private:
    viewmodel::BaseViewModel& view_model_;
    app::AssetManager& assets_;
    services::Services& services_;
    lv_obj_t* root_{nullptr};
    lv_obj_t* content_{nullptr};
    std::unique_ptr<view::widgets::TitleBar> title_bar_;
    std::unique_ptr<view::widgets::NavBar> nav_bar_;
};

} // namespace screen
