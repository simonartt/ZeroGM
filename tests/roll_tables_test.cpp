/*
 * SPDX-License-Identifier: MIT
 */

#include "content.h"
#include "i18n.h"
#include "random.h"
#include "npc.h"
#include "roll_tables.h"
#include "temp_dir.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <fstream>
#include <map>
#include <set>

using model::rolltable::History;
using model::rolltable::Library;
using model::rolltable::Result;
using model::rolltable::Table;
using services::ContentIssue;
using services::ContentLibrary;
using services::Json;

namespace {

ContentLibrary table_library() {
    ContentLibrary library;
    services::register_core_schemas(library);
    model::rolltable::register_schema(library);
    model::npc::register_schema(library);
    return library;
}

std::vector<ContentIssue> check(const std::string& text) {
    std::vector<ContentIssue> issues;
    table_library().validate(Json::parse(text), "t.json", issues);
    return issues;
}

bool mentions(const std::vector<ContentIssue>& issues, const std::string& needle) {
    for (const auto& issue : issues) {
        if (issue.to_string().find(needle) != std::string::npos) return true;
    }
    return false;
}

Table make_table(const std::string& json) {
    auto table = model::rolltable::table_from_json(Json::parse(json));
    REQUIRE(table.has_value());
    return *table;
}

const model::rolltable::Lookup kNoTables = [](const std::string&) -> const Table* { return nullptr; };

void write(const std::filesystem::path& path, const std::string& text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path);
    out << text;
}

} // namespace

TEST_CASE("valid weighted and dice tables pass the schema") {
    CHECK(check(R"({"id":"t.a","type":"roll_table","version":1,"name":"A",
        "entries":["one",{"text":"two {1d6}","weight":3},{"text":"","roll_again":2}]})").empty());
    CHECK(check(R"({"id":"t.b","type":"roll_table","version":1,"name":"B","dice":"2d6",
        "entries":[{"range":"2-6","text":"low"},{"range":7,"text":"seven"},{"range":[8,12],"text":"high"}]})")
              .empty());
}

TEST_CASE("schema reports clear problems") {
    const auto base = std::string(R"({"id":"t.a","type":"roll_table","version":1,"name":"A",)");
    CHECK(mentions(check(base + R"("entries":[]})"), "entries must be a non-empty list"));
    CHECK(mentions(check(base + R"("entries":["a {oops"]})"), i18n::tr("has a { without a matching }")));
    CHECK(mentions(check(base + R"("entries":["a {} b"]})"), i18n::tr("has an empty {}")));
    CHECK(mentions(check(base + R"("entries":["a {3q7} b"]})"), i18n::tr("} is not dice (")));
    CHECK(mentions(check(base + R"("entries":[{"text":"x","range":"1-2"}]})"), i18n::tr("only works when the table has \"dice\"")));
    CHECK(mentions(check(base + R"("entries":[{"text":"","roll_again":2}]})"), i18n::tr("needs at least one entry that is not roll_again")));
    CHECK(mentions(check(base + R"("entries":[{"text":"x","roll_again":9}]})"), std::string(i18n::tr("can be at most ")) + "5"));
    CHECK(mentions(check(base + R"("dice":"d6","entries":[{"range":"1-3","text":"a"},{"range":"5-6","text":"b"}]})"),
                   std::string(i18n::tr("no entry covers a roll of ")) + "4"));
    const std::string overlaps = std::string(i18n::tr("overlaps entries[")) + "0" + i18n::tr("] at ") + "4";
    CHECK(mentions(check(base + R"("dice":"d6","entries":[{"range":"1-4","text":"a"},{"range":"4-6","text":"b"}]})"),
                   overlaps));
    const std::string outside = std::string(i18n::tr("goes outside ")) + "1-6";
    CHECK(mentions(check(base + R"("dice":"d6","entries":[{"range":"1-7","text":"a"}]})"), outside));
    CHECK(mentions(check(base + R"("dice":"d6","entries":["plain"]})"), i18n::tr("needs a range because the table uses dice; write {\"range\": \"1-3\", \"text\": ...}")));
    CHECK(mentions(check(base + R"("dice":"d6!","entries":[{"range":"1-6","text":"a"}]})"), i18n::tr("only plain dice work for a table, like d20, 2d6 or d100")));
}

TEST_CASE("dice bounds") {
    CHECK(model::rolltable::dice_bounds("d20") == std::make_pair(1, 20));
    CHECK(model::rolltable::dice_bounds("2d6") == std::make_pair(2, 12));
    CHECK(model::rolltable::dice_bounds("d6+d8") == std::make_pair(2, 14));
    CHECK(model::rolltable::dice_bounds("4d6kh3") == std::make_pair(3, 18));
    CHECK(model::rolltable::dice_bounds("d6-1") == std::make_pair(0, 5));
    CHECK(model::rolltable::dice_bounds("d%") == std::make_pair(1, 100));
    CHECK_FALSE(model::rolltable::dice_bounds("banana").has_value());
}

TEST_CASE("weighted rolls follow the weights") {
    const auto table = make_table(R"({"id":"t","name":"T","entries":[{"text":"rare"},{"text":"common","weight":9}]})");
    services::Random random(42);
    std::map<std::string, int> seen;
    for (int i = 0; i < 2000; ++i) {
        ++seen[model::rolltable::roll(table, random, kNoTables).text];
    }
    CHECK(seen.size() == 2);
    CHECK(seen["common"] > seen["rare"] * 5);
}

TEST_CASE("dice tables use ranges and show the roll") {
    const auto table = make_table(R"({"id":"t","name":"T","dice":"d6",
        "entries":[{"range":"1-3","text":"low"},{"range":"4-6","text":"high"}]})");
    services::Random random(7);
    for (int i = 0; i < 200; ++i) {
        const auto result = model::rolltable::roll(table, random, kNoTables);
        REQUIRE(result.roll.rfind("d6", 0) == 0);
        std::string digits;
        for (auto it = result.roll.rbegin();
             it != result.roll.rend() && std::isdigit(static_cast<unsigned char>(*it)); ++it) {
            digits.insert(digits.begin(), *it);
        }
        const int value = std::stoi(digits);
        CHECK(result.text == (value <= 3 ? "low" : "high"));
    }
}

TEST_CASE("inline dice and choices are expanded") {
    services::Random random(3);
    std::set<std::string> choices;
    for (int i = 0; i < 300; ++i) {
        const auto text = model::rolltable::expand("{2d4} rats and {a crow|an owl}", random, kNoTables);
        const int n = std::stoi(text);
        CHECK(n >= 2);
        CHECK(n <= 8);
        choices.insert(text.substr(text.find("and ") + 4));
    }
    CHECK(choices == std::set<std::string>{"a crow", "an owl"});
    CHECK(model::rolltable::expand("no braces", random, kNoTables) == "no braces");
}

TEST_CASE("nested tables, missing tables and loops") {
    const auto inner = make_table(R"({"id":"t.inner","name":"Inner","entries":["rain"]})");
    const auto outer = make_table(R"({"id":"t.outer","name":"Outer","entries":["It is {@t.inner} and {@t.nope}."]})");
    const auto loop = make_table(R"({"id":"t.loop","name":"Loop","entries":["x{@t.loop}"]})");
    const model::rolltable::Lookup lookup = [&](const std::string& id) -> const Table* {
        if (id == "t.inner") return &inner;
        if (id == "t.loop") return &loop;
        return nullptr;
    };
    services::Random random(1);
    const std::string missing_outer =
        std::string("It is rain and ") + i18n::tr("(no table ") + "t.nope" + i18n::tr(")") + ".";
    CHECK(model::rolltable::roll(outer, random, lookup).text == missing_outer);
    const auto looped = model::rolltable::roll(loop, random, lookup).text;
    CHECK(looped == std::string(model::rolltable::kMaxDepth + 1, 'x') + "Loop");
}

TEST_CASE("roll again picks different entries, one per line") {
    const auto table = make_table(R"({"id":"t","name":"T","entries":[
        {"text":"Two at once:","roll_again":2,"weight":50},"a","b","c"]})");
    services::Random random(11);
    int combined = 0;
    for (int i = 0; i < 100; ++i) {
        const auto text = model::rolltable::roll(table, random, kNoTables).text;
        if (text.rfind("Two at once:", 0) != 0) {
            continue;
        }
        ++combined;
        const auto first = text.find("\n- ");
        const auto second = text.find("\n- ", first + 1);
        REQUIRE(first != std::string::npos);
        REQUIRE(second != std::string::npos);
        CHECK(text.substr(first + 3, 1) != text.substr(second + 3, 1));
        CHECK(text.find("Two at once", 5) == std::string::npos);
    }
    CHECK(combined > 50);
}

TEST_CASE("nested roll-again results read inline") {
    const auto inner = make_table(R"({"id":"t.inner","name":"Inner","entries":[{"text":"","roll_again":2},"a","b"]})");
    const auto outer = make_table(R"({"id":"t.outer","name":"Outer","entries":["[{@t.inner}]"]})");
    const model::rolltable::Lookup lookup = [&](const std::string& id) -> const Table* {
        return id == "t.inner" ? &inner : nullptr;
    };
    services::Random random(5);
    std::set<std::string> seen;
    for (int i = 0; i < 100; ++i) {
        seen.insert(model::rolltable::roll(outer, random, lookup).text);
    }
    CHECK(seen.count("[a]"));
    CHECK((seen.count("[a; b]") || seen.count("[b; a]")));
}

TEST_CASE("library lists categories, hides helpers and reports missing references") {
    TempDir dir;
    write(dir.path() / "a.json", R"({"id":"t.city","type":"roll_table","version":1,"name":"City",
        "category":"Encounters","entries":["A {@t.helper} {@t.gone}"]})");
    write(dir.path() / "b.json", R"({"id":"t.helper","type":"roll_table","version":1,"name":"Helper",
        "hidden":true,"entries":["cat"]})");
    write(dir.path() / "c.json", R"({"id":"t.mine","type":"roll_table","version":1,"name":"Mine",
        "category":"Zany","entries":["x"]})");
    write(dir.path() / "d.json", R"({"id":"t.w","type":"roll_table","version":1,"name":"Weather",
        "category":"Travel","entries":["x"]})");
    auto content = table_library();
    content.add_source(dir.path());
    content.load();
    REQUIRE(content.issues().empty());

    Library library;
    library.load(content);
    CHECK(library.size() == 4);
    CHECK(library.categories() == std::vector<std::string>{"Encounters", "Travel", "Zany"});
    CHECK(library.in_category("Encounters").size() == 1);
    REQUIRE(library.issues().size() == 1);
    CHECK(library.issues()[0].to_string().find("{@t.gone}") != std::string::npos);

    services::Random random(2);
    const auto result = library.roll("t.city", random);
    REQUIRE(result.has_value());
    const std::string missing_gone = std::string("A cat ") + i18n::tr("(no table ") + "t.gone" + i18n::tr(")");
    CHECK(result->text == missing_gone);
    CHECK(result->table_name == "City");
    CHECK_FALSE(library.roll("t.none", random).has_value());
}

TEST_CASE("history keeps the newest results and round-trips through JSON") {
    History history;
    for (int i = 0; i < 120; ++i) {
        Result result;
        result.table_id = "t";
        result.table_name = "T";
        result.text = std::to_string(i);
        result.roll = i % 2 ? "d6: 3" : "";
        result.time = i;
        history.add(result);
    }
    CHECK(history.size() == History::kMaxResults);
    CHECK(history.at(0).text == "119");
    const auto copy = History::from_json(history.to_json());
    REQUIRE(copy.size() == history.size());
    CHECK(copy.at(0).text == "119");
    CHECK(copy.at(0).roll == "d6: 3");
    CHECK(copy.at(1).roll.empty());
    CHECK(copy.at(5).time == 114);
    CHECK(History::from_json(Json::parse("[1,2]")).empty());
}

TEST_CASE("built-in tables link up and roll cleanly") {
    auto content = table_library();
    content.add_source(ZEROGM_SOURCE_DATA_DIR);
    content.load();
    for (const auto& issue : content.issues()) {
        FAIL_CHECK(issue.to_string());
    }
    Library library;
    library.load(content);
    for (const auto& issue : library.issues()) {
        FAIL_CHECK(issue.to_string());
    }
    // Categories come from the content files, which are localised: expect the
    // same names the app shows.
    const std::vector<std::string> expected = {
        i18n::tr("Encounters"), i18n::tr("Events"), i18n::tr("Travel"),   i18n::tr("Towns"),
        i18n::tr("Rumours"),    i18n::tr("Loot"),   i18n::tr("NPCs"),     i18n::tr("Names"),
        i18n::tr("Dungeons"),
    };
    CHECK(library.categories() == expected);
    CHECK(library.in_category(i18n::tr("Encounters")).size() == 10);

    services::Random random(99);
    std::size_t tables = 0;
    for (const auto& category : library.categories()) {
        for (const auto* table : library.in_category(category)) {
            ++tables;
            // Small tables are fine when they build results from other tables.
            const bool composed = std::any_of(table->entries.begin(), table->entries.end(), [](const auto& entry) {
                return !model::rolltable::references(entry.text).empty();
            });
            CHECK((table->entries.size() >= 5 || composed));
            for (int i = 0; i < 200; ++i) {
                const auto result = library.roll(table->id, random);
                REQUIRE(result.has_value());
                INFO(table->id << ": " << result->text);
                CHECK_FALSE(result->text.empty());
                CHECK(result->text.find('{') == std::string::npos);
                CHECK(result->text.find("(no table") == std::string::npos);
                for (const char ch : result->text) {
                    // Localised content is UTF-8: only reject control bytes.
                    const auto byte = static_cast<unsigned char>(ch);
                    CHECK((byte >= 32 || byte == '\n'));
                }
            }
        }
    }
    CHECK(tables >= 25);
}
