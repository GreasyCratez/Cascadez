#!/usr/bin/env python3
"""Cascadez skin: writes the Plugin Skins folder (TUI.json, Q-Links.json, every PNG) from code, plus screen previews.

  PEDAL   the pedal (six knobs, two three-way switches, the footswitch, two 1-bit pictures) and its deck: the tail that
          breaks into dust, and three Q-Link columns of four.
  MOVE    one panel: the LFO, the envelope follower, the tail, and the poured shape. Three columns of four.
  BENT    the circuit-bent board (tools/bent_board.py + tools/bent_spec.py), two Q-Link columns.

Usage:  make_skin.py <build/params.json> <out skins dir> [--preview <dir>] [--scene <dir>] [--page move]
MIT, (c) 2026 GreasyCratez.
"""
import argparse
import json
import math
import os
import shutil
import sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.environ.get("MPC_SDK") or os.path.join(HERE, "..", "..", ".."), "tools"))
from gen_ui import (Obj, obj, dump_json, entry, component_definition, button_data, knob_filmstrip_data, knob_overlay_data, overlay_component)  # noqa: E402
import bent_board  # noqa: E402
import bent_spec  # noqa: E402
import art         # noqa: E402
import face3d as F  # noqa: E402
import params as T  # noqa: E402
import stomp3d     # noqa: E402
import skin        # noqa: E402

CHASSIS = os.path.join(HERE, "chassis")
CHASSIS_MOVE = os.path.join(HERE, "chassis_move")
CH = None
FONT_SEMI = F.SEMI
VALUE_COL = (240, 242, 244)
SS = 4

PARAMS = T.NAMES
P = {n: i for i, n in enumerate(PARAMS)}
CHOICES, BOOLS, COLUMNS = T.CHOICES, T.BOOLS, T.COLUMNS

DEMO, DEMO_TEXT = T.DEFAULTS, T.TEXTS
DEMO2 = {"Volume": .62, "Mode": .5, "Amp": .5, "Mix": .85, "Sag": .92, "Decay": .8, "Drive": .86, "Level": .7, "Engage": 0, "Shape": 1, "Target": .25, "Sync": .5, "Env": .8,
         "Depth": .7, "Freeze": 1, "Bend": 1, "Width": .75}
DEMO2_TEXT = {"Volume": "-6.2 dB", "Mix": "85 %", "Sag": "92 %", "Decay": "9.8 s", "Drive": "86 %", "Level": "70 %", "Env": "+60 %", "Depth": "70 %", "Sync": "1/2", "Width": "150 %"}


def H(name):
    return "Parameter %d" % P[name]


def font(size):
    return ImageFont.truetype(FONT_SEMI, size)


# ------------------------------------------------------------------------------------------------------------------
# The 1-bit pictures: laid on the baked page at the screen's own pixels, so every cell is whole
# ------------------------------------------------------------------------------------------------------------------
def inner(ch, x0, y0, x1, y1, pad=3):
    """The largest upright screen rectangle inside a flat one."""
    a, b, c, d = ch.at(x0, y0), ch.at(x1, y0), ch.at(x1, y1), ch.at(x0, y1)
    l, t = int(math.ceil(max(a[0], d[0]))) + pad, int(math.ceil(max(a[1], b[1]))) + pad
    r, bot = int(min(b[0], c[0])) - pad, int(min(c[1], d[1])) - pad
    return l, t, r - l, bot - t


def ink_on(bg, mask, at, strength=.93, keep=()):
    """Print a mask in black on the page. The plate's own shading stays; keep = screen circles left alone (hardware)."""
    x, y = at
    part = bg.crop((x, y, x + mask.width, y + mask.height)).convert("RGB")
    dark = part.point(lambda v: int(v * (1 - strength)))
    m = mask.copy()
    d = ImageDraw.Draw(m)
    for cx, cy, r in keep:
        d.ellipse([cx - r - x, cy - r - y, cx + r - x, cy + r - y], fill=0)
    part.paste(dark, (0, 0), m)
    bg.paste(part, (x, y))


def pictures(bg):
    l, t, w, h = inner(CH, *F.LEFT)
    ink_on(bg, art.falls(w, h), (l, t))
    l, t, w, h = inner(CH, *F.RIGHT)
    fx, fy, fd = F.FOOT
    a, b = CH.at(fx, fy), CH.at(F.LED[0], F.LED[1])
    keep = [(a[0], a[1] + 1, fd / 2 + 5), (a[0], a[1] - 7, fd / 2 + 1), (b[0], b[1] - 2, 21)]
    ink_on(bg, art.crates(w, h), (l, t), keep=keep)


def tail_film():
    """The deck's window: a light screen, the tail on it, breaking up as Sag rises."""
    x, y, w, h = F.DIAL
    l, t, w, h = inner(CH, x, y, x + w, y + h, 1)
    frames = 33
    strip = Image.new("RGBA", (w, h * frames), F.PAPER + (255,))
    for f in range(frames):
        im = Image.new("RGBA", (w, h), F.PAPER + (255,))
        im.paste(F.INK + (255,), (8, 4), art.tail(w - 16, h - 8, f / (frames - 1)))
        ImageDraw.Draw(im).rectangle([0, 0, w - 1, h - 1], outline=F.INK + (255,), width=2)
        strip.paste(im, (0, f * h))
    return strip, [l, t, w, h]


def wave_film():
    x, y, w, h = F.MART
    l, t, w, h = inner(CH, x, y, x + w, y + h, 0)
    strip = Image.new("RGBA", (w, h * 4), (0, 0, 0, 0))
    for f in range(4):
        m = art.wave(w, h, f)
        im = Image.new("RGBA", (w, h), F.INK + (0,))
        im.putalpha(m.point(lambda v: v * 235 // 255))
        strip.paste(im, (0, f * h))
    return strip, [l, t, w, h]


# ------------------------------------------------------------------------------------------------------------------
# Layout tables (FLAT page positions; tools/face3d.py builds the 3D scenes from them)
# ------------------------------------------------------------------------------------------------------------------
def pill(size, pill_w, pill_h=34, text=None, track=.4):
    """A printed choice; the chosen one sits in a black pill (the touch area round it stays finger size)."""
    def draw(w, on):
        ink = (244, 245, 246) if on else F.INK
        im = Image.new("RGBA", (w["w"] * SS, w["h"] * SS), (F.INK if on else ink) + (0,))
        d = ImageDraw.Draw(im)
        cx, cy = im.width / 2, im.height / 2
        if on:
            d.rounded_rectangle([cx - pill_w * SS / 2, cy - pill_h * SS / 2, cx + pill_w * SS / 2, cy + pill_h * SS / 2], radius=4 * SS, fill=F.INK + (255,))
        f = ImageFont.truetype(FONT_SEMI, int(size * SS))
        x = cx - stomp3d.text_width(FONT_SEMI, int(size * SS), text, track * SS) / 2
        for c in text:
            d.text((x, cy + size * SS * .35), c, font=f, fill=ink + (255,), anchor="ls")
            x += f.getlength(c) + track * SS
        return im.resize((w["w"], w["h"]), Image.LANCZOS)
    return draw


class Table:
    """The deck controls of one page: knobs, printed choices and keys in columns."""

    def __init__(self, cols, rows, size):
        self.wg, self.cols, self.rows, self.size = [], cols, rows, size

    def knob(self, p, x, y):
        self.wg.append(dict(kind="knob", param=p, cx=x + F.KX, cy=y, wx=x + F.VX, wy=y + 15, size=self.size, style="deck", ww=F.WIN_W, wh=F.WIN_H,
                            label=p.upper(), label_at=(x + F.VX, y - 19)))

    def words(self, p, c, r, lines, size, gap=6):
        """Printed choices; lines = [[(word, cell width), ...], ...], one or two rows."""
        x, y, n = self.cols[c], self.rows[r], len(T.CHOICES[p])
        i = 0
        for k, line in enumerate(lines):
            left = x - sum(w for _, w in line) / 2
            top = y + 13 - 25 if len(lines) == 1 else y - 30 + 48 * k
            for t, w in line:
                self.wg.append(dict(kind="legend", param=p, idx=i, n=n, x=left, y=top, w=int(w), h=50 if len(lines) == 1 else 48, text=t, size=size, track=.4,
                                    draw_img=pill(size, int(w) - gap + 1, text=t), img="%s_%d" % (p.lower().replace(" ", "_"), i)))
                left += w
                i += 1
        self.wg[-1].update(label=p.upper(), label_at=(x, y - 28 if len(lines) == 1 else y - 43))

    def key(self, p, c, r, off, on, **more):
        x, y = self.cols[c], self.rows[r]
        self.wg.append(dict(kind="button", param=p, cx=x, cy=y + 13, w=132, h=48, sizes=[21], text=off, text_on=on, lit=(236, 238, 240), ink=(236, 238, 240), ink_on=F.INK,
                            off="key_%s_off.png" % p.lower(), on="key_%s_on.png" % p.lower(), pad=10, pad_y=10, pure=1.0, glow=.62, label=p.upper(), label_at=(x, y - 28), **more))


def face_widgets():
    t = Table(F.COLS, F.ROWS, F.DECK_KNOB)
    wg = t.wg
    for p, x, y, d in F.KNOBS:
        wg.append(dict(kind="knob", id="face " + p, param=p, cx=x, cy=y, wy=None, size=d, style="big" if p == "Mix" else "case"))
    for p, x, y, _ in F.TOGGLES:
        wg.append(dict(kind="lever", id="face " + p, param=p, cx=x, cy=y, pos=(.6, 0, -.6), s=.85, vert=True))
    wg.append(dict(kind="led", param="Engage", id="lamp Engage", cx=F.LED[0], cy=F.LED[1], r=10, strip="led_engage.png", frames=2, glow_box=50,
                   colors=[(255, 54, 34)], off=(168, 176, 182)))
    wg.append(dict(kind="stomp", id="stomp Engage", param="Engage", cx=F.FOOT[0], cy=F.FOOT[1], size=F.FOOT[2]))
    for c, col in enumerate(COLUMNS):
        for r, p in enumerate(col):
            if p == "Mode":
                t.words(p, c, r, [[("HALL", 54), ("SPRING", 72), ("LOFI", 52)]], 19)
            elif p == "Amp":
                t.words(p, c, r, [[("FLAT", 58), ("MURK", 62), ("RAW", 56)]], 19.5)
            else:
                t.knob(p, F.COLS[c], F.ROWS[r])
    return wg


def move_widgets():
    t = Table(F.MCOLS, F.MROWS, 66)
    for c, col in enumerate(T.MOVE):
        for r, p in enumerate(col):
            x, y = F.MCOLS[c], F.MROWS[r]
            if p == "Shape":
                t.words(p, c, r, [[("SINE", 92), ("TRI", 92)], [("SQUARE", 92), ("RANDOM", 92)]], 20, 10)
            elif p == "Target":
                t.words(p, c, r, [[("SAG", 70), ("DRIVE", 80), ("MIX", 70)], [("DECAY", 100), ("TONE", 100)]], 20, 10)
            elif p == "Freeze":
                t.key(p, c, r, "FREEZE", "FROZEN")
            elif p == "Engage":
                t.key(p, c, r, "BYPASSED", "ENGAGED", id="move Engage")
            else:
                t.knob(p, x, y)
    return t.wg


def toggle_steps():
    """One tap on a three-way switch: one touch area per choice, stacked; only the one of the present choice is there."""
    out = []
    for p, x, y, _ in F.TOGGLES:
        for i in range(3):
            out.append(dict(kind="next", param=p, idx=i, n=3, box=CH.rect(x - 24, y - 36, 64, 64)))
    return out


# ------------------------------------------------------------------------------------------------------------------
# TUI
# ------------------------------------------------------------------------------------------------------------------
R = "%d %d %d %d"
BGC = "ff5e4330"                                       # the desk's brown, so a late picture never flashes grey


def film_image(image, frames):
    return obj(("version", 2), ("imageType", "FilmStrip"), ("colour", "0"), ("image", image), ("numFrames", frames), ("handleName", "Data"))


def no_repeats(definitions, names):
    """A component name used twice (also on another page) shows stray values on the MPC: stop."""
    for what, got in (("component definition", definitions), ("control", names)):
        twice = sorted({n for n in got if got.count(n) > 1})
        if twice:
            sys.exit("make_skin: %s name used twice: %s" % (what, ", ".join(twice)))


def page_children(face, extra, prefix=""):
    children = []
    for w in extra:
        if w["kind"] == "film":
            children.append(entry(w["name"], "Image", film_image(w["strip"], w["frames"]), R % tuple(w["box"]), "No", "Hide", "Always", remap=[("Data", H(w["param"]))]))
    order = {"led": 0, "lever": 1, "knob": 1, "legend": 2, "button": 3, "stomp": 4}
    for w in sorted(face, key=lambda w_: order[w_["kind"]]):
        remap = [("Data", H(w["param"]))]
        if w["kind"] == "legend":
            children.append(entry("%s%s %d" % (prefix, w["param"], w["idx"]), "Button", button_data(w["img"] + "_on.png", w["img"] + "_off.png", w["idx"], w["n"]),
                                  R % (w["x"], w["y"], w["w"], w["h"]), "No", "Hide", "Always", remap=remap))
        elif w["kind"] == "lever":                         # the switch's picture; its touch areas come last
            children.append(entry(w["id"], "Image", film_image(w["strip"], w["frames"]), R % tuple(w["box"]), "No", "Hide", "Always", remap=remap))
        else:
            children.append(skin.entry_for(w, H, remap))
    for w in extra:
        if w["kind"] == "next":
            children.append(entry("%s next %d" % (w["param"], w["idx"]), "Button", button_data("clear.png", "clear.png", (w["idx"] + 1) % w["n"], w["n"]), R % tuple(w["box"]),
                                  "No", "Hide", "Always", remap=[("Data", H(w["param"]))], invalidating=["IndexedEnabling/%d/%d/%s" % (w["idx"], w["n"], H(w["param"]))]))
    return children


def frames_of(face, columns, ch):
    parts = [w for w in face if not str(w.get("id", "")).startswith(("face", "stomp", "lamp"))]
    return [skin.qrect(parts, c, pad=2, ch=ch) for c in columns]


def build_tui(pages, cell_defs):
    """pages: [(tab name, children, background, Q-Link frames)]; BENT is added here from the shared board."""
    defs = list(cell_defs.items())
    defs.append(("knob overlay", overlay_component("KnobOverlay", knob_overlay_data(False), BGC)))
    bdefs, bchildren, brects = bent_board.tui_page(bent_spec.SPEC, H)
    defs.extend(bdefs.items())
    pages = pages + [("BENT", bchildren, "bg_bent.png", brects)]
    tabs = [obj(("version", 1), ("tabName", name), ("fnKeyIndex", i), ("fnKeySubIndex", 0),
                ("componentDefinition", component_definition([], children, "ff120f0c" if name == "BENT" else BGC, bg_image=bg)), ("qlinkBoundsData", rects))
            for i, (name, children, bg, rects) in enumerate(pages)]
    replacements = [obj(("key", H(n)), ("value", list(c))) for n, c in CHOICES.items()]
    replacements += [obj(("key", H(n)), ("value", ["Off", "On"])) for n in BOOLS]
    no_repeats([k for k, _ in defs], [dict(dict(c)["componentData"])["name"] for p in pages for c in p[1]])
    page = obj(("version", 1),
               ("componentDefinitions", obj(("version", 2), ("importFiles", []),
                                            ("localComponentDefinitions", [obj(("key", k), ("value", v)) for k, v in defs]))),
               ("replacementStrings", replacements), ("info", obj(("version", 1), ("type", "CompleteDescription"))), ("tabs", tabs))
    return obj(("pageData", page))


def build_qlinks():
    def qmap(cols):
        m = {}
        for c, params in enumerate(cols):
            for r, p in enumerate(params):
                m[13 + c - 4 * r] = P[p]
        return Obj(("Q-Link %d" % q, m.get(q, -1)) for q in range(1, 17))

    pages = (COLUMNS, T.MOVE, bent_spec.qlink_columns(bent_spec.SPEC))
    entries = [obj(("Tab", i + 1), ("SubTab", 1), ("Bank Direction", "Column"), ("Q-Links", qmap(c))) for i, c in enumerate(pages)]
    return obj(("version", 4), ("info", obj(("version", 1), ("type", "CompleteDescription"))),
               ("Screen Mode Q-Links", obj(("version", 4), ("map", entries))), ("Program Mode Q-Links", qmap(COLUMNS)))


# ------------------------------------------------------------------------------------------------------------------
def render_preview(bg, face, extra, assets, rects=(), demo=None, texts=None):
    norm = lambda p: float((demo or {}).get(p, DEMO.get(p, 0)))  # noqa: E731
    text = {**DEMO_TEXT, **(texts or {})}
    im = bg.convert("RGBA")
    for w in extra:
        if w["kind"] == "film":
            im.alpha_composite(stomp3d.frame(assets[w["strip"]], int(round(norm(w["param"]) * (w["frames"] - 1))), w["frames"]), tuple(w["box"][:2]))
    for w in face:
        if w["kind"] == "legend":
            on = int(round(norm(w["param"]) * (w["n"] - 1))) == w["idx"]
            im.alpha_composite(assets[w["img"] + ("_on.png" if on else "_off.png")], (w["x"], w["y"]))
        else:
            skin.preview(im, w, assets, norm, text.get(w["param"], ""), font(21), VALUE_COL)
    for q in rects:
        x, y, w_, h = map(int, q.split())
        ImageDraw.Draw(im).rounded_rectangle([x, y, x + w_, y + h], radius=10, outline=(255, 162, 26, 255), width=3)
    return im


def check_params(params_json):
    with open(params_json, encoding="utf-8") as f:
        params = json.load(f)["params"]
    names = [p["name"] for p in params]
    if names != PARAMS:
        sys.exit("make_skin: the plugin's parameters are %s, the skin expects %s" % (names, PARAMS))
    for p in params:
        if p["name"] in CHOICES and p.get("choices") and p["choices"] != CHOICES[p["name"]]:
            sys.exit("make_skin: choices of %s differ: %s" % (p["name"], p["choices"]))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("params")
    ap.add_argument("out")
    ap.add_argument("--preview")
    ap.add_argument("--scene", help="only write the 3D scene for tools/stomp3d/bake.py into this folder")
    ap.add_argument("--page", choices=["move"])
    a = ap.parse_args()
    check_params(a.params)
    if a.scene:
        # the bake's legibility gate reads the choices as words (width, size, neighbours), not as pictures
        widgets = move_widgets() if a.page == "move" else face_widgets()
        widgets = [{k: v for k, v in w.items() if k != "draw_img"} for w in widgets]
        (F.build_move if a.page == "move" else F.build)(widgets).export(a.scene)
        return
    global CH
    if os.path.isdir(a.out):
        shutil.rmtree(a.out)
    os.makedirs(a.out)
    assets = {}

    def save(name, im):
        assets[name] = im
        im.save(os.path.join(a.out, name), optimize=True)

    line = dict(color=(250, 251, 252), edge=(0, 0, 0, 0))
    pointers = {"case": dict(line, width=5.6), "big": dict(line, width=6.6), "deck": dict(line, width=4.2)}
    pages, cell_defs = {}, {}
    for key, chassis, table in (("pedal", CHASSIS, face_widgets), ("move", CHASSIS_MOVE, move_widgets)):
        CH = stomp3d.Chassis(chassis)
        face = skin.place(CH, table())
        if key == "move":                                  # the two pages have their own cameras: their own pointer strips
            for w in face:
                if w["kind"] == "knob":
                    w["strip"] = "ptr_move_%d.png" % w["size"]
        bg = CH.background().convert("RGBA")
        if key == "pedal":
            pictures(bg)
            film, box = tail_film()
            extra = [dict(kind="film", name="tail picture", param="Sag", box=box, strip="tail.png", frames=33, film=film)] + toggle_steps()
        else:
            film, box = wave_film()
            extra = [dict(kind="film", name="shape picture", param="Shape", box=box, strip="wave.png", frames=4, film=film)]
        skin.save_parts(CH, face, save, pointers, FONT_SEMI)
        for w in extra:
            if "film" in w:
                save(w["strip"], w["film"])
        bg.convert("RGB").save(os.path.join(a.out, "bg_%s.png" % key), optimize=True)
        cell_defs.update(skin.defs([w for w in face if w["kind"] != "lever"], VALUE_COL, height=25.0))
        pages[key] = (face, extra, bg, CH)
    bg_bent = bent_board.render_page(bent_spec.SPEC)
    bg_bent.save(os.path.join(a.out, "bg_bent.png"), optimize=True)
    for n, im in bent_board.make_assets(bent_spec.SPEC).items():
        save(n, im)

    pf, pe, pbg, pch = pages["pedal"]
    mf, me, mbg, mch = pages["move"]
    prects = frames_of(pf, COLUMNS, pch)
    mrects = frames_of(mf, T.MOVE, mch)
    tui = build_tui([("PEDAL", page_children(pf, pe), "bg_pedal.png", prects), ("MOVE", page_children(mf, me, "move "), "bg_move.png", mrects)], cell_defs)
    for name, data in (("TUI.json", tui), ("Q-Links.json", build_qlinks())):
        with open(os.path.join(a.out, name), "w", encoding="utf-8", newline="\n") as f:
            f.write(dump_json(data) + "\n")

    if a.preview:
        if os.path.isdir(a.preview):
            shutil.rmtree(a.preview)
        os.makedirs(a.preview)
        bent = lambda: bent_board.page_with_widgets(bg_bent, bent_spec.SPEC, assets, bent_spec.DEMO)  # noqa: E731
        for name, im in (("PEDAL (clean)", render_preview(pbg, pf, pe, assets)), ("PEDAL (Q-Links)", render_preview(pbg, pf, pe, assets, prects)),
                         ("PEDAL (played)", render_preview(pbg, pf, pe, assets, (), DEMO2, DEMO2_TEXT)), ("MOVE", render_preview(mbg, mf, me, assets)),
                         ("MOVE (Q-Links)", render_preview(mbg, mf, me, assets, mrects, DEMO2, DEMO2_TEXT)), ("BENT", bent())):
            im.convert("RGB").save(os.path.join(a.preview, "Cascadez - %s.png" % name))
    total = sum(os.path.getsize(os.path.join(a.out, n)) for n in os.listdir(a.out))
    print("make_skin: %d files, %.1f KB" % (len(os.listdir(a.out)), total / 1024))


if __name__ == "__main__":
    main()
