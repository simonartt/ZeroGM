/*
 * SPDX-License-Identifier: MIT
 */

#include "dice_book.h"
#include "i18n.h"

#include <algorithm>

namespace model::dice {
namespace {

std::string string_field(const services::Json& obj, const char* key) {
    const auto it = obj.find(key);
    return it != obj.end() && it->is_string() ? it->get<std::string>() : std::string();
}

template <typename T>
T number_field(const services::Json& obj, const char* key, T fallback) {
    const auto it = obj.find(key);
    return it != obj.end() && it->is_number_integer() ? it->get<T>() : fallback;
}

bool bool_field(const services::Json& obj, const char* key, bool fallback) {
    const auto it = obj.find(key);
    return it != obj.end() && it->is_boolean() ? it->get<bool>() : fallback;
}

} // namespace

HistoryEntry HistoryEntry::from_roll(const RollResult& roll, std::string label, std::int64_t time) {
    HistoryEntry entry;
    entry.label = std::move(label);
    entry.formula = roll.formula;
    entry.total = roll.total;
    entry.breakdown = roll.breakdown();
    entry.natural_max = roll.any_natural_max();
    entry.natural_min = roll.any_natural_min();
    entry.time = time;
    return entry;
}

void DiceBook::add(HistoryEntry entry) {
    history_.push_front(std::move(entry));
    while (history_.size() > kMaxHistory) {
        history_.pop_back();
    }
}

bool DiceBook::add_preset(Preset preset) {
    if (presets_.size() >= kMaxPresets || !parse(preset.formula).ok()) {
        return false;
    }
    presets_.push_back(std::move(preset));
    return true;
}

bool DiceBook::update_preset(std::size_t index, Preset preset) {
    if (index >= presets_.size() || !parse(preset.formula).ok()) {
        return false;
    }
    presets_[index] = std::move(preset);
    return true;
}

void DiceBook::remove_preset(std::size_t index) {
    if (index < presets_.size()) {
        presets_.erase(presets_.begin() + static_cast<std::ptrdiff_t>(index));
    }
}

std::size_t DiceBook::move_preset(std::size_t index, int delta) {
    if (index >= presets_.size()) {
        return index;
    }
    const auto target = static_cast<long>(index) + delta;
    if (target < 0 || target >= static_cast<long>(presets_.size())) {
        return index;
    }
    std::swap(presets_[index], presets_[static_cast<std::size_t>(target)]);
    return static_cast<std::size_t>(target);
}

void DiceBook::set_quick_count(int count) {
    quick_count_ = std::clamp(count, 1, kMaxCount);
}

services::Json DiceBook::to_json() const {
    services::Json history = services::Json::array();
    for (const auto& entry : history_) {
        history.push_back({
            {"label", entry.label},
            {"formula", entry.formula},
            {"total", entry.total},
            {"breakdown", entry.breakdown},
            {"max", entry.natural_max},
            {"min", entry.natural_min},
            {"time", entry.time},
        });
    }
    services::Json presets = services::Json::array();
    for (const auto& preset : presets_) {
        presets.push_back({{"name", preset.name}, {"formula", preset.formula}});
    }
    return {
        {"version", 1},
        {"last_formula", last_formula_},
        {"quick_count", quick_count_},
        {"muted", muted_},
        {"shake_to_roll", shake_to_roll_},
        {"presets", presets},
        {"history", history},
    };
}

DiceBook DiceBook::with_defaults() {
    DiceBook book;
    book.presets_ = {
        {i18n::tr("Check"), "1d20"},
        {i18n::tr("Advantage"), "2d20kh1"},
        {i18n::tr("Disadvantage"), "2d20kl1"},
        {i18n::tr("Ability scores"), "4d6dl1"},
        {i18n::tr("Fireball"), "8d6"},
        {i18n::tr("Fudge"), "4dF"},
        {i18n::tr("Percentile"), "d%"},
        {i18n::tr("Dice pool"), "6d10>=8"},
    };
    return book;
}

DiceBook DiceBook::from_json(const services::Json& json) {
    DiceBook book = with_defaults();
    if (!json.is_object()) {
        return book;
    }
    const auto last = string_field(json, "last_formula");
    if (!last.empty()) {
        book.last_formula_ = last;
    }
    book.set_quick_count(number_field<int>(json, "quick_count", 1));
    book.muted_ = bool_field(json, "muted", false);
    book.shake_to_roll_ = bool_field(json, "shake_to_roll", true);

    if (const auto it = json.find("presets"); it != json.end() && it->is_array()) {
        book.presets_.clear();
        for (const auto& item : *it) {
            if (!item.is_object()) {
                continue;
            }
            Preset preset{string_field(item, "name"), string_field(item, "formula")};
            if (preset.name.empty()) {
                preset.name = preset.formula;
            }
            book.add_preset(std::move(preset));
        }
    }
    if (const auto it = json.find("history"); it != json.end() && it->is_array()) {
        for (const auto& item : *it) {
            if (!item.is_object() || book.history_.size() >= kMaxHistory) {
                continue;
            }
            HistoryEntry entry;
            entry.label = string_field(item, "label");
            entry.formula = string_field(item, "formula");
            entry.total = number_field<int>(item, "total", 0);
            entry.breakdown = string_field(item, "breakdown");
            entry.natural_max = bool_field(item, "max", false);
            entry.natural_min = bool_field(item, "min", false);
            entry.time = number_field<std::int64_t>(item, "time", 0);
            if (!entry.formula.empty()) {
                book.history_.push_back(std::move(entry));
            }
        }
    }
    return book;
}

} // namespace model::dice
