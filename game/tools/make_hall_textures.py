#!/usr/bin/env python3
"""Paints the hall's textures (stage wall, curtain, boards, screens, vinyl,
trampoline bed) into game/assets/hall/. Everything is generated here; every
name and mark is made up. Needs numpy and Pillow, and the Inter font (SIL Open
Font License 1.1, https://rsms.me/inter; Debian/Ubuntu package fonts-inter).

    python3 game/tools/make_hall_textures.py [name ...]
"""
import os
import sys
import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "hall")
FONTS = "/usr/share/fonts/opentype/inter/"


def font(size, name="InterDisplay-ExtraBold"):
    return ImageFont.truetype(FONTS + name + ".otf", int(size))


def srgb(*c):
    return np.array(c, float) / 255.0


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def noise(rng, h, w, cy, cx):
    """Smooth random field h x w with cy x cx cells, 0..1, wrapping in x."""
    g = rng.random((cy + 1, cx))
    y = np.linspace(0, cy, h, endpoint=False)
    x = np.linspace(0, cx, w, endpoint=False)
    yi, xi = y.astype(int), x.astype(int)
    fy, fx = y - yi, x - xi
    fy, fx = (fy * fy * (3 - 2 * fy))[:, None], (fx * fx * (3 - 2 * fx))[None, :]
    x1 = (xi + 1) % cx
    a, b = g[yi][:, xi], g[yi][:, x1]
    c, d = g[yi + 1][:, xi], g[yi + 1][:, x1]
    return (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy


def sample(f, v, u):
    """Bilinear sample of field f at v, u in 0..1 (v clamped, u wrapped)."""
    h, w = f.shape
    y = np.clip(v, 0, 1) * (h - 1.001)
    x = (u % 1.0) * w
    y0, x0 = y.astype(int), x.astype(int) % w
    fy, fx = y - y0, x - np.floor(x)
    x1 = (x0 + 1) % w
    y1 = np.minimum(y0 + 1, h - 1)
    return (f[y0, x0] * (1 - fx) + f[y0, x1] * fx) * (1 - fy) + (f[y1, x0] * (1 - fx) + f[y1, x1] * fx) * fy


def ramp(x, stops):
    """Colour ramp: stops = [(pos, (r, g, b) 0..255), ...]."""
    p = [s[0] for s in stops]
    return np.stack([np.interp(x, p, [s[1][k] / 255.0 for s in stops]) for k in range(3)], -1)


def to_img(a):
    return Image.fromarray((np.clip(a, 0, 1) * 255 + 0.5).astype(np.uint8), "RGB")


def save(im, name, q=88):
    os.makedirs(OUT, exist_ok=True)
    p = os.path.join(OUT, name)
    if name.endswith(".jpg"):
        im.convert("RGB").save(p, quality=q, subsampling=0, optimize=True)
    else:
        im.save(p, optimize=True)
    print(name, im.size, os.path.getsize(p) // 1024, "KB")


def streaks(rng, h, w):
    """Long thin light trails: many scales of noise pulled out along x."""
    f = np.zeros((h, w))
    for cy, cx, a in ((14, 2, 0.8), (40, 3, 0.9), (110, 4, 1.0), (260, 5, 0.9)):
        n = noise(rng, h, w, min(cy, h // 2), cx)
        f += a * n
    f = (f - f.min()) / (f.max() - f.min())
    return f


def text(im, xy, s, f, fill=(255, 255, 255, 255), anchor="ls", spacing=0):
    d = ImageDraw.Draw(im, "RGBA")
    if not spacing:
        d.text(xy, s, font=f, fill=fill, anchor=anchor)
        return d.textlength(s, font=f)
    x = xy[0]
    for ch in s:
        d.text((x, xy[1]), ch, font=f, fill=fill, anchor=anchor)
        x += d.textlength(ch, font=f) + spacing
    return x - xy[0]


def emblem(size, a=(255, 255, 255), b=(255, 90, 80)):
    """The made-up event mark: three turning arcs round a dot (a salto)."""
    S = 4 * size
    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    for k in range(3):
        r = S * (0.47 - 0.125 * k)
        c = b if k == 1 else a
        st = -80 + 125 * k
        d.arc([S / 2 - r, S / 2 - r, S / 2 + r, S / 2 + r], st, st + 235, fill=c + (255,), width=int(S * 0.075))
    r = S * 0.07
    d.ellipse([S / 2 - r, S / 2 - r, S / 2 + r, S / 2 + r], fill=a + (255,))
    return im.resize((size, size), Image.LANCZOS)


def mark(kind, h, col=(255, 255, 255)):
    """Abstract marks for the boards; kind picks the shape."""
    S = 4 * h
    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    c = col + (255,)
    if kind == 0:
        for k in range(3):
            d.polygon([(S * (.08 + .28 * k), S * .85), (S * (.26 + .28 * k), S * .15), (S * (.40 + .28 * k), S * .15), (S * (.22 + .28 * k), S * .85)], fill=c)
    elif kind == 1:
        d.pieslice([S * .1, S * .1, S * .9, S * .9], 30, 210, fill=c)
        d.pieslice([S * .1 + S * .10, S * .1 - S * .06, S * .9 + S * .10, S * .9 - S * .06], 210, 390, fill=c)
    elif kind == 2:
        d.polygon([(S * .5, S * .08), (S * .92, S * .5), (S * .5, S * .92), (S * .08, S * .5)], fill=c)
        d.polygon([(S * .5, S * .32), (S * .68, S * .5), (S * .5, S * .68), (S * .32, S * .5)], fill=(0, 0, 0, 0))
    elif kind == 3:
        for k in range(4):
            y = S * (.16 + .19 * k)
            d.rounded_rectangle([S * (.08 + .09 * k), y, S * .92, y + S * .10], S * .05, fill=c)
    elif kind == 4:
        d.ellipse([S * .08, S * .22, S * .62, S * .76], outline=c, width=int(S * .10))
        d.ellipse([S * .38, S * .22, S * .92, S * .76], outline=c, width=int(S * .10))
    else:
        return emblem(h, col, col)
    return im.resize((h, h), Image.LANCZOS)


# ------------------------------------------------------------------ stage wall
W_Y0, W_Y1, W_H = -14.0, 14.0, 5.6      # hall y across, metres high


def wall_top(y):
    """Top outline above the floor; the same formula is in hall.cpp (stageTop)."""
    g = lambda c, s: np.exp(-((y - c) / s) ** 2)
    return 2.0 + 3.05 * g(-7.2, 5.2) + 1.95 * g(9.6, 5.0)


def stage_wall():
    w, h = 3072, 614
    rng = np.random.default_rng(26)
    y = np.linspace(W_Y0, W_Y1, w)[None, :].repeat(h, 0)
    z = (W_H * (1 - (np.arange(h) + 0.5) / h))[:, None].repeat(w, 1)
    top = wall_top(y)
    s = z / top                                           # 0 foot .. 1 outline
    u = (y - W_Y0) / (W_Y1 - W_Y0)
    f = streaks(rng, 1400, 2048)
    big = noise(rng, h, w, 3, 5)
    # trails follow the outline, squeezed together where the wall is low
    v1 = 0.5 + 0.42 * (s - 0.5) + 0.10 * np.sin(5.0 * u + 0.8)
    v2 = 0.5 + 0.36 * (s - 0.3) - 0.16 * np.sin(4.2 * u + 2.0)
    a = sample(f, v1, u * 0.6)
    b = sample(f, v2, u * 0.5 + 0.37)
    left = smooth(0.62, 0.40, u)
    # left hump: violet rim, red body, white-pink trails, navy belly, magenta foot
    q = s + 0.10 * (big - 0.5) - 0.10 * np.sin(6.0 * u + 0.3)
    L = ramp(q, [(0, (190, 40, 235)), (.14, (120, 28, 205)), (.30, (46, 22, 130)), (.46, (70, 24, 120)), (.58, (208, 40, 86)),
                 (.70, (240, 62, 62)), (.82, (226, 44, 58)), (.90, (120, 40, 150)), (1.0, (62, 52, 190))])
    R = ramp(q, [(0, (24, 14, 52)), (.25, (52, 14, 48)), (.45, (140, 20, 44)), (.60, (64, 14, 48)), (.75, (150, 24, 46)),
                 (.88, (196, 36, 52)), (1.0, (120, 30, 70))])
    c = L * left[..., None] + R * (1 - left[..., None])
    c *= (0.72 + 0.62 * a)[..., None]
    # white-hot trails in a band across the left hump running down into the dip
    band = np.exp(-((q - (0.60 - 0.12 * np.sin(5 * u))) / 0.17) ** 2) * (0.35 + 0.65 * smooth(0.75, 0.35, u))
    hot = np.clip((b - 0.52) * 3.4, 0, 1) ** 1.5 * band
    c = c * (1 - hot[..., None]) + np.array([1.0, 0.86, 0.90]) * hot[..., None]
    band2 = np.exp(-((q - 0.36) / 0.13) ** 2) * smooth(0.25, 0.42, u) * smooth(0.72, 0.52, u)
    hot2 = np.clip((a - 0.48) * 3.0, 0, 1) ** 1.4 * band2
    c = c * (1 - hot2[..., None]) + np.array([0.62, 0.66, 1.0]) * hot2[..., None]
    band3 = np.exp(-((q - 0.72) / 0.10) ** 2) * smooth(0.60, 0.78, u)
    hot3 = np.clip((b - 0.50) * 3.0, 0, 1) ** 1.6 * band3 * 0.8
    c = c * (1 - hot3[..., None]) + np.array([1.0, 0.40, 0.36]) * hot3[..., None]
    foot = np.exp(-(z / 0.55) ** 2) * (0.25 + 0.75 * left)
    c = c * (1 - 0.6 * foot[..., None]) + np.array([0.72, 0.20, 1.0]) * 0.6 * foot[..., None]
    # thin rim light under the outline
    rim = np.exp(-((top - z) / 0.045) ** 2) * (z <= top)
    c = np.clip(c + rim[..., None] * np.array([0.35, 0.22, 0.40]), 0, 1)
    c[z > top] = c[z > top] * 0.6
    im = to_img(c).convert("RGBA")
    px = w / (W_Y1 - W_Y0)
    X = lambda yy: (yy - W_Y0) * px
    Z = lambda zz: h - zz * px
    # big see-through year
    lay = Image.new("L", (w, h), 0)
    d = ImageDraw.Draw(lay)
    f1 = font(2.55 * px * 1.32, "InterDisplay-Black")
    d.text((X(-10.3), Z(0.72)), "2026", font=f1, fill=255, anchor="ls")
    yr = np.asarray(lay).astype(float) / 255
    col = ramp(np.clip((u - 0.13) / 0.25, 0, 1), [(0, (255, 214, 224)), (.45, (250, 190, 226)), (.66, (246, 120, 190)), (1, (150, 178, 255))])
    base = np.asarray(im.convert("RGB")).astype(float) / 255
    al = (yr * 0.70)[..., None]
    im = to_img(base * (1 - al) + col * al).convert("RGBA")
    e = emblem(int(1.0 * px))
    im.alpha_composite(e, (int(X(-10.05)), int(Z(3.02))))
    text(im, (X(-8.8), Z(2.55)), "POWER TUMBLING", font(0.62 * px))
    text(im, (X(-8.8), Z(1.98)), "CHAMPIONSHIPS", font(0.62 * px))
    # small lock-up by the start of the track
    e = emblem(int(0.55 * px))
    im.alpha_composite(e, (int(X(0.5)), int(Z(1.35))))
    text(im, (X(1.2), Z(1.12)), "POWER TUMBLING", font(0.20 * px))
    text(im, (X(1.2), Z(0.90)), "CHAMPIONSHIPS 2026", font(0.20 * px))
    # right: rows of small marks, a press wall
    words = ["TUMBLE", "SALTO", "TWIST", "ROUND-OFF", "WHIP", "STICK", "FLIC", "LANDING", "RUN-UP", "LAYOUT", "TUCK"]
    k = 0
    for r in range(6):
        zz = 2.55 - 0.36 * r
        yy = 4.9 + 0.35 * (r % 2)
        while yy < 13.0:
            hh = int(0.17 * px)
            if zz + 0.25 < wall_top(np.array(yy)):
                im.alpha_composite(mark(k % 6, hh, (236, 232, 240)), (int(X(yy)), int(Z(zz) - hh * 0.9)))
                f2 = font(0.155 * px, ["InterDisplay-Black", "InterDisplay-Bold", "InterDisplay-ExtraBoldItalic"][k % 3])
                n = text(im, (X(yy) + hh * 1.2, Z(zz)), words[k % len(words)], f2, (236, 232, 240, 255))
                yy += (n + hh * 1.2) / px + 0.32
            else:
                yy += 0.8
            k += 1
        k += 3
    save(im, "stage_wall.jpg", 90)


# --------------------------------------------------------------- stage curtain
def curtain():
    w, h = 2048, 832                                      # 32 x 13 m
    rng = np.random.default_rng(5)
    x = np.linspace(0, 32, w, endpoint=False)
    jit = noise(rng, h, w, 3, 40) * 1.0 + noise(rng, h, w, 2, 11) * 1.8
    ph = x[None, :] * 2 * np.pi / 0.42 + jit * 3.0
    pleat = 0.5 + 0.5 * np.sin(ph)
    fine = noise(rng, h, w, 6, 420)
    v = 0.050 + 0.075 * pleat ** 2 + 0.040 * fine + 0.03 * noise(rng, h, w, 2, 26)
    seam = np.zeros(w)
    for s in np.arange(3.2, 32, 3.6):
        seam += np.exp(-((x - s) / 0.05) ** 2)
    v *= 1 - 0.55 * seam[None, :]
    c = v[..., None] * np.array([1.0, 0.98, 1.16])
    # faint projected swirls: clusters of small crescents
    lay = Image.new("L", (w, h), 0)
    d = ImageDraw.Draw(lay)
    px = w / 32.0
    for cx, cz, rad, n, br in ((2.0, 9.6, 2.0, 60, .8), (9.6, 10.6, 2.6, 62, .45), (16.0, 9.0, 2.4, 40, .35),
                               (22.4, 8.9, 2.7, 100, 1.), (29.6, 10.4, 2.0, 45, .5)):
        for _ in range(n):
            t, r = rng.random() * 2 * np.pi, rad * np.sqrt(rng.random())
            px0, pz0 = cx + r * np.cos(t), cz + r * np.sin(t)
            q = 0.20 + 0.26 * rng.random()
            a0 = np.degrees(t) + rng.integers(-70, 70)
            fall = 1 - 0.55 * (r / rad)
            X, Y = px0 * px, (13 - pz0) * px
            for o, wd in ((0, 5), (1, 3)):
                d.arc([X - q * px, Y - q * px, X + q * px, Y + q * px], a0 - 65 + 12 * o, a0 + 65 - 12 * o,
                      fill=int(255 * br * fall * (0.55 + 0.45 * o)), width=wd + 2)
    lay = lay.filter(ImageFilter.GaussianBlur(1.6))
    s = np.asarray(lay).astype(float) / 255
    c += (s * (0.14 + 0.32 * pleat))[..., None] * np.array([0.92, 0.95, 1.0])
    # stage light spilling up the foot of the cloth: red and violet
    z = 13 * (1 - np.arange(h) / h)[:, None]
    glow = np.exp(-((z - 2) / 2.4) ** 2)
    u = (x / 32)[None, :]
    c += (glow * (0.10 + 0.25 * pleat))[..., None] * (np.array([.26, .05, .12]) * smooth(.8, .2, u)[..., None] + np.array([.16, .03, .07]) * smooth(.2, .8, u)[..., None])
    save(to_img(c), "curtain.jpg", 86)


# -------------------------------------------------- boards (4 rows of 16 x 1 m)
def boards():
    w, rh = 2048, 128
    rng = np.random.default_rng(9)
    im = Image.new("RGBA", (w, rh * 4))
    u = np.linspace(0, 1, w, endpoint=False)[None, :].repeat(rh, 0)
    v = (np.arange(rh) / rh)[:, None].repeat(w, 1)
    wave = np.sin(2 * np.pi * u)
    pal = [
        [(0, (8, 28, 92)), (.4, (10, 62, 150)), (.75, (8, 116, 176)), (1, (18, 168, 186))],     # row 0: LED boards, navy to teal
        [(0, (44, 14, 92)), (.35, (112, 22, 128)), (.7, (196, 32, 84)), (1, (228, 66, 60))],    # row 1: the stage's colours
        [(0, (12, 22, 62)), (.5, (22, 36, 96)), (1, (60, 34, 128))],                           # row 2: parapet, dark
        [(0, (8, 12, 34)), (1, (14, 24, 62))],                                                 # row 3: drapes, darkest
    ]
    for r in range(4):
        f = streaks(rng, 500, 1024)
        t = 0.5 + 0.36 * wave + 0.30 * (v - 0.5) + 0.10 * np.sin(4 * np.pi * u + 2.2 * v)
        c = ramp(np.clip(t, 0, 1), pal[r])
        st = sample(f, 0.5 + 0.30 * (v - 0.5) + 0.10 * wave, u)
        c *= (0.80 + 0.42 * st)[..., None]
        k = [0.30, 0.45, 0.35, 0.12][r]
        hot = np.clip((st - 0.62) * 4, 0, 1) * np.exp(-((v - 0.55 - 0.32 * np.sin(2 * np.pi * u + 1.0)) / 0.20) ** 2) * k
        c = c * (1 - hot[..., None]) + hot[..., None] * np.array([[.55, .95, 1.], [1., .8, .8], [.8, .62, 1.], [.5, .6, 1.]][r])
        im.paste(to_img(c).convert("RGBA"), (0, r * rh))

    def put(r, x, kind, s, f, hh=58, gap=16, col=(255, 255, 255)):
        cy = r * rh + rh // 2
        x0 = int(x)
        if kind is not None:
            im.alpha_composite(mark(kind, hh, col), (x0, cy - hh // 2))
            x0 += hh + gap
        d = ImageDraw.Draw(im)
        d.text((x0, cy), s, font=f, fill=col + (255,), anchor="lm")

    e = font(50, "InterDisplay-ExtraBold")
    it = font(50, "InterDisplay-BlackItalic")
    put(0, 70, 5, "POWER TUMBLING", e, 74)
    put(0, 720, 0, "SALTO", it)
    put(0, 1130, None, "CHAMPIONSHIPS 2026", e)
    put(0, 1770, 2, "WHIP", it)
    put(1, 60, 5, "CHAMPIONSHIPS 2026", e, 74)
    put(1, 830, 4, "TWIST", it)
    put(1, 1240, None, "POWER TUMBLING", e)
    put(1, 1770, 3, "STICK", it)
    b = font(50, "InterDisplay-Bold")
    put(2, 160, 5, "POWER TUMBLING CHAMPIONSHIPS 2026", b, 66, 20, (196, 204, 238))
    im.alpha_composite(mark(0, 50, (150, 156, 214)), (1500, 2 * rh + 39))
    im.alpha_composite(mark(4, 50, (150, 156, 214)), (1760, 2 * rh + 39))
    for i, k in enumerate((5, 0, 5, 4, 5, 2, 5, 1)):
        im.alpha_composite(mark(k, 60, (150, 165, 215)), (90 + 256 * i, 3 * rh + 34))
    save(im, "boards.jpg", 90)


# ------------------------------------------------------------- screens (atlas)
def event_graphic(w, h, seed, title=True):
    rng = np.random.default_rng(seed)
    f = streaks(rng, 900, 1024)
    u = np.linspace(0, 1, w)[None, :].repeat(h, 0)
    v = (np.arange(h) / h)[:, None].repeat(w, 1)
    p = v + 0.20 * np.sin(4.0 * u + 0.6 + seed) - 0.18 * u
    st = sample(f, 0.5 + 0.5 * (p - 0.5), u * 0.6)
    c = ramp(p, [(0, (30, 26, 120)), (.25, (70, 30, 160)), (.42, (226, 52, 74)), (.56, (240, 80, 70)), (.70, (96, 26, 140)), (1, (24, 14, 76))])
    c *= (0.6 + 0.8 * st)[..., None]
    hot = np.clip((st - 0.55) * 3.2, 0, 1) ** 1.4 * np.exp(-((p - 0.5) / 0.16) ** 2)
    c = c * (1 - hot[..., None]) + hot[..., None] * np.array([1, .86, .9])
    im = to_img(c).convert("RGBA")
    if title:
        e = emblem(int(h * 0.34))
        im.alpha_composite(e, (int(w * 0.06), int(h * 0.31)))
        text(im, (w * 0.28, h * 0.47), "POWER", font(h * 0.18, "InterDisplay-Black"))
        text(im, (w * 0.28, h * 0.63), "TUMBLING", font(h * 0.18, "InterDisplay-Black"))
        text(im, (w * 0.283, h * 0.74), "CHAMPIONSHIPS 2026", font(h * 0.072, "InterDisplay-Bold"))
    return im


def scoreboard(w, h):
    im = event_graphic(w, h, 4, False)
    im = Image.alpha_composite(im, Image.new("RGBA", (w, h), (8, 8, 30, 205)))
    d = ImageDraw.Draw(im, "RGBA")
    d.rectangle([0, 0, w, h * 0.15], fill=(214, 40, 70, 255))
    im.alpha_composite(emblem(int(h * 0.11), (255, 255, 255), (255, 200, 190)), (int(w * .025), int(h * .02)))
    text(im, (w * 0.10, h * 0.105), "TUMBLING  FINAL", font(h * 0.082))
    d = ImageDraw.Draw(im, "RGBA")
    d.text((w * 0.975, h * 0.105), "PASS 2 / 2", font=font(h * 0.062, "InterDisplay-Bold"), fill=(255, 255, 255, 255), anchor="rs")
    heads = [(0.10, "RANK"), (0.24, "NO."), (0.52, "DIFF."), (0.70, "EXEC."), (0.93, "TOTAL")]
    fh = font(h * 0.042, "InterDisplay-SemiBold")
    for x, s in heads:
        d.text((w * x, h * 0.225), s, font=fh, fill=(150, 160, 220, 255), anchor="rs")
    rows = [("1", "17", "12.8", "17.600", "30.400"), ("2", "08", "11.9", "17.900", "29.800"), ("3", "23", "12.2", "17.300", "29.500"),
            ("4", "11", "11.1", "17.800", "28.900"), ("5", "31", "11.5", "16.900", "28.400"), ("6", "05", "10.4", "17.200", "27.600")]
    fr, fb = font(h * 0.068, "InterDisplay-SemiBold"), font(h * 0.074, "InterDisplay-ExtraBold")
    for i, r in enumerate(rows):
        y = h * (0.262 + 0.118 * i)
        d.rectangle([w * 0.03, y, w * 0.97, y + h * 0.105], fill=(40, 60, 170, 210) if i == 0 else (34, 34, 84, 190))
        for (x, _), s in zip(heads, r):
            d.text((w * x, y + h * 0.078), s, font=fb if x > 0.9 else fr, fill=(255, 255, 255, 255), anchor="rs")
    return im


def screens():
    im = Image.new("RGBA", (2048, 1024), (0, 0, 0, 255))
    im.paste(scoreboard(1024, 576), (0, 0))
    im.paste(event_graphic(1024, 576, 1), (1024, 0))
    # flags: six plain made-up designs, 160 x 448 each
    cols = [((214, 40, 62), (120, 20, 92)), ((38, 60, 190), (28, 24, 104)), ((112, 40, 180), (214, 40, 110)),
            ((16, 130, 180), (24, 50, 140)), ((232, 90, 60), (190, 28, 72)), ((222, 226, 240), (150, 160, 205))]
    for i, (a, b) in enumerate(cols):
        fw, fh = 160, 448
        v = (np.arange(fh) / fh)[:, None].repeat(fw, 1)
        u = (np.arange(fw) / fw)[None, :].repeat(fh, 0)
        c = ramp(np.clip(v, 0, 1), [(0, a), (1, b)])
        for k in range(3):
            s = np.exp(-((v - 0.40 - 0.12 * k - 0.14 * np.sin(2.6 * u + k)) / (0.022 + 0.02 * k)) ** 2)
            c = c * (1 - 0.55 * s[..., None]) + 0.55 * s[..., None] * np.array(srgb(*(a if i == 5 else (255, 225, 230))))
        f = to_img(c * (0.93 + 0.07 * np.sin(u * 2 * np.pi * 2.5))[..., None]).convert("RGBA")
        ink = (40, 40, 110) if i == 5 else (255, 255, 255)
        f.alpha_composite(emblem(96, ink, ink), (32, 40))
        ImageDraw.Draw(f).text((80, 418), "2026", font=font(48, "InterDisplay-Black"), fill=ink + (255,), anchor="ms")
        im.paste(f, (i * 160, 576))
    # small start display: GO / number, teal as in the photo
    g = Image.new("RGBA", (512, 320))
    v = (np.arange(320) / 320)[:, None].repeat(512, 1)
    g.paste(to_img(ramp(v, [(0, (24, 96, 190)), (1, (30, 176, 140))])).convert("RGBA"), (0, 0))
    d = ImageDraw.Draw(g)
    d.rectangle([24, 20, 210, 100], fill=(60, 196, 110, 255))
    d.text((117, 84), "GO", font=font(72), fill=(255, 255, 255, 255), anchor="ms")
    d.text((30, 190), "No. 17", font=font(78), fill=(255, 255, 255, 255), anchor="ls")
    d.text((30, 280), "TUMBLING FINAL", font=font(50, "InterDisplay-Bold"), fill=(255, 255, 255, 255), anchor="ls")
    im.paste(g, (960, 576))
    # wide light-trail strip (stage front, risers) 1024 x 128 at (960, 896)
    im.paste(event_graphic(1088, 128, 7, False), (960, 896))
    # small camera / laptop display, 576 x 320 at (1472, 576)
    im.paste(event_graphic(576, 320, 3), (1472, 576))
    save(im, "screens.jpg", 88)


# ------------------------------------------------------------ vinyl, bed (tint)
def vinyl():
    n = 512                                              # 2 x 2 m, tiles
    rng = np.random.default_rng(3)
    v = 0.93 + 0.05 * (noise(rng, n, n, 5, 5) - 0.5) + 0.05 * (noise(rng, n, n, 24, 9) - 0.5) + 0.04 * (noise(rng, n, n, 160, 160) - 0.5)
    lay = Image.new("L", (n, n), 128)
    d = ImageDraw.Draw(lay)
    for _ in range(46):                                  # soft creases
        x, y, a = rng.random() * n, rng.random() * n, rng.normal(0.3, 0.5)
        l = 12 + 40 * rng.random()
        for ox in (-n, 0, n):
            for oy in (-n, 0, n):
                d.line([x + ox, y + oy, x + ox + l * np.cos(a), y + oy + l * np.sin(a)], fill=172, width=2)
                d.line([x + ox, y + oy + 3, x + ox + l * np.cos(a), y + oy + 3 + l * np.sin(a)], fill=92, width=2)
    v += (np.asarray(lay.filter(ImageFilter.GaussianBlur(2.0))).astype(float) / 255 - 0.5) * 0.22
    v = np.clip(v, 0, 1)
    v[-1] = v[0]
    save(to_img(v[..., None].repeat(3, -1)), "vinyl.jpg", 85)


def bed():
    w, h = 1024, 512                                     # 4.28 x 2.14 m
    y, x = np.mgrid[0:h, 0:w]
    web = 0.5 + 0.5 * np.minimum(np.abs(np.sin(x * np.pi / 6)), np.abs(np.sin(y * np.pi / 6)))
    c = (0.075 + 0.075 * web)[..., None] * np.array([1.0, 1.0, 1.05])
    im = to_img(c)
    d = ImageDraw.Draw(im)
    px = w / 4.28
    cx, cy = w / 2, h / 2
    white, red = (222, 220, 216), (200, 34, 34)
    lw = int(0.05 * px)
    d.rectangle([6, 6, w - 7, h - 7], outline=(150, 150, 154), width=10)
    d.rectangle([cx - 1.075 * px, cy - 0.54 * px, cx + 1.075 * px, cy + 0.54 * px], outline=red, width=lw)
    d.rectangle([cx - 0.54 * px, cy - 0.54 * px, cx + 0.54 * px, cy + 0.54 * px], outline=red, width=lw)
    d.line([cx - 1.9 * px, cy, cx - 1.1 * px, cy], fill=white, width=lw)
    d.line([cx + 1.1 * px, cy, cx + 1.9 * px, cy], fill=white, width=lw)
    d.line([cx - 0.35 * px, cy, cx + 0.35 * px, cy], fill=red, width=2 * lw)
    d.line([cx, cy - 0.35 * px, cx, cy + 0.35 * px], fill=red, width=2 * lw)
    save(im, "bed.jpg", 86)


if __name__ == "__main__":
    all_ = {f.__name__: f for f in (stage_wall, curtain, boards, screens, vinyl, bed)}
    for n in sys.argv[1:] or all_:
        all_[n]()
