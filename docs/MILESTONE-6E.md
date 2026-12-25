# Milestone 6, fifth part: hands on the wrists, jumps by the gaze, pulling over a ledge

> **2026-12-20, later:** `ee83c57f` was PLAYED for about 9.5 minutes (no freeze; log
> `run/vr/session-2026-12-20b-ee83c57f.log`; kept at `build\out\vr-m6g`). No jump the player did not press; hands on
> the wrists in 107 of 107 checks; B pulled him over the arena's ledges, the high one too. What the player said and
> what followed: [MILESTONE-6F](MILESTONE-6F.md).

> **2026-12-20, after a session on `81d56aa5`:** that build was PLAYED 2026-12-20 for about 5 minutes (17,491 game
> frames, no freeze, 0 crash and 0 stall lines; log `run/vr/session-2026-12-20a-81d56aa5.log`; kept at
> `build\out\vr-m6f`). The player: "it was jumping without me clicking any buttons while on a ledge". The log agrees:
> the hands-down gesture pressed jump 48 times. On the lower ledges (up to about 23 units high) it pulled him over 7
> times; on a high ledge (about 25 units, by the arena's wall at -295 25 282) the game made a leap of it (mode
> `9f88`) instead, he caught the edge again with his hands still low, and it pressed again: about 40 times in a loop.
> So **the gesture is OFF by default** in build `ee83c57f` (installed, UNPLAYED); only B jumps. The menu row turns it
> back on. Shown: hands pushed down with no B, 0 jumps, still hanging; B looking at the wall, on top. Also from that
> log: the hands stayed on the wrists in all 53 checks (0.066 every time); 5 B presses on ledges looking at the
> wall, and 22 B presses on foot. Not shown: whether B at that high ledge pulls him over or leaps (the game leapt for
> the gesture's presses there).

**Status (before that session): build `81d56aa5` was INSTALLED and UNPLAYED (tested without the headset only: scripted head and hands, from
save states). `ded030c5` before it was PLAYED 2026-12-19 22:39 to 22:55 (14.5 minutes, no freeze) and is kept at
`build\out\vr-m6e`.** Older fallbacks: `d1b75b9b` (played 18 minutes, no freeze) at `vr-m6d`, `625c825f` (froze once)
at `vr-m6c`, `97ac775b` at `vr-m6b`, `dc71cfec` at `vr-m6a`, `5e0dc05b` at `vr-m5b`.

## What the player said after `ded030c5` (2026-12-19, night)

> maybe tell me next time im not recording the game???, anyways i clipped into the monster a lot, sometimes i couldnt
> climb up and i would be stuck, make me jump where the headsets looking so any ledge im looking at ect not the
> joystick or anything like that. when climbing i want arms only and i want the arms glued to me and not the normal
> character placement. sometimes i would climb somewhere and the character wouldnt be there like there would be
> someplace else so that messed with ledges sometimes.

Then: the clipping was into the calf, sometimes, "not a lot"; and "the texture glitches were when climbing my hands
started tweaking out and natrually coming out of my wrist and on the horse sometimes".

The recording of that session showed the Claude app, not the game: it was taken of the whole desktop with another
window in front, and no frame of it was looked at while it ran. Rule since: bring the game's window to the front,
look at a frame within seconds, and say so at once if it is not the game.

## What was found and changed

| What the player saw | What it was | What changed | Shown by |
| --- | --- | --- | --- |
| Hands "coming out of my wrist" while climbing | A bug of `ded030c5`: holding on, his shoulder, elbow and wrist were moved under the view and his hand bones were not, so each hand lay as far from its wrist as his body was from the view | The hand bones are moved with the arm | Runs `handold`, `handnew` on the grass wall: wrist to hand 0.066 to 0.84 units before, 0.066 on every frame after. A new log line, `[vr-hands]`, prints it every 300 frames in play |
| The same on the horse, sometimes | **Not found.** The bug above cannot be it: nothing is moved on the horse | Nothing | The `[vr-hands]` line of the next session will show whether the hand leaves the wrist there |
| "sometimes i couldnt climb up and i would be stuck" | Hanging from an edge, the game pulls him over for **Triangle** (B) with the stick at rest. The mod's gesture (hands pushed down) pushed the stick only, and the stick alone never pulls him over: on the test ledge, 20 s of stick up did nothing (runs `lg-raw*`) | The gesture presses B (menu row, on). While he pulls himself over, the stick goes to the game at rest | See "The ledge" below |
| "make me jump where the headsets looking" | The game jumps by the stick | While B is down the stick is the gaze's way, not the player's own (menu row, on) | See "The jump by the gaze" below |
| "arms only … glued to me" | For most of that session (to game frame about 47,300 of 52,199) the menu file had "his whole body" (`body_show` 0), so while holding on his whole body was drawn under the view. Near the end the player switched it to "only his arms, always" and then to "only his arms while holding on", which is the default, so the file no longer has the line and that is what the next session starts with. Also: the arms came off his own shoulders in the air between two holds, and the hands were off the wrists (first row) | The arms stay on shoulders under the head through a jump after a hold, until 0.4 s after he lands | Run `glue1`: shoulders 0.31 to 0.33 m from the eyes with the head still. Pictures of a pull-over on the ledge (`pic-over`, both eyes): only the hands and forearms are drawn, no trunk or cloak. Not judged: stills of let-gos on the calf (`glue1`) where pieces of his tunic or cloak show near the view late in the run (maybe his whole body coming back 0.4 s after landing) |
| Clipping into the calf, "not a lot" | The guard that keeps the view out of the fur worked only at rest; while he catches hold (mode `9ee0`) the view went into the fur | The guard works while he catches hold too, with 15 cm of leave | Fur runs `fz-*`: it moved the view out 3 to 4 times a catch, from 0.23 to 0.33 m into the fur. A `[vr-tie] … catching hold` line counts it in play |
| "the character wouldnt be there … that messed with ledges" | His body is slid after the view by the game, and lags (0.62 m on average in that session). The game catches and climbs from where his body is | **Not fixed.** Pulling over with B does not need his body under the hands | - |

## The ledge

The game, measured on the one ledge a save state hangs from (it has a top above it):

(Corrected 2026-12-22: the sticks in this table were turned by the camera, so "into", "away" and "along" are mislabelled. Raw, forward pulls
him over, back leaps off and the sides hop along: docs/REPORTS-2026-12-22.md.)

| Triangle (B) with the stick | What the game did |
| --- | --- |
| At rest | Pulled him over: on top 55 frames later (runs `over4`, `ld-p0`) |
| Held into the wall or away from it through the pull-over | A hop, and back hanging on the edge 9 frames later (`over5_*`) |
| Held along the wall one way | A leap off the wall (`over5_0.26,-0.97`) |
| Held along the other way for 20 frames | On top all the same (`lb-side`) |

So:

- **Hands pushed down on an edge** (the old gesture, `climb_over` 0.30 m): presses B, again every half second while
  they stay down and he still hangs. **On top every time** (`ld-gesture`, `over7*`).
- **B while hanging, looking toward the wall** (at the edge, over it, or up it, at any height): the stick goes to the
  game at rest, so he pulls over. On top with the head level and 20, 40 and 60 degrees up (`ld-p0` to `ld-p60`), and
  with a hand pull pushing the stick into the wall at the moment of the press (`ld-own`).
- **B while hanging, looking more than 45 degrees along the wall**: the stick goes that way; on the test ledge he
  pulled over anyway (`ld-side`).
- **B while hanging, looking away from the wall**: the stick goes away from it. On the test ledge this went two ways
  in two runs: a hop and back on the edge (`ld-away`), and a leap off the wall, falling about 4 units (`lb-away`).
- **B while hanging with your own left stick pushed, looking toward the wall**: your stick is rested too, and he
  pulls over (`own2-*`: on top with the stick into the wall, along it either way). A first version left your stick
  alone there, meant as a leap up a wall with no top, and it bounced him back onto the edge (`own-*`, on build
  `ec11920b`, never played): dropped. A ledge with no top above it is in no save state, so what B does there is untried.
- **While he pulls himself over** (modes `9fa0`, `9a48`), after a pull-over press: the left stick, yours included,
  reaches the game at rest.

## The jump by the gaze

| He is | He looks | The stick while B is down | Measured |
| --- | --- | --- | --- |
| Holding fur or a wall | At the surface (any height) | Up the surface | 0.86 to 0.97 units up, caught again (`fz-atwall`, `fz-atup`) |
| Holding | More than 30 degrees along the surface | That side, and up as far as he looks up | A hop of 0.2 to 0.4 up and 0.2 to the side; the game's own sideways jump on fur is that short (`fz-along`, `fz-alongback`) |
| Holding | Away from the surface (more than 30 degrees past side-on) | Off the surface | Left the colossus, 2.6 units out and falling (`fz-away`) |
| Hanging from an edge | - | See "The ledge" | - |
| Standing or walking | Up to 45 degrees up or down | Ahead where he looks. If his body faces more than 25 degrees off, B waits while the stick turns him: 0.3 s for 90 degrees, less for less | Landed within 1 degree of the gaze with the head 90 and 45 degrees from his body (`fk-h90`, `fk-h45`). Without the wait: 74 degrees off (`fj-on`) |
| Standing or walking | More than 45 degrees up or down | None: a jump straight up | `fk-steep` |
| Anywhere else (running, crouched, on the horse, in a menu, a cutscene) | - | Your own stick, as before | - |

It sets the jump's way. How far he jumps is the game's. The aim is taken at the moment B goes down and kept for half
a second. The game's pause menu: the aim is only made on frames the game builds its camera, and a stale aim is
dropped after 0.2 s, so B in the pause menu should be the game's own. That is from the code; no run tried it.

## Tests

On the final source (test builds `ab3fa5d0` and, after the last change, `cbce1e8f`), 0 crash lines and 0 stall lines in every run:

- Regression set (`tools/checks/regress.sh`): 8 of 8 runs clean (stab, no stab, bow, sword, the menu with the two new rows and quick save, the headset's own recentre, the camera, the old climbing).
- Ledge: `ld-p0`, `ld-p20`, `ld-p40`, `ld-p60`, `ld-side`, `ld-own`, `ld-gesture`: on top in all seven. `ld-away`:
  a hop and back on the edge. Your own stick pushed three ways (`own2-*`, on the build after the last change): on
  top in all three.
- Fur: `fz-atwall`, `fz-atup` (up, caught), `fz-along`, `fz-alongback` (short hops), `fz-away` (off).
- On foot: `fk-h90`, `fk-h45`, `fk-steep`.
- Pictures: `pic-over` (both eyes across a pull-over), `pw-old` against `pw-new` (hanging with the bow out; see below).
- The installed build: `81d56aa5` from the same save states (ledge also with your own stick into the wall: on top): on the ledge, B looking 30 degrees up the wall and the hands pushed down both put him on top; on the fur, B looking at it leapt him 0.78 units up and he caught hold, the hands 0.066 from the wrists on every frame; on foot with the head 90 degrees from his body he landed where the gaze pointed. 0 crash and 0 stall lines.

## Off switches

| Menu row | Setting | Off does |
| --- | --- | --- |
| Jump goes where you look | `jump_gaze` / `SOTC_VR_JUMP_GAZE=0` | The stick decides, as before |
| Hanging from a ledge: pushing the hands down presses jump | `climb_over_jump` / `SOTC_VR_CLIMB_OVER_JUMP=1` | OFF by default since `ee83c57f` (it jumped without the player asking). On: the gesture presses B |

Without a menu row (launch switches only, `play-vr.cmd --set ...`): `SOTC_VR_OVER_STICK=1` (the stick is passed on while he pulls over), `SOTC_VR_KEEPOUT_CATCH=0`
(the fur guard at rest only), `SOTC_VR_JUMP_LEAD=<s>` (the wait on foot for 90 degrees; 0: none). Test switches:
`SOTC_VR_TEST_HAND_OLD=1` (the hand bug back), `SOTC_VR_TEST_STICK_UP_OLD=1` (a way up is sent as "forward for the
head" again), `SOTC_VR_TEST_JUMP_AT=<game frame>` (B pressed then, `[vr-jump]` lines of where his root went),
`SOTC_VR_TEST_EDGE_STICK=<right>,<forward>` and `SOTC_VR_TEST_EDGE_LOG=1` (on an edge), `SOTC_VR_TEST_JUMP_LOG=1`.

## Also changed

- A way "up" for the stick (the edge moves, a jump up a surface) is sent as the way into the surface he holds, not as
  "forward for the head". With the head square to the wall they are the same; with the head turned along it the old
  one pointed along the wall. No run showed a difference on the test ledge, where the stick does not pull him over.
- Menu rows moved: two new rows after "Hand over hand" (`climb_over_jump`, then `jump_gaze`); quick save and load
  are two rows further down; `regress.sh` follows.

## Still open

- His body lags the view while climbing; the game catches where his body is, not where the hand is.
- The hand glitch on the horse: cause unknown.
- The white stroke below his arm while he hangs with the bow out (the "white beam" of `625c825f`'s notes; the
  bow's string, my guess): drawn by `ded030c5` the same way (near-white pixels 1215 against 1071 in the same 16
  pictures), so not new, and not fixed.
- Looking away from a ledge's wall and pressing B: once a hop back onto the edge, once a leap off.
- The hands-down gesture presses B every half second while the hands stay down and he still hangs: on a ledge with
  nothing above it, untried. The menu row "Hanging from a ledge: pushing the hands down presses jump" turns it off.
- The fur guard moves the view out 10 to 20 cm in one step while he catches hold: how that looks in the headset is
  not known.
- The freeze of `625c825f` (2026-12-19, on a wall): cause unknown; none in the two sessions since.
- Bow string, sword sticking in, the game's own menus in VR, half-resolution shadows: not begun.
