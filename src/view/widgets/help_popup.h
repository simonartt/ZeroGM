/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "base_widget.h"
#include "keys.h"
#include "i18n.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace app {
class AssetManager;
}

namespace viewmodel {
class BaseViewModel;
}

namespace view::widgets {

class HelpPopup : public BaseWidgets {
public:
    HelpPopup(lv_obj_t* parent,
              viewmodel::BaseViewModel& view_model,
              app::AssetManager& assets);

    void build() override;
    // Shows every key for the current screen, with a short badge such as tr(i18n::tr("DICE")).
    // Five rows fit at once; F/X (or the arrows) scroll, Fn+L / Fn+M page.
    // A row with an empty key is drawn as a section heading. The keys that
    // work everywhere are added at the end.
    void show(const std::string& badge, const KeyHints& rows);
    void hide();
    bool visible() const;
    // Keys while the popup is open. Returns true when the key scrolled.
    bool handle_key(uint32_t key);

    static constexpr std::size_t kVisibleRows = 5;

private:
    struct RowWidgets {
        lv_obj_t* row{nullptr};
        lv_obj_t* key{nullptr};
        lv_obj_t* action{nullptr};
    };

    void render_rows();
    void scroll_to(std::size_t first);
    void apply_theme();
    static void backdrop_clicked_cb(lv_event_t* event);
    static void theme_observer_cb(lv_observer_t* observer, lv_subject_t* subject);

    viewmodel::BaseViewModel& view_model_;
    app::AssetManager& assets_;
    lv_obj_t* panel_{nullptr};
    lv_obj_t* title_{nullptr};
    lv_obj_t* page_badge_{nullptr};
    lv_obj_t* footer_{nullptr};
    lv_obj_t* scroll_track_{nullptr};
    lv_obj_t* scroll_thumb_{nullptr};
    std::array<RowWidgets, kVisibleRows> rows_{};
    KeyHints entries_;
    std::size_t first_{0};
};

} // namespace view::widgets
