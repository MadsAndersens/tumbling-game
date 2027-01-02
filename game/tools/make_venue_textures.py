#!/usr/bin/env python3
"""Paints the textures of the smaller venues (local gym, town sports hall,
national arena) into game/assets/hall/. Everything is generated here; every
name and mark is made up. Needs the same things as make_hall_textures.py.

    python3 game/tools/make_venue_textures.py [name ...]

The atlases are 2048 x 1024; the rectangles are listed again in venues.cpp.
"""
import sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter
from make_hall_textures import emblem, font, mark, noise, ramp, save, streaks, sample, text, to_img

BLACK, BOLD, SEMI = "InterDisplay-Black", "InterDisplay-Bold", "InterDisplay-SemiBold"


# ------------------------------------------------------------ surfaces (tile)
def floor_wood():
    """Sports floor of beech strips along x, 4 x 4 m."""
    n, rows = 1024, 56
    rng = np.random.default_rng(11)
    y = np.arange(n) * rows / n
    r = y.astype(int)
    out = np.zeros((n, n, 3))
    grain = noise(rng, n, n, 340, 6) * 0.6 + noise(rng, n, n, 512, 14) * 0.4
    x = np.arange(n) / n
    for k in range(rows):
        m = r == k
        cuts = np.sort((rng.random() + np.arange(7) / 7 + rng.normal(0, 0.02, 7)) % 1.0)
        idx = np.searchsorted(cuts, x) % 7
        tone = rng.normal(0, 1, 7)[idx]
        warm = rng.normal(0, 1, 7)[idx]
        c = np.stack([0.80 + 0.035 * tone + 0.01 * warm, 0.615 + 0.038 * tone, 0.405 + 0.036 * tone - 0.02 * warm], -1)
        gap = np.min(np.abs(x[:, None] - cuts[None]), 1) < 0.7 / n
        c = c * (1 - 0.30 * gap[:, None])
        out[m] = c[None] * (0.93 + 0.13 * grain[m][..., None])
    seam = np.abs(y - np.round(y)) < 0.035
    out[seam] *= 0.84
    save(to_img(out), "floor_wood.jpg", 86)


def masonry(name, wide, high, base, spread, joint, jw, q, groove, grit=0.16):
    """Bricks or blocks, 2 x 2 m: wide per row, high rows (even)."""
    n = 1024
    rng = np.random.default_rng(len(name))
    Y, X = np.mgrid[0:n, 0:n] / n
    r = (Y * high).astype(int)
    u = X * wide + 0.5 * (r % 2)
    c = np.floor(u).astype(int) % wide
    tone = rng.normal(0, 1, (high, wide))[r, c]
    hue = rng.normal(0, 1, (high, wide))[r, c]
    fu, fv = u - np.floor(u), Y * high - r
    d = np.minimum(np.minimum(fu, 1 - fu) / wide, np.minimum(fv, 1 - fv) / high) * n        # px to the joint
    rough = noise(rng, n, n, 160, 160) - 0.5
    col = np.array(base)[None, None] * (1 + spread * tone + grit * rough)[..., None]
    col[..., 1] *= 1 - 0.5 * spread * hue
    k = np.clip((d + 1.6 * rough - jw) / 1.5, 0, 1)[..., None]
    col = np.array(joint)[None, None] * (1 + 0.12 * rough)[..., None] * (1 - k) + col * k
    # light from above: the upper edge of each stone is bright, the lower one dark
    e = np.clip(1 - np.abs(d - jw - 1.5) / 2.5, 0, 1) * np.where(fv < 0.5, 1, -1) * groove
    save(to_img(np.clip(col * (1 + e[..., None]), 0, 1)), name, q)


def brick():
    masonry("brick.jpg", 8, 24, (0.60, 0.285, 0.21), 0.13, (0.66, 0.62, 0.57), 3.0, 86, 0.10)


def block():
    masonry("block.jpg", 5, 10, (0.95, 0.95, 0.94), 0.010, (0.83, 0.83, 0.82), 1.6, 84, 0.06, 0.035)


def slats():
    """Upright timber slats in front of black felt, 1 x 1 m."""
    n, m = 512, 16
    rng = np.random.default_rng(4)
    x = np.arange(n) * m / n
    k, f = x.astype(int), x - np.floor(x)
    tone = rng.normal(0, 1, m)[k]
    g = noise(rng, n, n, 5, 256) - 0.5
    wood = np.array([0.80, 0.60, 0.40])[None, None] * (1 + 0.05 * tone[None] + 0.13 * g)[..., None]
    on = np.clip(np.minimum(f, 0.74 - f) * n / m / 1.4, 0, 1)[None, :, None]
    lit = (1.04 - 0.16 * np.clip(f / 0.74, 0, 1))[None, :, None]
    save(to_img(wood * lit * on + 0.045 * (1 - on)), "slats.jpg", 84)


# ------------------------------------------------------------------- pictures
def outdoors(w, h, seed, sky=((150, 190, 232), (226, 236, 244)), trees=True):
    """What a camera set for the hall sees through a high window: bright sky, pale trees, all out of focus."""
    rng = np.random.default_rng(seed)
    v = (np.arange(h) / h)[:, None].repeat(w, 1)
    c = ramp(v, [(0, sky[0]), (1, sky[1])])
    cl = 0.6 * noise(rng, h, w, 3, 4) + 0.3 * noise(rng, h, w, 7, 9) + 0.1 * noise(rng, h, w, 20, 24)
    a = np.clip((cl - 0.5) * 4, 0, 1)[..., None] * 0.8
    c = c * (1 - a) + a
    if trees:
        x = np.linspace(0, 1, w)
        top = 0.80 - 0.10 * noise(rng, 2, w, 1, 5)[0] - 0.14 * noise(rng, 2, w, 1, 17)[0] - 0.05 * noise(rng, 2, w, 1, 60)[0]
        leaf = 0.55 * noise(rng, h, w, 14, 22) + 0.45 * noise(rng, h, w, 40, 60)
        t = np.clip((v - top[None]) * 26 + (leaf - 0.5) * 2, 0, 1)[..., None]
        c = c * (1 - t) + t * (np.array([0.40, 0.47, 0.37]) + leaf[..., None] * np.array([0.20, 0.20, 0.16]))
    c = c * 0.72 + 0.28 * np.array([1.0, 0.99, 0.96])
    return to_img(c).filter(ImageFilter.GaussianBlur(7)).convert("RGBA")


def flat(w, h, c):
    return Image.new("RGBA", (w, h), tuple(c) + (255,))


def tumbler(d, x, y, s, turn, col, tuck=0.0):
    """A small drawn figure, turned about its middle (degrees)."""
    a = np.radians(turn)
    R = lambda p: (x + s * (p[0] * np.cos(a) - p[1] * np.sin(a)), y + s * (p[0] * np.sin(a) + p[1] * np.cos(a)))
    hip, neck = (0, 0.05), (0.04, -0.42)
    knee = (0.10 + 0.30 * tuck, 0.45 - 0.52 * tuck)
    foot = (0.0 + 0.05 * tuck, 0.92 - 0.62 * tuck)
    hand = (0.10 + 0.28 * tuck, -1.02 + 1.10 * tuck)
    for p, q, w in ((neck, hip, .21), (hip, knee, .17), (knee, foot, .11), ((0.04, -0.38), hand, .10)):
        d.line([R(p), R(q)], fill=col, width=max(2, int(s * w)))
        for e in (p, q):
            c = R(e)
            r = s * w / 2
            d.ellipse([c[0] - r, c[1] - r, c[0] + r, c[1] + r], fill=col)
    c = R((0.07, -0.60))
    r = s * 0.13
    d.ellipse([c[0] - r, c[1] - r, c[0] + r, c[1] + r], fill=col)


def salto_strip(im, box, col, n=6):
    """A back salto in n pictures along an arc."""
    d = ImageDraw.Draw(im, "RGBA")
    x0, y0, x1, y1 = box
    for k in range(n):
        t = k / (n - 1)
        s = (y1 - y0) * 0.30
        tumbler(d, x0 + s + (x1 - x0 - 2 * s) * t, y1 - s * 1.0 - (y1 - y0 - 2.1 * s) * 4 * t * (1 - t), s, -360 * t, col, np.exp(-((t - 0.5) / 0.22) ** 2))


def gym():
    im = flat(2048, 1024, (128, 128, 128))
    ink, blue, sun = (22, 40, 92), (28, 78, 178), (250, 196, 40)
    # painted on the end wall: club name with a salto over it, 1024 x 384 on the wall's white
    p = flat(1024, 384, (237, 237, 235))
    d = ImageDraw.Draw(p)
    d.rectangle([0, 300, 1024, 384], fill=blue)
    d.rectangle([0, 288, 1024, 296], fill=sun)
    salto_strip(p, (30, 8, 994, 180), blue, 7)
    text(p, (36, 278), "TUMBLING CLUB", font(117, BLACK), ink)
    text(p, (40, 362), "RUN.  JUMP.  FLY.  LAND.  AGAIN.", font(50, BOLD), (255, 255, 255))
    im.paste(p, (0, 0))
    # window view 512 x 384
    im.paste(outdoors(512, 384, 21), (1024, 0))
    # posters 256 x 384 each
    q = to_img(ramp(np.linspace(0, 1, 384)[:, None].repeat(256, 1), [(0, (250, 120, 60)), (1, (190, 26, 82))])).convert("RGBA")
    dq = ImageDraw.Draw(q)
    tumbler(dq, 128, 150, 92, 160, (255, 246, 230), 0.0)
    text(q, (20, 322), "SPRING", font(58, BLACK)); text(q, (20, 362), "CAMP 2026", font(37, BOLD))
    im.paste(q, (1536, 0))
    q = flat(256, 384, (244, 242, 236)); dq = ImageDraw.Draw(q)
    text(q, (18, 46), "ROUND-OFF", font(37, BLACK), ink)
    for k, (a, t) in enumerate(((0, 0), (-70, .1), (-180, .1), (-300, .5), (-350, .0))):
        tumbler(dq, 62 + 66 * (k % 3), 132 + 128 * (k // 3), 48, a, blue if k % 2 else ink, t)
    text(q, (18, 362), "hands, feet, push!", font(25, SEMI), ink)
    im.paste(q, (1792, 0))
    # whiteboard 512 x 320: the coach's plan
    b = flat(512, 320, (246, 248, 250)); db = ImageDraw.Draw(b)
    f = font(29, "InterDisplay-MediumItalic")
    text(b, (22, 42), "Thursday", font(36, "InterDisplay-BoldItalic"), (190, 30, 40))
    for k, s in enumerate(("warm-up 15 min", "8 x round-off, whip", "3 whips + double tuck", "pit: double straight", "full pass, 8 skills!")):
        text(b, (44, 92 + 42 * k), s, f, (24, 48, 130))
        db.line([20, 82 + 42 * k, 27, 89 + 42 * k, 38, 72 + 42 * k] if k < 3 else [22, 82 + 42 * k, 36, 82 + 42 * k], fill=(30, 130, 70), width=4)
    db.arc([350, 60, 490, 200], 160, 400, fill=(190, 30, 40), width=5)
    tumbler(db, 420, 135, 40, 200, (24, 48, 130), 0.9)
    db.line([330, 262, 500, 262], fill=(24, 48, 130), width=5)
    im.paste(b, (0, 384))
    # clock 256 x 256 on the wall's white
    c = flat(1024, 1024, (237, 237, 235)); dc = ImageDraw.Draw(c)
    dc.ellipse([30, 30, 994, 994], fill=(30, 32, 38)); dc.ellipse([75, 75, 949, 949], fill=(250, 250, 248))
    for k in range(60):
        a = np.radians(6 * k); r0 = 330 if k % 5 == 0 else 385
        dc.line([512 + r0 * np.sin(a), 512 - r0 * np.cos(a), 512 + 410 * np.sin(a), 512 - 410 * np.cos(a)], fill=(20, 20, 24), width=26 if k % 5 == 0 else 8)
    for a, l, w in ((np.radians(145), 250, 44), (np.radians(300), 370, 30)):
        dc.line([512, 512, 512 + l * np.sin(a), 512 - l * np.cos(a)], fill=(20, 20, 24), width=w)
    im.paste(c.resize((256, 256), Image.LANCZOS), (512, 384))
    # notice board 512 x 320
    n = flat(512, 320, (176, 128, 84)); dn = ImageDraw.Draw(n)
    rng = np.random.default_rng(8)
    for x, y, w, h, cc in ((20, 24, 90, 124, (250, 250, 246)), (126, 18, 120, 84, (255, 236, 150)), (262, 30, 84, 118, (250, 250, 250)), (362, 20, 128, 92, (205, 228, 250)),
                           (130, 120, 112, 150, (250, 250, 248)), (24, 168, 92, 126, (250, 214, 214)), (264, 170, 100, 120, (222, 244, 214)), (382, 134, 104, 146, (252, 252, 250))):
        dn.rectangle([x + 3, y + 4, x + w + 3, y + h + 4], fill=(120, 84, 52)); dn.rectangle([x, y, x + w, y + h], fill=cc)
        for k in range(int(h / 15) - 1):
            dn.line([x + 9, y + 15 + 14 * k, x + 9 + (w - 20) * (0.45 + 0.55 * rng.random()), y + 15 + 14 * k], fill=(70, 74, 96) if k else (170, 30, 40), width=3 if k else 6)
        dn.ellipse([x + w / 2 - 5, y + 2, x + w / 2 + 5, y + 12], fill=(200, 30, 40))
    im.paste(n, (768, 384))
    # pennants the club has won: 6 of 128 x 256, printed on cloth
    cols = [((190, 28, 44), "2019"), ((28, 78, 178), "2021"), ((20, 110, 74), "2022"), ((232, 160, 24), "2023"), ((92, 38, 140), "2024"), ((24, 40, 92), "2025")]
    for i, (cc, yr) in enumerate(cols):
        g = flat(128, 256, cc)
        g.alpha_composite(emblem(84, (255, 255, 255), (255, 226, 130)), (22, 54))
        dg = ImageDraw.Draw(g)
        dg.rectangle([0, 0, 128, 16], fill=(240, 206, 90)); dg.rectangle([0, 240, 128, 256], fill=(240, 206, 90))
        dg.text((64, 205), yr, font=font(42, BLACK), fill=(255, 255, 255), anchor="ms")
        im.paste(g, (1280 + 128 * i, 384))
    # locker doors 512 x 384 (8 across, one high) and a green way-out sign 160 x 80
    v = np.zeros((384, 512, 3)) + np.array([0.33, 0.45, 0.60])
    x = np.arange(512) % 64
    v *= (1 - 0.55 * ((x < 2) | (x > 61)))[None, :, None]
    for k in range(6):
        v[34 + 9 * k:37 + 9 * k, (x > 16) & (x < 48)] *= 0.55
    v[190:214, (x > 50) & (x < 56)] = 0.75
    im.paste(to_img(v), (0, 720))
    s = flat(160, 80, (12, 130, 70)); ds = ImageDraw.Draw(s)
    ds.text((80, 58), "EXIT", font=font(54, BOLD), fill=(255, 255, 255), anchor="ms")
    im.paste(s, (512, 720))
    # cloth sign over the pit 1024 x 128
    s = flat(1024, 128, blue)
    s.alpha_composite(emblem(100, (255, 255, 255), sun), (20, 14))
    text(s, (146, 92), "FOAM PIT  ·  ONE AT A TIME", font(66, BLACK))
    im.paste(s, (512, 848))
    save(im, "gym.jpg", 88)


def town():
    im = flat(2048, 1024, (128, 128, 128))
    # the cup's banner, painted by the parents: 1024 x 256
    b = flat(1024, 256, (250, 248, 240)); db = ImageDraw.Draw(b)
    for k, ch in enumerate("CLUB CUP"):
        cc = ((206, 34, 44), (28, 92, 190), (24, 136, 80), (236, 150, 20))[k % 4]
        db.text((70 + 112 * k + (0 if k < 4 else -20), 176 + (6 if k % 2 else -6)), ch, font=font(172, BLACK), fill=cc, anchor="ls")
    db.text((512, 232), "TUMBLING FOR ALL  ·  2026", font=font(44, BOLD), fill=(40, 44, 70), anchor="ms")
    im.paste(b, (0, 0))
    im.paste(outdoors(512, 384, 33, ((172, 196, 222), (240, 238, 228))), (1024, 0))
    # old scoreboard 512 x 384
    s = flat(512, 384, (20, 24, 30)); ds = ImageDraw.Draw(s)
    ds.rectangle([6, 6, 505, 377], outline=(200, 204, 208), width=6)
    for x, y, t in ((128, 50, "HOME"), (384, 50, "GUESTS"), (256, 236, "TIME")):
        ds.text((x, y), t, font=font(32, BOLD), fill=(236, 238, 240), anchor="ms")
    seg = {"0": "abcdef", "1": "bc", "2": "abged", "3": "abgcd", "4": "fgbc", "5": "afgcd", "6": "afgedc", "7": "abc", "8": "abcdefg", "9": "abcdfg"}
    def digit(x, y, w, h, ch, on=(255, 64, 36)):
        t = max(5, w // 7)
        lines = {"a": (0, 0, 1, 0), "b": (1, 0, 1, .5), "c": (1, .5, 1, 1), "d": (0, 1, 1, 1), "e": (0, .5, 0, 1), "f": (0, 0, 0, .5), "g": (0, .5, 1, .5)}
        for k, (p, q, r, u) in lines.items():
            ds.line([x + p * w, y + q * h, x + r * w, y + u * h], fill=on if k in seg[ch] else (44, 30, 32), width=t)
    for k, (x, ch) in enumerate(((66, "0"), (142, "8"), (318, "2"), (394, "6"))):
        digit(x, 72, 48, 112, ch)
    for x, ch in ((104, "1"), (174, "4"), (290, "3"), (360, "0")):
        digit(x, 262, 44, 88, ch, (255, 190, 40))
    for y in (286, 326):
        ds.ellipse([249, y, 263, y + 14], fill=(255, 190, 40))
    im.paste(s, (1536, 0))
    # boards of the local shops, 6 of 512 x 128
    shops = [("CORNER BAKERY", (246, 226, 176), (120, 60, 20), 1), ("TWO WHEELS BIKES", (24, 120, 84), (255, 255, 255), 4), ("THE OLD PHARMACY", (250, 250, 250), (20, 120, 60), 2),
             ("HARBOUR FISH", (22, 66, 128), (255, 255, 255), 3), ("PIZZA & PASTA", (198, 30, 38), (255, 250, 235), 1), ("GREEN HILL GARDEN", (226, 238, 206), (40, 92, 36), 0)]
    for i, (t, bg, fg, k) in enumerate(shops):
        s = flat(512, 128, bg)
        s.alpha_composite(mark(k, 72, fg), (18, 28))
        size = 60
        while ImageDraw.Draw(s).textlength(t, font=font(size, BLACK)) > 392: size -= 1
        ImageDraw.Draw(s).text((106, 66), t, font=font(size, BLACK), fill=fg, anchor="lm")
        im.paste(s, (512 * (i % 3), 384 + 128 * (i // 3)))
    # table cloth 1024 x 128, start list 256 x 384
    s = flat(1024, 128, (32, 58, 130))
    s.alpha_composite(emblem(92), (40, 18)); s.alpha_composite(emblem(92), (890, 18))
    ImageDraw.Draw(s).text((512, 66), "JUDGES", font=font(76, BLACK), fill=(255, 255, 255), anchor="mm")
    im.paste(s, (0, 640))
    s = flat(256, 384, (252, 252, 250)); ds = ImageDraw.Draw(s)
    ds.text((128, 44), "START LIST", font=font(36, BLACK), fill=(30, 34, 60), anchor="ms")
    for k in range(12):
        ds.line([20, 78 + 24 * k, 40, 78 + 24 * k], fill=(190, 30, 40), width=6)
        ds.line([52, 78 + 24 * k, 150 + 53 * np.sin(k * 2.1) + 30, 78 + 24 * k], fill=(70, 74, 96), width=5)
    im.paste(s, (1536, 384))
    # way out, 160 x 80; laptop picture 256 x 160
    s = flat(160, 80, (12, 130, 70))
    ImageDraw.Draw(s).text((80, 58), "EXIT", font=font(54, BOLD), fill=(255, 255, 255), anchor="ms")
    im.paste(s, (1792, 384))
    s = flat(256, 160, (236, 240, 246)); ds = ImageDraw.Draw(s)
    ds.rectangle([0, 0, 256, 26], fill=(32, 110, 70))
    for k in range(7):
        ds.line([0, 42 + 18 * k, 256, 42 + 18 * k], fill=(190, 196, 206), width=2)
        ds.line([10, 34 + 18 * k, 80 + 9 * k, 34 + 18 * k], fill=(60, 66, 90), width=5)
        ds.line([190, 34 + 18 * k, 240, 34 + 18 * k], fill=(60, 66, 90), width=5)
    im.paste(s, (1792, 464))
    save(im, "town.jpg", 88)


def national():
    im = flat(2048, 1024, (128, 128, 128))
    red, deep, white = (204, 22, 42), (120, 8, 26), (250, 250, 250)

    def sweep(w, h, seed, a, b, k=0.35):
        """Broad diagonal bands of two colours."""
        rng = np.random.default_rng(seed)
        u = np.linspace(0, w / h, w)[None].repeat(h, 0)
        v = (np.arange(h) / h)[:, None].repeat(w, 1)
        p = u * 0.55 + v * 0.5
        t = 0.5 + 0.5 * np.sin(p * 2.6 + seed)
        band = np.floor(t * 5) / 4
        c = np.array(a) / 255 * (1 - band[..., None] * k) + np.array(b) / 255 * band[..., None] * k
        return to_img(c * (0.97 + 0.05 * noise(rng, h, w, 4, 7))[..., None]).convert("RGBA")

    # stage wall 1024 x 384
    s = sweep(1024, 384, 2, red, deep, 0.75)
    d = ImageDraw.Draw(s, "RGBA")
    salto_strip(s, (300, 6, 1010, 200), (255, 255, 255, 60), 8)
    s.alpha_composite(emblem(150, white, (255, 190, 190)), (44, 40))
    text(s, (40, 270), "NATIONAL", font(112, BLACK)); text(s, (40, 352), "CHAMPIONSHIP 2026", font(82, BLACK))
    im.paste(s, (0, 0))
    # scoreboard 1024 x 576
    s = sweep(1024, 576, 5, (32, 34, 44), (70, 20, 34), 0.8); d = ImageDraw.Draw(s, "RGBA")
    d.rectangle([0, 0, 1024, 92], fill=red + (255,))
    text(s, (36, 66), "MEN'S TUMBLING", font(56, BLACK)); d.text((988, 64), "FINAL 1", font=font(42, BOLD), fill=white, anchor="rs")
    for x, t in ((96, "RANK"), (230, "NO."), (560, "DIFF."), (740, "EXEC."), (980, "TOTAL")):
        d.text((x, 134), t, font=font(27, SEMI), fill=(200, 200, 210), anchor="rs")
    for i, r in enumerate((("1", "14", "9.6", "12.4", "22.0"), ("2", "06", "8.8", "12.8", "21.6"), ("3", "21", "8.4", "12.1", "20.5"), ("4", "09", "7.9", "12.3", "20.2"), ("5", "17", "7.2", "11.9", "19.1"), ("6", "03", "6.6", "11.2", "17.8"))):
        y = 152 + 68 * i
        d.rectangle([28, y, 996, y + 60], fill=(210, 30, 50) if i == 0 else (62, 58, 72))
        for (x, _), t in zip(((96, 0), (230, 0), (560, 0), (740, 0), (980, 0)), r):
            d.text((x, y + 45), t, font=font(44, BLACK if x > 900 else SEMI), fill=white, anchor="rs")
    im.paste(s, (1024, 0))
    # boards: 4 of 1024 x 128
    e, it = font(56, BLACK), font(62, "InterDisplay-BlackItalic")
    for i, (bg, fg, items) in enumerate(((red, white, ((None, "NATIONAL CHAMPIONSHIP"),)), (white, red, ((0, "SALTO"), (4, "TWIST"))), (white, (30, 34, 60), ((3, "STICK"), (2, "WHIP"))), ((30, 34, 60), white, ((None, "TUMBLING 2026"),)))):
        s = sweep(1024, 128, i + 3, bg, deep if bg == red else (226, 228, 234) if bg == white else (60, 66, 104), 0.6)
        if len(items) == 1:
            s.alpha_composite(emblem(92, fg, fg), (36, 18)); s.alpha_composite(emblem(92, fg, fg), (896, 18))
            ImageDraw.Draw(s).text((512, 66), items[0][1], font=e, fill=fg, anchor="mm")
        else:
            for x, (k, t) in zip((110, 620), items):
                s.alpha_composite(mark(k, 80, fg), (x, 24)); ImageDraw.Draw(s).text((x + 100, 66), t, font=it, fill=fg, anchor="lm")
        im.paste(s, (0, 384 + 128 * i))
    # hanging banners: 5 of 192 x 448; the clubs that came
    for i, (a, b2) in enumerate(((red, white), (white, red), ((30, 34, 60), white), ((236, 170, 30), (30, 34, 60)), ((22, 110, 84), white))):
        s = sweep(192, 448, i, a, tuple(int(c * 0.72) for c in a), 0.7)
        s.alpha_composite(emblem(130, b2, b2), (31, 60))
        d = ImageDraw.Draw(s)
        d.text((96, 262), ("NORTH", "SOUTH", "EAST", "WEST", "COAST")[i], font=font(46, BLACK), fill=b2, anchor="ms")
        d.text((96, 404), "2026", font=font(52, BLACK), fill=b2, anchor="ms")
        im.paste(s, (1024 + 192 * i, 576))
    # laptop, way out
    im.paste(im.crop((1024, 0, 2048, 576)).resize((84, 47), Image.LANCZOS), (1984, 576))
    s = flat(64, 32, (12, 130, 70)); ImageDraw.Draw(s).text((32, 24), "EXIT", font=font(22, BOLD), fill=white, anchor="ms")
    im.paste(s, (1984, 640))
    # way through on the stage 1024 x 128: plain red sweep for risers
    im.paste(sweep(1024, 128, 9, red, deep, 0.9), (0, 896))
    save(im, "national.jpg", 88)


if __name__ == "__main__":
    all_ = {f.__name__: f for f in (floor_wood, brick, block, slats, gym, town, national)}
    for n in sys.argv[1:] or all_:
        all_[n]()
