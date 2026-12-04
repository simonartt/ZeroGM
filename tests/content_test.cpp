#include "content.h"
#include "npc.h"
#include "roll_tables.h"
#include "temp_dir.h"

#include <doctest/doctest.h>

#include <fstream>

using services::ContentLibrary;
using services::Json;

namespace {

void write(const std::filesystem::path& path, const std::string& text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path);
    out << text;
}

bool has_issue(const ContentLibrary& library, const std::string& needle) {
    for (const auto& issue : library.issues()) {
        if (issue.to_string().find(needle) != std::string::npos) return true;
    }
    return false;
}

ContentLibrary core_library() {
    ContentLibrary library;
    services::register_core_schemas(library);
    return library;
}

} // namespace

TEST_CASE("built-in content files are all valid") {
    auto library = core_library();
    model::rolltable::register_schema(library);
    model::npc::register_schema(library);
    library.add_source(ZEROGM_SOURCE_DATA_DIR);
    CHECK(library.load() >= 2);
    for (const auto& issue : library.issues()) {
        FAIL_CHECK(issue.to_string());
    }
    const auto* themes = library.find("dungeon.themes");
    REQUIRE(themes != nullptr);
    CHECK(themes->type == "option_list");
    // The option names come from the content files, so only their presence is
    // checked: the built-in content is localised.
    CHECK(!services::option_names(*themes).empty());
    CHECK(library.of_type("option_list").size() >= 2);
}

TEST_CASE("user files override built-ins with the same id") {
    TempDir builtin;
    TempDir user;
    write(builtin.path() / "a.json",
          R"({"id":"x.list","type":"option_list","version":1,"label":"L","options":["one"]})");
    write(user.path() / "mine.json",
          R"({"id":"x.list","type":"option_list","version":1,"label":"L","options":["two"]})");

    auto library = core_library();
    library.add_source(builtin.path());
    library.add_source(user.path(), true);
    CHECK(library.load() == 1);
    CHECK(library.issues().empty());
    const auto* file = library.find("x.list");
    REQUIRE(file != nullptr);
    CHECK(file->user_override);
    CHECK(services::option_names(*file) == std::vector<std::string>{"two"});
}

TEST_CASE("bad files are skipped with clear messages") {
    TempDir dir;
    write(dir.path() / "broken.json", "{ \"id\": ");
    write(dir.path() / "notype.json", R"({"id":"a.b","version":1})");
    write(dir.path() / "unknown.json", R"({"id":"a.c","type":"spaceship","version":1})");
    write(dir.path() / "badid.json", R"({"id":"Bad Id","type":"option_list","version":1,"label":"L","options":["x"]})");
    write(dir.path() / "nested/badopt.json",
          R"({"id":"a.d","type":"option_list","version":1,"label":"L","options":["ok", {"description":"no name"}, 5]})");
    write(dir.path() / "good.json", R"({"id":"a.e","type":"option_list","version":1,"label":"L","options":["fine"]})");
    write(dir.path() / "ignored.txt", "not json at all");

    auto library = core_library();
    library.add_source(dir.path());
    CHECK(library.load() == 1);
    CHECK(library.find("a.e") != nullptr);

    CHECK(has_issue(library, "broken.json is not valid JSON at line"));
    CHECK(has_issue(library, "notype.json: type is missing"));
    CHECK(has_issue(library, "unknown.json: type \"spaceship\" is not a known content type"));
    CHECK(has_issue(library, "badid.json: id must be lower case"));
    CHECK(has_issue(library, "nested/badopt.json: options[1].name is missing (must be a non-empty string)"));
    CHECK(has_issue(library, "nested/badopt.json: options[2] must be a string or an object"));
}

TEST_CASE("duplicate ids in the same source are reported") {
    TempDir dir;
    write(dir.path() / "a.json", R"({"id":"dup","type":"option_list","version":1,"label":"L","options":["a"]})");
    write(dir.path() / "b.json", R"({"id":"dup","type":"option_list","version":1,"label":"L","options":["b"]})");
    auto library = core_library();
    library.add_source(dir.path());
    CHECK(library.load() == 1);
    CHECK(has_issue(library, "b.json: id \"dup\" is also used by a.json"));
}

TEST_CASE("missing source folders are ignored") {
    auto library = core_library();
    library.add_source("/definitely/not/here");
    CHECK(library.load() == 0);
    CHECK(library.issues().empty());
}

TEST_CASE("custom schemas can validate their own fields") {
    auto library = core_library();
    library.register_schema("counter", [](const Json& root, services::Validator& v) {
        v.require(root, "", "start", services::JsonKind::Integer);
        v.optional(root, "", "step", services::JsonKind::PositiveInteger);
    });
    std::vector<services::ContentIssue> issues;
    CHECK(library.validate(Json::parse(R"({"id":"c","type":"counter","version":1,"start":3})"), "c.json", issues));
    CHECK_FALSE(library.validate(Json::parse(R"({"id":"c","type":"counter","version":1,"start":3,"step":0})"),
                                 "c.json", issues));
    REQUIRE(issues.size() == 1);
    CHECK(issues[0].to_string() == "c.json: step must be a positive whole number");
}
