/*
 * SPDX-License-Identifier: MIT
 *
 * M4 campaign hub. One clean screen at a time, ESC goes back one step:
 *
 *   Hub (six entry types as tiles)
 *     -> List of entries of a type -> Entry (read view)
 *          -> Edit (fields, tags, notes)   -> note editor / text prompt / picker
 *          -> Links (both directions)      -> picker to add one
 *     -> Search (live, all entries)
 *     -> Session log (quick timestamped notes)
 *     -> Campaigns (switch, new, rename, delete, export) -> Import
 *   H on any of them opens the full guide.
 *
 * The campaign is loaded when the screen opens and saved after every change.
 */

#pragma once

#include "base_screen.h"
#include "campaign.h"
#include "detail_view.h"
#include "list_view.h"
#include "note_editor.h"
#include "text_input.h"
#include "text_prompt.h"
#include "toast.h"
#include "i18n.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace screen {

class CampaignScreen : public BaseScreen {
public:
    CampaignScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets, services::Services& services);
    ~CampaignScreen() override;

    bool handle_key(uint32_t key, bool long_pressed) override;
    bool text_entry_active() const override;
    view::KeyHints hints() const override;
    view::KeyHints help() const override;
    std::string help_badge() const override { return tr(i18n::tr("CAMPAIGN")); }

private:
    using EntryType = model::campaign::EntryType;
    using Entry = model::campaign::Entry;

    enum class Mode { Hub, List, Entry, Edit, Links, Search, Log, Campaigns, Import, Picker, Help };

    struct View {
        Mode mode{Mode::Hub};
        EntryType type{EntryType::Npc};
        std::string entry_id;
        std::size_t selected{0};
    };

    // Rows of list-like modes, so key handlers know what a row is.
    enum class RowKind { Entry, Field, Tags, Notes, Links, LogLines, Rename, Link, Campaign, File, LogLine, NewEntry, ClearField, UseText };
    struct Row {
        RowKind kind{RowKind::Entry};
        std::string id;          // entry / campaign id, field key
        std::size_t index{0};    // link, log line or file index
    };

    struct Picker {
        std::string title;
        std::optional<EntryType> prefer;      // offered first, and the type "new" creates
        std::string exclude_id;               // the entry being edited
        bool allow_clear{false};
        std::function<void(const Entry& picked)> on_pick;
        std::function<void()> on_clear;
        std::function<void()> on_cancel;
        std::function<void(const std::string& text)> on_text;   // use the typed text as is
    };

    void build_content(lv_obj_t* content) override;
    void build_hub(lv_obj_t* parent);
    void build_card(lv_obj_t* parent);

    // Navigation
    View& top() { return stack_.back(); }
    const View& top() const { return stack_.back(); }
    void push(View view);
    void pop();
    void replace_top(View view);
    void render();
    void remember_selection();

    void render_hub();
    void render_list();
    void render_entry();
    void render_edit();
    void render_links();
    void render_search();
    void render_log();
    void render_campaigns();
    void render_import();
    void render_picker();
    void render_help();
    void show_parts(bool header, bool list, bool input, bool card, bool hub, bool guide);
    void set_header(const std::string& text, const std::string& badge);
    void set_list(std::vector<view::widgets::ListItem> items, std::vector<Row> rows, const std::string& empty_text);
    void focus_input(bool focused);

    // Keys per mode
    bool key_hub(uint32_t key, char c);
    bool key_list(uint32_t key, char c);
    bool key_entry(uint32_t key, char c);
    bool key_edit(uint32_t key, char c);
    bool key_links(uint32_t key, char c);
    bool key_search(uint32_t key);
    bool key_log(uint32_t key, char c);
    bool key_campaigns(uint32_t key, char c);
    bool key_import(uint32_t key, char c);
    bool key_picker(uint32_t key);
    bool common_key(char c);

    // Actions
    void open_entry(const std::string& id);
    void new_entry(EntryType type);
    void edit_row(const Row& row);
    void edit_notes(const std::string& id);
    void edit_field(const std::string& id, const std::string& key);
    void edit_tags(const std::string& id);
    void rename_entry(const std::string& id);
    void delete_entry(const std::string& id);
    void step_entry(int delta);
    void open_picker(Picker picker, const std::string& query = "");
    void picker_choose();
    void open_log(const std::string& session_id);
    void add_log_line(const std::string& text);
    void edit_log_line(std::size_t index);
    void open_search();
    void switch_campaign(const std::string& id);
    void new_campaign();
    void rename_campaign(const std::string& id);
    void delete_campaign(const std::string& id);
    void export_campaign(const std::string& id);
    void import_file(std::size_t index);

    void prompt(const std::string& title, const std::string& text, const std::string& placeholder,
                std::function<void(const std::string&)> done, uint32_t max_length = 120);
    void save();
    void message(const std::string& text, view::widgets::ToastTone tone = view::widgets::ToastTone::Default);
    bool confirm(const std::string& what);
    std::string entry_summary(const Entry& entry) const;
    std::size_t row_index() const;
    const Row* selected_row() const;
    Entry* current_entry();

    void apply_theme();
    void apply_hub_theme();
    static void theme_cb(lv_observer_t* observer, lv_subject_t* subject);

    model::campaign::CampaignStore store_;
    model::campaign::Campaign campaign_;
    std::vector<View> stack_;
    std::vector<Row> rows_;
    std::vector<model::campaign::ImportFile> import_files_;
    std::optional<Picker> picker_;
    std::vector<const Entry*> picker_entries_;
    std::string search_query_;
    std::string picker_query_;
    std::string log_session_;
    bool log_list_focus_{false};
    std::size_t hub_selected_{0};
    std::size_t rendered_depth_{0};
    Mode rendered_mode_{Mode::Hub};

    // Widgets
    lv_obj_t* header_{nullptr};
    lv_obj_t* header_badge_{nullptr};
    std::unique_ptr<view::widgets::ListView> list_;
    std::unique_ptr<view::widgets::TextInput> input_;
    std::unique_ptr<view::widgets::DetailView> guide_;
    std::unique_ptr<view::widgets::Toast> toast_;
    std::unique_ptr<view::widgets::TextPrompt> prompt_;
    std::unique_ptr<view::widgets::NoteEditor> editor_;

    lv_obj_t* hub_{nullptr};
    struct Tile {
        lv_obj_t* obj{nullptr};
        lv_obj_t* icon{nullptr};
        lv_obj_t* name{nullptr};
        lv_obj_t* count{nullptr};
        lv_obj_t* key{nullptr};
    };
    std::vector<Tile> tiles_;

    lv_obj_t* card_{nullptr};
    lv_obj_t* card_title_{nullptr};
    lv_obj_t* card_badge_{nullptr};
    lv_obj_t* card_body_{nullptr};
    lv_obj_t* card_footer_{nullptr};

    std::string pending_confirm_;
    uint32_t pending_confirm_at_{0};
};

} // namespace screen
