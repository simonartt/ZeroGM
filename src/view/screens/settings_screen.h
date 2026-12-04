/*
 * SPDX-License-Identifier: MIT
 *
 * Settings: theme, sounds, timer alarms, how the dice roller starts, and
 * resetting saved data. F/X choose a row, Z/C (or ENTER) change a setting,
 * ENTER twice erases on a reset row.
 */

#pragma once

#include "base_screen.h"
#include "list_view.h"
#include "settings.h"
#include "toast.h"
#include "i18n.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace screen {

class SettingsScreen : public BaseScreen {
public:
    SettingsScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets, services::Services& services);

    bool handle_key(uint32_t key, bool long_pressed) override;
    view::KeyHints hints() const override;
    view::KeyHints help() const override;
    std::string help_badge() const override { return tr(i18n::tr("SETTINGS")); }

private:
    enum class Row {
        Theme,
        Language,
        RollSound,
        AlarmSound,
        DefaultAlarm,
        StartFormula,
        ShakeToRoll,
        Reset,  // one per reset target
        About,
    };
    struct RowInfo {
        Row row;
        std::size_t index{0};  // reset target index
    };

    void build_content(lv_obj_t* content) override;
    void refresh();
    void change(int delta);
    void activate();
    void erase(std::size_t target_index);
    bool confirm(const std::string& what);
    void message(const std::string& text, view::widgets::ToastTone tone = view::widgets::ToastTone::Default);
    const RowInfo* selected_row() const;
    void save_dice_shake(bool enabled);
    bool dice_shake();
    void save_timers();

    std::unique_ptr<view::widgets::ListView> list_;
    std::unique_ptr<view::widgets::Toast> toast_;
    std::vector<RowInfo> rows_;
    model::settings::Settings settings_;
    bool motion_available_{false};
    std::string pending_confirm_;
    uint32_t pending_confirm_at_{0};
};

} // namespace screen
