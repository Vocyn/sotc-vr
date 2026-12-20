# Milestone 4: the sword by motion, and four fixes from the first headset session

Written 2026-12-18. Port 1.2.38 (build id a498a90c857ae6361d0d8e92), USA disc SCUS-97472, RTX 5060 Ti, Ryzen 5 9600X.

**Later the same day: milestone 5 was built on top of this, and `play-vr.cmd` now starts that build
([MILESTONE-5.md](MILESTONE-5.md)). This build, `04446b75`, is kept at `build\out\vr-m4`. One thing found since: in
this build his hands and sword are not drawn while you look level or up (MILESTONE-5.md, known problems).**

**Status: built and UNPLAYED. The build `play-vr.cmd` starts is `04446b75` (`build\out\vr\game.exe`, 95,420,416 bytes). Everything
below was tested without a headset only.** The gate is judged in the headset:

- Milestone 4: "Kill a sigil by hand, with no accidental swings in 10 minutes."

**The gates of milestones 1, 2 and 3 were not passed before this work began.** The player played milestones 2 and 3
once (2026-12-17, 8.5 minutes), reported glitches, asked for four fixes and then for this milestone. PLAN.md says
not to start a milestone before the last one's gate passes; the player chose to go on, so those gates are still
open. The build before this one, `d25e03d2` (the face hidden, the view held to his head), was never played either:
its two fixes are in this build.

Labels: [proven] seen in a log or a picture of a run without a headset, [guess] reasoned but not seen.

## What was asked, and what was done

| Asked (2026-12-17) | Done | Proof so far |
|---|---|---|
| "fix the body under me to turn where i turn my headset and not follow the joystick" | His body is drawn facing where your head has settled, whatever way the stick walks him. It holds while the head is within 10 degrees of it, then follows at 300 degrees a second; looking down more than 30 degrees it holds up to 70 degrees, so looking at a hip does not turn the hip away | [proven, pictures and counts] run body-3 |
| "for the arms scale the size of the player to their height" | The headset's height over the floor is read for 1.5 s after each recentre; from it your height, and the world's scale is set so Wander is as tall as you. His arms are 7 % longer than drawn and stretch up to 25 % more before a hand is out of reach | [proven] for typed heights 1.55 and 1.90 m. **The measuring itself has not run: a test has no headset** |
| "fix the weapon tilt" | The cause was found: the game hangs the sword on the wrist through a second table of bone turns, which the arm code did not write, so the sword kept the animation's turn while the hand followed the controller. Now written; and his wrist is turned so the blade runs along the controller's handle | [proven, picture] m4-4: the blade stands straight up out of the fist with the handle held upright. **Whether it feels right in the hand is for the headset** |
| "make the holster where i grip my back and pull the sword out and grab my left hip for the bow" | Behind either shoulder: the sword. Left hip: the bow. Either hand. The same place again puts it away. The right hip does nothing now | [proven] runs hol-1, hol-90b, ear-1, ear-2 |
| "then go onto the next milestone" | Swing, raise, and the stab while holding on. **Not done: aiming the sword's light with the blade.** Two ways were tried and the game's beam did not follow either; the light is aimed with the left stick, as in the game | [proven] that each move sends the game's button once and the game answers, on foot in the temple. **No sigil was stabbed: the test save cannot reach a colossus** |

## To try it

`play-vr.cmd`, with the Quest connected through Virtual Desktop, as before. Stand up straight for the first two
seconds after the picture appears (your height is read then), or hold Menu for 1 s later to read it again. If you
play seated, or the floor level is not set in the headset, the size stays as it was; `SOTC_VR_HEIGHT=1.75` (your
height in metres) sets it by hand.

The log says what happened: `[vr-height]` lines for the height, `[vr-sword]` for every move taken or refused,
`[vr-hands] holster` for weapon changes, `[vr-body] his body` every 5 s.

## Controls (first person)

| Touch control | What it does |
|---|---|
| Left stick | Walk. Forward is where you are looking |
| Right stick, left or right | Turn the view 30 degrees |
| Both sticks pressed in, held 0.6 s | First person / third person |
| Grip squeezed behind either shoulder | The sword out. Squeezed there again: put away (bare hands) |
| Grip squeezed at the left hip | The bow out. Squeezed there again: put away |
| Either grip anywhere else | The game's grab (R1): hold on, climb |
| Sword out, a fast swing of the right hand | Attack (Square), once per swing |
| Sword out, right hand held up above your eyes, still for a quarter second | The sword is raised (Circle held) until the hand comes down. Aim the light with the left stick, as in the game (the blade does not aim it yet) |
| Holding on with the left grip, sword out: right hand raised 25 cm | The game draws back to stab (Square) |
| ... then the right hand brought down 30 cm | The stab (Square) |
| A, B, X, Y, triggers, Menu | As before: Square, Triangle and the rest are still on the buttons (Menu held 1 s recentres) |

Changed from milestone 3: the left grip was L1 (turn the camera to the colossus); in first person both grips are now
the grab. L1 has no control in first person. The sticks pressed in one at a time still change the weapon.

**Refused on purpose** (each is counted in the log with its reason):

- a swing within 0.8 s of a squeeze at a holster, or with the hand at a holster or behind the head;
- a fast move that goes backward (a reach for the back) or mostly upward;
- a swing while a grip is squeezed, or while the sword is raised, or within 0.4 s of the last;
- the stab's two moves while he stands or walks on the ground (the game would swing instead);
- a raise with the hand below eye height: a sword held before the face to look at it is not a raise;
- a squeeze that began before the hand reached a holster.

## How it works

### His body turns with the head (`motionHook`, `bodyStep` in `src/vr/vr_body.cpp`)

The game makes his whole pose from one turn and one place (`GetMotionMatrix`, 0x010B1D60, five times a frame). For
the length of that call the turn is replaced by the one your head leads; then the game's own is put back. So the
game still walks, jumps and grabs by its own facing, and everything drawn from his bones (the cloak, the weapons,
his hair) is made from the turned body. The game's turn-around animation, which swings his hips over 100 degrees
for a few frames when the stick reverses, is taken out beyond 35 degrees.

The body is turned only in the game's control modes seen on foot on the test route (standing, walking, attacking,
turning, sword raised, in the air, the roll's first frames). In any other (the roll itself, climbing, hanging,
riding, swimming: no test reaches the last four) his body is the game's, as it must be where it lies against a wall or a colossus. Every change of mode is
logged, so the next headset session shows which they are.

At a swing the game's own facing is set to the drawn body's, so the attack steps and strikes the way you face.

### His size from your height (`heightStep` in `src/vr/native_vr.cpp`)

OpenXR's STAGE space is the room's floor. The headset's height over it, taken as the middle of 1.5 s of readings
after each recentre, divided by 0.936, is your height; between 1.40 and 2.20 m the world's scale becomes height /
1.25 (Wander's height in game units). 1.70 m gives the old default, 1.36. Outside that range nothing changes and the
log says why. Wander's arm is shorter for his height than a person's, so it is drawn 7 % longer (`ARM_SCALE`) and
stretches up to 25 % more (`ARM_STRETCH`) when the controller is still further out.

### The sword in the hand (`measureHeld`, `wristAsk`)

Each frame, where the game places the sword's object, the mod reads how the blade and the hilt lie in his wrist
bone's own frame (the blade runs 0.984, -0.017, -0.175 there; the hilt is at 0.016, -0.017, -0.048). The wrist is
then turned and placed so the blade lies along the controller's handle (the OpenXR grip pose's -z, from the little
finger to the thumb) and the hilt sits at the grip point. `SOTC_VR_WEAPON_TILT` tips the blade toward the knuckles
(degrees) if it still looks off.

### Holsters (`holsterStep` in `src/vr/native_vr.cpp`)

The zones hang on the body the head leads, not on the head, so looking down at the hip does not move it. The back
zone starts 11 cm behind the eyes and reaches from shoulder height to a little over the head; a controller the
headset loses sight of there keeps its place for 0.8 s. The hip zone is a ball of 19 cm at the left hip. 0.6 s must
pass between two weapon changes.

### Swing, raise, stab (`swordFrame`, `sightHook`)

The speed is that of the blade's middle (35 cm out from the grip) against the head, over the last 60 ms. A swing
needs 3 m/s (`SWING_SPEED`) and is armed again once the blade has been under 1 m/s for 60 ms. At a swing, on foot,
the game's own facing is set to the drawn body's (all four copies of it), so the attack steps the way you face; not
while riding, climbing or in any control mode not seen on foot.

The raised sword's aim is the game's own (`doit_nico_sight_on`, steered by the stick). Writing the aim asked for
(sight + 516, + 520) before that routine is thrown away by its own step (0x013A9060); written after that step the
values hold, but the beam (sight + 640 + 584 yaw, + 644 pitch) does not follow them [proven, runs aim-1 and
aim-2: blade at yaw -32 pitch 50, beam stayed at yaw -38 pitch 9, and at his facing on the second raise]. Where the
beam really comes from is not found yet. While the sword is raised the log writes the blade's way and the game's
beam side by side.

## What other mods do (read from their source, 2026-12-18)

| Mod | Licence | Taken as an idea |
|---|---|---|
| dariulone/cyberpunk-vr-port | MIT | The head-led body: hold within 10 degrees, then turn at 300 degrees a second, 70 degrees while looking down. Height from the eyes over the floor / 0.936, accepted 1.40 to 2.20 m. Back holster that must beat the hips, a cooldown. A swing at 3 m/s of the blade, re-armed under 1 m/s, mute after a draw |
| Disonomouss/RDRVR | MIT (notice in `thirdparty/RDRVR`) | Body drawn on a heading of its own, off while riding. Arm stretch. Holster hysteresis of 3 cm. Hand speed over 60 ms with a lockout |
| rollingrock/Fallout-4-VR-Body (FRIK) | GPL-3.0 | The body scaled to the player's height |
| Vivecraft | LGPL-3.0 | The back holster: behind the head, near its height, fires once |
| JKXR, kyus2001/titanfall2vr | GPL-2.0, MIT | That a weapon must be turned from the grip pose to lie in the hand (their angles differ per weapon) |

No code was copied from any of them. The popular Titanfall 2 VR mod is closed source: nothing could be read.
UEVR, REFramework, Crysis VR, Half-Life 2 VR and Luke Ross's mods were not read.

## What was read from the running game [proven by probes]

| What | Where |
|---|---|
| The pose's start | `GetMotionMatrix` 0x010B1D60 (a0 matrices, a1 the table of bone turns, a2 skeleton, a3 the bones' own turns, t0 his place). The first of the bones' own turns is the root's turn in the world |
| His own turn | pointer at player object + 0x1CC. He faces along its +z |
| The table of bone turns | pointer at player object + 0x1E4. Each entry is the bone's matrix turn the other way round (-x, -y, -z, w) |
| A weapon | An object placed by `nico_weaponUpdateGeometry` 0x0137E198; its place and turn through pointers at +0x134 and +0x13C; its parent at +0xC0 (object) and +0xC4 (node; 0x00010000 is the sword's, on the right wrist), kind at +0xF0. It takes its turn from the table above, not from the matrices. The blade runs along the object's -z |
| Control mode | pointer at player object + 0x7E0: 0x018D99D0 standing, 0x018D99E8 walking, 0x018D9A18 attacking, 0x018D9A30 turning, 0x018D9B08 sword raised, 0x018D9BF8 in the air, 0x018D9C28 then 0x018D9BE0 the roll (a grip squeezed while walking) |
| His turn, kept four times | player object + 0xE0 (his own), + 0xF0, + 0x500, + 0x510. All must be set for a new turn to hold |
| The horse | player object + 0x9E0: the horse he rides; himself when on foot |
| An attack | Square, then the script's `SCRWeaponSword` 0x013B6858 the same frame and `SendCharaAttackMsg` 0.40 s later |
| The raise | Circle held; `nico_playerBeginHoistSword` 0x013B4F28 about 1.1 s later; then `doit_nico_sight_on` 0x013A9508 each frame (sight + 516 the pitch asked, + 520 the yaw asked, both made anew each frame by its step 0x013A9060; + 640 + 584 the beam's yaw, + 644 its pitch; + 8 the settings: 0x01465880 the sword's) |
| The stab's charge | `SCRPlayerBeginAccumulateAttack` 0x013B6260 (counted in the log; never seen: it needs a colossus) |

`tools/mips.py` is a small disassembler for the game's routines, written for this (`python -I tools/mips.py <name>`).

## Checks run, all without a headset

A scripted run of the temple: play begins at game clock tick 6770; the stick walks him back, left and forward, with
a jump and an attack. Scripted controllers (`SOTC_VR_FAKE_HANDS`) stand in for hands.

| Run | Build | What | Result |
|---|---|---|---|
| m4-1 to m4-3 | probes | Where the sword gets its turn | [proven] The cause of the tilt, as above |
| m4-4 | `02f18c8a` | The table of bone turns written | [proven, picture] The sword's turn in the wrist is now the same every frame, and the blade stands up out of the fist with the handle upright |
| body-2 | `51f4907b` | The head turned by script to 0, 25, 60, 90 and -70 degrees while the stick walks him back and left; the view pulled back to see him | [proven, pictures] Running backward on the stick, he is seen from behind in every picture: his back, not his face |
| body-3 | `ba173aa6` | The same, measured: his hips' line against the head's way, on frames where the body has come to rest | [proven] In every 5 s window his hips were within 35 degrees of the head's way at most (27.9 to 35.0), while the game's own facing was up to 180 degrees off. On average 6 to 29 degrees left: his own stance (see below). Arms: 0 frames out of reach in every window, the wrist 0.0 to 1.4 mm from the controller on average. [proven, pictures] From the eyes, looking 35 degrees down: both arms from the shoulders to the controllers, the sword upright in the fist |
| hol-1 | `797c8198` | The scripted round through the holsters, the whole route | [proven] 5 weapon changes asked, 5 done: left hip gave the bow, the back gave the sword, the same place again put it away. 2 squeezes that began before the hand arrived were refused. Swings from the reaches: 0 |
| hol-90c | `80b75755` | The same with the player turned 90 degrees (head, body and hands) | [proven] 4 asked, 4 done, the same places: the zones turn with the body |
| ear-1, ear-2 | `797c8198` | Both hands held beside the ears (25 cm out, 15 cm up, level with the eyes; and 20 cm out, 25 cm up, 5 cm back), squeezing 1 s in every 3 | [proven] 0 weapon changes in about 15 s each. [guess] That those squeezes reached the game as its grab follows from the code; no test line shows it |
| sword-1 | `11b4d51d` | The sword's scripted round, the stab allowed on the ground | [proven] Per round: the slash sent Square once and the game began one sword attack; the raise held Circle and the game raised the sword; grip + raise + plunge sent Square twice. The fast reach to the back was refused |
| sword-2 | `797c8198` | The same with the stab refused on foot | [proven] 2 swings, 2 attacks begun by the game; 2 raises, 2 begun by the game; 2 stabs refused "he stands on the ground"; 2 reaches to the back refused; nothing else fired |
| sword-3 | `797c8198` | `SOTC_VR_STAB=anywhere`, `SOTC_VR_HEIGHT=1.90` | [proven] 2 charges and 2 stabs sent; arms 0 out of reach at that size |
| h155 | `797c8198` | `SOTC_VR_HEIGHT=1.55`, the holster round | [proven] 4 changes asked, 4 done. One window had 49 arm frames out of reach: a held grip switched the body turn off and his shoulders swung away. Fixed after this run: the turn now depends on the game's control mode, not on the grips |
| face-2 to face-5 | `80b75755` to `a564c33d` | A swing while he stands still with the game's facing 180 degrees from the drawn body | [proven] Without the fix the game's attack carried him 0.66 units (0.9 m) backward. Setting only his own turn did not hold (the game put the old one back). With his four copies set (object + 0xE0, 0xF0, 0x500, 0x510) the turn holds and the attack carries him 0.66 units forward, the way the body faces |
| final-2 | `a564c33d` | The holster round over the whole route | [proven] 5 changes asked, 5 done; 16 arm windows, 0 frames out of reach in all; 72.0 eye frames a second and 0 missed in all 15 windows; swings 0 |
| final-3 | `a564c33d` | The sword's round over the whole route with the head turning | [proven] 72 eye frames a second, 0 missed. 1 swing, 3 raises (3 begun by the game), 5 fast moves refused. The scripted hands stay put while the head turns away from them, so later slashes went "backward" for the turned body and were refused, and 3 windows had arm frames out of reach (54, 11, 14). One grip + raise came during a roll (the game rolls him when a grip is squeezed while walking, control modes 0x018D9C28 then 0x018D9BE0): its two Squares were sent. Fixed in the next build |
| final-4 | `4c1a1f69` | The same | [proven] 72 eye frames a second, 0 missed. All 3 grip + raise moves refused, the one in the roll too. 1 swing, 1 sword attack begun by the game; 3 raises, 3 begun by the game. After the swing with the game's facing 180 degrees off, he was carried 0.66 units forward |
| final-5 | `4c1a1f69` | The holster round over the whole route | [proven] 5 changes asked, 5 done; 2 early squeezes refused; 16 arm windows with 0 frames out of reach; 72 eye frames a second and 0 missed in all 15 windows; swings 0 |
| aim-1, aim-2 | `84f7ffde`, `5bd536d6` | The sword raised with the blade tipped 40 degrees and turned 30 | [proven] The game's beam did not follow the blade by either way of writing the aim (above) |
| bow-1 | `84f7ffde` | The holster round with pictures looking down | [proven, picture] With the bow out, an arrow at his right hand; the bow not seen at his left |
| final-7 | `04446b75` (installed) | The sword's round over the whole route with the head turning | [proven] 72 eye frames a second, 0 missed in all 15 windows. 1 swing, 1 sword attack begun by the game, and it carried him 0.66 units forward with the game's facing 180 degrees off. 3 raises, 3 begun by the game; the beam moved with the stick. 3 grip + raise moves refused on foot, 5 fast moves refused (the scripted hands do not turn with the head) |
| final-8 | `04446b75` (installed) | The holster round over the whole route | [proven] 5 changes asked, 5 done; arms 0 frames out of reach in every window; 72 eye frames a second, 0 missed; swings 0 |
| down-1 | `a564c33d` | From the eyes, looking 35, 60 and 85 degrees down | [proven, pictures] Arms, hands, sword, the cloak's front. No head or face in view. Straight down the view looks into the dark opening of his collar |

## Known problems and what is not proven

- **No sigil was stabbed.** The stab's moves were only tried standing in the temple with the on-foot refusal lifted:
  there each sends Square once. Whether the game's charge begins on a colossus, and whether 25 cm up and 30 cm down
  feel right while hanging on, is for the headset. If the stab never fires on a colossus, the log will show
  "refused, he stands on the ground" with the control mode: `SOTC_VR_STAB=anywhere` lifts that check.
- **The body turn was never seen climbing, hanging, riding or swimming.** There his body is left to the game, by
  the list of control modes above. If a mode on foot is missing from the list his body will follow the stick in it.
- **The height was never measured by a headset.** If the measured height is wrong the log says what was read; a
  typed `SOTC_VR_HEIGHT` wins. The world's scale changes at the moment it is read (about 2 s in): expect one small
  jump in size then.
- **The blade's angle in the hand is geometry, not feel.** It lies along the controller's handle. A real sword is
  held with the blade tipped forward of that by some degrees; `SOTC_VR_WEAPON_TILT` sets it.
- **Where an attack lands.** The game strikes where its own animation swings the sword, not where your hand went:
  the swing only starts it. His facing is set to your body's at the swing so it goes the way you face.
- **The sword's light is not aimed by the blade** (see above): the left stick aims it while the sword is raised.
  The raise needs the hand above eye height.
- **With the bow out** (one picture, run bow-1) the arrow is at his right hand now; the bow itself was not seen at
  his left hand, and no weapon object was found within 12 cm of his left wrist. Where the game keeps the bow when
  it is not being drawn was not looked into: milestone 5.
- **A fast forward move from behind the head with the sword already out is a swing** (an overhead cut). After a
  squeeze at the back it is not, for 0.8 s.
- **His hips stand a quarter turned.** Standing still his hips face about 27 degrees left of his chest: the game's
  own stance. Looking down you will see his feet set that way.
- **A grip squeezed while walking rolls him.** That is the game's own R1, and in first person both grips are R1
  now. If rolls happen by accident, say so: the left grip can go back to L1.
- **The stab's refusal covers the control modes seen on the ground** (standing, walking, attacking, turning, sword
  raised, in the air, the roll). In one not yet seen, a grip held and the hand raised still sends Square.
- **Looking straight down** the view looks into his collar (dark). A dark block of hair on his neck is in the model
  too; it was only ever seen with the view pulled back behind him.
- **The light of the raised sword was not seen**: the test route is indoors.
- **Whether a real hand reaches the back zone** is untested: it begins 11 cm behind the eyes. Each squeeze at no
  holster is logged with where the hand was, so one session shows how far off a miss was. `SOTC_VR_HOLSTER_SIZE=1.3`
  brings the zone 2.5 cm closer and widens it.
- **Riding, mounting, the pause, the HUD** are as in docs/MILESTONE-2.md: Agro's neck in view while riding and the
  view through the horse while mounting are not fixed (milestone 5).
- The bow is aimed by the stick: milestone 5.

## Settings added

Given at the start, as before: `play-vr.cmd --set SOTC_VR_HEIGHT=1.75` (several `--set` may follow each other).

| Variable | Default | What |
|---|---|---|
| `SOTC_VR_HEIGHT` | measured | Your height in metres (1.40 to 2.20). Given: nothing is measured |
| `SOTC_VR_WORLD_SCALE` | 1.36, or from the height | Given: the height is not used |
| `SOTC_VR_ARM_SCALE` | 1.07 | His arms' length against the drawn ones |
| `SOTC_VR_ARM_STRETCH` | 1.25 | How much further they stretch to reach a controller |
| `SOTC_VR_BODY` | head | `game`: his body follows the stick, as before |
| `SOTC_VR_BODY_DEAD_ZONE` | 10 | Degrees the head may turn before the body follows |
| `SOTC_VR_BODY_TURN_SPEED` | 300 | Degrees a second |
| `SOTC_VR_WEAPON_TILT` | 0 | Degrees the blade is tipped from the handle toward the knuckles |
| `SOTC_VR_SWING` | 1 | 0: no swing and no stab by motion |
| `SOTC_VR_SWING_SPEED` | 3.0 | Metres a second of the blade's middle for a swing. Raise it if swings fire by accident |
| `SOTC_VR_RAISE` | 1 | 0: the sword is not raised by the hand |
| `SOTC_VR_STAB` | | `anywhere`: the stab's moves also count on the ground |
| `SOTC_VR_HOLSTER_SIZE` | 1.0 | Scales both zones |

Test-only: `SOTC_VR_FAKE_HANDS=swing` (a 14 s round: a slash, a raise, grip + raise + plunge, a fast reach to the
back), `SOTC_VR_FAKE_HANDS_YAW` (the scripted hands turned about the player), `SOTC_VR_FAKE_SQUEEZE` (fixed hands
squeeze 1 s in every 3).

## Still owed

- Before the source goes public: `build/build.py` and `tools/run.py` hold this PC's port folder as their default
  path. It must become a setting.
- Git: nothing is committed (no name or address is set for git on this PC).
- The gates of milestones 1, 2, 3 and 4, all for the headset.
