/*
 * SPDX-License-Identifier: MIT
 *
 * M2 timers and counters. Three tabs:
 *   1 Timers   - named countdowns and stopwatches, several at once
 *   2 Counters - hit points, torches, ammo... with step, min / max, reset
 *   3 Rounds   - round counter and initiative order
 *
 * Left: a short list. Right: the selected item, large. Editing and the help
 * guide open as sub-screens. The state lives in the view model, so timers
 * keep running (and alerting) after leaving this screen.
 */

#pragma once

#include "base_screen.h"
#include "detail_view.h"
#include "list_view.h"
#include "table_tools.h"
#include "text_prompt.h"
#include "toast.h"
#include "i18n.h"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace screen {

class TimersScreen : public BaseScreen {
public:
    TimersScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets, services::Services& services);
    ~TimersScreen() override;

    bool handle_key(uint32_t key, bool long_pressed) override;
    bool text_entry_active() const override;
    view::KeyHints hints() const override;
    view::KeyHints help() const override;
    std::string help_badge() const override { return tr(i18n::tr("TIMERS")); }

private:
    enum class Tab { Timers = 0, Counters = 1, Rounds = 2 };
    enum class Mode { Main, Picker, Edit, Help };

    static constexpr std::size_t kVisibleRows = 4;

    struct Row {
        lv_obj_t* obj{nullptr};
        lv_obj_t* name{nullptr};
        lv_obj_t* value{nullptr};
    };

    struct Choice {
        std::string title;
        std::string subtitle;
        std::function<void()> action;
        std::function<void()> on_select;  // e.g. preview a sound
    };

    void build_content(lv_obj_t* content) override;
    void build_tabs(lv_obj_t* parent);
    void build_rows(lv_obj_t* parent);
    void build_panel(lv_obj_t* parent);

    model::table::TableTools& tools();
    Tab tab() const;
    void set_tab(Tab tab);
    void set_mode(Mode mode);
    std::size_t item_count() const;
    std::size_t& selected();
    void select(int delta);

    // Main keys per tab
    bool handle_timer_key(uint32_t key, char c);
    bool handle_counter_key(uint32_t key, char c);
    bool handle_round_key(uint32_t key, char c);
    bool handle_common_key(uint32_t key, char c);

    // Sub-screens
    void open_choices(const std::string& header, std::vector<Choice> choices);
    void open_new_menu();
    void open_edit_menu();
    void open_help();
    // For one timer, or the default sound when timer_index is empty.
    void open_sound_picker(std::optional<std::size_t> timer_index);
    void preview_sound(const std::string& id);
    void prompt(const std::string& title, const std::string& text, const std::string& placeholder,
                uint32_t max_length, std::function<void(const std::string&)> done);
    void defer(std::function<void()> action);

    // Actions
    void add_timer(model::table::Timer timer);
    void add_counter(model::table::Counter counter);
    void add_combatant_flow();
    void add_combatant(const std::string& name, const std::string& initiative_text);
    void set_counter_value();
    void set_initiative(std::size_t index);
    void duplicate_selected();
    void delete_selected();
    std::string unique_timer_name(const std::string& name) const;
    std::string unique_counter_name(const std::string& name) const;

    // Display
    void refresh();
    void refresh_tabs();
    void refresh_rows();
    void refresh_panel();
    void tick();
    void apply_theme();
    void pop_value();
    void message(const std::string& text, view::widgets::ToastTone tone = view::widgets::ToastTone::Default);
    bool confirm(const char* what);
    void save();

    static void tick_cb(lv_timer_t* timer);
    static void defer_timer_cb(lv_timer_t* timer);
    static void theme_cb(lv_observer_t* observer, lv_subject_t* subject);

    Mode mode_{Mode::Main};
    std::size_t first_row_{0};

    // Main view
    lv_obj_t* main_{nullptr};
    std::array<lv_obj_t*, 3> tab_labels_{};
    lv_obj_t* status_{nullptr};
    std::array<Row, kVisibleRows> rows_{};
    lv_obj_t* empty_{nullptr};
    lv_obj_t* panel_{nullptr};
    lv_obj_t* caption_{nullptr};
    lv_obj_t* big_{nullptr};
    lv_obj_t* line1_{nullptr};
    lv_obj_t* line2_{nullptr};
    lv_obj_t* bar_{nullptr};
    bool big_alert_{false};

    // Sub-screens
    lv_obj_t* header_{nullptr};
    std::unique_ptr<view::widgets::ListView> list_;
    std::vector<Choice> choices_;
    std::unique_ptr<view::widgets::DetailView> guide_;
    std::unique_ptr<view::widgets::TextPrompt> prompt_;
    std::unique_ptr<view::widgets::Toast> toast_;

    lv_timer_t* tick_timer_{nullptr};
    lv_timer_t* defer_timer_{nullptr};
    std::function<void()> deferred_;

    std::string pending_confirm_;
    uint32_t pending_confirm_at_{0};
};

} // namespace screen
