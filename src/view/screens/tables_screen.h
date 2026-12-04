/*
 * SPDX-License-Identifier: MIT
 *
 * M3 roll tables. Four clean screens, one at a time:
 *   Categories -> Tables in a category -> Result (roll again, older / newer)
 *   Log: earlier results, newest first
 * plus the full guide on H. Tables come from the content library, so user
 * tables in <data dir>/content/ appear next to the built-in ones.
 */

#pragma once

#include "base_screen.h"
#include "detail_view.h"
#include "list_view.h"
#include "roll_tables.h"
#include "toast.h"
#include "i18n.h"

#include <memory>
#include <string>
#include <vector>

namespace screen {

class TablesScreen : public BaseScreen {
public:
    TablesScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets, services::Services& services);
    ~TablesScreen() override;

    bool handle_key(uint32_t key, bool long_pressed) override;
    view::KeyHints hints() const override;
    view::KeyHints help() const override;
    std::string help_badge() const override { return tr(i18n::tr("TABLES")); }

private:
    enum class Mode { Categories, Tables, Result, Log, Help };

    void build_content(lv_obj_t* content) override;
    void build_result(lv_obj_t* parent);

    void set_mode(Mode mode);
    void show_categories();
    void show_tables(const std::string& category);
    void show_log();
    void show_help();
    void show_result(std::size_t history_index, bool animate);

    void roll(const std::string& table_id);
    void save_to_campaign(std::size_t history_index);
    void reload();
    void load_state();
    void save_state();
    void message(const std::string& text, view::widgets::ToastTone tone = view::widgets::ToastTone::Default);
    bool confirm(const char* what);

    void start_animation();
    void tick_animation();
    void stop_animation();
    void apply_theme();

    static void anim_timer_cb(lv_timer_t* timer);
    static void theme_cb(lv_observer_t* observer, lv_subject_t* subject);

    model::rolltable::Library library_;
    model::rolltable::History history_;

    Mode mode_{Mode::Categories};
    Mode before_help_{Mode::Categories};
    Mode before_log_{Mode::Categories};
    std::vector<std::string> categories_;
    std::string category_;
    std::vector<const model::rolltable::Table*> tables_;
    std::size_t viewing_{0};   // history index shown on the result screen

    // Widgets
    lv_obj_t* header_{nullptr};
    lv_obj_t* header_badge_{nullptr};
    std::unique_ptr<view::widgets::ListView> list_;
    std::unique_ptr<view::widgets::DetailView> guide_;
    std::unique_ptr<view::widgets::Toast> toast_;

    lv_obj_t* result_{nullptr};
    lv_obj_t* result_title_{nullptr};
    lv_obj_t* result_roll_{nullptr};
    lv_obj_t* result_scroll_{nullptr};
    lv_obj_t* result_text_{nullptr};
    lv_obj_t* result_footer_{nullptr};

    lv_timer_t* anim_timer_{nullptr};
    uint32_t anim_start_{0};
    std::string anim_final_roll_;

    std::string pending_confirm_;
    uint32_t pending_confirm_at_{0};
};

} // namespace screen
