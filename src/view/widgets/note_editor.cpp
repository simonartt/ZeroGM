/*
 * SPDX-License-Identifier: MIT
 */

#include "note_editor.h"

#include "asset_manager.h"
#include "bindings.h"
#include "keys.h"
#include "theme.h"
#include "i18n.h"

namespace view::widgets {
namespace {

constexpr int32_t kTopHeight = 18;
constexpr int32_t kBottomHeight = 15;
constexpr uint32_t kMaxLength = 12000;
constexpr uint32_t kDiscardWindowMs = 3000;
constexpr int kPageLines = 6;

const lv_font_t* or_default(const lv_font_t* font, const lv_font_t* fallback) {
    return font ? font : fallback;
}

bool is_continuation(char ch) {
    return (static_cast<unsigned char>(ch) & 0xC0U) == 0x80U;
}

// Byte offset of a character position (UTF-8).
std::size_t byte_of(const std::string& text, uint32_t char_pos) {
    std::size_t byte = 0;
    uint32_t chars = 0;
    while (byte < text.size() && chars < char_pos) {
        ++byte;
        while (byte < text.size() && is_continuation(text[byte])) {
            ++byte;
        }
        ++chars;
    }
    return byte;
}

uint32_t char_of(const std::string& text, std::size_t byte) {
    uint32_t chars = 0;
    for (std::size_t i = 0; i < byte && i < text.size(); ++i) {
        if (!is_continuation(text[i])) {
            ++chars;
        }
    }
    return chars;
}

uint32_t char_count(const std::string& text) {
    return char_of(text, text.size());
}

} // namespace

NoteEditor::NoteEditor(lv_obj_t* parent, viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseWidgets(parent), view_model_(view_model), assets_(assets) {}

void NoteEditor::build() {
    if (core_obj_) {
        return;
    }
    core_obj_ = lv_obj_create(parent_);
    lv_obj_remove_style_all(core_obj_);
    lv_obj_add_flag(core_obj_, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_set_size(core_obj_, view::kScreenWidth, view::kScreenHeight);
    lv_obj_set_pos(core_obj_, 0, 0);
    lv_obj_set_style_bg_opa(core_obj_, LV_OPA_COVER, 0);
    lv_obj_add_flag(core_obj_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(core_obj_, LV_OBJ_FLAG_SCROLLABLE);

    const auto* bold12 = or_default(assets_.load_standard_font(12), &lv_font_montserrat_12);
    const auto* small = or_default(assets_.load_standard_font(10, app::StandardFontWeight::Regular),
                                   &lv_font_montserrat_10);
    const auto* body = or_default(assets_.load_standard_font(14, app::StandardFontWeight::Regular),
                                  &lv_font_montserrat_14);

    title_ = lv_label_create(core_obj_);
    lv_obj_set_width(title_, 180);
    lv_label_set_long_mode(title_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(title_, bold12, 0);
    lv_obj_set_pos(title_, 6, 2);

    status_ = lv_label_create(core_obj_);
    lv_obj_set_width(status_, 140);
    lv_label_set_long_mode(status_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(status_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_font(status_, small, 0);
    lv_obj_set_pos(status_, view::kScreenWidth - 140 - 6, 4);

    textarea_ = lv_textarea_create(core_obj_);
    if (lv_obj_get_group(textarea_)) {
        lv_group_remove_obj(textarea_);
    }
    lv_textarea_set_one_line(textarea_, false);
    lv_textarea_set_max_length(textarea_, kMaxLength);
    lv_obj_set_style_text_font(textarea_, body, 0);
    lv_obj_set_style_text_line_space(textarea_, 1, 0);
    lv_obj_set_style_radius(textarea_, 0, 0);
    lv_obj_set_style_border_width(textarea_, 1, 0);
    lv_obj_set_style_border_side(textarea_, static_cast<lv_border_side_t>(LV_BORDER_SIDE_TOP | LV_BORDER_SIDE_BOTTOM), 0);
    lv_obj_set_style_pad_hor(textarea_, 6, 0);
    lv_obj_set_style_pad_ver(textarea_, 3, 0);
    lv_obj_set_style_bg_opa(textarea_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_side(textarea_, LV_BORDER_SIDE_LEFT, LV_PART_CURSOR);
    lv_obj_set_style_border_width(textarea_, 2, LV_PART_CURSOR);
    lv_obj_set_style_bg_opa(textarea_, LV_OPA_TRANSP, LV_PART_CURSOR);
    lv_obj_set_style_pad_left(textarea_, 0, LV_PART_CURSOR);
    lv_obj_set_size(textarea_, view::kScreenWidth, view::kScreenHeight - kTopHeight - kBottomHeight);
    lv_obj_set_pos(textarea_, 0, kTopHeight);
    lv_obj_set_scrollbar_mode(textarea_, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_add_state(textarea_, LV_STATE_FOCUSED);

    hint_ = lv_label_create(core_obj_);
    lv_obj_set_width(hint_, view::kScreenWidth - 12);
    lv_label_set_long_mode(hint_, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(hint_, small, 0);
    lv_obj_set_pos(hint_, 6, view::kScreenHeight - kBottomHeight + 2);
    lv_label_set_text(hint_, i18n::tr("TAB Save    ESC Close    [[ Link    Fn+K/N Line start/end"));

    reactive::observe_obj(core_obj_, view_model_.dark_mode_subject(), theme_cb, this);
    apply_theme();
    lv_obj_add_flag(core_obj_, LV_OBJ_FLAG_HIDDEN);
}

void NoteEditor::open(const std::string& title, const std::string& text, SaveCallback on_save, Callback on_close) {
    if (!core_obj_) {
        build();
    }
    on_save_ = std::move(on_save);
    on_close_ = std::move(on_close);
    original_ = text;
    suspended_ = false;
    discard_armed_ = false;
    lv_label_set_text(title_, title.c_str());
    lv_textarea_set_text(textarea_, text.c_str());
    lv_textarea_set_cursor_pos(textarea_, LV_TEXTAREA_CURSOR_LAST);
    update_status();
    apply_theme();
    lv_obj_move_foreground(core_obj_);
    lv_obj_remove_flag(core_obj_, LV_OBJ_FLAG_HIDDEN);
}

void NoteEditor::close() {
    suspended_ = false;
    if (core_obj_) {
        lv_obj_add_flag(core_obj_, LV_OBJ_FLAG_HIDDEN);
    }
}

bool NoteEditor::is_open() const {
    return core_obj_ && !lv_obj_has_flag(core_obj_, LV_OBJ_FLAG_HIDDEN);
}

void NoteEditor::suspend() {
    if (is_open()) {
        suspended_ = true;
        lv_obj_add_flag(core_obj_, LV_OBJ_FLAG_HIDDEN);
    }
}

void NoteEditor::resume() {
    if (suspended_) {
        suspended_ = false;
        lv_obj_move_foreground(core_obj_);
        lv_obj_remove_flag(core_obj_, LV_OBJ_FLAG_HIDDEN);
        update_status();
    }
}

void NoteEditor::insert_text(const std::string& text) {
    if (textarea_ && !text.empty()) {
        lv_textarea_add_text(textarea_, text.c_str());
        update_status();
    }
}

bool NoteEditor::changed() const {
    return text() != original_;
}

std::string NoteEditor::text() const {
    return textarea_ ? std::string(lv_textarea_get_text(textarea_)) : std::string();
}

void NoteEditor::update_status() {
    if (!textarea_) {
        return;
    }
    const std::string current = text();
    const auto cursor_byte = byte_of(current, lv_textarea_get_cursor_pos(textarea_));
    int line = 1;
    int lines = 1;
    for (std::size_t i = 0; i < current.size(); ++i) {
        if (current[i] == '\n') {
            ++lines;
            if (i < cursor_byte) {
                ++line;
            }
        }
    }
    std::string status = i18n::tr("Ln ") + std::to_string(line) + "/" + std::to_string(lines) + "   " +
                         std::to_string(char_count(current)) + i18n::tr(" chars");
    if (current != original_) {
        status += i18n::tr("   edited");
    }
    if (discard_armed_) {
        status = i18n::tr("ESC again discards changes");
    }
    lv_label_set_text(status_, status.c_str());
    apply_theme();
}

void NoteEditor::move_home() {
    const std::string current = text();
    const auto pos = lv_textarea_get_cursor_pos(textarea_);
    const auto byte = byte_of(current, pos);
    std::size_t start = 0;
    if (byte > 0) {
        const auto newline = current.rfind('\n', byte - 1);
        start = newline == std::string::npos ? 0 : newline + 1;
    }
    const auto target = char_of(current, start);
    lv_textarea_set_cursor_pos(textarea_, target == pos ? 0 : static_cast<int32_t>(target));
}

void NoteEditor::move_end() {
    const std::string current = text();
    const auto pos = lv_textarea_get_cursor_pos(textarea_);
    const auto byte = byte_of(current, pos);
    auto end = current.find('\n', byte);
    if (end == std::string::npos) {
        end = current.size();
    }
    const auto target = char_of(current, end);
    if (target == pos) {
        lv_textarea_set_cursor_pos(textarea_, LV_TEXTAREA_CURSOR_LAST);
    } else {
        lv_textarea_set_cursor_pos(textarea_, static_cast<int32_t>(target));
    }
}

void NoteEditor::page_up() {
    for (int i = 0; i < kPageLines; ++i) {
        lv_textarea_cursor_up(textarea_);
    }
}

bool NoteEditor::handle_key(uint32_t key) {
    if (!is_open()) {
        return false;
    }

    if (key == LV_KEY_ESC) {
        const bool armed = discard_armed_ && lv_tick_elaps(discard_armed_at_) < kDiscardWindowMs;
        if (!changed() || armed) {
            auto on_close = on_close_;
            close();
            if (on_close) {
                on_close();
            }
            return true;
        }
        discard_armed_ = true;
        discard_armed_at_ = lv_tick_get();
        update_status();
        return true;
    }
    if (discard_armed_) {
        discard_armed_ = false;
    }

    if (key == LV_KEY_NEXT) {  // TAB (also Fn+M on the device)
        auto on_save = on_save_;
        auto on_close = on_close_;
        const auto value = text();
        close();
        if (on_save) {
            on_save(value);
        }
        if (on_close) {
            on_close();
        }
        return true;
    }

    if (keys::is_enter(key)) {
        lv_textarea_add_char(textarea_, '\n');
    } else if (key == LV_KEY_BACKSPACE) {
        lv_textarea_delete_char(textarea_);
    } else if (key == LV_KEY_DEL) {
        lv_textarea_delete_char_forward(textarea_);
    } else if (keys::is_left(key)) {
        lv_textarea_cursor_left(textarea_);
    } else if (keys::is_right(key)) {
        lv_textarea_cursor_right(textarea_);
    } else if (keys::is_up(key)) {
        lv_textarea_cursor_up(textarea_);
    } else if (keys::is_down(key)) {
        lv_textarea_cursor_down(textarea_);
    } else if (key == LV_KEY_HOME) {
        move_home();
    } else if (key == LV_KEY_END) {
        move_end();
    } else if (key == LV_KEY_PREV) {
        page_up();
    } else if (keys::is_text(key)) {
        const std::string before = text();
        const auto pos = lv_textarea_get_cursor_pos(textarea_);
        const auto byte = byte_of(before, pos);
        const bool second_bracket = key == '[' && byte > 0 && before[byte - 1] == '[';
        lv_textarea_add_char(textarea_, key);
        if (second_bracket && on_link_) {
            update_status();
            on_link_();
            return true;
        }
    }
    update_status();
    return true;
}

void NoteEditor::apply_theme() {
    if (!core_obj_) {
        return;
    }
    const auto colors = view::palette(view_model_.is_dark_mode());
    lv_obj_set_style_bg_color(core_obj_, colors.surface, 0);
    lv_obj_set_style_text_color(title_, colors.primary, 0);
    lv_obj_set_style_text_color(status_, discard_armed_ ? colors.warning : colors.text_disabled, 0);
    lv_obj_set_style_bg_color(textarea_, colors.background, 0);
    lv_obj_set_style_text_color(textarea_, colors.text, 0);
    lv_obj_set_style_border_color(textarea_, colors.border, 0);
    lv_obj_set_style_border_color(textarea_, colors.primary, LV_PART_CURSOR);
    lv_obj_set_style_text_color(hint_, colors.primary, 0);
}

void NoteEditor::theme_cb(lv_observer_t* observer, lv_subject_t*) {
    auto* editor = static_cast<NoteEditor*>(lv_observer_get_user_data(observer));
    if (editor) {
        editor->apply_theme();
    }
}

} // namespace view::widgets
