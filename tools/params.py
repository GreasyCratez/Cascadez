#!/usr/bin/env python3
"""params.py - Cascadez's parameters for the skin (order, names, defaults, demo texts; src/Cascadez.cpp is the master and
make_skin.py compares). For standalone skin previews this file writes build/params.json, which the SDK's build would
otherwise get from the plugin.

    python tools/params.py [out.json]
Order and ids are permanent once released. MIT, (c) 2026 GreasyCratez.
"""
import json
import math
import os
import sys

NAME, UID = "Cascadez", "Cscz"


def lin(lo, hi, v):
    return (v - lo) / (hi - lo)


def log(lo, hi, v):
    return math.log(v / lo) / math.log(hi / lo)


def num(id, name, lo, hi, default, unit, text, curve=lin, whole=True):
    return dict(id=id, name=name, label=unit, display=text, default=round(curve(lo, hi, default), 6), kind="int" if whole else "float", choices=[], min=lo, max=hi)


def pick(id, name, choices, default=0, kind="choice"):
    return dict(id=id, name=name, label="", display=choices[default], default=round(default / (len(choices) - 1), 6), kind=kind, choices=list(choices))


def pct(id, name, default, lo=0, hi=100):
    return num(id, name, lo, hi, default, "", "%d %%" % default)


PARAMS = [
    num("volume", "Volume", -36, 12, 0, "", "0.0 dB", whole=False),
    pick("mode", "Mode", ("Hall", "Spring", "Lofi")),
    pick("amp", "Amp", ("Flat", "Murk", "Raw")),
    pct("mix", "Mix", 42), pct("sag", "Sag", 48), num("decay", "Decay", 0, 100, 56, "", "3.2 s"), pct("drive", "Drive", 55), pct("level", "Level", 42),
    pick("engage", "Engage", ("Off", "On"), 1, "bool"),
    num("pre", "Pre-delay", 0, 250, 18, "", "18 ms"),
    pct("tone", "Tone", 58), pct("keep", "Low Keep", 45), pct("duck", "Duck", 20),
    num("rate", "Rate", .02, 20, .35, "", "0.35 Hz", log, whole=False),
    pct("depth", "Depth", 0),
    pick("shape", "Shape", ("Sine", "Tri", "Square", "Random")),
    pick("target", "Target", ("Sag", "Drive", "Mix", "Decay", "Tone")),
    num("env", "Env", -100, 100, 0, "", "0 %"),
    num("attack", "Attack", 1, 500, 12, "", "12 ms", log, whole=False),
    num("release", "Release", 20, 2000, 260, "", "260 ms", log, whole=False),
    pick("sync", "Sync", ("Free", "2 Bars", "1 Bar", "1/2", "1/4", "1/8", "1/16")),
    pick("freeze", "Freeze", ("Off", "On"), 0, "bool"),
    pct("width", "Width", 110, 0, 200), pct("drift", "Drift", 40),
    pct("b_battery", "Battery", 0), pct("b_kick", "Kick", 0), pct("b_clock", "Clock", 0), pct("b_loop", "Loop", 0), pct("b_bias", "Bias", 0), pct("b_relay", "Relay", 0),
    pick("b_tail", "Tail", ("Fwd", "Chop", "Rev")),
    pick("b_bend", "Bend", ("Off", "On"), 0, "bool"),
]
NAMES = [p["name"] for p in PARAMS]
CHOICES = {p["name"]: p["choices"] for p in PARAMS if p["kind"] == "choice"}
BOOLS = [p["name"] for p in PARAMS if p["kind"] == "bool"]
DEFAULTS = {p["name"]: p["default"] for p in PARAMS}
TEXTS = {p["name"]: p["display"] for p in PARAMS}

# the Q-Link columns, top to bottom: PEDAL, MOVE (BENT's come from bent_spec)
COLUMNS = [["Decay", "Level", "Pre-delay", "Mode"], ["Drive", "Sag", "Tone", "Low Keep"], ["Mix", "Duck", "Volume", "Amp"]]
MOVE = [["Rate", "Depth", "Sync", "Shape"], ["Env", "Attack", "Release", "Target"], ["Width", "Drift", "Freeze", "Engage"]]
BENT = [["Battery", "Kick", "Clock", "Loop"], ["Bias", "Relay", "Tail", "Bend"]]


def write(path):
    keys = ("index", "id", "name", "label", "display", "default", "automatable", "kind", "choices", "min", "max")
    rows = []
    for i, p in enumerate(PARAMS):
        p = dict(p, index=i, automatable=True)
        rows.append({k: p[k] for k in keys if k in p and not (k in ("min", "max") and p["kind"] == "float")})
    data = dict(name=NAME, vendor="GreasyCratez", uid=UID, uidInt=int.from_bytes(UID.encode(), "big"), version=1, isInstrument=False, numInputs=2, numOutputs=2,
                numPrograms=0, mpe=False, programs=[], params=rows)
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(data, f, indent=2)
        f.write("\n")


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "build", "params.json")
    write(out)
    print("params: %d written to %s" % (len(PARAMS), out))
