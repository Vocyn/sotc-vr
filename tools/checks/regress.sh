#!/bin/bash
# regress.sh <exe>: the checks run before an install, one at a time, never while a game is open (REGRESS_SET="--set NAME=VALUE ..." adds settings to every run)
cd "$(dirname "$0")/../.."
E=$1; N="--set SOTC_VR_DUMP_FROM=99999999 --dump-every 100000 --timeout 300 ${REGRESS_SET}"
free() { ! (powershell -NoProfile -Command "Get-Process game -ErrorAction SilentlyContinue | ForEach-Object { \$_.Path }" | grep -qi "game.exe"); }
run() { free || { echo "a game is open: stopped"; exit 1; }; "$@" >/dev/null 2>&1; }
ds() { printf 'd,%.0s' $(seq 1 $1); }
echo "== stab, trigger held"; run python tools/state_run.py 4 --label r-stab --exe $E --fake --as-vr --set SOTC_VR_FAKE_HANDS=stab --set SOTC_VR_TEST_WEAPON=1@11300 $N --stop-vblank 13400
grep "vr-sword\] so far" run/routes/r-stab/last-game.log | tail -1 | cut -c1-330; grep -c "SendDamage\b\|the stab lands\|damage" run/routes/r-stab/last-game.log
echo "== stab hands, trigger never held"; run python tools/state_run.py 4 --label r-nostab --exe $E --fake --as-vr --set SOTC_VR_FAKE_HANDS=stab --set SOTC_VR_FAKE_STAB_TRIGGER=0 --set SOTC_VR_TEST_WEAPON=1@11300 $N --stop-vblank 13400
grep "vr-sword\] so far" run/routes/r-nostab/last-game.log | tail -1 | cut -c1-330
echo "== bow"; run python tools/state_run.py 2 --label r-bow --exe $E --fake --as-vr --set SOTC_VR_FAKE_HANDS=bow --set SOTC_VR_TEST_WEAPON=4@7600 $N --stop-vblank 10000
grep "vr-bow\] so far\|the arrow leaves" run/routes/r-bow/last-game.log | tail -2 | cut -c1-260; grep -c "the arrow leaves" run/routes/r-bow/last-game.log
echo "== stab by the button (X), never lowered by STAB_UNDO"; SOTC_VR_ROUTE_TAIL="11200v:R1:1500v" run python tools/state_run.py 4 --label r-xstab --exe $E --fake --as-vr --set SOTC_VR_FAKE_HANDS=climb --set SOTC_VR_FAKE_CLIMB_Y=0 --set SOTC_VR_TEST_WEAPON=1@11300 --set SOTC_VR_TEST_STAB=40 --set SOTC_VR_ENDLESS_GRIP=1 $N --stop-vblank 12600
echo "strikes $(grep -c -- "-> 018d9f10" run/routes/r-xstab/last-game.log) (0 is a fault), lowered $(grep -c "it is lowered again" run/routes/r-xstab/last-game.log) (must be 0)"
echo "== sword swings on foot"; run python tools/state_run.py 2 --label r-sword --exe $E --fake --as-vr --set SOTC_VR_FAKE_HANDS=bigswing --set SOTC_VR_TEST_WEAPON=1@7600 $N --stop-vblank 10000
grep "vr-sword\] so far" run/routes/r-sword/last-game.log | tail -1 | cut -c1-200
echo "== the burning stick (weapon 9), given and lit by the game's own routines, waved, then put away for the sword"; run python tools/state_run.py 3 --label r-torch --exe $E --fake --as-vr --set SOTC_VR_FAKE_HANDS=wave --set SOTC_VR_TEST_TORCH=9400,9460,60 --set SOTC_VR_TEST_WEAPON=1@9800 $N --stop-vblank 10200
echo "waves $(grep -c "the stick is waved" run/routes/r-torch/last-game.log), the game's swings $(grep -c -- "-> 018d9a18" run/routes/r-torch/last-game.log) (0 is a fault), alight $(grep -c "he holds the stick, alight" run/routes/r-torch/last-game.log) (must be 1), sword out after $(grep -c "the sword is out" run/routes/r-torch/last-game.log) (must be 1)"
echo "== menu: the new rows, the camera row, quick save"; : > run/routes/t-menu-cfg.txt
run python tools/state_run.py 1 --label r-menu --exe $E --fake --as-vr --set "SOTC_VR_TEST_MENU=open,$(ds 9)r,r,r,r,$(ds 3)l,r,d,l,r,d,l,r,d,l,r,d,d,l,r,$(ds 43)a" --set SOTC_VR_QUICK_SLOT=0 --set "SOTC_VR_MENU_FILE=$(pwd -W 2>/dev/null || pwd)/run/routes/t-menu-cfg.txt" $N --stop-vblank 13400
grep "vr-menu\]" run/routes/r-menu/last-game.log | cut -c1-200 | tail -8; grep -i 'quick save\|quick-save\|savestate\|state saved\|state loaded' run/routes/r-menu/last-game.log | tail -4 | cut -c1-200; cat run/routes/t-menu-cfg.txt
echo "== menu: quick save, then quick load (the save closes the menu: opened again)"; run python tools/state_run.py 1 --label r-load --exe $E --fake --as-vr --set "SOTC_VR_TEST_MENU=open,$(ds 60)a,open,$(ds 61)a" --set SOTC_VR_QUICK_SLOT=0 --set "SOTC_VR_MENU_FILE=$(pwd -W 2>/dev/null || pwd)/run/routes/t-load-cfg.txt" $N --stop-vblank 12000
echo "loads taken $(grep -c "quick load, its slot: taken" run/routes/r-load/last-game.log) (must be 1)"
echo "== the headset's own recentre, simulated"; run python tools/state_run.py 3 --label r-space --exe $E --fake --as-vr --set "SOTC_VR_TEST_SPACE_JUMP=5:140:0.6:-0.4:0" --set SOTC_VR_FAKE_HANDS=1 --set SOTC_VR_TEST_WEAPON=1@9350 $N --stop-vblank 9900
grep "space changed\|recentred" run/routes/r-space/last-game.log | cut -c1-220 | head -4; grep "vr-sword\] so far" run/routes/r-space/last-game.log | tail -1 | cut -c1-120
echo "== running with the head turned: the camera follows, the sense is not turned over"; run python tools/state_run.py 3 --label r-cam --exe $E --fake --as-vr --set SOTC_VR_TEST_MEASURE=1,0,1 --set SOTC_VR_CAM_FOLLOW=1 --set "SOTC_VR_DIAG_YAW_LIST=0,90,180,270:2" $N --stop-vblank 10300
grep -c "sense is turned over" run/routes/r-cam/last-game.log; grep "vr-measure" run/routes/r-cam/last-game.log | tail -1 | cut -c1-240
echo "== old climbing still there with the new one switched off"; run env SOTC_VR_ROUTE_TAIL="11200v:R1:120v" python tools/state_run.py 4 --label r-old --exe $E --fake --as-vr --set SOTC_VR_FAKE_HANDS=climb --set SOTC_VR_CLIMB_PHYSICAL=0 --set SOTC_VR_TEST_ON_BOSS=1 $N --stop-vblank 12300
grep "vr-climb\] so far" run/routes/r-old/last-game.log | tail -1 | cut -c1-260; grep -c "vr-climb\] hands" run/routes/r-old/last-game.log
for L in r-stab r-nostab r-xstab r-bow r-sword r-torch r-menu r-load r-space r-cam r-old; do echo "$L: crash lines $(grep -ci 'exception\|access violation\|assert\|fatal' run/routes/$L/last-game.log), ended: $(tail -1 run/routes/$L/last-game.log | cut -c1-60)"; done
