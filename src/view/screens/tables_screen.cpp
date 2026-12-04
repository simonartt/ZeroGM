/*
 * SPDX-License-Identifier: MIT
 */

#include "tables_screen.h"

#include "asset_manager.h"
#include "bindings.h"
#include "campaign.h"
#include "settings.h"
#include "logger.h"
#include "table_tools.h"
#include "theme.h"
#include "ui_const.h"
#include "i18n.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <ctime>

namespace screen {
namespace {

using model::rolltable::Result;
using model::rolltable::Table;
using view::widgets::ToastTone;

constexpr int32_t kPad = 4;
constexpr int32_t kContentHeight = 110;
constexpr int32_t kListY = 22;
constexpr uint32_t kAnimTickMs = 40;
constexpr uint32_t kShuffleMs = 320;
constexpr uint32_t kFadeMs = 220;
constexpr const char* kRollSound = "audio/click.wav";

// Remember where the user was while the app runs.
std::string g_category;
std::size_t g_category_index = 0;
std::size_t g_table_index = 0;

const lv_font_t* or_default(const lv_font_t* font, const lv_font_t* fallback) {
    return font ? font : fallback;
}

void show(lv_obj_t* obj, bool visible) {
    if (visible) {
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }
}

void set_text(lv_obj_t* label, const std::string& text) {
    const char* current = lv_label_get_text(label);
    if (!current || std::strcmp(current, text.c_str()) != 0) {
        lv_label_set_text(label, text.c_str());
    }
}

// First line of a result, for list rows.
std::string first_line(const std::string& text) {
    const auto newline = text.find('\n');
    return newline == std::string::npos ? text : text.substr(0, newline) + " ...";
}

std::string clock_time(std::int64_t ms) {
    if (ms <= 0) {
        return "";
    }
    const std::time_t seconds = static_cast<std::time_t>(ms / 1000);
    std::tm local{};
    localtime_r(&seconds, &local);
    char buffer[16];
    std::strftime(buffer, sizeof(buffer), "%H:%M", &local);
    return buffer;
}

const char* category_icon(const std::string& category) {
    if (category == i18n::tr("Encounters")) return view::ICON_USERS;
    if (category == i18n::tr("Events")) return view::ICON_WARNING;
    if (category == i18n::tr("Travel")) return view::ICON_CARET_RIGHT;
    if (category == i18n::tr("Towns")) return view::ICON_CASTLE;
    if (category == i18n::tr("Rumours")) return view::ICON_NOTE_PENCIL;
    if (category == i18n::tr("Loot")) return view::ICON_BOOK;
    return view::ICON_TABLE;
}

const char* kGuide =
    i18n::tr("Pick a category, then a table, and ENTER rolls on it. The result opens on its "
    "own screen; ENTER there rolls again on the same table.\n"
    "\n"
    "F / X  -  move, or scroll a long result\n"
    "ENTER  -  open a category, roll on a table, roll again\n"
    "R or SPACE  -  roll again on the result screen\n"
    "Z / C  -  older / newer result on the result screen\n"
    "L  -  log of earlier results (BKSP twice clears it)\n"
    "S  -  save the result to the session log of your campaign (in the campaign hub)\n"
    "U  -  reload tables after changing your files\n"
    "M  -  roll sound on / off\n"
    "ESC  -  back one step\n"
    "\n"
    "Dice tables show the roll at the top right, e.g. d20: 14. Some entries roll "
    "again and list several results, and some roll on other tables for details.\n"
    "\n"
    "YOUR OWN TABLES\n"
    "Put .json files in the content folder shown below. A table looks like:\n"
    "{\"id\": \"my.loot\", \"type\": \"roll_table\", \"version\": 1,\n"
    " \"name\": \"Goblin pockets\", \"category\": \"Loot\",\n"
    " \"entries\": [\"{2d6} copper\", {\"text\": \"A {red|blue} gem\", \"weight\": 2}]}\n"
    "{1d6} rolls dice, {a|b} picks one, {@tables.loot.trinkets} rolls on another "
    "table. Add \"dice\": \"d20\" and give entries \"range\": \"1-4\" for a dice table. "
    "Use the id of a built-in table to replace it. Full details are in "
    "assets/data/README.md.");

} // namespace

TablesScreen::TablesScreen(viewmodel::BaseViewModel& view_model,
                           app::AssetManager& assets,
                           services::Services& services)
    : BaseScreen(view_model, assets, services) {
    library_.load(services.content);
    for (const auto& issue : library_.issues()) {
        LOG_WARN("tables: {}", issue.to_string());
    }
    load_state();
    init();
}

TablesScreen::~TablesScreen() {
    stop_animation();
}

// ---------------------------------------------------------------------------
// Building

void TablesScreen::build_content(lv_obj_t* content) {
    const auto* bold12 = or_default(assets().load_standard_font(12), &lv_font_montserrat_12);
    const auto* bold11 = or_default(assets().load_standard_font(11), &lv_font_montserrat_10);

    header_ = lv_label_create(content);
    lv_obj_set_width(header_, 230);
    lv_label_set_long_mode(header_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(header_, bold12, 0);
    lv_obj_set_pos(header_, kPad + 4, 4);

    header_badge_ = lv_label_create(content);
    lv_obj_set_width(header_badge_, 76);
    lv_label_set_long_mode(header_badge_, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(header_badge_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_font(header_badge_, bold11, 0);
    lv_obj_set_pos(header_badge_, view::kScreenWidth - 76 - kPad - 4, 5);

    list_ = std::make_unique<view::widgets::ListView>(content, view_model(), assets());
    list_->build();
    lv_obj_set_size(list_->root(), LV_PCT(100), kContentHeight - kListY);
    lv_obj_set_pos(list_->root(), 0, kListY);
    list_->set_on_activate([this](std::size_t index) {
        switch (mode_) {
            case Mode::Categories:
                if (index < categories_.size()) {
                    g_category_index = index;
                    g_table_index = 0;
                    show_tables(categories_[index]);
                }
                break;
            case Mode::Tables:
                if (index < tables_.size()) {
                    g_table_index = index;
                    roll(tables_[index]->id);
                }
                break;
            case Mode::Log:
                if (index < history_.size()) {
                    show_result(index, false);
                }
                break;
            default:
                break;
        }
    });
    list_->set_on_selection_changed([this](std::size_t index) {
        if (mode_ == Mode::Categories) {
            g_category_index = index;
        } else if (mode_ == Mode::Tables) {
            g_table_index = index;
        }
    });

    build_result(content);

    guide_ = std::make_unique<view::widgets::DetailView>(content, view_model(), assets());
    guide_->build();
    show(guide_->root(), false);

    toast_ = std::make_unique<view::widgets::Toast>(lv_obj_get_screen(content), view_model(), assets());
    toast_->build();

    reactive::observe_obj(header_, view_model().dark_mode_subject(), theme_cb, this);

    // Come back to the category the user was in.
    categories_ = library_.categories();
    if (!g_category.empty() && std::find(categories_.begin(), categories_.end(), g_category) != categories_.end()) {
        show_tables(g_category);
    } else {
        show_categories();
    }
}

void TablesScreen::build_result(lv_obj_t* parent) {
    const auto* bold12 = or_default(assets().load_standard_font(12), &lv_font_montserrat_12);
    const auto* bold14 = or_default(assets().load_standard_font(14), &lv_font_montserrat_14);
    const auto* body = or_default(assets().load_standard_font(14, app::StandardFontWeight::Regular),
                                  &lv_font_montserrat_14);
    const auto* small = or_default(assets().load_standard_font(10, app::StandardFontWeight::Regular),
                                   &lv_font_montserrat_10);

    result_ = lv_obj_create(parent);
    lv_obj_remove_style_all(result_);
    lv_obj_set_size(result_, LV_PCT(100), kContentHeight);
    lv_obj_clear_flag(result_, LV_OBJ_FLAG_SCROLLABLE);

    result_title_ = lv_label_create(result_);
    lv_obj_set_width(result_title_, 210);
    lv_label_set_long_mode(result_title_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(result_title_, bold12, 0);
    lv_obj_set_pos(result_title_, kPad + 4, 4);

    result_roll_ = lv_label_create(result_);
    lv_obj_set_width(result_roll_, 96);
    lv_label_set_long_mode(result_roll_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(result_roll_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_font(result_roll_, bold14, 0);
    lv_obj_set_pos(result_roll_, view::kScreenWidth - 96 - kPad - 4, 2);

    result_scroll_ = lv_obj_create(result_);
    lv_obj_remove_style_all(result_scroll_);
    lv_obj_set_pos(result_scroll_, kPad, 21);
    lv_obj_set_size(result_scroll_, view::kScreenWidth - 2 * kPad, 74);
    lv_obj_set_style_radius(result_scroll_, 6, 0);
    lv_obj_set_style_bg_opa(result_scroll_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(result_scroll_, 1, 0);
    lv_obj_set_style_pad_hor(result_scroll_, 8, 0);
    lv_obj_set_style_pad_ver(result_scroll_, 5, 0);
    lv_obj_set_scroll_dir(result_scroll_, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(result_scroll_, LV_SCROLLBAR_MODE_AUTO);

    result_text_ = lv_label_create(result_scroll_);
    lv_obj_set_width(result_text_, LV_PCT(100));
    lv_label_set_long_mode(result_text_, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(result_text_, body, 0);
    lv_obj_set_style_text_line_space(result_text_, 2, 0);

    result_footer_ = lv_label_create(result_);
    lv_obj_set_width(result_footer_, view::kScreenWidth - 2 * kPad - 8);
    lv_label_set_long_mode(result_footer_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(result_footer_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_font(result_footer_, small, 0);
    lv_obj_set_pos(result_footer_, kPad + 4, 97);

    show(result_, false);
}

// ---------------------------------------------------------------------------
// Modes

void TablesScreen::set_mode(Mode mode) {
    if (mode != Mode::Result) {
        stop_animation();
    }
    mode_ = mode;
    const bool list_mode = mode == Mode::Categories || mode == Mode::Tables || mode == Mode::Log;
    show(list_->root(), list_mode);
    show(header_, list_mode);
    show(header_badge_, list_mode);
    show(result_, mode == Mode::Result);
    show(guide_->root(), mode == Mode::Help);
    pending_confirm_.clear();
    apply_theme();
    refresh_hints();
}

void TablesScreen::show_categories() {
    categories_ = library_.categories();
    g_category.clear();
    std::vector<view::widgets::ListItem> items;
    for (const auto& category : categories_) {
        const auto tables = library_.in_category(category);
        view::widgets::ListItem item;
        item.icon = category_icon(category);
        item.title = category;
        std::string names;
        for (const auto* table : tables) {
            if (!names.empty()) names += i18n::tr(", ");
            names += table->name;
            if (names.size() > 60) break;
        }
        item.subtitle = names;
        item.badge = std::to_string(tables.size());
        items.push_back(std::move(item));
    }
    list_->set_empty_text(i18n::tr("No tables found. Press U to reload, H for help."));
    list_->set_items(std::move(items));
    list_->set_selected(std::min(g_category_index, categories_.empty() ? 0 : categories_.size() - 1));
    set_text(header_, i18n::tr("Categories"));
    std::size_t count = 0;
    for (const auto& category : categories_) {
        count += library_.in_category(category).size();
    }
    set_text(header_badge_, std::to_string(count) + i18n::tr(" tables"));
    set_mode(Mode::Categories);
}

void TablesScreen::show_tables(const std::string& category) {
    category_ = category;
    g_category = category;
    tables_ = library_.in_category(category);
    std::vector<view::widgets::ListItem> items;
    for (const auto* table : tables_) {
        view::widgets::ListItem item;
        item.icon = table->user ? view::ICON_NOTE_PENCIL : view::ICON_TABLE;
        item.title = table->name;
        item.subtitle = table->description.empty() ? table->summary() : table->description;
        item.badge = table->uses_dice() ? table->dice : std::string();
        items.push_back(std::move(item));
    }
    list_->set_empty_text(i18n::tr("No tables in this category."));
    list_->set_items(std::move(items));
    list_->set_selected(std::min(g_table_index, tables_.empty() ? 0 : tables_.size() - 1));
    set_text(header_, category);
    set_text(header_badge_, i18n::tr("ENTER rolls"));
    set_mode(Mode::Tables);
}

void TablesScreen::show_log() {
    if (mode_ != Mode::Log && mode_ != Mode::Help) {
        before_log_ = mode_;
    }
    std::vector<view::widgets::ListItem> items;
    for (const auto& result : history_.results()) {
        view::widgets::ListItem item;
        item.title = result.table_name + (result.roll.empty() ? "" : "  (" + result.roll + i18n::tr(")"));
        item.subtitle = first_line(result.text);
        item.badge = clock_time(result.time);
        items.push_back(std::move(item));
    }
    list_->set_empty_text(i18n::tr("No results yet. Roll on a table and it shows up here."));
    list_->set_items(std::move(items));
    list_->set_selected(mode_ == Mode::Result ? viewing_ : 0);
    set_text(header_, i18n::tr("Log of results, newest first"));
    set_text(header_badge_, std::to_string(history_.size()) + i18n::tr(" saved"));
    set_mode(Mode::Log);
}

void TablesScreen::show_help() {
    if (mode_ != Mode::Help) {
        before_help_ = mode_;
    }
    guide_->set_title(i18n::tr("Roll tables"));
    std::string text = kGuide;
    text += i18n::tr("\n\nCONTENT FOLDER\n") + (services().store.root() / "content").string();
    std::vector<services::ContentIssue> problems;
    for (const auto& issue : services().content.issues()) {
        problems.push_back(issue);
    }
    for (const auto& issue : library_.issues()) {
        problems.push_back(issue);
    }
    if (!problems.empty()) {
        text += i18n::tr("\n\nPROBLEMS IN CONTENT FILES\n");
        for (const auto& issue : problems) {
            text += "- " + issue.to_string() + "\n";
        }
    }
    guide_->set_body(text);
    set_mode(Mode::Help);
}

void TablesScreen::show_result(std::size_t index, bool animate) {
    if (index >= history_.size()) {
        return;
    }
    viewing_ = index;
    const auto& result = history_.at(index);
    set_text(result_title_, result.table_name);
    set_text(result_text_, result.text);
    lv_obj_scroll_to_y(result_scroll_, 0, LV_ANIM_OFF);
    std::string footer;
    if (index == 0) {
        footer = i18n::tr("Latest roll");
    } else {
        footer = std::to_string(index) + (index == 1 ? i18n::tr(" roll ago") : i18n::tr(" rolls ago"));
    }
    if (const auto when = clock_time(result.time); !when.empty()) {
        footer += i18n::tr(", ") + when;
    }
    if (history_.size() > 1) {
        footer += i18n::tr("   Z older / C newer");
    }
    set_text(result_footer_, footer);
    anim_final_roll_ = result.roll;
    if (mode_ != Mode::Result) {
        set_mode(Mode::Result);
    }
    if (animate) {
        start_animation();
    } else {
        stop_animation();
        set_text(result_roll_, result.roll);
    }
}

// ---------------------------------------------------------------------------
// Actions

void TablesScreen::roll(const std::string& table_id) {
    auto result = library_.roll(table_id, services().random);
    if (!result) {
        message(i18n::tr("That table is gone. Press U to reload."), ToastTone::Error);
        return;
    }
    result->time = model::table::wall_clock_now();
    history_.add(std::move(*result));
    save_state();
    services().sound.play_effect(assets().resolve(kRollSound));
    show_result(0, true);
}

void TablesScreen::save_to_campaign(std::size_t index) {
    if (index >= history_.size()) {
        return;
    }
    const auto& result = history_.at(index);
    std::string text = result.table_name;
    if (!result.roll.empty()) {
        text += i18n::tr(" (") + result.roll + i18n::tr(")");
    }
    std::string body = result.text;
    for (auto& ch : body) {
        if (ch == '\n') {
            ch = ';';
        }
    }
    text += i18n::tr(": ") + body;
    const model::campaign::CampaignStore store(services().store);
    if (const auto session = store.log_to_current(text, model::table::wall_clock_now(), services().random)) {
        message(i18n::tr("Saved to the ") + *session + i18n::tr(" log"), ToastTone::Success);
    } else {
        message(i18n::tr("Could not save to the campaign"), ToastTone::Error);
    }
}

void TablesScreen::reload() {
    services().content.load();
    library_.load(services().content);
    const auto problems = services().content.issues().size() + library_.issues().size();
    std::size_t listed = 0;
    for (const auto& category : library_.categories()) {
        listed += library_.in_category(category).size();
    }
    if (mode_ == Mode::Tables && !library_.in_category(category_).empty()) {
        show_tables(category_);
    } else {
        show_categories();
    }
    if (problems > 0) {
        message(std::to_string(listed) + i18n::tr(" tables, ") + std::to_string(problems) +
                    (problems == 1 ? i18n::tr(" problem") : i18n::tr(" problems")) + i18n::tr(": H shows it"),
                ToastTone::Warning);
    } else {
        message(std::to_string(listed) + i18n::tr(" tables loaded"), ToastTone::Success);
    }
}

void TablesScreen::load_state() {
    std::string error;
    if (const auto json = services().store.load(model::rolltable::kHistoryStore, &error)) {
        history_ = model::rolltable::History::from_json(*json);
    } else if (!error.empty()) {
        LOG_WARN("tables: {}", error);
    }
}

void TablesScreen::save_state() {
    const auto json = history_.to_json();
    if (auto result = services().store.save(model::rolltable::kHistoryStore, json); !result) {
        LOG_WARN("tables: could not save: {}", result.error);
    }
}

void TablesScreen::message(const std::string& text, ToastTone tone) {
    if (toast_) {
        toast_->show(text, tone, 1800);
    }
}

bool TablesScreen::confirm(const char* what) {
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

// ---------------------------------------------------------------------------
// Roll animation: the roll badge shuffles, then the text fades in.

void TablesScreen::start_animation() {
    stop_animation();
    anim_start_ = lv_tick_get();
    lv_obj_set_style_opa(result_text_, LV_OPA_TRANSP, 0);
    anim_timer_ = lv_timer_create(anim_timer_cb, kAnimTickMs, this);
    tick_animation();
}

void TablesScreen::tick_animation() {
    const uint32_t elapsed = lv_tick_elaps(anim_start_);
    if (elapsed < kShuffleMs) {
        const auto colon = anim_final_roll_.find(':');
        if (colon != std::string::npos) {
            const auto dice = anim_final_roll_.substr(0, colon);
            const auto bounds = model::rolltable::dice_bounds(dice);
            const int value = bounds ? services().random.range(bounds->first, bounds->second) : 0;
            set_text(result_roll_, dice + i18n::tr(": ") + std::to_string(value));
        } else {
            static const char* kDots[] = {".", "..", "..."};
            set_text(result_roll_, kDots[(elapsed / 90) % 3]);
        }
        return;
    }
    set_text(result_roll_, anim_final_roll_);
    const uint32_t fade = elapsed - kShuffleMs;
    if (fade >= kFadeMs) {
        stop_animation();
        return;
    }
    const int32_t progress = static_cast<int32_t>(fade * 255 / kFadeMs);
    lv_obj_set_style_opa(result_text_, static_cast<lv_opa_t>(progress), 0);
    lv_obj_set_style_translate_y(result_text_, 8 - progress * 8 / 255, 0);
}

void TablesScreen::stop_animation() {
    if (anim_timer_) {
        lv_timer_delete(anim_timer_);
        anim_timer_ = nullptr;
    }
    if (result_text_) {
        lv_obj_set_style_opa(result_text_, LV_OPA_COVER, 0);
        lv_obj_set_style_translate_y(result_text_, 0, 0);
    }
    if (result_roll_ && mode_ == Mode::Result) {
        set_text(result_roll_, anim_final_roll_);
    }
}

void TablesScreen::anim_timer_cb(lv_timer_t* timer) {
    auto* screen = static_cast<TablesScreen*>(lv_timer_get_user_data(timer));
    if (screen) {
        screen->tick_animation();
    }
}

// ---------------------------------------------------------------------------
// Keys

bool TablesScreen::handle_key(uint32_t key, bool long_pressed) {
    if (long_pressed) {
        return false;
    }
    const char c = key < 128 ? static_cast<char>(std::tolower(static_cast<int>(key))) : '\0';

    if (mode_ == Mode::Help) {
        if (key == LV_KEY_ESC || c == 'h' || c == '?') {
            switch (before_help_) {
                case Mode::Result:
                    show_result(viewing_, false);
                    break;
                case Mode::Log:
                    show_log();
                    break;
                case Mode::Tables:
                    show_tables(category_);
                    break;
                default:
                    show_categories();
                    break;
            }
        } else {
            guide_->handle_key(key);
        }
        return true;
    }

    // Keys that work everywhere else.
    switch (c) {
        case 'h':
        case '?':
            show_help();
            return true;
        case 'l':
            if (mode_ != Mode::Log) {
                show_log();
            }
            return true;
        case 'u':
            reload();
            return true;
        case 'm':
            services().sound.set_effects_enabled(model::settings::toggle_roll_sound(services().store));
            message(services().sound.effects_enabled() ? i18n::tr("Roll sound on") : i18n::tr("Roll sound off"));
            return true;
        default:
            break;
    }

    switch (mode_) {
        case Mode::Categories:
            if (key == LV_KEY_ESC) {
                return false;  // back to the launcher
            }
            return list_->handle_key(key);

        case Mode::Tables:
            if (key == LV_KEY_ESC || view::keys::is_left(key)) {
                show_categories();
                return true;
            }
            if (c == ' ' || c == 'r') {
                list_->handle_key(LV_KEY_ENTER);
                return true;
            }
            return list_->handle_key(key);

        case Mode::Result: {
            if (key == LV_KEY_ESC) {
                stop_animation();
                if (!category_.empty() && !library_.in_category(category_).empty()) {
                    show_tables(category_);
                } else {
                    show_categories();
                }
                return true;
            }
            if (view::keys::is_enter(key) || c == ' ' || c == 'r') {
                if (viewing_ < history_.size()) {
                    roll(history_.at(viewing_).table_id);
                }
                return true;
            }
            if (c == 's') {
                save_to_campaign(viewing_);
                return true;
            }
            if (view::keys::is_left(key)) {
                if (viewing_ + 1 < history_.size()) {
                    show_result(viewing_ + 1, false);
                } else {
                    message(i18n::tr("That is the oldest result"));
                }
                return true;
            }
            if (view::keys::is_right(key)) {
                if (viewing_ > 0) {
                    show_result(viewing_ - 1, false);
                } else {
                    message(i18n::tr("That is the newest result"));
                }
                return true;
            }
            const int32_t step = 20;
            if (view::keys::is_up(key)) {
                lv_obj_scroll_by_bounded(result_scroll_, 0, step, LV_ANIM_ON);
                return true;
            }
            if (view::keys::is_down(key)) {
                lv_obj_scroll_by_bounded(result_scroll_, 0, -step, LV_ANIM_ON);
                return true;
            }
            if (view::keys::is_page_up(key)) {
                lv_obj_scroll_by_bounded(result_scroll_, 0, 60, LV_ANIM_ON);
                return true;
            }
            if (view::keys::is_page_down(key)) {
                lv_obj_scroll_by_bounded(result_scroll_, 0, -60, LV_ANIM_ON);
                return true;
            }
            return true;
        }

        case Mode::Log:
            if (key == LV_KEY_ESC) {
                if (before_log_ == Mode::Result && viewing_ < history_.size()) {
                    show_result(viewing_, false);
                } else if (before_log_ == Mode::Tables) {
                    show_tables(category_);
                } else {
                    show_categories();
                }
                return true;
            }
            if (c == 's') {
                if (!history_.empty()) {
                    save_to_campaign(list_->selected());
                }
                return true;
            }
            if (key == LV_KEY_BACKSPACE || key == LV_KEY_DEL) {
                if (!history_.empty() && confirm(i18n::tr("clear the log"))) {
                    history_.clear();
                    save_state();
                    before_log_ = before_log_ == Mode::Result ? Mode::Tables : before_log_;
                    show_log();
                    message(i18n::tr("Log cleared"));
                }
                return true;
            }
            return list_->handle_key(key);

        case Mode::Help:
            break;
    }
    return false;
}

view::KeyHints TablesScreen::hints() const {
    switch (mode_) {
        case Mode::Categories:
            return {{"F/X", i18n::tr("Move")}, {"ENT", i18n::tr("Open")}, {"L", i18n::tr("Log")}, {"H", i18n::tr("Help")}};
        case Mode::Tables:
            return {{"ENT", i18n::tr("Roll")}, {"ESC", i18n::tr("Back")}, {"L", i18n::tr("Log")}, {"H", i18n::tr("Help")}};
        case Mode::Result:
            return {{"ENT", i18n::tr("Again")}, {"Z/C", i18n::tr("Older/Newer")}, {"S", i18n::tr("To session")}, {"H", i18n::tr("Help")}};
        case Mode::Log:
            return {{"ENT", i18n::tr("Open")}, {"S", i18n::tr("To session")}, {"BKSP x2", i18n::tr("Clear")}, {"ESC", i18n::tr("Back")}};
        case Mode::Help:
            break;
    }
    return {{"F/X", i18n::tr("Scroll")}, {"ESC", i18n::tr("Back")}};
}

view::KeyHints TablesScreen::help() const {
    view::KeyHints rows;
    switch (mode_) {
        case Mode::Categories:
            rows = {
                {"F / X", i18n::tr("Choose a category")},
                {"Fn+L / Fn+M", i18n::tr("Page up / down")},
                {"ENTER", i18n::tr("Open it")},
            };
            break;
        case Mode::Tables:
            rows = {
                {"F / X", i18n::tr("Choose a table")},
                {"ENTER R SPACE", i18n::tr("Roll on it")},
                {i18n::tr("ESC or Z"), i18n::tr("Back to the categories")},
            };
            break;
        case Mode::Result:
            rows = {
                {"ENTER R SPACE", i18n::tr("Roll again on this table")},
                {"Z / C", i18n::tr("Older / newer result")},
                {"F / X", i18n::tr("Scroll a long result")},
                {"Fn+L / Fn+M", i18n::tr("Page up / down")},
                {"S", i18n::tr("Save it to the session log")},
                {"ESC", i18n::tr("Back to the tables")},
            };
            break;
        case Mode::Log:
            rows = {
                {"F / X", i18n::tr("Choose a result")},
                {"ENTER", i18n::tr("Open it in full")},
                {"S", i18n::tr("Save it to the session log")},
                {i18n::tr("BKSP twice"), i18n::tr("Clear the log")},
                {"ESC", i18n::tr("Back")},
            };
            break;
        case Mode::Help:
            return {{"F / X", i18n::tr("Scroll")}, {"Fn+L / Fn+M", i18n::tr("Page up / down")}, {i18n::tr("ESC or H"), i18n::tr("Back")}};
    }
    const view::KeyHints common = {
        {"", i18n::tr("Anywhere in roll tables")},
        {"L", i18n::tr("Log of earlier results")},
        {"U", i18n::tr("Reload tables from files")},
        {"M", i18n::tr("Roll sound on / off")},
        {i18n::tr("H or ?"), i18n::tr("Full guide, your own tables")},
    };
    rows.insert(rows.end(), common.begin(), common.end());
    return rows;
}

// ---------------------------------------------------------------------------
// Theme

void TablesScreen::apply_theme() {
    const auto colors = view::palette(view_model().is_dark_mode());
    lv_obj_set_style_text_color(header_, colors.text, 0);
    lv_obj_set_style_text_color(header_badge_, colors.text_disabled, 0);
    lv_obj_set_style_text_color(result_title_, colors.primary, 0);
    lv_obj_set_style_text_color(result_roll_, colors.warning, 0);
    lv_obj_set_style_bg_color(result_scroll_, colors.button, 0);
    lv_obj_set_style_border_color(result_scroll_, colors.border, 0);
    lv_obj_set_style_text_color(result_text_, colors.text, 0);
    lv_obj_set_style_text_color(result_footer_, colors.text_disabled, 0);
}

void TablesScreen::theme_cb(lv_observer_t* observer, lv_subject_t*) {
    auto* screen = static_cast<TablesScreen*>(lv_observer_get_user_data(observer));
    if (screen) {
        screen->apply_theme();
    }
}

} // namespace screen
