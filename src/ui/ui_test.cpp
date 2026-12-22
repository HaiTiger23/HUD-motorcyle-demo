#ifdef HUD_UI_TEST
#include "../companion_ui_internal.h"
#include "transition.h"
#include "lcd_dma.h"
#include "apps.h"
#include <string>
#include <mbedtls/base64.h>

// Test build only (pio run -e ui-test): draws a screen with sample data and sends the
// picture over USB. tools/ui_shots.py turns the output into PNG files.
namespace hud_ui {
void appsTestOpen(int id);
void alarmTest(bool edit); void alarmTestSoon(); void alarmTestStop(); void startRinging(const char* text);
void vehicleTest(bool showDetail);
void cameraTestPicture();
namespace {
struct Sample { const char *app, *title, *message, *date; };
const Sample SAMPLES[] = {
    {"com.zing.zalo", "Nguyễn Thị Minh Anh", "Anh ơi, tối nay anh về sớm được không? Mẹ mới gọi bảo cả nhà mình qua ăn cơm lúc 6 rưỡi, nhớ mua giúp em 2 kg cam với một ít rau thơm ở chợ đầu ngõ nhé. À, đường Nguyễn Trãi đang tắc lắm, anh đi vòng qua Lê Văn Lương cho nhanh. Em đợi ở cổng.", "20261222T171500"},
    {"com.apple.MobileSMS", "Vietcombank", "SD TK 0123456789 +5,000,000VND luc 22-12-2026 16:58:12. SD 12,345,678VND. Ref MBVCB.123456.", "20261222T165800"},
    {"com.facebook.Messenger", "Nhóm Phượt Cuối Tuần", "Hoàng: 5h sáng thứ 7 tập trung ở cây xăng đầu cao tốc nha mọi người", "20261222T164000"},
    {"com.google.Gmail", "Shopee", "Đơn hàng của bạn đang được giao", "20261222T152000"},
    {"com.zing.zalo", "Trần Văn Hùng", "Ok anh", "20261222T141000"},
    {"com.apple.mobilephone", "Mẹ", "Cuộc gọi nhỡ", "20261222T120500"},
};

void feed(std::string packet, const char* text) { packet += text; appLinkReceive(reinterpret_cast<const uint8_t*>(packet.data()), packet.size()); }

// The same packets the phone would send.
void sampleApps() {
    const uint8_t now = uint8_t(clockValid ? (time(nullptr) + utcOffset) / 3600 % 24 : 17);
    const int8_t degrees[] = {24, 24, 23, 22, 21, 21, 20, 20, 19, 19, 19, 18, 18, 19, 21, 23, 25, 26};
    const uint8_t rain[] = {0, 10, 45, 80, 90, 60, 30, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, sky[] = {0, 1, 4, 4, 5, 4, 2, 2, 1, 0, 0, 3, 3, 1, 0, 0, 0, 0};
    std::string weather{char(0x20), char(18), char(5), char(0), char(now)};
    for (int i = 0; i < 18; ++i) { const int hour = (now + i) % 24; weather += char(degrees[i]); weather += char(rain[i]); weather += char(sky[i] | (hour >= 18 || hour < 6 ? 0x80 : 0)); }
    feed(weather, "Cầu Giấy");
    const char* titles[] = {"Nộp tiền điện trước ngày 25", "Đón con ở lớp học tiếng Anh", "Mua cam và sữa chua"};
    const uint32_t due[] = {uint32_t(time(nullptr) - 7200), uint32_t(time(nullptr) + 86400), 0};
    for (int i = 0; i < 3; ++i) {
        std::string item{char(0x21), char(9), char(i), char(3), char(1), char(i + 1), 0, 0, 0};
        for (int b = 0; b < 4; ++b) item += char(due[i] >> (8 * b));
        feed(item, titles[i]);
    }
    const char* videos[] = {"Nhạc Trịnh không lời - tuyển tập", "Nhạc chạy xe đường dài 2026", "Podcast buổi sáng"};
    for (int i = 0; i < 3; ++i) feed({char(0x22), char(4), char(i), char(3)}, videos[i]);
}

void reset() {
    transitionFinish(); alarmTestStop();
    for (auto obj : {qsPanel, infoPanel, pinPanel, lockSheet, pairingPanel, noticePopup, callBanner, deleteDialog,
                     mapSearchPanel, mapStopDialog, aiListening}) lv_obj_set_hidden(obj, true);
    setMapFullscreen(false); lv_obj_set_hidden(navCard, true);
    popupUntil = 0; detailOpen = false; ancsNavActive = false;
    count = 0;
    for (const auto& sample : SAMPLES) {
        InboxEntry entry{};
        entry.uid = 900000 + count; entry.preExisting = true; entry.receivedMillis = millis();
        strlcpy(entry.app, sample.app, sizeof(entry.app)); strlcpy(entry.title, sample.title, sizeof(entry.title));
        strlcpy(entry.message, sample.message, sizeof(entry.message)); strlcpy(entry.date, sample.date, sizeof(entry.date));
        notices[count++] = entry;
    }
    refreshInbox();
}

void page(int index) { showPage(index); updateWallFace(millis()); updateMapChrome(millis()); }

const char* const PLACES[] = {
    "Bệnh viện Bạch Mai\n4,2 km · 78 Giải Phóng, Phương Mai, Đống Đa",
    "Trung tâm thương mại Vincom Bà Triệu\n5,1 km · 191 Bà Triệu, Hai Bà Trưng",
    "Nhà\n7,8 km · Ngõ 102 Khuất Duy Tiến, Thanh Xuân",
    "Cây xăng Petrolimex số 12\n8,4 km · Trần Duy Hưng, Cầu Giấy",
    "Sân bay Nội Bài\n27 km · Phú Minh, Sóc Sơn"};

void nav(bool dock) {
    page(2);
    lv_obj_set_hidden(mapHomeUi.panel, true); setMapFullscreen(true);
    for (auto obj : {navCard, navBar}) lv_obj_set_hidden(obj, false);
    lv_label_set_text(navDistance, "350 m"); setStreet(navStreet, "Rẽ phải vào Đường Nguyễn Chí Thanh", true);
    lv_obj_set_hidden(navThen, true); layoutNavCard(false);
    setTurnIcon(navTurn, 2);
    lv_label_set_text(navEta, "Đến 17:42 · 6,3 km · 18 phút"); lv_label_set_text(navStatus, "17:24 · 82%");
    lv_label_set_text(navSpeed, "46"); lv_label_set_text(navLimitLabel, "50");
    lv_label_set_text(navCameraLabel, "Đường sắt · 300 m");
    for (auto obj : {navSpeedRing, navLimitSign}) lv_obj_set_hidden(obj, dock);
    lv_obj_set_hidden(navCameraPill, false); lv_obj_set_y(navCameraPill, dock ? 130 : 180); lv_obj_set_hidden(navBar, dock);
    if (!dock) placeNavWarnings();
    lv_obj_set_hidden(mapControls, !dock);
}

bool screen(const char* name) {
    auto is = [&](const char* other) { return strcmp(name, other) == 0; };
    reset();
    if (is("clock")) page(0);
    else if (is("alarmsoon")) { page(0); alarmTestSoon(); }
    else if (is("camlive")) appsTestOpen(APP_CAMERA);
    else if (is("menu")) page(APPS_PAGE);
    else if (is("menu2")) page(APPS_PAGE + 1);
    else if (is("weather")) { sampleApps(); appsTick(millis()); appsTestOpen(APP_WEATHER); }
    else if (is("remind") || is("vehicle")) {
        sampleApps(); vehicleTest(false); appsTick(millis()); appsTestOpen(APP_REMIND);
        if (is("vehicle")) { vehicleTest(true); appRebuild(); appsTick(millis()); }
    } else if (is("alarm") || is("alarmedit")) {
        alarmTest(false); appsTestOpen(APP_ALARM);
        if (is("alarmedit")) { alarmTest(true); appRebuild(); appsTick(millis()); }
    } else if (is("ring")) { page(0); startRinging("Báo thức"); }
    else if (is("find")) { appsTestOpen(APP_FIND); appsTick(millis()); }
    else if (is("camera")) { appsTestOpen(APP_CAMERA); cameraTestPicture(); }
    else if (is("youtube")) { sampleApps(); appsTick(millis()); appsTestOpen(APP_YOUTUBE); }
    else if (is("classic") || is("ride")) {
        page(0);
        lv_obj_set_hidden(wallFace, true); lv_obj_set_style_bg_opa(pages[0], LV_OPA_COVER, 0);
        lv_obj_set_hidden(smallClock, !is("ride"));
        const bool ride = is("ride");
        lv_obj_set_hidden(rideFace, !ride);
        if (ride) styleDials(-1, false);
        if (ride) {
            lv_label_set_text(rideSpeed, "46"); lv_bar_set_value(rideSpeedBar, 46, LV_ANIM_OFF); lv_label_set_text(rideWeather, "21° · Mưa 17h");
            lv_label_set_text(rideLeft, "6,3 km"); showDistance(rideTurn, "350 m"); setStreet(rideStreet, "Rẽ phải vào Đường Nguyễn Chí Thanh", false); lv_obj_set_hidden(rideDate, true);
            setTurnIcon(rideTurnIcon, 2); lv_label_set_text(rideLimitLabel, "50"); lv_obj_set_hidden(rideLimitSign, false);
        }
        wallState = -1;                     // the next tick restores the real face
    }
    else if (is("inbox")) page(1);
    else if (is("detail") || is("delete")) {
        page(1); detailUid = notices[0].uid; detailOpen = true; refreshInbox();
        if (is("delete")) { lv_label_set_text(deletePrompt, "Xóa thông báo này trên iPhone?"); lv_obj_set_hidden(deleteDialog, false); lv_obj_move_foreground(deleteDialog); }
    } else if (is("popup") || is("menupopup")) {
        page(is("popup") ? 0 : APPS_PAGE); phone::Notice notice = notices[0]; notice.preExisting = false; showNoticePopup(notice);
        lv_anim_delete(noticePopup, nullptr); lv_obj_set_style_opa(noticePopup, LV_OPA_COVER, 0);
    } else if (is("mappopup")) {
        nav(false); phone::Notice notice = notices[0]; notice.preExisting = false; showNoticePopup(notice);
        lv_anim_delete(noticePopup, nullptr); lv_obj_set_style_opa(noticePopup, LV_OPA_COVER, 0);
        placeNavWarnings();
    } else if (is("hand")) {
        nav(false); lv_obj_set_y(navCameraPill, 158);
        for (auto obj : {navSpeedRing, navLimitSign, navBar}) lv_obj_set_hidden(obj, true);
        for (auto obj : {mapDoneButton, mapZoomIn, mapZoomOut}) lv_obj_set_hidden(obj, false);
    } else if (is("call")) {
        page(3); phone::Notice notice{}; notice.uid = 990000; notice.category = 1;
        strlcpy(notice.app, "com.apple.mobilephone", sizeof(notice.app)); strlcpy(notice.title, "Nguyễn Thị Minh Anh", sizeof(notice.title));
        strlcpy(notice.message, "Cuộc gọi đến", sizeof(notice.message)); showIncomingCallBanner(notice);
    } else if (is("music")) {
        page(3);
        lv_label_set_text(musicPlayer, "Spotify"); lv_label_set_text(musicStatus, "Đang phát");
        lv_label_set_text(musicTitle, "Nơi Này Có Anh"); lv_label_set_text(musicArtist, "Sơn Tùng M-TP");
        lv_label_set_text(musicVolume, "60%"); lv_bar_set_value(musicVolumeBar, 60, LV_ANIM_OFF);
        for (auto button : musicButtons) lv_obj_remove_state(button, LV_STATE_DISABLED);
    } else if (is("maphome")) {
        page(2); mapHomeUi.show(5, PLACES, millis(), true, false);
    } else if (is("listening") || is("results") || is("preview")) {
        page(2); lv_obj_set_hidden(mapSearchPanel, false);
        const uint8_t phase = is("results") ? 1 : is("preview") ? 2 : 0;
        mapSearchUi.show(phase, phase == 2 ? "Bệnh viện Bạch Mai\n78 Giải Phóng, Phương Mai, Đống Đa\n4,2 km · khoảng 15 phút\nĐi qua Láng, Trường Chinh" : "Giữ mic rồi nói nơi muốn đến",
            phase == 1 ? 5 : 0, PLACES, 300, 200, millis(), phase == 1 ? "bệnh viện gần đây" : "");
    } else if (is("stop")) {
        page(2); lv_obj_set_hidden(mapStopDialog, false);
    } else if (is("nav")) nav(false);
    else if (is("dock")) nav(true);
    else if (is("ancsnav")) {
        page(2); lv_obj_set_hidden(mapHomeUi.panel, true); lv_obj_set_hidden(ancsNavPanel, false);
        lv_label_set_text(ancsNavSource, "Google Maps"); showDistance(ancsNavDist, "200 m");
        lv_label_set_text(ancsNavText, "Rẽ trái vào Đường Lê Văn Lương về hướng Khuất Duy Tiến"); setTurnIcon(ancsNavTurn, 1);
    } else if (is("ai") || is("aihold")) {
        page(AI_PAGE);
        static AiVoiceView view{}; view = {}; view.session = 77;
        strlcpy(view.question, "Hôm nay Hà Nội có mưa không và mấy giờ nên về?", sizeof(view.question));
        strlcpy(view.answer, "Chiều nay Hà Nội có mưa rào từ khoảng 17 giờ đến 19 giờ, nhiệt độ 21 độ. Bạn nên về trước 16 giờ 45 để tránh mưa và giờ cao điểm. Nếu về muộn hơn, hãy mang áo mưa và tránh đường Nguyễn Trãi vì thường ngập và tắc.", sizeof(view.answer));
        refreshAiChat(view);
        aiTurns[aiTurnCount - 1].shownAnswerBytes = strlen(view.answer); renderAiMessage(aiTurnCount - 1, true, false);
        lv_obj_update_layout(aiChatList); lv_obj_scroll_to_y(aiChatList, LV_COORD_MAX, LV_ANIM_OFF);
        lv_obj_set_hidden(aiListening, !is("aihold"));
    } else if (is("qs")) { page(0); refreshQuickSettings(); lv_label_set_text(qsStatus, "17:24 · 82%"); lv_obj_set_hidden(qsPanel, false); lv_obj_move_foreground(qsPanel); }
    else if (is("info")) { page(0); openInfoPanel(); }
    else if (is("pin")) { page(0); showPinPanel(); }
    else if (is("lock")) { page(0); lv_obj_set_hidden(lockPinButton, false); lv_obj_set_hidden(lockSheet, false); lv_obj_move_foreground(lockSheet); }
    else if (is("pairing")) { page(0); lv_label_set_text(pairingCode, "482 913"); lv_obj_set_hidden(pairingPanel, false); }
    else return false;
    return true;
}

void sendPicture(const char* name) {
    lv_refr_now(nullptr);
    const uint16_t* pixels = transitionScreen();
    if (!pixels) return;
    static unsigned char text[900];
    Serial.printf("SHOT %s\n", name);
    for (int y = 0; y < 240; ++y) {
        size_t used = 0;
        mbedtls_base64_encode(text, sizeof(text) - 1, &used, reinterpret_cast<const uint8_t*>(pixels + y * 320), 640);
        text[used] = 0;
        Serial.printf("PX %d %s\n", y, reinterpret_cast<char*>(text));
        delay(1);
    }
    // Where each press would go, on a 4 px grid: the host colours the touch map with it.
    static lv_obj_t* seen[64]; size_t known = 0;
    for (int y = 2; y < 240; y += 4) {
        Serial.printf("HIT %d ", y);
        for (int x = 2; x < 320; x += 4) {
            auto obj = touchTarget(touchAim({x, y})); size_t index = 0;
            if (obj) {
                while (index < known && seen[index] != obj) ++index;
                if (index == known && known < 64) seen[known++] = obj;
            }
            Serial.print(obj ? char('A' + index % 26) : '.');
        }
        Serial.println();
    }
    for (size_t i = 0; i < known; ++i) {
        lv_area_t a; lv_obj_get_coords(seen[i], &a);
        Serial.printf("TARGET %c %d %d %d %d\n", char('A' + i % 26), int(a.x1), int(a.y1), int(lv_area_get_width(&a)), int(lv_area_get_height(&a)));
    }
    Serial.println("SHOT END");
}
}
}  // namespace hud_ui

// "SLIDE N 130": stop 130 px into the slide to the next (N) or previous (P) page, read the
// panel's own memory back and send the picture the panel shows.
static bool slideTest(const char* command) {
    char direction; int amount;
    if (sscanf(command, "SLIDE %c %d", &direction, &amount) != 2) return false;
    using namespace hud_ui;
    const int from = currentPage, to = (from + (direction == 'N' ? 1 : NORMAL_PAGES - 1)) % NORMAL_PAGES;
    transitionDragStart(direction == 'N' ? Motion::NextPage : Motion::PreviousPage, page, from, to);
    const uint32_t start = millis();
    while (millis() - start < 400) { transitionDragTo(float(amount)); transitionTick(); }
    static uint16_t row[320], out[320]; static unsigned char text[900];
    Serial.printf("SHOT slide%c%d\n", direction, amount);
    for (int y = 0; y < 240; ++y) {
        if (!lcdDmaReadRow(y, row)) Serial.println("READ FAILED");
        for (int x = 0; x < 320; ++x) out[x] = row[(x + (direction == 'N' ? amount : 320 - amount)) % 320];
        size_t used = 0;
        mbedtls_base64_encode(text, sizeof(text) - 1, &used, reinterpret_cast<const uint8_t*>(out), 640);
        text[used] = 0;
        Serial.printf("PX %d %s\n", y, reinterpret_cast<char*>(text));
        delay(1);
    }
    transitionDragEnd(-5);                  // flick back to where it came from
    Serial.println("SHOT END");
    return true;
}

// "TEAR": slides pages back and forth with uneven steps, as a finger does, and compares the
// panel's memory with the expected picture along the way.
static void tearTest() {
    using namespace hud_ui;
    transitionFinish(); lv_refr_now(nullptr);
    Serial.printf("TEAR idle: %d wrong pixels\n", transitionErrors());
    for (int round = 0; round < 8; ++round) {
        const bool next = round != 3 && round != 5;
        const int from = currentPage, to = (from + (next ? 1 : NORMAL_PAGES - 1)) % NORMAL_PAGES;
        transitionDragStart(next ? Motion::NextPage : Motion::PreviousPage, page, from, to);
        int worst = 0;
        for (int stop = 0; stop < 4; ++stop) {
            const int amount = 15 + int(esp_random() % 290);
            const uint32_t start = millis();
            while (millis() - start < 150) { transitionDragTo(float(amount)); transitionTick(); }
            worst = std::max(worst, transitionErrors());
        }
        transitionDragEnd(round == 6 ? -2 : 2);
        while (transitionActive()) transitionTick();
        lv_refr_now(nullptr);
        Serial.printf("TEAR %d->%d: %d wrong pixels while sliding, %d after\n", from, to, worst, transitionErrors());
    }
    Serial.println("SHOT END");
}

// "SHOT <name>": draw a sample screen and send it. "SHOW <name>": only draw it.
bool companionUiTestCommand(const char* command) {
    if (slideTest(command)) return true;
    if (!strcmp(command, "TEAR")) { tearTest(); return true; }
    if (strncmp(command, "SHOT ", 5) && strncmp(command, "SHOW ", 5)) return false;
    if (strcmp(command + 5, "now") && !hud_ui::screen(command + 5)) { Serial.println("Unknown screen"); return true; }
    if (command[3] == 'T') hud_ui::sendPicture(command + 5);
    return true;
}
#endif
