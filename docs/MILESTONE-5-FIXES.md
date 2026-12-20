# Fixes after the first headset session of milestones 4 and 5

**Status: superseded. Build `5e0dc05b` was PLAYED 2026-12-19 (the menu, the lean distance and the bow hand worked; the player: "climbing and stabbing is unbearable") and is kept at `build\out\vr-m5b`. The build installed now is `dc71cfec`: see [MILESTONE-6.md](MILESTONE-6.md). What follows is the page as it stood for `5e0dc05b`.** Earlier status: build `5e0dc05b` installed 2026-12-19, UNPLAYED (see "Second session and its fixes" just below). The builds before it were played: `8e52db8e` on 2026-12-18 (kept as `build\out\vr-m5`, the only earlier exe kept) and `c111c829` that evening (not kept: its behaviour comes back with the off switches named below). Milestones 4 and 5: **played, gates not passed**. Nothing in this page has been confirmed in a headset except where a session is named.

Not in this build, coming in the next: the sword hitting where the blade lands and sticking in, and menus in VR
with a settings menu. See "Still owed".

## Second session and its fixes (2026-12-18, evening)

**The build installed now is `5e0dc05b`, UNPLAYED.** The player played build `c111c829` (the first round below plus
the lean lock and the left trigger as Circle) and reached the first colossus. Their words: "the bow was a little weird
like the string and sometimes itd be in the right hand, make the headset lock radius closer because i would get too far
away. add the vr menus and vr settings. i want you to smooth the motion on the collosus because i was flailing too hard
and icouldnt figure out how to attack it because the camera was constantly jittering. lets get this good then do stage 6".
No save was made in that session.

| Asked | Done | Checked without a headset |
|---|---|---|
| Lock radius closer | `HEAD_LEASH` 0.35 -> 0.20 m, `HEAD_LEASH_WAIT` 0.5 -> 0.35 s, `HEAD_LEASH_DOWN` 0.60 -> 0.45 m. In the session the view was brought back 29 times, 2 of them at once | [proven] Run st-bow with the scripted head walk: brought back and left alone as scripted at the new distances |
| Smooth the motion on the colossus | `CLIMB_STEADY` (0.35 s): in the game's holding-on states (control modes 018d9d90 to 018d9fe8, seen in the session's log: the shake is 9f40 and 9f58) the view follows his head through a filter that keeps a place and a speed, so it goes along with what carries him and lets the swings pass. Never more than `CLIMB_SLACK` (1.5 units) from his head. His body is then seen swinging under a steadier view | [proven] the filter only, run st-1: with his head thrown 0.4 units three times a second the view moved 0.039 a frame where the head moved 0.8 and more. **No test reached a colossus**: whether it is steady enough, and whether it trails on a walking colossus, is for the headset |
| Bow sometimes in the right hand | The rule that carries the resting bow to the left hand knew five of the game's states; it now holds in every state but the draw itself and the weapon change | [proven] Run st-bow: 506 times carried, 22 left in the right hand, all in the weapon change (018d9a90) |
| The string | **Not done.** How far the string is pulled is still the game's animation, not the hand's distance | |
| VR settings menu | **Left Menu held 1 s** opens a panel 1.3 m before you (a short press is still the game's pause). Left stick picks and changes, A does a row or steps it, B or Menu closes. 20 rows: recentre, moving in the room, lean distance and wait, head bob, steady view while holding on, turning (snap, smooth, off) and its angle and speed, dark rim, swing speed, sword tilt, bow trigger, left trigger, holsters, whistle, buttons, first/third person, all to default, close. Changes act at once and are kept in `run\vr\vr-menu.cfg`. The game does not pause while it is open, and gets no buttons. `--set SOTC_VR_MENU=0`: no menu, Menu held recentres as before | [proven] the menu's logic and picture, run menu-1 (keys by script, pictures of the panel, the settings file written and reset). Run menu-2: only the rows changed are written. Run menu-3: a file is read back at the start (2 of its 3 rows; the third was also given with `--set`, which wins), and the lean distance from it was the one used. Not tested: the controller's stick and buttons driving the menu (the script calls the menu's keys directly) and the game getting no buttons while it is open. **The panel in the headset is untried**: it is its own layer for the headset's compositor, which a run without a headset has not got. If it cannot be shown it closes itself after 2 s |
| Head bob | New setting `HEAD_BOB` (menu row): off smooths the view's height on foot over a quarter second | [proven] Run fin-1: the view's height moved 0.0026 a frame where his head's moved 0.0037 (he mostly stood in that run) |
| "all menus work for vr" | Not changed: the game's own menus are shown on the panel the HUD uses, A yes and B back. Which of them did not work is not known yet |  |

Recentring moved: it is the menu's first row (Menu held, then A).

The session's speed: 43 of 141 five-second windows under 70 eye frames a second, all between the temple and the
colossus (38 to 65, gpu 15 to 24 ms, the game itself at 43 to 57 frames). [proven] Not the fixes: on the route a test can
ride (out of the temple) this build, the old shadow count and build `8e52db8e` all hold 72 with gpu within 1.5 ms of
each other (runs pr-new, pr-pass, pr-old). The open country and the arena are not reached by any test yet.

**The attack on the colossus is not shown to work.** From the session's log: about 55 s were spent holding on; the
game began a stab's charge 17 times (36 asked by the hand) and each charge it logged lasted 1 to 5 frames before he was
back to plain holding on, and he was thrown about (states 9f40, 9f58) 20 times. Whether the raise-then-plunge gesture
sends the game what a charged stab needs cannot be settled without a test at a colossus, and there is no save near one
yet. 8 of the 11 five-second windows spent holding on ran under 70 eye frames a second (58 on average): part of the
"jitter" was dropped frames, which the steadied view does not cure. Only 1 of the 27 bring-backs of the view came while
holding on.

Attacking on a colossus, as built in milestone 4: hold on with the **left grip**, raise the right hand 25 cm (the game
draws back), then plunge it down. In the session the hand asked for 36 charges and the game began 17.

New settings: `SOTC_VR_CLIMB_STEADY` (0.35 s; 0 off), `SOTC_VR_CLIMB_SLACK` (1.5), `SOTC_VR_HEAD_BOB` (1),
`SOTC_VR_MENU` (1), `SOTC_VR_MENU_FILE`. Test-only: `SOTC_VR_TEST_STEADY=1`, `SOTC_VR_TEST_MENU=open,d,r,a,...`.
The menu is `src\vr\vr_menu.inc`.

Everything below this section is the first round, as written before the second session.

Labels: [proven] measured in a run named here; [reported] what the player said; [guess] not measured.

## What the player reported, and what was done

| Reported | Cause | Now |
|---|---|---|
| "the lightings completely broken kind of inverting all the time" | [proven] Two things. The launcher stood the game's camera 0.6 behind the head so that his hands would be drawn (`CULL_BACK=0.6`), and his own shadow is built for that camera. And the renderer counts a shadow by the faces in front of what is seen, which turns over when the eye is inside the shadow's volume: in first person the eyes are inside his own body. With the old count the whole picture went 21 to 27 % darker at two of six head directions (run sc-pass) | The camera is back at the eyes (`CULL_BACK` 0). For the eyes the shadow is counted by the faces behind what is seen, which holds wherever the eye is (`SOTC_VR_SHADOW_COUNT=pass` gives the old count). [proven] Run sc-fail: the two dark directions are gone, the other four are unchanged to within 1 % |
| (the reason `CULL_BACK` was there) hands and sword not drawn looking level or up | [proven] The game leaves out any model whose bounding ball is outside its camera's view; his body is under the eyes | `KEEP_BODY`: a model within 3 units of his hips that the game left out for the view alone is asked again with the view test off. [proven] Run kb-1: 3 models (his body's parts) left out every frame, all drawn after all, 0 still left out; pictures show hands and sword at level gaze. Run b1-ride2: the same on Agro, with the horse |
| "the sword hit doesnt trigger well and only activates for small controlled swings not full ones" | [proven] from the session's log: 33 of 72 fast moves were refused as "going back or up" with the hand at 1 to 2.6 m/s. Those were the wind-ups of real swings. A refusal used the whole move up, so the stroke that followed was never looked at | A fast move is now looked at on every frame until it ends, and the first frame that may count fires the attack. A wind-up no longer cancels its stroke. [proven] Run b1-big (scripted wind-up and stroke, wind-up alone, rising cut): 9 swings, 5 of them the stroke after a wind-up, 9 attacks begun by the game; the 5 wind-ups with no stroke were refused |
| "my legs follow the head but body does not" | [proven] The turn the mod gives his pose reaches only his legs. The game makes his upper body in a separate step, facing its own way. Run up-0, head turned 90 degrees: hips 0.9 degrees from the head, shoulders 87.6 | `BODY_UPPER`: his upper body is turned too. And `BODY_SQUARE`: the game stands his hips 28 degrees left of his chest; that is taken out. [proven] Run up-1: head at 90 degrees, hips 0.2 and shoulders 5.1 degrees from it; head at 0, hips 0.8 and shoulders 5.4 |
| "a part of my head is still there" | [guess, from pictures] His head is hidden by putting its points on the head joint. The skin shared between neck and head was drawn out into spikes that stood up in front of the eyes | The head's points are now put inside his chest, so the neck closes downward (`SOTC_VR_HEAD_SINK=0`: as before). Pictures after the change show no spikes; a pale patch of neck and collar is still at the very bottom of the view |
| "if i move irl the body doesnt follow me i want the headset locked", then (same day, before playing) "make the headset lock so if you move a certain amount itll reposition you so you can lean and stuff" | The view moved with the real head while his body stayed | `HEAD_LOCK` is now `lean`: near his body the head moves the view freely, so leaning and ducking work. Once the head has been more than 35 cm away along the floor (or 60 cm up or down) for half a second, or 1.75 times that far at any moment, the view glides back onto his body in 0.2 s and the lean starts again from there. A quick lean past 35 cm that comes back is left alone. [proven] Run lean-1 (scripted head): 8 quick leans to 0.44 m left alone, 8 steps of 0.50 m brought back after the wait, 7 jumps of 0.69 m brought back at once, slow leans of 0.25 m and ducks of 0.45 m did nothing; arms 0 frames out of reach. **How it feels is for the headset.** `--set SOTC_VR_HEAD_LOCK=1` is the rigid lock of build `e6671c06` (no leaning); `=0` never brings the view back |
| "change the buttons to b to jump, and a to crouch" | | In play: **A** grab and crouch (R1), **B** jump, mount, dismount (Triangle), **X** attack (Square), **Y** call Agro and spur (Cross). In menus and cutscenes: **A** yes (Cross), **B** back (Triangle), Y Circle. `--set SOTC_VR_BUTTONS=old` for the old layout. Not tested in a run: the scripted pad does not go through the controller mapping |
| "the bow doesnt work at all" | [proven] from the log and pictures. The string was never taken: all 3 trigger squeezes were 0.24 to 0.61 m from the bow hand and the limit was 0.22. And at rest the game shows the bow in his **right** hand, though the string hand is the right | Three changes. The resting bow is put in his **left** hand (run b1-bow: 513 times, each frame the game placed it on the right; picture). The **right trigger takes the string wherever that hand is** while the left hand is held out (`BOW_TRIGGER`); the right grip still has to be within `BOW_NOCK`, now 0.45 m. [proven] Run b2-bow: string taken 12 times, 2 of them with the hands apart, 0 refused; 11 let go, 11 arrows |
| "i want the arrow tip to lock to the bow and end up where the bows looking" | The arrow lay as the game's animation turned the hand | `BOW_POSE`: while drawn with the hands 16 cm or more apart, the bow faces along the line from the string hand to the bow hand and the arrow lies on that line, its feathers at the string hand and its tip at the bow. The arrow flies along the same line (as before). [proven, pictures] Run bowp-8. 11 arrows, 11 along the hands' line (b2-bow) |
| "i also want it to affect the string and the string not just go back" | The string's pull is the game's animation, made in the bow's own frame | **Half done.** Because the bow now faces along the hands' line, the string is pulled straight back toward the string hand. How far it is pulled is still the game's animation, not your hand's distance. Tying the pull to the hand is still owed |
| "weapon physics so if you stab the monster itll stick in ... remove the attack anim and make the weapon attack where it hits" | | **Not in this build.** Next build |
| "make all menus work for vr and a vr menu to recalibrate change settings like headbob" | | **Not in this build.** Next build |

Also changed: a cut that ends high with the hand at rest no longer raises the sword (no raise in the 0.7 s after a
swing); seen in run b1-big, where 4 such raises happened before the change. [proven] Run b1-big2: 11 swings, 11
attacks, 0 raises; run b2-swing: milestone 4's round still gives its 3 raises of 3.

And the bow presses the game's draw button again when the game has not begun to draw. [proven] Run b1-bow: 2 of 12
strings taken gave no arrow, because the press fell on the very frame the game left its after-shot state. Run
b2-bow, same script: the button was pressed again both times and every string let go gave an arrow.

## Controls now

| What you do | What happens |
|---|---|
| A | Grab, hold on, crouch (the game's R1). Either grip does the same |
| B | Jump; get on and off Agro (Triangle) |
| X | Attack (Square). With the bow out it draws the game's own way |
| Y | Call Agro; on Agro, spur (Cross) |
| **Left trigger** (hand away from the mouth) | The game's action button (Circle), for as long as it is held: **pray at a save shrine to save**; with the sword out, hold it up to the light |
| A / B in a menu or cutscene | Yes / back |
| Swing the sword, as big as you like | One attack per swing |
| Bow out: left hand held out, **right trigger** | The string is taken. Pull back, hold about a second, let go: the arrow flies along the line of your hands |
| Left Menu held 1 s | Recentre, and your height is read again |

Everything else is as in `docs\MILESTONE-5.md` (holsters, raise, stab, whistle, riding view, both sticks pressed in
for third person).

## Checks

All runs are without a headset: `python tools\route_short.py route --label <label> --exe build\out\vr-test\game.exe
--fake --as-vr --set ...` (`tools\run.py route` for the whole route). Logs are in `run\routes\<label>\last-game.log`.
The source of `vr-test` (`73819e68`) and the installed build is the same; the two files differ in 2 bytes of build
stamp. Runs on earlier builds are named with their build; what changed after them is in the rows below them.

| Run | Build | What | Result |
|---|---|---|---|
| sh-0, sh-0.6 | `8e52db8e` | `SOTC_SHADOW_AMOUNT=0`, with and without `CULL_BACK=0.6` | [proven] Mean level 85.2 and 85.5: with shadows off the darkening is gone, so it was the shadow |
| kb-1 | `fcc2a1c9` | `KEEP_BODY`, level gaze | [proven, picture] Hands and sword drawn; 1060 models left out by the game in 5 s, 1060 drawn after all |
| kb-yaw1, kb-yaw0 | `fcc2a1c9` | Head turned through six directions, looking 35 degrees down, with and without `KEEP_BODY` | [proven] Both went 27 % darker at two directions: the old shadow count, not `KEEP_BODY` |
| sc-fail, sc-pass | `24eeb568` | The same, new shadow count and old | [proven] New: 64.8, 79.5, 87.5, 72, 71, 78.5. Old: 65.2, 79.5, 87, 72.5, 52.3, 62 |
| ch-1, ch-0 | `291d09ce` | Shoulders and hips measured before and after each of the game's pose steps | [proven] The game's upper-body step leaves the shoulders where they were whatever turn the root was given |
| up-1, up-0 | `58007114` | Head turned 90 degrees, `BODY_UPPER` on and off | [proven] On: shoulders 5.1, hips 0.2 degrees from the head. Off: shoulders 87.6, hips 0.9 |
| b1-big | `d3227a78` | Scripted big swings | [proven] 9 swings (5 after a wind-up), 9 attacks begun by the game, 5 wind-ups alone refused |
| b1-big2 | `d4f0d502` | The same after the raise change | [proven] 11 swings (6 after a wind-up), 11 attacks, 0 raises, 5 wind-ups alone refused |
| b1-swing | `d3227a78` | Milestone 4's sword round | [proven] 3 swings, 3 attacks; 3 raises, 3 begun by the game; 3 reaches behind the shoulder refused; 3 stabs on foot refused: as before |
| b1-hol | `d3227a78` | Milestone 4's holster round | [proven] 5 weapon changes asked, 5 done; both arms 0 frames out of reach, wrist 0.1 mm from the controller |
| b1-bow | `d3227a78` | The bow round, four times | [proven] String taken 12 times (2 with the hands apart), let go 11, 9 arrows, 9 along the hands' line. Two releases gave no arrow: the press came on the frame the game went from its after-shot state (018d9b98) to standing, and the game began no draw |
| b2-bow | `73819e68` (final source) | The same, with the second press | [proven] 12 taken, 11 let go, 11 arrows, 11 along the hands' line (the twelfth was still held at the end); Square pressed again 2 times |
| b2-swing | `73819e68` | Milestone 4's sword round | [proven] 3 swings, 3 attacks; 3 raises of 3; 3 reaches and 3 stabs on foot refused |
| b2-ride | `73819e68` | Getting on with the head turning 0 and 60 degrees each second | [proven, pictures] He got on. In the saddle the upper body's turn read 0.0 in three reports and the count of turns stood still (2235); on foot before and after it ran (to -155 degrees while the scripted walk went one way and the head looked another) |
| lean-1 | `bac8b2ed` (final source) | The scripted head leaning, stepping, ducking and jumping about the room | [proven] See the head lock's row above: 15 bring-backs, 8 leans left alone, as scripted |
| act-1 | `b0e157eb` (final source) | The left trigger squeezed for half a second in every four, sword out | [proven] 2 squeezes, and the game raised the sword both times (control mode 018d9b08 the frame after): Circle reaches the game. No save shrine is on the test route: a prayer and a save were not tried |
| pf-def, pf-pass, pf-nokeep, pf-old | `49cbf37a`; `8e52db8e` | Speed on the short route: the new build, with the old shadow count, without `KEEP_BODY`, and the old build | [proven] The same in all four, window by window: gpu 7.3, 11.0, 8.3, 12.8 ms against the old build's 8.2, 11.3, 8.3, 12.8. Neither change costs anything measurable |
| bowp-4 to bowp-8 | several | Pictures of a draw | [proven, pictures] bowp-8: the resting bow in the left hand; at full draw the arrow from the string hand to the bow |
| b1-ride | `49cbf37a` | Whole route, `EYE_CULL=check` | [proven] 427 checks, 0 pixels changed; 71 eye frames a second, 0 missed. The scripted rider did not get on (the test helper's fault: it stopped 1.4 units from the horse) |
| b1-ride2 | `49cbf37a` | Whole route with the rider | [proven, pictures] He got on; riding pictures show his arms, legs, the sword and Agro at level gaze, light normal |

Speed: this build measures the same as the old one, run for run on the same route (pf-def against pf-old above).
Both showed windows of 62 to 68 eye frames a second in the temple on this afternoon's runs (gpu 11 to 14 ms),
where the old build gave 72 in its own tests earlier in the day (m5-hol: 4.5 to 8.7 ms). [guess] Something else on
this PC was using the graphics card (it read 32 % busy with the game closed). The headset session before this ran
at 72; `[vr-perf]` in `run\vr\last-game.log` will say what the next one does.

## Known problems

- **Saving** has not been tried in VR. The game saves when he prays at a save shrine (Circle: the left trigger) and
  after each colossus. With the new buttons no button was Circle in play until the left trigger was given it.

- **Nothing here has been seen in a headset.**
- **The view's leash** is a guess at the right numbers: 35 cm, half a second, a 0.2 s glide. All three are settings
  (below). The glide moves the view without you moving, which some people feel. It works everywhere, not only in play: in cutscenes, on the title screen and in
  third person too.
- **The string's pull** is the game's animation: it goes back by the same amount whether your hand is at 20 cm or
  60 cm. It does point at your hand.
- **Below 16 cm between the hands** the bow and arrow are not yet turned to the hands' line: the arrow points as the
  game's animation has it until the hands are apart.
- **The first frames of a draw** show the game passing the bow from the right hand to the left; with the resting bow
  already in the left this is a short jump of the bow. [guess] about how visible it is.
- **After a shot** a string taken at once is drawn (the game goes straight from its after-shot state to the draw);
  where the game misses the press the mod presses again 10 frames later, so that draw starts a sixth of a second late.
- **Power is by time**, as before: hold about a second.
- **A wind-up held behind the head** is refused, and so is a swing whose whole path stays behind the head.
- **Stray light strip.** One picture of the resting bow shows a thin pale line near the left forearm. Not identified
  ([guess] an arrow left over, or the resting bow's own string).
- **His neck** shows as a pale patch at the bottom edge of the view when looking level.
- **The upper body's turn in the saddle, on a climb and in a roll** is off, as his legs' is: there his body is the
  game's.
- **Buttons in a pause** rely on the mod knowing play from a menu by whether the game built a camera that frame.
  If A does not act as yes in some menu, `BUTTONS=old` gives A as Cross everywhere.
- Everything in `docs\MILESTONE-5.md` "Known problems" that is not named above still stands, except the darkening
  with `CULL_BACK`, whose cause is now known (above).

## New settings

Given at the start: `play-vr.cmd --set NAME=VALUE` (several may follow each other).

| Setting | Default | What |
|---|---|---|
| `SOTC_VR_KEEP_BODY` | 1 | His body, what he holds and the horse are drawn whichever way the head looks |
| `SOTC_VR_SHADOW_COUNT` | (new) | `pass`: the port's own shadow count for the eyes (turns over when the eye is in a shadow's volume) |
| `SOTC_VR_HEAD_LOCK` | lean | Lean freely near his body, brought back past the leash. `1`: the view never leaves his head. `xz`: the same along the floor only. `0`: never brought back |
| `SOTC_VR_HEAD_LEASH` | 0.35 | Metres along the floor the head may be from his body |
| `SOTC_VR_HEAD_LEASH_DOWN` | 0.60 | Metres up or down |
| `SOTC_VR_HEAD_LEASH_WAIT` | 0.5 | Seconds past the leash before the view is brought back (at 1.75 times the leash: at once) |
| `SOTC_VR_HEAD_LEASH_GLIDE` | 0.2 | Seconds the glide back takes. 0: at once |
| `SOTC_VR_HEAD_SINK` | 1 | The hidden head's points go inside his chest. `0`: on the head joint, as before |
| `SOTC_VR_BODY_UPPER` | 1 | His upper body turns with the head, as his legs do |
| `SOTC_VR_BODY_SQUARE` | 1 | His hips are squared under his chest |
| `SOTC_VR_ACTION_TRIGGER` | 1 | The left trigger, away from the mouth, is the game's Circle (save at a shrine; the sword held up) |
| `SOTC_VR_BUTTONS` | new | `old`: A Cross, B Circle, X Square, Y Triangle |
| `SOTC_VR_BOW_TRIGGER` | 1 | The right trigger takes the string wherever the hand is, while the bow hand is held out |
| `SOTC_VR_BOW_NOCK` | 0.45 | Metres: how near the bow hand the right **grip** must be to take the string (was 0.22) |
| `SOTC_VR_BOW_POSE` | 1 | The bow in the left hand at rest; bow and arrow turned to the hands' line while drawn |
| `SOTC_VR_CULL_BACK` | 0 | No longer set by the launcher. Above 0 brings the old lighting fault back |

Test-only: `SOTC_VR_DIAG_HEAD_WALK=1`, `SOTC_VR_FAKE_HANDS=bigswing`, `SOTC_VR_TEST_CHEST=1`, `SOTC_VR_TEST_ARMS_FREE=1`,
`SOTC_VR_TEST_ARROW_SIGN=-1`.

## How it works (for whoever reads the code)

- **Shadow count.** `native_renderer_gl.cpp`, the shadow volume pass: in an eye pass (`vrEyePass`, set in
  `gl_renderer_vr.inc`) the stencil is counted on depth-fail (back faces +1, front faces -1) instead of depth-pass.
  The flat picture keeps the port's count.
- **Kept models.** `vr_body.cpp`, `clipHook`: hooks on the game's `modelClipSkin` (0x01098450) and `modelClipSolid`
  (0x01098840). A model near his hips that came back -2.0 (left out) with bit 0 of the word at its data + 24 set is
  asked again with that bit cleared, and the bit is put back.
- **Upper body.** `poseHook`: after the game's pose step that starts at bone 9, bones 9 to 28 are turned about the
  upright line through the waist by the turn `motionHook` gave the root, less the hips' own turn. Only in first
  person and only with a turn worked out in the same game frame or the one before. The pose's table
  of quaternions is written too, so what hangs on his bones follows.
- **Head lock.** `native_vr.cpp`, `beginFrame`: the play space's origin stays put while the real head is inside the leash and glides to the head past it (`HEAD_LOCK=1`: it is set to the real head each frame). The
  layer is still sent with the real eye poses.
- **Swing.** `swordFrame`: one move lasts from the blade's middle passing `SWING_SPEED` until it has been under
  1 m/s for 60 ms. Refusal reasons are counted per frame and the move is logged once, at its end, if nothing fired.
- **Resting bow.** `measureHeld` and `weaponHook`: the game's `nico_weaponUpdateGeometry` places the bow's object on
  his right wrist; its place and turn are rewritten to lie the same way in the left wrist and the game's own
  `UpdateLayoutClassSimpleGeometry` (0x010EED58) is run once more to make the drawn matrix.
- **Drawn bow.** `wristAsk`: the left wrist's -z along the hands' line (the bow looks along the wrist's -z, its limbs
  stand along the wrist's x: measured, run bowp-6); the right wrist turned so the arrow the game hangs on it lies
  along the line.

## What to try, in order

Start: put the Quest on, connect with Virtual Desktop, run `play-vr.cmd`. Stand straight for the first 1.5 s.

| # | Do | Should | Checked without a headset? |
|---|---|---|---|
| 1 | Look around in the temple, up, down, behind you | The light stays steady. No turning dark and bright as the head moves | Yes, six directions |
| 2 | Look level, then down at yourself | Hands and sword in view looking level. Looking down: chest, hips and legs all face the way you face | Yes |
| 3 | Turn your head and body 90 degrees and look down | Legs **and** torso have come round with you | Yes (5 degrees) |
| 4 | Look down and behind your shoulder | No spikes or pieces of head in front of you | Pictures only |
| 5 | Lean and duck in your room; then take a full step to the side | Leaning and ducking move the view. Half a second after the step the view glides back onto his body | Yes, scripted head (lean-1) |
| 6 | Press B. Press and hold A | B jumps. A crouches, and grabs at a ledge | No |
| 7 | Sword out (reach behind your right shoulder, squeeze). Swing big: wind up and cut | One attack per swing, also from a full wind-up | Yes, scripted |
| 8 | Pull the sword back behind your head and hold it there | No attack | Yes |
| 9 | Bow out (squeeze at the left hip) | The bow is in your **left** hand | Yes, picture |
| 10 | Left hand held out, squeeze the **right trigger** anywhere, pull back, hold a second, let go | A buzz; the arrow lies from your right hand to the bow; it flies along that line. Every time, also right after a shot | Yes |
| 11 | Draw and move the right hand around | The bow turns to face along the line; the string points back at your hand | Picture of one pose only |
| 12 | Walk to Agro, press B at his side; ride; Y to spur | You get on; Agro, your legs and arms are in view; light normal | Yes, except the buttons |
| 13 | Open the pause menu (left Menu, short press); A and B | A chooses, B goes back | No |

If something is wrong, the log `run\vr\last-game.log` has it: `[vr-sword]`, `[vr-bow]`, `[vr-body]`, `[vr-keep]`.

## Still owed

- **Sword contact** (asked 2026-12-18): the hit where the blade lands, the blade sticking in a colossus until pulled
  out, no attack animation. Needs the game's damage routines found, and a save at a colossus to test on (there is
  none on this PC yet).
- **Menus in VR and a VR settings menu** (asked 2026-12-18): recalibrate, head bob and the other settings, changed
  while playing and kept. Settings are read once at the start today.
- The string's pull tied to the hand's distance.
- From before: the port's path as the default in `build\build.py` and `tools\run.py` (before the repository goes
  public); a commit (no git identity on this PC); 40 GB of test folders in `run\routes`.
