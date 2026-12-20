"""A test run that starts from one of the port's save states (run/states/slot-N.sotcstate) and not from the boot:
no pad script but what SOTC_VR_ROUTE_TAIL gives ("7500v:SQUARE:24v;..."), the state loaded at tick 300.
    python tools/state_run.py 2 --label x --exe build/out/vr-test/game.exe --fake --as-vr --stop-vblank 9000
The first argument is the slot (1 to 5). States are made with SOTC_VR_TEST_STATE=save:<slot>@<tick> (see
vr_body.cpp) or, in the headset, from the VR menu. They hold the game's memory: never put them in the repository.
"""
import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import run

slot = sys.argv[1]
states = run.ROOT / "run" / "states"
tail = [e for e in os.environ.get("SOTC_VR_ROUTE_TAIL", "").split(";") if e]
run.ROUTE = tail or ["99999999v:START:1v"]
sys.argv = ["run.py", "route", "--set", f"PS2X_STATE_DIR={states}", "--set", f"SOTC_VR_TEST_STATE=load:{slot}@300"] + sys.argv[2:]
run.main()
