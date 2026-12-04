/*
 * SPDX-License-Identifier: MIT
 */

#include "tools.h"

#include "i18n.h"

namespace model {
namespace {

const std::vector<ToolInfo>& all_tools() {
    static const std::vector<ToolInfo> tools = {
        {AppPage::Dice, i18n::tr("Dice roller"), i18n::tr("Roll any dice formula"), "M1", true, '1'},
        {AppPage::Timers, i18n::tr("Timers & counters"), i18n::tr("Countdowns, trackers, initiative"), "M2", true, '2'},
        {AppPage::Tables, i18n::tr("Roll tables"), i18n::tr("Encounters, events, rumours, loot"), "M3", true, '3'},
        {AppPage::Campaign, i18n::tr("Campaign hub"), i18n::tr("Characters, NPCs, places, sessions"), "M4", true, '4'},
        {AppPage::Npcs, i18n::tr("NPC generator"), i18n::tr("Names, looks, motives, secrets"), "M5", true, '5'},
        {AppPage::Dungeons, i18n::tr("Dungeon generator"), i18n::tr("Rooms, threats and treasure"), "M6", true, '6'},
        {AppPage::Settings, i18n::tr("Settings"), i18n::tr("Theme, sounds, dice, reset data"), "M7", true, '7'},
        {AppPage::Gallery, i18n::tr("Widget gallery"), i18n::tr("Developer test bench"), "M0", true, '0'},
    };
    return tools;
}

} // namespace

const std::vector<ToolInfo>& tool_catalog(bool include_dev_tools) {
    static const std::vector<ToolInfo> user_tools = [] {
        std::vector<ToolInfo> tools;
        for (const auto& tool : all_tools()) {
            if (tool.page != AppPage::Gallery) {
                tools.push_back(tool);
            }
        }
        return tools;
    }();
    return include_dev_tools ? all_tools() : user_tools;
}

const ToolInfo* find_tool(AppPage page) {
    for (const auto& tool : all_tools()) {
        if (tool.page == page) {
            return &tool;
        }
    }
    return nullptr;
}

} // namespace model
