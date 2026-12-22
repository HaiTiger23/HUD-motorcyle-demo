#include "../companion_ui_internal.h"
#include "transition.h"

// Drawing the inbox rows takes LVGL about 25 ms, too slow to follow a finger. The rows are
// therefore drawn once into one tall picture while the HUD is idle. During a scroll that
// opaque picture lies on top of them, so LVGL only copies pixels. The real rows stay
// underneath and handle taps.
namespace hud_ui {
namespace {
constexpr int ROWS = 10, ROW_STEP = INBOX_ROW_STEP, ROW_X = INBOX_ROW_X, ROW_W = INBOX_ROW_W, ROW_H = INBOX_ROW_H;
constexpr int PICTURE_W = 300, PICTURE_H = ROWS * ROW_STEP;
constexpr uint32_t QUIET_MS = 300;      // notifications arrive in bursts
uint16_t* picture = nullptr;            // panel byte order
lv_draw_buf_t* rowBuffer = nullptr;
lv_image_dsc_t source{};
lv_obj_t* overlay = nullptr;
bool stale[ROWS];
uint32_t changedAt = 0, movedAt = 0;
int lastY = 0;

uint16_t swapped(uint32_t red, uint32_t green, uint32_t blue) {
    const uint16_t value = uint16_t((red >> 3) << 11 | (green >> 2) << 5 | blue >> 3);
    return uint16_t(value << 8 | value >> 8);
}

bool drawRow(int index) {
    if (lv_snapshot_take_to_draw_buf(inboxRows[index], LV_COLOR_FORMAT_ARGB8888, rowBuffer) != LV_RESULT_OK ||
        rowBuffer->header.w != ROW_W || rowBuffer->header.h != ROW_H) return false;
    const lv_color_t back = lv_obj_get_style_bg_color(inboxList, LV_PART_MAIN);
    const uint16_t backPixel = swapped(back.red, back.green, back.blue);
    uint16_t* out = picture + index * ROW_STEP * PICTURE_W;
    std::fill(out, out + ROW_STEP * PICTURE_W, backPixel);
    for (int y = 0; y < ROW_H; ++y) {
        auto in = reinterpret_cast<const lv_color32_t*>(rowBuffer->data + y * rowBuffer->header.stride);
        uint16_t* line = out + y * PICTURE_W + ROW_X;
        for (int x = 0; x < ROW_W; ++x) {
            const uint32_t a = in[x].alpha, rest = 255 - a;
            line[x] = a == 255 ? swapped(in[x].red, in[x].green, in[x].blue) :
                swapped((in[x].red * a + back.red * rest) / 255, (in[x].green * a + back.green * rest) / 255,
                        (in[x].blue * a + back.blue * rest) / 255);
        }
    }
    return true;
}

// SCROLL_END is no use for hiding the picture: at the end of the list LVGL sends it before the
// rows have sprung back. inboxScrollTick() hides it once the list stands still.
void onScroll(lv_event_t*) {
    movedAt = millis();
    if (!count || !lv_obj_is_hidden(overlay)) return;
    for (size_t i = 0; i < count && i < size_t(ROWS); ++i) if (stale[i]) return;   // draw the rows the slow way
    const int height = int(count) * ROW_STEP - (ROW_STEP - ROW_H);
    if (source.header.h != uint32_t(height)) {
        lv_image_cache_drop(&source);
        source.header.magic = LV_IMAGE_HEADER_MAGIC;
        source.header.cf = LV_COLOR_FORMAT_RGB565_SWAPPED;
        source.header.w = PICTURE_W; source.header.h = height;
        source.header.stride = PICTURE_W * 2;
        source.data = reinterpret_cast<const uint8_t*>(picture);
        source.data_size = PICTURE_W * 2 * height;
        lv_image_set_src(overlay, &source);
        lv_obj_set_size(overlay, PICTURE_W, height);
    }
    lv_obj_set_hidden(overlay, false);
}
}

void buildInboxScroll() {
    picture = static_cast<uint16_t*>(heap_caps_malloc(PICTURE_W * PICTURE_H * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    rowBuffer = lv_draw_buf_create(ROW_W, ROW_H, LV_COLOR_FORMAT_ARGB8888, 0);
    if (!picture || !rowBuffer) return;
    overlay = lv_image_create(inboxList);
    lv_obj_set_pos(overlay, 0, 0);
    lv_obj_set_clickable(overlay, false);
    // LVGL skips what is underneath only when the object has an opaque background.
    lv_obj_set_style_bg_opa(overlay, LV_OPA_COVER, 0);
    lv_obj_set_hidden(overlay, true);
    lv_obj_add_event_cb(inboxList, onScroll, LV_EVENT_SCROLL_BEGIN, nullptr);
    inboxRowsChanged();
}

void inboxRowsChanged() {
    std::fill(stale, stale + ROWS, true);
    changedAt = millis();
    if (overlay) lv_obj_set_hidden(overlay, true);
}

void inboxScrollTick(uint32_t now) {
    if (!overlay) return;
    auto touch = lv_indev_get_next(nullptr);
    const bool pressed = touch && lv_indev_get_state(touch) == LV_INDEV_STATE_PRESSED;
    if (const int y = lv_obj_get_scroll_y(inboxList); y != lastY) { lastY = y; movedAt = now; }
    if (!lv_obj_is_hidden(overlay) && !pressed && int32_t(now - movedAt) > 100) lv_obj_set_hidden(overlay, true);
    if (transitionActive() || now - changedAt < QUIET_MS || lv_obj_is_scrolling(inboxList)) return;
    if (pressed) return;   // may be showing a pressed row
    for (size_t i = 0; i < count && i < size_t(ROWS); ++i) {
        if (!stale[i]) continue;
        stale[i] = !drawRow(int(i));
        if (stale[i]) changedAt = now;      // try again later
        return;                             // one row per tick keeps the UI responsive
    }
}
}  // namespace hud_ui
