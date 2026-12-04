/*
 * SPDX-License-Identifier: MIT
 */

#include "dungeon.h"
#include "i18n.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <queue>
#include <set>

namespace model::dungeon {
namespace {

using services::ContentIssue;
using services::Json;

constexpr const char* kSeedAlphabet = "23456789ABCDEFGHJKLMNPQRSTUVWXYZ";

// Seed parts: separate random streams for each part of a dungeon.
constexpr std::uint64_t kPartOptions = 1;
constexpr std::uint64_t kPartLayout = 2;
constexpr std::uint64_t kPartWandering = 3;
constexpr std::uint64_t kPartRoom = 100;

std::uint64_t mix(std::uint64_t value) {
    // splitmix64 finaliser
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31);
}

services::Random stream(Seed seed, std::uint64_t part, std::uint64_t variant = 0) {
    return services::Random(mix(mix(mix(seed) ^ part) ^ (variant * 0x5851F42D4C957F2DULL)));
}

std::string trim(const std::string& text) {
    std::size_t start = 0;
    std::size_t end = text.size();
    while (start < end && std::isspace(static_cast<unsigned char>(text[start]))) ++start;
    while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return text.substr(start, end - start);
}

std::string capitalise(std::string text) {
    if (!text.empty()) {
        text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
    }
    return text;
}

std::string lower(std::string text) {
    for (auto& ch : text) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return text;
}

std::string upper(std::string text) {
    for (auto& ch : text) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    return text;
}

std::string sentence(std::string text) {
    text = capitalise(trim(text));
    if (!text.empty() && std::string(".!?\")").find(text.back()) == std::string::npos) {
        text += '.';
    }
    return text;
}

// Same rule the generator uses for choices without an id.
std::string choice_id(const Json& item) {
    if (item.is_object() && item.contains("id") && item["id"].is_string()) {
        return item["id"].get<std::string>();
    }
    const std::string name = item.is_string() ? item.get<std::string>() : item.value("name", std::string());
    std::string id;
    bool gap = false;
    for (const char ch : lower(name)) {
        if (std::isalnum(static_cast<unsigned char>(ch))) {
            if (gap && !id.empty()) id += '_';
            id += ch;
            gap = false;
        } else {
            gap = true;
        }
    }
    return id;
}

std::map<std::string, int> int_map(const Json& json) {
    std::map<std::string, int> map;
    if (json.is_object()) {
        for (const auto& [key, value] : json.items()) {
            if (value.is_number_integer()) map[key] = std::max(0, value.get<int>());
        }
    }
    return map;
}

std::pair<int, int> int_pair(const Json& json, std::pair<int, int> fallback) {
    if (json.is_array() && json.size() == 2 && json[0].is_number_integer() && json[1].is_number_integer()) {
        return {json[0].get<int>(), json[1].get<int>()};
    }
    return fallback;
}

// Picks a key from a weight map, or fallback when every weight is zero.
std::string weighted(const std::map<std::string, int>& weights, services::Random& random,
                     const std::string& fallback) {
    std::vector<std::string> keys;
    std::vector<int> values;
    for (const auto& [key, weight] : weights) {
        if (weight > 0) {
            keys.push_back(key);
            values.push_back(weight);
        }
    }
    if (keys.empty()) return fallback;
    return keys[random.weighted_index(values)];
}

void replace_all(std::string& text, const std::string& from, const std::string& to) {
    std::size_t at = 0;
    while ((at = text.find(from, at)) != std::string::npos) {
        text.replace(at, from.size(), to);
        at += to.size();
    }
}

const char* role_suffix(RoomRole role) {
    switch (role) {
        case RoomRole::Entrance: return "entrance";
        case RoomRole::Goal: return "goal";
        case RoomRole::Normal: break;
    }
    return "";
}

} // namespace

// ---------------------------------------------------------------------------
// Seeds, doors, threats

std::string seed_code(Seed seed) {
    seed &= kSeedMask;
    std::string code(6, '2');
    for (int i = 5; i >= 0; --i) {
        code[static_cast<std::size_t>(i)] = kSeedAlphabet[seed & 31U];
        seed >>= 5;
    }
    return code;
}

std::optional<Seed> parse_seed(const std::string& text) {
    std::string clean;
    for (const char ch : text) {
        if (ch == ' ' || ch == '-' || ch == '_') continue;
        clean += static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    }
    if (clean.empty()) {
        return std::nullopt;
    }
    if (clean.size() == 6) {
        Seed seed = 0;
        bool ok = true;
        for (const char ch : clean) {
            const char* at = std::strchr(kSeedAlphabet, ch);
            if (!at || ch == '\0') {
                ok = false;
                break;
            }
            seed = (seed << 5) | static_cast<Seed>(at - kSeedAlphabet);
        }
        if (ok) return seed & kSeedMask;
    }
    // Any other text: FNV-1a hash of the cleaned text.
    std::uint64_t hash = 1469598103934665603ULL;
    for (const char ch : clean) {
        hash ^= static_cast<unsigned char>(ch);
        hash *= 1099511628211ULL;
    }
    return static_cast<Seed>(mix(hash) & kSeedMask);
}

const char* door_id(DoorKind kind) {
    switch (kind) {
        case DoorKind::Open: return "open";
        case DoorKind::Door: return "door";
        case DoorKind::Locked: return "locked";
        case DoorKind::Secret: return "secret";
        case DoorKind::Trapped: return "trapped";
    }
    return "open";
}

std::optional<DoorKind> parse_door(const std::string& id) {
    for (const auto kind : {DoorKind::Open, DoorKind::Door, DoorKind::Locked, DoorKind::Secret, DoorKind::Trapped}) {
        if (id == door_id(kind)) return kind;
    }
    return std::nullopt;
}

const std::vector<std::string>& threat_ids() {
    static const std::vector<std::string> ids = {"trivial", "easy", "fair", "tough", "deadly"};
    return ids;
}

std::string threat_name(const std::string& id) {
    if (id == "fair") return i18n::tr("Fair fight");
    return i18n::tr(capitalise(id));
}

// ---------------------------------------------------------------------------
// Rooms and dungeons

const Section* Room::section(const std::string& key) const {
    for (const auto& section : sections) {
        if (section.key == key) return &section;
    }
    return nullptr;
}

std::string Dungeon::value(const std::string& key) const {
    const auto it = values.find(key);
    return it == values.end() ? std::string() : it->second;
}

std::string Dungeon::pick(const std::string& key) const {
    const auto it = picks.find(key);
    return it == picks.end() ? std::string() : it->second;
}

int Dungeon::goal() const {
    for (std::size_t i = 0; i < rooms.size(); ++i) {
        if (rooms[i].role == RoomRole::Goal) return static_cast<int>(i);
    }
    return -1;
}

std::size_t Dungeon::visited_count() const {
    return static_cast<std::size_t>(std::count_if(rooms.begin(), rooms.end(), [](const Room& r) { return r.visited; }));
}

std::vector<const Link*> Dungeon::exits(int room) const {
    std::vector<const Link*> list;
    for (const auto& link : links) {
        if (link.a == room || link.b == room) list.push_back(&link);
    }
    // North, east, south, west order.
    auto order = [this, room](const Link* link) {
        const auto& from = rooms[static_cast<std::size_t>(room)];
        const auto& to = rooms[static_cast<std::size_t>(link->other(room))];
        if (to.gy < from.gy) return 0;
        if (to.gx > from.gx) return 1;
        if (to.gy > from.gy) return 2;
        return 3;
    };
    std::stable_sort(list.begin(), list.end(), [&](const Link* l, const Link* r) { return order(l) < order(r); });
    return list;
}

int Dungeon::step(int room, int dx, int dy) const {
    if (room < 0 || room >= static_cast<int>(rooms.size())) return -1;
    const auto& from = rooms[static_cast<std::size_t>(room)];
    for (const auto* link : exits(room)) {
        const auto& to = rooms[static_cast<std::size_t>(link->other(room))];
        if (to.gx - from.gx == dx && to.gy - from.gy == dy) return link->other(room);
    }
    // Nearest room in that direction: distance along it, plus twice the
    // sideways distance so rooms straight ahead win.
    int best = -1;
    int best_score = 0;
    for (std::size_t i = 0; i < rooms.size(); ++i) {
        const int ax = rooms[i].gx - from.gx;
        const int ay = rooms[i].gy - from.gy;
        const int along = ax * dx + ay * dy;
        if (along <= 0) continue;
        const int side = std::abs(ax * dy) + std::abs(ay * dx);
        if (side > along * 2) continue;
        const int score = along + side * 2;
        if (best < 0 || score < best_score) {
            best = static_cast<int>(i);
            best_score = score;
        }
    }
    return best;
}

std::vector<Point> Dungeon::corridor(const Link& link) const {
    const auto& p = rooms[static_cast<std::size_t>(link.a)];
    const auto& q = rooms[static_cast<std::size_t>(link.b)];
    if (p.gy == q.gy) {
        const auto& l = p.gx < q.gx ? p : q;
        const auto& r = p.gx < q.gx ? q : p;
        const int x0 = l.x + l.w;
        const int x1 = r.x;
        const int top = std::max(l.y, r.y) + 1;
        const int bottom = std::min(l.y + l.h, r.y + r.h) - 1;
        if (top <= bottom) {
            const int y = (top + bottom) / 2;
            return {{x0, y}, {x1, y}};
        }
        const int ly = l.y + l.h / 2;
        const int ry = r.y + r.h / 2;
        const int mx = (x0 + x1) / 2;
        return {{x0, ly}, {mx, ly}, {mx, ry}, {x1, ry}};
    }
    const auto& t = p.gy < q.gy ? p : q;
    const auto& b = p.gy < q.gy ? q : p;
    const int y0 = t.y + t.h;
    const int y1 = b.y;
    const int left = std::max(t.x, b.x) + 1;
    const int right = std::min(t.x + t.w, b.x + b.w) - 1;
    if (left <= right) {
        const int x = (left + right) / 2;
        return {{x, y0}, {x, y1}};
    }
    const int tx = t.x + t.w / 2;
    const int bx = b.x + b.w / 2;
    const int my = (y0 + y1) / 2;
    return {{tx, y0}, {tx, my}, {bx, my}, {bx, y1}};
}

std::string Dungeon::direction(int from, int to) const {
    const auto& a = rooms[static_cast<std::size_t>(from)];
    const auto& b = rooms[static_cast<std::size_t>(to)];
    if (b.gy < a.gy) return "north";
    if (b.gy > a.gy) return "south";
    if (b.gx > a.gx) return "east";
    return "west";
}

Json Dungeon::to_json() const {
    Json json = Json::object();
    json["seed"] = seed;
    json["picks"] = picks;
    json["values"] = values;
    json["grid"] = Json::array({grid_w, grid_h});
    json["round"] = round;
    Json rooms_json = Json::array();
    for (const auto& room : rooms) {
        Json r = Json::object();
        r["cell"] = Json::array({room.gx, room.gy});
        r["rect"] = Json::array({room.x, room.y, room.w, room.h});
        if (room.role != RoomRole::Normal) r["role"] = role_suffix(room.role);
        r["name"] = room.name;
        r["description"] = room.description;
        Json sections = Json::array();
        for (const auto& section : room.sections) {
            Json s = {{"key", section.key}, {"label", section.label}, {"text", section.text}};
            if (!section.note.empty()) s["note"] = section.note;
            sections.push_back(std::move(s));
        }
        r["sections"] = std::move(sections);
        if (room.variant) r["variant"] = room.variant;
        if (room.visited) r["visited"] = true;
        rooms_json.push_back(std::move(r));
    }
    json["rooms"] = std::move(rooms_json);
    Json links_json = Json::array();
    for (const auto& link : links) {
        links_json.push_back({{"a", link.a}, {"b", link.b}, {"door", door_id(link.door)}, {"text", link.text}});
    }
    json["links"] = std::move(links_json);
    json["wandering"] = wandering;
    json["time"] = time;
    if (!saved_id.empty()) {
        json["saved_id"] = saved_id;
        json["saved_campaign"] = saved_campaign;
    }
    return json;
}

std::optional<Dungeon> Dungeon::from_json(const Json& json) {
    if (!json.is_object() || !json.contains("rooms") || !json["rooms"].is_array() || json["rooms"].empty()) {
        return std::nullopt;
    }
    Dungeon d;
    try {
        d.seed = json.value("seed", 0U) & kSeedMask;
        if (json.contains("picks") && json["picks"].is_object()) {
            for (const auto& [k, v] : json["picks"].items()) {
                if (v.is_string()) d.picks[k] = v.get<std::string>();
            }
        }
        if (json.contains("values") && json["values"].is_object()) {
            for (const auto& [k, v] : json["values"].items()) {
                if (v.is_string()) d.values[k] = v.get<std::string>();
            }
        }
        const auto grid = int_pair(json.value("grid", Json()), {0, 0});
        d.grid_w = grid.first;
        d.grid_h = grid.second;
        d.round = json.value("round", false);
        for (const auto& r : json["rooms"]) {
            if (!r.is_object()) return std::nullopt;
            Room room;
            const auto cell = int_pair(r.value("cell", Json()), {0, 0});
            room.gx = cell.first;
            room.gy = cell.second;
            const auto& rect = r.value("rect", Json());
            if (!rect.is_array() || rect.size() != 4) return std::nullopt;
            room.x = rect[0].get<int>();
            room.y = rect[1].get<int>();
            room.w = rect[2].get<int>();
            room.h = rect[3].get<int>();
            const auto role = r.value("role", std::string());
            room.role = role == "entrance" ? RoomRole::Entrance : role == "goal" ? RoomRole::Goal : RoomRole::Normal;
            room.name = r.value("name", std::string(i18n::tr("Room")));
            room.description = r.value("description", std::string());
            if (r.contains("sections") && r["sections"].is_array()) {
                for (const auto& s : r["sections"]) {
                    if (!s.is_object()) continue;
                    room.sections.push_back({s.value("key", std::string()), s.value("label", std::string()),
                                             s.value("text", std::string()), s.value("note", std::string())});
                }
            }
            room.variant = r.value("variant", 0);
            room.visited = r.value("visited", false);
            d.rooms.push_back(std::move(room));
        }
        const int count = static_cast<int>(d.rooms.size());
        if (json.contains("links") && json["links"].is_array()) {
            for (const auto& l : json["links"]) {
                Link link;
                link.a = l.value("a", -1);
                link.b = l.value("b", -1);
                if (link.a < 0 || link.b < 0 || link.a >= count || link.b >= count || link.a == link.b) continue;
                link.door = parse_door(l.value("door", std::string())).value_or(DoorKind::Open);
                link.text = l.value("text", std::string());
                d.links.push_back(std::move(link));
            }
        }
        if (json.contains("wandering") && json["wandering"].is_array()) {
            for (const auto& w : json["wandering"]) {
                if (w.is_string()) d.wandering.push_back(w.get<std::string>());
            }
        }
        d.time = json.value("time", static_cast<std::int64_t>(0));
        d.saved_id = json.value("saved_id", std::string());
        d.saved_campaign = json.value("saved_campaign", std::string());
    } catch (const std::exception&) {
        return std::nullopt;
    }
    return d;
}

// ---------------------------------------------------------------------------
// Engine

void Engine::load(const services::ContentLibrary& content) {
    issues_.clear();
    sizes_.clear();
    difficulties_.clear();
    layouts_.clear();
    round_themes_.clear();
    overview_.load(content, kGeneratorId);
    npcs_.load(content, npc::kGeneratorId);
    if (!overview_.ready()) {
        return;
    }
    for (const auto& option : overview_.generator().options) {
        const auto* file = content.find(option.list);
        if (!file) continue;
        for (const auto& item : file->data["options"]) {
            if (!item.is_object()) continue;
            const auto id = choice_id(item);
            if (option.key == "size") {
                SizeParams p;
                const auto rooms = int_pair(item.value("rooms", Json()), {p.rooms_min, p.rooms_max});
                const auto grid = int_pair(item.value("grid", Json()), {p.grid_w, p.grid_h});
                p.grid_w = std::clamp(grid.first, 2, 14);
                p.grid_h = std::clamp(grid.second, 2, 10);
                const int cells = p.grid_w * p.grid_h;
                p.rooms_min = std::clamp(std::min(rooms.first, rooms.second), 2, cells);
                p.rooms_max = std::clamp(std::max(rooms.first, rooms.second), p.rooms_min, cells);
                sizes_[id] = p;
            } else if (option.key == "difficulty") {
                DifficultyParams p;
                p.stock = int_map(item.value("stock", Json()));
                p.threat = int_map(item.value("threat", Json()));
                p.doors = int_map(item.value("doors", Json()));
                difficulties_[id] = p;
            } else if (option.key == "layout") {
                LayoutParams p;
                p.grow = item.value("grow", p.grow);
                p.loops = std::clamp(item.value("loops", p.loops), 0, 100);
                layouts_[id] = p;
            } else if (option.key == "theme") {
                round_themes_[id] = item.value("shape", std::string()) == "round";
            }
        }
    }
    for (const auto* id : {"dungeon.room.theme.any", "dungeon.feature.theme.any", "dungeon.creature.theme.any",
                           "dungeon.boss.theme.any", "dungeon.hazard.theme.any", "dungeon.trap.theme.any",
                           "dungeon.door.open"}) {
        if (!overview_.tables().find(id)) {
            issues_.push_back({kGeneratorId, "", std::string(i18n::tr("missing table ")) + id});
        }
    }
}

std::vector<ContentIssue> Engine::issues() const {
    auto all = overview_.issues();
    all.insert(all.end(), issues_.begin(), issues_.end());
    return all;
}

SizeParams Engine::size_params(const std::string& id) const {
    const auto it = sizes_.find(id);
    return it == sizes_.end() ? SizeParams{} : it->second;
}

DifficultyParams Engine::difficulty_params(const std::string& id) const {
    const auto it = difficulties_.find(id);
    if (it != difficulties_.end()) return it->second;
    DifficultyParams p;
    p.stock = {{"encounter", 35}, {"hazard", 15}, {"trap", 15}, {"treasure", 30}, {"clue", 25}, {"npc", 8}};
    p.threat = {{"easy", 4}, {"fair", 4}, {"tough", 1}};
    p.doors = {{"open", 4}, {"door", 5}, {"locked", 2}, {"secret", 1}, {"trapped", 1}};
    return p;
}

LayoutParams Engine::layout_params(const std::string& id) const {
    const auto it = layouts_.find(id);
    return it == layouts_.end() ? LayoutParams{} : it->second;
}

std::string Engine::roll(const std::string& table_id, const rolltable::Vars& vars, services::Random& random) const {
    const auto lookup = overview_.tables().lookup(vars);
    const auto* table = lookup(table_id);
    if (!table) {
        return i18n::tr("(no table ") + rolltable::substitute(table_id, vars) + i18n::tr(")");
    }
    auto text = rolltable::roll(*table, random, lookup).text;
    // Roll-again results come as lines; keep them on one line.
    replace_all(text, "\n- ", "; ");
    if (text.rfind("- ", 0) == 0) text = text.substr(2);
    replace_all(text, "\n", " ");
    return trim(text);
}

DoorKind Engine::roll_door(const Dungeon& dungeon, services::Random& random) const {
    const auto params = difficulty_params(dungeon.pick("difficulty"));
    return parse_door(weighted(params.doors, random, "door")).value_or(DoorKind::Door);
}

Dungeon Engine::generate(const Settings& settings, Seed seed) const {
    Dungeon dungeon;
    dungeon.seed = seed & kSeedMask;
    if (!ready()) {
        return dungeon;
    }
    auto options_random = stream(dungeon.seed, kPartOptions);
    const auto overview = overview_.generate(settings, options_random);
    dungeon.picks = overview.picks;
    dungeon.values = overview.values;
    for (auto& [key, value] : dungeon.values) {
        value = trim(value);
    }
    // "Sevens's Garden" reads better as "Sevens' Garden".
    replace_all(dungeon.values["name"], "s's ", "s' ");
    const auto round = round_themes_.find(dungeon.pick("theme"));
    dungeon.round = round != round_themes_.end() && round->second;

    auto layout_random = stream(dungeon.seed, kPartLayout);
    build_layout(dungeon, layout_random);

    for (std::size_t i = 0; i < dungeon.rooms.size(); ++i) {
        stock_room(dungeon, static_cast<int>(i));
    }
    auto wander_random = stream(dungeon.seed, kPartWandering);
    for (int i = 0; i < 6; ++i) {
        dungeon.wandering.push_back(sentence(roll("dungeon.wandering", dungeon.picks, wander_random)));
    }
    return dungeon;
}

void Engine::build_layout(Dungeon& dungeon, services::Random& random) const {
    const auto size = size_params(dungeon.pick("size"));
    const auto layout = layout_params(dungeon.pick("layout"));
    dungeon.grid_w = size.grid_w;
    dungeon.grid_h = size.grid_h;
    const int target = random.range(size.rooms_min, size.rooms_max);

    struct Cell {
        int x;
        int y;
    };
    std::vector<Cell> cells;
    std::vector<int> grid(static_cast<std::size_t>(size.grid_w * size.grid_h), -1);
    std::vector<std::pair<int, int>> edges;
    auto at = [&](int x, int y) -> int& { return grid[static_cast<std::size_t>(y * size.grid_w + x)]; };
    auto add = [&](int x, int y) {
        at(x, y) = static_cast<int>(cells.size());
        cells.push_back({x, y});
    };
    const int dirs[4][2] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};
    auto free_dirs = [&](int index) {
        std::vector<int> list;
        for (int d = 0; d < 4; ++d) {
            const int nx = cells[static_cast<std::size_t>(index)].x + dirs[d][0];
            const int ny = cells[static_cast<std::size_t>(index)].y + dirs[d][1];
            if (nx >= 0 && ny >= 0 && nx < size.grid_w && ny < size.grid_h && at(nx, ny) < 0) list.push_back(d);
        }
        return list;
    };

    // The entrance is on the bottom row, away from the corners when possible.
    const int ex = size.grid_w > 2 ? random.range(1, size.grid_w - 2) : 0;
    add(ex, size.grid_h - 1);

    int attempts = 0;
    while (static_cast<int>(cells.size()) < target && attempts++ < 2000) {
        int parent = 0;
        const int last = static_cast<int>(cells.size()) - 1;
        if (layout.grow == "newest") {
            parent = random.chance(0.85) ? last : static_cast<int>(random.index(cells.size()));
        } else if (layout.grow == "hub" && cells.size() > 1) {
            parent = random.chance(0.6) ? 1 : static_cast<int>(random.index(cells.size()));
        } else {
            parent = static_cast<int>(random.index(cells.size()));
        }
        auto options = free_dirs(parent);
        if (options.empty()) {
            // Fall back to any room that still has space next to it.
            std::vector<int> open;
            for (int i = 0; i < static_cast<int>(cells.size()); ++i) {
                if (!free_dirs(i).empty()) open.push_back(i);
            }
            if (open.empty()) break;
            parent = random.pick(open);
            options = free_dirs(parent);
        }
        // The screen is wide: east and west are picked more often than north
        // and south, so maps spread out sideways.
        std::vector<int> weights;
        for (const int option : options) weights.push_back(option == 1 || option == 3 ? 5 : 2);
        int d = options[random.weighted_index(weights)];
        // Winding paths and hubs sometimes head away from the entrance (up).
        if (layout.grow != "random" && std::find(options.begin(), options.end(), 0) != options.end() &&
            random.chance(0.35)) {
            d = 0;
        }
        const int nx = cells[static_cast<std::size_t>(parent)].x + dirs[d][0];
        const int ny = cells[static_cast<std::size_t>(parent)].y + dirs[d][1];
        add(nx, ny);
        edges.emplace_back(parent, static_cast<int>(cells.size()) - 1);
    }

    // Extra connections between neighbours make loops.
    auto linked = [&](int a, int b) {
        return std::any_of(edges.begin(), edges.end(), [&](const auto& e) {
            return (e.first == a && e.second == b) || (e.first == b && e.second == a);
        });
    };
    if (layout.loops > 0) {
        for (int i = 0; i < static_cast<int>(cells.size()); ++i) {
            for (int d = 1; d <= 2; ++d) {   // east and south, so each pair is seen once
                const int nx = cells[static_cast<std::size_t>(i)].x + dirs[d][0];
                const int ny = cells[static_cast<std::size_t>(i)].y + dirs[d][1];
                if (nx >= size.grid_w || ny >= size.grid_h) continue;
                const int j = at(nx, ny);
                if (j >= 0 && !linked(i, j) && random.range(1, 100) <= layout.loops) {
                    edges.emplace_back(i, j);
                }
            }
        }
    }

    // Number the rooms in the order a party would reach them (breadth first
    // from the entrance), and pick the farthest room as the goal.
    const int count = static_cast<int>(cells.size());
    std::vector<std::vector<int>> adjacent(static_cast<std::size_t>(count));
    for (const auto& [a, b] : edges) {
        adjacent[static_cast<std::size_t>(a)].push_back(b);
        adjacent[static_cast<std::size_t>(b)].push_back(a);
    }
    for (auto& list : adjacent) {
        std::sort(list.begin(), list.end(), [&](int l, int r) {
            const auto& cl = cells[static_cast<std::size_t>(l)];
            const auto& cr = cells[static_cast<std::size_t>(r)];
            return cl.y != cr.y ? cl.y > cr.y : cl.x < cr.x;
        });
    }
    std::vector<int> order;
    std::vector<int> distance(static_cast<std::size_t>(count), -1);
    std::queue<int> queue;
    queue.push(0);
    distance[0] = 0;
    while (!queue.empty()) {
        const int at_room = queue.front();
        queue.pop();
        order.push_back(at_room);
        for (const int next : adjacent[static_cast<std::size_t>(at_room)]) {
            if (distance[static_cast<std::size_t>(next)] < 0) {
                distance[static_cast<std::size_t>(next)] = distance[static_cast<std::size_t>(at_room)] + 1;
                queue.push(next);
            }
        }
    }
    std::vector<int> number(static_cast<std::size_t>(count), 0);
    for (int i = 0; i < count; ++i) number[static_cast<std::size_t>(order[static_cast<std::size_t>(i)])] = i;

    int goal = order.back();
    for (const int i : order) {
        if (distance[static_cast<std::size_t>(i)] >= distance[static_cast<std::size_t>(goal)]) goal = i;
    }

    dungeon.rooms.clear();
    for (const int old : order) {
        const auto& cell = cells[static_cast<std::size_t>(old)];
        Room room;
        room.gx = cell.x;
        room.gy = cell.y;
        room.role = old == 0 ? RoomRole::Entrance : old == goal && count > 1 ? RoomRole::Goal : RoomRole::Normal;
        const bool big = room.role != RoomRole::Normal;
        room.w = big ? random.range(6, 8) : random.range(4, 8);
        room.h = big ? random.range(5, 7) : random.range(4, 7);
        room.x = cell.x * kCell + random.range(1, kCell - 1 - room.w);
        room.y = cell.y * kCell + random.range(1, kCell - 1 - room.h);
        dungeon.rooms.push_back(std::move(room));
    }
    dungeon.links.clear();
    for (const auto& [a, b] : edges) {
        Link link;
        link.a = std::min(number[static_cast<std::size_t>(a)], number[static_cast<std::size_t>(b)]);
        link.b = std::max(number[static_cast<std::size_t>(a)], number[static_cast<std::size_t>(b)]);
        link.door = roll_door(dungeon, random);
        // The way into the entrance hall and the goal's own doors are never secret:
        // a party must be able to find the goal.
        if (link.door == DoorKind::Secret && (link.a == 0 || dungeon.rooms[static_cast<std::size_t>(link.b)].role == RoomRole::Goal)) {
            link.door = DoorKind::Locked;
        }
        link.text = roll(std::string("dungeon.door.") + door_id(link.door), dungeon.picks, random);
        dungeon.links.push_back(std::move(link));
    }
    std::sort(dungeon.links.begin(), dungeon.links.end(),
              [](const Link& l, const Link& r) { return l.a != r.a ? l.a < r.a : l.b < r.b; });
}

void Engine::stock_room(Dungeon& dungeon, int index) const {
    auto& room = dungeon.rooms[static_cast<std::size_t>(index)];
    auto random = stream(dungeon.seed, kPartRoom + static_cast<std::uint64_t>(index),
                         static_cast<std::uint64_t>(room.variant));
    const auto& vars = dungeon.picks;
    const auto params = difficulty_params(dungeon.pick("difficulty"));
    room.sections.clear();

    // Rooms and features already used elsewhere in the dungeon are rolled
    // again a few times, so a dungeon does not repeat itself.
    std::set<std::string> used_names;
    std::set<std::string> used_features;
    for (std::size_t i = 0; i < dungeon.rooms.size(); ++i) {
        if (static_cast<int>(i) == index) continue;
        used_names.insert(dungeon.rooms[i].name);
        if (const auto* f = dungeon.rooms[i].section("feature")) used_features.insert(f->text);
    }
    auto fresh = [&](const std::string& table_id, const std::set<std::string>& used, bool by_name) {
        std::string text;
        for (int tries = 0; tries < 6; ++tries) {
            text = roll(table_id, vars, random);
            const auto key = by_name ? capitalise(trim(text.substr(0, text.find(':')))) : sentence(text);
            if (!used.count(key)) break;
        }
        return text;
    };
    const auto type = fresh("dungeon.room.theme.$theme", used_names, true);
    const auto colon = type.find(':');
    if (colon != std::string::npos && colon < 40) {
        room.name = capitalise(trim(type.substr(0, colon)));
        room.description = sentence(type.substr(colon + 1));
    } else {
        room.name = i18n::tr("Room");
        room.description = sentence(type);
    }

    auto add = [&room](const std::string& key, const std::string& label, const std::string& text,
                       const std::string& note = {}) { room.sections.push_back({key, label, text, note}); };
    auto chance = [&](const std::string& key, int scale_percent = 100) {
        const auto it = params.stock.find(key);
        const int pct = it == params.stock.end() ? 0 : it->second * scale_percent / 100;
        return random.range(1, 100) <= pct;
    };
    auto threat = [&](int bump) {
        const auto& ids = threat_ids();
        auto id = weighted(params.threat, random, "fair");
        auto it = std::find(ids.begin(), ids.end(), id);
        int at = it == ids.end() ? 2 : static_cast<int>(it - ids.begin());
        at = std::clamp(at + bump, 0, static_cast<int>(ids.size()) - 1);
        return ids[static_cast<std::size_t>(at)];
    };
    const std::string difficulty = dungeon.pick("difficulty").empty() ? "moderate" : dungeon.pick("difficulty");
    auto treasure = [&]() {
        rolltable::Vars with = vars;
        with["difficulty"] = difficulty;
        return sentence(roll("dungeon.treasure.$difficulty", with, random));
    };

    add("feature", i18n::tr("Feature"), sentence(fresh("dungeon.feature.theme.$theme", used_features, false)));

    if (room.role == RoomRole::Entrance) {
        add("way_in", i18n::tr("Way in"), sentence(roll("dungeon.entrance.theme.$theme", vars, random)));
    }

    if (room.role == RoomRole::Goal) {
        add("goal", i18n::tr("Goal"), sentence(dungeon.value("goal")));
        const auto level = threat(1);
        const auto boss = roll("dungeon.boss.theme.$theme", vars, random);
        const auto activity = roll("dungeon.activity", vars, random);
        add("encounter", i18n::tr("Guardian"), sentence(boss + i18n::tr(", ") + activity) + i18n::tr("\nThreat: ") + threat_name(level) + ".",
            level);
        add("treasure", i18n::tr("Hoard"), treasure() + "\n" + treasure());
        if (chance("trap", 60)) {
            rolltable::Vars with = vars;
            with["difficulty"] = difficulty;
            add("trap", i18n::tr("Trap"),
                sentence(roll("dungeon.trap.theme.$theme", vars, random)) + i18n::tr("\nTell: ") +
                    sentence(roll("dungeon.trap.tell", vars, random)) +
                    i18n::tr("\nHarm: ") + sentence(roll("dungeon.harm.$difficulty", with, random)));
        }
        return;
    }

    const bool entrance = room.role == RoomRole::Entrance;
    if (chance("encounter", entrance ? 50 : 100)) {
        const auto level = threat(0);
        const auto who = roll("dungeon.creature.theme.$theme", vars, random);
        const auto activity = roll("dungeon.activity", vars, random);
        add("encounter", i18n::tr("Encounter"), sentence(who + i18n::tr(", ") + activity) + i18n::tr("\nThreat: ") + threat_name(level) + ".",
            level);
    }
    if (chance("hazard")) {
        add("hazard", i18n::tr("Hazard"), sentence(roll("dungeon.hazard.theme.$theme", vars, random)));
    }
    if (!entrance && chance("trap")) {
        rolltable::Vars with = vars;
        with["difficulty"] = difficulty;
        add("trap", i18n::tr("Trap"),
            sentence(roll("dungeon.trap.theme.$theme", vars, random)) + i18n::tr("\nTell: ") +
                sentence(roll("dungeon.trap.tell", vars, random)) +
                i18n::tr("\nHarm: ") + sentence(roll("dungeon.harm.$difficulty", with, random)));
    }
    if (!entrance && chance("treasure")) {
        add("treasure", i18n::tr("Treasure"), treasure());
    }
    if (chance("clue")) {
        auto text = roll("dungeon.clue", vars, random);
        const int goal = dungeon.goal();
        replace_all(text, "#GOAL", std::to_string(goal >= 0 ? goal + 1 : static_cast<int>(dungeon.rooms.size())));
        if (text.find("#ROOM") != std::string::npos) {
            std::vector<int> others;
            for (int i = 0; i < static_cast<int>(dungeon.rooms.size()); ++i) {
                if (i != index) others.push_back(i + 1);
            }
            replace_all(text, "#ROOM", std::to_string(others.empty() ? index + 1 : random.pick(others)));
        }
        add("clue", i18n::tr("Clue"), sentence(text));
    }
    if (npcs_.ready() && !room.has("encounter") && chance("npc")) {
        const auto situation = sentence(roll("dungeon.npc.situation", vars, random));
        const auto person = npcs_.generate({}, random);
        std::string text = situation + "\n" + npcs_.name(person);
        const auto summary = npcs_.summary(person);
        if (!summary.empty()) text += i18n::tr(" (") + summary + i18n::tr(")");
        const auto role = npcs_.display(person, "role");
        if (!role.empty()) text += i18n::tr(", ") + lower(role.substr(0, 1)) + role.substr(1);
        text += ".";
        const auto attitude = npcs_.display(person, "attitude");
        if (!attitude.empty()) text += "\n" + sentence(attitude);
        const auto wants = npcs_.display(person, "wants");
        if (!wants.empty()) text += i18n::tr("\nWants: ") + lower(wants.substr(0, 1)) + sentence(wants).substr(1);
        add("npc", i18n::tr("Person"), text, npcs_.name(person));
    }
}

void Engine::reroll_room(Dungeon& dungeon, int room) const {
    if (!ready() || room < 0 || room >= static_cast<int>(dungeon.rooms.size())) return;
    dungeon.rooms[static_cast<std::size_t>(room)].variant += 1;
    stock_room(dungeon, room);
}

std::size_t Engine::roll_wandering(const Dungeon& dungeon, services::Random& random) const {
    if (dungeon.wandering.empty()) return 0;
    return static_cast<std::size_t>(random.roll(static_cast<int>(dungeon.wandering.size())) - 1);
}

std::string Engine::choice_name(const std::string& option_key, const std::string& id) const {
    if (!ready()) return id;
    const auto* option = generator().option(option_key);
    const auto* choice = option ? option->find(id) : nullptr;
    return choice ? choice->name : id;
}

std::string Engine::name(const Dungeon& dungeon) const {
    const auto name = dungeon.value("name");
    return name.empty() ? std::string(i18n::tr("Unnamed dungeon")) : name;
}

std::string Engine::summary(const Dungeon& dungeon) const {
    std::string text = choice_name("theme", dungeon.pick("theme"));
    for (const auto* key : {"size", "difficulty"}) {
        const auto pick = dungeon.pick(key);
        if (!pick.empty()) text += i18n::tr(", ") + lower(choice_name(key, pick));
    }
    return text;
}

std::string Engine::room_title(const Dungeon& dungeon, int room) const {
    if (room < 0 || room >= static_cast<int>(dungeon.rooms.size())) return {};
    return std::to_string(room + 1) + "  " + dungeon.rooms[static_cast<std::size_t>(room)].name;
}

std::string Engine::room_summary(const Dungeon& dungeon, int room) const {
    if (room < 0 || room >= static_cast<int>(dungeon.rooms.size())) return {};
    const auto& r = dungeon.rooms[static_cast<std::size_t>(room)];
    std::string text;
    for (const auto& section : r.sections) {
        if (section.key == "feature" || section.key == "way_in" || section.key == "goal") continue;
        std::string part = lower(section.label);
        if (section.key == "encounter" && !section.note.empty()) {
            part += i18n::tr(" (") + i18n::tr(capitalise(section.note)) + i18n::tr(")");
        }
        text += (text.empty() ? "" : i18n::tr(", ")) + part;
    }
    if (text.empty()) text = i18n::tr("quiet");
    return capitalise(text);
}

std::string Engine::room_text(const Dungeon& dungeon, int room) const {
    if (room < 0 || room >= static_cast<int>(dungeon.rooms.size())) return {};
    const auto& r = dungeon.rooms[static_cast<std::size_t>(room)];
    std::string text = r.description;
    std::string exits;
    for (const auto* link : dungeon.exits(room)) {
        const int other = link->other(room);
        exits += "\n" + capitalise(dungeon.direction(room, other)) + i18n::tr(": ") + link->text + i18n::tr(" to ") +
                 std::to_string(other + 1);
        if (dungeon.rooms[static_cast<std::size_t>(other)].role == RoomRole::Goal) exits += i18n::tr(" (goal)");
    }
    if (r.role == RoomRole::Entrance) {
        exits += i18n::tr("\nOut: the way back to the surface");
    }
    text += i18n::tr("\n\nEXITS") + exits;
    for (const auto& section : r.sections) {
        text += "\n\n" + upper(section.label.empty() ? section.key : section.label) + "\n" + section.text;
    }
    return text;
}

std::string Engine::overview_text(const Dungeon& dungeon) const {
    std::string text = summary(dungeon) + i18n::tr(", ") + lower(choice_name("layout", dungeon.pick("layout"))) + ". " +
                       std::to_string(dungeon.rooms.size()) + i18n::tr(" rooms. Seed ") + seed_code(dungeon.seed) + ".";
    if (ready()) {
        for (const auto& field : generator().fields) {
            if (field.shows_option() || field.hub == "name") continue;
            const auto value = dungeon.value(field.key);
            if (value.empty()) continue;
            text += "\n\n" + upper(field.label) + "\n" + sentence(value);
            if (const int goal = dungeon.goal(); field.key == "goal" && goal >= 0) {
                text += i18n::tr(" In room ") + std::to_string(goal + 1) + i18n::tr(", the ") +
                        lower(dungeon.rooms[static_cast<std::size_t>(goal)].name) + ".";
            }
        }
    }
    if (!dungeon.wandering.empty()) {
        text += i18n::tr("\n\nWANDERING (d") + std::to_string(dungeon.wandering.size()) + i18n::tr(")");
        for (std::size_t i = 0; i < dungeon.wandering.size(); ++i) {
            text += "\n" + std::to_string(i + 1) + ". " + sentence(dungeon.wandering[i]);
        }
    }
    return text;
}

std::string Engine::to_text(const Dungeon& dungeon) const {
    std::string text = overview_text(dungeon);
    text += i18n::tr("\n\nROOMS");
    for (std::size_t i = 0; i < dungeon.rooms.size(); ++i) {
        const auto& room = dungeon.rooms[i];
        std::string title = std::to_string(i + 1) + ". " + room.name;
        if (room.role != RoomRole::Normal) title += i18n::tr(" (") + std::string(role_suffix(room.role)) + i18n::tr(")");
        if (room.visited) title += i18n::tr(" [visited]");
        text += "\n\n" + title + "\n" + room.description;
        std::string exits;
        for (const auto* link : dungeon.exits(static_cast<int>(i))) {
            const int other = link->other(static_cast<int>(i));
            exits += (exits.empty() ? "" : "; ") + dungeon.direction(static_cast<int>(i), other) + i18n::tr(" to ") +
                     std::to_string(other + 1) + i18n::tr(" (") + link->text + i18n::tr(")");
        }
        if (!exits.empty()) text += i18n::tr("\nExits: ") + exits + ".";
        for (const auto& section : room.sections) {
            std::string body = section.text;
            replace_all(body, "\n", " ");
            text += "\n" + section.label + i18n::tr(": ") + body;
        }
    }
    return text;
}

campaign::Entry Engine::to_entry(const Dungeon& dungeon) const {
    campaign::Entry entry;
    entry.type = campaign::EntryType::Dungeon;
    entry.name = name(dungeon);
    entry.set_field("theme", choice_name("theme", dungeon.pick("theme")));
    entry.set_field("difficulty", choice_name("difficulty", dungeon.pick("difficulty")));
    const auto visited = dungeon.visited_count();
    entry.set_field("status", visited == 0 ? std::string(i18n::tr("Unexplored"))
                                           : std::to_string(visited) + i18n::tr(" of ") + std::to_string(dungeon.rooms.size()) +
                                                 i18n::tr(" rooms visited"));
    entry.set_field("seed", seed_code(dungeon.seed) + i18n::tr(" (") + choice_name("size", dungeon.pick("size")) + i18n::tr(", ") +
                                choice_name("layout", dungeon.pick("layout")) + i18n::tr(")"));
    std::string tags = "dungeon";
    if (const auto theme = dungeon.pick("theme"); !theme.empty()) {
        tags += i18n::tr(", ") + campaign::slugify(theme);  // the id, so the tag survives translation
    }
    entry.tags = campaign::parse_tags(tags);
    entry.notes = to_text(dungeon);
    return entry;
}

// ---------------------------------------------------------------------------
// History and state

void History::add(Dungeon dungeon) {
    dungeons_.push_front(std::move(dungeon));
    while (dungeons_.size() > kMaxDungeons) dungeons_.pop_back();
}

void History::erase(std::size_t index) {
    if (index < dungeons_.size()) dungeons_.erase(dungeons_.begin() + static_cast<std::ptrdiff_t>(index));
}

Json History::to_json() const {
    Json list = Json::array();
    for (const auto& dungeon : dungeons_) list.push_back(dungeon.to_json());
    return list;
}

History History::from_json(const Json& json) {
    History history;
    if (json.is_array()) {
        for (const auto& item : json) {
            if (auto dungeon = Dungeon::from_json(item)) {
                history.dungeons_.push_back(std::move(*dungeon));
                if (history.dungeons_.size() >= kMaxDungeons) break;
            }
        }
    }
    return history;
}

Json State::to_json() const {
    Json json = Json::object();
    json["version"] = 1;
    json["settings"] = settings;
    json["dungeons"] = history.to_json();
    return json;
}

State State::from_json(const Json& json) {
    State state;
    if (!json.is_object()) return state;
    if (json.contains("settings") && json["settings"].is_object()) {
        for (const auto& [key, value] : json["settings"].items()) {
            if (value.is_string()) state.settings[key] = value.get<std::string>();
        }
    }
    if (json.contains("dungeons")) {
        state.history = History::from_json(json["dungeons"]);
    }
    return state;
}

} // namespace model::dungeon
