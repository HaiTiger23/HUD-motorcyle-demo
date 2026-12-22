#include "../companion_ui_internal.h"
#include "transition.h"

// Pages follow the finger, then settle with a spring. The touch callback only records
// the contact; the UI changes on the next main-loop tick.
namespace hud_ui {
namespace {
constexpr int CLAIM_DISTANCE = 14;      // before this a contact may still be a tap
int startX = 0, startY = 0, claimX = 0, fingerX = 0;
bool tracking = false, claimed = false;
bool ignored = false;                   // the rest of this contact leads nowhere
int pendingDrag = 0;                    // +1 next page, -1 previous page
bool dragReleased = false;
int dragDirection = 0, dragFrom = 0, dragTo = 0;
float fingerSpeed = 0;                  // px/ms, positive to the right
uint32_t fingerAt = 0, seenAt = 0;      // last movement, last reading with the finger down
int requestedPage = -1;

void applyPage(int page) {
    showPage(page);
    // Settle everything that depends on the page now, not in the middle of the slide.
    updateWallFace(millis());
    updateMapChrome(millis());
}

// Same rule as LVGL gestures: only objects whose gestures bubble to the page root.
bool startedOnPage() {
    lv_point_t start{startX, startY};
    auto hit = lv_indev_search_obj(lv_layer_top(), &start);
    if (!hit) hit = lv_indev_search_obj(root, &start);
    if (mapPanMode && hit == mapTouchSurface) return false;
    while (hit && hit != root && lv_obj_has_flag(hit, LV_OBJ_FLAG_GESTURE_BUBBLE)) hit = lv_obj_get_parent(hit);
    return hit == root;
}
}

bool showTopBar(bool visible) {
    for (auto obj : {smallClock, batteryLabel, statusDot, appsBarIcon()})
        if (obj) lv_obj_set_style_opa(obj, visible ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    for (auto panel : {qsPanel, infoPanel}) if (panel && lv_obj_is_visible(panel)) return false;
    return !(currentPage == 2 && mapFull) && !(currentPage == APP_PAGE && appIsFullScreen());   // covered
}

void requestPage(int page) { requestedPage = page; }

void pageSwipeCancelTouch() {
    tracking = false;
    if (claimed) { claimed = false; dragReleased = true; }
}

bool pageSwipeTouch(bool down, int x, int y, bool starting, bool blocked) {
    const uint32_t now = millis();
    if (ignored) { if (!down) ignored = false; return true; }
    if (starting) {
        tracking = transitionReady() && !blocked && (currentPage != AI_PAGE || appFromMenu());
        claimed = false; startX = x; startY = y;
    }
    if (claimed) {
        if (!down) {
            // Held still before letting go? Preparing the slide blocks the loop for 60 ms, so only
            // readings count: a flick shorter than that is not a pause.
            if (seenAt - fingerAt > 80) fingerSpeed = 0;
            claimed = false; dragReleased = true;
            return true;
        }
        seenAt = now;
        if (now != fingerAt && x != fingerX) {
            const float speed = float(x - fingerX) / float(now - fingerAt);
            fingerSpeed += (speed - fingerSpeed) * 0.5f;
            fingerX = x; fingerAt = now;
        }
        return true;
    }
    if (!tracking) return false;
    const int dx = x - startX, dy = y - startY;
    if (!down || blocked) { tracking = false; return false; }
    if (abs(dx) < CLAIM_DISTANCE && abs(dy) < CLAIM_DISTANCE) return false;
    tracking = false;
    auto input = lv_indev_active();
    if (abs(dx) * 2 < abs(dy) * 3 || !input || lv_indev_get_scroll_obj(input) || !startedOnPage()) return false;
    if (swipeTarget(currentPage, dx < 0 ? 1 : -1) < 0) {
        lv_indev_reset(input, nullptr);     // no page that way; still a swipe, not a tap
        ignored = true;
        return true;
    }
    lv_indev_reset(input, nullptr);     // no click on what was under the finger
    claimed = true; dragReleased = false;
    pendingDrag = dx < 0 ? 1 : -1;
    claimX = fingerX = x; fingerAt = seenAt = now; fingerSpeed = float(dx) / 40;
    return true;
}

void pageSwipeTick() {
    if (requestedPage >= 0) {
        const int page = requestedPage; requestedPage = -1;
        if (page != currentPage) transitionStart(page > currentPage ? Motion::NextPage : Motion::PreviousPage, applyPage, page);
    }
    if (pendingDrag) {
        dragDirection = pendingDrag; pendingDrag = 0;
        dragFrom = currentPage;
        dragTo = swipeTarget(currentPage, dragDirection);
        if (dragTo < 0) { dragDirection = 0; return; }
        transitionDragStart(dragDirection > 0 ? Motion::NextPage : Motion::PreviousPage, applyPage, dragFrom, dragTo);
    }
    if (!dragDirection) return;
    transitionDragTo(float((claimX - fingerX) * dragDirection));
    if (!dragReleased) return;
    dragReleased = false;
    if (transitionDragEnd(-fingerSpeed * dragDirection)) {
        ++swipeCount;
        Serial.printf("HUD swipe: page=%d; count=%u\n", currentPage, unsigned(swipeCount));
    }
    dragDirection = 0;
}
}  // namespace hud_ui
