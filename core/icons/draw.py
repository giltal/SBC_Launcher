"""Draws the icons of the emulators that the P4 does not have, in the flat style of its Game Boy Advance and PlayStation icons (needs Pillow)."""
import math
import os
from PIL import Image, ImageDraw

S = 8            # drawn 8 times as large
OUT = os.path.dirname(os.path.abspath(__file__))


def icon(name, draw):
    im = Image.new("RGBA", (88 * S, 88 * S), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    r = lambda x0, y0, x1, y1, c, q=0: d.rounded_rectangle((x0 * S, y0 * S, x1 * S - 1, y1 * S - 1), q * S, c)
    o = lambda x, y, q, c: d.ellipse(((x - q) * S, (y - q) * S, (x + q) * S, (y + q) * S), c)
    p = lambda pts, c: d.polygon([(x * S, y * S) for x, y in pts], c)
    r(0, 0, 88, 88, "#2a2b45", 20)
    draw(r, o, p, d)
    im.resize((88, 88), Image.LANCZOS).save(os.path.join(OUT, f"emu.{name}.png"), optimize=True)


def cross(r, x, y, a, b, c):
    r(x - a, y - b, x + a, y + b, c, 1)
    r(x - b, y - a, x + b, y + a, c, 1)


def arcade(r, o, p, d):
    p([(26, 10), (62, 10), (66, 78), (22, 78)], "#d13b4b")
    r(27, 12, 61, 20, "#ffd166", 2)
    r(29, 23, 59, 46, "#141526", 2)
    for i, c in enumerate(("#7bd389", "#5bc0eb", "#ff8fa3")):
        for k in range(4):
            r(33 + k * 6, 27 + i * 5, 37 + k * 6, 30 + i * 5, c, 1)
    r(43, 41, 46, 44, "#ffffff")
    p([(24, 49), (64, 49), (67, 58), (21, 58)], "#8c2233")
    r(33, 48, 35, 54, "#e8e8f0")
    o(34, 47, 3, "#ffd166")
    for x, c in ((46, "#5bc0eb"), (52, "#7bd389"), (58, "#ffffff")):
        o(x, 53.5, 2, c)
    r(37, 63, 51, 74, "#8c2233", 2)
    r(43, 65, 45, 70, "#ffd166")


def fba(r, o, p, d):
    r(8, 24, 80, 70, "#8c2233", 7)
    r(8, 24, 80, 65, "#d13b4b", 7)
    o(26.5, 52, 7, "#8c2233")
    r(25, 36, 28, 52, "#e8e8f0")
    o(26.5, 34, 6.5, "#ffd166")
    for x, y, c in ((44, 50, "#ff6b6b"), (53, 44, "#ffd166"), (62, 43, "#7bd389"), (71, 47, "#5bc0eb")):
        o(x, y, 4.6, "#141526")
        o(x, y, 3.6, c)
    r(60, 29, 72, 32, "#ffd166", 1)


def n64(r, o, p, d):
    p([(12, 34), (76, 34), (68, 50), (58, 50), (53, 74), (47, 78), (41, 78), (35, 74), (30, 50), (20, 50)], "#a7abb8")
    p([(12, 34), (26, 34), (28, 66), (20, 72), (13, 66)], "#a7abb8")
    p([(62, 34), (76, 34), (75, 66), (68, 72), (60, 66)], "#a7abb8")
    r(12, 24, 76, 48, "#bfc3cf", 12)
    cross(r, 23, 36, 6, 2.2, "#454861")
    o(44, 33, 2.4, "#e63946")
    o(44, 50, 7, "#8d91a0")
    o(44, 50, 4.5, "#e8e8f0")
    for x, y in ((66, 28), (66, 39), (60.5, 33.5), (71.5, 33.5)):
        o(x, y, 2.6, "#ffd166")
    o(56, 42, 3, "#3a86ff")
    o(50.5, 37, 2.6, "#40b86a")


def dc(r, o, p, d):
    r(12, 24, 76, 70, "#e3e5ec", 9)
    r(12, 58, 76, 70, "#c5c8d3", 6)
    o(44, 41, 17, "#c5c8d3")
    o(44, 41, 15, "#f4f5f9")
    pts = []
    for i in range(200):                               # a spiral, thin inside and broad outside
        a, q = i / 199 * 4.6 * math.pi, 1 + i / 199 * 10.5
        pts.append((44 + q * math.cos(a), 41 + q * math.sin(a), 0.8 + i / 199 * 1.1))
    for x, y, q in pts:
        o(x, y, q, "#ff7a1a")
    for x in (19, 32, 45, 58):
        r(x, 61, x + 11, 66, "#5b5e74", 2)
    p([(69, 29), (72, 34), (66, 34)], "#ff7a1a")


def psp(r, o, p, d):
    r(6, 26, 82, 62, "#0e0f1a", 17)
    r(7, 27, 81, 61, "#33364d", 16)
    r(22, 30, 66, 57, "#0e0f1a", 2)
    r(24, 32, 64, 55, "#3a86ff", 1)
    p([(24, 55), (24, 46), (34, 40), (44, 47), (54, 38), (64, 45), (64, 55)], "#1d4fa8")
    o(57, 37, 2.6, "#ffd166")
    cross(r, 14.5, 41, 5, 1.8, "#c5c8d3")
    o(14.5, 52, 2.6, "#8d91a0")
    for x, y, c in ((73.5, 36, "#7bd389"), (73.5, 46, "#5bc0eb"), (68.9, 41, "#ff8fd0"), (78.1, 41, "#ff6b6b")):
        o(x, y, 2.1, c)


def sgx(r, o, p, d):
    r(10, 22, 78, 70, "#6b7080", 6)
    r(10, 22, 78, 36, "#7f8596", 6)
    for x in range(16, 74, 6):
        r(x, 26, x + 3, 32, "#565b6a", 1)
    r(24, 40, 64, 46, "#23253a", 2)
    r(32, 36, 56, 43, "#f4f5f9", 1)
    r(34, 38, 54, 41, "#e63946")
    o(20, 57, 5, "#23253a")
    o(20, 57, 3, "#40b86a")
    r(34, 54, 68, 62, "#23253a", 2)
    for x in range(37, 66, 5):
        r(x, 56, x + 3, 60, "#ffd166", 1)


for f in (arcade, fba, n64, dc, psp, sgx):
    icon(f.__name__, f)
