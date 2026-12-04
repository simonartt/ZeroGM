/*
 * SPDX-License-Identifier: MIT
 */

#include "campaign.h"
#include "i18n.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <set>
#include <sstream>

namespace model::campaign {
namespace {

using services::Json;
namespace fs = std::filesystem;

std::string lower(std::string text) {
    for (auto& ch : text) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return text;
}

std::string trim(const std::string& text) {
    const auto begin = text.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) {
        return "";
    }
    const auto end = text.find_last_not_of(" \t\r\n");
    return text.substr(begin, end - begin + 1);
}

bool iequals(const std::string& a, const std::string& b) {
    return lower(a) == lower(b);
}

bool starts_with(const std::string& text, const std::string& prefix) {
    return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
}

std::string hex(int value, int digits) {
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%0*x", digits, value);
    return buffer;
}

std::tm local_time(Millis ms) {
    const std::time_t seconds = static_cast<std::time_t>(ms / 1000);
    std::tm local{};
    localtime_r(&seconds, &local);
    return local;
}

// "2026-12-01 19:02" -> wall clock ms in local time, or nullopt.
std::optional<Millis> parse_stamp(const std::string& text) {
    int year = 0, month = 0, day = 0, hour = 0, minute = 0;
    if (std::sscanf(text.c_str(), "%4d-%2d-%2d %2d:%2d", &year, &month, &day, &hour, &minute) != 5) {
        return std::nullopt;
    }
    std::tm tm{};
    tm.tm_year = year - 1900;
    tm.tm_mon = month - 1;
    tm.tm_mday = day;
    tm.tm_hour = hour;
    tm.tm_min = minute;
    tm.tm_isdst = -1;
    const std::time_t seconds = std::mktime(&tm);
    if (seconds == static_cast<std::time_t>(-1)) {
        return std::nullopt;
    }
    return static_cast<Millis>(seconds) * 1000;
}

std::string one_line(std::string text) {
    for (auto& ch : text) {
        if (ch == '\n' || ch == '\r' || ch == '\t') {
            ch = ' ';
        }
    }
    return text;
}

// Text around position `at` in `text`, on one line.
std::string snippet_at(const std::string& text, std::size_t at, std::size_t length) {
    constexpr std::size_t kBefore = 18;
    constexpr std::size_t kAfter = 44;
    std::size_t begin = at > kBefore ? at - kBefore : 0;
    // Do not start in the middle of a UTF-8 character.
    while (begin > 0 && (static_cast<unsigned char>(text[begin]) & 0xC0U) == 0x80U) {
        --begin;
    }
    std::size_t end = std::min(text.size(), at + length + kAfter);
    while (end < text.size() && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80U) {
        ++end;
    }
    std::string result = one_line(text.substr(begin, end - begin));
    if (begin > 0) {
        result = "..." + result;
    }
    if (end < text.size()) {
        result += "...";
    }
    return result;
}

const std::vector<FieldDef> kCharacterFields = {
    {"player", "Player", FieldKind::Text, EntryType::Character, "Who plays them"},
    {"concept", "Concept", FieldKind::Text, EntryType::Character, "e.g. exiled knight, sly healer"},
    {"goal", "Goal", FieldKind::Text, EntryType::Character, "What they are after"},
    {"home", "Home", FieldKind::Link, EntryType::Location, "Where they come from"},
    {"faction", "Faction", FieldKind::Link, EntryType::Faction, "Group they belong to"},
    {"status", "Status", FieldKind::Text, EntryType::Character, "e.g. active, retired, dead"},
};

const std::vector<FieldDef> kNpcFields = {
    {"role", "Role", FieldKind::Text, EntryType::Npc, "e.g. innkeeper, smuggler, priest"},
    {"location", "Location", FieldKind::Link, EntryType::Location, "Where they can be found"},
    {"faction", "Faction", FieldKind::Link, EntryType::Faction, "Group they belong to"},
    {"attitude", "Attitude", FieldKind::Text, EntryType::Npc, "e.g. friendly, wary, hostile"},
    {"looks", "Looks", FieldKind::Text, EntryType::Npc, "What stands out at a glance"},
    {"voice", "Voice", FieldKind::Text, EntryType::Npc, "How they talk, a mannerism"},
    {"wants", "Wants", FieldKind::Text, EntryType::Npc, "Their motivation"},
    {"secret", "Secret", FieldKind::Text, EntryType::Npc, "What they hide"},
    {"status", "Status", FieldKind::Text, EntryType::Npc, "e.g. alive, missing, dead"},
};

const std::vector<FieldDef> kLocationFields = {
    {"kind", "Kind", FieldKind::Text, EntryType::Location, "e.g. city, village, ruin, region"},
    {"part_of", "Part of", FieldKind::Link, EntryType::Location, "The larger place it is in"},
    {"ruler", "Ruled by", FieldKind::Link, EntryType::Npc, "Who is in charge"},
    {"features", "Features", FieldKind::Text, EntryType::Location, "What travellers notice"},
    {"trouble", "Trouble", FieldKind::Text, EntryType::Location, "What is wrong here"},
};

const std::vector<FieldDef> kFactionFields = {
    {"goal", "Goal", FieldKind::Text, EntryType::Faction, "What they want"},
    {"leader", "Leader", FieldKind::Link, EntryType::Npc, "Who leads them"},
    {"base", "Base", FieldKind::Link, EntryType::Location, "Where they meet"},
    {"resources", "Resources", FieldKind::Text, EntryType::Faction, "Money, people, magic, secrets"},
    {"attitude", "Attitude", FieldKind::Text, EntryType::Faction, "Towards the party"},
};

const std::vector<FieldDef> kDungeonFields = {
    {"location", "Location", FieldKind::Link, EntryType::Location, "Where it is"},
    {"theme", "Theme", FieldKind::Text, EntryType::Dungeon, "e.g. crypt, cave, ruined keep"},
    {"difficulty", "Difficulty", FieldKind::Text, EntryType::Dungeon, "e.g. easy, tough, deadly"},
    {"status", "Status", FieldKind::Text, EntryType::Dungeon, "e.g. unexplored, half cleared"},
    {"seed", "Seed", FieldKind::Text, EntryType::Dungeon, "Generator seed, to rebuild it"},
};

const std::vector<FieldDef> kSessionFields = {
    {"number", "Number", FieldKind::Text, EntryType::Session, "Session number"},
    {"date", "Date", FieldKind::Text, EntryType::Session, "When you played"},
    {"game_date", "Game date", FieldKind::Text, EntryType::Session, "Date in the game world"},
    {"location", "Location", FieldKind::Link, EntryType::Location, "Where the party was"},
};

// Labels of special Markdown lines.
constexpr const char* kTagsLabel = "Tags";
constexpr const char* kRelatedLabel = "Related";
constexpr const char* kIdComment = "<!-- id: ";
constexpr const char* kCampaignComment = "<!-- zerogm campaign: ";
constexpr const char* kLogHeading = "#### Log";

std::string escape_note_line(const std::string& line) {
    if (!line.empty() && (line[0] == '#' || line[0] == '\\')) {
        return "\\" + line;
    }
    return line;
}

std::string unescape_note_line(const std::string& line) {
    if (line.size() >= 2 && line[0] == '\\' && (line[1] == '#' || line[1] == '\\')) {
        return line.substr(1);
    }
    return line;
}

// "[[Name]]" -> "Name" when the whole value is one link.
std::optional<std::string> single_link(const std::string& value) {
    const auto text = trim(value);
    if (starts_with(text, "[[") && text.size() > 4 && text.compare(text.size() - 2, 2, "]]") == 0) {
        const auto inner = text.substr(2, text.size() - 4);
        if (inner.find("]]") == std::string::npos) {
            return trim(inner);
        }
    }
    return std::nullopt;
}

} // namespace

// ---------------------------------------------------------------------------
// Types

const std::array<EntryType, kTypeCount>& all_types() {
    static const std::array<EntryType, kTypeCount> types = {
        EntryType::Character, EntryType::Npc,     EntryType::Location,
        EntryType::Faction,   EntryType::Dungeon, EntryType::Session,
    };
    return types;
}

const char* type_id(EntryType type) {
    switch (type) {
        case EntryType::Character: return "character";
        case EntryType::Npc: return "npc";
        case EntryType::Location: return "location";
        case EntryType::Faction: return "faction";
        case EntryType::Dungeon: return "dungeon";
        case EntryType::Session: return "session";
    }
    return "npc";
}

const char* type_name(EntryType type) {
    switch (type) {
        case EntryType::Character: return "Character";
        case EntryType::Npc: return "NPC";
        case EntryType::Location: return "Location";
        case EntryType::Faction: return "Faction";
        case EntryType::Dungeon: return "Dungeon";
        case EntryType::Session: return "Session";
    }
    return "NPC";
}

const char* type_plural(EntryType type) {
    switch (type) {
        case EntryType::Character: return "Characters";
        case EntryType::Npc: return "NPCs";
        case EntryType::Location: return "Locations";
        case EntryType::Faction: return "Factions";
        case EntryType::Dungeon: return "Dungeons";
        case EntryType::Session: return "Sessions";
    }
    return "NPCs";
}

std::optional<EntryType> parse_type(const std::string& text) {
    const auto wanted = lower(trim(text));
    for (const auto type : all_types()) {
        if (wanted == type_id(type) || wanted == lower(type_name(type)) || wanted == lower(type_plural(type))) {
            return type;
        }
    }
    return std::nullopt;
}

const std::vector<FieldDef>& fields_for(EntryType type) {
    switch (type) {
        case EntryType::Character: return kCharacterFields;
        case EntryType::Npc: return kNpcFields;
        case EntryType::Location: return kLocationFields;
        case EntryType::Faction: return kFactionFields;
        case EntryType::Dungeon: return kDungeonFields;
        case EntryType::Session: return kSessionFields;
    }
    return kNpcFields;
}

const FieldDef* find_field(EntryType type, const std::string& key) {
    for (const auto& field : fields_for(type)) {
        if (key == field.key) {
            return &field;
        }
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// Helpers

std::vector<std::string> parse_tags(const std::string& text) {
    std::vector<std::string> tags;
    std::string current;
    auto flush = [&]() {
        auto tag = trim(current);
        current.clear();
        while (!tag.empty() && tag[0] == '#') {
            tag.erase(0, 1);
        }
        tag = trim(tag);
        if (tag.empty()) {
            return;
        }
        for (const auto& existing : tags) {
            if (iequals(existing, tag)) {
                return;
            }
        }
        tags.push_back(tag);
    };
    for (const char ch : text) {
        if (ch == ',' || ch == ';' || ch == '\n') {
            flush();
        } else {
            current += ch;
        }
    }
    flush();
    return tags;
}

std::string join_tags(const std::vector<std::string>& tags) {
    std::string text;
    for (const auto& tag : tags) {
        if (!text.empty()) {
            text += ", ";
        }
        text += tag;
    }
    return text;
}

std::vector<std::string> mentions(const std::string& text) {
    std::vector<std::string> names;
    std::size_t at = 0;
    while ((at = text.find("[[", at)) != std::string::npos) {
        const auto close = text.find("]]", at + 2);
        if (close == std::string::npos) {
            break;
        }
        const auto name = trim(text.substr(at + 2, close - at - 2));
        if (!name.empty() && name.find('\n') == std::string::npos) {
            bool seen = false;
            for (const auto& existing : names) {
                seen = seen || iequals(existing, name);
            }
            if (!seen) {
                names.push_back(name);
            }
        }
        at = close + 2;
    }
    return names;
}

std::string format_date(Millis ms) {
    const auto local = local_time(ms);
    char buffer[16];
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%d", &local);
    return buffer;
}

std::string format_clock(Millis ms) {
    const auto local = local_time(ms);
    char buffer[16];
    std::strftime(buffer, sizeof(buffer), "%H:%M", &local);
    return buffer;
}

std::string slugify(const std::string& text) {
    std::string slug;
    bool dash = false;
    for (const char raw : text) {
        const auto ch = static_cast<unsigned char>(raw);
        if (std::isalnum(ch)) {
            if (dash && !slug.empty()) {
                slug += '-';
            }
            dash = false;
            slug += static_cast<char>(std::tolower(ch));
        } else if (ch >= 0x80) {
            // Keep UTF-8 text (Chinese names and tags) instead of dropping it.
            if (dash && !slug.empty()) {
                slug += '-';
            }
            dash = false;
            slug += raw;
        } else {
            dash = true;
        }
        if (slug.size() >= 40) {
            break;
        }
    }
    return slug;
}

// ---------------------------------------------------------------------------
// Entry

std::string Entry::field(const std::string& key) const {
    const auto it = fields.find(key);
    return it == fields.end() ? std::string() : it->second;
}

void Entry::set_field(const std::string& key, const std::string& value) {
    const auto text = trim(value);
    if (text.empty()) {
        fields.erase(key);
    } else {
        fields[key] = text;
    }
}

bool Entry::has_tag(const std::string& tag) const {
    for (const auto& existing : tags) {
        if (iequals(existing, tag)) {
            return true;
        }
    }
    return false;
}

int Entry::session_number() const {
    const auto text = field("number");
    int value = 0;
    for (const char ch : text) {
        if (ch < '0' || ch > '9') {
            break;
        }
        value = value * 10 + (ch - '0');
        if (value > 100000) {
            break;
        }
    }
    return value;
}

// ---------------------------------------------------------------------------
// Campaign

std::string Campaign::new_entry_id(EntryType type, services::Random& random) const {
    for (;;) {
        auto id = std::string(type_id(type)) + "-" + hex(random.range(0, 0xFFFFFF), 6);
        if (!find(id)) {
            return id;
        }
    }
}

Entry& Campaign::add(EntryType type, const std::string& entry_name, Millis now, services::Random& random) {
    Entry entry;
    entry.type = type;
    entry.name = trim(entry_name);
    return insert(std::move(entry), now, random);
}

Entry& Campaign::insert(Entry entry, Millis now, services::Random& random) {
    if (entry.id.empty() || find(entry.id)) {
        entry.id = new_entry_id(entry.type, random);
    }
    if (entry.name.empty()) {
        entry.name = std::string("New ") + type_name(entry.type);
    }
    if (entry.created == 0) {
        entry.created = now;
    }
    entry.updated = now;
    entries_.push_back(std::move(entry));
    return entries_.back();
}

Entry* Campaign::find(const std::string& entry_id) {
    for (auto& entry : entries_) {
        if (entry.id == entry_id) {
            return &entry;
        }
    }
    return nullptr;
}

const Entry* Campaign::find(const std::string& entry_id) const {
    for (const auto& entry : entries_) {
        if (entry.id == entry_id) {
            return &entry;
        }
    }
    return nullptr;
}

const Entry* Campaign::find_by_name(const std::string& entry_name, std::optional<EntryType> prefer) const {
    const auto wanted = lower(trim(entry_name));
    if (wanted.empty()) {
        return nullptr;
    }
    const Entry* any = nullptr;
    for (const auto& entry : entries_) {
        if (lower(entry.name) != wanted) {
            continue;
        }
        if (!prefer || entry.type == *prefer) {
            return &entry;
        }
        if (!any) {
            any = &entry;
        }
    }
    return any;
}

bool Campaign::remove(const std::string& entry_id) {
    const auto it = std::find_if(entries_.begin(), entries_.end(),
                                 [&](const Entry& entry) { return entry.id == entry_id; });
    if (it == entries_.end()) {
        return false;
    }
    const std::string removed_name = it->name;
    entries_.erase(it);
    for (auto& entry : entries_) {
        for (auto& [key, value] : entry.fields) {
            if (value == entry_id) {
                value = removed_name;
            }
        }
        entry.links.erase(std::remove(entry.links.begin(), entry.links.end(), entry_id), entry.links.end());
    }
    if (active_session == entry_id) {
        active_session.clear();
    }
    return true;
}

std::size_t Campaign::count(EntryType type) const {
    return static_cast<std::size_t>(
        std::count_if(entries_.begin(), entries_.end(), [&](const Entry& entry) { return entry.type == type; }));
}

std::vector<const Entry*> Campaign::of_type(EntryType type) const {
    std::vector<const Entry*> result;
    for (const auto& entry : entries_) {
        if (entry.type == type) {
            result.push_back(&entry);
        }
    }
    if (type == EntryType::Session) {
        std::stable_sort(result.begin(), result.end(), [](const Entry* a, const Entry* b) {
            if (a->session_number() != b->session_number()) {
                return a->session_number() > b->session_number();
            }
            return a->created > b->created;
        });
    } else {
        std::stable_sort(result.begin(), result.end(),
                         [](const Entry* a, const Entry* b) { return lower(a->name) < lower(b->name); });
    }
    return result;
}

std::string Campaign::field_display(const Entry& entry, const FieldDef& field) const {
    const auto value = entry.field(field.key);
    if (field.kind == FieldKind::Link) {
        if (const auto* linked = find(value)) {
            return linked->name;
        }
    }
    return value;
}

std::string Campaign::field_display(const Entry& entry, const std::string& key) const {
    if (const auto* field = find_field(entry.type, key)) {
        return field_display(entry, *field);
    }
    return entry.field(key);
}

std::vector<LinkRef> Campaign::links_of(const std::string& entry_id) const {
    std::vector<LinkRef> result;
    const auto* self = find(entry_id);
    if (!self) {
        return result;
    }
    std::set<std::string> listed;   // "<in/out>:<id>" so each entry shows once per direction
    auto push = [&](const Entry* other, const std::string& label, bool incoming, const std::string& field) {
        if (!other || other == self) {
            return;
        }
        const auto key = std::string(incoming ? "in:" : "out:") + other->id;
        if (!listed.insert(key).second) {
            return;
        }
        result.push_back({other, label, incoming, field});
    };

    // Outgoing
    for (const auto& field : fields_for(self->type)) {
        if (field.kind == FieldKind::Link) {
            push(find(self->field(field.key)), field.label, false, field.key);
        }
    }
    for (const auto& id : self->links) {
        push(find(id), "Related", false, "");
    }
    for (const auto& name : mentions(self->notes)) {
        push(find_by_name(name), "Mentioned", false, "");
    }

    // Incoming
    for (const auto& other : entries_) {
        if (&other == self) {
            continue;
        }
        for (const auto& field : fields_for(other.type)) {
            if (field.kind == FieldKind::Link && other.field(field.key) == self->id) {
                push(&other, field.label, true, field.key);
            }
        }
        if (std::find(other.links.begin(), other.links.end(), self->id) != other.links.end()) {
            push(&other, "Related", true, "");
        }
        for (const auto& name : mentions(other.notes)) {
            if (find_by_name(name) == self) {
                push(&other, "Mentions it", true, "");
            }
        }
    }
    return result;
}

bool Campaign::add_link(const std::string& from, const std::string& to) {
    auto* a = find(from);
    const auto* b = find(to);
    if (!a || !b || a == b) {
        return false;
    }
    if (std::find(a->links.begin(), a->links.end(), to) != a->links.end() ||
        std::find(b->links.begin(), b->links.end(), from) != b->links.end()) {
        return false;
    }
    a->links.push_back(to);
    return true;
}

bool Campaign::remove_link(const std::string& a, const std::string& b) {
    bool removed = false;
    if (auto* first = find(a)) {
        const auto before = first->links.size();
        first->links.erase(std::remove(first->links.begin(), first->links.end(), b), first->links.end());
        removed = removed || first->links.size() != before;
    }
    if (auto* second = find(b)) {
        const auto before = second->links.size();
        second->links.erase(std::remove(second->links.begin(), second->links.end(), a), second->links.end());
        removed = removed || second->links.size() != before;
    }
    return removed;
}

int Campaign::next_session_number() const {
    int highest = 0;
    for (const auto& entry : entries_) {
        if (entry.type == EntryType::Session) {
            highest = std::max(highest, entry.session_number());
        }
    }
    return highest + 1;
}

Entry& Campaign::start_session(Millis now, services::Random& random) {
    const int number = next_session_number();
    auto& session = add(EntryType::Session, "Session " + std::to_string(number), now, random);
    session.set_field("number", std::to_string(number));
    session.set_field("date", format_date(now));
    active_session = session.id;
    return session;
}

Entry* Campaign::running_session() {
    if (active_session.empty()) {
        return nullptr;
    }
    auto* session = find(active_session);
    return session && session->type == EntryType::Session ? session : nullptr;
}

const Entry* Campaign::running_session() const {
    if (active_session.empty()) {
        return nullptr;
    }
    const auto* session = find(active_session);
    return session && session->type == EntryType::Session ? session : nullptr;
}

Entry& Campaign::log(const std::string& text, Millis now, services::Random& random) {
    Entry* session = running_session();
    if (!session) {
        session = &start_session(now, random);
    }
    session->log.push_back({now, trim(text)});
    session->updated = now;
    return *session;
}

std::vector<SearchHit> Campaign::search(const std::string& query, std::size_t limit) const {
    std::vector<SearchHit> hits;
    std::vector<std::string> words;
    {
        std::istringstream stream(lower(query));
        std::string word;
        while (stream >> word) {
            words.push_back(word);
        }
    }
    if (words.empty()) {
        return hits;
    }

    struct Match {
        int score{0};
        std::string where;
        std::string snippet;
    };

    for (const auto& entry : entries_) {
        bool all = true;
        int total = 0;
        Match shown;
        for (const auto& word : words) {
            Match best;
            auto consider = [&](int score, const std::string& where, const std::string& text, std::size_t at,
                                std::size_t length) {
                if (score > best.score) {
                    best.score = score;
                    best.where = where;
                    best.snippet = snippet_at(text, at, length);
                }
            };

            if (word.size() > 1 && word[0] == '#') {
                const auto tag_word = word.substr(1);
                for (const auto& tag : entry.tags) {
                    if (starts_with(lower(tag), tag_word)) {
                        consider(lower(tag) == tag_word ? 70 : 60, "Tag", "#" + tag, 0, tag.size() + 1);
                    }
                }
            } else {
                const auto name = lower(entry.name);
                if (const auto at = name.find(word); at != std::string::npos) {
                    consider(at == 0 ? 100 : 80, "Name", entry.name, at, word.size());
                }
                for (const auto& tag : entry.tags) {
                    if (starts_with(lower(tag), word)) {
                        consider(55, "Tag", "#" + tag, 0, tag.size() + 1);
                    }
                }
                if (const auto at = lower(type_name(entry.type)).find(word); at == 0) {
                    consider(30, "Type", type_name(entry.type), 0, word.size());
                }
                for (const auto& [key, value] : entry.fields) {
                    const auto* def = find_field(entry.type, key);
                    const auto text = def ? field_display(entry, *def) : value;
                    if (const auto at = lower(text).find(word); at != std::string::npos) {
                        consider(40, def ? def->label : key, text, at, word.size());
                    }
                }
                if (const auto at = lower(entry.notes).find(word); at != std::string::npos) {
                    consider(20, "Notes", entry.notes, at, word.size());
                }
                for (auto line = entry.log.rbegin(); line != entry.log.rend(); ++line) {
                    if (const auto at = lower(line->text).find(word); at != std::string::npos) {
                        consider(20, "Log " + format_clock(line->time), line->text, at, word.size());
                        break;
                    }
                }
            }
            if (best.score == 0) {
                all = false;
                break;
            }
            total += best.score;
            // Show the most telling place: anything beats the name.
            if (shown.where.empty() || shown.where == "Name") {
                shown = best;
            }
        }
        if (all) {
            hits.push_back({&entry, shown.where, shown.snippet, total});
        }
    }
    std::stable_sort(hits.begin(), hits.end(), [](const SearchHit& a, const SearchHit& b) {
        if (a.score != b.score) {
            return a.score > b.score;
        }
        return lower(a.entry->name) < lower(b.entry->name);
    });
    if (hits.size() > limit) {
        hits.resize(limit);
    }
    return hits;
}

// ---------------------------------------------------------------------------
// JSON

Json Campaign::to_json() const {
    Json json;
    json["version"] = 1;
    json["id"] = id;
    json["name"] = name;
    json["created"] = created;
    json["updated"] = updated;
    json["active_session"] = active_session;
    Json list = Json::array();
    for (const auto& entry : entries_) {
        Json item;
        item["id"] = entry.id;
        item["type"] = type_id(entry.type);
        item["name"] = entry.name;
        if (!entry.fields.empty()) {
            item["fields"] = entry.fields;
        }
        if (!entry.tags.empty()) {
            item["tags"] = entry.tags;
        }
        if (!entry.links.empty()) {
            item["links"] = entry.links;
        }
        if (!entry.notes.empty()) {
            item["notes"] = entry.notes;
        }
        if (!entry.log.empty()) {
            Json log = Json::array();
            for (const auto& line : entry.log) {
                log.push_back({{"time", line.time}, {"text", line.text}});
            }
            item["log"] = std::move(log);
        }
        item["created"] = entry.created;
        item["updated"] = entry.updated;
        list.push_back(std::move(item));
    }
    json["entries"] = std::move(list);
    return json;
}

Campaign Campaign::from_json(const Json& json, std::vector<std::string>* warnings) {
    Campaign campaign;
    auto warn = [&](const std::string& text) {
        if (warnings) {
            warnings->push_back(text);
        }
    };
    if (!json.is_object()) {
        warn("campaign is not a JSON object");
        return campaign;
    }
    auto string_of = [](const Json& obj, const char* key) {
        const auto it = obj.find(key);
        return it != obj.end() && it->is_string() ? it->get<std::string>() : std::string();
    };
    auto millis_of = [](const Json& obj, const char* key) {
        const auto it = obj.find(key);
        return it != obj.end() && it->is_number() ? it->get<Millis>() : Millis{0};
    };
    campaign.id = string_of(json, "id");
    campaign.name = string_of(json, "name");
    campaign.created = millis_of(json, "created");
    campaign.updated = millis_of(json, "updated");
    campaign.active_session = string_of(json, "active_session");

    const auto entries = json.find("entries");
    if (entries == json.end() || !entries->is_array()) {
        return campaign;
    }
    std::set<std::string> ids;
    std::size_t index = 0;
    for (const auto& item : *entries) {
        const auto where = "entries[" + std::to_string(index++) + "]";
        if (!item.is_object()) {
            warn(where + ": not an object, skipped");
            continue;
        }
        Entry entry;
        entry.id = string_of(item, "id");
        const auto type = parse_type(string_of(item, "type"));
        if (!type) {
            warn(where + ": unknown type \"" + string_of(item, "type") + "\", skipped");
            continue;
        }
        if (entry.id.empty() || !ids.insert(entry.id).second) {
            warn(where + ": missing or repeated id, skipped");
            continue;
        }
        entry.type = *type;
        entry.name = string_of(item, "name");
        if (const auto fields = item.find("fields"); fields != item.end() && fields->is_object()) {
            for (const auto& [key, value] : fields->items()) {
                if (value.is_string() && !value.get<std::string>().empty()) {
                    entry.fields[key] = value.get<std::string>();
                } else if (value.is_number()) {
                    entry.fields[key] = value.dump();
                }
            }
        }
        if (const auto tags = item.find("tags"); tags != item.end() && tags->is_array()) {
            for (const auto& tag : *tags) {
                if (tag.is_string() && !tag.get<std::string>().empty()) {
                    entry.tags.push_back(tag.get<std::string>());
                }
            }
        }
        if (const auto links = item.find("links"); links != item.end() && links->is_array()) {
            for (const auto& link : *links) {
                if (link.is_string()) {
                    entry.links.push_back(link.get<std::string>());
                }
            }
        }
        entry.notes = string_of(item, "notes");
        if (const auto log = item.find("log"); log != item.end() && log->is_array()) {
            for (const auto& line : *log) {
                if (line.is_object()) {
                    entry.log.push_back({millis_of(line, "time"), string_of(line, "text")});
                }
            }
        }
        entry.created = millis_of(item, "created");
        entry.updated = millis_of(item, "updated");
        campaign.entries_.push_back(std::move(entry));
    }
    // Drop links to entries that are not there.
    for (auto& entry : campaign.entries_) {
        entry.links.erase(std::remove_if(entry.links.begin(), entry.links.end(),
                                         [&](const std::string& id) { return !ids.count(id); }),
                          entry.links.end());
    }
    if (!campaign.active_session.empty() && !campaign.running_session()) {
        campaign.active_session.clear();
    }
    return campaign;
}

// ---------------------------------------------------------------------------
// Markdown

std::string to_markdown(const Campaign& campaign) {
    std::ostringstream out;
    out << "# " << one_line(campaign.name) << "\n";
    out << kCampaignComment << campaign.id << " -->\n";
    out << "\n";
    out << "Exported from ZeroGM. Edit freely and import it again: keep the headings, the\n"
           "\"- Label: value\" lines under each entry and the id comments. Write links to\n"
           "other entries as [[Name]].\n";

    for (const auto type : all_types()) {
        const auto list = campaign.of_type(type);
        if (list.empty()) {
            continue;
        }
        out << "\n## " << type_plural(type) << "\n";
        for (const auto* entry : list) {
            out << "\n### " << one_line(entry->name) << "\n";
            out << kIdComment << entry->id << " -->\n";
            for (const auto& field : fields_for(type)) {
                const auto value = entry->field(field.key);
                if (value.empty()) {
                    continue;
                }
                const auto* linked = field.kind == FieldKind::Link ? campaign.find(value) : nullptr;
                out << "- " << field.label << ": "
                    << (linked ? "[[" + one_line(linked->name) + "]]" : one_line(value)) << "\n";
            }
            for (const auto& [key, value] : entry->fields) {
                if (!find_field(type, key)) {
                    out << "- " << key << ": " << one_line(value) << "\n";
                }
            }
            if (!entry->tags.empty()) {
                out << "- " << kTagsLabel << ": " << join_tags(entry->tags) << "\n";
            }
            if (!entry->links.empty()) {
                std::string related;
                for (const auto& id : entry->links) {
                    if (const auto* other = campaign.find(id)) {
                        related += (related.empty() ? "" : ", ") + std::string("[[") + one_line(other->name) + "]]";
                    }
                }
                if (!related.empty()) {
                    out << "- " << kRelatedLabel << ": " << related << "\n";
                }
            }
            if (!entry->notes.empty()) {
                out << "\n";
                std::istringstream lines(entry->notes);
                std::string line;
                while (std::getline(lines, line)) {
                    out << escape_note_line(line) << "\n";
                }
            }
            if (!entry->log.empty()) {
                out << "\n" << kLogHeading << "\n\n";
                for (const auto& line : entry->log) {
                    out << "- " << format_date(line.time) << " " << format_clock(line.time) << " "
                        << one_line(line.text) << "\n";
                }
            }
        }
    }
    return out.str();
}

std::optional<Campaign> from_markdown(const std::string& text, std::string* error) {
    auto fail = [&](const std::string& message) -> std::optional<Campaign> {
        if (error) {
            *error = message;
        }
        return std::nullopt;
    };

    struct Pending {
        Entry entry;
        std::vector<std::pair<std::string, std::string>> meta;   // label, value
        std::vector<std::string> note_lines;
        bool in_meta{true};
        bool in_log{false};
    };

    Campaign campaign;
    std::vector<Pending> pending;
    std::optional<EntryType> section;
    bool have_title = false;

    std::istringstream lines(text);
    std::string raw;
    while (std::getline(lines, raw)) {
        if (!raw.empty() && raw.back() == '\r') {
            raw.pop_back();
        }
        const std::string line = raw;

        if (starts_with(line, "# ") && !have_title) {
            campaign.name = trim(line.substr(2));
            have_title = true;
            continue;
        }
        if (starts_with(line, kCampaignComment)) {
            auto rest = line.substr(std::string(kCampaignComment).size());
            if (const auto end = rest.find("-->"); end != std::string::npos) {
                rest = rest.substr(0, end);
            }
            campaign.id = trim(rest);
            continue;
        }
        if (starts_with(line, "## ")) {
            section = parse_type(line.substr(3));
            continue;
        }
        if (starts_with(line, "### ")) {
            if (!section) {
                continue;   // an entry outside a known section is ignored
            }
            Pending next;
            next.entry.type = *section;
            next.entry.name = trim(line.substr(4));
            pending.push_back(std::move(next));
            continue;
        }
        if (pending.empty() || !section) {
            continue;   // preamble text
        }
        auto& current = pending.back();
        if (trim(line) == kLogHeading) {
            current.in_meta = false;
            current.in_log = true;
            continue;
        }
        if (current.in_log) {
            const auto item = trim(line);
            if (starts_with(item, "- ")) {
                const auto body = item.substr(2);
                if (const auto when = parse_stamp(body); when && body.size() >= 16) {
                    current.entry.log.push_back({*when, trim(body.substr(16))});
                } else {
                    current.entry.log.push_back({0, trim(body)});
                }
            }
            continue;
        }
        if (current.in_meta) {
            if (starts_with(line, kIdComment)) {
                auto rest = line.substr(std::string(kIdComment).size());
                if (const auto end = rest.find("-->"); end != std::string::npos) {
                    rest = rest.substr(0, end);
                }
                current.entry.id = trim(rest);
                continue;
            }
            if (starts_with(line, "- ")) {
                const auto colon = line.find(':');
                if (colon != std::string::npos) {
                    current.meta.emplace_back(trim(line.substr(2, colon - 2)), trim(line.substr(colon + 1)));
                    continue;
                }
            }
            if (trim(line).empty()) {
                current.in_meta = false;
                continue;
            }
            current.in_meta = false;   // notes without a blank line first
        }
        current.note_lines.push_back(unescape_note_line(line));
    }

    if (!have_title && pending.empty()) {
        return fail("no campaign title (\"# Name\") or entries found");
    }
    if (campaign.name.empty()) {
        campaign.name = "Imported campaign";
    }

    // Entries first, so links can be resolved by name afterwards.
    services::Random random;
    std::set<std::string> ids;
    for (auto& item : pending) {
        auto& entry = item.entry;
        while (!item.note_lines.empty() && trim(item.note_lines.back()).empty()) {
            item.note_lines.pop_back();
        }
        while (!item.note_lines.empty() && trim(item.note_lines.front()).empty()) {
            item.note_lines.erase(item.note_lines.begin());
        }
        for (std::size_t i = 0; i < item.note_lines.size(); ++i) {
            entry.notes += (i ? "\n" : "") + item.note_lines[i];
        }
        if (!entry.id.empty() && !ids.insert(entry.id).second) {
            entry.id.clear();
        }
        auto& stored = campaign.insert(entry, 0, random);
        ids.insert(stored.id);
        item.entry.id = stored.id;
    }
    for (auto& item : pending) {
        auto* entry = campaign.find(item.entry.id);
        if (!entry) {
            continue;
        }
        for (const auto& [label, value] : item.meta) {
            if (iequals(label, kTagsLabel)) {
                entry->tags = parse_tags(value);
                continue;
            }
            if (iequals(label, kRelatedLabel)) {
                for (const auto& name : mentions(value)) {
                    if (const auto* other = campaign.find_by_name(name)) {
                        if (other != entry) {
                            entry->links.push_back(other->id);
                        }
                    }
                }
                continue;
            }
            const FieldDef* def = nullptr;
            for (const auto& field : fields_for(entry->type)) {
                if (iequals(label, field.label) || iequals(label, field.key)) {
                    def = &field;
                }
            }
            if (!def) {
                entry->set_field(label, value);
                continue;
            }
            if (def->kind == FieldKind::Link) {
                if (const auto name = single_link(value)) {
                    const auto* other = campaign.find_by_name(*name, def->link_type);
                    entry->set_field(def->key, other && other != entry ? other->id : *name);
                    continue;
                }
            }
            entry->set_field(def->key, value);
        }
        entry->created = 0;
        entry->updated = 0;
    }
    return campaign;
}

// ---------------------------------------------------------------------------
// CampaignStore

CampaignStore::CampaignStore(const services::DataStore& store) : store_(store) {}

std::vector<CampaignSummary> CampaignStore::list() const {
    std::vector<CampaignSummary> result;
    for (const auto& id : store_.list(kFolder)) {
        const auto json = store_.load(std::string(kFolder) + "/" + id);
        if (!json || !json->is_object()) {
            continue;
        }
        CampaignSummary summary;
        summary.id = id;
        summary.name = json->value("name", id);
        if (const auto entries = json->find("entries"); entries != json->end() && entries->is_array()) {
            summary.entries = entries->size();
        }
        summary.updated = json->value("updated", Millis{0});
        result.push_back(std::move(summary));
    }
    std::stable_sort(result.begin(), result.end(), [](const CampaignSummary& a, const CampaignSummary& b) {
        return lower(a.name) < lower(b.name);
    });
    return result;
}

bool CampaignStore::exists(const std::string& id) const {
    return !id.empty() && store_.exists(std::string(kFolder) + "/" + id);
}

std::optional<Campaign> CampaignStore::load(const std::string& id, std::string* error) const {
    const auto json = store_.load(std::string(kFolder) + "/" + id, error);
    if (!json) {
        if (error && error->empty()) {
            *error = "no campaign " + id;
        }
        return std::nullopt;
    }
    auto campaign = Campaign::from_json(*json);
    campaign.id = id;   // the file name is the id
    if (campaign.name.empty()) {
        campaign.name = id;
    }
    return campaign;
}

services::StoreResult CampaignStore::save(Campaign& campaign, Millis now) const {
    if (campaign.id.empty()) {
        return services::StoreResult::failure("campaign has no id");
    }
    campaign.updated = now;
    return store_.save(std::string(kFolder) + "/" + campaign.id, campaign.to_json());
}

Campaign CampaignStore::create(const std::string& name, Millis now, services::Random& random) const {
    Campaign campaign;
    campaign.name = trim(name).empty() ? std::string(i18n::tr("My campaign")) : trim(name);
    auto base = slugify(campaign.name);
    if (base.empty()) {
        base = "campaign";
    }
    if (base.size() > 24) {
        base.resize(24);
    }
    do {
        campaign.id = base + "-" + hex(random.range(0, 0xFFFF), 4);
    } while (exists(campaign.id));
    campaign.created = now;
    save(campaign, now);
    return campaign;
}

services::StoreResult CampaignStore::remove(const std::string& id) const {
    const auto from = store_.path_for(std::string(kFolder) + "/" + id);
    const auto to_dir = store_.path_for(std::string(kFolder) + "/deleted/x");
    if (!from || !to_dir) {
        return services::StoreResult::failure("invalid campaign id " + id);
    }
    std::error_code error;
    fs::create_directories(to_dir->parent_path(), error);
    auto target = to_dir->parent_path() / (id + ".json");
    for (int n = 2; fs::exists(target, error); ++n) {
        target = to_dir->parent_path() / (id + "-" + std::to_string(n) + ".json");
    }
    fs::rename(*from, target, error);
    if (error) {
        return services::StoreResult::failure("cannot move " + from->string() + ": " + error.message());
    }
    if (current_id() == id) {
        set_current("");
    }
    return services::StoreResult::success();
}

std::string CampaignStore::current_id() const {
    if (const auto json = store_.load(kSettings); json && json->is_object()) {
        return json->value("current", std::string());
    }
    return "";
}

void CampaignStore::set_current(const std::string& id) const {
    Json json = Json::object();
    if (const auto existing = store_.load(kSettings); existing && existing->is_object()) {
        json = *existing;
    }
    json["current"] = id;
    store_.save(kSettings, json);
}

Campaign CampaignStore::open_current(Millis now, services::Random& random) const {
    const auto id = current_id();
    if (!id.empty()) {
        if (auto campaign = load(id)) {
            return std::move(*campaign);
        }
    }
    const auto all = list();
    if (!all.empty()) {
        const auto newest = std::max_element(all.begin(), all.end(), [](const auto& a, const auto& b) {
            return a.updated < b.updated;
        });
        if (auto campaign = load(newest->id)) {
            set_current(campaign->id);
            return std::move(*campaign);
        }
    }
    auto campaign = create(i18n::tr("My campaign"), now, random);
    set_current(campaign.id);
    return campaign;
}

fs::path CampaignStore::import_folder() const {
    return store_.root() / kImportFolder;
}

fs::path CampaignStore::export_folder() const {
    return store_.root() / kExportFolder;
}

namespace {

std::optional<fs::path> write_text(const fs::path& path, const std::string& text, std::string* error) {
    std::error_code fs_error;
    fs::create_directories(path.parent_path(), fs_error);
    auto temp = path;
    temp += ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) {
            if (error) {
                *error = "cannot write " + temp.string();
            }
            return std::nullopt;
        }
        out << text;
        if (!out) {
            if (error) {
                *error = "failed while writing " + temp.string();
            }
            return std::nullopt;
        }
    }
    fs::rename(temp, path, fs_error);
    if (fs_error) {
        if (error) {
            *error = "cannot write " + path.string() + ": " + fs_error.message();
        }
        return std::nullopt;
    }
    return path;
}

std::string export_name(const Campaign& campaign) {
    auto slug = slugify(campaign.name);
    return slug.empty() ? campaign.id : slug;
}

} // namespace

std::optional<fs::path> CampaignStore::export_markdown(const Campaign& campaign, std::string* error) const {
    return write_text(export_folder() / (export_name(campaign) + ".md"), to_markdown(campaign), error);
}

std::optional<fs::path> CampaignStore::export_json(const Campaign& campaign, std::string* error) const {
    return write_text(export_folder() / (export_name(campaign) + ".json"), campaign.to_json().dump(2) + "\n", error);
}

std::vector<ImportFile> CampaignStore::import_files() const {
    std::vector<ImportFile> files;
    std::error_code error;
    const auto folder = import_folder();
    if (!fs::is_directory(folder, error)) {
        return files;
    }
    for (const auto& item : fs::directory_iterator(folder, error)) {
        const auto ext = lower(item.path().extension().string());
        if (item.is_regular_file(error) && (ext == ".md" || ext == ".json" || ext == ".markdown")) {
            files.push_back({item.path(), item.path().filename().string()});
        }
    }
    std::sort(files.begin(), files.end(), [](const ImportFile& a, const ImportFile& b) { return a.label < b.label; });
    return files;
}

std::optional<Campaign> CampaignStore::read_import(const fs::path& path, std::string* error) const {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        if (error) {
            *error = "cannot open " + path.filename().string();
        }
        return std::nullopt;
    }
    std::stringstream buffer;
    buffer << in.rdbuf();
    const auto text = buffer.str();
    if (lower(path.extension().string()) == ".json") {
        const auto json = Json::parse(text, nullptr, false);
        if (json.is_discarded() || !json.is_object()) {
            if (error) {
                *error = path.filename().string() + " is not valid JSON";
            }
            return std::nullopt;
        }
        auto campaign = Campaign::from_json(json);
        if (campaign.name.empty()) {
            campaign.name = path.stem().string();
        }
        return campaign;
    }
    auto campaign = from_markdown(text, error);
    if (campaign && campaign->name == "Imported campaign") {
        campaign->name = path.stem().string();
    }
    return campaign;
}

std::optional<std::string> CampaignStore::add_to_current(Entry entry, Millis now, services::Random& random,
                                                         std::string* campaign_name) const {
    auto campaign = open_current(now, random);
    const auto id = campaign.insert(std::move(entry), now, random).id;
    if (!save(campaign, now)) {
        return std::nullopt;
    }
    if (campaign_name) {
        *campaign_name = campaign.name;
    }
    return id;
}

std::optional<std::string> CampaignStore::log_to_current(const std::string& text, Millis now,
                                                         services::Random& random) const {
    auto campaign = open_current(now, random);
    const auto name = campaign.log(text, now, random).name;
    if (!save(campaign, now)) {
        return std::nullopt;
    }
    return name;
}

} // namespace model::campaign
