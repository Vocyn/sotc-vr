# Milestones 2 and 3: first person, and hands on the controllers

Written 2026-12-17. Port 1.2.38 (build id a498a90c857ae6361d0d8e92), USA disc SCUS-97472, RTX 5060 Ti, Ryzen 5 9600X.

**Status: played once (build `3c31163d`, 2026-12-17, 8.5 minutes, see "First headset session"). Build `d25e03d2`,
with that session's two fixes, was never played. `play-vr.cmd` now starts the milestone 4 build, which has those
fixes and four more asked for after the session: his body turning with the head, his size from the player's
height, the sword's tilt, and new holster places. See [MILESTONE-4.md](MILESTONE-4.md): where this page and that
one differ (the controls, the holsters, "his body turns under the view", "his arms are short"), that one is right.**
Both gates are judged in the headset:

- Milestone 2: "15 minutes of walking, riding and falling without discomfort."
- Milestone 3: "Hands match the controllers; animations hand over cleanly."

**Milestone 1's gate was not passed before this work began.** The player confirmed cutscenes in 3D, speed and the
sharp distance ("it worked"), then asked for milestones 2 and 3. Steadiness, scale and edges were never reported.
PLAN.md says not to start a milestone before the last one's gate passes; the player chose to go on, so those three
are still open and are now judged in first person too.

Labels: [proven] seen in a log or a picture of a run, [guess] reasoned but not seen.

## First headset session (2026-12-17, build `3c31163d`)

8.5 minutes; the last 2 min 50 s recorded from the PC window (`run\vr\recordings`, with a copy of the log). The
player's words: "start recording my screen so you can see the glitches", then "im done, read the log and watch the
recording". No verdict on either gate yet. They loaded a save, walked, used the sword and the bow, mounted Agro,
rode from the far south to the temple and dismounted.

From the log [proven]: 72 eye frames and 60 game frames a second (85 frames missed in all, most at loading
hitches); controllers tracked; first person left for a pause and a cutscene and came back each time; 12 hip-holster
squeezes, all taken and answered with one press; hands in a holster zone 71 times; about 30 % of frames with a hand
further out than his arm reaches.

Seen in the recording [proven], and what was done:

| What | Cause | Now |
|---|---|---|
| His own head and face in front of the eyes (10 s, 49 s, 81 s, 143 s, 152 s of the recording), worst when mounting and dismounting | Two faults. His face and hair are a separate model of 36 matrices carried by the head joint, so hiding the body's head bone left them drawn. And the view's 0.30 s smoothing let his head run up to half a metre away from the view in fast animations | Fixed in `d25e03d2`: that model is found by its place on the head joint and left out (found in 3,599 of 3,599 draws through a run with running, a jump and an attack, fp-19); the smoothed view is never more than 0.04 units behind his head (`SOTC_VR_HEAD_SLACK`). Not yet seen in a headset. The hair that hangs at his neck is part of the body and stays; it sits behind the eyes |
| Riding: Agro's neck and head swing up through the view and at times fill it | The eyes are just behind his neck, as Wander's are | Not fixed: the horse camera is milestone 5 |
| The view goes through the horse while he mounts and dismounts | The view follows his head through the game's animation | Not fixed (a fade there is the likely answer) |
| Looking down while his body is turned: inside of his cloak | Known, see below | Not fixed |
| With the bow drawn the arrow is not in his right hand | Hands are display only | Milestone 4 |

Also changed: the arms now use the head's place of the same frame (the wrist is 0.0 to 0.2 mm from the controller
while running, was 2 to 8 mm).

Open question for the player: were the 12 sword/bare-hand changes at the hip meant? A seated or bent-elbow hand
rests close to the hip zones.

## To try it

1. Quest on, connected to this PC with Virtual Desktop at 72 Hz. Start `play-vr.cmd`.
2. Titles, menus and cutscenes are as in milestone 1. When play starts the view fades through black into Wander's head.
3. If first person is unpleasant, hold both sticks pressed in for about half a second: the view goes back to third
   person (a buzz confirms), and the same again returns. `play-vr.cmd --set SOTC_VR_VIEW=third` starts that way and
   `--set SOTC_VR_HANDS=0` leaves his arms to the game.
4. The build before this one (milestone 1, `04a5c057`, played three times) is kept at `build\out\vr-m1\game.exe`:
   `play-vr.cmd --exe build\out\vr-m1\game.exe` starts it.

| Touch control | What it does in first person |
|---|---|
| Left stick | Walk. Forward is where you are looking |
| Right stick, left or right | Turn the view 30 degrees (a snap). The game's own camera is no longer steered |
| Both sticks pressed in, held 0.6 s | First person / third person |
| One stick pressed in and let go | Weapon before (left stick) / next (right stick), as the D-pad |
| Grip squeezed at a hip | The sword. Squeezed there again: put away (bare hands) |
| Grip squeezed over a shoulder | The bow. Squeezed there again: put away |
| Grips anywhere else | L1 (left), R1 (right, the game's grab) as before |
| A, B, X, Y, triggers, Menu | As in milestone 1 (Menu held 1 s recentres) |

A holster gives a short light buzz when the hand comes into it and a stronger one when the squeeze is taken. The
squeeze has to begin inside the holster: a grip already held when the hand arrives does nothing (the log counts those
as refused). Holsters sit beside each hip and over each shoulder, measured from the headset, so they follow you.

What to tell me afterwards (the two gates, plus what milestone 1 left open):

- Walking, turning, running: any discomfort, and when? Is the head height right?
- When you strafe or walk backwards, Wander's body turns under you (see Known problems). How bad is it?
- Do his hands sit where your hands are? Is the hand's tilt right when you hold the controller naturally? Which way
  is it off, if it is? (`SOTC_VR_HAND_PITCH` tips it; I will change the default.)
- Does the sword sit in the hand believably? Does drawing at the hip and over the shoulder work, and did anything
  ever change the weapon when you did not mean to?
- Getting up after a fall, climbing, mounting Agro: do the arms jump when they change between yours and the game's?
- Still open from milestone 1: is the picture steady when you turn and lean, is the scale right, does anything pop
  in or out at the edges of view?

The log is `run\vr\last-game.log`. Lines starting `[vr-body]` report first person every 5 s, `[vr-hands]` the arms
(how far the wrist was from the controller) and every holster squeeze, taken or refused, with what the game then did.

## What was built

### Milestone 2: first person (`src/vr/vr_body.cpp`, `vr_game.cpp`, `native_vr.cpp`)

- **The view is at Wander's head; the rotation is the headset's only.** Each game frame, after the game has posed
  him and built its camera, the play space is pinned in the world at his head joint. The head bone's rotation is
  never read. The position is his hips plus the head's offset over them, low-passed (0.30 s), so a walk's bob and a
  colossus's shaking are evened out, then 0.09 up and 0.07 forward to the eyes.
- **Turning is the play space's own heading.** It starts looking where the game's camera looked, and after that only
  the right stick (snap 30 degrees by default; smooth is an option) and a recentre change it. The game's camera keeps
  running underneath, untouched, because the game's logic reads it.
- **Walking goes where you look.** The left stick is turned by the angle between your view and the game's camera
  before the game reads it, for the scripted tests, a gamepad and the controllers alike.
- **The game is given a camera at the head** for its culling and its matrices, each with its own projection (the
  game keeps nine clip matrices whose depth rows differ; using one projection for all put the eyes 7 % off).
- **Fades.** In from black (0.06 s black, 0.30 s in) when the view enters or leaves his head, and when he is moved
  more than 4 units in one frame (a respawn, a door).
- **First person is left for third** with that fade when the cinema bars show (cutscenes), when the game's camera is
  more than 40 units from his head (the title screen's flight over the land), and by the player's toggle.
- **His head is not drawn in the eyes**: its bone in the drawn palette shrinks to the joint [proven, pictures]. The
  body and the cloak stay. His shadow should keep its head, since the port makes the shadow from the game's own
  palette [guess: not looked for in a picture].
- **Comfort options**: `SOTC_VR_HEAD_SMOOTH` (a steadier anchor), `SOTC_VR_VIGNETTE` (the picture's rim darkens while
  he moves; off by default), snap or smooth turn, and third person as a toggle.

### Milestone 3: hands (`src/vr/vr_body.cpp`, `native_vr.cpp`)

- **Controller poses**: the OpenXR grip pose of each hand, every display frame.
- **Arms**: after the game poses his upper body, each arm's shoulder, elbow and wrist are turned so the wrist sits at
  the controller (analytic two-bone solve; reach clamped to the arm's length; elbow hinted down and outward) and the
  hand takes the controller's orientation. The finger bones follow the wrist rigidly. It is written into the pose the
  game draws from, so the sword and the bow come along in his hand. Display only: nothing in the game's logic reads it.
- **Hand-over**: the arms blend between the game's animation and the controllers over 0.25 s whenever first person
  starts or stops or a controller loses tracking.
- **Holsters**: zones beside the hips and over the shoulders with an entry buzz; a fresh squeeze only. The weapon is
  changed with the game's own D-pad presses, one at a time, until the game's weapon word shows the one asked for; the
  log says how many presses it took, or that it gave up after 8. (One press is enough by the order of the weapons;
  in every full test run the fifth draw needed 3 or 4. It falls on the route's jump each time: [guess] the game takes
  no weapon change while he is in the air.)

The designs of the anchor, the arm solve and the holsters follow Disonomouss/RDRVR (MIT, read at commit fc3dfde); no
code was copied. Its licence notice is in `thirdparty/RDRVR/LICENSE`.

### What was read from the running game [proven by probes]

| What | Where |
|---|---|
| Player object | pointer at 0x01465EA4: +0xA0 position (hips), +0x1D4 model instance, +0x1E8 bone matrices (world, 0x40 each), +0x3E8 skeleton |
| Skeleton | 29 bones. 0 root, 1 to 8 legs, 9 waist, 10 chest, 11 neck, 12 head, 13 to 20 left arm (14 shoulder, 15 elbow, 16 wrist), 21 to 28 right arm (22, 23, 24) |
| Arm | Upper arm 0.2000, forearm 0.1871 game units: 0.53 m at world scale 1.36 |
| Bone axes | A bone runs along its local -z. A hand: -z to the fingers, -y out of the palm |
| World | +y up, mirrored against the picture |
| Pose routine | 0x010B8590, called in pairs (legs, then upper body from bone 9) four or five times a frame. The port installs its own version late, so the hook goes in at the first frame |
| Frame order | poses, then the camera manager (0x0141D280), then the draws |
| Weapon word | 0x01466E70: 1 sword, 4 bow [guess from the order], 8 bare hand [proven: the hand icon]. D-pad right goes 1, 4, 8, 1 |
| Cinema bars | float at 0x01465A68, 0 in play |

## Checks run, all without a headset

Scripted route through the opening into play (about 2.5 minutes each), a simulated headset at 72 Hz, eye pictures
2064 x 2188 saved and looked at. Run folders are in `run\routes\`.

| Run | Build | What | Result |
|---|---|---|---|
| fp-1 | `49c58561` | First person, stick test | [proven] Entered at game frame 6745. Stick back moved him 15.3 and 19.6 units backward along the view with about 0 sideways, while the game's camera swung 135 to 180 degrees; stick left moved him 12.1 to the view's left. 71.7 eye frames a second, 0 missed |
| fp-2 | | Per-matrix projections | [proven] The eye camera's error fell from 0.070 to 0.0012 (float noise) |
| fp-3 | | Bone and weapon probes | [proven] The tables above |
| fp-4 | `9d8b5a45` | Scripted hands, D-pad | [proven] Wrist 1 to 5 mm from the controller when in reach. Weapon word followed the D-pad: 1, 4, 8, 1, 8, 4 |
| fp-5 | `9d8b5a45` | Hands held in view, looking down | [proven, picture] His arms reach forward from the shoulders; the sword is in the right hand; no head in view |
| fp-6 | `7cbe956c` | Holsters and snap turn | [proven] 5 squeezes asked for a weapon, 5 got it (1 press four times, 3 presses once, during the route's jump); 2 held-on-entry squeezes refused. Two snap turns: the view ended 30.0 then 60 degrees from where it was, and stayed |
| fp-7 | `7cbe956c` | Head turned 0, 90, 180, 270 degrees | [proven, pictures] The hall is complete in every direction, also straight behind: nothing is culled away that the turned head can see. [proven] With the head turned 90 degrees right, stick back moved him 9.38 units straight backward from where the head looked, 0.00 sideways: walking follows the head, not the play space |
| fp-8 | `1e1a13f0` | Everything together, hands fixed in view | [proven, picture] The controllers' grip points, drawn onto the eye picture as marks, sit in his palms, left and right. Wrist 0.4 to 0.5 mm from the controller standing, 2 to 8 mm running. 71.7 to 71.9 eye frames a second, 0 missed, 59.8 to 59.9 game frames. The title screen's flight stayed third person; first person began at game frame 6749 |
| fp-9-third | `045fda6c` | `SOTC_VR_VIEW=third`, `SOTC_VR_HANDS=0` | [proven, picture] No first person at any time; Wander in third person with his head and his own arms, as milestone 1. 71.9 to 72.0 eye frames a second, 0 missed, 59.9 to 60.0 game frames |
| fp-10 | `7db57b1e` | `SOTC_VR_VIGNETTE=1`, `SOTC_VR_TURN=smooth` | [proven, picture] The rim darkens while he runs (strength 0.86 to 0.97) and is clear standing (0.02). One second of stick turned the view 90.4 degrees at 90 degrees a second |
| fp-11 | `f623aa0e` | The whole route again: scripted hands, holsters, two snaps right, one left | [proven] Stick right now turns right for a gamepad and the script as for the controllers (before, theirs was reversed): 30.0, 60, then back to 30 degrees right. 5 holster draws asked, 5 done, 2 refused; one took 4 presses of the 5 then allowed, so the limit went to 8. 71.8 to 71.9 eye frames a second, 0 missed |
| fp-12 | `831b7f3c` | The same, with up to 8 presses allowed | [proven] As fp-11: turns 30, 60, 30 degrees right; 5 draws asked, 5 done (the fifth took 3 presses), 2 refused; 71.8 eye frames a second, 0 missed |
| fp-13 | `3c31163d` (installed) | Out of first person and back by the toggle (scripted), the camera stick in third person, then a pause and back | [proven, pictures] Toggle out: third person with his head and his own arms. The stick moved the game's camera 59 degrees while in third person. Toggle in: the view looks where the game's camera looked, hands at the controllers. START: the view leaves his head once the game's camera has flown 40 units off, the pause map shows on the flat screen; START again: in from black into first person, the controllers' marks in his palms again. One fault found, see "The pause" under Known problems |
| fp-14 | `3c31163d` (installed) | The exact per-eye culling self-test in first person, head turned 0, 60, -60, 150 degrees | [proven] 370 checks in the run, 55 of them in first person at all four head turns: the left eye's picture with and without the left-out draws differed in 0 pixels every time (780 to 1,141 of 2,000 to 3,000 draws left out) | |

Not checked, because a script cannot: how any of it feels; the real controllers' poses, buttons and buzzes (no
controller has ever been connected to a build of this mod, the mapping included); riding, climbing, falling, swimming
and any colossus (the test route ends shortly after play begins, in the temple).

## Known problems and limits

- **His body turns under the view.** The game has no walking backwards or sideways: Wander turns to face where he
  goes. Walk backwards and his body faces you; strafe and it is side-on. Looking level this shows as his cloak at the
  bottom of view; **looking down while strafing, the view can be inside his cloak** [proven, picture from fp-8]. Not
  fixed. Possible fixes for a later build: hide the cloak near the eyes, or turn his body with the view.
- **His arms are short**: 0.53 m from shoulder to wrist at the default world scale. A hand held further out than that
  stops at full reach (the log counts these as "out of reach"). His shoulders also move with his animation, so while
  he runs the hands lag the controllers by 2 to 8 mm [proven] and the count rises when his body turns away.
- **The hands' tilt is a [guess]** from the OpenXR grip pose's definition. `SOTC_VR_HAND_PITCH` tips them.
- **Hands are display only.** Swinging the sword does nothing; attacks, the bow and the grab are still buttons. The
  sword's light and the bow aim with the game's own aiming, not with your hand: that is milestone 4. Fingers do not
  move.
- **The pause.** For about half a second after START, while the game's camera flies up to the map and the view is
  still in his head, his arms fall back to the game's own pose (in the test the wrists were up to 0.4 m from the
  controllers for about 44 frames [proven by the numbers; not seen in a picture]). [guess] The paused game redraws him
  from a pose my hook does not see. After the pause the arms are right again [proven, picture].
- **A hand close to the face is cut away.** The game's near plane is 0.1 units, about 14 cm at the default scale.
- **Cutscenes during play** leave first person by the same code as the toggle and the pause (the cinema bars), but no
  test reached one after play began: the route ends in the temple.
- **A grab squeezed inside a holster is a weapon change, not a grab.** The right grip is also the game's grab (R1).
  A squeeze that begins with the hand in a holster zone is kept from the game. With arms hanging the hands are about
  7 cm below the hip zones [guess, for a person 1.75 m tall standing], so a grab while climbing should not be eaten,
  and the entry buzz warns when a hand is in a zone. If it happens: `SOTC_VR_HOLSTER_SIZE=0.7`, or `SOTC_VR_HOLSTERS=0`.
- **The hand-over is one blend** of 0.25 s for everything. The plan also asks for blending back during get-ups and
  mounting; the arms stay on the controllers through those, as nothing detects them yet. To be judged in the headset.
- **Fades** cover entering, leaving and jumps of the view. There is no separate fade for a long fall or a knockdown.
- **Riding is untested.** On Agro the anchor still follows Wander's hips with the same smoothing, so the horse's
  motion comes through as his does. Milestone 5 is the proper horse camera.
- **Smooth turn** steps at the game's 60 frames a second, not the headset's 72. Snap is the default for that reason.
- **The HUD and the cutscenes** are as in milestone 1 (a plane in front; cutscenes in 3D in third person).
- **In first person the game's camera cannot be steered.** It follows him on its own. Anything in the game that
  depends on where its camera looks may behave oddly [guess]; third person is one hold of the sticks away.
- Milestone 1's open items stand: occasional missed frames on the open plain, 60 game frames in 72 display frames.

## Settings added

`play-vr.cmd --set NAME=VALUE`. The milestone 1 settings (docs/MILESTONE-1.md) still apply.

| Variable | Default | What |
|---|---|---|
| `SOTC_VR_VIEW` | first | `third` starts in third person (milestone 1's view). The sticks toggle either way |
| `SOTC_VR_TURN` | snap | `smooth`, or `off` |
| `SOTC_VR_SNAP_DEG` | 30 | Degrees per snap |
| `SOTC_VR_TURN_SPEED` | 90 | Degrees a second for smooth turn |
| `SOTC_VR_EYE_UP`, `SOTC_VR_EYE_FORWARD` | 0.09, 0.07 | The eyes from the head joint, game units |
| `SOTC_VR_HEAD_SMOOTH` | 0.30 | Seconds of smoothing on the head's bob. Higher is steadier and looser |
| `SOTC_VR_HEAD_SLACK` | 0.04 | The most the smoothed view may be behind his head, game units |
| `SOTC_VR_VIGNETTE` | 0 | 0 to 1: how dark the picture's rim goes while he moves |
| `SOTC_VR_HIDE_HEAD` | 1 | 0 draws his head (you will see inside it) |
| `SOTC_VR_HANDS` | 1 | 0 leaves his arms to the game |
| `SOTC_VR_HOLSTERS` | 1 | 0 turns the holsters off; the grips are then always L1 and R1 |
| `SOTC_VR_HOLSTER_SIZE` | 1.0 | Scales the holster zones (hips 16 cm, shoulders 15 cm radius) |
| `SOTC_VR_WRIST_BACK` | 0.065 | How far his wrist sits behind the controller's grip point, metres |
| `SOTC_VR_HAND_PITCH` | 0 | Tips his hand from straight out of the grip, degrees |

Test-only: `SOTC_VR_TEST_TOGGLE` (`vblank,vblank,...`: the first/third person toggle at those game clock ticks),
`SOTC_VR_FAKE_HANDS` (`1`: a scripted round through the holsters; `x,y,z`: the right hand fixed there
from the head, the left mirrored), `SOTC_VR_BODY_PROBE` (prints the bone tables and watched game words).

## Still owed

- The file list for milestone 4 from RDRVR's interaction code (PLAN.md section 10). Milestones 2 and 3 were written
  from `src/core/pose.cpp`, `src/interaction/arm_ik.cpp` and `src/interaction/holster.cpp`.
- Git: nothing is committed (no name or address is set for git on this PC).
