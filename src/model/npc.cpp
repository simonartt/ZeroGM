/*
 * SPDX-License-Identifier: MIT
 */

#include "npc.h"
#include "i18n.h"

#include <algorithm>
#include <cctype>
#include <regex>

namespace model::npc {
namespace {

using services::ContentIssue;
using services::Json;
using services::JsonKind;
using services::Validator;

std::string trim(const std::string& text) {
    std::size_t start = 0;
    std::size_t end = text.size();
    while (start < end && std::isspace(static_cast<unsigned char>(text[start]))) ++start;
    while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return text.substr(start, end - start);
}

std::string lower(std::string text) {
    for (auto& ch : text) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return text;
}

// "Ruined keep" -> "ruined_keep": ids usable inside table ids.
std::string make_id(const std::string& name) {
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

std::vector<std::string> string_list(const Json& value) {
    std::vector<std::string> list;
    if (value.is_string()) {
        list.push_back(value.get<std::string>());
    } else if (value.is_array()) {
        for (const auto& item : value) {
            if (item.is_string()) list.push_back(item.get<std::string>());
        }
    }
    return list;
}

std::map<std::string, std::vector<std::string>> string_list_map(const Json& value) {
    std::map<std::string, std::vector<std::string>> map;
    if (value.is_object()) {
        for (const auto& [key, item] : value.items()) {
            map[key] = string_list(item);
        }
    }
    return map;
}

void check_string_list_map(const Json& obj, const std::string& path, const char* key, Validator& v) {
    const auto* map = v.optional(obj, path, key, JsonKind::Object);
    if (!map) {
        return;
    }
    for (const auto& [name, value] : map->items()) {
        const auto item_path = Validator::join(Validator::join(path, key), name);
        if (value.is_array()) {
            for (std::size_t i = 0; i < value.size(); ++i) {
                v.expect(value[i], Validator::join(item_path, i), JsonKind::NonEmptyString);
            }
        } else {
            v.expect(value, item_path, JsonKind::NonEmptyString);
        }
    }
}

// Result text on one line: roll-again lists join with "; ".
std::string one_line(const std::string& text) {
    std::string out;
    std::size_t start = 0;
    while (start <= text.size()) {
        const auto newline = text.find('\n', start);
        auto line = trim(text.substr(start, newline == std::string::npos ? std::string::npos : newline - start));
        if (line.rfind("- ", 0) == 0) {
            line = trim(line.substr(2));
        }
        if (!line.empty()) {
            out += (out.empty() ? "" : "; ") + line;
        }
        if (newline == std::string::npos) {
            break;
        }
        start = newline + 1;
    }
    return out;
}

std::string capitalise(std::string text) {
    if (!text.empty()) {
        text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
    }
    return text;
}

// Regex that matches the concrete ids a template id can become.
std::regex template_regex(const std::string& id) {
    std::string pattern;
    std::size_t at = 0;
    while (at < id.size()) {
        const char ch = id[at];
        if (ch == '$') {
            std::size_t end = at + 1;
            while (end < id.size() &&
                   (std::isalnum(static_cast<unsigned char>(id[end])) || id[end] == '_' || id[end] == '-')) {
                ++end;
            }
            pattern += "[A-Za-z0-9_-]+";
            at = end;
            continue;
        }
        if (std::string("\\^$.|?*+()[]{}").find(ch) != std::string::npos) {
            pattern += '\\';
        }
        pattern += ch;
        ++at;
    }
    return std::regex(pattern);
}

} // namespace

// ---------------------------------------------------------------------------
// Generator definition

const Choice* Option::find(const std::string& id) const {
    for (const auto& choice : choices) {
        if (choice.id == id) {
            return &choice;
        }
    }
    return nullptr;
}

std::string Option::default_id() const {
    if (any) {
        return kAny;
    }
    if (find(fallback)) {
        return fallback;
    }
    return choices.empty() ? std::string() : choices.front().id;
}

const Option* Generator::option(const std::string& key) const {
    for (const auto& option : options) {
        if (option.key == key) return &option;
    }
    return nullptr;
}

const Field* Generator::field(const std::string& key) const {
    for (const auto& field : fields) {
        if (field.key == key) return &field;
    }
    return nullptr;
}

void register_schema(services::ContentLibrary& library) {
    library.register_schema(kGeneratorType, [](const Json& root, Validator& v) {
        v.require(root, "", "name", JsonKind::NonEmptyString);
        if (const auto* options = v.require(root, "", "options", JsonKind::Array)) {
            for (std::size_t i = 0; i < options->size(); ++i) {
                const auto& option = (*options)[i];
                const auto path = Validator::join("options", i);
                if (!v.expect(option, path, JsonKind::Object)) continue;
                v.require(option, path, "key", JsonKind::NonEmptyString);
                v.require(option, path, "label", JsonKind::NonEmptyString);
                v.require(option, path, "list", JsonKind::NonEmptyString);
                v.optional(option, path, "any", JsonKind::Boolean);
                v.optional(option, path, "default", JsonKind::NonEmptyString);
                v.optional(option, path, "tag", JsonKind::Boolean);
            }
        }
        if (const auto* fields = v.require(root, "", "fields", JsonKind::NonEmptyArray)) {
            for (std::size_t i = 0; i < fields->size(); ++i) {
                const auto& field = (*fields)[i];
                const auto path = Validator::join("fields", i);
                if (!v.expect(field, path, JsonKind::Object)) continue;
                v.require(field, path, "key", JsonKind::NonEmptyString);
                v.require(field, path, "label", JsonKind::NonEmptyString);
                const auto* table = v.optional(field, path, "table", JsonKind::NonEmptyString);
                const auto* option = v.optional(field, path, "option", JsonKind::NonEmptyString);
                if (!table && !option) {
                    v.fail(path, i18n::tr("needs a \"table\" to roll on or an \"option\" to show"));
                }
                v.optional(field, path, "hub", JsonKind::NonEmptyString);
                check_string_list_map(field, path, "when", v);
            }
        }
    });
}

std::optional<Generator> load_generator(const services::ContentLibrary& content, const std::string& id,
                                        std::vector<ContentIssue>& issues) {
    const auto* file = content.find(id);
    if (!file || file->type != kGeneratorType) {
        issues.push_back({id, "", i18n::tr("no generator file with this id")});
        return std::nullopt;
    }
    const auto label = file->path.filename().string();
    const auto& root = file->data;
    Generator generator;
    generator.id = file->id;
    generator.name = root.value("name", std::string(i18n::tr("Generator")));

    for (std::size_t i = 0; i < root["options"].size(); ++i) {
        const auto& json = root["options"][i];
        Option option;
        option.key = json.value("key", std::string());
        option.label = json.value("label", std::string());
        option.list = json.value("list", std::string());
        option.any = json.value("any", true);
        option.fallback = json.value("default", std::string());
        option.tag = json.value("tag", false);
        const auto* list = content.find(option.list);
        if (!list || list->type != "option_list") {
            issues.push_back({label, Validator::join("options", i),
                              i18n::tr("list \"")) + option.list + i18n::tr("\" is not an option_list file")});
            continue;
        }
        for (const auto& item : list->data["options"]) {
            Choice choice;
            if (item.is_string()) {
                choice.name = item.get<std::string>();
            } else {
                choice.name = item.value("name", std::string());
                choice.description = item.value("description", std::string());
                choice.id = item.value("id", std::string());
                choice.weight = std::max(1, item.value("weight", 1));
                if (item.contains("sets")) {
                    choice.sets = string_list_map(item["sets"]);
                }
            }
            if (choice.id.empty()) {
                choice.id = make_id(choice.name);
            }
            if (choice.id.empty() || choice.id == kAny || option.find(choice.id)) {
                continue;
            }
            option.choices.push_back(std::move(choice));
        }
        if (option.choices.empty()) {
            issues.push_back({label, Validator::join("options", i), i18n::tr("list \"") + option.list + i18n::tr("\" has no choices")});
            continue;
        }
        if (!option.any && !option.fallback.empty() && !option.find(option.fallback)) {
            issues.push_back({label, Validator::join("options", i),
                              i18n::tr("default \"") + option.fallback + i18n::tr("\" is not a choice in ") + option.list});
        }
        generator.options.push_back(std::move(option));
    }

    for (std::size_t i = 0; i < root["fields"].size(); ++i) {
        const auto& json = root["fields"][i];
        Field field;
        field.key = json.value("key", std::string());
        field.label = json.value("label", std::string());
        field.table = json.value("table", std::string());
        field.option = json.value("option", std::string());
        field.hub = json.value("hub", std::string());
        if (json.contains("when")) {
            field.when = string_list_map(json["when"]);
        }
        if (!field.option.empty() && !generator.option(field.option)) {
            issues.push_back({label, Validator::join("fields", i), i18n::tr("option \"") + field.option + i18n::tr("\" is not defined")});
            field.option.clear();
            if (field.table.empty()) continue;
        }
        generator.fields.push_back(std::move(field));
    }
    if (generator.fields.empty()) {
        issues.push_back({label, "fields", i18n::tr("no usable fields")});
        return std::nullopt;
    }
    return generator;
}

// ---------------------------------------------------------------------------
// Npc

std::string Npc::value(const std::string& key) const {
    const auto it = values.find(key);
    return it == values.end() ? std::string() : it->second;
}

Json Npc::to_json() const {
    Json json = Json::object();
    json["picks"] = picks;
    json["values"] = values;
    json["locked"] = std::vector<std::string>(locked.begin(), locked.end());
    json["time"] = time;
    if (!saved_id.empty()) {
        json["saved_id"] = saved_id;
        json["saved_campaign"] = saved_campaign;
    }
    return json;
}

std::optional<Npc> Npc::from_json(const Json& json) {
    if (!json.is_object() || !json.contains("values") || !json["values"].is_object()) {
        return std::nullopt;
    }
    Npc npc;
    for (const auto& [key, value] : json["values"].items()) {
        if (value.is_string()) npc.values[key] = value.get<std::string>();
    }
    if (json.contains("picks") && json["picks"].is_object()) {
        for (const auto& [key, value] : json["picks"].items()) {
            if (value.is_string()) npc.picks[key] = value.get<std::string>();
        }
    }
    for (const auto& key : string_list(json.value("locked", Json::array()))) {
        npc.locked.insert(key);
    }
    npc.time = json.value("time", static_cast<std::int64_t>(0));
    npc.saved_id = json.value("saved_id", std::string());
    npc.saved_campaign = json.value("saved_campaign", std::string());
    return npc;
}

// ---------------------------------------------------------------------------
// Engine

void Engine::load(const services::ContentLibrary& content, const std::string& generator_id) {
    issues_.clear();
    depends_.clear();
    tables_.load(content);
    generator_ = load_generator(content, generator_id, issues_);
    if (!generator_) {
        return;
    }
    const auto label = generator_id;
    for (const auto& field : generator_->fields) {
        if (!field.table.empty() && !tables_.find(rolltable::any_id(field.table))) {
            issues_.push_back({label, field.key,
                               i18n::tr("rolls on ") + field.table + i18n::tr(", but there is no ") + rolltable::any_id(field.table) +
                                   i18n::tr(" table")});
        }
        std::set<std::string> seen;
        std::set<std::string> vars;
        if (!field.table.empty()) {
            collect_vars(field.table, seen, vars);
        }
        std::set<std::string> options;
        for (const auto& var : vars) {
            if (generator_->option(var)) options.insert(var);
        }
        if (!field.option.empty()) {
            options.insert(field.option);
        }
        depends_[field.key] = std::move(options);
    }
}

void Engine::collect_vars(const std::string& table_id, std::set<std::string>& seen,
                          std::set<std::string>& vars) const {
    if (!seen.insert(table_id).second) {
        return;
    }
    std::vector<const rolltable::Table*> targets;
    if (rolltable::has_vars(table_id)) {
        for (const auto& name : rolltable::var_names(table_id)) {
            vars.insert(name);
        }
        const auto pattern = template_regex(table_id);
        for (const auto& table : tables_.all()) {
            if (std::regex_match(table.id, pattern)) {
                targets.push_back(&table);
            }
        }
    } else if (const auto* table = tables_.find(table_id)) {
        targets.push_back(table);
    }
    for (const auto* table : targets) {
        if (table->id != table_id && !seen.insert(table->id).second) {
            continue;
        }
        for (const auto& entry : table->entries) {
            for (const auto& ref : rolltable::references(entry.text)) {
                collect_vars(ref, seen, vars);
            }
        }
    }
}

std::set<std::string> Engine::depends_on(const std::string& field_key) const {
    const auto it = depends_.find(field_key);
    return it == depends_.end() ? std::set<std::string>() : it->second;
}

std::string Engine::pick(const Option& option, const Settings& settings, const rolltable::Vars& picks,
                         services::Random& random, const std::string& avoid) const {
    if (const auto it = settings.find(option.key); it != settings.end() && it->second != kAny) {
        if (option.find(it->second)) {
            return it->second;
        }
    }
    if (!option.any) {
        return option.default_id();
    }
    // Hints from the other picks, e.g. a dwarf hints at dwarvish names.
    std::vector<std::string> hinted;
    for (const auto& other : generator_->options) {
        if (other.key == option.key) continue;
        const auto picked = picks.find(other.key);
        if (picked == picks.end()) continue;
        const auto* choice = other.find(picked->second);
        if (!choice) continue;
        const auto sets = choice->sets.find(option.key);
        if (sets == choice->sets.end()) continue;
        for (const auto& id : sets->second) {
            if (option.find(id) && std::find(hinted.begin(), hinted.end(), id) == hinted.end()) {
                hinted.push_back(id);
            }
        }
    }
    if (!hinted.empty()) {
        if (hinted.size() > 1 && !avoid.empty()) {
            hinted.erase(std::remove(hinted.begin(), hinted.end(), avoid), hinted.end());
        }
        return random.pick(hinted);
    }
    std::vector<int> weights;
    for (const auto& choice : option.choices) {
        weights.push_back(option.choices.size() > 1 && choice.id == avoid ? 0 : choice.weight);
    }
    return option.choices[random.weighted_index(weights)].id;
}

std::string Engine::roll_field(const Field& field, const rolltable::Vars& picks, services::Random& random) const {
    if (field.shows_option()) {
        const auto* option = generator_->option(field.option);
        const auto it = picks.find(field.option);
        const auto* choice = option && it != picks.end() ? option->find(it->second) : nullptr;
        return choice ? choice->name : std::string();
    }
    const auto lookup = tables_.lookup(picks);
    const auto* table = lookup(field.table);
    if (!table) {
        return i18n::tr("(no table ") + rolltable::substitute(field.table, picks) + i18n::tr(")");
    }
    return capitalise(one_line(rolltable::roll(*table, random, lookup).text));
}

bool Engine::locked_owner(const Npc& npc, const std::string& option_key) const {
    for (const auto& field : generator_->fields) {
        if (field.option == option_key && npc.is_locked(field.key)) {
            return true;
        }
    }
    return false;
}

Npc Engine::generate(const Settings& settings, services::Random& random, const Npc* keep) const {
    Npc npc;
    if (!generator_) {
        return npc;
    }
    if (keep) {
        npc.locked = keep->locked;
    }
    for (const auto& option : generator_->options) {
        if (keep && locked_owner(*keep, option.key)) {
            if (const auto it = keep->picks.find(option.key); it != keep->picks.end() && option.find(it->second)) {
                npc.picks[option.key] = it->second;
                continue;
            }
        }
        npc.picks[option.key] = pick(option, settings, npc.picks, random);
    }
    for (const auto& field : generator_->fields) {
        if (keep && keep->is_locked(field.key) && keep->values.count(field.key)) {
            npc.values[field.key] = keep->value(field.key);
            continue;
        }
        npc.values[field.key] = roll_field(field, npc.picks, random);
    }
    return npc;
}

bool Engine::reroll(Npc& npc, const std::string& field_key, const Settings& settings,
                    services::Random& random) const {
    if (!generator_) return false;
    const auto* field = generator_->field(field_key);
    if (!field || npc.is_locked(field_key)) {
        return false;
    }
    std::set<std::string> changed;
    if (const auto* option = generator_->option(field->option)) {
        const auto setting = settings.find(option->key);
        const bool fixed = !option->any || (setting != settings.end() && setting->second != kAny &&
                                            option->find(setting->second));
        if (!fixed) {
            const auto* old_choice = option->find(npc.picks[option->key]);
            auto others = npc.picks;
            others.erase(option->key);
            const auto new_id = pick(*option, settings, others, random, npc.picks[option->key]);
            if (new_id != npc.picks[option->key]) {
                npc.picks[option->key] = new_id;
                changed.insert(option->key);
                // Options this one hints at follow it, unless set or locked.
                const auto* new_choice = option->find(new_id);
                std::set<std::string> hinted;
                for (const auto* choice : {old_choice, new_choice}) {
                    if (!choice) continue;
                    for (const auto& [key, ids] : choice->sets) hinted.insert(key);
                }
                for (const auto& key : hinted) {
                    const auto* other = generator_->option(key);
                    if (!other || locked_owner(npc, key)) continue;
                    const auto other_setting = settings.find(key);
                    if (other_setting != settings.end() && other_setting->second != kAny) continue;
                    const auto again = pick(*other, settings, npc.picks, random);
                    if (again != npc.picks[key]) {
                        npc.picks[key] = again;
                        changed.insert(key);
                    }
                }
            }
        } else if (field->shows_option()) {
            return false;
        }
    }
    npc.values[field_key] = roll_field(*field, npc.picks, random);
    if (!changed.empty()) {
        for (const auto& other : generator_->fields) {
            if (other.key == field_key || npc.is_locked(other.key)) continue;
            const auto deps = depends_on(other.key);
            const bool uses = std::any_of(changed.begin(), changed.end(),
                                          [&](const std::string& key) { return deps.count(key) > 0; });
            if (uses) {
                npc.values[other.key] = roll_field(other, npc.picks, random);
            }
        }
    }
    npc.saved_id.clear();
    npc.saved_campaign.clear();
    return true;
}

bool Engine::visible(const Npc& npc, const Field& field) const {
    for (const auto& [key, allowed] : field.when) {
        const auto it = npc.picks.find(key);
        if (it == npc.picks.end() || std::find(allowed.begin(), allowed.end(), it->second) == allowed.end()) {
            return false;
        }
    }
    return true;
}

std::vector<const Field*> Engine::visible_fields(const Npc& npc) const {
    std::vector<const Field*> list;
    if (!generator_) return list;
    for (const auto& field : generator_->fields) {
        if (visible(npc, field)) list.push_back(&field);
    }
    return list;
}

std::string Engine::display(const Npc& npc, const Field& field) const {
    return npc.value(field.key);
}

std::string Engine::display(const Npc& npc, const std::string& field_key) const {
    return npc.value(field_key);
}

std::string Engine::name(const Npc& npc) const {
    if (generator_) {
        for (const auto& field : generator_->fields) {
            if (field.hub == "name") return npc.value(field.key);
        }
    }
    return npc.value("name");
}

std::string Engine::summary(const Npc& npc) const {
    std::string text;
    if (!generator_) return text;
    for (const auto* field : visible_fields(npc)) {
        if (!field->shows_option()) continue;
        const auto value = npc.value(field->key);
        if (value.empty()) continue;
        text += text.empty() ? value : i18n::tr(", ") + lower(value);
    }
    return text;
}

std::string Engine::to_text(const Npc& npc) const {
    std::string text;
    for (const auto* field : visible_fields(npc)) {
        if (field->hub == "name") continue;
        const auto value = npc.value(field->key);
        if (value.empty()) continue;
        if (!text.empty()) text += "\n";
        text += field->label + i18n::tr(": ") + value;
    }
    return text;
}

campaign::Entry Engine::to_entry(const Npc& npc) const {
    campaign::Entry entry;
    entry.type = campaign::EntryType::Npc;
    entry.name = name(npc);
    if (entry.name.empty()) entry.name = i18n::tr("Unnamed NPC");
    std::string notes;
    for (const auto* field : visible_fields(npc)) {
        const auto value = npc.value(field->key);
        if (value.empty() || field->hub == "name") continue;
        if (!field->hub.empty() && campaign::find_field(campaign::EntryType::Npc, field->hub)) {
            entry.set_field(field->hub, value);
        } else {
            notes += field->label + i18n::tr(": ") + value + "\n";
        }
    }
    entry.notes = trim(notes);
    std::string tags;
    for (const auto& option : generator_ ? generator_->options : std::vector<Option>{}) {
        if (!option.tag) continue;
        const auto it = npc.picks.find(option.key);
        if (it == npc.picks.end()) continue;
        if (const auto* choice = option.find(it->second)) {
            tags += (tags.empty() ? "" : i18n::tr(", ")) + campaign::slugify(choice->name);
        }
    }
    entry.tags = campaign::parse_tags(tags);
    return entry;
}

std::vector<std::string> Engine::names(const std::string& style, const std::string& gender, std::size_t count,
                                       services::Random& random) const {
    std::vector<std::string> list;
    if (!generator_) return list;
    const Field* name_field = nullptr;
    for (const auto& field : generator_->fields) {
        if (field.hub == "name" && !field.table.empty()) {
            name_field = &field;
            break;
        }
    }
    if (!name_field) return list;
    rolltable::Vars vars;
    // Start from Any picks so hints and other variables have values.
    for (const auto& option : generator_->options) {
        vars[option.key] = pick(option, {}, vars, random);
    }
    if (const auto* option = name_field->option.empty() ? nullptr : generator_->option(name_field->option)) {
        vars[option->key] = style.empty() || style == kAny ? pick(*option, {}, {}, random) : style;
    }
    if (!gender.empty() && gender != kAny) {
        vars["gender"] = gender;
    } else if (const auto* option = generator_->option("gender")) {
        vars["gender"] = pick(*option, {}, {}, random);
    }
    const auto randomise_gender = gender.empty() || gender == kAny;
    const auto* gender_option = generator_->option("gender");
    for (std::size_t attempt = 0; attempt < count * 5 && list.size() < count; ++attempt) {
        if (randomise_gender && gender_option) {
            vars["gender"] = pick(*gender_option, {}, {}, random);
        }
        const auto name = roll_field(*name_field, vars, random);
        if (!name.empty() && std::find(list.begin(), list.end(), name) == list.end()) {
            list.push_back(name);
        }
    }
    return list;
}

// ---------------------------------------------------------------------------
// History and state

void History::add(Npc npc) {
    npcs_.push_front(std::move(npc));
    while (npcs_.size() > kMaxNpcs) {
        npcs_.pop_back();
    }
}

Json History::to_json() const {
    Json list = Json::array();
    for (const auto& npc : npcs_) {
        list.push_back(npc.to_json());
    }
    return list;
}

History History::from_json(const Json& json) {
    History history;
    if (!json.is_array()) return history;
    for (const auto& item : json) {
        if (auto npc = Npc::from_json(item)) {
            history.npcs_.push_back(std::move(*npc));
            if (history.npcs_.size() >= kMaxNpcs) break;
        }
    }
    return history;
}

Json State::to_json() const {
    Json json = Json::object();
    json["version"] = 1;
    json["settings"] = settings;
    json["npcs"] = history.to_json();
    json["name_style"] = name_style;
    json["name_gender"] = name_gender;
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
    if (json.contains("npcs")) {
        state.history = History::from_json(json["npcs"]);
    }
    state.name_style = json.value("name_style", std::string());
    state.name_gender = json.value("name_gender", std::string());
    return state;
}

} // namespace model::npc
