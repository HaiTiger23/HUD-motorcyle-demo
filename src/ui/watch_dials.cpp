#include "../companion_ui_internal.h"

// Watch-style faces: two analog dials (drawn pixel by pixel, so ticks and hands have clean
// edges at any angle) and the big-digit face with activity rings.
namespace hud_ui {
namespace {
constexpr int DIAL = 200;
constexpr float PI_F = 3.14159265f;

// RGB565 colours followed by 8-bit alpha: the format of an LVGL RGB565A8 image.
struct Layer { uint16_t* rgb = nullptr; uint8_t* alpha = nullptr; };
Layer still, frame;                 // ticks and numerals; the same with the hands on top
lv_image_dsc_t dialImage{};
lv_obj_t* dialView = nullptr;
bool classicDial = false, dialReady = false;
int dialBattery = -1;
uint32_t dialKey = 0;
int handHour = 0, handMinute = 0, handSecond = -1;
char dialDay[16] = "";

lv_obj_t *dayBox, *dayName, *dayNumber, *dayMonth, *dayPills[2], *dayPillValues[2];
lv_obj_t *bigBox, *bigHour, *bigMinute, *bigDate, *bigRings[3], *bigValues[3], *bigWeather, *bigLunar;

void blend(Layer& layer, int x, int y, uint32_t color, int cover) {
    if (cover <= 0 || x < 0 || y < 0 || x >= DIAL || y >= DIAL) return;
    const int at = y * DIAL + x, below = layer.alpha[at];
    int r = color >> 16 & 255, g = color >> 8 & 255, b = color & 255;
    const int total = cover + below * (255 - cover) / 255;
    if (cover < 255 && below) {
        const uint16_t old = layer.rgb[at];
        const int part = 255 * cover / total;
        r = (r * part + ((old >> 11) * 255 / 31) * (255 - part)) / 255;
        g = (g * part + ((old >> 5 & 63) * 255 / 63) * (255 - part)) / 255;
        b = (b * part + ((old & 31) * 255 / 31) * (255 - part)) / 255;
    }
    layer.rgb[at] = uint16_t((r >> 3) << 11 | (g >> 2) << 5 | b >> 3);
    layer.alpha[at] = uint8_t(total);
}

struct Box { int x1 = DIAL, y1 = DIAL, x2 = -1, y2 = -1;
    void add(float ax, float ay, float r) {
        x1 = std::max(0, std::min(x1, int(floorf(ax - r - 1)))); y1 = std::max(0, std::min(y1, int(floorf(ay - r - 1))));
        x2 = std::min(DIAL - 1, std::max(x2, int(ceilf(ax + r + 1)))); y2 = std::min(DIAL - 1, std::max(y2, int(ceilf(ay + r + 1))));
    } };

// A line with round ends. Pixels are centred on whole numbers.
void capsule(Layer& layer, float ax, float ay, float bx, float by, float radius, uint32_t color, Box* used = nullptr) {
    Box area; area.add(ax, ay, radius); area.add(bx, by, radius);
    if (used) { used->add(ax, ay, radius); used->add(bx, by, radius); }
    const float dx = bx - ax, dy = by - ay, length = dx * dx + dy * dy;
    for (int y = area.y1; y <= area.y2; ++y) for (int x = area.x1; x <= area.x2; ++x) {
        const float px = x - ax, py = y - ay;
        const float t = length > 0 ? std::max(0.0f, std::min(1.0f, (px * dx + py * dy) / length)) : 0;
        const float ex = px - t * dx, ey = py - t * dy, square = ex * ex + ey * ey;
        if (square > (radius + 1) * (radius + 1)) continue;
        blend(layer, x, y, color, int(std::max(0.0f, std::min(1.0f, radius + 0.5f - sqrtf(square))) * 255));
    }
}

constexpr float CENTRE = (DIAL - 1) / 2.0f;
// From one distance to another along a direction (turns: 0 = 12 o'clock, 1 = full circle).
void ray(Layer& layer, float turn, float from, float to, float radius, uint32_t color, Box* used = nullptr) {
    const float s = sinf(turn * 2 * PI_F), c = cosf(turn * 2 * PI_F);
    capsule(layer, CENTRE + from * s, CENTRE - from * c, CENTRE + to * s, CENTRE - to * c, radius, color, used);
}

void ring(Layer& layer, float middle, float half, float turns, uint32_t color, int opacity) {
    const float inner = middle - half - 1, outer = middle + half + 1;
    const float endX = middle * sinf(turns * 2 * PI_F), endY = -middle * cosf(turns * 2 * PI_F);
    for (int y = 0; y < DIAL; ++y) for (int x = 0; x < DIAL; ++x) {
        const float px = x - CENTRE, py = y - CENTRE, square = px * px + py * py;
        if (square < inner * inner || square > outer * outer) continue;
        float away = fabsf(sqrtf(square) - middle);
        if (turns < 1) {
            float at = atan2f(px, -py) / (2 * PI_F); if (at < 0) at += 1;
            if (at > turns) away = std::min(hypotf(px, py + middle), hypotf(px - endX, py - endY));
        }
        blend(layer, x, y, color, int(std::max(0.0f, std::min(1.0f, half + 0.5f - away)) * opacity));
    }
}

// Text centred on a point, taken from the same fonts as the rest of the screen.
void write(Layer& layer, const char* text, float cx, float cy, const lv_font_t* font, uint32_t color) {
    lv_point_t size{}; lv_text_get_size(&size, text, font, 0, 0, 1000, LV_TEXT_FLAG_NONE);
    int x = int(lroundf(cx - size.x / 2.0f)); const int top = int(lroundf(cy - size.y / 2.0f));
    for (const char* p = text; *p;) {
        uint32_t code = uint8_t(*p++);                  // UTF-8
        if (code >= 0xC0) {
            code &= code >= 0xE0 ? 0x0F : 0x1F;
            while ((uint8_t(*p) & 0xC0) == 0x80) code = code << 6 | (uint8_t(*p++) & 0x3F);
        }
        lv_font_glyph_dsc_t glyph{};
        if (!lv_font_get_glyph_dsc(font, &glyph, code, 0)) continue;
        if (glyph.box_w && glyph.box_h) {
            auto buffer = lv_draw_buf_create(glyph.box_w, glyph.box_h, LV_COLOR_FORMAT_A8, 0);
            if (buffer) {
                auto bitmap = static_cast<const lv_draw_buf_t*>(lv_font_get_glyph_bitmap(&glyph, buffer));
                const int gy = top + font->line_height - font->base_line - glyph.box_h - glyph.ofs_y;
                if (bitmap) for (int row = 0; row < glyph.box_h; ++row) for (int column = 0; column < glyph.box_w; ++column)
                    blend(layer, x + glyph.ofs_x + column, gy + row, color, bitmap->data[row * bitmap->header.stride + column]);
                lv_font_glyph_release_draw_data(&glyph);
                lv_draw_buf_destroy(buffer);
            }
        }
        x += glyph.adv_w;
    }
}

uint32_t mixed(uint32_t a, uint32_t b, int part) {      // part of a in 255
    uint32_t out = 0;
    for (int shift = 0; shift <= 16; shift += 8) out |= (((a >> shift & 255) * part + (b >> shift & 255) * (255 - part)) / 255) << shift;
    return out;
}

void drawStill() {
    memset(still.rgb, 0, DIAL * DIAL * 3);
    const uint32_t faint = mixed(WHITE, BG, 105);
    if (classicDial) {
        for (int i = 0; i < 60; ++i) {
            if (i % 5) ray(still, i / 60.0f, 93, 98, 0.75f, faint);
            else ray(still, i / 60.0f, 89, 98, 1.6f, WHITE);
        }
        for (int hour = 1; hour <= 12; ++hour) {
            char text[4]; snprintf(text, sizeof(text), "%d", hour);
            const float angle = hour * PI_F / 6;
            write(still, text, CENTRE + 74 * sinf(angle), CENTRE - 74 * cosf(angle) + 1, &hud_font_num_20, WHITE);
        }
        write(still, dialDay, CENTRE, CENTRE - 38, &hud_font_vietnamese_14, CYAN);
    } else {
        const uint32_t level = dialBattery >= 0 && dialBattery <= 15 ? 0xFF453A : 0x30D159;
        ring(still, 95.5f, 3.5f, 1, level, 55);
        if (dialBattery > 0) ring(still, 95.5f, 3.5f, dialBattery / 100.0f, level, 255);
        for (int i = 0; i < 60; ++i) {
            if (i % 5) ray(still, i / 60.0f, 82, 86, 0.75f, faint);
            else ray(still, i / 60.0f, i % 15 ? 75 : 68, 84, 2.3f, WHITE);
        }
    }
}

Box handArea;       // what the hands covered last time
void drawHands(bool all) {
    // Put back the ticks under the old hands, then draw the new ones.
    for (int y = handArea.y1; y <= handArea.y2; ++y) {
        const int at = y * DIAL + handArea.x1, n = handArea.x2 - handArea.x1 + 1;
        memcpy(frame.rgb + at, still.rgb + at, n * 2); memcpy(frame.alpha + at, still.alpha + at, n);
    }
    if (all) memcpy(frame.rgb, still.rgb, DIAL * DIAL * 3);
    Box now;
    const float second = handSecond / 60.0f, minute = (handMinute + second) / 60.0f, hour = (handHour % 12 + minute) / 12.0f;
    const float wide = classicDial ? 3.4f : 4.2f;
    for (int i = 0; i < 2; ++i) {
        const float turn = i ? minute : hour, reach = i ? 82 : 52;
        ray(frame, turn, 0, 20, 1.5f, WHITE, &now);                      // thin neck, then the blade
        ray(frame, turn, 19, reach - wide, wide + 1.3f, BG, &now);       // dark rim keeps crossing hands apart
        ray(frame, turn, 19, reach - wide, wide, WHITE, &now);
    }
    capsule(frame, CENTRE, CENTRE, CENTRE, CENTRE, 5.0f, WHITE, &now);
    ray(frame, second, -18, 90, 0.9f, CYAN, &now);
    capsule(frame, CENTRE, CENTRE, CENTRE, CENTRE, 3.3f, CYAN, &now);
    capsule(frame, CENTRE, CENTRE, CENTRE, CENTRE, 1.3f, BG, &now);
    if (all || !dialReady) lv_obj_invalidate(dialView);
    else {
        lv_area_t at; lv_obj_get_coords(dialView, &at);
        for (const Box& part : {handArea, now}) {
            lv_area_t dirty{at.x1 + part.x1, at.y1 + part.y1, at.x1 + part.x2, at.y1 + part.y2};
            lv_obj_invalidate_area(dialView, &dirty);
        }
    }
    handArea = now; dialReady = true;
}

lv_obj_t* bare(lv_obj_t* parent, int x, int y, int w, int h) {
    auto obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_pos(obj, x, y); lv_obj_set_size(obj, w, h);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE); lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_hidden(obj, true);
    return obj;
}

const uint32_t RING_DARK[3] = {0xFF375F, 0x30D159, 0x40C8E0}, RING_LIGHT[3] = {0xC2185B, 0x1B7A35, 0x00738C};
}  // namespace

void buildDials() {
    // The alpha bytes follow the colours directly, so both layers are one block of 3 bytes a pixel.
    for (auto layer : {&still, &frame}) {
        auto memory = static_cast<uint8_t*>(heap_caps_calloc(DIAL * DIAL, 3, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        layer->rgb = reinterpret_cast<uint16_t*>(memory);
        layer->alpha = memory ? memory + DIAL * DIAL * 2 : nullptr;
    }
    analog = bare(pages[0], 0, 0, DIAL, DIAL);
    dialView = lv_image_create(analog);
    if (still.rgb && frame.rgb) {
        dialImage.header.magic = LV_IMAGE_HEADER_MAGIC; dialImage.header.cf = LV_COLOR_FORMAT_RGB565A8;
        dialImage.header.w = DIAL; dialImage.header.h = DIAL; dialImage.header.stride = DIAL * 2;
        dialImage.data = reinterpret_cast<const uint8_t*>(frame.rgb); dialImage.data_size = DIAL * DIAL * 3;
        lv_image_set_src(dialView, &dialImage);
    }

    // Beside the modern dial: the day as a large figure and two small cards.
    dayBox = bare(pages[0], 206, 0, 94, 200);
    dayName = label(dayBox, 0, 0, 94, "--", CYAN);
    dayNumber = label(dayBox, 0, 24, 94, "--", WHITE, &hud_font_num_52);
    dayMonth = label(dayBox, 0, 73, 94, "", MUTED, &hud_font_vietnamese_14);
    for (int i = 0; i < 2; ++i) {
        dayPills[i] = box(dayBox, 0, 102 + i * 50, 94, 44, PANEL);
        lv_obj_set_style_radius(dayPills[i], 22, 0);
        lv_obj_remove_flag(dayPills[i], LV_OBJ_FLAG_CLICKABLE);
        dayPillValues[i] = label(dayPills[i], 2, 9, 90, "--", WHITE);
    }
    for (auto text : {dayName, dayNumber, dayMonth, dayPillValues[0], dayPillValues[1]}) lv_obj_set_style_text_align(text, LV_TEXT_ALIGN_CENTER, 0);

    // Big digits: hours over minutes, activity rings beside them.
    bigBox = bare(pages[0], 0, 0, 300, 200);
    bigHour = label(bigBox, 0, -2, 142, "--", WHITE, &hud_font_clock_110);
    bigMinute = label(bigBox, 0, 98, 142, "--", CYAN, &hud_font_clock_110);
    bigDate = label(bigBox, 146, 0, 154, "--", WHITE);
    for (int i = 0; i < 3; ++i) {
        const int size = 104 - i * 28;
        auto arc = bigRings[i] = lv_arc_create(bigBox);
        lv_obj_set_pos(arc, 171 + i * 14, 27 + i * 14); lv_obj_set_size(arc, size, size);
        lv_arc_set_bg_angles(arc, 0, 360); lv_arc_set_rotation(arc, 270); lv_arc_set_range(arc, 0, 100); lv_arc_set_value(arc, 0);
        lv_obj_remove_style(arc, nullptr, LV_PART_KNOB); lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
        for (auto part : {LV_PART_MAIN, LV_PART_INDICATOR}) {
            lv_obj_set_style_arc_width(arc, 12, part); lv_obj_set_style_arc_color(arc, lv_color_hex(RING_DARK[i]), part);
        }
        lv_obj_set_style_arc_opa(arc, 60, LV_PART_MAIN);
        bigValues[i] = label(bigBox, 146 + i * 52, 134, 50, "--", RING_DARK[i], &hud_font_vietnamese_14);
    }
    bigWeather = label(bigBox, 146, 153, 154, "", WHITE);
    lv_label_set_long_mode(bigWeather, LV_LABEL_LONG_MODE_DOTS); lv_obj_set_height(bigWeather, 25);
    bigLunar = label(bigBox, 146, 177, 154, "", MUTED, &hud_font_vietnamese_14);
    for (auto text : {bigHour, bigMinute, bigDate, bigValues[0], bigValues[1], bigValues[2], bigWeather, bigLunar})
        lv_obj_set_style_text_align(text, LV_TEXT_ALIGN_CENTER, 0);
}

// After a change of face, colours or trip: which parts show, and in which colours.
void styleDials(int face, bool light) {
    classicDial = face == 5;
    lv_obj_set_hidden(analog, face != 2 && face != 5);
    lv_obj_set_x(analog, classicDial ? 50 : 0);
    lv_obj_set_hidden(dayBox, face != 2);
    lv_obj_set_hidden(dialRingBox, face != 5);
    lv_obj_set_hidden(bigBox, face != 0);
    for (int i = 0; i < 3; ++i) lv_obj_set_style_text_color(bigValues[i], lv_color_hex(light ? RING_LIGHT[i] : RING_DARK[i]), 0);
    // Captions of the small gauges: darker inks on a light page.
    static const uint32_t bright[4] = {0x30D159, 0xFF9F0B, 0x64D2FF, 0xFF453A}, dark[4] = {0x1B7A36, 0xA04A01, 0x00738C, 0xC2185C};
    for (int i = 0; i < 4; ++i) for (auto gauge : {igRings[i], dialRings[i]})
        lv_obj_set_style_text_color(lv_obj_get_child(gauge, 1), lv_color_hex(light ? dark[i] : bright[i]), 0);
    dialKey = 0;            // draw it again with the new colours
}

void updateDials(const tm& now, const char* lunar) {
    static const char* const days[] = {"Chủ nhật", "Thứ hai", "Thứ ba", "Thứ tư", "Thứ năm", "Thứ sáu", "Thứ bảy"};
    char text[48]; bool rainy = false, stale = false; uint32_t metres = 0;
    const int battery = batteryRead().percent;
    if (!lv_obj_is_hidden(analog) && still.rgb && frame.rgb) {
        handHour = now.tm_hour; handMinute = now.tm_min; handSecond = now.tm_sec;
        const uint32_t key = 1u + (now.tm_yday << 1 | (classicDial ? 1 : 0)) + (uint32_t(battery + 1) << 12);
        const bool again = key != dialKey;
        if (again) {
            dialKey = key; dialBattery = battery;
            if (now.tm_wday) snprintf(dialDay, sizeof(dialDay), "T%d %d/%d", now.tm_wday + 1, now.tm_mday, now.tm_mon + 1);
            else snprintf(dialDay, sizeof(dialDay), "CN %d/%d", now.tm_mday, now.tm_mon + 1);
            drawStill();
        }
        drawHands(again);
    }
    if (!lv_obj_is_hidden(dialRingBox)) updateDialRings();
    if (!lv_obj_is_hidden(dayBox)) {
        setIfChanged(dayName, days[now.tm_wday]);
        snprintf(text, sizeof(text), "%d", now.tm_mday); setIfChanged(dayNumber, text);
        snprintf(text, sizeof(text), "Tháng %d", now.tm_mon + 1); setIfChanged(dayMonth, text);
        WeatherInfo weather{};
        const bool known = navStreamWeather(weather);
        if (known) snprintf(text, sizeof(text), "%d°", int(lroundf(weather.tempTenths / 10.0f))); else strlcpy(text, "--°", sizeof(text));
        if (known && weather.rainInMinutes < 180) strlcat(text, " mưa", sizeof(text));
        setIfChanged(dayPillValues[0], text);
        todayText(text, sizeof(text)); setIfChanged(dayPillValues[1], text);
    }
    if (!lv_obj_is_hidden(bigBox)) {
        snprintf(text, sizeof(text), "%02d", now.tm_hour); setIfChanged(bigHour, text);
        snprintf(text, sizeof(text), "%02d", now.tm_min); setIfChanged(bigMinute, text);
        snprintf(text, sizeof(text), "%s %d/%d", days[now.tm_wday], now.tm_mday, now.tm_mon + 1); setIfChanged(bigDate, text);
        todayMetres(metres);
        const int fill[3] = {int(metres / 10 / KM_GOAL), battery, int(std::min<size_t>(count, 10) * 10)};
        for (int i = 0; i < 3; ++i) arcIfChanged(bigRings[i], fill[i]);
        todayText(text, sizeof(text)); setIfChanged(bigValues[0], text);
        if (battery >= 0) snprintf(text, sizeof(text), "%d%%", battery); else strlcpy(text, "--%", sizeof(text));
        setIfChanged(bigValues[1], text);
        snprintf(text, sizeof(text), "%u tin", unsigned(count)); setIfChanged(bigValues[2], text);
        weatherBrief(text, sizeof(text), rainy, stale); setIfChanged(bigWeather, text);
        setIfChanged(bigLunar, lunar);
    }
}
}  // namespace hud_ui
