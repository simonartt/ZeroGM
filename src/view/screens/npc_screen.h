/*
 * SPDX-License-Identifier: MIT
 *
 * M5 NPC generator. One clean screen at a time, ESC goes back one step:
 *
 *   Sheet: one line per field, lock icons, N for a new NPC
 *     -> Field: the whole text of one field (lock, reroll, edit)
 *     -> Read: the whole NPC as text
 *     -> Options: people, gender, age, role, disposition, names, tone, detail
 *          -> Choices for one option
 *     -> Names: the name generator on its own
 *   H on any of them opens the full guide.
 *
 * Content comes from the content library (npc/ and names/ in the data
 * folder), so user files can add peoples, roles and tables.
 */

#pragma once

#include "base_screen.h"
#include "detail_view.h"
#include "list_view.h"
#include "npc.h"
#include "text_prompt.h"
#include "toast.h"
#include "i18n.h"

#include <array>
#include <memory>
#include <string>
#include <vector>

namespace screen {

class NpcScreen : public BaseScreen {
public:
    NpcScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets, services::Services& services);
    ~NpcScreen() override;

    bool handle_key(uint32_t key, bool long_pressed) override;
    bool text_entry_active() const override;
    view::KeyHints hints() const override;
    view::KeyHints help() const override;
    std::string help_badge() const override { return tr(i18n::tr("NPC")); }

private:
    enum class Mode { Sheet, Field, Read, Options, Choices, Names, Help };
    // What the choices list is choosing for.
    enum class ChoiceTarget { Option, NameStyle, NameGender };

    static constexpr std::size_t kSheetRows = 6;

    struct SheetRow {
        lv_obj_t* obj{nullptr};
        lv_obj_t* lock{nullptr};
        lv_obj_t* label{nullptr};
        lv_obj_t* value{nullptr};
    };

    void build_content(lv_obj_t* content) override;
    void build_sheet(lv_obj_t* parent);
    void build_field(lv_obj_t* parent);

    void set_mode(Mode mode);
    void show_sheet();
    void show_field(std::size_t index);
    void show_read();
    void show_options(std::size_t select = 0);
    void show_choices(ChoiceTarget target, const std::string& option_key);
    void show_names(bool new_batch);
    void show_help();
    void back_from_help();

    void refresh_sheet();
    void refresh_header();
    void move_sheet(int delta);

    // Actions
    void new_npc();
    void reroll_selected();
    void toggle_lock();
    void edit_selected();
    void save_to_campaign();
    void step_option(std::size_t index, int delta);
    void reset_option(std::size_t index);
    void step_name_setting(bool style, int delta);
    void use_name(const std::string& name);
    void reload();

    model::npc::Npc* current();
    const model::npc::Npc* current() const;
    std::vector<const model::npc::Field*> fields() const;
    const model::npc::Field* selected_field() const;
    std::string setting(const std::string& key) const;
    std::string choice_name(const std::string& option_key, const std::string& id) const;

    void load_state();
    void save_state();
    void message(const std::string& text, view::widgets::ToastTone tone = view::widgets::ToastTone::Default);
    bool confirm(const std::string& what, const std::string& prompt);

    void start_animation(bool whole_npc);
    void tick_animation();
    void stop_animation();
    void apply_theme();

    static void anim_timer_cb(lv_timer_t* timer);
    static void theme_cb(lv_observer_t* observer, lv_subject_t* subject);

    model::npc::Engine engine_;
    model::npc::State state_;
    std::size_t viewing_{0};      // history index on the sheet
    std::size_t selected_{0};     // index into the visible fields
    std::size_t first_row_{0};    // first visible field on the sheet

    Mode mode_{Mode::Sheet};
    Mode before_help_{Mode::Sheet};
    ChoiceTarget choice_target_{ChoiceTarget::Option};
    std::string choice_option_;   // option key while choosing
    std::size_t options_selected_{0};
    bool options_changed_{false};
    std::vector<std::string> names_;

    // Widgets
    lv_obj_t* header_{nullptr};
    lv_obj_t* header_badge_{nullptr};
    lv_obj_t* sheet_{nullptr};
    std::array<SheetRow, kSheetRows> rows_{};
    lv_obj_t* scroll_hint_{nullptr};
    std::unique_ptr<view::widgets::ListView> list_;
    std::unique_ptr<view::widgets::DetailView> guide_;
    std::unique_ptr<view::widgets::Toast> toast_;
    std::unique_ptr<view::widgets::TextPrompt> prompt_;

    lv_obj_t* field_{nullptr};
    lv_obj_t* field_title_{nullptr};
    lv_obj_t* field_badge_{nullptr};
    lv_obj_t* field_scroll_{nullptr};
    lv_obj_t* field_text_{nullptr};
    lv_obj_t* field_footer_{nullptr};

    lv_timer_t* anim_timer_{nullptr};
    uint32_t anim_start_{0};
    bool anim_whole_{false};
    std::vector<std::string> anim_names_;
    std::string anim_changed_;     // field keys changed by a reroll, ",key,"

    std::string pending_confirm_;
    uint32_t pending_confirm_at_{0};
};

} // namespace screen
