# Shadow of the Colossus VR mod

First-person PC VR for the PC recompilation of Shadow of the Colossus
(GenissonEmilio/ShadowOfTheColossusPC 1.2.38, USA disc SCUS-97472). The full plan is in
[PLAN.md](PLAN.md); results per milestone are in [docs](docs).

**Now (2026-12-22): v0.1.3-alpha is public. Before the build below: `e9ec845d` (the eleventh colossus's burning stick is waved by hand; and answers to seven player reports: the stuck sword, wrists, bow hand, a stab while crouched,
a view lock on Agro), UNPLAYED, checked without a headset: [docs/REPORTS-2026-12-21.md](docs/REPORTS-2026-12-21.md). It holds the review build's changes too:
[docs/REVIEW-2026-12-21.md](docs/REVIEW-2026-12-21.md). Fallbacks, all unplayed: `58c9f61b` (without the stick) at `build/out/vr-m6n`, `c5015193` at `build/out/vr-m6m`, `dc429540` at `vr-m6l`, `720a147d` at `vr-m6k`.
Last played: `361b81ed`, kept at `build/out/vr-m6i` ([docs/MILESTONE-6F.md](docs/MILESTONE-6F.md)).**

**Installed 2026-12-22: `cfe5d61d`**, UNPLAYED, over `e9ec845d` (kept at `build/out/vr-m6o`): the arrow lies on the bow, the string follows the hand, the aiming mark stands in the world, and the raised
sword's light goes by the blade: [docs/REPORTS-2026-12-22.md](docs/REPORTS-2026-12-22.md).

**v0.1.4-alpha (2026-12-25) is public: the build below.**

**Newest, not installed: `fb55630d`** (`build/out/vr-cand22`, test zip 10), UNPLAYED: small stab moves, swimming by the head, a colossus kept in the picture from the ground too: [docs/REPORTS-2026-12-25.md](docs/REPORTS-2026-12-25.md).

**Before it, not installed: `d56f1759`** (`build/out/vr-cand18`, test zip 9), UNPLAYED: a stab whose line misses the fur, or meets bare hide, finds the fur he holds, the bow on Agro waits for the string to be let go, stabs on level fur, the view kept back at Agro's gallop, no bands in the hands-only view: [docs/REPORTS-2026-12-24.md](docs/REPORTS-2026-12-24.md).

**Before it, not installed: `bbdea62c`** (`build/out/vr-cand12`, test zip 7), run by one player: hand and leg lines gone, scenery kept behind the camera, late grabs, pulls kept through a shake, only-hands view: [docs/REPORTS-2026-12-24.md](docs/REPORTS-2026-12-24.md).

**Before it, not installed: `bf4af193`** (`build/out/vr-cand10`, test zip 6), UNPLAYED: no old aiming mark between shots, forward stab, no black picture getting on and off Agro, faster stabs. See REPORTS-2026-12-22.md.

**Installed 2026-12-23: `99b0d8d2`**, UNPLAYED in a headset, over `ce78f4e7` (kept at `build/out/vr-m6q`): the VR menu scrolls with full-size text, and the picture no longer goes black while he climbs. The same source is test zip 3 (`build/release/sotc-vr-test-2026-12-23c.zip`). A player confirmed the ledge jump, bow and hands of the test builds before it in a headset. See `docs/REPORTS-2026-12-22.md`.

**Installed 2026-12-22, after that: `ce78f4e7`**, UNPLAYED, over `cfe5d61d` (kept at `build/out/vr-m6p`, unplayed too): jumps and the stick go by the surface while he holds on, and a
cheat that lets every part of a colossus be climbed: [docs/REPORTS-2026-12-22.md](docs/REPORTS-2026-12-22.md).

**Status: milestones 4 and 5 (the sword by motion; the bow by hand, Agro) were played once, on 2026-12-18; their
gates are not passed. A build with the fixes asked for after that session is installed and UNPLAYED** (`5e0dc05b`,
tested without a headset only): steady lighting, big swings counted, his upper body turning with the head, the view
kept on his body with room to lean, B jump and A crouch, and the bow rebuilt (held in the left hand, the string taken with the
right trigger anywhere, the arrow lying from the string hand to the bow). What changed, the controls, the test list
in play order and the new settings: [docs/MILESTONE-5-FIXES.md](docs/MILESTONE-5-FIXES.md). `play-vr.cmd` starts
that build, with the Quest connected through Virtual Desktop.

In play the view is at Wander's head, the right stick turns, the left stick walks where you look, his body faces
where your head has settled, he is as tall as you, and his arms follow the controllers. A grip squeezed behind a
shoulder takes the sword, at the left hip the bow. A swing of the right hand attacks, the hand held up raises the
sword, and while holding on a raise and a plunge stab. A trigger squeezed with the hand at the mouth calls Agro; B
beside him mounts; on him the view sits over the horse and turns with it. Holding both sticks pressed in switches
between first and third person. Earlier write-ups: [docs/MILESTONE-5.md](docs/MILESTONE-5.md),
[docs/MILESTONE-4.md](docs/MILESTONE-4.md). The gates of milestones 1 to 5 are all open. Earlier builds are kept at
`build/out/vr-m5`, `vr-m4` and `vr-m1`.

Asked for and not built yet: the sword hitting where its blade lands and sticking in a colossus, and the game's own
menus in VR (the settings menu is built).

Milestones 2 and 3 (first person; hands on the controllers, holsters) were played once, on 2026-12-17, for 8.5
minutes; their gates were not reported passed and the player chose to go on:
[docs/MILESTONE-2.md](docs/MILESTONE-2.md).

Milestone 1 (stereo in the headset, third person) was played three times on 2026-12-17. Reported right by the
player: cutscenes in 3D, game speed (72 eye frames, 60 game frames a second) and sharp far scenery. The rest of its
gate (steadiness, scale, edges) was never reported; the player chose to go on to milestones 2 and 3, so it is still
open. That build is kept at `build/out/vr-m1`. Details: [docs/MILESTONE-1.md](docs/MILESTONE-1.md).

## Layout

| Path | What |
|---|---|
| `src/` | Our code. `vr_probe.cpp` is the milestone 0 hook file; `src/vr/` is the VR module, the eye loop and the game hooks |
| `port/` | Our changed copies of three port source files (changes inside `#if defined(PS2X_VR)`); the VR exe is built from these, the installed port is never edited |
| `thirdparty/openxr/` | Khronos OpenXR headers (Apache-2.0) |
| `thirdparty/RDRVR/` | The MIT notice of Disonomouss/RDRVR, whose anchor, arm, holster, swing, horse-view and whistle designs milestones 2 to 5 follow (no code copied) |
| `build/build.py` | Builds `build/out/{relink,probe,vr}/game.exe` and checks the compile settings against the port |
| `tools/run.py` | Starts the stock or the modified exe from our own folders (`run/`) |
| `tools/compare.py` | Compares the captures and timing of two scripted runs |
| `tools/mips.py` | A small disassembler for the game's routines, by name or address (reads the port's own build folder) |
| `play.cmd` | Double-click to play the modified build in a window (flat) |
| `play-vr.cmd` | Double-click to play in the headset |
| `docs/` | Milestone results (0, 1, 2 with 3, 4 and 5) and the milestone 1 file list |
| `run/`, `build/out/`, `ref/` | Not in git: run folders, build output, the sotc-vr reference checkout |

## Rules

- The installed port is never written to. The exe is read in place; the imported disc folder is
  copied once to `run/disc` because the game writes three small files beside the disc on every start.
- Own settings, memory card and save states: `run/play` (playing) and `run/routes/<label>` (scripted runs).
- Never commit or upload a built exe, generated game code, captures or disc files: they contain Sony's game.
- Pinned to port 1.2.38 (build id a498a90c857ae6361d0d8e92). `build.py` and `run.py` stop if the port changes.

## Use

```
python build/build.py
python tools/run.py route --exe stock --label stock-a
python tools/run.py route --exe build/out/vr/game.exe --label vr
python tools/compare.py run/routes/stock-a run/routes/vr --sheet run/routes/vr/diff.png
play.cmd
```

Licence: GPL-3.0, as the port. Credits: the port, Celosia (HenryKun55), PS2Recomp (ran-j), sotc-vr (astromaddie), RDRVR (Disonomouss, MIT). Ideas, no code: cyberpunk-vr-port (dariulone, MIT), FRIK, Vivecraft, JKXR (docs/MILESTONE-4.md).
