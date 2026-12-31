"""bent_spec.py - Oxidez's BENT page: what goes on the tape board (drawn by tools/bent_board.py, the family's shared board;
this file only says what is on this plugin's board).

The board is the deck with its cover off: two reels, the tape across the heads, the pinch roller, the motor. The bends:
  FLAT    a flat spot on the pinch roller        -> a lurch once every turn
  SPLICE  a splice tape lifting                  -> a thump and a gap, once round
  HEAD    the head knocked out of line           -> the right side smears and dulls
  BELT    the motor belt coming off              -> the speed slides and catches
  BIAS    the bias oscillator failing            -> quiet sounds crumble, the middle thins
  PRINT   the tape wound too long                -> a faint copy of the sound comes early
  GHOST   the erase head dead                    -> old sound stays under the new
  BEND    the toggle that switches all of it in (down = the stock pedal)
Deep teal solder mask with white print, a caterpillar in the copper eating a length of tape, REV GC-180.

Q-Links in COLUMNS (the house direction): the shared bent_board.py draws two rows of four panels, so this file registers a
two-column layout at run time (as other plugins of the family do); bent_board.py stays byte-identical.
"""
from PIL import Image, ImageDraw

import bent_board as bb

bb.MASKS["deepteal"] = dict(sub=(6, 30, 32), pour=(12, 62, 64), hi=(18, 76, 78), hi2=(30, 100, 100), hatch=(28, 96, 96),
                            panel=(4, 19, 21), line=(240, 246, 244), dim=(208, 226, 222), edge=(3, 18, 19), bevel=(34, 100, 100))

# ---- the caterpillar -----------------------------------------------------------------------------------------------
_mascot = bb.mascot_mask


def _mascot_mask(kind, x, y, s=1.0):
    if kind != "caterpillar":
        return _mascot(kind, x, y, s)
    m = Image.new("L", (bb.W * bb.K, bb.H * bb.K), 0)
    d = ImageDraw.Draw(m)
    at = lambda px, py: (bb.P(x + px * s), bb.P(y + py * s))  # noqa: E731
    oval = lambda cx, cy, rx, ry, fill=255: d.ellipse([at(cx - rx, cy - ry), at(cx + rx, cy + ry)], fill=fill)  # noqa: E731
    line = lambda pts, w, fill=255: d.line([at(*p) for p in pts], fill=fill, width=int(bb.P(w * s)), joint="curve")  # noqa: E731
    cur = lambda a, b, c, e: [tuple(q) for q in bb.bezier(a, b, c, e, 30)]  # noqa: E731
    # the length of tape it is eating, running off to the left with two holes of its perforation bitten out
    line(cur((4, 96), (-30, 130), (-66, 74), (-112, 108)), 9)
    # body: seven segments in a hump
    seg = [(150, 118, 14), (130, 108, 17), (110, 96, 19), (88, 90, 20), (66, 96, 21), (48, 108, 20)]
    for cx, cy, r in seg:
        oval(cx, cy, r + 2.4, r + 2.4, 0)
        oval(cx, cy, r, r)
        oval(cx, cy - r * .25, r * .22, r * .22, 0)
        line([(cx - 5, cy + r - 2), (cx - 8, cy + r + 9)], 4)
        line([(cx + 5, cy + r - 2), (cx + 7, cy + r + 9)], 4)
    # head
    oval(24, 92, 29, 29, 0)
    oval(24, 92, 26, 26)
    oval(16, 84, 6, 7, 0)
    oval(33, 83, 6, 7, 0)
    oval(15, 85, 2.6, 2.6)
    oval(32, 84, 2.6, 2.6)
    d.chord([at(6, 92), at(34, 112)], 10, 170, fill=0)
    line(cur((18, 68), (12, 52), (6, 46), (-2, 44)), 3.4)
    line(cur((34, 68), (38, 50), (46, 42), (56, 42)), 3.4)
    oval(-2, 44, 4.5, 4.5)
    oval(56, 42, 4.5, 4.5)
    return m, [], []


bb.mascot_mask = _mascot_mask

# ---- the two-column layout -----------------------------------------------------------------------------------------
COL_X = (40, 962)                 # left / right column of panels
ROW_Y = (44, 186, 328, 470)       # the four panels of a column, top to bottom


def _slot_box(row, col):
    """row 0 = the left column (spec "top"), row 1 = the right column (spec "bottom"); col = place, top to bottom."""
    return COL_X[row], ROW_Y[col], bb.SLOT_W, bb.SLOT_H


def _qlink_rects():
    return ["%d %d %d %d" % (x - 6, ROW_Y[0] - 6, bb.SLOT_W + 12, ROW_Y[3] + bb.SLOT_H - ROW_Y[0] + 12) for x in COL_X]


bb.slot_box = _slot_box
bb.qlink_rects = _qlink_rects
bb.SLOT_X = list(COL_X)


def qlink_columns(spec):
    """The two Q-Link banks as columns, top to bottom (parameter names)."""
    return [[c["param"] for c in spec["top"]], [c["param"] for c in spec["bottom"]]]


LPAD = bb.SLOT_W + 14
RPAD = -14


def lpad(k):
    return (COL_X[0] + LPAD, ROW_Y[k] + bb.SLOT_H + 14)


def rpad(k):
    return (COL_X[1] + RPAD, ROW_Y[k] - 14)


# ---- the parts -----------------------------------------------------------------------------------------------------
REEL_L, REEL_R, REEL_Y, REEL_R_ = 500, 780, 140, 62
HEAD, ERASE, ROLLER, MOTOR = (642, 262), (540, 262), (750, 262), (480, 428)


def parts(d, lyr):
    _ = lyr
    P = bb.P
    for x in (REEL_L, REEL_R):
        for r, fill in ((REEL_R_, (214, 222, 220)), (REEL_R_ - 14, (52, 34, 26)), (22, (214, 222, 220)), (7, (20, 30, 30))):
            d.ellipse([P(x - r), P(REEL_Y - r), P(x + r), P(REEL_Y + r)], fill=fill, outline=(40, 56, 56), width=int(P(1.4)))
    tape = [(REEL_L - 60, REEL_Y + 8), (ERASE[0] - 70, HEAD[1] - 22), (ERASE[0], HEAD[1] - 22), (HEAD[0], HEAD[1] - 22), (ROLLER[0], ROLLER[1] - 22), (REEL_R + 60, REEL_Y + 8)]
    d.line([(P(a), P(b)) for a, b in tape], fill=(92, 56, 40), width=int(P(5)), joint="curve")
    bb.tape_head(d, ERASE[0], ERASE[1], 44, 30)
    bb.tape_head(d, HEAD[0], HEAD[1], 58, 36)
    d.ellipse([P(ROLLER[0] - 22), P(ROLLER[1] - 18), P(ROLLER[0] + 22), P(ROLLER[1] + 26)], fill=(28, 28, 30), outline=(120, 124, 128), width=int(P(2)))
    d.ellipse([P(ROLLER[0] - 6), P(ROLLER[1] - 2), P(ROLLER[0] + 6), P(ROLLER[1] + 10)], fill=(180, 184, 188))
    bb.motor(d, MOTOR[0], MOTOR[1], 34, "MOTOR")
    for (x, y), t, dy in ((ERASE, "ERASE", 34), (HEAD, "PLAY", 36), (ROLLER, "PINCH", 44)):
        bb.silk_text(d, (x, y + dy), t, 14, anchor="mm")
    bb.dip(d, 842, 432, 8, 88, 34, ("BIAS", "80 kHz"), socket=False, print_size=13)
    bb.film_box(d, 850, 510, 50, 26, "C8")
    bb.trimpot(d, 462, 530, 28, 65)


SPEC = dict(
    mask="deepteal",
    title="OXIDEZ",
    rev="REV GC-180",
    mascot=("caterpillar", 636, 368, 0.9),
    seed=180,
    top=[
        dict(kind="knob", param="Flat", name="Flat", pad_dx=LPAD, to=(ROLLER[0], 300),
             path=[lpad(0), (372, lpad(0)[1]), (388, lpad(0)[1] + 16), (388, 318), (ROLLER[0] - 40, 318), (ROLLER[0] - 8, 292)]),
        dict(kind="knob", param="Splice", name="Splice", pad_dx=LPAD, to=(470, 222),
             path=[lpad(1), (364, lpad(1)[1]), (398, 222), (470, 222)]),
        dict(kind="knob", param="Head", name="Head", pad_dx=LPAD, to=(HEAD[0], 290),
             path=[lpad(2), (366, lpad(2)[1]), (420, 390), (560, 390), (HEAD[0], 320), (HEAD[0], 292)]),
        dict(kind="knob", param="Belt", name="Belt", pad_dx=LPAD, to=(446, 440),
             path=[lpad(3), (366, lpad(3)[1]), (382, lpad(3)[1] - 16), (382, 456), (398, 440), (444, 440)]),
    ],
    bottom=[
        dict(kind="knob", param="Bias", name="Bias", pad_dx=RPAD, to=(842, 410),
             path=[rpad(0), (906, rpad(0)[1]), (890, rpad(0)[1] + 16), (890, 394), (874, 410), (842, 410)]),
        dict(kind="knob", param="Print", name="Print", pad_dx=RPAD, to=(REEL_R + 62, REEL_Y + 30),
             path=[rpad(1), (916, rpad(1)[1]), (REEL_R + 62, 140), (REEL_R + 62, REEL_Y + 30)]),
        dict(kind="knob", param="Ghost", name="Ghost", pad_dx=RPAD, to=(ERASE[0], 236),
             path=[rpad(2), (900, rpad(2)[1]), (874, 208), (ERASE[0] + 20, 208), (ERASE[0], 228)]),
        dict(kind="toggle", param="Bend", name="BEND"),
    ],
    traces=[
        [(514, 428), (600, 428), (600, 300)],
        [(642, 244), (642, 214), (700, 200), (700, 160)],
        [(798, 432), (770, 432), (750, 412), (750, 308)],
        [(462, 512), (462, 462)],
        [(852, 450), (852, 496)],
    ],
    vias=[(700, 160), (600, 300)],
    parts=parts,
    tape=[],
    wires=[((500, 462), (640, 560), (760, 520), (826, 510), (236, 236, 236))],
    leads=[],
    glue=[],
    kapton=[],
    sticker=(640, 76, -4),
    notes=[
        (398, 46, "roller has a flat", 18, -3),
        (392, 196, "splice lifting", 18, -3),
        (690, 322, "knocked crooked", 17, -3),
        (396, 484, "belt half off", 17, -2),
        (800, 356, "bias is dying", 17, -3),
        (850, 214, "wound too long", 17, -3),
        (480, 310, "erases nothing", 17, -3),
    ],
    arrows=[],
    skulls=[(560, 546, 11)],
    stars=[(560, 48), (930, 560)],
    tag=(744, 548),
    legend=(574, 576),
)

PRODUCT = "Oxidez"
TABS = ["PEDAL", "MORE", "LOOPER", "BENT"]
ACTIVE = 3
DEMO = {"Flat": (0.35, "35 %"), "Splice": (0.2, "20 %"), "Head": (0.5, "50 %"), "Belt": (0.0, "0 %"),
        "Bias": (0.45, "45 %"), "Print": (0.6, "60 %"), "Ghost": (0.15, "15 %"), "Bend": (1, "")}
