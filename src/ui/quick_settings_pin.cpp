#include "../companion_ui_internal.h"
#include "transition.h"

namespace hud_ui {
lv_obj_t* pillButton(lv_obj_t* parent,int x,int y,int w,int h,const char* icon,const char* text,uint32_t fill) {
    auto button=lv_button_create(parent);
    lv_obj_set_pos(button,x,y); lv_obj_set_size(button,w,h);
    lv_obj_set_style_radius(button,h/2,0); lv_obj_set_style_shadow_width(button,0,0);
    lv_obj_set_style_bg_color(button,lv_color_hex(fill),0);
    lv_obj_set_style_pad_all(button,0,0);
    lv_obj_set_flex_flow(button,LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(button,LV_FLEX_ALIGN_CENTER,LV_FLEX_ALIGN_CENTER,LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(button,8,0);
    if(icon) {
        auto i=lv_label_create(button); lv_label_set_text(i,icon);
        lv_obj_set_style_text_font(i,&lv_font_montserrat_18,0); lv_obj_set_style_text_color(i,lv_color_hex(WHITE),0);
    }
    auto t=lv_label_create(button); lv_label_set_text(t,text);
    lv_obj_set_style_text_font(t,textFont,0); lv_obj_set_style_text_color(t,lv_color_hex(WHITE),0);
    return button;
}
// ---------------- Device information ----------------
const char* const INFO_LABELS[INFO_ROWS] = {
    "#Chip", "Mẫu chip", "CPU", "Nhiệt độ chip", "Đã chạy",
    "#Bộ nhớ", "Chương trình", "RAM trống", "PSRAM trống", "Ảnh nền", "Cài đặt (NVS)",
    "#Pin", "Pin", "Điện áp",
    "#Kết nối", "iPhone", "Bluetooth MAC",
    "#Phần mềm", "Firmware", "ESP-IDF / LVGL"};

void formatBytes(char* out, size_t size, size_t bytes) {
    if (bytes >= 1024 * 1024) snprintf(out, size, "%u,%u MB", unsigned(bytes / 1048576), unsigned(bytes % 1048576 * 10 / 1048576));
    else snprintf(out, size, "%u KB", unsigned((bytes + 512) / 1024));
}

// Reads through the whole program (over 200 ms), so once while starting; it cannot change.
static size_t programSize() { static const size_t size = ESP.getSketchSize(); return size; }

void refreshInfoPanel() {
    char a[24], b[24], v[64];
    auto set = [&](int row, const char* text) { if (infoValues[row]) setIfChanged(infoValues[row], text); };
    snprintf(v, sizeof(v), "%s rev %u", ESP.getChipModel(), unsigned(ESP.getChipRevision())); set(1, v);
    snprintf(v, sizeof(v), "%u nhân · %u MHz", unsigned(ESP.getChipCores()), unsigned(ESP.getCpuFreqMHz())); set(2, v);
    snprintf(v, sizeof(v), "%.0f °C", temperatureRead()); set(3, v);
    const uint32_t up = millis() / 1000;
    if (up >= 3600) snprintf(v, sizeof(v), "%u giờ %u phút", unsigned(up / 3600), unsigned(up / 60 % 60));
    else snprintf(v, sizeof(v), "%u phút %u giây", unsigned(up / 60), unsigned(up % 60));
    set(4, v);
    const size_t sketch = programSize(), slot = sketch + ESP.getFreeSketchSpace();
    formatBytes(a, sizeof(a), sketch); formatBytes(b, sizeof(b), slot);
    snprintf(v, sizeof(v), "%s / %s (%u%%)", a, b, unsigned(slot ? sketch * 100 / slot : 0)); set(6, v);
    formatBytes(a, sizeof(a), ESP.getFreeHeap()); formatBytes(b, sizeof(b), ESP.getHeapSize());
    snprintf(v, sizeof(v), "%s / %s", a, b); set(7, v);
    formatBytes(a, sizeof(a), ESP.getFreePsram()); formatBytes(b, sizeof(b), ESP.getPsramSize());
    snprintf(v, sizeof(v), "%s / %s", a, b); set(8, v);
    size_t used = 0, total = 0;
    if (wallpaperStorage(used, total)) {
        formatBytes(a, sizeof(a), total - used); formatBytes(b, sizeof(b), total);
        snprintf(v, sizeof(v), "trống %s / %s", a, b);
    } else strlcpy(v, "chưa sẵn sàng", sizeof(v));
    set(9, v);
    nvs_stats_t nvs{};
    if (nvs_get_stats(nullptr, &nvs) == ESP_OK)
        snprintf(v, sizeof(v), "%u / %u ô trống", unsigned(nvs.free_entries), unsigned(nvs.total_entries));
    else strlcpy(v, "--", sizeof(v));
    set(10, v);
    const BatteryStatus bat = batteryRead();
    if (bat.percent >= 0) snprintf(v, sizeof(v), "%d%% · %d mV%s", bat.percent, bat.millivolts,
        bat.chargingEstimated ? " · sạc?" : bat.usbHost ? " · USB" : "");
    else if (bat.present) strlcpy(v, "Đang đo pin...", sizeof(v));
    else strlcpy(v, bat.usbHost ? "USB · chưa thấy pin" : "Chưa thấy pin", sizeof(v));
    set(12, v);
    set(15, !phoneLinkEnabled() ? "BLE đang tắt" : linkSecured ? "Đã kết nối" : "Chưa kết nối");
    set(16, NimBLEDevice::getAddress().toString().c_str());
    set(18, __DATE__ " " __TIME__);
    snprintf(v, sizeof(v), "%s / %d.%d.%d", esp_get_idf_version(), LVGL_VERSION_MAJOR, LVGL_VERSION_MINOR, LVGL_VERSION_PATCH);
    set(19, v);
}

volatile int pendingInfo = 0;
static bool infoFromMenu = false, qsFromMenu = false;
static lv_obj_t* qsBack = nullptr;
void closeInfoPanel() { pendingInfo = -1; }

void onInfoGesture(lv_event_t*) {
    auto input = lv_indev_active();
    if (!input || lv_indev_get_gesture_dir(input) != LV_DIR_RIGHT) return;
    lv_indev_wait_release(input);
    closeInfoPanel();
}

void openInfoPanel() {
    if (qsPanel) lv_obj_set_hidden(qsPanel, true);
    refreshInfoPanel(); infoRefreshedAt = millis();
    { char line[32]; statusText(line, sizeof(line)); lv_label_set_text(infoStatus, line); }
    lv_obj_scroll_to_y(infoList, 0, LV_ANIM_OFF);
    lv_obj_set_hidden(infoPanel, false);
    lv_obj_move_foreground(infoPanel);
}

static lv_obj_t* backArrow(lv_obj_t* panel, lv_event_cb_t action) {
    auto button = box(panel, 0, 0, 64, 32, BG); lv_obj_set_style_bg_opa(button, LV_OPA_TRANSP, 0);
    lv_obj_add_flag(button, LV_OBJ_FLAG_CLICKABLE); lv_obj_add_event_cb(button, action, LV_EVENT_CLICKED, nullptr);
    label(button, 12, 6, 30, LV_SYMBOL_LEFT, CYAN, &lv_font_montserrat_18);
    return button;
}

void buildInfoPanel() {
    programSize();
    infoPanel = box(lv_layer_top(), 0, 0, 320, 240, BG);
    lv_obj_set_style_radius(infoPanel, 0, 0);
    lv_obj_set_gesture_bubble(infoPanel, false);
    lv_obj_add_flag(infoPanel, LV_OBJ_FLAG_CLICKABLE);
    // Back: the arrow, or swipe right anywhere.
    backArrow(infoPanel, [](lv_event_t*) { closeInfoPanel(); });
    infoStatus = label(infoPanel, 150, 8, 160, "", WHITE, &hud_font_vietnamese_14);
    lv_obj_set_style_text_align(infoStatus, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_add_event_cb(infoPanel, onInfoGesture, LV_EVENT_GESTURE, nullptr);
    infoList = box(infoPanel, 6, 32, 308, 206, BG);
    lv_obj_set_event_bubble(infoList,false); // a scroll state on the parents redraws the whole screen
    lv_obj_set_scrollable(infoList, true); lv_obj_set_scroll_dir(infoList, LV_DIR_VER);
    lv_obj_set_gesture_bubble(infoList, false);
    lv_obj_add_event_cb(infoList, onInfoGesture, LV_EVENT_GESTURE, nullptr);
    // Plain lines without section titles, what the owner looks for first on top.
    static const uint8_t order[] = {12, 15, 18, 4, 3, 9, 7, 8, 6, 10, 1, 2, 16, 19};
    int y = 0;
    for (auto& value : infoValues) value = nullptr;
    for (const uint8_t i : order) {
        label(infoList, 4, y, 124, INFO_LABELS[i], MUTED, &hud_font_vietnamese_14);
        infoValues[i] = label(infoList, 124, y, 170, "", WHITE, &hud_font_vietnamese_14);
        lv_obj_set_style_text_align(infoValues[i], LV_TEXT_ALIGN_RIGHT, 0);
        lv_label_set_long_mode(infoValues[i], LV_LABEL_LONG_MODE_DOTS); lv_obj_set_height(infoValues[i], 20);
        y += 22;
    }
    lv_obj_set_hidden(infoPanel, true);
}

void updateInfoPanel(uint32_t now) {
    if (!infoPanel || lv_obj_is_hidden(infoPanel)) return;
    if (hudLocked()) { lv_obj_set_hidden(infoPanel, true); return; }
    if (int32_t(now - infoRefreshedAt) >= 1000 && !transitionActive()) { infoRefreshedAt = now; refreshInfoPanel(); }
}

// ---------------- Quick settings ----------------
static lv_obj_t* qsBars[2];
void refreshQuickSettings() {
    if(!qsPanel) return;
    const auto& hw=hudHardwareSettingsGet();
    if(hudAutoBrightness()) lv_label_set_text_fmt(qsBrightValue,"Tự động · %u%%",unsigned(autoBrightnessLevel()));
    else lv_label_set_text_fmt(qsBrightValue,"Sáng · %u%%",unsigned(hw.brightness));
    lv_bar_set_value(qsBars[0],hudAutoBrightness() ? autoBrightnessLevel() : hw.brightness,LV_ANIM_OFF);
    lv_bar_set_value(qsBars[1],hw.speakerVolume,LV_ANIM_OFF);
    for(auto bar : qsBars) {
        lv_obj_set_style_bg_color(bar,lv_color_hex(PANEL),LV_PART_MAIN);
        lv_obj_set_style_bg_color(bar,lv_color_hex(hudSettingsGet().theme>=4 ? 0xC8CCD0 : 0x48484C),LV_PART_INDICATOR);
    }
    lv_obj_set_style_text_color(qsBrightValue,lv_color_hex(hudAutoBrightness() ? CYAN : WHITE),0);
    if(hw.speakerVolume) lv_label_set_text_fmt(qsVolumeValue,"Loa · %u%%",unsigned(hw.speakerVolume));
    else lv_label_set_text(qsVolumeValue,"Loa tắt");
    const uint16_t t=hudSettingsGet().timeoutSeconds;
    char timeout[24];
    if(!t) strlcpy(timeout,"Luôn sáng",sizeof(timeout));
    else if(t<60) snprintf(timeout,sizeof(timeout),"%u giây",unsigned(t));
    else snprintf(timeout,sizeof(timeout),"%u phút",unsigned(t/60));
    lv_label_set_text(qsTileValues[0],timeout);
    lv_label_set_text(qsTileValues[1],quietNotices ? "Im lặng" : "Bật");
    lv_label_set_text(qsTileValues[2],!phoneLinkEnabled() ? "Đã tắt" : linkSecured ? "iPhone" : "Đang chờ");
    const bool on[]={false,!quietNotices,phoneLinkEnabled()};
    for(int i=0;i<3;++i) {
        lv_obj_set_style_bg_color(qsTiles[i],lv_color_hex(on[i] ? CYAN : PANEL),0);
        const uint32_t ink=on[i] ? BG : WHITE;
        lv_obj_set_style_text_color(lv_obj_get_child(qsTiles[i],0),lv_color_hex(on[i] ? BG : MUTED),0);
        lv_obj_set_style_text_color(qsTileValues[i],lv_color_hex(ink),0);
    }
}
void onQuickSetting(lv_event_t* event) {
    const int action=int(reinterpret_cast<intptr_t>(lv_event_get_user_data(event)));
    if(action<=3) {
        HudHardwareSettings hw=hudHardwareSettingsGet();
        // Manual +/- leaves automatic mode, starting from the level shown now.
        if(action<=1 && hudAutoBrightness()) { hw.brightness=autoBrightnessLevel(); hudSetAutoBrightness(false); }
        if(action==0) hw.brightness=uint8_t(std::max(10,int(hw.brightness)-10));
        if(action==1) hw.brightness=uint8_t(std::min(100,int(hw.brightness)+10));
        if(action==2) hw.speakerVolume=uint8_t(std::max(0,int(hw.speakerVolume)-10));
        if(action==3) hw.speakerVolume=uint8_t(std::min(100,int(hw.speakerVolume)+10));
        hudHardwareSettingsApply(hw);
    } else if(action==4) {
        HudSettings settings=hudSettingsGet();
        size_t index=0; while(index<6 && QS_TIMEOUTS[index]!=settings.timeoutSeconds) ++index;
        settings.timeoutSeconds=QS_TIMEOUTS[(index+1)%6];
        hudSettingsApply(settings);
    } else if(action==5) quietNotices=!quietNotices;
    else if(action==6) {
        // Without Bluetooth the HUD locks itself, so switching it off takes a second tap.
        static uint32_t askedAt=0;
        if(phoneLinkEnabled() && (!askedAt || millis()-askedAt>3000)) {
            askedAt=millis()|1; lv_label_set_text(qsTileValues[2],"Tắt?"); return;
        }
        askedAt=0; phoneLinkSetEnabled(!phoneLinkEnabled());
    }
    else if(action==7) hudSetAutoBrightness(!hudAutoBrightness());
    else if(action==8) { pendingInfo=1; return; }
    else if(action==9) {
        static const uint8_t faces[]={0,2,5,6,8,9};
        HudSettings settings=hudSettingsGet();
        size_t index=0; while(index<sizeof(faces) && faces[index]!=settings.face) ++index;
        settings.face=faces[(index+1)%sizeof(faces)];
        hudSettingsApply(settings);
    } else if(action==10) {
        HudSettings settings=hudSettingsGet();
        settings.theme=uint8_t((settings.theme+1)%8);
        hudSettingsApply(settings);
    }
    refreshQuickSettings();
}
lv_obj_t* qsButton(lv_obj_t* parent,int x,int y,const char* text,int action) {
    auto button=lv_button_create(parent);
    lv_obj_set_pos(button,x,y); lv_obj_set_size(button,64,46);
    lv_obj_set_style_radius(button,23,0); flatButton(button);
    lv_obj_set_style_bg_opa(button,LV_OPA_TRANSP,0);
    auto caption=label(button,0,0,40,text,WHITE,&lv_font_montserrat_22);
    lv_obj_set_style_text_align(caption,LV_TEXT_ALIGN_CENTER,0); lv_obj_center(caption);
    lv_obj_add_event_cb(button,onQuickSetting,LV_EVENT_CLICKED,reinterpret_cast<void*>(intptr_t(action)));
    return button;
}
void buildQuickSettings() {
    qsPanel=box(lv_layer_top(),0,0,320,240,BG);
    lv_obj_set_style_radius(qsPanel,0,0);
    lv_obj_set_style_bg_opa(qsPanel,LV_OPA_COVER,0);
    lv_obj_set_gesture_bubble(qsPanel,false);
    qsStatus=label(qsPanel,60,3,200,"",WHITE);
    lv_obj_set_style_text_align(qsStatus,LV_TEXT_ALIGN_CENTER,0);
    // Brightness and volume: wide pills that fill up, - and + at the ends.
    lv_obj_t** values[]={&qsBrightValue,&qsVolumeValue};
    for(int r=0;r<2;++r) {
        auto bar=qsBars[r]=lv_bar_create(qsPanel);
        lv_obj_set_pos(bar,10,31+r*51); lv_obj_set_size(bar,300,46); lv_bar_set_range(bar,0,100);
        for(auto part : {LV_PART_MAIN,LV_PART_INDICATOR}) {
            lv_obj_set_style_bg_opa(bar,LV_OPA_COVER,part); lv_obj_set_style_radius(bar,23,part);
        }
        qsButton(bar,0,0,LV_SYMBOL_MINUS,r*2);
        if(r==0) { // tapping the middle of the brightness row toggles automatic mode
            auto middle=box(bar,84,0,132,46,PANEL); touchExact(middle);
            lv_obj_set_style_bg_opa(middle,LV_OPA_TRANSP,0);
            lv_obj_add_flag(middle,LV_OBJ_FLAG_CLICKABLE);
            lv_obj_add_event_cb(middle,onQuickSetting,LV_EVENT_CLICKED,reinterpret_cast<void*>(intptr_t(7)));
        }
        *values[r]=label(bar,62,10,176,"--",WHITE,textFont);
        lv_obj_set_style_text_align(*values[r],LV_TEXT_ALIGN_CENTER,0);
        qsButton(bar,236,0,LV_SYMBOL_PLUS,r*2+1);
    }
    const char* tiles[]={"Tự tắt","Thông báo","Bluetooth"};
    for(int i=0;i<3;++i) {
        qsTiles[i]=box(qsPanel,10+i*102,133,96,50,BUTTON);
        lv_obj_set_style_radius(qsTiles[i],22,0);
        lv_obj_add_flag(qsTiles[i],LV_OBJ_FLAG_CLICKABLE);
        label(qsTiles[i],4,4,88,tiles[i],MUTED,&hud_font_vietnamese_14);
        qsTileValues[i]=label(qsTiles[i],4,22,88,"",WHITE,textFont);
        for(auto text : {lv_obj_get_child(qsTiles[i],0),qsTileValues[i]}) lv_obj_set_style_text_align(text,LV_TEXT_ALIGN_CENTER,0);
        lv_label_set_long_mode(qsTileValues[i],LV_LABEL_LONG_MODE_DOTS); lv_obj_set_height(qsTileValues[i],25);
        lv_obj_add_event_cb(qsTiles[i],onQuickSetting,LV_EVENT_CLICKED,reinterpret_cast<void*>(intptr_t(4+i)));
    }
    // Bottom row: standalone face/theme controls (usable without the iPhone app) + device info.
    auto faceBtn=pillButton(qsPanel,10,188,96,46,nullptr,"Mặt",PANEL);
    lv_obj_add_event_cb(faceBtn,onQuickSetting,LV_EVENT_CLICKED,reinterpret_cast<void*>(intptr_t(9)));
    auto themeBtn=pillButton(qsPanel,112,188,96,46,nullptr,"Màu",PANEL);
    lv_obj_add_event_cb(themeBtn,onQuickSetting,LV_EVENT_CLICKED,reinterpret_cast<void*>(intptr_t(10)));
    auto swatch=box(themeBtn,0,0,18,18,CYAN);            // shows the colour in use
    lv_obj_set_style_radius(swatch,LV_RADIUS_CIRCLE,0); lv_obj_remove_flag(swatch,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_move_to_index(swatch,0);
    auto info=pillButton(qsPanel,214,188,96,46,LV_SYMBOL_SETTINGS,"Info",PANEL);
    lv_obj_add_event_cb(info,onQuickSetting,LV_EVENT_CLICKED,reinterpret_cast<void*>(intptr_t(8)));
    qsBack=backArrow(qsPanel,[](lv_event_t*) { pendingQs=-1; });
    lv_obj_set_hidden(qsPanel,true);
}
static void showQuickSettings(int) {
    hidePopup(); refreshQuickSettings();
    char line[32]; statusText(line,sizeof(line)); lv_label_set_text(qsStatus,line);
    lv_obj_set_hidden(infoPanel,true); lv_obj_set_hidden(qsBack,!qsFromMenu);
    lv_obj_set_hidden(qsPanel,false); lv_obj_move_foreground(qsPanel);
}
// Pulled down from the top edge the panel comes from there; opened as an app it slides like one.
void applyPendingQuickSettings() {
    if(const int info=pendingInfo) {
        pendingInfo=0;
        if(info>0) { infoFromMenu=info==2; transitionStart(Motion::NextPage,[](int) { hidePopup(); openInfoPanel(); },0); }
        else if(lv_obj_is_visible(infoPanel)) {
            if(infoFromMenu) transitionStart(Motion::PreviousPage,[](int) { lv_obj_set_hidden(infoPanel,true); },0);
            else transitionStart(Motion::PreviousPage,showQuickSettings,0);
        }
        return;
    }
    const int request=pendingQs; pendingQs=0;
    if(!request || !qsPanel) return;
    if(request>0) { qsFromMenu=request==2; transitionStart(qsFromMenu ? Motion::NextPage : Motion::RevealDown,showQuickSettings,0); }
    else if(!lv_obj_is_hidden(qsPanel))
        transitionStart(qsFromMenu ? Motion::PreviousPage : Motion::RevealUp,[](int) { lv_obj_set_hidden(qsPanel,true); },0);
}
// Classifies quick-settings contacts. Returns true when the contact belongs to it.
// A contact that starts in the top 48 px stays a normal touch (so nearby buttons
// still work) until it clearly drags down; then the pending press is cancelled
// and the drag belongs to quick settings.
bool quickSettingsTouch(bool down,int x,int y,bool starting,bool wakeOnly) {
    static bool tracking=false,swallow=false,claimed=false; static int startX=0,startY=0;
    const bool open=qsPanel && !lv_obj_is_hidden(qsPanel);
    if(starting) {
        startX=x; startY=y; swallow=claimed=false;
        // Not on the AI page: there swipe-down from the top closes AI.
        tracking=!open && !wakeOnly && y<=QS_EDGE && currentPage!=AI_PAGE &&
            !(pairingPanel && lv_obj_is_visible(pairingPanel)) && !(pinPanel && lv_obj_is_visible(pinPanel)) && !(infoPanel && lv_obj_is_visible(infoPanel));
    }
    if(tracking) {
        const int dx=x-startX, dy=y-startY;
        if(!down) { tracking=false; return false; }
        // Not a downward drag. Once its press was taken away the rest of it stays ours.
        if(dy<-6 || abs(dx)>dy+10) { tracking=false; swallow=claimed; return claimed; }
        if(dy>=QS_CLAIM) {
            claimed=true;
            if(auto input=lv_indev_active()) lv_indev_reset(input,nullptr);   // no click on what was under the finger
            if(dy>=QS_OPEN) { pendingQs=1; tracking=false; swallow=true; }
            return true;
        }
        return false;
    }
    if(swallow) { if(!down) swallow=false; return true; }
    if(open) {
        // Sideways only where there is no slider to drag.
        const bool back=qsFromMenu && (startY<32 || startY>=133) && x-startX>=50 && abs(y-startY)*2<x-startX;
        if(down && (startY-y>=40 || back)) { pendingQs=-1; swallow=true; if(auto input=lv_indev_active()) lv_indev_reset(input,nullptr); return true; }
        return false;   // buttons and tiles get normal LVGL presses
    }
    return false;
}

void refreshPinPanel(const char* hint) {
    char dots[16] = {};
    for (int i = 0; i < 4; ++i) strlcat(dots, i < int(strlen(pinTyped)) ? "* " : "- ", sizeof(dots));
    lv_label_set_text(pinDots, dots);
    if (hint) lv_label_set_text(pinHint, hint);
}

void showPinPanel() {
    pinTyped[0] = 0;
    const bool locked = pinLockedUntil && int32_t(pinLockedUntil - millis()) > 0;
    refreshPinPanel(locked ? "Nhập sai nhiều lần. Thử lại sau 5 phút." :
                    pinForUnlock ? "Nhập mã PIN chủ xe để mở khóa HUD." : "iPhone lạ đang xin kết nối. Nhập mã PIN chủ xe.");
    lv_obj_set_hidden(pinPanel, false);
    lv_obj_move_foreground(pinPanel);
}

void onPinKey(lv_event_t* event) {
    const int key = int(reinterpret_cast<intptr_t>(lv_event_get_user_data(event)));
    if (pinLockedUntil && int32_t(pinLockedUntil - millis()) > 0) { refreshPinPanel("Nhập sai nhiều lần. Thử lại sau 5 phút."); return; }
    const size_t n = strlen(pinTyped);
    if (key == 10) { lv_obj_set_hidden(pinPanel, true); pinTyped[0] = 0; pinForUnlock = false; return; }   // Hủy
    if (key == 11) { if (n) pinTyped[n - 1] = 0; refreshPinPanel(); return; }        // Xóa
    if (n >= 4) return;
    pinTyped[n] = char('0' + key); pinTyped[n + 1] = 0;
    refreshPinPanel();
    if (n + 1 < 4) return;
    if (hudOwnerPinMatches(pinTyped) && pinForUnlock) {
        pinFailures = 0; pinForUnlock = false; pinUnlocked = true; pinTyped[0] = 0;
        lv_obj_set_hidden(pinPanel, true); lv_obj_set_hidden(lockSheet, true);
        showPage(currentPage);
        return;
    }
    if (hudOwnerPinMatches(pinTyped)) {
        pinFailures = 0;
        pairUnlockedUntil = (millis() + 180000) | 1;
        lv_obj_set_hidden(pinPanel, true);
        if (pendingPasskeyValid) {
            lv_label_set_text_fmt(pairingCode, "%06u", unsigned(pendingPasskey));
            lv_obj_set_hidden(pairingPanel, false);
        }
        pinTyped[0] = 0;
        return;
    }
    pinTyped[0] = 0;
    if (++pinFailures >= 5) { pinFailures = 0; pinLockedUntil = (millis() + 300000) | 1; refreshPinPanel("Nhập sai nhiều lần. Thử lại sau 5 phút."); }
    else { char text[64]; snprintf(text, sizeof(text), "Sai mã PIN. Còn %u lần thử.", unsigned(5 - pinFailures)); refreshPinPanel(text); }
}

void buildPinPanel() {
    pinPanel = box(lv_layer_top(), 0, 0, 320, 240, BG);
    lv_obj_set_style_radius(pinPanel, 0, 0);
    lv_obj_set_gesture_bubble(pinPanel, false);
    lv_obj_add_flag(pinPanel, LV_OBJ_FLAG_CLICKABLE); // swallow touches meant for the pages below
    label(pinPanel, 8, 2, 126, "Mã PIN", CYAN);
    pinHint = label(pinPanel, 8, 30, 126, "", MUTED, &hud_font_vietnamese_14);
    lv_label_set_long_mode(pinHint, LV_LABEL_LONG_MODE_WRAP);
    pinDots = label(pinPanel, 8, 110, 126, "", WHITE, &lv_font_montserrat_34);
    label(pinPanel, 8, 154, 126, "Quên mã: xóa trong app HUD Connect", MUTED, &hud_font_vietnamese_14);
    // 3x4 keypad on the right: 1-9, Hủy, 0, Xóa
    const char* caps[] = {"1","2","3","4","5","6","7","8","9","Hủy","0",LV_SYMBOL_BACKSPACE};
    const int keys[] = {1,2,3,4,5,6,7,8,9,10,0,11};
    for (int i = 0; i < 12; ++i) {
        auto button = lv_button_create(pinPanel);
        lv_obj_set_pos(button, 140 + (i % 3) * 60, 6 + (i / 3) * 58);
        lv_obj_set_size(button, 56, 54);
        if (i == 9) touchExact(button);
        lv_obj_set_style_radius(button, 27, 0); flatButton(button);
        lv_obj_set_style_bg_color(button, lv_color_hex(PANEL), 0);
        auto caption = label(button, 0, 0, 56, caps[i], WHITE, i == 9 ? &hud_font_vietnamese_14 : i == 11 ? &lv_font_montserrat_22 : &hud_font_vietnamese_24);
        lv_obj_set_style_text_align(caption, LV_TEXT_ALIGN_CENTER, 0); lv_obj_center(caption);
        lv_obj_add_event_cb(button, onPinKey, LV_EVENT_CLICKED, reinterpret_cast<void*>(intptr_t(keys[i])));
    }
    lv_obj_set_hidden(pinPanel, true);
}

void onLockPin(lv_event_t*) {
    lv_obj_set_hidden(lockSheet, true);
    pinForUnlock = true;
    showPinPanel();
}

void buildLockSheet() {
    lockSheet = box(lv_layer_top(), 0, 0, 320, 240, BG);
    lv_obj_set_style_radius(lockSheet, 0, 0);
    lv_obj_set_gesture_bubble(lockSheet, false);
    lv_obj_add_flag(lockSheet, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(lockSheet, [](lv_event_t*) { lv_obj_set_hidden(lockSheet, true); }, LV_EVENT_CLICKED, nullptr);
    auto icon = label(lockSheet, 0, 22, 320, LV_SYMBOL_BLUETOOTH, CYAN, &lv_font_montserrat_34);
    lv_obj_set_style_text_align(icon, LV_TEXT_ALIGN_CENTER, 0);
    auto title = label(lockSheet, 0, 70, 320, "HUD đã khóa", WHITE, &hud_font_vietnamese_24);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    auto body = label(lockSheet, 20, 104, 280, "Mở bằng iPhone của bạn: bật Bluetooth và HUD Connect, HUD sẽ tự mở.", MUTED, &hud_font_vietnamese_14);
    lv_obj_set_style_text_align(body, LV_TEXT_ALIGN_CENTER, 0);
    lockPinButton = lv_button_create(lockSheet);
    lv_obj_set_pos(lockPinButton, 40, 156); lv_obj_set_size(lockPinButton, 240, 60);
    lv_obj_set_style_radius(lockPinButton, 30, 0); lv_obj_set_style_shadow_width(lockPinButton, 0, 0);
    lv_obj_set_style_bg_color(lockPinButton, lv_color_hex(CYAN), 0);
    auto caption = label(lockPinButton, 0, 0, 230, "Nhập mã PIN", BG, &hud_font_vietnamese_24);
    lv_obj_set_style_text_align(caption, LV_TEXT_ALIGN_CENTER, 0); lv_obj_center(caption);
    lv_obj_add_event_cb(lockPinButton, onLockPin, LV_EVENT_CLICKED, nullptr);
    lv_obj_set_hidden(lockSheet, true);
}

void updateLock(uint32_t now) {
    static bool wasLocked = false;
    const bool locked = hudLocked();
    if (locked != wasLocked) {
        wasLocked = locked;
        if (locked) {
            if (qsPanel) lv_obj_set_hidden(qsPanel, true);
            aiHolding = false; lv_obj_set_hidden(aiListening, true);
            detailOpen = false;
            if (currentPage != 0) showPage(0);
        } else {
            lv_obj_set_hidden(lockSheet, true);
            if (!pendingPasskeyValid) lv_obj_set_hidden(pinPanel, true);
        }
        if (currentPage == 0) showPage(0); // refresh the heading
    }
    if (locked && pendingLockTap) {
        pendingLockTap = false;
        if (!phoneLinkEnabled()) phoneLinkSetEnabled(true);    // the only way back in without a PIN
        lv_obj_set_hidden(lockPinButton, !hudOwnerPinSet());
        lv_obj_set_hidden(lockSheet, false); lv_obj_move_foreground(lockSheet);
        lockSheetUntil = now + 8000;
    }
    pendingLockTap = false;
    if (lockSheetUntil && int32_t(now - lockSheetUntil) >= 0) { lockSheetUntil = 0; lv_obj_set_hidden(lockSheet, true); }
}

}  // namespace hud_ui

using namespace hud_ui;

bool companionUiTouch(bool down,int x,int y,bool wakeOnly,int touches,int x2,int y2) {
    if(!root || !aiListening) return false;
    if(currentPage==2 && mapLive && mapPanMode && !wakeOnly) {
        if(down && touches==2) {
            const float dx=float(x2-x), dy=float(y2-y);
            const float dist=std::max(20.0f,sqrtf(dx*dx+dy*dy)), angle=atan2f(dy,dx)*57.29578f;
            if(!mapPinch.active) {
                mapPinch.startDist=dist; mapPinch.startAngle=angle; mapPinch.scale=1; mapPinch.angle=0;
                mapPinch.ended=false; mapPinch.active=true;
            } else {
                mapPinch.scale=std::max(0.33f,std::min(3.0f,dist/mapPinch.startDist));
                float turn=angle-mapPinch.startAngle;
                while(turn>180) turn-=360;
                while(turn<-180) turn+=360;
                mapPinch.angle=turn;
            }
            return true;   // LVGL sees a release; the one-finger drag stops here
        }
        if(mapPinch.active) {   // swallow until every finger is up
            if(!down) { mapPinch.active=false; mapPinch.ended=true; }
            return true;
        }
    }
    if(alarmRinging()) return wakeOnly || uint32_t(millis()-overlayShownAt)<600;     // its buttons work even while locked
    if(hudLocked()) {
        // Locked: the lock sheet and PIN keypad take normal taps; anything else
        // only opens the lock sheet on release.
        if((lockSheet && !lv_obj_is_hidden(lockSheet)) || (pinPanel && !lv_obj_is_hidden(pinPanel))) return false;
        static bool lockedDown=false;
        if(!down && lockedDown && !wakeOnly) pendingLockTap=true;
        lockedDown=down;
        return true;
    }
    {
        static bool qsPreviousDown=false;
        const bool starting=down && !qsPreviousDown; qsPreviousDown=down;
        if(quickSettingsTouch(down,x,y,starting,wakeOnly)) { pageSwipeCancelTouch(); return true; }
        if(qsPanel && !lv_obj_is_hidden(qsPanel)) return false;
    }
    // Keep the AI drawer reachable from destination results/confirmation.
    // Remember where this contact began so moving upwards does not suddenly
    // turn the same edge swipe into a blocked modal contact.
    static bool previousDown=false,mapSearchEdge=false;
    const bool starting=down && !previousDown;
    if(down && !previousDown) mapSearchEdge=mapSearchPanel && lv_obj_is_visible(mapSearchPanel) && y>=viewHeight-40;
    const bool blocked=wakeOnly || (pairingPanel && lv_obj_is_visible(pairingPanel)) || (pinPanel && lv_obj_is_visible(pinPanel)) || (infoPanel && lv_obj_is_visible(infoPanel)) ||
        (deleteDialog && lv_obj_is_visible(deleteDialog)) || (mapStopDialog && lv_obj_is_visible(mapStopDialog)) || (mapSearchPanel && lv_obj_is_visible(mapSearchPanel) && !mapSearchEdge);
    const bool consumed=aiGesture.consumes();
    const auto action=aiGesture.update(down,x,y,millis(),currentPage==AI_PAGE,!aiVoiceBusy(),blocked,viewHeight);
    previousDown=down;
    if(!down) mapSearchEdge=false;
    if(action!=hudvoice::Gesture::None) pendingAiGesture=action;
    // Input callbacks only classify/consume the contact. UI mutation and BLE
    // commands are applied on the next normal main-loop tick.
    const bool claimed=aiGesture.consumes() || action!=hudvoice::Gesture::None;
    if(claimed && !consumed) if(auto input=lv_indev_active()) lv_indev_reset(input,nullptr);   // no click underneath
    if(consumed || claimed) { pageSwipeCancelTouch(); return true; }
    // A press on something that has only just appeared, or while a page still slides in, was
    // meant for what was there before. Swipes keep working.
    if(menuTouch(down && !blocked,x,y,starting)) { pageSwipeCancelTouch(); return true; }
    static bool stray=false;
    if(starting) stray=transitionActive() || uint32_t(millis()-overlayShownAt)<400;
    if(pageSwipeTouch(down,x,y,starting,blocked)) return true;
    return stray;
}

