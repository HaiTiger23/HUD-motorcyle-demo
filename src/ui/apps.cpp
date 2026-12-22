#include "apps.h"
#include "transition.h"
#include <new>

// The app menu (two pages of six), opening and closing apps.
namespace hud_ui {
namespace {
struct Entry { const char* name; const lv_image_dsc_t* icon; const App* app; bool stopFirst; };
const Entry ENTRIES[APP_COUNT] = {
    {"Trợ lý AI", &app_icon_ai, nullptr, false}, {"Bản đồ", &app_icon_maps, nullptr, false},
    {"Thông báo", &app_icon_inbox, nullptr, false}, {"Nhạc", &app_icon_music, nullptr, false},
    {"YouTube", &app_icon_youtube, &youtubeApp, false}, {"Máy ảnh", &app_icon_camera, &cameraApp, true},
    {"Thời tiết", &app_icon_weather, &weatherApp, false}, {"Nhắc việc", &app_icon_remind, &remindApp, false},
    {"Báo thức", &app_icon_alarm, &alarmApp, false}, {"Tìm iPhone", &app_icon_find, &findApp, false},
    {"Cài đặt", &app_icon_settings, nullptr, false}, {"Thông tin", &app_icon_info, nullptr, false}};

volatile int pendingApp = -1;
volatile bool pendingBack = false, pendingClose = false;
int openId = -1;                                // app whose widgets are on the app page
int menuPage = APPS_PAGE, returnPage = 0;
bool rebuild = false, full = false;
int launched = -1;                              // built-in page (AI, map, inbox, music) opened from the menu
lv_obj_t* backButton = nullptr;
hudapps::Data* latest = nullptr;
uint32_t latestRevision = UINT32_MAX;

void settle(int page) { showPage(page); updateWallFace(millis()); updateMapChrome(millis()); }

void closeApp() {
    if (openId < 0) return;
    if (ENTRIES[openId].app->close) ENTRIES[openId].app->close();
    openId = -1; rebuild = false;
    lv_obj_clean(pages[APP_PAGE]);
    appFullScreen(false);
}

void showApp(int id) {
    closeApp();
    openId = id;
    ENTRIES[id].app->open(pages[APP_PAGE], true);
    settle(APP_PAGE);
}

void showBuiltIn(int page) { launched = page; settle(page); }

void updateBackButton() {
    if (backButton) lv_obj_set_hidden(backButton, !((currentPage == APP_PAGE && !full) ||
        (currentPage == launched && !(currentPage == 2 && mapFull))));
}

void onIcon(lv_event_t* event) { pendingApp = int(intptr_t(lv_event_get_user_data(event))); }

void launch(int id) {
    if (ENTRIES[id].stopFirst && isRiding()) { appNotice(ENTRIES[id].name, "Dừng xe rồi mở nhé.", 0xFF9F0B); return; }
    switch (id) {
    // Every app slides in from the right and leaves the same way back.
    case APP_AI: transitionStart(Motion::NextPage, showBuiltIn, AI_PAGE); break;
    case APP_MAPS: transitionStart(Motion::NextPage, showBuiltIn, 2); break;
    case APP_INBOX: transitionStart(Motion::NextPage, showBuiltIn, 1); break;
    case APP_MUSIC: transitionStart(Motion::NextPage, showBuiltIn, 3); break;
    case APP_SETTINGS: pendingQs = 2; break;
    case APP_INFO: pendingInfo = 2; break;
    default: transitionStart(Motion::NextPage, showApp, id);
    }
}
}

bool isMenuPage(int page) { return page == APPS_PAGE || page == APPS_PAGE + 1; }

// Page a sideways swipe leads to, -1 for none.
int swipeTarget(int page, int direction) {
    if (page == launched) return direction < 0 ? menuPage : -1;
    if (page < NORMAL_PAGES) return (page + direction + NORMAL_PAGES) % NORMAL_PAGES;
    if (isMenuPage(page)) { const int to = page + direction; return isMenuPage(to) ? to : -1; }
    return page == APP_PAGE && direction < 0 && !full ? menuPage : -1;
}

void buildApps() {
    void* const memory = heap_caps_malloc(sizeof(hudapps::Data), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    latest = memory ? new (memory) hudapps::Data : new hudapps::Data;
    for (int i = 0; i < APP_COUNT; ++i) {
        auto cell = box(pages[APPS_PAGE + i / 6], i % 3 * 100, i % 6 / 3 * 96, 100, 94, BG);
        lv_obj_set_style_radius(cell, 24, 0);
        lv_obj_set_style_bg_color(cell, lv_color_hex(PANEL), LV_STATE_PRESSED);
        lv_obj_add_flag(cell, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(cell, onIcon, LV_EVENT_CLICKED, reinterpret_cast<void*>(intptr_t(i)));
        auto icon = lv_image_create(cell);
        lv_image_set_src(icon, ENTRIES[i].icon); lv_obj_set_pos(icon, 20, 5);
        auto name = label(cell, 0, 68, 100, ENTRIES[i].name, WHITE, &hud_font_vietnamese_14);
        lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
    }
    for (int page = 0; page < 2; ++page) for (int i = 0; i < 2; ++i) {
        auto dot = box(pages[APPS_PAGE + page], 143 + i * 10, 194, 5, 5, i == page ? CYAN : BUTTON);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    }
    backButton = lv_obj_create(root); lv_obj_remove_style_all(backButton);
    lv_obj_set_size(backButton, 64, 32); lv_obj_add_flag(backButton, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(backButton, [](lv_event_t*) { pendingBack = true; }, LV_EVENT_CLICKED, nullptr);
    label(backButton, 12, 6, 30, LV_SYMBOL_LEFT, CYAN, &lv_font_montserrat_18);
    lv_obj_set_hidden(backButton, true);
}

void appsPageShown() {
    if (isMenuPage(currentPage)) menuPage = currentPage;
    updateBackButton();
}
lv_obj_t* appsBarIcon() { return backButton ? lv_obj_get_child(backButton, 0) : nullptr; }

void appFullScreen(bool on) {
    if (on == full) return;
    full = on;
    lv_obj_set_pos(pages[APP_PAGE], on ? 0 : 10, on ? 0 : 32);
    lv_obj_set_size(pages[APP_PAGE], on ? 320 : 300, on ? 240 : 200);
    lv_obj_set_style_radius(pages[APP_PAGE], on ? 0 : 10, 0);
    if (on) lv_obj_move_foreground(pages[APP_PAGE]);
}
bool appFromMenu() { return launched >= 0; }
bool appIsFullScreen() { return full; }
void appRebuild() { rebuild = true; }
const hudapps::Data& appData() { return *latest; }
void appBack() { pendingBack = true; }

bool isRiding() { return navStreamSpeedTenths() > 100; }

void appNotice(const char* title, const char* text, uint32_t color) {
    if (lv_obj_is_visible(pairingPanel)) return;
    popupUid = 0;
    setPopupBadge("hud", "!", color);
    setFontSafeText(popupSender, title, true);
    setFontSafeText(popupAppName, "HUD", true);
    lv_obj_set_style_text_font(popupText, textFont, 0);
    lv_obj_set_width(popupText, mapFull ? 208 : 288);
    setFontSafeText(popupText, text, false);
    revealPopup(8000);
}

lv_obj_t* appScroller(lv_obj_t* page, int y, int height) {
    auto list = box(page, 0, y, 300, height, BG);
    lv_obj_set_style_radius(list, 0, 0);
    lv_obj_set_event_bubble(list, false);       // a scroll state on the parents redraws the whole screen
    lv_obj_set_scrollable(list, true); lv_obj_set_scroll_dir(list, LV_DIR_VER);
    return list;
}

lv_obj_t* appCard(lv_obj_t* parent, int y, int height, lv_event_cb_t action, void* data) {
    auto card = box(parent, 0, y, 294, height, PANEL);
    lv_obj_set_style_radius(card, 18, 0);
    if (action) {
        lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_color(card, lv_color_hex(BUTTON), LV_STATE_PRESSED);
        lv_obj_add_event_cb(card, action, LV_EVENT_CLICKED, data);
    }
    return card;
}

lv_obj_t* centred(lv_obj_t* parent, int y, const char* text, uint32_t color, const lv_font_t* font) {
    auto line = label(parent, 0, y, lv_obj_get_style_width(parent, LV_PART_MAIN), text, color, font);
    lv_obj_set_style_text_align(line, LV_TEXT_ALIGN_CENTER, 0);
    return line;
}

lv_obj_t* appTitle(lv_obj_t* parent, int x, int y, int width, const char* text, uint32_t color) {
    lv_point_t size{};
    lv_text_get_size(&size, text, textFont, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    const bool small = size.x > width;
    auto title = label(parent, x, small ? y + 3 : y, width, "", color, small ? &hud_font_vietnamese_14 : textFont);
    lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS); lv_obj_set_height(title, small ? 20 : 25);
    setFontSafeText(title, text, true);
    return title;
}

bool localTime(tm& out, int64_t& epoch) {
    if (!clockValid) return false;
    epoch = time(nullptr);
    const time_t local = epoch + utcOffset;
    gmtime_r(&local, &out);
    return true;
}

// Swipe up from the bottom edge: menu, and from the menu back to the clock.
void appsEdgeSwipe() {
    if (isMenuPage(currentPage)) { transitionStart(Motion::RevealUp, settle, 0); return; }
    const bool inApp = currentPage == APP_PAGE || currentPage == launched;
    if (!inApp) returnPage = currentPage;
    transitionStart(Motion::RevealUp, settle, inApp ? menuPage : APPS_PAGE);
}

// The menu does not scroll, so a downward swipe anywhere below the top edge closes it.
bool menuTouch(bool down, int x, int y, bool starting) {
    static bool tracking = false, swallow = false; static int startX = 0, startY = 0;
    if (starting) { tracking = isMenuPage(currentPage); swallow = false; startX = x; startY = y; }
    const int dx = abs(x - startX), dy = y - startY;
    if (tracking && !swallow && down && abs(dy) >= 14 && abs(dy) > dx) {       // a drag is never a tap on an icon
        swallow = true;
        if (auto input = lv_indev_active()) lv_indev_reset(input, nullptr);
    }
    if (tracking && swallow && dy >= 40 && startY > QS_EDGE) { tracking = false; pendingClose = true; }
    if (!down) tracking = false;
    if (!swallow) return false;
    if (!down) swallow = false;
    return true;
}

void appsTick(uint32_t now) {
    if (latestRevision != appLinkRevision()) { latestRevision = appLinkRevision(); appLinkRead(*latest); }
    alarmsTick(now);
    vehicleTick(now);
    cameraDecodeTick();
    if (transitionActive()) return;
    if (openId >= 0 && currentPage != APP_PAGE) closeApp();
    if (currentPage != launched) launched = -1;
    updateBackButton();
    if (pendingClose) { pendingClose = false; if (isMenuPage(currentPage)) transitionStart(Motion::RevealDown, settle, returnPage); }
    if (pendingBack) {
        pendingBack = false;
        if (currentPage == APP_PAGE && openId >= 0) {
            if (ENTRIES[openId].app->back && ENTRIES[openId].app->back()) rebuild = true;
            else transitionStart(Motion::PreviousPage, settle, menuPage);
        } else if (currentPage == launched) {
            if (currentPage == 1 && detailOpen) { detailOpen = false; refreshInbox(); }
            else {
                if (currentPage == AI_PAGE && aiVoiceBusy()) aiVoiceCancel();
                transitionStart(Motion::PreviousPage, settle, menuPage);
            }
        }
    }
    if (pendingApp >= 0) { const int id = pendingApp; pendingApp = -1; if (isMenuPage(currentPage)) launch(id); }
    if (openId < 0 || currentPage != APP_PAGE || transitionActive()) return;
    if (rebuild) { rebuild = false; lv_obj_clean(pages[APP_PAGE]); ENTRIES[openId].app->open(pages[APP_PAGE], false); }
    if (ENTRIES[openId].app->tick) ENTRIES[openId].app->tick(now);
}

int appsOpenId() { return openId; }
#ifdef HUD_UI_TEST
void appsTestOpen(int id) { showApp(id); }
#endif
}  // namespace hud_ui
