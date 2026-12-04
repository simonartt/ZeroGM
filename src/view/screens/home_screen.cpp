/*
 * SPDX-License-Identifier: MIT
 */

#include "home_screen.h"

#include "dev_tools.h"
#include "ui_const.h"
#include "i18n.h"

namespace screen {
namespace {

// Remember the launcher position while the app runs.
std::size_t g_last_selected = 0;

const char* tool_icon(model::AppPage page) {
    switch (page) {
        case model::AppPage::Dice:
            return view::ICON_DICE;
        case model::AppPage::Timers:
            return view::ICON_HOURGLASS;
        case model::AppPage::Tables:
            return view::ICON_TABLE;
        case model::AppPage::Campaign:
            return view::ICON_BOOK;
        case model::AppPage::Npcs:
            return view::ICON_USERS;
        case model::AppPage::Dungeons:
            return view::ICON_CASTLE;
        case model::AppPage::Settings:
            return view::ICON_GEAR;
        case model::AppPage::Gallery:
            return view::ICON_WRENCH;
        case model::AppPage::Home:
            break;
    }
    return "";
}

} // namespace

HomeScreen::HomeScreen(viewmodel::BaseViewModel& view_model,
                       app::AssetManager& assets,
                       services::Services& services)
    : BaseScreen(view_model, assets, services), tools_(model::tool_catalog(view::kDevTools)) {
    init();
}

void HomeScreen::build_content(lv_obj_t* content) {
    list_ = std::make_unique<view::widgets::ListView>(content, view_model(), assets());
    list_->build();

    std::vector<view::widgets::ListItem> items;
    for (const auto& tool : tools_) {
        view::widgets::ListItem item;
        item.icon = tool_icon(tool.page);
        item.title = std::string(1, tool.shortcut) + "  " + tool.name;
        item.subtitle = tool.summary;
        if (tool.page == model::AppPage::Timers) {
            if (const auto running = view_model().table_tools().running_count(); running > 0) {
                item.subtitle = std::to_string(running) + (running == 1 ? i18n::tr(" timer running") : i18n::tr(" timers running"));
            }
        }
        if (!tool.available) {
            item.badge = tool.milestone;
            item.dimmed = true;
        }
        items.push_back(std::move(item));
    }
    list_->set_items(std::move(items));
    list_->set_selected(g_last_selected);
    list_->set_on_selection_changed([](std::size_t index) { g_last_selected = index; });
    list_->set_on_activate([this](std::size_t index) { open_tool(index); });
}

void HomeScreen::open_tool(std::size_t index) {
    if (index < tools_.size()) {
        g_last_selected = index;
        view_model().open_page(tools_[index].page);
    }
}

bool HomeScreen::handle_key(uint32_t key, bool long_pressed) {
    if (long_pressed) {
        return false;
    }
    for (std::size_t i = 0; i < tools_.size(); ++i) {
        if (key == static_cast<uint32_t>(tools_[i].shortcut)) {
            open_tool(i);
            return true;
        }
    }
    if (key == 't' || key == 'T') {
        view_model().toggle_dark_mode();
        return true;
    }
    return list_ && list_->handle_key(key);
}

view::KeyHints HomeScreen::hints() const {
    return {{"F/X", i18n::tr("Move")}, {"ENT", i18n::tr("Open")}, {"1-7", i18n::tr("Jump")}, {"HOLD ESC", i18n::tr("Quit")}};
}

view::KeyHints HomeScreen::help() const {
    return {
        {"F / X  or arrows", i18n::tr("Choose a tool")},
        {"ENTER", i18n::tr("Open the tool")},
        {"1 - 6", i18n::tr("Open a tool directly")},
        {"7", i18n::tr("Settings")},
        {"T", i18n::tr("Light / dark theme")},
        {"HOLD ESC", i18n::tr("Quit ZeroGM")},
    };
}

} // namespace screen
