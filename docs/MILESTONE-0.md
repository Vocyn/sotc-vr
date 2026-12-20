# Milestone 0: results

Done 2026-12-17 on port 1.2.38 (build id `a498a90c857ae6361d0d8e92`), USA disc SCUS-97472.
Machine: Ryzen 5 9600X, GeForce RTX 5060 Ti (driver 621.47), Windows 11. The game used OpenGL 3.3, as the stock launcher sets it.

Everything below was run here unless it says **[guess]** or **[not tested]**.
**Played by a person: no.** All runs were scripted or unattended.

## The gate

| Gate (PLAN.md section 6) | Result |
|---|---|
| Git repo | Initialised, 11 files staged, **no commit yet**: this PC has no git name or email set, and that choice is the user's. Nothing pushed |
| Matched build flags | **Pass.** Seven port source files rebuilt here come out byte-identical to the port's own objects |
| Own launch script, separate data folder and memory card | **Pass.** `tools/run.py`; the installed port had 0 files changed after every batch of runs |
| Looks the same as stock on the port's scripted route | **Pass for the part that can be compared** (title, opening cutscene, standing in the shrine). The port's own route script needs a save on the memory card, so this is our own route, played with the port's scripted-input switch. The walking part cannot be compared pixel by pixel: two *stock* runs differ there too. By eye it looks the same |
| The hook logs | **Pass.** Both hooks install and fire in the probe and the vr build |
| Game step measured | **1 VBlank per game frame** (16.68 ms of game time, 59.94 Hz), time scale 1.000, through the whole route |
| Per-frame game and render time measured | Game thread about 5 to 6 ms, render thread about 1 ms of each 16.7 ms frame in shrine gameplay |

## What was built

`build/build.py` makes three exes in `build/out/<name>/game.exe` (none of them in git):

| Name | What it is | Size | Result |
|---|---|---|---|
| `relink` | The port's own objects, linked with our link line | 95,139,840 bytes | Identical to the installed `game.exe` apart from the link time and build id |
| `probe` | `relink` plus `src/vr_probe.cpp` | 95,142,912 bytes | Runs, hooks log |
| `vr` | As `probe`, but five port files are rebuilt from source and the base library is linked as loose objects. This is the shape `game-vr.exe` will have | 95,142,400 bytes | Runs, hooks log |

How the compile settings were found and proven:

- The port's host code (`main.cpp`, `game/overrides`, the runtime) is built with **g++ 16.2**, not clang. Only the generated game code is clang.
  Flags: `-msse4.1 -O3 -DNDEBUG -std=gnu++20`; the overrides add `-O2 -fno-strict-aliasing -DPS2X_VU1_TRUST_FPU=1`; the runtime adds `-DPS2X_HAS_FFMPEG=1`.
  Defines: `PS2X_HAVE_VULKAN=1 PS2X_VULKAN_OPTIONAL_LOADER=1 VK_NO_PROTOTYPES PS2_RUNTIME_LOGS=1 PS2X_ENABLE_IOP_RPC_TRACE=0`.
- Proof: each rebuilt object is compared section by section with the port's object of the same name (`build/out/flag-check.json`).

| File | Sections identical | Code bytes identical |
|---|---|---|
| `game/overrides/sotc_widescreen.cpp` | 9 of 9 | 4,112 of 4,112 |
| `game/overrides/sotc_native.cpp` | 335 of 335 | 233,088 of 233,088 |
| `game/overrides/decomp_skeleton.cpp` | 14 of 14 | 10,288 of 10,288 |
| `src/lib/native/native_renderer_gl.cpp` | 156 of 156 | 158,320 of 158,320 |
| `src/lib/ps2_pad.cpp` | 27 of 27 | 23,296 of 23,296 |
| `src/lib/Kernel/EeScheduler.cpp` (check only, not linked) | 203 of 203 | 137,488 of 137,488 |
| `src/lib/Kernel/Stubs/Pad.cpp` (check only, not linked) | 17 of 17 | 15,552 of 15,552 |

These are the port files milestone 1 changes, except two that cannot be rebuilt yet (see "Still missing").

## How it was run

`tools/run.py route` starts an exe with the launcher's own variables, a hidden window, vsync off, a fresh data folder
(`run/routes/<label>`) and the port's scripted pad input counted in VBlanks. The route, 9,300 VBlanks (155 s):
title screen, new game, the opening cutscene (skipped through with presses), then in the Shrine of Worship: walk back,
walk left, raise the sword, swing, walk forward. One capture every 60 game frames, 153 to 155 per run.

Runs kept in `run/routes`: `stock-a`, `stock-b`, `probe`, `vr` (free-running) and `fixed-stock-a`, `fixed-stock-b`,
`fixed-vr` (`SOTC_FRAME_INTERVAL=2`, every frame exactly 2 VBlanks), plus `framelog` (vr build, per-frame log on).
All eight ended with exit code 0 after 155.5 s.

Every build gets a new link time, so the exes' checksums change from build to build. After each rebuild the new `probe` and `vr` exes were
checked against the ones that had been run: 0 bytes different outside the link time and build id (last checked after the final build).

## Looks the same as stock

Measure: the port's own frame difference (share of pixels that differ by more than 24 with a 1-pixel tolerance), on captures of the same game frame.

Before the walk (title, cutscene, standing in the shrine; up to VBlank 7500):

| Pair | Mean | Worst |
|---|---|---|
| stock-a vs stock-b (the noise floor) | 0.066 % | 0.76 % |
| stock-a vs probe | 0.105 % | 3.54 % |
| stock-a vs vr | 0.079 % | 0.73 % |
| stock-b vs vr | 0.113 % | 3.32 % |
| fixed-stock-a vs fixed-stock-b (the noise floor) | 0.029 % | 0.30 % |
| fixed-stock-a vs fixed-vr | 0.065 % | 0.62 % |
| fixed-stock-b vs fixed-vr | 0.099 % | 1.08 % |

- The two worst figures (3.54 % and 3.32 %) are the same capture, number 34, a fast shot of the hawk in the title-screen film.
  The four runs fall into two groups there: stock-a and vr show one picture, stock-b and probe show the next step of the animation.
  Within a group the pictures match (0.8 % and 1.3 % by a plain pixel count); across groups they differ by about 3.7 %, including stock-a against stock-b.
  Each group holds one stock run and one modified run, so the difference is the game's own timing, not the mod.
  The game-frame number does not settle which picture is shown (stock-a and probe both call it frame 2102 and differ), which is why the stock pair's "same frame" figure misses it.
  All four pictures side by side: `run/routes/capture34-all-runs.png`.
- No other capture is over the port's 1.5 % flag.

The walk (after VBlank 7500) is **not reproducible, even for stock**: stock-a vs stock-b over the whole route is 7.5 % mean, about 85 % worst,
and still 2.9 % mean with the frame length fixed. Wander ends up in a different spot each run from the same input. Stock vs vr shows the same size of difference.
The side-by-side sheet `run/routes/walk-stock-vs-vr.png` shows stock and vr gameplay with the same geometry, lighting, HUD and button prompts, standing in slightly different places.
Why the walk differs between runs is unknown. **[not tested]**

One run in a normal visible window through `play.cmd`'s path (`tools/run.py play`, vsync on, 1,500 frames, then it closed itself):
exit code 0, both hooks logged, 60.0 game frames/s, the opening cutscene on screen, its own memory card created in `run/play/memcards`.

## The hook logs

`src/vr_probe.cpp` registers its own override beside the port's ("applied 2 matching override(s)") and hooks two functions:

| Function | Address | Result |
|---|---|---|
| `iosgluGetCameraContext` (the camera, already hooked by the port; hooks chain) | `0x0108F518` | Installed. First call in game frame 3, from `0x010AA7C0`, returns the context at `0x0122A970`. About 500 to 600 calls per frame in shrine gameplay |
| `iosGPFrameInit` (once per game frame) | `0x001C3628` | Installed. First call at VBlank 9 |

A missing function would log `[vr-probe] MISSING ...`; neither did. The camera hook is called hundreds of times a frame, so
milestone 1's camera code must be cheap or cache its answer per frame.

## Game step

From the probe, every 300 game frames: **1.000 VBlank per game frame** (16.68 ms of game time), 60.0 game frames/s, time scale 1.000,
from the title screen through gameplay. The only longer frames are a few 2 and 3 VBlank frames while loading.
With `SOTC_FRAME_INTERVAL=2` every frame was exactly 2 VBlanks, so the game's own step follows the VBlank count it is given.

For the plan: the game advances one step per VBlank it is handed, and it measures its step in VBlanks. That is what sotc-vr relies on
when it posts one VBlank per headset frame. At 72 Hz that would run the game 20 % fast unless the time scale is corrected; milestone 1's "game speed correct" gate covers it. **[guess until run in a headset]**

## Frame times

Free-running, vsync off, hidden 1024x720 window, render scale 1, one flat view:

| Run | Section | Game frames/s | New pictures/s | Gap between pictures: p50 / p95 / p99 / max (ms) |
|---|---|---|---|---|
| stock-a | opening cutscene | 60.01 | 59.53 | 16.7 / 16.7 / 23.1 / 55.4 |
| stock-a | shrine gameplay | 59.93 | 58.91 | 16.7 / 16.7 / 33.1 / 59.1 |
| stock-b | opening cutscene | 59.99 | 59.39 | 16.7 / 16.7 / 22.3 / 153.7 |
| stock-b | shrine gameplay | 59.99 | 59.08 | 16.7 / 16.7 / 31.0 / 36.0 |
| probe | opening cutscene | 59.99 | 59.66 | 16.7 / 16.7 / 22.0 / 28.1 |
| probe | shrine gameplay | 59.98 | 59.10 | 16.7 / 16.7 / 31.2 / 37.1 |
| vr | opening cutscene | 59.98 | 59.63 | 16.7 / 16.7 / 22.5 / 28.2 |
| vr | shrine gameplay | 60.02 | 59.05 | 16.7 / 16.7 / 31.6 / 42.4 |

Processor time per 16.7 ms frame, from the game's own thread counters:

| Run | Section | Game thread | Render thread | Host thread |
|---|---|---|---|---|
| stock-a | opening cutscene | 3.8 ms | 1.0 ms | 1.5 ms |
| stock-a | shrine gameplay | 5.9 ms | 1.1 ms | 1.6 ms |
| stock-b | shrine gameplay | 4.8 ms | 0.9 ms | 1.5 ms |
| vr | opening cutscene | 3.3 ms | 0.7 ms | 1.4 ms |
| vr | shrine gameplay | 5.0 ms | 0.9 ms | 1.5 ms |

Per-frame log of the vr build (9,291 frames):

| Section | Frame period mean / p99 / max | Hooks mean / max | Render mean / p99 / max | Draws mean / max | Frames over 20 ms |
|---|---|---|---|---|---|
| opening cutscene | 16.67 / 19.2 / 20.3 ms | 0.80 / 3.2 ms | 0.88 / 2.3 / 6.5 ms | 1,468 / 2,964 | 3 |
| shrine gameplay | 16.67 / 19.4 / 20.5 ms | 0.73 / 1.8 ms | 0.93 / 1.6 / 2.2 ms | 1,487 / 2,946 | 4 |

- The mod costs nothing measurable: the vr build is inside the spread between the two stock runs.
- The game is not the limit on this machine in the shrine: it uses about a third of each frame and waits for the next VBlank for the rest.
- For VR **[guess]**: about 1,500 draws and 1 ms of render time for one flat view leaves room for two eyes at 72 or 90 Hz in the shrine.
  The open world and the colossi were not measured and will be heavier.

## What this changes in the plan

- The game writes three small `*.XFF;1.cmd` files beside the disc on every start (the stock launcher does too). The first stock test run here did that
  in the port's folder before I caught it. Those three files are byte-identical to the ones the game now writes into `run/disc`, so the port's folder holds what the stock launcher would have written anyway. Since then the disc folder is copied to `run/disc` (2.5 GB) and the port has had 0 files changed.
- Host code must be compiled with g++ and the release flags above, not clang.
- The linker writes the output file name into the exe, so every variant is built as `game.exe` in its own folder.
- The port's own render benchmark script cannot be used (it needs a save on the memory card), nor its `SNAP` entries (PAL backend only) or save states (Linux only).
  `PS2X_SNAPSHOT_DIR`, `PS2X_INPUT_SCRIPT` and `SOTC_BENCHMARK_TRACE` work and are what `tools/run.py` uses.
- A scripted walk cannot serve as a pixel-exact regression test. Later gates need either a save-based fixed scene or a check by eye.

## Still missing for milestone 1

- `native_renderer.cpp` and `ps2_runtime.cpp` cannot be rebuilt: they include the Vulkan backend's headers and the port's kit leaves the Khronos Vulkan headers out.
  Only needed if milestone 1 has to change those two files (sotc-vr changes 8 lines of `ps2_runtime.cpp`).
- No OpenXR loader in the kit: `openxr_loader.dll` and import library have to be added.
- The kit has no `ar` and no cmake; `build.py` works without them.
- The full file list is in [MILESTONE-1-FILES.md](MILESTONE-1-FILES.md).

## Not tested

- Nobody has played it. No run with a gamepad or keyboard in a person's hands.
- Nothing beyond the Shrine of Worship: no open world, no horse, no colossus.
- No Vulkan run (the stock launcher uses OpenGL for this disc, and so does the mod).
- No headset, no OpenXR.
- Why the scripted walk ends differently each run.

## Repeat it

```
python build/build.py
python tools/run.py route --exe stock --label stock-a
python tools/run.py route --exe stock --label stock-b
python tools/run.py route --label vr
python tools/compare.py run/routes/stock-a run/routes/stock-b --until-vblank 7500
python tools/compare.py run/routes/stock-a run/routes/vr --until-vblank 7500 --sheet run/routes/vr/diff.png
```

`compare.py` needs Pillow.
