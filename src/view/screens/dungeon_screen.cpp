/*
 * SPDX-License-Identifier: MIT
 */

#include "dungeon_screen.h"

#include "asset_manager.h"
#include "bindings.h"
#include "campaign.h"
#include "logger.h"
#include "table_tools.h"
#include "theme.h"
#include "ui_const.h"
#include "i18n.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace screen {
namespace {

using model::dungeon::Dungeon;
using model::dungeon::RoomRole;
using view::widgets::ToastTone;

constexpr int32_t kPad = 4;
constexpr int32_t kContentHeight = 110;
constexpr int32_t kListY = 22;
constexpr int32_t kMapY = 16;
constexpr int32_t kMapHeight = 79;
constexpr int32_t kStripY = 96;
constexpr uint32_t kWanderTickMs = 30;
constexpr uint32_t kWanderRollMs = 650;
constexpr uint32_t kWanderFadeMs = 220;
constexpr uint32_t kDigitsMs = 900;

// Remember the zoom while the app runs.
int g_zoom = 0;

const lv_font_t* or_default(const lv_font_t* font, const lv_font_t* fallback) {
    return font ? font : fallback;
}

void show(lv_obj_t* obj, bool visible) {
    if (!obj) return;
    if (visible) {
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }
}

void set_text(lv_obj_t* label, const std::string& text) {
    const char* current = lv_label_get_text(label);
    if (!current || std::strcmp(current, text.c_str()) != 0) {
        lv_label_set_text(label, text.c_str());
    }
}

int32_t text_width(lv_obj_t* label, const std::string& text) {
    lv_point_t size{};
    lv_text_get_size(&size, text.c_str(), lv_obj_get_style_text_font(label, LV_PART_MAIN), 0, 0, LV_COORD_MAX,
                     LV_TEXT_FLAG_NONE);
    return size.x;
}

// Cuts text to one line that fits the label's width, ending in "...".
std::string fit_line(lv_obj_t* label, const std::string& text) {
    const lv_font_t* font = lv_obj_get_style_text_font(label, LV_PART_MAIN);
    const int32_t width = lv_obj_get_style_width(label, LV_PART_MAIN);
    if (!font || width <= 0 || LV_COORD_IS_PCT(width)) {
        return text;
    }
    if (text.find('\n') == std::string::npos && text_width(label, text) <= width) {
        return text;
    }
    std::size_t low = 0;
    std::size_t high = std::min(text.size(), text.find('\n'));
    while (low < high) {
        const std::size_t mid = (low + high + 1) / 2;
        if (text_width(label, text.substr(0, mid) + "...") <= width) {
            low = mid;
        } else {
            high = mid - 1;
        }
    }
    while (low > 0 && (static_cast<unsigned char>(text[low]) & 0xC0U) == 0x80U) {
        --low;
    }
    std::string cut = text.substr(0, low);
    while (!cut.empty() && (cut.back() == ' ' || cut.back() == ',' || cut.back() == ';' || cut.back() == '.')) {
        cut.pop_back();
    }
    return cut + "...";
}

void set_line(lv_obj_t* label, const std::string& text) {
    set_text(label, fit_line(label, text));
}

const char* kGuide =
    i18n::tr("N makes a new dungeon from your options. Walk the map with the arrow keys; "
    "the line under the map says what is in the room. ENTER opens the room. "
    "S saves the whole dungeon to the campaign hub.\n"
    "\n"
    "THE MAP\n"
    "F / X / Z / C  -  walk to the next room up, down, left, right\n"
    "1 to 9  -  jump to a room by number (type two digits quickly for 10+)\n"
    "ENTER  -  everything in the room\n"
    "M, + or -  -  zoom: whole map, near, close\n"
    "N or SPACE  -  new dungeon (new seed, same options)\n"
    "R  -  reroll what is in the selected room\n"
    "V  -  mark the room visited (shaded on the map)\n"
    "L  -  list of rooms     I  -  overview\n"
    "W  -  roll a wandering encounter (d6)\n"
    "O  -  options and seed     D  -  earlier dungeons\n"
    "S  -  save to the campaign hub\n"
    "U  -  reload content after changing your files\n"
    "ESC  -  back one step\n"
    "\n"
    "READING THE MAP\n"
    "The arrow under room 1 is the way in. The goal room has a coloured outline. "
    "Small blocks on corridors are doors: plain doors, locked doors (amber) and "
    "trapped doors (red). A dashed corridor is a secret door. Zoomed in, dots on "
    "a room show an encounter (red), a trap or hazard (amber), treasure (green) "
    "and someone to talk to.\n"
    "\n"
    "IN A ROOM\n"
    "Z / C  -  previous / next room\n"
    "F / X  -  scroll\n"
    "R  reroll,  V  visited,  S  save,  ENTER or ESC  back to the map\n"
    "\n"
    "Encounters say who is there, what they are doing and how hard a fight it "
    "would be: trivial, easy, fair fight, tough or deadly. Use whatever your game "
    "has that fits. The goal room has the dungeon's goal, a guardian one step "
    "harder than usual and a hoard. Clues can point to other rooms by number.\n"
    "\n"
    "OPTIONS (O)\n"
    "Theme: crypt, cave, ruined keep, sewer, wizard tower, temple, mine, bandit "
    "hideout, sunken ruin, fungal deep. Size: small (5-7 rooms) to sprawling "
    "(17-24). Difficulty changes how many rooms hold threats, traps and "
    "treasure, how tough the threats are and how many doors are locked or "
    "trapped. Layout: branching, winding (one long path), looping (several ways "
    "round) or hub (a great hall with wings).\n"
    "Any picks at random each time. Z / C change the selected option, ENTER "
    "lists every choice, BKSP sets it back to Any.\n"
    "\n"
    "SEEDS\n"
    "Each dungeon has a seed, shown in the overview and on the options screen. "
    "The same seed and options always build the same dungeon, so you can share "
    "one or rebuild it later. On the options screen, ENTER on the Seed row lets "
    "you type a seed; any word works as a seed too. Rerolled rooms are kept in "
    "the saved dungeon, not in the seed.\n"
    "\n"
    "SAVING\n"
    "S adds a Dungeon entry to the current campaign in the campaign hub (4): "
    "theme, difficulty, status (how many rooms are visited) and seed go in the "
    "fields, the overview and every room in the notes. Saving the same dungeon "
    "again asks first. The last 12 dungeons stay on D, with the rooms you "
    "marked visited.\n"
    "\n"
    "YOUR OWN CONTENT\n"
    "Put .json files in the content folder shown below. Tables such as "
    "dungeon.room.theme.<theme> and dungeon.creature.theme.<theme> can be "
    "replaced or added for a new theme: copy dungeon/themes.json with the same "
    "id and add your theme. When a table for a theme is missing, the .any table "
    "is used. Full details are in assets/data/README.md.");

} // namespace

DungeonScreen::DungeonScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets,
                             services::Services& services)
    : BaseScreen(view_model, assets, services) {
    engine_.load(services.content);
    for (const auto& issue : engine_.issues()) {
        LOG_WARN("dungeon: {}", issue.to_string());
    }
    load_state();
    zoom_ = g_zoom;
    init();
}

DungeonScreen::~DungeonScreen() {
    stop_wander();
}

// ---------------------------------------------------------------------------
// Building

void DungeonScreen::build_content(lv_obj_t* content) {
    const auto* bold12 = or_default(assets().load_standard_font(12), &lv_font_montserrat_12);
    const auto* small = or_default(assets().load_standard_font(10, app::StandardFontWeight::Regular),
                                   &lv_font_montserrat_10);

    header_ = lv_label_create(content);
    lv_obj_set_width(header_, 200);
    lv_label_set_long_mode(header_, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(header_, bold12, 0);
    lv_obj_set_height(header_, lv_font_get_line_height(bold12));
    lv_obj_set_pos(header_, kPad + 4, 1);

    badge_ = lv_label_create(content);
    lv_obj_set_width(badge_, 100);
    lv_label_set_long_mode(badge_, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(badge_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_font(badge_, small, 0);
    lv_obj_set_height(badge_, lv_font_get_line_height(small));
    lv_obj_set_pos(badge_, view::kScreenWidth - 100 - kPad - 4, 3);

    build_map(content);
    build_room(content);
    build_wander(content);

    list_ = std::make_unique<view::widgets::ListView>(content, view_model(), assets());
    list_->build();
    lv_obj_set_size(list_->root(), LV_PCT(100), kContentHeight - kListY);
    lv_obj_set_pos(list_->root(), 0, kListY);
    list_->set_on_activate([this](std::size_t index) {
        if (mode_ == Mode::Rooms) {
            show_room(static_cast<int>(index));
        } else if (mode_ == Mode::Options) {
            const auto& options = engine_.generator().options;
            options_selected_ = index;
            if (index < options.size()) {
                show_choices(options[index].key);
            } else {
                enter_seed();
            }
        } else if (mode_ == Mode::Choices) {
            const auto* option = engine_.generator().option(choice_option_);
            if (!option) return;
            std::string id;
            if (option->any) {
                id = index == 0 ? model::npc::kAny
                                : (index - 1 < option->choices.size() ? option->choices[index - 1].id : "");
            } else if (index < option->choices.size()) {
                id = option->choices[index].id;
            }
            if (id.empty()) return;
            if (setting(option->key) != id) {
                state_.settings[option->key] = id;
                options_changed_ = true;
                save_state();
            }
            show_options(options_selected_);
        } else if (mode_ == Mode::Earlier) {
            if (index < state_.history.size()) {
                viewing_ = index;
                room_ = 0;
                show_map();
                map_->reveal();
                message(i18n::tr("Opened ") + engine_.name(*current()));
            }
        }
    });

    guide_ = std::make_unique<view::widgets::DetailView>(content, view_model(), assets());
    guide_->build();
    show(guide_->root(), false);

    auto* screen_root = lv_obj_get_screen(content);
    toast_ = std::make_unique<view::widgets::Toast>(screen_root, view_model(), assets());
    toast_->build();
    prompt_ = std::make_unique<view::widgets::TextPrompt>(screen_root, view_model(), assets());
    prompt_->build();

    reactive::observe_obj(header_, view_model().dark_mode_subject(), theme_cb, this);

    const bool fresh = engine_.ready() && state_.history.empty();
    if (fresh) {
        auto dungeon = engine_.generate(state_.settings,
                                        static_cast<model::dungeon::Seed>(
                                            services().random.range(0, static_cast<int>(model::dungeon::kSeedMask))));
        dungeon.time = model::table::wall_clock_now();
        state_.history.add(std::move(dungeon));
        save_state();
    }
    show_map();
    if (fresh) {
        map_->reveal();
    }
}

void DungeonScreen::build_map(lv_obj_t* parent) {
    const auto* bold11 = or_default(assets().load_standard_font(11), &lv_font_montserrat_10);
    const auto* small = or_default(assets().load_standard_font(10, app::StandardFontWeight::Regular),
                                   &lv_font_montserrat_10);
    const auto* number = or_default(assets().load_standard_font(9), &lv_font_montserrat_10);

    map_frame_ = lv_obj_create(parent);
    lv_obj_remove_style_all(map_frame_);
    lv_obj_set_pos(map_frame_, kPad, kMapY);
    lv_obj_set_size(map_frame_, view::kScreenWidth - 2 * kPad, kMapHeight);
    lv_obj_set_style_radius(map_frame_, 6, 0);
    lv_obj_set_style_bg_opa(map_frame_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(map_frame_, 1, 0);
    lv_obj_set_style_clip_corner(map_frame_, true, 0);
    lv_obj_clear_flag(map_frame_, LV_OBJ_FLAG_SCROLLABLE);

    map_ = std::make_unique<view::widgets::DungeonMap>(map_frame_);
    map_->build();
    lv_obj_set_size(map_->root(), view::kScreenWidth - 2 * kPad - 2, kMapHeight - 2);
    lv_obj_set_pos(map_->root(), 1, 1);
    map_->set_font(number);
    map_->set_zoom(zoom_);

    strip_title_ = lv_label_create(parent);
    lv_obj_set_width(strip_title_, 150);
    lv_label_set_long_mode(strip_title_, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(strip_title_, bold11, 0);
    lv_obj_set_height(strip_title_, lv_font_get_line_height(bold11));
    lv_obj_set_pos(strip_title_, kPad + 4, kStripY);

    strip_info_ = lv_label_create(parent);
    lv_obj_set_width(strip_info_, 150);
    lv_label_set_long_mode(strip_info_, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(strip_info_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_font(strip_info_, small, 0);
    lv_obj_set_height(strip_info_, lv_font_get_line_height(small));
    lv_obj_set_pos(strip_info_, view::kScreenWidth - 150 - kPad - 4, kStripY + 1);
}

void DungeonScreen::build_room(lv_obj_t* parent) {
    const auto* bold12 = or_default(assets().load_standard_font(12), &lv_font_montserrat_12);
    const auto* bold11 = or_default(assets().load_standard_font(11), &lv_font_montserrat_10);
    const auto* body = or_default(assets().load_standard_font(12, app::StandardFontWeight::Regular),
                                  &lv_font_montserrat_12);
    const auto* small = or_default(assets().load_standard_font(10, app::StandardFontWeight::Regular),
                                   &lv_font_montserrat_10);

    room_view_ = lv_obj_create(parent);
    lv_obj_remove_style_all(room_view_);
    lv_obj_set_size(room_view_, LV_PCT(100), kContentHeight);
    lv_obj_clear_flag(room_view_, LV_OBJ_FLAG_SCROLLABLE);

    room_title_ = lv_label_create(room_view_);
    lv_obj_set_width(room_title_, 220);
    lv_label_set_long_mode(room_title_, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(room_title_, bold12, 0);
    lv_obj_set_pos(room_title_, kPad + 4, 3);

    room_badge_ = lv_label_create(room_view_);
    lv_obj_set_width(room_badge_, 80);
    lv_label_set_long_mode(room_badge_, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(room_badge_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_font(room_badge_, bold11, 0);
    lv_obj_set_pos(room_badge_, view::kScreenWidth - 80 - kPad - 4, 4);

    room_scroll_ = lv_obj_create(room_view_);
    lv_obj_remove_style_all(room_scroll_);
    lv_obj_set_pos(room_scroll_, kPad, 20);
    lv_obj_set_size(room_scroll_, view::kScreenWidth - 2 * kPad, 76);
    lv_obj_set_style_radius(room_scroll_, 6, 0);
    lv_obj_set_style_bg_opa(room_scroll_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(room_scroll_, 1, 0);
    lv_obj_set_style_pad_hor(room_scroll_, 8, 0);
    lv_obj_set_style_pad_ver(room_scroll_, 4, 0);
    lv_obj_set_scroll_dir(room_scroll_, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(room_scroll_, LV_SCROLLBAR_MODE_AUTO);

    room_text_ = lv_label_create(room_scroll_);
    lv_obj_set_width(room_text_, LV_PCT(100));
    lv_label_set_long_mode(room_text_, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(room_text_, body, 0);
    lv_obj_set_style_text_line_space(room_text_, 1, 0);

    room_footer_ = lv_label_create(room_view_);
    lv_obj_set_width(room_footer_, view::kScreenWidth - 2 * kPad - 8);
    lv_label_set_long_mode(room_footer_, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(room_footer_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_font(room_footer_, small, 0);
    lv_obj_set_pos(room_footer_, kPad + 4, 98);

    show(room_view_, false);
}

void DungeonScreen::build_wander(lv_obj_t* parent) {
    const auto* bold12 = or_default(assets().load_standard_font(12), &lv_font_montserrat_12);
    const auto* body = or_default(assets().load_standard_font(14, app::StandardFontWeight::Regular),
                                  &lv_font_montserrat_14);
    const auto* small = or_default(assets().load_standard_font(10, app::StandardFontWeight::Regular),
                                   &lv_font_montserrat_10);
    const auto* die_font = or_default(assets().load_standard_font(16), &lv_font_montserrat_16);

    wander_ = lv_obj_create(parent);
    lv_obj_remove_style_all(wander_);
    lv_obj_set_size(wander_, LV_PCT(100), kContentHeight);
    lv_obj_clear_flag(wander_, LV_OBJ_FLAG_SCROLLABLE);

    wander_title_ = lv_label_create(wander_);
    lv_obj_set_width(wander_title_, view::kScreenWidth - 2 * kPad - 8);
    lv_label_set_long_mode(wander_title_, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(wander_title_, bold12, 0);
    lv_obj_set_pos(wander_title_, kPad + 4, 3);

    wander_die_ = std::make_unique<view::widgets::DieShape>(wander_, 46);
    wander_die_->build();
    wander_die_->set_kind(view::widgets::DieKind::D6);
    wander_die_->set_font(die_font);
    lv_obj_set_pos(wander_die_->root(), 14, 36);

    wander_text_ = lv_label_create(wander_);
    lv_obj_set_width(wander_text_, view::kScreenWidth - 84);
    lv_label_set_long_mode(wander_text_, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(wander_text_, body, 0);
    lv_obj_set_style_text_line_space(wander_text_, 1, 0);
    lv_obj_set_pos(wander_text_, 74, 24);
    lv_obj_set_height(wander_text_, 72);

    wander_footer_ = lv_label_create(wander_);
    lv_obj_set_width(wander_footer_, view::kScreenWidth - 2 * kPad - 8);
    lv_label_set_long_mode(wander_footer_, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(wander_footer_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_font(wander_footer_, small, 0);
    lv_obj_set_pos(wander_footer_, kPad + 4, 98);

    show(wander_, false);
}

// ---------------------------------------------------------------------------
// Helpers

Dungeon* DungeonScreen::current() {
    return viewing_ < state_.history.size() ? &state_.history.at(viewing_) : nullptr;
}

const Dungeon* DungeonScreen::current() const {
    return viewing_ < state_.history.size() ? &state_.history.at(viewing_) : nullptr;
}

std::string DungeonScreen::setting(const std::string& key) const {
    const auto* option = engine_.ready() ? engine_.generator().option(key) : nullptr;
    const auto it = state_.settings.find(key);
    if (it != state_.settings.end() && option &&
        (it->second == model::npc::kAny ? option->any : option->find(it->second) != nullptr)) {
        return it->second;
    }
    return option ? option->default_id() : std::string(model::npc::kAny);
}

std::string DungeonScreen::choice_label(const std::string& option_key, const std::string& id) const {
    if (id.empty() || id == model::npc::kAny) {
        return i18n::tr("Any");
    }
    return engine_.choice_name(option_key, id);
}

// ---------------------------------------------------------------------------
// Modes

void DungeonScreen::set_mode(Mode mode) {
    if (mode != Mode::Wander) {
        stop_wander();
    }
    mode_ = mode;
    const bool list_mode = mode == Mode::Rooms || mode == Mode::Options || mode == Mode::Choices ||
                           mode == Mode::Earlier;
    const bool map_mode = mode == Mode::Map;
    show(map_frame_, map_mode);
    show(strip_title_, map_mode);
    show(strip_info_, map_mode);
    show(list_->root(), list_mode);
    show(header_, map_mode || list_mode);
    show(badge_, map_mode || list_mode);
    show(room_view_, mode == Mode::Room);
    show(wander_, mode == Mode::Wander);
    show(guide_->root(), mode == Mode::Help || mode == Mode::Overview);
    pending_confirm_.clear();
    digits_.clear();
    apply_theme();
    refresh_hints();
}

void DungeonScreen::show_map() {
    set_mode(Mode::Map);
    if (!engine_.ready()) {
        set_line(header_, i18n::tr("No dungeon generator"));
        set_line(badge_, "");
        map_->set_dungeon(nullptr);
        set_line(strip_title_, "");
        set_line(strip_info_, "");
        message(i18n::tr("Dungeon content is missing. H shows the problems"), ToastTone::Error);
        return;
    }
    refresh_map();
}

void DungeonScreen::refresh_map() {
    auto* dungeon = current();
    if (!dungeon) {
        set_line(header_, i18n::tr("No dungeon yet"));
        set_line(badge_, i18n::tr("N makes one"));
        map_->set_dungeon(nullptr);
        return;
    }
    room_ = std::clamp(room_, 0, static_cast<int>(dungeon->rooms.size()) - 1);
    const auto name = engine_.name(*dungeon);
    std::string badge = engine_.summary(*dungeon);
    if (!dungeon->saved_id.empty()) {
        badge = i18n::tr("Saved  ") + badge;
    }
    // The name gets the room it needs (up to 205 px), the badge the rest.
    const int32_t total = view::kScreenWidth - 2 * kPad - 8;
    const int32_t name_width = std::min<int32_t>(205, text_width(header_, name) + 2);
    lv_obj_set_width(header_, name_width);
    const int32_t badge_width = std::max<int32_t>(40, total - name_width - 8);
    lv_obj_set_width(badge_, badge_width);
    lv_obj_set_x(badge_, view::kScreenWidth - badge_width - kPad - 4);
    set_line(header_, name);
    set_line(badge_, badge);
    map_->set_dungeon(dungeon);
    map_->set_selected(room_, false);
    refresh_strip();
}

void DungeonScreen::refresh_strip() {
    const auto* dungeon = current();
    if (!dungeon) return;
    const auto& room = dungeon->rooms[static_cast<std::size_t>(room_)];
    std::string title = engine_.room_title(*dungeon, room_);
    if (room.role == RoomRole::Entrance) title += i18n::tr("  (way in)");
    if (room.role == RoomRole::Goal) title += i18n::tr("  (goal)");
    std::string info = engine_.room_summary(*dungeon, room_);
    if (room.visited) info = i18n::tr("Visited.  ") + info;
    const int32_t total = view::kScreenWidth - 2 * kPad - 8;
    const int32_t title_width = std::min<int32_t>(190, text_width(strip_title_, title) + 2);
    lv_obj_set_width(strip_title_, title_width);
    const int32_t info_width = std::max<int32_t>(40, total - title_width - 8);
    lv_obj_set_width(strip_info_, info_width);
    lv_obj_set_x(strip_info_, view::kScreenWidth - info_width - kPad - 4);
    set_line(strip_title_, title);
    set_line(strip_info_, info);
    const auto colors = view::palette(view_model().is_dark_mode());
    lv_obj_set_style_text_color(strip_title_, room.role == RoomRole::Goal ? colors.warning : colors.primary, 0);
}

void DungeonScreen::select_room(int room) {
    const auto* dungeon = current();
    if (!dungeon || room < 0 || room >= static_cast<int>(dungeon->rooms.size())) return;
    room_ = room;
    map_->set_selected(room_, true);
    refresh_strip();
}

void DungeonScreen::show_room(int room) {
    const auto* dungeon = current();
    if (!dungeon || room < 0 || room >= static_cast<int>(dungeon->rooms.size())) return;
    room_ = room;
    const auto& r = dungeon->rooms[static_cast<std::size_t>(room)];
    set_text(room_title_, engine_.room_title(*dungeon, room));
    std::string badge;
    if (r.role == RoomRole::Entrance) badge = i18n::tr("Way in");
    if (r.role == RoomRole::Goal) badge = i18n::tr("Goal");
    if (r.visited) badge += badge.empty() ? i18n::tr("Visited") : i18n::tr(", visited");
    set_text(room_badge_, badge);
    set_text(room_text_, engine_.room_text(*dungeon, room));
    lv_obj_scroll_to_y(room_scroll_, 0, LV_ANIM_OFF);
    set_text(room_footer_, std::to_string(room + 1) + i18n::tr(" of ") + std::to_string(dungeon->rooms.size()) +
                               i18n::tr("   Z / C other rooms   F / X scroll"));
    if (mode_ != Mode::Room) {
        set_mode(Mode::Room);
    }
    const auto colors = view::palette(view_model().is_dark_mode());
    lv_obj_set_style_text_color(room_title_, r.role == RoomRole::Goal ? colors.warning : colors.primary, 0);
}

void DungeonScreen::show_rooms() {
    const auto* dungeon = current();
    if (!dungeon) return;
    std::vector<view::widgets::ListItem> items;
    for (int i = 0; i < static_cast<int>(dungeon->rooms.size()); ++i) {
        const auto& room = dungeon->rooms[static_cast<std::size_t>(i)];
        view::widgets::ListItem item;
        item.title = engine_.room_title(*dungeon, i);
        item.subtitle = engine_.room_summary(*dungeon, i);
        if (room.role == RoomRole::Entrance) {
            item.icon = view::ICON_SIGN_OUT;
            item.badge = i18n::tr("way in");
        } else if (room.role == RoomRole::Goal) {
            item.icon = view::ICON_SKULL;
            item.badge = i18n::tr("goal");
        }
        if (room.visited) {
            item.badge = item.badge.empty() ? i18n::tr("visited") : item.badge + i18n::tr(", visited");
            item.dimmed = true;
        }
        items.push_back(std::move(item));
    }
    list_->set_empty_text(i18n::tr("No rooms."));
    list_->set_items(std::move(items));
    list_->set_selected(static_cast<std::size_t>(room_));
    set_mode(Mode::Rooms);
    set_line(header_, i18n::tr("Rooms"));
    lv_obj_set_width(header_, 150);
    lv_obj_set_width(badge_, 150);
    lv_obj_set_x(badge_, view::kScreenWidth - 150 - kPad - 4);
    set_line(badge_, std::to_string(dungeon->visited_count()) + i18n::tr(" of ") + std::to_string(dungeon->rooms.size()) +
                         i18n::tr(" visited"));
}

void DungeonScreen::show_overview() {
    const auto* dungeon = current();
    if (!dungeon) return;
    guide_->set_title(engine_.name(*dungeon));
    std::string text = engine_.overview_text(*dungeon);
    text += i18n::tr("\n\nPROGRESS\n") + std::to_string(dungeon->visited_count()) + i18n::tr(" of ") +
            std::to_string(dungeon->rooms.size()) + i18n::tr(" rooms visited.");
    if (!dungeon->saved_id.empty()) {
        text += i18n::tr(" Saved to ") + (dungeon->saved_campaign.empty() ? std::string(i18n::tr("the campaign")) : dungeon->saved_campaign) +
                ".";
    }
    guide_->set_body(text);
    set_mode(Mode::Overview);
}

void DungeonScreen::show_wander() {
    if (mode_ != Mode::Wander) {
        before_wander_ = mode_;
    }
    set_mode(Mode::Wander);
    roll_wandering();
}

void DungeonScreen::show_options(std::size_t select) {
    if (!engine_.ready()) return;
    std::vector<view::widgets::ListItem> items;
    for (const auto& option : engine_.generator().options) {
        view::widgets::ListItem item;
        const auto id = setting(option.key);
        item.title = option.label + ":  " + choice_label(option.key, id);
        if (id == model::npc::kAny) {
            item.subtitle = i18n::tr("Picked at random");
        } else if (const auto* choice = option.find(id)) {
            item.subtitle = choice->description;
        }
        item.badge = std::to_string(option.choices.size());
        item.dimmed = id == model::npc::kAny;
        items.push_back(std::move(item));
    }
    {
        view::widgets::ListItem item;
        item.icon = view::ICON_DICE;
        const auto* dungeon = current();
        item.title = i18n::tr("Seed:  ") + (dungeon ? model::dungeon::seed_code(dungeon->seed) : std::string("-"));
        item.subtitle = i18n::tr("ENTER types a seed and builds that dungeon");
        items.push_back(std::move(item));
    }
    const auto count = items.size();
    list_->set_empty_text(i18n::tr("No options."));
    list_->set_items(std::move(items));
    list_->set_selected(std::min(select, count - 1));
    set_mode(Mode::Options);
    set_line(header_, i18n::tr("Options"));
    lv_obj_set_width(header_, 150);
    lv_obj_set_width(badge_, 150);
    lv_obj_set_x(badge_, view::kScreenWidth - 150 - kPad - 4);
    set_line(badge_, i18n::tr("N new dungeon"));
}

void DungeonScreen::show_choices(const std::string& option_key) {
    const auto* option = engine_.ready() ? engine_.generator().option(option_key) : nullptr;
    if (!option) return;
    choice_option_ = option_key;
    const auto current_id = setting(option_key);
    std::vector<view::widgets::ListItem> items;
    std::size_t select = 0;
    if (option->any) {
        view::widgets::ListItem item;
        item.title = i18n::tr("Any");
        item.subtitle = i18n::tr("Picked at random");
        item.badge = current_id == model::npc::kAny ? i18n::tr("now") : "";
        items.push_back(std::move(item));
    }
    for (const auto& choice : option->choices) {
        if (choice.id == current_id) select = items.size();
        view::widgets::ListItem item;
        item.title = choice.name;
        item.subtitle = choice.description;
        item.badge = choice.id == current_id ? i18n::tr("now") : "";
        items.push_back(std::move(item));
    }
    list_->set_items(std::move(items));
    list_->set_selected(select);
    set_mode(Mode::Choices);
    set_line(header_, option->label);
    set_line(badge_, i18n::tr("ENTER picks"));
}

void DungeonScreen::show_earlier() {
    std::vector<view::widgets::ListItem> items;
    for (std::size_t i = 0; i < state_.history.size(); ++i) {
        const auto& dungeon = state_.history.at(i);
        view::widgets::ListItem item;
        item.icon = view::ICON_CASTLE;
        item.title = engine_.name(dungeon);
        item.subtitle = engine_.summary(dungeon) + i18n::tr(", ") + std::to_string(dungeon.rooms.size()) + i18n::tr(" rooms, seed ") +
                        model::dungeon::seed_code(dungeon.seed);
        if (i == viewing_) {
            item.badge = i18n::tr("now");
        } else if (!dungeon.saved_id.empty()) {
            item.badge = i18n::tr("saved");
        }
        items.push_back(std::move(item));
    }
    list_->set_empty_text(i18n::tr("No dungeons yet. N makes one."));
    list_->set_items(std::move(items));
    list_->set_selected(viewing_);
    set_mode(Mode::Earlier);
    set_line(header_, i18n::tr("Earlier dungeons"));
    lv_obj_set_width(header_, 150);
    lv_obj_set_width(badge_, 150);
    lv_obj_set_x(badge_, view::kScreenWidth - 150 - kPad - 4);
    set_line(badge_, i18n::tr("ENTER opens"));
}

void DungeonScreen::show_help() {
    if (mode_ != Mode::Help) {
        before_help_ = mode_;
    }
    guide_->set_title(i18n::tr("Dungeon generator"));
    std::string text = kGuide;
    text += i18n::tr("\n\nCONTENT FOLDER\n") + (services().store.root() / "content").string();
    std::vector<services::ContentIssue> problems = services().content.issues();
    const auto engine_issues = engine_.issues();
    problems.insert(problems.end(), engine_issues.begin(), engine_issues.end());
    if (engine_.ready()) {
        problems.insert(problems.end(), engine_.tables().issues().begin(), engine_.tables().issues().end());
    }
    if (!problems.empty()) {
        text += i18n::tr("\n\nPROBLEMS IN CONTENT FILES\n");
        for (const auto& issue : problems) {
            text += "- " + issue.to_string() + "\n";
        }
    }
    guide_->set_body(text);
    set_mode(Mode::Help);
}

void DungeonScreen::back_from_help() {
    switch (before_help_) {
        case Mode::Room:
            show_room(room_);
            break;
        case Mode::Rooms:
            show_rooms();
            break;
        case Mode::Overview:
            show_overview();
            break;
        case Mode::Options:
            show_options(options_selected_);
            break;
        case Mode::Choices:
            show_choices(choice_option_);
            break;
        case Mode::Earlier:
            show_earlier();
            break;
        default:
            show_map();
            break;
    }
}

// ---------------------------------------------------------------------------
// Actions

void DungeonScreen::new_dungeon(std::optional<model::dungeon::Seed> seed) {
    if (!engine_.ready()) {
        message(i18n::tr("Dungeon content is missing. H shows the problems"), ToastTone::Error);
        return;
    }
    const auto use = seed.value_or(static_cast<model::dungeon::Seed>(
        services().random.range(0, static_cast<int>(model::dungeon::kSeedMask))));
    auto dungeon = engine_.generate(state_.settings, use);
    dungeon.time = model::table::wall_clock_now();
    state_.history.add(std::move(dungeon));
    viewing_ = 0;
    room_ = 0;
    options_changed_ = false;
    save_state();
    show_map();
    map_->reveal();
    if (seed) {
        message(i18n::tr("Built from seed ") + model::dungeon::seed_code(use), ToastTone::Success);
    }
}

void DungeonScreen::walk(int dx, int dy) {
    const auto* dungeon = current();
    if (!dungeon) return;
    const int next = dungeon->step(room_, dx, dy);
    if (next < 0) {
        if (dy > 0 && room_ == 0) {
            message(i18n::tr("That way is out of the dungeon"));
        }
        return;
    }
    select_room(next);
}

void DungeonScreen::reroll_room(int room) {
    auto* dungeon = current();
    if (!dungeon) return;
    engine_.reroll_room(*dungeon, room);
    dungeon->saved_id.clear();
    dungeon->saved_campaign.clear();
    save_state();
    if (mode_ == Mode::Room) {
        show_room(room);
    } else {
        refresh_map();
    }
    message(i18n::tr("Room ") + std::to_string(room + 1) + i18n::tr(" rerolled"));
}

void DungeonScreen::toggle_visited(int room) {
    auto* dungeon = current();
    if (!dungeon) return;
    auto& r = dungeon->rooms[static_cast<std::size_t>(room)];
    r.visited = !r.visited;
    save_state();
    if (mode_ == Mode::Room) {
        show_room(room);
    } else if (mode_ == Mode::Rooms) {
        const auto keep = list_->selected();
        show_rooms();
        list_->set_selected(keep);
    } else {
        map_->refresh();
        refresh_strip();
    }
    message(r.visited ? i18n::tr("Room ") + std::to_string(room + 1) + i18n::tr(" visited (") + std::to_string(dungeon->visited_count()) +
                            i18n::tr(" of ") + std::to_string(dungeon->rooms.size()) + i18n::tr(")")
                      : i18n::tr("Room ") + std::to_string(room + 1) + i18n::tr(" not visited"));
}

void DungeonScreen::roll_wandering() {
    const auto* dungeon = current();
    if (!dungeon || dungeon->wandering.empty()) return;
    stop_wander();
    wander_result_ = engine_.roll_wandering(*dungeon, services().random);
    wander_start_ = lv_tick_get();
    wander_timer_ = lv_timer_create(wander_timer_cb, kWanderTickMs, this);
    set_text(wander_title_, i18n::tr("Wandering encounter"));
    set_text(wander_text_, "");
    set_text(wander_footer_, i18n::tr("W rolls again   ESC back"));
    tick_wander();
}

void DungeonScreen::tick_wander() {
    const auto* dungeon = current();
    if (!dungeon || mode_ != Mode::Wander) {
        stop_wander();
        return;
    }
    const uint32_t elapsed = lv_tick_elaps(wander_start_);
    auto* die = wander_die_->root();
    if (elapsed < kWanderRollMs) {
        const float t = static_cast<float>(elapsed) / static_cast<float>(kWanderRollMs);
        // Bounces that get lower, while the die spins and shows random faces.
        const float bounce = std::fabs(std::sin(t * 3.14159f * 3.0f)) * (1.0f - t) * 22.0f;
        lv_obj_set_y(die, 36 - static_cast<int32_t>(bounce));
        wander_die_->set_angle((1.0f - t) * (1.0f - t) * 540.0f);
        if (elapsed / 70 != static_cast<uint32_t>(wander_face_)) {
            wander_face_ = static_cast<int>(elapsed / 70);
            wander_die_->set_text(std::to_string(services().random.roll(6)));
        }
        lv_obj_set_style_opa(wander_text_, LV_OPA_TRANSP, 0);
        return;
    }
    lv_obj_set_y(die, 36);
    wander_die_->set_angle(0);
    wander_die_->set_text(std::to_string(wander_result_ + 1));
    set_text(wander_title_, i18n::tr("Wandering encounter   d6: ") + std::to_string(wander_result_ + 1));
    if (wander_result_ < dungeon->wandering.size()) {
        set_text(wander_text_, dungeon->wandering[wander_result_]);
    }
    const uint32_t fade = elapsed - kWanderRollMs;
    if (fade < kWanderFadeMs) {
        lv_obj_set_style_opa(wander_text_, static_cast<lv_opa_t>(fade * 255 / kWanderFadeMs), 0);
        return;
    }
    lv_obj_set_style_opa(wander_text_, LV_OPA_COVER, 0);
    if (wander_timer_) {
        lv_timer_delete(wander_timer_);
        wander_timer_ = nullptr;
    }
}

void DungeonScreen::stop_wander() {
    if (wander_timer_) {
        lv_timer_delete(wander_timer_);
        wander_timer_ = nullptr;
    }
    if (wander_text_) {
        lv_obj_set_style_opa(wander_text_, LV_OPA_COVER, 0);
    }
}

void DungeonScreen::wander_timer_cb(lv_timer_t* timer) {
    auto* screen = static_cast<DungeonScreen*>(lv_timer_get_user_data(timer));
    if (screen) {
        screen->tick_wander();
    }
}

void DungeonScreen::save_to_campaign() {
    auto* dungeon = current();
    if (!dungeon || !engine_.ready()) return;
    if (!dungeon->saved_id.empty() &&
        !confirm("save copy", i18n::tr("Already saved to ") + dungeon->saved_campaign + i18n::tr(". S again saves a copy"))) {
        return;
    }
    const model::campaign::CampaignStore store(services().store);
    std::string campaign_name;
    const auto id = store.add_to_current(engine_.to_entry(*dungeon), model::table::wall_clock_now(),
                                         services().random, &campaign_name);
    if (!id) {
        message(i18n::tr("Could not save to the campaign"), ToastTone::Error);
        return;
    }
    dungeon->saved_id = *id;
    dungeon->saved_campaign = campaign_name;
    save_state();
    message(i18n::tr("Saved to ") + campaign_name + i18n::tr(" (Dungeons)"), ToastTone::Success);
    if (mode_ == Mode::Map) {
        refresh_map();
    } else if (mode_ == Mode::Overview) {
        show_overview();
    }
}

void DungeonScreen::step_option(std::size_t index, int delta) {
    const auto& options = engine_.generator().options;
    if (index >= options.size()) {
        message(i18n::tr("ENTER types a seed"));
        return;
    }
    const auto& option = options[index];
    std::vector<std::string> ids;
    if (option.any) ids.push_back(model::npc::kAny);
    for (const auto& choice : option.choices) ids.push_back(choice.id);
    const auto current_id = setting(option.key);
    auto it = std::find(ids.begin(), ids.end(), current_id);
    auto at = it == ids.end() ? 0 : static_cast<int>(it - ids.begin());
    at = (at + delta + static_cast<int>(ids.size())) % static_cast<int>(ids.size());
    state_.settings[option.key] = ids[static_cast<std::size_t>(at)];
    options_changed_ = true;
    save_state();
    show_options(index);
}

void DungeonScreen::reset_option(std::size_t index) {
    const auto& options = engine_.generator().options;
    if (index >= options.size()) return;
    if (setting(options[index].key) != options[index].default_id()) {
        state_.settings.erase(options[index].key);
        options_changed_ = true;
        save_state();
    }
    show_options(index);
    message(options[index].label + i18n::tr(": ") + choice_label(options[index].key, options[index].default_id()));
}

void DungeonScreen::enter_seed() {
    view::widgets::TextPromptOptions options;
    options.title = i18n::tr("Seed: a code like K7Q2M9, or any word");
    const auto* dungeon = current();
    options.text = dungeon ? model::dungeon::seed_code(dungeon->seed) : "";
    options.placeholder = i18n::tr("Seed");
    options.max_length = 40;
    prompt_->open(
        options,
        [this](const std::string& typed) {
            const auto seed = model::dungeon::parse_seed(typed);
            if (!seed) {
                message(i18n::tr("Type a seed, or ESC"));
                refresh_hints();
                return;
            }
            new_dungeon(*seed);
        },
        [this]() { refresh_hints(); });
    refresh_hints();
}

void DungeonScreen::change_zoom(int delta) {
    if (delta == 0) {
        zoom_ = (zoom_ + 1) % view::widgets::DungeonMap::kZoomLevels;
    } else {
        zoom_ = std::clamp(zoom_ + delta, 0, view::widgets::DungeonMap::kZoomLevels - 1);
    }
    g_zoom = zoom_;
    map_->set_zoom(zoom_);
    message(std::string(i18n::tr("Zoom: ")) + view::widgets::DungeonMap::zoom_name(zoom_));
}

void DungeonScreen::reload() {
    services().content.load();
    engine_.load(services().content);
    std::size_t problems = services().content.issues().size() + engine_.issues().size();
    if (engine_.ready()) problems += engine_.tables().issues().size();
    show_map();
    if (problems > 0) {
        message(i18n::tr("Reloaded with ") + std::to_string(problems) + (problems == 1 ? i18n::tr(" problem") : i18n::tr(" problems")) +
                    i18n::tr(": H shows it"),
                ToastTone::Warning);
    } else if (engine_.ready()) {
        message(i18n::tr("Dungeon content reloaded. N uses it"), ToastTone::Success);
    }
}

bool DungeonScreen::digit_jump(char c) {
    const auto* dungeon = current();
    if (!dungeon || !std::isdigit(static_cast<unsigned char>(c))) return false;
    if (!digits_.empty() && lv_tick_elaps(digits_at_) > kDigitsMs) {
        digits_.clear();
    }
    digits_ += c;
    digits_at_ = lv_tick_get();
    int number = std::atoi(digits_.c_str());
    if (number < 1 || number > static_cast<int>(dungeon->rooms.size())) {
        // Start again from this digit.
        digits_ = std::string(1, c);
        number = c - '0';
    }
    if (number >= 1 && number <= static_cast<int>(dungeon->rooms.size())) {
        select_room(number - 1);
    }
    return true;
}

void DungeonScreen::load_state() {
    std::string error;
    if (const auto json = services().store.load(model::dungeon::kStore, &error)) {
        state_ = model::dungeon::State::from_json(*json);
    } else if (!error.empty()) {
        LOG_WARN("dungeon: {}", error);
    }
}

void DungeonScreen::save_state() {
    if (auto result = services().store.save(model::dungeon::kStore, state_.to_json()); !result) {
        LOG_WARN("dungeon: could not save: {}", result.error);
    }
}

void DungeonScreen::message(const std::string& text, ToastTone tone) {
    if (toast_) {
        toast_->show(text, tone, 1800);
    }
}

bool DungeonScreen::confirm(const std::string& what, const std::string& prompt) {
    if (pending_confirm_ == what && lv_tick_elaps(pending_confirm_at_) < 3000) {
        pending_confirm_.clear();
        return true;
    }
    pending_confirm_ = what;
    pending_confirm_at_ = lv_tick_get();
    message(prompt, ToastTone::Warning);
    return false;
}

// ---------------------------------------------------------------------------
// Keys

bool DungeonScreen::text_entry_active() const {
    return prompt_ && prompt_->is_open();
}

bool DungeonScreen::handle_key(uint32_t key, bool long_pressed) {
    if (long_pressed) {
        return false;
    }
    if (prompt_ && prompt_->is_open()) {
        prompt_->handle_key(key);
        return true;
    }
    const char c = key < 128 ? static_cast<char>(std::tolower(static_cast<int>(key))) : '\0';

    if (mode_ == Mode::Help) {
        if (key == LV_KEY_ESC || c == 'h' || c == '?') {
            back_from_help();
        } else {
            guide_->handle_key(key);
        }
        return true;
    }
    if (c == 'h' || c == '?') {
        show_help();
        return true;
    }
    if (c == 'u') {
        reload();
        return true;
    }

    switch (mode_) {
        case Mode::Map: {
            if (key == LV_KEY_ESC) {
                return false;  // back to the launcher
            }
            if (c == 'n' || c == ' ') {
                new_dungeon();
                return true;
            }
            if (c == 'o') {
                options_changed_ = false;
                show_options(options_selected_);
                return true;
            }
            if (c == 'd') {
                show_earlier();
                return true;
            }
            if (!current()) {
                return true;
            }
            if (view::keys::is_up(key)) {
                walk(0, -1);
            } else if (view::keys::is_down(key)) {
                walk(0, 1);
            } else if (view::keys::is_left(key)) {
                walk(-1, 0);
            } else if (view::keys::is_right(key)) {
                walk(1, 0);
            } else if (view::keys::is_enter(key)) {
                show_room(room_);
            } else if (c == 'm') {
                change_zoom(0);
            } else if (c == '+' || c == '=') {
                change_zoom(1);
            } else if (c == '-' || c == '_') {
                change_zoom(-1);
            } else if (c == 'r') {
                reroll_room(room_);
            } else if (c == 'v') {
                toggle_visited(room_);
            } else if (c == 'l') {
                show_rooms();
            } else if (c == 'i') {
                show_overview();
            } else if (c == 'w') {
                show_wander();
            } else if (c == 's') {
                save_to_campaign();
            } else if (c >= '0' && c <= '9') {
                digit_jump(c);
            }
            return true;
        }

        case Mode::Room: {
            const auto* dungeon = current();
            const int count = dungeon ? static_cast<int>(dungeon->rooms.size()) : 0;
            if (key == LV_KEY_ESC || view::keys::is_enter(key)) {
                show_map();
            } else if (view::keys::is_left(key) && count > 0) {
                show_room((room_ + count - 1) % count);
            } else if (view::keys::is_right(key) && count > 0) {
                show_room((room_ + 1) % count);
            } else if (c == 'r') {
                reroll_room(room_);
            } else if (c == 'v') {
                toggle_visited(room_);
            } else if (c == 's') {
                save_to_campaign();
            } else if (c == 'w') {
                show_wander();
            } else if (view::keys::is_up(key)) {
                lv_obj_scroll_by_bounded(room_scroll_, 0, 24, LV_ANIM_ON);
            } else if (view::keys::is_down(key)) {
                lv_obj_scroll_by_bounded(room_scroll_, 0, -24, LV_ANIM_ON);
            }
            return true;
        }

        case Mode::Rooms:
            if (key == LV_KEY_ESC || c == 'l') {
                room_ = static_cast<int>(list_->selected());
                show_map();
            } else if (c == 'v') {
                toggle_visited(static_cast<int>(list_->selected()));
            } else {
                list_->handle_key(key);
            }
            return true;

        case Mode::Overview:
            if (key == LV_KEY_ESC || c == 'i') {
                show_map();
            } else if (c == 's') {
                save_to_campaign();
            } else if (c == 'w') {
                show_wander();
            } else {
                guide_->handle_key(key);
            }
            return true;

        case Mode::Wander:
            if (key == LV_KEY_ESC) {
                if (before_wander_ == Mode::Room) {
                    show_room(room_);
                } else if (before_wander_ == Mode::Overview) {
                    show_overview();
                } else {
                    show_map();
                }
            } else if (c == 'w' || c == ' ' || view::keys::is_enter(key)) {
                roll_wandering();
            }
            return true;

        case Mode::Options:
            if (key == LV_KEY_ESC) {
                show_map();
                if (options_changed_) {
                    message(i18n::tr("N makes a new dungeon with these options"));
                }
            } else if (c == 'n' || c == ' ') {
                new_dungeon();
            } else if (view::keys::is_left(key)) {
                step_option(list_->selected(), -1);
            } else if (view::keys::is_right(key)) {
                step_option(list_->selected(), 1);
            } else if (key == LV_KEY_BACKSPACE || key == LV_KEY_DEL) {
                reset_option(list_->selected());
            } else {
                list_->handle_key(key);
                if (mode_ == Mode::Options) {
                    options_selected_ = list_->selected();
                }
            }
            return true;

        case Mode::Choices:
            if (key == LV_KEY_ESC) {
                show_options(options_selected_);
            } else {
                list_->handle_key(key);
            }
            return true;

        case Mode::Earlier:
            if (key == LV_KEY_ESC || c == 'd') {
                show_map();
            } else {
                list_->handle_key(key);
            }
            return true;

        case Mode::Help:
            break;
    }
    return false;
}

view::KeyHints DungeonScreen::hints() const {
    if (prompt_ && prompt_->is_open()) {
        return {{"ENT", i18n::tr("Build")}, {"ESC", i18n::tr("Cancel")}};
    }
    switch (mode_) {
        case Mode::Map:
            return {{"ENT", i18n::tr("Room")}, {"N", i18n::tr("New")}, {"M", i18n::tr("Zoom")}, {"S", i18n::tr("Save")}};
        case Mode::Room:
            return {{"Z/C", i18n::tr("Rooms")}, {"V", i18n::tr("Visited")}, {"R", i18n::tr("Reroll")}, {"ESC", i18n::tr("Map")}};
        case Mode::Rooms:
            return {{"F/X", i18n::tr("Move")}, {"ENT", i18n::tr("Open")}, {"V", i18n::tr("Visited")}, {"ESC", i18n::tr("Map")}};
        case Mode::Overview:
            return {{"F/X", i18n::tr("Scroll")}, {"W", i18n::tr("Wander")}, {"S", i18n::tr("Save")}, {"ESC", i18n::tr("Map")}};
        case Mode::Wander:
            return {{"W", i18n::tr("Roll again")}, {"ESC", i18n::tr("Back")}};
        case Mode::Options:
            return {{"Z/C", i18n::tr("Change")}, {"ENT", i18n::tr("List")}, {"N", i18n::tr("New")}, {"ESC", i18n::tr("Back")}};
        case Mode::Choices:
            return {{"F/X", i18n::tr("Move")}, {"ENT", i18n::tr("Pick")}, {"ESC", i18n::tr("Back")}};
        case Mode::Earlier:
            return {{"F/X", i18n::tr("Move")}, {"ENT", i18n::tr("Open")}, {"ESC", i18n::tr("Back")}};
        case Mode::Help:
            break;
    }
    return {{"F/X", i18n::tr("Scroll")}, {"ESC", i18n::tr("Back")}};
}

view::KeyHints DungeonScreen::help() const {
    if (prompt_ && prompt_->is_open()) {
        return {{"ENTER", i18n::tr("Build the dungeon")}, {"ESC", i18n::tr("Cancel")}, {"Fn+Z / Fn+C", i18n::tr("Move the cursor")}};
    }
    view::KeyHints rows;
    switch (mode_) {
        case Mode::Map:
            rows = {
                {"F X Z C", i18n::tr("Walk to the next room")},
                {"0 - 9", i18n::tr("Jump to a room number")},
                {"ENTER", i18n::tr("Open the room")},
                {i18n::tr("N or SPACE"), i18n::tr("New dungeon, same options")},
                {"M", i18n::tr("Zoom: whole, near, close")},
                {"+ / -", i18n::tr("Zoom in / out")},
                {"R", i18n::tr("Reroll the room")},
                {"V", i18n::tr("Mark the room visited")},
                {"L", i18n::tr("Room list")},
                {"I", i18n::tr("Overview of the dungeon")},
                {"W", i18n::tr("Wandering encounter")},
                {"S", i18n::tr("Save to the campaign hub")},
                {"O", i18n::tr("Options and seed")},
                {"D", i18n::tr("Earlier dungeons")},
            };
            break;
        case Mode::Room:
            rows = {
                {"Z / C", i18n::tr("Previous / next room")},
                {"F / X", i18n::tr("Scroll")},
                {"V", i18n::tr("Mark visited")},
                {"R", i18n::tr("Reroll the room")},
                {"W", i18n::tr("Wandering encounter")},
                {"S", i18n::tr("Save to the campaign hub")},
                {i18n::tr("ESC or ENTER"), i18n::tr("Back to the map")},
            };
            break;
        case Mode::Rooms:
            rows = {
                {"F / X", i18n::tr("Choose a room")},
                {"ENTER", i18n::tr("Open the room")},
                {"V", i18n::tr("Mark visited")},
                {"ESC or L", i18n::tr("Back to the map")},
            };
            break;
        case Mode::Overview:
            rows = {
                {"F / X", i18n::tr("Scroll")},
                {"Fn+L / Fn+M", i18n::tr("Page up / down")},
                {"W", i18n::tr("Wandering encounter")},
                {"S", i18n::tr("Save to the campaign hub")},
                {"ESC or I", i18n::tr("Back to the map")},
            };
            break;
        case Mode::Wander:
            rows = {
                {"W ENTER SPACE", i18n::tr("Roll again")},
                {"ESC", i18n::tr("Back")},
            };
            break;
        case Mode::Options:
            rows = {
                {"F / X", i18n::tr("Choose an option")},
                {"Z / C", i18n::tr("Change it")},
                {"ENTER", i18n::tr("List choices, type a seed")},
                {"BKSP", i18n::tr("Back to Any")},
                {i18n::tr("N or SPACE"), i18n::tr("New dungeon, these options")},
                {"ESC", i18n::tr("Back to the map")},
            };
            break;
        case Mode::Choices:
            rows = {
                {"F / X", i18n::tr("Move")},
                {"ENTER", i18n::tr("Pick it")},
                {"ESC", i18n::tr("Back without changing")},
            };
            break;
        case Mode::Earlier:
            rows = {
                {"F / X", i18n::tr("Choose a dungeon")},
                {"ENTER", i18n::tr("Open the dungeon")},
                {"ESC or D", i18n::tr("Back to the map")},
            };
            break;
        case Mode::Help:
            return {{"F / X", i18n::tr("Scroll")}, {"Fn+L / Fn+M", i18n::tr("Page up / down")}, {i18n::tr("ESC or H"), i18n::tr("Back")}};
    }
    const view::KeyHints common = {
        {"", i18n::tr("Anywhere in the dungeon generator")},
        {"U", i18n::tr("Reload content files")},
        {i18n::tr("H or ?"), i18n::tr("Full guide")},
    };
    rows.insert(rows.end(), common.begin(), common.end());
    return rows;
}

// ---------------------------------------------------------------------------
// Theme

void DungeonScreen::apply_theme() {
    const bool dark = view_model().is_dark_mode();
    const auto colors = view::palette(dark);
    lv_obj_set_style_text_color(header_, mode_ == Mode::Map ? colors.primary : colors.text, 0);
    lv_obj_set_style_text_color(badge_, colors.text_disabled, 0);
    lv_obj_set_style_bg_color(map_frame_, colors.button, 0);
    lv_obj_set_style_border_color(map_frame_, colors.border, 0);
    lv_obj_set_style_text_color(strip_info_, colors.text, 0);
    lv_obj_set_style_text_color(room_badge_, colors.warning, 0);
    lv_obj_set_style_bg_color(room_scroll_, colors.button, 0);
    lv_obj_set_style_border_color(room_scroll_, colors.border, 0);
    lv_obj_set_style_text_color(room_text_, colors.text, 0);
    lv_obj_set_style_text_color(room_footer_, colors.text_disabled, 0);
    lv_obj_set_style_text_color(wander_title_, colors.primary, 0);
    lv_obj_set_style_text_color(wander_text_, colors.text, 0);
    lv_obj_set_style_text_color(wander_footer_, colors.text_disabled, 0);
    wander_die_->set_colors(colors.button, colors.primary, colors.text);

    view::widgets::DungeonMapColors map{};
    map.background = colors.button;
    map.room = dark ? lv_color_hex(0x2a2a30) : lv_color_hex(0xe8e8ec);
    map.outline = colors.text_disabled;
    map.corridor = dark ? lv_color_hex(0x55555c) : lv_color_hex(0xb4b4bc);
    map.text = colors.text;
    map.selected = colors.primary;
    map.visited = dark ? lv_color_hex(0x1f3a30) : lv_color_hex(0xc8ead8);
    map.goal = colors.warning;
    map.locked = colors.warning;
    map.danger = colors.error;
    map.treasure = colors.success;
    map_->set_colors(map);
    if (mode_ == Mode::Map && current()) {
        refresh_strip();
    }
}

void DungeonScreen::theme_cb(lv_observer_t* observer, lv_subject_t*) {
    auto* screen = static_cast<DungeonScreen*>(lv_observer_get_user_data(observer));
    if (screen) {
        screen->apply_theme();
    }
}

} // namespace screen
