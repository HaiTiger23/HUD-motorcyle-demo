#include "apps.h"
#include <nvs.h>

// Reminders of the iPhone, plus fuel and oil counted by the distance the phone's GPS measures.
namespace hud_ui {
namespace {
struct Service { uint32_t since; uint16_t every; uint16_t asked; };   // metres since it was done, km between two
struct Vehicle { uint8_t version, reserved[3]; uint32_t dayKey, dayMetres; Service items[2]; } vehicle{1, {}, 0, 0, {{0, 150, 0}, {0, 1500, 0}}};
constexpr uint16_t STEP[2] = {10, 100}, LEAST[2] = {20, 500}, MOST[2] = {600, 15000};
const char* const NAMES[2] = {"Đổ xăng", "Thay nhớt"};
const uint32_t COLORS[2] = {0xFF9F0B, 0x30D159};
bool loaded = false;
uint32_t unsaved = 0;
int detail = -1;
uint32_t shown = UINT32_MAX; bool asked = false; uint32_t openedAt = 0; bool late = false;
uint32_t finished[4] = {};                      // ticked off here, not yet confirmed by the phone
lv_obj_t *everyLabel, *leftLabel;

void load() {
    loaded = true;
    nvs_handle_t handle; Vehicle read{}; size_t size = sizeof(read);
    if (nvs_open(APPS_STORE, NVS_READONLY, &handle) != ESP_OK) return;
    if (nvs_get_blob(handle, "vehicle", &read, &size) == ESP_OK && size == sizeof(read) && read.version == 1) {
        bool ok = true;
        for (int i = 0; i < 2; ++i) ok = ok && read.items[i].every >= LEAST[i] && read.items[i].every <= MOST[i];
        if (ok) vehicle = read;
    }
    nvs_close(handle);
}
void save() {
    unsaved = 0;
    nvs_handle_t handle;
    if (nvs_open(APPS_STORE, NVS_READWRITE, &handle) != ESP_OK) return;
    if (nvs_set_blob(handle, "vehicle", &vehicle, sizeof(vehicle)) == ESP_OK) nvs_commit(handle);
    nvs_close(handle);
}
int leftKm(int i) { return int(vehicle.items[i].every) - int(vehicle.items[i].since / 1000); }
void leftText(int i, char* out, size_t size) {
    const int km = leftKm(i);
    if (km > 0) snprintf(out, size, "Còn %d km", km); else snprintf(out, size, "Đến hạn, quá %d km", -km);
}

void onVehicle(lv_event_t* event) { detail = int(intptr_t(lv_event_get_user_data(event))); appRebuild(); }
void onDone(lv_event_t*) { vehicle.items[detail].since = 0; vehicle.items[detail].asked = 0; save(); detail = -1; appRebuild(); }
void showEvery() {
    lv_label_set_text_fmt(everyLabel, "%u km", unsigned(vehicle.items[detail].every));
    char text[40]; leftText(detail, text, sizeof(text)); lv_label_set_text(leftLabel, text);
}
void onEvery(lv_event_t* event) {
    auto& item = vehicle.items[detail];
    item.every = uint16_t(constrain(int(item.every) + int(intptr_t(lv_event_get_user_data(event))) * STEP[detail], LEAST[detail], MOST[detail]));
    item.asked = 0; unsaved = std::max<uint32_t>(unsaved, 1); showEvery();
}
bool isFinished(uint32_t id) { for (auto done : finished) if (done == id) return true; return false; }
void onCheck(lv_event_t* event) {
    const uint32_t id = uint32_t(uintptr_t(lv_event_get_user_data(event)));
    if (isFinished(id)) return;
    if (!appLinkSend(hudapps::Topic::Reminders, 1, 0, id)) { appNotice("Nhắc việc", "Chưa gửi được. Kiểm tra kết nối iPhone.", 0xFF9F0B); return; }
    for (int i = 3; i > 0; --i) finished[i] = finished[i - 1];
    finished[0] = id; appRebuild();
}

void dueText(const hudapps::Item& item, char* out, size_t size, bool& overdue) {
    tm now{}; int64_t epoch; overdue = false; out[0] = 0;
    if (!item.due) return;
    const time_t at = time_t(item.due) + utcOffset; tm due{}; gmtime_r(&at, &due);
    const bool timed = item.flags & hudapps::DUE_HAS_TIME;
    char hm[8] = ""; if (timed) snprintf(hm, sizeof(hm), "%02d:%02d ", due.tm_hour, due.tm_min);
    if (!localTime(now, epoch)) { snprintf(out, size, "%s%d/%d", hm, due.tm_mday, due.tm_mon + 1); return; }
    const int64_t days = int64_t(at) / 86400 - (epoch + utcOffset) / 86400;
    overdue = timed ? int64_t(item.due) < epoch : days < 0;
    if (days == 0) snprintf(out, size, "%shôm nay", hm);
    else if (days == 1) snprintf(out, size, "%sngày mai", hm);
    else snprintf(out, size, "%s%d/%d", hm, due.tm_mday, due.tm_mon + 1);
}

void buildDetail(lv_obj_t* page) {
    centred(page, 0, NAMES[detail], COLORS[detail], &hud_font_vietnamese_24);
    leftLabel = centred(page, 34, "", WHITE);
    label(page, 6, 78, 96, "Nhắc sau\nmỗi", MUTED, &hud_font_vietnamese_14);
    for (int i = 0; i < 2; ++i) {
        auto step = iconButton(page, i ? 236 : 72, 68, 64, i ? LV_SYMBOL_PLUS : LV_SYMBOL_MINUS, onEvery, reinterpret_cast<void*>(intptr_t(i ? 1 : -1)));
        lv_obj_set_height(step, 56);
        lv_obj_add_event_cb(step, onEvery, LV_EVENT_LONG_PRESSED_REPEAT, reinterpret_cast<void*>(intptr_t(i ? 1 : -1)));
    }
    everyLabel = label(page, 138, 80, 96, "", WHITE);
    lv_obj_set_style_text_align(everyLabel, LV_TEXT_ALIGN_CENTER, 0);
    showEvery();
    auto done = pillButton(page, 0, 142, 300, 58, LV_SYMBOL_OK, detail ? "Vừa thay nhớt" : "Vừa đổ xăng", COLORS[detail]);
    for (int i = 0; i < 2; ++i) lv_obj_set_style_text_color(lv_obj_get_child(done, i), lv_color_hex(0x000000), 0);
    touchExact(done);
    lv_obj_add_event_cb(done, onDone, LV_EVENT_CLICKED, nullptr);
}

void buildList(lv_obj_t* page) {
    auto list = appScroller(page, 0, 200);
    char text[64];
    for (int i = 0; i < 2; ++i) {               // two tiles side by side
        auto tile = appCard(list, 0, 74, onVehicle, reinterpret_cast<void*>(intptr_t(i)));
        lv_obj_set_width(tile, 144); lv_obj_set_x(tile, i * 150);
        label(tile, 12, 4, 124, NAMES[i], COLORS[i]);
        const int km = leftKm(i);
        if (km > 0) snprintf(text, sizeof(text), "còn %d km", km); else strlcpy(text, "Đến hạn", sizeof(text));
        label(tile, 12, 29, 124, text, km > 0 ? WHITE : 0xFF453B, &hud_font_vietnamese_14);
        auto bar = lv_bar_create(tile); lv_obj_set_pos(bar, 12, 56); lv_obj_set_size(bar, 120, 8);
        lv_bar_set_value(bar, constrain(km * 100 / int(vehicle.items[i].every), 0, 100), LV_ANIM_OFF);
        for (auto part : {LV_PART_MAIN, LV_PART_INDICATOR}) {
            lv_obj_set_style_radius(bar, 4, part); lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, part);
            lv_obj_set_style_bg_color(bar, lv_color_hex(part == LV_PART_MAIN ? BUTTON : COLORS[i]), part);
        }
        lv_obj_remove_flag(bar, LV_OBJ_FLAG_CLICKABLE);
    }
    const auto& reminders = appData().reminders;
    const auto state = appLinkState(hudapps::Topic::Reminders);
    int y = 82, visible = 0;
    for (int i = 0; i < reminders.count; ++i) {
        const auto& item = reminders.items[i];
        if (!item.title[0]) continue;
        ++visible;
        const bool done = item.flags & hudapps::COMPLETED || isFinished(item.id);
        auto card = appCard(list, y, 52);
        auto check = box(card, 0, 0, 56, 52, PANEL); lv_obj_set_style_radius(check, 18, 0);
        lv_obj_add_flag(check, LV_OBJ_FLAG_CLICKABLE); touchExact(check);
        lv_obj_add_event_cb(check, onCheck, LV_EVENT_CLICKED, reinterpret_cast<void*>(uintptr_t(item.id)));
        auto ring = box(check, 13, 11, 30, 30, done ? CYAN : PANEL);
        lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0); lv_obj_remove_flag(ring, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_border_width(ring, 2, 0); lv_obj_set_style_border_color(ring, lv_color_hex(done ? CYAN : MUTED), 0);
        if (done) lv_obj_center(label(ring, 0, 0, LV_SIZE_CONTENT, LV_SYMBOL_OK, BG, &lv_font_montserrat_14));
        bool overdue = false; dueText(item, text, sizeof(text), overdue);
        appTitle(card, 58, text[0] ? 3 : 14, 230, item.title, done ? MUTED : WHITE);
        if (text[0]) label(card, 58, 28, 228, text, overdue && !done ? 0xFF453B : MUTED, &hud_font_vietnamese_14);
        y += 56;
    }
    if (visible) return;
    const char* hint = reminders.loaded ? "Không có việc nào cần làm" : late ? "Mở HUD Connect bản mới trên iPhone\nđể thấy Lời nhắc của bạn ở đây." : "Đang lấy Lời nhắc từ iPhone...";
    if (state.value == 2) hint = "Cho phép HUD Connect đọc Lời nhắc\ntrong Cài đặt của iPhone.";
    auto line = centred(list, 116, hint, MUTED, &hud_font_vietnamese_14); lv_obj_set_width(line, 294);
}

void open(lv_obj_t* page, bool fresh) {
    if (!loaded) load();
    if (fresh) { detail = -1; asked = late = false; openedAt = millis(); memset(finished, 0, sizeof(finished)); }
    shown = appLinkRevision();
    if (detail >= 0) buildDetail(page); else buildList(page);
}
void tick(uint32_t now) {
    if (!asked) { asked = true; appLinkSend(hudapps::Topic::Reminders, 0); }
    if (detail >= 0) return;
    const bool timeOut = !late && !appLinkStateAt(hudapps::Topic::Reminders) && now - openedAt > 8000;
    if (timeOut) late = true;
    // A list arrives as several packets; draw it once, when they have stopped coming.
    if (timeOut || (shown != appLinkRevision() && now - appLinkStateAt(hudapps::Topic::Reminders) > 150)) appRebuild();
}
void close() { if (unsaved) save(); }
bool back() { if (detail < 0) return false; detail = -1; if (unsaved) save(); return true; }
}

void vehicleTick(uint32_t now) {
    static uint32_t last = 0;
    if (now - last < 1000) return;
    last = now;
    if (!loaded) load();
    TodayDistance today;
    if (!navStreamToday(today)) return;
    uint32_t moved = 0;
    if (!vehicle.dayKey) unsaved = std::max<uint32_t>(unsaved, 1);          // first use: start counting from here
    else if (today.dayKey != vehicle.dayKey) moved = today.metres;
    else if (today.metres > vehicle.dayMetres) moved = today.metres - vehicle.dayMetres;
    if (today.dayKey != vehicle.dayKey || today.metres != vehicle.dayMetres) { vehicle.dayKey = today.dayKey; vehicle.dayMetres = today.metres; }
    if (moved > 1000000) moved = 0;
    unsaved += moved;
    for (int i = 0; i < 2; ++i) {
        auto& item = vehicle.items[i];
        item.since += moved;
        // Once when it is due and again every further tenth of the interval.
        const uint16_t stage = uint16_t(leftKm(i) > 0 ? 0 : 1 + -leftKm(i) * 10 / item.every);
        if (stage <= item.asked || popupUntil) continue;
        item.asked = stage; unsaved += 2000;
        char text[96]; snprintf(text, sizeof(text), i ? "Đã đi %u km từ lần thay nhớt trước." : "Đã đi %u km từ lần đổ xăng trước.", unsigned(item.since / 1000));
        appNotice(i ? "Đến lúc thay nhớt" : "Nhớ đổ xăng", text, COLORS[i]); wakeRequested = true;
        aiVoicePlayTone(1);
    }
    if (unsaved >= 2000) save();                // every 2 km spares the flash
}

int vehicleLeft(int item) { return leftKm(item); }
#ifdef HUD_UI_TEST
void vehicleTest(bool showDetail) {
    loaded = true; vehicle.items[0] = {88000, 150, 0}; vehicle.items[1] = {680000, 1500, 0}; detail = showDetail ? 0 : -1;
}
#endif
const App remindApp{open, tick, close, back};
}  // namespace hud_ui
