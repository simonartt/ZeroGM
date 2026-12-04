/*
 * SPDX-License-Identifier: MIT
 *
 * Campaign hub: keys and actions.
 */

#include "campaign_screen.h"

#include "campaign_screen_util.h"
#include "logger.h"
#include "table_tools.h"
#include "i18n.h"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace screen {
namespace {

using namespace campaign_ui;
using model::campaign::EntryType;
using model::campaign::FieldKind;
using view::widgets::ToastTone;

constexpr int32_t kScrollStep = 20;
constexpr int32_t kScrollPage = 60;

model::campaign::Millis now() {
    return model::table::wall_clock_now();
}

bool is_delete(uint32_t key) {
    return key == LV_KEY_BACKSPACE || key == LV_KEY_DEL;
}

bool safe_id(const std::string& id) {
    if (id.empty() || id.size() > 64) {
        return false;
    }
    return std::all_of(id.begin(), id.end(), [](char ch) {
        return (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '-' || ch == '_';
    });
}

} // namespace

// ---------------------------------------------------------------------------
// Key routing

bool CampaignScreen::text_entry_active() const {
    if ((editor_ && editor_->is_open()) || (prompt_ && prompt_->is_open())) {
        return true;
    }
    const auto mode = top().mode;
    return mode == Mode::Search || mode == Mode::Picker || (mode == Mode::Log && !log_list_focus_);
}

bool CampaignScreen::handle_key(uint32_t key, bool long_pressed) {
    if (long_pressed) {
        return false;
    }
    if (editor_ && editor_->is_open()) {
        editor_->handle_key(key);
        if (!editor_->is_open()) {
            refresh_hints();
        }
        return true;
    }
    if (prompt_ && prompt_->is_open()) {
        prompt_->handle_key(key);
        if (!prompt_->is_open()) {
            refresh_hints();
        }
        return true;
    }

    const char c = key < 128 ? static_cast<char>(std::tolower(static_cast<int>(key))) : '\0';
    switch (top().mode) {
        case Mode::Hub: return key_hub(key, c);
        case Mode::List: return key_list(key, c);
        case Mode::Entry: return key_entry(key, c);
        case Mode::Edit: return key_edit(key, c);
        case Mode::Links: return key_links(key, c);
        case Mode::Search: return key_search(key);
        case Mode::Log: return key_log(key, c);
        case Mode::Campaigns: return key_campaigns(key, c);
        case Mode::Import: return key_import(key, c);
        case Mode::Picker: return key_picker(key);
        case Mode::Help:
            if (key == LV_KEY_ESC || c == 'h' || c == '?') {
                pop();
            } else {
                guide_->handle_key(key);
            }
            return true;
    }
    return false;
}

bool CampaignScreen::common_key(char c) {
    if (c == 'h' || c == '?') {
        push(View{Mode::Help});
        return true;
    }
    return false;
}

bool CampaignScreen::key_hub(uint32_t key, char c) {
    const auto& types = model::campaign::all_types();
    if (key == LV_KEY_ESC) {
        return false;   // back to the launcher
    }
    if (common_key(c)) {
        return true;
    }
    auto select = [&](int index) {
        hub_selected_ = static_cast<std::size_t>(std::clamp(index, 0, static_cast<int>(types.size()) - 1));
        top().selected = hub_selected_;
        apply_hub_theme();
    };
    const int at = static_cast<int>(hub_selected_);
    if (view::keys::is_left(key)) {
        select(at - 1);
        return true;
    }
    if (view::keys::is_right(key)) {
        select(at + 1);
        return true;
    }
    if (view::keys::is_up(key)) {
        select(at >= 3 ? at - 3 : at);
        return true;
    }
    if (view::keys::is_down(key)) {
        select(at < 3 ? at + 3 : at);
        return true;
    }
    if (c >= '1' && c <= '6') {
        select(c - '1');
        push(View{Mode::List, types[hub_selected_]});
        return true;
    }
    if (view::keys::is_enter(key) || c == ' ') {
        push(View{Mode::List, types[hub_selected_]});
        return true;
    }
    switch (c) {
        case 'n':
            new_entry(types[hub_selected_]);
            return true;
        case 's':
        case '/':
            open_search();
            return true;
        case 'l':
            open_log("");
            return true;
        case 'p':
            push(View{Mode::Campaigns});
            return true;
        default:
            break;
    }
    return true;
}

bool CampaignScreen::key_list(uint32_t key, char c) {
    if (key == LV_KEY_ESC) {
        pop();
        return true;
    }
    if (common_key(c)) {
        return true;
    }
    const auto* row = selected_row();
    if (view::keys::is_enter(key)) {
        if (row) {
            open_entry(row->id);
        }
        return true;
    }
    if (is_delete(key)) {
        if (row) {
            if (const auto* entry = campaign_.find(row->id); entry && confirm(i18n::tr("delete ") + entry->name)) {
                delete_entry(row->id);
            }
        }
        return true;
    }
    switch (c) {
        case 'n':
            new_entry(top().type);
            return true;
        case 's':
        case '/':
            open_search();
            return true;
        default:
            break;
    }
    list_->handle_key(key);
    return true;
}

bool CampaignScreen::key_entry(uint32_t key, char c) {
    const auto id = top().entry_id;
    if (key == LV_KEY_ESC) {
        pop();
        return true;
    }
    if (common_key(c)) {
        return true;
    }
    if (view::keys::is_up(key)) {
        lv_obj_scroll_by_bounded(card_body_, 0, kScrollStep, LV_ANIM_ON);
        return true;
    }
    if (view::keys::is_down(key)) {
        lv_obj_scroll_by_bounded(card_body_, 0, -kScrollStep, LV_ANIM_ON);
        return true;
    }
    if (view::keys::is_page_up(key)) {
        lv_obj_scroll_by_bounded(card_body_, 0, kScrollPage, LV_ANIM_ON);
        return true;
    }
    if (view::keys::is_page_down(key)) {
        lv_obj_scroll_by_bounded(card_body_, 0, -kScrollPage, LV_ANIM_ON);
        return true;
    }
    if (view::keys::is_left(key)) {
        step_entry(-1);
        return true;
    }
    if (view::keys::is_right(key)) {
        step_entry(1);
        return true;
    }
    if (view::keys::is_enter(key) || c == 'e') {
        push(View{Mode::Edit, top().type, id});
        return true;
    }
    if (is_delete(key)) {
        if (const auto* entry = campaign_.find(id); entry && confirm(i18n::tr("delete ") + entry->name)) {
            delete_entry(id);
        }
        return true;
    }
    switch (c) {
        case 'n':
            edit_notes(id);
            return true;
        case 'l':
            push(View{Mode::Links, top().type, id});
            return true;
        case 't':
            edit_tags(id);
            return true;
        case 'r':
            rename_entry(id);
            return true;
        case 's':
        case '/':
            open_search();
            return true;
        default:
            break;
    }
    return true;
}

bool CampaignScreen::key_edit(uint32_t key, char c) {
    if (key == LV_KEY_ESC) {
        pop();
        return true;
    }
    if (common_key(c)) {
        return true;
    }
    const auto* row = selected_row();
    auto* entry = current_entry();
    if (!entry) {
        pop();
        return true;
    }
    if (view::keys::is_enter(key) || c == 'e') {
        if (row) {
            edit_row(*row);
        }
        return true;
    }
    if (is_delete(key) && row) {
        std::string what;
        switch (row->kind) {
            case RowKind::Field:
                if (!entry->field(row->id).empty()) {
                    const auto* def = model::campaign::find_field(entry->type, row->id);
                    what = std::string(i18n::tr("clear ")) + (def ? def->label : row->id.c_str());
                }
                break;
            case RowKind::Tags:
                what = entry->tags.empty() ? "" : i18n::tr("clear the tags");
                break;
            case RowKind::Notes:
                what = entry->notes.empty() ? "" : i18n::tr("clear the notes");
                break;
            default:
                message(i18n::tr("ENTER changes this one"));
                return true;
        }
        if (what.empty()) {
            message(i18n::tr("Already empty"));
            return true;
        }
        if (confirm(what)) {
            if (row->kind == RowKind::Field) {
                entry->set_field(row->id, "");
            } else if (row->kind == RowKind::Tags) {
                entry->tags.clear();
            } else {
                entry->notes.clear();
            }
            entry->updated = now();
            save();
            render();
            message(i18n::tr("Cleared"));
        }
        return true;
    }
    list_->handle_key(key);
    return true;
}

bool CampaignScreen::key_links(uint32_t key, char c) {
    const auto id = top().entry_id;
    if (key == LV_KEY_ESC) {
        pop();
        return true;
    }
    if (common_key(c)) {
        return true;
    }
    const auto* row = selected_row();
    if (view::keys::is_enter(key)) {
        if (row) {
            open_entry(row->id);
        }
        return true;
    }
    if (c == 'a') {
        Picker picker;
        picker.title = i18n::tr("Link to");
        picker.exclude_id = id;
        picker.on_pick = [this, id](const Entry& picked) {
            if (campaign_.add_link(id, picked.id)) {
                if (auto* entry = campaign_.find(id)) {
                    entry->updated = now();
                }
                save();
                render();
                message(i18n::tr("Linked ") + picked.name, ToastTone::Success);
            } else {
                message(picked.name + i18n::tr(" is already linked"));
            }
        };
        open_picker(std::move(picker));
        return true;
    }
    if (is_delete(key) && row) {
        const auto links = campaign_.links_of(id);
        if (row->index >= links.size()) {
            return true;
        }
        const auto& link = links[row->index];
        if (link.label == "Related") {
            if (confirm(i18n::tr("remove the link to ") + link.entry->name)) {
                campaign_.remove_link(id, link.entry->id);
                save();
                render();
                message(i18n::tr("Link removed"));
            }
        } else if (link.label == "Mentioned" || link.label == "Mentions it") {
            message(i18n::tr("Take [[") + (link.incoming ? std::string(campaign_.find(id)->name) : link.entry->name) +
                    i18n::tr("]] out of the notes to drop this link"));
        } else {
            message(i18n::tr("This link is the ") + i18n::tr(link.label) + i18n::tr(" field: change it with E on ") +
                    (link.incoming ? link.entry->name : campaign_.find(id)->name));
        }
        return true;
    }
    list_->handle_key(key);
    return true;
}

bool CampaignScreen::key_search(uint32_t key) {
    if (key == LV_KEY_ESC) {
        pop();
        return true;
    }
    if (view::keys::is_enter(key)) {
        if (const auto* row = selected_row()) {
            open_entry(row->id);
        }
        return true;
    }
    if (view::keys::is_up(key) || view::keys::is_down(key) || view::keys::is_page_up(key) ||
        view::keys::is_page_down(key)) {
        list_->handle_key(key);
        return true;
    }
    input_->handle_key(key);
    return true;
}

bool CampaignScreen::key_picker(uint32_t key) {
    if (key == LV_KEY_ESC) {
        auto cancel = picker_ ? picker_->on_cancel : std::function<void()>();
        picker_.reset();
        pop();
        if (cancel) {
            cancel();
        }
        return true;
    }
    if (view::keys::is_enter(key)) {
        picker_choose();
        return true;
    }
    if (view::keys::is_up(key) || view::keys::is_down(key) || view::keys::is_page_up(key) ||
        view::keys::is_page_down(key)) {
        list_->handle_key(key);
        return true;
    }
    input_->handle_key(key);
    return true;
}

bool CampaignScreen::key_log(uint32_t key, char c) {
    if (!log_list_focus_) {
        if (key == LV_KEY_ESC) {
            input_->set_text("");
            pop();
            return true;
        }
        if (view::keys::is_enter(key)) {
            const auto text = trim_copy(input_->text());
            if (!text.empty()) {
                add_log_line(text);
            } else if (log_session_.empty() && !campaign_.running_session()) {
                const auto& session = campaign_.start_session(now(), services().random);
                const auto name = session.name;
                save();
                render();
                message(name + i18n::tr(" started"), ToastTone::Success);
            }
            return true;
        }
        if (key == LV_KEY_NEXT || view::keys::is_down(key)) {
            if (!rows_.empty()) {
                log_list_focus_ = true;
                top().selected = 0;
                render();
            }
            return true;
        }
        if (view::keys::is_up(key) || view::keys::is_page_up(key)) {
            return true;
        }
        input_->handle_key(key);
        return true;
    }

    // The list of lines has the focus.
    if (key == LV_KEY_ESC || key == LV_KEY_NEXT || (view::keys::is_up(key) && list_->selected() == 0)) {
        log_list_focus_ = false;
        render();
        return true;
    }
    if (common_key(c)) {
        return true;
    }
    const auto* row = selected_row();
    if (view::keys::is_enter(key) || c == 'e') {
        if (row) {
            edit_log_line(row->index);
        }
        return true;
    }
    if (is_delete(key)) {
        if (row && confirm(i18n::tr("delete this line"))) {
            if (auto* session = campaign_.find(row->id); session && row->index < session->log.size()) {
                session->log.erase(session->log.begin() + static_cast<std::ptrdiff_t>(row->index));
                session->updated = now();
                save();
                if (session->log.empty()) {
                    log_list_focus_ = false;
                }
                render();
                message(i18n::tr("Line deleted"));
            }
        }
        return true;
    }
    if (c == 'd') {
        const auto* session = campaign_.running_session();
        if (!session || (!log_session_.empty() && log_session_ != session->id)) {
            message(i18n::tr("This session is not running"));
            return true;
        }
        if (confirm(i18n::tr("end ") + session->name)) {
            const auto name = session->name;
            campaign_.end_session();
            save();
            log_list_focus_ = false;
            log_session_.clear();
            render();
            message(name + i18n::tr(" ended. The next note starts a new one."));
        }
        return true;
    }
    list_->handle_key(key);
    return true;
}

bool CampaignScreen::key_campaigns(uint32_t key, char c) {
    if (key == LV_KEY_ESC) {
        pop();
        return true;
    }
    if (common_key(c)) {
        return true;
    }
    const auto* row = selected_row();
    if (view::keys::is_enter(key)) {
        if (row) {
            switch_campaign(row->id);
        }
        return true;
    }
    if (is_delete(key)) {
        if (row) {
            const auto all = store_.list();
            const auto it = std::find_if(all.begin(), all.end(), [&](const auto& s) { return s.id == row->id; });
            if (it != all.end() && confirm(i18n::tr("delete ") + it->name)) {
                delete_campaign(row->id);
            }
        }
        return true;
    }
    switch (c) {
        case 'n':
            new_campaign();
            return true;
        case 'r':
            if (row) {
                rename_campaign(row->id);
            }
            return true;
        case 'e':
            if (row) {
                export_campaign(row->id);
            }
            return true;
        case 'i':
            push(View{Mode::Import});
            return true;
        default:
            break;
    }
    list_->handle_key(key);
    return true;
}

bool CampaignScreen::key_import(uint32_t key, char c) {
    if (key == LV_KEY_ESC) {
        pop();
        return true;
    }
    if (common_key(c)) {
        return true;
    }
    if (view::keys::is_enter(key)) {
        if (const auto* row = selected_row()) {
            import_file(row->index);
        }
        return true;
    }
    if (c == 'u') {
        render();
        message(std::to_string(import_files_.size()) + i18n::tr(" files found"));
        return true;
    }
    list_->handle_key(key);
    return true;
}

// ---------------------------------------------------------------------------
// Entries

void CampaignScreen::open_entry(const std::string& id) {
    if (const auto* entry = campaign_.find(id)) {
        push(View{Mode::Entry, entry->type, id});
    }
}

void CampaignScreen::new_entry(EntryType type) {
    std::string suggestion;
    if (type == EntryType::Session) {
        suggestion = i18n::tr("Session ") + std::to_string(campaign_.next_session_number());
    }
    prompt(std::string(i18n::tr("New ")) + i18n::tr(model::campaign::type_name(type)), suggestion, i18n::tr("Name"), [this, type](const std::string& text) {
        const auto name = trim_copy(text);
        if (name.empty()) {
            message(i18n::tr("Nothing added: it needs a name"));
            return;
        }
        const auto at = now();
        auto& entry = campaign_.add(type, name, at, services().random);
        if (type == EntryType::Session) {
            entry.set_field("number", std::to_string(campaign_.next_session_number()));
            entry.set_field("date", model::campaign::format_date(at));
        }
        const auto id = entry.id;
        save();
        // Straight to the fields, with the read view underneath.
        push(View{Mode::Entry, type, id});
        push(View{Mode::Edit, type, id});
        message(i18n::tr("Added ") + name + i18n::tr(". Fill in what you know."), ToastTone::Success);
    });
}

void CampaignScreen::edit_row(const Row& row) {
    const auto id = top().entry_id;
    switch (row.kind) {
        case RowKind::Rename:
            rename_entry(id);
            break;
        case RowKind::Field:
            edit_field(id, row.id);
            break;
        case RowKind::Tags:
            edit_tags(id);
            break;
        case RowKind::Notes:
            edit_notes(id);
            break;
        case RowKind::LogLines:
            open_log(id);
            break;
        case RowKind::Links:
            push(View{Mode::Links, top().type, id});
            break;
        default:
            break;
    }
}

void CampaignScreen::edit_field(const std::string& id, const std::string& key) {
    auto* entry = campaign_.find(id);
    if (!entry) {
        return;
    }
    const auto* def = model::campaign::find_field(entry->type, key);
    const std::string label = def ? def->label : key;
    if (def && def->kind == FieldKind::Link) {
        Picker picker;
        picker.title = label;
        picker.prefer = def->link_type;
        picker.exclude_id = id;
        picker.allow_clear = !entry->field(key).empty();
        picker.on_pick = [this, id, key, label](const Entry& picked) {
            if (auto* target = campaign_.find(id)) {
                target->set_field(key, picked.id);
                target->updated = now();
                save();
                render();
                message(label + i18n::tr(": ") + picked.name, ToastTone::Success);
            }
        };
        picker.on_clear = [this, id, key, label]() {
            if (auto* target = campaign_.find(id)) {
                target->set_field(key, "");
                target->updated = now();
                save();
                render();
                message(label + i18n::tr(" cleared"));
            }
        };
        // Free text from an import or a deleted entry: offer it as the filter.
        const auto value = entry->field(key);
        open_picker(std::move(picker), campaign_.find(value) ? "" : value);
        return;
    }
    prompt(label + i18n::tr(" of ") + entry->name, entry->field(key), def ? def->hint : "", [this, id, key](const std::string& text) {
        if (auto* target = campaign_.find(id)) {
            target->set_field(key, text);
            target->updated = now();
            save();
            render();
        }
    }, 300);
}

void CampaignScreen::edit_tags(const std::string& id) {
    const auto* entry = campaign_.find(id);
    if (!entry) {
        return;
    }
    prompt(i18n::tr("Tags of ") + entry->name, model::campaign::join_tags(entry->tags), i18n::tr("comma separated, e.g. ally, noble"),
           [this, id](const std::string& text) {
               if (auto* target = campaign_.find(id)) {
                   target->tags = model::campaign::parse_tags(text);
                   target->updated = now();
                   save();
                   render();
               }
           });
}

void CampaignScreen::rename_entry(const std::string& id) {
    const auto* entry = campaign_.find(id);
    if (!entry) {
        return;
    }
    prompt(i18n::tr("Rename"), entry->name, i18n::tr("Name"), [this, id](const std::string& text) {
        const auto name = trim_copy(text);
        if (name.empty()) {
            message(i18n::tr("Name not changed: it cannot be empty"));
            return;
        }
        if (auto* target = campaign_.find(id)) {
            target->name = name;
            target->updated = now();
            save();
            render();
        }
    });
}

void CampaignScreen::edit_notes(const std::string& id) {
    const auto* entry = campaign_.find(id);
    if (!entry) {
        return;
    }
    editor_->set_on_link([this, id]() {
        editor_->suspend();
        Picker picker;
        picker.title = i18n::tr("Link to");
        picker.exclude_id = id;
        picker.on_pick = [this](const Entry& picked) {
            editor_->insert_text(picked.name + "]]");
            editor_->resume();
        };
        picker.on_cancel = [this]() { editor_->resume(); };
        picker.on_text = [this](const std::string& text) {
            editor_->insert_text(text + "]]");
            editor_->resume();
        };
        open_picker(std::move(picker));
    });
    editor_->open(
        i18n::tr("Notes: ") + entry->name, entry->notes,
        [this, id](const std::string& text) {
            if (auto* target = campaign_.find(id)) {
                if (target->notes != text) {
                    target->notes = text;
                    target->updated = now();
                    save();
                    message(i18n::tr("Notes saved"), ToastTone::Success);
                }
            }
        },
        [this]() {
            render();
        });
}

void CampaignScreen::delete_entry(const std::string& id) {
    const auto* entry = campaign_.find(id);
    if (!entry) {
        return;
    }
    const auto name = entry->name;
    campaign_.remove(id);
    save();
    // Drop views of the deleted entry.
    while (stack_.size() > 1 && top().entry_id == id) {
        stack_.pop_back();
    }
    render();
    message(i18n::tr("Deleted ") + name);
}

void CampaignScreen::step_entry(int delta) {
    const auto* entry = current_entry();
    if (!entry) {
        return;
    }
    const auto siblings = campaign_.of_type(entry->type);
    const auto it = std::find(siblings.begin(), siblings.end(), entry);
    if (it == siblings.end()) {
        return;
    }
    const auto index = static_cast<int>(it - siblings.begin()) + delta;
    if (index < 0 || index >= static_cast<int>(siblings.size())) {
        message(delta < 0 ? i18n::tr("This is the first one") : i18n::tr("This is the last one"));
        return;
    }
    top().entry_id = siblings[static_cast<std::size_t>(index)]->id;
    if (stack_.size() >= 2 && stack_[stack_.size() - 2].mode == Mode::List) {
        stack_[stack_.size() - 2].selected = static_cast<std::size_t>(index);
    }
    render();
}

// ---------------------------------------------------------------------------
// Picker

void CampaignScreen::open_picker(Picker picker, const std::string& query) {
    picker_ = std::move(picker);
    picker_query_ = query;
    push(View{Mode::Picker});
}

void CampaignScreen::picker_choose() {
    const auto* row = selected_row();
    if (!row || !picker_) {
        return;
    }
    const Row chosen = *row;
    auto picker = std::move(*picker_);
    picker_.reset();
    const auto query = trim_copy(picker_query_);
    pop();

    switch (chosen.kind) {
        case RowKind::Entry:
            if (const auto* entry = campaign_.find(chosen.id); entry && picker.on_pick) {
                picker.on_pick(*entry);
            }
            break;
        case RowKind::ClearField:
            if (picker.on_clear) {
                picker.on_clear();
            }
            break;
        case RowKind::UseText:
            if (picker.on_text) {
                picker.on_text(query);
            }
            break;
        case RowKind::NewEntry:
            if (picker.prefer && !query.empty()) {
                const auto id = campaign_.add(*picker.prefer, query, now(), services().random).id;
                save();
                if (picker.on_pick) {
                    picker.on_pick(*campaign_.find(id));
                }
            }
            break;
        default:
            break;
    }
}

// ---------------------------------------------------------------------------
// Session log

void CampaignScreen::open_log(const std::string& session_id) {
    log_session_ = session_id == campaign_.active_session ? "" : session_id;
    log_list_focus_ = false;
    input_->set_text("");
    push(View{Mode::Log});
}

void CampaignScreen::add_log_line(const std::string& text) {
    const auto at = now();
    bool started = false;
    std::string name;
    if (!log_session_.empty()) {
        auto* session = campaign_.find(log_session_);
        if (!session) {
            log_session_.clear();
            return add_log_line(text);
        }
        session->log.push_back({at, text});
        session->updated = at;
        name = session->name;
    } else {
        started = campaign_.running_session() == nullptr;
        name = campaign_.log(text, at, services().random).name;
    }
    save();
    input_->set_text("");
    top().selected = 0;
    render();
    if (started) {
        message(name + i18n::tr(" started"), ToastTone::Success);
    }
}

void CampaignScreen::edit_log_line(std::size_t index) {
    const auto* row = selected_row();
    if (!row) {
        return;
    }
    const auto session_id = row->id;
    const auto* session = campaign_.find(session_id);
    if (!session || index >= session->log.size()) {
        return;
    }
    prompt(i18n::tr("Log line, ") + model::campaign::format_clock(session->log[index].time), session->log[index].text,
           i18n::tr("empty removes the line"), [this, session_id, index](const std::string& text) {
               auto* target = campaign_.find(session_id);
               if (!target || index >= target->log.size()) {
                   return;
               }
               const auto value = trim_copy(text);
               if (value.empty()) {
                   target->log.erase(target->log.begin() + static_cast<std::ptrdiff_t>(index));
                   message(i18n::tr("Line deleted"));
               } else {
                   target->log[index].text = value;
               }
               target->updated = now();
               save();
               if (target->log.empty()) {
                   log_list_focus_ = false;
               }
               render();
           }, 300);
}

void CampaignScreen::open_search() {
    search_query_.clear();
    input_->set_text("");
    push(View{Mode::Search});
}

// ---------------------------------------------------------------------------
// Campaigns

void CampaignScreen::switch_campaign(const std::string& id) {
    if (id != campaign_.id) {
        std::string error;
        auto loaded = store_.load(id, &error);
        if (!loaded) {
            message(i18n::tr("Could not open: ") + error, ToastTone::Error);
            return;
        }
        campaign_ = std::move(*loaded);
        store_.set_current(id);
    }
    stack_.clear();
    stack_.push_back(View{});
    hub_selected_ = 0;
    render();
    message(i18n::tr("Opened ") + campaign_.name);
}

void CampaignScreen::new_campaign() {
    prompt(i18n::tr("New campaign"), "", i18n::tr("Name"), [this](const std::string& text) {
        const auto name = trim_copy(text);
        if (name.empty()) {
            message(i18n::tr("No campaign made: it needs a name"));
            return;
        }
        const auto created = store_.create(name, now(), services().random);
        switch_campaign(created.id);
    });
}

void CampaignScreen::rename_campaign(const std::string& id) {
    std::string current_name;
    if (id == campaign_.id) {
        current_name = campaign_.name;
    } else if (const auto loaded = store_.load(id)) {
        current_name = loaded->name;
    } else {
        return;
    }
    prompt(i18n::tr("Rename campaign"), current_name, i18n::tr("Name"), [this, id](const std::string& text) {
        const auto name = trim_copy(text);
        if (name.empty()) {
            message(i18n::tr("Name not changed: it cannot be empty"));
            return;
        }
        if (id == campaign_.id) {
            campaign_.name = name;
            save();
        } else if (auto loaded = store_.load(id)) {
            loaded->name = name;
            store_.save(*loaded, now());
        }
        render();
    });
}

void CampaignScreen::delete_campaign(const std::string& id) {
    std::string name = id;
    if (const auto loaded = store_.load(id)) {
        name = loaded->name;
    }
    if (auto result = store_.remove(id); !result) {
        message(i18n::tr("Could not delete: ") + result.error, ToastTone::Error);
        return;
    }
    if (id == campaign_.id) {
        campaign_ = store_.open_current(now(), services().random);
    }
    top().selected = 0;
    render();
    message(i18n::tr("Deleted ") + name + i18n::tr(" (kept in campaigns/deleted)"));
}

void CampaignScreen::export_campaign(const std::string& id) {
    std::optional<model::campaign::Campaign> loaded;
    if (id == campaign_.id) {
        loaded = campaign_;
    } else {
        loaded = store_.load(id);
    }
    if (!loaded) {
        message(i18n::tr("Could not read that campaign"), ToastTone::Error);
        return;
    }
    std::string error;
    const auto md = store_.export_markdown(*loaded, &error);
    const auto json = md ? store_.export_json(*loaded, &error) : std::nullopt;
    if (!md || !json) {
        message(i18n::tr("Export failed: ") + error, ToastTone::Error);
        return;
    }
    LOG_INFO("campaign: exported {} and {}", md->string(), json->string());
    if (toast_) {
        toast_->show(i18n::tr("Saved ") + md->stem().string() + i18n::tr(".md and .json in ") + store_.export_folder().string(),
                     ToastTone::Success, 4000);
    }
}

void CampaignScreen::import_file(std::size_t index) {
    if (index >= import_files_.size()) {
        return;
    }
    std::string error;
    auto imported = store_.read_import(import_files_[index].path, &error);
    if (!imported) {
        message(i18n::tr("Cannot import: ") + error, ToastTone::Error);
        return;
    }
    if (!safe_id(imported->id)) {
        auto base = model::campaign::slugify(imported->name);
        if (base.empty()) {
            base = "campaign";
        }
        if (base.size() > 24) {
            base.resize(24);
        }
        do {
            char suffix[8];
            std::snprintf(suffix, sizeof(suffix), "%04x", services().random.range(0, 0xFFFF));
            imported->id = base + "-" + suffix;
        } while (store_.exists(imported->id));
    }
    if (store_.exists(imported->id)) {
        std::string existing = imported->id;
        if (const auto old = store_.load(imported->id)) {
            existing = old->name;
        }
        if (!confirm(i18n::tr("replace ") + existing)) {
            return;
        }
    }
    const auto at = now();
    if (imported->created == 0) {
        imported->created = at;
    }
    if (auto result = store_.save(*imported, at); !result) {
        message(i18n::tr("Import failed: ") + result.error, ToastTone::Error);
        return;
    }
    const auto count = imported->size();
    switch_campaign(imported->id);
    message(i18n::tr("Imported ") + campaign_.name + i18n::tr(": ") + std::to_string(count) + i18n::tr(" entries"), ToastTone::Success);
}

// ---------------------------------------------------------------------------
// Helpers

void CampaignScreen::prompt(const std::string& title, const std::string& text, const std::string& placeholder,
                            std::function<void(const std::string&)> done, uint32_t max_length) {
    view::widgets::TextPromptOptions options;
    options.title = title;
    options.text = text;
    options.placeholder = placeholder;
    options.max_length = max_length;
    prompt_->open(
        options,
        [this, done](const std::string& typed) {
            refresh_hints();
            if (done) {
                done(typed);
            }
        },
        [this]() { refresh_hints(); });
    refresh_hints();
}

void CampaignScreen::save() {
    if (auto result = store_.save(campaign_, now()); !result) {
        LOG_WARN("campaign: could not save: {}", result.error);
        message(i18n::tr("Could not save: ") + result.error, ToastTone::Error);
    }
}

void CampaignScreen::message(const std::string& text, ToastTone tone) {
    if (toast_) {
        toast_->show(text, tone, 2200);
    }
}

bool CampaignScreen::confirm(const std::string& what) {
    const uint32_t tick = lv_tick_get();
    if (pending_confirm_ == what && lv_tick_elaps(pending_confirm_at_) < 3000) {
        pending_confirm_.clear();
        return true;
    }
    pending_confirm_ = what;
    pending_confirm_at_ = tick;
    message(i18n::tr("Press again to ") + what, ToastTone::Warning);
    return false;
}

std::string CampaignScreen::entry_summary(const Entry& entry) const {
    std::string summary;
    if (entry.type == EntryType::Session) {
        summary = entry.field("date");
        const std::string latest = !entry.log.empty() ? entry.log.back().text : first_line(entry.notes);
        if (!latest.empty()) {
            summary += (summary.empty() ? "" : i18n::tr(": ")) + latest;
        }
        return summary;
    }
    int used = 0;
    for (const auto& field : model::campaign::fields_for(entry.type)) {
        const auto value = campaign_.field_display(entry, field);
        if (value.empty()) {
            continue;
        }
        summary += (summary.empty() ? "" : i18n::tr(", ")) + value;
        if (++used == 2) {
            break;
        }
    }
    if (summary.empty()) {
        summary = first_line(entry.notes);
    }
    if (summary.empty() && !entry.tags.empty()) {
        summary = "#" + entry.tags.front();
    }
    return summary;
}

std::size_t CampaignScreen::row_index() const {
    return list_ ? list_->selected() : 0;
}

const CampaignScreen::Row* CampaignScreen::selected_row() const {
    const auto index = row_index();
    return index < rows_.size() ? &rows_[index] : nullptr;
}

model::campaign::Entry* CampaignScreen::current_entry() {
    return campaign_.find(top().entry_id);
}

// ---------------------------------------------------------------------------
// Hints

view::KeyHints CampaignScreen::hints() const {
    if (prompt_ && prompt_->is_open()) {
        return {{"ENT", i18n::tr("Save")}, {"ESC", i18n::tr("Cancel")}};
    }
    switch (top().mode) {
        case Mode::Hub:
            return {{"ENT", i18n::tr("Open")}, {"S", i18n::tr("Search")}, {"L", i18n::tr("Log")}, {"H", i18n::tr("Help")}};
        case Mode::List:
            return {{"ENT", i18n::tr("Open")}, {"N", i18n::tr("New")}, {"BKSP x2", i18n::tr("Delete")}, {"H", i18n::tr("Help")}};
        case Mode::Entry:
            return {{"E", i18n::tr("Edit")}, {"N", i18n::tr("Notes")}, {"L", i18n::tr("Links")}, {"H", i18n::tr("Help")}};
        case Mode::Edit:
            return {{"ENT", i18n::tr("Change")}, {"BKSP x2", i18n::tr("Clear")}, {"ESC", i18n::tr("Done")}, {"H", i18n::tr("Help")}};
        case Mode::Links:
            return {{"ENT", i18n::tr("Open")}, {"A", i18n::tr("Add")}, {"BKSP x2", i18n::tr("Remove")}, {"H", i18n::tr("Help")}};
        case Mode::Search:
            return {{"Fn+F/X", i18n::tr("Move")}, {"ENT", i18n::tr("Open")}, {"ESC", i18n::tr("Back")}};
        case Mode::Picker:
            return {{"Fn+F/X", i18n::tr("Move")}, {"ENT", i18n::tr("Pick")}, {"ESC", i18n::tr("Cancel")}};
        case Mode::Log:
            if (log_list_focus_) {
                return {{"E", i18n::tr("Edit")}, {"BKSP x2", i18n::tr("Delete")}, {"D x2", i18n::tr("End")}, {"TAB", i18n::tr("Type")}};
            }
            return {{"ENT", i18n::tr("Add")}, {"TAB", i18n::tr("Lines")}, {"ESC", i18n::tr("Back")}};
        case Mode::Campaigns:
            return {{"ENT", i18n::tr("Open")}, {"N", i18n::tr("New")}, {"E", i18n::tr("Export")}, {"I", i18n::tr("Import")}};
        case Mode::Import:
            return {{"ENT", i18n::tr("Import")}, {"ESC", i18n::tr("Back")}, {"H", i18n::tr("Help")}};
        case Mode::Help:
            break;
    }
    return {{"F/X", i18n::tr("Scroll")}, {"ESC", i18n::tr("Back")}};
}

view::KeyHints CampaignScreen::help() const {
    if (editor_ && editor_->is_open()) {
        return {
            {i18n::tr("Type"), i18n::tr("Write the notes")},
            {"TAB (Fn+M)", i18n::tr("Save the notes and close")},
            {"ESC", i18n::tr("Close without saving")},
            {"", i18n::tr("(twice when there are changes)")},
            {"Fn+F/X/Z/C", i18n::tr("Move the cursor")},
            {"Fn+K / Fn+N", i18n::tr("Line start / end")},
            {"", i18n::tr("(twice: start / end of the note)")},
            {"Fn+L", i18n::tr("Page up")},
            {"ENTER", i18n::tr("New line")},
            {"[[", i18n::tr("Link another entry")},
        };
    }
    if (prompt_ && prompt_->is_open()) {
        return {{"ENTER", i18n::tr("Save")}, {"ESC", i18n::tr("Cancel")}, {"Fn+Z / Fn+C", i18n::tr("Move the cursor")}};
    }
    const view::KeyHints guide = {{i18n::tr("H or ?"), i18n::tr("Full guide")}};
    view::KeyHints rows;
    switch (top().mode) {
        case Mode::Hub:
            rows = {
                {"F X Z C", i18n::tr("Choose a type")},
                {"ENTER or SPACE", i18n::tr("Open the type")},
                {"1 - 6", i18n::tr("Open a type directly")},
                {"N", i18n::tr("New entry of the chosen type")},
                {"S or /", i18n::tr("Search everything")},
                {"L", i18n::tr("Session log for notes in play")},
                {"P", i18n::tr("Campaigns, export, import")},
            };
            break;
        case Mode::List:
            rows = {
                {"F / X", i18n::tr("Choose an entry")},
                {"Fn+L / Fn+M", i18n::tr("Page up / down")},
                {"ENTER", i18n::tr("Open it")},
                {"N", i18n::tr("New entry")},
                {i18n::tr("BKSP twice"), i18n::tr("Delete it")},
                {"S or /", i18n::tr("Search")},
                {"ESC", i18n::tr("Back to the hub")},
            };
            break;
        case Mode::Entry:
            rows = {
                {"F / X", i18n::tr("Scroll")},
                {"Fn+L / Fn+M", i18n::tr("Page up / down")},
                {"Z / C", i18n::tr("Previous / next entry")},
                {"E or ENTER", i18n::tr("Edit name, fields, tags")},
                {"N", i18n::tr("Write notes")},
                {"L", i18n::tr("Links to and from it")},
                {"T", i18n::tr("Tags")},
                {"R", i18n::tr("Rename")},
                {i18n::tr("BKSP twice"), i18n::tr("Delete it")},
                {"S or /", i18n::tr("Search")},
                {"ESC", i18n::tr("Back to the list")},
            };
            break;
        case Mode::Edit:
            rows = {
                {"F / X", i18n::tr("Choose a field")},
                {"ENTER or E", i18n::tr("Change it")},
                {i18n::tr("BKSP twice"), i18n::tr("Clear it")},
                {"ESC", i18n::tr("Back to the entry")},
            };
            break;
        case Mode::Links:
            rows = {
                {"F / X", i18n::tr("Choose a link")},
                {"ENTER", i18n::tr("Go to that entry")},
                {"A", i18n::tr("Link another entry")},
                {i18n::tr("BKSP twice"), i18n::tr("Remove a Related link")},
                {"ESC", i18n::tr("Back")},
            };
            break;
        case Mode::Search:
            return {
                {i18n::tr("Type"), i18n::tr("Words to find, or #tag")},
                {"Fn+F / Fn+X", i18n::tr("Choose a result")},
                {"ENTER", i18n::tr("Open it")},
                {"ESC", i18n::tr("Back")},
            };
        case Mode::Picker:
            return {
                {i18n::tr("Type"), i18n::tr("Narrow the list")},
                {"Fn+F / Fn+X", i18n::tr("Choose")},
                {"ENTER", i18n::tr("Pick it, or make a new one")},
                {"ESC", i18n::tr("Cancel")},
            };
        case Mode::Log:
            if (log_list_focus_) {
                rows = {
                    {"F / X", i18n::tr("Choose a line")},
                    {"E or ENTER", i18n::tr("Edit the line")},
                    {i18n::tr("BKSP twice"), i18n::tr("Delete the line")},
                    {"D twice", i18n::tr("End the session")},
                    {"TAB or ESC", i18n::tr("Back to typing")},
                };
                break;
            }
            return {
                {i18n::tr("Type, ENTER"), i18n::tr("Add a note with the time")},
                {i18n::tr("ENTER (empty)"), i18n::tr("Start a session")},
                {"TAB or Fn+X", i18n::tr("Go to the lines to edit")},
                {"ESC", i18n::tr("Back")},
            };
        case Mode::Campaigns:
            rows = {
                {"F / X", i18n::tr("Choose a campaign")},
                {"ENTER", i18n::tr("Open the campaign")},
                {"N", i18n::tr("New campaign")},
                {"R", i18n::tr("Rename")},
                {"E", i18n::tr("Export as Markdown and JSON")},
                {"I", i18n::tr("Import from import/")},
                {i18n::tr("BKSP twice"), i18n::tr("Delete (kept in deleted/)")},
                {"ESC", i18n::tr("Back")},
            };
            break;
        case Mode::Import:
            rows = {
                {"F / X", i18n::tr("Choose a file")},
                {"ENTER", i18n::tr("Import it")},
                {"U", i18n::tr("Look for files again")},
                {"ESC", i18n::tr("Back")},
            };
            break;
        case Mode::Help:
            return {{"F / X", i18n::tr("Scroll")}, {"Fn+L / Fn+M", i18n::tr("Page up / down")}, {i18n::tr("ESC or H"), i18n::tr("Back")}};
    }
    rows.insert(rows.end(), guide.begin(), guide.end());
    return rows;
}

} // namespace screen
