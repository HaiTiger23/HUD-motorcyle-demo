#include "apps.h"

// Hourly forecast from the phone: twelve hours at once, nothing to scroll.
namespace hud_ui {
namespace {
uint32_t shown = UINT32_MAX; int shownHour = -1; bool asked = false; uint32_t openedAt = 0; bool late = false;

const lv_image_dsc_t* picture(uint8_t kind, bool big) {
    static const lv_image_dsc_t* const small[] = {&weather_clear, &weather_partly, &weather_cloud, &weather_fog, &weather_rain, &weather_storm};
    static const lv_image_dsc_t* const large[] = {&weather_clear_big, &weather_partly_big, &weather_cloud_big, &weather_fog_big, &weather_rain_big, &weather_storm_big};
    const int sky = std::min(int(kind & 0x7F), 5);
    if (kind & 0x80 && sky < 2) return big ? (sky ? &weather_partly_night_big : &weather_night_big) : (sky ? &weather_partly_night : &weather_night);
    return big ? large[sky] : small[sky];
}
const char* words(uint8_t kind) {
    const char* const text[] = {"Trời quang", "Ít mây", "Nhiều mây", "Sương mù", "Có mưa", "Mưa dông"};
    return text[std::min(int(kind & 0x7F), 5)];
}

void open(lv_obj_t* page, bool fresh) {
    if (fresh) { asked = false; openedAt = millis(); late = false; }
    const auto& weather = appData().weather;
    shown = appLinkRevision(); shownHour = -1;
    const int passed = weather.count ? int((millis() - appLinkWeatherAt()) / 3600000UL) : 0;
    const int left = weather.count - passed;
    if (left < 1) {
        WeatherInfo now{}; char text[24] = "--";
        if (navStreamWeather(now)) snprintf(text, sizeof(text), "%d°", (now.tempTenths + (now.tempTenths >= 0 ? 5 : -5)) / 10);
        centred(page, 14, text, WHITE, &hud_font_num_52);
        centred(page, 82, late ? "Chưa có dự báo theo giờ" : "Đang lấy dự báo...", WHITE);
        if (late) centred(page, 112, "Mở HUD Connect bản mới trên iPhone\nvà bật định vị, có mạng.", MUTED, &hud_font_vietnamese_14);
        return;
    }
    shownHour = passed;
    const auto& now = weather.hours[passed];
    auto image = lv_image_create(page); lv_image_set_src(image, picture(now.kind, true)); lv_obj_set_pos(image, 4, 2);
    char text[64]; snprintf(text, sizeof(text), "%d°", now.temperature);
    label(page, 68, 6, 96, text, WHITE, &hud_font_num_52);
    auto place = label(page, 166, 5, 134, weather.place[0] ? weather.place : "Nơi bạn đang ở", WHITE);
    lv_label_set_long_mode(place, LV_LABEL_LONG_MODE_DOTS); lv_obj_set_height(place, 25);
    int low = 99, high = -99;
    for (int i = passed; i < weather.count; ++i) { low = std::min<int>(low, weather.hours[i].temperature); high = std::max<int>(high, weather.hours[i].temperature); }
    snprintf(text, sizeof(text), "%s %d-%d°", words(now.kind), low, high);
    auto summary = label(page, 166, 31, 134, text, MUTED, &hud_font_vietnamese_14);
    lv_label_set_long_mode(summary, LV_LABEL_LONG_MODE_DOTS); lv_obj_set_height(summary, 20);
    auto card = appCard(page, 62, 138); lv_obj_set_width(card, 300);
    for (int i = 0; i < 12 && i < left; ++i) {
        const auto& hour = weather.hours[passed + i];
        const int x = i % 6 * 50, y = i / 6 * 69 + 2;
        snprintf(text, sizeof(text), "%dh", (weather.startHour + passed + i) % 24);
        auto when = label(card, x, y, 50, i ? text : "Giờ", i ? MUTED : CYAN, &hud_font_vietnamese_14);
        auto icon = lv_image_create(card); lv_image_set_src(icon, picture(hour.kind, false)); lv_obj_set_pos(icon, x + 11, y + 17);
        const bool wet = hour.rain >= 40;       // the chance of rain matters more than the degrees then
        if (wet) snprintf(text, sizeof(text), "%d%%", hour.rain); else snprintf(text, sizeof(text), "%d°", hour.temperature);
        auto degrees = label(card, x, y + 47, 50, text, wet ? CYAN : WHITE, &hud_font_num_14);
        for (auto line : {when, degrees}) lv_obj_set_style_text_align(line, LV_TEXT_ALIGN_CENTER, 0);
    }
}

void tick(uint32_t now) {
    if (!asked) { asked = true; appLinkSend(hudapps::Topic::Weather, 0); }
    const auto& weather = appData().weather;
    const int passed = weather.count ? int((now - appLinkWeatherAt()) / 3600000UL) : 0;
    const bool timeOut = !late && shownHour < 0 && now - openedAt > 8000;
    if (timeOut) late = true;
    if (timeOut || (shownHour >= 0 && passed != shownHour) || (shown != appLinkRevision() && appLinkStateAt(hudapps::Topic::Weather))) appRebuild();
}
}
const App weatherApp{open, tick, nullptr, nullptr};
}  // namespace hud_ui
