#!/usr/bin/env python3
# MM6 DX9 - its own HUD pictures (drawn here, no outside art): the panel buttons' icons, the minimap's magnifiers and
# the clock's day / night window (one picture per 15 minutes). Run: python3 hud.py <out dir>
#   *.kic       "KIC1", u16 width, height, then RGBA
#   ClockDial.bin  "GEDL1", u16 width, height, frames, then RGB565 per frame (0 = see-through)
import sys, os, math, struct, random
from PIL import Image, ImageDraw, ImageFilter

OUT = sys.argv[1] if len(sys.argv) > 1 else "Hud"
os.makedirs(OUT, exist_ok=True)
SS = 4                      # drawn 4x larger, then made smaller (smooth edges)
N = 128                     # icon size
GOLD, GOLD_HI, GOLD_DK = (214, 170, 72), (255, 226, 140), (120, 84, 30)
INK = (54, 34, 20)


def canvas(n=N):
    return Image.new("RGBA", (n * SS, n * SS), (0, 0, 0, 0))


def S(v):
    return v * SS


def done(im, n=N):
    return im.resize((n, n), Image.LANCZOS)


def save_kic(name, im):
    w, h = im.size
    with open(os.path.join(OUT, name), "wb") as f:
        f.write(b"KIC1" + struct.pack("<HH", w, h) + im.convert("RGBA").tobytes())
    print(name, w, h)


def shadowed(im, off=3, blur=4, alpha=110):
    a = im.split()[3]
    sh = Image.new("RGBA", im.size, (0, 0, 0, 0))
    sh.putalpha(a.point(lambda v: v * alpha // 255))
    sh = sh.filter(ImageFilter.GaussianBlur(S(blur) / 2))
    base = Image.new("RGBA", im.size, (0, 0, 0, 0))
    base.alpha_composite(sh, (S(off), S(off)))
    base.alpha_composite(im)
    return base


def lerp(a, b, t):
    return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(len(a)))


def vgrad(d, box, top, bot, steps=64):
    x0, y0, x1, y1 = box
    for i in range(steps):
        t = i / (steps - 1)
        d.rectangle([x0, y0 + (y1 - y0) * i / steps, x1, y0 + (y1 - y0) * (i + 1) / steps + 1], fill=lerp(top, bot, t))


def masked(fill_img, mask):
    out = Image.new("RGBA", fill_img.size, (0, 0, 0, 0))
    out.paste(fill_img, (0, 0), mask)
    return out


def glow(im, color=(255, 220, 120), r=10):
    a = im.split()[3].filter(ImageFilter.GaussianBlur(S(r) / 2))
    g = Image.new("RGBA", im.size, color + (0,))
    g.putalpha(a.point(lambda v: min(255, v * 2)))
    out = Image.new("RGBA", im.size, (0, 0, 0, 0))
    out.alpha_composite(g)
    out.alpha_composite(im)
    return out


# ---------------------------------------------------------------- the icons
def scroll():
    im = canvas(); d = ImageDraw.Draw(im)
    paper = Image.new("RGBA", im.size); vgrad(ImageDraw.Draw(paper), (0, 0) + im.size, (246, 230, 190), (214, 186, 132))
    m = Image.new("L", im.size, 0); ImageDraw.Draw(m).rounded_rectangle([S(26), S(22), S(102), S(106)], S(4), fill=255)
    im.alpha_composite(masked(paper, m))
    for y in (22, 106):                                                   # the rolls
        d.rounded_rectangle([S(18), S(y - 9), S(110), S(y + 9)], S(9), fill=(226, 200, 150), outline=INK, width=S(2))
        d.ellipse([S(12), S(y - 9), S(30), S(y + 9)], fill=(196, 166, 112), outline=INK, width=S(2))
        d.ellipse([S(98), S(y - 9), S(116), S(y + 9)], fill=(196, 166, 112), outline=INK, width=S(2))
    for i, y in enumerate(range(40, 92, 10)):                             # writing
        d.line([S(36), S(y), S(92 - (i % 3) * 9), S(y)], fill=(110, 80, 50), width=S(2))
    d.ellipse([S(70), S(76), S(98), S(104)], fill=(170, 30, 30), outline=(110, 10, 10), width=S(2))   # the seal
    d.ellipse([S(78), S(84), S(90), S(96)], outline=(220, 90, 80), width=S(2))
    d.rectangle([S(26), S(22), S(102), S(106)], outline=None)
    return im


def book(open_=True, cover=(120, 40, 30), gem=False):
    im = canvas(); d = ImageDraw.Draw(im)
    if open_:
        d.polygon([(S(10), S(34)), (S(64), S(44)), (S(118), S(34)), (S(118), S(104)), (S(64), S(114)), (S(10), S(104))], fill=cover, outline=INK)
        for side in (-1, 1):
            x0 = 64; x1 = 64 + side * 50
            pts = [(S(x0), S(40)), (S(x1), S(28)), (S(x1), S(98)), (S(x0), S(108))]
            d.polygon(pts, fill=(250, 238, 206), outline=INK)
            for k in range(6):
                y = 42 + k * 10
                d.line([(S(x0 + side * 8), S(y + 6)), (S(x1 - side * 8), S(y - 4))], fill=(150, 120, 86), width=S(2))
        d.line([(S(64), S(40)), (S(64), S(108))], fill=INK, width=S(2))
        # the quill
        d.polygon([(S(84), S(16)), (S(116), S(4)), (S(96), S(30)), (S(86), S(66))], fill=(240, 240, 236), outline=(120, 120, 120))
        d.line([(S(86), S(66)), (S(104), S(18))], fill=(110, 110, 110), width=S(2))
    else:
        d.rounded_rectangle([S(22), S(12), S(104), S(116)], S(8), fill=cover, outline=INK, width=S(3))
        d.rectangle([S(30), S(14), S(102), S(114)], outline=GOLD, width=S(3))
        d.rectangle([S(98), S(18), S(110), S(110)], fill=(240, 226, 190))
        for y in range(22, 110, 6): d.line([(S(99), S(y)), (S(109), S(y))], fill=(190, 170, 130), width=S(1))
        if gem:
            cx, cy = 62, 62
            d.polygon([(S(cx), S(cy - 22)), (S(cx + 18), S(cy)), (S(cx), S(cy + 22)), (S(cx - 18), S(cy))], fill=(70, 120, 230), outline=GOLD_HI)
            d.polygon([(S(cx), S(cy - 22)), (S(cx + 18), S(cy)), (S(cx), S(cy))], fill=(130, 180, 255))
            for a in range(0, 360, 45):
                r = math.radians(a)
                d.line([(S(cx + math.cos(r) * 26), S(cy + math.sin(r) * 26)), (S(cx + math.cos(r) * 34), S(cy + math.sin(r) * 34))], fill=GOLD_HI, width=S(2))
    return im


def mapicon():
    im = canvas(); d = ImageDraw.Draw(im)
    xs = [10, 38, 66, 94, 118]
    for i in range(4):
        top, bot = (24, 104) if i % 2 == 0 else (14, 114)
        c = (232, 214, 168) if i % 2 == 0 else (206, 184, 136)
        d.polygon([(S(xs[i]), S(top if i % 2 == 0 else bot - 90)), (S(xs[i + 1]), S(bot - 90 if i % 2 == 0 else top)), (S(xs[i + 1]), S(bot if i % 2 == 0 else top + 80)), (S(xs[i]), S(top + 80 if i % 2 == 0 else bot))], fill=c, outline=INK)
    random.seed(5)
    d.ellipse([S(22), S(40), S(56), S(70)], fill=(100, 150, 200))                       # a lake
    for x, y in [(76, 44), (88, 52), (70, 58)]:                                        # woods
        d.polygon([(S(x), S(y - 10)), (S(x + 7), S(y + 4)), (S(x - 7), S(y + 4))], fill=(60, 110, 50))
    path = [(24, 96), (40, 84), (54, 90), (70, 78), (86, 84), (100, 68)]
    for i in range(len(path) - 1):
        if i % 1 == 0: d.line([S(path[i][0]), S(path[i][1]), S(path[i + 1][0]), S(path[i + 1][1])], fill=(150, 40, 30), width=S(3))
    x, y = 100, 66
    d.line([S(x - 7), S(y - 7), S(x + 7), S(y + 7)], fill=(180, 20, 20), width=S(4))
    d.line([S(x - 7), S(y + 7), S(x + 7), S(y - 7)], fill=(180, 20, 20), width=S(4))
    return im


def calendar():
    im = canvas(); d = ImageDraw.Draw(im)
    d.rounded_rectangle([S(16), S(20), S(112), S(112)], S(8), fill=(248, 240, 220), outline=INK, width=S(3))
    d.rounded_rectangle([S(16), S(20), S(112), S(46)], S(8), fill=(150, 40, 34), outline=INK, width=S(3))
    for x in (38, 90):
        d.rounded_rectangle([S(x - 4), S(10), S(x + 4), S(30)], S(3), fill=GOLD, outline=GOLD_DK, width=S(2))
    for r in range(4):
        for c in range(6):
            x, y = 26 + c * 14, 54 + r * 14
            col = (200, 186, 150) if (r * 6 + c) != 15 else (170, 40, 30)
            d.rectangle([S(x), S(y), S(x + 9), S(y + 9)], fill=col)
    # the sun and the moon on the red band
    d.ellipse([S(28), S(26), S(42), S(40)], fill=(255, 210, 70))
    d.ellipse([S(86), S(26), S(100), S(40)], fill=(240, 240, 220)); d.ellipse([S(91), S(24), S(105), S(38)], fill=(150, 40, 34))
    return im


def campfire():
    im = canvas(); d = ImageDraw.Draw(im)
    # a tent behind
    d.polygon([(S(64), S(14)), (S(116), S(96)), (S(12), S(96))], fill=(170, 130, 80), outline=INK)
    d.polygon([(S(64), S(14)), (S(80), S(96)), (S(48), S(96))], fill=(70, 48, 30))
    d.line([S(64), S(8), S(64), S(20)], fill=INK, width=S(3))
    # logs and flames
    d.rounded_rectangle([S(30), S(98), S(98), S(110)], S(5), fill=(110, 70, 40), outline=INK, width=S(2))
    d.rounded_rectangle([S(40), S(92), S(88), S(104)], S(5), fill=(130, 84, 48), outline=INK, width=S(2))
    fl = Image.new("RGBA", im.size, (0, 0, 0, 0)); fd = ImageDraw.Draw(fl)
    for (cx, h, w, c) in [(64, 52, 22, (240, 110, 30)), (56, 38, 14, (255, 170, 40)), (72, 40, 14, (255, 170, 40)), (64, 30, 10, (255, 236, 140))]:
        fd.polygon([(S(cx), S(98 - h)), (S(cx + w), S(96)), (S(cx - w), S(96))], fill=c)
    fl = fl.filter(ImageFilter.GaussianBlur(S(1)))
    im.alpha_composite(glow(fl, (255, 150, 40), 6))
    return im


def question():
    im = canvas(); d = ImageDraw.Draw(im)
    d.ellipse([S(10), S(10), S(118), S(118)], fill=(40, 60, 110), outline=GOLD, width=S(7))
    d.ellipse([S(18), S(18), S(110), S(110)], outline=GOLD_DK, width=S(2))
    d.arc([S(40), S(26), S(88), S(74)], 190, 50 + 360, fill=GOLD_HI, width=S(12))
    d.line([S(78), S(66), S(64), S(78)], fill=GOLD_HI, width=S(12))
    d.line([S(64), S(76), S(64), S(84)], fill=GOLD_HI, width=S(12))
    d.ellipse([S(57), S(92), S(71), S(106)], fill=GOLD_HI)
    return im


def star_spell():
    im = canvas(); d = ImageDraw.Draw(im)
    pts = []
    for i in range(16):
        r = 56 if i % 2 == 0 else 20
        a = math.radians(i * 22.5 - 90)
        pts.append((S(64 + math.cos(a) * r), S(64 + math.sin(a) * r)))
    d.polygon(pts, fill=(150, 210, 255))
    d.ellipse([S(48), S(48), S(80), S(80)], fill=(255, 255, 255))
    return glow(im, (110, 170, 255), 12)


def swords():
    im = canvas(); d = ImageDraw.Draw(im)
    for s in (-1, 1):
        x0, x1 = 64 - s * 44, 64 + s * 40
        d.line([S(x0), S(108), S(x1), S(16)], fill=(220, 226, 236), width=S(9))
        d.line([S(x0), S(108), S(x1), S(16)], fill=(150, 156, 170), width=S(2))
        gx, gy = 64 - s * 30, 84
        d.line([S(gx - 12), S(gy - 6 * s), S(gx + 12), S(gy + 6 * s)], fill=GOLD, width=S(7))
        d.line([S(x0), S(108), S(64 - s * 34), S(94)], fill=(110, 70, 40), width=S(9))
    return im


def helm():
    im = canvas(); d = ImageDraw.Draw(im)
    d.chord([S(22), S(14), S(106), S(98)], 180, 360, fill=(170, 176, 186), outline=INK, width=S(3))
    d.rectangle([S(22), S(56), S(106), S(102)], fill=(170, 176, 186), outline=INK, width=S(3))
    d.rectangle([S(40), S(58), S(88), S(68)], fill=(30, 30, 36))
    d.rectangle([S(58), S(58), S(70), S(100)], fill=(30, 30, 36))
    d.line([S(64), S(16), S(64), S(56)], fill=GOLD, width=S(6))
    d.polygon([(S(64), S(6)), (S(74), S(20)), (S(54), S(20))], fill=(180, 30, 30))
    return im


def magnifier(plus):
    im = canvas(); d = ImageDraw.Draw(im)
    d.ellipse([S(6), S(6), S(122), S(122)], fill=(36, 30, 24), outline=GOLD, width=S(9))
    d.ellipse([S(16), S(16), S(112), S(112)], outline=GOLD_DK, width=S(3))
    d.ellipse([S(30), S(26), S(80), S(76)], fill=(150, 196, 230), outline=GOLD_HI, width=S(6))
    d.chord([S(36), S(32), S(74), S(70)], 200, 290, fill=(220, 240, 255))
    d.line([S(74), S(72), S(98), S(98)], fill=GOLD_HI, width=S(12))
    d.line([S(44), S(51), S(66), S(51)], fill=INK, width=S(6))
    if plus:
        d.line([S(55), S(40), S(55), S(62)], fill=INK, width=S(6))
    return im


def finish(im, glow_on=False):
    im = shadowed(im)
    if glow_on:
        im = glow(im, (255, 214, 120), 8)
    return done(im)


ICONS = {
    "Ui-Ch-quest": scroll, "Ui-Ch-notes": lambda: book(True), "Ui-Ch-map": mapicon, "Ui-Ch-cal": calendar,
    "Ui-Ch-rest": campfire, "Ui-Help": question, "Ui-SpellQuick": star_spell, "Ui-SpellAttack": swords,
    "Ui-Ch-book": lambda: book(False, (70, 40, 110), True), "Ui-Ch-char": helm,
}


# ---------------------------------------------------------------- the clock's day / night window
def sky_at(h):
    keys = [(0, (10, 14, 40), (22, 30, 70)), (4.5, (14, 20, 56), (40, 40, 90)), (5.5, (70, 70, 130), (240, 140, 100)),
            (7, (110, 160, 220), (230, 200, 160)), (9, (70, 140, 230), (160, 200, 240)), (16, (70, 140, 230), (160, 200, 240)),
            (18.5, (100, 110, 190), (250, 170, 90)), (20, (60, 50, 110), (220, 110, 80)), (21.5, (18, 22, 60), (40, 40, 90)), (24, (10, 14, 40), (22, 30, 70))]
    for i in range(len(keys) - 1):
        a, b = keys[i], keys[i + 1]
        if a[0] <= h <= b[0]:
            t = (h - a[0]) / (b[0] - a[0])
            return lerp(a[1], b[1], t), lerp(a[2], b[2], t)
    return keys[0][1], keys[0][2]


def dial_frame(idx, W=84, H=44):
    h = idx / 4.0
    big = Image.new("RGBA", (W * SS, H * SS), (0, 0, 0, 0))
    top, bot = sky_at(h)
    sky = Image.new("RGBA", big.size); vgrad(ImageDraw.Draw(sky), (0, 0) + big.size, top, bot)
    d = ImageDraw.Draw(sky)
    cx, cy, R = W * SS / 2, H * SS - S(2), W * SS / 2 - S(2)
    night = h < 5 or h >= 21
    if night or h < 6 or h > 20:
        random.seed(7)
        k = 1.0 if night else 0.4
        for _ in range(26):
            x, y = random.uniform(0, W), random.uniform(0, H * 0.75)
            c = int(255 * k * random.uniform(0.5, 1))
            d.ellipse([S(x) - 3, S(y) - 3, S(x) + 3, S(y) + 3], fill=(c, c, min(255, c + 10)))
    # the sun 05:00 - 21:00, the moon at night - over an arc
    sun = 5 <= h < 21
    f = (h - 5) / 16 if sun else ((h - 21) if h >= 21 else (h + 3)) / 8
    a = math.pi + f * math.pi
    bx, by = cx + math.cos(a) * R * 0.72, cy + math.sin(a) * R * 0.72
    if sun:
        g = Image.new("RGBA", big.size, (0, 0, 0, 0)); ImageDraw.Draw(g).ellipse([bx - S(9), by - S(9), bx + S(9), by + S(9)], fill=(255, 220, 120, 150))
        sky.alpha_composite(g.filter(ImageFilter.GaussianBlur(S(3))))
        d.ellipse([bx - S(5), by - S(5), bx + S(5), by + S(5)], fill=(255, 236, 150), outline=(240, 160, 50), width=S(1))
    else:
        d.ellipse([bx - S(5), by - S(5), bx + S(5), by + S(5)], fill=(236, 236, 214))
        d.ellipse([bx - S(2), by - S(6), bx + S(7), by + S(3)], fill=top)
    # clouds by day
    if 6 <= h < 20:
        random.seed(11 + idx // 8)
        for _ in range(3):
            x, y = random.uniform(10, W - 10), random.uniform(10, H * 0.55)
            c = lerp(bot, (255, 255, 255), 0.75)
            for k in range(4):
                d.ellipse([S(x + k * 4 - 6), S(y - 3 - (k % 2) * 2), S(x + k * 4 + 2), S(y + 3)], fill=c)
    # hills along the bottom, darker by night
    land = lerp((40, 80, 40), (8, 14, 16), 1.0 if night else (0.6 if (h < 6.5 or h > 19.5) else 0))
    pts = [(0, H * SS)]
    for x in range(0, W + 1, 2):
        y = H - 7 - 3 * math.sin(x * 0.11) - 2 * math.sin(x * 0.27 + 1)
        pts.append((S(x), S(y)))
    pts.append((W * SS, H * SS)); d.polygon(pts, fill=land)
    far = lerp(land, top, 0.45)
    # half-round window with a gold rim
    m = Image.new("L", big.size, 0); ImageDraw.Draw(m).pieslice([cx - R, cy - R, cx + R, cy + R], 180, 360, fill=255)
    big.paste(sky, (0, 0), m)
    rim = ImageDraw.Draw(big)
    rim.arc([cx - R, cy - R, cx + R, cy + R], 180, 360, fill=GOLD, width=S(2))
    rim.line([cx - R, cy, cx + R, cy], fill=GOLD, width=S(2))
    return big.resize((W, H), Image.LANCZOS)


def save_dial():
    W, H, F = 84, 44, 96
    out = bytearray(b"GEDL1" + struct.pack("<HHH", W, H, F))
    for i in range(F):
        im = dial_frame(i, W, H)
        for r, g, b, a in im.getdata():
            if a < 100:
                out += b"\0\0"; continue
            v = (r >> 3) << 11 | (g >> 2) << 5 | (b >> 3)
            out += struct.pack("<H", v or 0x0821)
    with open(os.path.join(OUT, "ClockDial.bin"), "wb") as f:
        f.write(out)
    print("ClockDial.bin", W, H, F)


if __name__ == "__main__":
    for name, fn in ICONS.items():
        save_kic(name + ".kic", finish(fn()))
        if name.startswith("Ui-Ch-"):
            save_kic(name + "-On.kic", finish(fn(), True))
    save_kic("Ui-ZoomIn.kic", finish(magnifier(True)))
    save_kic("Ui-ZoomOut.kic", finish(magnifier(False)))
    save_dial()
    if "--preview" in sys.argv:
        sheet = Image.new("RGBA", (N * 6, N * 3 + 120), (60, 46, 30, 255))
        for i, (name, fn) in enumerate(list(ICONS.items()) + [("in", lambda: magnifier(True)), ("out", lambda: magnifier(False))]):
            sheet.alpha_composite(finish(fn()), ((i % 6) * N, (i // 6) * N))
        for i in range(12):
            fr = dial_frame(i * 8).resize((84 * 1, 44 * 1))
            sheet.alpha_composite(fr, (i * 64 % (N * 6), N * 2 + 10 + (i * 64 // (N * 6)) * 50))
        sheet.save("/tmp/hud_preview.png")
