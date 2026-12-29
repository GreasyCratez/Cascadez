"""bent_spec.py - Cascadez's BENT page: what goes on its board (drawn by tools/bent_board.py, the family's shared board;
this file only says what is on this plugin's board).

A cold white solder mask with black print, like the pedal. In the middle the spring tank, under it the flat battery; a crow
sits on the top edge. The bends:
  BATTERY  the supply browns out            -> the fuzz chokes and the level droops
  KICK     the tank is loose in the box     -> loud hits set the springs crashing
  CLOCK    the clock leaks                  -> a whine rides on the tail, the lo-fi line slows
  LOOP     the fuzz wired back to the tank  -> it feeds itself
  BIAS     one half biased wrong            -> the two sides splutter differently
  RELAY    a tired relay                    -> the fuzz drops in and out
  TAIL     FWD / CHOP / REV                 -> what happens to the tail
  BEND     the toggle that switches all of it in (down = the stock pedal)
REV GC-175.

Q-Links in COLUMNS (the house direction): the shared bent_board.py draws two rows of four panels, so this file registers a
two-column layout at run time; bent_board.py stays byte-identical.
"""
from PIL import Image, ImageDraw, ImageFont

import bent_board as bb

# ---- cold white mask, black print ------------------------------------------------------------------------------------
BLACK = (16, 17, 20)
bb.MASKS["frost"] = dict(sub=(180, 185, 190), pour=(218, 221, 224), hi=(196, 200, 205), hi2=(236, 238, 240), hatch=(96, 100, 108),
                         panel=(236, 238, 240), line=(20, 21, 24), dim=(60, 63, 70), edge=(120, 124, 130), bevel=(244, 246, 248))
bb.SILK = BLACK
bb.PAINT = BLACK
bb.NAME_COL = (34, 36, 42)
bb.VALUE_COL = (14, 15, 18)
_silk = bb.silk_text


def _silk_text(d, xy, text, size=15, fill=BLACK, bold=False, anchor="la"):
    _silk(d, xy, text, size, fill, bold, anchor)


bb.silk_text = _silk_text

# ---- the crow ---------------------------------------------------------------------------------------------------------
_mascot = bb.mascot_mask


def _mascot_mask(kind, x, y, s=1.0):
    if kind != "crow":
        return _mascot(kind, x, y, s)
    m = Image.new("L", (bb.W * bb.K, bb.H * bb.K), 0)
    d = ImageDraw.Draw(m)
    at = lambda px, py: (bb.P(x + px * s), bb.P(y + py * s))  # noqa: E731
    poly = lambda pts, fill=255: d.polygon([at(*p) for p in pts], fill=fill)  # noqa: E731
    oval = lambda cx, cy, rx, ry, fill=255: d.ellipse([at(cx - rx, cy - ry), at(cx + rx, cy + ry)], fill=fill)  # noqa: E731
    cur = lambda a, b, c, e: [tuple(q) for q in bb.bezier(a, b, c, e, 30)]  # noqa: E731
    # head, breast, back and tail in one outline, facing left
    poly(cur((34, 40), (38, 14), (74, 10), (84, 40)) + cur((84, 40), (112, 56), (130, 78), (140, 96)) + [(178, 132), (166, 134), (172, 146), (128, 118)]
         + cur((128, 118), (100, 134), (58, 126), (46, 92)) + cur((46, 92), (38, 74), (44, 58), (36, 50)))
    # the beak, open
    poly(cur((40, 26), (22, 24), (6, 30), (-8, 46)) + [(36, 42)])
    poly([(36, 45), (0, 54), (40, 53)])
    oval(52, 32, 6.5, 6.5, 0)
    oval(52, 32, 2.6, 2.6)
    # the wing's feathers, cut in
    for k in range(4):
        d.line([at(*p) for p in cur((66, 62 + 11 * k), (98, 62 + 9 * k), (122, 86 + 8 * k), (148 - 4 * k, 112 + 6 * k))], fill=0, width=int(bb.P(2.4 * s)))
    # legs on the edge of the tank
    for cx in (72, 102):
        d.line([at(cx, 118), at(cx - 4, 148)], fill=255, width=int(bb.P(4 * s)))
        for tx in (-15, -4, 8):
            d.line([at(cx - 4, 146), at(cx - 4 + tx, 156)], fill=255, width=int(bb.P(3.2 * s)))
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


_layout = bb.control_layout


def _control_layout(ctl, row, col):
    out = _layout(ctl, row, col)
    for wd in out:
        if wd["kind"] == "bseg":                                  # the shared board's 40 px segments: finger size
            wd.update(y=wd["y"] - 4, h=48)
    return out


bb.control_layout = _control_layout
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
TANK = (486, 210, 812, 372)
TRIM, CHIP = (806, 98), (505, 520)


def parts(d, lyr):
    _ = lyr
    x0, y0, x1, y1 = TANK
    d.rounded_rectangle([bb.P(x0), bb.P(y0), bb.P(x1), bb.P(y1)], radius=bb.P(10), fill=(150, 154, 160), outline=(70, 74, 80), width=bb.PW(2))
    d.rounded_rectangle([bb.P(x0 + 9), bb.P(y0 + 9), bb.P(x1 - 9), bb.P(y1 - 9)], radius=bb.P(6), fill=(46, 49, 56))
    for k in range(3):                                                              # the springs
        y = y0 + 40 + 41 * k
        pts = [(x0 + 40, y)] + [(x0 + 52 + 4.4 * i, y + (9 if i % 2 else -9)) for i in range(int((x1 - x0 - 104) / 4.4))] + [(x1 - 40, y)]
        d.line(bb.pts(pts), fill=(214, 218, 224), width=bb.PW(1.8), joint="curve")
        for px in (x0 + 30, x1 - 30):
            d.rectangle([bb.P(px - 13), bb.P(y - 10), bb.P(px + 13), bb.P(y + 10)], fill=(178, 182, 188), outline=(90, 94, 100), width=bb.PW(1.2))
    bb.battery_9v(d, 560, 424, 150, 80)
    bb.dip(d, CHIP[0], CHIP[1], 8, 92, 32, ("FUZZ", "GC-175"), socket=False, print_size=13)
    bb.crystal(d, 446, 420, "14.000")
    bb.trimpot(d, TRIM[0], TRIM[1], 28, 65)
    bb.silk_text(d, (786, 91), "BIAS", 13, anchor="ra")
    bb.film_box(d, 852, 384, 50, 26, "K1")
    bb.electrolytic(d, 868, 232, 22, "470u")
    bb.electrolytic(d, 868, 312, 22, "100u")


SPEC = dict(
    mask="frost",
    title="CASCADEZ",
    rev="REV GC-175",
    mascot=("crow", 582, 54, 0.98),
    seed=175,
    top=[
        dict(kind="knob", param="Battery", name="Battery", pad_dx=LPAD, to=(560, 464),
             path=[lpad(0), (364, lpad(0)[1]), (380, lpad(0)[1] + 16), (380, 376), (396, 392), (524, 392), (548, 416), (560, 464)]),
        dict(kind="knob", param="Kick", name="Kick", pad_dx=LPAD, to=(486, 292),
             path=[lpad(1), (364, lpad(1)[1]), (388, 292), (486, 292)]),
        dict(kind="knob", param="Clock", name="Clock", pad_dx=LPAD, to=(420, 420),
             path=[lpad(2), (366, lpad(2)[1]), (386, 420), (420, 420)]),
        dict(kind="knob", param="Loop", name="Loop", pad_dx=LPAD, to=(458, 520),
             path=[lpad(3), (366, lpad(3)[1]), (382, lpad(3)[1] - 16), (382, 536), (398, 520), (458, 520)]),
    ],
    bottom=[
        dict(kind="knob", param="Bias", name="Bias", pad_dx=RPAD, to=(806, 84),
             path=[rpad(0), (822, rpad(0)[1]), (806, rpad(0)[1] + 16), (806, 84)]),
        dict(kind="knob", param="Relay", name="Relay", pad_dx=RPAD, to=(877, 397),
             path=[rpad(1), (948, 381), (932, 397), (877, 397)]),
        dict(kind="seg", param="Tail", name="Tail", options=["Fwd", "Chop", "Rev"]),
        dict(kind="toggle", param="Bend", name="BEND"),
    ],
    traces=[
        [(486, 251), (452, 251), (440, 238), (440, 130), (470, 100), (520, 100)],    # the tank's pickups
        [(812, 251), (838, 251), (868, 221), (868, 200)],
        [(551, 520), (580, 520), (596, 504)],                                       # the fuzz off the supply
        [(812, 333), (836, 333), (868, 365), (868, 384)],
        [(806, 112), (806, 180), (782, 210)],
        [(472, 420), (505, 420), (525, 440), (560, 440)],
    ],
    vias=[(520, 100), (596, 504)],
    parts=parts,
    tape=[],
    wires=[((854, 408), (760, 380), (470, 446), (486, 333), (30, 31, 36))],
    leads=[],
    glue=[],
    kapton=[],
    sticker=(470, 62, 5),
    notes=[
        (724, 46, "caw!", 26, 6),
        (386, 256, "loose!", 18, -3),
        (388, 446, "leaks", 18, -2),
        (392, 556, "feeds itself", 19, -3),
        (846, 52, "one side only", 17, -3),
        (836, 428, "sticks", 18, -3),
        (718, 472, "flat", 20, -4),
    ],
    arrows=[],
    skulls=[(748, 540, 11)],
    stars=[(398, 176), (930, 560)],
    tag=(744, 500),
    legend=(560, 570),
)


def _after(img):
    """The shared board prints the toggle's name in white: print it again in black."""
    d = ImageDraw.Draw(img)
    x, y = _slot_box(1, 3)[:2]
    d.text((bb.P(x + 18), bb.P(y + 16)), "BEND", font=bb.sys_font("bahnschrift.ttf", 30), fill=BLACK)


SPEC["after"] = _after

PRODUCT = "Cascadez"
TABS = ["PEDAL", "MOVE", "BENT"]
ACTIVE = 2
DEMO = {"Battery": (0.35, "35 %"), "Kick": (0.2, "20 %"), "Clock": (0.15, "15 %"), "Loop": (0.0, "0 %"),
        "Bias": (0.6, "60 %"), "Relay": (0.45, "45 %"), "Tail": (0, ""), "Bend": (1, "")}
