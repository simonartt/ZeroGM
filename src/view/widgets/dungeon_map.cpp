/*
 * SPDX-License-Identifier: MIT
 */

#include "dungeon_map.h"
#include "i18n.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace view::widgets {
namespace {

using model::dungeon::DoorKind;
using model::dungeon::kCell;
using model::dungeon::RoomRole;

constexpr uint32_t kTickMs = 16;
constexpr uint32_t kRevealMsPerRoom = 45;
constexpr float kNear = 4.0f;    // pixels per map unit
constexpr float kClose = 5.6f;
constexpr int32_t kMargin = 3;

lv_point_precise_t point(float x, float y) {
    return {static_cast<lv_value_precise_t>(x), static_cast<lv_value_precise_t>(y)};
}

} // namespace

DungeonMap::DungeonMap(lv_obj_t* parent) : BaseWidgets(parent) {}

DungeonMap::~DungeonMap() {
    if (timer_) {
        lv_timer_delete(timer_);
        timer_ = nullptr;
    }
}

void DungeonMap::build() {
    if (core_obj_) {
        return;
    }
    core_obj_ = lv_obj_create(parent_);
    lv_obj_remove_style_all(core_obj_);
    lv_obj_clear_flag(core_obj_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(core_obj_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(core_obj_, draw_cb, LV_EVENT_DRAW_MAIN, this);
}

const char* DungeonMap::zoom_name(int level) {
    switch (level) {
        case 1: return i18n::tr("Near");
        case 2: return i18n::tr("Close");
        default: return i18n::tr("Whole map");
    }
}

void DungeonMap::set_dungeon(const model::dungeon::Dungeon* dungeon) {
    dungeon_ = dungeon;
    if (!dungeon_ || dungeon_->rooms.empty()) {
        selected_ = 0;
    } else {
        selected_ = std::clamp(selected_, 0, static_cast<int>(dungeon_->rooms.size()) - 1);
    }
    reveal_ = 1e9f;
    revealing_ = false;
    target_camera(cam_x_, cam_y_);
    refresh();
}

void DungeonMap::set_selected(int room, bool glide) {
    if (!dungeon_ || dungeon_->rooms.empty()) return;
    selected_ = std::clamp(room, 0, static_cast<int>(dungeon_->rooms.size()) - 1);
    if (!glide) {
        target_camera(cam_x_, cam_y_);
    } else {
        ensure_timer();
    }
    refresh();
}

void DungeonMap::set_zoom(int level) {
    zoom_ = std::clamp(level, 0, kZoomLevels - 1);
    target_camera(cam_x_, cam_y_);
    refresh();
}

void DungeonMap::set_colors(const DungeonMapColors& colors) {
    colors_ = colors;
    refresh();
}

void DungeonMap::set_font(const lv_font_t* font) {
    font_ = font;
    refresh();
}

void DungeonMap::refresh() {
    if (core_obj_) lv_obj_invalidate(core_obj_);
}

void DungeonMap::reveal() {
    if (!dungeon_) return;
    reveal_ = 0;
    revealing_ = true;
    reveal_start_ = lv_tick_get();
    ensure_timer();
    refresh();
}

void DungeonMap::ensure_timer() {
    if (!timer_) {
        timer_ = lv_timer_create(timer_cb, kTickMs, this);
    }
}

void DungeonMap::timer_cb(lv_timer_t* timer) {
    auto* map = static_cast<DungeonMap*>(lv_timer_get_user_data(timer));
    if (map) map->tick();
}

void DungeonMap::tick() {
    bool busy = false;
    if (dungeon_) {
        float tx = 0;
        float ty = 0;
        target_camera(tx, ty);
        const float dx = tx - cam_x_;
        const float dy = ty - cam_y_;
        if (std::fabs(dx) > 0.5f || std::fabs(dy) > 0.5f) {
            cam_x_ += dx * 0.3f;
            cam_y_ += dy * 0.3f;
            busy = true;
        } else {
            cam_x_ = tx;
            cam_y_ = ty;
        }
        if (revealing_) {
            reveal_ = static_cast<float>(lv_tick_elaps(reveal_start_)) / static_cast<float>(kRevealMsPerRoom);
            if (reveal_ > static_cast<float>(dungeon_->rooms.size()) + 1.0f) {
                reveal_ = 1e9f;
                revealing_ = false;
            } else {
                busy = true;
            }
        }
    }
    refresh();
    if (!busy && timer_) {
        lv_timer_delete(timer_);
        timer_ = nullptr;
    }
}

// The part of the grid the rooms use, in map units.
DungeonMap::Bounds DungeonMap::bounds() const {
    Bounds b{0, 0, kCell, kCell};
    if (!dungeon_ || dungeon_->rooms.empty()) return b;
    int x0 = dungeon_->rooms.front().gx;
    int x1 = x0;
    int y0 = dungeon_->rooms.front().gy;
    int y1 = y0;
    for (const auto& room : dungeon_->rooms) {
        x0 = std::min(x0, room.gx);
        x1 = std::max(x1, room.gx);
        y0 = std::min(y0, room.gy);
        y1 = std::max(y1, room.gy);
    }
    return {x0 * kCell, y0 * kCell, (x1 + 1) * kCell, (y1 + 1) * kCell};
}

float DungeonMap::fit_scale() const {
    if (!dungeon_ || !core_obj_) return 1.0f;
    const auto b = bounds();
    const float w = static_cast<float>(lv_obj_get_width(core_obj_) - 2 * kMargin);
    const float h = static_cast<float>(lv_obj_get_height(core_obj_) - 2 * kMargin);
    // Never larger than the near zoom, so the whole map still looks like a map.
    return std::clamp(std::min(w / static_cast<float>(b.x1 - b.x0), h / static_cast<float>(b.y1 - b.y0)), 0.5f,
                      kNear - 0.5f);
}

float DungeonMap::scale() const {
    const float fit = fit_scale();
    if (zoom_ == 1) return std::max(fit, kNear);
    if (zoom_ == 2) return std::max(fit, kClose);
    return fit;
}

void DungeonMap::target_camera(float& x, float& y) const {
    x = 0;
    y = 0;
    if (!dungeon_ || !core_obj_ || dungeon_->rooms.empty()) return;
    const float s = scale();
    const float vw = static_cast<float>(lv_obj_get_width(core_obj_));
    const float vh = static_cast<float>(lv_obj_get_height(core_obj_));
    const auto b = bounds();
    const float bx = static_cast<float>(b.x0) * s;
    const float by = static_cast<float>(b.y0) * s;
    const float ww = static_cast<float>(b.x1 - b.x0) * s;
    const float wh = static_cast<float>(b.y1 - b.y0) * s;
    const auto& room = dungeon_->rooms[static_cast<std::size_t>(selected_)];
    const float cx = (static_cast<float>(room.x) + static_cast<float>(room.w) / 2.0f) * s - bx;
    const float cy = (static_cast<float>(room.y) + static_cast<float>(room.h) / 2.0f) * s - by;
    auto axis = [](float world, float view, float centre) {
        if (world + 2.0f * kMargin <= view) {
            return (world - view) / 2.0f;
        }
        return std::clamp(centre - view / 2.0f, -static_cast<float>(kMargin), world - view + kMargin);
    };
    x = bx + axis(ww, vw, cx);
    y = by + axis(wh, vh, cy);
}

void DungeonMap::draw_cb(lv_event_t* event) {
    auto* map = static_cast<DungeonMap*>(lv_event_get_user_data(event));
    if (map) map->draw(lv_event_get_layer(event));
}

void DungeonMap::draw(lv_layer_t* layer) {
    if (!dungeon_ || dungeon_->rooms.empty()) return;
    lv_area_t area;
    lv_obj_get_coords(core_obj_, &area);
    const float s = scale();
    const float ox = static_cast<float>(area.x1) - cam_x_;
    const float oy = static_cast<float>(area.y1) - cam_y_;
    auto sx = [&](float units) { return ox + units * s; };
    auto sy = [&](float units) { return oy + units * s; };
    auto alpha = [&](int room) {
        const float a = std::clamp(reveal_ - static_cast<float>(room), 0.0f, 1.0f);
        return static_cast<lv_opa_t>(a * 255.0f);
    };

    const auto& rooms = dungeon_->rooms;

    // Corridors
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = colors_.corridor;
    line.width = std::max<int32_t>(1, static_cast<int32_t>(std::lround(s * 0.8f)));
    line.round_start = 1;
    line.round_end = 1;
    for (const auto& link : dungeon_->links) {
        const lv_opa_t opa = std::min(alpha(link.a), alpha(link.b));
        if (opa == 0) continue;
        const auto path = dungeon_->corridor(link);
        line.opa = opa;
        const bool secret = link.door == DoorKind::Secret;
        line.dash_width = secret ? static_cast<int32_t>(std::max(2.0f, s)) : 0;
        line.dash_gap = secret ? static_cast<int32_t>(std::max(2.0f, s)) : 0;
        for (std::size_t i = 0; i + 1 < path.size(); ++i) {
            line.p1 = point(sx(static_cast<float>(path[i].x)), sy(static_cast<float>(path[i].y)));
            line.p2 = point(sx(static_cast<float>(path[i + 1].x)), sy(static_cast<float>(path[i + 1].y)));
            lv_draw_line(layer, &line);
        }
    }
    line.dash_width = 0;
    line.dash_gap = 0;

    // The way out, below the entrance.
    {
        const auto& entrance = rooms.front();
        const float x = static_cast<float>(entrance.x) + static_cast<float>(entrance.w) / 2.0f;
        const float y0 = static_cast<float>(entrance.y + entrance.h);
        const float y1 = static_cast<float>((entrance.gy + 1) * kCell);
        line.opa = alpha(0);
        line.color = colors_.goal;
        line.p1 = point(sx(x), sy(y0));
        line.p2 = point(sx(x), sy(y1) - 1);
        lv_draw_line(layer, &line);
        lv_draw_triangle_dsc_t tri;
        lv_draw_triangle_dsc_init(&tri);
        tri.color = colors_.goal;
        tri.opa = alpha(0);
        const float t = std::max(2.5f, s * 1.1f);
        tri.p[0] = point(sx(x) - t, sy(y1) - t - 1);
        tri.p[1] = point(sx(x) + t, sy(y1) - t - 1);
        tri.p[2] = point(sx(x), sy(y1));
        lv_draw_triangle(layer, &tri);
        line.color = colors_.corridor;
    }

    // Rooms
    const int32_t radius_unit = static_cast<int32_t>(s);
    for (std::size_t i = 0; i < rooms.size(); ++i) {
        const auto& room = rooms[i];
        const lv_opa_t opa = alpha(static_cast<int>(i));
        if (opa == 0) continue;
        lv_area_t box;
        box.x1 = static_cast<int32_t>(std::lround(sx(static_cast<float>(room.x))));
        box.y1 = static_cast<int32_t>(std::lround(sy(static_cast<float>(room.y))));
        box.x2 = static_cast<int32_t>(std::lround(sx(static_cast<float>(room.x + room.w)))) - 1;
        box.y2 = static_cast<int32_t>(std::lround(sy(static_cast<float>(room.y + room.h)))) - 1;
        const bool selected = static_cast<int>(i) == selected_;
        const bool goal = room.role == RoomRole::Goal;

        lv_draw_rect_dsc_t rect;
        lv_draw_rect_dsc_init(&rect);
        rect.radius = dungeon_->round ? std::min(box.x2 - box.x1, box.y2 - box.y1) / 2 : std::min<int32_t>(2, radius_unit);
        rect.bg_color = selected ? colors_.selected : room.visited ? colors_.visited : colors_.room;
        rect.bg_opa = static_cast<lv_opa_t>(opa * (selected ? 200 : 255) / 255);
        rect.border_color = selected ? colors_.selected : goal ? colors_.goal : colors_.outline;
        rect.border_width = selected || goal ? 2 : 1;
        rect.border_opa = opa;
        lv_draw_rect(layer, &rect, &box);

        const int32_t w = box.x2 - box.x1 + 1;
        const int32_t h = box.y2 - box.y1 + 1;
        if (font_ && std::min(w, h) >= 11) {
            const std::string number = std::to_string(i + 1);
            lv_draw_label_dsc_t label;
            lv_draw_label_dsc_init(&label);
            label.font = font_;
            label.color = selected ? colors_.background : goal ? colors_.goal : colors_.text;
            label.opa = opa;
            label.align = LV_TEXT_ALIGN_CENTER;
            label.text = number.c_str();
            label.text_local = 1;
            const int32_t line_h = lv_font_get_line_height(font_);
            lv_area_t text_box = box;
            text_box.y1 = box.y1 + (h - line_h) / 2;
            text_box.y2 = text_box.y1 + line_h;
            lv_draw_label(layer, &label, &text_box);
        }

        // What is inside, as small marks on the top edge, when zoomed in.
        if (s >= 3.0f && w >= 14) {
            std::vector<lv_color_t> marks;
            if (room.has("encounter")) marks.push_back(colors_.danger);
            if (room.has("trap") || room.has("hazard")) marks.push_back(colors_.locked);
            if (room.has("treasure")) marks.push_back(colors_.treasure);
            if (room.has("npc")) marks.push_back(colors_.text);
            lv_draw_rect_dsc_t dot;
            lv_draw_rect_dsc_init(&dot);
            dot.radius = LV_RADIUS_CIRCLE;
            dot.bg_opa = opa;
            int32_t x = box.x2 - 4;
            for (const auto& color : marks) {
                dot.bg_color = color;
                lv_area_t d{x - 2, box.y1 + 2, x + 1, box.y1 + 5};
                lv_draw_rect(layer, &dot, &d);
                x -= 5;
            }
        }
    }

    // Doors: a small block across the corridor.
    lv_draw_rect_dsc_t door;
    lv_draw_rect_dsc_init(&door);
    const float half = std::max(1.5f, s * 0.7f);
    for (const auto& link : dungeon_->links) {
        if (link.door == DoorKind::Open || link.door == DoorKind::Secret) continue;
        const lv_opa_t opa = std::min(alpha(link.a), alpha(link.b));
        if (opa == 0) continue;
        const auto path = dungeon_->corridor(link);
        const std::size_t seg = path.size() == 2 ? 0 : 1;
        const float mx = (static_cast<float>(path[seg].x) + static_cast<float>(path[seg + 1].x)) / 2.0f;
        const float my = (static_cast<float>(path[seg].y) + static_cast<float>(path[seg + 1].y)) / 2.0f;
        door.bg_color = link.door == DoorKind::Locked ? colors_.locked
                        : link.door == DoorKind::Trapped ? colors_.danger
                                                         : colors_.text;
        door.bg_opa = opa;
        lv_area_t box;
        box.x1 = static_cast<int32_t>(std::lround(sx(mx) - half));
        box.y1 = static_cast<int32_t>(std::lround(sy(my) - half));
        box.x2 = static_cast<int32_t>(std::lround(sx(mx) + half));
        box.y2 = static_cast<int32_t>(std::lround(sy(my) + half));
        lv_draw_rect(layer, &door, &box);
    }
}

} // namespace view::widgets
