"""art.py - Cascadez's pictures, drawn by code in one medium: 1-bit ordered dither. Every picture is made at the size it has
on the screen, one dither cell = a whole number of screen pixels, so it cannot shimmer.

  falls(w, h)        the cascade: water off a black cliff, records going over with it
  crates(w, h)       the same water breaking over record crates
  tail(w, h, sag)    a reverb tail that breaks into dust as the supply sags (the deck's picture)
  wave(w, h, shape)  the modulation's shape as a poured field (the MOVE page)

Each returns an "L" mask: 255 = ink. MIT, (c) 2026 GreasyCratez.
"""
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

_B = np.array([[0, 2], [3, 1]])
for _ in range(2):
    _B = np.block([[4 * _B, 4 * _B + 2], [4 * _B + 3, 4 * _B + 1]])
BAYER = (_B + .5) / 64.0


def dither(tone, cell, w, h):
    """tone: array (rows, cols) in cells, 1 = black. -> "L" mask of w x h pixels, cells of cell x cell."""
    r, c = tone.shape
    t = BAYER[np.arange(r)[:, None] % 8, np.arange(c)[None, :] % 8]
    bits = (tone > t).astype(np.uint8) * 255
    im = Image.fromarray(bits).resize((c * cell, r * cell), Image.NEAREST)
    out = Image.new("L", (w, h), 0)
    out.paste(im, (0, 0))
    return out


def noise(rows, cols, sx, sy, seed, octaves=4):
    """Smooth value noise 0..1; sx, sy = the size of the biggest blob in cells."""
    rng = np.random.default_rng(seed)
    out, amp, tot = np.zeros((rows, cols), np.float32), 1.0, 0.0
    for o in range(octaves):
        gx, gy = max(2, int(cols / max(1, sx / 2 ** o)) + 2), max(2, int(rows / max(1, sy / 2 ** o)) + 2)
        g = Image.fromarray((rng.random((gy, gx)) * 255).astype(np.uint8)).resize((cols, rows), Image.BICUBIC)
        out += np.asarray(g, np.float32) / 255 * amp
        tot += amp
        amp *= .55
    return out / tot


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def disc(xx, yy, cx, cy, r):
    return (xx - cx) ** 2 + (yy - cy) ** 2 < r * r


def record(tone, xx, yy, cx, cy, r):
    """A round record, face on: white edge, black disc, one groove, a white label with its hole, a slim glint."""
    d = np.hypot(xx - cx, yy - cy)
    a = np.arctan2(yy - cy, xx - cx)
    tone[d < r + 2.2] = .0
    tone[d < r] = 1.0
    tone[(np.abs(d - r * .70) < .6)] = .25
    glint = (np.abs(np.angle(np.exp(1j * (a + 2.3)))) < .28) & (d > r * .46) & (d < r * .90)
    tone[glint] = .0
    tone[d < r * .38] = .0
    tone[d < max(1.4, r * .09)] = 1.0


def puffs(xx, yy, circles, wob):
    """A calm white cloud of foam: the union of a few circles, its edge stirred a little."""
    m = np.zeros(xx.shape, bool)
    for cx, cy, r in circles:
        m |= np.hypot(xx - cx, yy - cy) < r + wob
    return m


def cloud(tone, xx, yy, wob, x, y, r):
    """One calm head of foam: white above, a soft dither on its underside, a black edge round it."""
    d = np.hypot(xx - x, yy - y) - wob
    under = np.hypot(xx - x + r * .16, yy - y + r * .30) - wob
    tone[(d >= r) & (d < r + 1.8)] = 1.0
    tone[d < r] = .0
    shade = (d < r) & (under > r * .82)
    tone[shade] = (.55 * smooth(r * .82, r * 1.2, under))[shade]


def falls(w, h, cell=2):
    """Three records going over a fall: flat black rock, one white sheet of water, a dithered dark gorge behind."""
    cols, rows = w // cell, h // cell
    yy, xx = np.mgrid[0:rows, 0:cols].astype(np.float32)
    u, v = xx / cols, yy / rows
    wob = (noise(rows, cols, 9, 9, 12) - .5) * 4.0
    w1 = wob / cols
    # the gorge behind: an even dark dither, a little lighter low down; a pale sky over a ragged far ridge
    ridge = .16 + .07 * np.sin(u * 11 + 1.0) * np.sin(u * 4.3) + w1 * .6
    tone = np.where(v < ridge, .0, .80 - .22 * smooth(.2, 1.0, v))
    # the water: one white sheet from the river, over the lip, spreading as it falls
    t = np.clip((v - .24) / .76, 0, 1)
    left = .20 + .07 * np.sqrt(t) + w1 * .5
    right = .30 + .50 * np.sqrt(t) + w1
    water = (v > .22 + w1 * .5) & (u < right) & (u > np.where(v < .31, -1.0, left))
    tone = np.where(water, .0, tone)
    across = (u - left) / np.maximum(right - left, .01)
    tone = np.where(water & (v > .30), .40 * smooth(.55, 1.0, across), tone)
    for k in (.22, .50, .78):
        line = left + (right - left) * k
        tone[water & (np.abs(u - line) < .9 / cols) & (v > .34) & (np.sin(yy * .22 + k * 17) > -.35)] = 1.0
    tone[water & (right - u < 1.6 / cols) & (v > .27)] = 1.0
    # the rock under the lip: solid black, two lit ledges
    rock = (u < left) & (v >= .31 + w1 * .4)
    tone = np.where(rock, 1.0, tone)
    face = Image.new("L", (cols, rows), 0)
    fd = ImageDraw.Draw(face)
    for pts, shade in (([(.0, .34), (.13, .36), (.09, .52), (.0, .55)], 140), ([(.13, .36), (.21, .34), (.18, .62), (.12, .50)], 90),
                       ([(.02, .60), (.11, .57), (.16, .80), (.03, .84)], 120), ([(.16, .68), (.24, .64), (.26, .90), (.19, .86)], 80)):
        fd.polygon([(x * cols, y * rows) for x, y in pts], fill=shade)
    lit = np.asarray(face, np.float32) / 255
    tone = np.where(rock & (lit > 0), 1.0 - lit * .75, tone)
    # foam at the foot: round heads, one before the other, each shaded underneath
    for a, b, r in ((.05, .99, .22), (.22, 1.01, .21), (.38, 1.08, .27), (.56, .99, .20), (.99, 1.02, .24), (.71, 1.08, .25)):
        cloud(tone, xx, yy, wob, cols * a, rows * b, rows * r)
    # three records going over, bigger as they near; the lines over each say which way
    for cx, cy, r in ((.37, .23, .135), (.55, .49, .190), (.80, .72, .235)):
        x, y, rr = cx * cols, cy * rows, r * rows
        for dx, ln in ((-.62, .75), (0.0, 1.05), (.62, .60)):
            sx = x + dx * rr - .28 * rr
            y1 = y - rr * (.95 if dx == 0 else .72) - 3
            y0 = y1 - ln * rr
            sl = (yy > y0) & (yy < y1) & (np.abs(xx - (sx - (y1 - yy) * .42)) < 1.6)
            tone[sl] = .0
            tone[sl & (np.abs(xx - (sx - (y1 - yy) * .42)) < .8)] = 1.0
        record(tone, xx, yy, x, y, rr)
    return dither(tone, cell, w, h)


def crates(w, h, cell=2):
    """The same water below: two crates of records riding it, big white foam, calm where the lamp and the switch stand."""
    cols, rows = w // cell, h // cell
    yy, xx = np.mgrid[0:rows, 0:cols].astype(np.float32)
    wob = (noise(rows, cols, 9, 9, 22) - .5) * 3.0
    tone = np.full((rows, cols), .80, np.float32) - .25 * smooth(.0, 1.0, yy / rows)

    for a, b, r in ((.20, .16, .20), (.64, .14, .18), (.03, .80, .36), (.11, .45, .36), (.95, .24, .30), (.93, .86, .34), (.76, .52, .50)):
        cloud(tone, xx, yy, wob, cols * a, rows * b, rows * r)         # the big ones stand behind the lamp and the switch
    im = Image.fromarray((tone * 255).astype(np.uint8))

    def crate(cx, cy, cw, ch, tilt):
        pad = int(max(cw, ch) * 1.3)
        c, m = Image.new("L", (pad * 2, pad * 2), 0), Image.new("L", (pad * 2, pad * 2), 0)
        dc, dm = ImageDraw.Draw(c), ImageDraw.Draw(m)
        cw, ch = int(cw), int(ch)
        x0, y0 = pad - cw // 2, pad - ch // 2
        r = int(cw * .40)                                               # one record standing high out of it
        rx, ry = x0 + int(cw * .56), y0 - int(r * .36)
        dm.ellipse([rx - r - 2, ry - r - 2, rx + r + 2, ry + r + 2], fill=255)
        for k, fill in ((r + 2, 0), (r, 255), (int(r * .72), 0), (int(r * .72) - 1, 255), (int(r * .28), 0), (1, 255)):
            dc.ellipse([rx - k, ry - k, rx + k, ry + k], fill=fill)
        dm.rectangle([x0 - 2, y0 - 2, x0 + cw + 2, y0 + ch + 2], fill=255)
        dc.rectangle([x0 - 2, y0 - 2, x0 + cw + 2, y0 + ch + 2], fill=0)
        dc.rectangle([x0, y0, x0 + cw, y0 + ch], fill=255)
        sw = (cw - 3) // 3
        for k in range(3):                                              # the slots of a crate
            sx = x0 + 3 + k * sw
            dc.rectangle([sx, y0 + 5, sx + sw - 4, y0 + ch - 4], fill=0)
        dc.rectangle([x0 - 2, y0 + ch // 2 + 1, x0 + cw + 2, y0 + ch // 2 + 3], fill=255)
        c, m = c.rotate(tilt, Image.NEAREST), m.rotate(tilt, Image.NEAREST)
        im.paste(0, (int(cx - pad), int(cy - pad)), m.filter(ImageFilter.MaxFilter(5)))
        im.paste(c, (int(cx - pad), int(cy - pad)), m)

    crate(cols * .33, rows * .64, cols * .21, rows * .42, 9)
    crate(cols * .54, rows * .77, cols * .19, rows * .40, -12)
    tone = np.asarray(im, np.float32) / 255
    for a, b, r in ((.24, 1.12, .26), (.60, 1.16, .28), (.42, 1.14, .27)):
        cloud(tone, xx, yy, wob, cols * a, rows * b, rows * r)
    return dither(tone, cell, w, h)


def tail(w, h, sag, cell=2):
    """A struck note ringing out, left to right. sag = 0: one smooth tail; sag = 1: it breaks up into dust."""
    cols, rows = w // cell, h // cell
    yy, xx = np.mgrid[0:rows, 0:cols].astype(np.float32)
    x = xx / cols
    mid = rows / 2 - .5
    env = np.exp(-x * 2.3) * (rows * .47)
    ripple = .74 + .26 * np.abs(np.sin(xx * .42) * np.sin(xx * .117 + 1.3))
    half = env * ripple
    d = np.abs(yy - mid)
    body = (d <= half).astype(np.float32) * (.55 + .45 * smooth(.3, 1.0, 1 - d / np.maximum(half, 1)))
    # where it starts to break, and how much is left standing
    start = 1.05 - .95 * sag
    broke = smooth(start - .10, start + .22, x)
    rng = np.random.default_rng(31)
    holes = noise(rows, cols, 4, 9, 32, 3)
    kept = (holes > .30 + .42 * broke * (.4 + .6 * sag)).astype(np.float32)
    gate = (np.sin(xx * .23) + np.sin(xx * .071 + 2) * .8 > -.3 + 1.9 * sag * broke).astype(np.float32)
    body = body * (1 - broke * (1 - kept * gate))
    # the dust it throws off
    dust = rng.random((rows, cols)) < (.20 * sag * broke * np.exp(-d / (rows * .26)) * np.exp(-x * .9))
    tone = np.clip(body + dust, 0, 1)
    tone[int(mid), :] = np.maximum(tone[int(mid), :], (rng.random(cols) < .5) * 1.0)
    return dither(tone, cell, w, h)


def wave(w, h, shape, cell=3):
    """0 sine, 1 triangle, 2 square, 3 random: the shape as the top of a poured field."""
    cols, rows = w // cell, h // cell
    yy, xx = np.mgrid[0:rows, 0:cols].astype(np.float32)
    p = xx / cols * 2.0
    if shape == 0:
        v = np.sin(p * 2 * np.pi)
    elif shape == 1:
        v = 2 * np.abs(2 * np.mod(p + .25, 1) - 1) - 1
        v = -v
    elif shape == 2:
        v = np.where(np.mod(p, 1) < .5, 1.0, -1.0)
    else:
        rng = np.random.default_rng(3)
        k = rng.uniform(-1, 1, 12)
        k[1], k[2], k[5] = .9, -.7, 1.0
        v = k[np.clip((p * 5).astype(int), 0, 11)]
    surf = rows * (.46 - .28 * v)
    depth = (yy - surf) / rows
    tone = np.where(depth > 0, np.clip(1.0 - depth * 1.9, .07, 1.0), 0.0)
    tone[(depth > 0) & (depth < 3.0 / rows)] = 1.0
    streak = noise(rows, cols, 2.4, 20, 41, 3)
    tone = tone * np.where((depth > .06) & (streak > .58), .25, 1.0)
    rng = np.random.default_rng(42)
    spray = rng.random((rows, cols)) < .10 * np.exp(-np.abs(depth + .05) * 18) * (depth < 0)
    tone = np.clip(tone + spray, 0, 1)
    return dither(tone, cell, w, h)
