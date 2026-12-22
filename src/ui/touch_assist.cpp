#include "../companion_ui_internal.h"
#include <src/misc/lv_event_private.h>

// The panel is about 5.6 px per millimetre, so a gloved finger easily misses a button by
// a few millimetres. A press that lands on nothing useful is moved to the nearest button;
// the same shift is kept until the finger lifts, so scrolling still follows the finger.
namespace hud_ui {
namespace {
constexpr int REACH = 20;               // px around a button when the press hit nothing
constexpr int NESTED_REACH = 10;        // around a small button lying on a larger one
constexpr int CAUTIOUS_REACH = 8;       // out of a scrolling area, or to a button that acts at once
constexpr int MAP_REACH = 12;           // buttons floating over the live map
constexpr int DRAG_CANCELS = 12;        // a moved press was a drag after all

bool isTarget(lv_obj_t* obj) {
    if (!lv_obj_has_flag(obj, LV_OBJ_FLAG_CLICKABLE) || lv_obj_has_state(obj, LV_STATE_DISABLED)) return false;
    for (uint32_t i = 0; i < lv_obj_get_event_count(obj); ++i) {
        const auto code = lv_obj_get_event_dsc(obj, i)->filter;
        if (code == LV_EVENT_CLICKED || code == LV_EVENT_PRESSED) return true;
    }
    return false;
}

bool actsOnPress(lv_obj_t* obj) {
    for (uint32_t i = 0; i < lv_obj_get_event_count(obj); ++i)
        if (lv_obj_get_event_dsc(obj, i)->filter == LV_EVENT_PRESSED) return true;
    return false;
}

lv_obj_t* scrollerOf(lv_obj_t* obj) {
    while (obj && !(lv_obj_is_scrollable(obj) && lv_obj_get_scroll_top(obj) + lv_obj_get_scroll_bottom(obj) > 0))
        obj = lv_obj_get_parent(obj);
    return obj;
}

bool isInside(lv_obj_t* obj, lv_obj_t* ancestor) {
    while (obj && obj != ancestor) obj = lv_obj_get_parent(obj);
    return obj != nullptr;
}

struct Nearest { lv_obj_t* obj = nullptr; int distance2 = 0; lv_point_t at{}; };

// `clip` is the part of the screen in which the parents show their children.
void search(lv_obj_t* parent, lv_area_t clip, const lv_point_t& finger, Nearest& best) {
    const uint32_t children = lv_obj_get_child_count(parent);
    for (uint32_t i = 0; i < children; ++i) {
        auto child = lv_obj_get_child(parent, i);
        if (lv_obj_is_hidden(child)) continue;
        lv_area_t area; lv_obj_get_coords(child, &area);
        area.x1 = std::max(area.x1, clip.x1); area.y1 = std::max(area.y1, clip.y1);
        area.x2 = std::min(area.x2, clip.x2); area.y2 = std::min(area.y2, clip.y2);
        if (area.x1 > area.x2 || area.y1 > area.y2) continue;
        if (isTarget(child)) {
            // A little inside the edge: rounded corners do not take presses.
            const int insetX = std::min(8, int(area.x2 - area.x1) / 2), insetY = std::min(8, int(area.y2 - area.y1) / 2);
            const int nearX = constrain(finger.x, area.x1, area.x2), nearY = constrain(finger.y, area.y1, area.y2);
            const int dx = nearX - finger.x, dy = nearY - finger.y, distance2 = dx * dx + dy * dy;
            if (distance2 <= best.distance2) {
                best.obj = child; best.distance2 = distance2;
                best.at = {constrain(finger.x, area.x1 + insetX, area.x2 - insetX),
                           constrain(finger.y, area.y1 + insetY, area.y2 - insetY)};
            }
        }
        search(child, area, finger, best);
    }
}

Nearest nearestIn(lv_obj_t* scope, const lv_point_t& finger, int reach) {
    Nearest best; best.distance2 = reach * reach;
    lv_area_t area; lv_obj_get_coords(scope, &area);
    search(scope, area, finger, best);
    return best;
}

lv_obj_t* objectAt(lv_point_t point) {
    auto hit = lv_indev_search_obj(lv_layer_top(), &point);
    return hit ? hit : lv_indev_search_obj(root, &point);
}

lv_obj_t* targetAt(lv_point_t point) {
    auto hit = objectAt(point);
    while (hit && !isTarget(hit)) hit = lv_obj_has_flag(hit, LV_OBJ_FLAG_EVENT_BUBBLE) ? lv_obj_get_parent(hit) : nullptr;
    return hit;
}
}

lv_obj_t* touchTarget(lv_point_t point) { return targetAt(point); }
void touchModal(lv_obj_t* obj) { lv_obj_add_flag(obj, TOUCH_MODAL); }
void touchExact(lv_obj_t* obj) { lv_obj_add_flag(obj, TOUCH_EXACT); }

lv_point_t touchAim(lv_point_t finger) {
    auto hit = objectAt(finger);
    if (!hit) return finger;
    // A greyed-out button must not hand its press to the button beside it.
    for (auto obj = hit; obj; obj = lv_obj_has_flag(obj, LV_OBJ_FLAG_EVENT_BUBBLE) ? lv_obj_get_parent(obj) : nullptr)
        if (lv_obj_has_state(obj, LV_STATE_DISABLED)) return finger;
    Nearest best;
    if (hit == mapTouchSurface) best = nearestIn(pages[2], finger, mapPanMode ? CAUTIOUS_REACH : MAP_REACH);
    else if (auto direct = targetAt(finger)) best = nearestIn(direct, finger, NESTED_REACH);
    else for (auto scope = hit; scope && !best.obj; scope = lv_obj_get_parent(scope)) {
        best = nearestIn(scope, finger, REACH);
        if (lv_obj_has_flag(scope, TOUCH_MODAL)) break;     // never reach behind a dialog
    }
    if (!best.obj) return finger;
    auto scroller = scrollerOf(hit);
    if (best.distance2 > CAUTIOUS_REACH * CAUTIOUS_REACH &&
        (actsOnPress(best.obj) || (scroller && !isInside(best.obj, scroller)))) return finger;
    // The bottom edge belongs to the swipe that opens the assistant.
    if (actsOnPress(best.obj) && finger.y >= viewHeight - 14) return finger;
    // Buttons that cannot be undone need a real hit, and a covered one is never pressed.
    if (lv_obj_has_flag(best.obj, TOUCH_EXACT) || targetAt(best.at) != best.obj) return finger;
    return best.at;
}
}  // namespace hud_ui

using namespace hud_ui;

void companionUiAim(bool pressed, int32_t& x, int32_t& y) {
    static bool wasPressed = false;
    static lv_point_t start{}, shift{};
    const lv_point_t finger{x, y};
    if (pressed && !wasPressed) {
        const lv_point_t aimed = touchAim(finger);
        start = finger; shift = {aimed.x - x, aimed.y - y};
    } else if (pressed && (shift.x || shift.y) &&
               (abs(x - start.x) > DRAG_CANCELS || abs(y - start.y) > DRAG_CANCELS)) {
        // Not a missed tap but a drag: take the press back and replay it from where the
        // finger really went down, so the list under it scrolls.
        shift = {};
        if (auto input = lv_indev_active()) lv_indev_reset(input, nullptr);
        x = start.x; y = start.y;
        return;
    }
    wasPressed = pressed;
    x = constrain(x + shift.x, 0, viewWidth - 1);
    y = constrain(y + shift.y, 0, viewHeight - 1);
}
