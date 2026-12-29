"""Cascadez's PEDAL and MOVE pages as stomp3d scenes, in flat page positions: a cold white pedal printed in black, and a
deck in the same powder a shade darker, on the butcher-block desk. make_skin.py --scene exports them, tools/stomp3d/bake.py
bakes tools/chassis/ (and tools/chassis_move/). The face keeps the places and sizes of the pedal it is a study of; words,
pictures and letterforms are our own. MIT, (c) 2026 GreasyCratez.
"""
import math
import os
import sys

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "stomp3d"))
import stomp3d  # noqa: E402
import gc_mark  # noqa: E402
import skin     # noqa: E402

BOLD = os.path.join(HERE, "fonts", "TitilliumWeb-Bold.ttf")
BLACKF = os.path.join(HERE, "fonts", "TitilliumWeb-Black.ttf")
SEMI = os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf")

# ---- paint -------------------------------------------------------------------------------------------------------
WHITE = (206, 209, 212)             # the powder (the desk's lights lift it to cold white)
GREY = (168, 172, 176)              # the decks, a shade quieter
INK = (14, 15, 17)
GLASS = (10, 11, 12)
PAPER = (200, 204, 200)             # the deck's picture window

# ---- the pedal ------------------------------------------------------------------------------------------------------
PEDAL = (22, 44, 640, 540)
FRAME = (43, 70, 642, 379)                                   # the black rule round the upper two thirds
KNOBS = (("Volume", 117, 217, 90), ("Mix", 279, 214, 114), ("Sag", 423, 145, 90), ("Decay", 564, 145, 90), ("Drive", 423, 289, 90), ("Level", 564, 289, 90))
LABEL_Y = {"Volume": 280, "Mix": 309, "Sag": 209, "Decay": 209, "Drive": 353, "Level": 353}
TOGGLES = (("Mode", 189, 119, 158), ("Amp", 189, 314, 355))  # name, x, y, label y
SCALE_R = (62, 75)                                           # the double ring round Mix
LEFT = (43, 393, 336, 564)                                   # the coarse picture
TITLE = (350, 393, 642, 427)
MAKER = (350, 427, 642, 456)
RIGHT = (350, 456, 642, 564)                                 # the fine picture: lamp and switch stand in it
LED = (381, 507)
FOOT = (573, 512, 74)

# ---- the deck ----------------------------------------------------------------------------------------------------
DECK = (683, 14, 577, 600)
COLS = (779, 971, 1163)
RULES = (875, 1067)
ROWS = (215, 321, 427, 533)
HEAD_Y = 154
DECK_KNOB = 56
KX, VX = -52, 36
WIN_W, WIN_H = 98, 29
DIAL = (702, 31, 539, 92)

# ---- the MOVE page -----------------------------------------------------------------------------------------------
PANEL = (26, 14, 1228, 600)
MCOLS = (172, 418, 664)
MRULES = (295, 541, 787)
MART = (816, 84, 410, 390)                                    # the poured shape
MHEAD_Y = 62
MROWS = (150, 265, 380, 510)


def styles():
    black = dict(shape="scoop", skirt=(9, 9, 10), cap_color=(186, 189, 194), rough=.20, coat=.65, skirt_metal=0.0, cap_metal=1.0, cap_rough=.30, spin=.80,
                 conic=1, conic_dark=(112, 115, 122), conic_light=(250, 251, 253), flutes=8, line=1)
    return {"case": dict(black, height=.32, disc=.55, depth=.15), "big": dict(black, height=.36, disc=.57, depth=.17),
            "deck": dict(black, height=.25, disc=.57, depth=.16)}


def box(pr, r, w=2.4):
    x0, y0, x1, y1 = r
    pr.d.rectangle([x0, y0, x1, y1], outline=INK + (255,), width=w)


def _pedal(sc):
    pr = sc.print
    d = pr.d
    box(pr, FRAME)
    for r in (LEFT, TITLE, MAKER, RIGHT):
        box(pr, r)
    # the Mix scale: two rings and thirteen ticks across them, a gap at the foot
    _, cx, cy, _ = KNOBS[1]
    for r in SCALE_R:
        d.arc([cx - r, cy - r, cx + r, cy + r], 0, 360, fill=INK + (255,), width=1.8)
    for i in range(12):
        a = math.radians(30 * i)
        p = lambda r: (cx + r * math.sin(a), cy - r * math.cos(a))  # noqa: E731
        d.line([p(SCALE_R[0] - 8), p(SCALE_R[1])], fill=INK + (255,), width=1.8, caps=False)
    clean = dict(track=2.6, bold=.15)
    for name, x, y, _ in KNOBS:
        pr.text((x, LABEL_Y[name]), name.upper(), BOLD, 18.5, INK, **clean)
    for name, x, _, ly in TOGGLES:
        pr.text((x, ly), name.upper(), BOLD, 18.5, INK, **clean)
    # the title strip: the name set wide, edge to edge
    s = "CASCADEZ"
    x0, x1 = TITLE[0] + 16, TITLE[2] - 16
    step = (x1 - x0) / (len(s) - 1)
    for i, c in enumerate(s):
        pr.text((x0 + i * step, (TITLE[1] + TITLE[3]) / 2), c, BLACKF, 24, INK, track=0, check=False)
    pr.note(s, (x0 - 9, TITLE[1] + 7, x1 + 9, TITLE[3] - 7), 24, INK, wide=True)
    pr.mark(gc_mark, (MAKER[0] + MAKER[2]) / 2, (MAKER[1] + MAKER[3]) / 2 + .5, 68, INK)


def _deck(sc, widgets):
    pr = sc.print
    for x, t in zip(COLS, ("SPACE", "FUZZ", "OUT")):
        pr.text((x, HEAD_Y), t, BLACKF, 20, INK, track=4.0)
    for x in RULES:
        pr.d.line([(x, HEAD_Y - 12), (x, 596)], fill=INK, width=1.8)
    pr.d.line([(DECK[0] + 19, 136), (DECK[0] + DECK[2] - 19, 136)], fill=INK, width=2.2)
    for c in widgets:
        if c.get("label"):
            pr.text(c["label_at"], c["label"], BLACKF, 18.5, (0, 0, 0), track=1.4, bold=.3)


def build(widgets):
    sc = stomp3d.Scene(
        slabs=[dict(id="pedal", rect=list(PEDAL), height=.90, radius=26, color=WHITE, finish="powder", bevel=.08, collars=(146, 250)),
               dict(id="deck", rect=list(DECK), height=.40, radius=16, color=GREY, finish="powder", bevel=.07)],
        styles=styles(), camera=dict(zoom=.985, sy=-.010), lens_off=(150, 156, 160))
    _pedal(sc)
    _deck(sc, widgets)
    x, y, w, h = DIAL
    sc.screen(x + w / 2, y + h / 2, w, h, (34, 35, 37), bezel=6, height=.05, metal=.6, rough=.35, radius=9)
    skin.scene(sc, widgets, SEMI, window=GLASS, rim=(60, 62, 66), key=(32, 33, 36))
    return sc


def build_move(widgets):
    sc = stomp3d.Scene(slabs=[dict(id="panel", rect=list(PANEL), height=.42, radius=18, color=GREY, finish="powder", bevel=.07)],
                       styles=styles(), camera=dict(zoom=.985, sy=-.010), lens_off=(150, 156, 160))
    pr = sc.print
    for x, t in zip(MCOLS, ("MOTION", "FOLLOW", "TAIL")):
        pr.text((x, MHEAD_Y), t, BLACKF, 22, INK, track=4.0)
    for x in MRULES:
        pr.d.line([(x, 46), (x, 590)], fill=INK, width=2)
    pr.d.line([(48, 88), (MRULES[2] - 20, 88)], fill=INK, width=2.2)
    for c in widgets:
        if c.get("label"):
            pr.text(c["label_at"], c["label"], BLACKF, 19, (0, 0, 0), track=1.4, bold=.3)
    x, y, w, h = MART
    box(pr, (x - 8, y - 38, x + w + 8, y + h + 8))
    pr.d.line([(x - 8, y - 6), (x + w + 8, y - 6)], fill=INK, width=2.4)
    pr.text((x + 18, y - 22), "POUR", BLACKF, 20, INK, track=4, anchor="lm")
    pr.text((x + w - 18, y - 22), "SHAPE", BLACKF, 20, INK, track=4, anchor="rm")
    box(pr, (x - 8, 500, x + w + 8, 582))
    pr.mark(gc_mark, x + w / 2, 541, 150, INK)
    skin.scene(sc, widgets, SEMI, window=GLASS, rim=(60, 62, 66), key=(32, 33, 36))
    return sc
