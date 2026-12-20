"""The scripted test route with nothing after the start of play (tick 7000) but what SOTC_VR_ROUTE_TAIL gives
("7500v:SQUARE:24v;..."). Used by milestone 5's checks, where the test rider or scripted hands do the rest:
    python tools/route_short.py route --label ride-x --exe build/out/vr-test/game.exe --fake --as-vr --set SOTC_VR_TEST_MOUNT=6900 --stop-vblank 7700
"""
import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import run

tail = [e for e in os.environ.get("SOTC_VR_ROUTE_TAIL", "").split(";") if e]
run.ROUTE = [e for e in run.ROUTE if int(e.split("v")[0]) < 7000] + tail
sys.argv = ["run.py"] + sys.argv[1:]
run.main()
