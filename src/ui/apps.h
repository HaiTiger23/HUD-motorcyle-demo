#pragma once
#include "../companion_ui_internal.h"
#include "../app_link_ui.h"
#include <app_icons.h>

// Apps live on one page that is built when an app opens and emptied after it has closed.
namespace hud_ui {
enum AppId : int { APP_AI, APP_MAPS, APP_INBOX, APP_MUSIC, APP_YOUTUBE, APP_CAMERA,
                   APP_WEATHER, APP_REMIND, APP_ALARM, APP_FIND, APP_SETTINGS, APP_INFO, APP_COUNT };
struct App {
    void (*open)(lv_obj_t* page, bool fresh);   // fresh: opened from the menu, not redrawn
    void (*tick)(uint32_t now);
    void (*close)();
    bool (*back)();                             // true when it only left a screen of its own
};
extern const App alarmApp, weatherApp, remindApp, findApp, cameraApp, youtubeApp;

void appRebuild();                              // draw the app's page again on the next tick
void appFullScreen(bool on);
const hudapps::Data& appData();                 // refreshed by the tick
bool isRiding();                                // moving faster than walking pace
void appNotice(const char* title, const char* text, uint32_t color);
lv_obj_t* appScroller(lv_obj_t* page, int y, int height);
lv_obj_t* appCard(lv_obj_t* parent, int y, int height, lv_event_cb_t action = nullptr, void* data = nullptr);
lv_obj_t* centred(lv_obj_t* parent, int y, const char* text, uint32_t color, const lv_font_t* font = nullptr);
lv_obj_t* appTitle(lv_obj_t* parent, int x, int y, int width, const char* text, uint32_t color);  // one line, smaller if long
bool localTime(tm& out, int64_t& epoch);        // false until the clock is set

#ifdef HUD_UI_TEST
constexpr const char* APPS_STORE = "hud-apps-ui";   // samples must never replace the owner's data
#else
constexpr const char* APPS_STORE = "hud-apps";
#endif
void alarmsTick(uint32_t now);
void vehicleTick(uint32_t now);
void cameraDecodeTick();
bool cameraDecoding();
}
