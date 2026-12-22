#include "../companion_ui_internal.h"

namespace hud_ui {
void resetMapPreview() {
    if(!mapPreviewActive || !mapImage) return;
    mapPreviewActive=false;
    lv_obj_set_pos(mapImage,-mapVisibleMotion.marginX,-mapVisibleMotion.marginY);
    lv_image_set_scale(mapImage,LV_SCALE_NONE);
    lv_image_set_rotation(mapImage,0);
    lv_image_set_pivot(mapImage,160+mapVisibleMotion.marginX,120+mapVisibleMotion.marginY);
}

size_t mapJpegInput(JDEC* jd,uint8_t* buffer,size_t size) {
    auto* source=static_cast<MapJpegSource*>(jd->device);
    if(size>source->left) size=source->left;
    if(buffer) memcpy(buffer,source->data,size);
    source->data+=size; source->left-=size;
    return size;
}
// tjpgd delivers 8-bit B,G,R triplets per MCU rectangle; pack to native RGB565.
int mapJpegOutput(JDEC* jd,void* bitmap,JRECT* rect) {
    auto* source=static_cast<MapJpegSource*>(jd->device);
    if(rect->right>=source->width || rect->bottom>=source->height) return 0;
    const uint8_t* pixel=static_cast<const uint8_t*>(bitmap);
    for(unsigned y=rect->top;y<=rect->bottom;++y) {
        uint16_t* row=source->out+y*source->width;
        for(unsigned x=rect->left;x<=rect->right;++x,pixel+=3)
            row[x]=uint16_t(((pixel[2]&0xF8)<<8)|((pixel[1]&0xFC)<<3)|(pixel[0]>>3));
    }
    return 1;
}
bool decodeMapJpeg(const uint8_t* data,size_t size,uint16_t* out,unsigned width,unsigned height) {
    static uint32_t pool[1024]; // 4 KiB tjpgd workspace; only the map task uses it.
    MapJpegSource source{data,size,out,width,height};
    JDEC decoder;
    if(jd_prepare(&decoder,mapJpegInput,pool,sizeof(pool),&source)!=JDR_OK) return false;
    if(decoder.width!=width || decoder.height!=height) return false;
    return jd_decomp(&decoder,mapJpegOutput,0)==JDR_OK;
}
static uint16_t* pictureOut=nullptr;   // set while the worker decodes for the camera
void mapDecodeWorker(void*) {
    for(;;) {
        ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        const uint32_t started=millis();
        const bool ok=pictureOut ? decodeMapJpeg(mapDecodeJpeg,mapDecodeSize,pictureOut) :
            decodeMapJpeg(mapDecodeJpeg,mapDecodeSize,mapPixels[mapPixelTarget],mapDecodeMotion.width(),mapDecodeMotion.height());
        mapDecodeMs=millis()-started;
        mapDecodeState.store(ok ? MAP_DONE : MAP_FAILED,std::memory_order_release);
    }
}
void startMapDecode(const uint8_t* jpeg,size_t size) {
    if(!mapDecodeTask) return;
    mapPixelTarget=mapPixelShown^1; pictureOut=nullptr;
    mapDecodeJpeg=jpeg; mapDecodeSize=size;
    mapDecodeState.store(MAP_DECODING,std::memory_order_release);
    xTaskNotifyGive(mapDecodeTask);
}

bool startPictureDecode(const uint8_t* jpeg,size_t size,uint16_t* out) {
    if(!mapDecodeTask) return false;
    pictureOut=out; mapDecodeJpeg=jpeg; mapDecodeSize=size;
    mapDecodeState.store(MAP_DECODING,std::memory_order_release);
    xTaskNotifyGive(mapDecodeTask);
    return true;
}

void clearMaps(bool force) {
    if (mapLive && !force) return;
    mapLive = false;
    mapMenuOpen=false; mapStopPending=false;
    if(mapStopDialog) lv_obj_set_hidden(mapStopDialog,true);
    mapReceivedAt = 0;
    navStreamMarkDisplayed(0);
    resetMapPreview();
    mapVisibleMotion = {};
    mapDragFrame = 0;
    if (mapImage) lv_obj_set_hidden(mapImage, true);
    if (mapVehicleDot) lv_obj_set_hidden(mapVehicleDot, true);
    if (mapVehicleArrow) lv_obj_set_hidden(mapVehicleArrow, true);
    if (mapControls) lv_obj_set_hidden(mapControls, true);
    if(mapPortraitHint) lv_obj_set_hidden(mapPortraitHint,true);
    if(mapTitle) lv_obj_set_hidden(lv_obj_get_parent(mapTitle),false);
    if(mapSource) lv_obj_set_hidden(mapSource,false);
    mapPanMode = mapDragging = false;
    if (mapPanButton) lv_obj_remove_state(mapPanButton, LV_STATE_CHECKED);
    if (mapTouchSurface) lv_obj_set_gesture_bubble(mapTouchSurface, true);
    if (googleOverlay) lv_obj_set_hidden(googleOverlay, true);
    hasNavigationNotice = false;
    navigationNotice = {};
    ancsNavActive = false;
    ancsNavCue = {};
    ancsNavLastHash = 0;
    if (ancsNavPanel) lv_obj_set_hidden(ancsNavPanel, true);
    lv_label_set_text(mapSource, "MAPS");
    lv_label_set_text(mapTitle, "Chờ bản đồ");
    lv_label_set_text(mapBody, "Chạm kính lúp để tìm điểm đến trên HUD.");
}

void updateGoogleOverlay() {
    if (!googleOverlay) return;
    static uint32_t lastSecond = UINT32_MAX;
    const uint32_t second = millis() / 1000;
    if (second == lastSecond) return;
    lastSecond = second;
    const bool visible = false; // shown in the full-screen turn card now (updateNavOverlay)
    lv_obj_set_hidden(googleOverlay, true);
    if (!visible) return;
    const bool allowed = hasGoogleGuide && hudSettingsAllowNotification(googleGuide.app);
    if (!allowed) {
        lv_label_set_text(googleHeading, "Google Maps");
        lv_label_set_text(googleText, "Chờ thông báo chỉ đường...");
    } else if (millis() - googleGuideAt > 120000) {
        lv_label_set_text(googleHeading, "Google Maps");
        lv_label_set_text(googleText, "Chỉ dẫn đã cũ. Chờ cập nhật...");
    } else {
        setFontSafeText(googleHeading, googleGuide.title[0] ? googleGuide.title : "Google Maps", true);
        setFontSafeText(googleText, googleGuide.message[0] ? googleGuide.message : "Không có nội dung xem trước.", true);
    }
}

void showNavigationNotice(const phone::Notice& notice) {
    navigationNotice = notice;
    hasNavigationNotice = true;
    lastNavigationUid = notice.uid;
    mapLive = false;
    if (mapImage) lv_obj_set_hidden(mapImage, true);
    lv_label_set_text(mapSource, appName(notice.app));
    setFontSafeText(mapTitle, notice.title[0] ? notice.title : appName(notice.app), false);
    setFontSafeText(mapBody, notice.message[0] ? notice.message :
                      "iPhone chưa chia sẻ nội dung xem trước.", false);
    lv_obj_scroll_to_y(lv_obj_get_parent(mapTitle), 0, LV_ANIM_OFF);
    // Automatic no-app mode: when no iPhone app 2D map is active, parse Google/Apple Maps
    // ANCS alerts into a full-screen Turn-by-Turn view with a chime.
    phone::NavCue cue{};
    if (!mapTripActive && phone::parseNavNotice(notice, cue)) {
        ancsNavCue = cue;
        ancsNavAt = millis();
        ancsNavActive = true;
        uint32_t hash = 2166136261u;
        hash = (hash ^ cue.maneuver) * 16777619u;
        for (const char* p = cue.distanceText; *p; ++p) hash = (hash ^ uint8_t(*p)) * 16777619u;
        for (const char* p = cue.instruction; *p; ++p) hash = (hash ^ uint8_t(*p)) * 16777619u;
        if (!notice.preExisting && hash != ancsNavLastHash) {
            ancsNavLastHash = hash;
            wakeRequested = true;
            aiVoicePlayTone((cue.maneuver == 6 || cue.distanceMetres <= 80) ? 2 : 1);
            if (currentPage != AI_PAGE && !hudLocked()) showPage(2);
        }
    }
}


void setMapPan(bool enabled) {
    mapPanMode=enabled; mapDragging=false;
    lv_obj_set_gesture_bubble(mapTouchSurface,!enabled);
    if (!enabled) { resetMapPreview(); mapDragFrame=0; }
    else lv_obj_set_pos(mapImage,-mapVisibleMotion.marginX,-mapVisibleMotion.marginY);
    if(enabled) lv_obj_add_state(mapPanButton,LV_STATE_CHECKED);
    else lv_obj_remove_state(mapPanButton,LV_STATE_CHECKED);
}
void onMapControl(lv_event_t* event) {
    if(!mapLive) return;
    mapMenuAt=millis();
    const int action=reinterpret_cast<intptr_t>(lv_event_get_user_data(event));
    if(action==5) {
        const bool enabled=!mapPanMode;
        if(navStreamControl(enabled ? 5 : 3)) setMapPan(enabled);
    } else if(navStreamControl(action)) {
        if(action==3) setMapPan(false);
    }
}
void onMapMenu(lv_event_t*) { mapMenuOpen=!mapMenuOpen; mapMenuAt=millis(); }
void openMapSearch(lv_event_t*) {
    mapMenuOpen=false;
    mapSearchRevision=UINT32_MAX; lv_label_set_text(mapSearchStatus,"Giữ mic rồi nói nơi muốn đến");
    lv_obj_set_hidden(mapSearchPanel,false);
}

// Turn icons drawn as road shapes, matching the Apple Maps set. Each sits in a 44x44 tile:
// a bold route line (shaft + arrow head) and an optional dim "other road" line.
// Codes (same byte as the phone's Maneuver enum):
//  0 straight  1 left  2 right  3 slight left  4 slight right  5 U-turn  6 arrive (flag)
//  7 sharp left  8 sharp right  9 keep left  10 keep right  11 merge  12 exit/ramp left
//  13 exit/ramp right  14 roundabout straight  15 roundabout left  16 roundabout right  17 ferry
// The point arrays must stay static: LVGL keeps the pointers.
const lv_point_precise_t TURN_SHAFT[TURN_KINDS][13]={
    {{22,37},{22,11}},
    {{28,37},{28,22},{12,22}},
    {{16,37},{16,22},{32,22}},
    {{26,37},{26,25},{15,14}},
    {{18,37},{18,25},{29,14}},
    {{28,37},{28,17},{25,11},{19,11},{16,17},{16,31}},
    {{15,37},{15,8},{31,14},{15,20}},
    {{28,37},{28,13},{14,27}},
    {{16,37},{16,13},{30,27}},
    {{22,37},{22,24},{13,12}},
    {{22,37},{22,24},{31,12}},
    {{13,37},{13,29},{22,20},{22,9}},
    {{26,37},{26,27},{14,15}},
    {{18,37},{18,27},{30,15}},
    {{22,38},{22,30},{26,29},{29,26},{30,22},{29,18},{26,15},{22,14},{22,4}},
    {{22,38},{22,30},{26,29},{29,26},{30,22},{29,18},{26,15},{22,14},{18,15},{15,18},{14,22},{4,22}},
    {{22,38},{22,30},{26,29},{29,26},{30,22},{40,22}},
    {{7,25},{37,25},{32,33},{12,33},{7,25}}};
const uint8_t TURN_SHAFT_N[TURN_KINDS]={2,3,3,3,3,6,4,3,3,3,3,4,3,3,9,12,6,5};
const lv_point_precise_t TURN_HEAD[TURN_KINDS][3]={
    {{14,19},{22,11},{30,19}},
    {{19,15},{12,22},{19,29}},
    {{25,15},{32,22},{25,29}},
    {{15,23},{15,14},{24,14}},
    {{20,14},{29,14},{29,23}},
    {{10,25},{16,32},{22,25}},
    {},
    {{14,18},{14,27},{23,27}},
    {{30,18},{30,27},{21,27}},
    {{13,21},{13,12},{22,12}},
    {{22,12},{31,12},{31,21}},
    {{14,17},{22,9},{30,17}},
    {{14,24},{14,15},{23,15}},
    {{21,15},{30,15},{30,24}},
    {{16,10},{22,4},{28,10}},
    {{10,16},{4,22},{10,28}},
    {{34,16},{40,22},{34,28}},
    {{22,25},{22,8},{33,22}}};
const uint8_t TURN_HEAD_N[TURN_KINDS]={3,3,3,3,3,3,0,3,3,3,3,3,3,3,3,3,3,3};
const lv_point_precise_t TURN_EXTRA[TURN_KINDS][13]={
    {},{},{},{},{},{},{},{},{},
    {{22,24},{31,12}},
    {{22,24},{13,12}},
    {{31,37},{31,29},{22,20}},
    {{26,37},{26,7}},
    {{18,37},{18,7}},
    {{22,30},{26,29},{29,26},{30,22},{29,18},{26,15},{22,14},{18,15},{15,18},{14,22},{15,26},{18,29},{22,30}},
    {{22,30},{26,29},{29,26},{30,22},{29,18},{26,15},{22,14},{18,15},{15,18},{14,22},{15,26},{18,29},{22,30}},
    {{22,30},{26,29},{29,26},{30,22},{29,18},{26,15},{22,14},{18,15},{15,18},{14,22},{15,26},{18,29},{22,30}},
    {{6,39},{12,36},{18,39},{24,36},{30,39},{36,36}}};
const uint8_t TURN_EXTRA_N[TURN_KINDS]={0,0,0,0,0,0,0,0,0,2,2,3,2,2,13,13,13,6};
TurnIcon makeTurnIcon(lv_obj_t* tile,lv_obj_t* glyph,uint32_t ink) {
    TurnIcon icon; icon.glyph=glyph;
    const int x=(lv_obj_get_style_width(tile,LV_PART_MAIN)-44)/2, y=(lv_obj_get_style_height(tile,LV_PART_MAIN)-44)/2;
    for(auto line : {&icon.extra,&icon.shaft,&icon.head}) {   // extra first: drawn underneath
        *line=lv_line_create(tile);
        lv_obj_set_pos(*line,x,y);
        lv_obj_set_style_line_width(*line,line==&icon.extra ? 3 : 5,0);
        lv_obj_set_style_line_rounded(*line,true,0);
        lv_obj_set_style_line_color(*line,lv_color_hex(ink),0);
        if(line==&icon.extra) lv_obj_set_style_line_opa(*line,110,0);
        lv_obj_remove_flag(*line,LV_OBJ_FLAG_CLICKABLE);
    }
    return icon;
}
// maneuver < 0: hide the road shape and show the font glyph (GPS / Google).
void setTurnIcon(TurnIcon& icon,int maneuver) {
    const bool shape=maneuver>=0 && maneuver<TURN_KINDS;
    lv_obj_set_hidden(icon.glyph,shape);
    lv_obj_set_hidden(icon.shaft,!shape);
    lv_obj_set_hidden(icon.head,!shape || !TURN_HEAD_N[shape ? maneuver : 0]);
    lv_obj_set_hidden(icon.extra,!shape || !TURN_EXTRA_N[shape ? maneuver : 0]);
    if(!shape) return;
    lv_line_set_points(icon.shaft,TURN_SHAFT[maneuver],TURN_SHAFT_N[maneuver]);
    if(TURN_HEAD_N[maneuver]) lv_line_set_points(icon.head,TURN_HEAD[maneuver],TURN_HEAD_N[maneuver]);
    if(TURN_EXTRA_N[maneuver]) lv_line_set_points(icon.extra,TURN_EXTRA[maneuver],TURN_EXTRA_N[maneuver]);
}

// "21:53 · 86%" for screens that hide the status bar.
void statusText(char* out,size_t size) {
    char clock[8]="--:--";
    if(clockValid) { const time_t local=time(nullptr)+utcOffset; tm d{}; gmtime_r(&local,&d); snprintf(clock,sizeof(clock),"%02d:%02d",d.tm_hour,d.tm_min); }
    const BatteryStatus b=batteryRead();
    if(b.present) snprintf(out,size,"%s · %d%%",clock,b.percent); else strlcpy(out,clock,size);
}

lv_obj_t* glassCard(lv_obj_t* parent,int x,int y,int w,int h) {
    auto card=box(parent,x,y,w,h,0x000000);
    lv_obj_set_style_radius(card,26,0);
    lv_obj_remove_flag(card,LV_OBJ_FLAG_CLICKABLE);
    return card;
}

void buildNavOverlay() {
    navCard=glassCard(pages[2],4,4,200,52);
    navArrow=box(navCard,5,5,42,42,0x30D159);
    lv_obj_set_style_radius(navArrow,LV_RADIUS_CIRCLE,0);
    lv_obj_remove_flag(navArrow,LV_OBJ_FLAG_CLICKABLE);
    navArrowIcon=label(navArrow,0,0,42,LV_SYMBOL_GPS,0x04170C,&lv_font_montserrat_22);
    lv_obj_set_style_text_align(navArrowIcon,LV_TEXT_ALIGN_CENTER,0); lv_obj_center(navArrowIcon);
    navTurn=makeTurnIcon(navArrow,navArrowIcon,0x04170C);
    setTurnIcon(navTurn,-1);
    navDistance=label(navCard,56,-1,240,"",0xFFFFFF,&hud_font_vietnamese_24);
    lv_label_set_long_mode(navDistance,LV_LABEL_LONG_MODE_DOTS); lv_obj_set_height(navDistance,33);
    navStreet=label(navCard,56,27,240,"",0xFFFFFF,&hud_font_vietnamese_14);
    lv_label_set_long_mode(navStreet,LV_LABEL_LONG_MODE_DOTS); lv_obj_set_height(navStreet,20);
    navThen=label(navCard,56,45,240,"",0x8BDCF7,&hud_font_vietnamese_14);
    lv_label_set_long_mode(navThen,LV_LABEL_LONG_MODE_DOTS); lv_obj_set_height(navThen,20);
    lv_obj_set_hidden(navThen,true);
    navBar=glassCard(pages[2],4,210,312,26);
    navEta=label(navBar,12,3,204,"",0xFFFFFF,&hud_font_vietnamese_14);
    lv_label_set_long_mode(navEta,LV_LABEL_LONG_MODE_DOTS); lv_obj_set_height(navEta,20);
    // The full-screen map covers the status bar: clock and battery live at the bar's right end.
    navStatus=label(navBar,212,3,92,"",0xC9D1DA,&hud_font_vietnamese_14);
    lv_obj_set_style_text_align(navStatus,LV_TEXT_ALIGN_RIGHT,0);
    // Speed: a round badge in the bottom-right corner, above the bar.
    navSpeedRing=glassCard(pages[2],254,144,62,62);
    lv_obj_set_style_radius(navSpeedRing,LV_RADIUS_CIRCLE,0);
    navSpeed=label(navSpeedRing,0,6,62,"--",0xFFFFFF,&hud_font_num_38);
    lv_obj_set_style_text_align(navSpeed,LV_TEXT_ALIGN_CENTER,0);
    auto unit=label(navSpeedRing,0,41,62,"km/h",0xB0B0B8,&hud_font_num_14);
    lv_obj_set_style_text_align(unit,LV_TEXT_ALIGN_CENTER,0);
    lv_obj_set_hidden(navSpeedRing,true);
    navLimitSign=box(pages[2],209,165,41,41,0xFFFFFF);
    lv_obj_set_style_radius(navLimitSign,LV_RADIUS_CIRCLE,0);
    lv_obj_set_style_border_width(navLimitSign,4,0);
    lv_obj_set_style_border_color(navLimitSign,lv_color_hex(0xE53935),0);
    lv_obj_remove_flag(navLimitSign,LV_OBJ_FLAG_CLICKABLE);
    navLimitLabel=label(navLimitSign,0,0,33,"60",0x111111,&hud_font_num_20);
    lv_obj_set_style_text_align(navLimitLabel,LV_TEXT_ALIGN_CENTER,0);
    lv_obj_center(navLimitLabel);
    lv_obj_set_hidden(navLimitSign,true);
    navCameraPill=box(pages[2],4,180,160,26,0xB91C1C);
    lv_obj_set_style_radius(navCameraPill,13,0);
    lv_obj_set_style_border_color(navCameraPill,lv_color_hex(0xFF453A),0);
    lv_obj_remove_flag(navCameraPill,LV_OBJ_FLAG_CLICKABLE);
    navCameraLabel=label(navCameraPill,0,3,160,"CAM",0xFFFFFF,&hud_font_vietnamese_14);
    lv_obj_set_style_text_align(navCameraLabel,LV_TEXT_ALIGN_CENTER,0);
    lv_obj_center(navCameraLabel);
    lv_obj_set_hidden(navCameraPill,true);
    lv_obj_set_hidden(navCard,true); lv_obj_set_hidden(navBar,true);
    mapHoldRing=glassCard(pages[2],95,55,130,130);
    lv_obj_set_style_radius(mapHoldRing,LV_RADIUS_CIRCLE,0);
    mapHoldArc=lv_arc_create(mapHoldRing);
    lv_obj_set_size(mapHoldArc,112,112); lv_obj_center(mapHoldArc);
    lv_arc_set_bg_angles(mapHoldArc,0,360); lv_arc_set_rotation(mapHoldArc,270);
    lv_arc_set_range(mapHoldArc,0,100); lv_arc_set_value(mapHoldArc,0);
    lv_obj_remove_style(mapHoldArc,nullptr,LV_PART_KNOB); lv_obj_remove_flag(mapHoldArc,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(mapHoldArc,8,LV_PART_MAIN); lv_obj_set_style_arc_width(mapHoldArc,8,LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(mapHoldArc,lv_color_hex(0x3A424D),LV_PART_MAIN);
    lv_obj_set_style_arc_color(mapHoldArc,lv_color_hex(0xFF453A),LV_PART_INDICATOR);
    auto holdText=label(mapHoldRing,0,44,130,"Giữ để\nkết thúc",0xFFFFFF,&hud_font_vietnamese_14);
    lv_obj_set_style_text_align(holdText,LV_TEXT_ALIGN_CENTER,0);
    lv_obj_set_hidden(mapHoldRing,true);
}

void closeAncsNav(lv_event_t*) {
    ancsNavActive = false;
    hasNavigationNotice = false;
    ancsNavCue = {};
    ancsNavLastHash = 0;
    if (ancsNavPanel) lv_obj_set_hidden(ancsNavPanel, true);
}

void buildAncsNavPanel() {
    ancsNavPanel = box(pages[2], 0, 0, pageWidth, pageHeight, BG);
    lv_obj_set_style_radius(ancsNavPanel, 0, 0);
    lv_obj_set_gesture_bubble(ancsNavPanel, true);
    ancsNavSource = label(ancsNavPanel, 80, 4, pageWidth - 140, "Maps", CYAN, &hud_font_vietnamese_14);
    lv_label_set_long_mode(ancsNavSource, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(ancsNavSource, 20);
    ancsNavClose = iconButton(ancsNavPanel, pageWidth - 56, 0, 56, LV_SYMBOL_CLOSE, closeAncsNav);
    lv_obj_set_height(ancsNavClose, 40);
    ancsNavArrowBox = box(ancsNavPanel, 8, 4, 62, 62, 0x45D483);
    lv_obj_set_style_radius(ancsNavArrowBox, LV_RADIUS_CIRCLE, 0);
    lv_obj_remove_flag(ancsNavArrowBox, LV_OBJ_FLAG_CLICKABLE);
    auto innerTile = box(ancsNavArrowBox, 9, 9, 44, 44, 0x45D483);
    lv_obj_set_style_bg_opa(innerTile, LV_OPA_TRANSP, 0);
    lv_obj_set_style_radius(innerTile, 0, 0);
    lv_obj_remove_flag(innerTile, LV_OBJ_FLAG_CLICKABLE);
    ancsNavArrowIcon = label(innerTile, 0, 0, 44, LV_SYMBOL_GPS, 0x04170C, &lv_font_montserrat_22);
    lv_obj_set_style_text_align(ancsNavArrowIcon, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(ancsNavArrowIcon);
    ancsNavTurn = makeTurnIcon(innerTile, ancsNavArrowIcon, 0x04170C);
    setTurnIcon(ancsNavTurn, -1);
    ancsNavDist = label(ancsNavPanel, 80, 24, pageWidth - 140, "Chỉ đường", WHITE, &hud_font_num_38);
    lv_label_set_long_mode(ancsNavDist, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(ancsNavDist, 42);
    ancsNavText = label(ancsNavPanel, 8, 74, 284, "", WHITE, &hud_font_vietnamese_24);
    lv_label_set_long_mode(ancsNavText, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_height(ancsNavText, 126);
    lv_obj_set_hidden(ancsNavPanel, true);
}

void updateAncsNav(uint32_t now) {
    if (!ancsNavPanel) return;
    if (mapLive || mapTripActive) {
        ancsNavActive = false;
    } else if (ancsNavActive && (now - ancsNavAt > 120000 || !hudSettingsAllowNotification(navigationNotice.app))) {
        ancsNavActive = false;
    }
    const bool modal = lv_obj_is_visible(mapSearchPanel) || (mapStopDialog && lv_obj_is_visible(mapStopDialog));
    const bool show = ancsNavActive && !mapLive && !mapTripActive && !modal;
    lv_obj_set_hidden(ancsNavPanel, !show);
    if (!show) return;
    setIfChanged(ancsNavSource, appName(navigationNotice.app));
    showDistance(ancsNavDist, ancsNavCue.distanceText[0] ? ancsNavCue.distanceText : (ancsNavCue.maneuver == 6 ? "Đến nơi" : "Sắp rẽ"));
    lv_point_t size{};
    lv_text_get_size(&size, ancsNavCue.instruction, &hud_font_vietnamese_24, 0, 0, 284, LV_TEXT_FLAG_NONE);
    if (size.y <= 124) { lv_obj_set_style_text_font(ancsNavText, &hud_font_vietnamese_24, 0); setFontSafeText(ancsNavText, ancsNavCue.instruction, true); }
    else fitText(ancsNavText, ancsNavCue.instruction, 284, 124);
    setTurnIcon(ancsNavTurn, ancsNavCue.maneuver < TURN_KINDS ? ancsNavCue.maneuver : 0);
}

void endTripFromHold() {
    if(navStreamControl(6)) { mapStopPending=true; mapStopAt=millis(); mapMenuOpen=false; }
    else { lv_label_set_text(mapStopMessage,"Chưa gửi được lệnh. Kiểm tra kết nối rồi thử lại."); lv_obj_set_hidden(mapStopDialog,false); }
}

// Full screen while a live map is shown: the map page covers the status bar.
void setMapFullscreen(bool on) {
    if(on==mapFull) return;
    mapFull=on;
    lv_obj_set_pos(pages[2],on ? 0 : 10,on ? 0 : 32);
    lv_obj_set_size(pages[2],on ? 320 : 300,on ? 240 : 200);
    lv_obj_set_style_radius(pages[2],0,0);
    if(on) lv_obj_move_foreground(pages[2]);
    // Modal panels keep their 300x200 layout; centre them on the full screen.
    lv_obj_set_pos(mapSearchPanel,on ? 10 : 0,on ? 20 : 0);
    lv_obj_set_pos(mapStopDialog,on ? 18 : 8,on ? 50 : 30);
}

void formatHazardPill(uint8_t kind, uint16_t metres, bool compact, char* out, size_t size, uint32_t& bg, uint32_t& border) {
    bg = 0xB91C1C; border = 0xFF453A;
    switch (kind) {
        case 2:
            if (compact) snprintf(out, size, "Đèn %um", unsigned(metres));
            else snprintf(out, size, "Đèn đỏ · %u m", unsigned(metres));
            break;
        case 3:
            bg = 0xB45309; border = 0xF59E0B;
            if (compact) snprintf(out, size, "Tàu %um", unsigned(metres));
            else snprintf(out, size, "Đường sắt · %u m", unsigned(metres));
            break;
        case 4:
            bg = 0x1D4ED8; border = 0x60A5FA;
            if (compact) snprintf(out, size, "Phí %um", unsigned(metres));
            else snprintf(out, size, "Thu phí · %u m", unsigned(metres));
            break;
        case 5:
            bg = 0xB45309; border = 0xF59E0B;
            if (compact) strlcpy(out, "Trường", size);
            else snprintf(out, size, "Trường · %u m", unsigned(metres));
            break;
        case 6:
            bg = 0xC2410C; border = 0xFB923C;
            if (compact) strlcpy(out, "Cảnh báo", size);
            else snprintf(out, size, "Nguy hiểm · %u m", unsigned(metres));
            break;
        default:
            if (compact) snprintf(out, size, "Cam %um", unsigned(metres));
            else snprintf(out, size, "Camera · %u m", unsigned(metres));
            break;
    }
}

void styleLimitSign(lv_obj_t* sign, const SafetyInfo& safety) {
    if (!sign) return;
    if (safety.limitIsOSM) {
        bgColorIfChanged(sign, 0xFFFFFF);
        lv_obj_set_style_border_color(sign, lv_color_hex(0xE53935), 0);
    } else if (safety.limitIsEstimated) {
        bgColorIfChanged(sign, 0xFFFBEB);
        lv_obj_set_style_border_color(sign, lv_color_hex(0xF59E0B), 0);
    } else {
        bgColorIfChanged(sign, 0xF1F5F9);
        lv_obj_set_style_border_color(sign, lv_color_hex(0x64748B), 0);
    }
}

void showFollowingTurn(lv_obj_t* caption,const TripInfo& trip,bool visible) {
    static const char* const directions[] = {"", "rẽ trái", "rẽ phải", "chếch trái", "chếch phải", "quay đầu", "",
        "rẽ gắt trái", "rẽ gắt phải", "giữ trái", "giữ phải", "nhập làn", "ra nhánh trái", "ra nhánh phải",
        "vào vòng xuyến", "vòng xuyến trái", "vòng xuyến phải"};
    const bool show = visible && trip.followingManeuver < sizeof(directions)/sizeof(directions[0]);
    lv_obj_set_hidden(caption,!show);
    if (show) {
        char text[80];
        snprintf(text,sizeof(text),"Rồi %s · %u m",directions[trip.followingManeuver],unsigned(trip.followingMetres));
        setFontSafeText(caption,text,true);
    }
}

// The card is only as wide as its text, so the map stays visible beside it.
void layoutNavCard(bool twoTurns) {
    int width=0;
    for(auto text : {navDistance,navStreet,navThen}) {
        if(text==navThen && !twoTurns) continue;
        lv_point_t size{};
        lv_text_get_size(&size,lv_label_get_text(text),lv_obj_get_style_text_font(text,LV_PART_MAIN),0,0,LV_COORD_MAX,LV_TEXT_FLAG_NONE);
        width=std::max(width,int(size.x)+1);
    }
    width=std::min(width,238);
    for(auto text : {navDistance,navStreet,navThen}) lv_obj_set_width(text,width);
    lv_obj_set_size(navCard,56+width+18,twoTurns ? 70 : 52);
}

// A message or call strip lies along the bottom: speed and warnings move above it, at once.
void placeNavWarnings() {
    const int lift=!lv_obj_is_hidden(noticePopup) || !lv_obj_is_hidden(callBanner) ? 48 : 0;
    const int pill=mapPanMode ? 158 : mapTripActive && mapMenuOpen ? 130 : 180-lift;
    auto place=[](lv_obj_t* item,int y) { if(item && lv_obj_get_style_y(item,LV_PART_MAIN)!=y) lv_obj_set_y(item,y); };
    place(navSpeedRing,144-lift);
    place(navLimitSign,165-lift);
    place(navCameraPill,pill);
}

void updateNavOverlay(uint32_t now) {
    placeNavWarnings();
    static uint32_t last=0;
    if(now-last<250) return;
    last=now;
    const bool modal=lv_obj_is_visible(mapSearchPanel) || (mapStopDialog && lv_obj_is_visible(mapStopDialog));
    TripInfo trip{};
    const bool tripInfo=navStreamTrip(trip);
    const bool google=navStreamExternalGuidance();
    const bool show=mapLive && !modal;
    const bool twoTurns=tripInfo && !google && trip.followingManeuver!=255;
    lv_obj_set_hidden(navCard,!show || (!tripInfo && !google));
    const bool dock=mapTripActive && mapMenuOpen && !mapPanMode;
    const bool controls=dock || mapPanMode;          // buttons take the place of the bottom bar
    lv_obj_set_hidden(navBar,!show || controls);
    lv_obj_set_hidden(navSpeedRing,!show || controls);
    SafetyInfo safety{};
    const bool hasSafety=navStreamSafety(safety);
    const bool showLimit=show && !controls && hasSafety && safety.speedLimitKmh>0;
    const bool showCam=show && hasSafety && safety.cameraWarning && safety.cameraMetres<0xFFFF;
    if(navLimitSign) lv_obj_set_hidden(navLimitSign,!showLimit);
    if(navCameraPill) { lv_obj_set_hidden(navCameraPill,!showCam); }
    if(!show) return;
    char text[96];
    if(showLimit && navLimitLabel) {
        snprintf(text,sizeof(text),"%u",unsigned(safety.speedLimitKmh));
        setIfChanged(navLimitLabel,text);
        styleLimitSign(navLimitSign,safety);
    }
    if(showCam && navCameraLabel && navCameraPill) {
        uint32_t bg=0xB91C1C, border=0xFF453A;
        formatHazardPill(safety.hazardKind,safety.cameraMetres,false,text,sizeof(text),bg,border);
        bgColorIfChanged(navCameraPill,bg);
        lv_obj_set_style_border_color(navCameraPill,lv_color_hex(border),0);
        setIfChanged(navCameraLabel,text);
    }
    showFollowingTurn(navThen,trip,twoTurns);
    if(google) {
        const bool allowed=hasGoogleGuide && hudSettingsAllowNotification(googleGuide.app);
        const bool stale=allowed && millis()-googleGuideAt>120000;
        setIfChanged(navDistance,!allowed ? "Google Maps" : stale ? "Chỉ dẫn đã cũ" : (googleGuide.title[0] ? googleGuide.title : "Google Maps"));
        if(allowed && !stale) setStreet(navStreet,googleGuide.message[0] ? googleGuide.message : "",true);
        else setStreet(navStreet,"Chờ thông báo chỉ đường...",true);
        setIfChanged(navArrowIcon,LV_SYMBOL_GPS); setTurnIcon(navTurn,-1);
        bgColorIfChanged(navArrow,0x3FA2F5);
    } else if(tripInfo) {
        if(trip.maneuver==6 && trip.turnMetres<=30) strlcpy(text,"Đã đến nơi",sizeof(text));
        else formatDistance(text,sizeof(text),trip.turnMetres);
        setIfChanged(navDistance,text);
        setStreet(navStreet,trip.instruction,true);
        static const char* icons[]={LV_SYMBOL_UP,LV_SYMBOL_LEFT,LV_SYMBOL_RIGHT,LV_SYMBOL_LEFT,LV_SYMBOL_RIGHT,LV_SYMBOL_REFRESH,LV_SYMBOL_GPS};
        (void)icons; setTurnIcon(navTurn,trip.maneuver<TURN_KINDS ? trip.maneuver : 0);
        bgColorIfChanged(navArrow,0x45D483);
    }
    layoutNavCard(twoTurns);
    // Close to the turn: the card lights up.
    const bool soon=tripInfo && !google && trip.turnMetres<=100 && trip.maneuver!=6;
    lv_obj_set_style_outline_color(navCard,lv_color_hex(0x30D159),0);
    lv_obj_set_style_outline_width(navCard,soon ? 3 : 0,0);
    if(tripInfo && trip.simulating) {
        char left[24]; formatDistance(left,sizeof(left),trip.remainingMetres);
        if(trip.remainingMetres==0) strlcpy(text,"Chạy thử · Đã đến nơi",sizeof(text));
        else snprintf(text,sizeof(text),"Chạy thử · Còn %s",left);
    } else if(tripInfo && trip.etaMinute<1440 && clockValid) {
        const time_t local=time(nullptr)+utcOffset; tm d{}; gmtime_r(&local,&d);
        int minutes=int(trip.etaMinute)-(d.tm_hour*60+d.tm_min); if(minutes<0) minutes+=1440;
        char left[24]; formatDistance(left,sizeof(left),trip.remainingMetres);
        if(minutes>=60) snprintf(text,sizeof(text),"Đến %02u:%02u · %s · %dg%02d",unsigned(trip.etaMinute/60),unsigned(trip.etaMinute%60),left,minutes/60,minutes%60);
        else snprintf(text,sizeof(text),"Đến %02u:%02u · %s · %d phút",unsigned(trip.etaMinute/60),unsigned(trip.etaMinute%60),left,minutes);
    } else strlcpy(text,google ? "Đang dẫn đường bằng Google Maps" : "Đang dẫn đường",sizeof(text));
    setIfChanged(navEta,text);
    const int tenths=navStreamSpeedTenths();
    if(tenths>=0) snprintf(text,sizeof(text),"%d",(tenths+5)/10); else strlcpy(text,"--",sizeof(text));
    setIfChanged(navSpeed,text);
    const bool fast=hasSafety ? safety.overspeed : (tenths>600);
    bgColorIfChanged(navSpeedRing,fast ? 0xD70015 : 0x000000);     // white on red reads better than red digits
    const lv_font_t* speedFont=tenths>=995 ? &hud_font_vietnamese_24 : &hud_font_num_38;      // three digits
    if(lv_obj_get_style_text_font(navSpeed,LV_PART_MAIN)!=speedFont) lv_obj_set_style_text_font(navSpeed,speedFont,0);
    statusText(text,sizeof(text));
    setIfChanged(navStatus,text);
}
void cancelMapStop(lv_event_t*) { lv_obj_set_hidden(mapStopDialog,true); mapMenuAt=millis(); }
void confirmMapStop(lv_event_t*) {
    if(navStreamControl(6)) {
        mapStopPending=true; mapStopAt=millis(); mapMenuOpen=false;
        lv_obj_set_hidden(mapStopDialog,true);
    } else lv_label_set_text(mapStopMessage,"Chưa gửi được lệnh. Kiểm tra kết nối rồi thử lại.");
}
void askMapStop(lv_event_t*) {
    lv_label_set_text(mapStopMessage,"Kết thúc chuyến đi hiện tại?");
    lv_obj_set_hidden(mapStopDialog,false);
}
void updateMapPinch(uint32_t now);
void updateMapMotion(uint32_t now, bool modal) {
    const bool tracking = mapLive && mapVisibleMotion.speed && !mapPanMode && !mapPreviewActive && !modal;
    lv_obj_set_hidden(mapVehicleDot,!tracking || mapVisibleMotion.arrow);
    lv_obj_set_hidden(mapVehicleArrow,!tracking || !mapVisibleMotion.arrow);
    if (!tracking || currentPage != 2) return;
    if (now-mapLastShiftAt < 30) return;
    const int offset = mapVisibleMotion.offset(now-mapVisibleMotion.startedAt,mapScrollCorrection,now-mapScrollCorrectionAt);
    if (offset != mapScrollOffset || lv_obj_get_y(mapImage) != offset-mapVisibleMotion.marginY) {
        mapScrollOffset=offset;
        lv_obj_set_y(mapImage,offset-mapVisibleMotion.marginY);
        mapLastShiftAt=now;
        ++mapMotionShifts;
    }
    if (!mapScrollAtLimit && offset==mapVisibleMotion.marginY) {
        mapScrollAtLimit=true;
        ++mapMotionLimits;
    }
}
void updateMapChrome(uint32_t now) {
    if(!mapMenuButton || !mapSearchPanel) return;
    aiVoiceHistoryRead(mapHistoryState);
    if(mapHistoryAppliedRevision!=mapHistoryState.revision) {
        mapHistoryAppliedRevision=mapHistoryState.revision;
        mapTripActive=mapHistoryState.navigating;
        if(!mapTripActive && mapLive) clearMaps(true);
    }
    const bool modal=lv_obj_is_visible(mapSearchPanel) || (mapStopDialog && lv_obj_is_visible(mapStopDialog));
    if(mapMenuOpen && !mapPanMode && !mapDragging && uint32_t(now-mapMenuAt)>5000) mapMenuOpen=false;
    // Hand control needs the whole map: the dock hides and only the small "Xong" chip stays.
    const bool controls=mapTripActive && mapMenuOpen && !modal && !mapPanMode;
    const bool browsing=mapLive && mapPanMode && !modal;
    lv_obj_set_hidden(mapDoneButton,!browsing);
    lv_obj_set_hidden(mapZoomIn,!browsing);
    lv_obj_set_hidden(mapZoomOut,!browsing);
    lv_obj_set_hidden(mapTouchSurface,!mapLive);
    lv_obj_set_hidden(mapStaleLabel,!(mapLive && !modal && uint32_t(now-mapReceivedAt)>15000));
    setMapFullscreen(mapLive);
    lv_obj_set_hidden(mapControls,!controls);
    lv_obj_set_hidden(mapMenuButton,true);      // tapping the map opens the dock instead
    lv_obj_set_hidden(speedBox,true);           // speed lives in the bottom bar
    lv_obj_set_hidden(mapSearchButton,true);    // search is in the dock (trip) or the home mic
    updateNavOverlay(now);
    updateAncsNav(now);
    updateMapPinch(now);
    updateMapMotion(now,modal);
    if(mapMicLatched && uint32_t(now-mapMicStartedAt)>10000) { aiVoiceStop(); mapMicLatched=false; mapHomeRecording=false; }
    if(mapPreviewActive && !mapDragging && uint32_t(now-mapPreviewAt)>3000) { resetMapPreview(); mapDragFrame=0; }
    const bool home=!mapTripActive && !ancsNavActive && !modal;
    lv_obj_set_hidden(mapHomeUi.panel,!home);
    // Trip running but no frame yet (phone fetching GPS / drawing): say so instead of a blank page.
    if(mapTripActive && !mapLive && !modal) {
        lv_obj_set_hidden(lv_obj_get_parent(mapTitle),false);
        setIfChanged(mapTitle,"Đang chờ bản đồ");
        setIfChanged(mapBody,"iPhone đang lấy GPS và vẽ bản đồ...");
    }
    if(home || ancsNavActive) {
        lv_obj_set_hidden(mapSource,true); lv_obj_set_hidden(lv_obj_get_parent(mapTitle),true);
    }
    if(home) {
        const char* items[5]; for(int i=0;i<5;++i) items[i]=mapHistoryState.items[i];
        mapHomeUi.show(mapHistoryState.count,items,mapHistoryState.revision,mapHistoryState.connected,mapHomeRecording);
    }
    if(mapStopPending && uint32_t(now-mapStopAt)>5000) {
        mapStopPending=false;
        lv_label_set_text(mapStopMessage,"Chưa xác nhận kết thúc. Bạn muốn thử gửi lại?");
        lv_obj_set_hidden(mapStopDialog,false);
    }
}
// Map mic: hold to talk (send on release) or tap once to start and tap again to send.
// A quick tap used to cancel the request before the phone was ready, so nothing was searched.
bool mapMicPress(lv_obj_t* statusLabel) {
    if(mapMicLatched) { aiVoiceStop(); mapMicLatched=false; return false; }   // second tap: send
    mapMicPressedAt=millis();
    if(!aiVoiceStart(1)) { lv_label_set_text(statusLabel,"Chưa sẵn sàng. Kiểm tra HUD Connect."); return false; }
    mapMicStartedAt=millis();
    return true;
}
void mapMicRelease(lv_obj_t* statusLabel) {
    if(millis()-mapMicPressedAt<600) {    // quick tap: keep listening until the next tap
        mapMicLatched=true;
        lv_label_set_text(statusLabel,"Đang nghe... chạm mic lần nữa để tìm");
    } else aiVoiceStop();                  // held: send now
}
void onMapHomeMic(lv_event_t* event) {
    const auto code=lv_event_get_code(event);
    if(code==LV_EVENT_PRESSED) {
        const bool latchedBefore=mapMicLatched;
        mapHomeRecording=mapMicPress(mapHomeUi.heading);
        if(latchedBefore) { lv_obj_set_hidden(mapSearchPanel,false); mapSearchRevision=UINT32_MAX; }
    } else if(code==LV_EVENT_RELEASED && mapHomeRecording) {
        mapMicRelease(mapHomeUi.heading);
        if(!mapMicLatched) { mapHomeRecording=false; lv_obj_set_hidden(mapSearchPanel,false); mapSearchRevision=UINT32_MAX; }
    } else if((code==LV_EVENT_PRESS_LOST || code==LV_EVENT_INDEV_RESET) && mapHomeRecording && !mapMicLatched) {
        aiVoiceCancel(); mapHomeRecording=false;
    }
}
void onMapHistoryChoose(lv_event_t* event) {
    const auto index=uint8_t(reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
    if(aiVoiceHistoryControl(1,index)) {
        lv_obj_set_hidden(mapSearchPanel,false); mapSearchRevision=UINT32_MAX;
    } else lv_label_set_text(mapHomeUi.heading,"Chưa sẵn sàng. Hãy thử lại sau.");
}
void onMapQuickPoi(lv_event_t* event) {
    const auto index=uint8_t(reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
    if(aiVoiceQuickPoiControl(index)) {
        lv_obj_set_hidden(mapSearchPanel,false); mapSearchRevision=UINT32_MAX;
    } else lv_label_set_text(mapHomeUi.heading,"Chưa sẵn sàng. Hãy thử lại sau.");
}
void closeMapSearch(lv_event_t*) {
    aiVoiceDestinationControl(0);
    if(aiVoiceBusy()) aiVoiceCancel();
    lv_obj_set_hidden(mapSearchPanel,true); mapSearchRevision=UINT32_MAX;
}
void onMapSearchMic(lv_event_t* event) {
    const auto code=lv_event_get_code(event);
    static bool recording=false;
    if(code==LV_EVENT_PRESSED) {
        recording=mapMicPress(mapSearchStatus);
        if(recording) lv_label_set_text(mapSearchStatus,"Đang chuẩn bị mic...");
    } else if(code==LV_EVENT_RELEASED && recording) {
        mapMicRelease(mapSearchStatus);
        if(!mapMicLatched) recording=false;
    } else if((code==LV_EVENT_PRESS_LOST || code==LV_EVENT_INDEV_RESET) && recording && !mapMicLatched) { aiVoiceCancel(); recording=false; }
}
void onMapSearchChoose(lv_event_t* event) {
    const int index=reinterpret_cast<intptr_t>(lv_event_get_user_data(event));
    if(aiVoiceDestinationControl(1,index)) lv_label_set_text(mapSearchStatus,"Đang tính tuyến...");
    else lv_label_set_text(mapSearchStatus,"Chưa gửi được lựa chọn. Hãy thử lại.");
}
void onMapSearchStart(lv_event_t*) {
    if(aiVoiceDestinationControl(2)) { lv_obj_set_hidden(mapSearchPanel,true); mapSearchRevision=UINT32_MAX; }
}
// Latest recognized speech for the map search panel (copied in companionUiTick).
void refreshMapSearch() {
    if(!mapSearchPanel || lv_obj_is_hidden(mapSearchPanel)) return;
    aiVoiceDestinationRead(mapSearchState);
    char voiceStatus[128]; aiVoiceReadStatus(voiceStatus);
    const char* message=mapSearchState.status[0] ? mapSearchState.status : voiceStatus;
    const char* items[5]; for(int i=0;i<5;++i) items[i]=mapSearchState.items[i];
    mapSearchUi.show(mapSearchState.phase,message[0] ? message : "Giữ mic rồi nói địa điểm",
        mapSearchState.count,items,lv_obj_get_width(mapSearchPanel),lv_obj_get_height(mapSearchPanel),mapSearchState.session,
        heardQuestion);

}
void onMapTouch(lv_event_t* event) {
    if(!mapLive) return;
    auto input=lv_indev_active();
    if(!input) return;
    const auto code=lv_event_get_code(event);
    // Hold still for 3 s anywhere on the map: end the trip (ring fills after 0.5 s).
    if(code==LV_EVENT_PRESSED) {
        // Not while hand-controlling the map: a resting finger must never end the trip.
        mapHoldArmed=mapTripActive && !mapPinch.active && !mapPanMode; mapHoldFired=false;
        mapHoldStart=millis(); lv_indev_get_point(input,&mapHoldPoint);
    } else if(code==LV_EVENT_PRESSING && mapHoldArmed) {
        lv_point_t point; lv_indev_get_point(input,&point);
        const uint32_t held=millis()-mapHoldStart;
        if(abs(point.x-mapHoldPoint.x)>20 || abs(point.y-mapHoldPoint.y)>20 || mapPinch.active) {
            mapHoldArmed=false; lv_obj_set_hidden(mapHoldRing,true);
        } else if(held>=3000) {
            mapHoldArmed=false; mapHoldFired=true; lv_obj_set_hidden(mapHoldRing,true);
            endTripFromHold();
        } else if(held>500) {
            lv_arc_set_value(mapHoldArc,int((held-500)*100/2500));
            if(lv_obj_is_hidden(mapHoldRing)) { lv_obj_set_hidden(mapHoldRing,false); lv_obj_move_foreground(mapHoldRing); }
        }
    } else if(code==LV_EVENT_RELEASED || code==LV_EVENT_PRESS_LOST || code==LV_EVENT_INDEV_RESET) {
        mapHoldArmed=false; lv_obj_set_hidden(mapHoldRing,true);
    }
    // Short tap (not a hold): show/hide the dock.
    if(code==LV_EVENT_SHORT_CLICKED && !mapPanMode && !mapHoldFired) { onMapMenu(nullptr); return; }
    if(!mapPanMode) return;
    mapMenuAt=millis();
    // Drags accumulate until the phone's re-centred frame arrives: the offset is always
    // measured from the frame on screen, so repeated drags never snap back.
    static lv_point_t dragBase{};
    if(code==LV_EVENT_PRESSED) {
        lv_indev_get_point(input,&mapDragStart); mapDragging=true;
        if(!mapPreviewActive || !mapDragFrame) { dragBase={-mapVisibleMotion.marginX,-mapVisibleMotion.marginY}; mapDragFrame=navStreamDisplayedFrame(); }
        else dragBase={lv_obj_get_x(mapImage),lv_obj_get_y(mapImage)};
    }
    else if(code==LV_EVENT_PRESSING && mapDragging && !mapPinch.active) {
        // Move the frame with the finger now; the phone's re-centred frame follows.
        lv_point_t point; lv_indev_get_point(input,&point);
        lv_obj_set_pos(mapImage,dragBase.x+point.x-mapDragStart.x,dragBase.y+point.y-mapDragStart.y);
        mapPreviewActive=true; mapPreviewAt=millis();
    }
    else if(code==LV_EVENT_PRESS_LOST || code==LV_EVENT_INDEV_RESET) { mapDragging=false; }
    else if(code==LV_EVENT_RELEASED && mapDragging) {
        mapDragging=false;
        // The map fills the screen 1:1, so a drag in pixels is a drag in map pixels.
        const int dx=constrain(lv_obj_get_x(mapImage)+mapVisibleMotion.marginX,-int(MAP_W),int(MAP_W));
        const int dy=constrain(lv_obj_get_y(mapImage)+mapVisibleMotion.marginY,-int(MAP_H),int(MAP_H));
        if(abs(dx)>=10 || abs(dy)>=10) navStreamControl(4,dx,dy,mapDragFrame);
    }
}

// Pinch/rotate preview and, when the fingers lift, one command to the phone.
void updateMapPinch(uint32_t now) {
    if(mapPinch.active) {
        const int ox=lv_obj_get_x(mapImage), oy=lv_obj_get_y(mapImage);
        lv_image_set_pivot(mapImage,MAP_W/2-ox,MAP_H/2-oy);   // around the screen centre
        lv_image_set_scale(mapImage,uint32_t(256*mapPinch.scale));
        lv_image_set_rotation(mapImage,int(mapPinch.angle*10));
        mapPreviewActive=true; mapPreviewAt=now;
        if(!mapDragFrame) mapDragFrame=navStreamDisplayedFrame();
    }
    if(!mapPinch.ended) return;
    mapPinch.ended=false;
    const int scale=int(mapPinch.scale*100+0.5f), angle=int(mapPinch.angle+(mapPinch.angle>=0 ? 0.5f : -0.5f));
    if(abs(scale-100)<5 && abs(angle)<4) { lv_image_set_scale(mapImage,LV_SCALE_NONE); lv_image_set_rotation(mapImage,0); return; }
    navStreamControl(7,scale,angle,mapDragFrame ? mapDragFrame : navStreamDisplayedFrame());
}

}  // namespace hud_ui
