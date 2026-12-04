/*
 * SPDX-License-Identifier: MIT
 */

#include "text_prompt.h"

#include "asset_manager.h"
#include "bindings.h"
#include "theme.h"
#include "i18n.h"

namespace view::widgets {

TextPrompt::TextPrompt(lv_obj_t* parent, viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseWidgets(parent), view_model_(view_model), assets_(assets) {}

void TextPrompt::build() {
    if (core_obj_) {
        return;
    }
    core_obj_ = lv_obj_create(parent_);
    lv_obj_remove_style_all(core_obj_);
    lv_obj_add_flag(core_obj_, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_set_size(core_obj_, view::kScreenWidth, view::kScreenHeight);
    lv_obj_set_pos(core_obj_, 0, 0);
    lv_obj_set_style_bg_color(core_obj_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(core_obj_, LV_OPA_50, 0);
    lv_obj_add_flag(core_obj_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(core_obj_, LV_OBJ_FLAG_SCROLLABLE);

    panel_ = lv_obj_create(core_obj_);
    lv_obj_remove_style_all(panel_);
    lv_obj_set_width(panel_, 300);
    lv_obj_set_height(panel_, LV_SIZE_CONTENT);
    lv_obj_center(panel_);
    lv_obj_set_style_radius(panel_, 6, 0);
    lv_obj_set_style_bg_opa(panel_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(panel_, 1, 0);
    lv_obj_set_style_pad_all(panel_, 8, 0);
    lv_obj_set_style_pad_row(panel_, 6, 0);
    lv_obj_set_flex_flow(panel_, LV_FLEX_FLOW_COLUMN);
    lv_obj_clear_flag(panel_, LV_OBJ_FLAG_SCROLLABLE);

    title_ = lv_label_create(panel_);
    auto* title_font = assets_.load_standard_font(14);
    lv_obj_set_style_text_font(title_, title_font ? title_font : &lv_font_montserrat_14, 0);

    input_ = std::make_unique<TextInput>(panel_, view_model_, assets_, false);
    input_->build();

    hint_ = lv_label_create(panel_);
    auto* hint_font = assets_.load_standard_font(11, app::StandardFontWeight::Regular);
    lv_obj_set_style_text_font(hint_, hint_font ? hint_font : &lv_font_montserrat_12, 0);

    reactive::observe_obj(core_obj_, view_model_.dark_mode_subject(), theme_cb, this);
    apply_theme();
    lv_obj_add_flag(core_obj_, LV_OBJ_FLAG_HIDDEN);
}

void TextPrompt::open(const TextPromptOptions& options, DoneCallback on_done, std::function<void()> on_cancel) {
    if (!core_obj_) {
        build();
    }
    on_done_ = std::move(on_done);
    on_cancel_ = std::move(on_cancel);

    // Rebuild the input when switching between single and multi-line.
    if (!input_ || input_->multi_line() != options.multi_line) {
        input_ = std::make_unique<TextInput>(panel_, view_model_, assets_, options.multi_line);
        input_->build();
        lv_obj_move_to_index(input_->root(), 1);
    }
    input_->set_placeholder(options.placeholder);
    input_->set_max_length(options.max_length);
    input_->set_text(options.text);
    input_->set_focused(true);
    input_->set_on_submit([this](const std::string& text) {
        auto done = on_done_;
        close();
        if (done) {
            done(text);
        }
    });
    input_->set_on_cancel([this]() {
        auto cancel = on_cancel_;
        close();
        if (cancel) {
            cancel();
        }
    });

    lv_label_set_text(title_, options.title.c_str());
    lv_label_set_text(hint_, options.multi_line ? i18n::tr("TAB Save    ENTER New line    ESC Cancel")
                                                : i18n::tr("ENTER Save    ESC Cancel"));
    apply_theme();
    lv_obj_move_foreground(core_obj_);
    lv_obj_remove_flag(core_obj_, LV_OBJ_FLAG_HIDDEN);
}

void TextPrompt::close() {
    if (core_obj_) {
        lv_obj_add_flag(core_obj_, LV_OBJ_FLAG_HIDDEN);
    }
    if (input_) {
        input_->set_focused(false);
    }
}

bool TextPrompt::is_open() const {
    return core_obj_ && !lv_obj_has_flag(core_obj_, LV_OBJ_FLAG_HIDDEN);
}

bool TextPrompt::handle_key(uint32_t key) {
    if (!is_open()) {
        return false;
    }
    if (input_) {
        input_->handle_key(key);
    }
    return true;
}

void TextPrompt::apply_theme() {
    const auto colors = view::palette(view_model_.is_dark_mode());
    lv_obj_set_style_bg_color(panel_, colors.surface, 0);
    lv_obj_set_style_border_color(panel_, colors.border, 0);
    lv_obj_set_style_text_color(title_, colors.text, 0);
    lv_obj_set_style_text_color(hint_, colors.primary, 0);
}

void TextPrompt::theme_cb(lv_observer_t* observer, lv_subject_t*) {
    auto* prompt = static_cast<TextPrompt*>(lv_observer_get_user_data(observer));
    if (prompt) {
        prompt->apply_theme();
    }
}

} // namespace view::widgets
