/*
 * SPDX-License-Identifier: MIT
 */

#include "timers_screen.h"

#include "asset_manager.h"
#include "bindings.h"
#include "logger.h"
#include "theme.h"
#include "i18n.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace screen {
namespace {

using model::table::Combatant;
using model::table::Counter;
using model::table::Millis;
using model::table::Timer;
using model::table::TimerKind;
using view::widgets::ToastTone;

// Layout of the 320 x 110 content area.
constexpr int32_t kPad = 4;
constexpr int32_t kTabHeight = 18;
constexpr int32_t kBodyY = 23;
constexpr int32_t kBodyHeight = 110 - kBodyY - 2;
constexpr int32_t kListWidth = 150;
constexpr int32_t kRowHeight = 21;
constexpr uint32_t kTickMs = 200;

const char* const kTabNames[3] = {i18n::tr("1 TIMERS"), i18n::tr("2 COUNTERS"), i18n::tr("3 ROUNDS")};

const lv_font_t* or_default(const lv_font_t* font, const lv_font_t* fallback) {
    return font ? font : fallback;
}

void set_text(lv_obj_t* label, const std::string& text) {
    const char* current = lv_label_get_text(label);
    if (!current || std::strcmp(current, text.c_str()) != 0) {
        lv_label_set_text(label, text.c_str());
    }
}

void show(lv_obj_t* obj, bool visible) {
    if (visible) {
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }
}

void anim_scale_cb(void* obj, int32_t value) {
    lv_obj_set_style_transform_scale(static_cast<lv_obj_t*>(obj), value, 0);
}

std::string counter_range(const Counter& c) {
    if (c.min && c.max) {
        return i18n::tr("of ") + std::to_string(*c.max);
    }
    if (c.max) {
        return i18n::tr("max ") + std::to_string(*c.max);
    }
    if (c.min) {
        return i18n::tr("min ") + std::to_string(*c.min);
    }
    return i18n::tr("no limits");
}

std::string optional_text(const std::optional<int>& value) {
    return value ? std::to_string(*value) : std::string(i18n::tr("none"));
}

// Empty means "no limit".
bool parse_limit(const std::string& text, std::optional<int>& out) {
    std::string t;
    for (char ch : text) {
        if (!std::isspace(static_cast<unsigned char>(ch))) {
            t += ch;
        }
    }
    if (t.empty() || t == "none" || t == "-") {
        out.reset();
        return true;
    }
    try {
        std::size_t used = 0;
        const int value = std::stoi(t, &used);
        if (used != t.size()) {
            return false;
        }
        out = value;
        return true;
    } catch (...) {
        return false;
    }
}

bool parse_int(const std::string& text, int& out) {
    std::optional<int> value;
    if (!parse_limit(text, value) || !value) {
        return false;
    }
    out = *value;
    return true;
}

const char* kTimersGuide =
    i18n::tr("Timers keep running when you leave this screen or close ZeroGM. "
    "When a countdown reaches 0:00 an alarm plays and a message shows on any screen.\n"
    "\n"
    "F / X  -  choose a timer\n"
    "ENTER or SPACE  -  start / pause. On a finished timer: reset it\n"
    "Z / C  or  - / =  -  one minute less / more\n"
    "R  -  reset to the full length\n"
    "N  -  new timer: countdown, stopwatch, torch, rest...\n"
    "E  -  rename or change the length\n"
    "D  -  duplicate,  BKSP twice  -  delete\n"
    "S  -  default alarm sound (beeps, chime, bell, gong, horn, war drums)\n"
    "E then Alarm sound  -  a different sound for one timer\n"
    "M  -  alarm sound on / off\n"
    "1 2 3 or TAB  -  Timers, Counters, Rounds\n"
    "\n"
    "Lengths can be typed as 10 (minutes), 90s, 10m, 1h30m, 1:30 or 1:00:00.\n"
    "\n"
    "With ZeroGM closed or another app open, the ZeroGM alarm service still "
    "plays the sound when a countdown ends. The message shows the next time "
    "you open ZeroGM.");

const char* kCountersGuide =
    i18n::tr("Counters track anything that goes up and down: hit points, torches, "
    "ammo, rations, spell slots, gold.\n"
    "\n"
    "F / X  -  choose a counter\n"
    "Z / C  or  - / =  -  down / up by the step\n"
    "ENTER  -  type a value: 7 sets it, +3 or -5 changes it, "
    "and dice work too: -2d6 rolls damage\n"
    "R  -  reset to the start value\n"
    "N  -  new counter from a template\n"
    "E  -  name, value, start, step, lowest and highest\n"
    "D  -  duplicate,  BKSP twice  -  delete\n"
    "1 2 3 or TAB  -  Timers, Counters, Rounds\n"
    "\n"
    "The bar shows how full a counter is when it has both a lowest and a highest value.");

const char* kRoundsGuide =
    i18n::tr("Track rounds and whose turn it is. The order is sorted by initiative, "
    "highest first; ties keep the order they were added in.\n"
    "\n"
    "ENTER, SPACE or C  -  next turn. After the last one a new round starts\n"
    "Z or B  -  back one turn\n"
    "F / X  -  choose a combatant\n"
    "N  -  add: a name, then a number or dice for initiative (d20+2). "
    "Leave it empty to roll d20\n"
    "I  -  change initiative,  E  -  edit\n"
    "D  -  duplicate (Goblin 2, Goblin 3...)\n"
    "BKSP twice  -  remove\n"
    "R twice  -  back to round 1,  W twice  -  clear the list\n"
    "1 2 3 or TAB  -  Timers, Counters, Rounds");

} // namespace

TimersScreen::TimersScreen(viewmodel::BaseViewModel& view_model,
                           app::AssetManager& assets,
                           services::Services& services)
    : BaseScreen(view_model, assets, services) {
    init();
    tick_timer_ = lv_timer_create(tick_cb, kTickMs, this);
}

TimersScreen::~TimersScreen() {
    for (auto** timer : {&tick_timer_, &defer_timer_}) {
        if (*timer) {
            lv_timer_delete(*timer);
            *timer = nullptr;
        }
    }
}

model::table::TableTools& TimersScreen::tools() {
    return view_model().table_tools();
}

TimersScreen::Tab TimersScreen::tab() const {
    return static_cast<Tab>(std::clamp(const_cast<TimersScreen*>(this)->tools().tab, 0, 2));
}

// ---------------------------------------------------------------------------
// Building

void TimersScreen::build_content(lv_obj_t* content) {
    main_ = lv_obj_create(content);
    lv_obj_remove_style_all(main_);
    lv_obj_set_size(main_, LV_PCT(100), LV_PCT(100));
    lv_obj_clear_flag(main_, LV_OBJ_FLAG_SCROLLABLE);
    build_tabs(main_);
    build_rows(main_);
    build_panel(main_);

    header_ = lv_label_create(content);
    lv_obj_set_width(header_, view::kScreenWidth - 2 * kPad);
    lv_label_set_long_mode(header_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(header_, or_default(assets().load_standard_font(12), &lv_font_montserrat_12), 0);
    lv_obj_set_pos(header_, kPad + 2, 4);
    show(header_, false);

    list_ = std::make_unique<view::widgets::ListView>(content, view_model(), assets());
    list_->build();
    lv_obj_set_size(list_->root(), LV_PCT(100), 110 - 22);
    lv_obj_set_pos(list_->root(), 0, 22);
    show(list_->root(), false);
    list_->set_on_activate([this](std::size_t index) {
        if (index >= choices_.size()) {
            return;
        }
        auto action = choices_[index].action;
        if (mode_ == Mode::Picker) {
            set_mode(Mode::Main);
        }
        if (action) {
            action();
        }
    });

    guide_ = std::make_unique<view::widgets::DetailView>(content, view_model(), assets());
    guide_->build();
    show(guide_->root(), false);

    auto* screen_root = lv_obj_get_screen(content);
    prompt_ = std::make_unique<view::widgets::TextPrompt>(screen_root, view_model(), assets());
    prompt_->build();
    toast_ = std::make_unique<view::widgets::Toast>(screen_root, view_model(), assets());
    toast_->build();

    reactive::observe_obj(main_, view_model().dark_mode_subject(), theme_cb, this);
    refresh();
}

void TimersScreen::build_tabs(lv_obj_t* parent) {
    const auto* font = or_default(assets().load_standard_font(11), &lv_font_montserrat_10);
    int32_t x = kPad;
    const int32_t widths[3] = {66, 86, 70};
    for (std::size_t i = 0; i < tab_labels_.size(); ++i) {
        auto* label = lv_label_create(parent);
        lv_obj_set_size(label, widths[i], kTabHeight);
        lv_obj_set_pos(label, x, 2);
        lv_obj_set_style_text_font(label, font, 0);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_pad_top(label, 3, 0);
        lv_obj_set_style_radius(label, 9, 0);
        lv_label_set_text(label, kTabNames[i]);
        tab_labels_[i] = label;
        x += widths[i] + 3;
    }
    status_ = lv_label_create(parent);
    lv_obj_set_width(status_, view::kScreenWidth - x - kPad);
    lv_obj_set_pos(status_, x, 5);
    lv_obj_set_style_text_font(status_, font, 0);
    lv_obj_set_style_text_align(status_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_long_mode(status_, LV_LABEL_LONG_CLIP);
}

void TimersScreen::build_rows(lv_obj_t* parent) {
    const auto* name_font = or_default(assets().load_standard_font(12, app::StandardFontWeight::Regular),
                                       &lv_font_montserrat_12);
    const auto* value_font = or_default(assets().load_standard_font(12), &lv_font_montserrat_12);
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        auto& row = rows_[i];
        row.obj = lv_obj_create(parent);
        lv_obj_remove_style_all(row.obj);
        lv_obj_set_size(row.obj, kListWidth, kRowHeight - 1);
        lv_obj_set_pos(row.obj, kPad, kBodyY + static_cast<int32_t>(i) * kRowHeight);
        lv_obj_clear_flag(row.obj, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_radius(row.obj, 4, 0);
        lv_obj_set_style_border_side(row.obj, LV_BORDER_SIDE_LEFT, 0);

        row.name = lv_label_create(row.obj);
        lv_obj_set_width(row.name, kListWidth - 62);
        lv_label_set_long_mode(row.name, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(row.name, name_font, 0);
        lv_obj_align(row.name, LV_ALIGN_LEFT_MID, 6, 0);

        row.value = lv_label_create(row.obj);
        lv_obj_set_width(row.value, 58);
        lv_obj_set_style_text_align(row.value, LV_TEXT_ALIGN_RIGHT, 0);
        lv_label_set_long_mode(row.value, LV_LABEL_LONG_CLIP);
        lv_obj_set_style_text_font(row.value, value_font, 0);
        lv_obj_align(row.value, LV_ALIGN_RIGHT_MID, -5, 0);
    }

    empty_ = lv_label_create(parent);
    lv_obj_set_width(empty_, kListWidth - 8);
    lv_label_set_long_mode(empty_, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(empty_, name_font, 0);
    lv_obj_set_pos(empty_, kPad + 4, kBodyY + 4);
}

void TimersScreen::build_panel(lv_obj_t* parent) {
    const int32_t x = kPad + kListWidth + 4;
    panel_ = lv_obj_create(parent);
    lv_obj_remove_style_all(panel_);
    lv_obj_set_pos(panel_, x, kBodyY);
    lv_obj_set_size(panel_, view::kScreenWidth - x - kPad, kBodyHeight);
    lv_obj_clear_flag(panel_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(panel_, 6, 0);
    lv_obj_set_style_bg_opa(panel_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(panel_, 1, 0);

    const auto* small = or_default(assets().load_standard_font(11), &lv_font_montserrat_10);
    const auto* small_regular =
        or_default(assets().load_standard_font(11, app::StandardFontWeight::Regular), &lv_font_montserrat_10);

    caption_ = lv_label_create(panel_);
    lv_obj_set_width(caption_, LV_PCT(94));
    lv_label_set_long_mode(caption_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(caption_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(caption_, small, 0);
    lv_obj_align(caption_, LV_ALIGN_TOP_MID, 0, 4);

    big_ = lv_label_create(panel_);
    lv_obj_set_style_text_font(big_, or_default(assets().load_standard_font(30), &lv_font_montserrat_28), 0);
    lv_obj_align(big_, LV_ALIGN_TOP_MID, 0, 17);
    lv_obj_set_style_transform_pivot_x(big_, LV_PCT(50), 0);
    lv_obj_set_style_transform_pivot_y(big_, LV_PCT(50), 0);

    line1_ = lv_label_create(panel_);
    lv_obj_set_width(line1_, LV_PCT(94));
    lv_label_set_long_mode(line1_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(line1_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(line1_, small, 0);
    lv_obj_align(line1_, LV_ALIGN_TOP_MID, 0, 53);

    line2_ = lv_label_create(panel_);
    lv_obj_set_width(line2_, LV_PCT(94));
    lv_label_set_long_mode(line2_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(line2_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(line2_, small_regular, 0);
    lv_obj_align(line2_, LV_ALIGN_TOP_MID, 0, 67);

    bar_ = lv_bar_create(panel_);
    lv_obj_set_size(bar_, LV_PCT(84), 5);
    lv_obj_align(bar_, LV_ALIGN_TOP_MID, 0, 70);
    lv_bar_set_range(bar_, 0, 1000);
}

// ---------------------------------------------------------------------------
// Tabs, modes and selection

void TimersScreen::set_tab(Tab next) {
    tools().tab = static_cast<int>(next);
    first_row_ = 0;
    save();
    refresh();
    refresh_hints();
}

void TimersScreen::set_mode(Mode mode) {
    mode_ = mode;
    show(main_, mode == Mode::Main);
    show(list_->root(), mode == Mode::Picker || mode == Mode::Edit);
    show(header_, mode == Mode::Picker || mode == Mode::Edit || mode == Mode::Help);
    show(guide_->root(), mode == Mode::Help);
    pending_confirm_.clear();
    if (mode == Mode::Main) {
        refresh();
    }
    refresh_hints();
}

std::size_t TimersScreen::item_count() const {
    auto& t = const_cast<TimersScreen*>(this)->tools();
    switch (tab()) {
        case Tab::Timers:
            return t.timers().size();
        case Tab::Counters:
            return t.counters().size();
        case Tab::Rounds:
            return t.tracker().order().size();
    }
    return 0;
}

std::size_t& TimersScreen::selected() {
    switch (tab()) {
        case Tab::Timers:
            return tools().timer_selected;
        case Tab::Counters:
            return tools().counter_selected;
        case Tab::Rounds:
            break;
    }
    return tools().combatant_selected;
}

void TimersScreen::select(int delta) {
    const auto count = item_count();
    if (count == 0) {
        return;
    }
    auto& index = selected();
    const long next = std::clamp<long>(static_cast<long>(index) + delta, 0, static_cast<long>(count) - 1);
    if (static_cast<std::size_t>(next) != index) {
        index = static_cast<std::size_t>(next);
        refresh();
    }
}

// ---------------------------------------------------------------------------
// Sub-screens

void TimersScreen::open_choices(const std::string& header, std::vector<Choice> choices) {
    const bool same_menu = mode_ == Mode::Edit && lv_label_get_text(header_) == header;
    const std::size_t keep = same_menu ? list_->selected() : 0;
    choices_ = std::move(choices);
    std::vector<view::widgets::ListItem> items;
    for (const auto& choice : choices_) {
        view::widgets::ListItem item;
        item.title = choice.title;
        item.subtitle = choice.subtitle;
        items.push_back(std::move(item));
    }
    list_->set_on_selection_changed(nullptr);
    list_->set_items(std::move(items));
    list_->set_selected(std::min(keep, choices_.empty() ? 0 : choices_.size() - 1));
    list_->set_on_selection_changed([this](std::size_t index) {
        if (index < choices_.size() && choices_[index].on_select) {
            choices_[index].on_select();
        }
    });
    lv_label_set_text(header_, header.c_str());
}

void TimersScreen::preview_sound(const std::string& id) {
    if (const auto file = model::table::alarm_sound_file(id); !file.empty()) {
        services().sound.play(assets().resolve(file));
    }
}

void TimersScreen::open_sound_picker(std::optional<std::size_t> timer_index) {
    auto& t = tools();
    if (timer_index && *timer_index >= t.timers().size()) {
        return;
    }
    std::vector<Choice> choices;
    std::size_t current = 0;
    const std::string chosen = timer_index ? t.timers()[*timer_index].sound : t.default_sound;
    if (timer_index) {
        const auto* fallback = model::table::find_alarm_sound(t.sound_for(Timer{}));
        Choice choice;
        choice.title = std::string(i18n::tr("Default (")) + (fallback ? fallback->label : i18n::tr("Beeps")) + i18n::tr(")");
        choice.subtitle = i18n::tr("Follows S on the Timers tab");
        choice.on_select = [this]() { preview_sound(tools().sound_for(Timer{})); };
        choice.action = [this, timer_index]() {
            if (*timer_index < tools().timers().size()) {
                tools().timers()[*timer_index].sound.clear();
                save();
            }
            open_edit_menu();
        };
        choices.push_back(std::move(choice));
    }
    for (const auto& sound : model::table::alarm_sounds()) {
        const std::string id = sound.id;
        if (id == chosen) {
            current = choices.size();
        }
        Choice choice;
        choice.title = sound.label;
        choice.subtitle = id == "none" ? i18n::tr("No sound, only the message") : i18n::tr("Plays when you move here");
        choice.on_select = [this, id]() { preview_sound(id); };
        choice.action = [this, id, timer_index]() {
            const auto* picked = model::table::find_alarm_sound(id);
            if (timer_index) {
                if (*timer_index < tools().timers().size()) {
                    tools().timers()[*timer_index].sound = id;
                    save();
                }
                open_edit_menu();
            } else {
                tools().default_sound = id;
                save();
                refresh();
                message(std::string(i18n::tr("Default alarm: ")) + (picked ? picked->label : id.c_str()));
            }
        };
        choices.push_back(std::move(choice));
    }
    const std::string header = timer_index ? i18n::tr("Alarm sound for ") + t.timers()[*timer_index].name
                                           : std::string(i18n::tr("Default alarm sound for all timers"));
    mode_ = Mode::Main;  // so open_choices does not keep an old selection
    open_choices(header, std::move(choices));
    list_->set_on_selection_changed(nullptr);
    list_->set_selected(current);
    list_->set_on_selection_changed([this](std::size_t index) {
        if (index < choices_.size() && choices_[index].on_select) {
            choices_[index].on_select();
        }
    });
    set_mode(Mode::Picker);
}

void TimersScreen::open_new_menu() {
    std::vector<Choice> choices;
    switch (tab()) {
        case Tab::Timers:
            for (const auto& tmpl : model::table::timer_templates()) {
                Choice choice;
                choice.title = tmpl.label;
                if (tmpl.kind == TimerKind::Stopwatch) {
                    choice.subtitle = i18n::tr("Counts up from 0:00");
                } else if (tmpl.duration == 0) {
                    choice.subtitle = i18n::tr("Type a length and a name");
                } else {
                    choice.subtitle = i18n::tr("Counts down from ") + model::table::format_duration(tmpl.duration);
                }
                choice.action = [this, tmpl]() {
                    Timer timer;
                    timer.name = tmpl.name;
                    timer.kind = tmpl.kind;
                    timer.duration = tmpl.duration;
                    if (tmpl.kind == TimerKind::Countdown && tmpl.duration == 0) {
                        prompt(i18n::tr("Length of the countdown"), "", i18n::tr("e.g. 10m, 90s, 1:30, 1h"), 16,
                               [this, timer](const std::string& text) mutable {
                                   const auto length = model::table::parse_duration(text);
                                   if (!length) {
                                       message(i18n::tr("Try 10m, 90s, 1:30 or 1h"), ToastTone::Error);
                                       return;
                                   }
                                   timer.duration = *length;
                                   defer([this, timer]() {
                                       prompt(i18n::tr("Name the timer"), "", i18n::tr("e.g. Ritual, Guards return"), 32,
                                              [this, timer](const std::string& name) mutable {
                                                  timer.name = name.empty() ? i18n::tr("Timer") : name;
                                                  add_timer(timer);
                                              });
                                   });
                               });
                        return;
                    }
                    add_timer(timer);
                };
                choices.push_back(std::move(choice));
            }
            open_choices(i18n::tr("New timer: it starts right away"), std::move(choices));
            break;
        case Tab::Counters:
            for (const auto& tmpl : model::table::counter_templates()) {
                Choice choice;
                choice.title = tmpl.label;
                const auto& c = tmpl.counter;
                choice.subtitle = i18n::tr("Starts at ") + std::to_string(c.start) + i18n::tr(", ") + counter_range(c) +
                                  (c.step != 1 ? i18n::tr(", step ") + std::to_string(c.step) : std::string());
                const bool ask_max = std::string(tmpl.label) == i18n::tr("Hit points");
                const bool ask_name = std::string(tmpl.label) == i18n::tr("Custom");
                if (ask_max) {
                    choice.subtitle = i18n::tr("Type the maximum (number or dice)");
                } else if (ask_name) {
                    choice.subtitle = i18n::tr("Type a name, no limits");
                }
                choice.action = [this, c, ask_max, ask_name]() {
                    if (ask_max) {
                        prompt(i18n::tr("Maximum hit points"), "", i18n::tr("e.g. 24, or dice: 3d8+3"), 24,
                               [this, c](const std::string& text) {
                                   std::string error;
                                   const auto value = model::table::roll_number(text, services().random, &error);
                                   if (!value || *value < 1) {
                                       message(value ? i18n::tr("Must be 1 or more") : error, ToastTone::Error);
                                       return;
                                   }
                                   Counter counter = c;
                                   counter.max = *value;
                                   counter.start = *value;
                                   counter.value = *value;
                                   add_counter(counter);
                               });
                        return;
                    }
                    if (ask_name) {
                        prompt(i18n::tr("Name the counter"), "", i18n::tr("e.g. Arrows, Doom, Spell slots"), 32,
                               [this, c](const std::string& text) {
                                   Counter counter = c;
                                   counter.name = text.empty() ? i18n::tr("Counter") : text;
                                   add_counter(counter);
                               });
                        return;
                    }
                    add_counter(c);
                };
                choices.push_back(std::move(choice));
            }
            open_choices(i18n::tr("New counter"), std::move(choices));
            break;
        case Tab::Rounds:
            add_combatant_flow();
            return;
    }
    set_mode(Mode::Picker);
}

void TimersScreen::open_edit_menu() {
    const auto index = selected();
    std::vector<Choice> choices;
    std::string header;
    auto& t = tools();
    switch (tab()) {
        case Tab::Timers: {
            if (index >= t.timers().size()) {
                return;
            }
            const auto& timer = t.timers()[index];
            header = i18n::tr("Edit ") + timer.name;
            choices.push_back({i18n::tr("Name"), timer.name, [this, index]() {
                                   prompt(i18n::tr("Rename timer"), tools().timers()[index].name, "", 32,
                                          [this, index](const std::string& text) {
                                              if (!text.empty() && index < tools().timers().size()) {
                                                  tools().timers()[index].name = text;
                                                  save();
                                              }
                                              open_edit_menu();
                                          });
                               }});
            if (timer.is_countdown()) {
                choices.push_back(
                    {i18n::tr("Length"), model::table::describe_duration(timer.duration) + i18n::tr(", ENTER changes it and resets"),
                     [this, index]() {
                         prompt(i18n::tr("Length of the countdown"),
                                model::table::format_duration(tools().timers()[index].duration),
                                i18n::tr("e.g. 10m, 90s, 1:30, 1h"), 16, [this, index](const std::string& text) {
                                    const auto length = model::table::parse_duration(text);
                                    if (!length) {
                                        message(i18n::tr("Try 10m, 90s, 1:30 or 1h"), ToastTone::Error);
                                    } else if (index < tools().timers().size()) {
                                        auto& timer = tools().timers()[index];
                                        const bool was_running = timer.running();
                                        timer.reset();
                                        timer.set_duration(*length);
                                        if (was_running) {
                                            timer.start(model::table::wall_clock_now());
                                        }
                                        save();
                                    }
                                    open_edit_menu();
                                });
                     }});
                const auto* sound = model::table::find_alarm_sound(t.sound_for(timer));
                choices.push_back({i18n::tr("Alarm sound"),
                                   std::string(sound ? sound->label : i18n::tr("Beeps")) +
                                       (timer.sound.empty() ? i18n::tr(" (default)") : ""),
                                   [this, index]() { open_sound_picker(index); }});
            }
            break;
        }
        case Tab::Counters: {
            if (index >= t.counters().size()) {
                return;
            }
            const auto& c = t.counters()[index];
            header = i18n::tr("Edit ") + c.name;
            auto field = [this, index](const char* title, const char* hint, std::string text,
                                       std::function<bool(Counter&, const std::string&)> apply) {
                return [this, index, title, hint, text, apply]() {
                    prompt(title, text, hint, 16, [this, index, apply](const std::string& typed) {
                        if (index < tools().counters().size()) {
                            if (apply(tools().counters()[index], typed)) {
                                save();
                            } else {
                                message(i18n::tr("That is not a whole number"), ToastTone::Error);
                            }
                        }
                        open_edit_menu();
                    });
                };
            };
            choices.push_back({i18n::tr("Name"), c.name, [this, index]() {
                                   prompt(i18n::tr("Rename counter"), tools().counters()[index].name, "", 32,
                                          [this, index](const std::string& text) {
                                              if (!text.empty() && index < tools().counters().size()) {
                                                  tools().counters()[index].name = text;
                                                  save();
                                              }
                                              open_edit_menu();
                                          });
                               }});
            choices.push_back({i18n::tr("Value"), std::to_string(c.value),
                               field(i18n::tr("Value"), i18n::tr("e.g. 12"), std::to_string(c.value),
                                     [](Counter& counter, const std::string& typed) {
                                         int v = 0;
                                         if (!parse_int(typed, v)) return false;
                                         counter.set(v);
                                         return true;
                                     })});
            choices.push_back({i18n::tr("Start value"), std::to_string(c.start) + i18n::tr(", R resets to it"),
                               field(i18n::tr("Start value (R resets to it)"), i18n::tr("e.g. 10"), std::to_string(c.start),
                                     [](Counter& counter, const std::string& typed) {
                                         int v = 0;
                                         if (!parse_int(typed, v)) return false;
                                         counter.start = v;
                                         return true;
                                     })});
            choices.push_back({i18n::tr("Step"), std::to_string(c.step) + i18n::tr(", how much Z / C change it"),
                               field(i18n::tr("Step for Z / C"), i18n::tr("e.g. 1 or 5"), std::to_string(c.step),
                                     [](Counter& counter, const std::string& typed) {
                                         int v = 0;
                                         if (!parse_int(typed, v) || v < 1) return false;
                                         counter.step = v;
                                         return true;
                                     })});
            choices.push_back({i18n::tr("Lowest"), optional_text(c.min) + i18n::tr(", empty for none"),
                               field(i18n::tr("Lowest value (empty: none)"), i18n::tr("e.g. 0"), c.min ? std::to_string(*c.min) : "",
                                     [](Counter& counter, const std::string& typed) {
                                         std::optional<int> v;
                                         if (!parse_limit(typed, v)) return false;
                                         if (v && counter.max && *v > *counter.max) return false;
                                         counter.min = v;
                                         counter.set(counter.value);
                                         return true;
                                     })});
            choices.push_back({i18n::tr("Highest"), optional_text(c.max) + i18n::tr(", empty for none"),
                               field(i18n::tr("Highest value (empty: none)"), i18n::tr("e.g. 20"), c.max ? std::to_string(*c.max) : "",
                                     [](Counter& counter, const std::string& typed) {
                                         std::optional<int> v;
                                         if (!parse_limit(typed, v)) return false;
                                         if (v && counter.min && *v < *counter.min) return false;
                                         counter.max = v;
                                         counter.set(counter.value);
                                         return true;
                                     })});
            break;
        }
        case Tab::Rounds: {
            const auto& order = t.tracker().order();
            if (index >= order.size()) {
                return;
            }
            header = i18n::tr("Edit ") + order[index].name;
            choices.push_back({i18n::tr("Name"), order[index].name, [this, index]() {
                                   prompt(i18n::tr("Rename"), tools().tracker().order()[index].name, "", 32,
                                          [this, index](const std::string& text) {
                                              tools().tracker().rename(index, text);
                                              save();
                                              open_edit_menu();
                                          });
                               }});
            choices.push_back({i18n::tr("Initiative"), std::to_string(order[index].initiative),
                               [this, index]() { set_initiative(index); }});
            break;
        }
    }
    open_choices(header, std::move(choices));
    if (mode_ != Mode::Edit) {
        set_mode(Mode::Edit);
    }
}

void TimersScreen::open_help() {
    switch (tab()) {
        case Tab::Timers:
            guide_->set_title(i18n::tr("Timers"));
            guide_->set_body(kTimersGuide);
            break;
        case Tab::Counters:
            guide_->set_title(i18n::tr("Counters"));
            guide_->set_body(kCountersGuide);
            break;
        case Tab::Rounds:
            guide_->set_title(i18n::tr("Rounds and initiative"));
            guide_->set_body(kRoundsGuide);
            break;
    }
    lv_label_set_text(header_, "");
    set_mode(Mode::Help);
    show(header_, false);
}

void TimersScreen::prompt(const std::string& title, const std::string& text, const std::string& placeholder,
                          uint32_t max_length, std::function<void(const std::string&)> done) {
    view::widgets::TextPromptOptions options;
    options.title = title;
    options.text = text;
    options.placeholder = placeholder;
    options.max_length = max_length;
    prompt_->open(options, [done](const std::string& typed) { done(typed); }, [this]() { refresh_hints(); });
    refresh_hints();
}

void TimersScreen::defer(std::function<void()> action) {
    deferred_ = std::move(action);
    if (!defer_timer_) {
        defer_timer_ = lv_timer_create(defer_timer_cb, 0, this);
        lv_timer_set_repeat_count(defer_timer_, 1);
    }
}

// ---------------------------------------------------------------------------
// Actions

std::string TimersScreen::unique_timer_name(const std::string& name) const {
    std::vector<std::string> taken;
    for (const auto& t : const_cast<TimersScreen*>(this)->tools().timers()) {
        taken.push_back(t.name);
    }
    if (std::find(taken.begin(), taken.end(), name) == taken.end()) {
        return name;
    }
    return model::table::next_copy_name(name, taken);
}

std::string TimersScreen::unique_counter_name(const std::string& name) const {
    std::vector<std::string> taken;
    for (const auto& c : const_cast<TimersScreen*>(this)->tools().counters()) {
        taken.push_back(c.name);
    }
    if (std::find(taken.begin(), taken.end(), name) == taken.end()) {
        return name;
    }
    return model::table::next_copy_name(name, taken);
}

void TimersScreen::add_timer(Timer timer) {
    timer.name = unique_timer_name(timer.name);
    timer.start(model::table::wall_clock_now());
    if (!tools().add_timer(timer)) {
        message(i18n::tr("Timer list is full"), ToastTone::Warning);
        return;
    }
    tools().timer_selected = tools().timers().size() - 1;
    save();
    refresh();
    message(timer.name + i18n::tr(" started"), ToastTone::Success);
}

void TimersScreen::add_counter(Counter counter) {
    counter.name = unique_counter_name(counter.name);
    if (!tools().add_counter(counter)) {
        message(i18n::tr("Counter list is full"), ToastTone::Warning);
        return;
    }
    tools().counter_selected = tools().counters().size() - 1;
    save();
    refresh();
}

void TimersScreen::add_combatant_flow() {
    if (tools().tracker().order().size() >= model::table::Tracker::kMaxCombatants) {
        message(i18n::tr("The list is full"), ToastTone::Warning);
        return;
    }
    prompt(i18n::tr("Add to the order: name"), "", i18n::tr("e.g. Goblin, Aria"), 32, [this](const std::string& name) {
        if (name.empty()) {
            return;
        }
        defer([this, name]() {
            prompt(i18n::tr("Initiative for ") + name, "", i18n::tr("15, d20+2, empty rolls d20"), 24,
                   [this, name](const std::string& text) { add_combatant(name, text); });
        });
    });
}

void TimersScreen::add_combatant(const std::string& name, const std::string& initiative_text) {
    std::string error;
    const std::string text = initiative_text.empty() ? std::string("d20") : initiative_text;
    const auto value = model::table::roll_number(text, services().random, &error);
    if (!value) {
        message(error, ToastTone::Error);
        return;
    }
    const auto index = tools().tracker().add({name, *value});
    if (!index) {
        message(i18n::tr("The list is full"), ToastTone::Warning);
        return;
    }
    tools().combatant_selected = *index;
    save();
    refresh();
    const bool rolled = model::table::roll_number(text, services().random).has_value() &&
                        text.find_first_of("dD") != std::string::npos;
    message(name + i18n::tr(": initiative ") + std::to_string(*value) + (rolled ? i18n::tr(" (") + text + i18n::tr(")") : ""),
            ToastTone::Success);
}

void TimersScreen::set_initiative(std::size_t index) {
    const auto& order = tools().tracker().order();
    if (index >= order.size()) {
        return;
    }
    const std::string name = order[index].name;
    prompt(i18n::tr("Initiative for ") + name, std::to_string(order[index].initiative), i18n::tr("15 or d20+2"), 24,
           [this, index](const std::string& text) {
               std::string error;
               const auto value =
                   model::table::roll_number(text.empty() ? std::string("d20") : text, services().random, &error);
               if (!value) {
                   message(error, ToastTone::Error);
                   return;
               }
               tools().combatant_selected = tools().tracker().set_initiative(index, *value);
               save();
               if (mode_ == Mode::Edit) {
                   tools().combatant_selected = tools().combatant_selected;
                   open_edit_menu();
               } else {
                   refresh();
               }
           });
}

void TimersScreen::set_counter_value() {
    const auto index = tools().counter_selected;
    if (index >= tools().counters().size()) {
        return;
    }
    const auto& c = tools().counters()[index];
    prompt(c.name + i18n::tr(": now ") + std::to_string(c.value), "", i18n::tr("7 sets, +3 / -5 change, -2d6 rolls"), 24,
           [this, index](const std::string& text) {
               if (text.empty() || index >= tools().counters().size()) {
                   return;
               }
               const auto entry = model::table::parse_counter_entry(text, services().random);
               if (!entry.ok) {
                   message(entry.error, ToastTone::Error);
                   return;
               }
               auto& counter = tools().counters()[index];
               const int change = model::table::apply_counter_entry(counter, entry);
               save();
               refresh();
               pop_value();
               if (!entry.detail.empty()) {
                   message(entry.detail + " = " + std::to_string(entry.amount));
               } else if (entry.relative && change != entry.amount) {
                   message(i18n::tr("Stopped at ") + std::to_string(counter.value), ToastTone::Warning);
               }
           });
}

void TimersScreen::duplicate_selected() {
    const auto index = selected();
    auto& t = tools();
    switch (tab()) {
        case Tab::Timers:
            if (index < t.timers().size()) {
                Timer copy = t.timers()[index];
                copy.reset();
                add_timer(copy);
            }
            break;
        case Tab::Counters:
            if (index < t.counters().size()) {
                Counter copy = t.counters()[index];
                copy.reset();
                add_counter(copy);
            }
            break;
        case Tab::Rounds:
            if (index < t.tracker().order().size()) {
                Combatant copy = t.tracker().order()[index];
                std::vector<std::string> taken;
                for (const auto& c : t.tracker().order()) {
                    taken.push_back(c.name);
                }
                copy.name = model::table::next_copy_name(copy.name, taken);
                if (const auto added = t.tracker().add(copy)) {
                    t.combatant_selected = *added;
                    save();
                    refresh();
                    message(i18n::tr("Added ") + copy.name);
                } else {
                    message(i18n::tr("The list is full"), ToastTone::Warning);
                }
            }
            break;
    }
}

void TimersScreen::delete_selected() {
    const auto index = selected();
    if (index >= item_count()) {
        return;
    }
    const char* what = tab() == Tab::Rounds ? i18n::tr("remove it") : i18n::tr("delete it");
    if (!confirm(what)) {
        return;
    }
    auto& t = tools();
    std::string name;
    switch (tab()) {
        case Tab::Timers:
            name = t.timers()[index].name;
            t.remove_timer(index);
            break;
        case Tab::Counters:
            name = t.counters()[index].name;
            t.remove_counter(index);
            break;
        case Tab::Rounds:
            name = t.tracker().order()[index].name;
            t.tracker().remove(index);
            t.combatant_selected = std::min(index, t.tracker().order().empty() ? 0 : t.tracker().order().size() - 1);
            break;
    }
    save();
    refresh();
    message((tab() == Tab::Rounds ? i18n::tr("Removed ") : i18n::tr("Deleted ")) + name);
}

bool TimersScreen::confirm(const char* what) {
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
// Keys

bool TimersScreen::text_entry_active() const {
    return prompt_ && prompt_->is_open();
}

bool TimersScreen::handle_key(uint32_t key, bool long_pressed) {
    if (long_pressed) {
        return false;
    }
    if (prompt_ && prompt_->is_open()) {
        const bool used = prompt_->handle_key(key);
        if (!prompt_->is_open()) {
            refresh_hints();
        }
        return used;
    }

    const char c = key < 128 ? static_cast<char>(std::tolower(static_cast<int>(key))) : '\0';

    if (mode_ == Mode::Help) {
        if (key == LV_KEY_ESC || c == 'h' || c == '?') {
            set_mode(Mode::Main);
        } else {
            guide_->handle_key(key);
        }
        return true;
    }
    if (mode_ == Mode::Picker || mode_ == Mode::Edit) {
        if (key == LV_KEY_ESC) {
            set_mode(Mode::Main);
            return true;
        }
        list_->handle_key(key);
        return true;
    }

    // Main
    if (handle_common_key(key, c)) {
        return true;
    }
    switch (tab()) {
        case Tab::Timers:
            return handle_timer_key(key, c);
        case Tab::Counters:
            return handle_counter_key(key, c);
        case Tab::Rounds:
            return handle_round_key(key, c);
    }
    return false;
}

bool TimersScreen::handle_common_key(uint32_t key, char c) {
    if (c >= '1' && c <= '3') {
        set_tab(static_cast<Tab>(c - '1'));
        return true;
    }
    if (key == LV_KEY_NEXT) {  // Tab
        set_tab(static_cast<Tab>((static_cast<int>(tab()) + 1) % 3));
        return true;
    }
    if (view::keys::is_up(key)) {
        select(-1);
        return true;
    }
    if (view::keys::is_down(key)) {
        select(1);
        return true;
    }
    if (key == LV_KEY_HOME) {
        select(-1000);
        return true;
    }
    if (key == LV_KEY_END) {
        select(1000);
        return true;
    }
    switch (c) {
        case 'h':
        case '?':
        case '/':
            open_help();
            return true;
        case 'n':
            open_new_menu();
            return true;
        case 'e':
            open_edit_menu();
            return true;
        case 'd':
            duplicate_selected();
            return true;
        case 'm':
            tools().muted = !tools().muted;
            save();
            refresh();
            message(tools().muted ? i18n::tr("Alarm sound off") : i18n::tr("Alarm sound on"));
            return true;
        default:
            break;
    }
    if (key == LV_KEY_BACKSPACE || key == LV_KEY_DEL) {
        delete_selected();
        return true;
    }
    return false;
}

bool TimersScreen::handle_timer_key(uint32_t key, char c) {
    auto& timers = tools().timers();
    const auto index = tools().timer_selected;
    if (c == 's') {
        open_sound_picker(std::nullopt);
        return true;
    }
    if (index >= timers.size()) {
        if (view::keys::is_enter(key) || c == ' ') {
            open_new_menu();
            return true;
        }
        return false;
    }
    auto& timer = timers[index];
    const Millis now = model::table::wall_clock_now();
    if (view::keys::is_enter(key) || c == ' ') {
        const bool was_finished = timer.finished(now);
        timer.toggle(now);
        save();
        refresh();
        if (was_finished) {
            message(timer.name + i18n::tr(" reset"));
        }
        return true;
    }
    if (c == 'r') {
        timer.reset();
        save();
        refresh();
        message(timer.name + i18n::tr(" reset"));
        return true;
    }
    if (view::keys::is_left(key) || c == '-' || c == '_') {
        timer.adjust(-model::table::kMinute, now);
        save();
        refresh();
        return true;
    }
    if (view::keys::is_right(key) || c == '=' || c == '+') {
        timer.adjust(model::table::kMinute, now);
        save();
        refresh();
        return true;
    }
    return false;
}

bool TimersScreen::handle_counter_key(uint32_t key, char c) {
    auto& counters = tools().counters();
    const auto index = tools().counter_selected;
    if (index >= counters.size()) {
        if (view::keys::is_enter(key) || c == ' ') {
            open_new_menu();
            return true;
        }
        return false;
    }
    auto& counter = counters[index];
    if (view::keys::is_left(key) || c == '-' || c == '_') {
        const int before = counter.value;
        counter.adjust(-counter.step);
        if (counter.value != before) {
            save();
            refresh();
            pop_value();
        }
        return true;
    }
    if (view::keys::is_right(key) || c == '=' || c == '+') {
        const int before = counter.value;
        counter.adjust(counter.step);
        if (counter.value != before) {
            save();
            refresh();
            pop_value();
        }
        return true;
    }
    if (view::keys::is_enter(key) || c == ' ') {
        set_counter_value();
        return true;
    }
    if (c == 'r') {
        counter.reset();
        save();
        refresh();
        pop_value();
        message(counter.name + i18n::tr(" back to ") + std::to_string(counter.value));
        return true;
    }
    return false;
}

bool TimersScreen::handle_round_key(uint32_t key, char c) {
    auto& tracker = tools().tracker();
    if (view::keys::is_enter(key) || c == ' ' || view::keys::is_right(key)) {
        const bool new_round = tracker.next();
        tools().combatant_selected = tracker.turn();
        save();
        refresh();
        pop_value();
        if (new_round) {
            message(i18n::tr("Round ") + std::to_string(tracker.round()), ToastTone::Success);
        }
        return true;
    }
    if (view::keys::is_left(key) || c == 'b') {
        tracker.previous();
        tools().combatant_selected = tracker.turn();
        save();
        refresh();
        return true;
    }
    if (c == 'i') {
        set_initiative(tools().combatant_selected);
        return true;
    }
    if (c == 'r') {
        if (confirm(i18n::tr("go back to round 1"))) {
            tracker.restart();
            tools().combatant_selected = 0;
            save();
            refresh();
            message(i18n::tr("Round 1"));
        }
        return true;
    }
    if (c == 'w') {
        if (!tracker.order().empty() && confirm(i18n::tr("clear the list"))) {
            tracker.clear();
            tools().combatant_selected = 0;
            save();
            refresh();
            message(i18n::tr("List cleared"));
        }
        return true;
    }
    return false;
}

view::KeyHints TimersScreen::hints() const {
    if (prompt_ && prompt_->is_open()) {
        return {{"ENT", i18n::tr("OK")}, {"ESC", i18n::tr("Cancel")}};
    }
    switch (mode_) {
        case Mode::Picker:
            return {{"F/X", i18n::tr("Choose")}, {"ENT", i18n::tr("Pick")}, {"ESC", i18n::tr("Cancel")}};
        case Mode::Edit:
            return {{"F/X", i18n::tr("Choose")}, {"ENT", i18n::tr("Change")}, {"ESC", i18n::tr("Done")}};
        case Mode::Help:
            return {{"F/X", i18n::tr("Scroll")}, {"ESC", i18n::tr("Back")}};
        case Mode::Main:
            break;
    }
    switch (tab()) {
        case Tab::Timers:
            return {{"ENT", i18n::tr("Start/Stop")}, {"Z/C", i18n::tr("-/+ 1 min")}, {"N", i18n::tr("New")}, {"H", i18n::tr("Help")}};
        case Tab::Counters:
            return {{"Z/C", "-/+"}, {"ENT", i18n::tr("Type")}, {"N", i18n::tr("New")}, {"H", i18n::tr("Help")}};
        case Tab::Rounds:
            break;
    }
    return {{"ENT", i18n::tr("Next turn")}, {"Z", i18n::tr("Back")}, {"N", i18n::tr("Add")}, {"H", i18n::tr("Help")}};
}

view::KeyHints TimersScreen::help() const {
    if (prompt_ && prompt_->is_open()) {
        return {{"ENTER", i18n::tr("OK")}, {"ESC", i18n::tr("Cancel")}, {"Fn+Z / Fn+C", i18n::tr("Move the cursor")}};
    }
    switch (mode_) {
        case Mode::Picker:
            return {{"F / X", i18n::tr("Choose; each sound plays")}, {"ENTER", i18n::tr("Pick it")}, {"ESC", i18n::tr("Cancel")}};
        case Mode::Edit:
            return {{"F / X", i18n::tr("Choose a field")}, {"ENTER", i18n::tr("Change it")}, {"ESC", i18n::tr("Done")}};
        case Mode::Help:
            return {{"F / X", i18n::tr("Scroll")}, {"Fn+L / Fn+M", i18n::tr("Page up / down")}, {i18n::tr("ESC or H"), i18n::tr("Back")}};
        case Mode::Main:
            break;
    }
    view::KeyHints rows;
    switch (tab()) {
        case Tab::Timers:
            rows = {
                {"", i18n::tr("Timers")},
                {"ENTER or SPACE", i18n::tr("Start / pause; reset if done")},
                {"Z / C  or  - / =", i18n::tr("One minute less / more")},
                {"R", i18n::tr("Reset the timer")},
                {"S", i18n::tr("Default alarm sound")},
                {"M", i18n::tr("Alarm sound on / off")},
            };
            break;
        case Tab::Counters:
            rows = {
                {"", i18n::tr("Counters")},
                {"Z / C  or  - / =", i18n::tr("Down / up by the step")},
                {"ENTER or SPACE", i18n::tr("Type 7, +3, -5 or -2d6")},
                {"R", i18n::tr("Back to the start value")},
            };
            break;
        case Tab::Rounds:
            rows = {
                {"", i18n::tr("Rounds")},
                {"ENTER SPACE C", i18n::tr("Next turn")},
                {"Z or B", i18n::tr("Back one turn")},
                {"I", i18n::tr("Set initiative")},
                {"R twice", i18n::tr("Back to round 1")},
                {"W twice", i18n::tr("Clear the list")},
            };
            break;
    }
    const view::KeyHints common = {
        {"", i18n::tr("Every tab")},
        {"1 2 3 or TAB", i18n::tr("Timers, counters, rounds")},
        {"F / X", i18n::tr("Choose a row")},
        {"Fn+K / Fn+N", i18n::tr("First / last row")},
        {"N", tab() == Tab::Rounds ? i18n::tr("Add a combatant") : i18n::tr("New, from a template")},
        {"E", i18n::tr("Edit the selected row")},
        {"D", i18n::tr("Duplicate it")},
        {i18n::tr("BKSP twice"), i18n::tr("Delete it")},
        {i18n::tr("H or ?"), i18n::tr("Full guide for the tab")},
    };
    rows.insert(rows.end(), common.begin(), common.end());
    return rows;
}

// ---------------------------------------------------------------------------
// Display

void TimersScreen::refresh() {
    if (!main_) {
        return;
    }
    refresh_tabs();
    refresh_rows();
    refresh_panel();
    apply_theme();
}

void TimersScreen::refresh_tabs() {
    auto& t = tools();
    std::string status;
    const auto running = t.running_count();
    if (running > 0) {
        status = std::to_string(running) + i18n::tr(" running");
    }
    if (t.muted) {
        status += status.empty() ? i18n::tr("mute") : i18n::tr(" mute");
    }
    set_text(status_, status);
}

void TimersScreen::refresh_rows() {
    auto& t = tools();
    const auto count = item_count();
    auto& sel = selected();
    if (count > 0 && sel >= count) {
        sel = count - 1;
    }
    // Keep the selection visible.
    if (sel < first_row_) {
        first_row_ = sel;
    } else if (sel >= first_row_ + kVisibleRows) {
        first_row_ = sel + 1 - kVisibleRows;
    }
    if (first_row_ + kVisibleRows > count) {
        first_row_ = count > kVisibleRows ? count - kVisibleRows : 0;
    }

    const Millis now = model::table::wall_clock_now();
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const std::size_t index = first_row_ + i;
        auto& row = rows_[i];
        if (index >= count) {
            show(row.obj, false);
            continue;
        }
        show(row.obj, true);
        std::string name;
        std::string value;
        switch (tab()) {
            case Tab::Timers: {
                const auto& timer = t.timers()[index];
                name = timer.name;
                value = timer.finished(now) ? i18n::tr("UP") : model::table::format_duration(timer.shown(now));
                break;
            }
            case Tab::Counters: {
                const auto& c = t.counters()[index];
                name = c.name;
                value = std::to_string(c.value);
                if (c.max) {
                    value += "/" + std::to_string(*c.max);
                }
                break;
            }
            case Tab::Rounds: {
                const auto& c = t.tracker().order()[index];
                name = c.name;
                value = std::to_string(c.initiative);
                break;
            }
        }
        set_text(row.name, name);
        set_text(row.value, value);
    }

    show(empty_, count == 0);
    switch (tab()) {
        case Tab::Timers:
            set_text(empty_, i18n::tr("No timers yet.\nPress N to add a countdown or a stopwatch."));
            break;
        case Tab::Counters:
            set_text(empty_, i18n::tr("No counters yet.\nPress N for hit points, torches, ammo..."));
            break;
        case Tab::Rounds:
            set_text(empty_, i18n::tr("Nobody in the order yet.\nPress N to add a combatant."));
            break;
    }
}

void TimersScreen::refresh_panel() {
    auto& t = tools();
    const auto index = selected();
    const Millis now = model::table::wall_clock_now();
    std::string caption;
    std::string big;
    std::string line1;
    std::string line2;
    int bar = -1;  // -1 hides it
    big_alert_ = false;

    switch (tab()) {
        case Tab::Timers: {
            if (index >= t.timers().size()) {
                caption = i18n::tr("TIMERS");
                big = "-";
                line1 = i18n::tr("N adds one");
                break;
            }
            const auto& timer = t.timers()[index];
            caption = timer.name;
            big = model::table::format_duration(timer.shown(now));
            if (timer.finished(now)) {
                line1 = i18n::tr("TIME'S UP");
                line2 = i18n::tr("ENTER resets");
                big_alert_ = true;
            } else if (timer.is_countdown()) {
                line1 = timer.running() ? i18n::tr("RUNNING") : (timer.elapsed(now) > 0 ? i18n::tr("PAUSED") : i18n::tr("READY"));
                bar = static_cast<int>((1.0 - timer.progress(now)) * 1000.0);
            } else {
                line1 = timer.running() ? i18n::tr("COUNTING UP") : (timer.elapsed(now) > 0 ? i18n::tr("PAUSED") : i18n::tr("STOPWATCH"));
                line2 = timer.running() || timer.elapsed(now) > 0 ? "" : i18n::tr("ENTER starts it");
            }
            break;
        }
        case Tab::Counters: {
            if (index >= t.counters().size()) {
                caption = i18n::tr("COUNTERS");
                big = "-";
                line1 = i18n::tr("N adds one");
                break;
            }
            const auto& c = t.counters()[index];
            caption = c.name;
            big = std::to_string(c.value);
            line1 = counter_range(c);
            if (c.step != 1) {
                line1 += i18n::tr(", step ") + std::to_string(c.step);
            }
            if (const auto fraction = c.fraction()) {
                bar = static_cast<int>(*fraction * 1000.0);
            } else {
                line2 = i18n::tr("start ") + std::to_string(c.start);
            }
            break;
        }
        case Tab::Rounds: {
            const auto& tracker = t.tracker();
            caption = i18n::tr("ROUND");
            big = std::to_string(tracker.round());
            if (const auto* current = tracker.current()) {
                line1 = i18n::tr("Now: ") + current->name;
                if (const auto* next = tracker.next_up()) {
                    line2 = i18n::tr("Next: ") + next->name;
                }
            } else {
                line1 = i18n::tr("ENTER: next round");
            }
            break;
        }
    }

    set_text(caption_, caption);
    set_text(big_, big);
    set_text(line1_, line1);
    set_text(line2_, line2);
    show(bar_, bar >= 0);
    show(line2_, bar < 0);
    if (bar >= 0) {
        lv_bar_set_value(bar_, std::clamp(bar, 0, 1000), LV_ANIM_OFF);
    }
}

void TimersScreen::tick() {
    if (mode_ != Mode::Main || !main_) {
        return;
    }
    refresh_tabs();
    if (tab() == Tab::Timers) {
        refresh_rows();
        refresh_panel();
        apply_theme();
    }
}

void TimersScreen::apply_theme() {
    const auto colors = view::palette(view_model().is_dark_mode());
    const auto current_tab = static_cast<std::size_t>(tab());
    for (std::size_t i = 0; i < tab_labels_.size(); ++i) {
        const bool active = i == current_tab;
        lv_obj_set_style_bg_opa(tab_labels_[i], active ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_color(tab_labels_[i], colors.primary, 0);
        lv_obj_set_style_text_color(tab_labels_[i], active ? colors.background : colors.text_disabled, 0);
    }
    lv_obj_set_style_text_color(status_, colors.warning, 0);
    lv_obj_set_style_text_color(empty_, colors.text_disabled, 0);
    lv_obj_set_style_text_color(header_, colors.text, 0);

    auto& t = tools();
    const Millis now = model::table::wall_clock_now();
    const auto sel = selected();
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const std::size_t index = first_row_ + i;
        auto& row = rows_[i];
        const bool is_selected = index == sel;
        lv_color_t value_color = colors.text;
        bool marked = false;
        if (tab() == Tab::Timers && index < t.timers().size()) {
            const auto& timer = t.timers()[index];
            value_color = timer.finished(now) ? colors.error
                          : timer.running()  ? colors.primary
                                             : colors.text_disabled;
        } else if (tab() == Tab::Counters && index < t.counters().size()) {
            const auto fraction = t.counters()[index].fraction();
            value_color = fraction && *fraction <= 0.25 ? colors.error : colors.text;
        } else if (tab() == Tab::Rounds) {
            marked = index == t.tracker().turn() && index < t.tracker().order().size();
            value_color = marked ? colors.primary : colors.text_disabled;
        }
        lv_obj_set_style_bg_opa(row.obj, is_selected ? LV_OPA_20 : LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_color(row.obj, colors.primary, 0);
        lv_obj_set_style_border_width(row.obj, marked || is_selected ? 3 : 0, 0);
        lv_obj_set_style_border_color(row.obj, marked ? colors.primary : colors.text_disabled, 0);
        lv_obj_set_style_text_color(row.name, marked ? colors.primary : colors.text, 0);
        lv_obj_set_style_text_color(row.value, value_color, 0);
    }

    lv_obj_set_style_bg_color(panel_, colors.button, 0);
    lv_obj_set_style_border_color(panel_, big_alert_ ? colors.error : colors.border, 0);
    lv_obj_set_style_border_width(panel_, big_alert_ ? 2 : 1, 0);
    lv_obj_set_style_text_color(caption_, colors.text_disabled, 0);
    lv_obj_set_style_text_color(line2_, colors.text_disabled, 0);

    lv_color_t big_color = colors.text;
    lv_color_t line1_color = colors.text_disabled;
    if (big_alert_) {
        big_color = colors.error;
        line1_color = colors.error;
        // Blink while the alarm is unanswered.
        lv_obj_set_style_opa(big_, (lv_tick_get() / 500) % 2 ? LV_OPA_40 : LV_OPA_COVER, 0);
    } else {
        lv_obj_set_style_opa(big_, LV_OPA_COVER, 0);
        if (tab() == Tab::Timers && sel < t.timers().size() && t.timers()[sel].running()) {
            line1_color = colors.primary;
        } else if (tab() == Tab::Counters && sel < t.counters().size()) {
            const auto fraction = t.counters()[sel].fraction();
            if (fraction && *fraction <= 0.25) {
                big_color = colors.error;
            }
        } else if (tab() == Tab::Rounds && t.tracker().current()) {
            line1_color = colors.primary;
        }
    }
    lv_obj_set_style_text_color(big_, big_color, 0);
    lv_obj_set_style_text_color(line1_, line1_color, 0);

    lv_obj_set_style_bg_color(bar_, colors.border, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(bar_, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(bar_, 3, LV_PART_MAIN);
    lv_obj_set_style_radius(bar_, 3, LV_PART_INDICATOR);
    lv_color_t bar_color = colors.primary;
    if (tab() == Tab::Counters && sel < t.counters().size()) {
        const auto fraction = t.counters()[sel].fraction();
        bar_color = fraction && *fraction <= 0.25 ? colors.error : colors.success;
    } else if (tab() == Tab::Timers && sel < t.timers().size()) {
        bar_color = t.timers()[sel].progress(now) >= 0.9 ? colors.warning : colors.primary;
    }
    lv_obj_set_style_bg_color(bar_, bar_color, LV_PART_INDICATOR);
}

void TimersScreen::pop_value() {
    lv_anim_delete(big_, nullptr);
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, big_);
    lv_anim_set_exec_cb(&anim, anim_scale_cb);
    lv_anim_set_values(&anim, 330, LV_SCALE_NONE);
    lv_anim_set_duration(&anim, 220);
    lv_anim_set_path_cb(&anim, lv_anim_path_overshoot);
    lv_anim_start(&anim);
}

void TimersScreen::message(const std::string& text, ToastTone tone) {
    if (toast_) {
        toast_->show(text, tone, 1800);
    }
}

void TimersScreen::save() {
    if (auto result = services().store.save(model::table::kStoreName, tools().to_json()); !result) {
        LOG_WARN("timers: save failed: {}", result.error);
    }
}

// ---------------------------------------------------------------------------
// Callbacks

void TimersScreen::tick_cb(lv_timer_t* timer) {
    auto* screen = static_cast<TimersScreen*>(lv_timer_get_user_data(timer));
    if (screen) {
        screen->tick();
    }
}

void TimersScreen::defer_timer_cb(lv_timer_t* timer) {
    auto* screen = static_cast<TimersScreen*>(lv_timer_get_user_data(timer));
    if (!screen) {
        return;
    }
    screen->defer_timer_ = nullptr;
    auto action = std::move(screen->deferred_);
    screen->deferred_ = nullptr;
    if (action) {
        action();
    }
}

void TimersScreen::theme_cb(lv_observer_t* observer, lv_subject_t*) {
    auto* screen = static_cast<TimersScreen*>(lv_observer_get_user_data(observer));
    if (screen) {
        screen->apply_theme();
    }
}

} // namespace screen
