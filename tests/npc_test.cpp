/*
 * SPDX-License-Identifier: MIT
 */

#include "campaign.h"
#include "i18n.h"
#include "content.h"
#include "data_store.h"
#include "npc.h"
#include "random.h"
#include "roll_tables.h"
#include "temp_dir.h"

#include <doctest/doctest.h>

#include <fstream>
#include <iostream>
#include <set>

using model::npc::Engine;
using model::npc::Npc;
using model::npc::Settings;
using services::ContentLibrary;
using services::Json;

namespace {

ContentLibrary npc_library() {
    ContentLibrary library;
    services::register_core_schemas(library);
    model::rolltable::register_schema(library);
    model::npc::register_schema(library);
    return library;
}

ContentLibrary builtin_library() {
    auto library = npc_library();
    library.add_source(ZEROGM_SOURCE_DATA_DIR);
    library.load();
    return library;
}

void write(const std::filesystem::path& path, const std::string& text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path);
    out << text;
}

// A tiny generator: people (a / b), a name table per people, a looks
// table that uses $people, and a field that owns the people option.
void write_small_generator(const std::filesystem::path& root) {
    write(root / "gen.json", R"({"id": "t.gen", "type": "generator", "version": 1, "name": "Test",
        "options": [
          {"key": "people", "label": "People", "list": "t.people", "tag": true},
          {"key": "style", "label": "Names", "list": "t.style"},
          {"key": "detail", "label": "Detail", "list": "t.detail", "any": false, "default": "short"}
        ],
        "fields": [
          {"key": "name", "label": "Name", "table": "t.name.$style", "option": "style", "hub": "name"},
          {"key": "people", "label": "People", "option": "people"},
          {"key": "looks", "label": "Looks", "table": "t.looks", "hub": "looks"},
          {"key": "extra", "label": "Extra", "table": "t.extra", "when": {"detail": ["long"]}}
        ]})");
    write(root / "people.json", R"({"id": "t.people", "type": "option_list", "version": 1, "label": "People",
        "options": [{"name": "Alpha", "id": "a", "sets": {"style": "sa"}},
                    {"name": "Beta", "id": "b", "sets": {"style": ["sb"]}}]})");
    write(root / "style.json", R"({"id": "t.style", "type": "option_list", "version": 1, "label": "Names",
        "options": [{"name": "Style A", "id": "sa"}, {"name": "Style B", "id": "sb"}]})");
    write(root / "detail.json", R"({"id": "t.detail", "type": "option_list", "version": 1, "label": "Detail",
        "options": [{"name": "Short", "id": "short"}, {"name": "Long", "id": "long"}]})");
    write(root / "name_a.json", R"({"id": "t.name.sa", "type": "roll_table", "version": 1, "name": "A",
        "hidden": true, "entries": ["Ann {1d1000}", "Abe {1d1000}"]})");
    write(root / "name_b.json", R"({"id": "t.name.sb", "type": "roll_table", "version": 1, "name": "B",
        "hidden": true, "entries": ["Bo {1d1000}", "Bea {1d1000}"]})");
    write(root / "name_any.json", R"({"id": "t.name.any", "type": "roll_table", "version": 1, "name": "Any",
        "hidden": true, "entries": ["Nobody"]})");
    write(root / "looks.json", R"({"id": "t.looks", "type": "roll_table", "version": 1, "name": "Looks",
        "hidden": true, "entries": ["{@t.looks.$people} {1d1000}"]})");
    write(root / "looks_a.json", R"({"id": "t.looks.a", "type": "roll_table", "version": 1, "name": "LA",
        "hidden": true, "entries": ["alpha look"]})");
    write(root / "looks_any.json", R"({"id": "t.looks.any", "type": "roll_table", "version": 1, "name": "LAny",
        "hidden": true, "entries": ["plain look"]})");
    write(root / "extra.json", R"({"id": "t.extra", "type": "roll_table", "version": 1, "name": "Extra",
        "hidden": true, "entries": ["more"]})");
}

} // namespace

TEST_CASE("table ids with variables fall back to .any") {
    using model::rolltable::any_id;
    using model::rolltable::substitute;
    using model::rolltable::var_names;
    CHECK(substitute("npc.looks.$people", {{"people", "dwarf"}}) == "npc.looks.dwarf");
    CHECK(substitute("names.$style.given.$gender", {{"style", "deep"}}) == "names.deep.given.any");
    CHECK(any_id("npc.looks.$people") == "npc.looks.any");
    CHECK(var_names("names.$style.given.$gender") == std::vector<std::string>{"style", "gender"});
    CHECK_FALSE(model::rolltable::has_vars("npc.looks"));

    TempDir dir;
    write_small_generator(dir.path());
    auto content = npc_library();
    content.add_source(dir.path());
    content.load();
    CHECK(content.issues().empty());
    model::rolltable::Library tables;
    tables.load(content);
    CHECK(tables.issues().empty());
    services::Random random(1);
    const auto* looks = tables.find("t.looks");
    REQUIRE(looks != nullptr);
    CHECK(model::rolltable::roll(*looks, random, tables.lookup({{"people", "a"}})).text.rfind("alpha look", 0) == 0);
    CHECK(model::rolltable::roll(*looks, random, tables.lookup({{"people", "b"}})).text.rfind("plain look", 0) == 0);
    CHECK(model::rolltable::roll(*looks, random, tables.lookup()).text.rfind("plain look", 0) == 0);
}

TEST_CASE("a variable reference needs an .any table") {
    TempDir dir;
    write(dir.path() / "t.json", R"({"id": "t.one", "type": "roll_table", "version": 1, "name": "One",
        "entries": ["{@t.missing.$people}"]})");
    auto content = npc_library();
    content.add_source(dir.path());
    content.load();
    model::rolltable::Library tables;
    tables.load(content);
    REQUIRE(tables.issues().size() == 1);
    CHECK(tables.issues()[0].message.find("t.missing.any") != std::string::npos);
}

TEST_CASE("generator schema reports mistakes") {
    auto content = npc_library();
    std::vector<services::ContentIssue> issues;
    content.validate(Json::parse(R"({"id": "g", "type": "generator", "version": 1, "name": "G",
        "options": [{"key": "a", "label": "A"}],
        "fields": [{"key": "x", "label": "X"}]})"),
                     "g.json", issues);
    REQUIRE(issues.size() == 2);
    CHECK(issues[0].to_string().find("list") != std::string::npos);
    CHECK(issues[1].to_string().find(i18n::tr("needs a \"table\" to roll on or an \"option\" to show")) != std::string::npos);
}

TEST_CASE("generate, lock and reroll") {
    TempDir dir;
    write_small_generator(dir.path());
    auto content = npc_library();
    content.add_source(dir.path());
    content.load();
    Engine engine;
    engine.load(content, "t.gen");
    REQUIRE(engine.ready());
    CHECK(engine.issues().empty());
    services::Random random(7);

    SUBCASE("settings and hints") {
        const auto npc = engine.generate({{"people", "a"}}, random);
        CHECK(npc.picks.at("people") == "a");
        CHECK(npc.picks.at("style") == "sa");       // hinted by people a
        CHECK(npc.picks.at("detail") == "short");   // default, no Any
        CHECK(npc.value("people") == "Alpha");
        CHECK(npc.value("name").substr(0, 1) == "A");
        CHECK(npc.value("looks").rfind("Alpha look", 0) == 0);  // capitalised
        const auto b = engine.generate({{"people", "b"}, {"style", "sa"}}, random);
        CHECK(b.picks.at("style") == "sa");         // a setting beats a hint
    }

    SUBCASE("detail hides fields") {
        auto npc = engine.generate({}, random);
        CHECK(engine.visible_fields(npc).size() == 3);
        npc = engine.generate({{"detail", "long"}}, random);
        CHECK(engine.visible_fields(npc).size() == 4);
    }

    SUBCASE("locked fields and the options they own stay") {
        auto first = engine.generate({{"people", "a"}}, random);
        first.locked.insert("name");
        first.locked.insert("people");
        for (int i = 0; i < 20; ++i) {
            const auto next = engine.generate({{"people", "b"}}, random, &first);
            CHECK(next.value("name") == first.value("name"));
            CHECK(next.picks.at("people") == "a");      // lock wins over the setting
            CHECK(next.picks.at("style") == "sa");
            CHECK(next.locked.count("name") == 1);
        }
        CHECK_FALSE(engine.reroll(first, "name", {}, random));
    }

    SUBCASE("rerolling an option field rerolls what depends on it") {
        CHECK(engine.depends_on("looks") == std::set<std::string>{"people"});
        CHECK(engine.depends_on("name") == std::set<std::string>{"style"});
        auto npc = engine.generate({{"people", "a"}}, random);
        REQUIRE(npc.picks.at("people") == "a");
        // Fixed in the settings: nothing to change.
        CHECK_FALSE(engine.reroll(npc, "people", {{"people", "a"}}, random));
        // On Any: picks the other people, its names and its looks.
        CHECK(engine.reroll(npc, "people", {}, random));
        CHECK(npc.picks.at("people") == "b");
        CHECK(npc.value("people") == "Beta");
        CHECK(npc.picks.at("style") == "sb");
        CHECK(npc.value("name").substr(0, 1) == "B");
        CHECK(npc.value("looks").rfind("Plain look", 0) == 0);
        // A locked dependent field does not change.
        npc.locked.insert("looks");
        const auto looks = npc.value("looks");
        CHECK(engine.reroll(npc, "people", {}, random));
        CHECK(npc.value("looks") == looks);
    }

    SUBCASE("rerolling one field leaves the others") {
        auto npc = engine.generate({}, random);
        const auto name = npc.value("name");
        const auto picks = npc.picks;
        CHECK(engine.reroll(npc, "looks", {}, random));
        CHECK(npc.value("name") == name);
        CHECK(npc.picks == picks);
    }

    SUBCASE("to a campaign entry") {
        auto npc = engine.generate({{"people", "a"}, {"detail", "long"}}, random);
        const auto entry = engine.to_entry(npc);
        CHECK(entry.type == model::campaign::EntryType::Npc);
        CHECK(entry.name == npc.value("name"));
        CHECK(entry.field("looks") == npc.value("looks"));
        CHECK(entry.notes == std::string("People") + i18n::tr(": ") + "Alpha\nExtra" + i18n::tr(": ") + "More");
        CHECK(entry.tags == std::vector<std::string>{"alpha"});
        CHECK(engine.summary(npc) == "Alpha");
    }

    SUBCASE("names") {
        const auto names = engine.names("sb", "any", 5, random);
        CHECK(names.size() == 5);
        for (const auto& name : names) {
            CHECK(name[0] == 'B');
        }
    }
}

TEST_CASE("npc state round trip") {
    model::npc::State state;
    state.settings = {{"people", "dwarf"}, {"tone", "grim"}};
    state.name_style = "deep";
    Npc npc;
    npc.picks = {{"people", "dwarf"}};
    npc.values = {{"name", "Dagna Coalbrow"}, {"role", "Miner"}};
    npc.locked = {"name"};
    npc.time = 1234;
    npc.saved_id = "npc-1";
    npc.saved_campaign = "Saga";
    state.history.add(npc);
    const auto back = model::npc::State::from_json(Json::parse(state.to_json().dump()));
    CHECK(back.settings == state.settings);
    CHECK(back.name_style == "deep");
    REQUIRE(back.history.size() == 1);
    const auto& again = back.history.at(0);
    CHECK(again.values == npc.values);
    CHECK(again.picks == npc.picks);
    CHECK(again.locked == npc.locked);
    CHECK(again.time == 1234);
    CHECK(again.saved_id == "npc-1");
    CHECK(again.saved_campaign == "Saga");
    CHECK(model::npc::State::from_json(Json::parse("[1, 2]")).history.empty());
}

TEST_CASE("built-in NPC generator") {
    const auto content = builtin_library();
    CHECK(content.issues().empty());
    Engine engine;
    engine.load(content);
    REQUIRE(engine.ready());
    for (const auto& issue : engine.issues()) {
        FAIL_CHECK(issue.to_string());
    }
    for (const auto& issue : engine.tables().issues()) {
        FAIL_CHECK(issue.to_string());
    }
    const auto& generator = engine.generator();
    CHECK(generator.option("people")->choices.size() >= 8);
    CHECK(generator.option("style")->choices.size() >= 10);
    CHECK(generator.option("role")->choices.size() >= 8);
    CHECK(engine.depends_on("looks").count("people") == 1);
    CHECK(engine.depends_on("looks").count("age") == 1);
    CHECK(engine.depends_on("name").count("gender") == 1);

    services::Random random(2026);
    // Every combination of people and tone, plus random ones, without a
    // missing table or an unexpanded brace.
    std::vector<Settings> settings_list;
    for (const auto& people : generator.option("people")->choices) {
        for (const auto& tone : generator.option("tone")->choices) {
            settings_list.push_back({{"people", people.id}, {"tone", tone.id}, {"detail", "full"}});
        }
    }
    for (const auto& style : generator.option("style")->choices) {
        for (const auto& gender : generator.option("gender")->choices) {
            settings_list.push_back({{"style", style.id}, {"gender", gender.id}});
        }
    }
    for (const auto& role : generator.option("role")->choices) {
        settings_list.push_back({{"role", role.id}, {"detail", "full"}});
    }
    std::size_t made = 0;
    for (const auto& settings : settings_list) {
        for (int i = 0; i < 6; ++i) {
            const auto npc = engine.generate(settings, random);
            for (const auto* field : engine.visible_fields(npc)) {
                const auto value = npc.value(field->key);
                CHECK_MESSAGE(!value.empty(), field->key);
                CHECK_MESSAGE(value.find("(no table") == std::string::npos, value);
                CHECK_MESSAGE(value.find('{') == std::string::npos, value);
                CHECK_MESSAGE(value.find('$') == std::string::npos, value);
            }
            ++made;
        }
    }
    CHECK(made > 100);

    // Dwarves get dwarvish names unless the options say otherwise.
    const auto dwarf = engine.generate({{"people", "dwarf"}}, random);
    CHECK(dwarf.picks.at("style") == "deep");
    const auto quick = engine.generate({{"detail", "quick"}}, random);
    CHECK(engine.visible_fields(quick).size() < engine.generator().fields.size());

    // Name generator on its own.
    for (const auto& style : generator.option("style")->choices) {
        const auto names = engine.names(style.id, "any", 8, random);
        CHECK_MESSAGE(names.size() >= 6, style.id);
    }

    if (std::getenv("ZEROGM_NPC_SAMPLES")) {
        for (int i = 0; i < 6; ++i) {
            const auto npc = engine.generate({{"detail", "full"}}, random);
            std::cout << engine.name(npc) << " - " << engine.summary(npc) << "\n" << engine.to_text(npc) << "\n\n";
        }
        for (const auto& style : generator.option("style")->choices) {
            std::cout << style.name << ": ";
            for (const auto& name : engine.names(style.id, "any", 8, random)) std::cout << name << ", ";
            std::cout << "\n";
        }
    }
}

TEST_CASE("saving a generated NPC to the campaign hub") {
    TempDir dir;
    services::DataStore store(dir.path());
    const auto content = builtin_library();
    Engine engine;
    engine.load(content);
    services::Random random(3);
    const auto npc = engine.generate({{"detail", "full"}}, random);
    const model::campaign::CampaignStore campaigns(store);
    std::string campaign_name;
    const auto id = campaigns.add_to_current(engine.to_entry(npc), 1000, random, &campaign_name);
    REQUIRE(id.has_value());
    const auto campaign = campaigns.open_current(2000, random);
    const auto* entry = campaign.find(*id);
    REQUIRE(entry != nullptr);
    CHECK(entry->name == engine.name(npc));
    CHECK(entry->field("role") == npc.value("role"));
    CHECK(entry->field("attitude") == npc.value("attitude"));
    CHECK(entry->field("secret") == npc.value("secret"));
    CHECK(entry->notes.find(std::string("Hook") + i18n::tr(": ")) != std::string::npos);
    CHECK(entry->tags.size() == 2);
}
