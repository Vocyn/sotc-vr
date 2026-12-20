# Shadow of the Colossus VR mod

First-person PC VR for the PC recompilation of Shadow of the Colossus
(GenissonEmilio/ShadowOfTheColossusPC 1.2.38, USA disc SCUS-97472). The full plan is in
[PLAN.md](PLAN.md); results per milestone are in [docs](docs).

**Now (2026-12-20): build `2da958d6` is installed and UNPLAYED (tested without the headset only; shaken on the fur the view moves with him, and on a locked ledge a sideways pull of the hands moves him along; `361b81ed` played, kept at vr-m6i; `bcbf46b5` played 9 min, kept at `build\out\vr-m6h`, and its fixes: no bow or sword from a holster while holding on; B kept through a colossus shaking you on fur too). It answers the session of `ee83c57f` (played 9.5 min, kept at `build\out\vr-m6g`): the world's scale now matches his eyes to the player's (before, the ground stood about 17 cm above the real floor and the world was a tenth small), with a World size row in the menu; B pressed while a colossus swings you on a ledge is kept and given when you hang still (the game ignores B during the swing); at the Valus ledge tried in tests the game itself leaps up to the fur and never pulls over (the kept B is given only if you still look at the wall); side hops need a look further along the surface. See [docs/MILESTONE-6F.md](docs/MILESTONE-6F.md).**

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

Asked for and not built yet: the sword hitting where its blade lands and sticking in a colossus, and menus in VR
with a settings menu.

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
