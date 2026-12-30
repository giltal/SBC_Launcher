"""Makes panel_font.h, the letters of lx-panel, out of the font of the home screen: python3 core/panel_font.py <LVGL's folder>. Needs Pillow."""
import os, sys
from PIL import Image, ImageDraw, ImageFont
CHARS = [*range(0x20, 0x7F), *range(0xA0, 0x100), 0x2013, 0x2019, 0x2026]
out = ["/* Made by core/panel_font.py from Montserrat Medium (SIL Open Font License 1.1, https://github.com/JulietaUla/Montserrat). Do not edit. */",
       "#pragma once", "#include <stdint.h>",
       "typedef struct { uint16_t code, at; uint8_t w, h, step; int8_t x, y; } glyph_t;      /* 4 bits a point, a row begins with a new byte; x, y: from the pen and the top of the line */",
       "typedef struct { int line, n; const glyph_t *g; const uint8_t *px; } font_t;"]
for size in (15, 19, 25):
    f = ImageFont.truetype(sys.argv[1] + "/scripts/generators/built_in_font/Montserrat-Medium.ttf", size); up, down = f.getmetrics(); g, px = [], []
    for c in CHARS:
        x0, y0, x1, y1 = f.getbbox(chr(c)); w, h = max(0, x1 - x0), max(0, y1 - y0); im = Image.new("L", (w or 1, h or 1))
        ImageDraw.Draw(im).text((-x0, -y0), chr(c), 255, f); g.append(f"{{{c},{len(px)},{w},{h},{round(f.getlength(chr(c)))},{x0},{y0}}}")
        for y in range(h):
            row = [im.getpixel((x, y)) // 17 for x in range(w)] + [0]
            px += [row[x] << 4 | row[x + 1] for x in range(0, w, 2)]
    assert len(px) < 65536
    out += [f"static const uint8_t px{size}[] = {{", *(",".join(map(str, px[i:i + 60])) + "," for i in range(0, len(px), 60)), "};",
            f"static const glyph_t g{size}[] = {{ {', '.join(g)} }};", f"static const font_t font{size} = {{ {up + down}, {len(CHARS)}, g{size}, px{size} }};"]
open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "panel_font.h"), "w", newline="\n").write("\n".join(out) + "\n")
