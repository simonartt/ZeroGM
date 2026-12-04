/*
 * SPDX-License-Identifier: MIT
 */

#include "settings_screen.h"

#include "asset_manager.h"
#include "dice_book.h"
#include "i18n.h"
#include "logger.h"
#include "motion_sensor.h"
#include "table_tools.h"
#include "ui_const.h"

#include <algorithm>
#include <cctype>

#ifndef ZEROGM_VERSION
#define ZEROGM_VERSION "dev"
#endif

namespace screen {
namespace {

using view::widgets::ToastTone;

constexpr const char* kDiceStore = "dice";
// Remember the row while the app runs.
std::size_t g_last_selected = 0;

const char* on_off(bool on) {
    return on ? i18n::tr("On") : i18n::tr("Off");
}

std::string formula_label(const std::string& formula) {
    return formula.empty() ? i18n::tr("Last used") : formula;
}

std::string sound_label(const std::string& id) {
    const auto* sound = model::table::find_alarm_sound(id);
    return sound ? sound->label : id;
}

// The badge shows the name of the language in that language.
std::string language_label(const std::string& id) {
    return id == "en" ? "English" : i18n::tr("Chinese");
}

} // namespace

SettingsScreen::SettingsScreen(viewmodel::BaseViewModel& view_model,
                               app::AssetManager& assets,
                               services::Services& services)
    : BaseScreen(view_model, assets, services) {
    settings_ = model::settings::load(this->services().store);
    motion_available_ = platform::MotionSensor().available();
    init();
}

void SettingsScreen::build_content(lv_obj_t* content) {
    rows_ = {
        {Row::Theme}, {Row::Language}, {Row::RollSound}, {Row::AlarmSound}, {Row::DefaultAlarm},
        {Row::StartFormula}, {Row::ShakeToRoll},
    };
    for (std::size_t i = 0; i < model::settings::reset_targets().size(); ++i) {
        rows_.push_back({Row::Reset, i});
    }
    rows_.push_back({Row::About});

    list_ = std::make_unique<view::widgets::ListView>(content, view_model(), assets());
    list_->build();
    refresh();
    list_->set_selected(std::min(g_last_selected, rows_.size() - 1));
    list_->set_on_selection_changed([this](std::size_t index) {
        g_last_selected = index;
        pending_confirm_.clear();
        refresh_hints();
    });
    list_->set_on_activate([this](std::size_t) { activate(); });

    toast_ = std::make_unique<view::widgets::Toast>(lv_obj_get_screen(content), view_model(), assets());
    toast_->build();
}

void SettingsScreen::refresh() {
    const auto& tools = view_model().table_tools();
    std::vector<view::widgets::ListItem> items;
    for (const auto& info : rows_) {
        view::widgets::ListItem item;
        switch (info.row) {
            case Row::Theme:
                item.icon = view_model().is_dark_mode() ? view::ICON_MOON : view::ICON_SUN;
                item.title = i18n::tr("Theme");
                item.subtitle = i18n::tr("T on the home screen also switches");
                item.badge = view_model().is_dark_mode() ? i18n::tr("Dark") : i18n::tr("Light");
                break;
            case Row::Language:
                item.icon = view::ICON_CHAT_TEXT;
                item.title = i18n::tr("Language");
                item.subtitle = i18n::tr("Chinese or English text");
                item.badge = language_label(settings_.language);
                break;
            case Row::RollSound:
                item.icon = view::ICON_DICE;
                item.title = i18n::tr("Roll sounds");
                item.subtitle = i18n::tr("Dice and roll tables (M there)");
                item.badge = on_off(settings_.roll_sound);
                break;
            case Row::AlarmSound:
                item.icon = view::ICON_HOURGLASS;
                item.title = i18n::tr("Timer alarms");
                item.subtitle = i18n::tr("Sound when a countdown ends");
                item.badge = on_off(!tools.muted);
                break;
            case Row::DefaultAlarm:
                item.icon = view::ICON_HOURGLASS;
                item.title = i18n::tr("Alarm sound");
                item.subtitle = i18n::tr("Default for timers, plays on change");
                item.badge = sound_label(tools.default_sound);
                break;
            case Row::StartFormula:
                item.icon = view::ICON_DICE;
                item.title = i18n::tr("Dice start with");
                item.subtitle = i18n::tr("Formula when the roller opens");
                item.badge = formula_label(settings_.start_formula);
                break;
            case Row::ShakeToRoll:
                item.icon = view::ICON_DICE;
                item.title = i18n::tr("Shake to roll");
                item.subtitle = motion_available_ ? i18n::tr("Shake the device to roll") : i18n::tr("No motion sensor found");
                item.badge = on_off(dice_shake());
                item.dimmed = !motion_available_;
                break;
            case Row::Reset: {
                const auto& target = model::settings::reset_targets()[info.index];
                item.icon = view::ICON_TRASH;
                item.title = std::string(i18n::tr("Erase ")) + target.label;
                item.subtitle = target.detail;
                break;
            }
            case Row::About:
                item.icon = view::ICON_INFO;
                item.title = std::string("ZeroGM ") + ZEROGM_VERSION;
                item.subtitle = i18n::tr("Data: ") + services().store.root().string();
                break;
        }
        items.push_back(std::move(item));
    }
    const auto keep = list_->selected();
    list_->set_items(std::move(items));
    list_->set_selected(std::min(keep, rows_.size() - 1));
}

const SettingsScreen::RowInfo* SettingsScreen::selected_row() const {
    if (!list_ || list_->selected() >= rows_.size()) {
        return nullptr;
    }
    return &rows_[list_->selected()];
}

bool SettingsScreen::dice_shake() {
    if (const auto json = services().store.load(kDiceStore)) {
        return model::dice::DiceBook::from_json(*json).shake_to_roll();
    }
    return model::dice::DiceBook::with_defaults().shake_to_roll();
}

void SettingsScreen::save_dice_shake(bool enabled) {
    auto& store = services().store;
    const auto json = store.load(kDiceStore);
    auto book = json ? model::dice::DiceBook::from_json(*json) : model::dice::DiceBook::with_defaults();
    book.set_shake_to_roll(enabled);
    if (auto result = store.save(kDiceStore, book.to_json()); !result) {
        LOG_WARN("settings: could not save dice: {}", result.error);
    }
}

void SettingsScreen::save_timers() {
    if (auto result = services().store.save(model::table::kStoreName, view_model().table_tools().to_json());
        !result) {
        LOG_WARN("settings: could not save timers: {}", result.error);
    }
}

void SettingsScreen::change(int delta) {
    const auto* info = selected_row();
    if (!info) {
        return;
    }
    auto& tools = view_model().table_tools();
    switch (info->row) {
        case Row::Theme:
            view_model().toggle_dark_mode();
            break;
        case Row::Language: {
            const auto& ids = model::settings::languages();
            const auto it = std::find(ids.begin(), ids.end(), settings_.language);
            const auto count = static_cast<int>(ids.size());
            const int at = it == ids.end() ? 0 : static_cast<int>(it - ids.begin());
            settings_.language = ids[static_cast<std::size_t>(((at + delta) % count + count) % count)];
            model::settings::save(services().store, settings_);
            i18n::set_language(i18n::language_from_id(settings_.language));
            break;
        }
        case Row::RollSound:
            settings_.roll_sound = !settings_.roll_sound;
            model::settings::save(services().store, settings_);
            services().sound.set_effects_enabled(settings_.roll_sound);
            break;
        case Row::AlarmSound:
            tools.muted = !tools.muted;
            save_timers();
            break;
        case Row::DefaultAlarm: {
            const auto& sounds = model::table::alarm_sounds();
            const auto it = std::find_if(sounds.begin(), sounds.end(),
                                         [&](const auto& s) { return tools.default_sound == s.id; });
            const auto count = static_cast<int>(sounds.size());
            const int at = it == sounds.end() ? 0 : static_cast<int>(it - sounds.begin());
            const auto& next = sounds[static_cast<std::size_t>(((at + delta) % count + count) % count)];
            tools.default_sound = next.id;
            save_timers();
            if (const auto file = model::table::alarm_sound_file(next.id); !file.empty()) {
                services().sound.play(assets().resolve(file));
            }
            break;
        }
        case Row::StartFormula: {
            const auto& formulas = model::settings::start_formulas();
            const auto it = std::find(formulas.begin(), formulas.end(), settings_.start_formula);
            const auto count = static_cast<int>(formulas.size());
            const int at = it == formulas.end() ? 0 : static_cast<int>(it - formulas.begin());
            settings_.start_formula = formulas[static_cast<std::size_t>(((at + delta) % count + count) % count)];
            model::settings::save(services().store, settings_);
            break;
        }
        case Row::ShakeToRoll:
            if (!motion_available_) {
                message(i18n::tr("No motion sensor found"), ToastTone::Warning);
                return;
            }
            save_dice_shake(!dice_shake());
            break;
        case Row::Reset:
            message(i18n::tr("ENTER twice erases this"), ToastTone::Warning);
            return;
        case Row::About:
            return;
    }
    refresh();
}

void SettingsScreen::activate() {
    const auto* info = selected_row();
    if (!info) {
        return;
    }
    if (info->row == Row::Reset) {
        const auto& target = model::settings::reset_targets()[info->index];
        if (confirm(target.confirm)) {
            erase(info->index);
        }
        return;
    }
    if (info->row == Row::About) {
        message(i18n::tr("Your own tables go in ") + (services().store.root() / "content").string());
        return;
    }
    change(1);
}

void SettingsScreen::erase(std::size_t target_index) {
    using model::settings::ResetTarget;
    const auto& target = model::settings::reset_targets()[target_index];
    std::string error;
    const auto count = model::settings::reset(services().store, target.target, &error);

    // Timers live in memory too (they run on every screen).
    if (target.target == ResetTarget::Timers || target.target == ResetTarget::Everything) {
        view_model().table_tools() = model::table::TableTools::with_defaults();
        save_timers();
    }
    if (target.target == ResetTarget::Everything) {
        settings_ = model::settings::Settings{};
        services().sound.set_effects_enabled(settings_.roll_sound);
    }
    refresh();
    if (!error.empty()) {
        LOG_WARN("settings: reset: {}", error);
        message(i18n::tr("Could not erase everything: ") + error, ToastTone::Error);
    } else if (count == 0 && target.target != ResetTarget::Timers) {
        message(i18n::tr("Nothing saved there yet"));
    } else {
        message(i18n::tr("Erased ") + std::string(target.label), ToastTone::Success);
    }
}

bool SettingsScreen::confirm(const std::string& what) {
    const uint32_t now = lv_tick_get();
    if (pending_confirm_ == what && lv_tick_elaps(pending_confirm_at_) < 3000) {
        pending_confirm_.clear();
        return true;
    }
    pending_confirm_ = what;
    pending_confirm_at_ = now;
    message(i18n::tr("Press ENTER again to ") + what, ToastTone::Warning);
    return false;
}

void SettingsScreen::message(const std::string& text, ToastTone tone) {
    if (toast_) {
        toast_->show(text, tone, tone == ToastTone::Warning ? 3000 : 1800);
    }
}

bool SettingsScreen::handle_key(uint32_t key, bool long_pressed) {
    if (long_pressed || !list_) {
        return false;
    }
    if (view::keys::is_left(key)) {
        change(-1);
        return true;
    }
    if (view::keys::is_right(key)) {
        change(1);
        return true;
    }
    if (key == ' ') {
        activate();
        return true;
    }
    return list_->handle_key(key);
}

view::KeyHints SettingsScreen::hints() const {
    const auto* info = selected_row();
    if (info && info->row == Row::Reset) {
        return {{"F/X", i18n::tr("Move")}, {"ENT x2", i18n::tr("Erase")}, {"ESC", i18n::tr("Home screen")}};
    }
    if (info && info->row == Row::About) {
        return {{"F/X", i18n::tr("Move")}, {"ESC", i18n::tr("Home screen")}};
    }
    return {{"F/X", i18n::tr("Move")}, {"Z/C ENT", i18n::tr("Change")}, {"ESC", i18n::tr("Home screen")}};
}

view::KeyHints SettingsScreen::help() const {
    return {
        {"F / X", i18n::tr("Choose a setting")},
        {"Fn+L / Fn+M", i18n::tr("Page up / down")},
        {"Z / C", i18n::tr("Change it (back / forward)")},
        {"ENTER or SPACE", i18n::tr("Change it")},
        {"", i18n::tr("Reset rows")},
        {"ENTER twice", i18n::tr("Erase that data")},
        {"", i18n::tr("Campaigns go to campaigns/deleted")},
        {"", i18n::tr("Your own tables are always kept")},
        {"ESC", i18n::tr("Back to home")},
    };
}

} // namespace screen
