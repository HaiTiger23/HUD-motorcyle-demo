#include "apps.h"
#include <nvs.h>

// Alarms work without the phone; only the clock has to have been set by it once.
namespace hud_ui {
namespace {
struct Alarm { uint8_t hour, minute, days, on; };       // days: bit 0 = Monday; 0 = once
constexpr int MAX_ALARMS = 6;
constexpr uint32_t RING_MS = 180000, SNOOZE_S = 300;
struct Stored { uint8_t version, count; Alarm alarms[MAX_ALARMS]; } stored{1, 0, {}};
bool loaded = false;
int editing = -1;                               // -1 list, MAX_ALARMS a new one
Alarm draft{};
lv_obj_t *hourLabel, *minuteLabel, *dayButtons[7];

lv_obj_t *ringPanel = nullptr, *ringTime, *ringText;
bool ringing = false;
uint32_t ringSince = 0, toneAt = 0;
int64_t snoozeUntil = 0, checkedMinute = -1;
bool restoreVolume = false;

void load() {
    loaded = true;
    nvs_handle_t handle; Stored read{}; size_t size = sizeof(read);
    if (nvs_open(APPS_STORE, NVS_READONLY, &handle) != ESP_OK) return;
    if (nvs_get_blob(handle, "alarms", &read, &size) == ESP_OK && size == sizeof(read) && read.version == 1 && read.count <= MAX_ALARMS) {
        bool ok = true;
        for (int i = 0; i < read.count; ++i) ok = ok && read.alarms[i].hour < 24 && read.alarms[i].minute < 60;
        if (ok) stored = read;
    }
    nvs_close(handle);
}

void save() {
    nvs_handle_t handle;
    if (nvs_open(APPS_STORE, NVS_READWRITE, &handle) != ESP_OK) return;
    if (nvs_set_blob(handle, "alarms", &stored, sizeof(stored)) == ESP_OK) nvs_commit(handle);
    nvs_close(handle);
}

void describe(const Alarm& alarm, char* out, size_t size) {
    const char* names[] = {"T2", "T3", "T4", "T5", "T6", "T7", "CN"};
    if (alarm.days == 0) { strlcpy(out, "Một lần", size); return; }
    if (alarm.days == 0x7F) { strlcpy(out, "Hằng ngày", size); return; }
    if (alarm.days == 0x1F) { strlcpy(out, "Thứ 2 - thứ 6", size); return; }
    if (alarm.days == 0x60) { strlcpy(out, "Cuối tuần", size); return; }
    out[0] = 0;
    for (int i = 0; i < 7; ++i) if (alarm.days & 1 << i) { if (out[0]) strlcat(out, " ", size); strlcat(out, names[i], size); }
}

void showDraft() {
    lv_label_set_text_fmt(hourLabel, "%02d", draft.hour);
    lv_label_set_text_fmt(minuteLabel, "%02d", draft.minute);
    for (int i = 0; i < 7; ++i) {
        const bool on = draft.days & 1 << i;
        bgColorIfChanged(dayButtons[i], on ? CYAN : PANEL);
        textColorIfChanged(lv_obj_get_child(dayButtons[i], 0), on ? BG : WHITE);
    }
}

void onEdit(lv_event_t* event) {
    editing = int(intptr_t(lv_event_get_user_data(event)));
    if (editing == MAX_ALARMS) {
        tm now{}; int64_t epoch; draft = {7, 0, 0, 1};
        if (localTime(now, epoch)) { draft.hour = uint8_t(now.tm_hour); draft.minute = uint8_t(now.tm_min / 5 * 5); }
    } else draft = stored.alarms[editing];
    appRebuild();
}
void onSwitch(lv_event_t* event) {
    auto& alarm = stored.alarms[intptr_t(lv_event_get_user_data(event))];
    alarm.on = !alarm.on; save(); appRebuild();
}
void onStep(lv_event_t* event) {
    const int what = int(intptr_t(lv_event_get_user_data(event)));      // 0 hour+, 1 hour-, 2 minute+, 3 minute-
    if (what < 2) draft.hour = uint8_t((draft.hour + (what ? 23 : 1)) % 24);
    else draft.minute = uint8_t((draft.minute + (what == 3 ? 59 : 1)) % 60);
    showDraft();
}
void onDay(lv_event_t* event) { draft.days ^= 1 << intptr_t(lv_event_get_user_data(event)); showDraft(); }
void onSave(lv_event_t*) {
    if (editing < 0) return;
    draft.on = 1;
    if (editing < stored.count) stored.alarms[editing] = draft;
    else if (stored.count < MAX_ALARMS) stored.alarms[stored.count++] = draft;
    for (int i = 1; i < stored.count; ++i)      // earliest first
        for (int j = i; j > 0 && stored.alarms[j].hour * 60 + stored.alarms[j].minute < stored.alarms[j - 1].hour * 60 + stored.alarms[j - 1].minute; --j)
            std::swap(stored.alarms[j], stored.alarms[j - 1]);
    save(); editing = -1; appRebuild();
}
void onDelete(lv_event_t*) {
    if (editing >= 0 && editing < stored.count) {
        for (int i = editing + 1; i < stored.count; ++i) stored.alarms[i - 1] = stored.alarms[i];
        --stored.count; save();
    }
    editing = -1; appRebuild();
}

void buildList(lv_obj_t* page) {
    if (!clockValid) centred(page, 172, "Chờ iPhone gửi giờ để báo thức chạy", MUTED, &hud_font_vietnamese_14);
    if (!stored.count) {
        centred(page, 40, "Chưa có báo thức", WHITE, &hud_font_vietnamese_24);
        lv_obj_add_event_cb(pillButton(page, 60, 100, 180, 56, LV_SYMBOL_PLUS, "Thêm", BUTTON), onEdit, LV_EVENT_CLICKED, reinterpret_cast<void*>(intptr_t(MAX_ALARMS)));
        return;
    }
    auto list = appScroller(page, 0, 200);
    int y = 0;
    for (int i = 0; i < stored.count; ++i, y += 62) {
        const auto& alarm = stored.alarms[i]; void* const id = reinterpret_cast<void*>(intptr_t(i));
        auto card = appCard(list, y, 58, onEdit, id);
        char text[40]; snprintf(text, sizeof(text), "%02d:%02d", alarm.hour, alarm.minute);
        label(card, 14, 10, 106, text, alarm.on ? WHITE : MUTED, &hud_font_num_38);
        describe(alarm, text, sizeof(text));
        auto days = label(card, 122, 19, 96, text, MUTED, &hud_font_vietnamese_14);
        lv_label_set_long_mode(days, LV_LABEL_LONG_MODE_DOTS); lv_obj_set_height(days, 20);
        auto toggle = box(card, 224, 12, 58, 34, alarm.on ? 0x30D159 : BUTTON);
        lv_obj_set_style_radius(toggle, 17, 0); lv_obj_set_event_bubble(toggle, false);
        lv_obj_add_flag(toggle, LV_OBJ_FLAG_CLICKABLE);
        auto knob = box(toggle, alarm.on ? 27 : 3, 3, 28, 28, 0xFFFFFF);
        lv_obj_set_style_radius(knob, LV_RADIUS_CIRCLE, 0); lv_obj_remove_flag(knob, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(toggle, onSwitch, LV_EVENT_CLICKED, id);
    }
    if (stored.count < MAX_ALARMS)
        lv_obj_add_event_cb(pillButton(list, 0, y, 294, 48, LV_SYMBOL_PLUS, "Thêm báo thức", BUTTON), onEdit, LV_EVENT_CLICKED, reinterpret_cast<void*>(intptr_t(MAX_ALARMS)));
}

void buildEditor(lv_obj_t* page) {
    for (int i = 0; i < 4; ++i) {
        auto step = iconButton(page, i < 2 ? 0 : 104, i % 2 ? 102 : 0, 92, i % 2 ? LV_SYMBOL_DOWN : LV_SYMBOL_UP, onStep, reinterpret_cast<void*>(intptr_t(i)));
        lv_obj_set_height(step, 44);
        lv_obj_add_event_cb(step, onStep, LV_EVENT_LONG_PRESSED_REPEAT, reinterpret_cast<void*>(intptr_t(i)));
    }
    hourLabel = label(page, 0, 49, 92, "", WHITE, &hud_font_num_52);
    minuteLabel = label(page, 104, 49, 92, "", WHITE, &hud_font_num_52);
    auto colon = label(page, 90, 46, 16, ":", MUTED, &hud_font_num_52);
    for (auto text : {hourLabel, minuteLabel, colon}) lv_obj_set_style_text_align(text, LV_TEXT_ALIGN_CENTER, 0);
    auto keep = pillButton(page, 206, 0, 94, 68, nullptr, "Lưu", CYAN);
    lv_obj_set_style_text_color(lv_obj_get_child(keep, 0), lv_color_hex(BG), 0);
    lv_obj_add_event_cb(keep, onSave, LV_EVENT_CLICKED, nullptr);
    auto remove = pillButton(page, 206, 78, 94, 68, nullptr, editing < stored.count ? "Xóa" : "Hủy", BUTTON);
    if (editing < stored.count) { lv_obj_set_style_text_color(lv_obj_get_child(remove, 0), lv_color_hex(0xFF453B), 0); touchExact(remove); }
    lv_obj_add_event_cb(remove, onDelete, LV_EVENT_CLICKED, nullptr);
    const char* names[] = {"T2", "T3", "T4", "T5", "T6", "T7", "CN"};
    for (int i = 0; i < 7; ++i) {
        dayButtons[i] = box(page, i * 43, 158, 41, 41, PANEL); lv_obj_set_style_radius(dayButtons[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_add_flag(dayButtons[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(dayButtons[i], onDay, LV_EVENT_CLICKED, reinterpret_cast<void*>(intptr_t(i)));
        auto text = label(dayButtons[i], 0, 10, 41, names[i], WHITE, &hud_font_vietnamese_14);
        lv_obj_set_style_text_align(text, LV_TEXT_ALIGN_CENTER, 0);
    }
    showDraft();
}

void open(lv_obj_t* page, bool fresh) {
    if (!loaded) load();
    if (fresh) editing = -1;
    if (editing < 0) buildList(page); else buildEditor(page);
}
bool back() { if (editing < 0) return false; editing = -1; return true; }

void stopRinging(bool snooze) {
    if (!ringing) return;
    ringing = false; restoreVolume = true;
    lv_obj_set_hidden(ringPanel, true);
    int64_t epoch; tm now{};
    snoozeUntil = snooze && localTime(now, epoch) ? epoch + SNOOZE_S : 0;
}
}

void startRinging(const char* text) {
    if (!ringPanel) {
        ringPanel = box(lv_layer_top(), 0, 0, 320, 240, 0x000000); lv_obj_set_style_radius(ringPanel, 0, 0);
        touchModal(ringPanel);
        auto icon = lv_image_create(ringPanel); lv_image_set_src(icon, &app_icon_alarm); lv_obj_set_pos(icon, 130, 4);
        ringTime = centred(ringPanel, 66, "", 0xFFFFFF, &hud_font_clock_80);
        ringText = centred(ringPanel, 146, "", 0xFF9F0B, textFont);
        auto later = pillButton(ringPanel, 8, 176, 148, 58, nullptr, "Báo lại 5'", 0x3A3A3E);
        auto off = pillButton(ringPanel, 164, 176, 148, 58, nullptr, "Tắt", 0xFF9F0B);
        lv_obj_set_style_text_color(lv_obj_get_child(later, 0), lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_text_color(lv_obj_get_child(off, 0), lv_color_hex(0x000000), 0);
        lv_obj_add_event_cb(later, [](lv_event_t*) { stopRinging(true); }, LV_EVENT_CLICKED, nullptr);
        lv_obj_add_event_cb(off, [](lv_event_t*) { stopRinging(false); }, LV_EVENT_CLICKED, nullptr);
    }
    tm now{}; int64_t epoch; char hm[8] = "--:--";
    if (localTime(now, epoch)) snprintf(hm, sizeof(hm), "%02d:%02d", now.tm_hour, now.tm_min);
    lv_label_set_text(ringTime, hm); lv_label_set_text(ringText, text);
    lv_obj_set_hidden(ringPanel, false); lv_obj_move_foreground(ringPanel);
    overlayShownAt = millis();                  // a tap already on its way is not meant for these buttons
    ringing = wakeRequested = true; ringSince = millis(); toneAt = 0;
}
bool alarmRinging() { return ringing; }

void alarmsTick(uint32_t now) {
    if (!loaded) load();
    if (ringing) {
        if (now - ringSince > RING_MS) stopRinging(true);
        else if (!toneAt || now - toneAt > 2200) { toneAt = now | 1; aiVoicePlayAlarm(); }
    } else if (restoreVolume && !aiVoiceSpeakerBusy()) {
        restoreVolume = !aiVoiceSetSpeakerVolume(hudHardwareSettingsGet().speakerVolume);
    }
    tm time{}; int64_t epoch;
    if (!localTime(time, epoch)) return;
    if (snoozeUntil && epoch >= snoozeUntil) { snoozeUntil = 0; startRinging("Báo lại"); }
    const int64_t minute = epoch / 60;
    if (minute == checkedMinute) return;
    const bool first = checkedMinute < 0;
    checkedMinute = minute;
    if (first && time.tm_sec > 20) return;      // switched on in the middle of that minute
    const int day = (time.tm_wday + 6) % 7;
    bool changed = false;
    for (int i = 0; i < stored.count; ++i) {
        auto& alarm = stored.alarms[i];
        if (!alarm.on || alarm.hour != time.tm_hour || alarm.minute != time.tm_min || (alarm.days && !(alarm.days & 1 << day))) continue;
        if (!alarm.days) { alarm.on = 0; changed = true; }
        snoozeUntil = 0;
        startRinging("Báo thức");
    }
    if (changed) save();
}

int alarmCount() { return stored.count; }
#ifdef HUD_UI_TEST
void alarmTest(bool edit) {
    loaded = true; stored = {1, 3, {{5, 45, 0x1F, 1}, {7, 30, 0x60, 0}, {21, 0, 0, 1}, {}, {}, {}}};
    editing = edit ? 0 : -1; draft = stored.alarms[0];
}
void alarmTestSoon() {                         // one alarm for the next full minute
    tm now{}; int64_t epoch;
    if (!localTime(now, epoch)) return;
    const int at = (now.tm_hour * 60 + now.tm_min + 1) % 1440;
    loaded = true; stored = {1, 1, {{uint8_t(at / 60), uint8_t(at % 60), 0, 1}, {}, {}, {}, {}, {}}}; save();
}
void alarmTestStop() { stopRinging(false); }
#endif
const App alarmApp{open, nullptr, nullptr, back};
}  // namespace hud_ui
