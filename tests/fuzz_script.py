#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""CS-1X: a random session for the host build (tests/host.c script): keys, every button, every encoder, MIDI notes,
CCs (the knob CCs, the scene CC, learn), program changes (sounds and user slots), clock, start / stop, pressure,
bend. tests/fuzz.sh runs it under the address and undefined-behaviour sanitizers: a crash on the FM-1 is often an
index out of range that the host can show.
  tests/fuzz_script.py SEED MS > script.txt"""
import random, sys
seed, ms = int(sys.argv[1]), int(sys.argv[2])
r = random.Random(seed)
t, lines, clock = 50, ["40 btn 12"], 0
held = set()
while t < ms:
    k = r.random()
    if k < 0.18:   # a button: all 14, sometimes held (SAVE + a scene)
        b = r.randrange(14)
        if b == 9 and r.random() < 0.5:
            lines += [f"{t} down 9", f"{t + 5} btn {r.choice([4, 5])}", f"{t + 10} up 9"]
        else:
            lines.append(f"{t} btn {b}")
    elif k < 0.40:  # an encoder: SELECT ALGO KNOB1..4 PRESETS
        lines.append(f"{t} enc {r.randrange(7)} {r.choice([-20, -5, -1, 1, 1, 2, 5, 20, 64])}")
    elif k < 0.55:  # the keys
        mask = 0
        for _ in range(r.randrange(4)):
            mask |= 1 << r.randrange(27)
        lines.append(f"{t} keys {mask}")
    elif k < 0.72:  # MIDI notes
        n = r.randrange(128)
        if held and r.random() < 0.5:
            n = held.pop(); lines.append(f"{t} midi 0x80 {n} 0")
        else:
            held.add(n); lines.append(f"{t} midi 0x90 {n} {r.randrange(1, 128)}")
    elif k < 0.85:  # CCs: the knob ones, the scene CC, sustain, all of 0..127
        cc = r.choice([1, 74, 71, 73, 72, 16, 17, 18, 64, 80, 81, 82, 83, 120, 123, r.randrange(128)])
        lines.append(f"{t} midi 0xB0 {cc} {r.randrange(128)}")
    elif k < 0.90:
        lines.append(f"{t} midi 0xC0 {r.randrange(128)} 0")
    elif k < 0.95:
        lines.append(f"{t} midi {r.choice(['0xD0', '0xE0', '0xA0'])} {r.randrange(128)} {r.randrange(128)}")
    else:
        lines.append(f"{t} midi {r.choice(['0xFA', '0xFC'])} 0 0")
    t += r.choice([1, 3, 10, 30, 80, 200])
    while clock < t:   # MIDI clock at some tempo, now and then
        if (clock // 4000) % 2 == seed % 2:
            lines.append(f"{clock} midi 0xF8 0 0")
        clock += 20 + seed % 13
lines.sort(key=lambda l: int(l.split()[0]))
print("\n".join(lines))
print(f"{ms} end")
