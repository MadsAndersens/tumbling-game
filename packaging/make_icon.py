"""Draws the game's icon (a tumbler arched over the red track) and writes
icon.png, icon.ico, icon.icns and the side picture of the Windows setup
(windows/setup.bmp) next to this file. Needs Pillow."""
from pathlib import Path
from PIL import Image, ImageDraw

N, S = 1024, 4          # size, drawn S times as large
here = Path(__file__).parent


def curve(p, n=60):
    """Catmull-Rom through the points (x, y, width)."""
    q = [p[0], *p, p[-1]]
    out = []
    for a, b, c, d in zip(q, q[1:], q[2:], q[3:]):
        for i in range(n + 1):
            t = i / n
            out.append(tuple(0.5 * (2 * b[k] + (c[k] - a[k]) * t + (2 * a[k] - 5 * b[k] + 4 * c[k] - d[k]) * t * t
                                    + (3 * b[k] - a[k] - 3 * c[k] + d[k]) * t ** 3) for k in range(3)))
    return out


def main():
    top, low = (30, 44, 94), (12, 17, 42)
    sky = Image.new("RGB", (1, N))
    for y in range(N):
        sky.putpixel((0, y), tuple(round(a + (b - a) * y / N) for a, b in zip(top, low)))
    im = sky.resize((N * S, N * S))
    d = ImageDraw.Draw(im)

    def poly(pts, fill): d.polygon([(x * S, y * S) for x, y in pts], fill=fill)
    def limb(pts, fill):
        for x, y, w in curve(pts):
            d.ellipse([(x - w / 2) * S, (y - w / 2) * S, (x + w / 2) * S, (y + w / 2) * S], fill=fill)

    poly([(0, 800), (1024, 740), (1024, 1024), (0, 1024)], (214, 62, 34))    # the track
    poly([(0, 800), (1024, 740), (1024, 766), (0, 830)], (255, 255, 255))
    skin, kit = (255, 255, 255), (236, 72, 40)
    limb([(352, 408, 74), (262, 530, 60), (238, 668, 46)], skin)             # arms, over the head
    limb([(352, 400, 112), (440, 306, 122), (560, 262, 118)], kit)           # trunk
    limb([(560, 262, 118), (700, 318, 92), (800, 442, 66), (872, 580, 40)], skin)   # legs
    d.ellipse([(322) * S, (486) * S, (442) * S, (606) * S], fill=skin)       # head

    im = im.resize((N, N), Image.LANCZOS)
    # the setup's side picture: 164 x 314, the same scene with more sky
    w, h = 164 * S, 314 * S
    side = Image.new("RGB", (w, h))
    side.paste(im.crop((150, 130, 974, N)).resize((w, w * (N - 130) // 824), Image.LANCZOS), (0, h - w * (N - 130) // 824))
    seam = h - w * (N - 130) // 824
    above = Image.new("RGB", (1, seam))
    first = im.getpixel((200, 130))
    for y in range(seam):
        above.putpixel((0, y), tuple(round(a + (b - a) * y / seam) for a, b in zip((44, 62, 124), first)))
    side.paste(above.resize((w, seam)), (0, 0))
    side.resize((164, 314), Image.LANCZOS).save(here / "windows" / "setup.bmp")
    # rounded, with the margin macOS icons have
    body, r = 824, 185
    mask = Image.new("L", (body * S, body * S))
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, body * S - 1, body * S - 1], r * S, fill=255)
    icon = Image.new("RGBA", (N, N))
    icon.paste(im.resize((body, body), Image.LANCZOS), ((N - body) // 2,) * 2, mask.resize((body, body), Image.LANCZOS))
    icon.save(here / "icon.png")
    icon.save(here / "icon.icns")
    tight = icon.crop(((N - body) // 2,) * 2 + ((N + body) // 2,) * 2)
    tight.save(here / "icon.ico", sizes=[(k, k) for k in (16, 24, 32, 48, 64, 128, 256)])


if __name__ == "__main__":
    main()
