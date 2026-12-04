/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "help_popup.h"

#include "asset_manager.h"
#include "base_viewmodel.h"
#include "theme.h"
#include "i18n.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>

namespace view::widgets {
namespace {

constexpr int32_t kRowHeight = 17;
constexpr int32_t kKeyWidth = 104;
constexpr int32_t kRowsWidth = 286;

// Keys that work on every screen, added below each screen's own list.
const KeyHints& global_rows() {
    static const KeyHints rows = {
        {"", i18n::tr("Everywhere")},
        {i18n::tr("HELP (Fn+H)"), i18n::tr("Open / close this help")},
        {"ESC", i18n::tr("Back; from a tool, home")},
        {i18n::tr("HOLD ESC on home"), i18n::tr("Quit ZeroGM")},
        {"PRTSC (Fn+J)", i18n::tr("Save a screenshot")},
    };
    return rows;
}

bool is_heading(const KeyHint& hint) {
    return hint.key == nullptr || hint.key[0] == '\0';
}

} // namespace

HelpPopup::HelpPopup(lv_obj_t* parent,
                     viewmodel::BaseViewModel& view_model,
                     app::AssetManager& assets)
    : BaseWidgets(parent), view_model_(view_model), assets_(assets) {}

void HelpPopup::build() {
    if (core_obj_ || !parent_) {
        return;
    }

    core_obj_ = lv_obj_create(parent_);
    lv_obj_remove_style_all(core_obj_);
    lv_obj_set_size(core_obj_, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(core_obj_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(core_obj_, LV_OPA_50, 0);
    lv_obj_add_flag(core_obj_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(core_obj_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(core_obj_, backdrop_clicked_cb, LV_EVENT_CLICKED, this);

    panel_ = lv_obj_create(core_obj_);
    lv_obj_remove_style_all(panel_);
    lv_obj_set_size(panel_, 312, 150);
    lv_obj_center(panel_);
    lv_obj_set_style_radius(panel_, 6, 0);
    lv_obj_set_style_bg_opa(panel_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(panel_, 1, 0);
    lv_obj_set_style_shadow_width(panel_, 14, 0);
    lv_obj_set_style_shadow_opa(panel_, LV_OPA_20, 0);
    lv_obj_set_style_pad_all(panel_, 0, 0);
    lv_obj_clear_flag(panel_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(panel_, LV_OBJ_FLAG_CLICKABLE);

    title_ = lv_label_create(panel_);
    lv_label_set_text(title_, i18n::tr("Keyboard help"));
    auto* title_font = assets_.load_standard_font(15);
    lv_obj_set_style_text_font(title_, title_font ? title_font : &lv_font_montserrat_14, 0);
    lv_obj_align(title_, LV_ALIGN_TOP_LEFT, 12, 9);

    page_badge_ = lv_label_create(panel_);
    auto* badge_font = assets_.load_standard_font(11);
    lv_obj_set_style_text_font(page_badge_, badge_font ? badge_font : &lv_font_montserrat_12, 0);
    lv_obj_set_style_radius(page_badge_, 3, 0);
    lv_obj_set_style_pad_hor(page_badge_, 6, 0);
    lv_obj_set_style_pad_ver(page_badge_, 2, 0);
    lv_obj_align(page_badge_, LV_ALIGN_TOP_RIGHT, -10, 7);

    auto* key_font = assets_.load_standard_font(11);
    auto* action_font = assets_.load_standard_font(12, app::StandardFontWeight::Regular);
    // CJK line boxes are taller than the Latin fallback: size the rows and the
    // two labels from the metrics so nothing is clipped or overlapping.
    const int32_t key_line = lv_font_get_line_height(key_font ? key_font : &lv_font_montserrat_12);
    const int32_t action_line = lv_font_get_line_height(action_font ? action_font : &lv_font_montserrat_12);
    const int32_t row_height = std::max(kRowHeight, std::max(key_line, action_line) + 2);

    auto* rows = lv_obj_create(panel_);
    lv_obj_remove_style_all(rows);
    lv_obj_set_size(rows, kRowsWidth, row_height * static_cast<int32_t>(kVisibleRows));
    lv_obj_align(rows, LV_ALIGN_TOP_LEFT, 12, 33);
    lv_obj_set_flex_flow(rows, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(rows, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(rows, 0, 0);
    lv_obj_clear_flag(rows, LV_OBJ_FLAG_SCROLLABLE);

    for (auto& widgets : rows_) {
        widgets.row = lv_obj_create(rows);
        lv_obj_remove_style_all(widgets.row);
        lv_obj_set_size(widgets.row, LV_PCT(100), row_height);
        lv_obj_clear_flag(widgets.row, LV_OBJ_FLAG_SCROLLABLE);

        widgets.key = lv_label_create(widgets.row);
        lv_obj_set_size(widgets.key, kKeyWidth, key_line);
        lv_label_set_long_mode(widgets.key, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(widgets.key, key_font ? key_font : &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_align(widgets.key, LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_align(widgets.key, LV_ALIGN_LEFT_MID, 0, 0);

        widgets.action = lv_label_create(widgets.row);
        lv_obj_set_size(widgets.action, kRowsWidth - kKeyWidth - 4, action_line);
        lv_label_set_long_mode(widgets.action, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(widgets.action,
                                   action_font ? action_font : &lv_font_montserrat_12,
                                   0);
        lv_obj_align(widgets.action, LV_ALIGN_RIGHT_MID, 0, 0);
    }

    // Scroll bar on the right edge of the rows.
    scroll_track_ = lv_obj_create(panel_);
    lv_obj_remove_style_all(scroll_track_);
    lv_obj_set_size(scroll_track_, 3, row_height * static_cast<int32_t>(kVisibleRows));
    lv_obj_align(scroll_track_, LV_ALIGN_TOP_RIGHT, -5, 33);
    lv_obj_set_style_radius(scroll_track_, 2, 0);
    lv_obj_set_style_bg_opa(scroll_track_, LV_OPA_COVER, 0);
    lv_obj_clear_flag(scroll_track_, LV_OBJ_FLAG_SCROLLABLE);
    scroll_thumb_ = lv_obj_create(scroll_track_);
    lv_obj_remove_style_all(scroll_thumb_);
    lv_obj_set_style_radius(scroll_thumb_, 2, 0);
    lv_obj_set_style_bg_opa(scroll_thumb_, LV_OPA_COVER, 0);
    lv_obj_set_width(scroll_thumb_, 3);

    footer_ = lv_label_create(panel_);
    lv_label_set_long_mode(footer_, LV_LABEL_LONG_CLIP);
    auto* footer_font = assets_.load_standard_font(10);
    lv_obj_set_style_text_font(footer_, footer_font ? footer_font : &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_align(footer_, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_size(footer_, kRowsWidth, 12);
    lv_obj_align(footer_, LV_ALIGN_BOTTOM_LEFT, 12, -6);

    lv_subject_add_observer_obj(view_model_.dark_mode_subject(),
                                theme_observer_cb,
                                core_obj_,
                                this);
    apply_theme();
    hide();
}

void HelpPopup::show(const std::string& badge, const KeyHints& rows) {
    if (!core_obj_) {
        build();
    }
    if (!core_obj_) {
        return;
    }
    lv_label_set_text(page_badge_, badge.c_str());
    entries_ = rows;
    // A heading never ends the list.
    while (!entries_.empty() && is_heading(entries_.back())) {
        entries_.pop_back();
    }
    for (const auto& row : global_rows()) {
        entries_.push_back(row);
    }
    first_ = 0;
    render_rows();
    lv_obj_move_foreground(core_obj_);
    lv_obj_remove_flag(core_obj_, LV_OBJ_FLAG_HIDDEN);
}

void HelpPopup::hide() {
    if (core_obj_ && lv_obj_is_valid(core_obj_)) {
        lv_obj_add_flag(core_obj_, LV_OBJ_FLAG_HIDDEN);
    }
}

bool HelpPopup::visible() const {
    return core_obj_ && lv_obj_is_valid(core_obj_) &&
           !lv_obj_has_flag(core_obj_, LV_OBJ_FLAG_HIDDEN);
}

bool HelpPopup::handle_key(uint32_t key) {
    const std::size_t page = kVisibleRows - 1;
    switch (key) {
        case LV_KEY_UP:
        case 'f':
        case 'F':
            scroll_to(first_ > 0 ? first_ - 1 : 0);
            return true;
        case LV_KEY_DOWN:
        case 'x':
        case 'X':
            scroll_to(first_ + 1);
            return true;
        case LV_KEY_PREV:
            scroll_to(first_ > page ? first_ - page : 0);
            return true;
        case LV_KEY_NEXT:
        case ' ':
            scroll_to(first_ + page);
            return true;
        case LV_KEY_HOME:
            scroll_to(0);
            return true;
        case LV_KEY_END:
            scroll_to(entries_.size());
            return true;
        default:
            return false;
    }
}

void HelpPopup::scroll_to(std::size_t first) {
    const std::size_t last_first = entries_.size() > kVisibleRows ? entries_.size() - kVisibleRows : 0;
    first = std::min(first, last_first);
    if (first != first_) {
        first_ = first;
        render_rows();
    }
}

void HelpPopup::render_rows() {
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const std::size_t index = first_ + i;
        if (index >= entries_.size()) {
            lv_obj_add_flag(rows_[i].row, LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_remove_flag(rows_[i].row, LV_OBJ_FLAG_HIDDEN);
        const auto& entry = entries_[index];
        if (is_heading(entry)) {
            lv_obj_add_flag(rows_[i].action, LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_width(rows_[i].key, kRowsWidth);
            lv_label_set_text(rows_[i].key, entry.action);
        } else {
            lv_obj_remove_flag(rows_[i].action, LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_width(rows_[i].key, kKeyWidth);
            lv_label_set_text(rows_[i].key, entry.key);
            lv_label_set_text(rows_[i].action, entry.action);
        }
    }

    const std::size_t total = entries_.size();
    const bool scrolls = total > kVisibleRows;
    if (scrolls) {
        const std::size_t last = std::min(total, first_ + kVisibleRows);
        const std::string text = i18n::tr("F/X scroll   ") + std::to_string(first_ + 1) + "-" + std::to_string(last) +
                                 i18n::tr(" of ") + std::to_string(total) + i18n::tr("   ESC close");
        lv_label_set_text(footer_, text.c_str());
        lv_obj_remove_flag(scroll_track_, LV_OBJ_FLAG_HIDDEN);
        const int32_t track = kRowHeight * static_cast<int32_t>(kVisibleRows);
        const int32_t thumb = std::max<int32_t>(10, track * static_cast<int32_t>(kVisibleRows) /
                                                         static_cast<int32_t>(total));
        const int32_t travel = track - thumb;
        const auto max_first = static_cast<int32_t>(total - kVisibleRows);
        lv_obj_set_height(scroll_thumb_, thumb);
        lv_obj_set_y(scroll_thumb_, travel * static_cast<int32_t>(first_) / max_first);
    } else {
        lv_label_set_text(footer_, i18n::tr("ESC close"));
        lv_obj_add_flag(scroll_track_, LV_OBJ_FLAG_HIDDEN);
    }
    apply_theme();
}

void HelpPopup::apply_theme() {
    if (!panel_) {
        return;
    }
    const auto colors = view::palette(view_model_.is_dark_mode());
    lv_obj_set_style_bg_color(panel_, colors.surface, 0);
    lv_obj_set_style_border_color(panel_, colors.border, 0);
    lv_obj_set_style_shadow_color(panel_, lv_color_black(), 0);
    lv_obj_set_style_text_color(title_, colors.text, 0);
    lv_obj_set_style_bg_color(page_badge_, colors.primary, 0);
    lv_obj_set_style_bg_opa(page_badge_, LV_OPA_20, 0);
    lv_obj_set_style_text_color(page_badge_, colors.primary, 0);
    lv_obj_set_style_text_color(footer_, colors.text_disabled, 0);
    lv_obj_set_style_bg_color(scroll_track_, colors.border, 0);
    lv_obj_set_style_bg_color(scroll_thumb_, colors.primary, 0);
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const std::size_t index = first_ + i;
        const bool heading = index < entries_.size() && is_heading(entries_[index]);
        lv_obj_set_style_text_color(rows_[i].key, heading ? colors.text_disabled : colors.primary, 0);
        lv_obj_set_style_text_color(rows_[i].action, colors.text, 0);
    }
}

void HelpPopup::backdrop_clicked_cb(lv_event_t* event) {
    auto* popup = static_cast<HelpPopup*>(lv_event_get_user_data(event));
    if (popup && lv_event_get_target(event) == popup->core_obj_) {
        popup->hide();
    }
}

void HelpPopup::theme_observer_cb(lv_observer_t* observer, lv_subject_t*) {
    auto* popup = static_cast<HelpPopup*>(lv_observer_get_user_data(observer));
    if (popup) {
        popup->apply_theme();
    }
}

} // namespace view::widgets
