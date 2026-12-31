"""art.py - Oxidez's own drawings, from code: a loose length of tape floating in the air, rust eating the paint, and the four
page signs. Flat page pixels in, an RGBA picture at k x out. Fixed seeds. MIT, (c) 2026 GreasyCratez."""
import math
import random

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter

WHITE = (244, 246, 242)
TAPE = (34, 24, 20)
SHINE = (112, 82, 62)
RUST = (170, 86, 40)
RUST_DARK = (104, 50, 30)


def _noise(w, h, cell, seed):
    rng, out, amp, tot = np.random.default_rng(seed), np.zeros((h, w)), 1.0, 0.0
    for o in range(4):
        c = max(2.0, cell / 2 ** o)
        g = rng.random((int(h / c) + 3, int(w / c) + 3)).astype("float32")
        im = Image.fromarray(g).resize((int(g.shape[1] * c), int(g.shape[0] * c)), Image.BICUBIC)
        out += amp * np.asarray(im)[:h, :w]
        tot += amp
        amp *= .5
    return out / tot


def _bez(p0, p1, p2, p3, n=60):
    out = []
    for i in range(n + 1):
        t = i / n
        u = 1 - t
        out.append(tuple(u * u * u * p0[j] + 3 * u * u * t * p1[j] + 3 * u * t * t * p2[j] + t * t * t * p3[j] for j in (0, 1)))
    return out


def ribbon(d, k, pts, wide, twist=3.0, phase=0.0):
    """A flat tape along the path: its width turns, so it shows its dull side and its shine in turn."""
    n = len(pts) - 1
    edge = []
    for i, (x, y) in enumerate(pts):
        a, b = pts[max(0, i - 1)], pts[min(n, i + 1)]
        dx, dy = b[0] - a[0], b[1] - a[1]
        ln = math.hypot(dx, dy) or 1
        s = math.cos(phase + twist * 2 * math.pi * i / n)
        w = wide * .5 * (.25 + .75 * abs(s))
        edge.append(((x - dy / ln * w, y + dx / ln * w), (x + dy / ln * w, y - dx / ln * w), s))
    for (a0, b0, s), (a1, b1, _) in zip(edge, edge[1:]):
        d.polygon([(p[0] * k, p[1] * k) for p in (a0, a1, b1, b0)], fill=(SHINE if s < 0 else TAPE) + (255,))
    for side in (0, 1):
        d.line([(e[side][0] * k, e[side][1] * k) for e in edge], fill=(14, 10, 9, 255), width=int(1.0 * k), joint="curve")


def floating_ribbon(k, w, h):
    """The picture between the lamps and the name: one loose length of tape in the air, both ends free. w x h flat px."""
    im = Image.new("RGBA", (w * k, h * k), (0, 0, 0, 0))
    pts = _bez((22, 22), (84, -14), (96, 66), (160, 50)) + _bez((160, 50), (214, 37), (226, 2), (w - 22, 30))[1:]
    ribbon(ImageDraw.Draw(im), k, pts, 13, 2.5, .4)
    return im


def rust(k, w, h, seed=7, bite=1.0):
    """Rust creeping in from the edges of a w x h face with round corners: patches, pits and freckles."""
    W, H = w * k, h * k
    yy, xx = np.mgrid[0:H, 0:W].astype("float32") / k
    edge = np.minimum(np.minimum(xx, w - xx), np.minimum(yy, h - yy))
    low = yy / h                                                   # worse towards the bottom
    n = _noise(W, H, 30 * k, seed)
    fine = _noise(W, H, 4 * k, seed + 1)
    reach = (2.0 + 30 * np.clip(n - .48, 0, 1) * (0.25 + 1.2 * low ** 2)) * bite
    a = np.clip((reach - edge + (fine - .5) * 7) / 1.6, 0, 1)
    spots = np.clip((_noise(W, H, 6 * k, seed + 2) - .74) * 12, 0, 1) * np.clip((40 - edge) / 40, 0, 1) * np.clip(n * 1.8 - .6, 0, 1)
    a = np.maximum(a, spots)
    t = np.clip((fine - .35) * 2.6, 0, 1)[..., None]
    col = np.array(RUST_DARK, "float32") * (1 - t) + np.array(RUST, "float32") * t
    pit = (_noise(W, H, 2.2 * k, seed + 3) > .68)[..., None]
    col = np.where(pit, col * .55, col)
    out = np.dstack([col, a * 245]).clip(0, 255).astype("uint8")
    return Image.fromarray(out, "RGBA")


SIGNS = ((70, 168, 92), (50, 136, 204), (204, 72, 160), (222, 88, 58))      # Tone, Motion, Damage, Touch


def sign(k, i, d_=26):
    """A coloured disc with our own white sign: a filter slope, a slow wave, a torn line, a finger on a pad."""
    im = Image.new("RGBA", (d_ * k, d_ * k), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.ellipse([0, 0, d_ * k - 1, d_ * k - 1], fill=SIGNS[i] + (255,))
    s = d_ / 26.0
    P = lambda pts, w=2.2: d.line([(x * s * k, y * s * k) for x, y in pts], fill=(255, 255, 255, 255), width=int(w * s * k), joint="curve")  # noqa: E731
    if i == 0:
        P(_bez((5, 9), (16, 9), (15, 9), (21, 20)))
    elif i == 1:
        P([(5 + t, 13 - 5.5 * math.sin(t / 16 * 2 * math.pi)) for t in range(17)])
    elif i == 2:
        P([(4, 13), (7, 13), (9, 7), (12, 19), (14, 9), (16, 15), (18, 11), (22, 13)], 1.8)
    else:
        d.ellipse([9 * s * k, 5 * s * k, 17 * s * k, 13 * s * k], fill=(255, 255, 255, 255))
        P([(6, 18), (20, 18)], 2.6)
        P([(13, 11), (13, 18)], 4)
    return im


def tape_base(k, w, h, seed=11):
    """A clean stretch of tape across the deck's window: oxide, a soft shine, two edges."""
    W, H = w * k, h * k
    n = _noise(W, H, 3 * k, seed)
    streak = np.asarray(Image.fromarray((_noise(W // 40 + 4, H, 2 * k, seed + 1) * 255).astype("uint8")).resize((W, H), Image.BILINEAR), "float32") / 255
    yy = np.mgrid[0:H, 0:W][0].astype("float32") / H
    shine = np.exp(-((yy - .3) / .13) ** 2)
    base = np.array((92, 54, 36), "float32")
    col = base * (.82 + .22 * streak + .12 * (n - .5))[..., None] + shine[..., None] * np.array((58, 40, 28), "float32")
    return Image.fromarray(np.dstack([col.clip(0, 255), np.full((H, W), 255)]).astype("uint8"), "RGBA")


def dropout_frame(k, w, h, v, under=(14, 18, 18), seed=23):
    """Bare patches where the oxide has come off: more of them, and wider, as v rises."""
    im = Image.new("RGBA", (w * k, h * k), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    r = random.Random(seed)
    for i in range(26):
        x, y, rx, ry, on = r.uniform(20, w - 20), r.uniform(h * .2, h * .8), r.uniform(7, 28), r.uniform(3, h * .24), (i + .5) / 26
        g = min(1.0, max(0.0, (v - on * .92) * 5))
        if g <= 0:
            continue
        pts = [((x + rx * g * math.cos(a) * r.uniform(.6, 1.2)) * k, (y + ry * g * math.sin(a) * r.uniform(.6, 1.2)) * k) for a in [j / 14 * 2 * math.pi for j in range(14)]]
        d.polygon(pts, fill=(196, 172, 128, int(235 * min(1, g * 2))))
        d.line(pts + pts[:1], fill=under + (int(255 * min(1, g * 2)),), width=int(1.4 * k))
    return im


def crinkle_frame(k, w, h, v, under=(9, 9, 9), seed=41):
    """Creases across the tape and a ragged, eaten edge: deeper as v rises."""
    im = Image.new("RGBA", (w * k, h * k), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    r = random.Random(seed)
    for i in range(30):
        x, lean, on = r.uniform(10, w - 10), r.uniform(-12, 12), (i + .5) / 30
        g = min(1.0, max(0.0, (v - on * .9) * 4))
        if g <= 0:
            continue
        d.line([(x * k, 0), ((x + lean) * k, h * k)], fill=(232, 196, 160, int(190 * g)), width=int(1.6 * k))
        d.line([((x + 3) * k, 0), ((x + lean + 3) * k, h * k)], fill=(20, 12, 8, int(220 * g)), width=int(2.4 * k))
    for top in (True, False):
        y = 0
        pts = [(0, y)]
        x = 0.0
        while x < w:
            x += r.uniform(5, 14)
            depth = r.random() ** 2 * h * .34 * v + (r.random() < .3) * 3 * v
            pts.append((min(x, w) * k, (depth if top else h - depth) * k))
        if not top:
            pts[0] = (0, h * k)
        pts.append((w * k, 0 if top else h * k))
        if v > 0:
            d.polygon(pts, fill=under + (255,))
    return im
