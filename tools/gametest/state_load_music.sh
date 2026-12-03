#!/bin/zsh
# state_load_music.sh EXE GAME STATE.wwstate OUT [VAR=value ...]
# Music after a portable state is loaded from the title screen: one headless, muted run without mods. The state is loaded as
# the title comes up (WWHD_PORTABLE_LOAD, what the Saves tab does there) and once more later from the running game, as the
# control. The sound manager is watched: +0x76 (only the file select's music may play) and +0x88 (the stage's main music).
# PASS (exit 0): after the load from the title the switch is off and a main music runs, the same one as after the control.
# FAIL (exit 1): no music until the next stage load, as before the fix. 2: the run itself did not work.
# STATE must be in a place with music of its own (a dungeon, an island) and made with the same game as GAME.
# Everything the run writes is in OUT, with a save made from the state; OUT/wwhd.log and OUT/mix.wav (the sound) stay.
set -u; ulimit -c 0
[ $# -ge 4 ] || { sed -n 2,10p $0; exit 2; }
exe=${1:A} game=${2:A} state=${3:A} out=${4:A}; shift 4
root=${0:A:h:h:h}
[ -e $out ] && { echo "$out exists"; exit 2; }
mkdir -p $out/{user,states,save/user,manager/Mods}
python3 -I $root/tools/savegame/wwstate.py to-sav $state -o $out/save/user > /dev/null || exit 2
cp $state $out/start.wwstate; cp $state $out/states/slot4.wwstate
press=$(python3 -c "print(','.join('%d-%d:8000' % (f, f + 8) for f in range(1200, 3201, 60)))")
cd $out
env WWHD_MOD_MANAGER_DIR=$out/manager WWHD_UNCAPPED=1 WWHD_INTERP=0 WWHD_SETTINGS=$out/settings.ini WWHD_DISPLAY_SETTINGS=$out/display.plist \
  WWHD_CONTROLS=$out/controls.json WWHD_SHADER_CACHE=$out/shaders.bin WWHD_STATE_DIR=$out/states WWHD_USER_DIR=$out/user WWHD_LOG_FILE=$out/wwhd.log \
  WWHD_HIDDEN=1 WWHD_HIDDEN_WINDOWS=1 WWHD_NO_AUDIO=1 WWHD_NO_GAMEPAD=1 WWHD_NO_HOST_INPUT=1 WWHD_LAST_SESSION=0 WWHD_TEST_FIXED_SEED=1 \
  WWHD_PORTABLE_LOAD=$out/start.wwstate WWHD_PORTABLE_LOAD_AT=4800:4 WWHD_AUDIO_DUMP=$out/mix.wav WWHD_PRESS=$press \
  WWHD_WATCH_MEM='*101FFC78+74,*101FFC78+88' WWHD_EXIT_AT_FRAME=6500 "$@" $exe --game $game --save $out/save > $out/stdout.log 2>&1
rm -rf -- $out/save $out/user $out/manager $out/states $out/shaders.bin
python3 - $out/wwhd.log <<'EOF'
import re, sys
flags, main, arrived, after = 0, 0xFFFFFFFF, 0, []  # the two watched words; after[k]: (switch, main music) at the end of load k
def now(): return flags >> 8 & 0xFF, main
for line in open(sys.argv[1], errors='replace'):
    if m := re.search(r'\[memwatch\] t=\S+ [0-9A-F]{8}: \S+ -> ([0-9A-F]{8})', line):
        v = int(m[1], 16)  # only changes are logged: a track's number (8xxxxxxx) or none (FFFFFFFF), else the word of flags
        if v == 0xFFFFFFFF or v >> 28 == 8: main = v
        else: flags = v
    elif 'Slot 4: portable state applied' in line: after.append(now())
    elif 'portable load: arrived' in line: arrived += 1
if arrived != 2 or len(after) != 1:
    print('the run did not load the state twice (%d arrivals)' % arrived); sys.exit(2)
after.append(now())
for what, (switch, main) in zip(('from the title', 'from the running game'), after):
    print('loaded %s: only the file select\'s music %s, main music %s' % (what, 'yes' if switch else 'no', 'none' if main == 0xFFFFFFFF else '%08X' % main))
ok = after[0] == after[1] and after[0][0] == 0 and after[0][1] != 0xFFFFFFFF
print('PASS' if ok else 'FAIL'); sys.exit(0 if ok else 1)
EOF
