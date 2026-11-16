#!/usr/bin/env python3
"""make_routes.py - writes Mega Man 2's harvesting routes (no game data in them).

  routes/route_<boss>.txt   one per Robot Master: the menus, the boss picked on the
                            stage select, then random play until END.

Probe (2026-11-16, shots/probe_*.png, route_probe.txt):
  copyright 100-300, story 400-1900 (START skips it), title by ~500 (NORMAL /
  DIFFICULT, cursor on NORMAL), title START -> Mega Man jumps off -> START /
  PASSWORD menu ~150 frames later (cursor on START), menu START -> stage select
  ~50 frames later. START on the stage select does nothing at first: the cursor
  is on Dr. Wily's square (centre), which opens only after the 8 bosses.
  Mega Man 2 has no cheat code.

Each route moves the cursor from the centre to its boss (one or two presses),
then START. Random play from TAIL_START: mostly RIGHT, jumps (A), shooting (B),
ladders (UP/DOWN held). Every RECOVER frames: START twice, PAIR frames apart
(40 was too short: the second START came while the weapon menu was still
opening and was ignored; the game stayed paused, shots/check/*.png at 3000).
In a stage that opens and closes the weapon menu (harvests it too); after a game
over it steps back through the menus.

  python3 -I tools/make_routes.py [END]     (run in ~/Projects/megaman2recomp)
"""
import os
import random
import sys

PRESS = 8
END = 9000
TAIL_START = 1400
RECOVER = 1500
PAIR = 120

# From the centre square (Dr. Wily) of the 3x3 stage select.
BOSSES = {
    "bubble": ["UP", "LEFT"], "air": ["UP"], "quick": ["UP", "RIGHT"],
    "heat": ["LEFT"], "wood": ["RIGHT"],
    "metal": ["DOWN", "LEFT"], "flash": ["DOWN"], "crash": ["DOWN", "RIGHT"],
}


def press(f, btn):
    return [f"{f} {btn}", f"{f + PRESS} -"]


def menus(moves):
    lines = press(450, "START")          # skip the story
    lines += press(600, "START")         # title: NORMAL
    lines += press(850, "START")         # START / PASSWORD menu: START
    f = 960                              # stage select is up by ~900
    for m in moves:
        lines += press(f, m)
        f += 24
    lines += press(f + 16, "START")
    return lines


def tail(seed):
    rng = random.Random(seed)
    lines, f = [], TAIL_START
    move, ladder, jump_for = "RIGHT", None, 0
    shoot = False
    next_recover = TAIL_START + RECOVER
    while f < END:
        if f >= next_recover:
            lines += press(f, "START") + press(f + PAIR, "START")
            f += PAIR + 2 * PRESS
            next_recover += RECOVER
            continue
        if rng.random() < 0.06:                       # change what we're doing
            r = rng.random()
            if r < 0.70: move, ladder = "RIGHT", None
            elif r < 0.80: move, ladder = "LEFT", None
            elif r < 0.88: move, ladder = None, None   # stand and shoot
            elif r < 0.95: move, ladder = None, "UP"   # climb
            else: move, ladder = None, "DOWN"
        if jump_for == 0 and rng.random() < 0.10:
            jump_for = rng.choice([1, 2, 3, 5])       # ticks holding A
        shoot = not shoot
        held = []
        if ladder:
            held.append(ladder)
        if move:
            held.append(move)
        if jump_for:
            held.append("A")
            jump_for -= 1
        if shoot:
            held.append("B")
        lines.append(f"{f} {'+'.join(held) if held else '-'}")
        f += 6
    lines.append(f"{END} -")
    return lines


def main():
    global END
    if len(sys.argv) > 1:
        END = int(sys.argv[1])
    os.makedirs("routes", exist_ok=True)
    for i, (boss, moves) in enumerate(BOSSES.items()):
        path = f"routes/route_{boss}.txt"
        lines = menus(moves) + tail(i + 1)
        with open(path, "w") as out:
            out.write("\n".join(lines) + "\n")
        print(f"{path}: {len(lines)} lines")


if __name__ == "__main__":
    main()
