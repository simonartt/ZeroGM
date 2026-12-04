/*
 * SPDX-License-Identifier: MIT
 *
 * App-wide settings (settings.json) and resetting saved data.
 *
 * The theme lives in zerogm.conf with the template's config; the timer alarm
 * settings live in timers.json and shake-to-roll in dice.json, where the
 * background alarm service and the dice roller already read them.
 */

#pragma once

#include "data_store.h"
#include "json.h"

#include <string>
#include <vector>

namespace model::settings {

constexpr const char* kStore = "settings";

struct Settings {
    // Roll sounds in the dice roller and roll tables.
    bool roll_sound{true};
    // Formula the dice roller starts with. Empty: the last one typed.
    std::string start_formula;
    // UI language: "zh" for Chinese, "en" for the original English text.
    std::string language{"zh"};

    services::Json to_json() const;
    static Settings from_json(const services::Json& json);
};

// Formulas offered for "Dice start with". The first entry is empty (last used).
const std::vector<std::string>& start_formulas();

// Languages offered in Settings, as ids: "zh", "en".
const std::vector<std::string>& languages();

// Missing file: defaults. The first time, the old per-tool mute switches in
// dice.json and roll_history.json are carried over.
Settings load(const services::DataStore& store);
services::StoreResult save(const services::DataStore& store, const Settings& settings);
// Flips roll_sound, saves, and returns the new value.
bool toggle_roll_sound(const services::DataStore& store);

enum class ResetTarget {
    Dice,        // dice history and presets
    RollLog,     // roll table results
    Timers,      // timers, counters and the round tracker
    Generators,  // NPC and dungeon generator history and options
    Campaigns,   // every campaign, moved to campaigns/deleted/
    Everything,  // all of the above plus settings.json
};

struct ResetTargetInfo {
    ResetTarget target;
    const char* label;     // "dice history", after "Erase "
    const char* detail;    // one line on what goes and what stays
    const char* confirm;   // "erase the dice history"
};

const std::vector<ResetTargetInfo>& reset_targets();

// Removes the saved files for the target. Your own tables in content/, the
// export/ and import/ folders and the theme are always kept. Campaigns are
// moved to campaigns/deleted/ so they can be recovered by hand.
// Returns the number of files removed or moved.
std::size_t reset(const services::DataStore& store, ResetTarget target, std::string* error = nullptr);

} // namespace model::settings
