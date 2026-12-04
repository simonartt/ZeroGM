/*
 * SPDX-License-Identifier: MIT
 *
 * Keyboard-driven scrollable list: icon, title, optional subtitle and badge
 * per row. Up/Down move, PgUp/PgDn jump a page, Home/End go to
 * the ends, Enter activates. Rows can also be clicked.
 */

#pragma once

#include "base_widget.h"
#include "i18n.h"
#include "base_viewmodel.h"

#include <functional>
#include <string>
#include <vector>

namespace app {
class AssetManager;
}

namespace view::widgets {

struct ListItem {
    std::string icon;      // Phosphor glyph, may be empty
    std::string title;
    std::string subtitle;  // optional second line
    std::string badge;     // optional short text on the right, e.g. "M1"
    bool dimmed{false};    // shown greyed, still selectable
};

class ListView : public BaseWidgets {
public:
    using IndexCallback = std::function<void(std::size_t index)>;

    ListView(lv_obj_t* parent, viewmodel::BaseViewModel& view_model, app::AssetManager& assets);

    void build() override;

    void set_items(std::vector<ListItem> items);
    const std::vector<ListItem>& items() const { return items_; }
    bool empty() const { return items_.empty(); }

    std::size_t selected() const { return selected_; }
    void set_selected(std::size_t index, bool animate = false);

    void set_empty_text(const std::string& text);
    void set_on_activate(IndexCallback callback) { on_activate_ = std::move(callback); }
    void set_on_selection_changed(IndexCallback callback) { on_selection_changed_ = std::move(callback); }

    // Returns true when the key was used.
    bool handle_key(uint32_t key);

private:
    void rebuild_rows();
    void apply_theme();
    void move_by(int delta);
    std::size_t rows_per_page() const;
    static void theme_cb(lv_observer_t* observer, lv_subject_t* subject);
    static void row_clicked_cb(lv_event_t* event);

    struct Row {
        lv_obj_t* obj{nullptr};
        lv_obj_t* icon{nullptr};
        lv_obj_t* title{nullptr};
        lv_obj_t* subtitle{nullptr};
        lv_obj_t* badge{nullptr};
    };

    viewmodel::BaseViewModel& view_model_;
    app::AssetManager& assets_;
    std::vector<ListItem> items_;
    std::vector<Row> rows_;
    lv_obj_t* empty_label_{nullptr};
    std::string empty_text_{i18n::tr("Nothing here yet")};
    std::size_t selected_{0};
    IndexCallback on_activate_;
    IndexCallback on_selection_changed_;
};

} // namespace view::widgets
