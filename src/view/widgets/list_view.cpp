/*
 * SPDX-License-Identifier: MIT
 */

#include "list_view.h"

#include "asset_manager.h"
#include "bindings.h"
#include "keys.h"
#include "theme.h"

#include <algorithm>

namespace view::widgets {
namespace {

constexpr int32_t kRowHeightTwoLine = 34;
constexpr int32_t kRowHeightOneLine = 24;

const lv_font_t* or_default(const lv_font_t* font, const lv_font_t* fallback) {
    return font ? font : fallback;
}

} // namespace

ListView::ListView(lv_obj_t* parent, viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseWidgets(parent), view_model_(view_model), assets_(assets) {}

void ListView::build() {
    if (core_obj_) {
        return;
    }
    core_obj_ = lv_obj_create(parent_);
    lv_obj_remove_style_all(core_obj_);
    lv_obj_set_size(core_obj_, LV_PCT(100), LV_PCT(100));
    lv_obj_set_flex_flow(core_obj_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_hor(core_obj_, 2, 0);
    lv_obj_set_style_pad_ver(core_obj_, 0, 0);
    lv_obj_set_style_pad_row(core_obj_, 1, 0);
    lv_obj_set_scroll_dir(core_obj_, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(core_obj_, LV_SCROLLBAR_MODE_AUTO);

    empty_label_ = lv_label_create(core_obj_);
    lv_obj_add_flag(empty_label_, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_set_width(empty_label_, LV_PCT(92));
    lv_label_set_long_mode(empty_label_, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(empty_label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(empty_label_);
    lv_obj_set_style_text_font(empty_label_,
                               or_default(assets_.load_standard_font(12, app::StandardFontWeight::Regular),
                                          &lv_font_montserrat_12),
                               0);
    lv_label_set_text(empty_label_, empty_text_.c_str());

    reactive::observe_obj(core_obj_, view_model_.dark_mode_subject(), theme_cb, this);
    rebuild_rows();
}

void ListView::set_items(std::vector<ListItem> items) {
    items_ = std::move(items);
    if (selected_ >= items_.size()) {
        selected_ = items_.empty() ? 0 : items_.size() - 1;
    }
    rebuild_rows();
}

void ListView::set_empty_text(const std::string& text) {
    empty_text_ = text;
    if (empty_label_) {
        lv_label_set_text(empty_label_, empty_text_.c_str());
    }
}

void ListView::rebuild_rows() {
    if (!core_obj_) {
        return;
    }
    for (auto& row : rows_) {
        lv_obj_delete(row.obj);
    }
    rows_.clear();

    const bool two_line = std::any_of(items_.begin(), items_.end(), [](const ListItem& item) {
        return !item.subtitle.empty();
    });
    const auto* title_font = or_default(assets_.load_standard_font(12), &lv_font_montserrat_14);
    const auto* subtitle_font =
        or_default(assets_.load_standard_font(10, app::StandardFontWeight::Regular), &lv_font_montserrat_12);
    const auto* badge_font = or_default(assets_.load_standard_font(11), &lv_font_montserrat_12);
    const auto* icon_font = or_default(assets_.load_font("Phosphor-Fill.ttf", 20), &lv_font_montserrat_14);

    // CJK fonts have much taller line boxes than the Latin fallback (about 1.45
    // em against 1.2), so both the row height and the two label positions come
    // from the real font metrics instead of the fixed constants above.
    const int32_t title_line = lv_font_get_line_height(title_font);
    const int32_t subtitle_line = lv_font_get_line_height(subtitle_font);
    const int32_t two_line_height = std::max(kRowHeightTwoLine, title_line + subtitle_line + 2);
    const int32_t one_line_height = std::max(kRowHeightOneLine, title_line + 6);

    for (std::size_t i = 0; i < items_.size(); ++i) {
        const auto& item = items_[i];
        Row row;
        row.obj = lv_obj_create(core_obj_);
        lv_obj_remove_style_all(row.obj);
        lv_obj_set_size(row.obj, LV_PCT(100), two_line ? two_line_height : one_line_height);
        lv_obj_set_style_radius(row.obj, 4, 0);
        lv_obj_set_style_pad_hor(row.obj, 6, 0);
        lv_obj_clear_flag(row.obj, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(row.obj, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_user_data(row.obj, reinterpret_cast<void*>(i));
        lv_obj_add_event_cb(row.obj, row_clicked_cb, LV_EVENT_CLICKED, this);

        int32_t text_x = 0;
        if (!item.icon.empty()) {
            row.icon = lv_label_create(row.obj);
            lv_label_set_text(row.icon, item.icon.c_str());
            lv_obj_set_style_text_font(row.icon, icon_font, 0);
            lv_obj_align(row.icon, LV_ALIGN_LEFT_MID, 0, 0);
            text_x = 28;
        }

        int32_t badge_width = 0;
        if (!item.badge.empty()) {
            row.badge = lv_label_create(row.obj);
            lv_label_set_text(row.badge, item.badge.c_str());
            lv_obj_set_style_text_font(row.badge, badge_font, 0);
            lv_obj_set_style_pad_hor(row.badge, 4, 0);
            lv_obj_set_style_pad_ver(row.badge, 1, 0);
            lv_obj_set_style_radius(row.badge, 3, 0);
            lv_obj_align(row.badge, LV_ALIGN_RIGHT_MID, 0, 0);
            badge_width = 36;
        }

        row.title = lv_label_create(row.obj);
        lv_label_set_text(row.title, item.title.c_str());
        lv_label_set_long_mode(row.title, LV_LABEL_LONG_DOT);
        lv_obj_set_width(row.title, view::kScreenWidth - 24 - text_x - badge_width);
        lv_obj_set_style_text_font(row.title, title_font, 0);
        // One line only: a fixed height makes LONG_DOT cut instead of wrap.
        lv_obj_set_height(row.title, lv_font_get_line_height(title_font));

        if (two_line) {
            lv_obj_align(row.title, LV_ALIGN_TOP_LEFT, text_x, 1);
            row.subtitle = lv_label_create(row.obj);
            lv_label_set_text(row.subtitle, item.subtitle.c_str());
            lv_label_set_long_mode(row.subtitle, LV_LABEL_LONG_DOT);
            lv_obj_set_width(row.subtitle, view::kScreenWidth - 24 - text_x - badge_width);
            lv_obj_set_style_text_font(row.subtitle, subtitle_font, 0);
            lv_obj_set_height(row.subtitle, subtitle_line);
            // Directly under the title's line box: no overlap whatever the font.
            lv_obj_align(row.subtitle, LV_ALIGN_TOP_LEFT, text_x, 1 + title_line);
        }
        else {
            lv_obj_align(row.title, LV_ALIGN_LEFT_MID, text_x, 0);
        }
        rows_.push_back(row);
    }

    if (items_.empty()) {
        lv_obj_remove_flag(empty_label_, LV_OBJ_FLAG_HIDDEN);
    }
    else {
        lv_obj_add_flag(empty_label_, LV_OBJ_FLAG_HIDDEN);
    }
    apply_theme();
    set_selected(selected_, false);
}

void ListView::apply_theme() {
    if (!core_obj_) {
        return;
    }
    const auto colors = view::palette(view_model_.is_dark_mode());
    lv_obj_set_style_text_color(empty_label_, colors.text, 0);
    lv_obj_set_style_text_opa(empty_label_, LV_OPA_60, 0);

    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const auto& row = rows_[i];
        const bool is_selected = i == selected_;
        const lv_opa_t text_opa = items_[i].dimmed && !is_selected ? LV_OPA_60 : LV_OPA_COVER;

        lv_obj_set_style_bg_color(row.obj, colors.primary, 0);
        lv_obj_set_style_bg_opa(row.obj, is_selected ? LV_OPA_20 : LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_side(row.obj, LV_BORDER_SIDE_LEFT, 0);
        lv_obj_set_style_border_color(row.obj, colors.primary, 0);
        lv_obj_set_style_border_width(row.obj, is_selected ? 3 : 0, 0);

        if (row.icon) {
            lv_obj_set_style_text_color(row.icon, is_selected ? colors.primary : colors.text, 0);
            lv_obj_set_style_text_opa(row.icon, text_opa, 0);
        }
        lv_obj_set_style_text_color(row.title, colors.text, 0);
        lv_obj_set_style_text_opa(row.title, text_opa, 0);
        if (row.subtitle) {
            lv_obj_set_style_text_color(row.subtitle, colors.text, 0);
            lv_obj_set_style_text_opa(row.subtitle, LV_OPA_80, 0);
        }
        if (row.badge) {
            lv_obj_set_style_text_color(row.badge, colors.text, 0);
            lv_obj_set_style_text_opa(row.badge, LV_OPA_70, 0);
            lv_obj_set_style_bg_color(row.badge, colors.border, 0);
            lv_obj_set_style_bg_opa(row.badge, LV_OPA_COVER, 0);
        }
    }
}

void ListView::set_selected(std::size_t index, bool animate) {
    if (items_.empty()) {
        selected_ = 0;
        return;
    }
    index = std::min(index, items_.size() - 1);
    const bool changed = index != selected_;
    selected_ = index;
    apply_theme();
    if (selected_ < rows_.size()) {
        lv_obj_update_layout(core_obj_);
        lv_obj_scroll_to_view(rows_[selected_].obj, animate ? LV_ANIM_ON : LV_ANIM_OFF);
    }
    if (changed && on_selection_changed_) {
        on_selection_changed_(selected_);
    }
}

std::size_t ListView::rows_per_page() const {
    if (rows_.empty() || !core_obj_) {
        return 1;
    }
    const int32_t row_height = lv_obj_get_height(rows_.front().obj) + 1;
    const int32_t visible = lv_obj_get_content_height(core_obj_);
    return static_cast<std::size_t>(std::max<int32_t>(1, visible / std::max<int32_t>(1, row_height)));
}

void ListView::move_by(int delta) {
    if (items_.empty()) {
        return;
    }
    const auto count = static_cast<int>(items_.size());
    int next = static_cast<int>(selected_) + delta;
    next = std::clamp(next, 0, count - 1);
    set_selected(static_cast<std::size_t>(next), true);
}

bool ListView::handle_key(uint32_t key) {
    if (keys::is_up(key)) {
        // Wrap from the top to the bottom for quick access on short lists.
        if (selected_ == 0 && !items_.empty()) {
            set_selected(items_.size() - 1, true);
        }
        else {
            move_by(-1);
        }
        return true;
    }
    if (keys::is_down(key)) {
        if (!items_.empty() && selected_ + 1 >= items_.size()) {
            set_selected(0, true);
        }
        else {
            move_by(1);
        }
        return true;
    }
    if (keys::is_page_up(key)) {
        move_by(-static_cast<int>(rows_per_page()));
        return true;
    }
    if (keys::is_page_down(key)) {
        move_by(static_cast<int>(rows_per_page()));
        return true;
    }
    if (key == LV_KEY_HOME) {
        set_selected(0, true);
        return true;
    }
    if (key == LV_KEY_END) {
        if (!items_.empty()) {
            set_selected(items_.size() - 1, true);
        }
        return true;
    }
    if (keys::is_enter(key)) {
        if (!items_.empty() && on_activate_) {
            on_activate_(selected_);
        }
        return true;
    }
    return false;
}

void ListView::theme_cb(lv_observer_t* observer, lv_subject_t*) {
    auto* list = static_cast<ListView*>(lv_observer_get_user_data(observer));
    if (list) {
        list->apply_theme();
    }
}

void ListView::row_clicked_cb(lv_event_t* event) {
    auto* list = static_cast<ListView*>(lv_event_get_user_data(event));
    auto* row = static_cast<lv_obj_t*>(lv_event_get_current_target(event));
    if (!list || !row) {
        return;
    }
    const auto index = reinterpret_cast<std::size_t>(lv_obj_get_user_data(row));
    list->set_selected(index, true);
    if (list->on_activate_) {
        list->on_activate_(index);
    }
}

} // namespace view::widgets
