/*
 * SPDX-License-Identifier: MIT
 */

#include "gallery_screen.h"

#include "asset_manager.h"
#include "bindings.h"
#include "logger.h"
#include "theme.h"
#include "i18n.h"

#include <cstdio>

namespace screen {
namespace {

constexpr const char* kStateName = "gallery";

std::vector<std::string> options_from(const services::ContentLibrary& content,
                                      const char* id,
                                      std::string& label) {
    const auto* file = content.find(id);
    if (!file) {
        label = id;
        return {i18n::tr("(missing content)")};
    }
    label = file->data.value("label", std::string(id));
    return services::option_names(*file);
}

std::size_t index_of(const std::vector<std::string>& options, const std::string& value) {
    for (std::size_t i = 0; i < options.size(); ++i) {
        if (options[i] == value) {
            return i;
        }
    }
    return 0;
}

} // namespace

GalleryScreen::GalleryScreen(viewmodel::BaseViewModel& view_model,
                             app::AssetManager& assets,
                             services::Services& services)
    : BaseScreen(view_model, assets, services) {
    init();
}

GalleryScreen::ValueRow GalleryScreen::make_value_row(lv_obj_t* parent, const char* label) {
    ValueRow row;
    row.obj = lv_obj_create(parent);
    lv_obj_remove_style_all(row.obj);
    lv_obj_set_size(row.obj, LV_PCT(100), 24);
    lv_obj_set_style_radius(row.obj, 4, 0);
    lv_obj_set_style_pad_hor(row.obj, 6, 0);
    lv_obj_clear_flag(row.obj, LV_OBJ_FLAG_SCROLLABLE);

    auto* font = assets().load_standard_font(12, app::StandardFontWeight::Regular);
    auto* value_font = assets().load_standard_font(12);
    row.label = lv_label_create(row.obj);
    lv_label_set_text(row.label, label);
    lv_obj_set_style_text_font(row.label, font ? font : &lv_font_montserrat_12, 0);
    lv_obj_align(row.label, LV_ALIGN_LEFT_MID, 0, 0);

    row.value = lv_label_create(row.obj);
    lv_label_set_text(row.value, "");
    lv_label_set_long_mode(row.value, LV_LABEL_LONG_DOT);
    lv_obj_set_size(row.value, 200, 16);
    lv_obj_set_style_text_align(row.value, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_font(row.value, value_font ? value_font : &lv_font_montserrat_12, 0);
    lv_obj_align(row.value, LV_ALIGN_RIGHT_MID, 0, 0);
    return row;
}

void GalleryScreen::build_content(lv_obj_t* content) {
    column_ = lv_obj_create(content);
    lv_obj_remove_style_all(column_);
    lv_obj_set_size(column_, LV_PCT(100), LV_PCT(100));
    lv_obj_set_flex_flow(column_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(column_, 3, 0);
    lv_obj_set_style_pad_row(column_, 2, 0);
    lv_obj_set_scroll_dir(column_, LV_DIR_VER);

    auto& library = services().content;
    std::string label;

    theme_ = std::make_unique<view::widgets::OptionPicker>(column_, view_model(), assets());
    theme_->build();
    theme_->set_options(options_from(library, "dungeon.themes", label));
    theme_->set_label(label);

    difficulty_ = std::make_unique<view::widgets::OptionPicker>(column_, view_model(), assets());
    difficulty_->build();
    difficulty_->set_options(options_from(library, "dungeon.difficulty", label));
    difficulty_->set_label(label);

    name_ = std::make_unique<view::widgets::TextInput>(column_, view_model(), assets());
    name_->build();
    name_->set_label(i18n::tr("Name"));
    name_->set_placeholder(i18n::tr("Type a name"));
    name_->set_max_length(40);

    notes_row_ = make_value_row(column_, i18n::tr("Notes"));
    roll_row_ = make_value_row(column_, i18n::tr("Roll d20"));
    content_row_ = make_value_row(column_, i18n::tr("Content"));

    char content_text[64];
    std::snprintf(content_text,
                  sizeof(content_text),
                  i18n::tr("%zu files, %zu problems"),
                  library.size(),
                  library.issues().size());
    lv_label_set_text(content_row_.value, content_text);
    lv_label_set_text(roll_row_.value, i18n::tr("ENTER to roll"));

    load_state();

    theme_->set_on_change([this](std::size_t, const std::string&) { save_state(); });
    difficulty_->set_on_change([this](std::size_t, const std::string&) { save_state(); });
    name_->set_on_change([this](const std::string&) { save_state(); });
    name_->set_on_submit([this](const std::string&) { set_focus(focus_ + 1); });

    prompt_ = std::make_unique<view::widgets::TextPrompt>(lv_obj_get_screen(content), view_model(), assets());
    prompt_->build();

    reactive::observe_obj(column_, view_model().dark_mode_subject(), theme_cb, this);
    set_focus(0);
}

lv_obj_t* GalleryScreen::row_obj(std::size_t row) const {
    switch (row) {
        case Theme:
            return theme_->root();
        case Difficulty:
            return difficulty_->root();
        case Name:
            return name_->root();
        case Notes:
            return notes_row_.obj;
        case Roll:
            return roll_row_.obj;
        case Content:
            return content_row_.obj;
        default:
            return nullptr;
    }
}

void GalleryScreen::set_focus(std::size_t row) {
    focus_ = row % RowCount;
    theme_->set_focused(focus_ == Theme);
    difficulty_->set_focused(focus_ == Difficulty);
    name_->set_focused(focus_ == Name);
    apply_theme();
    if (auto* obj = row_obj(focus_)) {
        lv_obj_scroll_to_view(obj, LV_ANIM_ON);
    }
}

void GalleryScreen::activate(std::size_t row) {
    if (row == Notes) {
        view::widgets::TextPromptOptions options;
        options.title = i18n::tr("Notes");
        options.text = notes_;
        options.placeholder = i18n::tr("Anything worth remembering...");
        options.multi_line = true;
        options.max_length = 1000;
        prompt_->open(options, [this](const std::string& text) {
            notes_ = text;
            update_notes_preview();
            save_state();
        });
    }
    else if (row == Roll) {
        auto& random = services().random;
        char text[64];
        std::snprintf(text, sizeof(text), i18n::tr("%d   (seed %llx)"), random.roll(20),
                      static_cast<unsigned long long>(random.seed()) & 0xffffULL);
        lv_label_set_text(roll_row_.value, text);
    }
}

bool GalleryScreen::text_entry_active() const {
    return focus_ == Name || (prompt_ && prompt_->is_open());
}

bool GalleryScreen::handle_key(uint32_t key, bool long_pressed) {
    if (long_pressed) {
        return false;
    }
    if (prompt_ && prompt_->is_open()) {
        return prompt_->handle_key(key);
    }

    // The focused widget gets the key first.
    switch (focus_) {
        case Theme:
            if (theme_->handle_key(key)) return true;
            break;
        case Difficulty:
            if (difficulty_->handle_key(key)) return true;
            break;
        case Name:
            if (name_->handle_key(key)) return true;
            break;
        default:
            if (view::keys::is_enter(key)) {
                activate(focus_);
                return true;
            }
            break;
    }

    if (view::keys::is_up(key)) {
        set_focus(focus_ == 0 ? RowCount - 1 : focus_ - 1);
        return true;
    }
    if (view::keys::is_down(key)) {
        set_focus(focus_ + 1);
        return true;
    }
    return false;
}

void GalleryScreen::apply_theme() {
    const auto colors = view::palette(view_model().is_dark_mode());
    for (const auto* row : {&notes_row_, &roll_row_, &content_row_}) {
        const bool focused = row_obj(focus_) == row->obj;
        lv_obj_set_style_bg_color(row->obj, colors.primary, 0);
        lv_obj_set_style_bg_opa(row->obj, focused ? LV_OPA_20 : LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_side(row->obj, LV_BORDER_SIDE_LEFT, 0);
        lv_obj_set_style_border_color(row->obj, colors.primary, 0);
        lv_obj_set_style_border_width(row->obj, focused ? 3 : 0, 0);
        lv_obj_set_style_text_color(row->label, colors.text, 0);
        lv_obj_set_style_text_color(row->value, focused ? colors.primary : colors.text, 0);
    }
}

void GalleryScreen::update_notes_preview() {
    std::string preview = notes_;
    for (auto& c : preview) {
        if (c == '\n') c = ' ';
    }
    lv_label_set_text(notes_row_.value, preview.empty() ? i18n::tr("ENTER to edit") : preview.c_str());
}

void GalleryScreen::load_state() {
    std::string error;
    const auto state = services().store.load(kStateName, &error);
    if (!error.empty()) {
        LOG_WARN("gallery: {}", error);
    }
    if (state && state->is_object()) {
        theme_->set_index(index_of(theme_->options(), state->value("theme", std::string())));
        difficulty_->set_index(index_of(difficulty_->options(), state->value("difficulty", std::string())));
        name_->set_text(state->value("name", std::string()));
        notes_ = state->value("notes", std::string());
    }
    update_notes_preview();
}

void GalleryScreen::save_state() {
    services::Json state = {
        {"theme", theme_->value()},
        {"difficulty", difficulty_->value()},
        {"name", name_->text()},
        {"notes", notes_},
    };
    if (auto result = services().store.save(kStateName, state); !result) {
        LOG_WARN("gallery: save failed: {}", result.error);
    }
}

void GalleryScreen::theme_cb(lv_observer_t* observer, lv_subject_t*) {
    auto* screen = static_cast<GalleryScreen*>(lv_observer_get_user_data(observer));
    if (screen) {
        screen->apply_theme();
    }
}

view::KeyHints GalleryScreen::hints() const {
    return {{"Z/C", i18n::tr("Change")}, {"ENT", i18n::tr("Edit / Roll")}, {"ESC", i18n::tr("Home screen")}};
}

view::KeyHints GalleryScreen::help() const {
    return {
        {"F / X  UP / DN", i18n::tr("Move between rows")},
        {"Z / C  L / R", i18n::tr("Change option")},
        {"ENTER", i18n::tr("Edit notes, roll, next field")},
        {"FN + arrows", i18n::tr("Move while typing")},
        {"ESC", i18n::tr("Cancel editor / back home")},
    };
}

} // namespace screen
