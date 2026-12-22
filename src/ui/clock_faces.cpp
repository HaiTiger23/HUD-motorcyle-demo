#include "../companion_ui_internal.h"

namespace hud_ui {
void updateSpeedFaces(uint32_t now) {
    const auto face = hudSettingsGet().face;
    if (face != SPEED_DIGITAL_FACE && face != SPEED_DIAL_FACE) return;
    static uint32_t lastRender = 0;
    if (now - lastRender < 50) return; // Smooth needle without redrawing on every LVGL loop.
    lastRender = now;
    const int tenths = navStreamSpeedTenths();
    const bool valid = tenths >= 0;
    const int rounded = valid ? (tenths + 5) / 10 : 0;
    if (face == SPEED_DIGITAL_FACE) {
        if (valid) {
            lv_label_set_text_fmt(speedDigitalValue, "%d", rounded);
            lv_label_set_text(speedDigitalStatus, rounded == 0 ? "GPS hợp lệ · đang đứng yên" : "GPS · cập nhật trực tiếp");
        } else {
            lv_label_set_text(speedDigitalValue, "---");
            lv_label_set_text(speedDigitalStatus, "GPS/Bluetooth không có dữ liệu mới");
        }
        return;
    }
    if (!valid) {
        speedDialDisplayed = -1;
        lv_label_set_text(speedDialValue, "---");
        lv_obj_set_hidden(speedDialNeedle, true);
        return;
    }
    const float target = std::min(160.0f, tenths / 10.0f);
    if (speedDialDisplayed < 0) speedDialDisplayed = target;
    const float elapsed = speedDialUpdatedAt ? std::min(0.25f, (now - speedDialUpdatedAt) / 1000.0f) : 0.0f;
    speedDialUpdatedAt = now;
    const float maximumStep = std::max(1.0f, elapsed * 45.0f);
    speedDialDisplayed += std::max(-maximumStep, std::min(maximumStep, target - speedDialDisplayed));
    const float angle = (135.0f + 270.0f * speedDialDisplayed / 160.0f) * 3.14159265f / 180.0f;
    speedDialNeedlePoints[0] = {100, 100};
    speedDialNeedlePoints[1] = {100 + int(57 * cosf(angle)), 100 + int(57 * sinf(angle))};
    lv_line_set_points(speedDialNeedle, speedDialNeedlePoints, 2);
    lv_obj_set_hidden(speedDialNeedle, false);
    lv_label_set_text_fmt(speedDialValue, "%d", rounded);
}

void formatDistance(char* out, size_t size, uint32_t metres) {
    if (metres < 1000) snprintf(out, size, "%u m", unsigned(metres < 100 ? metres : metres / 10 * 10));
    else if (metres < 10000) snprintf(out, size, "%u,%u km", unsigned(metres / 1000), unsigned(metres % 1000 / 100));
    else snprintf(out, size, "%u km", unsigned((metres + 500) / 1000));
}

// "12,4 km" ridden today (phone GPS), "--" when unknown or from another day.
bool todayMetres(uint32_t& metres) {
    TodayDistance today{};
    if (!navStreamToday(today) || !clockValid) return false;
    const time_t local = time(nullptr) + utcOffset; tm d{}; gmtime_r(&local, &d);
    const uint32_t key = uint32_t(d.tm_year + 1900) * 10000 + (d.tm_mon + 1) * 100 + d.tm_mday;
    metres = today.dayKey == key ? today.metres : 0;
    return true;
}
bool todayText(char* out, size_t size) {
    uint32_t metres = 0;
    if (!todayMetres(metres)) { strlcpy(out, "--", size); return false; }
    formatDistance(out, size, metres);
    return true;
}

// Rain line shared by the riding face and the trip-start warning.
bool weatherText(char* out, size_t size, bool& rainy) {
    WeatherInfo w{};
    rainy = false;
    if (!navStreamWeather(w)) { out[0] = 0; return false; }
    const int temp = (w.tempTenths + (w.tempTenths >= 0 ? 5 : -5)) / 10;
    rainy = w.rainKnown && w.rainChance >= 40 && w.rainInMinutes != 0xFFFF;
    // No rain outlook (fetch failed or older than 3 h): show the temperature only and
    // never claim "no rain" from data we do not have.
    if (!w.rainKnown) snprintf(out, size, w.stale ? "%d° · số liệu cũ" : "%d°", temp);
    else if (!rainy) snprintf(out, size, "%d° · Không mưa", temp);
    else if (w.rainInMinutes < 30) snprintf(out, size, "Đang/sắp mưa %u%%", unsigned(w.rainChance));
    else if (clockValid) {
        const time_t at = time(nullptr) + utcOffset + w.rainInMinutes * 60; tm d{}; gmtime_r(&at, &d);
        snprintf(out, size, "Mưa %u%% lúc %dh", unsigned(w.rainChance), d.tm_hour);
    } else snprintf(out, size, "Mưa %u%% trong %u phút", unsigned(w.rainChance), unsigned(w.rainInMinutes));
    return true;
}

// Short form for pills and one-line faces: "28°", or "Mưa 70%" when rain is likely.
// Falls back to the last known temperature; "--" only when nothing was ever received.
bool weatherBrief(char* out, size_t size, bool& rainy, bool& stale) {
    WeatherInfo w{};
    rainy = stale = false;
    if (!navStreamWeather(w)) { strlcpy(out, "--", size); return false; }
    stale = w.stale;
    rainy = w.rainKnown && w.rainChance >= 40 && w.rainInMinutes != 0xFFFF;
    if (rainy) snprintf(out, size, "Mưa %u%%", unsigned(w.rainChance));
    else snprintf(out, size, "%d°", (w.tempTenths + (w.tempTenths >= 0 ? 5 : -5)) / 10);
    return true;
}

void showRainWarning(const char* text) {
    if (quietNotices || lv_obj_is_visible(pairingPanel)) return;
    popupUid = 0;
    setPopupBadge("weather", "!", 0xF5A623);
    setFontSafeText(popupSender, "Thời tiết", true);
    setFontSafeText(popupAppName, "Cảnh báo mưa", true);
    lv_obj_set_style_text_font(popupText, &hud_font_vietnamese, 0);
    lv_obj_set_width(popupText, mapFull ? 208 : 288);
    char popup[160];
    snprintf(popup, sizeof(popup), "%s\nNhớ mang áo mưa", text);
    setFontSafeText(popupText, popup, false);
    revealPopup(10000);
    wakeRequested = true;
}

void updateRideFace(uint32_t now) {
    static uint32_t last = 0;
    if (now - last < 250) return;
    last = now;
    TripInfo trip{};
    const bool tripActive = navStreamTrip(trip) || mapTripActive;
    // Trips always switch to the ride face; it can also be the chosen default face.
    const bool active = tripActive || hudSettingsGet().face == RIDE_FACE;
    if (tripActive != rideTrip) {
        rideTrip = tripActive;
        if (tripActive && !rainWarned) {
            char text[64]; bool rainy = false;
            if (weatherText(text, sizeof(text), rainy) && rainy) showRainWarning(text);
            rainWarned = true;
        }
        if (!tripActive) rainWarned = false;
    }
    if (active != rideVisible) {
        rideVisible = active;
        lv_obj_set_hidden(rideFace, !active);
        applySettings();        // the ride face may be see-through: hide the clock under it
        if (active) lv_obj_move_foreground(rideFace);
    }
    if (!active) return;
    const int tenths = navStreamSpeedTenths();
    SafetyInfo safety{};
    const bool hasSafety = navStreamSafety(safety);
    char text[96]; bool rainy = false;
    if (tenths >= 0) snprintf(text, sizeof(text), "%d", (tenths + 5) / 10); else strlcpy(text, "--", sizeof(text));
    setIfChanged(rideSpeed, text);
    const bool speedWarn = hasSafety ? safety.overspeed : (tenths > 600);
    const int fill = tenths >= 0 ? std::min(100, (tenths + 5) / 10) : 0;
    if (lv_bar_get_value(rideSpeedBar) != fill) lv_bar_set_value(rideSpeedBar, fill, LV_ANIM_OFF);
    const lv_color_t barColor = lv_color_hex(speedWarn ? 0xFF3B30 : 0x30D159);
    if (!lv_color_eq(lv_obj_get_style_bg_color(rideSpeedBar, LV_PART_INDICATOR), barColor)) lv_obj_set_style_bg_color(rideSpeedBar, barColor, LV_PART_INDICATOR);
    textColorIfChanged(rideSpeed, speedWarn ? 0xFF3B30 : WHITE);
    if (rideLimitSign) {
        const bool showLimit = hasSafety && safety.speedLimitKmh > 0;
        lv_obj_set_hidden(rideLimitSign, !showLimit);
        lv_obj_set_hidden(rideDate, showLimit);      // same place
        if (showLimit && rideLimitLabel) {
            snprintf(text, sizeof(text), "%u", unsigned(safety.speedLimitKmh));
            setIfChanged(rideLimitLabel, text);
            styleLimitSign(rideLimitSign, safety);
        }
    }
    if (rideCameraLabel) {
        const bool showCam = hasSafety && safety.cameraWarning && safety.cameraMetres < 0xFFFF;
        lv_obj_set_hidden(rideCameraLabel, !showCam);
        if (showCam) {
            uint32_t bg = 0xB91C1C, border = 0xFF453A;
            formatHazardPill(safety.hazardKind, safety.cameraMetres, true, text, sizeof(text), bg, border);
            bgColorIfChanged(rideCameraLabel, bg);
            setIfChanged(rideCameraLabel, text);
        }
    }
    weatherText(text, sizeof(text), rainy);
    setIfChanged(rideWeather, text);
    const uint32_t soft = softInk();
    textColorIfChanged(rideWeather, rainy ? 0xF5B83D : soft);
    for (auto obj : {rideUnit, rideDate, rideLeftTitle}) textColorIfChanged(obj, soft);
    // Over a photo the turn card needs a dark backing; the faint theme tint vanishes on bright images.
    bgColorIfChanged(rideCard, photoShown() ? 0x000000 : PANEL);
    const lv_opa_t cardOpa = photoShown() ? 140 : LV_OPA_COVER;
    if (lv_obj_get_style_bg_opa(rideCard, LV_PART_MAIN) != cardOpa) lv_obj_set_style_bg_opa(rideCard, cardOpa, 0);
    bgColorIfChanged(rideArrow, tripActive ? 0x45D483 : BUTTON);
    textColorIfChanged(rideArrowIcon, tripActive ? 0x04170C : MUTED);
    const bool twoTurns = trip.active && trip.followingManeuver != 255;
    lv_obj_set_y(rideStreet, twoTurns ? 30 : 42);
    showFollowingTurn(rideThen, trip, twoTurns);
    if (!tripActive && ancsNavActive) {
        setIfChanged(rideLeftTitle, "Không cần app");
        setIfChanged(rideLeft, appName(navigationNotice.app));
        showDistance(rideTurn, ancsNavCue.distanceText[0] ? ancsNavCue.distanceText : (ancsNavCue.maneuver == 6 ? "Đến nơi" : "Sắp rẽ"));
        setStreet(rideStreet, ancsNavCue.instruction, false);
        setTurnIcon(rideTurnIcon, ancsNavCue.maneuver < TURN_KINDS ? ancsNavCue.maneuver : 0);
        bgColorIfChanged(rideArrow, 0x45D483);
        textColorIfChanged(rideArrowIcon, 0x04170C);
    } else if (!tripActive) {
        // Default ride face without a trip: today's distance and a hint to start one.
        setIfChanged(rideLeftTitle, "Hôm nay");
        todayText(text, sizeof(text));
        setIfChanged(rideLeft, text);
        showDistance(rideTurn, "Chưa có chuyến đi");
        setStreet(rideStreet, "Chạm để chọn điểm đến", false);
        setIfChanged(rideArrowIcon, LV_SYMBOL_GPS); setTurnIcon(rideTurnIcon, -1);
    } else if (trip.active) {
        formatDistance(text, sizeof(text), trip.remainingMetres);
        setIfChanged(rideLeft, text);
        if (trip.simulating) strlcpy(text,"Chạy thử",sizeof(text));
        else if (trip.etaMinute < 1440) snprintf(text, sizeof(text), "Còn lại · đến %02u:%02u", unsigned(trip.etaMinute / 60), unsigned(trip.etaMinute % 60));
        else strlcpy(text, "Còn lại", sizeof(text));
        setIfChanged(rideLeftTitle, text);
        if (trip.maneuver == 6 && trip.turnMetres <= 30) strlcpy(text, "Đã đến nơi", sizeof(text));
        else formatDistance(text, sizeof(text), trip.turnMetres);
        showDistance(rideTurn, text);
        setStreet(rideStreet, trip.instruction, twoTurns);
        static const char* icons[] = {LV_SYMBOL_UP, LV_SYMBOL_LEFT, LV_SYMBOL_RIGHT, LV_SYMBOL_LEFT, LV_SYMBOL_RIGHT, LV_SYMBOL_REFRESH, LV_SYMBOL_GPS};
        (void)icons; setTurnIcon(rideTurnIcon, trip.maneuver < TURN_KINDS ? trip.maneuver : 0);
    } else {
        setIfChanged(rideLeft, "--");
        setIfChanged(rideLeftTitle, "Còn lại");
        showDistance(rideTurn, "Đang dẫn đường");
        if (hasGoogleGuide) setStreet(rideStreet, googleGuide.message[0] ? googleGuide.message : googleGuide.title, false);
        else setStreet(rideStreet, "Xem chi tiết ở trang Bản đồ", false);
        setIfChanged(rideArrowIcon, LV_SYMBOL_GPS); setTurnIcon(rideTurnIcon, -1);
    }
}

// Day/night backlight from the phone's sunrise/sunset (fallback 06:00/18:00),
// ramped over 40 minutes so the change is never sudden.
uint8_t autoBrightnessLevel() {
    const uint8_t manual = hudHardwareSettingsGet().brightness;
    if (!hudAutoBrightness() || !clockValid) return manual;
    WeatherInfo w{};
    int rise = 6 * 60, set = 18 * 60;
    if (navStreamWeather(w) && w.sunriseMinute < 1440 && w.sunsetMinute < 1440 && w.sunriseMinute < w.sunsetMinute) {
        rise = w.sunriseMinute; set = w.sunsetMinute;
    }
    const time_t local = time(nullptr) + utcOffset; tm d{}; gmtime_r(&local, &d);
    const float minute = d.tm_hour * 60 + d.tm_min + d.tm_sec / 60.0f;
    constexpr float DAY = 80, NIGHT = 22, RAMP = 40;
    auto ramp = [&](float centre) { return std::max(0.0f, std::min(1.0f, (minute - (centre - RAMP / 2)) / RAMP)); };
    const float day = ramp(rise) * (1 - ramp(set)); // 0 night .. 1 day
    return uint8_t(NIGHT + (DAY - NIGHT) * day + 0.5f);
}

lv_obj_t* shade(lv_obj_t* parent, int y, int height, lv_opa_t top, lv_opa_t bottom) {
    auto obj = box(parent, 0, y, 320, height, 0x000000);
    lv_obj_set_style_radius(obj, 0, 0);
    lv_obj_set_style_bg_grad_color(obj, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_grad_dir(obj, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_main_opa(obj, top, 0);
    lv_obj_set_style_bg_grad_opa(obj, bottom, 0);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    return obj;
}

// The same four gauges stand around the classic dial.
lv_obj_t *dialRings[4], *dialRingValues[4];

lv_obj_t* igRing(lv_obj_t* parent, int x, int y, uint32_t color, const char* caption, lv_obj_t*& value, int size = 70) {
    auto arc = lv_arc_create(parent);
    lv_obj_set_pos(arc, x, y); lv_obj_set_size(arc, size, size);
    lv_arc_set_bg_angles(arc, 0, 360); lv_arc_set_rotation(arc, 270);
    lv_arc_set_range(arc, 0, 100); lv_arc_set_value(arc, 0);
    lv_obj_remove_style(arc, nullptr, LV_PART_KNOB);
    lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(arc, 7, LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc, 7, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, lv_color_hex(color), LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, lv_color_hex(color), LV_PART_MAIN);
    lv_obj_set_style_arc_opa(arc, 60, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(arc, LV_OPA_TRANSP, 0);
    value = label(arc, 0, size / 2 - 21, size, "--", 0xFFFFFF, textFont);
    lv_obj_set_style_text_align(value, LV_TEXT_ALIGN_CENTER, 0);
    auto cap = label(arc, 0, size / 2 + 2, size, caption, color, &hud_font_vietnamese_14);
    lv_obj_set_style_text_align(cap, LV_TEXT_ALIGN_CENTER, 0);
    return arc;
}

// Infograph: big time and date on top, one wide complication, four ring gauges.
void buildInfograph() {
    igFace = lv_obj_create(wallFace);
    lv_obj_remove_style_all(igFace);
    lv_obj_set_size(igFace, 320, 240);
    lv_obj_remove_flag(igFace, LV_OBJ_FLAG_CLICKABLE);
    igTime = label(igFace, 0, 28, 320, "--:--", 0xFFFFFF, &hud_font_clock_80);
    lv_obj_set_style_text_align(igTime, LV_TEXT_ALIGN_CENTER, 0);
    igDay = label(igFace, 14, 4, 200, "", CYAN, textFont);
    igDate = label(igFace, 0, 0, 10, "", 0xFFFFFF, textFont);      // part of igDay now
    lv_obj_set_hidden(igDate, true);
    igCard = box(igFace, 10, 114, 300, 38, 0x202022);
    lv_obj_set_style_radius(igCard, 19, 0);
    lv_obj_remove_flag(igCard, LV_OBJ_FLAG_CLICKABLE);
    igCardTitle = label(igCard, 0, 0, 10, "", 0x64D2FF, &hud_font_vietnamese_14);
    lv_obj_set_hidden(igCardTitle, true);
    igCardValue = label(igCard, 16, 6, 190, "--", 0xFFFFFF, textFont);
    lv_label_set_long_mode(igCardValue, LV_LABEL_LONG_MODE_DOTS); lv_obj_set_height(igCardValue, 25);
    igCardSub = label(igCard, 206, 9, 80, "", 0x98989D, &hud_font_vietnamese_14);
    lv_obj_set_style_text_align(igCardSub, LV_TEXT_ALIGN_RIGHT, 0);
    const uint32_t colors[] = {0x30D159, 0xFF9F0B, 0x64D2FF, 0xFF453A};
    const char* captions[] = {"pin", "km", "âm", "tin"};
    for (int i = 0; i < 4; ++i) igRings[i] = igRing(igFace, 10 + i * 78, 160, colors[i], captions[i], igRingValues[i]);
    lv_obj_set_hidden(igFace, true);
    dialRingBox = box(pages[0], 0, 0, 300, 200, BG);
    lv_obj_set_style_bg_opa(dialRingBox, LV_OPA_TRANSP, 0);
    lv_obj_remove_flag(dialRingBox, LV_OBJ_FLAG_CLICKABLE);
    for (int i = 0; i < 4; ++i) {
        dialRings[i] = igRing(dialRingBox, i % 2 ? 238 : 0, i < 2 ? 0 : 138, colors[i], captions[i], dialRingValues[i], 62);
        lv_obj_set_style_text_color(dialRingValues[i], lv_color_hex(WHITE), 0);
    }
    lv_obj_move_to_index(dialRingBox, 0);
    lv_obj_set_hidden(dialRingBox, true);
}

void setLunarRing(int day, int month, bool leap) {
    char text[16]; snprintf(text, sizeof(text), "%d/%d%s", day, month, leap ? "N" : "");
    for (auto value : {igRingValues[2], dialRingValues[2]}) {
        setIfChanged(value, text);
        const bool wide = strlen(text) > 4;           // the ring leaves about 54 px
        lv_obj_set_style_text_font(value, wide ? &hud_font_vietnamese_14 : textFont, 0);
        lv_obj_set_y(value, (value == dialRingValues[2] ? 10 : 14) + (wide ? 3 : 0));
    }
    for (auto ring : {igRings[2], dialRings[2]}) lv_arc_set_value(ring, day * 100 / 30);
}

// Full-screen faces follow the theme on a colour background (light themes stay light)
// and use white-on-dark over a photo.
void applyFullFaceColors(bool photo) {
    const bool light = !photo && hudSettingsGet().theme >= 4;
    const uint32_t ink = photo ? 0xFFFFFF : WHITE, soft = photo ? 0xD8D8DC : MUTED;
    for (auto obj : {igTime, igDate, igCardValue, igRingValues[0], igRingValues[1], igRingValues[2], igRingValues[3], wallDate})
        textColorIfChanged(obj, ink);
    textColorIfChanged(igCardSub, soft);
    // Over a photo: dark glass, not white glass (white text on white glass vanishes on bright images).
    bgColorIfChanged(igCard, photo ? 0x000000 : light ? PANEL : 0x202022);
    lv_obj_set_style_bg_opa(igCard, photo ? 130 : LV_OPA_COVER, 0);
    // iPhone face: a white clock would vanish on a light background.
    const uint32_t clock = wallpaperColor();
    textColorIfChanged(wallClock, light && clock == 0xFFFFFF ? WHITE : clock);
    for (int i = 0; i < 3; ++i) {
        bgColorIfChanged(wallPills[i], photo ? 0x000000 : PANEL);
        lv_obj_set_style_bg_opa(wallPills[i], photo ? 130 : LV_OPA_COVER, 0);
        textColorIfChanged(wallPillValues[i], ink);
        textColorIfChanged(lv_obj_get_child(wallPills[i], 0), soft);
    }
    // Backdrop: theme background (dark twin over photos is handled by the photo itself).
    bgColorIfChanged(wallFace, BG);
    lv_obj_set_style_bg_grad_dir(wallFace, LV_GRAD_DIR_NONE, 0);
}

void arcIfChanged(lv_obj_t* arc, int value) {
    value = std::max(0, std::min(100, value));
    if (lv_arc_get_value(arc) != value) lv_arc_set_value(arc, value);
}

static void updateRings(lv_obj_t* const* rings, lv_obj_t* const* values);

void updateInfograph() {
    char text[64]; bool rainy = false;
    WeatherInfo w{};
    if (navStreamWeather(w)) {
        weatherText(text, sizeof(text), rainy);
        setIfChanged(igCardValue, text);
        textColorIfChanged(igCardValue, rainy ? 0xF5A623 : (wallpaperBackground() && wallpaperHas() ? 0xFFFFFF : WHITE));
        if (w.sunriseMinute < 1440 && w.sunsetMinute < 1440)
            {
            // Whichever comes next: sunrise at night, sunset by day.
            const time_t at = time(nullptr) + utcOffset; tm d{}; gmtime_r(&at, &d);
            const int minute = d.tm_hour * 60 + d.tm_min;
            const bool day = clockValid && minute >= w.sunriseMinute && minute < w.sunsetMinute;
            const unsigned next = day ? w.sunsetMinute : w.sunriseMinute;
            snprintf(text, sizeof(text), "%s %02u:%02u", day ? "Lặn" : "Mọc", next / 60, next % 60);
        }
        else text[0] = 0;
        setIfChanged(igCardSub, text);
    } else {
        setIfChanged(igCardValue, "Chưa có thời tiết");
        setIfChanged(igCardSub, "");
    }
    updateRings(igRings, igRingValues);
}

void updateDialRings() { updateRings(dialRings, dialRingValues); }

static void updateRings(lv_obj_t* const* rings, lv_obj_t* const* values) {
    char text[16];
    const BatteryStatus bat = batteryRead();
    if (bat.percent >= 0) snprintf(text, sizeof(text), "%d", bat.percent); else strlcpy(text, "--", sizeof(text));
    setIfChanged(values[0], text);
    arcIfChanged(rings[0], std::max(0, bat.percent));
    uint32_t metres = 0;
    todayMetres(metres);   // 0 for a previous day's figure, same rule as the other faces
    if (metres >= 10000) snprintf(text, sizeof(text), "%u", unsigned((metres + 500) / 1000));
    else snprintf(text, sizeof(text), "%u,%u", unsigned(metres / 1000), unsigned(metres % 1000 / 100));
    setIfChanged(values[1], text);
    arcIfChanged(rings[1], int(metres / 10 / KM_GOAL));
    snprintf(text, sizeof(text), "%u", unsigned(count));
    setIfChanged(values[3], text);
    arcIfChanged(rings[3], int(std::min<size_t>(count, 10) * 10));
}

void buildWallFace() {
    wallFace = box(root, 0, 0, 320, 240, 0x16264A);
    lv_obj_set_style_radius(wallFace, 0, 0);
    // Default backdrop until a photo arrives: deep blue night gradient.
    lv_obj_set_style_bg_grad_color(wallFace, lv_color_hex(0x05070C), 0);
    lv_obj_set_style_bg_grad_dir(wallFace, LV_GRAD_DIR_VER, 0);
    lv_obj_remove_flag(wallFace, LV_OBJ_FLAG_CLICKABLE);
    wallImage = lv_image_create(wallFace);
    lv_obj_set_pos(wallImage, 0, 0);
    lv_obj_set_hidden(wallImage, true);
    wallDim = shade(wallFace, 0, 240, 110, 110);          // even dim behind classic faces
    wallTopShade = shade(wallFace, 0, 110, 150, 0);       // lock layout: date and status bar
    wallBottomShade = shade(wallFace, 130, 110, 0, 190);  // lock layout: widget row
    wallDate = label(wallFace, 0, 22, 320, "", 0xFFFFFF, textFont);
    lv_obj_set_style_text_align(wallDate, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_opa(wallDate, 230, 0);
    wallClock = label(wallFace, 0, 46, 320, "--:--", 0xFFFFFF, &hud_font_clock_110);
    lv_obj_set_style_text_align(wallClock, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_letter_space(wallClock, -2, 0);
    wallHint = label(wallFace, 0, 150, 320, "Chọn ảnh nền trong app HUD Connect", 0xFFFFFF, &hud_font_vietnamese_14);
    lv_obj_set_style_text_align(wallHint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_opa(wallHint, 170, 0);
    // Glass widgets, like the iOS lock screen widget row.
    const char* titles[] = {"Thời tiết", "Âm lịch", "Hôm nay"};
    for (int i = 0; i < 3; ++i) {
        auto pill = box(wallFace, 10 + i * 102, 172, 96, 58, 0x202022);
        wallPills[i] = pill;
        lv_obj_set_style_radius(pill, 20, 0);
        lv_obj_set_style_bg_opa(pill, 46, 0);
        lv_obj_remove_flag(pill, LV_OBJ_FLAG_CLICKABLE);
        auto title = label(pill, 0, 32, 96, titles[i], 0xFFFFFF, &hud_font_vietnamese_14);
        lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
        wallPillValues[i] = label(pill, 4, 7, 88, "--", 0xFFFFFF, textFont);
        lv_obj_set_style_text_align(wallPillValues[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(wallPillValues[i], LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_height(wallPillValues[i], 25);
    }
    buildInfograph();
    lv_obj_move_to_index(wallFace, 0); // under the status bar and pages
    lv_obj_set_hidden(wallFace, true);
}

void setIfChanged(lv_obj_t* obj, const char* text) {
    if (strcmp(lv_label_get_text(obj), text)) lv_label_set_text(obj, text);
}

// Shading is baked into a copy of the photo (uniform dim behind classic faces, top and
// bottom fades for the iPhone face) so each frame is a plain image copy instead of
// alpha-blending full-screen overlays, which cost >100 ms per frame.
const uint16_t* bakeWallpaper(int layout) {
    static uint16_t* shaded = static_cast<uint16_t*>(heap_caps_malloc(WALL_W * WALL_H * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    const uint16_t* src = wallpaperPixels();
    if (!shaded || !src) return src;
    static int bakedLayout = -1; static uint32_t bakedRevision = 0;
    const int shadeKind = layout == 2 ? 2 : 1;
    if (bakedLayout == shadeKind && bakedRevision == wallpaperRevision()) return shaded;
    bakedLayout = shadeKind; bakedRevision = wallpaperRevision();
    for (int y = 0; y < WALL_H; ++y) {
        int alpha = 110;                                   // classic faces: ~43% dim
        if (layout == 2) alpha = y < 110 ? 150 * (110 - y) / 110 : y >= 130 ? 190 * (y - 130) / 110 : 0;
        const uint32_t keep = 256 - alpha * 256 / 255;
        const uint16_t* in = src + y * WALL_W;
        uint16_t* out = shaded + y * WALL_W;
        for (int x = 0; x < WALL_W; ++x) {
            const uint32_t p = in[x];
            out[x] = uint16_t((((p >> 11) * keep >> 8) << 11) | ((((p >> 5) & 63) * keep >> 8) << 5) | ((p & 31) * keep >> 8));
        }
    }
    return shaded;
}

void setLockLayout(bool on) {
    for (auto obj : {wallDate, wallClock, wallPills[0], wallPills[1], wallPills[2]}) lv_obj_set_hidden(obj, !on);
    for (auto obj : {wallDim, wallTopShade, wallBottomShade}) lv_obj_set_hidden(obj, true); // baked instead
    lv_obj_set_hidden(smallClock, on);
}

void updateWallFace(uint32_t now) {
    size_t wallBytes = 0;
    static uint8_t* incoming = static_cast<uint8_t*>(heap_caps_malloc(48 * 1024, MALLOC_CAP_SPIRAM));
    if (incoming && navStreamTakeWallpaper(incoming, 48 * 1024, wallBytes) && wallpaperSave(incoming, wallBytes))
        wallpaperSetBackground(true); // a new photo means "use it"
    // The theme palette depends on the background (dark twin over photos).
    static bool appliedPhoto = false;
    if (appliedPhoto != wallpaperBackground()) { appliedPhoto = wallpaperBackground(); applySettings(); }
    // Visibility follows page swipes immediately; widget text refreshes 4x/s.
    const bool photo = wallpaperBackground();
    const uint8_t face = hudSettingsGet().face;
    const bool full = currentPage == 0 && !rideVisible && (face == PHONE_FACE || face == INFO_FACE);
    const bool lock = full && face == PHONE_FACE;
    const bool active = full || (photo && currentPage == 0);
    // 0 off, 1 photo behind a classic face, 2 iPhone lock screen, 3 Infograph
    const int state = !active ? 0 : lock ? 2 : full ? 3 : 1;
    if (state != wallState) {
        wallState = state;
        lv_obj_set_hidden(wallFace, !active);
        lv_obj_set_style_bg_opa(pages[0], active ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
        // Ride face: see-through panel and a glass card over the photo.
        lv_obj_set_style_bg_opa(rideFace, active ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
        lv_obj_set_style_bg_opa(rideCard, active ? 70 : LV_OPA_COVER, 0);
        setLockLayout(state == 2);
        lv_obj_set_hidden(igFace, state != 3);
        lv_obj_set_hidden(smallClock, state >= 2);

        wallShownRevision = 0; // refresh image/colour below
        lv_obj_set_style_bg_color(wallFace, lv_color_hex(BG), 0); // colour background: theme (dark twin)
    }
    const bool active2 = active;
    (void)active2;
    if (!active) return;
    static uint32_t coloredRevision = 0;
    if (coloredRevision != hudSettingsRevision()) { coloredRevision = hudSettingsRevision(); wallShownRevision = 0; }
    static uint32_t last = 0;
    if (now - last < 250 && wallShownRevision == wallpaperRevision()) return;
    last = now;
    if (wallShownRevision != wallpaperRevision()) {
        wallShownRevision = wallpaperRevision();
        const bool has = wallpaperHas();
        if (has) {
            lv_image_cache_drop(&wallDsc);
            wallDsc.header.magic = LV_IMAGE_HEADER_MAGIC;
            wallDsc.header.cf = LV_COLOR_FORMAT_RGB565;
            wallDsc.header.w = WALL_W; wallDsc.header.h = WALL_H;
            wallDsc.header.stride = WALL_W * 2;
            wallDsc.data = reinterpret_cast<const uint8_t*>(bakeWallpaper(wallState));
            wallDsc.data_size = WALL_W * WALL_H * 2;
            lv_image_set_src(wallImage, &wallDsc);
            lv_obj_invalidate(wallImage);
        }
        lv_obj_set_hidden(wallImage, !has || !photo);
        lv_obj_set_hidden(wallHint, has || !photo || wallState != 2);
        applyFullFaceColors(has && photo);

    }
    if (wallState == 3) { updateInfograph(); return; }
    char text[48]; bool rainy = false, stale = false;
    weatherBrief(text, sizeof(text), rainy, stale);
    setIfChanged(wallPillValues[0], text);
    // Same ink as the other pills (dark on light themes, white on dark themes and photos);
    // the old fixed white made the weather unreadable on light themes.
    const bool lightTheme = !photoShown() && hudSettingsGet().theme >= 4;
    const uint32_t ink = photoShown() ? 0xFFFFFF : WHITE;
    textColorIfChanged(wallPillValues[0], rainy ? (lightTheme ? 0xB45F00 : 0xFFC861) : stale ? softInk() : ink);
    todayText(text, sizeof(text));
    setIfChanged(wallPillValues[2], text);
}

void updateBatteryLabel() {
    static int lastKey=-7;
    const BatteryStatus b=batteryRead();
    const int flags=(b.chargingEstimated?2:0)+(b.usbHost?1:0);
    const int key=b.present ? b.percent*4+flags : b.usbHost ? -6 : -5;
    // Pending readings use keys -4 through -1.
    const bool ready=b.percent>=0;
    if(key==lastKey || !batteryLabel) return;
    lastKey=key;
    const char* icon=b.chargingEstimated ? LV_SYMBOL_CHARGE : b.usbHost ? LV_SYMBOL_USB : "";
    if(ready) lv_label_set_text_fmt(batteryLabel,"%s%d%%",icon,b.percent);
    else if(b.present) lv_label_set_text_fmt(batteryLabel,"%s--%%",icon);
    else lv_label_set_text(batteryLabel,icon);
    lv_obj_set_style_text_color(batteryLabel,lv_color_hex(b.chargingEstimated ? 0x69E4AA : ready && b.percent<=15 ? 0xFF5A79 : WHITE),0);
}

}  // namespace hud_ui
