/*
 * SPDX-License-Identifier: MIT
 */

#include "npc_screen.h"

#include "asset_manager.h"
#include "bindings.h"
#include "campaign.h"
#include "logger.h"
#include "table_tools.h"
#include "theme.h"
#include "ui_const.h"
#include "i18n.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace screen {
namespace {

using model::npc::Field;
using model::npc::Npc;
using view::widgets::ToastTone;

constexpr int32_t kPad = 4;
constexpr int32_t kContentHeight = 110;
constexpr int32_t kListY = 22;
constexpr int32_t kRowHeight = 14;
constexpr int32_t kLabelWidth = 70;
constexpr uint32_t kAnimTickMs = 30;
constexpr uint32_t kShuffleMs = 300;
constexpr uint32_t kRowDelayMs = 45;
constexpr uint32_t kFadeMs = 170;
constexpr std::size_t kNameBatch = 10;

// Remember the sheet position while the app runs.
std::size_t g_selected = 0;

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

// Cuts text to one line that fits the label's width, ending in "...". Used
// instead of LV_LABEL_LONG_DOT on labels that change while they animate.
std::string fit_line(lv_obj_t* label, const std::string& text) {
    const lv_font_t* font = lv_obj_get_style_text_font(label, LV_PART_MAIN);
    const int32_t width = lv_obj_get_style_width(label, LV_PART_MAIN);
    if (!font || width <= 0 || LV_COORD_IS_PCT(width)) {
        return text;
    }
    auto measure = [font](const std::string& line) {
        lv_point_t size{};
        lv_text_get_size(&size, line.c_str(), font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        return size.x;
    };
    if (text.find('\n') == std::string::npos && measure(text) <= width) {
        return text;
    }
    std::size_t low = 0;
    std::size_t high = std::min(text.size(), text.find('\n'));
    while (low < high) {
        const std::size_t mid = (low + high + 1) / 2;
        if (measure(text.substr(0, mid) + "...") <= width) {
            low = mid;
        } else {
            high = mid - 1;
        }
    }
    while (low > 0 && (static_cast<unsigned char>(text[low]) & 0xC0U) == 0x80U) {
        --low;
    }
    std::string cut = text.substr(0, low);
    while (!cut.empty() && (cut.back() == ' ' || cut.back() == ',' || cut.back() == ';' || cut.back() == '.')) {
        cut.pop_back();
    }
    return cut + "...";
}

void set_line(lv_obj_t* label, const std::string& text) {
    set_text(label, fit_line(label, text));
}

std::string first_name(const std::string& name) {
    const auto space = name.find(' ');
    return space == std::string::npos ? name : name.substr(0, space);
}

const char* kGuide =
    i18n::tr("Each press of N makes a new NPC from your options. Lock the fields you like "
    "and N keeps them while it rolls the rest. When you are happy, S saves the "
    "NPC to the campaign hub.\n"
    "\n"
    "THE SHEET\n"
    "F / X  -  choose a field\n"
    "N or SPACE  -  new NPC (locked fields stay)\n"
    "L  -  lock or unlock the field\n"
    "R  -  reroll just this field\n"
    "E  -  edit the field's text yourself (it gets locked)\n"
    "ENTER  -  read the whole field\n"
    "V  -  read the whole NPC\n"
    "S  -  save the NPC to the campaign hub as an NPC entry\n"
    "Z / C  -  earlier / later NPCs (the last 40 are kept)\n"
    "O  -  options     G  -  name generator\n"
    "U  -  reload content after changing your files\n"
    "ESC  -  back one step\n"
    "\n"
    "PEOPLE, GENDER, AGE, ROLE, ATTITUDE\n"
    "These fields show what was picked for an option. R on People picks another "
    "people and rerolls the unlocked fields that depend on it, such as the name "
    "and the looks. R on Role picks a new role group if Role is on Any in the "
    "options. Locking one of them keeps it, even if the options change.\n"
    "\n"
    "OPTIONS (O)\n"
    "Any picks at random each time. Z / C change the selected option, ENTER "
    "lists every choice, BKSP sets it back to Any, N makes a new NPC with them.\n"
    "People: humans, elves, dwarves, halflings, gnomes, orcs, goblins, beastfolk, "
    "scalekin, mixed heritage. Names on Any follow the people (dwarves get "
    "dwarvish names).\n"
    "Gender only changes the given name. Tone colours the wants, secrets and "
    "hooks: everyday, grim, light-hearted or strange. Detail: Quick shows the "
    "basics, Standard adds voice and secret, Full adds a hook, what they carry "
    "and their ties.\n"
    "\n"
    "NAME GENERATOR (G)\n"
    "Lists ten names in a style. Z / C or ENTER change the style and gender rows, "
    "N makes more names, ENTER on a name uses it for the NPC on the sheet.\n"
    "\n"
    "SAVING\n"
    "S adds an NPC entry to the current campaign in the campaign hub (4): name, "
    "role, attitude, looks, voice, wants and secret go in the matching fields, "
    "the rest in the notes, and the people and role group become tags. Saving "
    "the same NPC again asks first, so you do not get copies by accident.\n"
    "\n"
    "YOUR OWN CONTENT\n"
    "Put .json files in the content folder shown below. Add a people or role "
    "group by copying npc/options/people.json or role.json with the same id, then "
    "add tables such as npc.looks.people.<id> or npc.role.<id>. Table ids can hold "
    "$people, $role, $age, $gender, $disposition, $style and $tone; when a table "
    "for the pick is missing the .any table is used. Full details are in "
    "assets/data/README.md.");

} // namespace

NpcScreen::NpcScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets, services::Services& services)
    : BaseScreen(view_model, assets, services) {
    engine_.load(services.content);
    for (const auto& issue : engine_.issues()) {
        LOG_WARN("npc: {}", issue.to_string());
    }
    load_state();
    init();
}

NpcScreen::~NpcScreen() {
    stop_animation();
}

// ---------------------------------------------------------------------------
// Building

void NpcScreen::build_content(lv_obj_t* content) {
    const auto* bold14 = or_default(assets().load_standard_font(14), &lv_font_montserrat_14);
    const auto* bold11 = or_default(assets().load_standard_font(11), &lv_font_montserrat_10);

    header_ = lv_label_create(content);
    lv_obj_set_width(header_, 210);
    lv_label_set_long_mode(header_, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(header_, bold14, 0);
    lv_obj_set_height(header_, lv_font_get_line_height(bold14));
    lv_obj_set_pos(header_, kPad + 4, 3);

    header_badge_ = lv_label_create(content);
    lv_obj_set_width(header_badge_, 96);
    lv_label_set_long_mode(header_badge_, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(header_badge_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_font(header_badge_, bold11, 0);
    lv_obj_set_height(header_badge_, lv_font_get_line_height(bold11));
    lv_obj_set_pos(header_badge_, view::kScreenWidth - 96 - kPad - 4, 5);

    build_sheet(content);
    build_field(content);

    list_ = std::make_unique<view::widgets::ListView>(content, view_model(), assets());
    list_->build();
    lv_obj_set_size(list_->root(), LV_PCT(100), kContentHeight - kListY);
    lv_obj_set_pos(list_->root(), 0, kListY);
    list_->set_on_activate([this](std::size_t index) {
        if (mode_ == Mode::Options) {
            const auto& options = engine_.generator().options;
            if (index < options.size()) {
                options_selected_ = index;
                show_choices(ChoiceTarget::Option, options[index].key);
            }
        } else if (mode_ == Mode::Choices) {
            const auto* option = engine_.generator().option(choice_option_);
            if (!option) return;
            std::string id;
            if (option->any) {
                id = index == 0 ? model::npc::kAny : (index - 1 < option->choices.size() ? option->choices[index - 1].id : "");
            } else if (index < option->choices.size()) {
                id = option->choices[index].id;
            }
            if (id.empty()) return;
            if (choice_target_ == ChoiceTarget::Option) {
                if (setting(option->key) != id) {
                    state_.settings[option->key] = id;
                    options_changed_ = true;
                    save_state();
                }
                show_options(options_selected_);
            } else {
                (choice_target_ == ChoiceTarget::NameStyle ? state_.name_style : state_.name_gender) = id;
                save_state();
                show_names(true);
            }
        } else if (mode_ == Mode::Names) {
            if (index == 0) {
                show_choices(ChoiceTarget::NameStyle, "style");
            } else if (index == 1) {
                show_choices(ChoiceTarget::NameGender, "gender");
            } else if (index - 2 < names_.size()) {
                use_name(names_[index - 2]);
            }
        }
    });

    guide_ = std::make_unique<view::widgets::DetailView>(content, view_model(), assets());
    guide_->build();
    show(guide_->root(), false);

    auto* screen_root = lv_obj_get_screen(content);
    toast_ = std::make_unique<view::widgets::Toast>(screen_root, view_model(), assets());
    toast_->build();
    prompt_ = std::make_unique<view::widgets::TextPrompt>(screen_root, view_model(), assets());
    prompt_->build();

    reactive::observe_obj(header_, view_model().dark_mode_subject(), theme_cb, this);

    if (engine_.ready() && state_.history.empty()) {
        state_.history.add(engine_.generate(state_.settings, services().random));
        state_.history.at(0).time = model::table::wall_clock_now();
        save_state();
    }
    selected_ = g_selected;
    show_sheet();
}

void NpcScreen::build_sheet(lv_obj_t* parent) {
    const auto* label_font = or_default(assets().load_standard_font(11), &lv_font_montserrat_10);
    const auto* value_font = or_default(assets().load_standard_font(12, app::StandardFontWeight::Regular),
                                        &lv_font_montserrat_12);
    const auto* icon_font = or_default(assets().load_font("Phosphor-Fill.ttf", 11), &lv_font_montserrat_10);

    sheet_ = lv_obj_create(parent);
    lv_obj_remove_style_all(sheet_);
    lv_obj_set_pos(sheet_, 0, kListY + 1);
    lv_obj_set_size(sheet_, view::kScreenWidth, kRowHeight * static_cast<int32_t>(kSheetRows) + 2);
    lv_obj_clear_flag(sheet_, LV_OBJ_FLAG_SCROLLABLE);

    for (std::size_t i = 0; i < kSheetRows; ++i) {
        auto& row = rows_[i];
        row.obj = lv_obj_create(sheet_);
        lv_obj_remove_style_all(row.obj);
        lv_obj_set_pos(row.obj, kPad, static_cast<int32_t>(i) * kRowHeight);
        lv_obj_set_size(row.obj, view::kScreenWidth - 2 * kPad - 6, kRowHeight);
        lv_obj_clear_flag(row.obj, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_radius(row.obj, 3, 0);

        row.lock = lv_label_create(row.obj);
        lv_obj_set_style_text_font(row.lock, icon_font, 0);
        lv_obj_set_pos(row.lock, 5, 1);
        lv_label_set_text(row.lock, "");

        row.label = lv_label_create(row.obj);
        lv_obj_set_width(row.label, kLabelWidth);
        lv_label_set_long_mode(row.label, LV_LABEL_LONG_CLIP);
        lv_obj_set_style_text_font(row.label, label_font, 0);
        lv_obj_set_pos(row.label, 20, 0);

        row.value = lv_label_create(row.obj);
        lv_obj_set_width(row.value, view::kScreenWidth - 2 * kPad - 6 - 20 - kLabelWidth - 4);
        lv_obj_set_height(row.value, lv_font_get_line_height(value_font));
        lv_label_set_long_mode(row.value, LV_LABEL_LONG_CLIP);
        lv_obj_set_style_text_font(row.value, value_font, 0);
        lv_obj_set_pos(row.value, 20 + kLabelWidth + 2, -1);
    }

    // A thin bar on the right shows where the visible rows are.
    scroll_hint_ = lv_obj_create(sheet_);
    lv_obj_remove_style_all(scroll_hint_);
    lv_obj_set_style_radius(scroll_hint_, 2, 0);
    lv_obj_set_style_bg_opa(scroll_hint_, LV_OPA_60, 0);
    lv_obj_set_width(scroll_hint_, 3);
}

void NpcScreen::build_field(lv_obj_t* parent) {
    const auto* bold12 = or_default(assets().load_standard_font(12), &lv_font_montserrat_12);
    const auto* bold11 = or_default(assets().load_standard_font(11), &lv_font_montserrat_10);
    const auto* body = or_default(assets().load_standard_font(14, app::StandardFontWeight::Regular),
                                  &lv_font_montserrat_14);
    const auto* small = or_default(assets().load_standard_font(10, app::StandardFontWeight::Regular),
                                   &lv_font_montserrat_10);

    field_ = lv_obj_create(parent);
    lv_obj_remove_style_all(field_);
    lv_obj_set_size(field_, LV_PCT(100), kContentHeight);
    lv_obj_clear_flag(field_, LV_OBJ_FLAG_SCROLLABLE);

    field_title_ = lv_label_create(field_);
    lv_obj_set_width(field_title_, 220);
    lv_label_set_long_mode(field_title_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(field_title_, bold12, 0);
    lv_obj_set_pos(field_title_, kPad + 4, 4);

    field_badge_ = lv_label_create(field_);
    lv_obj_set_width(field_badge_, 86);
    lv_label_set_long_mode(field_badge_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(field_badge_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_font(field_badge_, bold11, 0);
    lv_obj_set_pos(field_badge_, view::kScreenWidth - 86 - kPad - 4, 5);

    field_scroll_ = lv_obj_create(field_);
    lv_obj_remove_style_all(field_scroll_);
    lv_obj_set_pos(field_scroll_, kPad, 21);
    lv_obj_set_size(field_scroll_, view::kScreenWidth - 2 * kPad, 74);
    lv_obj_set_style_radius(field_scroll_, 6, 0);
    lv_obj_set_style_bg_opa(field_scroll_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(field_scroll_, 1, 0);
    lv_obj_set_style_pad_hor(field_scroll_, 8, 0);
    lv_obj_set_style_pad_ver(field_scroll_, 5, 0);
    lv_obj_set_scroll_dir(field_scroll_, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(field_scroll_, LV_SCROLLBAR_MODE_AUTO);

    field_text_ = lv_label_create(field_scroll_);
    lv_obj_set_width(field_text_, LV_PCT(100));
    lv_label_set_long_mode(field_text_, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(field_text_, body, 0);
    lv_obj_set_style_text_line_space(field_text_, 2, 0);

    field_footer_ = lv_label_create(field_);
    lv_obj_set_width(field_footer_, view::kScreenWidth - 2 * kPad - 8);
    lv_label_set_long_mode(field_footer_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(field_footer_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_font(field_footer_, small, 0);
    lv_obj_set_pos(field_footer_, kPad + 4, 97);

    show(field_, false);
}

// ---------------------------------------------------------------------------
// Helpers

Npc* NpcScreen::current() {
    return viewing_ < state_.history.size() ? &state_.history.at(viewing_) : nullptr;
}

const Npc* NpcScreen::current() const {
    return viewing_ < state_.history.size() ? &state_.history.at(viewing_) : nullptr;
}

std::vector<const Field*> NpcScreen::fields() const {
    const auto* npc = current();
    return npc && engine_.ready() ? engine_.visible_fields(*npc) : std::vector<const Field*>{};
}

const Field* NpcScreen::selected_field() const {
    const auto list = fields();
    return selected_ < list.size() ? list[selected_] : nullptr;
}

std::string NpcScreen::setting(const std::string& key) const {
    const auto* option = engine_.ready() ? engine_.generator().option(key) : nullptr;
    const auto it = state_.settings.find(key);
    if (it != state_.settings.end() && option && (it->second == model::npc::kAny ? option->any
                                                                                   : option->find(it->second) != nullptr)) {
        return it->second;
    }
    return option ? option->default_id() : std::string(model::npc::kAny);
}

std::string NpcScreen::choice_name(const std::string& option_key, const std::string& id) const {
    if (id.empty() || id == model::npc::kAny) {
        return i18n::tr("Any");
    }
    const auto* option = engine_.ready() ? engine_.generator().option(option_key) : nullptr;
    const auto* choice = option ? option->find(id) : nullptr;
    return choice ? choice->name : id;
}

// ---------------------------------------------------------------------------
// Modes

void NpcScreen::set_mode(Mode mode) {
    mode_ = mode;
    if (mode != Mode::Sheet) {
        stop_animation();
    }
    const bool list_mode = mode == Mode::Options || mode == Mode::Choices || mode == Mode::Names;
    show(sheet_, mode == Mode::Sheet);
    show(list_->root(), list_mode);
    show(header_, mode == Mode::Sheet || list_mode);
    show(header_badge_, mode == Mode::Sheet || list_mode);
    show(field_, mode == Mode::Field);
    show(guide_->root(), mode == Mode::Help || mode == Mode::Read);
    if (list_mode) {
        lv_obj_set_width(header_, 210);
        lv_obj_set_width(header_badge_, 96);
        lv_obj_set_x(header_badge_, view::kScreenWidth - 96 - kPad - 4);
    }
    pending_confirm_.clear();
    apply_theme();
    refresh_hints();
}

void NpcScreen::show_sheet() {
    if (!engine_.ready()) {
        set_mode(Mode::Sheet);
        set_line(header_, i18n::tr("No NPC generator"));
        set_line(header_badge_, "");
        for (auto& row : rows_) show(row.obj, false);
        show(scroll_hint_, false);
        message(i18n::tr("NPC content is missing. H shows the problems"), ToastTone::Error);
        return;
    }
    set_mode(Mode::Sheet);
    refresh_sheet();
}

void NpcScreen::refresh_header() {
    const auto* npc = current();
    if (!npc) {
        set_line(header_, i18n::tr("No NPC yet"));
        set_line(header_badge_, i18n::tr("N makes one"));
        return;
    }
    const auto name = engine_.name(*npc);
    std::string badge = engine_.summary(*npc);
    if (!npc->saved_id.empty()) {
        badge = i18n::tr("Saved  ") + badge;
    }
    // The name gets the room it needs (up to 200 px), the badge the rest.
    const int32_t total = view::kScreenWidth - 2 * kPad - 8;
    lv_point_t size{};
    lv_text_get_size(&size, name.c_str(), lv_obj_get_style_text_font(header_, LV_PART_MAIN), 0, 0, LV_COORD_MAX,
                     LV_TEXT_FLAG_NONE);
    const int32_t name_width = std::min<int32_t>(200, size.x + 2);
    lv_obj_set_width(header_, name_width);
    const int32_t badge_width = std::max<int32_t>(40, total - name_width - 10);
    lv_obj_set_width(header_badge_, badge_width);
    lv_obj_set_x(header_badge_, view::kScreenWidth - badge_width - kPad - 4);
    if (!anim_timer_ || !anim_whole_) {
        set_line(header_, name);
    }
    set_line(header_badge_, badge);
}

void NpcScreen::refresh_sheet() {
    refresh_header();
    const auto list = fields();
    if (list.empty()) {
        for (auto& row : rows_) show(row.obj, false);
        show(scroll_hint_, false);
        return;
    }
    selected_ = std::min(selected_, list.size() - 1);
    g_selected = selected_;
    if (selected_ < first_row_) {
        first_row_ = selected_;
    } else if (selected_ >= first_row_ + kSheetRows) {
        first_row_ = selected_ + 1 - kSheetRows;
    }
    first_row_ = std::min(first_row_, list.size() > kSheetRows ? list.size() - kSheetRows : 0);

    const auto* npc = current();
    const auto colors = view::palette(view_model().is_dark_mode());
    for (std::size_t i = 0; i < kSheetRows; ++i) {
        auto& row = rows_[i];
        const auto index = first_row_ + i;
        if (index >= list.size()) {
            show(row.obj, false);
            continue;
        }
        show(row.obj, true);
        const auto* field = list[index];
        const bool locked = npc && npc->is_locked(field->key);
        const bool selected = index == selected_;
        set_text(row.lock, locked ? view::ICON_LOCK : "");
        set_text(row.label, field->label);
        set_line(row.value, npc ? engine_.display(*npc, *field) : "");
        lv_obj_set_style_bg_color(row.obj, colors.primary, 0);
        lv_obj_set_style_bg_opa(row.obj, selected ? LV_OPA_20 : LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_side(row.obj, LV_BORDER_SIDE_LEFT, 0);
        lv_obj_set_style_border_color(row.obj, colors.primary, 0);
        lv_obj_set_style_border_width(row.obj, selected ? 3 : 0, 0);
        lv_obj_set_style_text_color(row.lock, colors.warning, 0);
        lv_obj_set_style_text_color(row.label, selected ? colors.primary : colors.text_disabled, 0);
        lv_obj_set_style_text_color(row.value, colors.text, 0);
    }
    if (list.size() > kSheetRows) {
        const int32_t track = kRowHeight * static_cast<int32_t>(kSheetRows);
        const int32_t bar = std::max<int32_t>(8, track * static_cast<int32_t>(kSheetRows) / static_cast<int32_t>(list.size()));
        const int32_t y = (track - bar) * static_cast<int32_t>(first_row_) /
                          static_cast<int32_t>(list.size() - kSheetRows);
        lv_obj_set_height(scroll_hint_, bar);
        lv_obj_set_pos(scroll_hint_, view::kScreenWidth - kPad - 3, y);
        lv_obj_set_style_bg_color(scroll_hint_, colors.text_disabled, 0);
        show(scroll_hint_, true);
    } else {
        show(scroll_hint_, false);
    }
}

void NpcScreen::move_sheet(int delta) {
    const auto count = fields().size();
    if (count == 0) return;
    const auto next = static_cast<int>(selected_) + delta;
    selected_ = static_cast<std::size_t>(std::clamp(next, 0, static_cast<int>(count) - 1));
    refresh_sheet();
}

void NpcScreen::show_field(std::size_t index) {
    const auto list = fields();
    const auto* npc = current();
    if (!npc || index >= list.size()) {
        return;
    }
    selected_ = index;
    g_selected = index;
    const auto* field = list[index];
    set_text(field_title_, field->label + "  -  " + engine_.name(*npc));
    set_text(field_badge_, npc->is_locked(field->key) ? i18n::tr("Locked") : "");
    set_text(field_text_, engine_.display(*npc, *field));
    lv_obj_scroll_to_y(field_scroll_, 0, LV_ANIM_OFF);
    set_text(field_footer_, std::to_string(index + 1) + i18n::tr(" of ") + std::to_string(list.size()) +
                                i18n::tr("   Z / C other fields"));
    if (mode_ != Mode::Field) {
        set_mode(Mode::Field);
    }
}

void NpcScreen::show_read() {
    const auto* npc = current();
    if (!npc) return;
    guide_->set_title(engine_.name(*npc));
    std::string text = engine_.to_text(*npc);
    if (!npc->saved_id.empty()) {
        text += i18n::tr("\n\nSaved to ") + (npc->saved_campaign.empty() ? std::string(i18n::tr("the campaign")) : npc->saved_campaign) + ".";
    }
    guide_->set_body(text);
    set_mode(Mode::Read);
}

void NpcScreen::show_options(std::size_t select) {
    if (!engine_.ready()) return;
    std::vector<view::widgets::ListItem> items;
    for (const auto& option : engine_.generator().options) {
        view::widgets::ListItem item;
        const auto id = setting(option.key);
        item.title = option.label + ":  " + choice_name(option.key, id);
        if (id == model::npc::kAny) {
            item.subtitle = i18n::tr("Picked at random");
        } else if (const auto* choice = option.find(id)) {
            item.subtitle = choice->description;
        }
        item.badge = std::to_string(option.choices.size());
        item.dimmed = id == model::npc::kAny;
        items.push_back(std::move(item));
    }
    list_->set_empty_text(i18n::tr("No options."));
    list_->set_items(std::move(items));
    list_->set_selected(std::min(select, engine_.generator().options.size() - 1));
    set_mode(Mode::Options);
    set_line(header_, i18n::tr("Options"));
    set_line(header_badge_, i18n::tr("N new NPC"));
}

void NpcScreen::show_choices(ChoiceTarget target, const std::string& option_key) {
    const auto* option = engine_.ready() ? engine_.generator().option(option_key) : nullptr;
    if (!option) return;
    choice_target_ = target;
    choice_option_ = option_key;
    std::string current_id;
    if (target == ChoiceTarget::Option) {
        current_id = setting(option_key);
    } else if (target == ChoiceTarget::NameStyle) {
        current_id = state_.name_style.empty() ? model::npc::kAny : state_.name_style;
    } else {
        current_id = state_.name_gender.empty() ? model::npc::kAny : state_.name_gender;
    }
    std::vector<view::widgets::ListItem> items;
    std::size_t select = 0;
    if (option->any) {
        view::widgets::ListItem item;
        item.title = i18n::tr("Any");
        item.subtitle = i18n::tr("Picked at random");
        item.badge = current_id == model::npc::kAny ? i18n::tr("now") : "";
        items.push_back(std::move(item));
    }
    for (const auto& choice : option->choices) {
        if (choice.id == current_id) select = items.size();
        view::widgets::ListItem item;
        item.title = choice.name;
        item.subtitle = choice.description;
        item.badge = choice.id == current_id ? i18n::tr("now") : "";
        items.push_back(std::move(item));
    }
    list_->set_items(std::move(items));
    list_->set_selected(select);
    set_mode(Mode::Choices);
    set_line(header_, option->label);
    set_line(header_badge_, i18n::tr("ENTER picks"));
}

void NpcScreen::show_names(bool new_batch) {
    if (!engine_.ready()) return;
    const auto style = state_.name_style.empty() ? std::string(model::npc::kAny) : state_.name_style;
    const auto gender = state_.name_gender.empty() ? std::string(model::npc::kAny) : state_.name_gender;
    if (new_batch || names_.empty()) {
        names_ = engine_.names(style, gender, kNameBatch, services().random);
    }
    std::vector<view::widgets::ListItem> items;
    {
        view::widgets::ListItem item;
        item.icon = view::ICON_BOOK;
        item.title = i18n::tr("Style:  ") + choice_name("style", style);
        items.push_back(std::move(item));
    }
    {
        view::widgets::ListItem item;
        item.icon = view::ICON_USER_CIRCLE;
        item.title = i18n::tr("Gender:  ") + choice_name("gender", gender);
        items.push_back(std::move(item));
    }
    for (const auto& name : names_) {
        view::widgets::ListItem item;
        item.title = name;
        items.push_back(std::move(item));
    }
    const auto keep = mode_ == Mode::Names ? list_->selected() : 2;
    list_->set_empty_text(i18n::tr("No names."));
    list_->set_items(std::move(items));
    list_->set_selected(0);
    list_->set_selected(std::min<std::size_t>(keep, names_.size() + 1));
    set_mode(Mode::Names);
    set_line(header_, i18n::tr("Name generator"));
    set_line(header_badge_, i18n::tr("N more names"));
}

void NpcScreen::show_help() {
    if (mode_ != Mode::Help) {
        before_help_ = mode_;
    }
    guide_->set_title(i18n::tr("NPC generator"));
    std::string text = kGuide;
    text += i18n::tr("\n\nCONTENT FOLDER\n") + (services().store.root() / "content").string();
    std::vector<services::ContentIssue> problems = services().content.issues();
    problems.insert(problems.end(), engine_.issues().begin(), engine_.issues().end());
    problems.insert(problems.end(), engine_.tables().issues().begin(), engine_.tables().issues().end());
    if (!problems.empty()) {
        text += i18n::tr("\n\nPROBLEMS IN CONTENT FILES\n");
        for (const auto& issue : problems) {
            text += "- " + issue.to_string() + "\n";
        }
    }
    guide_->set_body(text);
    set_mode(Mode::Help);
}

void NpcScreen::back_from_help() {
    switch (before_help_) {
        case Mode::Field:
            show_field(selected_);
            break;
        case Mode::Read:
            show_read();
            break;
        case Mode::Options:
            show_options(options_selected_);
            break;
        case Mode::Choices:
            show_choices(choice_target_, choice_option_);
            break;
        case Mode::Names:
            show_names(false);
            break;
        default:
            show_sheet();
            break;
    }
}

// ---------------------------------------------------------------------------
// Actions

void NpcScreen::new_npc() {
    if (!engine_.ready()) {
        message(i18n::tr("NPC content is missing. H shows the problems"), ToastTone::Error);
        return;
    }
    const auto* keep = current();
    auto npc = engine_.generate(state_.settings, services().random, keep);
    // A locked field wins over the options; say so when they disagree.
    std::string note;
    for (const auto& field : engine_.generator().fields) {
        if (field.option.empty() || !npc.is_locked(field.key)) continue;
        const auto wanted = setting(field.option);
        const auto it = npc.picks.find(field.option);
        if (wanted != model::npc::kAny && it != npc.picks.end() && it->second != wanted) {
            note = field.label + i18n::tr(" is locked as ") + choice_name(field.option, it->second) + i18n::tr(". L unlocks it");
            break;
        }
    }
    npc.time = model::table::wall_clock_now();
    // Header shuffle: names in the same style, then the real one.
    anim_names_ = engine_.names(npc.picks.count("style") ? npc.picks.at("style") : "",
                                npc.picks.count("gender") ? npc.picks.at("gender") : "", 6, services().random);
    state_.history.add(std::move(npc));
    viewing_ = 0;
    options_changed_ = false;
    save_state();
    if (mode_ != Mode::Sheet) {
        show_sheet();
    } else {
        refresh_sheet();
    }
    start_animation(true);
    if (!note.empty()) {
        message(note, ToastTone::Warning);
    }
}

void NpcScreen::reroll_selected() {
    auto* npc = current();
    const auto* field = selected_field();
    if (!npc || !field) return;
    if (npc->is_locked(field->key)) {
        message(field->label + i18n::tr(" is locked. L unlocks it"));
        return;
    }
    const auto before = npc->values;
    if (!engine_.reroll(*npc, field->key, state_.settings, services().random)) {
        message(field->label + i18n::tr(" is set in the options (O)"));
        return;
    }
    anim_changed_ = ",";
    for (const auto& [key, value] : npc->values) {
        const auto it = before.find(key);
        if (key == field->key || it == before.end() || it->second != value) {
            anim_changed_ += key + ",";
        }
    }
    save_state();
    if (mode_ == Mode::Field) {
        show_field(selected_);
        return;
    }
    refresh_sheet();
    start_animation(false);
}

void NpcScreen::toggle_lock() {
    auto* npc = current();
    const auto* field = selected_field();
    if (!npc || !field) return;
    if (npc->is_locked(field->key)) {
        npc->locked.erase(field->key);
        message(field->label + i18n::tr(" unlocked"));
    } else {
        npc->locked.insert(field->key);
        message(field->label + i18n::tr(" locked: N keeps it"));
    }
    save_state();
    if (mode_ == Mode::Field) {
        show_field(selected_);
    } else {
        refresh_sheet();
    }
}

void NpcScreen::edit_selected() {
    auto* npc = current();
    const auto* field = selected_field();
    if (!npc || !field) return;
    if (field->shows_option()) {
        message(field->label + i18n::tr(" is picked from a list: R rerolls it, O sets it"));
        return;
    }
    view::widgets::TextPromptOptions options;
    options.title = i18n::tr("Edit ") + field->label;
    options.text = npc->value(field->key);
    options.placeholder = field->label;
    options.max_length = 400;
    const auto key = field->key;
    const auto label = field->label;
    const auto index = viewing_;
    prompt_->open(
        options,
        [this, key, label, index](const std::string& typed) {
            if (index < state_.history.size()) {
                auto& npc = state_.history.at(index);
                std::string text = typed;
                while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.pop_back();
                if (text != npc.value(key)) {
                    npc.values[key] = text;
                    npc.saved_id.clear();
                    npc.saved_campaign.clear();
                }
                npc.locked.insert(key);
                save_state();
                message(label + i18n::tr(" changed and locked"));
            }
            if (mode_ == Mode::Field) {
                show_field(selected_);
            } else {
                refresh_sheet();
            }
            refresh_hints();
        },
        [this]() { refresh_hints(); });
    refresh_hints();
}

void NpcScreen::save_to_campaign() {
    auto* npc = current();
    if (!npc || !engine_.ready()) return;
    if (!npc->saved_id.empty() &&
        !confirm("save copy", i18n::tr("Already saved to ") + npc->saved_campaign + i18n::tr(". S again saves a copy"))) {
        return;
    }
    const model::campaign::CampaignStore store(services().store);
    std::string campaign_name;
    const auto id = store.add_to_current(engine_.to_entry(*npc), model::table::wall_clock_now(), services().random,
                                         &campaign_name);
    if (!id) {
        message(i18n::tr("Could not save to the campaign"), ToastTone::Error);
        return;
    }
    npc->saved_id = *id;
    npc->saved_campaign = campaign_name;
    save_state();
    message(i18n::tr("Saved ") + first_name(engine_.name(*npc)) + i18n::tr(" to ") + campaign_name + i18n::tr(" (NPCs)"), ToastTone::Success);
    if (mode_ == Mode::Sheet) {
        refresh_header();
    } else if (mode_ == Mode::Read) {
        show_read();
    }
}

void NpcScreen::step_option(std::size_t index, int delta) {
    const auto& options = engine_.generator().options;
    if (index >= options.size()) return;
    const auto& option = options[index];
    std::vector<std::string> ids;
    if (option.any) ids.push_back(model::npc::kAny);
    for (const auto& choice : option.choices) ids.push_back(choice.id);
    const auto current_id = setting(option.key);
    auto it = std::find(ids.begin(), ids.end(), current_id);
    auto at = it == ids.end() ? 0 : static_cast<int>(it - ids.begin());
    at = (at + delta + static_cast<int>(ids.size())) % static_cast<int>(ids.size());
    state_.settings[option.key] = ids[static_cast<std::size_t>(at)];
    options_changed_ = true;
    save_state();
    show_options(index);
}

void NpcScreen::reset_option(std::size_t index) {
    const auto& options = engine_.generator().options;
    if (index >= options.size()) return;
    if (setting(options[index].key) != options[index].default_id()) {
        state_.settings.erase(options[index].key);
        options_changed_ = true;
        save_state();
    }
    show_options(index);
    message(options[index].label + i18n::tr(": ") + choice_name(options[index].key, options[index].default_id()));
}

void NpcScreen::step_name_setting(bool style, int delta) {
    const auto* option = engine_.generator().option(style ? "style" : "gender");
    if (!option) return;
    std::vector<std::string> ids{model::npc::kAny};
    for (const auto& choice : option->choices) ids.push_back(choice.id);
    auto& value = style ? state_.name_style : state_.name_gender;
    const auto current_id = value.empty() ? std::string(model::npc::kAny) : value;
    auto it = std::find(ids.begin(), ids.end(), current_id);
    auto at = it == ids.end() ? 0 : static_cast<int>(it - ids.begin());
    at = (at + delta + static_cast<int>(ids.size())) % static_cast<int>(ids.size());
    value = ids[static_cast<std::size_t>(at)];
    save_state();
    show_names(true);
}

void NpcScreen::use_name(const std::string& name) {
    auto* npc = current();
    if (!npc || !engine_.ready()) return;
    std::string key = "name";
    for (const auto& field : engine_.generator().fields) {
        if (field.hub == "name") {
            key = field.key;
            break;
        }
    }
    npc->values[key] = name;
    npc->locked.insert(key);
    npc->saved_id.clear();
    npc->saved_campaign.clear();
    save_state();
    show_sheet();
    message(i18n::tr("Named ") + name + i18n::tr(" (locked)"), ToastTone::Success);
}

void NpcScreen::reload() {
    services().content.load();
    engine_.load(services().content);
    const auto problems = services().content.issues().size() + engine_.issues().size() +
                          engine_.tables().issues().size();
    names_.clear();
    show_sheet();
    if (problems > 0) {
        message(i18n::tr("Reloaded with ") + std::to_string(problems) + (problems == 1 ? i18n::tr(" problem") : i18n::tr(" problems")) +
                    i18n::tr(": H shows it"),
                ToastTone::Warning);
    } else if (engine_.ready()) {
        message(i18n::tr("NPC content reloaded"), ToastTone::Success);
    }
}

void NpcScreen::load_state() {
    std::string error;
    if (const auto json = services().store.load(model::npc::kStore, &error)) {
        state_ = model::npc::State::from_json(*json);
    } else if (!error.empty()) {
        LOG_WARN("npc: {}", error);
    }
}

void NpcScreen::save_state() {
    if (auto result = services().store.save(model::npc::kStore, state_.to_json()); !result) {
        LOG_WARN("npc: could not save: {}", result.error);
    }
}

void NpcScreen::message(const std::string& text, ToastTone tone) {
    if (toast_) {
        toast_->show(text, tone, 1800);
    }
}

bool NpcScreen::confirm(const std::string& what, const std::string& prompt) {
    if (pending_confirm_ == what && lv_tick_elaps(pending_confirm_at_) < 3000) {
        pending_confirm_.clear();
        return true;
    }
    pending_confirm_ = what;
    pending_confirm_at_ = lv_tick_get();
    message(prompt, ToastTone::Warning);
    return false;
}

// ---------------------------------------------------------------------------
// Animation: a new NPC shuffles names in the header, then the rows fade in
// one after another. A reroll fades in the rows that changed.

void NpcScreen::start_animation(bool whole_npc) {
    stop_animation();
    anim_whole_ = whole_npc;
    anim_start_ = lv_tick_get();
    anim_timer_ = lv_timer_create(anim_timer_cb, kAnimTickMs, this);
    tick_animation();
}

void NpcScreen::tick_animation() {
    if (mode_ != Mode::Sheet) {
        stop_animation();
        return;
    }
    const uint32_t elapsed = lv_tick_elaps(anim_start_);
    const uint32_t lead = anim_whole_ ? kShuffleMs : 0;
    if (anim_whole_ && elapsed < kShuffleMs && !anim_names_.empty()) {
        set_line(header_, anim_names_[(elapsed / 60) % anim_names_.size()]);
    } else if (const auto* npc = current()) {
        set_line(header_, engine_.name(*npc));
    }
    const auto list = fields();
    bool running = elapsed < lead;
    for (std::size_t i = 0; i < kSheetRows; ++i) {
        const auto index = first_row_ + i;
        if (index >= list.size()) break;
        uint32_t delay = lead + static_cast<uint32_t>(i) * kRowDelayMs;
        if (!anim_whole_) {
            if (anim_changed_.find("," + list[index]->key + ",") == std::string::npos) {
                lv_obj_set_style_opa(rows_[i].value, LV_OPA_COVER, 0);
                continue;
            }
            delay = 0;
        }
        int32_t progress = 255;
        if (elapsed < delay) {
            progress = 0;
            running = true;
        } else if (elapsed - delay < kFadeMs) {
            progress = static_cast<int32_t>((elapsed - delay) * 255 / kFadeMs);
            running = true;
        }
        lv_obj_set_style_opa(rows_[i].value, static_cast<lv_opa_t>(progress), 0);
    }
    if (!running) {
        stop_animation();
    }
}

void NpcScreen::stop_animation() {
    if (anim_timer_) {
        lv_timer_delete(anim_timer_);
        anim_timer_ = nullptr;
    }
    for (auto& row : rows_) {
        if (row.value) {
            lv_obj_set_style_opa(row.value, LV_OPA_COVER, 0);
        }
    }
    if (header_ && mode_ == Mode::Sheet) {
        if (const auto* npc = current()) {
            set_line(header_, engine_.name(*npc));
        }
    }
}

void NpcScreen::anim_timer_cb(lv_timer_t* timer) {
    auto* screen = static_cast<NpcScreen*>(lv_timer_get_user_data(timer));
    if (screen) {
        screen->tick_animation();
    }
}

// ---------------------------------------------------------------------------
// Keys

bool NpcScreen::text_entry_active() const {
    return prompt_ && prompt_->is_open();
}

bool NpcScreen::handle_key(uint32_t key, bool long_pressed) {
    if (long_pressed) {
        return false;
    }
    if (prompt_ && prompt_->is_open()) {
        prompt_->handle_key(key);
        return true;
    }
    const char c = key < 128 ? static_cast<char>(std::tolower(static_cast<int>(key))) : '\0';

    if (mode_ == Mode::Help) {
        if (key == LV_KEY_ESC || c == 'h' || c == '?') {
            back_from_help();
        } else {
            guide_->handle_key(key);
        }
        return true;
    }
    if (c == 'h' || c == '?') {
        show_help();
        return true;
    }
    if (c == 'u') {
        reload();
        return true;
    }

    switch (mode_) {
        case Mode::Sheet: {
            if (key == LV_KEY_ESC) {
                return false;  // back to the launcher
            }
            if (c == 'n' || c == ' ') {
                new_npc();
                return true;
            }
            if (!engine_.ready()) {
                return true;
            }
            if (view::keys::is_up(key)) {
                move_sheet(-1);
            } else if (view::keys::is_down(key)) {
                move_sheet(1);
            } else if (view::keys::is_page_up(key)) {
                move_sheet(-static_cast<int>(kSheetRows));
            } else if (view::keys::is_page_down(key)) {
                move_sheet(static_cast<int>(kSheetRows));
            } else if (view::keys::is_enter(key)) {
                show_field(selected_);
            } else if (c == 'l') {
                toggle_lock();
            } else if (c == 'r') {
                reroll_selected();
            } else if (c == 'e') {
                edit_selected();
            } else if (c == 's') {
                save_to_campaign();
            } else if (c == 'v') {
                show_read();
            } else if (c == 'o') {
                options_changed_ = false;
                show_options(options_selected_);
            } else if (c == 'g') {
                if (state_.name_style.empty()) {
                    if (const auto* npc = current(); npc && npc->picks.count("style")) {
                        state_.name_style = npc->picks.at("style");
                    }
                }
                show_names(true);
            } else if (view::keys::is_left(key)) {
                if (viewing_ + 1 < state_.history.size()) {
                    stop_animation();
                    ++viewing_;
                    refresh_sheet();
                    message(std::to_string(viewing_) + i18n::tr(" back, of ") + std::to_string(state_.history.size()));
                } else {
                    message(i18n::tr("That is the oldest NPC"));
                }
            } else if (view::keys::is_right(key)) {
                if (viewing_ > 0) {
                    stop_animation();
                    --viewing_;
                    refresh_sheet();
                    message(viewing_ == 0 ? std::string(i18n::tr("Latest NPC"))
                                          : std::to_string(viewing_) + i18n::tr(" back, of ") + std::to_string(state_.history.size()));
                } else {
                    message(i18n::tr("That is the newest NPC. N makes another"));
                }
            }
            return true;
        }

        case Mode::Field: {
            const auto count = fields().size();
            if (key == LV_KEY_ESC || view::keys::is_enter(key)) {
                show_sheet();
            } else if (view::keys::is_left(key) && count > 0) {
                show_field((selected_ + count - 1) % count);
            } else if (view::keys::is_right(key) && count > 0) {
                show_field((selected_ + 1) % count);
            } else if (c == 'l') {
                toggle_lock();
            } else if (c == 'r') {
                reroll_selected();
            } else if (c == 'e') {
                edit_selected();
            } else if (c == 's') {
                save_to_campaign();
            } else if (view::keys::is_up(key)) {
                lv_obj_scroll_by_bounded(field_scroll_, 0, 20, LV_ANIM_ON);
            } else if (view::keys::is_down(key)) {
                lv_obj_scroll_by_bounded(field_scroll_, 0, -20, LV_ANIM_ON);
            }
            return true;
        }

        case Mode::Read:
            if (key == LV_KEY_ESC || c == 'v') {
                show_sheet();
            } else if (c == 's') {
                save_to_campaign();
            } else {
                guide_->handle_key(key);
            }
            return true;

        case Mode::Options:
            if (key == LV_KEY_ESC) {
                show_sheet();
                if (options_changed_) {
                    message(i18n::tr("N makes a new NPC with these options"));
                }
            } else if (c == 'n' || c == ' ') {
                new_npc();
            } else if (view::keys::is_left(key)) {
                step_option(list_->selected(), -1);
            } else if (view::keys::is_right(key)) {
                step_option(list_->selected(), 1);
            } else if (key == LV_KEY_BACKSPACE || key == LV_KEY_DEL) {
                reset_option(list_->selected());
            } else {
                list_->handle_key(key);
                if (mode_ == Mode::Options) {
                    options_selected_ = list_->selected();
                }
            }
            return true;

        case Mode::Choices:
            if (key == LV_KEY_ESC) {
                if (choice_target_ == ChoiceTarget::Option) {
                    show_options(options_selected_);
                } else {
                    show_names(false);
                }
            } else {
                list_->handle_key(key);
            }
            return true;

        case Mode::Names: {
            const auto row = list_->selected();
            if (key == LV_KEY_ESC) {
                show_sheet();
            } else if (c == 'n' || c == ' ' || c == 'r') {
                show_names(true);
            } else if ((view::keys::is_left(key) || view::keys::is_right(key)) && row < 2) {
                step_name_setting(row == 0, view::keys::is_left(key) ? -1 : 1);
            } else if (view::keys::is_left(key) || view::keys::is_right(key)) {
                message(i18n::tr("Z / C change the style and gender rows at the top"));
            } else {
                list_->handle_key(key);
            }
            return true;
        }

        case Mode::Help:
            break;
    }
    return false;
}

view::KeyHints NpcScreen::hints() const {
    if (prompt_ && prompt_->is_open()) {
        return {{"ENT", i18n::tr("Done")}, {"ESC", i18n::tr("Cancel")}};
    }
    switch (mode_) {
        case Mode::Sheet:
            return {{"N", i18n::tr("New")}, {"L", i18n::tr("Lock")}, {"R", i18n::tr("Reroll")}, {"S", i18n::tr("Save")}};
        case Mode::Field:
            return {{"Z/C", i18n::tr("Fields")}, {"L", i18n::tr("Lock")}, {"R", i18n::tr("Reroll")}, {"E", i18n::tr("Edit")}};
        case Mode::Read:
            return {{"F/X", i18n::tr("Scroll")}, {"S", i18n::tr("Save")}, {"ESC", i18n::tr("Back")}};
        case Mode::Options:
            return {{"Z/C", i18n::tr("Change")}, {"ENT", i18n::tr("List")}, {"N", i18n::tr("New NPC")}, {"ESC", i18n::tr("Back")}};
        case Mode::Choices:
            return {{"F/X", i18n::tr("Move")}, {"ENT", i18n::tr("Pick")}, {"ESC", i18n::tr("Back")}};
        case Mode::Names:
            return {{"N", i18n::tr("More")}, {"ENT", i18n::tr("Pick")}, {"Z/C", i18n::tr("Change")}, {"ESC", i18n::tr("Back")}};
        case Mode::Help:
            break;
    }
    return {{"F/X", i18n::tr("Scroll")}, {"ESC", i18n::tr("Back")}};
}

view::KeyHints NpcScreen::help() const {
    if (prompt_ && prompt_->is_open()) {
        return {{"ENTER", i18n::tr("Done")}, {"ESC", i18n::tr("Cancel")}, {"Fn+Z / Fn+C", i18n::tr("Move the cursor")}};
    }
    view::KeyHints rows;
    switch (mode_) {
        case Mode::Sheet:
            rows = {
                {i18n::tr("N or SPACE"), i18n::tr("New NPC, locked fields stay")},
                {"F / X", i18n::tr("Choose a field")},
                {"Fn+L / Fn+M", i18n::tr("Page up / down")},
                {"ENTER", i18n::tr("Read the field in full")},
                {"L", i18n::tr("Lock / unlock the field")},
                {"R", i18n::tr("Reroll the field")},
                {"E", i18n::tr("Type your own text")},
                {"V", i18n::tr("Read the whole NPC")},
                {"S", i18n::tr("Save to the campaign hub")},
                {"Z / C", i18n::tr("Earlier / later NPCs")},
                {"O", i18n::tr("Options: people, role, age")},
                {"G", i18n::tr("Name generator")},
            };
            break;
        case Mode::Field:
            rows = {
                {"Z / C", i18n::tr("Previous / next field")},
                {"F / X", i18n::tr("Scroll a long text")},
                {"L", i18n::tr("Lock / unlock")},
                {"R", i18n::tr("Reroll")},
                {"E", i18n::tr("Type your own text")},
                {"S", i18n::tr("Save the NPC to the hub")},
                {i18n::tr("ESC or ENTER"), i18n::tr("Back to the sheet")},
            };
            break;
        case Mode::Read:
            rows = {
                {"F / X", i18n::tr("Scroll")},
                {"Fn+L / Fn+M", i18n::tr("Page up / down")},
                {"S", i18n::tr("Save the NPC to the hub")},
                {i18n::tr("ESC or V"), i18n::tr("Back to the sheet")},
            };
            break;
        case Mode::Options:
            rows = {
                {"F / X", i18n::tr("Choose an option")},
                {"Z / C", i18n::tr("Change it")},
                {"ENTER", i18n::tr("List every choice")},
                {"BKSP", i18n::tr("Back to Any")},
                {i18n::tr("N or SPACE"), i18n::tr("New NPC, these options")},
                {"ESC", i18n::tr("Back to the sheet")},
            };
            break;
        case Mode::Choices:
            rows = {
                {"F / X", i18n::tr("Move")},
                {"ENTER", i18n::tr("Pick it")},
                {"ESC", i18n::tr("Back without changing")},
            };
            break;
        case Mode::Names:
            rows = {
                {i18n::tr("N, R or SPACE"), i18n::tr("Ten more names")},
                {"F / X", i18n::tr("Choose a name or a top row")},
                {"Z / C", i18n::tr("Style / gender (top rows)")},
                {i18n::tr("ENTER on a name"), i18n::tr("Use it on the sheet")},
                {i18n::tr("ENTER on a top row"), i18n::tr("List the styles or genders")},
                {"ESC", i18n::tr("Back to the sheet")},
            };
            break;
        case Mode::Help:
            return {{"F / X", i18n::tr("Scroll")}, {"Fn+L / Fn+M", i18n::tr("Page up / down")}, {i18n::tr("ESC or H"), i18n::tr("Back")}};
    }
    const view::KeyHints common = {
        {"", i18n::tr("Anywhere in the NPC generator")},
        {"U", i18n::tr("Reload content files")},
        {i18n::tr("H or ?"), i18n::tr("Full guide")},
    };
    rows.insert(rows.end(), common.begin(), common.end());
    return rows;
}

// ---------------------------------------------------------------------------
// Theme

void NpcScreen::apply_theme() {
    const auto colors = view::palette(view_model().is_dark_mode());
    lv_obj_set_style_text_color(header_, mode_ == Mode::Sheet ? colors.primary : colors.text, 0);
    lv_obj_set_style_text_color(header_badge_, colors.text_disabled, 0);
    lv_obj_set_style_text_color(field_title_, colors.primary, 0);
    lv_obj_set_style_text_color(field_badge_, colors.warning, 0);
    lv_obj_set_style_bg_color(field_scroll_, colors.button, 0);
    lv_obj_set_style_border_color(field_scroll_, colors.border, 0);
    lv_obj_set_style_text_color(field_text_, colors.text, 0);
    lv_obj_set_style_text_color(field_footer_, colors.text_disabled, 0);
    if (mode_ == Mode::Sheet && engine_.ready()) {
        refresh_sheet();
    }
}

void NpcScreen::theme_cb(lv_observer_t* observer, lv_subject_t*) {
    auto* screen = static_cast<NpcScreen*>(lv_observer_get_user_data(observer));
    if (screen) {
        screen->apply_theme();
    }
}

} // namespace screen
