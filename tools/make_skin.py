#!/usr/bin/env python3
"""Oxidez skin: writes the Plugin Skins folder (TUI.json, Q-Links.json, every PNG) from code, plus screen previews.

  PEDAL    the pedal (four knobs that change with the page, four page lamps, the page button, TOUCH and BYPASS) and its deck:
           the tape window and four Q-Link columns of four.
  MORE     speeds, tape and reverb settings, our extras; three Q-Link columns.
  LOOPER   one column per track: Rec, Vol, Speed, Rev on the Q-Links; Scale, Erase and Loop Sync by touch.
  BENT     the circuit-bent board (tools/bent_board.py + tools/bent_spec.py), two Q-Link columns.

Usage:  make_skin.py <build/params.json> <out skins dir> [--preview <dir>] [--scene <dir>] [--page more|looper]
MIT, (c) 2026 GreasyCratez.
"""
import argparse
import json
import os
import shutil
import sys

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.environ.get("MPC_SDK") or os.path.join(HERE, "..", "..", ".."), "tools"))
from gen_ui import (Obj, obj, dump_json, entry, component_definition, button_data, knob_overlay_data, overlay_component)  # noqa: E402
import art         # noqa: E402
import bent_board  # noqa: E402
import bent_spec   # noqa: E402
import face3d as F  # noqa: E402
import stomp3d     # noqa: E402
import skin        # noqa: E402

SEMI = F.SEMI
VALUE_COL = (234, 246, 240)
SS = 4
R = "%d %d %d %d"
BGC = "ff5e4330"                                       # the desk's brown, so a late picture never flashes grey
PAGES = ("PEDAL", "MORE", "LOOPER", "BENT")
CHASSIS = {"PEDAL": "chassis", "MORE": "chassis_more", "LOOPER": "chassis_looper"}

NAMES, P, CHOICES, DEMO, TEXTS = [], {}, {}, {}, {}

# which parameter each face knob is on each page (Tone, Motion, Damage, Touch)
FACE = {"TL": ("Low-pass", "Wow", "Dropouts", "Reverb"), "BL": ("High-pass", "Wow Rate", "Drop Rate", "Decay"),
        "TR": ("Mix", "Flutter", "Crinkle", "T1"), "BR": ("Comp", "Flut Rate", "Noise", "T2")}
# Q-Link columns, top to bottom
COLUMNS = [["Wow", "Flutter", "Dropouts", "Crinkle"], ["Low-pass", "High-pass", "Comp", "Mix"], ["Mode", "T1", "T2", "Reverb"], ["Level", "Noise Lvl", "Touch", "Engage"]]
MORE = [["Wow Rate", "Flut Rate", "Drop Rate", "Noise"], ["Decay", "Reso", "Trim", "Dynamics"], ["Drift", "Duck", "Low Keep", "Fidelity"]]
LOOPER = [["Rec %d" % t, "Vol %d" % t, "Speed %d" % t, "Rev %d" % t] for t in range(1, 5)]
BENT = [["Flat", "Splice", "Head", "Belt"], ["Bias", "Print", "Ghost", "Bend"]]

# the second look used in the "busy" preview
DEMO2 = {"Level": .7, "Wow": .85, "Flutter": .6, "Dropouts": .9, "Crinkle": .85, "Low-pass": .5, "High-pass": .4, "Comp": .8, "Mix": .7, "Mode": 5 / 6, "T1": .8, "T2": .2,
         "Reverb": .1, "Touch": 1, "Engage": 0, "Page": 1 / 3, "Noise Lvl": .6}
DEMO2_TEXT = {"Level": "+1.2 dB", "Wow": "85 %", "Flutter": "60 %", "Dropouts": "90 %", "Crinkle": "85 %", "Low-pass": "1.0 kHz", "High-pass": "240 Hz", "Comp": "80 %", "Mix": "70 %",
              "Mode": "Rust", "T1": "Keep 80 %", "T2": "-1.2x", "Reverb": "Pre 80 %", "Noise Lvl": "60 %", "Wow Rate": "0.53 Hz"}


def load(path):
    with open(path, encoding="utf-8") as f:
        data = json.load(f)
    for p in data["params"]:
        n = p["name"]
        NAMES.append(n)
        P[n] = p["index"]
        DEMO[n] = p["default"]
        TEXTS[n] = (p.get("display", "") + (" " + p["label"] if p.get("label") else "")).strip()
        if p["kind"] in ("choice", "bool") and n != "Noise":          # Noise turns smoothly through its three names
            CHOICES[n] = p["choices"]
    want = [n for cols in (COLUMNS, MORE, LOOPER, BENT) for c in cols for n in c] + [n for f in FACE.values() for n in f] + ["Page", "Loop Sync"]
    missing = sorted(set(want) - set(NAMES))
    unplaced = [n for n in NAMES if n not in want and not n.startswith(("Scale ", "Erase "))]
    if missing or unplaced:
        sys.exit("make_skin: unknown %s, without a control %s" % (missing, unplaced))


def H(name):
    return "Parameter %d" % P[name]


# ------------------------------------------------------------------------------------------------------------------
# Widgets (FLAT page positions; tools/face3d.py builds the 3D scenes from them)
# ------------------------------------------------------------------------------------------------------------------
def pill(size, pill_w, pill_h=34, text=None, track=.4):
    """A printed choice; the chosen one sits in a pale pill (the touch area round it stays finger size)."""
    def draw(w, on):
        ink = F.PILL_INK if on else F.WHITE
        im = Image.new("RGBA", (w["w"] * SS, w["h"] * SS), (F.PILL if on else ink) + (0,))
        d = ImageDraw.Draw(im)
        cx, cy = im.width / 2, im.height / 2
        if on:
            d.rounded_rectangle([cx - pill_w * SS / 2, cy - pill_h * SS / 2, cx + pill_w * SS / 2, cy + pill_h * SS / 2], radius=7 * SS, fill=F.PILL + (255,))
        f = ImageFont.truetype(SEMI, int(size * SS))
        x = cx - stomp3d.text_width(SEMI, int(size * SS), text, track * SS) / 2
        for c in text:
            d.text((x, cy + size * SS * .35), c, font=f, fill=ink + (255,), anchor="ls")
            x += f.getlength(c) + track * SS
        return im.resize((w["w"], w["h"]), Image.LANCZOS)
    return draw


def _knob(wg, p, x, y, label=None):
    wg.append(dict(kind="knob", param=p, cx=x + F.KX, cy=y, wx=x + F.VX, wy=y + 15, size=F.DECK_KNOB, style="deck", ww=F.WIN_W, wh=F.WIN_H,
                   label=(label or p).upper(), label_at=(x + F.VX, y - 19)))


def _words(wg, p, x, y, names, widths, label=None, size=20):
    n, left = len(names), x - sum(widths) / 2
    for i, t in enumerate(names):
        w = widths[i]
        wg.append(dict(kind="legend", param=p, idx=i, n=n, x=left + sum(widths[:i]), y=y - 12, w=w, h=50, text=t, size=size, track=.4,
                       draw_img=pill(size, w - 7, text=t), img="%s_%d" % (p.lower().replace(" ", "_"), i)))
    wg[-1].update(label=(label or p).upper(), label_at=(x, y - 25))


def _key(wg, p, x, y, off, on, label=None, lit=(232, 146, 86), w=150, **more):
    slug = p.lower().replace(" ", "_")
    wg.append(dict(kind="button", param=p, cx=x, cy=y + 13, w=w, h=48, sizes=[20], text=off, text_on=on, lit=lit, ink=F.WHITE, ink_on=F.PILL_INK,
                   off="key_%s_off.png" % slug, on="key_%s_on.png" % slug, pad=10, pad_y=10, pure=1.0, glow=.55, **({} if label == "" else dict(label=(label or p).upper(), label_at=(x, y - 19))), **more))


def pedal_widgets():
    wg = []
    for place, (x, y) in F.KNOB_AT.items():                       # one knob, four parameters: the page shows one of them
        for k, p in enumerate(FACE[place]):
            wg.append(dict(kind="knob", id="face " + place, param=p, page=k, twin=k > 0, cx=x, cy=y, wy=None, size=F.FACE_KNOB, style="face"))
    for i, x in enumerate(F.SIGN_X):
        wg.append(dict(kind="lamp", id="lamp Page %d" % i, param="Page", cx=x, cy=F.LAMP_Y, color=art.SIGNS[i], off=(30, 52, 50), r=7.0))
    red = dict(colors=[(255, 52, 40)], off=(70, 30, 28))
    for p, x, ident in (("Touch", F.FOOT_X[0], "lamp Touch"), ("Engage", F.FOOT_X[1], "lamp Engage")):
        wg.append(dict(kind="led", param=p, id=ident, cx=x, cy=F.FOOT_LAMP_Y, r=7.0, strip="led_%s.png" % p.lower(), frames=2, glow_box=38, **red))
        wg.append(dict(kind="stomp", id="stomp " + p, param=p, cx=x, cy=F.FOOT_Y, size=F.FOOT_D))
    for c, col in enumerate(COLUMNS):
        for r, p in enumerate(col):
            x, y = F.COLS[c], F.ROWS[r]
            if p == "Touch":
                _key(wg, p, x, y, "OFF", "TOUCHING")
            elif p == "Engage":
                _key(wg, p, x, y, "BYPASSED", "ENGAGED")
            else:
                _knob(wg, p, x, y)
    return wg


def more_widgets():
    wg = []
    for c, col in enumerate(MORE):
        for r, p in enumerate(col):
            x, y = F.MORE_COLS[c], F.MORE_ROWS[r]
            if p == "Dynamics":
                _words(wg, p, x, y, ("COMPRESSOR", "TAPE"), (140, 84))
            elif p == "Fidelity":
                _words(wg, p, x, y, ("LO-FI", "HI-FI"), (96, 96), label="SPECTRAL (GAPS)")
            else:
                _knob(wg, p, x, y)
    return wg


def looper_widgets():
    wg = []
    for t, col in enumerate(LOOPER):
        x = F.LOOP_COLS[t]
        rec, vol, speed, rev = col
        _key(wg, rec, x, F.LOOP_ROWS[0], "RECORD", "RECORDING", label="", lit=(255, 74, 54), w=180)
        _knob(wg, vol, x, F.LOOP_ROWS[1], "Volume")
        _knob(wg, speed, x, F.LOOP_ROWS[2], "Speed")
        _key(wg, rev, x, F.LOOP_ROWS[3], "FORWARD", "REVERSE", label="", w=180)
        s = "Scale %d" % (t + 1)
        wg.append(dict(kind="knob", param=s, cx=x - 112, cy=F.LOOP_FOOT, wx=x - 30, wy=F.LOOP_FOOT + 15, size=46, style="deck", ww=100, wh=F.WIN_H,
                       label="SCALE", label_at=(x - 30, F.LOOP_FOOT - 19)))
        _key(wg, "Erase %d" % (t + 1), x + 90, F.LOOP_FOOT - 5, "ERASE", "ERASED", label="", w=90)
    _key(wg, "Loop Sync", 1160, 46, "LOOP SYNC OFF", "LOOP SYNC ON", label="", w=180)
    for w in wg:
        if not w.get("label"):
            w.pop("label", None)
    return wg


WIDGETS = {"PEDAL": pedal_widgets, "MORE": more_widgets, "LOOPER": looper_widgets}
SCENES = {"PEDAL": F.build, "MORE": F.build_more, "LOOPER": F.build_looper}
QMAPS = {"PEDAL": COLUMNS, "MORE": MORE, "LOOPER": LOOPER}


# ------------------------------------------------------------------------------------------------------------------
# Live parts that are not on a chassis widget: the tape window and the lamps' film strip
# ------------------------------------------------------------------------------------------------------------------
WEAR_FRAMES = 33


def tape_parts(ch):
    x, y, w, h = F.DIAL
    a, b = ch.at(x + 14, y + 12), ch.at(x + w - 14, y + h - 12)
    box = [int(round(a[0])), int(round(a[1])), int(round(b[0] - a[0])), int(round(b[1] - a[1]))]
    bw, bh = box[2:]
    base = art.tape_base(2, bw, bh).resize((bw, bh), Image.LANCZOS)
    out = [dict(name="tape", box=box, strip="tape.png", film=base, static=True)]
    for p, fn, n in (("Dropouts", art.dropout_frame, "tape_drop.png"), ("Crinkle", art.crinkle_frame, "tape_crinkle.png")):
        strip = Image.new("RGBA", (bw, bh * WEAR_FRAMES), (0, 0, 0, 0))
        for f in range(WEAR_FRAMES):
            strip.paste(fn(2, bw, bh, f / (WEAR_FRAMES - 1)).resize((bw, bh), Image.LANCZOS), (0, f * bh))
        out.append(dict(name="tape " + p, param=p, box=box, strip=n, frames=WEAR_FRAMES, film=strip))
    return out


def lamp_parts(ch):
    parts = [ch.patch("led", "lamp Page %d" % i) for i in range(4)]
    x0, y0 = min(b[0] for _, _, b in parts), min(b[1] for _, _, b in parts)
    x1, y1 = max(b[0] + b[2] for _, _, b in parts), max(b[1] + b[3] for _, _, b in parts)
    strip = Image.new("RGBA", (x1 - x0, (y1 - y0) * 4), (0, 0, 0, 0))
    for k, (im, n, b) in enumerate(parts):
        strip.paste(stomp3d.frame(im, 1, n), (b[0] - x0, k * (y1 - y0) + b[1] - y0))
    return dict(name="Page lamps", param="Page", box=[x0, y0, x1 - x0, y1 - y0], strip="lamps_page.png", frames=4, film=strip)


def page_touch(ch):
    """A tap on a sign or its lamp picks that page; a tap on the white button picks the next one."""
    out = []
    for i, x in enumerate(F.SIGN_X):
        out.append(dict(kind="pick", param="Page", idx=i, n=4, box=ch.rect(x - 25, F.SIGN_Y - 17, 50, F.LAMP_Y - F.SIGN_Y + 30)))
    bx, by, _ = F.PAGE_BTN
    for i in range(4):
        out.append(dict(kind="next", param="Page", idx=i, n=4, box=ch.rect(bx - 30, by - 22, 60, 62)))
    return out


# ------------------------------------------------------------------------------------------------------------------
# TUI
# ------------------------------------------------------------------------------------------------------------------
def film_image(image, frames):
    return obj(("version", 2), ("imageType", "FilmStrip"), ("colour", "0"), ("image", image), ("numFrames", frames), ("handleName", "Data"))


def frames_of(placed, cols):
    out = []
    for c in cols:
        b = []
        for w in placed["face"]:
            if w["param"] in c and w.get("page") is None and w["kind"] in ("knob", "button", "legend"):
                b.append(tuple(w.get("cell") or w.get("box") or (w["x"], w["y"], w["w"], w["h"])))
        x0, y0 = min(v[0] for v in b) - 2, min(v[1] for v in b) - 2
        x1, y1 = max(v[0] + v[2] for v in b) + 2, max(v[1] + v[3] for v in b) + 2
        if placed["name"] == "LOOPER":                        # a whole track reads as one column
            x0, x1 = x0 - 8, x1 + 8
        out.append("%d %d %d %d" % (max(0, x0), max(0, y0), min(1280, x1) - max(0, x0), min(628, y1) - max(0, y0)))
    return out


def page_children(page):
    name, face, extra = page["name"], page["face"], page["extra"]
    children = []
    for e in extra:
        if "film" not in e:
            continue
        children.append(entry(e["name"], "Image", film_image(e["strip"], e["frames"]), R % tuple(e["box"]), "No", "Hide", "Always", remap=[("Data", H(e["param"]))]))
    order = {"led": 0, "knob": 1, "legend": 2, "button": 3, "stomp": 4}
    for w in sorted((w for w in face if w["kind"] != "lamp"), key=lambda w_: order[w_["kind"]]):
        remap = [("Data", H(w["param"]))]
        inv = None
        if w.get("page") is not None:                              # a face knob: only there on its own page
            inv = ["IndexedEnabling/%d/4/%s" % (w["page"], H("Page"))]
        if w["kind"] == "legend":
            children.append(entry("%s %d" % (w["param"], w["idx"]), "Button", button_data(w["img"] + "_on.png", w["img"] + "_off.png", w["idx"], w["n"]),
                                  R % (w["x"], w["y"], w["w"], w["h"]), "No", "Hide", "Always", remap=remap))
        elif inv:
            ident = w["own"]
            children.append(entry(ident, "cell " + ident, obj(("version", 1), ("handleName", "Data")), R % tuple(w["cell"]), "Yes", "Hide", "Always", remap=remap, invalidating=inv))
        else:
            children.append(skin.entry_for(w, H, remap))
    for e in extra:
        if e.get("kind") == "pick":
            children.append(entry("Page pick %d" % e["idx"], "Button", button_data("clear.png", "clear.png", e["idx"], e["n"]), R % tuple(e["box"]),
                                  "No", "Hide", "Always", remap=[("Data", H("Page"))]))
        elif e.get("kind") == "next":
            children.append(entry("Page next %d" % e["idx"], "Button", button_data("clear.png", "clear.png", (e["idx"] + 1) % e["n"], e["n"]), R % tuple(e["box"]),
                                  "No", "Hide", "Always", remap=[("Data", H("Page"))], invalidating=["IndexedEnabling/%d/%d/%s" % (e["idx"], e["n"], H("Page"))]))
    return children


def build_tui(pages, cell_defs):
    defs = list(cell_defs.items())
    defs.append(("knob overlay", overlay_component("KnobOverlay", knob_overlay_data(False), BGC)))
    tabs, children_all = [], []
    for i, page in enumerate(pages):
        children = page_children(page)
        children_all += children
        tabs.append(obj(("version", 1), ("tabName", page["name"]), ("fnKeyIndex", i), ("fnKeySubIndex", 0),
                        ("componentDefinition", component_definition([], children, BGC, bg_image="bg_%s.png" % page["name"].lower())),
                        ("qlinkBoundsData", frames_of(page, QMAPS[page["name"]]))))
    bdefs, bchildren, brects = bent_board.tui_page(bent_spec.SPEC, H)
    defs.extend(bdefs.items())
    tabs.append(obj(("version", 1), ("tabName", "BENT"), ("fnKeyIndex", 3), ("fnKeySubIndex", 0),
                    ("componentDefinition", component_definition([], bchildren, "ff0c1616", bg_image="bg_bent.png")), ("qlinkBoundsData", brects)))
    replacements = [obj(("key", H(n)), ("value", list(c))) for n, c in CHOICES.items()]
    for got in ([k for k, _ in defs], [dict(dict(c)["componentData"])["name"] for c in children_all + bchildren]):
        twice = sorted({n for n in got if got.count(n) > 1})
        if twice:
            sys.exit("make_skin: name used twice: %s" % ", ".join(twice))
    page = obj(("version", 1),
               ("componentDefinitions", obj(("version", 2), ("importFiles", []),
                                            ("localComponentDefinitions", [obj(("key", k), ("value", v)) for k, v in defs]))),
               ("replacementStrings", replacements), ("info", obj(("version", 1), ("type", "CompleteDescription"))), ("tabs", tabs))
    return obj(("pageData", page))


def qmap(cols):
    m = {}
    for c, params in enumerate(cols):
        for r, p in enumerate(params):
            m[13 + c - 4 * r] = P[p]
    return Obj(("Q-Link %d" % q, m.get(q, -1)) for q in range(1, 17))


def build_qlinks():
    maps = [COLUMNS, MORE, LOOPER, bent_spec.qlink_columns(bent_spec.SPEC)]
    entries = [obj(("Tab", i + 1), ("SubTab", 1), ("Bank Direction", "Column"), ("Q-Links", qmap(m))) for i, m in enumerate(maps)]
    return obj(("version", 4), ("info", obj(("version", 1), ("type", "CompleteDescription"))),
               ("Screen Mode Q-Links", obj(("version", 4), ("map", entries))), ("Program Mode Q-Links", qmap(COLUMNS)))


# ------------------------------------------------------------------------------------------------------------------
def render_preview(page, assets, rects=(), demo=None, texts=None):
    norm = lambda p: float((demo or {}).get(p, DEMO.get(p, 0)))  # noqa: E731
    text = {**TEXTS, **(texts or {})}
    im = page["bg"].convert("RGBA")
    at = int(round(norm("Page") * 3))
    for e in page["extra"]:
        if "film" not in e:
            continue
        pic = assets[e["strip"]]
        pic = stomp3d.frame(pic, int(round(norm(e["param"]) * (e["frames"] - 1))), e["frames"])
        im.alpha_composite(pic, tuple(e["box"][:2]))
    font = ImageFont.truetype(SEMI, 21)
    for w in page["face"]:
        if w["kind"] == "lamp" or (w.get("page") is not None and w["page"] != at):
            continue
        if w["kind"] == "legend":
            on = int(round(norm(w["param"]) * (w["n"] - 1))) == w["idx"]
            im.alpha_composite(assets[w["img"] + ("_on.png" if on else "_off.png")], (w["x"], w["y"]))
        else:
            skin.preview(im, w, assets, norm, text.get(w["param"], ""), font, VALUE_COL)
    for q in rects:
        x, y, w_, h = map(int, q.split())
        ImageDraw.Draw(im).rounded_rectangle([x, y, x + w_, y + h], radius=10, outline=(255, 162, 26, 255), width=3)
    return im


def place_page(name, save, pointers):
    ch = stomp3d.Chassis(os.path.join(HERE, CHASSIS[name]))
    face = skin.place(ch, [w for w in WIDGETS[name]() if w["kind"] != "lamp"])
    for w in face:
        if w.get("page") is not None:
            w["own"] = "%s page %d" % (w["id"], w["page"])
    skin.save_parts(ch, face, save, pointers[name], SEMI)
    extra = []
    if name == "PEDAL":
        extra = tape_parts(ch) + [lamp_parts(ch)] + page_touch(ch)
    for e in extra:
        if "film" in e and not e.get("static"):
            save(e["strip"], e["film"])
    bg = ch.background().convert("RGBA")
    for e in [e for e in extra if e.get("static")]:          # the clean tape is part of the page
        bg.alpha_composite(e["film"], tuple(e["box"][:2]))
    extra = [e for e in extra if not e.get("static")]
    save("bg_%s.png" % name.lower(), bg.convert("RGB"))
    return dict(name=name, face=face, extra=extra, bg=bg)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("params")
    ap.add_argument("out")
    ap.add_argument("--preview")
    ap.add_argument("--scene", help="only write the 3D scene for tools/stomp3d/bake.py into this folder")
    ap.add_argument("--page", choices=["more", "looper"])
    a = ap.parse_args()
    load(a.params)
    if a.scene:
        name = (a.page or "pedal").upper()
        # the bake's legibility gate reads the choices as words (width, size, neighbours), not as pictures
        SCENES[name]([{k: v for k, v in w.items() if k != "draw_img"} for w in WIDGETS[name]()]).export(a.scene)
        return
    if os.path.isdir(a.out):
        shutil.rmtree(a.out)
    os.makedirs(a.out)
    assets = {}

    def save(name, im):
        assets[name] = im
        im.save(os.path.join(a.out, name), optimize=True)

    # a dark line across the white cap
    line = dict(color=(18, 24, 24), edge=(18, 24, 24, 70), bar=True)
    deck = dict(line, width=4.6, r0=.03)
    pointers = {"PEDAL": {"face": dict(line, width=6.4, r0=.07), "deck": deck}, "MORE": {"deck": deck}, "LOOPER": {"deck": deck}}
    pages = [place_page(n, save, pointers) for n in ("PEDAL", "MORE", "LOOPER")]
    bg_bent = bent_board.render_page(bent_spec.SPEC)
    save("bg_bent.png", bg_bent)
    for n, im in bent_board.make_assets(bent_spec.SPEC).items():
        save(n, im)

    cells = {}
    for page in pages:
        widgets = []
        for w in page["face"]:
            w2 = dict(w)
            if w.get("own"):
                w2["id"] = w["own"]
            elif w["kind"] == "knob" and page["name"] != "PEDAL":
                pass
            widgets.append(w2)
        cells.update(skin.defs([w for w in widgets if w["kind"] != "lamp"], VALUE_COL, height=25.0))
    for name, data in (("TUI.json", build_tui(pages, cells)), ("Q-Links.json", build_qlinks())):
        with open(os.path.join(a.out, name), "w", encoding="utf-8", newline="\n") as f:
            f.write(dump_json(data) + "\n")

    if a.preview:
        if os.path.isdir(a.preview):
            shutil.rmtree(a.preview)
        os.makedirs(a.preview)
        ped, more, loop = pages
        shots = [("PEDAL (clean)", render_preview(ped, assets)), ("PEDAL (Q-Links)", render_preview(ped, assets, frames_of(ped, COLUMNS))),
                 ("PEDAL (worn, bypassed)", render_preview(ped, assets, (), DEMO2, DEMO2_TEXT)), ("MORE", render_preview(more, assets, frames_of(more, MORE))),
                 ("LOOPER", render_preview(loop, assets, frames_of(loop, LOOPER))), ("BENT", bent_board.page_with_widgets(bg_bent, bent_spec.SPEC, assets, bent_spec.DEMO))]
        for k in (1, 2, 3):
            shots.append(("PEDAL (page %d)" % (k + 1), render_preview(ped, assets, (), {"Page": k / 3})))
        for name, im in shots:
            im.convert("RGB").save(os.path.join(a.preview, "Oxidez - %s.png" % name))
    total = sum(os.path.getsize(os.path.join(a.out, n)) for n in os.listdir(a.out))
    print("make_skin: %d files, %.1f KB" % (len(os.listdir(a.out)), total / 1024))


if __name__ == "__main__":
    main()
