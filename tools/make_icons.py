#!/usr/bin/env python3
"""Draws the app icons (60x60) and weather pictures (28x28, 56x56) as LVGL RGB565A8 images.

    python3 tools/make_icons.py [preview.png]

Everything is drawn here, nothing is copied from elsewhere. Needs only Pillow."""
import math
import os
import sys
from PIL import Image, ImageDraw, ImageFilter

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "lib", "app_icons")
S = 8                                           # supersampling
WHITE = (255, 255, 255, 255)


class Pen:
    """Draws on a 60-unit square."""
    def __init__(self, image, unit):
        self.d, self.u = ImageDraw.Draw(image), unit

    def p(self, *v):
        return [round(x * self.u) for x in v]

    def dot(self, x, y, r, fill=WHITE):
        self.d.ellipse(self.p(x - r, y - r, x + r, y + r), fill=fill)

    def ring(self, x, y, r, w, fill=WHITE):
        self.d.ellipse(self.p(x - r, y - r, x + r, y + r), outline=fill, width=round(w * self.u))

    def box(self, x1, y1, x2, y2, r, fill=WHITE):
        self.d.rounded_rectangle(self.p(x1, y1, x2, y2), round(r * self.u), fill=fill)

    def frame(self, x1, y1, x2, y2, r, w, fill=WHITE):
        self.d.rounded_rectangle(self.p(x1, y1, x2, y2), round(r * self.u), outline=fill, width=round(w * self.u))

    def poly(self, *points, fill=WHITE):
        self.d.polygon([tuple(self.p(*q)) for q in points], fill=fill)

    def line(self, *points, w=3, fill=WHITE):
        q = [tuple(self.p(*a)) for a in points]
        self.d.line(q, fill=fill, width=round(w * self.u), joint="curve")
        for x, y in points:
            self.dot(x, y, w / 2, fill)

    def arc(self, x, y, r, a, b, w=3, fill=WHITE):
        self.d.arc(self.p(x - r, y - r, x + r, y + r), a, b, fill=fill, width=round(w * self.u))


def star(pen, x, y, r, waist=0.22, fill=WHITE):
    points = []
    for i in range(80):                         # four-pointed spark with curved sides
        a = i / 80 * 2 * math.pi
        k = abs(math.cos(a)) ** 1.0 + abs(math.sin(a)) ** 1.0
        k = (abs(math.cos(a)) ** 0.55 + abs(math.sin(a)) ** 0.55) ** (1 / 0.55)
        points.append((x + r * math.cos(a) / k, y + r * math.sin(a) / k))
    pen.poly(*points, fill=fill)


def ai(p):
    star(p, 27, 32, 17); star(p, 42, 19, 8.5)


def maps(p):
    p.poly((44, 15), (15, 28), (28, 31.5), (32, 45))


def inbox(p):
    p.box(14, 16, 46, 39, 8); p.poly((21, 37), (21, 47), (32, 38))
    for i in range(3):
        p.dot(22.5 + i * 7.5, 27.5, 2.3, BACK)


def music(p):
    p.line((25, 40), (25, 19), (42, 15), (42, 36), w=3.6)
    p.line((25, 22.5), (42, 18.5), w=5)
    p.dot(20.8, 40.5, 5.6); p.dot(37.8, 36.5, 5.6)


def youtube(p):
    p.box(12, 18, 48, 42, 7.5); p.poly((26, 24), (26, 36), (36.5, 30), fill=BACK)


def camera(p):
    p.box(12, 20, 48, 44, 6); p.poly((22, 21), (25, 15.5), (35, 15.5), (38, 21))
    p.dot(30, 31.5, 8, BACK); p.dot(30, 31.5, 5)
    p.dot(42.5, 25, 1.5, BACK)


def weather(p):
    sun = (255, 214, 60, 255)
    p.dot(23, 24, 8.5, sun)
    p.dot(24, 37, 7.5); p.dot(33, 32, 9.5); p.dot(41, 37.5, 7); p.box(17, 36, 47, 44.5, 4.2)


def remind(p):
    for i, c in enumerate(((10, 132, 255, 255), (255, 69, 58, 255), (255, 159, 10, 255))):
        y = 20 + i * 10
        p.dot(18, y, 3.4, c); p.line((26, y), (44, y), w=3, fill=(120, 120, 128, 255))


def alarm(p):
    p.ring(30, 32, 14.5, 3.4); p.line((30, 23.5), (30, 32), (35.5, 35.5), w=3)
    p.line((14.5, 21.5), (20.5, 16), w=4.2); p.line((45.5, 21.5), (39.5, 16), w=4.2)
    p.line((20.5, 44), (17.8, 47), w=3.2); p.line((39.5, 44), (42.2, 47), w=3.2)


def find(p):
    p.box(23.5, 14, 36.5, 46, 4); p.box(26, 18, 34, 39.5, 1, BACK); p.dot(30, 42.7, 1.4, BACK)
    for r in (13, 18.5):
        p.arc(30, 30, r, -38, 38, 3); p.arc(30, 30, r, 142, 218, 3)


def settings(p):
    for i in range(12):
        a = i / 12 * 2 * math.pi
        p.line((30 + 12 * math.cos(a), 30 + 12 * math.sin(a)), (30 + 16 * math.cos(a), 30 + 16 * math.sin(a)), w=4)
    p.dot(30, 30, 13.5); p.dot(30, 30, 9.2, BACK); p.dot(30, 30, 3.4)
    for i in range(3):
        a = (i / 3 - 0.25) * 2 * math.pi
        p.line((30, 30), (30 + 10 * math.cos(a), 30 + 10 * math.sin(a)), w=2.8)


def info(p):
    p.dot(30, 18, 3.4); p.line((26, 27.5), (30.5, 27.5), (30.5, 43), w=4); p.line((25.5, 43.5), (35.5, 43.5), w=4)


APPS = [("ai", ai, (150, 92, 255), (78, 70, 230)), ("maps", maps, (64, 170, 255), (0, 104, 235)),
        ("inbox", inbox, (70, 222, 110), (30, 178, 72)), ("music", music, (255, 86, 108), (240, 36, 76)),
        ("youtube", youtube, (255, 66, 58), (218, 16, 16)), ("camera", camera, (112, 112, 120), (66, 66, 72)),
        ("weather", weather, (80, 178, 255), (26, 108, 222)), ("remind", remind, (255, 255, 255), (232, 232, 238)),
        ("alarm", alarm, (255, 172, 40), (246, 122, 0)), ("find", find, (66, 216, 150), (12, 160, 122)),
        ("settings", settings, (150, 150, 158), (98, 98, 106)), ("info", info, (70, 200, 230), (20, 140, 190))]
BACK = None


def app_icon(glyph, top, bottom):
    global BACK
    n = 60 * S
    BACK = tuple((a + b) // 2 for a, b in zip(top, bottom)) + (255,)
    shade = Image.new("RGBA", (1, n))
    for y in range(n):
        shade.putpixel((0, y), tuple(round(a + (b - a) * y / n) for a, b in zip(top, bottom)) + (255,))
    shade = shade.resize((n, n))
    mask = Image.new("L", (n, n), 0)
    ImageDraw.Draw(mask).ellipse((0, 0, n - 1, n - 1), fill=255)
    glyph(Pen(shade, S))
    shade.putalpha(mask)
    return shade.resize((60, 60), Image.LANCZOS)


# Weather pictures, 28-unit square
SUN, MOON, CLOUD, DARK, DROP, BOLT = ((255, 204, 40, 255), (255, 226, 140, 255), (214, 222, 234, 255),
                                      (150, 162, 180, 255), (70, 170, 255, 255), (255, 196, 30, 255))


def sun(p, x, y, r):
    p.dot(x, y, r, SUN)
    for i in range(8):
        a = i / 8 * 2 * math.pi
        p.line((x + (r + 2.6) * math.cos(a), y + (r + 2.6) * math.sin(a)),
               (x + (r + 4.6) * math.cos(a), y + (r + 4.6) * math.sin(a)), w=1.9, fill=SUN)


def moon(p, x, y, r):
    image = p.d._image
    layer = Image.new("RGBA", image.size); q = Pen(layer, p.u)
    q.dot(x, y, r, MOON); q.dot(x + r * 0.55, y - r * 0.35, r * 0.85, (0, 0, 0, 0))
    image.alpha_composite(layer)


def cloud(p, x, y, c=CLOUD):
    p.dot(x + 5.5, y + 8, 4.6, c); p.dot(x + 11.5, y + 5.5, 6, c); p.dot(x + 17, y + 8.3, 4.3, c)
    p.box(x + 1.5, y + 7, x + 21, y + 12.7, 2.8, c)


def w_clear(p): sun(p, 14, 14, 6)
def w_partly(p): sun(p, 10, 10, 4.8); cloud(p, 5, 11)
def w_cloud(p): cloud(p, 6, 5, DARK); cloud(p, 2, 10)


def w_fog(p):
    cloud(p, 3, 3)
    for y, a, b in ((19.5, 5, 22), (24, 8, 25)): p.line((a, y), (b, y), w=2.1, fill=DARK)


def w_rain(p):
    cloud(p, 3, 3)
    for x in (8, 14, 20): p.line((x, 19.5), (x - 2, 25), w=2.3, fill=DROP)


def w_storm(p):
    cloud(p, 3, 2, DARK); p.poly((15.5, 12), (9, 20.5), (13, 20.5), (11, 27), (19, 17.8), (14.6, 17.8), (17.5, 12), fill=BOLT)


def w_night(p): moon(p, 14, 14, 9)
def w_partly_night(p): moon(p, 11, 9.5, 6.8); cloud(p, 5, 11)


WEATHER = [("clear", w_clear), ("partly", w_partly), ("cloud", w_cloud), ("fog", w_fog), ("rain", w_rain),
           ("storm", w_storm), ("night", w_night), ("partly_night", w_partly_night)]


def weather_icon(draw, size):
    n = 28 * 16
    image = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    pen = Pen(image, 16); pen.d._image = image
    draw(pen)
    # Average colours weighted by alpha, so edges do not turn dark.
    pre = image.convert("RGBa").resize((size, size), Image.LANCZOS)
    return pre.convert("RGBA")


def emit(name, image):
    w, h = image.size
    colours, alpha = bytearray(), bytearray()
    for r, g, b, a in image.getdata():
        v = (r >> 3) << 11 | (g >> 2) << 5 | b >> 3
        colours += bytes((v & 255, v >> 8)); alpha.append(a)
    data = bytes(colours + alpha)
    out = [f"static LV_ATTRIBUTE_LARGE_CONST const uint8_t {name}_map[] __attribute__((aligned(4))) = {{"]
    out += ["    " + ",".join(map(str, data[i:i + 32])) + "," for i in range(0, len(data), 32)]
    out += ["};", f"const lv_image_dsc_t {name} = {{.header = {{.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565A8,",
            f"    .w = {w}, .h = {h}, .stride = {w * 2}}}, .data_size = sizeof({name}_map), .data = {name}_map}};", ""]
    return out


images = [(f"app_icon_{n}", app_icon(g, a, b)) for n, g, a, b in APPS]
images += [(f"weather_{n}", weather_icon(d, 28)) for n, d in WEATHER]
images += [(f"weather_{n}_big", weather_icon(d, 56)) for n, d in WEATHER]
lines = ["// Made by tools/make_icons.py; do not edit.", '#include "app_icons.h"', ""]
for name, image in images:
    lines += emit(name, image)
os.makedirs(OUT, exist_ok=True)
open(os.path.join(OUT, "app_icons.c"), "w").write("\n".join(lines))
open(os.path.join(OUT, "app_icons.h"), "w").write("\n".join(
    ["// Made by tools/make_icons.py; do not edit.", "#pragma once", "#include <lvgl.h>", "#ifdef __cplusplus", 'extern "C" {', "#endif"] +
    [f"LV_IMAGE_DECLARE({name});" for name, _ in images] + ["#ifdef __cplusplus", "}", "#endif", ""]))
if len(sys.argv) > 1:
    sheet = Image.new("RGB", (6 * 90, 4 * 90), (0, 0, 0))
    for i, (name, image) in enumerate(images[:20]):
        sheet.paste(image, (i % 6 * 90 + 15, i // 6 * 90 + 15), image)
    sheet.resize((1080, 720), Image.NEAREST).save(sys.argv[1])
print(len(images), "images")
