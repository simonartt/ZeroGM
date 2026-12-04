/*
 * SPDX-License-Identifier: MIT
 *
 * M6 dungeon generator. One clean screen at a time, ESC goes back one step:
 *
 *   Map: the dungeon drawn to fit, arrows walk from room to room, the strip
 *        under the map says what is in the selected room
 *     -> Room: everything in one room (exits, encounter, trap, treasure...)
 *     -> Rooms: the room-by-room list
 *     -> Overview: origin, fate, inhabitants, goal, hook, wandering table
 *     -> Wandering: a d6 roll on the wandering table
 *     -> Options: theme, size, difficulty, layout and the seed
 *          -> Choices for one option
 *     -> Earlier: the last dungeons
 *   H on any of them opens the full guide.
 */

#pragma once

#include "base_screen.h"
#include "detail_view.h"
#include "die_shape.h"
#include "dungeon.h"
#include "dungeon_map.h"
#include "list_view.h"
#include "text_prompt.h"
#include "toast.h"
#include "i18n.h"

#include <memory>
#include <optional>
#include <string>

namespace screen {

class DungeonScreen : public BaseScreen {
public:
    DungeonScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets, services::Services& services);
    ~DungeonScreen() override;

    bool handle_key(uint32_t key, bool long_pressed) override;
    bool text_entry_active() const override;
    view::KeyHints hints() const override;
    view::KeyHints help() const override;
    std::string help_badge() const override { return tr(i18n::tr("DUNGEON")); }

private:
    enum class Mode { Map, Room, Rooms, Overview, Wander, Options, Choices, Earlier, Help };

    void build_content(lv_obj_t* content) override;
    void build_map(lv_obj_t* parent);
    void build_room(lv_obj_t* parent);
    void build_wander(lv_obj_t* parent);

    void set_mode(Mode mode);
    void show_map();
    void show_room(int room);
    void show_rooms();
    void show_overview();
    void show_wander();
    void show_options(std::size_t select = 0);
    void show_choices(const std::string& option_key);
    void show_earlier();
    void show_help();
    void back_from_help();

    void refresh_map();
    void refresh_strip();
    void select_room(int room);

    // Actions
    void new_dungeon(std::optional<model::dungeon::Seed> seed = std::nullopt);
    void walk(int dx, int dy);
    void reroll_room(int room);
    void toggle_visited(int room);
    void roll_wandering();
    void save_to_campaign();
    void step_option(std::size_t index, int delta);
    void reset_option(std::size_t index);
    void enter_seed();
    void change_zoom(int delta);
    void reload();
    bool digit_jump(char c);

    model::dungeon::Dungeon* current();
    const model::dungeon::Dungeon* current() const;
    std::string setting(const std::string& key) const;
    std::string choice_label(const std::string& option_key, const std::string& id) const;

    void load_state();
    void save_state();
    void message(const std::string& text, view::widgets::ToastTone tone = view::widgets::ToastTone::Default);
    bool confirm(const std::string& what, const std::string& prompt);

    void tick_wander();
    void stop_wander();
    void apply_theme();

    static void wander_timer_cb(lv_timer_t* timer);
    static void theme_cb(lv_observer_t* observer, lv_subject_t* subject);

    model::dungeon::Engine engine_;
    model::dungeon::State state_;
    std::size_t viewing_{0};      // history index
    int room_{0};                 // selected room
    int zoom_{0};

    Mode mode_{Mode::Map};
    Mode before_help_{Mode::Map};
    Mode before_wander_{Mode::Map};
    std::string choice_option_;
    std::size_t options_selected_{0};
    bool options_changed_{false};

    // Widgets
    lv_obj_t* header_{nullptr};
    lv_obj_t* badge_{nullptr};
    lv_obj_t* map_frame_{nullptr};
    std::unique_ptr<view::widgets::DungeonMap> map_;
    lv_obj_t* strip_title_{nullptr};
    lv_obj_t* strip_info_{nullptr};
    std::unique_ptr<view::widgets::ListView> list_;
    std::unique_ptr<view::widgets::DetailView> guide_;
    std::unique_ptr<view::widgets::Toast> toast_;
    std::unique_ptr<view::widgets::TextPrompt> prompt_;

    lv_obj_t* room_view_{nullptr};
    lv_obj_t* room_title_{nullptr};
    lv_obj_t* room_badge_{nullptr};
    lv_obj_t* room_scroll_{nullptr};
    lv_obj_t* room_text_{nullptr};
    lv_obj_t* room_footer_{nullptr};

    lv_obj_t* wander_{nullptr};
    lv_obj_t* wander_title_{nullptr};
    lv_obj_t* wander_text_{nullptr};
    lv_obj_t* wander_footer_{nullptr};
    std::unique_ptr<view::widgets::DieShape> wander_die_;
    lv_timer_t* wander_timer_{nullptr};
    uint32_t wander_start_{0};
    std::size_t wander_result_{0};
    int wander_face_{1};

    std::string digits_;
    uint32_t digits_at_{0};
    std::string pending_confirm_;
    uint32_t pending_confirm_at_{0};
};

} // namespace screen
