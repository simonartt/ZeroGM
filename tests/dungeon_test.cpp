/*
 * SPDX-License-Identifier: MIT
 */

#include "campaign.h"
#include "i18n.h"
#include "content.h"
#include "dungeon.h"
#include "npc.h"
#include "random.h"
#include "roll_tables.h"

#include <doctest/doctest.h>

#include <queue>
#include <set>

using model::dungeon::Dungeon;
using model::dungeon::Engine;
using model::dungeon::RoomRole;
using model::dungeon::Settings;
using services::ContentLibrary;

namespace {

const ContentLibrary& builtin_library() {
    static const ContentLibrary library = [] {
        ContentLibrary lib;
        services::register_core_schemas(lib);
        model::rolltable::register_schema(lib);
        model::npc::register_schema(lib);
        lib.add_source(ZEROGM_SOURCE_DATA_DIR);
        lib.load();
        return lib;
    }();
    return library;
}

const Engine& builtin_engine() {
    static const Engine engine = [] {
        Engine e;
        e.load(builtin_library());
        return e;
    }();
    return engine;
}

void check_text(const std::string& where, const std::string& text) {
    INFO(where << ": " << text);
    CHECK(text.find("(no table") == std::string::npos);
    CHECK(text.find('{') == std::string::npos);
    CHECK(text.find('}') == std::string::npos);
    CHECK(text.find('$') == std::string::npos);
    CHECK(text.find('#') == std::string::npos);
}

bool connected(const Dungeon& d) {
    std::vector<bool> seen(d.rooms.size(), false);
    std::queue<int> queue;
    queue.push(0);
    seen[0] = true;
    std::size_t count = 1;
    while (!queue.empty()) {
        const int at = queue.front();
        queue.pop();
        for (const auto* link : d.exits(at)) {
            const int next = link->other(at);
            if (!seen[static_cast<std::size_t>(next)]) {
                seen[static_cast<std::size_t>(next)] = true;
                ++count;
                queue.push(next);
            }
        }
    }
    return count == d.rooms.size();
}

} // namespace

TEST_CASE("dungeon seeds: codes round trip and any text works") {
    for (const model::dungeon::Seed seed : {0U, 1U, 12345U, model::dungeon::kSeedMask}) {
        const auto code = model::dungeon::seed_code(seed);
        CHECK(code.size() == 6);
        CHECK(model::dungeon::parse_seed(code) == seed);
    }
    const auto code = model::dungeon::seed_code(987654);
    std::string messy = code.substr(0, 3) + " - " + code.substr(3);
    for (auto& ch : messy) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    CHECK(model::dungeon::parse_seed(messy) == 987654U);
    CHECK(model::dungeon::parse_seed("goblin party") == model::dungeon::parse_seed("Goblin Party"));
    CHECK(model::dungeon::parse_seed("goblin party") != model::dungeon::parse_seed("goblin parti"));
    CHECK_FALSE(model::dungeon::parse_seed("  - ").has_value());
}

TEST_CASE("dungeon generator loads the built-in content without problems") {
    const auto& engine = builtin_engine();
    REQUIRE(engine.ready());
    for (const auto& issue : engine.issues()) {
        FAIL_CHECK(issue.to_string());
    }
    for (const auto& issue : engine.tables().issues()) {
        FAIL_CHECK(issue.to_string());
    }
    CHECK(engine.generator().option("theme")->choices.size() >= 10);
    CHECK(engine.size_params("sprawling").rooms_max > engine.size_params("small").rooms_max);
    CHECK(engine.layout_params("winding").grow == "newest");
    CHECK(engine.difficulty_params("deadly").stock.at("encounter") >
          engine.difficulty_params("easy").stock.at("encounter"));
}

TEST_CASE("the same seed and options build the same dungeon") {
    const auto& engine = builtin_engine();
    REQUIRE(engine.ready());
    const Settings settings{{"theme", "crypt"}, {"size", "medium"}};
    const auto a = engine.generate(settings, 4242);
    const auto b = engine.generate(settings, 4242);
    const auto c = engine.generate(settings, 4243);
    CHECK(a.to_json() == b.to_json());
    CHECK(a.to_json() != c.to_json());
    CHECK(a.pick("theme") == "crypt");
    CHECK(a.pick("size") == "medium");
    // Options on Any are picked from the seed too.
    CHECK_FALSE(a.pick("difficulty").empty());
    CHECK(engine.generate({}, 99).picks == engine.generate({}, 99).picks);
}

TEST_CASE("every built-in theme, size, difficulty and layout builds a sound dungeon") {
    const auto& engine = builtin_engine();
    REQUIRE(engine.ready());
    const auto& gen = engine.generator();
    model::dungeon::Seed seed = 1;
    for (const auto& theme : gen.option("theme")->choices) {
        for (const auto& size : gen.option("size")->choices) {
            for (const auto& difficulty : gen.option("difficulty")->choices) {
                for (const auto& layout : gen.option("layout")->choices) {
                    const Settings settings{{"theme", theme.id}, {"size", size.id},
                                            {"difficulty", difficulty.id}, {"layout", layout.id}};
                    const auto d = engine.generate(settings, seed++);
                    INFO(theme.id << " " << size.id << " " << difficulty.id << " " << layout.id);
                    const auto params = engine.size_params(size.id);
                    REQUIRE(d.rooms.size() >= 2);
                    CHECK(static_cast<int>(d.rooms.size()) >= params.rooms_min);
                    CHECK(static_cast<int>(d.rooms.size()) <= params.rooms_max);
                    CHECK(d.rooms[0].role == RoomRole::Entrance);
                    CHECK(d.goal() > 0);
                    CHECK(connected(d));
                    CHECK(d.wandering.size() == 6);
                    std::set<std::pair<int, int>> cells;
                    for (std::size_t i = 0; i < d.rooms.size(); ++i) {
                        const auto& r = d.rooms[i];
                        CHECK(cells.insert({r.gx, r.gy}).second);
                        CHECK(r.gx >= 0);
                        CHECK(r.gy >= 0);
                        CHECK(r.gx < d.grid_w);
                        CHECK(r.gy < d.grid_h);
                        CHECK(r.x > r.gx * model::dungeon::kCell);
                        CHECK(r.x + r.w < (r.gx + 1) * model::dungeon::kCell);
                        CHECK(r.y > r.gy * model::dungeon::kCell);
                        CHECK(r.y + r.h < (r.gy + 1) * model::dungeon::kCell);
                        CHECK_FALSE(r.name.empty());
                        CHECK(r.has("feature"));
                        check_text("room", engine.room_text(d, static_cast<int>(i)));
                    }
                    CHECK(d.rooms[static_cast<std::size_t>(d.goal())].has("goal"));
                    CHECK(d.rooms[static_cast<std::size_t>(d.goal())].has("encounter"));
                    for (const auto& link : d.links) {
                        const auto& a = d.rooms[static_cast<std::size_t>(link.a)];
                        const auto& b = d.rooms[static_cast<std::size_t>(link.b)];
                        CHECK(std::abs(a.gx - b.gx) + std::abs(a.gy - b.gy) == 1);
                        CHECK_FALSE(link.text.empty());
                        CHECK(d.corridor(link).size() >= 2);
                    }
                    check_text("overview", engine.overview_text(d));
                    if (layout.id == "winding") {
                        CHECK(d.links.size() == d.rooms.size() - 1);
                    }
                }
            }
        }
    }
}

TEST_CASE("rerolling a room leaves the rest of the dungeon alone") {
    const auto& engine = builtin_engine();
    REQUIRE(engine.ready());
    auto d = engine.generate({{"size", "large"}}, 777);
    const auto before = d;
    bool changed = false;
    for (int tries = 0; tries < 5 && !changed; ++tries) {
        engine.reroll_room(d, 3);
        changed = d.rooms[3].description != before.rooms[3].description ||
                  d.rooms[3].sections.size() != before.rooms[3].sections.size();
    }
    CHECK(changed);
    CHECK(d.rooms[3].variant >= 1);
    for (std::size_t i = 0; i < d.rooms.size(); ++i) {
        if (i == 3) continue;
        CHECK(d.rooms[i].description == before.rooms[i].description);
    }
    CHECK(d.rooms[3].x == before.rooms[3].x);
    CHECK(d.links.size() == before.links.size());
}

TEST_CASE("dungeons round trip through JSON and history keeps the newest") {
    const auto& engine = builtin_engine();
    REQUIRE(engine.ready());
    auto d = engine.generate({}, 31337);
    d.rooms[1].visited = true;
    d.saved_id = "dungeon-1";
    d.saved_campaign = "Test";
    const auto back = Dungeon::from_json(d.to_json());
    REQUIRE(back.has_value());
    CHECK(back->to_json() == d.to_json());

    model::dungeon::State state;
    state.settings["theme"] = "mine";
    for (model::dungeon::Seed s = 0; s < model::dungeon::History::kMaxDungeons + 3; ++s) {
        state.history.add(engine.generate(state.settings, s));
    }
    CHECK(state.history.size() == model::dungeon::History::kMaxDungeons);
    const auto loaded = model::dungeon::State::from_json(state.to_json());
    CHECK(loaded.settings.at("theme") == "mine");
    CHECK(loaded.history.size() == model::dungeon::History::kMaxDungeons);
    CHECK(loaded.history.at(0).seed == model::dungeon::History::kMaxDungeons + 2);
    CHECK_FALSE(Dungeon::from_json(services::Json::object()).has_value());
}

TEST_CASE("walking the map follows links first, then the nearest room") {
    const auto& engine = builtin_engine();
    REQUIRE(engine.ready());
    const auto d = engine.generate({{"size", "large"}, {"layout", "looping"}}, 2024);
    for (int i = 0; i < static_cast<int>(d.rooms.size()); ++i) {
        for (const auto* link : d.exits(i)) {
            const int other = link->other(i);
            const int dx = d.rooms[static_cast<std::size_t>(other)].gx - d.rooms[static_cast<std::size_t>(i)].gx;
            const int dy = d.rooms[static_cast<std::size_t>(other)].gy - d.rooms[static_cast<std::size_t>(i)].gy;
            CHECK(d.step(i, dx, dy) == other);
        }
    }
    // From the entrance (bottom row), down leads nowhere.
    CHECK(d.step(0, 0, 1) == -1);
}

TEST_CASE("a dungeon becomes a campaign hub entry") {
    const auto& engine = builtin_engine();
    REQUIRE(engine.ready());
    auto d = engine.generate({{"theme", "ruined_keep"}, {"difficulty", "tough"}}, 555);
    d.rooms[0].visited = true;
    const auto entry = engine.to_entry(d);
    CHECK(entry.type == model::campaign::EntryType::Dungeon);
    CHECK(entry.name == engine.name(d));
    CHECK(!entry.field("theme").empty());
    CHECK(entry.field("difficulty") == i18n::tr("Tough"));
    CHECK(entry.field("seed").rfind(model::dungeon::seed_code(555), 0) == 0);
    CHECK(entry.field("status").find(std::string("1") + i18n::tr(" of ")) != std::string::npos);
    CHECK(!entry.tags.empty());  // tags come from the option ids, not the labels
    CHECK(entry.notes.find(i18n::tr("\n\nROOMS")) != std::string::npos);
    CHECK(entry.notes.find(i18n::tr("\n\nWANDERING (d")) != std::string::npos);

    model::campaign::Campaign campaign;
    services::Random random(1);
    auto& stored = campaign.insert(entry, 1000, random);
    CHECK(stored.type == model::campaign::EntryType::Dungeon);
    CHECK(campaign.count(model::campaign::EntryType::Dungeon) == 1);
}
