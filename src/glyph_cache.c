// The bundled fonts are stored compressed, and LVGL decodes a glyph every time a draw
// strip touches it: most of the cost of a scrolling list. Decode each glyph once and keep
// the 8-bit mask in PSRAM. Linked in with -Wl,--wrap, so every built-in font benefits.
#include <lvgl.h>
#include <esp_heap_caps.h>

#define SLOTS 2048              // power of two; at most 3/4 are used
#define MAX_BYTES (512 * 1024)
#define PSRAM (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)

typedef struct {
    const lv_font_t* font;
    uint32_t glyph;
    lv_draw_buf_t* bitmap;
} slot_t;

const void* __real_lv_font_get_bitmap_fmt_txt(lv_font_glyph_dsc_t* dsc, lv_draw_buf_t* draw_buf);

const void* __wrap_lv_font_get_bitmap_fmt_txt(lv_font_glyph_dsc_t* dsc, lv_draw_buf_t* draw_buf) {
    static slot_t* slots;
    static uint32_t used, bytes;
    if (dsc->req_raw_bitmap || !draw_buf || !dsc->gid.index)
        return __real_lv_font_get_bitmap_fmt_txt(dsc, draw_buf);
    if (!slots) slots = heap_caps_calloc(SLOTS, sizeof(slot_t), PSRAM);
    if (!slots) return __real_lv_font_get_bitmap_fmt_txt(dsc, draw_buf);

    const lv_font_t* font = dsc->resolved_font;
    const uint32_t glyph = dsc->gid.index;
    uint32_t at = (((uint32_t)(uintptr_t)font >> 2) * 31u + glyph) * 2654435761u >> 21;
    for (; slots[at].font; at = (at + 1) & (SLOTS - 1))
        if (slots[at].font == font && slots[at].glyph == glyph) return slots[at].bitmap;

    const lv_draw_buf_t* decoded = __real_lv_font_get_bitmap_fmt_txt(dsc, draw_buf);
    if (decoded != draw_buf || used >= SLOTS / 4 * 3) return decoded;
    const uint32_t stride = lv_draw_buf_width_to_stride(dsc->box_w, LV_COLOR_FORMAT_A8);
    const uint32_t size = stride * dsc->box_h;
    if (bytes + size > MAX_BYTES) return decoded;
    lv_draw_buf_t* copy = heap_caps_malloc(sizeof(lv_draw_buf_t) + size + LV_DRAW_BUF_ALIGN, PSRAM);
    if (!copy) return decoded;
    void* pixels = lv_draw_buf_align(copy + 1, LV_COLOR_FORMAT_A8);
    lv_draw_buf_init(copy, dsc->box_w, dsc->box_h, LV_COLOR_FORMAT_A8, stride, pixels, size);
    lv_memcpy(pixels, decoded->data, size);
    slots[at].font = font;
    slots[at].glyph = glyph;
    slots[at].bitmap = copy;
    ++used;
    bytes += size;
    return copy;
}
