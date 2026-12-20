# Shadow of the Colossus VR: build plan

Written 2026-12-17 for the next model (Fable). Goal: a first-person PC VR mod with real hands, a sword you swing and stab,
a bow you draw, and climbing with your own arms. Target: Quest 3S over Virtual Desktop, RTX 5060 Ti, Ryzen 5 9600X.

Labels: **[proven]** = done or read directly on this PC. **[reported]** = from another project's docs, not checked here.
**[guess]** = inferred, usually from a function's name. Test guesses before building on them.

## 1. The short version

- The game is not an emulator copy. It is GenissonEmilio/ShadowOfTheColossusPC 1.2.38: the PS2 disc's code translated to C++
  and compiled on this PC, with full source and a compiler in the folder. [proven]
- The port wraps game functions by address this way, and the game's own function names are available. [proven from its source;
  no hook of ours has run yet]
- **astromaddie/sotc-vr** already draws this game in VR on the same Celosia base, GPL-3.0. It is third person, plays with
  ordinary buttons, and runs only on the Steam Frame. [reported] Reuse its stereo work.
- hookmanuk's RPCS3 VR build lists the PS3 version in stereo on PC. [reported] Useful to compare scale and comfort.
- sotc-vr's docs describe no first person, hands, motion sword, motion bow or physical climbing. That is this mod.
- **RDRVR** (the Red Dead Redemption VR mod in the user's Steam folder) is MIT with full source. Its hands, swings, holsters and
  horse camera are the best model for this mod. See section 7.
- **Someone else is building the same idea.** NullxVoid00/Shadow-of-the-Colossus-VR: first person, climbing, bow, wrist HUD, on a
  modified PCSX2. No code or download is published. Its README (16 Nov) lists as open: grabbing colossus 1, one-to-one
  climbing, physical stabbing, aiming the light beam. [reported] Those are the hard parts here too. Check it before milestone 6.

## 2. Where things are

| What | Where |
|---|---|
| Port (never edit in place) | the port 1.2.38 folder, written in `port-path.txt` (or `SOTC_PORT`) = `PORT` |
| Source | `PORT\compiler\source` (`game\overrides` = game hooks, `PS2Recomp\ps2xRuntime` = runtime and renderer) |
| Function names and addresses | `PORT\data\builds\a498a90c857ae6361d0d8e92\{gamecore,manager,kernel}\functions.csv` |
| Generated game code | `PORT\data\guest-objects-v1\scus\clang\...\*.cpp` |
| Port docs worth reading first | `compiler\source\docs\`: `native_renderer_map.md`, `decomp.md`, `known_issues.md` |
| Build script | `build\build.py` here (builds the stock-matching, probe and VR exes into `build\out`) |

Disc: USA, SCUS-97472. All addresses below are for it.

## 3. What was checked

- [proven] A new hook file, a rebuilt `native_renderer_gl.cpp` and a replaced override compile and link into a separate
  `build\out\game-vr.exe`. Several override modules can be registered side by side.
- [proven] Replacing an existing override needs the base library unpacked (otherwise: duplicate symbol). The script does it.
- [proven] Virtual Desktop's OpenXR runtime file lists `XR_KHR_opengl_enable`, `XR_KHR_vulkan_enable2`,
  `XR_FB_display_refresh_rate` and `XR_KHR_composition_layer_cylinder`. No session has been opened yet.
- [proven, milestone 0] The compile settings are matched: five unmodified port files rebuilt here come out byte-identical
  to the port's own objects, and relinking the stock inputs gives the stock exe apart from the link time. The host
  libraries are built with **g++** (CMake Release), not clang; only the generated game code uses clang.

### Launching and testing [proven 2026-12-17, milestone 0]
- Command: `game.exe <disc folder>\SCUS_974.72`, working folder = the player folder (it holds
  `celosia_settings.cfg`). From `desktop\model.py` `launch()`; `tools\run.py` here does the same.
- Variables: `game_environment()` in `desktop\model.py:392`. Key ones: `SOTC_NATIVE=1`, `SOTC_NATIVE_GL=1`,
  `SOTC_GRAPHICS_API=opengl`, `PS2X_MEMCARD_DIR`, `PS2X_STATE_DIR`, and `PATH` including `compiler\toolchain\bin`.
- **The game writes beside the disc**: `GAMECORE.XFF;1.cmd`, `KERNEL.XFF;1.cmd` and `MANAGER.XFF;1.cmd` are rewritten
  on every start. So `run.py` copies the disc folder once to `run\disc` (2.5 GB) and the port stays untouched.
- Headset-free testing that works on Windows: `PS2X_INPUT_SCRIPT` with `PS2X_INPUT_CLOCK=frames` (timed in VBlanks),
  `PS2X_SNAPSHOT_DIR` + `PS2X_SNAPSHOT_FRAMES=<n>` (a picture every n game frames, `index.txt` gives the frame),
  `SOTC_BENCHMARK_TRACE` + `SOTC_BENCHMARK_STOP_VBLANK` (one line per shown picture), `PS2X_HIDDEN_WINDOW`,
  `SOTC_FRAME_LOG` + `SOTC_FRAME_LOG_ALL` (per-frame times), `PS2X_STATS`.
- Not usable here: the port's `desktop_render_benchmark.py` needs a memory card with a save, its routes are named for
  Vulkan, and `SNAP` script entries only work on the PAL renderer. F5/F8 save states are Linux only (LEIA-ME.txt).
- Results: [docs/MILESTONE-0.md](docs/MILESTONE-0.md).

## 4. Design

### Picture
The renderer receives a frame as a list of draws, each with a full matrix; depth is the matrix's `w` row. So each draw can be
moved to each eye with one extra per-eye matrix, and a frame can be drawn again with a newer head pose. sotc-vr does this.
- Port from sotc-vr: the per-eye replay, HUD plane, cutscene screen, wider culling, per-eye effects and display pacing.
- Replace its Linux (GLX) session with the Windows OpenGL one (`XrGraphicsBindingOpenGLWin32KHR`). Start with OpenGL; the
  port's Vulkan path is experimental. Fallback: OpenGL to Direct3D 11 texture sharing.
- Start with two full eye passes; add single-pass only if measurements call for it.
- Start with motion trail, screen blur and depth of field off.

### Timing
sotc-vr makes the game produce one frame per headset frame and keeps 60 Hz work at 60. [reported] The port's docs mention both
a 1/30 s step and about 60 new frames a second, so **measure the game's real step first**. Physics, cloth and stamina must
run at normal speed. If the processor cannot make
a game frame per headset frame, redraw the last one with a fresh head pose instead. Aim for 72 Hz first (this headset already plays Cyberpunk there), then 90.

### First-person camera
- Position: Wander's head. Rotation: the headset only. **Never copy the head bone's rotation**: a shaking colossus would
  spin the view. Smooth the position.
- Hide head and hair in the eyes; keep the body and shadow.
- Cutscenes on a floating screen. Fade on cuts, falls, knockdowns and respawns. Snap or smooth turn.
- Comfort option: while a colossus thrashes, blend to a steadier anchor, with an optional vignette.
- Keep the game's own camera running underneath, pointed where the head looks, since game logic reads it.
- Keep third person as a toggle.

### Hands
Two-bone arm IK written to Wander's bones after his animation and before drawing, as display only at first. Blend back to the
animation for get-ups, mounting and cutscenes.

### Interactions: feed the game's own logic
Gestures decide *when*; the game's attack, damage, stamina and weak-point code decides *what happens*. This is how the Wind
Waker VR mod handles its sword. [reported]

| Action | What you do | First version | Full version |
|---|---|---|---|
| Draw sword / bow | Grip at hip / over shoulder | `setSelectWeapon` | Holsters with haptics |
| Swing | Swing the hand | Speed threshold presses attack | Swept blade test with hit haptics |
| Stab a sigil | Raise the sword, plunge it down | Raising starts the charge, plunging releases it | Stab lands at the blade tip |
| Sword light | Hold the sword up and aim it | Hand direction feeds the sight | Beam follows the real blade |
| Bow | Draw string, aim, let go | Hand direction feeds the sight; release fires | Draw length sets power |
| Climb | Grab fur or a ledge and pull | Grip = the game's grab; pulling = stick movement | Each hand sticks to its point on the moving colossus |
| Jump while climbing | Pull and release both hands | Presses jump | Throw speed sets direction |
| Agro | Reach for the mane to mount, pull reins | Game's mount and steering | Reins in both hands |
| Call Agro | Hand to mouth, or a button | Button | RDRVR's whistle gesture |

### Climbing, the important one
1. **Assisted.** Squeeze near a surface: hold the game's grab button. The held hand's movement becomes stick movement. Two hands
   are averaged, not added. Stamina stays the game's. Letting go with both hands drops you.
2. **Anchored.** Store each hand's point on the colossus surface itself so it moves with the fur, pin the visible hand there,
   and move Wander by the difference between pinned and real hand.
3. **Free (stretch goal).** Wander's body hangs and swings from the hands. Start only once 2 is solid on two colossi.

Starting numbers from the Cyberpunk ladder code: grab at 0.65 grip, release at 0.35, 11 cm reach; a new squeeze is
needed for each grab; losing tracking, pausing or recentring cancels cleanly. See its `cvr-rig` `ladder_climb.rs`,
`cvr-physhands` `climb_support.rs` and `blade_contact.rs`. They are Rust for another compiler: use them as designs.

## 5. Functions to start from

[proven] means the port's own code already uses it. The rest exist by name; what they do is a [guess].

| Area | Address |
|---|---|
| Camera [proven] | `iosgluGetCameraContext` 0x0108F518; context +0x40 projection, +0x5A0 view x projection |
| Camera [reported] | context +0x1A0 view; `doit_cameraman_manager` builds it each frame |
| View shape and culling [proven] | `update_camera_obj` 0x01162E30, clip matrix 0x011645B0, clip screen 0x01164710, distance to screen 0x01164858, enlarged frustum 0x01164AC0 (desktop `install()` in `sotc_widescreen.cpp`) |
| Controller input [proven] | `PSPadBackend::readState` and `GamepadState` in `ps2_pad.cpp`: feed the Touch controllers in here |
| Player [proven] | pointer 0x01465EA4, health 0x011E3EE4, grip 0x011E3EE0, `addPlayerGrip` 0x01358578 |
| Draw model [proven] | `modelDisp` 0x01097118 |
| Skeleton pose [proven] | 0x010B8590 (`decomp_skeleton.cpp`) |
| Aiming [proven] | `doit_nico_sight_on` 0x013A9508, stick input in f13/f14, shared by bow and sword (`sotc_bow_aim.h`) |
| Aiming | `get_hope_yaw` 0x013AA478, `get_hope_pitch` 0x013AA480, `get_hope_camera_direction` 0x013AA4A8 (all `_nico_sight_on`) |
| Climbing | `charrootdyn_detectCharClimbableWall` 0x010DC450, `charrootdyn_checkHangableEdgeWall` 0x010DC3F8, `GetCollisionEdgeHangQuaternion` 0x01119C08 |
| Grip points | `nico_setPlayerGripPoint` 0x013B70F0, `player_setGripHangPointGeometry` 0x013CBAA8, `player_setEdgeHangPointGeometry` 0x013CBA28 |
| Grip state | `nico_playeGripholdOn` 0x013B6A60, `nico_playeGripholdOff` 0x013B6A88 |
| Sword | `nico_swordstart` 0x013FD488, `nico_playerBeginHoistSword` 0x013B4F28, `nico_playerEndHoistSword` 0x013B4F90, `CheckSwordIndicateAimPoint` 0x013FF118, `AI_CheckDamage_Sword` 0x013D5430 |
| Bow | `AI_CheckDamage_Bow` 0x013D5330, `getArrowPos` 0x013B5298, `sendArrowPos` 0x013B6580 |
| Weapon choice | `getCurWeapon` 0x013B5078, `setSelectWeapon` 0x01407358 |
| Agro | `GAMEUTIL_get_riding_horse_object` 0x013437B8, `player_IsHorseHang` 0x013B51B0 |
| Time | `getFrameRateMode` 0x01345ED0, `GetGameTimeScaleRatio` 0x01345D40 |

**Hook traps**
- (`known_issues.md`) A wrapper around a function that calls others can return before that function has
finished. Change inputs on the way in; read results from a later function, not right after the call.
- (`decomp.md`) A function reached by a tail jump is called directly, so its hook never fires. Hook the caller too, and log once
  per hook to confirm it fires.
- (`decomp.md`) Module code is patched when the game loads it, so addresses in a disassembly can differ. Use
  `sotc_decomp::relocated` and `jalTarget`.

## 6. Milestones

Each ends with a build the user can try. Do not start the next until its gate passes.

| # | Build | Gate |
|---|---|---|
| 0 | Git repo, matched build flags, own launch script with a **separate data folder and memory card**, run on the flat screen | Looks the same as stock on the port's scripted route; the hook logs; game step and per-frame game and render time measured |
| 1 | sotc-vr's stereo layer on Windows OpenXR, third person | Steady 3D in the Quest 3S, correct scale, no popping at the edges, game speed normal |
| 2 | First-person camera, comfort, HUD, cutscene screen | 15 minutes of walking, riding and falling without discomfort |
| 3 | Hands and arms, weapon holsters | Hands match the controllers; animations hand over cleanly |
| 4 | Sword: swing, raise, light beam, stab | Kill a sigil by hand, with no accidental swings in 10 minutes |
| 5 | Bow and Agro | Hit a moving target on foot and while riding |
| 6 | Climbing 1, then 2 | **Beat Valus (colossus 1) from ground to last stab with motion controls** |
| 7 | Every colossus, settings menu, haptics, performance | Each fight finished in VR; list kept in the README |
| 8 | Release | See section 9 |

Milestone 6 is the first real demo. If something must be cut, cut Agro's reins and free climbing, not climbing stage 2.

## 7. Lessons from the user's downloaded VR mods

These are the mods the user meant by "my other VR mods". Read from their installed files, and RDRVR's public source.

| Mod | Licence | Use |
|---|---|---|
| **RDRVR 0.8.16.1**, Red Dead Redemption (Disonomouss/RDRVR) | MIT, source public | Copy and adapt, with credit |
| **Titanfall 2 VR** (CircuitLord) | Closed, all rights reserved | Ideas only, copy nothing |
| **Max Payne 2 VR** (evilSheep) | Source not published | Ideas only |
| **Alien: Isolation** (MotherVR / Grand files) | Not checked | Ideas only |

### RDRVR: the model to follow
Same problem as ours: a third-person game with a horse and melee, turned first person. Its renderer code is tied to that game, so
take stereo from sotc-vr and the **interaction layer** from here (`src/core/`):

| File | Take |
|---|---|
| `controllers.cpp`, `hands.h` | OpenXR input for many controllers; scripted fake hands for testing without a headset |
| `gestures.cpp`, `gun_melee.h` | Swing detection and calling the game's own hit function |
| `pose.cpp` | First-person anchor, recentre, turning, room-scale walking, horse view |
| `holster.cpp`, `body.cpp` | Design only: huge and specific to that game |
| `whistle.cpp` | Hand at the mouth to call the horse: this is "call Agro" |

Numbers it ships with, good starting points:
- **Punch or stab swing:** 1.5 m/s. **Weapon hit:** start tracking at 1.2 m/s, count it if the swing peaked at 1.0 m/s or more and
  is still moving in at half that on contact; one hit per swing, ready again below 0.8 m/s.
- **Measure hands relative to the player**, so walking, turning and riding never count as a swing.
- **Attacks land late:** that game's punch landed about 395 ms after the swing, cut to about 155 ms by moving the hit earlier in
  the animation. Expect the same with the Colossus sword, so measure it in milestone 4.
- **Grip:** 0.6. **Holster haptics:** a short buzz on reaching one. **Hold grip to keep the weapon; let go and it returns.**
- **Horse:** camera above the horse's own position, not the rider's bouncing head; height smoothed over 0.15 s; recentre 1.2 s
  after mounting; look freely while the stick steers.
- **First person:** head hidden, body held still with only arms and legs animated, idle animations off, eye height smoothed over
  0.35 s so there is no walk bob. Short scripted moments stay in first person; full cutscenes can be a screen or 3D.
- **Whistle:** within 10 cm of a point 8 cm below and 8 cm ahead of the eyes.
- **Stereo:** run once-per-frame things (rain, particles, cloth, exposure, shadows) once, not once per eye.

Its log on this PC at 90 Hz shows roughly 61 to 89 frames a second near the end of the last session, and 11.1 ms of processor
time per frame in the status file. Log the same numbers from milestone 1.

### Titanfall 2 VR: feel
- Grab reach is 15 cm around the hand plus a 1 m cone that widens to 40 cm, blocked by walls. A forgiving reach like this would
  suit fur and ledges, but keep it much shorter for climbing.
- Debug drawing colours each candidate: chosen, out of reach, blocked, beaten by a nearer one. Build this for climbing first.
- Grip can be hold or toggle. That matters here, because long climbs tire the hand.
- Cutscenes play on a screen unless the player forces 3D.

### Max Payne 2 VR: melee and options
- Enemies react only to hard swings, and swing direction picks the reaction.
- Grab zones can be shown, hidden or enlarged in settings. Trigger sensitivity is adjustable.
- Game assets are built on the player's PC during setup, never shipped. We must do the same.

### Changes to the milestones
- 2 and 5: start from RDRVR's anchor and horse camera. 3: hold or toggle grip, and visible grab zones.
- 4: start from its swing detector. 6: coloured grab debugging before any climbing code.

## 7b. Lessons from the mods made here

- **Accidental gestures annoy the user, and strict ones felt hard (Boosted Gear).** Require a fresh squeeze, log every refused
  gesture with its numbers, and put each threshold in the settings.
- **Count results, not just attempts (Bare Knuckle).** It logged 20 swings and 0 hits, and nobody could tell whether he missed or
  the counter was blind. Log swing, contact and damage separately.
- **Working here is not working everywhere (Holtzman).** Two players saw ingots and knives instead of the models. Write game,
  mod, GPU and headset versions at the top of the log, and have someone else test before release.
- **Find the bottleneck before tuning (Cyberpunk).** Most missed frames were on the processor. Log game, render and GPU time
  from milestone 1. Motion blur off.
- **Never ship untried.** Several earlier versions went out unplayed. Mark each version played or unplayed.

## 8. Risks

| Risk | Answer |
|---|---|
| The port is validated on 4 of 16 colossi (1, 2, 7, 9), on Linux | Test fights on the stock exe before blaming the mod; report port bugs upstream |
| Port and sotc-vr have diverged from Celosia | Port the VR layer in pieces, not as one merge; pin port 1.2.38 until milestone 6 |
| Motion sickness while a colossus thrashes | Headset-only rotation, steady anchor, vignette, third-person fallback |
| Climb moves are baked animations | That is why climbing has three stages |
| Agro's body disappears when ridden in sotc-vr [reported] | Fix in milestone 5 |
| Low-detail Wander arms up close | Accept at first; replacement hands later |

## 9. Releasing

The port is GPL-3.0, so the mod is too, with source, crediting the port, Celosia, PS2Recomp, sotc-vr and RDRVR (keep its MIT notice). **Never upload
`game-vr.exe`, generated game code or disc files**: they contain Sony's game. Ship source plus a patcher that rebuilds on each
player's own PC from their own disc, as the port does.

## 10. First message for Fable

> Read PLAN.md and do milestone 0 only. Work on a copy, never edit the installed
> port. Then read the VR layer in astromaddie/sotc-vr and the interaction code in Disonomouss/RDRVR (section 7) and write down
> which files milestones 1 to 4 need. Stop at the gate and show me the results.

## Sources

- https://github.com/GenissonEmilio/ShadowOfTheColossusPC
- https://github.com/astromaddie/sotc-vr (design: docs/VR_ARCHITECTURE.md, branch steam-frame)
- https://github.com/Disonomouss/RDRVR (read at commit fc3dfde)
- https://github.com/NullxVoid00/Shadow-of-the-Colossus-VR
- https://github.com/VR-WakerHD/VR-WakerHD
- https://github.com/ReTracedGames/OcarinaVR
