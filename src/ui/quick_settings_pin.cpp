#include "../companion_ui_internal.h"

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
    "#Bộ nhớ", "Chương trình", "RAM trống", "PSRAM trống", "Ảnh nền (LittleFS)", "Cài đặt (NVS)",
    "#Pin", "Pin", "Điện áp",
    "#Kết nối", "iPhone", "Bluetooth MAC",
    "#Phần mềm", "Firmware", "ESP-IDF / LVGL"};

void formatBytes(char* out, size_t size, size_t bytes) {
    if (bytes >= 1024 * 1024) snprintf(out, size, "%u,%u MB", unsigned(bytes / 1048576), unsigned(bytes % 1048576 * 10 / 1048576));
    else snprintf(out, size, "%u KB", unsigned((bytes + 512) / 1024));
}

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
    const size_t sketch = ESP.getSketchSize(), slot = sketch + ESP.getFreeSketchSpace();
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
    if (bat.percent >= 0) snprintf(v, sizeof(v), "%d%%%s", bat.percent,
        bat.chargingEstimated ? " · có thể đang sạc" : bat.usbHost ? " · USB" : "");
    else if (bat.present) strlcpy(v, "Đang đo pin…", sizeof(v));
    else strlcpy(v, bat.usbHost ? "USB · chưa thấy pin" : "Chưa thấy pin", sizeof(v));
    set(12, v);
    snprintf(v, sizeof(v), "%d mV", bat.millivolts); set(13, v);
    set(15, !phoneLinkEnabled() ? "BLE đang tắt" : linkSecured ? "Đã kết nối" : "Chưa kết nối");
    set(16, NimBLEDevice::getAddress().toString().c_str());
    set(18, __DATE__ " " __TIME__);
    snprintf(v, sizeof(v), "%s / %d.%d.%d", esp_get_idf_version(), LVGL_VERSION_MAJOR, LVGL_VERSION_MINOR, LVGL_VERSION_PATCH);
    set(19, v);
}

// Back to the quick-settings panel it was opened from.
void closeInfoPanel() {
    lv_obj_set_hidden(infoPanel, true);
    pendingQs = 1;
}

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

void buildInfoPanel() {
    infoPanel = box(lv_layer_top(), 0, 0, 320, 240, BG);
    lv_obj_set_style_radius(infoPanel, 0, 0);
    lv_obj_set_gesture_bubble(infoPanel, false);
    lv_obj_add_flag(infoPanel, LV_OBJ_FLAG_CLICKABLE);
    // Back: swipe right anywhere (no button needed).
    label(infoPanel, 12, 8, 180, "THÔNG TIN THIẾT BỊ", CYAN, &hud_font_vietnamese_14);
    infoStatus = label(infoPanel, 150, 8, 160, "", WHITE, &hud_font_vietnamese_14);
    lv_obj_set_style_text_align(infoStatus, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_add_event_cb(infoPanel, onInfoGesture, LV_EVENT_GESTURE, nullptr);
    infoList = box(infoPanel, 6, 32, 308, 206, BG);
    lv_obj_set_scrollable(infoList, true); lv_obj_set_scroll_dir(infoList, LV_DIR_VER);
    lv_obj_set_gesture_bubble(infoList, false);
    lv_obj_add_event_cb(infoList, onInfoGesture, LV_EVENT_GESTURE, nullptr);
    int y = 0;
    for (int i = 0; i < INFO_ROWS; ++i) {
        infoValues[i] = nullptr;
        if (INFO_LABELS[i][0] == '#') { // section header
            label(infoList, 6, y + (i ? 6 : 0), 290, INFO_LABELS[i] + 1, CYAN, &hud_font_vietnamese_14);
            y += i ? 28 : 22; continue;
        }
        auto row = box(infoList, 0, y, 296, 26, PANEL);
        lv_obj_set_style_radius(row, 8, 0);
        label(row, 8, 4, 120, INFO_LABELS[i], MUTED, &hud_font_vietnamese_14);
        infoValues[i] = label(row, 120, 4, 170, "", WHITE, &hud_font_vietnamese_14);
        lv_obj_set_style_text_align(infoValues[i], LV_TEXT_ALIGN_RIGHT, 0);
        lv_label_set_long_mode(infoValues[i], LV_LABEL_LONG_MODE_DOTS); lv_obj_set_height(infoValues[i], 18);
        y += 30;
    }
    lv_obj_set_hidden(infoPanel, true);
}

void updateInfoPanel(uint32_t now) {
    if (!infoPanel || lv_obj_is_hidden(infoPanel)) return;
    if (hudLocked()) { lv_obj_set_hidden(infoPanel, true); return; }
    if (now - infoRefreshedAt >= 1000) { infoRefreshedAt = now; refreshInfoPanel(); }
}

// ---------------- Quick settings ----------------
void refreshQuickSettings() {
    if(!qsPanel) return;
    const auto& hw=hudHardwareSettingsGet();
    if(hudAutoBrightness()) lv_label_set_text_fmt(qsBrightValue,"Tự động · %u%%",unsigned(autoBrightnessLevel()));
    else lv_label_set_text_fmt(qsBrightValue,"%u%%",unsigned(hw.brightness));
    lv_obj_set_style_text_color(qsBrightValue,lv_color_hex(hudAutoBrightness() ? CYAN : WHITE),0);
    if(hw.speakerVolume) lv_label_set_text_fmt(qsVolumeValue,"%u%%",unsigned(hw.speakerVolume));
    else lv_label_set_text(qsVolumeValue,"Tắt tiếng");
    const uint16_t t=hudSettingsGet().timeoutSeconds;
    char timeout[24];
    if(!t) strlcpy(timeout,"Luôn sáng",sizeof(timeout));
    else if(t<60) snprintf(timeout,sizeof(timeout),"%u giây",unsigned(t));
    else snprintf(timeout,sizeof(timeout),"%u phút",unsigned(t/60));
    lv_label_set_text(qsTileValues[0],timeout);
    lv_label_set_text(qsTileValues[1],quietNotices ? "Im lặng" : "Bật");
    lv_label_set_text(qsTileValues[2],!phoneLinkEnabled() ? "Đã tắt" : linkSecured ? "iPhone" : "Chờ kết nối");
    const bool on[]={false,!quietNotices,phoneLinkEnabled()};
    for(int i=0;i<3;++i) {
        lv_obj_set_style_bg_color(qsTiles[i],lv_color_hex(on[i] ? CYAN : BUTTON),0);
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
    else if(action==6) phoneLinkSetEnabled(!phoneLinkEnabled());
    else if(action==7) hudSetAutoBrightness(!hudAutoBrightness());
    else if(action==8) { openInfoPanel(); return; }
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
    lv_obj_set_pos(button,x,y); lv_obj_set_size(button,56,44);
    lv_obj_set_style_radius(button,22,0); lv_obj_set_style_shadow_width(button,0,0);
    lv_obj_set_style_bg_color(button,lv_color_hex(BUTTON),0);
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
    label(qsPanel,12,5,170,"ĐIỀU KHIỂN NHANH",CYAN,&hud_font_vietnamese_14);
    const char* names[]={"Độ sáng","Âm lượng loa HUD"};
    lv_obj_t** values[]={&qsBrightValue,&qsVolumeValue};
    for(int r=0;r<2;++r) {
        auto row=box(qsPanel,10,26+r*54,300,50,PANEL); lv_obj_set_style_radius(row,14,0);
        qsButton(row,3,3,LV_SYMBOL_MINUS,r*2);
        if(r==0) { // tapping the middle of the brightness row toggles automatic mode
            auto middle=box(row,62,0,176,50,PANEL);
            lv_obj_add_flag(middle,LV_OBJ_FLAG_CLICKABLE);
            lv_obj_add_event_cb(middle,onQuickSetting,LV_EVENT_CLICKED,reinterpret_cast<void*>(intptr_t(7)));
        }
        auto name=label(row,62,4,176,r==0 ? "Độ sáng · chạm: tự động" : names[r],MUTED,&hud_font_vietnamese_14);
        lv_obj_set_style_text_align(name,LV_TEXT_ALIGN_CENTER,0);
        *values[r]=label(row,62,22,176,"--",WHITE,textFont);
        lv_obj_set_style_text_align(*values[r],LV_TEXT_ALIGN_CENTER,0);
        qsButton(row,241,3,LV_SYMBOL_PLUS,r*2+1);
    }
    const char* tiles[]={"Tự tắt","Thông báo","BLE"};
    for(int i=0;i<3;++i) {
        qsTiles[i]=box(qsPanel,10+i*102,136,96,54,BUTTON);
        lv_obj_set_style_radius(qsTiles[i],14,0);
        lv_obj_add_flag(qsTiles[i],LV_OBJ_FLAG_CLICKABLE);
        label(qsTiles[i],10,5,80,tiles[i],MUTED,&hud_font_vietnamese_14);
        qsTileValues[i]=label(qsTiles[i],10,25,82,"",WHITE,textFont);
        lv_label_set_long_mode(qsTileValues[i],LV_LABEL_LONG_MODE_DOTS); lv_obj_set_height(qsTileValues[i],24);
        lv_obj_add_event_cb(qsTiles[i],onQuickSetting,LV_EVENT_CLICKED,reinterpret_cast<void*>(intptr_t(4+i)));
    }
    // Bottom row: standalone face/theme controls (usable without the iPhone app) + device info.
    auto faceBtn=pillButton(qsPanel,10,194,96,42,nullptr,"Mặt",PANEL);
    lv_obj_add_event_cb(faceBtn,onQuickSetting,LV_EVENT_CLICKED,reinterpret_cast<void*>(intptr_t(9)));
    auto themeBtn=pillButton(qsPanel,112,194,96,42,nullptr,"Màu",PANEL);
    lv_obj_add_event_cb(themeBtn,onQuickSetting,LV_EVENT_CLICKED,reinterpret_cast<void*>(intptr_t(10)));
    auto info=pillButton(qsPanel,214,194,96,42,LV_SYMBOL_SETTINGS,"Info",PANEL);
    lv_obj_add_event_cb(info,onQuickSetting,LV_EVENT_CLICKED,reinterpret_cast<void*>(intptr_t(8)));
    qsStatus=label(qsPanel,150,5,160,"",WHITE,&hud_font_vietnamese_14);
    lv_obj_set_style_text_align(qsStatus,LV_TEXT_ALIGN_RIGHT,0);
    lv_obj_set_hidden(qsPanel,true);
}
void applyPendingQuickSettings() {
    const int request=pendingQs; pendingQs=0;
    if(!request || !qsPanel) return;
    if(request>0) { hidePopup(); refreshQuickSettings();
        { char line[32]; statusText(line,sizeof(line)); lv_label_set_text(qsStatus,line); } lv_obj_set_hidden(qsPanel,false); lv_obj_move_foreground(qsPanel); }
    else lv_obj_set_hidden(qsPanel,true);
}
// Classifies quick-settings contacts. Returns true when the contact belongs to it.
// A contact that starts in the top 48 px stays a normal touch (so nearby buttons
// still work) until it clearly drags down; then the pending press is cancelled
// and the drag belongs to quick settings.
bool quickSettingsTouch(bool down,int x,int y,bool starting,bool wakeOnly) {
    static bool tracking=false,swallow=false; static int startX=0,startY=0;
    const bool open=qsPanel && !lv_obj_is_hidden(qsPanel);
    if(starting) {
        startX=x; startY=y; swallow=false;
        // Not on the AI page: there swipe-down from the top closes AI.
        tracking=!open && !wakeOnly && y<=QS_EDGE && currentPage!=AI_PAGE &&
            !(pairingPanel && lv_obj_is_visible(pairingPanel)) && !(pinPanel && lv_obj_is_visible(pinPanel)) && !(infoPanel && lv_obj_is_visible(infoPanel));
    }
    if(tracking) {
        const int dx=x-startX, dy=y-startY;
        if(!down) { tracking=false; return false; }
        if(dy<-6 || abs(dx)>dy+10) { tracking=false; return false; }   // not a downward drag
        if(dy>=QS_CLAIM) {
            if(auto input=lv_indev_active()) lv_indev_reset(input,nullptr);   // no click on what was under the finger
            if(dy>=QS_OPEN) { pendingQs=1; tracking=false; swallow=true; }
            return true;
        }
        return false;
    }
    if(swallow) { if(!down) swallow=false; return true; }
    if(open) {
        if(down && startY-y>=40) { pendingQs=-1; swallow=true; if(auto input=lv_indev_active()) lv_indev_reset(input,nullptr); return true; }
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
    label(pinPanel, 12, 4, 200, "MÃ PIN CHỦ XE", CYAN, &hud_font_vietnamese_14);
    pinHint = label(pinPanel, 12, 22, 200, "", MUTED, &hud_font_vietnamese_14);
    lv_label_set_long_mode(pinHint, LV_LABEL_LONG_MODE_WRAP);
    pinDots = label(pinPanel, 12, 72, 200, "", WHITE, &lv_font_montserrat_34);
    label(pinPanel, 12, 120, 196, "Quên mã: xóa mã trong app HUD Connect trên iPhone đã ghép.", MUTED, &hud_font_vietnamese_14);
    // 3x4 keypad on the right: 1-9, Hủy, 0, Xóa
    const char* caps[] = {"1","2","3","4","5","6","7","8","9","Hủy","0",LV_SYMBOL_BACKSPACE};
    const int keys[] = {1,2,3,4,5,6,7,8,9,10,0,11};
    for (int i = 0; i < 12; ++i) {
        auto button = lv_button_create(pinPanel);
        lv_obj_set_pos(button, 214 + (i % 3) * 35, 6 + (i / 3) * 58);
        lv_obj_set_size(button, 33, 52);
        lv_obj_set_style_radius(button, 10, 0); lv_obj_set_style_shadow_width(button, 0, 0);
        lv_obj_set_style_bg_color(button, lv_color_hex(i == 9 ? 0x5A2330 : BUTTON), 0);
        auto caption = label(button, 0, 0, 33, caps[i], WHITE, i == 9 ? &hud_font_vietnamese_14 : &lv_font_montserrat_22);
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
    lv_obj_set_pos(lockPinButton, 80, 160); lv_obj_set_size(lockPinButton, 160, 48);
    lv_obj_set_style_radius(lockPinButton, 24, 0); lv_obj_set_style_shadow_width(lockPinButton, 0, 0);
    lv_obj_set_style_bg_color(lockPinButton, lv_color_hex(CYAN), 0);
    auto caption = label(lockPinButton, 0, 0, 150, "Nhập mã PIN", BG, &hud_font_vietnamese_24);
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
        if(quickSettingsTouch(down,x,y,starting,wakeOnly)) return true;
        if(qsPanel && !lv_obj_is_hidden(qsPanel)) return false;
    }
    // Keep the AI drawer reachable from destination results/confirmation.
    // Remember where this contact began so moving upwards does not suddenly
    // turn the same edge swipe into a blocked modal contact.
    static bool previousDown=false,mapSearchEdge=false;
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
    return consumed || aiGesture.consumes() || action!=hudvoice::Gesture::None;
}

