/*
 * SPDX-License-Identifier: MIT
 *
 * Campaign hub: building the widgets and drawing each view. Keys and
 * actions are in campaign_screen_keys.cpp.
 */

#include "campaign_screen.h"

#include "asset_manager.h"
#include "bindings.h"
#include "campaign_screen_util.h"
#include "logger.h"
#include "table_tools.h"
#include "theme.h"
#include "ui_const.h"
#include "i18n.h"

#include <algorithm>

namespace screen {
namespace {

using namespace campaign_ui;
using model::campaign::EntryType;
using model::campaign::FieldKind;
using view::widgets::ListItem;

constexpr int32_t kPad = 4;
constexpr int32_t kContentHeight = 110;
constexpr int32_t kListY = 22;
constexpr int32_t kInputHeight = 24;
constexpr int32_t kInputListY = 27;
constexpr int32_t kTileWidth = 100;
constexpr int32_t kTileHeight = 41;
constexpr int32_t kTileGap = 5;
constexpr int32_t kTilesY = 22;

const char* kGuide =
    i18n::tr("Notes for your campaign, by type: characters, NPCs, locations, factions, dungeons "
    "and sessions. ESC goes back one step. Everything is saved as you go.\n"
    "\n"
    "HUB\n"
    "F X Z C or 1 to 6  -  choose / open a type\n"
    "N  -  new entry of the chosen type\n"
    "S or /  -  search everything\n"
    "L  -  session log (quick notes during play)\n"
    "P  -  campaigns: switch, new, rename, export, import\n"
    "\n"
    "LIST OF ENTRIES\n"
    "ENTER open, N new, BKSP twice deletes\n"
    "\n"
    "ENTRY\n"
    "E  -  edit: name, fields, tags, notes\n"
    "N  -  write notes (opens the editor)\n"
    "L  -  links to and from other entries\n"
    "T  tags,  R  rename,  Z / C  previous / next entry\n"
    "BKSP twice  -  delete the entry\n"
    "\n"
    "WRITING NOTES\n"
    "Type as usual; ENTER starts a new line. Fn+F/X/Z/C move the cursor, Fn+K and "
    "Fn+N jump to the start and end of the line (press again for the whole note), "
    "Fn+L pages up, Fn+BKSP deletes forward. TAB saves. ESC closes; if you changed "
    "something, ESC twice throws the changes away.\n"
    "Type [[ to link another entry: pick it from the list and its name is put in as "
    "[[Name]]. Linked entries show up under L on both entries.\n"
    "\n"
    "LINK FIELDS\n"
    "Fields such as Faction or Location link to another entry. ENTER on one opens a "
    "list: type to narrow it, Fn+F/X to move, ENTER to pick. If nothing fits, the "
    "last row makes a new entry with the name you typed.\n"
    "\n"
    "SEARCH\n"
    "Type words; all of them must match a name, field, tag, note or log line. "
    "#word finds tags. Fn+F/X choose a result, ENTER opens it. With nothing typed "
    "you see the entries you changed last.\n"
    "\n"
    "SESSION LOG\n"
    "Type a note and press ENTER: it gets the time and goes into the running "
    "session. If no session is running, the first note starts the next one "
    "(Session 1, 2, ...). TAB or Fn+X moves to the lines: E edits one, BKSP twice "
    "deletes it, D twice ends the session. In the roll tables, S saves a result "
    "to the log.\n"
    "\n"
    "CAMPAIGNS, EXPORT AND IMPORT\n"
    "P lists your campaigns: ENTER opens one, N new, R rename, BKSP twice deletes "
    "(the file is kept in campaigns/deleted). E exports the chosen campaign as "
    "Markdown (.md, easy to read and edit on a computer) and JSON (full backup) "
    "into the export folder. I imports .md or .json files from the import folder; "
    "a file with the id of an existing campaign replaces it after you confirm.");

const lv_font_t* or_default(const lv_font_t* font, const lv_font_t* fallback) {
    return font ? font : fallback;
}

} // namespace

CampaignScreen::CampaignScreen(viewmodel::BaseViewModel& view_model,
                               app::AssetManager& assets,
                               services::Services& services)
    : BaseScreen(view_model, assets, services), store_(services.store) {
    campaign_ = store_.open_current(model::table::wall_clock_now(), services.random);
    stack_.push_back(View{});
    init();
}

CampaignScreen::~CampaignScreen() = default;

// ---------------------------------------------------------------------------
// Building

void CampaignScreen::build_content(lv_obj_t* content) {
    const auto* bold12 = or_default(assets().load_standard_font(12), &lv_font_montserrat_12);
    const auto* bold11 = or_default(assets().load_standard_font(11), &lv_font_montserrat_10);

    header_ = lv_label_create(content);
    lv_obj_set_width(header_, 200);
    lv_label_set_long_mode(header_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(header_, bold12, 0);
    lv_obj_set_pos(header_, kPad + 4, 4);

    header_badge_ = lv_label_create(content);
    lv_obj_set_width(header_badge_, 104);
    lv_label_set_long_mode(header_badge_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(header_badge_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_font(header_badge_, bold11, 0);
    lv_obj_set_pos(header_badge_, view::kScreenWidth - 104 - kPad - 4, 5);

    build_hub(content);

    list_ = std::make_unique<view::widgets::ListView>(content, view_model(), assets());
    list_->build();
    lv_obj_set_size(list_->root(), LV_PCT(100), kContentHeight - kListY);
    lv_obj_set_pos(list_->root(), 0, kListY);

    input_ = std::make_unique<view::widgets::TextInput>(content, view_model(), assets(), false);
    input_->build();
    lv_obj_set_width(input_->root(), view::kScreenWidth);
    input_->set_height(kInputHeight);
    lv_obj_set_pos(input_->root(), 0, 2);
    input_->set_max_length(200);
    input_->set_on_change([this](const std::string& text) {
        if (top().mode == Mode::Search) {
            search_query_ = text;
            top().selected = 0;
            render_search();
        } else if (top().mode == Mode::Picker) {
            picker_query_ = text;
            top().selected = 0;
            render_picker();
        }
    });

    build_card(content);

    guide_ = std::make_unique<view::widgets::DetailView>(content, view_model(), assets());
    guide_->build();

    auto* screen_root = lv_obj_get_screen(content);
    editor_ = std::make_unique<view::widgets::NoteEditor>(screen_root, view_model(), assets());
    editor_->build();
    prompt_ = std::make_unique<view::widgets::TextPrompt>(screen_root, view_model(), assets());
    prompt_->build();
    toast_ = std::make_unique<view::widgets::Toast>(screen_root, view_model(), assets());
    toast_->build();

    reactive::observe_obj(header_, view_model().dark_mode_subject(), theme_cb, this);
    render();
}

void CampaignScreen::build_hub(lv_obj_t* parent) {
    const auto* bold12 = or_default(assets().load_standard_font(12), &lv_font_montserrat_12);
    const auto* small = or_default(assets().load_standard_font(11, app::StandardFontWeight::Regular),
                                   &lv_font_montserrat_10);
    const auto* icon_font = or_default(assets().load_font("Phosphor-Fill.ttf", 20), &lv_font_montserrat_14);

    hub_ = lv_obj_create(parent);
    lv_obj_remove_style_all(hub_);
    lv_obj_set_size(hub_, LV_PCT(100), kContentHeight - kTilesY);
    lv_obj_set_pos(hub_, 0, kTilesY);
    lv_obj_clear_flag(hub_, LV_OBJ_FLAG_SCROLLABLE);

    const auto& types = model::campaign::all_types();
    for (std::size_t i = 0; i < types.size(); ++i) {
        Tile tile;
        tile.obj = lv_obj_create(hub_);
        lv_obj_remove_style_all(tile.obj);
        lv_obj_set_size(tile.obj, kTileWidth, kTileHeight);
        const int32_t col = static_cast<int32_t>(i % 3);
        const int32_t row = static_cast<int32_t>(i / 3);
        lv_obj_set_pos(tile.obj, kPad + 1 + col * (kTileWidth + kTileGap), row * (kTileHeight + kTileGap));
        lv_obj_set_style_radius(tile.obj, 6, 0);
        lv_obj_set_style_bg_opa(tile.obj, LV_OPA_COVER, 0);
        lv_obj_clear_flag(tile.obj, LV_OBJ_FLAG_SCROLLABLE);

        tile.icon = lv_label_create(tile.obj);
        lv_label_set_text(tile.icon, type_icon(types[i]));
        lv_obj_set_style_text_font(tile.icon, icon_font, 0);
        lv_obj_align(tile.icon, LV_ALIGN_LEFT_MID, 6, 0);

        tile.name = lv_label_create(tile.obj);
        lv_label_set_text(tile.name, i18n::tr(model::campaign::type_plural(types[i])));
        lv_obj_set_style_text_font(tile.name, bold12, 0);
        lv_obj_set_pos(tile.name, 32, 5);

        tile.count = lv_label_create(tile.obj);
        lv_obj_set_width(tile.count, kTileWidth - 48);
        lv_label_set_long_mode(tile.count, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(tile.count, small, 0);
        lv_obj_set_pos(tile.count, 32, 22);

        tile.key = lv_label_create(tile.obj);
        lv_label_set_text(tile.key, std::to_string(i + 1).c_str());
        lv_obj_set_style_text_font(tile.key, small, 0);
        lv_obj_align(tile.key, LV_ALIGN_BOTTOM_RIGHT, -6, -4);
        tiles_.push_back(tile);
    }
}

void CampaignScreen::build_card(lv_obj_t* parent) {
    const auto* bold14 = or_default(assets().load_standard_font(14), &lv_font_montserrat_14);
    const auto* bold11 = or_default(assets().load_standard_font(11), &lv_font_montserrat_10);
    const auto* small = or_default(assets().load_standard_font(10, app::StandardFontWeight::Regular),
                                   &lv_font_montserrat_10);

    card_ = lv_obj_create(parent);
    lv_obj_remove_style_all(card_);
    lv_obj_set_size(card_, LV_PCT(100), kContentHeight);
    lv_obj_clear_flag(card_, LV_OBJ_FLAG_SCROLLABLE);

    card_title_ = lv_label_create(card_);
    lv_obj_set_width(card_title_, 230);
    lv_label_set_long_mode(card_title_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(card_title_, bold14, 0);
    lv_obj_set_pos(card_title_, kPad + 4, 2);

    card_badge_ = lv_label_create(card_);
    lv_obj_set_width(card_badge_, 76);
    lv_label_set_long_mode(card_badge_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(card_badge_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_font(card_badge_, bold11, 0);
    lv_obj_set_pos(card_badge_, view::kScreenWidth - 76 - kPad - 4, 5);

    card_body_ = lv_obj_create(card_);
    lv_obj_remove_style_all(card_body_);
    lv_obj_set_pos(card_body_, kPad, 21);
    lv_obj_set_size(card_body_, view::kScreenWidth - 2 * kPad, 75);
    lv_obj_set_style_radius(card_body_, 6, 0);
    lv_obj_set_style_bg_opa(card_body_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(card_body_, 1, 0);
    lv_obj_set_style_pad_hor(card_body_, 7, 0);
    lv_obj_set_style_pad_ver(card_body_, 4, 0);
    lv_obj_set_style_pad_row(card_body_, 1, 0);
    lv_obj_set_flex_flow(card_body_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(card_body_, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(card_body_, LV_SCROLLBAR_MODE_AUTO);

    card_footer_ = lv_label_create(card_);
    lv_obj_set_width(card_footer_, view::kScreenWidth - 2 * kPad - 8);
    lv_label_set_long_mode(card_footer_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(card_footer_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_font(card_footer_, small, 0);
    lv_obj_set_pos(card_footer_, kPad + 4, 98);
}

// ---------------------------------------------------------------------------
// Navigation

void CampaignScreen::remember_selection() {
    if (stack_.empty()) {
        return;
    }
    if (top().mode == Mode::Hub) {
        top().selected = hub_selected_;
    } else if (list_ && !lv_obj_has_flag(list_->root(), LV_OBJ_FLAG_HIDDEN)) {
        top().selected = list_->selected();
    }
}

void CampaignScreen::push(View next) {
    remember_selection();
    stack_.push_back(std::move(next));
    pending_confirm_.clear();
    render();
}

void CampaignScreen::pop() {
    pending_confirm_.clear();
    if (stack_.size() > 1) {
        stack_.pop_back();
    }
    render();
}

void CampaignScreen::replace_top(View next) {
    stack_.back() = std::move(next);
    pending_confirm_.clear();
    render();
}

void CampaignScreen::render() {
    // Redrawing the same view (after an edit): keep the row the user is on.
    if (rendered_depth_ == stack_.size() && rendered_mode_ == top().mode) {
        remember_selection();
    }
    rendered_depth_ = stack_.size();
    rendered_mode_ = top().mode;
    switch (top().mode) {
        case Mode::Hub: render_hub(); break;
        case Mode::List: render_list(); break;
        case Mode::Entry: render_entry(); break;
        case Mode::Edit: render_edit(); break;
        case Mode::Links: render_links(); break;
        case Mode::Search: render_search(); break;
        case Mode::Log: render_log(); break;
        case Mode::Campaigns: render_campaigns(); break;
        case Mode::Import: render_import(); break;
        case Mode::Picker: render_picker(); break;
        case Mode::Help: render_help(); break;
    }
    apply_theme();
    refresh_hints();
}

void CampaignScreen::show_parts(bool header, bool list, bool input, bool card, bool hub, bool guide) {
    show(header_, header);
    show(header_badge_, header);
    show(list_->root(), list);
    show(input_->root(), input);
    show(card_, card);
    show(hub_, hub);
    show(guide_->root(), guide);
    focus_input(input);
    if (list) {
        const int32_t y = input ? kInputListY : kListY;
        lv_obj_set_pos(list_->root(), 0, y);
        lv_obj_set_height(list_->root(), kContentHeight - y);
    }
}

void CampaignScreen::focus_input(bool focused) {
    if (input_) {
        input_->set_focused(focused);
    }
}

void CampaignScreen::set_header(const std::string& text, const std::string& badge) {
    set_label(header_, text);
    set_label(header_badge_, badge);
}

void CampaignScreen::set_list(std::vector<ListItem> items, std::vector<Row> rows, const std::string& empty_text) {
    rows_ = std::move(rows);
    list_->set_empty_text(empty_text);
    list_->set_items(std::move(items));
    const auto count = rows_.size();
    list_->set_selected(count == 0 ? 0 : std::min(top().selected, count - 1));
}

// ---------------------------------------------------------------------------
// Views

void CampaignScreen::render_hub() {
    show_parts(true, false, false, false, true, false);
    const auto* session = campaign_.running_session();
    set_header(campaign_.name, session ? session->name + i18n::tr(" running") : std::string());
    hub_selected_ = std::min<std::size_t>(top().selected, tiles_.size() - 1);
    const auto& types = model::campaign::all_types();
    for (std::size_t i = 0; i < tiles_.size(); ++i) {
        const auto type = types[i];
        const auto count = campaign_.count(type);
        std::string text = count == 0 ? i18n::tr("none yet") : std::to_string(count);
        if (type == EntryType::Session && session) {
            text += i18n::tr(", 1 live");
        }
        set_label(tiles_[i].count, text);
    }
    apply_hub_theme();
}

void CampaignScreen::render_list() {
    show_parts(true, true, false, false, false, false);
    const auto type = top().type;
    std::vector<ListItem> items;
    std::vector<Row> rows;
    for (const auto* entry : campaign_.of_type(type)) {
        ListItem item;
        item.icon = type_icon(type);
        item.title = entry->name;
        item.subtitle = entry_summary(*entry);
        if (type == EntryType::Session) {
            item.badge = entry->id == campaign_.active_session ? i18n::tr("LIVE") : entry->field("date");
        }
        items.push_back(std::move(item));
        rows.push_back({RowKind::Entry, entry->id, 0});
    }
    set_header(i18n::tr(model::campaign::type_plural(type)), std::to_string(rows.size()) + i18n::tr(" in ") + campaign_.name);
    set_list(std::move(items), std::move(rows),
             std::string(i18n::tr("No ")) + i18n::tr(model::campaign::type_plural(type)) + i18n::tr(" yet. Press N to add one."));
}

void CampaignScreen::render_entry() {
    const auto* entry = campaign_.find(top().entry_id);
    if (!entry) {
        pop();
        return;
    }
    show_parts(false, false, false, true, false, false);
    set_label(card_title_, entry->name);
    std::string badge = i18n::tr(model::campaign::type_name(entry->type));
    if (entry->id == campaign_.active_session) {
        badge = i18n::tr("LIVE");
    }
    set_label(card_badge_, badge);

    lv_obj_clean(card_body_);
    const auto colors = view::palette(view_model().is_dark_mode());
    const auto* bold = or_default(assets().load_standard_font(12), &lv_font_montserrat_12);
    const auto* body = or_default(assets().load_standard_font(12, app::StandardFontWeight::Regular),
                                  &lv_font_montserrat_12);
    const int32_t width = view::kScreenWidth - 2 * kPad - 16;

    auto add_pair = [&](const std::string& label, const std::string& value) {
        auto* row = lv_obj_create(card_body_);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, width, LV_SIZE_CONTENT);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        auto* key = lv_label_create(row);
        lv_label_set_text(key, label.c_str());
        lv_obj_set_width(key, 66);
        lv_label_set_long_mode(key, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(key, bold, 0);
        lv_obj_set_style_text_color(key, colors.primary, 0);
        auto* text = lv_label_create(row);
        lv_label_set_text(text, value.c_str());
        lv_obj_set_width(text, width - 70);
        lv_label_set_long_mode(text, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_font(text, body, 0);
        lv_obj_set_style_text_color(text, colors.text, 0);
        lv_obj_set_pos(text, 70, 0);
    };
    auto add_text = [&](const std::string& value, bool dim) {
        auto* text = lv_label_create(card_body_);
        lv_label_set_text(text, value.c_str());
        lv_obj_set_width(text, width);
        lv_label_set_long_mode(text, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_font(text, body, 0);
        lv_obj_set_style_text_line_space(text, 1, 0);
        lv_obj_set_style_text_color(text, dim ? colors.text_disabled : colors.text, 0);
    };

    bool any_field = false;
    for (const auto& field : model::campaign::fields_for(entry->type)) {
        const auto value = campaign_.field_display(*entry, field);
        if (!value.empty()) {
            add_pair(i18n::tr(field.label), value);
            any_field = true;
        }
    }
    for (const auto& [key, value] : entry->fields) {
        if (!model::campaign::find_field(entry->type, key)) {
            add_pair(key, value);
            any_field = true;
        }
    }
    if (!entry->tags.empty()) {
        std::string tags;
        for (const auto& tag : entry->tags) {
            tags += (tags.empty() ? "#" : "  #") + tag;
        }
        add_pair(i18n::tr("Tags"), tags);
        any_field = true;
    }
    if (!entry->notes.empty()) {
        if (any_field) {
            add_text(" ", true);
        }
        add_text(entry->notes, false);
    }
    if (!entry->log.empty()) {
        add_text(" ", true);
        add_pair(i18n::tr("Log"), std::to_string(entry->log.size()) + (entry->log.size() == 1 ? i18n::tr(" line") : i18n::tr(" lines")));
        for (const auto& line : entry->log) {
            add_pair(model::campaign::format_clock(line.time), line.text);
        }
    }
    if (!any_field && entry->notes.empty() && entry->log.empty()) {
        add_text(i18n::tr("Nothing written yet. E fills in the fields, N writes notes."), true);
    }
    lv_obj_scroll_to_y(card_body_, 0, LV_ANIM_OFF);

    const auto links = campaign_.links_of(entry->id);
    std::string footer = links.empty() ? i18n::tr("No links") : std::to_string(links.size()) + (links.size() == 1 ? i18n::tr(" link") : i18n::tr(" links"));
    const auto siblings = campaign_.of_type(entry->type);
    for (std::size_t i = 0; i < siblings.size(); ++i) {
        if (siblings[i] == entry) {
            footer += "    " + std::to_string(i + 1) + i18n::tr(" of ") + std::to_string(siblings.size());
            if (siblings.size() > 1) {
                footer += i18n::tr("   Z / C prev / next");
            }
        }
    }
    set_label(card_footer_, footer);
}

void CampaignScreen::render_edit() {
    const auto* entry = campaign_.find(top().entry_id);
    if (!entry) {
        pop();
        return;
    }
    show_parts(true, true, false, false, false, false);
    set_header(i18n::tr("Edit ") + entry->name, i18n::tr(model::campaign::type_name(entry->type)));
    std::vector<ListItem> items;
    std::vector<Row> rows;

    items.push_back({view::ICON_PENCIL, i18n::tr("Name"), entry->name, "", false});
    rows.push_back({RowKind::Rename, "", 0});
    for (const auto& field : model::campaign::fields_for(entry->type)) {
        const auto value = campaign_.field_display(*entry, field);
        ListItem item;
        item.icon = field.kind == FieldKind::Link ? view::ICON_LINK : view::ICON_PENCIL;
        item.title = i18n::tr(field.label);
        item.subtitle = value.empty() ? std::string(i18n::tr("empty: ")) + i18n::tr(field.hint) : value;
        item.dimmed = value.empty();
        items.push_back(std::move(item));
        rows.push_back({RowKind::Field, field.key, 0});
    }
    for (const auto& [key, value] : entry->fields) {
        if (!model::campaign::find_field(entry->type, key)) {
            items.push_back({view::ICON_PENCIL, key, value, "", false});
            rows.push_back({RowKind::Field, key, 0});
        }
    }
    {
        ListItem item;
        item.icon = view::ICON_TAG;
        item.title = i18n::tr("Tags");
        item.subtitle = entry->tags.empty() ? i18n::tr("empty: words to find it by, e.g. ally, noble")
                                            : model::campaign::join_tags(entry->tags);
        item.dimmed = entry->tags.empty();
        items.push_back(std::move(item));
        rows.push_back({RowKind::Tags, "", 0});
    }
    {
        ListItem item;
        item.icon = view::ICON_NOTEBOOK;
        item.title = i18n::tr("Notes");
        item.subtitle = entry->notes.empty() ? i18n::tr("empty: anything else worth remembering") : first_line(entry->notes);
        item.dimmed = entry->notes.empty();
        const auto lines = std::count(entry->notes.begin(), entry->notes.end(), '\n') + 1;
        item.badge = entry->notes.empty() ? "" : std::to_string(lines) + i18n::tr(" ln");
        items.push_back(std::move(item));
        rows.push_back({RowKind::Notes, "", 0});
    }
    if (entry->type == EntryType::Session) {
        ListItem item;
        item.icon = view::ICON_CHAT_TEXT;
        item.title = i18n::tr("Log");
        item.subtitle = entry->log.empty() ? i18n::tr("no lines yet") : entry->log.back().text;
        item.badge = std::to_string(entry->log.size());
        items.push_back(std::move(item));
        rows.push_back({RowKind::LogLines, "", 0});
    }
    {
        const auto links = campaign_.links_of(entry->id);
        ListItem item;
        item.icon = view::ICON_LINK;
        item.title = i18n::tr("Links");
        item.subtitle = links.empty() ? i18n::tr("none: A adds one on the links screen")
                                      : std::to_string(links.size()) + i18n::tr(" to and from other entries");
        item.badge = std::to_string(links.size());
        items.push_back(std::move(item));
        rows.push_back({RowKind::Links, "", 0});
    }
    set_list(std::move(items), std::move(rows), "");
}

void CampaignScreen::render_links() {
    const auto* entry = campaign_.find(top().entry_id);
    if (!entry) {
        pop();
        return;
    }
    show_parts(true, true, false, false, false, false);
    const auto links = campaign_.links_of(entry->id);
    set_header(i18n::tr("Links of ") + entry->name, std::to_string(links.size()));
    std::vector<ListItem> items;
    std::vector<Row> rows;
    for (std::size_t i = 0; i < links.size(); ++i) {
        const auto& link = links[i];
        ListItem item;
        item.icon = type_icon(link.entry->type);
        item.title = link.entry->name;
        if (link.incoming) {
            item.subtitle = link.label == "Mentions it" ? i18n::tr("Mentions ") + entry->name + i18n::tr(" in its notes")
                                                        : i18n::tr("Has ") + entry->name + i18n::tr(" as ") + i18n::tr(link.label);
        } else if (link.label == "Mentioned") {
            item.subtitle = i18n::tr("Mentioned in the notes");
        } else {
            item.subtitle = i18n::tr(link.label);
        }
        item.badge = i18n::tr(model::campaign::type_name(link.entry->type));
        items.push_back(std::move(item));
        rows.push_back({RowKind::Link, link.entry->id, i});
    }
    set_list(std::move(items), std::move(rows), i18n::tr("No links yet. Press A to link another entry."));
}

void CampaignScreen::render_search() {
    show_parts(false, true, true, false, false, false);
    input_->set_label(i18n::tr("Search"));
    input_->set_placeholder(i18n::tr("words or #tag"));
    if (input_->text() != search_query_) {
        input_->set_text(search_query_);
    }
    std::vector<ListItem> items;
    std::vector<Row> rows;
    if (trim_copy(search_query_).empty()) {
        // Nothing typed: the entries changed last.
        std::vector<const Entry*> recent;
        for (const auto& entry : campaign_.entries()) {
            recent.push_back(&entry);
        }
        std::stable_sort(recent.begin(), recent.end(),
                         [](const Entry* a, const Entry* b) { return a->updated > b->updated; });
        if (recent.size() > 20) {
            recent.resize(20);
        }
        for (const auto* entry : recent) {
            items.push_back({type_icon(entry->type), entry->name, i18n::tr("Changed ") + model::campaign::format_date(entry->updated),
                             i18n::tr(model::campaign::type_name(entry->type)), false});
            rows.push_back({RowKind::Entry, entry->id, 0});
        }
        set_list(std::move(items), std::move(rows), i18n::tr("Nothing in this campaign yet."));
        return;
    }
    for (const auto& hit : campaign_.search(search_query_)) {
        ListItem item;
        item.icon = type_icon(hit.entry->type);
        item.title = hit.entry->name;
        item.subtitle = hit.where == "Name" ? entry_summary(*hit.entry) : i18n::tr(hit.where) + i18n::tr(": ") + hit.snippet;
        item.badge = i18n::tr(model::campaign::type_name(hit.entry->type));
        items.push_back(std::move(item));
        rows.push_back({RowKind::Entry, hit.entry->id, 0});
    }
    set_list(std::move(items), std::move(rows), i18n::tr("No matches. Try fewer words."));
}

void CampaignScreen::render_log() {
    const Entry* session = log_session_.empty() ? campaign_.running_session() : campaign_.find(log_session_);
    show_parts(false, true, true, false, false, false);
    focus_input(!log_list_focus_);
    if (session) {
        input_->set_label(session->name.size() <= 11 ? session->name : i18n::tr("Log"));
    } else {
        input_->set_label(i18n::tr("Session ") + std::to_string(campaign_.next_session_number()));
    }
    input_->set_placeholder(session ? i18n::tr("type a note, ENTER adds it") : i18n::tr("first note starts the session"));
    std::vector<ListItem> items;
    std::vector<Row> rows;
    if (session) {
        for (std::size_t i = session->log.size(); i-- > 0;) {
            const auto& line = session->log[i];
            items.push_back({"", line.text, "", model::campaign::format_clock(line.time), false});
            rows.push_back({RowKind::LogLine, session->id, i});
        }
    }
    std::string empty;
    if (!session) {
        empty = i18n::tr("No session running. Type a note and press ENTER to start Session ") +
                std::to_string(campaign_.next_session_number()) + ".";
    } else {
        empty = session->id == campaign_.active_session ? i18n::tr("Nothing logged yet. Type a note and press ENTER.")
                                                        : i18n::tr("This session has no log lines.");
    }
    set_list(std::move(items), std::move(rows), empty);
    if (!log_list_focus_) {
        // Keep the newest line in view while typing.
        list_->set_selected(0);
    }
}

void CampaignScreen::render_campaigns() {
    show_parts(true, true, false, false, false, false);
    const auto all = store_.list();
    set_header(i18n::tr("Campaigns"), std::to_string(all.size()));
    std::vector<ListItem> items;
    std::vector<Row> rows;
    for (const auto& summary : all) {
        ListItem item;
        item.icon = view::ICON_BOOK;
        item.title = summary.name;
        item.subtitle = std::to_string(summary.entries) + (summary.entries == 1 ? i18n::tr(" entry") : i18n::tr(" entries"));
        if (summary.updated > 0) {
            item.subtitle += i18n::tr(", changed ") + model::campaign::format_date(summary.updated);
        }
        item.badge = summary.id == campaign_.id ? i18n::tr("OPEN") : "";
        items.push_back(std::move(item));
        rows.push_back({RowKind::Campaign, summary.id, 0});
    }
    set_list(std::move(items), std::move(rows), i18n::tr("No campaigns. Press N to start one."));
    if (stack_.size() >= 2 && top().selected == 0) {
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            if (rows_[i].id == campaign_.id) {
                list_->set_selected(i);
            }
        }
    }
}

void CampaignScreen::render_import() {
    show_parts(true, true, false, false, false, false);
    import_files_ = store_.import_files();
    set_header(i18n::tr("Import a campaign"), std::to_string(import_files_.size()) + i18n::tr(" files"));
    std::vector<ListItem> items;
    std::vector<Row> rows;
    for (std::size_t i = 0; i < import_files_.size(); ++i) {
        const auto& file = import_files_[i];
        const bool json = file.path.extension() == ".json";
        items.push_back({view::ICON_FILE_TEXT, file.label, json ? i18n::tr("JSON backup") : i18n::tr("Markdown notes"), "", false});
        rows.push_back({RowKind::File, "", i});
    }
    set_list(std::move(items), std::move(rows),
             i18n::tr("No files. Copy .md or .json files to:\n") + store_.import_folder().string());
}

void CampaignScreen::render_picker() {
    if (!picker_) {
        pop();
        return;
    }
    show_parts(false, true, true, false, false, false);
    input_->set_label(picker_->title);
    input_->set_placeholder(i18n::tr("type to narrow the list"));
    if (input_->text() != picker_query_) {
        input_->set_text(picker_query_);
    }

    std::vector<ListItem> items;
    std::vector<Row> rows;
    const auto query = lower_copy(trim_copy(picker_query_));
    if (picker_->allow_clear && query.empty()) {
        items.push_back({view::ICON_TRASH, i18n::tr("Clear this field"), "", "", false});
        rows.push_back({RowKind::ClearField, "", 0});
    }
    std::vector<const Entry*> matches;
    bool exact = false;
    for (const auto& entry : campaign_.entries()) {
        if (entry.id == picker_->exclude_id) {
            continue;
        }
        const auto name = lower_copy(entry.name);
        if (!query.empty() && name.find(query) == std::string::npos) {
            continue;
        }
        exact = exact || name == query;
        matches.push_back(&entry);
    }
    const auto prefer = picker_->prefer;
    std::stable_sort(matches.begin(), matches.end(), [&](const Entry* a, const Entry* b) {
        const bool a_pref = prefer && a->type == *prefer;
        const bool b_pref = prefer && b->type == *prefer;
        if (a_pref != b_pref) {
            return a_pref;
        }
        if (!query.empty()) {
            const bool a_start = lower_copy(a->name).rfind(query, 0) == 0;
            const bool b_start = lower_copy(b->name).rfind(query, 0) == 0;
            if (a_start != b_start) {
                return a_start;
            }
        }
        return lower_copy(a->name) < lower_copy(b->name);
    });
    for (const auto* entry : matches) {
        items.push_back({type_icon(entry->type), entry->name, "", i18n::tr(model::campaign::type_name(entry->type)), false});
        rows.push_back({RowKind::Entry, entry->id, 0});
    }
    if (!query.empty() && !exact && picker_->on_text) {
        items.push_back({view::ICON_NOTE_PENCIL, i18n::tr("Just write: ") + trim_copy(picker_query_),
                         i18n::tr("no entry yet; links once one has this name"), "", false});
        rows.push_back({RowKind::UseText, "", 0});
    }
    if (!query.empty() && !exact && prefer) {
        items.push_back({view::ICON_PLUS, std::string(i18n::tr("New ")) + i18n::tr(model::campaign::type_name(*prefer)) + i18n::tr(": ") +
                                              trim_copy(picker_query_), "", "", false});
        rows.push_back({RowKind::NewEntry, "", 0});
    }
    set_list(std::move(items), std::move(rows),
             query.empty() ? i18n::tr("No entries to link yet.") : i18n::tr("Nothing matches. ESC to cancel."));
}

void CampaignScreen::render_help() {
    show_parts(false, false, false, false, false, true);
    guide_->set_title(i18n::tr("Campaign hub"));
    std::string text = kGuide;
    text += i18n::tr("\n\nFOLDERS\nExport: ") + store_.export_folder().string() + i18n::tr("\nImport: ") +
            store_.import_folder().string();
    guide_->set_body(text);
}

// ---------------------------------------------------------------------------
// Theme

void CampaignScreen::apply_hub_theme() {
    const auto colors = view::palette(view_model().is_dark_mode());
    for (std::size_t i = 0; i < tiles_.size(); ++i) {
        const bool selected = i == hub_selected_;
        auto& tile = tiles_[i];
        lv_obj_set_style_bg_color(tile.obj, selected ? colors.primary : colors.button, 0);
        lv_obj_set_style_bg_opa(tile.obj, selected ? LV_OPA_20 : LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(tile.obj, selected ? 2 : 1, 0);
        lv_obj_set_style_border_color(tile.obj, selected ? colors.primary : colors.border, 0);
        lv_obj_set_style_text_color(tile.icon, selected ? colors.primary : colors.text_disabled, 0);
        lv_obj_set_style_text_color(tile.name, colors.text, 0);
        lv_obj_set_style_text_color(tile.count, colors.text_disabled, 0);
        lv_obj_set_style_text_color(tile.key, selected ? colors.primary : colors.text_disabled, 0);
    }
}

void CampaignScreen::apply_theme() {
    const auto colors = view::palette(view_model().is_dark_mode());
    lv_obj_set_style_text_color(header_, colors.text, 0);
    const bool live = top().mode == Mode::Hub && campaign_.running_session();
    lv_obj_set_style_text_color(header_badge_, live ? colors.warning : colors.text_disabled, 0);
    lv_obj_set_style_text_color(card_title_, colors.primary, 0);
    lv_obj_set_style_text_color(card_badge_, colors.text_disabled, 0);
    lv_obj_set_style_bg_color(card_body_, colors.button, 0);
    lv_obj_set_style_border_color(card_body_, colors.border, 0);
    lv_obj_set_style_text_color(card_footer_, colors.text_disabled, 0);
    apply_hub_theme();
}

void CampaignScreen::theme_cb(lv_observer_t* observer, lv_subject_t*) {
    auto* screen = static_cast<CampaignScreen*>(lv_observer_get_user_data(observer));
    if (screen) {
        screen->apply_theme();
        if (screen->top().mode == Mode::Entry) {
            screen->render_entry();   // body labels carry their own colours
        }
    }
}

} // namespace screen
