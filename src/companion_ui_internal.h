#pragma once

#include "companion_ui.h"
#include "battery.h"
#include "nav_stream.h"
#include "hud_settings.h"
#include "ai_voice.h"
#include "wallpaper.h"
#include "phone_link.h"
#include <nvs.h>
#include <esp_idf_version.h>
#include <NimBLEDevice.h>
#include <lunar_calendar.h>
#include <Arduino.h>
#include <companion_fonts.h>
#include <lvgl.h>
#include <src/misc/cache/instance/lv_image_cache.h>
#include <sys/time.h>
#include <time.h>
#include <math.h>
#include <algorithm>
#include <esp_heap_caps.h>
#include <src/libs/tjpgd/tjpgd.h>
#include <atomic>
#include <ai_gesture.h>
#include <hud_destination_ui.h>
#include <ai_typewriter.h>

namespace hud_ui {

// Style setters that skip unchanged values: every LVGL style write invalidates the
// object, and over a photo each redraw is expensive.
inline void textColorIfChanged(lv_obj_t* obj, uint32_t rgb) {
    if ((lv_color_to_u32(lv_obj_get_style_text_color(obj, LV_PART_MAIN)) & 0xFFFFFF) != (rgb & 0xFFFFFF))
        lv_obj_set_style_text_color(obj, lv_color_hex(rgb), 0);
}
inline void bgColorIfChanged(lv_obj_t* obj, uint32_t rgb) {
    if ((lv_color_to_u32(lv_obj_get_style_bg_color(obj, LV_PART_MAIN)) & 0xFFFFFF) != (rgb & 0xFFFFFF))
        lv_obj_set_style_bg_color(obj, lv_color_hex(rgb), 0);
}

constexpr int PAGE_COUNT = 8;
constexpr int APPS_PAGE = 5, APP_PAGE = 7;     // app menu (two pages) and the open app
constexpr uint8_t SPEED_DIGITAL_FACE = 6, SPEED_DIAL_FACE = 7;
constexpr uint8_t RIDE_FACE = 6;
constexpr uint8_t PHONE_FACE = 8;
constexpr uint8_t INFO_FACE = 9;
constexpr uint32_t KM_GOAL = 30;  // ring target for today's distance
constexpr int AI_PAGE = 4, NORMAL_PAGES = 4, AI_TURNS = 4;
constexpr uint32_t MAP_ARROW_ON_DARK = 0xFF9E28, MAP_ARROW_ON_LIGHT = 0xB94D00;
constexpr int INFO_ROWS = 20;
constexpr int MUSIC_BUTTON_COUNT = 5;
constexpr size_t MAP_W = 320, MAP_H = 240;
constexpr int TURN_KINDS = 18;
constexpr int QS_EDGE = 48, QS_CLAIM = 16, QS_OPEN = 36;
constexpr uint16_t QS_TIMEOUTS[] = {15, 30, 60, 120, 300, 0};

struct Palette { uint32_t bg, panel, accent, text, muted, button, overlay; };
struct AiTurn { uint32_t session; uint16_t shownAnswerBytes; char question[4096]; char answer[4096]; };
struct MapPinch { volatile bool active=false, ended=false; float startDist=0, startAngle=0, scale=1, angle=0; };
struct InboxEntry : phone::Notice {
    int64_t receivedUnix = 0;
    uint32_t receivedMillis = 0;
    bool deleting = false;
    uint32_t deleteAt = 0;
};
enum MapDecodeState : int { MAP_IDLE=0, MAP_DECODING, MAP_DONE, MAP_FAILED };
struct MapJpegSource { const uint8_t* data; size_t left; uint16_t* out; unsigned width, height; };
struct TurnIcon { lv_obj_t *shaft=nullptr, *head=nullptr, *extra=nullptr, *glyph=nullptr; };

extern uint32_t BG, PANEL, CYAN, WHITE, MUTED, BUTTON, OVERLAY;
extern int viewWidth, viewHeight, pageWidth, pageHeight;
extern lv_obj_t *inboxDeleteAll, *aiCloseButton,  *aiListeningHint, *popupCloseButton, *mapPortraitHint;
extern lv_obj_t* root;
extern lv_obj_t* pages[PAGE_COUNT];
extern lv_obj_t* pageDots[PAGE_COUNT];
extern lv_obj_t* smallClock;
extern lv_obj_t* lunarLabel;
extern uint32_t swipeCount;
extern lv_obj_t* statusDot;
extern lv_obj_t* batteryLabel;
extern bool wakeRequested;
extern lv_obj_t* clockLabel;
extern lv_obj_t* dateLabel;
extern lv_obj_t* extraLabel;
extern lv_obj_t* analog;
void flatButton(lv_obj_t* button);
extern lv_obj_t *speedDigital, *speedDigitalValue, *speedDigitalStatus, *speedDigitalClock, *speedDigitalDate;
extern lv_obj_t *speedDial, *speedDialValue, *speedDialClock, *speedDialNeedle;
extern lv_point_precise_t speedDialNeedlePoints[2];
extern lv_obj_t *rideFace, *rideSpeed, *rideUnit, *rideClock, *rideDate, *rideWeather, *rideLeftTitle, *rideLeft, *rideCard, *rideArrow, *rideArrowIcon, *rideTurn, *rideStreet;
extern lv_obj_t* rideThen;
extern bool rideVisible, rideTrip;
extern char lunarText[32];
extern lv_obj_t *igFace, *igTime, *igDay, *igDate, *igCard, *igCardTitle, *igCardValue, *igCardSub, *igRings[4], *igRingValues[4];
extern lv_obj_t *wallFace, *wallImage, *wallDim, *wallTopShade, *wallBottomShade, *wallDate, *wallClock, *wallHint, *wallPills[3], *wallPillValues[3];
extern int wallState;
extern lv_image_dsc_t wallDsc;
extern bool wallVisible;
extern uint32_t wallShownRevision;
extern bool rainWarned;
extern float speedDialDisplayed;
extern uint32_t speedDialUpdatedAt;
extern uint32_t appliedRevision;
extern lv_obj_t* noticePopup;
extern lv_obj_t* popupApp;
extern lv_obj_t* popupSender;
extern lv_obj_t* popupAppName;
extern lv_obj_t* popupBody;
extern lv_obj_t* popupText;
extern lv_obj_t* popupBadge;
extern uint32_t popupUntil;
extern uint32_t popupUid;
// Inbox rows: built in companion_ui.cpp, copied into one picture by inbox_scroll.cpp.
constexpr int INBOX_ROW_STEP = 52, INBOX_ROW_X = 0, INBOX_ROW_W = 294, INBOX_ROW_H = 48;
constexpr int AI_ANSWER_W = 276, AI_LIST_H = 170;
void layoutNavCard(bool twoTurns);
void fitText(lv_obj_t* text, const char* value, int width, int height);   // 18 px, or 14 px when that saves scrolling
void showDistance(lv_obj_t* target, const char* text);                   // digits large, words in Vietnamese
void setStreet(lv_obj_t* target, const char* instruction, bool compact);  // drops the verb the arrow shows
extern uint32_t overlayShownAt;         // a popup or banner has just covered the page
extern lv_obj_t* inboxApp;
extern lv_obj_t* inboxTitle;
extern lv_obj_t* inboxBody;
extern lv_obj_t* inboxCount;
extern lv_obj_t* refreshButton;
extern lv_obj_t* refreshCaption;
extern lv_obj_t* inboxList;
extern lv_obj_t* inboxDetail;
extern lv_obj_t* inboxTime;
extern lv_obj_t* detailDelete;
extern lv_obj_t* inboxRows[10];
extern lv_obj_t* rowTimes[10];
extern lv_obj_t* rowTitles[10];
extern lv_obj_t* rowContents[10];
extern lv_obj_t* deleteDialog;
extern lv_obj_t* deletePrompt;
extern bool detailOpen;
extern uint32_t detailUid;
extern bool deletingAll;
extern uint32_t deleteUid;
extern uint32_t hiddenUids[64];
extern size_t hiddenCount;
extern uint64_t hiddenFingerprints[64];
extern size_t hiddenFingerprintCount;
extern lv_obj_t* speedBox;
extern lv_obj_t* speedLabel;
extern lv_obj_t* mapTitle;
extern lv_obj_t* mapBody;
extern lv_obj_t* mapSource;
extern lv_obj_t* mapImage;
extern lv_obj_t* mapControls;
extern lv_obj_t* mapPanButton;
extern lv_obj_t *mapMenuButton, *mapStopDialog, *mapStopMessage;
extern bool mapMenuOpen, mapStopPending;
extern uint32_t mapMenuAt, mapStopAt;
extern lv_obj_t *mapSearchButton, *mapSearchPanel, *mapSearchStatus, *mapSearchMic, *mapSearchStart, *mapSearchCancel;
extern HudDestinationUi mapSearchUi;
extern HudMapHomeUi mapHomeUi;
extern AiHistoryView mapHistoryState;
extern bool mapTripActive, mapHomeRecording;
extern uint32_t mapHistoryAppliedRevision;
extern AiDestinationView mapSearchState;
extern uint32_t mapSearchRevision;
extern uint32_t mapSearchCompletedSession;
extern uint32_t mapSearchPreviewSession;
extern uint32_t mapSearchResultsSession;
extern lv_obj_t* aiStatus;
extern lv_obj_t* aiChatList;
extern lv_obj_t* aiEmpty;
extern lv_obj_t* aiListening;
extern lv_obj_t* aiPulse;
extern lv_obj_t* aiListenText;
extern lv_obj_t* aiListenCircle;
extern uint32_t aiTypingAt;
extern bool aiTypingStatus;
extern AiTurn* aiTurns;
extern size_t aiTurnCount;
extern lv_obj_t* aiRows[AI_TURNS*2];
extern lv_obj_t* aiBubbles[AI_TURNS*2];
extern lv_obj_t* aiBodies[AI_TURNS*2];
extern hudvoice::AiGesture aiGesture;
extern hudvoice::Gesture pendingAiGesture;
extern bool aiHolding;
extern int aiReturnPage;
extern uint32_t aiRevision;
extern bool mapPanMode;
extern bool mapDragging;
extern lv_point_t mapDragStart;
extern lv_obj_t* googleOverlay;
extern lv_obj_t *navCard, *navArrow, *navArrowIcon, *navDistance, *navStreet, *navBar, *navEta, *navSpeed, *navSpeedRing, *navStatus;
extern lv_obj_t *navLimitSign, *navLimitLabel, *navCameraPill, *navCameraLabel;
extern lv_obj_t *rideLimitSign, *rideLimitLabel, *rideCameraLabel;
extern lv_obj_t *callBanner, *callTitle, *callSub;
extern uint32_t callBannerUntil, callBannerUid;
extern lv_obj_t *qsStatus, *infoStatus;
extern lv_obj_t* navThen;
extern bool mapFull;
extern lv_obj_t* mapDoneButton;
extern lv_obj_t *mapTouchSurface, *mapZoomIn, *mapZoomOut, *mapStaleLabel;
extern lv_obj_t *mapVehicleDot, *mapVehicleArrow;
extern hudnav::MapMotion mapVisibleMotion;
extern int mapScrollOffset, mapScrollCorrection;
extern uint32_t mapScrollCorrectionAt, mapLastShiftAt;
extern bool mapScrollAtLimit;
extern uint32_t mapMotionShifts, mapMotionFrames, mapMotionAligned, mapMotionLimits;
extern bool mapPreviewActive;
extern uint32_t mapPreviewAt;
extern uint32_t mapDragFrame;
extern uint32_t mapMicPressedAt, mapMicStartedAt;
extern bool mapMicLatched;
extern MapPinch mapPinch;
extern lv_obj_t *mapHoldRing, *mapHoldArc;
extern uint32_t mapHoldStart;
extern lv_point_t mapHoldPoint;
extern bool mapHoldArmed, mapHoldFired;
extern lv_obj_t* googleHeading;
extern lv_obj_t* googleText;
extern phone::Notice googleGuide;
extern bool hasGoogleGuide;
extern uint32_t googleGuideAt;
extern phone::NavCue ancsNavCue;
extern uint32_t ancsNavAt;
extern bool ancsNavActive;
extern uint32_t ancsNavLastHash;
extern lv_obj_t *ancsNavPanel, *ancsNavArrowBox, *ancsNavArrowIcon, *ancsNavDist, *ancsNavText, *ancsNavSource, *ancsNavClose;
extern TurnIcon ancsNavTurn;
extern lv_image_dsc_t mapFrame;
extern uint32_t mapReceivedAt;
extern bool mapLive;
extern lv_obj_t* pairingPanel;
extern lv_obj_t *pinPanel, *pinDots, *pinHint;
extern char pinTyped[5];
extern uint32_t pendingPasskey;
extern bool pendingPasskeyValid;
extern uint8_t pinFailures;
extern uint32_t pinLockedUntil, pairUnlockedUntil;
extern lv_obj_t *lockSheet, *lockPinButton;
extern bool pinUnlocked, pinForUnlock;
extern volatile bool pendingLockTap;
extern uint32_t lockSheetUntil;
extern lv_obj_t* pairingCode;
extern lv_obj_t* musicTitle;
extern lv_obj_t* musicArtist;
extern lv_obj_t* musicStatus;
extern lv_obj_t* musicVolume;
extern lv_obj_t* musicVolumeBar;
extern lv_obj_t* musicPlayer;
extern lv_obj_t* rowBadges[10];
extern lv_obj_t* rowBadgeText[10];
extern lv_obj_t* qsPanel;
extern lv_obj_t *infoPanel, *infoList;
extern lv_obj_t *infoValues[INFO_ROWS];
extern uint32_t infoRefreshedAt;
extern lv_obj_t *qsBrightValue, *qsVolumeValue, *qsTiles[3], *qsTileValues[3];
extern volatile int pendingQs;
extern bool quietNotices;
extern bool linkSecured;
extern lv_obj_t* musicButtons[MUSIC_BUTTON_COUNT];
extern lv_obj_t* musicPlayIcon;
extern bool musicAvailable;
extern bool musicPlaying;
extern bool musicPlaybackKnown;
extern int musicVolumePercent;
extern uint16_t supportedMusicCommands;
extern uint32_t musicFeedbackUntil;
extern InboxEntry notices[11];
extern size_t count;
extern size_t selected;
extern int currentPage;
extern bool clockValid;
extern int32_t utcOffset;
extern int64_t renderedSecond;
extern uint32_t lastNavigationUid;
extern bool hasNavigationNotice;
extern phone::Notice navigationNotice;
extern bool refreshBusy;
extern uint32_t feedbackUntil;
extern const lv_font_t* textFont;
extern bool homeFontsReady;
extern uint16_t* mapPixels[2];
extern int mapPixelTarget, mapPixelShown;
extern TaskHandle_t mapDecodeTask;
extern std::atomic<int> mapDecodeState;
extern const uint8_t* mapDecodeJpeg;
extern size_t mapDecodeSize;
extern uint32_t mapDecodeMs;
extern uint32_t mapDecodeFrame;
extern hudnav::MapMotion mapDecodeMotion;
extern TurnIcon navTurn, rideTurnIcon;
extern char heardQuestion[192];
extern bool aiRecordingNow;

inline bool hudLocked() { return !linkSecured && !pinUnlocked; }
inline bool photoShown() { return wallpaperBackground() && wallpaperHas(); }
inline uint32_t softInk() { return photoShown() ? 0xD8D8DC : MUTED; }

// Core helpers (companion_ui.cpp)
void recolor(lv_obj_t* obj, const Palette& old);
void applySettings();
bool fontRendersGlyph(uint32_t codepoint, const lv_font_t* font = &hud_font_vietnamese);
lv_obj_t* label(lv_obj_t* parent, int x, int y, int width, const char* text,
                uint32_t color = WHITE, const lv_font_t* font = nullptr);
lv_obj_t* box(lv_obj_t* parent, int x, int y, int width, int height, uint32_t color);
void showPage(int index);
void onGesture(lv_event_t* event);
lv_obj_t* messageArea(lv_obj_t* parent, int y, int height, lv_obj_t*& title, lv_obj_t*& body);
lv_obj_t* iconButton(lv_obj_t* parent, int x, int y, int width, const char* icon,
                     lv_event_cb_t action, void* data = nullptr);

// page_swipe.cpp
bool showTopBar(bool visible);         // clock, battery and title above the pages
void requestPage(int page);            // animated page change on the next tick
bool pageSwipeTouch(bool down, int x, int y, bool starting, bool blocked);
void pageSwipeCancelTouch();
void pageSwipeTick();

// apps.cpp
void buildApps();
void appsTick(uint32_t now);
void appsPageShown();
void appsEdgeSwipe();                  // up from the bottom edge
bool menuTouch(bool down, int x, int y, bool starting);
int swipeTarget(int page, int direction);
bool isMenuPage(int page);
bool appIsFullScreen();
bool appFromMenu();                    // a built-in page that goes back to the menu
void appBack();
int appsOpenId();
lv_obj_t* appsBarIcon();
bool alarmRinging();
int alarmCount();
int vehicleLeft(int item);
bool cameraShown();
bool cameraDecoding();
uint32_t cameraFrames();

// touch_assist.cpp
constexpr lv_obj_flag_t TOUCH_MODAL = LV_OBJ_FLAG_USER_1, TOUCH_EXACT = LV_OBJ_FLAG_USER_2;
void touchModal(lv_obj_t* obj);        // a missed press never reaches what lies behind it
void touchExact(lv_obj_t* obj);        // only a direct hit counts (cannot be undone)
lv_point_t touchAim(lv_point_t finger);
lv_obj_t* touchTarget(lv_point_t point);

// inbox_scroll.cpp
void buildInboxScroll();
void inboxRowsChanged();               // text or colours of the rows are different now
void inboxScrollTick(uint32_t now);

// clock_faces.cpp
void updateSpeedFaces(uint32_t now);
void formatDistance(char* out, size_t size, uint32_t metres);
bool todayMetres(uint32_t& metres);
bool todayText(char* out, size_t size);
bool weatherText(char* out, size_t size, bool& rainy);
bool weatherBrief(char* out, size_t size, bool& rainy, bool& stale);
void showRainWarning(const char* text);
void updateRideFace(uint32_t now);
uint8_t autoBrightnessLevel();
lv_obj_t* shade(lv_obj_t* parent, int y, int height, lv_opa_t top, lv_opa_t bottom);
void buildInfograph();
void applyFullFaceColors(bool photo);
void updateInfograph();
void updateDialRings();
void setLunarRing(int day, int month, bool leap);
extern lv_obj_t *dialRingBox, *rideSpeedBar, *dialRings[4];
void arcIfChanged(lv_obj_t* arc, int value);
void buildDials();
void styleDials(int face, bool light);
void updateDials(const tm& now, const char* lunar);
void buildWallFace();
void setIfChanged(lv_obj_t* obj, const char* text);
const uint16_t* bakeWallpaper(int layout);
void setLockLayout(bool on);
void updateWallFace(uint32_t now);
void updateBatteryLabel();

// map_view.cpp
void resetMapPreview();
bool decodeMapJpeg(const uint8_t* data, size_t size, uint16_t* out, unsigned width = MAP_W, unsigned height = MAP_H);
void mapDecodeWorker(void*);
void startMapDecode(const uint8_t* jpeg, size_t size);
bool startPictureDecode(const uint8_t* jpeg, size_t size, uint16_t* out);   // 320x240, for the camera
void clearMaps(bool force = false);
void updateGoogleOverlay();
void showNavigationNotice(const phone::Notice& notice);
void setMapPan(bool enabled);
void onMapControl(lv_event_t* event);
void onMapMenu(lv_event_t*);
void openMapSearch(lv_event_t*);
TurnIcon makeTurnIcon(lv_obj_t* tile, lv_obj_t* glyph, uint32_t ink);
void setTurnIcon(TurnIcon& icon, int maneuver);
void statusText(char* out, size_t size);
void buildNavOverlay();
void buildAncsNavPanel();
void updateAncsNav(uint32_t now);
void closeAncsNav(lv_event_t*);
void setMapFullscreen(bool on);
void showFollowingTurn(lv_obj_t* caption, const TripInfo& trip, bool visible);
void formatHazardPill(uint8_t kind, uint16_t metres, bool compact, char* out, size_t size, uint32_t& bg, uint32_t& border);
void styleLimitSign(lv_obj_t* sign, const SafetyInfo& safety);
void updateNavOverlay(uint32_t now);
void placeNavWarnings();
void cancelMapStop(lv_event_t*);
void confirmMapStop(lv_event_t*);
void askMapStop(lv_event_t*);
void updateMapMotion(uint32_t now, bool modal);
void updateMapChrome(uint32_t now);
void onMapHomeMic(lv_event_t* event);
void onMapHistoryChoose(lv_event_t* event);
void onMapQuickPoi(lv_event_t* event);
void closeMapSearch(lv_event_t*);
void onMapSearchMic(lv_event_t* event);
void onMapSearchChoose(lv_event_t* event);
void onMapSearchStart(lv_event_t*);
void refreshMapSearch();
void onMapTouch(lv_event_t* event);
void updateMapPinch(uint32_t now);

// inbox_music.cpp
uint64_t noticeFingerprint(const phone::Notice& notice);
bool isNavigationApp(const char* id);
const char* appName(const char* id);
void updateInboxCount();
void receivedTime(const InboxEntry& entry, char* text, size_t capacity, bool withDate);
bool sourceTime(const InboxEntry& entry, char* text, size_t capacity, bool withDate);
void sortInbox();
void setFontSafeText(lv_obj_t* target, const char* text, bool flatten);
void setInboxPreview(lv_obj_t* target, const char* text);
void refreshInbox();
void status(uint32_t color);
void setRefreshBusy(bool busy);
void feedback(const char* text);
void onRefresh(lv_event_t*);
void openNotice(lv_event_t* event);
void backToList(lv_event_t*);
void removeLocal(size_t index);
void requestDelete(size_t index);
void confirmDelete(lv_event_t*);
void cancelDelete(lv_event_t*);
void askDelete(lv_event_t* event);
void hidePopup();
void onPopupPressed(lv_event_t*);
void onPopup(lv_event_t*);
void onPopupClose(lv_event_t*);
void setPopupBadge(const char* appId, const char* name, uint32_t fixedColor = 0);
void revealPopup(uint32_t ms);
void showNoticePopup(const phone::Notice& notice);
void hideCallBanner();
void onCallBanner(lv_event_t*);
void showIncomingCallBanner(const phone::Notice& notice);
PhoneMusicCommand playCommand();
void updateMusicControls();
void musicHint(const char* text);
void onMusicCommand(lv_event_t* event);
void resetMusic();

// ai_overlay.cpp
void closeAi(lv_event_t*);
void executeAiTool(const AiToolRequest& request);
void renderAiMessage(size_t index, bool assistant, bool waiting);
void refreshAiChat(const AiVoiceView& view);
void updateAiTyping(uint32_t now, const AiVoiceView& view);
void applyPendingAiGesture();

// quick_settings_pin.cpp
lv_obj_t* pillButton(lv_obj_t* parent, int x, int y, int w, int h, const char* icon, const char* text, uint32_t fill);
void refreshInfoPanel();
void closeInfoPanel();
void openInfoPanel();
extern volatile int pendingInfo;       // 1 open from quick settings, 2 from the menu, -1 close
void buildInfoPanel();
void updateInfoPanel(uint32_t now);
void refreshQuickSettings();
void buildQuickSettings();
void applyPendingQuickSettings();
bool quickSettingsTouch(bool down, int x, int y, bool starting, bool wakeOnly);
void refreshPinPanel(const char* hint = nullptr);
void showPinPanel();
void onPinKey(lv_event_t* event);
void buildPinPanel();
void onLockPin(lv_event_t*);
void buildLockSheet();
void updateLock(uint32_t now);

}  // namespace hud_ui
