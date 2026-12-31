"""Oxidez's pages as stomp3d scenes, in flat page positions: PEDAL (a matte aquamarine pedal and its deep teal deck), MORE and
LOOPER (decks of the same family), all on the butcher-block desk. make_skin.py --scene exports them, tools/stomp3d/bake.py
bakes tools/chassis*/. The pedal follows the places of the pedal it is a study of; name, words and drawings are our own.
MIT, (c) 2026 GreasyCratez.
"""
import math
import os
import sys

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "stomp3d"))
import stomp3d  # noqa: E402
import art      # noqa: E402
import gc_mark  # noqa: E402
import skin     # noqa: E402

SEMI = os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf")
BOLD = os.path.join(HERE, "fonts", "TitilliumWeb-Bold.ttf")
BRUSH = os.path.join(HERE, "fonts", "SedgwickAve-Regular.ttf")

# ---- paint -------------------------------------------------------------------------------------------------------
AQUA = (44, 108, 101)               # the pedal's enamel
WHITE = (244, 246, 242)
DEEP = (20, 46, 47)                 # the decks
PALE = (158, 214, 202)              # headings on the decks
ORANGE = (232, 146, 86)             # rust, as a heading colour
RULE = (58, 96, 94)
GLASS = (9, 9, 9)
PILL, PILL_INK = (222, 240, 232), (12, 30, 30)

# ---- the pedal ----------------------------------------------------------------------------------------------------
PEDAL = (22, 16, 340, 596)
KNOB_AT = {"TL": (104, 114), "BL": (104, 250), "TR": (280, 114), "BR": (280, 250)}
FACE_KNOB, ARC_R = 86, 58
LEGENDS = {"TL": "LPF · WOW · DRP · VRB", "BL": "HPF · WRT · DRT · DCY", "TR": "MIX · FLT · CRK · T1", "BR": "CMP · FRT · NSE · T2"}
SIGN_X, SIGN_Y, LAMP_Y = (70, 120, 170, 220), 327, 354
PAGE_BTN = (292, 344, 34)
ART = (40, 373, 304, 70)            # the floating ribbon
NAME_AT = (192, 468)
FOOT_X, FOOT_Y, FOOT_D = (84, 300), 560, 70
FOOT_LAMP_Y, FOOT_WORD_Y = 493, 516
MARK = (192, 552, 82)

# ---- the decks ----------------------------------------------------------------------------------------------------
DECK = (384, 14, 882, 600)
COLS = (505, 723, 941, 1159)
RULES = (614, 832, 1050)
ROWS = (212, 316, 420, 524)
HEAD_Y = 150
DECK_KNOB = 56
KX, VX = -62, 36
WIN_W, WIN_H = 118, 29
DIAL = (408, 34, 834, 82)           # the tape window

WIDE = (16, 14, 1250, 600)          # the MORE and LOOPER slab
MORE_COLS = (175, 485, 795)
MORE_RULES = (330, 640, 950)
MORE_ROWS = (170, 278, 386, 494)
HELP_X = 978
LOOP_COLS = (172, 484, 796, 1108)
LOOP_RULES = (328, 640, 952)
LOOP_ROWS = (150, 246, 342, 438)
LOOP_FOOT = 546


def styles():
    black = dict(shape="dome", skirt=(17, 17, 18), cap_color=(20, 20, 21), rough=.46, coat=.18, flutes=40)
    return {"face": dict(black, cap=.63, height=.30, cap_color=(232, 234, 230), rough=.4),
            "deck": dict(black, cap=.62, height=.24, cap_color=(232, 234, 230)),
            "page": dict(shape="dome", skirt=(214, 216, 212), cap_color=(236, 238, 234), cap=.80, height=.12, rough=.35, coat=.3, flutes=0)}


def _arc(pr, cx, cy, s, size=18, track=.9):
    """The four names a knob has, printed over it on a circle; noted for the legibility check as one legend, not as 20 letters."""
    k = stomp3d.K
    f = ImageFont.truetype(SEMI, int(size * k))
    ws = [f.getlength(c) / k for c in s]
    a = -(sum(ws) + track * (len(s) - 1)) / 2 / ARC_R
    for c, w in zip(s, ws):
        aa = a + w / 2 / ARC_R
        g = Image.new("RGBA", (int(size * k * 2),) * 2, WHITE + (0,))
        ImageDraw.Draw(g).text((g.width / 2, g.height / 2), c, font=f, fill=WHITE + (255,), anchor="mm")
        g = g.rotate(-math.degrees(aa), resample=Image.BICUBIC)
        pr.paste(g, cx + ARC_R * math.sin(aa) - size, cy - ARC_R * math.cos(aa) - size)
        a += (w + track) / ARC_R
    pr.note(s, (cx - 24, cy - ARC_R - size * .4, cx + 24, cy - ARC_R + size * .4), size, WHITE, wide=True)


def _pedal(sc):
    pr, k = sc.print, stomp3d.K
    x0, y0, w, h = PEDAL
    pr.paste(art.rust(k, w - 4, h - 4), x0 + 2, y0 + 2)
    clean = dict(track=.8, bold=.2)
    for key, (x, y) in KNOB_AT.items():
        _arc(pr, x, y, LEGENDS[key])
    for i, x in enumerate(SIGN_X):
        pr.paste(art.sign(k, i), x - 13, SIGN_Y - 13)
        pr.note("sign %d" % i, (x - 12, SIGN_Y - 12, x + 12, SIGN_Y + 12), None, art.SIGNS[i])
    pr.text((PAGE_BTN[0], SIGN_Y - 5), "PAGE", SEMI, 18, WHITE, **clean)
    ax, ay, aw, ah = ART
    pr.paste(art.floating_ribbon(k, aw, ah), ax, ay)
    pr.note("ribbon", (ax, ay, ax + aw, ay + ah), None, WHITE, wide=True)
    pr.text(NAME_AT, "OXIDEZ", BRUSH, 46, WHITE, track=3.5, wide=True, bold=.5)
    for t, x in (("TOUCH", FOOT_X[0]), ("BYPASS", FOOT_X[1])):
        pr.text((x, FOOT_WORD_Y), t, SEMI, 20, WHITE, **clean)
    pr.mark(gc_mark, *MARK, WHITE)


def _labels(pr, widgets, colour=WHITE):
    for c in widgets:
        if c.get("label"):
            pr.text(c["label_at"], c["label"], BOLD, 18, colour, track=.8)


def _window(sc, x, y, w, h):
    sc.print.d.rounded_rectangle([x, y, x + w, y + h], radius=9, fill=GLASS + (255,))
    sc.screen(x + w / 2, y + h / 2, w, h, (74, 90, 88), bezel=5, height=.05, metal=.8, rough=.35, radius=9)


def _deck(sc, widgets):
    pr = sc.print
    for x, t in zip(COLS, ("TAPE", "TONE", "TOUCH", "OUTPUT")):
        pr.text((x, HEAD_Y), t, BOLD, 20, PALE, track=2.6)
    for x in RULES:
        pr.d.line([(x, HEAD_Y - 8), (x, 596)], fill=RULE, width=1.2)
    _labels(pr, widgets)
    _window(sc, *DIAL)


def _scene(slabs, camera=None):
    return stomp3d.Scene(slabs=slabs, styles=styles(), camera=camera or dict(zoom=.985, sy=-.010))


def _slab(id, rect, color, height, radius):
    return dict(id=id, rect=list(rect), height=height, radius=radius, color=color, finish="powder", bevel=.07)


def build(widgets):
    sc = _scene([_slab("pedal", PEDAL, AQUA, .92, 20), _slab("deck", DECK, DEEP, .40, 16)])
    _pedal(sc)
    _deck(sc, widgets)
    sc.knob("page button", PAGE_BTN[0], PAGE_BTN[1] + 12, PAGE_BTN[2], "page")
    skin.scene(sc, widgets, SEMI, window=GLASS, rim=(82, 104, 100), key=(36, 54, 54))
    return sc


HELP = (("CAROUSEL", "chord loop: Fade, Direction"), ("BRAKE", "tape stop: Stop, Start"), ("JUNKER", "broken deck: Wreck, Speed"),
        ("STUTTER", "repeat: Division, Chaos"), ("CRUSH", "old digital: Crush, Rate"), ("RUST", "rotting loop: Keep, Speed"),
        ("GAPS", "lost data: Loss, Blur"))


def build_more(widgets):
    sc = _scene([_slab("wide", WIDE, DEEP, .40, 16)])
    pr = sc.print
    pr.text((WIDE[0] + 34, 62), "OXIDEZ · MORE", BOLD, 30, ORANGE, anchor="lm", track=3)
    for x, t in zip(MORE_COLS, ("SPEEDS", "TAPE AND VERB", "OUR EXTRAS")):
        pr.text((x, 112), t, BOLD, 20, PALE, track=2.6)
    for x in MORE_RULES:
        pr.d.line([(x, 104), (x, 590)], fill=RULE, width=1.2)
    _labels(pr, widgets)
    pr.text((HELP_X, 112), "T1 AND T2", BOLD, 20, PALE, anchor="lm", track=2.6)
    for i, (mode, what) in enumerate(HELP):
        y = 152 + 62 * i
        pr.text((HELP_X, y), mode, BOLD, 18, ORANGE, anchor="lm", track=1.2)
        pr.text((HELP_X, y + 25), what, SEMI, 19, WHITE, anchor="lm", track=.5)
    skin.scene(sc, widgets, SEMI, window=GLASS, rim=(82, 104, 100), key=(36, 54, 54))
    return sc


def build_looper(widgets):
    sc = _scene([_slab("wide", WIDE, DEEP, .40, 16)])
    pr = sc.print
    pr.text((WIDE[0] + 34, 58), "OXIDEZ · FOUR TRACKS", BOLD, 30, ORANGE, anchor="lm", track=3)
    pr.text((470, 58), "Record the input, then overdub. Loops are not saved with the project.", SEMI, 19, WHITE, anchor="lm", track=.5)
    for i, x in enumerate(LOOP_COLS):
        pr.text((x - 108, LOOP_ROWS[0] - 40), "TRACK %d" % (i + 1), BOLD, 20, PALE, anchor="lm", track=2)
    for x in LOOP_RULES:
        pr.d.line([(x, 92), (x, 594)], fill=RULE, width=1.2)
    _labels(pr, widgets)
    skin.scene(sc, widgets, SEMI, window=GLASS, rim=(82, 104, 100), key=(36, 54, 54))
    return sc
