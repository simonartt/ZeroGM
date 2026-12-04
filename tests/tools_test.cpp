#include "base_model.h"
#include "i18n.h"
#include "tools.h"

#include <doctest/doctest.h>

#include <set>
#include <string>

TEST_CASE("tool catalog has unique pages and shortcuts") {
    std::set<model::AppPage> pages;
    std::set<char> shortcuts;
    for (const auto& tool : model::tool_catalog(true)) {
        CHECK(pages.insert(tool.page).second);
        CHECK(shortcuts.insert(tool.shortcut).second);
        CHECK(model::find_tool(tool.page) == &tool);
    }
    CHECK(model::find_tool(model::AppPage::Home) == nullptr);
}

TEST_CASE("dev tools are hidden from the user catalog") {
    for (const auto& tool : model::tool_catalog(false)) {
        CHECK(tool.page != model::AppPage::Gallery);
    }
    CHECK(model::tool_catalog(true).size() == model::tool_catalog(false).size() + 1);
}

TEST_CASE("page title follows the current page") {
    model::BaseModel model;
    CHECK(std::string(model.page_title()) == "ZeroGM");
    model.set_current_page(model::AppPage::Dice);
    CHECK(std::string(model.page_title()) == i18n::tr("Dice roller"));
}
