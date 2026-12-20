#!/bin/bash
# hands.sh <label> <x> <y> <stop> [extra --set ...]: scripted climbing hands from the calf state; prints the counts that matter
cd "$(dirname "$0")/../.."
free() { ! (powershell -NoProfile -Command "Get-Process game -ErrorAction SilentlyContinue | ForEach-Object { \$_.Path }" | grep -qi "game.exe"); }
L=$1; X=$2; Y=$3; STOP=$4; shift 4
free || { echo "a game is open: not run"; exit 1; }
SOTC_VR_ROUTE_TAIL="11200v:R1:120v" python tools/state_run.py 4 --label $L --exe build/out/vr-test/game.exe --fake --as-vr --set SOTC_VR_FAKE_HANDS=climb --set SOTC_VR_FAKE_CLIMB_X=$X --set SOTC_VR_FAKE_CLIMB_Y=$Y --set SOTC_VR_TEST_SLIDE=1 --set SOTC_VR_TEST_ON_BOSS=1 --set SOTC_VR_DUMP_FROM=99999999 --dump-every 100000 --timeout 300 "$@" --stop-vblank $STOP >/dev/null 2>&1
echo "== $L: hands pull x $X y $Y"
python tools/checks/sumr.py $L
grep "vr-tie\] hands" run/routes/$L/last-game.log | tail -1 | cut -c10-1300; grep "vr-tie\] game frame" run/routes/$L/last-game.log | head -3 | cut -c1-200
grep "vr-sword\] so far" run/routes/$L/last-game.log | tail -1 | grep -o "raises [0-9]*, charges [0-9]*, stabs [0-9]*\|reaches without the trigger while holding on [0-9]*" | tr '\n' ';'; echo
echo "left the hold: $(grep 'vr-body.*control mode' run/routes/$L/last-game.log | sed 's/.*game frame \([0-9]*\): control mode 018d\(....\) -> 018d\(....\).*/\1:\2>\3/' | grep -v '9eb0>9f40\|9f40>9f58\|9f58>9eb0\|9eb0>9f58\|9f58>9f40\|9f40>9eb0' | tr '\n' ' ' | cut -c1-300)"
