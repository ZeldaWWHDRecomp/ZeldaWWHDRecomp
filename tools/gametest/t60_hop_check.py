#!/usr/bin/env python3
"""t60_hop_check.py EXE OUT (decomp build, true logic): the side hop and the back jump at N 2 against 30 Hz logic.

Issue #1072: a hop whose procedure init (procSideStep_init / procBackJump_init, from the A press) ran on the tick30
step of a 30 Hz frame landed at once (SIDE_STEP -> SIDE_STEP_LAND, speed.y 0). This check plays, from a portable state
where Link stands on flat ground, ZL (parallel) + the stick (right: side hop; back: back jump) + A, once at
WWHD_T60_STEPS=1 and twice at WWHD_T60_STEPS=2 with the A press one TV frame apart (so the init falls on the frame's
first step in one run and on its tick30 step in the other; both are checked for being reached). PASS: in every N 2 run
the procedure's first HOP_FRAMES (8) frame ends (Link trace lines of full passes: procedure, pos.y, speed.y) equal the
30 Hz run's.

Environment: HOP_STATE (folder with the portable state slot), HOP_SLOT (4), HOP_LOAD (1400: script frame of the
load), HOP_A (1716: script frame of the first A press), HOP_GAME (the game folder, default ./game), HOP_SAVE (a save
folder to copy, optional), HOP_KINDS ("side back"), HOP_FRAMES (8), HOP_TIMEOUT (400 s per run).
Exit: 0 PASS, 1 FAIL, 2 a run never reached the procedure (input / state problem, not a verdict)."""
import os, shutil, signal, subprocess, sys, time

exe, out = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
state = os.environ['HOP_STATE']
slot = os.environ.get('HOP_SLOT', '4')
load = int(os.environ.get('HOP_LOAD', '1400'))
a0 = int(os.environ.get('HOP_A', '1716'))
game = os.path.abspath(os.environ.get('HOP_GAME', 'game'))
save = os.environ.get('HOP_SAVE')
kinds = os.environ.get('HOP_KINDS', 'side back').split()
nframes = int(os.environ.get('HOP_FRAMES', '8'))
timeout = float(os.environ.get('HOP_TIMEOUT', '400'))
PROC = {'side': '10', 'back': '34'}  # daPyProc_SIDE_STEP, daPyProc_BACK_JUMP


def run(rd, steps, kind, apass):
    os.makedirs(rd)
    if save:
        shutil.copytree(save, rd + '/save')
    stick = '%d-%d:%s' % (apass - 6, apass + 60, '1:0' if kind == 'side' else '0:-1')
    press = ','.join('%d-%d:8000' % (f, f + 8) for f in range(120, load - 60, 30))
    press += ',%d-%d:0080,%d-%d:8080,%d-%d:0080' % (apass - 16, apass - 1, apass, apass + 2, apass + 3, apass + 60)
    env = {k: v for k, v in os.environ.items() if not k.startswith('WWHD_')}
    env.update(WWHD_NO_AUDIO='1', WWHD_NO_GAMEPAD='1', WWHD_NO_HOST_INPUT='1', WWHD_HIDDEN_WINDOWS='1',
               WWHD_TEST_PRESENT_HIDDEN='1', WWHD_CRASH_RECOVERY='0', WWHD_STATE_DIR=state,
               WWHD_STATE_LOAD_AT='%d:%s' % (load, slot), WWHD_PRESS=press, WWHD_STICK=stick, WWHD_TEST_FIXED_SEED='1',
               WWHD_INTERP_FPS='60', WWHD_INTERP_PACED='0', WWHD_DISPLAY_HZ='0', WWHD_T60_STEPS=str(steps),
               WWHD_LINK_TRACE=rd + '/link.txt', WWHD_EXIT_AT_FRAME=str(apass + 180),
               WWHD_SETTINGS=rd + '/settings.ini', WWHD_DISPLAY_SETTINGS=rd + '/display.plist',
               XDG_CONFIG_HOME=rd + '/config', WWHD_USER_DIR=rd + '/user')
    args = [exe, '--game', game] + (['--save', 'save'] if save else [])
    with open(rd + '/log', 'w') as log:
        p = subprocess.Popen(args, cwd=rd, env=env, stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT)
        try:
            p.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            p.send_signal(signal.SIGTERM)
            try:
                p.wait(timeout=10)
            except subprocess.TimeoutExpired:
                p.kill()
                p.wait()
    shutil.rmtree(rd + '/save', ignore_errors=True)


def arc(rd, kind):
    """(first-step flag, frame ends) from the procedure's entry on; None when it was never entered"""
    rows = [l.split() for l in open(rd + '/link.txt')] if os.path.exists(rd + '/link.txt') else []
    i = next((k for k, r in enumerate(rows) if len(r) > 11 and r[5] == PROC[kind]), None)
    if i is None:
        return None
    ends = [(r[5], r[7], r[11]) for r in rows[i:] if len(r) > 11 and r[3] == '1'][:nframes]
    return rows[i][3] == '0', ends


os.makedirs(out, exist_ok=False)
verdict = 0
for kind in kinds:
    ref = os.path.join(out, kind + '-n1')
    run(ref, 1, kind, a0)
    r = arc(ref, kind)
    if r is None:
        print('%s: NOREF (the 30 Hz run never entered the procedure)' % kind)
        verdict = max(verdict, 2)
        continue
    seen = set()
    for d in (0, 1):
        rd = os.path.join(out, '%s-n2-a%d' % (kind, a0 + d))
        run(rd, 2, kind, a0 + d)
        b = arc(rd, kind)
        if b is None:
            print('%s A+%d: NOPROC' % (kind, d))
            verdict = max(verdict, 2)
            continue
        seen.add('first' if b[0] else 'tick30')
        n = min(len(r[1]), len(b[1]))
        bad = [j for j in range(n) if r[1][j] != b[1][j]]
        ok = n == nframes and not bad
        print('%s A+%d (init on the %s step): %s%s' % (kind, d, 'first' if b[0] else 'tick30', 'PASS' if ok else 'FAIL',
                                                      '' if ok else ' frame %d: 30 Hz %s, N 2 %s' %
                                                      (bad[0], r[1][bad[0]], b[1][bad[0]]) if bad else ' (%d frames)' % n))
        if not ok:
            verdict = max(verdict, 1)
    if seen != {'first', 'tick30'}:
        print('%s: the init fell on the %s step only (move HOP_A)' % (kind, '/'.join(sorted(seen)) or 'no'))
sys.exit(verdict)
