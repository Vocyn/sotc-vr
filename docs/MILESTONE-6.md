# Milestone 6, first part: the stab that follows the game, and climbing with the hands

**Status: superseded by the second part, [MILESTONE-6B.md](MILESTONE-6B.md). Build `dc71cfec` was PLAYED 2026-12-19 11:45 to 11:53 (the player: "unplayable": pulls did not climb, the sword stabbed on every reach; the recentre fix worked) and is kept at `build\out\vr-m6a`.** At the time: It was tested without the headset only (scripted hands, from
save states at the first colossus). The build played before it, `5e0dc05b` (played 2026-12-19: "climbing and stabbing is
unbearable"), is kept at `build\out\vr-m5b`. To go back: copy `build\out\vr-m5b\game.exe` over `build\out\vr\game.exe`.

Labels: [proven] shown by a run named here, [reported] said by the player, [guess] not shown.

## What the player asked for (2026-12-19, after the fourth session)

"closed, currently climbing and stabbing is unbearable. add the next stage of physical climbing and remove the smooting.
for the climbing i want to unbind the current grab and make it so i actually grab ledges and the monster and use my hands
to go in different directions, i move off of my hands. how could we fix the stab. then try to optimize everything, this is
a ps2 game ik you can get it to run amazing while keeping the same visual details. also one thing the game rendered to the
way the character was moving not to where i was looking."

## What changed

| Asked | Done | Shown |
|---|---|---|
| Remove the smoothing | `CLIMB_STEADY` is 0 by default (the menu row stays, off) | [proven] the default |
| Fix the stab | Rewritten to follow the game's own state (below) | [proven] without the headset: over the last eight runs 71 raises of the hand gave 64 strikes begun and 60 that did damage (the installed build: 10 raises, 9 strikes, 8 damage; the worst run, shaken most of the time: 7 raises, 3 damage). Four strikes were cut by the game after one frame, cause not found |
| Unbind the grab | A squeeze is the game's grab only when the hand takes hold: reached out, in the air, or while he hangs | [proven] a squeeze with the hand at rest is refused and he does not crouch (run r-grab) |
| Climb off the hands | A pull of a holding hand pushes the game's stick that way; the holding hand is the game's own hand on the surface | [proven] he keeps hold through hand over hand, and the stick is pushed the right way. **Not shown: that he moves.** Where the test state hangs (the first colossus's calf, shaken about half the time) the plain stick made two climbing moves in 36 s and a pull one or none (the installed build: none in 28 s of pulling): too few to compare |
| Grab ledges | Same rule as the colossus (the game's own grab, R1) | not run at a ledge |
| Optimise | The cause of the slowdown at the colossus was measured. No gain yet | [proven] the measurements below |
| The view following the character | Not understood. Looking four ways while running at the colossus showed nothing missing (run vd1) | open: one question to the player |
| (not asked) | VR menu rows: climbing settings, quick save and its load | [proven] run r-menu: saved and loaded |

## The stab: how it works now

The game's stab is two presses of Square, and only while he hangs at rest:

1. Square: he draws the sword back (the game's state `018d9ef8`). The charge grows while it is back.
2. Square again: he strikes (`018d9f10`, 9 frames), then the hit sound and the damage.

What made it unbearable in `5e0dc05b` [proven by runs sb1, hs2, hs4, hs6]:

- While the colossus shakes him (`018d9f40`, `018d9f58`; on the calf about half the time) the game ignores Square and
  drops a sword that was back. The old gesture counted its own presses, so after the first shake a raise struck and a
  plunge drew back.
- The game lets a strike land only once its drawing back is done: struck 11 frames after, 2 hits of 15; 14 frames, 9 of 9.
- With the sword arm on its controller the game ends the strike in a frame or two and nothing lands: 2 hits of 8. With
  the arm the game's own from the moment the sword is back, 17 of 17. Why is not known.

So now:

- **Hand up** (the right hand raised 25 cm, the left holding on): the sword is wanted back. Square is sent whenever he
  hangs at rest and the sword is not back, again after every shake, for as long as the hand stays up. A tick in the right
  controller when the sword goes back, then four ticks a second that grow with the charge.
- **Hand down** (30 cm): Square, if the sword has been back 16 frames. A strong buzz.
- If the hand came down while the sword was not back (a shake, or too quick), a quick stab is owed for 1.2 s and made as
  soon as the game allows.
- While the sword is back and while it strikes, the sword arm is the game's own arm (raised, then striking). The rest of
  the time it follows the controller.

Not done: the sword sticking in, and the hit landing where the hand lands. The strike is still the game's animation.

## Climbing with the hands

`CLIMB_HANDS` (on by default; the menu row "Climb with the hands"; off brings back "any squeeze grabs, the stick climbs").

- **Taking hold.** A new squeeze of a grip is the game's grab (R1) when the hand is reached out (from 20 cm under the
  eyes up, or 45 cm out from the head), when he is in the air, or when he hangs already. A squeeze held from the ground
  takes hold once he is in the air (squeeze, then jump, still works). A squeeze with the hand at rest is refused and
  logged with the hand's place. Letting go with both hands lets go.
- **Moving.** While he hangs, a holding hand that is moved pushes the game's left stick the other way: pull down or toward
  you to go up or onward, push the hand left to go right. 22 cm is the whole stick (`CLIMB_PULL`). A pull is used up over
  1.5 s of climbing (`CLIMB_EASE`) and is kept while the colossus shakes him. Two holding hands are averaged. The stick
  itself still works and is added.
- **The hand.** A hand that holds while he hangs is the game's own hand on the fur or the ledge (`SOTC_VR_CLIMB_PIN=0`:
  it stays on the controller). The other hand follows its controller.
- **The view.** It moves as his body moves. `CLIMB_VIEW` (0 by default, a menu row) moves the view with the pull at once;
  it is off because it is not shown that his body follows closely enough, and where the game cannot climb the view would
  slide out and spring back.
- The bow's string is not taken while he hangs.
- **What the log tells after a session.** Each climbing move the game begins is a line `[vr-climb] ... the game began a climbing move`, with what the pull pushed and what the player's own stick pushed at that moment; the `so far` line counts them. A session with pulls and no such lines means the pull does not climb him.

This is the plan's stage 1 (the hand's move becomes the stick's). Stage 2 (each hand's point stored on the surface, the
body hung from it) is not built.

## Speed at the first colossus

Measured without the headset at the arena (state slot 3), eyes 2064 x 2188, 72 Hz, RTX 5060 Ti:

- GPU 12 ms a frame of a 13.9 ms budget; in the headset 14 to 20 ms there, hence 46 to 66 frames a second [proven, session
  log 2026-12-19].
- The time follows the picture's size: 5.5 ms at a quarter of the pixels, 20 ms at twice [proven, run pf1].
- By stage, a left eye pass of 5.6 ms (`SOTC_VR_PROF=1`, run pf2): the colossus's four shadow volumes 2.3 ms (pure fill:
  0.58 ms at a quarter of the pixels); 67 alpha-tested draws (fur) 1.1 ms, which does not change with the picture's size;
  the rest of the world, about 930 draws, 1.2 ms.
- Tried, no gain: counting the shadow by depth pass in place of depth fail; the GPU's depth bounds test on the volumes
  (`SOTC_VR_SHADOW_BOUNDS=1`, off by default).

The one real lever found is the shadow volumes' fill, and only a smaller picture for the shadow count lowers it (the
shadows' edges would be softer; half the eye's size is still twice the PS2's own). Not built: it changes how the shadows
look, so it is the player's call.

## Added after the player's answer (2026-12-19, same build line)

The player on the view: "i would strafe running backwards while looking forwards and it would load behind me, also
sometimes i would get offcenter and recerntering just put me in the wrong spot".

### The game's own camera turns after the head (`CAM_FOLLOW`, on; menu row; on foot only)

The game culls for the head already (its camera's matrices are turned and widened), but some of what it draws it still
decides from its own chase camera, and that camera swings round behind him as he runs.

- [proven] Running backwards with the head looking forward, the game's camera ends 180 degrees from the view (run
  lb-back); strafing, 90 to 100.
- [proven] With the game's camera 90 degrees from the head, the trees and the sun's shafts before the eyes are not drawn;
  with the camera following they are (runs ht0, ht1; picture (a game capture, not in the repository) `docs/img/cam-follow-before-after.png`). The dust at the
  colossus's feet is thinner too (runs lb-off180, lb-off0).
- Now the game's right stick is pushed by the angle between the head's look and the game's camera (nothing within 5
  degrees, all the way from 34). [proven] Running backwards the camera stays about 25 degrees off; standing, under 1.
  All four stick directions move him as before (run mv, follow on against off: the same figures).
- No smear or change of light seen in the frames after a 90 degree turn of the head (runs ht0, ht1).
- The stick's sense depends on the game's camera option (normal or reversed), which the mod does not read: if the camera
  goes the wrong way under a full push for 1.5 s the sense is turned over and logged ([proven] run sgn, started reversed).
- Not while he holds on (the game's camera is its own there; a push it did not answer turned the sense over and over and
  he came off 7 times in a run before this was excluded), not on the horse (the stick there is the horse's and goes by
  the camera), not with the menu open.
- Not shown: that this is all of what the player saw. The test states are in the colossus's arena; open country was not
  run. Two other ideas were tried and taken out again: the game's view matrix replaced by the head's (his body was drawn
  away from the view), and the characters' update rate measured with the head's view (no change seen).
- `SOTC_VR_CAM_FOLLOW=0`, or the menu row "The game's own camera turns after my head", turns it off.

### The headset's own recentre

In the session of 2026-12-19 the headset's recentre was used three times (log lines `recentred: yaw 0.1 deg, head at
0.00 0.00 0.00`). Each time:

- the mod turned the play space by the new pose's turn against the old space's (63 degrees at the second one) where the
  head had been 158 degrees the other way: the view came out facing about 140 degrees wrong [proven from the log: the
  play space's forward before and after, less three 30 degree snap turns, is 63.3 degrees];
- the player's height was measured again, mid-fight (1.78 m, then 1.71, then 1.63: the world's scale changed by 8 %);
- a sword swing was counted 0.1 s later (the hands' poses jumped with the space).

Now the jump of the head's pose is seen (by its speed, over 10 m/s or 1500 degrees a second, or by any change while the
runtime's event waits) and the play space is carried across it, so the view keeps its place and its way; the height is
measured only at the start and at the menu's own recentre; swings are refused for 0.6 s after any recentre; a holding
hand's anchor is taken again. [proven with a scripted head: a space change of 140 degrees and 0.7 m, the event before,
with and after the jump: the same picture before and after, one recentre, no swing, no height read (runs rc0, rc-0.4,
rc0.3)]. Not run on the real runtime: the event's fields are logged (`the runtime tells of a reference space change`).
Why the player was off centre in the first place was not found.

## New settings

| Setting (`play-vr.cmd --set SOTC_VR_...`) | Default | Menu row |
|---|---|---|
| `CLIMB_HANDS` | 1 | Climb with the hands |
| `CLIMB_REACH_UP` (m from the eyes, down negative) | -0.20 | A squeezed hand takes hold from this height |
| `CLIMB_REACH_OUT` (m) | 0.45 | Or from this far out from the head |
| `CLIMB_PULL` (m) | 0.22 | Pull of the hand for a full climbing move |
| `CLIMB_EASE` (s) | 1.5 | Seconds a pull keeps him climbing |
| `CLIMB_VIEW` (0 to 1) | 0 | How much a pull moves the view at once |
| `CLIMB_STEADY` (s) | 0 (was 0.35) | Steady view while holding on |
| `CLIMB_PIN` | 1 | none |
| `STAB_ARM` (0 neither arm, 1 the sword arm, 2 both given to the game for the stab) | 1 | none |
| `CAM_FOLLOW` (0 off; the sign is the stick's sense) | 1 | The game's own camera turns after my head |
| `QUICK_SLOT` | 0 | Quick save here / Load the quick save (the port's own, F5 and F8 on the keyboard) |
| `PROF`, `SHADOW_BOUNDS` | off | none |

## Tests from save states

The port's save states work on Windows in the VR build. `tools\state_run.py <slot>` starts a test from one in
`run\states` (never commit or upload them: they hold the game's memory): 1 the temple, 2 the first colossus's canyon,
3 its arena, 4 holding on to its calf. Scripted hands: `SOTC_VR_FAKE_HANDS=stab` or `climb`
(`SOTC_VR_FAKE_CLIMB_X`, `_Y`: which way the hand pulls).

## Checked on foot

The same route from the start of the game on the build played before (`5e0dc05b`) and on this source: 3 swings counted and 2 arrows let go on both. From the canyon state on the installed build: 5 swings, 6 arrows, the menu's rows answer.

## Known problems

- Hand climbing is not shown to move him (see the table). Ledges were not run.
- In three of the eight last stab runs the game cut a strike after one frame, four strikes in all; cause not found.
- Holding on to the calf, the view looks where the room's front is, not at the fur: turn the head.
- The player's saved lean distance (5 cm) is kept while he hangs; not tested against climbing.

## What to try, in order

1. At the colossus, jump (B) and squeeze a grip in the air, or reach a hand up and squeeze.
2. Holding on with the left hand, raise the right hand with the sword: ticks begin. Bring it down.
3. Holding on, move the holding hand down, then left and right, and see whether he climbs.
4. Menu held 1 s: "Quick save here" near the colossus, so the next try starts there.
5. If the grab or the climbing is worse than before: menu, "Climb with the hands" off.

## Still owed

The bow's string following the hand; the sword sticking in and the hit where it lands; which game menus fail in VR;
climbing stage 2; the shadow count at a smaller size if wanted; the port's path as a default in `build\build.py` and
`tools\run.py` before the repository goes public; a git identity (nothing is committed).
