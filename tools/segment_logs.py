#!/usr/bin/env python3
"""Measure a recorded play session: run every diagnostics segment headless
with the measurement logs on, a few in parallel.

  python -I tools/segment_logs.py [REPLAY_DIR] [--jobs N] [--shot-every K] [--redo] [--only 10,12]

Pieces whose log already ends with the run's summary are skipped (--redo: run all).

REPLAY_DIR is a replay_diagnostic.py work folder (it holds segment-N.state and
segment-N.input); default: the newest build-play/diagnostics/replay-*.
Writes build-play/diagnostics/measure/<replay dir>/segment-N.{scroll,ppu,oam,log}
and shots/segment-N_*.png, which Claude reads to find the train, flashes, etc.
"""
import argparse, concurrent.futures, glob, os, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

def last_frame(inp):
    last = 0
    for line in inp.read_text().splitlines():
        p = line.split()
        if p and p[0].isdigit():
            last = max(last, int(p[0]))
    return last

def first_frame(inp):
    for line in inp.read_text().splitlines():
        p = line.split()
        if p and p[0].isdigit():
            return int(p[0])
    return None

def hash_end(path):
    last = None
    for line in path.read_text().splitlines():
        p = line.split()
        if p and p[0].isdigit():
            last = int(p[0])
    return None if last is None else last + 1

def run(n, rdir, out, shot_every, redo=False):
    state, inp = rdir / f'segment-{n:06d}.state', rdir / f'segment-{n:06d}.input'
    # Run the whole piece: to where the next one starts (a piece with no button
    # presses, e.g. a cutscene or the ending, would otherwise run 1 frame).
    # Best: the replay's .hashes lists every frame the piece really ran. (A
    # save-state load ends a piece and restarts the frame count elsewhere, so
    # "to where the next piece starts" ran Mega Man 2's piece 737, 107 frames,
    # for 129,000.) Without it: to the next piece, at most 600 frames.
    s = f'segment-{n:06d}'
    log = out / f'{s}.log'
    if not redo and log.exists() and b'interpreted:' in log.read_bytes():
        return n, 0                       # finished in an earlier run
    hashes = rdir / f'{s}.hashes'
    end = hash_end(hashes) if hashes.exists() else None
    if end is None:
        nxt = rdir / f'segment-{n + 1:06d}.input'
        start, nstart = first_frame(inp), first_frame(nxt) if nxt.exists() else None
        end = last_frame(inp) + 1
        if start is not None:
            if nstart is None:
                end = max(end, start + 600)
            elif nstart > end:
                end = min(nstart, start + 600)
    cmd = [str(ROOT / 'build-headless/mm2recomp'), str(ROOT / 'megaman2.nes'),
           '--load-state', str(state), '--no-save', '--replay-exact', '--frames', str(end),
           '--input', str(inp), '--scroll-log', f'{s}.scroll', '--ppu-log', f'{s}.ppu',
           '--oam-log', f'{s}.oam', '--screenshot', f'shots/{s}.png', '--shot-every', str(shot_every)]
    env = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', NESRECOMP_REPLAY_RECORD='0')
    with open(log, 'wb') as f:
        r = subprocess.run(cmd, cwd=out, env=env, stdout=f, stderr=subprocess.STDOUT)
    return n, r.returncode

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('replay_dir', nargs='?')
    ap.add_argument('--jobs', type=int, default=4)
    ap.add_argument('--shot-every', type=int, default=150)
    ap.add_argument('--redo', action='store_true', help='rerun pieces that already finished')
    ap.add_argument('--only', help='comma-separated piece numbers (e.g. 10,12); implies --redo for them')
    a = ap.parse_args()
    rdir = Path(a.replay_dir).resolve() if a.replay_dir else Path(sorted(glob.glob(str(ROOT / 'build-play/diagnostics/replay-*')))[-1])
    segs = sorted(int(p.name[8:14]) for p in rdir.glob('segment-*.state'))
    if a.only:
        want = {int(s) for s in a.only.split(',')}
        segs = [s for s in segs if s in want]
        a.redo = True
    # One folder per replay: sessions number their pieces from 0, so two
    # sessions in one folder would overwrite each other.
    out = ROOT / 'build-play/diagnostics/measure' / rdir.name
    (out / 'shots').mkdir(parents=True, exist_ok=True)
    print(f'{len(segs)} segments from {rdir} -> {out}', flush=True)
    bad = []
    with concurrent.futures.ThreadPoolExecutor(a.jobs) as ex:
        for i, (n, rc) in enumerate(ex.map(lambda n: run(n, rdir, out, a.shot_every, a.redo), segs), 1):
            if rc: bad.append(n)
            if i % 20 == 0 or i == len(segs): print(f'  {i}/{len(segs)} done', flush=True)
    print('all segments ran' if not bad else f'host failed on segments {bad}')
    return 1 if bad else 0

if __name__ == '__main__':
    sys.exit(main())
