/*
 * SPDX-License-Identifier: MIT
 */

#include "dice_screen.h"

#include "asset_manager.h"
#include "bindings.h"
#include "logger.h"
#include "settings.h"
#include "theme.h"
#include "i18n.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <ctime>

namespace screen {
namespace {

using model::dice::DiceBook;
using model::dice::Die;
using model::dice::HistoryEntry;
using model::dice::RollResult;
using view::widgets::ToastTone;

constexpr const char* kStateName = "dice";
constexpr const char* kRollSound = "audio/click.wav";

// Layout of the 320 x 110 content area.
constexpr int32_t kPad = 4;
constexpr int32_t kFormulaHeight = 24;
constexpr int32_t kArenaY = 30;
constexpr int32_t kArenaWidth = 228;
constexpr int32_t kArenaHeight = 78;
constexpr int32_t kDieSize = 30;
constexpr int32_t kDieGap = 2;
constexpr std::size_t kColumns = 7;

// Animation timing (ms).
constexpr uint32_t kTickMs = 16;
constexpr uint32_t kFirstLand = 560;
constexpr uint32_t kLandStep = 40;
constexpr uint32_t kLastLand = 1000;
constexpr uint32_t kGlideMs = 230;

// Quick-roll keys 1..8.
constexpr std::array<int, 8> kQuickSides = {4, 6, 8, 10, 12, 20, 100, 0};  // 0 = Fudge

const lv_font_t* or_default(const lv_font_t* font, const lv_font_t* fallback) {
    return font ? font : fallback;
}

std::int64_t now_seconds() {
    return static_cast<std::int64_t>(std::time(nullptr));
}

std::string clock_text(std::int64_t seconds) {
    if (seconds <= 0) {
        return {};
    }
    const std::time_t t = static_cast<std::time_t>(seconds);
    const std::tm* local = std::localtime(&t);
    if (!local) {
        return {};
    }
    char text[8];
    std::strftime(text, sizeof(text), "%H:%M", local);
    return text;
}

int random_face(const Die& die, services::Random& random) {
    return die.fudge ? random.range(-1, 1) : random.roll(die.sides);
}

std::string face_text(const Die& die, int value) {
    Die copy = die;
    copy.value = value;
    return copy.face();
}

void anim_scale_cb(void* obj, int32_t value) {
    lv_obj_set_style_transform_scale(static_cast<lv_obj_t*>(obj), value, 0);
}

void pop(lv_obj_t* obj, int32_t from, uint32_t time_ms, lv_anim_path_cb_t path) {
    lv_obj_set_style_transform_pivot_x(obj, LV_PCT(50), 0);
    lv_obj_set_style_transform_pivot_y(obj, LV_PCT(50), 0);
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, obj);
    lv_anim_set_exec_cb(&anim, anim_scale_cb);
    lv_anim_set_values(&anim, from, LV_SCALE_NONE);
    lv_anim_set_duration(&anim, time_ms);
    lv_anim_set_path_cb(&anim, path);
    lv_anim_start(&anim);
}

} // namespace

DiceScreen::DiceScreen(viewmodel::BaseViewModel& view_model,
                       app::AssetManager& assets,
                       services::Services& services)
    : BaseScreen(view_model, assets, services) {
    std::string error;
    const auto state = this->services().store.load(kStateName, &error);
    if (!error.empty()) {
        LOG_WARN("dice: {}", error);
    }
    book_ = state ? DiceBook::from_json(*state) : DiceBook::with_defaults();
    init();

    if (motion_.available()) {
        LOG_INFO("dice: accelerometer at {}", motion_.device().string());
        motion_timer_ = lv_timer_create(motion_timer_cb, 40, this);
    }
}

DiceScreen::~DiceScreen() {
    for (auto** timer : {&anim_timer_, &motion_timer_, &defer_timer_}) {
        if (*timer) {
            lv_timer_delete(*timer);
            *timer = nullptr;
        }
    }
}

// ---------------------------------------------------------------------------
// Building

void DiceScreen::build_content(lv_obj_t* content) {
    tile_font_ = or_default(assets().load_standard_font(14), &lv_font_montserrat_14);
    tile_font_small_ = or_default(assets().load_standard_font(11), &lv_font_montserrat_10);

    roller_ = lv_obj_create(content);
    lv_obj_remove_style_all(roller_);
    lv_obj_set_size(roller_, LV_PCT(100), LV_PCT(100));
    lv_obj_clear_flag(roller_, LV_OBJ_FLAG_SCROLLABLE);
    build_roller(roller_);

    list_ = std::make_unique<view::widgets::ListView>(content, view_model(), assets());
    list_->build();
    lv_obj_add_flag(list_->root(), LV_OBJ_FLAG_HIDDEN);

    notation_ = std::make_unique<view::widgets::DetailView>(content, view_model(), assets());
    notation_->build();
    notation_->set_title(i18n::tr("Dice notation"));
    notation_->set_body(
        std::string(i18n::tr("2d6+3  -  two six-sided dice plus 3\n")) +
        i18n::tr("d20  -  one die, the count defaults to 1\n") +
        i18n::tr("2d6+1d4-1  -  mix groups and numbers\n") +
        i18n::tr("d%  or  d100  -  percentile, 1 to 100\n") +
        i18n::tr("4dF  -  Fudge dice, each -1, 0 or +1\n") +
        i18n::tr("4d6kh3  -  keep the 3 highest (k3 also works)\n") +
        i18n::tr("2d20kl1  -  keep the lowest (disadvantage)\n") +
        i18n::tr("4d6dl1  -  drop the lowest; dh drops the highest\n") +
        i18n::tr("3d6!  -  exploding: a 6 adds another die\n") +
        i18n::tr("d10!>=9  -  explode on 9 or more\n") +
        i18n::tr("2d6r1  -  reroll 1s once; r<3 rerolls 1 and 2\n") +
        i18n::tr("6d10>=8  -  count hits: dice showing 8 or more\n") +
        i18n::tr("5d6<=2  -  count dice showing 2 or less\n") +
        "\n" +
        i18n::tr("On the dice: green is the highest face, red is a 1, grey was dropped, ") +
        i18n::tr("an amber outline is an extra die from an explosion and a blue outline ") +
        i18n::tr("was rerolled. History (H) shows every die of every roll."));
    lv_obj_add_flag(notation_->root(), LV_OBJ_FLAG_HIDDEN);

    auto* screen_root = lv_obj_get_screen(content);
    prompt_ = std::make_unique<view::widgets::TextPrompt>(screen_root, view_model(), assets());
    prompt_->build();
    toast_ = std::make_unique<view::widgets::Toast>(screen_root, view_model(), assets());
    toast_->build();

    reactive::observe_obj(roller_, view_model().dark_mode_subject(), theme_cb, this);
    apply_theme();
    update_status();
}

void DiceScreen::build_roller(lv_obj_t* parent) {
    formula_ = std::make_unique<view::widgets::TextInput>(parent, view_model(), assets());
    formula_->build();
    formula_->set_label("");
    formula_->set_placeholder(i18n::tr("Type a formula, e.g. 2d6+3"));
    formula_->set_max_length(80);
    // Settings can pin the formula the roller starts with.
    const auto start = model::settings::load(services().store).start_formula;
    formula_->set_text(start.empty() ? book_.last_formula() : start);
    lv_obj_set_width(formula_->root(), view::kScreenWidth - 2 * kPad);
    formula_->set_height(kFormulaHeight);
    lv_obj_align(formula_->root(), LV_ALIGN_TOP_LEFT, kPad, 2);
    formula_->set_on_submit([this](const std::string&) { end_edit(true); });
    formula_->set_on_cancel([this]() { end_edit(false); });
    formula_->set_on_change([this](const std::string& text) {
        const auto parsed = model::dice::parse(text);
        if (parsed.ok()) {
            set_status(i18n::tr("ENTER to roll\nTAB: notation help"));
        } else {
            set_status(parsed.error, true);
        }
    });

    // The dice bounce around inside the arena, then line up.
    arena_ = lv_obj_create(parent);
    lv_obj_remove_style_all(arena_);
    lv_obj_set_pos(arena_, kPad, kArenaY);
    lv_obj_set_size(arena_, kArenaWidth, kArenaHeight);
    lv_obj_clear_flag(arena_, LV_OBJ_FLAG_SCROLLABLE);

    hint_ = lv_label_create(arena_);
    lv_obj_set_width(hint_, kArenaWidth - 8);
    lv_label_set_long_mode(hint_, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(hint_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(hint_, or_default(assets().load_standard_font(12, app::StandardFontWeight::Regular),
                                                 &lv_font_montserrat_12), 0);
    lv_obj_center(hint_);

    for (auto& tile : tiles_) {
        tile.shape = std::make_unique<view::widgets::DieShape>(arena_, kDieSize);
        tile.shape->build();
        tile.shape->set_font(tile_font_);
        lv_obj_add_flag(tile.shape->root(), LV_OBJ_FLAG_HIDDEN);
    }

    total_box_ = lv_obj_create(parent);
    lv_obj_remove_style_all(total_box_);
    const int32_t box_x = kPad + kArenaWidth + 4;
    lv_obj_set_pos(total_box_, box_x, kArenaY);
    lv_obj_set_size(total_box_, view::kScreenWidth - box_x - kPad, kArenaHeight);
    lv_obj_clear_flag(total_box_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(total_box_, 6, 0);
    lv_obj_set_style_bg_opa(total_box_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(total_box_, 1, 0);

    const auto* small_font = or_default(assets().load_standard_font(11), &lv_font_montserrat_10);
    caption_ = lv_label_create(total_box_);
    lv_obj_set_width(caption_, LV_PCT(100));
    lv_label_set_long_mode(caption_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(caption_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(caption_, small_font, 0);
    lv_obj_align(caption_, LV_ALIGN_TOP_MID, 0, 4);
    lv_label_set_text(caption_, i18n::tr("READY"));

    total_ = lv_label_create(total_box_);
    lv_obj_set_style_text_font(total_, or_default(assets().load_standard_font(32), &lv_font_montserrat_28), 0);
    lv_obj_align(total_, LV_ALIGN_CENTER, 0, 0);
    lv_label_set_text(total_, "-");

    count_ = lv_label_create(total_box_);
    lv_obj_set_width(count_, LV_PCT(100));
    lv_obj_set_style_text_align(count_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(count_, small_font, 0);
    lv_obj_align(count_, LV_ALIGN_BOTTOM_MID, 0, -4);
}

// ---------------------------------------------------------------------------
// Rolling

std::string DiceScreen::current_formula() const {
    return formula_ ? formula_->text() : std::string();
}

bool DiceScreen::roll(const std::string& formula, const std::string& label) {
    const auto parsed = model::dice::parse(formula);
    if (!parsed.ok()) {
        set_status(parsed.error, true);
        return false;
    }
    if (animating()) {
        finish_animation();
    }

    const std::string canonical = parsed.formula->to_string();
    result_ = model::dice::roll(*parsed.formula, services().random);
    result_label_ = label;

    // Show the formula the way it was typed when it came from the input,
    // otherwise the canonical form.
    if (formula_ && formula_->text() != formula) {
        formula_->set_text(formula);
    }
    book_.set_last_formula(formula);
    book_.add(HistoryEntry::from_roll(*result_, label, now_seconds()));
    save();

    start_animation();
    return true;
}

void DiceScreen::quick_roll(int sides) {
    const std::string formula = sides == 0 ? std::to_string(book_.quick_count()) + "dF"
                                           : model::dice::quick_formula(book_.quick_count(), sides);
    roll(formula);
}

void DiceScreen::layout_slots() {
    const std::size_t columns = std::min(tile_count_, kColumns);
    const std::size_t rows = (tile_count_ + kColumns - 1) / kColumns;
    if (columns == 0) {
        return;
    }
    const float step = static_cast<float>(kDieSize + kDieGap);
    const float width = static_cast<float>(columns) * step - kDieGap;
    const float height = static_cast<float>(rows) * step - kDieGap;
    const float left = (static_cast<float>(kArenaWidth) - width) / 2.0f;
    const float top = (static_cast<float>(kArenaHeight) - height) / 2.0f;
    for (std::size_t i = 0; i < tile_count_; ++i) {
        // Fill the last row from the centre so a short row looks balanced.
        const std::size_t row = i / kColumns;
        const std::size_t in_row = std::min(kColumns, tile_count_ - row * kColumns);
        const float row_left = left + (width - (static_cast<float>(in_row) * step - kDieGap)) / 2.0f;
        tiles_[i].slot_x = row_left + static_cast<float>(i % kColumns) * step;
        tiles_[i].slot_y = top + static_cast<float>(row) * step;
    }
}

void DiceScreen::start_animation() {
    // Assign dice to tiles; the last tile becomes "+N" when they do not fit.
    std::vector<const Die*> dice;
    for (const auto& term : result_->terms) {
        for (const auto& die : term.dice) {
            dice.push_back(&die);
        }
    }
    const bool overflow = dice.size() > kMaxTiles;
    tile_count_ = std::min(dice.size(), kMaxTiles);
    layout_slots();

    const uint32_t span = tile_count_ > 1 ? (kLastLand - kFirstLand) / static_cast<uint32_t>(tile_count_ - 1) : 0;
    const uint32_t step = std::min(kLandStep, span);
    auto& random = services().random;
    const float max_x = static_cast<float>(kArenaWidth - kDieSize);
    const float max_y = static_cast<float>(kArenaHeight - kDieSize);

    for (std::size_t i = 0; i < tiles_.size(); ++i) {
        auto& tile = tiles_[i];
        auto* obj = tile.shape->root();
        lv_anim_delete(obj, nullptr);
        if (i >= tile_count_) {
            tile.die = nullptr;
            lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
        const bool last_overflow = overflow && i == tile_count_ - 1;
        tile.die = last_overflow ? nullptr : dice[i];
        tile.overflow = last_overflow ? static_cast<int>(dice.size() - (kMaxTiles - 1)) : 0;
        tile.settled = false;
        tile.landing = false;
        tile.land_at = kFirstLand + static_cast<uint32_t>(i) * step;
        tile.next_face_at = 0;
        tile.shape->set_kind(tile.die ? view::widgets::die_kind(tile.die->sides, tile.die->fudge)
                                      : view::widgets::DieKind::Round);
        lv_obj_set_style_transform_scale(obj, LV_SCALE_NONE, 0);

        // Scattered across the table, each thrown in its own direction.
        tile.x = static_cast<float>(random.range(0, static_cast<int>(max_x)));
        tile.y = static_cast<float>(random.range(0, static_cast<int>(max_y)));
        const float heading = static_cast<float>(random.unit()) * 6.2831853f;
        const float speed = 0.22f + 0.25f * static_cast<float>(random.unit());
        tile.vx = std::cos(heading) * speed;
        tile.vy = std::sin(heading) * speed;
        tile.spin = (random.chance(0.5) ? 1.0f : -1.0f) * (0.5f + 0.7f * static_cast<float>(random.unit()));
        tile.shape->set_angle(static_cast<float>(random.range(0, 359)));
        lv_obj_set_pos(obj, static_cast<int32_t>(tile.x), static_cast<int32_t>(tile.y));
    }

    lv_obj_add_flag(hint_, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(caption_, result_label_.empty() ? i18n::tr("ROLLING") : result_label_.c_str());
    lv_label_set_text(total_, "?");
    lv_anim_delete(total_, nullptr);
    lv_obj_set_style_transform_scale(total_, LV_SCALE_NONE, 0);

    if (tile_count_ == 0) {
        // Only constants, e.g. "5": nothing to throw.
        show_total(true);
        return;
    }
    anim_start_ = lv_tick_get();
    last_tick_ = 0;
    if (!anim_timer_) {
        anim_timer_ = lv_timer_create(anim_timer_cb, kTickMs, this);
    }
    apply_theme();  // after the timer exists, so the dice and total show as rolling
    tick_animation();
}

void DiceScreen::tick_animation() {
    const uint32_t elapsed = lv_tick_elaps(anim_start_);
    const float dt = static_cast<float>(std::min<uint32_t>(elapsed - last_tick_, 40));
    last_tick_ = elapsed;
    auto& random = services().random;
    const float max_x = static_cast<float>(kArenaWidth - kDieSize);
    const float max_y = static_cast<float>(kArenaHeight - kDieSize);
    const float friction = std::pow(0.9975f, dt);
    bool all_settled = true;

    for (std::size_t i = 0; i < tile_count_; ++i) {
        auto& tile = tiles_[i];
        if (tile.settled) {
            continue;
        }
        if (elapsed >= tile.land_at) {
            settle_tile(tile, true);
            continue;
        }
        all_settled = false;
        auto* obj = tile.shape->root();

        if (!tile.landing && elapsed + kGlideMs >= tile.land_at) {
            // Show the result and glide into its place in the line-up.
            tile.landing = true;
            tile.from_x = tile.x;
            tile.from_y = tile.y;
            tile.from_angle = std::fmod(tile.shape->angle(), 360.0f);
            if (tile.from_angle > 180.0f) {
                tile.from_angle -= 360.0f;
            } else if (tile.from_angle < -180.0f) {
                tile.from_angle += 360.0f;
            }
            if (tile.die) {
                tile.shape->set_text(tile.die->face());
            } else {
                tile.shape->set_text("+" + std::to_string(tile.overflow));
            }
        }

        if (tile.landing) {
            const float t = 1.0f - static_cast<float>(tile.land_at - elapsed) / static_cast<float>(kGlideMs);
            const float ease = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
            tile.x = tile.from_x + (tile.slot_x - tile.from_x) * ease;
            tile.y = tile.from_y + (tile.slot_y - tile.from_y) * ease;
            tile.shape->set_angle(tile.from_angle * (1.0f - ease));
        } else {
            // Bounce off the arena walls, slowing down as the dice roll.
            tile.x += tile.vx * dt;
            tile.y += tile.vy * dt;
            if (tile.x < 0.0f) {
                tile.x = -tile.x;
                tile.vx = -tile.vx * 0.75f;
            } else if (tile.x > max_x) {
                tile.x = 2.0f * max_x - tile.x;
                tile.vx = -tile.vx * 0.75f;
            }
            if (tile.y < 0.0f) {
                tile.y = -tile.y;
                tile.vy = -tile.vy * 0.75f;
            } else if (tile.y > max_y) {
                tile.y = 2.0f * max_y - tile.y;
                tile.vy = -tile.vy * 0.75f;
            }
            tile.x = std::clamp(tile.x, 0.0f, max_x);
            tile.y = std::clamp(tile.y, 0.0f, max_y);
            tile.vx *= friction;
            tile.vy *= friction;
            tile.spin *= friction;
            tile.shape->set_angle(tile.shape->angle() + tile.spin * dt);

            // Faces flicker fast at first, then slower.
            if (elapsed >= tile.next_face_at) {
                const float progress = static_cast<float>(elapsed) / static_cast<float>(tile.land_at);
                if (tile.die) {
                    tile.shape->set_text(face_text(*tile.die, random_face(*tile.die, random)));
                } else {
                    tile.shape->set_text("?");
                }
                tile.next_face_at = elapsed + 45 + static_cast<uint32_t>(160.0f * progress * progress);
            }
        }
        lv_obj_set_pos(obj, static_cast<int32_t>(std::lround(tile.x)), static_cast<int32_t>(std::lround(tile.y)));
    }

    if (all_settled) {
        if (anim_timer_) {
            lv_timer_delete(anim_timer_);
            anim_timer_ = nullptr;
        }
        show_total(true);
    }
}

void DiceScreen::settle_tile(Tile& tile, bool animate) {
    tile.settled = true;
    tile.landing = false;
    tile.x = tile.slot_x;
    tile.y = tile.slot_y;
    auto* obj = tile.shape->root();
    lv_obj_set_pos(obj, static_cast<int32_t>(std::lround(tile.x)), static_cast<int32_t>(std::lround(tile.y)));
    tile.shape->set_angle(0.0f);
    if (tile.die) {
        tile.shape->set_text(tile.die->face());
    } else {
        tile.shape->set_text("+" + std::to_string(tile.overflow));
    }
    style_tile(tile);
    if (animate) {
        pop(obj, 330, 160, lv_anim_path_ease_out);
    }
}

void DiceScreen::finish_animation() {
    if (!animating()) {
        return;
    }
    lv_timer_delete(anim_timer_);
    anim_timer_ = nullptr;
    for (std::size_t i = 0; i < tile_count_; ++i) {
        if (!tiles_[i].settled) {
            settle_tile(tiles_[i], false);
        }
    }
    show_total(false);
}

void DiceScreen::show_total(bool animate) {
    if (!result_) {
        return;
    }
    lv_label_set_text_fmt(total_, "%d", result_->total);

    bool counts_successes = false;
    for (const auto& term : result_->terms) {
        counts_successes = counts_successes || term.counts_successes;
    }

    std::string caption = result_label_;
    if (caption.empty()) {
        // A single d20 gets the classic call-out.
        const auto& terms = result_->terms;
        const bool single_d20 = !terms.empty() && terms[0].is_dice && terms[0].dice.size() <= 2 &&
                                !terms[0].dice.empty() && terms[0].dice[0].sides == 20 && !terms[0].dice[0].fudge;
        if (single_d20 && result_->any_natural_max()) {
            caption = i18n::tr("NATURAL 20");
        } else if (single_d20 && result_->any_natural_min()) {
            caption = i18n::tr("NATURAL 1");
        } else if (counts_successes) {
            caption = result_->total == 1 ? i18n::tr("HIT") : i18n::tr("HITS");
        } else {
            caption = i18n::tr("TOTAL");
        }
    }
    lv_label_set_text(caption_, caption.c_str());
    if (tile_count_ == 0) {
        lv_label_set_text(hint_, result_->formula.c_str());
        lv_obj_remove_flag(hint_, LV_OBJ_FLAG_HIDDEN);
    }
    apply_theme();
    if (animate) {
        pop(total_, 520, 320, lv_anim_path_overshoot);
    }
    play_sound();
}

// ---------------------------------------------------------------------------
// Modes

void DiceScreen::set_mode(Mode mode) {
    mode_ = mode;
    const bool list_mode = mode == Mode::History || mode == Mode::Presets;
    const bool roller_mode = mode == Mode::Roller || mode == Mode::Editing;
    if (list_mode) {
        lv_obj_remove_flag(list_->root(), LV_OBJ_FLAG_HIDDEN);
        if (mode == Mode::History) {
            refresh_history();
            list_->set_selected(0);
        } else {
            refresh_presets();
        }
    } else {
        lv_obj_add_flag(list_->root(), LV_OBJ_FLAG_HIDDEN);
    }
    if (roller_mode) {
        lv_obj_remove_flag(roller_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(roller_, LV_OBJ_FLAG_HIDDEN);
    }
    if (mode == Mode::Notation) {
        lv_obj_remove_flag(notation_->root(), LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(notation_->root(), LV_OBJ_FLAG_HIDDEN);
    }

    // While typing, the arena shows live feedback instead of the dice.
    const bool show_dice = mode != Mode::Editing;
    for (std::size_t i = 0; i < tile_count_; ++i) {
        if (show_dice) {
            lv_obj_remove_flag(tiles_[i].shape->root(), LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(tiles_[i].shape->root(), LV_OBJ_FLAG_HIDDEN);
        }
    }
    formula_->set_focused(mode == Mode::Editing);
    pending_confirm_.clear();
    update_status();
    refresh_hints();
}

void DiceScreen::open_notation() {
    finish_animation();
    notation_return_ = mode_ == Mode::Editing ? Mode::Editing : Mode::Roller;
    set_mode(Mode::Notation);
}

void DiceScreen::begin_edit() {
    finish_animation();
    edit_backup_ = current_formula();
    set_mode(Mode::Editing);
    formula_->set_text(edit_backup_);
    set_status(i18n::tr("Type a formula, e.g. 2d6+3 or 4d6kh3\nTAB: notation help"));
}

void DiceScreen::end_edit(bool roll_it) {
    if (roll_it) {
        const auto text = current_formula();
        const auto parsed = model::dice::parse(text);
        if (!parsed.ok()) {
            set_status(parsed.error, true);
            return;  // stay in the editor
        }
        set_mode(Mode::Roller);
        roll(text);
        return;
    }
    formula_->set_text(edit_backup_);
    set_mode(Mode::Roller);
}

void DiceScreen::refresh_history() {
    std::vector<view::widgets::ListItem> items;
    for (const auto& entry : book_.history()) {
        view::widgets::ListItem item;
        item.title = std::to_string(entry.total) + "   " +
                     (entry.label.empty() ? entry.formula : entry.label + "  (" + entry.formula + i18n::tr(")"));
        item.subtitle = entry.breakdown;
        if (entry.natural_max && !entry.natural_min) {
            item.badge = i18n::tr("MAX");
        } else if (entry.natural_min && !entry.natural_max) {
            item.badge = i18n::tr("MIN");
        } else {
            item.badge = clock_text(entry.time);
        }
        items.push_back(std::move(item));
    }
    list_->set_empty_text(i18n::tr("No rolls yet"));
    list_->set_items(std::move(items));
    list_->set_on_activate([this](std::size_t index) {
        if (index < book_.history().size()) {
            const auto entry = book_.history()[index];
            set_mode(Mode::Roller);
            roll(entry.formula, entry.label);
        }
    });
}

void DiceScreen::refresh_presets() {
    std::vector<view::widgets::ListItem> items;
    for (const auto& preset : book_.presets()) {
        view::widgets::ListItem item;
        item.title = preset.name;
        item.subtitle = preset.formula;
        items.push_back(std::move(item));
    }
    list_->set_empty_text(i18n::tr("No presets. Press N to add one"));
    list_->set_items(std::move(items));
    list_->set_on_activate([this](std::size_t index) {
        if (index < book_.presets().size()) {
            const auto preset = book_.presets()[index];
            set_mode(Mode::Roller);
            roll(preset.formula, preset.name);
        }
    });
}

void DiceScreen::new_preset(const std::string& formula) {
    if (book_.presets().size() >= DiceBook::kMaxPresets) {
        message(i18n::tr("Preset list is full"), ToastTone::Warning);
        return;
    }
    view::widgets::TextPromptOptions name_options;
    name_options.title = i18n::tr("Preset name");
    name_options.placeholder = formula.empty() ? i18n::tr("e.g. Fireball") : formula;
    name_options.max_length = 32;
    prompt_->open(name_options, [this, formula](const std::string& typed_name) {
        defer([this, formula, typed_name]() {
            view::widgets::TextPromptOptions formula_options;
            formula_options.title = i18n::tr("Formula for ") + (typed_name.empty() ? std::string(i18n::tr("preset")) : typed_name);
            formula_options.text = formula;
            formula_options.placeholder = i18n::tr("e.g. 8d6");
            formula_options.max_length = 80;
            prompt_->open(formula_options, [this, typed_name](const std::string& typed_formula) {
                const auto parsed = model::dice::parse(typed_formula);
                if (!parsed.ok()) {
                    message(parsed.error, ToastTone::Error);
                    return;
                }
                const std::string name = typed_name.empty() ? typed_formula : typed_name;
                if (book_.add_preset({name, typed_formula})) {
                    save();
                    if (mode_ == Mode::Presets) {
                        refresh_presets();
                        list_->set_selected(book_.presets().size() - 1);
                    }
                    message(i18n::tr("Saved preset ") + name, ToastTone::Success);
                }
            });
        });
    });
}

void DiceScreen::edit_preset_formula(std::size_t index) {
    if (index >= book_.presets().size()) {
        return;
    }
    view::widgets::TextPromptOptions options;
    options.title = i18n::tr("Formula for ") + book_.presets()[index].name;
    options.text = book_.presets()[index].formula;
    options.max_length = 80;
    prompt_->open(options, [this, index](const std::string& text) {
        const auto parsed = model::dice::parse(text);
        if (!parsed.ok()) {
            message(parsed.error, ToastTone::Error);
            return;
        }
        auto preset = book_.presets()[index];
        preset.formula = text;
        book_.update_preset(index, preset);
        save();
        refresh_presets();
        list_->set_selected(index);
    });
}

void DiceScreen::rename_preset(std::size_t index) {
    if (index >= book_.presets().size()) {
        return;
    }
    view::widgets::TextPromptOptions options;
    options.title = i18n::tr("Rename preset");
    options.text = book_.presets()[index].name;
    options.max_length = 32;
    prompt_->open(options, [this, index](const std::string& text) {
        if (text.empty()) {
            return;
        }
        auto preset = book_.presets()[index];
        preset.name = text;
        book_.update_preset(index, preset);
        save();
        refresh_presets();
        list_->set_selected(index);
    });
}

bool DiceScreen::confirm(const char* what) {
    const uint32_t now = lv_tick_get();
    if (pending_confirm_ == what && lv_tick_elaps(pending_confirm_at_) < 3000) {
        pending_confirm_.clear();
        return true;
    }
    pending_confirm_ = what;
    pending_confirm_at_ = now;
    message(std::string(i18n::tr("Press again to ")) + what, ToastTone::Warning);
    return false;
}

void DiceScreen::defer(std::function<void()> action) {
    deferred_ = std::move(action);
    if (!defer_timer_) {
        defer_timer_ = lv_timer_create(defer_timer_cb, 0, this);
        lv_timer_set_repeat_count(defer_timer_, 1);
    }
}

// ---------------------------------------------------------------------------
// Keys

bool DiceScreen::text_entry_active() const {
    return mode_ == Mode::Editing || (prompt_ && prompt_->is_open());
}

bool DiceScreen::handle_key(uint32_t key, bool long_pressed) {
    if (long_pressed) {
        return false;
    }
    if (prompt_ && prompt_->is_open()) {
        return prompt_->handle_key(key);
    }

    if (mode_ == Mode::Notation) {
        if (key == LV_KEY_ESC) {
            set_mode(notation_return_);
            if (notation_return_ == Mode::Editing) {
                set_status(i18n::tr("Type a formula, e.g. 2d6+3 or 4d6kh3\nTAB: notation help"));
            }
        } else {
            notation_->handle_key(key);
        }
        return true;
    }

    if (mode_ == Mode::Editing) {
        if (key == LV_KEY_NEXT) {  // Tab
            open_notation();
            return true;
        }
        formula_->handle_key(key);
        return true;  // the editor owns every key, ESC cancels it
    }

    const bool lower_ascii = key < 128;
    const char c = lower_ascii ? static_cast<char>(std::tolower(static_cast<int>(key))) : '\0';

    if (mode_ == Mode::History || mode_ == Mode::Presets) {
        if (key == LV_KEY_ESC) {
            set_mode(Mode::Roller);
            return true;
        }
        if (list_->handle_key(key)) {
            return true;
        }
        if (mode_ == Mode::History) {
            if (key == LV_KEY_BACKSPACE || key == LV_KEY_DEL) {
                if (!book_.history().empty() && confirm(i18n::tr("clear history"))) {
                    book_.clear_history();
                    save();
                    refresh_history();
                    message(i18n::tr("History cleared"));
                }
                return true;
            }
            if (c == 'p') {
                set_mode(Mode::Presets);
                return true;
            }
            return c == 'h';
        }
        // Presets
        const std::size_t index = list_->selected();
        const bool has_preset = index < book_.presets().size();
        switch (c) {
            case 'n':
                new_preset(current_formula());
                return true;
            case 'e':
                edit_preset_formula(index);
                return true;
            case 'r':
                rename_preset(index);
                return true;
            case ',':
            case '<':
            case '.':
            case '>': {
                if (has_preset) {
                    const auto moved = book_.move_preset(index, (c == ',' || c == '<') ? -1 : 1);
                    save();
                    refresh_presets();
                    list_->set_selected(moved);
                }
                return true;
            }
            case 'h':
                set_mode(Mode::History);
                return true;
            case 'p':
                return true;
            default:
                break;
        }
        if ((key == LV_KEY_BACKSPACE || key == LV_KEY_DEL) && has_preset) {
            if (confirm(i18n::tr("delete preset"))) {
                const auto name = book_.presets()[index].name;
                book_.remove_preset(index);
                save();
                refresh_presets();
                message(i18n::tr("Deleted ") + name);
            }
            return true;
        }
        return false;
    }

    // Roller: any key ends a running animation first.
    if (animating()) {
        finish_animation();
        if (view::keys::is_enter(key) || key == ' ') {
            return true;
        }
    }

    if (c >= '1' && c <= '8') {
        quick_roll(kQuickSides[static_cast<std::size_t>(c - '1')]);
        return true;
    }
    if (c == '-' || c == '_' || view::keys::is_left(key)) {
        book_.set_quick_count(book_.quick_count() - 1);
        save();
        update_status();
        return true;
    }
    if (c == '=' || c == '+' || view::keys::is_right(key)) {
        book_.set_quick_count(book_.quick_count() + 1);
        save();
        update_status();
        return true;
    }
    if (c == '0') {
        book_.set_quick_count(1);
        save();
        update_status();
        return true;
    }
    if (view::keys::is_enter(key) || c == ' ' || c == 'r') {
        roll(current_formula());
        return true;
    }
    switch (c) {
        case '?':
        case '/':
        case 'n':
            open_notation();
            return true;
        case 'a':
            roll(model::dice::with_advantage(current_formula(), true), i18n::tr("ADVANTAGE"));
            return true;
        case 'd':
            roll(model::dice::with_advantage(current_formula(), false), i18n::tr("DISADVANTAGE"));
            return true;
        case 'e':
            begin_edit();
            return true;
        case 'h':
            finish_animation();
            set_mode(Mode::History);
            return true;
        case 'p':
            finish_animation();
            set_mode(Mode::Presets);
            return true;
        case 's':
            new_preset(current_formula());
            return true;
        case 'm':
            services().sound.set_effects_enabled(model::settings::toggle_roll_sound(services().store));
            update_status();
            message(services().sound.effects_enabled() ? i18n::tr("Roll sound on") : i18n::tr("Roll sound off"));
            return true;
        case 'k':
            if (!motion_.available()) {
                message(i18n::tr("No motion sensor found"), ToastTone::Warning);
                return true;
            }
            book_.set_shake_to_roll(!book_.shake_to_roll());
            save();
            message(book_.shake_to_roll() ? i18n::tr("Shake to roll on") : i18n::tr("Shake to roll off"));
            return true;
        default:
            break;
    }
    return false;
}

view::KeyHints DiceScreen::hints() const {
    switch (mode_) {
        case Mode::Editing:
            return {{"ENT", i18n::tr("Roll")}, {"ESC", i18n::tr("Cancel")}, {"TAB", i18n::tr("Notation")}};
        case Mode::History:
            return {{"ENT", i18n::tr("Reroll")}, {"BKSP x2", i18n::tr("Clear")}, {"P", i18n::tr("Presets")}, {"ESC", i18n::tr("Back")}};
        case Mode::Presets:
            return {{"ENT", i18n::tr("Roll")}, {"N", i18n::tr("New")}, {"E/R", i18n::tr("Edit/Name")}, {"ESC", i18n::tr("Back")}};
        case Mode::Notation:
            return {{"F/X", i18n::tr("Scroll")}, {"ESC", i18n::tr("Back")}};
        case Mode::Roller:
            break;
    }
    return {{"1-8", i18n::tr("Quick")}, {"E", i18n::tr("Edit")}, {"H/P", i18n::tr("Hist/Saved")}, {"?/N", i18n::tr("Notation")}};
}

view::KeyHints DiceScreen::help() const {
    switch (mode_) {
        case Mode::Editing:
            return {
                {"ENTER", i18n::tr("Roll the formula")},
                {"ESC", i18n::tr("Cancel editing")},
                {"Fn+Z / Fn+C", i18n::tr("Move the cursor")},
                {"BKSP", i18n::tr("Delete a character")},
                {"TAB", i18n::tr("Dice notation guide")},
            };
        case Mode::History:
            return {
                {"F / X", i18n::tr("Choose a roll")},
                {"Fn+L / Fn+M", i18n::tr("Page up / down")},
                {"ENTER", i18n::tr("Roll that formula again")},
                {i18n::tr("BKSP twice"), i18n::tr("Clear the history")},
                {"P", i18n::tr("Presets")},
                {"ESC", i18n::tr("Back to the roller")},
            };
        case Mode::Presets:
            return {
                {"F / X", i18n::tr("Choose a preset")},
                {"ENTER", i18n::tr("Roll the preset")},
                {"N", i18n::tr("New preset from the formula")},
                {"E", i18n::tr("Edit the formula")},
                {"R", i18n::tr("Rename")},
                {", / .", i18n::tr("Move up / down the list")},
                {i18n::tr("BKSP twice"), i18n::tr("Delete the preset")},
                {"H", i18n::tr("History")},
                {"ESC", i18n::tr("Back to the roller")},
            };
        case Mode::Notation:
            return {
                {"F / X", i18n::tr("Scroll")},
                {"Fn+L / Fn+M", i18n::tr("Page up / down")},
                {"ESC", i18n::tr("Back")},
            };
        case Mode::Roller:
            break;
    }
    return {
        {"", i18n::tr("Quick rolls")},
        {"1 2 3 4", i18n::tr("Roll d4, d6, d8, d10")},
        {"5 6 7 8", i18n::tr("Roll d12, d20, d100, dF")},
        {"Z / C  or  - / =", i18n::tr("Fewer / more dice for 1-8")},
        {"0", i18n::tr("Back to one die")},
        {"", i18n::tr("Formula")},
        {"ENTER SPACE R", i18n::tr("Roll the formula again")},
        {"A", i18n::tr("Roll with advantage")},
        {"D", i18n::tr("Roll with disadvantage")},
        {"E", i18n::tr("Type a formula")},
        {"? / or N", i18n::tr("Dice notation guide")},
        {"", i18n::tr("More")},
        {"H", i18n::tr("History of rolls")},
        {"P", i18n::tr("Presets")},
        {"S", i18n::tr("Save the formula as a preset")},
        {"M", i18n::tr("Roll sound on / off")},
        {"K", i18n::tr("Shake to roll on / off")},
    };
}

// ---------------------------------------------------------------------------
// Display

void DiceScreen::set_status(const std::string& text, bool error) {
    status_error_ = error;
    lv_label_set_text(hint_, text.c_str());
    const auto colors = view::palette(view_model().is_dark_mode());
    lv_obj_set_style_text_color(hint_, error ? colors.error : colors.text_disabled, 0);
    const bool visible = mode_ == Mode::Editing || tile_count_ == 0;
    if (visible) {
        lv_obj_remove_flag(hint_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(hint_, LV_OBJ_FLAG_HIDDEN);
        if (error) {
            message(text, ToastTone::Error);
        }
    }
}

void DiceScreen::update_status() {
    std::string count = i18n::tr("1-8: x") + std::to_string(book_.quick_count());
    if (!services().sound.effects_enabled()) {
        count += i18n::tr("  mute");
    }
    lv_label_set_text(count_, count.c_str());
    if (mode_ == Mode::Roller && tile_count_ == 0 && !result_) {
        set_status(i18n::tr("Press 1-8 to roll a die\nE types a formula, ? or N explains them"));
    } else if (mode_ == Mode::Roller && tile_count_ > 0) {
        lv_obj_add_flag(hint_, LV_OBJ_FLAG_HIDDEN);
    }
}

void DiceScreen::style_tile(Tile& tile) {
    const auto colors = view::palette(view_model().is_dark_mode());
    lv_color_t fill = colors.button;
    lv_color_t outline = colors.text;
    lv_color_t text = colors.text;
    lv_opa_t opa = LV_OPA_COVER;
    int32_t outline_width = 2;
    const lv_font_t* font = tile_font_;

    if (!tile.settled) {
        outline = colors.primary;
    } else if (!tile.die) {
        fill = colors.surface;
        text = colors.text_disabled;
        outline = colors.border;
        font = tile_font_small_;
    } else {
        const Die& die = *tile.die;
        if (!die.kept) {
            fill = colors.surface;
            text = colors.text_disabled;
            outline = colors.border;
            opa = LV_OPA_60;
        } else if (die.success) {
            fill = colors.primary;
            text = colors.background;
            outline = colors.primary;
        } else if (die.notable() && die.is_max()) {
            fill = colors.success;
            text = colors.background;
            outline = colors.success;
        } else if (die.notable() && die.is_min()) {
            fill = colors.error;
            text = colors.background;
            outline = colors.error;
        }
        if (die.bonus) {
            outline = colors.warning;
            outline_width = 3;
        }
        if (die.rerolled_from && die.kept) {
            outline = colors.info;
            outline_width = 3;
        }
        if (die.face().size() >= 3) {
            font = tile_font_small_;
        }
    }
    tile.shape->set_colors(fill, outline, text, outline_width);
    tile.shape->set_opacity(opa);
    tile.shape->set_font(font);
}

void DiceScreen::apply_theme() {
    const auto colors = view::palette(view_model().is_dark_mode());
    for (std::size_t i = 0; i < tile_count_; ++i) {
        style_tile(tiles_[i]);
    }
    lv_obj_set_style_bg_color(total_box_, colors.button, 0);
    lv_obj_set_style_border_color(total_box_, colors.border, 0);
    lv_obj_set_style_text_color(caption_, colors.text_disabled, 0);

    lv_color_t total_color = colors.text;
    if (result_ && !animating()) {
        const bool max = result_->any_natural_max();
        const bool min = result_->any_natural_min();
        if (max && !min) {
            total_color = colors.success;
        } else if (min && !max) {
            total_color = colors.error;
        }
        if (max != min) {
            lv_obj_set_style_text_color(caption_, total_color, 0);
        }
    }
    lv_obj_set_style_text_color(total_, total_color, 0);
    lv_obj_set_style_text_color(hint_, status_error_ ? colors.error : colors.text_disabled, 0);
    lv_obj_set_style_text_color(count_, colors.text_disabled, 0);
}

void DiceScreen::message(const std::string& text, ToastTone tone) {
    if (toast_) {
        toast_->show(text, tone, 1800);
    }
}

void DiceScreen::save() {
    if (auto result = services().store.save(kStateName, book_.to_json()); !result) {
        LOG_WARN("dice: save failed: {}", result.error);
    }
}

void DiceScreen::play_sound() {
    services().sound.play_effect(assets().resolve(kRollSound));
}

void DiceScreen::poll_motion() {
    if (!book_.shake_to_roll() || mode_ != Mode::Roller || (prompt_ && prompt_->is_open())) {
        return;
    }
    const auto sample = motion_.read();
    if (!sample) {
        return;
    }
    if (shake_.add(sample->x, sample->y, sample->z, static_cast<std::int64_t>(lv_tick_get())) && !animating()) {
        roll(current_formula());
    }
}

// ---------------------------------------------------------------------------
// Callbacks

void DiceScreen::anim_timer_cb(lv_timer_t* timer) {
    auto* screen = static_cast<DiceScreen*>(lv_timer_get_user_data(timer));
    if (screen) {
        screen->tick_animation();
    }
}

void DiceScreen::motion_timer_cb(lv_timer_t* timer) {
    auto* screen = static_cast<DiceScreen*>(lv_timer_get_user_data(timer));
    if (screen) {
        screen->poll_motion();
    }
}

void DiceScreen::defer_timer_cb(lv_timer_t* timer) {
    auto* screen = static_cast<DiceScreen*>(lv_timer_get_user_data(timer));
    if (!screen) {
        return;
    }
    // A repeat-count-1 timer deletes itself after this call.
    screen->defer_timer_ = nullptr;
    auto action = std::move(screen->deferred_);
    screen->deferred_ = nullptr;
    if (action) {
        action();
    }
}

void DiceScreen::theme_cb(lv_observer_t* observer, lv_subject_t*) {
    auto* screen = static_cast<DiceScreen*>(lv_observer_get_user_data(observer));
    if (screen) {
        screen->apply_theme();
    }
}

} // namespace screen
