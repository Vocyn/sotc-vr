# Milestone 6, sixth part: the world's size, B on a colossus's ledge, the jump's aim

> **Status (2026-12-20):** build `ee83c57f` was PLAYED 2026-12-20 for about 9.5 minutes (34,249 game frames, closed
> normally, no freeze, 0 crash and 0 stall lines; log `run/vr/session-2026-12-20b-ee83c57f.log`; kept at
> `build\out\vr-m6g`). The build made from this page's changes is described at the end. It is UNPLAYED.

## What the player said after `ee83c57f`

"the world scaling feels off which makes me feel weird coming out of vr. i coulnd climb the ledge on the collosus and
jumping felt a little off sometimes"

The log also showed what worked: the hands stayed on the wrists in 107 of 107 checks. There were no jumps the player
did not press. B pulled him over the arena's ledges, the high one too (-295 26 285, game frame 8797).

## 1. The world's size

What the log shows:

- **Height read:** one read at the start: eyes 1.598 m over the floor. The two sessions before read 1.657 and 1.649 m,
  so this session's world was about 3.5 % smaller than the player was used to.
- **The ground was too high [proven].** In the game, standing, the view's eyes are 1.032 units over his lowest joint
  (a toe, about 0.02 units over his sole) (runs `floor-1`, `floor-j`). So his eyes are about 1.05 units over his feet.
  The scale was the player's height over 1.25 units, his height in a picture (hair and all). At the session's 1.365
  that put the view's eyes 1.43 m over his feet, against the player's own 1.60 m over the floor. The ground in the
  headset stood about 17 cm above the real floor, and the world was about a tenth smaller than his eyes make it.
- **The head leash moved the world 348 times.** The player's own menu setting is `head_leash` 0.05 m, the smallest
  there is. Every lean of more than 5 cm brought the view back onto his body: 348 times in 9.5 minutes, about once
  every 1.6 s. Each time, the world glided with the head for 0.2 s. [guess] This alone can make the head feel wrong
  and leave a strange feeling after taking the headset off. The setting is the player's, and it is left alone. The
  default is 0.20 m.

Changes:

- **The scale now matches his eyes to the player's:** scale = the player's eye height / 1.05 units (`SOTC_VR_EYE_UNITS`
  changes the 1.05). For this session's read that is 1.52 instead of 1.365. Tested with `SOTC_VR_HEIGHT=1.71`: the
  view's eyes stand 1.574 m over his lowest joint, about 1.60 m over his sole, as the player's (run `floorh-1`). The
  height read itself needs a real headset's floor and is untried with the new formula.
- **A menu row "World size"** (0.80 to 1.25, default 1.00) multiplies the scale: more makes the world bigger. 1.1 gave
  scale 1.677 (run `floorh-1.1`). About 0.90 is the size before this change.
- **A `[vr-floor]` line** gives the view's eyes over his feet the first 5 times he stands still for 2 s. It shows in
  play whether the ground is where the player's floor is.

## 2. The colossus's ledge

In play, on Valus's ledges (y about 32, at -367 to -381, 32, 366 to 389):

- B with the stick at rest made the game leap (`9fa0` to `9f88`) and catch again (frames 13358, 13426, 17863). It
  never pulled him over.
- 9 of the 22 presses on those ledges came while the game was in control modes `a060`/`a078`, and the game took none
  of them (15983, 16194, 16410, 16457, 16489, 16514 and others). These modes are seen only on colossi: none in any
  arena ledge run, 3 to 11 a session on Valus.

Tests from a new state hanging from Valus's ledge (y 32.7; see [tools/checks/README.md](../tools/checks/README.md)):

| Run | What | Result |
| --- | --- | --- |
| `vl-b-rest` | B at frame 400, during `a078` | nothing; `a078` lasted to 948 |
| `vl-stick*` | the stick alone, 4 ways | never on top; to the right, onto the fur beside (`9eb0`) |
| `vl-bstick*` | B with the stick 3 ways | never on top |
| `vl-eb-gaze`, `vl-eb-raw0`, `vl-eb-rawup` | B 3 frames into each still hang (`9fb8`), by the gaze, at rest, stick up | a leap (`9f88`) each time: caught the ledge again or the fur above (`9ee0`); his root went from y 32.7 to 34.0 |
| `vl-ctl-rest`, `vl-ctl-up` | **the mod's climbing off** (`CLIMB_HANDS=0`, `JUMP_GAZE=0`), R1 held by the pad script, B in the still hang | a leap onto the fur above (32.97 to 34.69), never on top |

So **at the ledge reached in these tests, the game itself makes a leap of B and never pulls him over [proven: the same
with the mod's climbing off].** 0 of 13 runs put him on top (`9a48`/`9d90`). Of the leaps, 3 of 9 caught the same
ledge again (`inst-keep`, the first press of `vl-eb-gaze` and of `vl-eb-raw0`); the others reached the fur above.
[guess] There is no top to stand on there. Not shown: that this is the ledge the player tried (theirs were at -367 to
-381, 32, 366 to 389; the test's at -380, 32.7, 386). Leaps alone do not prove there is no top: the arena's high ledge
gave leaps in the `81d56aa5` session and a pull-over in `ee83c57f`.

Change: **B pressed while the colossus swings him on a ledge is kept.** When he hangs still again (3 frames into
`9fb8`) the game is given the press. The press is dropped if he lets go or the time runs out. The menu row "B pressed
while a colossus swings you on a ledge waits for the swing to end" sets the time (default 5 s, 0 = off;
`SOTC_VR_LEDGE_JUMP_WAIT`).

| Run | Keep | Result |
| --- | --- | --- |
| `vl-keep10` | 10 s | B at 381 kept. The swing lasted to 843 (7.7 s). At 846 B was given: `9fa0`, `9f88`, `9ee0`: he leapt up and caught the fur |
| `vl-keepdef` | 2.5 s (then the default) | dropped, the swing was longer |
| `vl-keepoff` | 0 | nothing, as before |

In play the swings lasted 1.3 to 4.7 s (80 to 284 frames), so the default is 5 s: every one of the session's lost
presses would have been given.

A kept press is given only if the head still looks up or at the wall when he hangs still: the aim is taken then, and
a look away or along the ledge would throw him off or hop him aside. Otherwise it is dropped (runs `vk-look`: given at
830; `vk-away`, the head turned away after the press: dropped at 925). Both controllers tick lightly when B is kept
and more firmly when it is given.

## 3. The jumps

Of the session's B presses:

| Mode | Count | Aim |
| --- | --- | --- |
| walking | 17 | ahead |
| standing | 10 | ahead |
| standing | 6 | straight up (looking more than 45 degrees up) |
| holding fur at rest | 15 | up |
| on a ledge | 11 | pulls over (stick at rest) |
| on a ledge | 3 | to the side |
| others | rest | |

What looked off:

- **Sideways hops on a ledge.** The last six presses (33541 to 34009) were taken as "to the side". The player was
  looking level, 57 to 63 degrees along the ledge, and the cutoff was 45 degrees, so each made a sideways hop.
  [reported: "jumping felt a little off sometimes"; which presses the player meant is not known.] Now sideways on an
  edge needs a look more than 67 degrees along it.
- **Sideways on fur when looking up.** At 13279 the player looked 48 degrees up with the surface 93 degrees to the
  side, and the jump went sideways. Now on fur a look must be more along the surface than up for a side hop. Run
  `fur-up48`: a look 48 degrees up and 102 degrees along goes up (rise 0.66; the same leap looking straight at the
  surface rose 0.22 and 0.51 in `fur-ctl*`; one press each).
- **The turn before a jump on foot** delayed 5 of 33 jumps, 2 of them by 0.36 s (the body faced 141 and 162 degrees
  away). Not changed: the lead is what makes the jump go the way you look.
- **Straight up when looking up steeply** (6 presses at 51 to 55 degrees): at 7585 it caught a ledge and pulled
  over. At 20611 and 20684 no jump followed (the mode went to `9d90` and back). Why is unknown. Not changed.

Logs added so the next session can be scored: each B press now gets a line a second later with the control mode then
and how far his root went. The control-mode lines run to 4000 instead of 400; in the session they ran out at game
frame 22883.

## Menu rows added

- "World size (1 = sized to your height; more = the world bigger)", `world_size`
- "B pressed while a colossus swings you on a ledge waits for the swing to end", `ledge_jump_wait`

The menu test in [regress.sh](../tools/checks/regress.sh) now steps one row further at each end (`ds 6` and `ds 24`).

## Still open

- Whether the new scale feels right: the player said "off" but not which way.
- The horse hand glitch, the white stroke under the arm with the bow out, his body lagging the view, and the freeze
  of `625c825f`.

## The build

`bcbf46b5` is installed at `build\out\vr` (UNPLAYED; `ee83c57f` kept at `build\out\vr-m6g`). Tested without the
headset only, on the same source (test build `c674306e`):

- `regress.sh` 8 of 8 clean at the old scale 1.36, and again at 1.52 (`REGRESS_SET="--set SOTC_VR_HEIGHT=1.71"`; each
  run's log shows `world_scale 1.52`). The menu test reached the new rows and quick save.
- At the new scale: the arena ledge, B looking at the wall, on top at heights 1.71 and 1.77 (`ldh-*`). A fur climb on
  Valus by leaps (`furh-*`): at 1.36, 11 presses, 8 catches, highest root y 32.81; at 1.52, 13 presses, 17 catches,
  up to his ledge (y 33.29). The hands stayed on the wrists (0.066 in 14 of 14 checks each). The view in the fur when
  catching: 0.20 to 0.27 m at 1.36 and 0.23 to 0.30 m at 1.52 (one of 0.85 and one of 0.74).
- On the installed exe (`inst2-keep`, scale 1.52): B during a swing was kept; the swing lasted past 5 s and it was
  dropped, as it should be. (`ae5ad305`, installed before the gaze check: given at 448 and the game leapt.)

`ae5ad305` was installed for a short while and is replaced; it was never played.

## After the session on `bcbf46b5` (2026-12-20, third)

`bcbf46b5` was PLAYED for about 9 minutes (32,124 game frames, no freeze, 0 crash and 0 stall lines; log
`run/vr/session-2026-12-20c-bcbf46b5.log`). The world scale read 1.587 (eyes 1.666 m); the `[vr-floor]` lines gave the
view's eyes 1.67 and 1.77 m over his lowest joint. The player did not say how the size felt. The head leash at 0.05 m
pulled the view back 348 times again.

The player: "i accidentally grabed the bow a bunch, the ledgte is still anoying, trying to go from the calf to the
ledge is so hard and idk why".

- **The bow:** all 3 bow draws were while he held Valus's fur (game frames 16224, 19769, 20886; modes `9eb0`/`9f58`).
  The left hand reached down by the hip to grab, and its squeeze was taken at the hip holster. Now **no bow comes from
  the hip while he holds on, or for 1 s after**; the sword behind the shoulder still comes (the player drew it while
  holding on, at 11528, mode `9f58`). Menu row "No bow from the hip while holding on", `SOTC_VR_HOLSTERS_CLIMB_OFF`.
  New fake hands `SOTC_VR_FAKE_HANDS=holster` (open into each holster, squeezed there: the left hip at 1 s, behind
  the right shoulder at 5 s, an 8 s round). Holding the calf (`hs-1`): the hip squeeze refused (555), the sword drawn
  from the back (320) and put away (796), and the bow drawn once he had fallen to the ground (951). Block off
  (`hs-0`): the bow from the hip twice while holding on. On foot (`hs-foot`): bow and sword as before.
- **The calf to the ledge:** two of the player's presses did take him from the fur onto the ledge (12343, 22773).
  Most of the rest were lost to Valus shaking him: shakes (`9f40`/`9f58`) of about 100 frames each, with 1 to 90 still
  frames between. The game takes no B during a shake, and at 31408 a shake cut off a gather already begun (`9f70` to
  `9f40`). From 31298 to 31463, ten presses gave one leap. Now **a B pressed during a shake on fur is kept too, and so
  is a jump a shake cuts short**; it is given on the first still frame on fur (the game took the player's own press at
  31473, the first frame of `9eb0`), or 3 frames into a still hang on a ledge. The same gaze check applies. The menu
  row is now "B pressed while a colossus shakes or swings you waits for it to end". Test `fk-5` (slot 4, B at 341
  during a shake): kept, given at 416, then `9f70`, `9f88`, `9ee0`: a leap up and a catch. `fk-0` (off): nothing.
- **The leap from the top of the fur to the ledge** is a different jump: the game lets go (`9eb0` to `9bf8`, no
  gather) and leaps free, catching the ledge if it is in reach. Of the six such presses in play, two caught the ledge
  (12343: 1.26 along, 1.14 up; 22773) and four did not (25852, 26431, 29299, 30891: 1.3 to 1.9 units along, -0.4 to
  +0.2 up; after 29299 he ended on the ground). In tests from the calf the same leap caught the ledge both times
  (`vl-climb` 515, `furh-1.71` 509). The stick sent was "up" in all of them (into the surface, by the head). Why four
  went along instead of up is not known; [guess] where on the fur he leaps from, against where the ledge is above.
  The shakes account for about a dozen lost presses; these four are not understood yet.

The menu test now steps `ds 25` to the quick save row.

**Build `92d24255`** was installed briefly with the block on both holsters (it would have kept the sword in its
place while holding on); it was never played and is replaced.

## Locked to the ledge, his own hands on it (asked 2026-12-20)

The player: "can you do the hand animation when grabbing a ledge and lock me to the ledge so i know im on it".

New, LEDGE_LOCK (menu row "Hanging from a ledge: locked to it, his own hands grip its edge", default on; it overrides
CLIMB_LEDGES, which the player had on). While he hangs from a ledge's edge (control modes `9fb8`, `9fd0`, `9fe8`,
`9fa0`, `a060`, `a078`; not `9f88`, which is a leap from fur too):

- The view is on him, not on the hands' holds: wherever the ledge takes him (a colossus swinging him), the view goes.
- A hand whose grip is held is his own as the game animates it: the hand over the edge, closed on it. Let go, the arm
  goes back to the controller in 0.12 s.
- As a ledge is caught, both controllers buzz firmly, and the view glides from where it was onto him in about
  0.25 s, plus about 0.25 s a metre.

Tests (`vr-test2`, then the final source):

| Run | What | Result |
| --- | --- | --- |
| `lku-1` | arena ledge, lock on, looking 45 degrees up | his left hand closed over the ledge's top, the forearm up to it |
| `lku-0` | the same, lock off (the player's old setting) | the view hung from the controllers and stood inside the ledge |
| `lk-1`, `lk-0` | B looking at the wall | on top both ways (`9fa0`, `9a48`, `9d90`) |
| `lkv` | Valus's ledge, swung for 9 s | no crash; B kept, then dropped after 5 s, as it should be |
| `lkc-2` | the calf by leaps to the ledge | caught at 1828; the view glided 2.45 m onto him (it hung on the last hold through the leap). So the glide's time grows with its length |

Not shown: what moving along a ledge by the hands looks like with the lock (the old way: a pull pushes the game's
stick), or the lock in the headset.

Hands pulling on the ledge with the lock (fake hands `climb`, slot 5, runs `hc-1-*`): he stayed on, but every pull
moved him 2 to 3 units along the ledge (the pull was read relative to the head, turned 75 degrees, so up and down
came out sideways). That is a gesture moving him by itself, so on a locked ledge the hands no longer push the stick:
the thumbstick moves him along, as in the game. Runs `hd-*` (same pulls): 4 of 4 hung on, the view still (8.52 to 8.58
up, within 0.1 m). Without the lock the view went up and down with the hands (y 7.88 to 9.18). Picture run `hcp`: both
hands over the ledge's top (that state has the bow out, lying across them).

Leap off a locked ledge (`hd-leap`, Valus): B at 842 went `9fa0`, `9f88`, `9ee0`: he caught the fur.

Also: a jump cut short by a shake is now kept once for each press of the player's (it could be kept again and again);
the hip block reads the game's holding modes only (a squeeze reached out on foot no longer counts). Run `hd-fk`: a
jump cut by a shake kept and given twice, once each; `hd-hol`: the hip refused while holding, the sword drawn.

**Build `3577fd29`** was installed (UNPLAYED; `bcbf46b5` kept at `build\out\vr-m6h`). It has everything on this page:
the bow kept from the hip while holding on, B kept through shakes, and the ledge lock. `regress.sh` 8 of 8 clean at
scale 1.52 on the same source (test build `f8531e45`; the menu test now steps `ds 26`, and quick save is row 40).
On the installed exe (run `inst4`): the lock on the arena ledge, then B, on top.

**Build `f3dc4b53`** was installed (never played; replaced by `361b81ed` below) ( `bcbf46b5` kept at `build\out\vr-m6h`; `3577fd29` before it was never
played). `regress.sh` 8 of 8 clean at scale 1.52 on the same source (test build `22204a7a`). On the installed exe (run
`inst5`): the lock on the arena ledge, then B, on top.

**Build `361b81ed`** (PLAYED 10 min, session 2026-12-20d; kept at `build\out\vr-m6i`) ( `bcbf46b5` kept at `build\out\vr-m6h`). It adds to `f3dc4b53`: on a locked ledge the
hands' pulls no longer move him (the thumbstick does). `regress.sh` 8 of 8 clean at scale 1.52 on the same source (test
build `a5f02364`). On the installed exe (run `inst6`): the lock on the arena ledge, then B, on top.

## Session on 361b81ed (2026-12-20d, about 10 minutes, PLAYED)

Closed cleanly, no crash or freeze. The ledge lock came on 18 times (glides 0 to 2.18 m); 10 pull-overs; the hip refused
40 times while holding on and no bow came out in a climb; 5 B presses kept through shakes, 2 given, 2 dropped.

The player: the lock "felt good", but "when locked i still want to move with my hands", and "when the calf would shake i
would remain in the same spot but i couldnt attack because the physical body wasnt there" (the log: the view was 0.84 m
from his body on average while he was swung, 1.80 m at worst). Asked which way, they chose "shake with his body".

- Hands on a locked ledge again: only the sideways part of a pull moves him (6 cm dead zone); up, down, in and out move
  nothing. Runs `hm-*`: a pull left took him 288.9 to 287.3, right to 290.9; up and down left him where he was.
- SHAKE_LOCK (menu row "Shaken on the fur: the view moves with him", default on): in `9f40` and `9f58` the view is on
  his body, gliding on and off as with the ledge. Runs `sk-1` / `sk-0` (on / off): no crash; `skp-*` pictures.
- `regress.sh` 8 of 8 clean at scale 1.52 (the menu test now `ds 27`, quick save row 41). **Build `2da958d6`** is installed
  (UNPLAYED; `361b81ed` kept at `build\out\vr-m6i`). On the installed exe (run `inst7`): a calf shake locked, no crash.


## Release preparation (2026-12-20)

- The port's folder is no longer written into the scripts: `port-path.txt` (written by the new `install.cmd`, not in
  git) or `SOTC_PORT`. A port without a game built from a disc stops the build with a message saying so.
- `README.md` is now for players (needs, install, controls, known problems, credits); the developer notes moved to
  `docs/STATUS.md`. `LICENSE` (GPL-3.0, the port's text) added. Personal paths taken out of `PLAN.md` and
  `tools/checks/sumr.py`; game captures (`docs/img`) and `OTHER-GAMES.md` are left out of git.
- A clean export of the staged files built in 11 s against the port and ran the arena state with no crash (run
  `clean-1`); `install.cmd` built with a saved folder and refused a wrong one.

## Easy download (2026-12-20, release v0.1.1-alpha)

- The README opens with a download link that always points at the newest release:
  `releases/latest/download/sotc-vr.zip`. The zip's folder is `sotc-vr`, the same each version, so a new version
  unzips over the old one and keeps `run` (memory card, settings).
- `install.cmd` now runs `tools/install.ps1`: it looks for the port in Downloads, Desktop, Documents, beside the
  mod's folder and in `<drive>:\Games` (three folders deep at most), keeps only a port 1.2.38 that has built the
  game from the USA disc (it says why any other copy it found can't be used), asks which one if there are several,
  and opens a folder window if there is none. A folder dragged onto `install.cmd` is used as given. It then builds
  with the port's own Python (`compiler\toolchain\bin\python.exe`, 3.14), so players no longer install Python, and
  offers a desktop shortcut to `play-vr.cmd`.
- `play.cmd` and `play-vr.cmd` go through `tools/python.cmd`: the port's Python, else `python`, else `py`. It reads
  `port-path.txt` in code page 65001 (UTF-8) and puts the console's code page back.
- `build.py` rebases the port's link list (`link.rsp`, written with the folder the port had when it built the game)
  onto where the port is now: a port moved or renamed after the disc import no longer stops the build.
- Tried from a copy in `mod test (1) & é` with the port reached through a folder link named `Pört & (x) é`: found
  by itself (13 s build), typed folder (build OK after the rebase fix; before it the build stopped), wrong folder and
  wrong dragged folder refused with nothing written, second run reuses the saved folder, the built exe ran a headless
  start to the stop frame with exit 0. The folder window itself and the shortcut on a real desktop were not clicked
  through (the shortcut code was run into a scratch folder).
- v0.1.2-alpha: the search walks folders itself, three deep, and goes into folder links (Get-ChildItem -Recurse
  skipped them, so a port behind a link was not found). Tried from the published zip with every file marked as
  downloaded from the internet (Zone.Identifier ZoneId=3), Python and WindowsApps taken off PATH: a 1.2.40 copy and a
  1.2.38 copy with no disc imported were refused with their reasons, two good ports gave the numbered choice, the
  build ran with the port's Python (13 s), and the game started headless with neither `python` nor `py` on PATH.
  Not tried: the folder window, the "yes" to the desktop shortcut, and whether Windows shows a "protected your PC"
  box when `install.cmd` is double-clicked from a browser download.

## First player report from another headset: PS VR2 (2026-12-20)

A player on PS VR2 (through SteamVR) sent a short video and four points: Start / the menu button does nothing,
smooth turning wanted, Wander's hand glitchy and not holding the sword properly, and spurring Agro wanted on the
right controller's X (PS VR2's Cross) rather than the left.

- **The menu button.** The mod suggests bindings for the Touch profile only. SteamVR's PS VR2 remapping
  (`drivers/vrlink/resources/input/playstation_vr2_sense_controller_remapping.json`, read on this PC: the PS VR2
  app's own driver is not installed here, so the player's copy is assumed to match) sends the Touch's left Menu to
  the **right Options** button as a `complex_button` `single` click: a pulse once the button is let go, so the
  1 s hold for the VR menu is never seen. Touch A, B, X, Y become Cross, Circle, Square, Triangle.
  New: XY_MENU (default on, menu row): X and Y together are a second Menu button (tap Start, hold 1 s the VR menu);
  from the moment both are down until both are let go, neither reaches the game. The face-button step moved to
  `src/vr/vr_face_buttons.h`, checked by `tools/checks/face_buttons_test.cpp` (13 cases, all pass).
- **Smooth turning** was already there (menu row Turning, `SOTC_VR_TURN=smooth`); the player could not reach the
  menu.
- **The sword hand.** The same raised hand (`FAKE_HANDS=0.30,-0.05,-0.35`, sword out) headless shows the sword
  straight in the fist, so the mod's own hand and sword are right with a Touch-like grip pose. The video's crooked
  sword and the hand folded into the forearm are most likely PS VR2's grip pose under SteamVR at another angle
  [guess: no PS VR2 here]. New: GRIP_PITCH (menu row Controller angle, -90..90, default 0) turns each controller's
  pose about its own side axis before anything reads it. Headless at +40 and -40 the hand and the sword turn as one
  (+ tips the top forward). The right value for PS VR2 is unknown until a player tries it.
- **Spur on the right.** RIDE_A_SPUR (default on, menu row): on Agro, A (PS VR2 Cross) sends Cross, the spur, instead
  of R1 (hold on). Y still spurs. Riding is the flag the riding view already sets for the stick (`setStickYaw`).
- The regression's menu walk goes 3 rows further to quick save (row 44).
- Not seen in a headset: all of it. The player's `run\vr\last-game.log` would show the runtime, the active
  interaction profile, and from this build a `[vr-pad] X and Y together` line.
- **Saving at a shrine** (second report from the same player, with a video: the memory card questions, "slot 1 is
  unformatted, format?", and the cursor would not move). Not PS VR2's alone: the questions are drawn over play, the
  game camera still runs, so the pad stayed the first-person one (A sent R1, not Cross; the left stick was turned by
  the head's way; nothing sent the D-pad). New: DIALOG_PAD (default on, menu row "Saving at a shrine"): while the
  game's memory card save script runs, the pad is the game's own as in its pause menu (A Cross, the stick as held),
  the left stick pushed well over is the D-pad too, and nothing the mod presses or holds (gestures, a held string or
  sword, a climb's pull) reaches the game. The signal: the game's "controller alert off" count at 0x014664E8, which
  the save script raises as it begins and lowers as it ends (the blocking start's word at 0x01466780 is read too).
  [proven headless] SOTC_VR_TEST_MCSAVE=<vblank> starts the game's own save as a shrine's script does (its NoBlock
  start): "Would you like to save? Yes / No" comes up and stays; the count is 0 in play, 1 from the start, 0 again
  once the box closed; a D-pad Down moved the game's cursor to No and Cross closed it (route presses, run mcfix).
  Not tried: the stick and A through a real controller (the fake headset does not read the controllers), and the
  format question (the test card already formatted by then). The count is also above 0 while the game checks the
  card at boot, before play. Every new player starts with an empty memory card in the mod's `run` folder, so the
  format question will be the first thing they meet: answer yes.
- **Bow: "the arrow isn't connected to the bow and when it's pulled back his arm is inverted"** (the same player,
  video; the user saw it too on a Quest). [proven, headless log and pictures] At full draw the string forearm stood
  upright (its direction 0.9 up) with the hand bent 90 to 141 deg forward at the wrist: the arm solver's elbow hint
  was always down, and the string hand kept the controller's own turn (the arrow-on-the-wrist branch never ran: the
  game's arrow is not measured while it draws). Now, while drawn (BOW_POSE): the string elbow's hint is back along
  the hands' line and a little out, and the string hand is in line with the line as the bow hand is. Measured
  (SOTC_VR_TEST_BOWARM=1): 15 to 49 deg at the wrist, the forearm along the line; in the eyes' pictures the arrow
  runs from the string hand to the bow's grip (before: beside the bow). Bow check unchanged (7 strings, every arrow
  along the hands' line). SOTC_VR_TEST_STRING_OLD=1 brings the old hand back. Not played in a headset.
- **Standing on a colossus's head: no way to duck and grab the fur** (the same player, 2026-12-20: "if you are
  standing or moving you can't crouch down enough to grab onto the head fur", and the colossus shakes you off).
  Cause [proven from code and the user's own log]: with CLIMB_HANDS a squeeze is the game's grab (R1) only with the
  hand reached up (from 0.20 m under the eyes) or out (0.45 m from the head's line), in the air, or while he hangs.
  The fur at his feet is down, so a hand reached to it was refused as "at rest by the body": the user's session of
  2026-12-19, game frame 23592 (-0.55 from the eyes, 0.37 out: refused), at a colossus. 25 frames later the other
  hand reached out, R1 went, and he went from the crouch (9d90) to a hold (9eb0) in one frame: R1 on fur does hold
  [reported, the user's logs: 3 such crouch-to-hold changes]. New: CLIMB_LOW (0.50 m, menu row "Or reached down
  this near the floor"; 0 = off): a squeeze with the hand under 0.50 m over the room's floor takes hold too. The
  height is each controller located against the runtime's floor level (STAGE), not the play space (the lean lock
  moves that with a ducked head). No floor level, or a height read that was not a standing person's: off. A hand
  that low is never the hip holster (the hip zone hangs from the head and comes down with it in a squat). The rule
  is `src/vr/vr_reach.h`, tested by `tools/checks/reach_test.cpp` (10 cases). [proven headless, slot 3, hands at
  rest by the body squeezing 1 s in 3, SOTC_VR_TEST_HAND_FLOOR=0.3]: 8 squeezes took hold as "reached down", 4
  crouches, no bow; the same run without it: 5 refused, and the left hand at the hip swapped the bow twice.
  Not proven: a hold on a colossus's head from it (no test state stands there; SOTC_VR_TEST_PLACE=top@tick+ticks
  was tried and the game does not take a written place there), how the view feels when the player squats and he
  crouches too, and a seated player's hanging arm. A (R1) already crouched him there in first person; untried at a
  head. Test aids: SOTC_VR_TEST_TRACE=<frames> (his place, control mode, the colossus's highest bone).
