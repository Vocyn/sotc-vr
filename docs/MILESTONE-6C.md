# Milestone 6, third part: the view hangs from the hand that holds

**Superseded by [MILESTONE-6D.md](MILESTONE-6D.md): build `ded030c5` is installed now (unplayed); `d1b75b9b` is kept at `build\out\vr-m6d`.**

**Status then: build `625c825f` was PLAYED 2026-12-19 about 16:20 for 3.5 minutes and FROZE on a grass wall (see "The
freeze" at the end). Installed now: `d1b75b9b` (the same climbing; the mod's own calls into the game now always run
to their end; a stall watch that writes what the game waits for if it freezes), PLAYED 2026-12-19 19:32 to 19:50
(18 minutes, no freeze; the player's account not in yet). The freeze is not
reproduced and its cause is not known. `625c825f` is kept at `build\out\vr-m6c`.** Both
tested without the headset only (scripted hands, from save states). Build `97ac775b` (the second part, [MILESTONE-6B.md](MILESTONE-6B.md)) was PLAYED 2026-12-19 about 14:00
and is kept at `build\out\vr-m6b`; `dc71cfec` (played) is at `build\out\vr-m6a`, `5e0dc05b` (played) at
`build\out\vr-m5b`.

## What the player said after `97ac775b`

> it works better but still unbearable. when i grab i want to be tied to what i grab and be meaningful about it, when
> i grab a ledge i dont wnat to drag behind i want to move where i grab. on the calf i would grab and drag behind it i
> want o be where i grab so i know what im grabbing because i cant tell if im grabbing a ledge or the calf on the
> monster. also the playermodel can be atrocious sometimes like it gets in the way, remove the hair sstill on the
> head, and sometimes ill get offcenter and itll keep me offcenter so i have to use metas centering button, try and
> fix it and make a option in settings for just arms. also sometimes theres this weird texture stretiching bg.

("bg" is "bug", the player said afterwards: "not backroungs i meant bug stretched textures bug".)

What the log of that session (`run\vr\session-2026-12-19c-97ac775b.log`, no recording) adds:

- Held on for 6000 frames, 3337 of them shaken or striking. The hands pulled 51 m, his body was sent 29 m.
- A holding hand was 0.55 m from its place on the colossus on average and 2.1 m at worst. That is the "drag behind":
  in `97ac775b` the view rode his body, and his body chased the hands.
- Ledges were reached (hung from an edge 13 times, pulled over 10 times).
- The headset's own recentre was used 5 times in play and once on the cutscene screen. The log does not say what was
  off before any of them (see "Off-centre" below).

## What changed

### The view is tied to the hold, his body comes after (`CLIMB_PHYSICAL`, on)

- When a squeezed hand takes hold, the mod keeps **the point of the surface under that hand**. On the colossus this is
  a point of its skin, kept the way the game keeps his own hold (a "geometry pointer": collision object, polygon and
  two coordinates on it; the game's own routine at `0x01132270` gives its place each frame). It rides the limb as the
  limb moves. Off the colossus it is a place in the world.
- **The play space hangs from the held hands.** The view is wherever the real head is from the real hand, with the hand
  on its point. Pull the hand down 20 cm and the view rises 20 cm, in that frame, whatever his body does. A shake of
  the colossus moves the point and the view with it, rigidly; his body swings on its own and the view does not swing
  with it.
- **The first grab lands on what the game grabbed** (`CLIMB_SNAP`, on). Once he hangs still, the hold is moved so the
  hand is where the game's own hand grips, and the view glides there (0.3 to 0.5 m in the runs). After that the hands
  hold wherever they are put.
- **His body follows on the surface.** The game holds him by a surface point of his own. The game's slide routine
  (`xzfit`, as in the second part) is sent to bring that point to the middle of the holds. It starts when his point is
  20 cm short and stops at 6 cm. Tighter than that only fought the game: on a walking colossus the game itself sways
  his point 5 to 12 cm either way with the stick at rest, and lowers his body 10 cm whenever the stick is let go.
- **If his body cannot come** (a place the game will not climb), the holds slip toward him once they are 0.70 m apart
  and the controller ticks. The view is never more than that from where the game has him.
- **The eyes stay out of the fur**: the view comes no nearer the surface than his own head hangs from it, less 5 cm.
- **His arms** hang from shoulders placed under the real head while a hand holds and his body is not drawn (18 cm to
  the side, 24 cm under the eyes, 10 cm behind them), both of them, also the arm no controller leads. So they reach
  the hands from where the player's own shoulders are, not from his swinging body. With his whole body drawn the arms
  stay on his body's shoulders: skin between an arm and a chest that are apart would be pulled across the view.

### Ledges (`CLIMB_LEDGES`, **off** by default; run without the headset since, see "The freeze")

The same tie is written for hanging from a ledge's edge: the view hangs from the hand, and his body is moved by the
game's own ledge moves (the stick pushed along the edge when the view is 10 cm to one side of him, pushed up to climb
over when the hands are pushed down so the view is 30 cm above him, `CLIMB_OVER`).

**No test reached a ledge**, so this code has not run once and it is switched off. Three scripted climbs up the calf
(two by button, one by the hands for 70 s with the grip kept full) never came to the platform's edge, and the session
log has no place of a ledge to start from. With it off a ledge is climbed as in `97ac775b`: the tie lets go when he
takes the edge, and the thumbstick or the old hand pulls climb it. The menu row "Ledges too" turns it on.

To test it a save state hanging from a ledge is needed: in the headset, hang from any ledge and use the VR menu's
"Quick save here".

### His body in the view (`BODY_SHOW`, menu row "His body in the view")

- **Only his arms while holding on** (the default), **only his arms always**, or **his whole body**.
- Arms only: every part of his own model that is not an arm or a hand is drawn into a point (a collar bone's share
  into its shoulder, so the arm closes on itself). His cloak and a separate piece of his trunk (two more models on his
  skeleton) are left out by the game's own "not drawn" answer, and so are the things he wears and does not hold: the
  sheathed sword, the quiver, its 14 arrows. Held or worn is told by where the thing is: within 12 cm of a hand's
  bones it is held; nearer his trunk than any hand it is worn. What a hand holds stays.
- **The hair.** His face and hair are one model carried by his head joint. Its skin was already drawn into a point;
  its hair is not skin and stayed. The whole model is now left out in first person whenever his head is hidden
  (pictures: run `hd`, the dark red tuft and the head's shadow shape are gone with it hidden).

### Off-centre: not fixed, now logged

The log of the session could not say what was off. Before the six recentres: on foot standing or walking three times,
just after being knocked down twice, on the cutscene screen once; the real head was turned 36 to 172 degrees from the
headset's own forward each time. The head was never more than 0.16 m from his body along the floor in the whole
session (the lean leash is 5 cm), so it was not the place along the floor. Up and down the view is free for 0.45 m and
only a recentre puts that back, which is one thing it could be; his body turned against the view is another. A guess
was not built.

From this build on, every recentre writes a `[vr-centre]` line: the control mode, where the head was in the play
space, the head's and his body's turn, and how far the view was from his drawn head and which way.

### The stretched textures bug: one found, cause not

No recording was made and the log has nothing that names it. Looking for anything stretched, the test pictures were
counted for near-white pixels (`tools\checks\white.py`: the lower 70 % of each picture, scaled to an eighth).

What they show, holding on to the calf with the bow out, scripted hands, about 120 pictures a run:

| Run | Program and setting | Pictures with a white beam |
|---|---|---|
| `wC` | **the played `97ac775b`** | 6 of 136 |
| `wB`, `wE`, `wI`, `wM` | new, his whole body drawn (also with every other model near him left out, with his head not hidden, with arm stretching off) | 3 to 8 of about 115 each |
| `wJ` | new, whole body, his arms left to the game (`HANDS=0`) | 0 of 151 |
| `wG` | new, whole body, his own model left out | 0 of 132 |
| `wA`, `wA2`, `wF` | **new, as installed (only his arms while holding on)**, bow out and sword out | 0 of 339 |
| `wN` | new, on foot with the bow (whole body) | 0 of 102 |

The beam is white, straight, and starts at his wrist where the thumb should be; in some pictures it is a white spike
with shaded sides. It crosses the whole view. So: something of his own model is pulled out to a far point while his
arms follow the controllers and he holds on. Ruled out by the runs above: the weapons and the cloak, the hidden head,
the arm's stretch. **Which piece it is and why was not found** (two probes of his bones at draw time said nothing
useful and were taken out again). With only his arms drawn it does not show, and that is the default while holding on.
With "his whole body" chosen it will still show while holding on. Looked at by eye afterwards (38 and 28 pictures of the installed view): with the bow out, a few pictures still show arrows of the quiver beside the hand and two a thin pale line; with the sword out, three show a thin black sliver. What those are was not looked into.

Whether this is what the player saw is a guess: it was in the build they played, in about one picture in twenty while
holding on. If theirs was on the world or on foot, it is something else and still unfound.

An earlier reading of the same pictures was wrong twice and is corrected here: the white bars were first taken for
the skin between two arms that were apart, then for the sheathed sword and the quiver. Both things were real and both
are fixed (see above), but neither was the beam.

### Speed while holding on: slower than before

One set of runs, back to back from the same save state, second half of each: the played `97ac775b` 56 to 59 game
frames a second (graphics card 13 to 15 ms a frame); the new program 41 to 47 (21 to 27 ms); the new program with
"The hands move him" off, 59 (13 ms). Other runs of the new program, with the hands pulling another way, made 51 to
55 (16 to 18 ms). The mod's own work is not it: timed by part it is 0.06 ms a frame. The time is on the graphics
card, with the same number of draws, and it changes with where the view is. A guess, not checked: the tied view sits
a hand's length from the fur, and the fur fills the picture. Whether the headset shows the same is not known.

## How it was tested

All without the headset, from the save state on Valus's calf (slot 4), with scripted hands that tremble 1 cm.

| Run | Hands | Result |
|---|---|---|
| `f5` | held still, swapping hands every 2 s, 20 s | stick pushed on 193 of 900 frames (332 to 664 before the wide dead zone); 6.1 m sent; 14 slips, 0.43 m; grip gauge 32 left; he ended 1.2 m from where he started, all of it Valus walking; no fall |
| `f2` | pulling down, 20 s | he ended 3.1 m from where he started (1.2 m of that is Valus walking, see `f5`); hand over hand 14 holds; 78 slips, 1.42 m; the slide sent on 275 frames, not moved on 45; grip gauge 19.5 left; no fall |
| `lg3` | pulling down for 70 s, grip kept full | his root 4.4 m up at most; then he could go no higher (the slide was sent on 1337 frames and did not move him on 627) and the holds slipped 482 times, 10.4 m in all; he was thrown off in shakes 4 times, caught the fur again 3 times and fell to the ground the fourth; never a ledge |
| `y3` (earlier program) | pulling sideways, 20 s | he went 1.4 m at most; the game refused the slide on 51 frames and the holds slipped 78 times (2.1 m). That this is the fur's end is a guess |
| `ph1` (earlier) | button hold, nothing sent | his body is not a frame behind the surface (0.02 frames of lag); it sways 1 cm a frame on its own |
| `x6` (earlier) | held still | with the stick at rest the game moves his own point (its coordinates change with nothing sent) |

**The slips are the new form of the drag.** Where the game will not take his body (the fur's end, a shake), the
holds give way toward him, each with a tick of the controller. Climbing where the fur goes on, it is a few a second;
against the fur's end it does not stop.

Colossus shakes took half of every run (15 in 20 s): the state begins with Valus walking.

"From where he started" is measured in the world, so it counts Valus's own walking too.

The view from his body in these runs is 0.6 to 0.8 m at rest. That number is not the drag of the session: the view is
on the hold by construction, and his body hangs where the game puts it (over his point while climbing, half a metre
under it at rest). In the arms-only view his body is not drawn.

Not shown by any run: that it feels right in the headset; ledges; what a real hand does that a scripted one does not.

## Regression before the install

On the test program of the same source (`dce39182`), eight runs, 0 crash lines in each:

- stab with the right trigger held: 4 charges, 3 stabs; with the trigger never held: 0 stabs, 5 reaches refused;
- bow: 6 arrows, all along the hands' line; sword on foot: 5 swings counted;
- VR menu: the new rows toggle; "Quick save here" pressed from the menu saved (the load row was not pressed);
- the headset's own recentre, simulated: the view kept its place and its way;
- running with the head turned: the camera's sense never turned over;
- "The hands move him" off: the old climbing still climbs (2.1 m up in 10 s).

On the installed `625c825f` itself: a 13 s hold on the calf and a 9 s stand in the arena, 0 crash lines.

## Off switches

VR menu rows, all kept: "The hands move him where they pull" (off: the old stick-push climbing), "A grab brings the
hand onto what he took hold of", "Ledges too" (off by default; the player switched it on in the menu on 2026-12-19, so their saved settings have it on), "His body in the view", "Stab only with the right
trigger held", "Climb with the hands". Fallback programs: `build\out\vr-m6b` (`97ac775b`), `vr-m6a` (`dc71cfec`), `vr-m5b`
(`5e0dc05b`).

## Still open

- Shakes are not prevented (where the game decides them is not found). The view no longer swings with his body in
  them; it goes with the limb.
- Ledges: run without the headset only (see "The freeze"), off by default. Off-centre: not diagnosed. The white beam: its cause not found; whether it is the
  player's stretched textures is not known.
- Holding on is slower than in `97ac775b` in the test runs (see "Speed while holding on").
- The grip gauge still runs down while he climbs; holding still now costs about half of what it did.
- Older: the bow string following the hand, the sword sticking in, the game's own menus in the headset, speed on the
  colossus.

## The freeze (2026-12-19, build `625c825f`)

The player's words: "game fully froze", "when climbing on grass", "wall". The session's log is kept at
`run\vr\session-2026-12-19d-625c825f.log`.

### What the log shows [proven]

In the menu they had chosen "his whole body" and switched "Ledges too" on. At game frame 10535 the left hand took hold
in the air at the arena's grass wall (his place -299.2 5.1 288.9), frame 10630 he came to rest on it (mode `9EB0`),
and frame 10653 was the last game frame. After it: the game thread used 0 % of a core, the headset went on being
served the last picture 72 times a second, the game's interrupts went on being served, and when the window was
closed the game thread returned in the ordinary way. No crash line. An earlier hold in
the same session (frame 8601, right hand, 2.7 s) had not frozen.

### What kind of freeze it was

[proven] The interrupts are served by the game's host thread itself (`EeScheduler::dispatchIrq`), so that thread was
alive and none of the emulated console's threads but the idle one had anything to run.

[reading, not shown] The game's own main thread, inside the emulated console, waited for something that never came.
Putting that thread to sleep on purpose (`SOTC_VR_TEST_GUEST_BLOCK=<game frame>`, run `gb1`) gives the same picture
in every point the log has: 0 game frames, 0 % of a core, interrupts served. Not shown: that it was the main thread,
that it waited and had not ended, or that what it waited for was inside the game (a wait on one of the port's own
worker threads would look the same in that log). No scripted run froze.

### What it is not [proven by runs]

- Not the game's "recover point". `GetGeometryPointerQuatPos` goes there when a hold point's kind is not one of its
  eleven, and the mod's question never checked the kind. Forced 967 times from the mod's question with the guards
  off: the game ran on (`bg2`). Forced on his own hold point, so that the game's own code met it: he fell off the
  wall and the game ran on (`own1`). The guards stay in as a net and every visit is logged.
- Not the wall, the settings, one hand or the head's turn as far as scripted hands can show: fifteen runs at the
  same place (still hands, pulling down to the ledge, sideways, pulling up, the player's own saved settings, left
  hand only, the head turned 90 and 135 degrees) and none froze.
- Not shown either way: a number that is not one in the slide. The run meant to send one (`sn1`) has no line
  proving it arrived. A guard was added all the same.
- The renderer's hand-over to the headset loop was read and no hole found; with the game thread alive it is out.

### A defect found on the way, and repaired (whether it made the freeze is NOT known)

The game's scheduler can cut any game routine short at a call inside it, when an interrupt is due: the routine
returns at once, half done, and is gone on with later. The mod did not know this, in two places:

- **Its own calls into the game** (a held point's place, the bow's drawn matrix, the horse and colossus getters)
  were made on a copy of the registers. Cut short, such a call was simply dropped half done. Counted now: 34 such
  calls in a 35 s hold with the stab hands (`r-stab`), 6 on the wall (`v1`), 0 in 610 000 in another run (`rp1`): it
  depends on the moment. They are now run on to their end (`guestCall`, `guestFinish`); in every run since, all were
  ("0 not").
- **The mod's step each frame** runs after the game's camera manager. In 4 to 22 frames of each run (up to 1 in 50)
  the manager came back cut short and the step ran on a half-made camera, wrote the stick and his body's targets,
  and the manager then finished afterwards. The manager is now run on to its end first (the interrupt that was
  due waits that much longer: 1 400 to 9 000 steps of the game's code each time, not timed; a guess is under 1 ms).
  `SOTC_VR_TEST_NO_FINISH=1` turns this off.

No semaphore or other lock was found in the routines the mod calls (their call tree was walked), so a dropped call
leaving something locked is not shown. `[vr-cut]` lines every 600 frames give the counts.

### What was added to catch it next time

The stall watch (`[vr-stall]` lines): when the headset loop has had no new game frame for 3 s, and again after
15 s, it writes the mod's last door on the game thread, that thread's call stack, every other thread's, and the
table of the game's own threads from its scheduler: which waits, for what (sleep, semaphore number, event flag),
and where. `python tools\checks\resolve.py <the game.exe that made the log> <log>` puts names to the addresses,
the game's own routines included. Tried on a host thread stopped for 8 s (`SOTC_VR_TEST_HANG`) and on the forced
sleep above: both reports named the place. It counts a round as alive when the game handed a frame over, drawn
or held back (a cut still loading). In four real sessions the headset loop's ten-second counts of new game frames
never fell under 37.8 a second (344 counts), so no pause near 3 s happened there outside the freeze; boot, a state
load and an open VR menu wrote no report in the test runs. Loading a save or a long cut in the headset: not tried. `SOTC_VR_STALL_SECONDS=0` turns it
off. Risk: each thread is held still for the moment its stack is read.

**If it freezes again: leave it frozen for 20 s before closing the window**, so that both reports are written.

### Found on the way

The grass wall climbs with scripted hands: pulling down he went 2.3 m up and took the ledge (mode `9FB8`, about
game frame 1350 to 1420 of the run). With "Ledges too" on the ledge code ran for the first time: he hung on the
edge's stick for up to 1155 frames and climbed over once (`fz5`, `us1`, `v1`), no crash line. A state hanging from
that ledge is in slot 5. The recipe: state 3, `SOTC_VR_ROUTE_TAIL="9390v:R1:900v"`,
`SOTC_VR_TEST_PLACE=-299.16,5.4,288.87@9400+20`, `SOTC_VR_FAKE_HANDS=climb`.

### Checks on the final source

Test program `a95e535d` (the source before the watch's last change): the regression's eight runs, 0 crash lines,
0 stall lines (stab with the trigger 5 charges and 5 stabs; without it none; bow 6 arrows; sword 5 swings; menu
quick save; recentre carried; the old climbing still there); the wall twice with the player's settings (to the
ledge and over; sideways). On the installed `d1b75b9b`: the wall with the player's settings (794 frames on the
ledge's stick, climbed over), 27 s on the calf (13 holds), the stab (5 charges, 4 stabs), the bow (6 arrows): 0
crash lines, 0 stall lines, 57 to 60 game frames a second; the forced sleep wrote both reports. Speed holding on,
`625c825f` against `8f20e546`, twice each: 57 to 60 in all four (no difference).

### The session after it (2026-12-19, 19:32 to 19:50, build `d1b75b9b`): no freeze

About 18 minutes, the longest so far; log `run\vr\session-2026-12-19e-d1b75b9b.log`, the screen from 19:40 on in
`run\vr\recordings\rec-20261219-194020-000.mkv` and `-001.mkv`. The player's account is not in yet. From the log:
0 crash lines, 0 stall reports, 0 visits to the recover point. Hands held for 20 100 frames, 227 holds taken; hung
from a ledge 22 times with "Ledges too" on (1 613 frames on the edge's stick, 12 climbs over begun, 7 pulled over):
the ledge code's first time in the headset. 21 charges, 13 stabs. His root ended 41.5 m above where he first hung.
The mod's own calls into the game were cut short 1 435 times and all run on to their end; the camera manager 753
times, all finished before the mod's step. In `625c825f` each of those calls would have been dropped half done;
that the freeze came from one is still not shown. Four recentres on foot, the head each time turned 63 to 99
degrees from the headset's forward and within 0.03 m of the play space's middle along the floor. Game frames a
second 59 for long stretches, 37 to 48 in four stretches.
