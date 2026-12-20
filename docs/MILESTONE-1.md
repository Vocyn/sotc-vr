# Milestone 1: stereo in the headset, third person

Written 2026-12-17. Port 1.2.38 (build id a498a90c857ae6361d0d8e92), USA disc SCUS-97472, RTX 5060 Ti, Ryzen 5 9600X.

**Status: three headset sessions ran on 2026-12-17. Played and reported right by the player: cutscenes in 3D, play
speed, and (third build) the distance: "it worked". Still waiting for the player's word on the rest of the gate
(steadiness, scale, edges).** The gate ("steady 3D in the Quest 3S, correct scale, no
popping at the edges, game speed normal") is judged by the person in the headset.

First real session (build `8634016c`, log `run\vr\last-game.log`) [proven, from the log; nobody has reported how it looks]:
- Virtual Desktop's runtime states OpenGL 4.0 as its minimum but makes a working session and swapchains on the port's
  3.3 context. The first build would have fallen back to flat over this; the check is now a log line only.
- Headset "Meta Quest 3" (what Virtual Desktop reports), eyes 2112 x 2304, sRGB swapchain, 72 Hz, field of view
  43/45 degrees sideways, 48 up, 50 down, eye separation 68 mm, Touch controllers recognised.
- Title screen and cutscenes: 72.0 eye frames a second, 0 to 2 missed per 10 s; game 60.0 frames a second. The title
  screen ran in 3D with the head's camera; cutscenes on the screen.
- **Open play was too slow** (about 12 minutes, 45,000 game frames): 55 to 68 eye frames a second, up to 235 missed
  per 10 s, and the game itself slowed to 51 to 57 frames a second (so it ran in slight slow motion). The renderer
  was busy 9 to 16 ms per display frame and the GPU 7.6 to 13 ms, with 1,900 to 3,300 draws per eye. Lighter scenes
  (1,300 draws) held 72 with 4 ms busy. The headset-free tests had shown 3 to 4 ms busy for the same work: they ran
  with nothing encoding video for a headset beside them.
- The player's feedback was four requests (cutscenes in 3D, faster, more detail in the distance, the PC window
  showing the headset's view), answered in the section "Second build" below. No verdict on the gate yet.

## Third build (2026-12-17, `04a5c057`, 95,294,464 bytes): played once

Third headset session (about 45 s of log, ended normally): the player reports the distance fix "worked" [reported by
the player]. Log: 72 eye frames a second (19 missed in the first window, at start-up), game 60, time scale 1.000,
render thread busy 0.5 to 1.5 ms, GPU 4.4 to 6.0 ms, no error line [proven].

**Second headset session** (build `18dc7587`, about 5.5 minutes, into the open plain). The player: "cutscene in 3d,
play is normal, distance looks bad still ... very pixelated in the distance and it looks worse in vr", with a
picture of the PC window (so the window shows the eye's view on screen) [reported by the player]. From the log
[proven]: 72 eye frames a second in most 10-second windows and 60.0 game frames a second throughout; render thread
busy 1.0 to 2.3 ms (first session: 9 to 16), GPU 5 to 11 ms. On the plain, 5 windows missed 20 to 45 frames with
the same busy and GPU times as their neighbours, so the cause is outside the game's own work; not looked into.
Two later windows at 46 to 49 eye frames a second were caused by test runs of mine started while the game was
still open: do not run tests while a headset session is up.

**Why the distance was blocky.** The game does not draw its sky and far scenery into the picture directly. It
draws them into a 256 x 256 copy and stretches that over the whole picture (the PS2's `bgEnd`; the port keeps it:
`backgroundSmall`), and fades the far part of the world into the same copy for its haze. On a 512-wide TV picture
that is one copy pixel per two screen pixels. Over an eye's 2112 pixels and 90 degrees it is one per eight, about
3 a degree: every far cliff, the distant temple and the sky are an 8-times enlargement. No texture or model
setting touches it, which is why the second build's detail settings did not help.

**The fix.** During an eye pass the copy is made at the eye's own size (`SOTC_VR_FAR_DETAIL`, default 1.0 = the
eye's size, 0.5 = half, 0 = the PS2's 256 x 256). The flat picture and the HUD passes keep 256 x 256, so the port's
own picture is unchanged. The haze itself, and how far the game draws things, are still the game's.

| Check on the third build | Result |
|---|---|
| Sky and far hills in eye pictures of the opening, old size against new | Visibly sharper clouds and far bridge with 0.5 and 1.0; far world geometry was already sharp [proven by eye on saved pictures. The plain from the player's picture is beyond the test route: not seen] |
| Cost, runs made alone | None measurable: GPU 7.4 / 6.6 / 4.5 / 4.8 ms with the full-size copy against 7.8 / 7.1 / 4.8 / 4.9 ms with 256 x 256 in the same windows [proven] |
| Flat picture with VR on against stock, paired by clock tick | 122 captures: mean 0.18 %, one over 1.5 % (capture 34) [proven] |
| Fake session, full route, run alone | Exit code 0, no error line, 72.0 eye frames a second and none missed in all 15 windows, game 60.0, time scale 1.000 [proven] |

Not repeated on this build: the eye culling self-check, the identity test (it keeps the 256 x 256 copy by design)
and VR off against stock (the change is inside the eye pass only).

## Second build (2026-12-17, `18dc7587`, 95,293,952 bytes): played once

What the player asked for after the first session, and what was done. Everything below is checked without a headset
only; nobody has seen this build in one.

1. **Cutscenes in 3D.** Now the default: a cutscene is drawn around the head like play, with head culling, and its
   two black bars are left out (in the eyes they would be strips fixed to the face). Subtitles stay on the HUD plane.
   `SOTC_VR_CUTSCENES=screen` brings the flat screen back. [proven on the route's cutscenes: eye pictures are complete
   and 0 % black, where the first try at it left 29 % black bars; the log counts the bars left out]
2. **The PC window shows the headset's view.** In 3D scenes the window gets the left eye's picture, its middle cut to
   4:3, with the HUD; it is handed over the same way the port hands over its own picture. Menus and logos still show
   the normal picture. [proven: the captures of what the window is given are 1440 x 1080 eye pictures, upright; the
   window itself was hidden in these runs]
3. **Faster.** Three changes, all in what the render thread does per display frame:
   - The normal flat picture is no longer drawn during 3D scenes (it was a third pass over every draw, only for the
     window). The window's eye copy replaces it.
   - An eye's pass leaves out the draws that eye cannot see (boxes of static meshes are worked out once, when they
     are loaded). Head culling draws for 15 degrees more than the eyes see, so this is a third to a half of the draws.
   - When a drawn frame takes more than about 0.65 of the display period, display frames that have no new game frame
     (12 a second at 72 Hz) send the last pictures again and let the headset turn them to the head, instead of
     drawing both eyes a second time.
   The `[vr-perf]` line now also says how the render thread's time splits (flat, HUD, eyes, waiting for the GPU), so
   the next headset session shows where the time goes.
4. **More detail in the distance.** `play-vr.cmd` now sets the port's own options `texture_filter=6` (16x
   anisotropic: the default took the blur level the PS2 chose for a 512 x 448 picture) and `model_detail=2` (every
   model at its finest level). They are added once to `run\vr\celosia_settings.cfg`; F10 in the game changes them.
   **What this does not change:** how far the game draws things, its fog and its terrain levels are the game's own
   code (the port's work list calls a longer draw distance "hard"). [proven: the filter is applied, and on identical
   frames of the flat game at 4x size it shows crisper cliff and ground textures in places (up to 1.6x the local
   detail), about the same over the whole picture. Model detail changed nothing on the test route, as the port's
   notes say (the game already uses the finest level in the shrine); its effect and cost in the open world are not
   measured]

Measured without a headset (fake 72 Hz session, eyes 2112 x 2239, `play-vr.cmd`'s settings, route play in the shrine,
1,600 to 2,700 draws per eye after the cut; runs made one at a time):

| Per display frame | First build's behaviour | Second build, every frame drawn (`REDRAW=always`) | Second build as shipped |
|---|---|---|---|
| Render thread busy (the game cannot hand over a frame meanwhile) | 3.3 to 3.9 ms | 2.0 to 2.6 ms | 1.9 to 2.2 ms |
| Then waiting for the GPU to finish | 8.0 to 8.5 ms | 6.3 to 7.3 ms | 5.3 to 6.3 ms |
| Draws sent per eye pass | 2,750 to 4,220 | 1,560 to 2,660 | the same (1,140 to 1,570 left out) |
| Frames a second with both eyes drawn | 72 | 72 | 60 (the other 12 sent again), 72 in light scenes |

The middle column is the one to expect when the headset session is slow: in the first session the game made about
as many frames as the display showed, so there were few frames to send again. That is a third less busy time and a
sixth less GPU wait, not the larger figures of the last column.

Both hold 72 eye frames and 60 game frames a second here, so this shows less work, not a higher frame rate. Whether
it is enough in the headset is unknown: the first session's busy time was 3 times what these tests show. [proven for
the numbers; the headset result is a guess]

Timing of the three model detail levels and of 16x filtering against trilinear: no difference above the noise
(GPU 8.3 to 8.6 ms in the same window). An earlier set of runs that showed "finest models" at twice the GPU time was
wrong: something else was using the GPU during those runs, and the repeat did not show it.

Checks on this build:

| Check | Result |
|---|---|
| Eye culling against no culling, same frame (`SOTC_VR_EYE_CULL=check`: the left eye's view drawn both ways and compared), full route with the scripted head | 370 checks, **0 pixels differ in every one**, with 32 to 1,442 draws left out [proven on the route: title, cutscenes, the shrine. Not proven for water with a mirror image or the open world; draws that feed the mirror image and shadow volumes are never left out] |
| VR build with VR off against stock | 123 captures: mean 0.14 %, one over 1.5 % (capture 34, 3.2 %, as before) [proven] |
| Flat picture with VR on (`SOTC_VR_MIRROR=flat`, 3D cutscenes) against stock, paired by clock tick | 122 captures: mean 0.17 %, one over 1.5 % (capture 34) [proven]. Five runs at once made this fail (the cutscene fell out of step with the clock under load); alone it passes |
| Identity test | Left and right identical in all 304 checks. Against the flat picture: median 3 pixels of 229,376 differ by more than 8 of 255; 8 checks over 0.5 %, as in the first build [proven] |
| Fake session, full route, run alone | Exit code 0, no error line. 72.0 eye frames a second and none missed in all 15 windows, game 60.0, time scale 1.000. Render thread busy 0.6 to 2.3 ms, GPU 4.5 to 8.8 ms [proven] |
| A visible window, 60 s into play (run beside another test) | Exit code 0, no error line, the log says the window got the left eye's picture, 70 to 72 eye frames a second, game 60. Nobody looked at the window [proven for what the log shows] |
| Settings file | An existing `celosia_settings.cfg` gets the two detail lines added once; a second start adds nothing [proven on a copy of the real file] |

Not tried: the resubmitted frames in a real headset (`SOTC_VR_REDRAW=always` turns them off), how the window looks
on screen, 3D cutscenes beyond the opening one, anything in the open world. With model detail above the game's own,
the port tests a model's parts against the camera itself; that test reads the same camera matrix that head culling
widens (context +0x5A0), so it should not cut parts at the edges of the head's view [by reading the code, not run:
the route never draws a model at a coarser level]. If open play is slower or things vanish at the edges, set Model
detail back to the game's in the F10 menu first. `effect_detail=1` (the port says it fixes blocky fogged far cliffs
at high resolutions) was tried once for a comparison picture; the two runs were out of step, nothing learnt, not set.

Labels: **[proven]** = measured or seen in a run here. **[reported]** = taken from sotc-vr's notes. **[guess]** = not checked.

## To try it

1. Put the Quest 3S on and connect it to this PC with Virtual Desktop, set to 72 Hz (the only rate tested).
2. Start `play-vr.cmd`. SteamVR is not needed: the game talks to Virtual Desktop's own OpenXR runtime.
3. Look straight ahead until the picture appears (the view centres itself 0.4 s after the game is in focus).

If something is wrong, the log is `run\vr\last-game.log`; the lines that matter start with `[vr]` and `[openxr]`.
With no headset connected the log says so and the game runs on the flat screen as usual. [proven: `play-vr.cmd` was
started once that way; the game window opened and the log said so]

If the picture judders or the game runs slow: the `[vr-perf]` lines in the log (one every 10 s) show eye frames a
second, missed frames, game frames a second and where the render thread's time went. Things to try, one at a time:
`play-vr.cmd --set SOTC_VR_EYE_SCALE=0.8` (smaller eye pictures; about a fifth of the GPU time depends on their
size), `--set SOTC_VR_MIRROR=0` (no window picture), `--set SOTC_VR_REDRAW=fresh` (never draw the eyes twice for one
game frame).

| Touch control | PS2 button |
|---|---|
| Left stick, right stick | Left stick, right stick |
| A, B (right hand) | Cross, Circle |
| X, Y (left hand) | Square, Triangle |
| Grips | L1 (left), R1 (right) |
| Triggers | L2 (left), R2 (right) |
| Left stick click, right stick click | D-pad left, D-pad right |
| Menu (left hand), short press | Start |
| Menu held for 1 second | Recentre the view (a short buzz confirms) |

The keyboard and a gamepad keep working. The controller mapping is [guess] until tried: no controller was connected.

What to check for the gate, and what to tell me:
- Is the picture steady when you turn and lean? (Edges, near things, the ground.)
- Does Wander look like a person of normal height, and do doors and steps look the right size?
- Does anything appear or vanish at the edge of view when you turn your head quickly?
- Does the game run at normal speed, and is motion smooth when the camera pans? (See "Not done" below.)
- Cutscenes, the title screen and play are in 3D around you; menus and logos show on a flat screen in front of you.

## What was built

- **`src/vr/native_vr.cpp`, `.h`, `xr_loader.h`**: the OpenXR session on the renderer's own OpenGL context
  (`XR_KHR_opengl_enable`, Win32 binding), eye swapchains, head and eye poses, Touch controllers, settings, the log.
  No loader DLL: the active runtime is found in the registry and loaded directly. Also a "fake session" that runs the
  same eye loop with no headset at all, on its own 72 Hz clock with a scripted head, and can save eye pictures.
- **`src/vr/gl_backend_vr.inc`, `gl_renderer_vr.inc`** (included by the mod's copy of the port's
  `native_renderer_gl.cpp`): the eye loop. The render thread waits on the headset, takes the newest game frame if there
  is one, and draws both eyes from it with the head pose predicted for that display frame. Head turns never wait for
  the game: at 72 Hz every display frame gets a fresh pose even though the game makes 60 frames a second.
- **`src/vr/vr_game.cpp`**: the game hooks: the frame's camera for the eyes, and head culling (below).
- **`port/`**: the mod's copies of three port files with small changes inside `#if defined(PS2X_VR)`:
  `native_renderer_gl.cpp` (13 places), `ps2_pad.cpp` (2), `game/overrides/sotc_native.cpp` (5). The installed port is
  untouched; `build.py` still proves the port's own files compile to identical objects before it builds the VR exe.
- **Scenes.** Play, the title screen and (second build) cutscenes are drawn in 3D around the head, with the flat 2D
  (HUD, text, menus over the world) on a plane 1.5 m ahead that follows the head. Frames with no 3D world (logos,
  menus) show the normal flat picture on a 3.6 m screen 3 m away, fixed in the room where you were looking as it
  opened. The first build put cutscenes on that screen too.
- **Off in the eyes**, as PLAN.md section 6 says: motion trail, screen blur, depth of field, the sun flare.
- **The desktop window** shows the normal game picture on the flat screen scenes, and the left eye's picture in 3D
  scenes (second build; the first build drew the normal picture always).

Ported from astromaddie/sotc-vr (GPL-3.0): commits 256b05a (eye loop, eye maths), a497d3f and 4350186 (head culling).

### Two things this port needed that sotc-vr did not

1. **A frame's draws use the previous frame's camera.** [proven] In this port the game builds its camera
   (`doit_cameraman_manager`, 0x0141D280) after nearly all of the frame's draws were recorded (2,697 of 2,698 in the
   shrine). sotc-vr runs the camera manager early in the frame through an override this port does not have. So each
   frame is handed to the eye loop with two cameras and the number of draws made before the camera was built.
   Found by the steadiness check below: without it 40 to 85 % of the draws shifted whenever the head turned.
2. **The game's depth-tested 2D effects** carry real clip-space positions, so they are placed in the world for each
   eye like any other draw (sotc-vr left them at the game camera's screen position at this stage).

### Head culling

The game only draws what its own 50 x 41 degree camera sees. Right after the game builds its camera, the mod turns
the camera's projection matrices to where the head looks and widens them to the eyes' field of view plus 15 degrees
(69 left and right, 59 up, 70 down for the Quest-like test eyes), so the game culls and draws for the head. The eye
loop maps the draws back. `SOTC_VR_CULL=game` switches it off for comparison.

## Checks run, all without a headset

All on the final build (`build/out/vr/game.exe`, 95,279,104 bytes, sha256 starts `6cdbaf596cf7c949`) unless a row says
otherwise. "Route" = the scripted run of milestone 0: boot, title screen, opening cutscene, 37 s of play in the shrine.

| Check | Result |
|---|---|
| Build | Flag check passes for all 7 port files (identical objects); relinked stock exe identical to the installed one [proven] |
| VR build with VR off, full route, against stock | 125 captures before VBlank 7500: mean 0.09 % changed pixels, one over 1.5 % (capture 34, 3.6 %; two stock runs differ by 3.5 % there). Exit code 0 [proven] |
| VR switched on but no headset | Log: "no headset is connected to the OpenXR runtime: the game runs flat"; 43 captures match stock the same way (mean 0.10 %) [proven] |
| `play-vr.cmd` itself, no headset | Started as a double-click does: the game window opened, same log line, own folder `run\vr` [proven] |
| Fake session, full route, eyes 2064 x 2188, scripted head | Exit code 0, no error line in the log. 72.0 eye frames a second, none missed in any of the 15 ten-second windows. The game keeps 60.0 frames a second, time scale 1.000: **game speed is unchanged**. In 4 of the 30 five-second windows one game frame of 300 took two clock ticks (stock: 1 of 30) [proven] |
| The same with a visible window | 72 eye frames a second, none missed: the desktop window's picture does not hold the eyes back [proven, build `0d964c7c`] |
| Flat picture with VR on (fake session, head culling on) against stock, paired by game clock tick | 123 captures: mean 0.18 %, two over 1.5 % (3.3 % at capture 34, 1.7 %). Two stock runs paired the same way: mean 0.09 %, capture 34 at 3.5 % [proven] |
| Identity test (`SOTC_VR_EYE=identity`: both eyes drawn with the game's own view) | Left and right eye identical in all 309 checks (0 pixels differ). Against the flat picture: median 0.001 % of pixels differ by more than 8 of 255; 9 checks over 0.5 %, worst 6.8 % [proven]. Cause of those not looked at; the eyes leave out the motion trail and keep their own effect history [guess] |
| Steadiness of head culling (`SOTC_VR_CULL_CHECK=1`, scripted head moving, game camera still) | 0.2 to 0.5 % of draws change when only the head turns, the same as when nothing moves (0.3 to 0.6 %: animated things). Before the two-camera fix: 40 to 85 % [proven] |
| Head culling against culling off, same head turn (`tools/eye_diff.py`), at 0 and at 22 degrees | Inside the game's own view the two eye pictures are the same picture: 3 to 4 % of pixels differ by more than 8 of 255, 0.2 to 0.3 % by more than 32 (the runs are one or two game frames apart). Outside it 30 to 41 % differ: what culling off leaves undrawn [proven, build `0d964c7c`] |
| Looking around (fixed head turns 90 left, 90 right, 180 behind, 45 with 35 up, 45 with 35 down, 60 up, 60 down) | The shrine is complete in every direction, floor and ceiling included; no holes at the edges. Before head culling the side walls and arches were missing even looking straight ahead [proven, by eye on saved pictures, build `0d964c7c`] |
| Scale | From an eye pair at 2064 x 2188 at world scale 1.0: Wander is 2.16 m away (stereo shift 27.7 px) and 528 px tall = **1.25 m** (about 4 % uncertain); sotc-vr measured 1.249. Default set to 1.36. Measured again at 1.36 on the final build: 2.97 m away, **1.71 m tall** [proven for the measurement; that 1.70 m is the right height is a choice] |
| Speed at the full eye size (shrine, 2,700 to 4,250 draws per eye) | GPU 7.1 to 8.4 ms per display frame for both eyes; the renderer is busy 2.7 to 4.0 ms (longest 9.3); game frame 16.67 ms (longest 47 ms, once); 72 eye frames a second held [proven]. 90 Hz (11.1 ms) is not tested |
| Camera manager calls that "came back early" | 9 on the route, all before the title screen, while the game's own camera is in use. Such a frame is now drawn with the camera its draws were made with [proven that it happens only there on the route; the handling itself is by reasoning] |

The top of each log carries the mod and port version, the OpenXR runtime and its version, the GPU and driver, and
(once a real session starts) the headset's name, the eye size, refresh rate and swapchain format. `[vr-perf]` carries
game frame time, renderer time and GPU time.

What the headset-free tests cannot show: that Virtual Desktop accepts the OpenGL session and swapchains, the real
field of view and eye size, the controllers, and how any of it feels.

## Not done, and known problems

- **Game frame rate against the headset's.** The game makes 60 frames a second. At 72 Hz one display frame in six
  shows the same game frame again, so things that move (and the game camera's own pans) can look slightly uneven,
  12 times a second, while head movement stays smooth. sotc-vr fixes this by letting the headset drive the game's
  clock (its commit 3d31efa). Not ported: it is the one change that could break game speed, and it relies on five
  addresses in the game's kernel that are unproven in this build. Next step if the unevenness bothers you.
- **The title screen's dark band** behind the logo ends at the HUD plane's edges, so it shows as a grey rectangle.
- **HUD items the game places by projecting a world point** are computed through the widened camera, so they
  may sit in the wrong place on the HUD plane. None seen on the route (button hints and text are fine). [guess]
- **Sorting and level of detail** still follow the game camera's direction, not the head's (sotc-vr changes this in
  routines that are the game's own code in this port). Could show as wrong draw order of see-through things when
  looking far to the side. [guess]
- **A frame in which the game builds its camera twice** (3 of 9,000 on the route) uses the second camera for the few
  draws made between the two.
- From sotc-vr's notes [reported]: Agro's body may not be drawn while ridden; billboards face the game camera, not
  each eye; reflections follow the game camera.
- The flat screen (menus, logos) stays where it opened; look away and it is beside you. Hold Menu to recentre.
- **In a 3D cutscene the camera is the game's**: it cuts and moves as the cutscene does, and its tilt is taken out,
  so a shot that looks up at something needs you to look up. Things the cutscene kept just outside its frame may
  be visible. [guess: only the opening cutscene was looked at]
- **Where the GPU time of an eye pass goes is not understood.** It is 7 to 9 ms for both eyes in the shrine and
  hardly changes with the eye size (a quarter of the pixels: a fifth less) or with the number of draws (40 % fewer:
  up to a tenth less). A timing of the passes inside the port's frame routine is the next step if it is still slow.
- The process keeps running flat if the headset session ends.

## Settings

Environment variables read at start; `play-vr.cmd --set NAME=VALUE` sets one for a start.

| Variable | Default | What |
|---|---|---|
| `SOTC_VR` | set by `play-vr.cmd` | 1 turns VR on; unset, the build behaves as the port |
| `SOTC_VR_WORLD_SCALE` | 1.36 | Apparent size of the world |
| `SOTC_VR_EYE_SCALE` | 1.0 | Eye picture size against the headset's recommended size (lower is faster) |
| `SOTC_VR_REFRESH` | 0 (leave it) | Ask the runtime for this refresh rate |
| `SOTC_VR_CUTSCENES` | immersive | Cutscenes in 3D around you, without the black bars. `screen` puts them on the flat screen as in the first build |
| `SOTC_VR_HUD_DISTANCE`, `SOTC_VR_HUD_FOV` | 1.5 m, 50 degrees | The HUD plane |
| `SOTC_VR_CINEMA_DISTANCE`, `SOTC_VR_CINEMA_WIDTH` | 3 m, 3.6 m | The cutscene screen |
| `SOTC_VR_LEVEL_PITCH` | 1 | The game camera's tilt is taken out, so the horizon stays level |
| `SOTC_VR_HEAD_TRANSLATION` | 1.0 | How much leaning moves the view |
| `SOTC_VR_CULL`, `SOTC_VR_CULL_MARGIN` | head, 15 degrees | Head culling; `game` turns it off |
| `SOTC_VR_MIRROR` | eye | What the desktop window shows during play and 3D cutscenes. `eye`: the left eye's picture, cut to 4:3 (costs one copy). `flat`: the normal game picture, drawn as an extra pass of the whole frame (as the first build did; slower). `0`: nothing new |
| `SOTC_VR_REDRAW` | auto | What a display frame without a new game frame shows (12 a second at 72 Hz). `always`: the eyes are drawn again for the new head pose. `fresh`: the last pictures go out again and the headset turns them to the head. `auto`: `fresh` while a drawn frame takes more than about 0.65 of the display period, `always` once it is back under half |
| `SOTC_VR_EYE_CULL` | 1 | 1: an eye's pass leaves out draws wholly outside that eye's view. 0: every draw goes to both eyes. `check` is a test: the left eye's view is drawn with and without and the pictures compared |
| `SOTC_VR_FAR_DETAIL` | 1.0 | Size of the game's copy of the sky and far scenery during an eye pass, as a fraction of the eye's size. 0 = the PS2's 256 x 256 (blocky in a headset) |
| `SOTC_VR_HUD_REUSE` | 1 | The HUD's picture is drawn again only when its draws change (and every 15 game frames) |
| `SOTC_VR_HOLD` | 0 | 1 pauses the game while the headset is not in focus |

Test-only: `SOTC_VR_FAKE`, `SOTC_VR_FORCE_RENDER`, `SOTC_VR_FORCE_HZ`, `SOTC_VR_HEAD_PATH`, `SOTC_VR_DIAG_YAW`,
`SOTC_VR_DIAG_PITCH`, `SOTC_VR_DIAG_YAW_LIST` (`yaw[/pitch],...[:seconds each]`; a fixed `DIAG_YAW` alone is taken out
by the recentre), `SOTC_VR_DUMP_EVERY`, `SOTC_VR_DUMP_DIR`, `SOTC_VR_EYE`,
`SOTC_VR_EYE_WIDTH`, `SOTC_VR_CULL_CHECK`, `SOTC_VR_START_DELAY_MS`. A test run stops itself if a real headset session
becomes visible, so a scripted run can never play into a headset someone is wearing.

## How the checks were run

```
python build/build.py
python tools/run.py route --label vr-off-full --exe build/out/vr/game.exe
python tools/run.py route --label final-fake --exe build/out/vr/game.exe --fake --dump-every 2900 --set SOTC_VR_HEAD_PATH=1 --set SOTC_VR_CULL_CHECK=1
python tools/run.py route --label flat-2 --exe build/out/vr/game.exe --fake --set SOTC_VR_EYE_WIDTH=1032 --set PS2X_SNAPSHOT_FRAMES=3 --stop-vblank 7600
python tools/compare.py run/routes/stock-a run/routes/flat-2 --by-vblank --until-vblank 7500
python tools/run.py route --label identity-1 --exe build/out/vr/game.exe --fake --set SOTC_VR_EYE=identity
python tools/run.py route --label no-headset --exe build/out/vr/game.exe --set SOTC_VR=1 --stop-vblank 2600
python tools/run.py route --label turns-1 --exe build/out/vr/game.exe --fake --dump-every 150 --set SOTC_VR_EYE_WIDTH=516 --set "SOTC_VR_DIAG_YAW_LIST=0,90,-90,180,45/35,-45/-35,0/60,0/-60:4"
python tools/run.py route --label yaw22-head --exe build/out/vr/game.exe --fake --dump-every 2900 --set SOTC_VR_EYE_WIDTH=1032 --set "SOTC_VR_DIAG_YAW_LIST=0,22:35"
python tools/run.py route --label yaw22-game --exe build/out/vr/game.exe --fake --dump-every 2900 --set SOTC_VR_EYE_WIDTH=1032 --set "SOTC_VR_DIAG_YAW_LIST=0,22:35" --set SOTC_VR_CULL=game
python tools/eye_diff.py run/routes/yaw22-head run/routes/yaw22-game 8700 --yaw 22
```

Second build (`--as-vr` gives a route run `play-vr.cmd`'s settings file; `--cfg` changes one line of it):

```
python tools/run.py route --label p-md0 --as-vr --exe build/out/vr/game.exe --fake --set SOTC_VR_EYE_WIDTH=2112 --set SOTC_VR_HEAD_PATH=1 --stop-vblank 8500 --cfg model_detail=0
python tools/run.py route --label p-md0-old --as-vr ... --cfg model_detail=0 --set SOTC_VR_MIRROR=flat --set SOTC_VR_EYE_CULL=0 --set SOTC_VR_HUD_REUSE=0 --set SOTC_VR_REDRAW=always
python tools/perf_table.py run/routes/p-md0-old/last-game.log run/routes/p-md0/last-game.log
python tools/run.py route --label v-cullcheck --as-vr --exe build/out/vr/game.exe --fake --set SOTC_VR_EYE_WIDTH=2112 --set SOTC_VR_HEAD_PATH=1 --set SOTC_VR_EYE_CULL=check
python tools/run.py route --label v-dumps --as-vr --exe build/out/vr/game.exe --fake --set SOTC_VR_EYE_WIDTH=2112 --set SOTC_VR_HEAD_PATH=1 --dump-every 725
python tools/run.py route --label v-flat2 --exe build/out/vr/game.exe --fake --set SOTC_VR_EYE_WIDTH=1032 --set PS2X_SNAPSHOT_FRAMES=3 --set SOTC_VR_MIRROR=flat --stop-vblank 7600
python tools/run.py route --label v-hi-tf6 --exe build/out/vr/game.exe --cfg render_scale=4 --cfg texture_filter=6 --stop-vblank 7600
```

Timing runs must be made one at a time, with nothing else using the GPU: two sets made here disagreed by a factor
of two until that was done.

Build `0d964c7c` differs from the final one only in the `[vr-perf]` line (the game frame time was added after it).

`--by-vblank` is new in `compare.py`: a VR run reaches each game frame 6 to 8 clock ticks later than stock (the eye
loop picks frames up at its own rate), and the game's cutscenes run on the clock, so captures are paired by tick.

## Still owed from PLAN.md section 10

- Read RDRVR's interaction code and write the file list for milestones 2 to 4. (Milestones 2 and 3 are built,
  docs/MILESTONE-2.md; the list for milestone 4 is still owed.)
- Git: nothing is committed (no name or address is set for git on this PC).
