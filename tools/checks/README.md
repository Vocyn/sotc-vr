# Checks run before an install

Run from Git Bash, one at a time, never while a game is open (each script refuses if one is).

- `regress.sh <exe>`: eight runs from the save states (stab with and without the trigger, bow, sword, VR menu, the
  headset's recentre, the camera row, the old climbing). About 10 minutes; prints at the end.
- `hands.sh <label> <x> <y> <stop tick> [--set NAME=VALUE ...]`: scripted climbing hands from the calf state
  (slot 4), pulling x right and y up (0 -1 pulls down, so he climbs); prints the tie's counts.
- `sumr.py <label>`: how far he went in a run (used by `hands.sh`).
- `resolve.py <game.exe> <log>`: names the addresses of a log's `[vr-stall]` reports (written when no game frame
  came for 3 s and again after 15 s): the host threads from the program's own symbol table, the game's own threads
  from the port's routine list. Use the exe that made the log.
- `white.py <dumps folder>`: counts near-white pixels in dumped eye pictures (needs ffmpeg; set `FFMPEG`).

Test switches added with [MILESTONE-6D](../../docs/MILESTONE-6D.md) (pass with `--set`):

- `SOTC_VR_TEST_UNDER=1`: `[vr-under]` lines every 15 frames: the eyes' place from between his drawn shoulders, by
  his chest's front (is the view on his body?).
- `SOTC_VR_FAKE_CLIMB_GAP=<s>`: the scripted climbing hands let go that long before the other closes (0.1: a sloppy
  swap the grace should carry; 0.4 to 0.6: no hand in time, he falls, and sometimes reaches in the air).
- `SOTC_VR_TEST_MODELS=1`: lists the models near him once each; slot 2 is a cutscene, use slot 3 for pictures on foot.
- Dumps hold both eyes (`vr-eye0-*`, `vr-eye1-*`): look at both when a change moves what is drawn.

Test switches added with [MILESTONE-6E](../../docs/MILESTONE-6E.md):

- `SOTC_VR_TEST_JUMP_AT=<game frame>`: B pressed then; `[vr-jump]` lines of where his root went over the next 150
  frames and how the gaze aimed it. With slot 5 (hanging from the ledge) and 450, a pull-over; with slot 4 (the calf,
  `SOTC_VR_ROUTE_TAIL="11200v:R1:120v"`, `SOTC_VR_FAKE_HANDS=stab`), a jump off the fur; with slot 3, on foot.
- Turn the head only after first person has begun: `SOTC_VR_DIAG_YAW_LIST=0/0,0/0,<yaw>/<pitch>,...:3` (a turn
  from the first frame turns the play space with it, and the head is then square to it again).
- `SOTC_VR_TEST_EDGE_STICK=<right>,<forward>`, `SOTC_VR_TEST_EDGE_LOG=1`: the stick on an edge, and `[vr-edge]` lines.
- `SOTC_VR_TEST_JUMP_LOG=1`: `[vr-jumpdbg]` lines every 30 frames (compass ways of the gaze, his axes, the camera).
- `SOTC_VR_TEST_HAND_OLD=1`, `SOTC_VR_TEST_STICK_UP_OLD=1`: the old hand carry, the old "up" for the stick.

They need the save states in `run/states`, which hold the game's memory and are never committed.

Test switches added with [MILESTONE-6F](../../docs/MILESTONE-6F.md):

- `SOTC_VR_TEST_JUMP_EVERY=<frames>`: B whenever he holds fur at rest (mode `9eb0`), that many frames apart: a
  climb up a colossus by leaps. With `SOTC_VR_TEST_JUMP_EDGE=1`, B instead 3 frames into each still hang from a
  ledge (`9fb8`).
- `SOTC_VR_TEST_FLOOR_JOINTS=1`: with the `[vr-floor]` line (standing still, eyes over his lowest joint), every
  joint's height over the lowest.
- A state hanging from a ledge on Valus (y 32.7): made by run `vl-climb2` (slot 4, `JUMP_EVERY=90`,
  `TEST_EDGE_SAVE=1`, head at -80/40) into `run/states-b/slot-1.sotcstate`; runs load it with
  `--set PS2X_STATE_DIR=<project>/run/states-b` and slot 1. Like every state it holds the game's memory: never
  commit or upload it.
