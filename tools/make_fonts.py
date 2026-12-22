#!/usr/bin/env python3
"""Makes the HUD's rounded fonts (LVGL 9, 4 bits per pixel) from Nunito.

    python3 tools/make_fonts.py path/to/Nunito[wght].ttf

Nunito is SIL OFL 1.1, see lib/companion_fonts/OFL-Nunito.txt. Needs only Pillow.
"""
import os
import sys
from PIL import Image, ImageDraw, ImageFont

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "lib", "companion_fonts")
TEXT = (list(range(0x20, 0x7F)) + list(range(0xA0, 0x100)) +
        [0x102, 0x103, 0x110, 0x111, 0x128, 0x129, 0x168, 0x169, 0x1A0, 0x1A1, 0x1AF, 0x1B0,
         0x300, 0x301, 0x303, 0x309, 0x323] + list(range(0x1EA0, 0x1EFA)) +
        [0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026, 0x20AB])
DIGITS = [ord(c) for c in " %+,-./0123456789:h°km"]
# name, pixels, weight, characters, line height, baseline from the bottom, fallback
FONTS = [
    ("hud_font_vietnamese_14", 15, 700, TEXT, 20, 3, "hud_font_emoji_14"),
    ("hud_font_vietnamese", 19, 700, TEXT, 25, 5, "hud_font_emoji_18"),
    ("hud_font_vietnamese_24", 26, 800, TEXT, 34, 6, "hud_font_emoji_24"),
    ("hud_font_num_14", 14, 700, DIGITS, 16, 3, "lv_font_montserrat_12"),
    ("hud_font_num_20", 20, 800, DIGITS, 22, 4, "lv_font_montserrat_18"),
    ("hud_font_num_38", 38, 800, DIGITS, 38, 6, "lv_font_montserrat_34"),
    ("hud_font_num_52", 52, 800, DIGITS, 48, 7, "lv_font_montserrat_48"),
    ("hud_font_clock_80", 88, 800, DIGITS, 80, 12, None),
    ("hud_font_clock_110", 110, 800, DIGITS, 100, 15, None),
]


def make(path, name, size, weight, chars, line, base, fallback):
    font = ImageFont.truetype(path, size, layout_engine=ImageFont.Layout.BASIC)
    font.set_variation_by_axes([weight])
    big = ImageFont.truetype(path, size * 32, layout_engine=ImageFont.Layout.BASIC)
    big.set_variation_by_axes([weight])
    chars = sorted(set(chars))
    # Digits share one width, so a running clock or speed does not shift sideways.
    wide = max(big.getlength(d) for d in "0123456789")
    data, glyphs = bytearray(), []
    top = bottom = 0
    for cp in chars:
        ch = chr(cp)
        advance = big.getlength(ch)
        shift = 0
        if ch.isascii() and ch.isdigit():
            shift = round((wide - advance) / 64)
            advance = wide
        canvas = Image.new("L", (size * 4, size * 4), 0)
        ImageDraw.Draw(canvas).text((size, size * 2), ch, font=font, fill=255, anchor="ls")
        canvas = canvas.point(lambda v: (v * 15 + 127) // 255)
        box = canvas.getbbox()
        if not box:
            glyphs.append((len(data), advance, 0, 0, 0, 0, cp))
            continue
        pixels = list(canvas.crop(box).tobytes())
        if len(pixels) % 2:
            pixels.append(0)
        glyphs.append((len(data), advance, box[2] - box[0], box[3] - box[1],
                       box[0] - size + shift, size * 2 - box[3], cp))
        top, bottom = max(top, size * 2 - box[1]), min(bottom, size * 2 - box[3])
        data += bytes(pixels[i] << 4 | pixels[i + 1] for i in range(0, len(pixels), 2))
    out = [f"// Nunito {weight}, {size} px, 4 bpp. Copyright 2014 The Nunito Project Authors, SIL OFL 1.1",
           "// (OFL-Nunito.txt). Made by tools/make_fonts.py; do not edit.", "#include <lvgl.h>", "",
           "static LV_ATTRIBUTE_LARGE_CONST const uint8_t glyph_bitmap[] = {"]
    out += ["    " + ",".join(f"0x{b:02x}" for b in data[i:i + 24]) + "," for i in range(0, len(data), 24)]
    out += ["};", "", "static const lv_font_fmt_txt_glyph_dsc_t glyph_dsc[] = {",
            "    {.bitmap_index = 0, .adv_w = 0, .box_w = 0, .box_h = 0, .ofs_x = 0, .ofs_y = 0},"]
    for at, advance, w, h, x, y, cp in glyphs:
        out.append(f"    {{.bitmap_index = {at}, .adv_w = {round(advance / 2)}, .box_w = {w}, .box_h = {h}, "
                   f".ofs_x = {x}, .ofs_y = {y}}},  // U+{cp:04X}")
    # Unbroken runs of characters map directly.
    runs = []
    for i, cp in enumerate(chars):
        if runs and cp == runs[-1][0] + runs[-1][1]:
            runs[-1][1] += 1
        else:
            runs.append([cp, 1, i + 1])
    out += ["};", "", "static const lv_font_fmt_txt_cmap_t cmaps[] = {"]
    out += [f"    {{.range_start = {a}, .range_length = {n}, .glyph_id_start = {g}, .unicode_list = NULL, "
            f".glyph_id_ofs_list = NULL, .list_length = 0, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY}}," for a, n, g in runs]
    out += ["};", "", "static const lv_font_fmt_txt_dsc_t font_dsc = {",
            "    .glyph_bitmap = glyph_bitmap, .glyph_dsc = glyph_dsc, .cmaps = cmaps, .kern_dsc = NULL, .kern_scale = 0,",
            f"    .cmap_num = {len(runs)}, .bpp = 4, .kern_classes = 0, .bitmap_format = 0,", "};", ""]
    if fallback:
        out.append(f"LV_FONT_DECLARE({fallback});")
    out += [f"const lv_font_t {name} = {{",
            "    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt, .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,",
            f"    .line_height = {line}, .base_line = {base}, .subpx = LV_FONT_SUBPX_NONE,",
            f"    .underline_position = -2, .underline_thickness = 1, .dsc = &font_dsc,",
            f"    .fallback = {'&' + fallback if fallback else 'NULL'}, .user_data = NULL,", "};", ""]
    with open(os.path.join(OUT, name + ".c"), "w") as f:
        f.write("\n".join(out))
    print(f"{name}: {len(glyphs)} glyphs, {len(data) // 1024} KB, ink {top}..{bottom}, line {line} (base {base})"
          f"{'' if top <= line - base and -bottom <= base else '  <- taller than the line'}")


for spec in FONTS:
    make(sys.argv[1], *spec)
