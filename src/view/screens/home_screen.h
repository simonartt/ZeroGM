/*
 * SPDX-License-Identifier: MIT
 *
 * Home launcher: lists the ZeroGM tools. Up/Down to choose, Enter to open,
 * or press a tool's number key.
 */

#pragma once

#include "base_screen.h"
#include "list_view.h"
#include "tools.h"
#include "i18n.h"

#include <memory>
#include <vector>

namespace screen {

class HomeScreen : public BaseScreen {
public:
    HomeScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets, services::Services& services);

    bool handle_key(uint32_t key, bool long_pressed) override;
    view::KeyHints hints() const override;
    view::KeyHints help() const override;
    std::string help_badge() const override { return tr(i18n::tr("HOME")); }

private:
    void build_content(lv_obj_t* content) override;
    void open_tool(std::size_t index);

    std::unique_ptr<view::widgets::ListView> list_;
    std::vector<model::ToolInfo> tools_;
};

} // namespace screen
