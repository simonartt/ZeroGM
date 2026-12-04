/*
 * SPDX-License-Identifier: MIT
 *
 * M1 dice roller: formula entry, quick-roll keys, advantage / disadvantage,
 * animated dice with a per-die breakdown, roll history and saved presets.
 * Shake the device to roll when it has an accelerometer.
 */

#pragma once

#include "base_screen.h"
#include "detail_view.h"
#include "die_shape.h"
#include "dice.h"
#include "dice_book.h"
#include "list_view.h"
#include "motion_sensor.h"
#include "shake_detector.h"
#include "text_input.h"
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

class DiceScreen : public BaseScreen {
public:
    DiceScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets, services::Services& services);
    ~DiceScreen() override;

    bool handle_key(uint32_t key, bool long_pressed) override;
    bool text_entry_active() const override;
    view::KeyHints hints() const override;
    view::KeyHints help() const override;
    std::string help_badge() const override { return tr(i18n::tr("DICE")); }

private:
    enum class Mode { Roller, Editing, History, Presets, Notation };

    static constexpr std::size_t kMaxTiles = 14;

    struct Tile {
        std::unique_ptr<view::widgets::DieShape> shape;
        const model::dice::Die* die{nullptr};  // nullptr: the "+N" overflow die
        int overflow{0};
        bool settled{true};
        bool landing{false};                   // gliding into its slot
        uint32_t land_at{0};                   // ms after the roll started
        uint32_t next_face_at{0};
        float x{0}, y{0};                      // top-left, arena coordinates
        float vx{0}, vy{0};                    // px per ms
        float spin{0};                         // degrees per ms
        float from_x{0}, from_y{0}, from_angle{0};
        float slot_x{0}, slot_y{0};
    };

    void build_content(lv_obj_t* content) override;
    void build_roller(lv_obj_t* parent);

    // Rolling
    bool roll(const std::string& formula, const std::string& label = {});
    void quick_roll(int sides);
    void start_animation();
    void finish_animation();
    void tick_animation();
    void settle_tile(Tile& tile, bool animate);
    void layout_slots();
    void show_total(bool animate);
    bool animating() const { return anim_timer_ != nullptr; }

    // Modes and lists
    void set_mode(Mode mode);
    void begin_edit();
    void end_edit(bool roll_it);
    void refresh_history();
    void refresh_presets();
    void new_preset(const std::string& formula);
    void edit_preset_formula(std::size_t index);
    void rename_preset(std::size_t index);
    bool confirm(const char* what);
    void defer(std::function<void()> action);
    void open_notation();

    // Display
    void update_status();
    void set_status(const std::string& text, bool error = false);
    void style_tile(Tile& tile);
    void apply_theme();
    void message(const std::string& text, view::widgets::ToastTone tone = view::widgets::ToastTone::Default);
    std::string current_formula() const;

    void save();
    void play_sound();
    void poll_motion();

    static void anim_timer_cb(lv_timer_t* timer);
    static void motion_timer_cb(lv_timer_t* timer);
    static void defer_timer_cb(lv_timer_t* timer);
    static void theme_cb(lv_observer_t* observer, lv_subject_t* subject);

    model::dice::DiceBook book_;
    Mode mode_{Mode::Roller};
    std::string edit_backup_;

    // Last roll
    std::optional<model::dice::RollResult> result_;
    std::string result_label_;

    // Widgets
    lv_obj_t* roller_{nullptr};
    std::unique_ptr<view::widgets::TextInput> formula_;
    lv_obj_t* arena_{nullptr};
    lv_obj_t* hint_{nullptr};
    lv_obj_t* total_box_{nullptr};
    lv_obj_t* caption_{nullptr};
    lv_obj_t* total_{nullptr};
    lv_obj_t* count_{nullptr};
    bool status_error_{false};
    Mode notation_return_{Mode::Roller};
    std::unique_ptr<view::widgets::DetailView> notation_;
    std::array<Tile, kMaxTiles> tiles_{};
    std::size_t tile_count_{0};
    std::unique_ptr<view::widgets::ListView> list_;
    std::unique_ptr<view::widgets::TextPrompt> prompt_;
    std::unique_ptr<view::widgets::Toast> toast_;
    const lv_font_t* tile_font_{nullptr};
    const lv_font_t* tile_font_small_{nullptr};

    // Animation
    lv_timer_t* anim_timer_{nullptr};
    uint32_t anim_start_{0};
    uint32_t last_tick_{0};

    // Confirmation for destructive keys: press twice within a few seconds.
    std::string pending_confirm_;
    uint32_t pending_confirm_at_{0};

    // Deferred action (e.g. a second prompt opened from the first one's callback)
    lv_timer_t* defer_timer_{nullptr};
    std::function<void()> deferred_;

    // Shake to roll
    platform::MotionSensor motion_;
    model::ShakeDetector shake_;
    lv_timer_t* motion_timer_{nullptr};
};

} // namespace screen
