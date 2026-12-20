# Milestone 1: which sotc-vr files it needs

Written 2026-12-17 from a read of astromaddie/sotc-vr, branch `steam-frame`, commit 983b13f (2026-12-02), checked out
read-only in `ref/sotc-vr` (not in git). Nothing from it has been built or run here.

Labels as in PLAN.md: **[checked]** = I looked at the file or line myself. **[reported]** = from the reading pass, not
re-checked. Paths are relative to `PS2Recomp/ps2xRuntime/` unless they start with `game/` or `tools/`.
A = sotc-vr, B = the port 1.2.38 source (`PORT\compiler\source`).

## What sotc-vr's VR layer is

- All VR code sits behind `#if defined(PS2X_VR)` (a public compile definition), and runs only with `SOTC_VR=1`. [checked]
- It has **two** OpenXR bindings: `XR_KHR_opengl_enable` with the Linux GLX binding (the original), and
  `XR_KHR_vulkan_enable2` through its own Vulkan shim (the shipped default on the Steam Frame). No EGL, no Wayland. [checked]
- The Khronos headers it vendors already contain the Windows binding we need,
  `XrGraphicsBindingOpenGLWin32KHR {type, next, hDC, hGLRC}`. [reported]
- The eye loop redraws the newest recorded game frame for every headset frame with that frame's predicted head pose.
  There is no reprojection: a slow game just means the same frame is drawn again with a newer pose. [reported]

## Files

| File in A | What the VR part does | Size of the VR part | Where it goes in B | Needed for milestone 1? |
|---|---|---|---|---|
| `src/lib/native/native_vr.cpp` (new) | Settings, eye maths, OpenXR session and swapchains, frame begin/end, pacing, pad, rumble, log | 3,850 lines [checked] | New file, same path | **Yes.** The OpenXR block (about lines 1427-2920) is the Windows rewrite |
| `include/runtime/native_vr.h` (new) | Its API: `FrameCamera`, `Frame`, `View`, `Intrinsics`, `Settings` | 387 lines [checked] | Same path | **Yes**, as is |
| `include/runtime/native_vr_cinema.h` (new) | Maths for the cutscene screen | 138 lines [checked] | Same path | Milestone 2 (cutscene screen); harmless to bring now |
| `thirdparty/openxr/include/openxr/*.h` (new) | Khronos OpenXR 1.1.63 headers | 3 files [checked] | Same path | **Yes** |
| `src/lib/native/native_renderer_gl.cpp` | The eye loop and per-eye replay of the recorded draws: `vrClip`, `VrSlot`/`vrSwap`/`vrRender`, `endFrameVr`/`vrPickUp`, `vrGlInit`/`vrQuad`, `vrLoop`; plus single-pass stereo, veils, sky, dumps | about 3,700 lines in 57 blocks, of 14,094 [checked: block count and file size] | Same file, but B's is 5,281 lines and has diverged | **Yes, the hard one.** Port the two-pass path by hand, not by merge |
| `game/overrides/sotc_native.cpp` | Hands each frame's camera to the eye loop (`noteFrameCamera`, `noteShown`); head-following wide culling (`vrwide`); 60 Hz sound tick; blur and depth-of-field wrappers | about 690 lines in 9 blocks [checked: block count] | Same file (5,975 lines in B) | **Partly.** Frame hand-over yes; wide culling yes (the gate says no popping at the edges); pacing yes |
| `src/lib/Kernel/EeScheduler.cpp` | Lets the headset drive the game's VBlank and holds the 60 Hz one back | 34 lines in 4 blocks [checked: block count] | Same file; `postEvent`, `processEvent`, `vblankPeriod()` exist [checked] | **Yes** (game speed gate) |
| `game/overrides/decomp_hot47e.cpp` | Runs `vrAfterCamera` after the camera manager, at `0x0141D280` | 2 lines | File does not exist in B; add our own hook at `0x0141D280` | **Yes**, with wide culling |
| `src/lib/ps2_pad.cpp` | Adds the controllers to the pad in `PSPadBackend::readState` | 35 lines | Same file, same function [reported] | Yes (buttons only, to be able to play) |
| `src/lib/Kernel/Stubs/Pad.cpp` | Rumble from `scePadSetActDirect` | 5 lines | Same file | No (milestone 7) |
| `src/lib/ps2_runtime.cpp` | Silence while the headset is not focused | 8 lines | Same file | No. Also needs the Vulkan headers to rebuild |
| `game/overrides/decomp_walk.cpp`, `decomp_modelclip.cpp` | Head view for depth sorting and model detail | 7 lines | First is absent in B; second is a much smaller file | No (optional) |
| `src/lib/native/native_vkgl.cpp`, `.h` (new) | Vulkan shim under the GL calls, made for the Steam Frame's driver | 4,388 + 263 lines | Nowhere | **No.** Reference only |
| `tools/steam_frame/*` | Launcher with the shipped defaults, loader build, log tools | | Not ported | Read for default values only |
| `CMakeLists.txt` | `PS2X_STEAM_FRAME` adds the sources and `PS2X_VR=1` | about 20 lines | Not used: we build with `build/build.py` | Equivalent goes into `build.py` |

Files with no VR code in A: `host_menu.cpp`, `native_tuning.h`, `native_renderer.cpp`. [reported]

## What is different in B and will bite

1. **B's GL renderer is restructured.** It has the same skeleton (`Renderer`, `Target`, the recorded draw list, `GlBackend::loop`,
   `endFrame`) but B added a render worker, shared presentation with the window, extra targets (water refraction, solar
   mask and history), a per-draw near clip and save-state servicing in the loop. A's per-eye target set (`VrSlot`) has to be
   rebuilt from B's target list. [reported]
2. **Per-eye clip hook point** in B: `uniform4(uClip, d.clip, 4)` at `native_renderer_gl.cpp:3106`. [checked]
3. **Frame hand-over point** in B: the `native_renderer::endFrame(...)` call at `game/overrides/sotc_native.cpp:2185`. [checked]
4. **B has none of A's extra game hooks**: nothing at `0x0141D280` (camera manager), `0x0108B188` (camera blur),
   `0x010874E8` (depth of field) or `0x001CB2C0` (sound tick). [checked by search] Each needs "does a hook here fire?"
   proving first (PLAN.md hook traps). Milestone 0 only proved hooks at `0x0108F518` and `0x001C3628`.
5. **Two guest addresses A relies on are not referenced anywhere in B**: `0x01465A68` (cutscene bars) and `0x014657D0`
   (step). Unverified for this build; check them in memory before use. [reported]
6. **Frame generation and widescreen** are B features in the path of the picture; both must be off in VR. A's HUD and
   cutscene screen assume 4:3 and 512x448. [reported]
7. **Timing.** The game starts a frame at each guest VBlank (59.94 Hz) when the previous one is done, and its step is
   whatever number of VBlanks went by (measured in milestone 0: 1 VBlank per frame on this PC). A's pacing replaces
   the 60 Hz VBlank with one per headset frame and keeps sound and two VBlank counters on a 60 Hz grid. [guess] So at 72 Hz the
   game could run 72 frames a second while still stepping 1/60 s each, which would be 20 % fast, unless A also scales the
   step (it reads a step value at `0x014657D0`): **measure game speed before anything else in step 5**.

## Windows work, by place in A

| What | Where in A | Replace with |
|---|---|---|
| GLX graphics binding | `native_vr.cpp` 2216-2285, struct at 1442-1457 | `XrGraphicsBindingOpenGLWin32KHR` with the render thread's `wglGetCurrentDC()` / `wglGetCurrentContext()` |
| OpenXR loader | `native_vr.cpp` 1629-1647 (`dlopen("lib/libopenxr_loader.so.1")`) | `LoadLibrary("openxr_loader.dll")` + `GetProcAddress("xrGetInstanceProcAddr")`; all other calls already go through it |
| GL entry points | `native_renderer_gl.cpp` 1575-1580, 1684-1687 (`glXGetProcAddressARB`) | B already uses `glfwGetProcAddress` |
| Time conversion | `XR_KHR_convert_timespec_time`, 4 places | `XR_KHR_win32_convert_performance_counter_time` (only the log and gaze use it) |
| Thread CPU clock | `clock_gettime(CLOCK_THREAD_CPUTIME_ID)`, 3 places | `GetThreadTimes` or drop |
| `mkdir(path, mode)` | `native_renderer_gl.cpp` 12928, 13159 | `std::filesystem::create_directories` |
| Data folder | `XDG_DATA_HOME` / `HOME` at `native_vr.cpp` 3157 | our run folder |
| Controller profile | only `/interaction_profiles/valve/frame_controller_valve` at 1709 | add `/interaction_profiles/oculus/touch_controller` (Quest 3S through Virtual Desktop) |

All line numbers in this table are [reported].

## What we still need on this PC

- **An OpenXR loader DLL** for 64-bit Windows (`openxr_loader.dll`, Khronos OpenXR-SDK). Not in the port's kit. Virtual
  Desktop's runtime is installed and lists `XR_KHR_opengl_enable` (PLAN.md section 3), but no session has been opened.
- **Khronos Vulkan headers**, only if `native_renderer.cpp` or `ps2_runtime.cpp` must be rebuilt: the port's release
  build had them and the kit leaves them out. Milestone 1 can avoid both files.
- Nothing else: `build/build.py` already rebuilds `native_renderer_gl.cpp`, `sotc_native.cpp` and `ps2_pad.cpp` to
  byte-identical objects with the kit's own g++, so no CMake or MSYS2 install is needed. `EeScheduler.cpp` has not been
  through that check yet.
- `PS2X_VR=1` is a public definition in A. Here it must only reach the files we rebuild, and it must not change the
  layout of anything shared with the files we do not rebuild. Check that before the first VR build.

## Order to port in

1. Loader DLL, headers, `native_vr.h`, a stub `native_vr.cpp`, `PS2X_VR` in `build.py`; flat build still identical to stock.
2. OpenXR session on the Win32 OpenGL binding: swapchains and a frame loop that submits a solid colour to both eyes.
3. First stereo picture, two full eye passes, third person: the pending-frame hand-over, per-eye targets from B's target
   list, the per-eye clip, `noteFrameCamera` before `endFrame`. Culling still the game camera's; no pacing.
4. Touch buttons into `ps2_pad.cpp`, so the build can be played.
5. Pacing: the `EeScheduler` changes and the 60 Hz sound tick, with game speed measured against the flat build.
6. Head-following wide culling (`vrwide`, the `0x0141D280` hook) for the "no popping at the edges" gate; blur and depth of
   field off.
7. HUD plane (needed to read the game at all in third person; the cutscene screen can wait for milestone 2).

Left for later milestones: single-pass stereo, render-ahead, calm camera, near view, veils, rumble, the Vulkan shim.

## Known problems in sotc-vr to expect [reported, from its docs]

- Agro's body is not drawn while ridden, only mane and tail; not investigated there.
- Billboards face the game camera, not each eye; reflections follow the game camera.
- Head culling about doubles the GPU draw cost.
- Climbing a colossus is unchecked there.
- The process exits when the headset session ends; there is no settings page; no desktop mirror was found.
- World scale: Wander is 1.25 game units tall, so 1.36 makes him 1.7 m. Its docs say 1.36 and its launcher sets 1.65; they
  disagree, so measure it ourselves (the gate asks for correct scale).
