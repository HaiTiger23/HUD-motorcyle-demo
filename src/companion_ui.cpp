#include "companion_ui_internal.h"
#include "transition.h"

namespace hud_ui {
uint32_t BG = 0x000001;
uint32_t PANEL = 0x202022;
uint32_t CYAN = 0x3DB8FF;
uint32_t WHITE = 0xFFFFFE;
uint32_t MUTED = 0xA9A9B2;
uint32_t BUTTON = 0x39393C;
int viewWidth=320,viewHeight=240,pageWidth=300,pageHeight=200;
lv_obj_t *inboxDeleteAll,*aiCloseButton,*aiListeningHint,*popupCloseButton,*mapPortraitHint;
uint32_t OVERLAY = 0x212123;
lv_obj_t* root;
lv_obj_t* pages[PAGE_COUNT];
lv_obj_t* pageDots[PAGE_COUNT];
lv_obj_t* smallClock;
lv_obj_t* lunarLabel;
uint32_t swipeCount = 0;
lv_obj_t* statusDot;
lv_obj_t* batteryLabel;
bool wakeRequested=false;
lv_obj_t* clockLabel;
lv_obj_t* dateLabel;
lv_obj_t* extraLabel;
lv_obj_t* analog;
lv_obj_t *dialRingBox, *rideSpeedBar;
lv_obj_t *speedDigital, *speedDigitalValue, *speedDigitalStatus, *speedDigitalClock, *speedDigitalDate;
lv_obj_t *speedDial, *speedDialValue, *speedDialClock, *speedDialNeedle;
lv_point_precise_t speedDialNeedlePoints[2];
// Riding face: replaces the chosen face on page 0 while a trip is active.
lv_obj_t *rideFace,*rideSpeed,*rideUnit,*rideClock,*rideDate,*rideWeather,*rideLeftTitle,*rideLeft,*rideCard,*rideArrow,*rideArrowIcon,*rideTurn,*rideStreet;
lv_obj_t* rideThen;
bool rideVisible=false;   // ride face on screen (trip, or chosen as the default face)
bool rideTrip=false;      // a trip is actually running
char lunarText[32] = "Âm --/--";
// Photo background (any face) and the full-screen "iPhone" lock-screen face (8).
// "Infograph" face (9): Apple Watch Infograph Modular style, full screen.
lv_obj_t *igFace,*igTime,*igDay,*igDate,*igCard,*igCardTitle,*igCardValue,*igCardSub,*igRings[4],*igRingValues[4];
lv_obj_t *wallFace,*wallImage,*wallDim,*wallTopShade,*wallBottomShade,*wallDate,*wallClock,*wallHint,*wallPills[3],*wallPillValues[3];
int wallState=-1;   // cached layout: -1 unknown, 0 off, 1 photo behind a face, 2 lock-screen layout
lv_image_dsc_t wallDsc{};
bool wallVisible=false;
uint32_t wallShownRevision=0;
bool rainWarned=false;
float speedDialDisplayed = -1;
uint32_t speedDialUpdatedAt = 0;
uint32_t appliedRevision = 0;
lv_obj_t* noticePopup;
lv_obj_t* popupApp;
lv_obj_t* popupSender;
lv_obj_t* popupAppName;
lv_obj_t* popupBody;
lv_obj_t* popupText;
lv_obj_t* popupBadge;   // coloured circle with the app's initial
uint32_t popupUntil = 0;
uint32_t popupUid = 0;
uint32_t overlayShownAt = 0;
lv_obj_t* inboxApp;
lv_obj_t* inboxTitle;
lv_obj_t* inboxBody;
lv_obj_t* inboxCount;
lv_obj_t* refreshButton;
lv_obj_t* refreshCaption;
lv_obj_t* inboxList;
lv_obj_t* inboxDetail;
lv_obj_t* inboxTime;
lv_obj_t* detailDelete;
lv_obj_t* inboxRows[10];
lv_obj_t* rowTimes[10];
lv_obj_t* rowTitles[10];
lv_obj_t* rowContents[10];
lv_obj_t* deleteDialog;
lv_obj_t* deletePrompt;
bool detailOpen = false;
uint32_t detailUid = 0;
bool deletingAll = false;
uint32_t deleteUid = 0;
uint32_t hiddenUids[64];
size_t hiddenCount = 0;
uint64_t hiddenFingerprints[64];
size_t hiddenFingerprintCount = 0;
lv_obj_t* speedBox;
lv_obj_t* speedLabel;
lv_obj_t* mapTitle;
lv_obj_t* mapBody;
lv_obj_t* mapSource;
lv_obj_t* mapImage;
lv_obj_t* mapControls;
lv_obj_t* mapPanButton;
lv_obj_t *mapMenuButton,*mapStopDialog,*mapStopMessage;
bool mapMenuOpen=false,mapStopPending=false;
uint32_t mapMenuAt=0,mapStopAt=0;
lv_obj_t *mapSearchButton,*mapSearchPanel,*mapSearchStatus,*mapSearchMic,*mapSearchStart,*mapSearchCancel;
HudDestinationUi mapSearchUi;
HudMapHomeUi mapHomeUi;
AiHistoryView mapHistoryState;
bool mapTripActive=false,mapHomeRecording=false;
uint32_t mapHistoryAppliedRevision=UINT32_MAX;
AiDestinationView mapSearchState;
uint32_t mapSearchRevision=UINT32_MAX;
uint32_t mapSearchCompletedSession=0;
uint32_t mapSearchPreviewSession=0;
uint32_t mapSearchResultsSession=0;
lv_obj_t* aiStatus;
lv_obj_t* aiChatList;
lv_obj_t* aiEmpty;
lv_obj_t* aiListening;
lv_obj_t* aiPulse;
lv_obj_t* aiListenText;
lv_obj_t* aiListenCircle;
uint32_t aiTypingAt=0;
bool aiTypingStatus=false;
AiTurn* aiTurns=nullptr;
size_t aiTurnCount=0;
lv_obj_t* aiRows[AI_TURNS*2];
lv_obj_t* aiBubbles[AI_TURNS*2];
lv_obj_t* aiBodies[AI_TURNS*2];
hudvoice::AiGesture aiGesture;
hudvoice::Gesture pendingAiGesture=hudvoice::Gesture::None;
bool aiHolding=false;
int aiReturnPage=0;
uint32_t aiRevision=UINT32_MAX;
bool mapPanMode = false;
bool mapDragging = false;
lv_point_t mapDragStart{};
lv_obj_t* googleOverlay;
// Full-screen navigation overlay: turn card on top, info bar at the bottom.
lv_obj_t *navCard,*navArrow,*navArrowIcon,*navDistance,*navStreet,*navBar,*navEta,*navSpeed,*navSpeedRing,*navStatus;
lv_obj_t *navLimitSign=nullptr,*navLimitLabel=nullptr,*navCameraPill=nullptr,*navCameraLabel=nullptr;
lv_obj_t *rideLimitSign=nullptr,*rideLimitLabel=nullptr,*rideCameraLabel=nullptr;
lv_obj_t *callBanner=nullptr,*callTitle=nullptr,*callSub=nullptr;
uint32_t callBannerUntil=0,callBannerUid=0;
lv_obj_t *qsStatus=nullptr,*infoStatus=nullptr;   // "21:53 · 86%" on full-screen panels
lv_obj_t* navThen;
bool mapFull=false;
lv_obj_t* mapDoneButton=nullptr;   // small "Xong" chip shown instead of the dock in hand-control mode
lv_obj_t *mapTouchSurface=nullptr, *mapZoomIn=nullptr, *mapZoomOut=nullptr, *mapStaleLabel=nullptr;
lv_obj_t *mapVehicleDot=nullptr, *mapVehicleArrow=nullptr;
hudnav::MapMotion mapVisibleMotion;
int mapScrollOffset=0, mapScrollCorrection=0;
uint32_t mapScrollCorrectionAt=0, mapLastShiftAt=0;
bool mapScrollAtLimit=false;
uint32_t mapMotionShifts=0, mapMotionFrames=0, mapMotionAligned=0, mapMotionLimits=0;
// Local preview while the phone prepares the next frame: drag offset and zoom.
bool mapPreviewActive=false;
uint32_t mapPreviewAt=0;
uint32_t mapDragFrame=0;   // frame the accumulated drag is measured from (0 = none)
uint32_t mapMicPressedAt=0, mapMicStartedAt=0;
bool mapMicLatched=false;   // tap mode: keeps listening after the finger lifts
MapPinch mapPinch;
// Two-finger pinch/rotate: classified in the touch callback, applied on the UI tick.
// Hold anywhere on the map for 3 s to end the trip.
lv_obj_t *mapHoldRing=nullptr,*mapHoldArc=nullptr;
uint32_t mapHoldStart=0; lv_point_t mapHoldPoint{}; bool mapHoldArmed=false, mapHoldFired=false;
lv_obj_t* googleHeading;
lv_obj_t* googleText;
phone::Notice googleGuide;
bool hasGoogleGuide = false;
uint32_t googleGuideAt = 0;
phone::NavCue ancsNavCue{};
uint32_t ancsNavAt = 0;
bool ancsNavActive = false;
uint32_t ancsNavLastHash = 0;
lv_obj_t *ancsNavPanel=nullptr,*ancsNavArrowBox=nullptr,*ancsNavArrowIcon=nullptr,*ancsNavDist=nullptr,*ancsNavText=nullptr,*ancsNavSource=nullptr,*ancsNavClose=nullptr;
TurnIcon ancsNavTurn;
lv_image_dsc_t mapFrame{};
uint32_t mapReceivedAt = 0;
bool mapLive = false;
lv_obj_t* pairingPanel;
// Owner-PIN gate shown before the pairing code when a PIN is set.
lv_obj_t *pinPanel,*pinDots,*pinHint;
char pinTyped[5]={};
uint32_t pendingPasskey=0;
bool pendingPasskeyValid=false;
uint8_t pinFailures=0;
uint32_t pinLockedUntil=0, pairUnlockedUntil=0;
// Lock: without the owner's iPhone only the clock page is reachable.
lv_obj_t *lockSheet,*lockPinButton;
bool pinUnlocked=false, pinForUnlock=false;
volatile bool pendingLockTap=false;
uint32_t lockSheetUntil=0;
lv_obj_t* pairingCode;
lv_obj_t* musicTitle;
lv_obj_t* musicArtist;
lv_obj_t* musicStatus;
lv_obj_t* musicVolume;
lv_obj_t* musicVolumeBar;
lv_obj_t* musicPlayer;
lv_obj_t* rowBadges[10];
lv_obj_t* rowBadgeText[10];
// Quick settings (swipe down from the top edge).
lv_obj_t* qsPanel=nullptr;
// Device information screen, opened from quick settings.
lv_obj_t *infoPanel=nullptr,*infoList=nullptr;
lv_obj_t *infoValues[INFO_ROWS];
uint32_t infoRefreshedAt=0;
lv_obj_t *qsBrightValue,*qsVolumeValue,*qsTiles[3],*qsTileValues[3];
volatile int pendingQs=0;            // set by the touch callback, applied in the tick
bool quietNotices=false;            // "Im lặng": keep in inbox, no popup, no wake
bool linkSecured=false;
// A photo is on screen behind the faces. Muted grey text is unreadable on most photos
// (contrast < 3:1 above ~55% brightness), so secondary text switches to a light ink and
// the small info lines/pills get a dark translucent backing.
lv_obj_t* musicButtons[MUSIC_BUTTON_COUNT];
lv_obj_t* musicPlayIcon;
bool musicAvailable = false;
bool musicPlaying = false;
bool musicPlaybackKnown=false;
int musicVolumePercent = -1;
uint16_t supportedMusicCommands = 0;
uint32_t musicFeedbackUntil = 0;
InboxEntry notices[11]; // One temporary candidate before retaining the newest ten.
size_t count = 0;
size_t selected = 0;
int currentPage = 0;
bool clockValid = false;
int32_t utcOffset = 7 * 3600;
int64_t renderedSecond = -1;
uint32_t lastNavigationUid = 0;
bool hasNavigationNotice = false;
phone::Notice navigationNotice;
bool refreshBusy = false;
uint32_t feedbackUntil = 0;
const lv_font_t* textFont = &hud_font_vietnamese;
bool homeFontsReady = false;
uint16_t* mapPixels[2]={nullptr,nullptr};
int mapPixelTarget=0, mapPixelShown=0;
TaskHandle_t mapDecodeTask=nullptr;
std::atomic<int> mapDecodeState{MAP_IDLE};
const uint8_t* mapDecodeJpeg=nullptr;
size_t mapDecodeSize=0;
uint32_t mapDecodeMs=0;
uint32_t mapDecodeFrame=0;
hudnav::MapMotion mapDecodeMotion;
TurnIcon navTurn, rideTurnIcon;
char heardQuestion[192]="";
bool aiRecordingNow=false;

void recolor(lv_obj_t* obj, const Palette& old) {
    const uint32_t bg = lv_color_to_u32(lv_obj_get_style_bg_color(obj, LV_PART_MAIN)) & 0xffffff;
    if (bg == old.bg) lv_obj_set_style_bg_color(obj, lv_color_hex(BG), 0);
    else if (bg == old.panel) lv_obj_set_style_bg_color(obj, lv_color_hex(PANEL), 0);
    else if (bg == old.button) lv_obj_set_style_bg_color(obj, lv_color_hex(BUTTON), 0);
    else if (bg == old.overlay) lv_obj_set_style_bg_color(obj, lv_color_hex(OVERLAY), 0);
    else if (bg == old.muted) lv_obj_set_style_bg_color(obj, lv_color_hex(MUTED), 0);
    else if (bg == old.accent) lv_obj_set_style_bg_color(obj, lv_color_hex(CYAN), 0);
    const uint32_t color = lv_color_to_u32(lv_obj_get_style_text_color(obj, LV_PART_MAIN)) & 0xffffff;
    if (color == old.accent) lv_obj_set_style_text_color(obj, lv_color_hex(CYAN), 0);
    else if (color == old.text) lv_obj_set_style_text_color(obj, lv_color_hex(WHITE), 0);
    else if (color == old.muted) lv_obj_set_style_text_color(obj, lv_color_hex(MUTED), 0);
    else if (color == old.bg) lv_obj_set_style_text_color(obj, lv_color_hex(BG), 0);
    if((lv_color_to_u32(lv_obj_get_style_border_color(obj,LV_PART_MAIN)) & 0xffffff)==old.accent)
        lv_obj_set_style_border_color(obj,lv_color_hex(CYAN),0);
    if((lv_color_to_u32(lv_obj_get_style_line_color(obj,LV_PART_MAIN)) & 0xffffff)==old.accent)
        lv_obj_set_style_line_color(obj,lv_color_hex(CYAN),0);
    for (uint32_t i = 0; i < lv_obj_get_child_count(obj); ++i)
        recolor(lv_obj_get_child(obj, i), old);
}

void applySettings() {
    const auto& config = hudSettingsGet();
    const Palette palettes[] = {
        // Black pages, grey cards and one accent. The odd last digits keep the theme's colours
        // apart from fixed black and white, which recolor() must leave alone.
        {0x000001,0x202022,0x3DB8FF,0xFFFFFE,0xA9A9B2,0x39393C,0x212123},
        {0x000001,0x202022,0x30D158,0xFFFFFE,0xA9A9B2,0x39393C,0x212123},
        {0x000001,0x202022,0xFF9F0A,0xFFFFFE,0xA9A9B2,0x39393C,0x212123},
        {0x000001,0x202022,0xFF6B9A,0xFFFFFE,0xA9A9B2,0x39393C,0x212123},
        {0xEFF2F7,0xFFFFFE,0x0062CC,0x010102,0x5F5F66,0xE0E4E8,0xFFFFFD},
        {0xEFF2F7,0xFFFFFE,0x1B7A35,0x010102,0x5F5F66,0xE0E4E8,0xFFFFFD},
        {0xEFF2F7,0xFFFFFE,0xA04A00,0x010102,0x5F5F66,0xE0E4E8,0xFFFFFD},
        {0xEFF2F7,0xFFFFFE,0xC2185B,0x010102,0x5F5F66,0xE0E4E8,0xFFFFFD}
    };
    const Palette old{BG,PANEL,CYAN,WHITE,MUTED,BUTTON,OVERLAY};
    // Over a photo, light themes switch to their dark twin so text stays readable.
    // Only a photo background forces the dark twin of a light theme.
    const auto& next = palettes[wallpaperBackground() ? config.theme % 4 : config.theme];
    BG=next.bg; PANEL=next.panel; CYAN=next.accent; WHITE=next.text;
    MUTED=next.muted; BUTTON=next.button; OVERLAY=next.overlay;
    recolor(root, old); recolor(pairingPanel, old);   // the notification pill keeps its own colours
    for(auto panel : {qsPanel, infoPanel, pinPanel, lockSheet}) if(panel) recolor(panel, old);
    lv_obj_set_style_bg_color(musicVolumeBar, lv_color_hex(PANEL), LV_PART_MAIN);
    lv_obj_set_style_bg_color(musicVolumeBar, lv_color_hex(config.theme >= 4 ? 0xC8CCD0 : 0x48484C), LV_PART_INDICATOR);
    for (auto card : {noticePopup, callBanner, pairingPanel, mapStopDialog}) {
        if (!card) continue;       // keeps the card apart from a page of the same grey
        lv_obj_set_style_outline_width(card, 4, 0);
        lv_obj_set_style_outline_color(card, lv_color_hex(BG), 0);
    }
    if(mapPanButton) lv_obj_set_style_border_color(mapPanButton,lv_color_hex(CYAN),LV_STATE_CHECKED);
    if(aiPulse) {
        lv_obj_set_style_bg_color(aiPulse,lv_color_hex(CYAN),0);
        lv_obj_set_style_border_color(aiPulse,lv_color_hex(CYAN),0);
        lv_obj_set_style_bg_color(aiListenCircle,lv_color_hex(CYAN),0);
        lv_obj_set_style_text_color(aiListenText,lv_color_hex(BG),0);
    }
    for (int i = 0; i < PAGE_COUNT; ++i) {
        lv_obj_set_style_bg_color(pageDots[i], lv_color_hex(i == currentPage ? CYAN : MUTED), 0);
    }
    // Faces 6/7 used to be standalone speed faces; 6 is now the ride face and 7 is retired.
    const bool speedDigitalFace = false;
    const bool speedDialFace = false;
    const bool speedFace = speedDigitalFace || speedDialFace;
    const bool round = config.face == 2 || config.face == 5;
    const bool classic = config.face == 5;
    // The watch faces draw the time themselves; the plain line only shows until the clock is set.
    const bool own = rideVisible || config.face == RIDE_FACE || config.face == PHONE_FACE || config.face == INFO_FACE || speedFace;
    styleDials(clockValid && !own ? config.face : -1, config.theme >= 4);
    for (auto obj : {clockLabel, extraLabel, lunarLabel}) lv_obj_set_hidden(obj, true);
    lv_obj_set_hidden(dateLabel, own || clockValid);
    lv_obj_set_y(dateLabel, 78);
    lv_obj_set_style_text_color(dateLabel, lv_color_hex(CYAN), 0);
    lv_obj_set_hidden(speedDigital, !speedDigitalFace);
    lv_obj_set_hidden(speedDial, !speedDialFace);
    lv_obj_set_style_text_color(speedDigitalValue, lv_color_hex(WHITE), 0);
    lv_obj_set_style_text_color(speedDigitalClock, lv_color_hex(CYAN), 0);
    lv_obj_set_style_text_color(speedDigitalDate, lv_color_hex(MUTED), 0);
    lv_obj_set_style_text_color(speedDialValue, lv_color_hex(WHITE), 0);
    lv_obj_set_style_text_color(speedDialClock, lv_color_hex(CYAN), 0);
    lv_obj_set_style_line_color(speedDialNeedle, lv_color_hex(CYAN), 0);
    // Existing inbox rows must obey a newly changed filter immediately.
    for (size_t i = 0; i < count;) {
        if (hudSettingsAllowNotification(notices[i].app)) { ++i; continue; }
        for (size_t j = i + 1; j < count; ++j) notices[j-1] = notices[j];
        --count;
    }
    appliedRevision = hudSettingsRevision();
    inboxRowsChanged();
    if (hasNavigationNotice && !mapLive && !hudSettingsAllowNotification(navigationNotice.app)) clearMaps(true);
    renderedSecond = -1;
}

bool fontRendersGlyph(uint32_t codepoint, const lv_font_t* font) {
    lv_font_glyph_dsc_t glyph{};
    if (!lv_font_get_glyph_dsc(font, &glyph, codepoint, 0) ||
        !glyph.box_w || !glyph.box_h) return false;
    auto buffer = lv_draw_buf_create(glyph.box_w, glyph.box_h, LV_COLOR_FORMAT_A8, 0);
    if (!buffer) return false;
    memset(buffer->data, 0, buffer->data_size);
    // The bitmap may come from the glyph cache instead of our buffer.
    auto bitmap = static_cast<const lv_draw_buf_t*>(lv_font_get_glyph_bitmap(&glyph, buffer));
    const bool decoded = bitmap != nullptr;
    bool visible = false;
    if (decoded) {
        for (uint32_t i = 0; i < bitmap->data_size; ++i) {
            if (bitmap->data[i]) { visible = true; break; }
        }
    }
    lv_font_glyph_release_draw_data(&glyph);
    lv_draw_buf_destroy(buffer);
    return decoded && visible;
}

lv_obj_t* label(lv_obj_t* parent, int x, int y, int width, const char* text,
                uint32_t color, const lv_font_t* font) {
    auto obj = lv_label_create(parent);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_width(obj, width);
    lv_obj_set_style_text_font(obj, font ? font : textFont, 0);
    lv_obj_set_style_text_color(obj, lv_color_hex(color), 0);
    lv_label_set_text(obj, text);
    return obj;
}

lv_obj_t* box(lv_obj_t* parent, int x, int y, int width, int height, uint32_t color) {
    auto obj = lv_obj_create(parent);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, width, height);
    lv_obj_set_style_bg_color(obj, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_radius(obj, 10, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_scrollable(obj, false);
    lv_obj_set_event_bubble(obj, true);
    lv_obj_set_gesture_bubble(obj, true);
    return obj;
}

void showPage(int index) {
    currentPage = (index + PAGE_COUNT) % PAGE_COUNT;
    if(currentPage==2 && !mapTripActive && !mapHomeRecording) aiVoiceHistoryControl(0);
    if (noticePopup) {
        lv_obj_set_hidden(noticePopup, true);
        popupUntil = 0;
    }
    for (int i = 0; i < PAGE_COUNT; ++i) {
        lv_obj_set_hidden(pages[i], i != currentPage);
        lv_obj_set_hidden(pageDots[i],true);
        lv_obj_set_style_bg_color(pageDots[i], lv_color_hex(i == currentPage ? CYAN : MUTED), 0);
    }
    if (deleteDialog && currentPage != 1) lv_obj_set_hidden(deleteDialog, true);
    appsPageShown();
}


void onGesture(lv_event_t* event) {
    if(hudLocked()) return;
    if(infoPanel && lv_obj_is_visible(infoPanel)) return;
    if(currentPage>=NORMAL_PAGES || aiGesture.consumes()) return;
    if(qsPanel && !lv_obj_is_hidden(qsPanel)) return;
    if (mapPanMode && lv_event_get_target(event)==mapTouchSurface) return;
    auto input = lv_indev_active();
    if (!input) return;
    if (lv_obj_is_visible(pairingPanel)) return;
    if (deleteDialog && lv_obj_is_visible(deleteDialog)) return;
    if (mapStopDialog && lv_obj_is_visible(mapStopDialog)) return;
    const auto direction = lv_indev_get_gesture_dir(input);
    if (direction != LV_DIR_LEFT && direction != LV_DIR_RIGHT) return;
    lv_indev_wait_release(input);
    ++swipeCount;
    // Only reached without the DMA display driver; otherwise pageSwipeTouch() owns swipes.
    if (direction == LV_DIR_LEFT) showPage((currentPage + 1)%NORMAL_PAGES);
    if (direction == LV_DIR_RIGHT) showPage((currentPage + NORMAL_PAGES - 1)%NORMAL_PAGES);
    Serial.printf("HUD swipe: page=%d; count=%u\n", currentPage, swipeCount);
}

// Text that fits its box at 18 px stays there; longer text goes to 14 px, which shows about
// 60 % more, before the reader has to scroll.
void fitText(lv_obj_t* text, const char* value, int width, int height) {
    lv_obj_set_width(text, width);
    lv_obj_set_style_text_line_space(text, -2, 0);
    lv_obj_set_style_text_font(text, textFont, 0);
    setFontSafeText(text, value, false);
    lv_point_t size{};
    lv_text_get_size(&size, lv_label_get_text(text), textFont, 0, -2, width, LV_TEXT_FLAG_NONE);
    if (size.y <= height) return;
    lv_obj_set_style_text_font(text, &hud_font_vietnamese_14, 0);
    setFontSafeText(text, value, false);
}

void showDistance(lv_obj_t* target, const char* text) {
    bool digits = isdigit(uint8_t(text[0]));
    for (const char* p = text; *p; ++p) if (uint8_t(*p) >= 0x80) digits = false;
    const lv_font_t* font = digits ? &hud_font_num_38 : &hud_font_vietnamese_24;
    if (lv_obj_get_style_text_font(target, LV_PART_MAIN) != font) {
        lv_obj_set_style_text_font(target, font, 0);
        lv_obj_set_style_pad_top(target, digits ? 0 : 4, 0);
    }
    setFontSafeText(target, text, true);
}

void setStreet(lv_obj_t* target, const char* instruction, bool compact) {
    // The arrow already says which way: keep the street name, which was being cut off.
    const char* into = strstr(instruction, " vào ");
    const char* street = into && into[strlen(" vào ")] ? into + strlen(" vào ") : instruction;
    lv_point_t size{};
    lv_text_get_size(&size, street, textFont, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    const lv_font_t* font = compact || size.x > lv_obj_get_style_width(target, LV_PART_MAIN) ? &hud_font_vietnamese_14 : textFont;
    if (lv_obj_get_style_text_font(target, LV_PART_MAIN) != font) lv_obj_set_style_text_font(target, font, 0);
    setFontSafeText(target, street, true);
}

lv_obj_t* messageArea(lv_obj_t* parent, int y, int height, lv_obj_t*& title, lv_obj_t*& body) {
    auto area = box(parent, 0, y, 300, height, PANEL);
    lv_obj_set_style_radius(area, 20, 0);
    lv_obj_set_style_pad_left(area, 14, 0); lv_obj_set_style_pad_ver(area, 6, 0);
    lv_obj_set_event_bubble(area,false); // a scroll state on the parents redraws the whole screen
    lv_obj_set_scrollable(area, true);
    lv_obj_set_scroll_dir(area, LV_DIR_VER);
    lv_obj_set_style_pad_right(area, 5, 0);
    lv_obj_set_flex_flow(area, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(area, 5, 0);
    title = label(area, 0, 0, 270, "");
    body = label(area, 0, 0, 270, "", MUTED);
    return area;
}

// No shadow and no grey wash: a disabled button only fades its icon.
void flatButton(lv_obj_t* button) {
    lv_obj_set_style_shadow_width(button,0,0);
    lv_obj_set_style_recolor_opa(button,LV_OPA_TRANSP,LV_STATE_DISABLED);
    lv_obj_set_style_text_opa(button,90,LV_STATE_DISABLED);
}

lv_obj_t* iconButton(lv_obj_t* parent,int x,int y,int width,const char* icon,lv_event_cb_t action,void* data) {
    auto button=lv_button_create(parent);
    lv_obj_set_pos(button,x,y); lv_obj_set_size(button,width,30);
    lv_obj_set_style_bg_color(button,lv_color_hex(PANEL),0);
    lv_obj_set_style_radius(button,LV_RADIUS_CIRCLE,0); flatButton(button);
    lv_obj_set_style_pad_all(button,0,0);
    auto caption=label(button,0,0,width,icon,CYAN,&lv_font_montserrat_18);
    lv_obj_set_style_text_align(caption,LV_TEXT_ALIGN_CENTER,0); lv_obj_center(caption);
    lv_obj_add_event_cb(button,action,LV_EVENT_CLICKED,data);
    return button;
}

}  // namespace hud_ui

using namespace hud_ui;

void companionUiBegin() {
    const bool fontOk = fontRendersGlyph('A') && fontRendersGlyph(0x0111) &&
                        fontRendersGlyph(0x1ED9);
    if (!fontOk) textFont = &lv_font_montserrat_18;
    Serial.println(fontOk ? "Vietnamese font render check passed (A, d-stroke, o-circumflex-dot)" :
                   "Vietnamese font failed; using built-in fallback");
    const bool homeFontsOk = fontRendersGlyph('8', &hud_font_clock_80) &&
                             fontRendersGlyph(0x1EE9, &hud_font_vietnamese_24);
    homeFontsReady = homeFontsOk;
    lv_point_t clockSize, dateSize;
    lv_text_get_size(&clockSize, "88:88", &hud_font_clock_80, 0, 0, 1000, LV_TEXT_FLAG_NONE);
    lv_text_get_size(&dateSize, "Chủ nhật, 31/10/2026", &hud_font_vietnamese_24, 0, 0, 1000, LV_TEXT_FLAG_NONE);
    Serial.printf("Home fonts: render=%s; clock=%dx%d; date=%dx%d (panel 300x200)\n",
                  homeFontsOk ? "OK" : "FAILED", int(clockSize.x), int(clockSize.y), int(dateSize.x), int(dateSize.y));
    constexpr size_t motionPixels=MAP_W*(MAP_H+2*hudnav::MAX_MOTION_MARGIN);
    static_assert(motionPixels >= (MAP_W+2*hudnav::LEGACY_MOTION_MARGIN)*(MAP_H+2*hudnav::LEGACY_MOTION_MARGIN),
                  "Map buffer must fit legacy frames");
    for(auto& buffer:mapPixels) buffer=static_cast<uint16_t*>(heap_caps_malloc(motionPixels*2,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
    if(mapPixels[0] && mapPixels[1])
        xTaskCreatePinnedToCore(mapDecodeWorker,"map-jpeg",8192,nullptr,1,&mapDecodeTask,0);
    else Serial.println("Map decode buffers unavailable");
    root = box(nullptr, 0, 0, 320, 240, BG);
    lv_obj_set_gesture_bubble(root, false);
    lv_obj_set_style_radius(root, 0, 0);
    lv_obj_add_event_cb(root, onGesture, LV_EVENT_GESTURE, nullptr);
    // Header: clock centred, battery + link dot right (no page dots).
    for (int i = 0; i < PAGE_COUNT; ++i) {
        pageDots[i] = box(root, 160 + i * 10, 15, 4, 4, MUTED);
        lv_obj_set_style_radius(pageDots[i], LV_RADIUS_CIRCLE, 0);
    }
    smallClock=label(root,120,5,80,"--:--",WHITE,&hud_font_num_20);
    lv_obj_set_style_text_align(smallClock,LV_TEXT_ALIGN_CENTER,0);
    batteryLabel=label(root,232,8,70,"",MUTED,&hud_font_num_14);
    lv_obj_set_style_text_align(batteryLabel,LV_TEXT_ALIGN_RIGHT,0);
    statusDot = box(root, 306, 12, 7, 7, MUTED);
    lv_obj_set_style_radius(statusDot, LV_RADIUS_CIRCLE, 0);

    for (int i = 0; i < PAGE_COUNT; ++i) pages[i] = box(root, 10, 32, 300, 200, BG);
    clockLabel = label(pages[0], 0, 12, 300, "--:--", WHITE, &hud_font_clock_80);
    lv_obj_set_style_text_align(clockLabel, LV_TEXT_ALIGN_CENTER, 0);
    dateLabel = label(pages[0], 0, 94, 300, "Chưa đồng bộ giờ", CYAN, &hud_font_vietnamese_24);
    lv_obj_set_style_text_align(dateLabel, LV_TEXT_ALIGN_CENTER, 0);
    extraLabel = label(pages[0], 0, 104, 300, "--", CYAN, &hud_font_num_38);
    lv_obj_set_style_text_align(extraLabel, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_hidden(extraLabel, true);
    lunarLabel=label(pages[0],0,173,300,"Âm lịch: --/--",MUTED);
    lv_obj_set_height(lunarLabel,36); lv_obj_set_style_radius(lunarLabel,18,0); lv_obj_set_style_pad_top(lunarLabel,5,0);
    lv_label_set_long_mode(lunarLabel,LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_align(lunarLabel,LV_TEXT_ALIGN_CENTER,0);
    buildDials();

    // Faces 6 and 7 use the same validated GPS stream as the Maps overlay.
    // They are separate containers so switching faces never leaves an old
    // speed value or needle visible underneath the selected design.
    speedDigital = box(pages[0], 0, 0, 300, 200, PANEL);
    label(speedDigital, 0, 8, 300, "TỐC ĐỘ GPS", CYAN, &hud_font_vietnamese_14);
    speedDigitalValue = label(speedDigital, 0, 28, 214, "---", WHITE, &hud_font_clock_80);
    lv_obj_set_style_text_align(speedDigitalValue, LV_TEXT_ALIGN_RIGHT, 0);
    label(speedDigital, 220, 82, 72, "km/h", CYAN, &lv_font_montserrat_18);
    speedDigitalStatus = label(speedDigital, 0, 121, 300, "GPS chưa có dữ liệu", MUTED, &hud_font_vietnamese_14);
    lv_obj_set_style_text_align(speedDigitalStatus, LV_TEXT_ALIGN_CENTER, 0);
    speedDigitalClock = label(speedDigital, 0, 148, 300, "--:--", CYAN, &lv_font_montserrat_34);
    lv_obj_set_style_text_align(speedDigitalClock, LV_TEXT_ALIGN_CENTER, 0);
    speedDigitalDate = label(speedDigital, 0, 181, 300, "Chưa đồng bộ giờ", MUTED, &hud_font_vietnamese_14);
    lv_obj_set_style_text_align(speedDigitalDate, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_hidden(speedDigital, true);

    speedDial = box(pages[0], 50, 0, 200, 200, BG);
    lv_obj_set_style_radius(speedDial, LV_RADIUS_CIRCLE, 0);
    constexpr float pi = 3.14159265f;
    for (int i = 0; i <= 16; ++i) {
        const float angle = (135.0f + 270.0f * i / 16) * pi / 180.0f;
        const int length = (i % 4 == 0) ? 10 : 6;
        const int x = 100 + int(82 * cosf(angle));
        const int y = 100 + int(82 * sinf(angle));
        auto tick = box(speedDial, x - 2, y - 2, length, 3, i % 4 == 0 ? WHITE : MUTED);
        lv_obj_set_style_transform_rotation(tick, int((1350 + 2700 * i / 16) % 3600), 0);
    }
    const int values[] = {0, 40, 80, 120, 160};
    for (int i = 0; i < 5; ++i) {
        const float angle = (135.0f + 270.0f * i / 4) * pi / 180.0f;
        auto value = label(speedDial, 100 + int(62 * cosf(angle)) - 17, 96 + int(62 * sinf(angle)) - 8,
                           34, "", MUTED, &lv_font_montserrat_12);
        lv_label_set_text_fmt(value, "%d", values[i]);
        lv_obj_set_style_text_align(value, LV_TEXT_ALIGN_CENTER, 0);
    }
    speedDialNeedle = lv_line_create(speedDial);
    lv_obj_set_style_line_width(speedDialNeedle, 4, 0);
    lv_obj_set_style_line_rounded(speedDialNeedle, true, 0);
    speedDialValue = label(speedDial, 0, 74, 200, "---", WHITE, &lv_font_montserrat_34);
    lv_obj_set_style_text_align(speedDialValue, LV_TEXT_ALIGN_CENTER, 0);
    label(speedDial, 0, 107, 200, "km/h", MUTED, &lv_font_montserrat_12);
    speedDialClock = label(speedDial, 0, 132, 200, "--:--", CYAN, &lv_font_montserrat_18);
    lv_obj_set_style_text_align(speedDialClock, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_hidden(speedDial, true);

    rideFace = box(pages[0], 0, 0, 300, 200, BG);
    rideSpeed = label(rideFace, 2, 0, 176, "--", WHITE, &hud_font_clock_80);
    rideUnit = label(rideFace, 6, 74, 42, "km/h", MUTED, &hud_font_vietnamese_14);
    rideClock = label(rideFace, 196, 0, 104, "--:--", WHITE, &hud_font_num_38);
    lv_obj_set_hidden(rideClock, true);          // the top bar already shows the time
    rideDate = label(rideFace, 160, 14, 136, "", MUTED, textFont);
    lv_obj_set_style_text_align(rideDate, LV_TEXT_ALIGN_RIGHT, 0);
    rideWeather = label(rideFace, 110, 58, 186, "", MUTED, &hud_font_vietnamese_14);
    lv_obj_set_style_text_align(rideWeather, LV_TEXT_ALIGN_RIGHT, 0);
    rideLeftTitle = label(rideFace, 120, 78, 176, "Còn lại", MUTED, &hud_font_vietnamese_14);
    lv_obj_set_style_text_align(rideLeftTitle, LV_TEXT_ALIGN_RIGHT, 0);
    rideLeft = label(rideFace, 160, 96, 136, "--", WHITE, &hud_font_vietnamese_24);
    lv_obj_set_style_text_align(rideLeft, LV_TEXT_ALIGN_RIGHT, 0);
    rideSpeedBar = lv_bar_create(rideFace);         // fills towards 100 km/h
    lv_obj_set_pos(rideSpeedBar, 50, 80); lv_obj_set_size(rideSpeedBar, 104, 10); lv_bar_set_range(rideSpeedBar, 0, 100);
    for (auto part : {LV_PART_MAIN, LV_PART_INDICATOR}) {
        lv_obj_set_style_radius(rideSpeedBar, 5, part); lv_obj_set_style_bg_opa(rideSpeedBar, LV_OPA_COVER, part);
        lv_obj_set_style_bg_color(rideSpeedBar, lv_color_hex(part == LV_PART_MAIN ? BUTTON : 0x30D159), part);
    }
    rideCard = box(rideFace, 0, 130, 300, 70, PANEL);
    lv_obj_set_style_radius(rideCard, 24, 0);
    // Tap the turn card to open the map page (also from "Chưa có chuyến đi" to search).
    lv_obj_add_flag(rideCard, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(rideCard, lv_color_hex(OVERLAY), LV_STATE_PRESSED);
    lv_obj_add_event_cb(rideCard, [](lv_event_t*) { if (!hudLocked()) requestPage(2); }, LV_EVENT_CLICKED, nullptr);
    rideArrow = box(rideCard, 8, 12, 46, 46, 0x45D483);
    lv_obj_set_style_radius(rideArrow, LV_RADIUS_CIRCLE, 0);
    rideArrowIcon = label(rideArrow, 0, 0, 46, LV_SYMBOL_GPS, 0x04170C, &lv_font_montserrat_22);
    lv_obj_set_style_text_align(rideArrowIcon, LV_TEXT_ALIGN_CENTER, 0); lv_obj_center(rideArrowIcon);
    rideTurnIcon = makeTurnIcon(rideArrow, rideArrowIcon, 0x04170C);
    setTurnIcon(rideTurnIcon, -1);
    rideTurn = label(rideCard, 64, 1, 228, "", WHITE, &hud_font_vietnamese_24);
    lv_label_set_long_mode(rideTurn, LV_LABEL_LONG_MODE_DOTS); lv_obj_set_height(rideTurn, 40);
    rideStreet = label(rideCard, 64, 42, 228, "", WHITE, &hud_font_vietnamese_14);
    lv_label_set_long_mode(rideStreet, LV_LABEL_LONG_MODE_DOTS); lv_obj_set_height(rideStreet, 24);
    rideThen = label(rideCard,64,49,228,"",CYAN,&hud_font_vietnamese_14);
    lv_label_set_long_mode(rideThen,LV_LABEL_LONG_MODE_DOTS); lv_obj_set_height(rideThen,20);
    lv_obj_set_hidden(rideThen,true);
    rideLimitSign = box(rideFace, 242, 0, 54, 54, 0xFFFFFF);
    lv_obj_set_style_radius(rideLimitSign, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(rideLimitSign, 4, 0);
    lv_obj_set_style_border_color(rideLimitSign, lv_color_hex(0xE53935), 0);
    rideLimitLabel = label(rideLimitSign, 0, 0, 46, "60", 0x111111, &hud_font_vietnamese_24);
    lv_obj_set_style_text_align(rideLimitLabel, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(rideLimitLabel);
    lv_obj_set_hidden(rideLimitSign, true);
    rideCameraLabel = label(rideFace, 4, 97, 150, "", 0xFFFFFF, textFont);
    lv_obj_set_style_bg_color(rideCameraLabel, lv_color_hex(0xB91C1C), 0);
    lv_obj_set_style_bg_opa(rideCameraLabel, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(rideCameraLabel, 8, 0);
    lv_obj_set_style_pad_hor(rideCameraLabel, 6, 0);
    lv_obj_set_style_pad_ver(rideCameraLabel, 2, 0);
    lv_obj_set_style_text_align(rideCameraLabel, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_hidden(rideCameraLabel, true);
    lv_obj_set_hidden(rideFace, true);

    inboxCount=label(pages[1],6,2,180,"0 thông báo",WHITE);
    refreshButton=iconButton(pages[1],188,0,52,LV_SYMBOL_REFRESH,onRefresh);
    refreshCaption=lv_obj_get_child(refreshButton,0);
    inboxDeleteAll=iconButton(pages[1],248,0,52,LV_SYMBOL_TRASH,askDelete,reinterpret_cast<void*>(1));
    inboxList=box(pages[1],0,36,300,164,BG);
    lv_obj_set_style_radius(inboxList,0,0);
    lv_obj_set_event_bubble(inboxList,false); // a scroll state on the parents redraws the whole screen
    lv_obj_set_scrollable(inboxList,true); lv_obj_set_scroll_dir(inboxList,LV_DIR_VER);
    // Rows: app badge, sender/title, "App · preview", time. inbox_scroll.cpp draws the same rows.
    for (int i=0;i<10;++i) {
        auto row=box(inboxList,INBOX_ROW_X,i*INBOX_ROW_STEP,INBOX_ROW_W,INBOX_ROW_H,PANEL); inboxRows[i]=row;
        lv_obj_set_style_radius(row,18,0);
        lv_obj_set_clickable(row,true);
        lv_obj_add_event_cb(row,openNotice,LV_EVENT_CLICKED,reinterpret_cast<void*>(uintptr_t(i)));
        rowBadges[i]=box(row,8,7,34,34,CYAN); lv_obj_set_style_radius(rowBadges[i],LV_RADIUS_CIRCLE,0);
        lv_obj_remove_flag(rowBadges[i],LV_OBJ_FLAG_CLICKABLE);
        rowBadgeText[i]=label(rowBadges[i],0,0,34,"",0xFFFFFF,textFont);
        lv_obj_set_style_text_align(rowBadgeText[i],LV_TEXT_ALIGN_CENTER,0); lv_obj_align(rowBadgeText[i],LV_ALIGN_CENTER,0,0);
        rowTitles[i]=label(row,51,1,190,"",WHITE,textFont);
        lv_label_set_long_mode(rowTitles[i],LV_LABEL_LONG_MODE_DOTS); lv_obj_set_height(rowTitles[i],25);
        rowTimes[i]=label(row,240,6,44,"",MUTED,&hud_font_num_14);
        lv_obj_set_style_text_align(rowTimes[i],LV_TEXT_ALIGN_RIGHT,0);
        rowContents[i]=label(row,51,25,234,"",MUTED,&hud_font_vietnamese_14);
        lv_label_set_long_mode(rowContents[i],LV_LABEL_LONG_MODE_DOTS); lv_obj_set_height(rowContents[i],20);
        lv_obj_set_hidden(row,true);
    }
    buildInboxScroll();
    inboxDetail=box(pages[1],0,0,300,200,BG);
    lv_obj_set_style_radius(inboxDetail,0,0);
    lv_obj_set_height(iconButton(inboxDetail,0,0,52,LV_SYMBOL_LEFT,backToList),40);
    inboxTitle=label(inboxDetail,58,-2,184,"",WHITE);
    lv_label_set_long_mode(inboxTitle,LV_LABEL_LONG_MODE_DOTS); lv_obj_set_height(inboxTitle,25);
    inboxTime=label(inboxDetail,58,21,184,"",MUTED,&hud_font_vietnamese_14);   // "Zalo · 22/12 17:15"
    lv_label_set_long_mode(inboxTime,LV_LABEL_LONG_MODE_DOTS); lv_obj_set_height(inboxTime,20);
    detailDelete=iconButton(inboxDetail,248,0,52,LV_SYMBOL_TRASH,askDelete); lv_obj_set_height(detailDelete,40);
    lv_obj_t* unused=nullptr;
    lv_obj_set_style_text_align(inboxTitle,LV_TEXT_ALIGN_CENTER,0); lv_obj_set_style_text_align(inboxTime,LV_TEXT_ALIGN_CENTER,0);
    messageArea(inboxDetail,45,155,unused,inboxBody); lv_obj_delete(unused);
    lv_obj_set_style_text_color(inboxBody,lv_color_hex(WHITE),0);
    lv_obj_set_hidden(inboxDetail,true);
    deleteDialog=box(pages[1],0,0,300,200,BG);
    lv_obj_set_style_radius(deleteDialog,0,0);      // covers the page, so nothing behind it can be hit
    deletePrompt=label(deleteDialog,10,26,280,"",WHITE);
    lv_obj_set_style_text_align(deletePrompt,LV_TEXT_ALIGN_CENTER,0);
    auto keep=pillButton(deleteDialog,4,136,140,56,nullptr,"Hủy",BUTTON);
    lv_obj_add_event_cb(keep,cancelDelete,LV_EVENT_CLICKED,nullptr);
    auto remove=pillButton(deleteDialog,156,136,140,56,nullptr,"Xóa",0xD70015);
    lv_obj_set_style_text_color(lv_obj_get_child(remove,0),lv_color_hex(0xFFFFFF),0);
    lv_obj_add_event_cb(remove,confirmDelete,LV_EVENT_CLICKED,nullptr);
    touchExact(remove);
    touchModal(deleteDialog);
    lv_obj_set_hidden(deleteDialog,true);

    mapSource = label(pages[2], 10, 3, 280, "Maps", CYAN, &hud_font_vietnamese_14);
    messageArea(pages[2], 26, 174, mapTitle, mapBody);
    lv_obj_set_style_text_font(mapTitle, &hud_font_vietnamese_24, 0);
    lv_obj_set_style_text_font(mapBody, &hud_font_vietnamese_24, 0);
    lv_obj_set_style_text_color(mapBody, lv_color_hex(WHITE), 0);
    clearMaps();
    mapImage = lv_image_create(pages[2]);
    lv_obj_set_pos(mapImage, 0, 0);
    lv_obj_set_size(mapImage, MAP_W, MAP_H);
    lv_obj_set_clickable(mapImage, false);
    lv_obj_set_hidden(mapImage, true);
    mapVehicleDot=box(pages[2],153,113,14,14,0xFFFFFF);
    lv_obj_set_style_radius(mapVehicleDot,LV_RADIUS_CIRCLE,0);
    lv_obj_set_style_border_width(mapVehicleDot,2,0);
    lv_obj_set_style_border_color(mapVehicleDot,lv_color_hex(0x142132),0);
    lv_obj_set_clickable(mapVehicleDot,false);
    mapVehicleArrow=label(pages[2],148,108,24,LV_SYMBOL_UP,MAP_ARROW_ON_DARK,&lv_font_montserrat_22);
    lv_obj_set_style_text_align(mapVehicleArrow,LV_TEXT_ALIGN_CENTER,0);
    lv_obj_set_hidden(mapVehicleDot,true);
    lv_obj_set_hidden(mapVehicleArrow,true);
    // Keep the hit target fixed even when the image moves during a drag.
    mapTouchSurface = box(pages[2],0,0,MAP_W,MAP_H,BG);
    lv_obj_set_style_bg_opa(mapTouchSurface,LV_OPA_TRANSP,0);
    lv_obj_set_clickable(mapTouchSurface,true);
    lv_obj_set_press_lock(mapTouchSurface,true);
    lv_obj_add_event_cb(mapTouchSurface,onMapTouch,LV_EVENT_ALL,nullptr);
    lv_obj_set_hidden(mapTouchSurface,true);
    googleOverlay = box(pages[2], 4, 4, 292, 60, 0x080E18);
    lv_obj_set_style_bg_opa(googleOverlay, LV_OPA_90, 0);
    googleHeading = label(googleOverlay, 6, 2, 280, "Google Maps", WHITE, &hud_font_vietnamese_24);
    lv_label_set_long_mode(googleHeading, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(googleHeading, 31);
    googleText = label(googleOverlay, 6, 32, 280, "", WHITE);
    lv_label_set_long_mode(googleText, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(googleText, 26);
    lv_obj_set_hidden(googleOverlay, true);
    // Hidden legacy speed pill (kept so older update paths stay valid).
    speedBox=box(pages[2],152,164,104,30,OVERLAY);
    speedLabel=label(speedBox,4,5,96,"--- km/h",WHITE,&lv_font_montserrat_18);
    lv_obj_set_hidden(speedBox,true);
    buildNavOverlay();
    buildAncsNavPanel();
    // Control dock (tap the map to show it, hides after 5 s): hand-control toggle,
    // search, back to the bike. Zoom/pan/rotate are done with the fingers.
    mapControls=box(pages[2],6,160,308,76,0x000000);
    lv_obj_set_style_radius(mapControls,28,0);
    auto smallPill=[](lv_obj_t* parent,int x,const char* icon,const char* text) {
        auto b=pillButton(parent,x,4,96,48,icon,text,BUTTON);
        lv_obj_set_style_radius(b,24,0);
        lv_obj_set_style_text_font(lv_obj_get_child(b,lv_obj_get_child_count(b)-1),&hud_font_vietnamese_14,0);
        return b;
    };
    mapPanButton=smallPill(mapControls,6,nullptr,"Điều khiển");
    lv_obj_set_style_bg_color(mapPanButton,lv_color_hex(0x1F6F8B),LV_STATE_CHECKED);
    lv_obj_set_style_border_width(mapPanButton,2,LV_STATE_CHECKED);
    lv_obj_set_style_border_color(mapPanButton,lv_color_hex(CYAN),LV_STATE_CHECKED);
    lv_obj_add_event_cb(mapPanButton,onMapControl,LV_EVENT_CLICKED,reinterpret_cast<void*>(5));
    auto dockSearch=smallPill(mapControls,106,nullptr,"Tìm đường");
    lv_obj_add_event_cb(dockSearch,openMapSearch,LV_EVENT_CLICKED,nullptr);
    auto dockHome=smallPill(mapControls,206,LV_SYMBOL_GPS,"Về xe");
    lv_obj_add_event_cb(dockHome,onMapControl,LV_EVENT_CLICKED,reinterpret_cast<void*>(3));
    // Hand-control mode: one small chip to leave it (dock hidden so fingers reach the map).
    mapDoneButton=pillButton(pages[2],6,188,88,46,LV_SYMBOL_CLOSE,"Xong",0x000000);
    for(int i=0;i<2;++i) lv_obj_set_style_text_color(lv_obj_get_child(mapDoneButton,i),lv_color_hex(0xFFFFFF),0);
    lv_obj_set_style_text_font(lv_obj_get_child(mapDoneButton,1),&hud_font_vietnamese_14,0);
    lv_obj_set_style_text_font(lv_obj_get_child(mapDoneButton,0),&lv_font_montserrat_14,0);
    lv_obj_add_event_cb(mapDoneButton,onMapControl,LV_EVENT_CLICKED,reinterpret_cast<void*>(5));
    lv_obj_set_hidden(mapDoneButton,true);
    mapZoomOut=iconButton(pages[2],100,188,56,LV_SYMBOL_MINUS,onMapControl,reinterpret_cast<void*>(2));
    mapZoomIn=iconButton(pages[2],162,188,56,LV_SYMBOL_PLUS,onMapControl,reinterpret_cast<void*>(1));
    lv_obj_set_height(mapZoomOut,46); lv_obj_set_height(mapZoomIn,46);
    lv_obj_set_hidden(mapZoomIn,true);
    lv_obj_set_hidden(mapZoomOut,true);
    mapStaleLabel=label(pages[2],6,76,184,"Đang cập nhật bản đồ...",0xFFFFFF,&hud_font_vietnamese_14);
    lv_obj_set_style_bg_color(mapStaleLabel,lv_color_hex(0x000000),0);
    lv_obj_set_style_bg_opa(mapStaleLabel,LV_OPA_90,0);
    lv_obj_set_hidden(mapStaleLabel,true);
    auto hint=label(mapControls,0,54,308,"Giữ màn hình 3 giây để kết thúc chuyến",0x98A2AD,&hud_font_vietnamese_14);
    lv_obj_set_style_text_align(hint,LV_TEXT_ALIGN_CENTER,0);
    lv_obj_set_hidden(mapControls,true);
    mapSearchButton=HudDestinationUi::searchButton(pages[2],262,3,BUTTON,CYAN,openMapSearch);
    mapMenuButton=iconButton(pages[2],262,160,34,LV_SYMBOL_LIST,onMapMenu);
    lv_obj_set_hidden(mapMenuButton,true);
    mapPortraitHint=label(pages[2],8,156,204,"Thu phóng: + / -\nKéo: bật nút bốn mũi tên.",MUTED,&hud_font_vietnamese_14);
    lv_obj_set_hidden(mapPortraitHint,true);
    mapHomeUi.create(pages[2],pageWidth,pageHeight,BG,PANEL,CYAN,WHITE,MUTED,BG,
        textFont,&hud_font_vietnamese_14,onMapHomeMic,onMapHistoryChoose,onMapQuickPoi);
    mapSearchUi.create(pages[2],pageWidth,pageHeight,BG,PANEL,CYAN,WHITE,MUTED,BG,
        textFont,&hud_font_vietnamese_14,onMapSearchMic,onMapSearchChoose,onMapSearchStart,closeMapSearch);
    mapSearchPanel=mapSearchUi.panel; mapSearchStatus=mapSearchUi.status;
    mapSearchMic=mapSearchUi.mic; mapSearchStart=mapSearchUi.start; mapSearchCancel=mapSearchUi.cancel;
    lv_obj_set_hidden(mapSearchPanel,true);
    mapStopDialog=HudDestinationUi::stopConfirmation(pages[2],pageWidth,OVERLAY,BUTTON,WHITE,
        textFont,cancelMapStop,confirmMapStop);
    touchModal(mapStopDialog); touchExact(lv_obj_get_child(mapStopDialog,2)); touchModal(mapSearchPanel);
    mapStopMessage=lv_obj_get_child(mapStopDialog,0); lv_obj_set_hidden(mapStopDialog,true);

    // Music: source + state on top, big title, volume row, three large transport buttons.
    musicTitle = label(pages[3], 0, 0, 300, "Mở nhạc trên iPhone", WHITE, &hud_font_vietnamese_24);
    musicArtist = label(pages[3], 0, 32, 300, "", CYAN);
    musicPlayer = label(pages[3], 0, 56, 144, "Nhạc iPhone", MUTED, &hud_font_vietnamese_14);
    musicStatus = label(pages[3], 156, 56, 144, "", MUTED, &hud_font_vietnamese_14);
    for (auto text : {musicTitle, musicArtist}) {
        lv_label_set_long_mode(text, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
        lv_obj_set_style_text_align(text, LV_TEXT_ALIGN_CENTER, 0);
    }
    for (auto text : {musicPlayer, musicStatus}) { lv_label_set_long_mode(text, LV_LABEL_LONG_MODE_DOTS); lv_obj_set_height(text, 20); }
    lv_obj_set_style_text_align(musicPlayer, LV_TEXT_ALIGN_RIGHT, 0);
    // Volume: one wide pill that fills up, with - and + at its ends.
    musicVolumeBar = lv_bar_create(pages[3]);
    lv_obj_set_pos(musicVolumeBar, 0, 160); lv_obj_set_size(musicVolumeBar, 300, 40);
    lv_bar_set_range(musicVolumeBar, 0, 100);
    for (auto part : {LV_PART_MAIN, LV_PART_INDICATOR}) {
        lv_obj_set_style_bg_opa(musicVolumeBar, LV_OPA_COVER, part);
        lv_obj_set_style_radius(musicVolumeBar, 20, part);
    }
    musicVolume = label(pages[3], 100, 168, 100, "--%", WHITE);
    lv_obj_set_style_text_align(musicVolume, LV_TEXT_ALIGN_CENTER, 0);
    const char* controls[] = {LV_SYMBOL_MINUS, LV_SYMBOL_PREV, LV_SYMBOL_PLAY, LV_SYMBOL_NEXT, LV_SYMBOL_PLUS};
    const int bx[] = {0, 24, 112, 212, 212}, by[] = {160, 84, 79, 84, 160};
    const int bw[] = {88, 64, 76, 64, 88}, bh[] = {40, 64, 76, 64, 40};
    for (int i = 0; i < MUSIC_BUTTON_COUNT; ++i) {
        musicButtons[i] = lv_button_create(pages[3]);
        lv_obj_set_pos(musicButtons[i], bx[i], by[i]);
        lv_obj_set_size(musicButtons[i], bw[i], bh[i]);
        lv_obj_set_style_radius(musicButtons[i], bh[i] / 2, 0);
        flatButton(musicButtons[i]);
        lv_obj_set_style_bg_color(musicButtons[i], lv_color_hex(i == 2 ? CYAN : PANEL), 0);
        if (i == 0 || i == 4) lv_obj_set_style_bg_opa(musicButtons[i], LV_OPA_TRANSP, 0);
        lv_obj_set_style_pad_all(musicButtons[i], 0, 0);
        auto icon = label(musicButtons[i], 0, 0, 40, controls[i], i == 2 ? BG : WHITE,
                          i == 0 || i == 4 ? &lv_font_montserrat_18 : &lv_font_montserrat_24);
        lv_obj_set_style_text_align(icon, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_center(icon);
        if (i == 2) musicPlayIcon = icon;
        lv_obj_add_event_cb(musicButtons[i], onMusicCommand, LV_EVENT_CLICKED,
                            reinterpret_cast<void*>(intptr_t(i)));
    }
    resetMusic();

    aiStatus=label(pages[4],6,4,284,"Kết nối HUD Connect để hỏi AI",CYAN,&hud_font_vietnamese_14);
    lv_label_set_long_mode(aiStatus,LV_LABEL_LONG_MODE_DOTS); lv_obj_set_height(aiStatus,22);
    lv_obj_set_width(aiStatus,232);
    aiCloseButton=iconButton(pages[4],244,0,56,LV_SYMBOL_DOWN,closeAi);
    lv_obj_set_height(aiCloseButton,28); lv_obj_set_hidden(aiCloseButton,true);   // the back arrow does this
    aiTurns=static_cast<AiTurn*>(heap_caps_calloc(AI_TURNS,sizeof(AiTurn),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
    aiChatList=box(pages[4],2,32,296,168,BG);
    lv_obj_set_style_radius(aiChatList,0,0);
    lv_obj_set_event_bubble(aiChatList,false); // a scroll state on the parents redraws the whole screen
    lv_obj_set_scrollable(aiChatList,true); lv_obj_set_scroll_dir(aiChatList,LV_DIR_VER);
    lv_obj_set_flex_flow(aiChatList,LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_row(aiChatList,6,0);
    aiEmpty=label(aiChatList,4,0,284,"Bạn muốn hỏi gì?\n\nGiữ trên màn hình để nói.\nThả để gửi, kéo xuống để hủy.",MUTED);
    for(int i=0;i<AI_TURNS*2;++i) {
        const bool assistant=i%2;
        aiRows[i]=box(aiChatList,0,0,292,70,BG);
        aiBubbles[i]=box(aiRows[i],assistant ? 0 : 24,0,assistant ? 292 : 268,70,assistant ? PANEL : CYAN);
        lv_obj_set_style_radius(aiBubbles[i],18,0);
        aiBodies[i]=label(aiBubbles[i],assistant ? 9 : 12,5,assistant ? AI_ANSWER_W : 246,"",assistant ? WHITE : BG);
        lv_obj_set_style_text_line_space(aiBodies[i],-2,0);
        lv_obj_set_hidden(aiRows[i],true);
    }
    aiListening=box(pages[4],0,30,300,170,BG);
    aiPulse=box(aiListening,90,8,120,120,CYAN);
    lv_obj_set_style_radius(aiPulse,LV_RADIUS_CIRCLE,0); lv_obj_set_style_bg_opa(aiPulse,LV_OPA_20,0);
    lv_obj_set_style_border_width(aiPulse,2,0); lv_obj_set_style_border_color(aiPulse,lv_color_hex(CYAN),0);
    aiListenCircle=box(aiListening,106,24,88,88,CYAN);
    lv_obj_set_style_radius(aiListenCircle,LV_RADIUS_CIRCLE,0);
    aiListenText=label(aiListenCircle,0,18,88,"Chuẩn\nbị...",BG);
    lv_obj_set_style_text_align(aiListenText,LV_TEXT_ALIGN_CENTER,0);
    aiListeningHint=label(aiListening,4,136,292,"Thả để gửi · kéo xuống để hủy",WHITE);
    lv_obj_set_style_text_align(aiListeningHint,LV_TEXT_ALIGN_CENTER,0);
    lv_obj_set_hidden(aiListening,true);

    // Large centered notification card: badge, sender/app header, close button and
    // scrollable wrapped message body so incoming text is readable at a glance.
    noticePopup = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(noticePopup);
    lv_obj_set_pos(noticePopup, 4, 4);
    lv_obj_set_size(noticePopup, 312, 232);
    lv_obj_set_style_bg_color(noticePopup, lv_color_hex(0x202022), 0);
    lv_obj_set_style_bg_opa(noticePopup, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(noticePopup, 26, 0);
    lv_obj_set_style_pad_all(noticePopup, 2, 0);
    lv_obj_set_scrollable(noticePopup, false);
    lv_obj_add_flag(noticePopup, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_event_bubble(noticePopup, false);
    lv_obj_set_gesture_bubble(noticePopup, false);
    lv_obj_add_event_cb(noticePopup, onPopupPressed, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(noticePopup, onPopup, LV_EVENT_CLICKED, nullptr);

    popupBadge = lv_obj_create(noticePopup);
    lv_obj_remove_style_all(popupBadge);
    lv_obj_set_pos(popupBadge, 8, 6);
    lv_obj_set_size(popupBadge, 34, 34);
    lv_obj_set_style_radius(popupBadge, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(popupBadge, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(popupBadge, lv_color_hex(0x3FA2F5), 0);
    lv_obj_remove_flag(popupBadge, LV_OBJ_FLAG_CLICKABLE);
    popupApp = lv_label_create(popupBadge);
    lv_obj_set_style_text_font(popupApp, &hud_font_vietnamese, 0);
    lv_obj_set_style_text_color(popupApp, lv_color_hex(0xFFFFFF), 0);
    lv_label_set_text(popupApp, "");
    lv_obj_center(popupApp);

    popupSender = label(noticePopup, 50, 1, 206, "", 0xFFFFFF, &hud_font_vietnamese);
    lv_label_set_long_mode(popupSender, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(popupSender, 24);
    popupAppName = label(noticePopup, 50, 23, 206, "", 0x9CA3AF, &hud_font_vietnamese_14);
    lv_label_set_long_mode(popupAppName, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(popupAppName, 20);

    popupCloseButton = box(noticePopup, 262, 2, 42, 42, 0x3A3A3E);
    lv_obj_set_style_radius(popupCloseButton, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_event_bubble(popupCloseButton, false);
    lv_obj_set_gesture_bubble(popupCloseButton, false);
    lv_obj_add_event_cb(popupCloseButton, onPopupClose, LV_EVENT_CLICKED, nullptr);
    auto closeIcon = label(popupCloseButton, 0, 0, 32, LV_SYMBOL_CLOSE, 0xE5E7EB, &lv_font_montserrat_14);
    lv_obj_set_style_text_align(closeIcon, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(closeIcon);

    popupBody = lv_obj_create(noticePopup);
    lv_obj_remove_style_all(popupBody);
    lv_obj_set_pos(popupBody, 8, 46);
    lv_obj_set_size(popupBody, 292, 178);
    lv_obj_set_style_bg_opa(popupBody, LV_OPA_TRANSP, 0);
    lv_obj_set_scroll_dir(popupBody, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(popupBody, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_add_flag(popupBody, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_event_bubble(popupBody, true);
    lv_obj_set_gesture_bubble(popupBody, false);

    popupText = lv_label_create(popupBody);
    lv_obj_set_pos(popupText, 0, 0);
    lv_obj_set_width(popupText, 288);
    lv_obj_set_height(popupText, LV_SIZE_CONTENT);
    lv_obj_set_style_text_font(popupText, &hud_font_vietnamese, 0);
    lv_obj_set_style_text_color(popupText, lv_color_hex(0xFFFFFF), 0);
    lv_label_set_long_mode(popupText, LV_LABEL_LONG_MODE_WRAP);
    lv_label_set_text(popupText, "");
    hidePopup();
    callBanner = box(lv_layer_top(), 3, 3, 314, 58, 0x202022);
    lv_obj_set_style_radius(callBanner, 27, 0);
    lv_obj_add_flag(callBanner, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_event_bubble(callBanner, false);
    lv_obj_add_event_cb(callBanner, onCallBanner, LV_EVENT_CLICKED, nullptr);
    auto callIconBg = box(callBanner, 9, 9, 40, 40, 0x30D159);
    lv_obj_set_style_radius(callIconBg, LV_RADIUS_CIRCLE, 0);
    lv_obj_remove_flag(callIconBg, LV_OBJ_FLAG_CLICKABLE);
    auto callIcon = label(callIconBg, 0, 0, 40, LV_SYMBOL_CALL, 0x04170C, &lv_font_montserrat_18);
    lv_obj_set_style_text_align(callIcon, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(callIcon);
    callTitle = label(callBanner, 56, 2, 234, "Cuộc gọi đến", 0xFFFFFF, &hud_font_vietnamese);
    lv_label_set_long_mode(callTitle, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(callTitle, 24);
    callSub = label(callBanner, 56, 25, 234, "Cuộc gọi đến", 0x86EFAC, &hud_font_vietnamese_14);
    lv_label_set_long_mode(callSub, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(callSub, 20);
    lv_obj_set_hidden(callBanner, true);
    pairingPanel = box(lv_layer_top(), 10, 36, 300, 158, OVERLAY);
    lv_obj_set_style_radius(pairingPanel, 26, 0); lv_obj_set_style_pad_all(pairingPanel, 4, 0);
    label(pairingPanel, 12, 5, 270, "Nhập mã này trên iPhone", CYAN);
    pairingCode = label(pairingPanel, 0, 40, 292, "000000", WHITE, &hud_font_num_52);
    lv_obj_set_style_text_align(pairingCode, LV_TEXT_ALIGN_CENTER, 0);
    label(pairingPanel, 12, 91, 270, "Sau đó cho phép chia sẻ thông báo hệ thống.", MUTED);
    lv_obj_set_hidden(pairingPanel, true);
    buildApps();
    transitionSetBar(32, showTopBar);
    buildQuickSettings();
    buildPinPanel();
    buildInfoPanel();
    buildWallFace();
    buildLockSheet();
    refreshInbox();
    showPage(0);
    lv_screen_load(root);
    applySettings();
}

void companionUiLayout(int,int) {
    // A 180-degree flip keeps the existing 320x240 layout unchanged.
    aiGesture=hudvoice::AiGesture{}; pendingAiGesture=hudvoice::Gesture::None;
    aiHolding=false; if(aiListening) lv_obj_set_hidden(aiListening,true);
    if(root) lv_obj_invalidate(root);
}

void companionUiSetTime(const phone::ClockSample& sample, bool) {
    if (sample.utcSeconds < 1577836800LL || sample.utcSeconds > 4102444800LL ||
        sample.utcOffsetSeconds < -12 * 3600 || sample.utcOffsetSeconds > 16 * 3600) return;
    timeval value{};
    value.tv_sec = sample.utcSeconds;
    settimeofday(&value, nullptr);
    utcOffset = sample.utcOffsetSeconds;
    clockValid = true;
    renderedSecond = -1;
    refreshInbox();
}

void companionUiHandle(const PhoneEvent& event) {
    switch (event.type) {
    case PhoneEventType::Connected:
        lv_obj_set_hidden(deleteDialog,true);
        hiddenCount=0; detailOpen=false;
        hasGoogleGuide = false;
        hidePopup();
        resetMusic();
        feedbackUntil = 0;
        setRefreshBusy(false);
        count = selected = 0;
        refreshInbox();
        clearMaps(true);
        status(0x69E4AA);
        break;
    case PhoneEventType::PairingCode:
        hidePopup();
        lv_label_set_text_fmt(pairingCode, "%06u", unsigned(event.value));
        if (hudOwnerPinSet() && !(pairUnlockedUntil && int32_t(pairUnlockedUntil - millis()) > 0)) {
            // A new iPhone is asking to pair: the code stays hidden until the owner PIN is typed.
            pendingPasskey = event.value; pendingPasskeyValid = true;
            pinForUnlock = false; lv_obj_set_hidden(lockSheet, true);
            showPinPanel();
        } else lv_obj_set_hidden(pairingPanel, false);
        wakeRequested = true;
        break;
    case PhoneEventType::Secured:
        linkSecured=true; pinUnlocked=false;
        status(0x69E4AA);
        lv_obj_set_hidden(pairingPanel, true);
        lv_obj_set_hidden(pinPanel, true); pendingPasskeyValid = false;
        break;
    case PhoneEventType::NotificationsReady:
        hudSettingsRequestAppNames();
        status(0x69E4AA);
        break;
    case PhoneEventType::NotificationsUnavailable:
        feedback("Bật chia sẻ");
        break;
    case PhoneEventType::RefreshStarted:
        feedbackUntil = 0;
        setRefreshBusy(true);
        break;
    case PhoneEventType::InboxReset:
        lv_obj_set_hidden(deleteDialog,true);
        hiddenCount=0; detailOpen=false;
        hasGoogleGuide = false;
        hidePopup();
        memset(notices, 0, sizeof(notices));
        count = selected = 0;
        refreshInbox();
        clearMaps();
        break;
    case PhoneEventType::RefreshFinished:
        setRefreshBusy(false);
        feedback(event.value ? "Đã yêu cầu" : "Thử lại sau");
        break;
    case PhoneEventType::Clock:
        companionUiSetTime(event.clock, true);
        break;
    case PhoneEventType::Notice: {
        bool hidden=false;
        for(size_t i=0;i<hiddenCount;++i) if(hiddenUids[i]==event.notice.uid) hidden=true;
        const auto fingerprint=noticeFingerprint(event.notice);
        for(size_t i=0;i<hiddenFingerprintCount;++i) if(fingerprint && hiddenFingerprints[i]==fingerprint) hidden=true;
        if(hidden) break;
        if (!hudSettingsAllowNotification(event.notice.app)) break;
        if (phone::isGoogleMaps(event.notice.app)) {
            googleGuide = event.notice; hasGoogleGuide = true;
            googleGuideAt = event.notice.preExisting ? millis() - 120001 : millis();
        }
        // ANCS UIDs have session scope; modified notifications replace their old row.
        size_t existing = count;
        for (size_t i = 0; i < count; ++i) if (notices[i].uid == event.notice.uid) existing = i;
        InboxEntry entry{};
        if(existing<count) entry=notices[existing];
        else { entry.receivedMillis=millis(); entry.receivedUnix=clockValid ? time(nullptr) : 0; }
        static_cast<phone::Notice&>(entry)=event.notice;
        if (existing < count) {
            for (size_t i = existing; i > 0; --i) notices[i] = notices[i - 1];
            notices[0] = entry;
            selected = 0;
        } else {
            const size_t last = count;
            for (size_t i = last; i > 0; --i) notices[i] = notices[i - 1];
            notices[0] = entry;
            ++count;
            selected = 0;
        }
        refreshInbox();
        if (!event.notice.preExisting && phone::isIncomingCall(event.notice)) {
            showIncomingCallBanner(event.notice);
        } else {
            if(!event.notice.preExisting && !quietNotices) wakeRequested=true;
            showNoticePopup(event.notice);
        }
        if (isNavigationApp(event.notice.app) && !mapLive) {
            showNavigationNotice(event.notice);
        }
        break;
    }
    case PhoneEventType::Removed:
        if(deleteUid==event.value) lv_obj_set_hidden(deleteDialog,true);
        if (hasGoogleGuide && event.value == googleGuide.uid) hasGoogleGuide = false;
        if (popupUntil && popupUid == event.value) hidePopup();
        if (callBannerUid && event.value == callBannerUid) hideCallBanner();
        for (size_t i = 0; i < count; ++i) {
            if (notices[i].uid != event.value) continue;
            for (size_t j = i + 1; j < count; ++j) notices[j - 1] = notices[j];
            --count;
            break;
        }
        refreshInbox();
        if (hasNavigationNotice && event.value == lastNavigationUid) clearMaps();
        break;
    case PhoneEventType::NoticeActionFailed:
        for(size_t i=0;i<count;++i) if(notices[i].uid==event.value) notices[i].deleting=false;
        feedback("iPhone chưa xóa được"); refreshInbox();
        break;
    case PhoneEventType::AppName:
        hudSettingsSetAppName(event.notice.app,event.notice.title);
        refreshInbox();
        for(size_t i=0;i<count;++i) if(notices[i].uid==popupUid) setPopupBadge(notices[i].app,appName(notices[i].app));
        if(hasNavigationNotice && !strcmp(navigationNotice.app,event.notice.app)) lv_label_set_text(mapSource,appName(event.notice.app));
        break;
    case PhoneEventType::MusicReady:
        musicAvailable = true;
        lv_label_set_text(musicStatus, "Điều khiển nhạc iPhone");
        updateMusicControls();
        break;
    case PhoneEventType::MusicUnavailable:
        resetMusic();
        break;
    case PhoneEventType::MusicCommands:
        supportedMusicCommands = event.value;
        updateMusicControls();
        break;
    case PhoneEventType::MusicUpdate:
        switch (event.music.field) {
        case phone::MusicField::Title:
            setFontSafeText(musicTitle, event.music.text[0] ? event.music.text : "Chưa có bài nhạc", true);
            break;
        case phone::MusicField::Artist:
            setFontSafeText(musicArtist, event.music.text, true);
            break;
        case phone::MusicField::Playback:
            if (event.music.text[0] >= '0' && event.music.text[0] <= '3') {
                musicPlaying = event.music.text[0] != '0'; musicPlaybackKnown=true;
                musicFeedbackUntil = 0;
                lv_label_set_text(musicStatus, musicPlaying ? "Đang phát" : "Đã tạm dừng");
                updateMusicControls();
            }
            break;
        case phone::MusicField::Volume: {
            char* end;
            const float volume = strtof(event.music.text, &end);
            if (end != event.music.text && *end == '\0' && volume >= 0 && volume <= 1) {
                musicVolumePercent = int(volume * 100 + 0.5f);
                lv_label_set_text_fmt(musicVolume, "%d%%", musicVolumePercent);
                lv_bar_set_value(musicVolumeBar, musicVolumePercent, LV_ANIM_ON);
            }
            break;
        }
        case phone::MusicField::Player:
            lv_label_set_text(musicPlayer, event.music.text[0] ? event.music.text : "Nhạc iPhone");
            break;
        }
        break;
    case PhoneEventType::MusicCommandFailed:
        musicHint("iPhone chưa nhận lệnh");
        break;
    case PhoneEventType::Disconnected:
        linkSecured=false;
        lv_obj_set_hidden(deleteDialog,true);
        hiddenCount=0; detailOpen=false;
        hasGoogleGuide = false;
        hidePopup();
        resetMusic();
        // Apple explicitly invalidates notification data when the session ends.
        memset(notices, 0, sizeof(notices));
        feedbackUntil = 0;
        setRefreshBusy(false);
        count = selected = 0;
        refreshInbox();
        clearMaps(true);
        lv_obj_set_hidden(pairingPanel, true);
        lv_obj_set_hidden(pinPanel, true); pendingPasskeyValid = false;
        status(MUTED);
        break;
    }
}


void companionUiTick() {
    const uint32_t now = millis();
    updateBatteryLabel();
    pageSwipeTick();
    appsTick(now);
    applyPendingQuickSettings();
    static uint32_t qsRevision=0;
    if(qsPanel && !lv_obj_is_hidden(qsPanel) && qsRevision!=hudSettingsRevision()) { qsRevision=hudSettingsRevision(); refreshQuickSettings(); }
    applyPendingAiGesture();
    AiToolRequest tool{};
    if(aiVoicePollTool(tool)) executeAiTool(tool);
    aiVoiceToolTick();
    static AiVoiceView aiView{};
    aiVoiceRead(aiView);
    aiRecordingNow=aiView.recording;
    if(strncmp(heardQuestion,aiView.question,sizeof(heardQuestion)-1)!=0) {
        // Bounded copy that never splits a UTF-8 sequence.
        size_t n=strnlen(aiView.question,sizeof(heardQuestion)-1);
        while(n && n<strlen(aiView.question) && (uint8_t(aiView.question[n])&0xC0)==0x80) --n;
        memcpy(heardQuestion,aiView.question,n); heardQuestion[n]=0;
        if(mapSearchPanel && !lv_obj_is_hidden(mapSearchPanel)) mapSearchRevision=UINT32_MAX;
    }
    if(aiHolding) hidePopup();
    if(aiStatus && aiRevision!=aiView.revision) {
        aiRevision=aiView.revision;
        lv_label_set_text(aiStatus,aiTypingStatus ? "AI đang trả lời..." : aiView.status);
        refreshAiChat(aiView);
        lv_label_set_text(aiListenText,aiView.recording ? "Đang\nnghe" : "Chuẩn\nbị...");
        if(aiHolding && !aiView.busy) { aiHolding=false; lv_obj_set_hidden(aiListening,true); }
    }
    updateAiTyping(now,aiView);
    static uint32_t lastPulse=0;
    if(aiHolding && now-lastPulse>=50) {
        lastPulse=now;
        const float pulse=(sinf(now*0.007f)+1)*0.5f;
        const int size=104+int(24*pulse);
        lv_obj_set_size(aiPulse,size,size); lv_obj_set_pos(aiPulse,(pageWidth-size)/2,68-size/2);
        lv_obj_set_style_border_opa(aiPulse,80+int(175*pulse),0);
    }
    if (appliedRevision != hudSettingsRevision()) {
        applySettings(); refreshInbox();
        bool popupStillAllowed = false;
        for (size_t i = 0; i < count; ++i) if (notices[i].uid == popupUid) popupStillAllowed = true;
        if (!popupStillAllowed) hidePopup();
    }
    const int decodeState=cameraDecoding() ? MAP_DECODING : mapDecodeState.load(std::memory_order_acquire);
    if (decodeState==MAP_DONE && !mapDragging && !mapPinch.active && !mapPinch.ended) {
        mapDecodeState.store(MAP_IDLE,std::memory_order_relaxed);
        if (navStreamHasClearPending()) {
            const uint8_t* staleJpeg = nullptr; size_t staleSize = 0;
            navStreamTake(staleJpeg, staleSize, mapDecodeFrame, mapDecodeMotion);
            mapTripActive = false;
            clearMaps(true);
        } else {
        if(mapDecodeMs>=150) Serial.printf("Map decode: %ums\n",unsigned(mapDecodeMs));
        if (!mapLive && currentPage!=AI_PAGE) showPage(2);
        lv_image_cache_drop(&mapFrame);
        const int targetOffset=mapDecodeMotion.offset(now-mapDecodeMotion.startedAt);
        const bool canAlign=mapLive && currentPage==2 && !mapPanMode && !mapPreviewActive
            && mapVisibleMotion.speed && mapDecodeMotion.previousFrame && mapDecodeMotion.previousFrame==mapVisibleMotion.frame
            && !lv_obj_is_visible(mapSearchPanel) && !lv_obj_is_visible(mapStopDialog);
        mapScrollCorrection=0;
        if (canAlign) {
            const int margin=mapDecodeMotion.marginY;
            const int matchedOffset=constrain(mapScrollOffset-mapDecodeMotion.advance,-margin,margin);
            mapScrollCorrection=matchedOffset-targetOffset;
            ++mapMotionAligned;
        }
        mapScrollCorrectionAt=now;
        mapScrollOffset=targetOffset+mapScrollCorrection;
        mapLastShiftAt=now;
        mapScrollAtLimit=false;
        mapVisibleMotion=mapDecodeMotion;
        mapPixelShown=mapPixelTarget;
        mapFrame = {};
        mapFrame.header.magic = LV_IMAGE_HEADER_MAGIC;
        mapFrame.header.cf = LV_COLOR_FORMAT_RGB565;
        mapFrame.header.w = mapVisibleMotion.width();
        mapFrame.header.h = mapVisibleMotion.height();
        mapFrame.header.stride = mapFrame.header.w*2;
        mapFrame.data = reinterpret_cast<const uint8_t*>(mapPixels[mapPixelShown]);
        mapFrame.data_size = mapFrame.header.stride*mapFrame.header.h;
        lv_image_set_src(mapImage, &mapFrame);
        lv_obj_set_size(mapImage,mapFrame.header.w,mapFrame.header.h);
        resetMapPreview();
        lv_obj_set_pos(mapImage,-mapVisibleMotion.marginX,(mapPanMode ? 0 : mapScrollOffset)-mapVisibleMotion.marginY);
        if (mapVisibleMotion.speed) {
            ++mapMotionFrames;
            const uint32_t ink=mapVisibleMotion.light ? 0x1778F2 : 0xFFFFFF;
            bgColorIfChanged(mapVehicleDot,ink);
            textColorIfChanged(mapVehicleArrow,mapVisibleMotion.light ? MAP_ARROW_ON_LIGHT : MAP_ARROW_ON_DARK);
        }
        mapDragFrame=0;
        navStreamMarkDisplayed(mapDecodeFrame);
        lv_obj_set_hidden(mapImage, false);
        lv_obj_set_hidden(mapControls, false);
        mapLive = true;
        mapTripActive = true;
        lv_obj_set_hidden(mapSource,true); lv_obj_set_hidden(lv_obj_get_parent(mapTitle),true);
        lv_obj_set_hidden(mapPortraitHint,viewHeight<=viewWidth);
        mapReceivedAt = now;
        }
    } else if (decodeState==MAP_FAILED) {
        mapDecodeState.store(MAP_IDLE,std::memory_order_relaxed);
    }
    // Take a new JPEG only while the worker is idle: it still reads the old one.
    if (!cameraDecoding() && mapDecodeState.load(std::memory_order_acquire)==MAP_IDLE) {
        const uint8_t* jpeg = nullptr;
        size_t jpegSize = 0;
        if (navStreamTake(jpeg, jpegSize, mapDecodeFrame, mapDecodeMotion) && !jpeg) { mapTripActive=false; clearMaps(true); }
        else if (jpegSize && jpeg) startMapDecode(jpeg,jpegSize);
    }
    updateGoogleOverlay();
    aiVoiceDestinationRead(mapSearchState);
    // Bring search results in front of the AI drawer once, even when the
    // destination panel remained open underneath that drawer.
    if(mapSearchState.session && (mapSearchState.phase==3 || (mapSearchState.phase==1 && mapSearchState.count)) && mapSearchResultsSession!=mapSearchState.session) {
        mapSearchResultsSession=mapSearchState.session;
        showPage(2); lv_obj_set_hidden(mapSearchPanel,false);
    }
    if(mapSearchState.session && mapSearchState.phase==5 && mapSearchPreviewSession!=mapSearchState.session) {
        mapSearchPreviewSession=mapSearchState.session;
        showPage(2); lv_obj_set_hidden(mapSearchPanel,false);
    }
    if(mapSearchState.session && mapSearchState.phase==4 && mapSearchCompletedSession!=mapSearchState.session) {
        mapSearchCompletedSession=mapSearchState.session;
        lv_obj_set_hidden(mapSearchPanel,true); showPage(2);
    }
    if(mapSearchState.session && mapSearchState.phase && mapSearchState.phase!=4 && mapSearchPanel && lv_obj_is_hidden(mapSearchPanel)) {
        if(currentPage!=AI_PAGE || mapSearchState.phase==5) showPage(2);
        lv_obj_set_hidden(mapSearchPanel,false); mapSearchRevision=UINT32_MAX;
    }
    refreshMapSearch();
    updateMapChrome(now);
    updateRideFace(now);
    updateLock(now);
    static uint32_t statusAt=0;
    if(now-statusAt>=1000) {
        statusAt=now; char line[32]; statusText(line,sizeof(line));
        if(qsStatus && !lv_obj_is_hidden(qsPanel)) setIfChanged(qsStatus,line);
        if(infoStatus && !lv_obj_is_hidden(infoPanel)) setIfChanged(infoStatus,line);
    }
    updateInfoPanel(now);
    updateWallFace(now);
    inboxScrollTick(now);
    static uint32_t lastSpeedSecond=UINT32_MAX;
    if(lastSpeedSecond!=now/1000) {
        lastSpeedSecond=now/1000;
        const int speed=navStreamSpeedTenths();
        if(speed<0) lv_label_set_text(speedLabel,"--- km/h");
        else lv_label_set_text_fmt(speedLabel,"%d km/h",(speed+5)/10);
        bool changed=false;
        for(size_t i=0;i<count;++i) if(notices[i].deleting && now-notices[i].deleteAt>8000) {
            notices[i].deleting=false; changed=true;
        }
        if(changed) { feedback("Chưa xác nhận xóa"); refreshInbox(); }
    }
    // Keep the popup while a finger is on it: it is being read or scrolled.
    if (popupUntil && popupUntil - now < 4000 && lv_obj_has_state(noticePopup, LV_STATE_PRESSED)) popupUntil = now + 4000;
    if (popupUntil && static_cast<int32_t>(now - popupUntil) >= 0) hidePopup();
    if (callBannerUntil && static_cast<int32_t>(now - callBannerUntil) >= 0) hideCallBanner();
    if (const uint8_t alertTone = navStreamTakeAlertTone()) aiVoicePlayTone(alertTone);
    if (musicFeedbackUntil && static_cast<int32_t>(now - musicFeedbackUntil) >= 0) {
        musicFeedbackUntil = 0;
        lv_label_set_text(musicStatus, musicAvailable ? (musicPlaying ? "Đang phát" : "Đã tạm dừng") :
                          "Mở nhạc trên iPhone");
    }
    if (feedbackUntil && static_cast<int32_t>(millis() - feedbackUntil) >= 0) {
        feedbackUntil = 0;
        updateInboxCount();
    }
    if (!clockValid) return;
    const int64_t utc = time(nullptr);
    if (utc == renderedSecond) return;
    renderedSecond = utc;
    const time_t local = utc + utcOffset;
    tm date{};
    gmtime_r(&local, &date);
    static bool facesShown = false;
    if (!facesShown) { facesShown = true; applySettings(); renderedSecond = utc; }     // first valid time
    // Labels change once a minute; writing them every second forced needless redraws.
    char hm[8], text[96];
    snprintf(hm, sizeof(hm), "%02d:%02d", date.tm_hour, date.tm_min);
    for (auto obj : {clockLabel, smallClock, rideClock, wallClock, igTime}) setIfChanged(obj, hm);
    const char* days[] = {"Chủ nhật", "Thứ hai", "Thứ ba", "Thứ tư", "Thứ năm", "Thứ sáu", "Thứ bảy"};
    snprintf(text, sizeof(text), "%s, %02d/%02d/%04d", days[date.tm_wday],
             date.tm_mday, date.tm_mon + 1, date.tm_year + 1900);
    setIfChanged(dateLabel, text);
    snprintf(text, sizeof(text), "%s, %02d/%02d", days[date.tm_wday], date.tm_mday, date.tm_mon + 1);
    setIfChanged(rideDate, text);
    snprintf(text, sizeof(text), "%s, %d tháng %d", days[date.tm_wday], date.tm_mday, date.tm_mon + 1);
    setIfChanged(wallDate, text);
    snprintf(text, sizeof(text), "%s %d/%d", days[date.tm_wday], date.tm_mday, date.tm_mon + 1);
    setIfChanged(igDay, text);
    static int lunarDateKey=-1;
    const time_t vietnamTime=utc+7*3600; tm vietnamDate{}; gmtime_r(&vietnamTime,&vietnamDate);
    const int dayKey=(vietnamDate.tm_year+1900)*10000+(vietnamDate.tm_mon+1)*100+vietnamDate.tm_mday;
    if(lunarDateKey!=dayKey) {
        lunarDateKey=dayKey;
        const auto value=lunar::vietnamese(vietnamDate.tm_mday,vietnamDate.tm_mon+1,vietnamDate.tm_year+1900);
        if(value.day) snprintf(lunarText,sizeof(lunarText),"Âm %02d/%02d%s",value.day,value.month,value.leap ? " nhuận" : "");
        if(value.day) lv_label_set_text_fmt(wallPillValues[1],"%d/%d%s",value.day,value.month,value.leap ? " N" : "");
        if(value.day) setLunarRing(value.day,value.month,value.leap);
        else strlcpy(lunarText,"Âm --/--",sizeof(lunarText));
    }
    // The dial redraws only what its hands touch, once a second while it is on screen.
    if (currentPage == 0) updateDials(date, lunarText);
    lv_obj_set_hidden(dateLabel, true);
}

void companionUiBluetoothFailed() {
    status(0xFF5A79);
    lv_label_set_text(dateLabel, "Không khởi tạo được Bluetooth");
    lv_obj_set_hidden(dateLabel, false); lv_obj_move_foreground(dateLabel);
}

bool companionUiNavigationActive() { return (mapLive && currentPage == 2) || (ancsNavActive && currentPage == 2) || (rideTrip && currentPage == 0) || alarmRinging() || (currentPage == APP_PAGE && cameraShown()); }
uint8_t companionUiBrightness() { return autoBrightnessLevel(); }

bool companionUiConsumeWakeRequest() { const bool r=wakeRequested; wakeRequested=false; return r; }

void companionUiPrintStatus() {
    Serial.printf("Map motion: frames=%u; shifts=%u; aligned=%u; limited=%u; margin=%u; speed_px_tenths=%u\n",
        unsigned(mapMotionFrames),unsigned(mapMotionShifts),unsigned(mapMotionAligned),unsigned(mapMotionLimits),
        unsigned(mapVisibleMotion.marginY),unsigned(mapVisibleMotion.speed));
    { const BatteryStatus b=batteryRead(); Serial.printf("Battery: present=%d; mv=%d; gauge_mv=%d; pct=%d; usb_host=%d; charging_est=%d\n",
        b.present,b.millivolts,b.estimateMillivolts,b.percent,b.usbHost,b.chargingEstimated); }
    Serial.printf("Destination UI: phase=%u; panel=%u; start=%u; page=%d\n",unsigned(mapSearchState.phase),
        mapSearchPanel && lv_obj_is_visible(mapSearchPanel),mapSearchStart && lv_obj_is_visible(mapSearchStart),currentPage);
    lv_mem_monitor_t memory{}; lv_mem_monitor(&memory);
    Serial.printf("LVGL memory: total=%u; free=%u; largest=%u; used_pct=%u; integrity=%u\n",
        unsigned(memory.total_size),unsigned(memory.free_size),unsigned(memory.free_biggest_size),
        unsigned(memory.used_pct),unsigned(lv_mem_test()));
    lv_point_t clockSize, dateSize;
    lv_text_get_size(&clockSize, "88:88", &hud_font_clock_80, 0, 0, 1000, LV_TEXT_FLAG_NONE);
    lv_text_get_size(&dateSize, "Chủ nhật, 31/10/2026", &hud_font_vietnamese_24, 0, 0, 1000, LV_TEXT_FLAG_NONE);
    Serial.printf("Home UI: glyphs=%s; clock=%dx%d; date=%dx%d; volume=%d%%\n",
                  homeFontsReady ? "OK" : "FAILED", int(clockSize.x), int(clockSize.y),
                  int(dateSize.x), int(dateSize.y), musicVolumePercent);
    Serial.printf("Maps UI: notification=%u; text=24px; source=ANCS\n", hasNavigationNotice);
    Serial.printf("HUD layout: content=300x200; tabs=0; page=%d; swipes=%u\n", currentPage, swipeCount);
    Serial.printf("Panels: panels=%u%u\n", qsPanel && lv_obj_is_visible(qsPanel), infoPanel && lv_obj_is_visible(infoPanel));
    Serial.printf("AI chat: turns=%u; holding=%u; drawer=%u\n",unsigned(aiTurnCount),aiHolding,currentPage==AI_PAGE);
    Serial.printf("Apps: open=%d; alarms=%d; ringing=%u; fuel_km=%d; oil_km=%d; camera_frames=%u\n",appsOpenId(),alarmCount(),
        alarmRinging(),vehicleLeft(0),vehicleLeft(1),unsigned(cameraFrames()));
    Serial.printf("HUD colors: background=%06X; text=%06X; accent=%06X\n", BG, WHITE, CYAN);
    Serial.printf("HUD notices: count=%u; detail=%u; hidden=%u; GPS_speed_tenths=%d\n",unsigned(count),detailOpen,unsigned(hiddenCount),navStreamSpeedTenths());
    const bool smallFontOk=fontRendersGlyph('A',&hud_font_vietnamese_14) &&
        fontRendersGlyph(0x1EAF,&hud_font_vietnamese_14);
    Serial.printf("Inbox rows: lines=3; app=14px; title=18px; content=18px; preview=single-line; font=%s\n",
        smallFontOk ? "OK" : "FAILED");
    unsigned advertised=0,labelled=0,eligible=0,dated=0;
    for(size_t i=0;i<count;++i) {
        advertised+=notices[i].negativeActionAvailable; labelled+=notices[i].negativeAction[0]!=0;
        eligible+=notices[i].canDismiss; dated+=strlen(notices[i].date)==15;
    }
    Serial.printf("Notice capabilities: negative=%u; label=%u; dismiss=%u; dated=%u; hidden_fingerprints=%u\n",
        advertised,labelled,eligible,dated,unsigned(hiddenFingerprintCount));
}

void companionUiJpegBench() {
    static uint8_t* jpeg = static_cast<uint8_t*>(heap_caps_malloc(48 * 1024, MALLOC_CAP_SPIRAM));
    const size_t size = jpeg ? wallpaperReadJpeg(jpeg, 48 * 1024) : 0;
    if (!size || !mapPixels[0]) { Serial.println("JPEGBENCH: no 320x240 JPEG stored"); return; }
    uint32_t total = 0, worst = 0; int ok = 0;
    for (int i = 0; i < 5; ++i) {
        const uint32_t start = micros();
        ok += decodeMapJpeg(jpeg, size, mapPixels[0]);
        const uint32_t us = micros() - start; total += us; worst = std::max(worst, us);
    }
    Serial.printf("JPEGBENCH: bytes=%u ok=%d avg=%ums worst=%ums\n", unsigned(size), ok, unsigned(total / 5000), unsigned(worst / 1000));
}
