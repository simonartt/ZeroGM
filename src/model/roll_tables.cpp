/*
 * SPDX-License-Identifier: MIT
 */

#include "roll_tables.h"

#include "dice.h"
#include "i18n.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>

namespace model::rolltable {
namespace {

using services::Json;
using services::JsonKind;
using services::Validator;

// Categories in the order the tables screen shows them. Translated, because
// the category names come from the content files and those are localised too.
const std::vector<std::string>& category_order() {
    static const std::vector<std::string> order = {
        i18n::tr("Encounters"), i18n::tr("Events"),       i18n::tr("Travel"), i18n::tr("Towns"),
        i18n::tr("Rumours"),    i18n::tr("Loot"),         i18n::tr("NPCs"),   i18n::tr("Names"),
        i18n::tr("Dungeons"),
    };
    return order;
}

std::string trim(const std::string& text) {
    std::size_t start = 0;
    std::size_t end = text.size();
    while (start < end && std::isspace(static_cast<unsigned char>(text[start]))) {
        ++start;
    }
    while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1]))) {
        --end;
    }
    return text.substr(start, end - start);
}

bool parse_int(const std::string& text, int& out) {
    const auto t = trim(text);
    if (t.empty()) {
        return false;
    }
    std::size_t i = 0;
    if (t[0] == '-' || t[0] == '+') {
        i = 1;
    }
    if (i >= t.size()) {
        return false;
    }
    for (std::size_t j = i; j < t.size(); ++j) {
        if (!std::isdigit(static_cast<unsigned char>(t[j]))) {
            return false;
        }
    }
    try {
        out = std::stoi(t);
        return true;
    } catch (...) {
        return false;
    }
}

// "4-6", "7", 7 or [4, 6]. Returns false when it is none of those.
bool parse_range(const Json& value, int& low, int& high) {
    if (value.is_number_integer()) {
        low = high = value.get<int>();
        return true;
    }
    if (value.is_array() && value.size() == 2 && value[0].is_number_integer() && value[1].is_number_integer()) {
        low = value[0].get<int>();
        high = value[1].get<int>();
        return low <= high;
    }
    if (!value.is_string()) {
        return false;
    }
    const auto text = trim(value.get<std::string>());
    // Skip a leading sign so "-1" style ranges stay possible for odd dice.
    const auto dash = text.find('-', text.empty() || text[0] != '-' ? 0 : 1);
    if (dash == std::string::npos) {
        if (!parse_int(text, low)) {
            return false;
        }
        high = low;
        return true;
    }
    if (!parse_int(text.substr(0, dash), low) || !parse_int(text.substr(dash + 1), high)) {
        return false;
    }
    return low <= high;
}

// One {...} block found in a text.
struct Token {
    std::size_t begin{0};   // index of '{'
    std::size_t end{0};     // index after '}'
    std::string body;       // text between the braces
};

// Splits a text into {..} tokens. Returns false and sets error when the
// braces do not match.
bool tokens(const std::string& text, std::vector<Token>& out, std::string* error) {
    std::size_t i = 0;
    while (i < text.size()) {
        if (text[i] == '}') {
            if (error) *error = i18n::tr("has a } without a matching {");
            return false;
        }
        if (text[i] != '{') {
            ++i;
            continue;
        }
        const auto close = text.find('}', i + 1);
        const auto next_open = text.find('{', i + 1);
        if (close == std::string::npos || (next_open != std::string::npos && next_open < close)) {
            if (error) *error = i18n::tr("has a { without a matching }");
            return false;
        }
        out.push_back({i, close + 1, text.substr(i + 1, close - i - 1)});
        i = close + 1;
    }
    return true;
}

// Checks the {..} blocks of one entry text.
void check_text(const std::string& text, const std::string& path, Validator& v) {
    std::vector<Token> found;
    std::string error;
    if (!tokens(text, found, &error)) {
        v.fail(path, error);
        return;
    }
    for (const auto& token : found) {
        const auto body = trim(token.body);
        if (body.empty()) {
            v.fail(path, i18n::tr("has an empty {}"));
        } else if (body[0] == '@') {
            const auto id = trim(body.substr(1));
            if (id.empty()) {
                v.fail(path, i18n::tr("has {@} without a table id"));
            }
        } else if (body.find('|') == std::string::npos) {
            const auto parsed = dice::parse(body);
            if (!parsed.ok()) {
                v.fail(path, "{" + body + i18n::tr("} is not dice (") + parsed.error +
                                 i18n::tr("); use {a|b} for choices or {@id} for another table"));
            }
        }
    }
}

bool is_dice_table(const Json& root) {
    return root.contains("dice") && root["dice"].is_string();
}

} // namespace

int Table::total_weight() const {
    int total = 0;
    for (const auto& entry : entries) {
        total += entry.weight;
    }
    return total;
}

std::string Table::summary() const {
    if (uses_dice()) {
        return dice;
    }
    return std::to_string(entries.size()) + (entries.size() == 1 ? i18n::tr(" entry") : i18n::tr(" entries"));
}

std::optional<std::pair<int, int>> dice_bounds(const std::string& formula, std::string* error) {
    const auto parsed = dice::parse(formula);
    if (!parsed.ok()) {
        if (error) *error = parsed.error;
        return std::nullopt;
    }
    long low = 0;
    long high = 0;
    for (const auto& term : parsed.formula->terms) {
        long term_low = term.constant;
        long term_high = term.constant;
        if (term.dice) {
            const auto& group = *term.dice;
            if (group.explode.active() || group.success.active() || group.reroll.active()) {
                if (error) *error = i18n::tr("only plain dice work for a table, like d20, 2d6 or d100");
                return std::nullopt;
            }
            int kept = group.count;
            switch (group.keep) {
                case dice::KeepRule::KeepHighest:
                case dice::KeepRule::KeepLowest:
                    kept = std::min(group.count, group.keep_count);
                    break;
                case dice::KeepRule::DropHighest:
                case dice::KeepRule::DropLowest:
                    kept = std::max(0, group.count - group.keep_count);
                    break;
                case dice::KeepRule::All:
                    break;
            }
            term_low = static_cast<long>(kept) * group.min_face();
            term_high = static_cast<long>(kept) * group.max_face();
        }
        if (term.sign < 0) {
            low -= term_high;
            high -= term_low;
        } else {
            low += term_low;
            high += term_high;
        }
    }
    if (high - low > 10000) {
        if (error) *error = i18n::tr("has too many possible results for a table");
        return std::nullopt;
    }
    return std::make_pair(static_cast<int>(low), static_cast<int>(high));
}

std::vector<std::string> references(const std::string& text) {
    std::vector<std::string> ids;
    std::vector<Token> found;
    tokens(text, found, nullptr);
    for (const auto& token : found) {
        const auto body = trim(token.body);
        if (!body.empty() && body[0] == '@') {
            ids.push_back(trim(body.substr(1)));
        }
    }
    return ids;
}

bool has_vars(const std::string& id) {
    return id.find('$') != std::string::npos;
}

namespace {

bool is_var_char(char ch) {
    return std::isalnum(static_cast<unsigned char>(ch)) || ch == '_' || ch == '-';
}

// Calls on_var for each $name and on_text for the text between them.
template <typename OnText, typename OnVar>
void scan_vars(const std::string& id, OnText on_text, OnVar on_var) {
    std::size_t at = 0;
    while (at < id.size()) {
        const auto dollar = id.find('$', at);
        if (dollar == std::string::npos) {
            on_text(id.substr(at));
            return;
        }
        on_text(id.substr(at, dollar - at));
        std::size_t end = dollar + 1;
        while (end < id.size() && is_var_char(id[end])) {
            ++end;
        }
        on_var(id.substr(dollar + 1, end - dollar - 1));
        at = end;
    }
}

} // namespace

std::vector<std::string> var_names(const std::string& id) {
    std::vector<std::string> names;
    scan_vars(id, [](const std::string&) {}, [&](const std::string& name) {
        if (!name.empty()) names.push_back(name);
    });
    return names;
}

std::string substitute(const std::string& id, const Vars& vars) {
    std::string out;
    scan_vars(id, [&](const std::string& text) { out += text; }, [&](const std::string& name) {
        const auto it = vars.find(name);
        out += it != vars.end() && !it->second.empty() ? it->second : std::string("any");
    });
    return out;
}

std::string any_id(const std::string& id) {
    return substitute(id, {});
}

Lookup with_vars(Lookup base, Vars vars) {
    return [base = std::move(base), vars = std::move(vars)](const std::string& id) -> const Table* {
        if (!base) {
            return nullptr;
        }
        if (!has_vars(id)) {
            return base(id);
        }
        if (const auto* table = base(substitute(id, vars))) {
            return table;
        }
        return base(any_id(id));
    };
}

void register_schema(services::ContentLibrary& library) {
    library.register_schema(kContentType, [](const Json& root, Validator& v) {
        v.require(root, "", "name", JsonKind::NonEmptyString);
        v.optional(root, "", "category", JsonKind::NonEmptyString);
        v.optional(root, "", "description", JsonKind::String);
        v.optional(root, "", "hidden", JsonKind::Boolean);

        std::optional<std::pair<int, int>> bounds;
        if (const auto* dice_field = v.optional(root, "", "dice", JsonKind::NonEmptyString)) {
            std::string error;
            bounds = dice_bounds(dice_field->get<std::string>(), &error);
            if (!bounds) {
                v.fail("dice", "\"" + dice_field->get<std::string>() + "\" " +
                                   (error.empty() ? i18n::tr("is not usable dice") : error));
            }
        }
        const bool dice_table = is_dice_table(root);

        const auto* entries = v.require(root, "", "entries", JsonKind::NonEmptyArray);
        if (!entries) {
            return;
        }
        // For dice tables: which entry covers each possible roll.
        std::map<int, std::size_t> covered;
        bool any_plain = false;
        for (std::size_t i = 0; i < entries->size(); ++i) {
            const auto& entry = (*entries)[i];
            const auto path = Validator::join("entries", i);
            if (entry.is_string()) {
                if (v.expect(entry, path, JsonKind::NonEmptyString)) {
                    check_text(entry.get<std::string>(), path, v);
                }
                if (dice_table) {
                    v.fail(path, i18n::tr("needs a range because the table uses dice; write {\"range\": \"1-3\", \"text\": ...}"));
                }
                any_plain = true;
                continue;
            }
            if (!entry.is_object()) {
                v.fail(path, i18n::tr("must be a string or an object with text"));
                continue;
            }
            const auto* again = v.optional(entry, path, "roll_again", JsonKind::PositiveInteger);
            if (again && again->get<int>() > kMaxRollAgain) {
                v.fail(Validator::join(path, "roll_again"), i18n::tr("can be at most ") + std::to_string(kMaxRollAgain));
            }
            const auto* text = again ? v.optional(entry, path, "text", JsonKind::String)
                                     : v.require(entry, path, "text", JsonKind::NonEmptyString);
            if (text) {
                check_text(text->get<std::string>(), Validator::join(path, "text"), v);
            }
            v.optional(entry, path, "weight", JsonKind::PositiveInteger);

            if (dice_table) {
                if (entry.contains("weight")) {
                    v.fail(Validator::join(path, "weight"), i18n::tr("does nothing on a dice table; use range"));
                }
                if (!entry.contains("range")) {
                    v.fail(path, i18n::tr("needs a range because the table uses dice, e.g. \"range\": \"4-6\""));
                    continue;
                }
                int low = 0;
                int high = 0;
                if (!parse_range(entry["range"], low, high)) {
                    v.fail(Validator::join(path, "range"), i18n::tr("must look like \"4-6\" or 7"));
                    continue;
                }
                if (!bounds) {
                    continue;
                }
                if (low < bounds->first || high > bounds->second) {
                    v.fail(Validator::join(path, "range"),
                           i18n::tr("goes outside ") + std::to_string(bounds->first) + "-" + std::to_string(bounds->second) +
                               i18n::tr(", what ") + root["dice"].get<std::string>() + i18n::tr(" can roll"));
                    continue;
                }
                for (int r = low; r <= high; ++r) {
                    const auto [it, inserted] = covered.emplace(r, i);
                    if (!inserted) {
                        v.fail(Validator::join(path, "range"),
                               i18n::tr("overlaps entries[") + std::to_string(it->second) + i18n::tr("] at ") + std::to_string(r));
                        break;
                    }
                }
            } else {
                any_plain = true;
                if (entry.contains("range")) {
                    v.fail(Validator::join(path, "range"), i18n::tr("only works when the table has \"dice\""));
                }
            }
        }
        if (dice_table && bounds && v.ok()) {
            for (int r = bounds->first; r <= bounds->second; ++r) {
                if (!covered.count(r)) {
                    v.fail("entries", i18n::tr("no entry covers a roll of ") + std::to_string(r));
                    break;
                }
            }
        }
        // A weighted table made only of roll-again entries would never stop.
        if (!dice_table && any_plain) {
            bool has_result = false;
            for (const auto& entry : *entries) {
                if (entry.is_string() || !entry.contains("roll_again")) {
                    has_result = true;
                }
            }
            if (!has_result) {
                v.fail("entries", i18n::tr("needs at least one entry that is not roll_again"));
            }
        }
    });
}

std::optional<Table> table_from_json(const Json& root) {
    if (!root.is_object() || !root.contains("id") || !root.contains("name") || !root.contains("entries") ||
        !root["entries"].is_array()) {
        return std::nullopt;
    }
    Table table;
    table.id = root.value("id", "");
    table.name = root.value("name", "");
    table.category = root.value("category", std::string(kDefaultCategory));
    table.description = root.value("description", "");
    table.dice = root.value("dice", "");
    table.hidden = root.value("hidden", false);
    for (const auto& item : root["entries"]) {
        Entry entry;
        if (item.is_string()) {
            entry.text = item.get<std::string>();
        } else if (item.is_object()) {
            entry.text = item.value("text", "");
            entry.weight = std::max(1, item.value("weight", 1));
            entry.roll_again = std::clamp(item.value("roll_again", 0), 0, kMaxRollAgain);
            if (item.contains("range")) {
                parse_range(item["range"], entry.low, entry.high);
            }
        } else {
            return std::nullopt;
        }
        table.entries.push_back(std::move(entry));
    }
    if (table.entries.empty()) {
        return std::nullopt;
    }
    return table;
}

namespace {

// Index of the entry for a roll, or entries.size() when none covers it.
std::size_t entry_for_roll(const Table& table, int value) {
    for (std::size_t i = 0; i < table.entries.size(); ++i) {
        if (value >= table.entries[i].low && value <= table.entries[i].high) {
            return i;
        }
    }
    return table.entries.size();
}

// Picks an entry. With allow_again false, roll-again entries are skipped.
// Sets rolled to the dice total for dice tables.
std::size_t pick_entry(const Table& table, services::Random& random, bool allow_again, int& rolled) {
    rolled = 0;
    if (table.uses_dice()) {
        for (int attempt = 0; attempt < 30; ++attempt) {
            const auto result = dice::roll(table.dice, random);
            if (!result) {
                break;
            }
            rolled = result->total;
            const auto index = entry_for_roll(table, rolled);
            if (index < table.entries.size() && (allow_again || table.entries[index].roll_again == 0)) {
                return index;
            }
        }
        // Fall back to any plain entry so a strange table still gives a result.
        for (std::size_t i = 0; i < table.entries.size(); ++i) {
            if (table.entries[i].roll_again == 0) {
                return i;
            }
        }
        return 0;
    }
    std::vector<int> weights;
    weights.reserve(table.entries.size());
    for (const auto& entry : table.entries) {
        weights.push_back(allow_again || entry.roll_again == 0 ? entry.weight : 0);
    }
    if (std::all_of(weights.begin(), weights.end(), [](int w) { return w == 0; })) {
        return 0;
    }
    return random.weighted_index(weights);
}

Result roll_at(const Table& table, services::Random& random, const Lookup& lookup, int depth) {
    Result result;
    result.table_id = table.id;
    result.table_name = table.name;
    if (table.entries.empty()) {
        return result;
    }
    int rolled = 0;
    const auto index = pick_entry(table, random, true, rolled);
    if (table.uses_dice()) {
        result.roll = table.dice + i18n::tr(": ") + std::to_string(rolled);
    }
    const auto& entry = table.entries[index];
    if (entry.roll_again == 0) {
        result.text = expand(entry.text, random, lookup, depth);
        return result;
    }

    // Roll again: several different entries, each on its own line.
    std::vector<std::string> lines;
    if (!trim(entry.text).empty()) {
        lines.push_back(expand(entry.text, random, lookup, depth));
    }
    std::set<std::size_t> used;
    std::vector<int> rolls;
    for (int n = 0; n < entry.roll_again; ++n) {
        std::size_t pick = 0;
        int value = 0;
        for (int attempt = 0; attempt < 12; ++attempt) {
            pick = pick_entry(table, random, false, value);
            if (!used.count(pick)) {
                break;
            }
        }
        used.insert(pick);
        rolls.push_back(value);
        lines.push_back("- " + expand(table.entries[pick].text, random, lookup, depth));
    }
    if (table.uses_dice()) {
        for (const int value : rolls) {
            result.roll += i18n::tr(", ") + std::to_string(value);
        }
    }
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (i > 0) {
            result.text += "\n";
        }
        result.text += lines[i];
    }
    return result;
}

} // namespace

std::string expand(const std::string& text, services::Random& random, const Lookup& lookup, int depth) {
    std::vector<Token> found;
    if (!tokens(text, found, nullptr) || found.empty()) {
        return text;
    }
    std::string out;
    std::size_t at = 0;
    for (const auto& token : found) {
        out += text.substr(at, token.begin - at);
        at = token.end;
        const auto body = trim(token.body);
        if (body.empty()) {
            continue;
        }
        if (body[0] == '@') {
            const auto id = trim(body.substr(1));
            const Table* nested = lookup ? lookup(id) : nullptr;
            if (!nested) {
                out += i18n::tr("(no table ") + id + i18n::tr(")");
            } else if (depth >= kMaxDepth) {
                out += nested->name;
            } else {
                // Nested results read inline, so several lines join with "; ".
                const auto nested_text = roll_at(*nested, random, lookup, depth + 1).text;
                std::string joined;
                std::size_t start = 0;
                while (start <= nested_text.size()) {
                    const auto newline = nested_text.find('\n', start);
                    auto line = nested_text.substr(start, newline == std::string::npos ? std::string::npos
                                                                                        : newline - start);
                    if (line.rfind("- ", 0) == 0) {
                        line.erase(0, 2);
                    }
                    if (!line.empty()) {
                        joined += (joined.empty() ? "" : "; ") + line;
                    }
                    if (newline == std::string::npos) {
                        break;
                    }
                    start = newline + 1;
                }
                out += joined;
            }
            continue;
        }
        if (body.find('|') != std::string::npos) {
            std::vector<std::string> choices;
            std::size_t start = 0;
            while (true) {
                const auto bar = body.find('|', start);
                choices.push_back(trim(body.substr(start, bar == std::string::npos ? std::string::npos : bar - start)));
                if (bar == std::string::npos) {
                    break;
                }
                start = bar + 1;
            }
            out += random.pick(choices);
            continue;
        }
        std::string error;
        if (const auto rolled = dice::roll(body, random, &error)) {
            out += std::to_string(rolled->total);
        } else {
            out += token.body;
        }
    }
    out += text.substr(at);
    return out;
}

Result roll(const Table& table, services::Random& random, const Lookup& lookup) {
    return roll_at(table, random, lookup, 0);
}

// ---------------------------------------------------------------------------
// Results and history

Json Result::to_json() const {
    Json json = Json::object();
    json["table"] = table_id;
    json["name"] = table_name;
    if (!roll.empty()) {
        json["roll"] = roll;
    }
    json["text"] = text;
    json["time"] = time;
    return json;
}

std::optional<Result> Result::from_json(const Json& json) {
    if (!json.is_object() || !json.contains("text") || !json["text"].is_string()) {
        return std::nullopt;
    }
    Result result;
    result.table_id = json.value("table", "");
    result.table_name = json.value("name", "");
    result.roll = json.value("roll", "");
    result.text = json["text"].get<std::string>();
    if (json.contains("time") && json["time"].is_number_integer()) {
        result.time = json["time"].get<std::int64_t>();
    }
    return result;
}

void History::add(Result result) {
    results_.push_front(std::move(result));
    while (results_.size() > kMaxResults) {
        results_.pop_back();
    }
}

Json History::to_json() const {
    Json list = Json::array();
    for (const auto& result : results_) {
        list.push_back(result.to_json());
    }
    Json json = Json::object();
    json["version"] = 1;
    json["results"] = std::move(list);
    return json;
}

History History::from_json(const Json& json) {
    History history;
    if (!json.is_object() || !json.contains("results") || !json["results"].is_array()) {
        return history;
    }
    for (const auto& item : json["results"]) {
        if (auto result = Result::from_json(item)) {
            history.results_.push_back(std::move(*result));
            if (history.results_.size() >= kMaxResults) {
                break;
            }
        }
    }
    return history;
}

// ---------------------------------------------------------------------------
// Library

void Library::load(const services::ContentLibrary& content) {
    tables_.clear();
    issues_.clear();
    for (const auto* file : content.of_type(kContentType)) {
        if (auto table = table_from_json(file->data)) {
            table->user = file->user_override;
            tables_.push_back(std::move(*table));
        }
    }
    std::sort(tables_.begin(), tables_.end(), [](const Table& a, const Table& b) { return a.id < b.id; });

    for (const auto* file : content.of_type(kContentType)) {
        const auto* table = find(file->id);
        if (!table) {
            continue;
        }
        const auto label = file->path.filename().string();
        for (std::size_t i = 0; i < table->entries.size(); ++i) {
            for (const auto& id : references(table->entries[i].text)) {
                if (has_vars(id)) {
                    if (!find(any_id(id))) {
                        issues_.push_back({label, "entries[" + std::to_string(i) + "]",
                                           i18n::tr("rolls on {@") + id + i18n::tr("}, but there is no ") + any_id(id) +
                                               i18n::tr(" table to fall back on")});
                    }
                } else if (!find(id)) {
                    issues_.push_back({label, "entries[" + std::to_string(i) + "]",
                                       i18n::tr("rolls on {@") + id + i18n::tr("}, but no table has that id")});
                }
            }
        }
    }
}

const Table* Library::find(const std::string& id) const {
    const auto it = std::lower_bound(tables_.begin(), tables_.end(), id,
                                     [](const Table& table, const std::string& key) { return table.id < key; });
    return it != tables_.end() && it->id == id ? &*it : nullptr;
}

std::vector<std::string> Library::categories() const {
    std::set<std::string> present;
    for (const auto& table : tables_) {
        if (!table.hidden) {
            present.insert(table.category);
        }
    }
    std::vector<std::string> ordered;
    for (const auto& name : category_order()) {
        if (present.erase(name)) {
            ordered.push_back(name);
        }
    }
    ordered.insert(ordered.end(), present.begin(), present.end());
    return ordered;
}

std::vector<const Table*> Library::in_category(const std::string& category) const {
    std::vector<const Table*> list;
    for (const auto& table : tables_) {
        if (!table.hidden && table.category == category) {
            list.push_back(&table);
        }
    }
    std::sort(list.begin(), list.end(), [](const Table* a, const Table* b) { return a->name < b->name; });
    return list;
}

Lookup Library::lookup() const {
    // Variables nobody filled in fall back to the ".any" tables.
    return with_vars([this](const std::string& id) { return find(id); }, {});
}

Lookup Library::lookup(const Vars& vars) const {
    return with_vars([this](const std::string& id) { return find(id); }, vars);
}

std::optional<Result> Library::roll(const std::string& id, services::Random& random) const {
    const auto* table = find(id);
    if (!table) {
        return std::nullopt;
    }
    return rolltable::roll(*table, random, lookup());
}

} // namespace model::rolltable
